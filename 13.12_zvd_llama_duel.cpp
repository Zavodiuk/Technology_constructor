// ============================================================================
// SECTION 0: FILE HEADER, LLAMA/GGML HEADERS & ZVD-120D DUEL CONTRACT
// Project          : ZVD-120D + LLAMA.CPP vs STOCK LLAMA.CPP
// File             : 13.12_zvd_llama_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Methodology      : Canonical Z_64 Polar Zero (-0 / 0 / +0), Kirchhoff
//                    balance compensation, 15 W/core + 64 pJ/byte DRAM energy
//                    model, and barrier-free OpenMP/VNNI head-to-head duel.
// ============================================================================

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

#include "llama.h"
#include "ggml.h"
#include "gguf.h"
#include "13.12_zvd_120_accelerator.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define ZVD_DUEL_NOINLINE __attribute__((noinline))
#else
#define ZVD_DUEL_NOINLINE
#endif

namespace zvd_llama_duel {

using zvd::accel120::ZvdPolarZero1Matrix;
using zvd::accel120::PolarZeroQuantum64;
using zvd::accel120::kQuantum64;
using zvd::accel120::kResonanceMask63;
using zvd::accel120::kResonanceVacuum62;
using zvd::accel120::pack_matrix_polar_zero1;
using zvd::accel120::verify_polar_zero1_kirchhoff;
using zvd::accel120::quantize_activations_cube27_polar;
using zvd::accel120::prepare_polar_u8_xor80;
using zvd::accel120::kernels::eval_polar_zero1_rows_3x8;
using zvd::accel120::kernels::kRowTile3;

inline constexpr uint32_t kDefaultSwarmAgents  = 64u;
inline constexpr uint32_t kDefaultGenTokens    = 128u;
inline constexpr double   kWattsPerCore          = 15.0;
inline constexpr double   kDramPicoJoulesPerByte = 64.0;

// ----------------------------------------------------------------------------
// Formula    : read_env_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Parses an unsigned 32-bit environment variable with fallback
//              and clamping for duel/CI configuration knobs.
// ----------------------------------------------------------------------------
inline uint32_t read_env_u32(const char* name,
                             uint32_t fallback,
                             uint32_t min_val = 1u,
                             uint32_t max_val = 1u << 20) noexcept {
    if (name == nullptr) {
        return fallback;
    }
    const char* raw = std::getenv(name);
    if (raw == nullptr || *raw == '\0') {
        return fallback;
    }
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(raw, &end, 10);
    if (end == raw || parsed == 0ul) {
        return fallback;
    }
    const uint32_t clamped = static_cast<uint32_t>(
        std::min<unsigned long>(parsed, static_cast<unsigned long>(max_val)));
    return std::max<uint32_t>(min_val, clamped);
}

// ----------------------------------------------------------------------------
// Formula    : get_bench_threads
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Resolves CI-bounded worker count from ZVD_BENCH_THREADS
//              clamped to [1, 2] for deterministic duel measurements.
// ----------------------------------------------------------------------------
inline int get_bench_threads() noexcept {
    return static_cast<int>(read_env_u32("ZVD_BENCH_THREADS", 2u, 1u, 2u));
}

// ----------------------------------------------------------------------------
// Formula    : compiler_barrier_u64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Prevents dead-store elimination of reduction accumulators.
// ----------------------------------------------------------------------------
ZVD_DUEL_NOINLINE inline uint64_t compiler_barrier_u64(uint64_t value) noexcept {
    volatile uint64_t sink = value;
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r"(sink) : : "memory");
#endif
    return sink;
}

// ----------------------------------------------------------------------------
// Formula    : compute_energy_mj_per_token
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Deterministic energy model (15.0 W/core + 64.0 pJ/byte DRAM)
//              returning millijoules per generated token.
// ----------------------------------------------------------------------------
inline double compute_energy_mj_per_token(uint32_t physical_cores,
                                          double elapsed_sec,
                                          uint64_t dram_bytes_read,
                                          uint64_t total_tokens) noexcept {
    if (elapsed_sec <= 0.0 || total_tokens == 0u) {
        return 0.0;
    }
    const double core_energy_j =
        static_cast<double>(std::max<uint32_t>(1u, physical_cores)) * kWattsPerCore * elapsed_sec;
    const double dram_energy_j =
        static_cast<double>(dram_bytes_read) * (kDramPicoJoulesPerByte * 1e-12);
    const double total_mj = (core_energy_j + dram_energy_j) * 1000.0;
    return total_mj / static_cast<double>(total_tokens);
}

} // namespace zvd_llama_duel
// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1: GGUF WEIGHT BANK, Z_64 AUDIT & POLAR ZERO 1 PACKER
// Project          : ZVD-120D + LLAMA.CPP vs STOCK LLAMA.CPP
// File             : 13.12_zvd_llama_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_llama_duel {

inline constexpr uint32_t kTernaryVacuumIdx13 = 13u; // Center of 3^3 = 27 cube
inline constexpr uint32_t kCube27Triplets       = 21u; // 21 * 3 = 63 lanes per Z_64

struct DuelDramTraffic {
    uint64_t stock_gguf_bytes{0u};
    uint64_t zvd_polar_bytes{0u};
    uint64_t polar_quanta_bytes_ref{0u};
};

struct CubicAuditStats {
    uint64_t checked_triplets{0u};
    uint64_t vacuum_cubes{0u};
    bool range_ok{true};
};

struct ZvdLlamaWeightEntry {
    ZvdPolarZero1Matrix polar1{};
    float weight_scale{1.0f};
    uint32_t orig_rows{0u};
    uint32_t orig_cols{0u};
    uint64_t stock_bytes{0u};
    uint64_t zvd_bytes{0u};
};

struct ZvdLlamaBankState {
    std::unordered_map<std::string, ZvdLlamaWeightEntry> tensors;
    DuelDramTraffic dram_traffic{};
    uint32_t matrices_packed{0u};
    uint32_t kirchhoff_passed{0u};

    std::atomic<bool> hook_active{false};
    std::atomic<uint64_t> intercepted_calls{0u};
    std::atomic<uint64_t> zvd_ops_done{0u};
};

inline ZvdLlamaBankState& global_bank_state() noexcept {
    static ZvdLlamaBankState state{};
    return state;
}

// ----------------------------------------------------------------------------
// Formula    : audit_ternary_cubes_z64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Audits ternary weights {-1, 0, +1} across 3^3 = 27 cubes
//              aligned within Z_64 quanta and checks range validity.
// ----------------------------------------------------------------------------
inline CubicAuditStats audit_ternary_cubes_z64(const int8_t* mat,
                                               uint32_t rows,
                                               uint32_t cols) noexcept {
    CubicAuditStats stats{};
    if (mat == nullptr || rows == 0u || cols < 63u) {
        stats.range_ok = false;
        return stats;
    }

    for (uint32_t r = 0u; r < rows; ++r) {
        const std::size_t row_base = static_cast<std::size_t>(r) * cols;
        for (uint32_t q_base = 0u; q_base + kQuantum64 <= cols; q_base += kQuantum64) {
            for (uint32_t t = 0u; t < kCube27Triplets; ++t) {
                const uint32_t idx = q_base + t * 3u;
                const int w0 = static_cast<int>(mat[row_base + idx + 0u]);
                const int w1 = static_cast<int>(mat[row_base + idx + 1u]);
                const int w2 = static_cast<int>(mat[row_base + idx + 2u]);

                if (w0 < -1 || w0 > 1 || w1 < -1 || w1 > 1 || w2 < -1 || w2 > 1) {
                    stats.range_ok = false;
                    continue;
                }

                const uint32_t code =
                    static_cast<uint32_t>(((w0 + 1) * 3 + (w1 + 1)) * 3 + (w2 + 1));
                ++stats.checked_triplets;
                if (code == kTernaryVacuumIdx13) {
                    ++stats.vacuum_cubes;
                }
            }
        }
    }
    return stats;
}

// ----------------------------------------------------------------------------
// Formula    : pack_llama_model_to_polar_zero1
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Reads GGUF tensors directly via gguf_init_from_file,
//              dequantizes 2D block weights via ggml type traits, projects to
//              ternary {-1, 0, +1} with AbsMean scale, audits 3^3 cubes, packs
//              ZvdPolarZero1Matrix with Kirchhoff verification, and indexes
//              entries by tensor name.
// ----------------------------------------------------------------------------
inline bool pack_llama_model_to_polar_zero1(const char* model_path,
                                            ZvdLlamaBankState& out_state) {
    if (model_path == nullptr || *model_path == '\0') {
        return false;
    }

    out_state.tensors.clear();
    out_state.dram_traffic = DuelDramTraffic{};
    out_state.matrices_packed = 0u;
    out_state.kirchhoff_passed = 0u;
    out_state.intercepted_calls.store(0u, std::memory_order_relaxed);
    out_state.zvd_ops_done.store(0u, std::memory_order_relaxed);

    struct ggml_context* gguf_data_ctx = nullptr;
    struct gguf_init_params gparams = { false, &gguf_data_ctx };
    struct gguf_context* gctx = gguf_init_from_file(model_path, gparams);
    if (gctx == nullptr || gguf_data_ctx == nullptr) {
        if (gctx != nullptr) {
            gguf_free(gctx);
        }
        if (gguf_data_ctx != nullptr) {
            ggml_free(gguf_data_ctx);
        }
        return false;
    }

    const int64_t n_tensors = gguf_get_n_tensors(gctx);
    if (n_tensors <= 0) {
        gguf_free(gctx);
        ggml_free(gguf_data_ctx);
        return false;
    }

    CubicAuditStats total_cube_stats{};
    total_cube_stats.range_ok = true;

    for (int64_t i = 0; i < n_tensors; ++i) {
        const char* name_cstr = gguf_get_tensor_name(gctx, i);
        if (name_cstr == nullptr) {
            continue;
        }
        struct ggml_tensor* t = ggml_get_tensor(gguf_data_ctx, name_cstr);
        if (t == nullptr || t->data == nullptr) {
            continue;
        }
        if (ggml_n_dims(t) != 2) {
            continue;
        }

        const std::string name(name_cstr);
        if (name.find("blk.") == std::string::npos ||
            name.find(".weight") == std::string::npos ||
            name.find("norm") != std::string::npos) {
            continue;
        }

        const uint32_t cols = static_cast<uint32_t>(t->ne[0]);
        const uint32_t rows = static_cast<uint32_t>(t->ne[1]);
        if (cols == 0u || rows < 64u || (cols % 256u) != 0u) {
            continue;
        }

        const std::size_t elems = static_cast<std::size_t>(rows) * cols;
        std::vector<float> fp32_buf(elems, 0.0f);

        if (t->type == GGML_TYPE_F32) {
            std::memcpy(fp32_buf.data(), t->data, elems * sizeof(float));
        } else {
            const struct ggml_type_traits* traits = ggml_get_type_traits(t->type);
            if (traits == nullptr || traits->to_float == nullptr) {
                continue;
            }
            traits->to_float(t->data, fp32_buf.data(), static_cast<int64_t>(elems));
        }

        double abs_sum = 0.0;
        for (std::size_t k = 0u; k < elems; ++k) {
            abs_sum += std::fabs(static_cast<double>(fp32_buf[k]));
        }
        const float gamma = (elems > 0u)
            ? static_cast<float>(abs_sum / static_cast<double>(elems))
            : 1.0f;
        const float inv_gamma = (gamma > 0.0f) ? (1.0f / gamma) : 0.0f;

        const uint32_t padded_rows = ((rows + 2u) / 3u) * 3u;
        std::vector<int8_t> raw_tern(static_cast<std::size_t>(padded_rows) * cols, 0);

        for (uint32_t r = 0u; r < rows; ++r) {
            const std::size_t src_off = static_cast<std::size_t>(r) * cols;
            const std::size_t dst_off = static_cast<std::size_t>(r) * cols;
            for (uint32_t c = 0u; c < cols; ++c) {
                const float scaled = fp32_buf[src_off + c] * inv_gamma;
                int q = static_cast<int>(std::lrintf(scaled));
                if (q > 1) q = 1;
                if (q < -1) q = -1;
                raw_tern[dst_off + c] = static_cast<int8_t>(q);
            }
        }

        const CubicAuditStats c_stats = audit_ternary_cubes_z64(raw_tern.data(), padded_rows, cols);
        total_cube_stats.checked_triplets += c_stats.checked_triplets;
        total_cube_stats.vacuum_cubes += c_stats.vacuum_cubes;
        total_cube_stats.range_ok = total_cube_stats.range_ok && c_stats.range_ok;

        ZvdLlamaWeightEntry entry{};
        entry.weight_scale = (gamma > 0.0f) ? gamma : 1.0f;
        entry.orig_rows = rows;
        entry.orig_cols = cols;
        entry.stock_bytes = static_cast<uint64_t>(ggml_nbytes(t));

        if (!pack_matrix_polar_zero1(raw_tern.data(), padded_rows, cols, entry.polar1, false) ||
            !verify_polar_zero1_kirchhoff(entry.polar1)) {
            std::fprintf(stderr, "[ERR] PolarZero1 pack/Kirchhoff failed on tensor %s\n", name.c_str());
            gguf_free(gctx);
            ggml_free(gguf_data_ctx);
            return false;
        }
        ++out_state.kirchhoff_passed;

        const uint64_t quanta_bytes =
            static_cast<uint64_t>(entry.polar1.quanta.size()) * sizeof(PolarZeroQuantum64);
        const uint64_t tiles_bytes =
            static_cast<uint64_t>(entry.polar1.brusentsov_3x256_tiles.size());
        const bool has_tiles = !entry.polar1.brusentsov_3x256_tiles.empty();
        const uint64_t polar_bytes = has_tiles ? tiles_bytes : quanta_bytes;

        if (has_tiles && !entry.polar1.quanta.empty()) {
            std::vector<PolarZeroQuantum64>().swap(entry.polar1.quanta);
        }

        entry.zvd_bytes = polar_bytes;
        out_state.dram_traffic.stock_gguf_bytes += entry.stock_bytes;
        out_state.dram_traffic.zvd_polar_bytes += polar_bytes;
        out_state.dram_traffic.polar_quanta_bytes_ref += quanta_bytes;

        out_state.tensors[name] = std::move(entry);
        ++out_state.matrices_packed;
    }

    gguf_free(gctx);
    ggml_free(gguf_data_ctx);

    if (out_state.matrices_packed == 0u || !total_cube_stats.range_ok ||
        out_state.kirchhoff_passed != out_state.matrices_packed) {
        std::fprintf(stderr, "[ERR] Bank audit failed: packed=%u kirchhoff=%u range_ok=%d\n",
                     out_state.matrices_packed, out_state.kirchhoff_passed,
                     total_cube_stats.range_ok ? 1 : 0);
        return false;
    }

    const double stock_mib =
        static_cast<double>(out_state.dram_traffic.stock_gguf_bytes) / (1024.0 * 1024.0);
    const double polar_mib =
        static_cast<double>(out_state.dram_traffic.zvd_polar_bytes) / (1024.0 * 1024.0);
    const double ratio = (polar_mib > 0.0) ? (stock_mib / polar_mib) : 0.0;
    const double vac_pct = (total_cube_stats.checked_triplets > 0u)
        ? (100.0 * static_cast<double>(total_cube_stats.vacuum_cubes) /
           static_cast<double>(total_cube_stats.checked_triplets))
        : 0.0;

    std::printf(
        "[BANK] matrices=%u STOCK_GGUF=%.2f MiB ZVD_PolarZero=%.2f MiB vs_GGUF_buf=%.2fx "
        "cubes3x3=%llu vac=%.2f%% range_ok=%d kirchhoff=%u/%u PASS\n",
        out_state.matrices_packed, stock_mib, polar_mib, ratio,
        static_cast<unsigned long long>(total_cube_stats.checked_triplets),
        vac_pct, total_cube_stats.range_ok ? 1 : 0,
        out_state.kirchhoff_passed, out_state.matrices_packed);

    return true;
}

} // namespace zvd_llama_duel
// === END OF SECTION 1 ===
// ============================================================================
// SECTION 2: LOGITS COSINE AUDIT, ZVD MUL_MAT HOOK & EXTERN "C" ENTRYPOINT
// Project          : ZVD-120D + LLAMA.CPP vs STOCK LLAMA.CPP
// File             : 13.12_zvd_llama_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_llama_duel {

struct CosineAuditResult {
    double cosine{0.0};
    double rel_l2{0.0};
    bool ok{false};
};

// ----------------------------------------------------------------------------
// Formula    : audit_logits_cosine_similarity
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Computes double-precision cosine similarity and relative L2
//              error between stock llama.cpp and ZVD Polar Zero outputs.
// ----------------------------------------------------------------------------
inline CosineAuditResult audit_logits_cosine_similarity(
    const float* out_stock,
    const float* out_zvd,
    std::size_t n_elems,
    double min_cosine_threshold = 0.990) noexcept {
    CosineAuditResult res{};
    if (out_stock == nullptr || out_zvd == nullptr || n_elems == 0u) {
        return res;
    }

    double dot = 0.0;
    double norm_a = 0.0;
    double norm_b = 0.0;
    double diff_sq = 0.0;

    for (std::size_t i = 0u; i < n_elems; ++i) {
        const double a = static_cast<double>(out_stock[i]);
        const double b = static_cast<double>(out_zvd[i]);
        const double d = a - b;
        dot += a * b;
        norm_a += a * a;
        norm_b += b * b;
        diff_sq += d * d;
    }

    const double denom = std::sqrt(norm_a) * std::sqrt(norm_b);
    res.cosine = (denom > 0.0) ? (dot / denom) : 0.0;
    res.rel_l2 = (norm_a > 0.0) ? (std::sqrt(diff_sq) / std::sqrt(norm_a)) : 0.0;
    res.ok = (res.cosine >= min_cosine_threshold) &&
             std::isfinite(res.cosine) &&
             std::isfinite(res.rel_l2);
    return res;
}

// ----------------------------------------------------------------------------
// Formula    : try_compute_zvd_mul_mat
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-heap ggml_compute_forward_mul_mat interceptor routing
//              registered weight tensors through Polar Zero 1 3x8 kernels
//              with thread_local staging and row-padded copyback.
// ----------------------------------------------------------------------------
inline bool try_compute_zvd_mul_mat(const struct ggml_tensor* src0,
                                    const struct ggml_tensor* src1,
                                    struct ggml_tensor* dst,
                                    int ith,
                                    int nth) noexcept {
    auto& st = global_bank_state();
    if (!st.hook_active.load(std::memory_order_acquire)) {
        return false;
    }

    if (src0 == nullptr || src1 == nullptr || dst == nullptr ||
        src0->data == nullptr || src1->data == nullptr || dst->data == nullptr) {
        return false;
    }
    if (src1->type != GGML_TYPE_F32 || dst->type != GGML_TYPE_F32) {
        return false;
    }
    if (nth <= 0 || ith < 0 || ith >= nth) {
        return false;
    }

    const char* wname = ggml_get_name(src0);
if (wname == nullptr || *wname == '\0') {
    return false;
}
const auto it = st.tensors.find(std::string(wname));
    if (it == st.tensors.end()) {
        return false;
    }
    const ZvdLlamaWeightEntry& entry = it->second;

    const uint32_t cols = static_cast<uint32_t>(src0->ne[0]);
    const uint32_t rows = static_cast<uint32_t>(src0->ne[1]);
    const uint32_t batch = static_cast<uint32_t>(
        static_cast<uint64_t>(src1->ne[1]) *
        static_cast<uint64_t>(src1->ne[2]) *
        static_cast<uint64_t>(src1->ne[3]));

    if (cols != entry.orig_cols || rows != entry.orig_rows || batch == 0u) {
        return false;
    }
    if (entry.polar1.cols != cols || entry.polar1.rows < rows ||
        (entry.polar1.rows % kRowTile3) != 0u) {
        return false;
    }

    const uint32_t total_tiles3 = entry.polar1.rows / kRowTile3;
    const uint32_t t_begin =
        (static_cast<uint32_t>(ith) * total_tiles3) / static_cast<uint32_t>(nth);
    const uint32_t t_end =
        (static_cast<uint32_t>(ith + 1) * total_tiles3) / static_cast<uint32_t>(nth);
    const uint32_t r_begin = t_begin * kRowTile3;
    const uint32_t r_end = t_end * kRowTile3;

    if (r_begin >= r_end) {
        if (ith == 0) {
            st.intercepted_calls.fetch_add(1u, std::memory_order_relaxed);
            const uint64_t ops =
                2ULL * static_cast<uint64_t>(batch) * rows * cols;
            st.zvd_ops_done.fetch_add(ops, std::memory_order_relaxed);
        }
        return true;
    }

    static thread_local std::vector<int8_t> tl_xq;
    static thread_local std::vector<uint8_t> tl_xu8;
    static thread_local std::vector<float> tl_scales;
    static thread_local std::vector<float> tl_pad_out;

    const std::size_t x_elems = static_cast<std::size_t>(batch) * cols;
    if (tl_xq.size() < x_elems) tl_xq.resize(x_elems);
    if (tl_xu8.size() < x_elems) tl_xu8.resize(x_elems);
    if (tl_scales.size() < batch) tl_scales.resize(batch);

    const auto* x_f32 = static_cast<const float*>(src1->data);
    quantize_activations_cube27_polar(
        x_f32, batch, cols, tl_xq.data(), tl_scales.data());
    for (uint32_t b = 0u; b < batch; ++b) {
        const std::size_t off = static_cast<std::size_t>(b) * cols;
        prepare_polar_u8_xor80(tl_xq.data() + off, cols, tl_xu8.data() + off);
    }

    auto* dst_f32 = static_cast<float*>(dst->data);
    uint64_t barrier_acc = 0u;
    const uint32_t padded_rows = entry.polar1.rows;
    const uint32_t copy_end = std::min<uint32_t>(r_end, rows);

    if (padded_rows == rows) {
        eval_polar_zero1_rows_3x8(
            entry.polar1, r_begin, r_end, tl_xu8.data(), batch, cols,
            entry.weight_scale, tl_scales.data(),
            nullptr, rows, dst_f32, rows, &barrier_acc);
    } else {
        const std::size_t pad_elems = static_cast<std::size_t>(batch) * padded_rows;
        if (tl_pad_out.size() < pad_elems) tl_pad_out.resize(pad_elems);

        eval_polar_zero1_rows_3x8(
            entry.polar1, r_begin, r_end, tl_xu8.data(), batch, cols,
            entry.weight_scale, tl_scales.data(),
            nullptr, padded_rows, tl_pad_out.data(), padded_rows, &barrier_acc);

        if (r_begin < copy_end) {
            const std::size_t row_count = static_cast<std::size_t>(copy_end - r_begin);
            for (uint32_t b = 0u; b < batch; ++b) {
                const float* src_row =
                    tl_pad_out.data() + static_cast<std::size_t>(b) * padded_rows + r_begin;
                float* dst_row =
                    dst_f32 + static_cast<std::size_t>(b) * rows + r_begin;
                std::memcpy(dst_row, src_row, row_count * sizeof(float));
            }
        }
    }

    (void)compiler_barrier_u64(barrier_acc);

    if (ith == 0) {
        st.intercepted_calls.fetch_add(1u, std::memory_order_relaxed);
        const uint64_t ops = 2ULL * static_cast<uint64_t>(batch) * rows * cols;
        st.zvd_ops_done.fetch_add(ops, std::memory_order_relaxed);
    }
    return true;
}

} // namespace zvd_llama_duel

extern "C" int zvd_llama_try_mul_mat(const struct ggml_tensor* src0,
                                       const struct ggml_tensor* src1,
                                       struct ggml_tensor* dst,
                                       int ith,
                                       int nth) {
    return zvd_llama_duel::try_compute_zvd_mul_mat(src0, src1, dst, ith, nth) ? 1 : 0;
}
// === END OF SECTION 2 ===
// ============================================================================
// SECTION 3: 64 ZVD-AGENTS SWARM DUEL HARNESS & ENTRYPOINT
// Project          : ZVD-120D + LLAMA.CPP vs STOCK LLAMA.CPP
// File             : 13.12_zvd_llama_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace {

inline constexpr double kGateMinCosineDense  = 0.990;
inline constexpr double kGateSpeedupDense    = 1.05;
inline constexpr double kGateEnergySaveDense = 5.0;

inline constexpr double kXeonCorePowerWatts = 15.0;
inline constexpr double kDramJoulesPerByte  = 64.0e-12;

inline double compute_physical_work_joules(uint32_t cores,
                                             double elapsed_sec,
                                             uint64_t dram_bytes_read) noexcept {
    const double c = (cores > 0u) ? static_cast<double>(cores) : 1.0;
    const double t = (elapsed_sec > 0.0) ? elapsed_sec : 0.0;
    return c * kXeonCorePowerWatts * t +
           kDramJoulesPerByte * static_cast<double>(dram_bytes_read);
}

inline std::string detect_cpu_model_short() {
    std::ifstream cpuinfo("/proc/cpuinfo");
    if (!cpuinfo.is_open()) {
        return "unknown CPU";
    }

    std::string line;
    std::string raw;
    while (std::getline(cpuinfo, line)) {
        if (line.rfind("model name", 0) == 0) {
            const std::size_t colon = line.find(':');
            if (colon != std::string::npos) {
                raw = line.substr(colon + 1);
                break;
            }
        }
    }

    if (raw.empty()) {
        return "unknown CPU";
    }

    auto strip_token = [](std::string& s, const char* tok) {
        const std::string t(tok);
        std::size_t pos = 0;
        while ((pos = s.find(t, pos)) != std::string::npos) {
            s.erase(pos, t.size());
        }
    };
    strip_token(raw, "(R)");
    strip_token(raw, "(TM)");
    strip_token(raw, "Processor");
    strip_token(raw, "CPU");

    const std::size_t at_pos = raw.find(" @ ");
    if (at_pos != std::string::npos) {
        raw.erase(at_pos);
    }

    std::string compact;
    compact.reserve(raw.size());
    bool prev_space = true;
    for (unsigned char ch : raw) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            if (!prev_space) {
                compact.push_back(' ');
                prev_space = true;
            }
        } else {
            compact.push_back(static_cast<char>(ch));
            prev_space = false;
        }
    }
    while (!compact.empty() && compact.back() == ' ') {
        compact.pop_back();
    }

    static constexpr std::size_t kMaxCpuChars = 36u;
    if (compact.size() > kMaxCpuChars) {
        compact.resize(kMaxCpuChars);
        while (!compact.empty() && compact.back() == ' ') {
            compact.pop_back();
        }
    }
    return compact.empty() ? std::string("unknown CPU") : compact;
}

inline void fill_parallel_batch(llama_batch_ext* batch,
                                uint32_t agents,
                                llama_pos pos,
                                llama_token tok) noexcept {
    llama_batch_ext_clear(batch);
    for (uint32_t a = 0u; a < agents; ++a) {
        const int32_t idx = llama_batch_ext_add_token(
            batch, static_cast<llama_seq_id>(a), tok);
        if (idx >= 0) {
            llama_batch_ext_set_pos(batch, idx, &pos);
            llama_batch_ext_set_output_logits(batch, idx, a == 0u);
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    using namespace zvd_llama_duel;

    const char* model_path = (argc >= 2 && argv[1] != nullptr) ? argv[1] : "model.gguf";
    const uint32_t n_threads = static_cast<uint32_t>(std::max(1, get_bench_threads()));
    const uint32_t physical_cores = n_threads;
    const uint32_t zvd_agents =
        read_env_u32("DUEL_SWARM_AGENTS", kDefaultSwarmAgents, 1u, 256u);
    const uint32_t gen_tokens =
        read_env_u32("DUEL_GEN_TOKENS", kDefaultGenTokens, 1u, 4096u);

    llama_backend_init();

    llama_model_params mparams = llama_model_default_params();
    mparams.n_gpu_layers = 0;

    llama_model* model = llama_model_load_from_file(model_path, mparams);
    if (model == nullptr) {
        std::fprintf(stderr, "[ERR] Failed to load GGUF model: %s\n", model_path);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }

    auto& bank_state = global_bank_state();
    bank_state.hook_active.store(false, std::memory_order_release);
        if (!pack_llama_model_to_polar_zero1(model_path, bank_state)) {
        std::fprintf(stderr, "[ERR] Failed to pack GGUF weights into PolarZero1.\n");
        llama_model_free(model);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }

    const llama_vocab* vocab = llama_model_get_vocab(model);
    const uint32_t n_vocab =
        (vocab != nullptr) ? static_cast<uint32_t>(llama_vocab_n_tokens(vocab)) : 0u;
    const llama_token bos_tok =
        (vocab != nullptr) ? llama_vocab_bos(vocab) : 1;
    const llama_token safe_tok = (bos_tok >= 0) ? bos_tok : 1;

    llama_context_params cparams = llama_context_default_params();
    cparams.n_ctx = zvd_agents * (gen_tokens + 16u);
    cparams.n_batch = zvd_agents;
    cparams.n_ubatch = zvd_agents;
    cparams.n_threads = static_cast<int32_t>(n_threads);
    cparams.n_threads_batch = static_cast<int32_t>(n_threads);

    std::vector<float> logits_stock(n_vocab, 0.0f);
    std::vector<float> logits_zvd(n_vocab, 0.0f);

    // [A] Stock llama.cpp run
    bank_state.hook_active.store(false, std::memory_order_release);
    llama_context* ctx_stock = llama_init_from_model(model, cparams);
    if (ctx_stock == nullptr) {
        std::fprintf(stderr, "[ERR] Failed to create stock llama_context.\n");
        llama_model_free(model);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }

    llama_batch_ext* batch_stock = llama_batch_ext_init(ctx_stock);
    if (batch_stock == nullptr) {
        std::fprintf(stderr, "[ERR] Failed to create stock llama_batch_ext.\n");
        llama_free(ctx_stock);
        llama_model_free(model);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }

    fill_parallel_batch(batch_stock, zvd_agents, 0, safe_tok);
    if (llama_process(ctx_stock, LLAMA_PROCESS_TYPE_DECODE, batch_stock) != 0) {
        std::fprintf(stderr, "[ERR] Stock warmup llama_process failed.\n");
        llama_batch_ext_free(batch_stock);
        llama_free(ctx_stock);
        llama_model_free(model);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }
    if (const float* l_stock = llama_get_logits_ith(ctx_stock, 0); l_stock != nullptr && n_vocab > 0u) {
        std::memcpy(logits_stock.data(), l_stock, n_vocab * sizeof(float));
    }

    const auto t0_stock = std::chrono::steady_clock::now();
    for (uint32_t step = 0u; step < gen_tokens; ++step) {
        fill_parallel_batch(batch_stock, zvd_agents, static_cast<llama_pos>(step + 1u), safe_tok);
        if (llama_process(ctx_stock, LLAMA_PROCESS_TYPE_DECODE, batch_stock) != 0) {
            std::fprintf(stderr, "[ERR] Stock step %u failed.\n", step);
            llama_batch_ext_free(batch_stock);
            llama_free(ctx_stock);
            llama_model_free(model);
            llama_backend_free();
            std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
            return 1;
        }
    }
    const auto t1_stock = std::chrono::steady_clock::now();
    const uint64_t stock_sink = static_cast<uint64_t>(
        std::bit_cast<uint32_t>(logits_stock.empty() ? 0.0f : logits_stock[0]));
    (void)compiler_barrier_u64(stock_sink);
    llama_batch_ext_free(batch_stock);
    llama_free(ctx_stock);

    // [B] ZVD-120D + llama.cpp run
    bank_state.hook_active.store(true, std::memory_order_release);
    llama_context* ctx_zvd = llama_init_from_model(model, cparams);
    if (ctx_zvd == nullptr) {
        std::fprintf(stderr, "[ERR] Failed to create ZVD llama_context.\n");
        llama_model_free(model);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }

    llama_batch_ext* batch_zvd = llama_batch_ext_init(ctx_zvd);
    if (batch_zvd == nullptr) {
        std::fprintf(stderr, "[ERR] Failed to create ZVD llama_batch_ext.\n");
        bank_state.hook_active.store(false, std::memory_order_release);
        llama_free(ctx_zvd);
        llama_model_free(model);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }

    fill_parallel_batch(batch_zvd, zvd_agents, 0, safe_tok);
    if (llama_process(ctx_zvd, LLAMA_PROCESS_TYPE_DECODE, batch_zvd) != 0) {
        std::fprintf(stderr, "[ERR] ZVD warmup llama_process failed.\n");
        bank_state.hook_active.store(false, std::memory_order_release);
        llama_batch_ext_free(batch_zvd);
        llama_free(ctx_zvd);
        llama_model_free(model);
        llama_backend_free();
        std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
        return 1;
    }
    if (const float* l_zvd = llama_get_logits_ith(ctx_zvd, 0); l_zvd != nullptr && n_vocab > 0u) {
        std::memcpy(logits_zvd.data(), l_zvd, n_vocab * sizeof(float));
    }

    bank_state.zvd_ops_done.store(0u, std::memory_order_relaxed);
    bank_state.intercepted_calls.store(0u, std::memory_order_relaxed);

    const auto t0_zvd = std::chrono::steady_clock::now();
    for (uint32_t step = 0u; step < gen_tokens; ++step) {
        fill_parallel_batch(batch_zvd, zvd_agents, static_cast<llama_pos>(step + 1u), safe_tok);
        if (llama_process(ctx_zvd, LLAMA_PROCESS_TYPE_DECODE, batch_zvd) != 0) {
            std::fprintf(stderr, "[ERR] ZVD step %u failed.\n", step);
            bank_state.hook_active.store(false, std::memory_order_release);
            llama_batch_ext_free(batch_zvd);
            llama_free(ctx_zvd);
            llama_model_free(model);
            llama_backend_free();
            std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=0\n");
            return 1;
        }
    }
    const auto t1_zvd = std::chrono::steady_clock::now();
    bank_state.hook_active.store(false, std::memory_order_release);

    const uint64_t zvd_sink = static_cast<uint64_t>(
        std::bit_cast<uint32_t>(logits_zvd.empty() ? 0.0f : logits_zvd[0]));
    (void)compiler_barrier_u64(zvd_sink);
    llama_batch_ext_free(batch_zvd);
    llama_free(ctx_zvd);
    llama_model_free(model);
    llama_backend_free();

    const CosineAuditResult cos_audit = audit_logits_cosine_similarity(
        logits_stock.data(), logits_zvd.data(), n_vocab, kGateMinCosineDense);

    const double dt_stock = std::chrono::duration<double>(t1_stock - t0_stock).count();
    const double dt_zvd = std::chrono::duration<double>(t1_zvd - t0_zvd).count();

    const uint64_t total_tokens = static_cast<uint64_t>(zvd_agents) * gen_tokens;
    const uint64_t total_ops_u64 = bank_state.zvd_ops_done.load(std::memory_order_acquire);
    const double total_ops = static_cast<double>(total_ops_u64);

    const double gops_zvd = (dt_zvd > 0.0) ? (total_ops / dt_zvd / 1e9) : 0.0;
    const double gops_stock = (dt_stock > 0.0) ? (total_ops / dt_stock / 1e9) : 0.0;

    const double cores_d = (physical_cores > 0u) ? static_cast<double>(physical_cores) : 1.0;
    const double gops_zvd_core = gops_zvd / cores_d;
    const double gops_stock_core = gops_stock / cores_d;

    const double tps_zvd = (dt_zvd > 0.0) ? (static_cast<double>(total_tokens) / dt_zvd) : 0.0;
    const double tps_stock = (dt_stock > 0.0) ? (static_cast<double>(total_tokens) / dt_stock) : 0.0;
    const double speedup = (dt_zvd > 0.0) ? (dt_stock / dt_zvd) : 0.0;

    const uint64_t stock_bytes_total =
        static_cast<uint64_t>(gen_tokens) * bank_state.dram_traffic.stock_gguf_bytes;
    const uint64_t zvd_bytes_total =
        static_cast<uint64_t>(gen_tokens) * bank_state.dram_traffic.zvd_polar_bytes;

    const double work_stock_j =
        compute_physical_work_joules(physical_cores, dt_stock, stock_bytes_total);
    const double work_zvd_j =
        compute_physical_work_joules(physical_cores, dt_zvd, zvd_bytes_total);

    const double mj_per_tok_stock =
        (total_tokens > 0u) ? ((work_stock_j * 1e3) / static_cast<double>(total_tokens)) : 0.0;
    const double mj_per_tok_zvd =
        (total_tokens > 0u) ? ((work_zvd_j * 1e3) / static_cast<double>(total_tokens)) : 0.0;

    const double saved_j = work_stock_j - work_zvd_j;
    const double saved_mj_tok = mj_per_tok_stock - mj_per_tok_zvd;
    const double energy_save_pct =
        (work_stock_j > 0.0) ? ((saved_j / work_stock_j) * 100.0) : 0.0;

    const double mem_ratio = (bank_state.dram_traffic.zvd_polar_bytes > 0u)
        ? (static_cast<double>(bank_state.dram_traffic.stock_gguf_bytes) /
           static_cast<double>(bank_state.dram_traffic.zvd_polar_bytes))
        : 0.0;

    const uint64_t calls = bank_state.intercepted_calls.load(std::memory_order_acquire);
    const bool gates_ok =
        cos_audit.ok &&
        (calls > 0u) &&
        (mem_ratio > 1.0) &&
        (speedup >= kGateSpeedupDense) &&
        (energy_save_pct >= kGateEnergySaveDense);

    const char* status_str = gates_ok ? "PASS" : "FAIL";
    const std::string cpu_short = detect_cpu_model_short();

    std::printf("=== ZVD-120D + LLAMA vs STOCK LLAMA (%uC/%uT) ===\n",
                physical_cores, n_threads);
    std::printf("CPU  : %s\n", cpu_short.c_str());
    std::printf("Task : %u agents x %u steps (%u mat, calls=%llu)\n",
                zvd_agents, gen_tokens, bank_state.matrices_packed,
                static_cast<unsigned long long>(calls));
    std::printf("Qual : cos=%.4f | mem=%.2fx | %s\n",
                cos_audit.cosine, mem_ratio, status_str);
    std::printf("Speed  : \033[1;31m%6.1f GOPS\033[0m | %5.1f GOPS\n",
                gops_zvd, gops_stock);
    std::printf("1-Core : \033[1;31m%6.1f GOPS\033[0m | %5.1f GOPS\n",
                gops_zvd_core, gops_stock_core);
    std::printf("Tokens : \033[1;31m%4.0f tok/s\033[0m  | %4.0f tok/s\n",
                tps_zvd, tps_stock);
    std::printf("Work   : \033[1;31m%6.1f J\033[0m    | %6.1f J\n",
                work_zvd_j, work_stock_j);
    std::printf("Cost   : \033[1;31m%5.1f mJ/t\033[0m  | %5.1f mJ/t\n",
                mj_per_tok_zvd, mj_per_tok_stock);
    std::printf("GAIN   : \033[1;31m%.2fx faster | %+.1f%% energy\033[0m\n",
                speedup, -energy_save_pct);
    std::printf("SAVED  : \033[1;31m%.1f J  ( %.1f mJ/tok )\033[0m\n",
                saved_j, saved_mj_tok);
    std::printf("ALL_ZVD_LLAMA_DUEL_PASSED=%d\n", gates_ok ? 1 : 0);
    return gates_ok ? 0 : 1;
}
// === END OF SECTION 3 ===
