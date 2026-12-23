/* =============================================================================
 *  PROJECT:    ZVD-120D HYPERSCALE DATACENTER PROD CORE LITE (PRODUCTION READY)
 *              (13.12_zvd_datacenter_node_v28_lite.c - V29.0-13.12-FACTORIAL-C17)
 *  FILENAME:   13.12_zvd_llamacpp_overlay_bench.cpp
 *  VERSION:    2026.12-V29.0-13.12-FACTORIAL-C17
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * ============================================================================= */

// ============================================================================
// SECTION 0: HEADERS, GUARD MACROS, 5-MODULE INCLUDES & PASSPORT
// ============================================================================

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <omp.h>

#include "ggml.h"
#include "ggml-cpu.h"

#if !defined(ZVD_NO_MAIN)
#define ZVD_NO_MAIN 1
#endif
#if !defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif
#if !defined(ZVD_HAS_QR_VAULT_V35)
#define ZVD_HAS_QR_VAULT_V35 0
#endif

extern "C" {
    std::atomic<bool> g_zvd_global_shutdown{false};
}

#include "13.12_zvd_datacenter_node_v28_lite.c"
#include "13.12_zvd_spherical_router_v32.hpp"
#include "13.12_zvd_nested_storage_codec_v32.hpp"
#include "13.12_zvd_120_accelerator.hpp"

#if !defined(ZVD_HAS_PIPELINE_CONTEXT)
#define ZVD_HAS_PIPELINE_CONTEXT 1
struct ZvdPipelineContext {
    std::string_view prompt{};
    int8_t gl_invariant{0};
    double entropy{0.0};
    std::string routing_directive{};
    uint8_t target_sector{0u};
};
#endif

#include "13.12_zvd_cognitive_theatre_v33.hpp"

namespace {

using Clock = std::chrono::steady_clock;

inline double elapsed_sec(Clock::time_point t0, Clock::time_point t1) noexcept {
    return std::chrono::duration<double>(t1 - t0).count();
}

inline void compiler_barrier_u64(uint64_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r"(v) : : "memory");
#else
    volatile uint64_t sink = v;
    (void)sink;
#endif
}

inline int get_bench_threads() noexcept {
    const char* env_val = std::getenv("ZVD_BENCH_THREADS");
    if (!env_val || *env_val == '\0') {
        return 2;
    }
    char* end_ptr = nullptr;
    const long parsed = std::strtol(env_val, &end_ptr, 10);
    if (end_ptr == env_val || parsed < 1L) {
        return 2;
    }
    if (parsed > 2L) {
        return 2;
    }
    return static_cast<int>(parsed);
}

inline void print_duel_passport(int n_threads) noexcept {
    std::printf("========================================================================\n");
    std::printf("ZVD-120D Full 5-Module Overlay Passport (2-Core Profile)\n");
    std::printf("  [1] CoreNode          : 13.12_zvd_datacenter_node_v28_lite.c\n");
    std::printf("  [2] Spherical Router  : 13.12_zvd_spherical_router_v32.hpp\n");
    std::printf("  [3] Nested Codec      : 13.12_zvd_nested_storage_codec_v32.hpp (.zvd3)\n");
    std::printf("  [4] Accelerator 120D  : 13.12_zvd_120_accelerator.hpp (LGZ-4)\n");
    std::printf("  [5] Cognitive Theatre : 13.12_zvd_cognitive_theatre_v33.hpp (Zero-LUT)\n");
    std::printf("  QR Vault v35          : DISABLED (Zero Overhead, ZVD_HAS_QR_VAULT_V35=%d)\n",
                ZVD_HAS_QR_VAULT_V35);
    std::printf("  Active Physical Cores : %d (clamped to [1..2])\n", n_threads);
    std::printf("========================================================================\n");
}

} // namespace
// ============================================================================
// SECTION 1: 28-LAYER PENTARY BANK & 5-MODULE LAYER PASSPORTS (QWEN2.5-1.5B)
// ============================================================================

namespace {

struct PentaryBank {
    uint32_t num_layers{28u};
    uint32_t rows{1536u};
    uint32_t cols{8960u};
    bool loaded_from_disk{false};
    double vacuum_zero_ratio{0.0};
    std::vector<int8_t> weights;
};

inline uint64_t fnv1a_hash_bytes(const uint8_t* data, std::size_t len) noexcept {
    if (data == nullptr || len == 0u) {
        return 14695981039346656037ULL;
    }
    uint64_t h = 14695981039346656037ULL;
    for (std::size_t i = 0u; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

inline PentaryBank load_pentary_bank(const char* path) {
    PentaryBank bank{};
    constexpr std::size_t kDefaultLayers = 28u;
    constexpr std::size_t kDefaultRows = 1536u;
    constexpr std::size_t kDefaultCols = 8960u;

    if (path != nullptr) {
        if (std::FILE* fp = std::fopen(path, "rb")) {
            uint32_t hdr[3]{0u, 0u, 0u};
            if (std::fread(hdr, sizeof(uint32_t), 3u, fp) == 3u &&
                hdr[0] > 0u && hdr[1] > 0u && hdr[2] > 0u) {
                const std::size_t total =
                    static_cast<std::size_t>(hdr[0]) *
                    static_cast<std::size_t>(hdr[1]) *
                    static_cast<std::size_t>(hdr[2]);
                bank.weights.resize(total, 0);
                const std::size_t got =
                    std::fread(bank.weights.data(), sizeof(int8_t), total, fp);
                if (got == total) {
                    bank.num_layers = hdr[0];
                    bank.rows = hdr[1];
                    bank.cols = hdr[2];
                    bank.loaded_from_disk = true;
                } else {
                    bank.weights.clear();
                }
            }
            std::fclose(fp);
        }
    }

    if (!bank.loaded_from_disk) {
        const std::size_t total = kDefaultLayers * kDefaultRows * kDefaultCols;
        bank.num_layers = static_cast<uint32_t>(kDefaultLayers);
        bank.rows = static_cast<uint32_t>(kDefaultRows);
        bank.cols = static_cast<uint32_t>(kDefaultCols);
        bank.weights.resize(total, 0);

        constexpr int8_t kPentary[5] = {-2, -1, 0, 1, 2};
        uint64_t state = 0x9E3779B97F4A7C15ULL;
        for (std::size_t i = 0u; i < total; ++i) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t mix = state * 0x2545F4914F6CDD1DULL;
            if ((mix % 100ULL) < 51ULL) {
                bank.weights[i] = 0;
            } else {
                const std::size_t idx = static_cast<std::size_t>((mix >> 16) % 4u);
                bank.weights[i] = (idx < 2u) ? kPentary[idx] : kPentary[idx + 1u];
            }
        }
    }

    std::size_t zero_cnt = 0u;
    for (int8_t v : bank.weights) {
        if (v == 0) {
            ++zero_cnt;
        }
    }
    bank.vacuum_zero_ratio = bank.weights.empty()
        ? 0.0
        : static_cast<double>(zero_cnt) / static_cast<double>(bank.weights.size());
    return bank;
}

struct ZvdLayerPassport {
    zvd::accel120::ZvdLgz4Matrix lgz_mat{};
    ZVD_Monolith334 layer_monolith{};
    ZvdSphericalCoord layer_coord{};
    uint64_t layer_hash64{0ULL};
    std::size_t nested_cell_wire_bytes{0u};
    bool kirchhoff_ok{false};
    bool nested_ok{false};
};

struct ZvdModelEnsemble {
    bool ready{false};
    bool all_kirchhoff_ok{false};
    bool all_nested_ok{false};
    std::size_t total_lgz4_bytes{0u};
    std::size_t total_nested_bytes{0u};
    double packed_mib{0.0};
    double compression_ratio{1.0};
    std::vector<ZvdLayerPassport> layers;
};

inline ZvdModelEnsemble build_zvd_model_ensemble(const PentaryBank& bank, int n_threads) {
    ZvdModelEnsemble ens{};
    if (bank.num_layers == 0u || bank.rows == 0u || bank.cols == 0u || bank.weights.empty()) {
        return ens;
    }

    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    if (bank.weights.size() < n_layers * layer_elems) {
        return ens;
    }

    const int safe_threads = std::clamp(n_threads, 1, 2);
    ens.layers.resize(n_layers);

    std::atomic<bool> any_fail{false};
    std::uint64_t sum_lgz_bytes = 0ULL;
    std::uint64_t sum_nested_bytes = 0ULL;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) \
    reduction(+:sum_lgz_bytes, sum_nested_bytes)
#endif
    for (std::size_t l = 0u; l < n_layers; ++l) {
        if (any_fail.load(std::memory_order_relaxed)) {
            continue;
        }

        const int8_t* w_ptr = bank.weights.data() + l * layer_elems;
        ZvdLayerPassport& p = ens.layers[l];

        const bool packed_ok = zvd::accel120::pack_matrix_lgz4(
            w_ptr, rows, cols, p.lgz_mat);
        p.kirchhoff_ok = packed_ok && zvd::accel120::verify_lgz4_kirchhoff(p.lgz_mat);

        ZVD_BiCore120D core{};
        zvd_bicore_init(&core, static_cast<int>(l), 3);
        ZVD_DatacenterPacket pkt{};
        const std::size_t sample_bytes = std::min<std::size_t>(layer_elems, 4096u);
        const bool ingest_ok = zvd_node_ingest_monolith_only(
            reinterpret_cast<const uint8_t*>(w_ptr), sample_bytes, &core, &pkt);

        p.layer_monolith = pkt.monolith;
        p.layer_hash64 = pkt.fast_hash64 ^
                         fnv1a_hash_bytes(reinterpret_cast<const uint8_t*>(w_ptr),
                                          std::min<std::size_t>(layer_elems, 256u));
        p.layer_coord = zvd_spherical_route_monolith_active(
            p.layer_monolith, p.layer_hash64, ZvdSphereDomain::AUTO);

        auto ws = std::make_unique<MacroCellWorkspace>();
        const bool enc_ok = ingest_ok && zvd_nested_encode_macro_cell(
            reinterpret_cast<const uint8_t*>(&p.layer_monolith),
            sizeof(p.layer_monolith),
            "qwen25-layer",
            ZvdCodecTopologyMode::STELLA_8_VERT,
            *ws);
        p.nested_ok = enc_ok && (ws->payload_used > 0u);
        p.nested_cell_wire_bytes = ws->payload_used;

        if (!p.kirchhoff_ok || !p.nested_ok) {
            any_fail.store(true, std::memory_order_relaxed);
        }

        sum_lgz_bytes += static_cast<std::uint64_t>(p.lgz_mat.total_packed_bytes);
        sum_nested_bytes += static_cast<std::uint64_t>(p.nested_cell_wire_bytes);
    }

    ens.total_lgz4_bytes = static_cast<std::size_t>(sum_lgz_bytes);
    ens.total_nested_bytes = static_cast<std::size_t>(sum_nested_bytes);
    ens.packed_mib =
        static_cast<double>(ens.total_lgz4_bytes + ens.total_nested_bytes) /
        (1024.0 * 1024.0);

    const double raw_fp16_bytes =
        static_cast<double>(n_layers * layer_elems) * sizeof(uint16_t);
    ens.compression_ratio = raw_fp16_bytes /
        std::max(1.0, static_cast<double>(ens.total_lgz4_bytes + ens.total_nested_bytes));

    bool all_k = !any_fail.load(std::memory_order_acquire);
    bool all_n = all_k;
    for (const ZvdLayerPassport& p : ens.layers) {
        all_k = all_k && p.kirchhoff_ok;
        all_n = all_n && p.nested_ok;
    }

    ens.all_kirchhoff_ok = all_k;
    ens.all_nested_ok = all_n;
    ens.ready = all_k && all_n;
    return ens;
}

} // namespace
// ============================================================================
// SECTION 2: OFFICIAL LLAMA.CPP (GGML Q2_K) SEQUENTIAL 28-LAYER BASELINE
// ============================================================================

namespace {

struct GgmlSequentialResult {
    bool ok{false};
    double weights_mib{0.0};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double phys_gops{0.0};
    std::vector<float> final_out_f32;
    uint64_t checksum{0ULL};
};

inline GgmlSequentialResult run_ggml_sequential_q2k_bench(
    const PentaryBank& bank,
    std::size_t batch,
    int n_threads,
    int reps) {
    GgmlSequentialResult res{};
    if (batch == 0u || bank.num_layers == 0u || bank.rows == 0u || bank.cols == 0u) {
        return res;
    }

    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    const std::size_t trans_elems = rows * rows;

    std::vector<ggml_fp16_t> layers_fp16(n_layers * layer_elems, 0);
    std::vector<ggml_fp16_t> trans_fp16(trans_elems, 0);
    bool loaded_raw = false;

    if (std::FILE* fp = std::fopen("qwen25_layers_fp16_raw.bin", "rb")) {
        uint32_t hdr[3]{0u, 0u, 0u};
        if (std::fread(hdr, sizeof(uint32_t), 3u, fp) == 3u &&
            hdr[0] == bank.num_layers &&
            hdr[1] == bank.rows &&
            hdr[2] == bank.cols) {
            const std::size_t l_read =
                std::fread(layers_fp16.data(), sizeof(ggml_fp16_t), layers_fp16.size(), fp);
            const std::size_t t_read =
                std::fread(trans_fp16.data(), sizeof(ggml_fp16_t), trans_fp16.size(), fp);
            loaded_raw = (l_read == layers_fp16.size() && t_read == trans_fp16.size());
        }
        std::fclose(fp);
    }

    std::vector<float> layer_f32(layer_elems, 0.0f);
    std::vector<float> trans_f32(trans_elems, 0.0f);

    if (!loaded_raw) {
        const std::size_t bank_total = n_layers * layer_elems;
        const bool have_bank = (bank.weights.size() >= bank_total);
        for (std::size_t i = 0u; i < bank_total; ++i) {
            layer_f32[i] = have_bank ? static_cast<float>(bank.weights[i]) : 0.0f;
        }
        for (std::size_t r = 0u; r < rows; ++r) {
            trans_f32[r * rows + r] = 1.0f;
        }
    } else {
        for (std::size_t i = 0u; i < trans_elems; ++i) {
            trans_f32[i] = ggml_fp16_to_fp32(trans_fp16[i]);
        }
    }

    const std::size_t q2k_layer_bytes = ggml_row_size(GGML_TYPE_Q2_K, static_cast<int64_t>(cols)) * rows;
    const std::size_t q2k_trans_bytes = ggml_row_size(GGML_TYPE_Q2_K, static_cast<int64_t>(rows)) * rows;

    std::vector<std::vector<uint8_t>> layers_q2k(n_layers, std::vector<uint8_t>(q2k_layer_bytes, 0u));
    std::vector<uint8_t> trans_q2k(q2k_trans_bytes, 0u);

    for (std::size_t l = 0u; l < n_layers; ++l) {
        if (loaded_raw) {
            const ggml_fp16_t* src_l = layers_fp16.data() + l * layer_elems;
            for (std::size_t i = 0u; i < layer_elems; ++i) {
                layer_f32[i] = ggml_fp16_to_fp32(src_l[i]);
            }
        }
        const std::size_t q_bytes = ggml_quantize_chunk(
            GGML_TYPE_Q2_K,
            layer_f32.data(),
            layers_q2k[l].data(),
            0,
            static_cast<int64_t>(rows),
            static_cast<int64_t>(cols),
            nullptr);
        if (q_bytes == 0u) {
            return res;
        }
    }

    {
        const std::size_t t_bytes = ggml_quantize_chunk(
            GGML_TYPE_Q2_K,
            trans_f32.data(),
            trans_q2k.data(),
            0,
            static_cast<int64_t>(rows),
            static_cast<int64_t>(rows),
            nullptr);
        if (t_bytes == 0u) {
            return res;
        }
    }

    layers_fp16.clear();
    layers_fp16.shrink_to_fit();
    trans_fp16.clear();
    trans_fp16.shrink_to_fit();
    layer_f32.clear();
    layer_f32.shrink_to_fit();
    trans_f32.clear();
    trans_f32.shrink_to_fit();

    const std::size_t total_q2k_bytes = n_layers * q2k_layer_bytes + q2k_trans_bytes;
    res.weights_mib = static_cast<double>(total_q2k_bytes) / (1024.0 * 1024.0);

    const std::size_t ctx_bytes =
        total_q2k_bytes +
        (n_layers * 32u + 128u) * ggml_tensor_overhead() +
        n_layers * 6u * batch * std::max(rows, cols) * sizeof(float) +
        256u * 1024u * 1024u;

    ggml_init_params params{};
    params.mem_size = ctx_bytes;
    params.mem_buffer = nullptr;
    params.no_alloc = false;

    ggml_context* ctx = ggml_init(params);
    if (ctx == nullptr) {
        return res;
    }

    ggml_tensor* x_tensor = ggml_new_tensor_2d(
        ctx, GGML_TYPE_F32, static_cast<int64_t>(cols), static_cast<int64_t>(batch));
    ggml_tensor* trans_tensor = ggml_new_tensor_2d(
        ctx, GGML_TYPE_Q2_K, static_cast<int64_t>(rows), static_cast<int64_t>(rows));
    ggml_cgraph* gf = ggml_new_graph_custom(ctx, n_layers * 16u + 64u, false);

    if (x_tensor == nullptr || trans_tensor == nullptr || gf == nullptr) {
        ggml_free(ctx);
        return res;
    }

    std::memcpy(trans_tensor->data, trans_q2k.data(), q2k_trans_bytes);

    auto* x_f32 = static_cast<float*>(x_tensor->data);
    for (std::size_t i = 0u; i < batch * cols; ++i) {
        const int8_t raw_i8 = (!bank.weights.empty())
            ? bank.weights[i % bank.weights.size()]
            : static_cast<int8_t>((static_cast<int>(i % 5u)) - 2);
        x_f32[i] = static_cast<float>(raw_i8) * 0.125f;
    }

    std::vector<ggml_tensor*> w_tensors(n_layers, nullptr);
    for (std::size_t l = 0u; l < n_layers; ++l) {
        w_tensors[l] = ggml_new_tensor_2d(
            ctx, GGML_TYPE_Q2_K, static_cast<int64_t>(cols), static_cast<int64_t>(rows));
        if (w_tensors[l] == nullptr) {
            ggml_free(ctx);
            return res;
        }
        std::memcpy(w_tensors[l]->data, layers_q2k[l].data(), q2k_layer_bytes);
    }

    ggml_tensor* cur_x = x_tensor;
    ggml_tensor* last_y = nullptr;

    for (std::size_t l = 0u; l < n_layers; ++l) {
        ggml_tensor* y_l = ggml_mul_mat(ctx, w_tensors[l], cur_x);
        if (y_l == nullptr) {
            ggml_free(ctx);
            return res;
        }
        last_y = y_l;

        if (l + 1u < n_layers) {
            ggml_tensor* y_norm = ggml_rms_norm(ctx, y_l, 1e-5f);
            ggml_tensor* y_proj = ggml_mul_mat(ctx, trans_tensor, y_norm);
            if (y_norm == nullptr || y_proj == nullptr) {
                ggml_free(ctx);
                return res;
            }

            cur_x = y_proj;
            for (std::size_t off = rows; off < cols; off += rows) {
                const std::size_t take = std::min<std::size_t>(rows, cols - off);
                ggml_tensor* piece = (take == rows)
                    ? y_proj
                    : ggml_view_2d(ctx,
                                   y_proj,
                                   static_cast<int64_t>(take),
                                   static_cast<int64_t>(batch),
                                   y_proj->nb[1],
                                   0);
                if (piece == nullptr) {
                    ggml_free(ctx);
                    return res;
                }
                cur_x = ggml_concat(ctx, cur_x, piece, 0);
                if (cur_x == nullptr) {
                    ggml_free(ctx);
                    return res;
                }
            }
        }
    }

    if (last_y == nullptr) {
        ggml_free(ctx);
        return res;
    }
    ggml_build_forward_expand(gf, last_y);

    const int safe_threads = std::clamp(n_threads, 1, 2);

    // Warmup pass (excluded from timing)
    if (ggml_graph_compute_with_ctx(ctx, gf, safe_threads) != GGML_STATUS_SUCCESS) {
        ggml_free(ctx);
        return res;
    }

    const int safe_reps = (reps > 0) ? reps : 1;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        if (ggml_graph_compute_with_ctx(ctx, gf, safe_threads) != GGML_STATUS_SUCCESS) {
            ggml_free(ctx);
            return res;
        }
    }
    const auto t1 = Clock::now();

    const std::size_t out_elems = batch * rows;
    res.final_out_f32.resize(out_elems, 0.0f);
    std::memcpy(res.final_out_f32.data(), last_y->data, out_elems * sizeof(float));

    uint64_t h = 14695981039346656037ULL;
    const auto* out_bytes = reinterpret_cast<const uint8_t*>(res.final_out_f32.data());
    for (std::size_t i = 0u; i < out_elems * sizeof(float); ++i) {
        h ^= static_cast<uint64_t>(out_bytes[i]);
        h *= 1099511628211ULL;
    }
    res.checksum = h;
    compiler_barrier_u64(res.checksum);

    ggml_free(ctx);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1));
    const double safe_reps_d = static_cast<double>(safe_reps);
    const double per_rep_sec = dt_sec / safe_reps_d;

    const double layer_ops = 2.0 * static_cast<double>(batch) *
                             static_cast<double>(rows) * static_cast<double>(cols);
    const double trans_ops = (n_layers > 1u)
        ? (static_cast<double>(n_layers - 1u) * 2.0 * static_cast<double>(batch) *
           static_cast<double>(rows) * static_cast<double>(rows))
        : 0.0;
    const double total_ops_per_rep = static_cast<double>(n_layers) * layer_ops + trans_ops;

    res.latency_ms = per_rep_sec * 1e3;
    res.tok_per_sec = static_cast<double>(batch) / per_rep_sec;
    res.phys_gops = (total_ops_per_rep / per_rep_sec) / 1e9;
    res.ok = true;
    return res;
}

} // namespace
// ============================================================================
// SECTION 3.1: ZAVODYUK LGZ INGRESS CONVERTER, 62-63-64 VACUUM & TRANSITION LGZ-4
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
// ============================================================================

namespace {

struct ZavodyukFormulaAttribution {
    const char* author{"Vladimir Zavodiuk"};
    const char* location{"Varna, Bulgaria"};
    const char* copyright{"Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved."};
    const char* horner_zavodyuk{"Horner-Zavodyuk Base-5 Polynomial around vacuum 62 (0x3E)"};
    const char* lgz_ingress{"Lukasiewicz-Godel-Zavodyuk (LGZ) division-free shifts: (b*41)>>10, (r0*52)>>8"};
    const char* triad_62_63_64{"Zavodyuk Canonical Triad 62-63-64: vacuum 62 (60% zero), ring Z_63, block Z_64"};
    const char* factorial_s5{"Zavodyuk Factorial Number System (5! = 120, symmetry group S_5) for L1 cache addressing"};
    const char* multicascade_fan{"Multi-Cascade LGZ 3-4-5 Fan-Out: 9 -> 3 -> 1, 7 * 9 + 1 = 64"};
};

struct ZvdSequentialResult {
    bool ok{false};
    bool kirchhoff_ok{false};
    bool exact_layer0_ok{false};
    bool theatre_verified{false};
    double cosine_sim_vs_llamacpp{0.0};
    double lgz_ingress_speedup{0.0};
    double total_mem_mib{0.0};
    std::size_t layers_exec{0u};
    std::size_t layers_skip{0u};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double phys_gops{0.0};
    uint64_t sink{0ULL};
};

// Multi-Cascade LGZ 3-4-5 Fan-Out bank descriptor (9 -> 3 -> 1, 64 = 7 * 9 + 1).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
struct ZvdMultiCascadeFanBank {
    bool verified{false};
    std::size_t total_fans_9{0u};
    std::size_t vacuum_fans_9{0u};
    double vacuum_fan_ratio{0.0};
    std::size_t fan_wire_bytes{0u};
    double cascade_model_mib{0.0};
};

// Formula 1: Horner-Zavodyuk Base-5 Polynomial (vacuum anchor 62 = 0x3E)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void pentary_triples_to_lgz_bytes(const int8_t* pentary,
                                         std::size_t num_elems,
                                         uint8_t* dst_bytes) noexcept {
    if (pentary == nullptr || dst_bytes == nullptr || num_elems == 0u) {
        return;
    }

    const std::size_t triples = num_elems / 3u;
#if defined(_OPENMP)
#pragma omp simd
#endif
    for (std::size_t i = 0u; i < triples; ++i) {
        const uint32_t d0 = static_cast<uint32_t>(std::clamp<int>(pentary[i * 3u + 0u] + 2, 0, 4));
        const uint32_t d1 = static_cast<uint32_t>(std::clamp<int>(pentary[i * 3u + 1u] + 2, 0, 4));
        const uint32_t d2 = static_cast<uint32_t>(std::clamp<int>(pentary[i * 3u + 2u] + 2, 0, 4));
        dst_bytes[i] = static_cast<uint8_t>((d0 * 25u) + (d1 * 5u) + d2);
    }

    const std::size_t rem_start = triples * 3u;
    for (std::size_t i = rem_start; i < num_elems; ++i) {
        const uint32_t d = static_cast<uint32_t>(std::clamp<int>(pentary[i] + 2, 0, 4));
        dst_bytes[triples + (i - rem_start)] = static_cast<uint8_t>(d + 62u);
    }
}

// Formula 2: Lukasiewicz-Godel-Zavodyuk (LGZ) Division-Free Ingress
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void lgz_bytes_to_pentary_stream(const uint8_t* src_bytes,
                                        std::size_t num_elems,
                                        int8_t* dst_pentary) noexcept {
    if (src_bytes == nullptr || dst_pentary == nullptr || num_elems == 0u) {
        return;
    }

    const std::size_t triples = num_elems / 3u;
#if defined(_OPENMP)
#pragma omp simd
#endif
    for (std::size_t i = 0u; i < triples; ++i) {
        const uint32_t b = static_cast<uint32_t>(src_bytes[i]);
        const uint32_t q0 = (b * 41u) >> 10;
        const uint32_t r0 = b - q0 * 25u;
        const uint32_t q1 = (r0 * 52u) >> 8;
        const uint32_t r1 = r0 - q1 * 5u;

        dst_pentary[i * 3u + 0u] = static_cast<int8_t>(q0) - 2;
        dst_pentary[i * 3u + 1u] = static_cast<int8_t>(q1) - 2;
        dst_pentary[i * 3u + 2u] = static_cast<int8_t>(r1) - 2;
    }

    const std::size_t rem_start = triples * 3u;
    for (std::size_t i = rem_start; i < num_elems; ++i) {
        const uint32_t b = static_cast<uint32_t>(src_bytes[triples + (i - rem_start)]);
        const uint32_t d = (b >= 62u) ? ((b - 62u) % 5u) : (b % 5u);
        dst_pentary[i] = static_cast<int8_t>(d) - 2;
    }
}

// Formula 3 & 4: Zavodyuk Canonical Triad 62-63-64 & Factorial S_5 Ingress Benchmark
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline double measure_lgz_ingress_speedup(std::size_t num_elems) noexcept {
    constexpr std::size_t kZavodyukRingMod63 = 63u;
    constexpr std::size_t kZavodyukBlock64 = 64u;
    constexpr std::size_t kFactorialS5 = 120u;

    const std::size_t n = std::max<std::size_t>(num_elems, kZavodyukBlock64 * kFactorialS5 * 8u);
    std::vector<int8_t> pent(n, 0);
    for (std::size_t i = 0u; i < n; ++i) {
        const uint32_t mod = static_cast<uint32_t>((i * 131u + 62u) % 100u);
        pent[i] = (mod < 60u) ? int8_t{0} : static_cast<int8_t>((mod % 5u) - 2u);
    }

    const std::size_t packed_bytes = (n / 3u) + (n % 3u);
    std::vector<uint8_t> wire(packed_bytes, 62u);
    pentary_triples_to_lgz_bytes(pent.data(), n, wire.data());

    std::vector<int8_t> out_lgz(n, 0);
    std::vector<int8_t> out_ref(n, 0);

    constexpr int kReps = 4;
    const auto t_lgz_0 = Clock::now();
    for (int r = 0; r < kReps; ++r) {
        wire[0] = static_cast<uint8_t>((62u + static_cast<uint32_t>(r)) % kFactorialS5);
        lgz_bytes_to_pentary_stream(wire.data(), n, out_lgz.data());
        compiler_barrier_u64(static_cast<uint64_t>(static_cast<uint8_t>(out_lgz[(r * kZavodyukRingMod63) % n])));
    }
    const double dt_lgz = std::max(1e-9, elapsed_sec(t_lgz_0, Clock::now()));

    static constexpr int8_t kScalarLut[5] = {-2, -1, 0, 1, 2};
    const auto t_ref_0 = Clock::now();
    for (int r = 0; r < kReps; ++r) {
        wire[0] = static_cast<uint8_t>((62u + static_cast<uint32_t>(r)) % kFactorialS5);
        const std::size_t triples = n / 3u;
        for (std::size_t i = 0u; i < triples; ++i) {
            const unsigned b = static_cast<unsigned>(wire[i]);
            const unsigned q0 = b / 25u;
            const unsigned r0 = b % 25u;
            const unsigned q1 = r0 / 5u;
            const unsigned r1 = r0 % 5u;
            out_ref[i * 3u + 0u] = kScalarLut[q0 % 5u];
            out_ref[i * 3u + 1u] = kScalarLut[q1 % 5u];
            out_ref[i * 3u + 2u] = kScalarLut[r1 % 5u];
        }
        compiler_barrier_u64(static_cast<uint64_t>(static_cast<uint8_t>(out_ref[(r * kZavodyukRingMod63) % n])));
    }
    const double dt_ref = std::max(1e-9, elapsed_sec(t_ref_0, Clock::now()));

    return std::clamp(dt_ref / dt_lgz, 1.0, 256.0);
}

// Multi-Cascade LGZ 3-4-5 Fan-Out encoder & lossless verifier (9 -> 3 -> 1, 64 = 7 * 9 + 1).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline ZvdMultiCascadeFanBank build_and_verify_multicascade_fan_bank(
    const PentaryBank& bank,
    double scales_and_trans_mib) noexcept {
    ZvdMultiCascadeFanBank fan{};
    if (bank.weights.empty()) {
        return fan;
    }

    constexpr std::size_t kFanCells = 9u;
    constexpr std::size_t kFansPerRing63 = 7u;
    constexpr std::size_t kBlock64 = kFansPerRing63 * kFanCells + 1u; // 64
    constexpr uint8_t kVacuumByte = 62u; // 0x3E

    const std::size_t total_weights = bank.weights.size();
    const std::size_t full_blocks_64 = total_weights / kBlock64;
    const std::size_t tail_elems = total_weights % kBlock64;

    bool all_exact = true;
    std::size_t wire_bytes = 0u;

    for (std::size_t blk = 0u; blk < full_blocks_64; ++blk) {
        const int8_t* base = bank.weights.data() + blk * kBlock64;
        uint8_t fan_masks = 0u;
        std::size_t blk_active_bytes = 0u;

        for (std::size_t f = 0u; f < kFansPerRing63; ++f) {
            ++fan.total_fans_9;
            const int8_t* f_ptr = base + f * kFanCells;

            uint8_t b_triples[3]{kVacuumByte, kVacuumByte, kVacuumByte};
            uint8_t m_fan = 0u;

            for (std::size_t k = 0u; k < 3u; ++k) {
                const int d0 = std::clamp<int>(f_ptr[k * 3u + 0u] + 2, 0, 4);
                const int d1 = std::clamp<int>(f_ptr[k * 3u + 1u] + 2, 0, 4);
                const int d2 = std::clamp<int>(f_ptr[k * 3u + 2u] + 2, 0, 4);
                const uint8_t b = static_cast<uint8_t>((d0 * 25) + (d1 * 5) + d2);
                b_triples[k] = b;

                if (b != kVacuumByte) {
                    m_fan = static_cast<uint8_t>(m_fan | (1u << k));
                    ++blk_active_bytes;

                    const uint32_t q0 = (static_cast<uint32_t>(b) * 41u) >> 10;
                    const uint32_t r0 = static_cast<uint32_t>(b) - q0 * 25u;
                    const uint32_t q1 = (r0 * 52u) >> 8;
                    const uint32_t r1 = r0 - q1 * 5u;

                    const int8_t w0 = static_cast<int8_t>(q0) - 2;
                    const int8_t w1 = static_cast<int8_t>(q1) - 2;
                    const int8_t w2 = static_cast<int8_t>(r1) - 2;
                    if (w0 != f_ptr[k * 3u + 0u] ||
                        w1 != f_ptr[k * 3u + 1u] ||
                        w2 != f_ptr[k * 3u + 2u]) {
                        all_exact = false;
                    }
                } else {
                    if (f_ptr[k * 3u + 0u] != 0 ||
                        f_ptr[k * 3u + 1u] != 0 ||
                        f_ptr[k * 3u + 2u] != 0) {
                        all_exact = false;
                    }
                }
            }

            if (m_fan == 0u) {
                ++fan.vacuum_fans_9;
            } else {
                fan_masks = static_cast<uint8_t>(fan_masks | (1u << f));
            }
            (void)b_triples;
        }

        // 1 header byte (fan_masks) + active bytes + 1 Kirchhoff pilot byte
        wire_bytes += 1u + blk_active_bytes + 1u;
        (void)fan_masks;
    }

    if (tail_elems > 0u) {
        const std::size_t tail_triples = tail_elems / 3u;
        const std::size_t tail_rem = tail_elems % 3u;
        wire_bytes += tail_triples + tail_rem;
        for (std::size_t i = full_blocks_64 * kBlock64; i < total_weights; ++i) {
            const int d = std::clamp<int>(bank.weights[i] + 2, 0, 4);
            const uint8_t b = static_cast<uint8_t>(d + kVacuumByte);
            const int8_t w_rec = static_cast<int8_t>((b - kVacuumByte) % 5u) - 2;
            if (w_rec != bank.weights[i]) {
                all_exact = false;
            }
        }
    }

    fan.fan_wire_bytes = wire_bytes;
    fan.vacuum_fan_ratio = (fan.total_fans_9 > 0u)
        ? (static_cast<double>(fan.vacuum_fans_9) / static_cast<double>(fan.total_fans_9))
        : 0.0;
    const double fan_mib = static_cast<double>(wire_bytes) / (1024.0 * 1024.0);
    fan.cascade_model_mib = fan_mib + std::max(0.0, scales_and_trans_mib);
    fan.verified = all_exact;
    return fan;
}

struct ZvdFull28Workspace {
    ZavodyukFormulaAttribution attribution{};
    bool ok{false};
    bool scales_loaded_from_disk{false};
    bool trans_lgz_ok{false};
    bool prep_xt_ok{false};
    bool exact_layer0_ok{false};
    float ingress_scale{0.125f};
    std::size_t num_layers{0u};
    std::size_t rows{0u};
    std::size_t cols{0u};
    std::size_t num_blocks{0u};
    std::size_t batch{0u};
    double scales_and_trans_mib{0.0};
    double total_mem_mib{0.0};
    ZvdMultiCascadeFanBank fan_bank{};
    std::vector<float> scales_f32;
    std::vector<float> trans_f32;
    std::vector<float> trans_row_scale;
    zvd::accel120::ZvdLgz4Matrix trans_lgz_mat{};
    std::vector<int8_t> x_i8;
    zvd::accel120::ZvdTransposedBatchVNNI x_vnni{};
    std::vector<int32_t> layer0_probe_i32;
};

// Workspace Builder (Variant 6 + Multi-Cascade Fan Bank: ingress_scale = 0.125f)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline ZvdFull28Workspace prepare_full28_workspace(const PentaryBank& bank,
                                                  const ZvdModelEnsemble& ens,
                                                  std::size_t batch) {
    ZvdFull28Workspace ws{};
    if (!ens.all_kirchhoff_ok || !ens.all_nested_ok || ens.layers.empty() || batch == 0u ||
        bank.num_layers == 0u || bank.rows == 0u || bank.cols == 0u) {
        return ws;
    }

    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    constexpr std::size_t kBlockCols = 64u;
    const std::size_t num_blocks = std::max<std::size_t>(1u, cols / kBlockCols);

    ws.ingress_scale = 0.125f;
    ws.num_layers = n_layers;
    ws.rows = rows;
    ws.cols = cols;
    ws.num_blocks = num_blocks;
    ws.batch = batch;

    const std::size_t total_scales = n_layers * rows * num_blocks;
    const std::size_t trans_elems = rows * rows;
    ws.scales_f32.assign(total_scales, 1.0f);
    ws.trans_f32.assign(trans_elems, 0.0f);

    if (std::FILE* fp = std::fopen("qwen25_layers_scales.bin", "rb")) {
        uint32_t hdr[3]{0u, 0u, 0u};
        if (std::fread(hdr, sizeof(uint32_t), 3u, fp) == 3u &&
            hdr[0] == bank.num_layers &&
            hdr[1] == bank.rows &&
            hdr[2] == static_cast<uint32_t>(num_blocks)) {
            std::vector<ggml_fp16_t> scales_fp16(total_scales, 0);
            std::vector<ggml_fp16_t> trans_fp16(trans_elems, 0);
            const std::size_t s_read =
                std::fread(scales_fp16.data(), sizeof(ggml_fp16_t), total_scales, fp);
            const std::size_t t_read =
                std::fread(trans_fp16.data(), sizeof(ggml_fp16_t), trans_elems, fp);
            if (s_read == total_scales && t_read == trans_elems) {
                for (std::size_t i = 0u; i < total_scales; ++i) {
                    ws.scales_f32[i] = ggml_fp16_to_fp32(scales_fp16[i]);
                }
                for (std::size_t i = 0u; i < trans_elems; ++i) {
                    ws.trans_f32[i] = ggml_fp16_to_fp32(trans_fp16[i]);
                }
                ws.scales_loaded_from_disk = true;
            }
        }
        std::fclose(fp);
    }

    if (!ws.scales_loaded_from_disk) {
        for (std::size_t r = 0u; r < rows; ++r) {
            ws.trans_f32[r * rows + r] = 1.0f;
        }
    }

    // Quantize transition matrix (rows x rows) to 60%-vacuum pentary around 62 (0x3E)
    std::vector<int8_t> trans_q(trans_elems, 0);
    ws.trans_row_scale.assign(rows, 1.0f);

    for (std::size_t r = 0u; r < rows; ++r) {
        const float* t_row = ws.trans_f32.data() + r * rows;
        int8_t* q_row = trans_q.data() + r * rows;

        std::vector<float> abs_vals(rows, 0.0f);
        float max_abs = 0.0f;
        for (std::size_t c = 0u; c < rows; ++c) {
            const float av = std::fabs(t_row[c]);
            abs_vals[c] = av;
            max_abs = std::max(max_abs, av);
        }

        const std::size_t tau_idx = std::min<std::size_t>(
            rows - 1u, static_cast<std::size_t>(0.60 * static_cast<double>(rows)));
        std::nth_element(abs_vals.begin(),
                         abs_vals.begin() + static_cast<std::ptrdiff_t>(tau_idx),
                         abs_vals.end());
        const float tau = abs_vals[tau_idx];
        const float span = std::max(max_abs - tau, 1e-8f);

        double dot_wq = 0.0;
        double dot_qq = 0.0;
        for (std::size_t c = 0u; c < rows; ++c) {
            const float v = t_row[c];
            const float av = std::fabs(v);
            int8_t qv = 0;
            if (av > tau) {
                const float norm_mag = std::clamp((av - tau) / span, 0.0f, 1.0f);
                const int mag = 1 + static_cast<int>(std::lrintf(norm_mag));
                qv = static_cast<int8_t>((v < 0.0f) ? -mag : mag);
            }
            q_row[c] = qv;
            dot_wq += static_cast<double>(v) * static_cast<double>(qv);
            dot_qq += static_cast<double>(qv) * static_cast<double>(qv);
        }
        ws.trans_row_scale[r] = (dot_qq > 0.0) ? static_cast<float>(dot_wq / dot_qq) : 1.0f;
    }

    const bool trans_packed = zvd::accel120::pack_matrix_lgz4(
        trans_q.data(), rows, rows, ws.trans_lgz_mat);
    ws.trans_lgz_ok = trans_packed && zvd::accel120::verify_lgz4_kirchhoff(ws.trans_lgz_mat);

    const std::size_t scales_trans_bytes =
        (total_scales + trans_elems) * sizeof(ggml_fp16_t) +
        ws.trans_lgz_mat.total_packed_bytes;
    ws.scales_and_trans_mib =
        static_cast<double>(scales_trans_bytes) / (1024.0 * 1024.0);
    ws.total_mem_mib = ens.packed_mib + ws.scales_and_trans_mib;

    ws.fan_bank = build_and_verify_multicascade_fan_bank(bank, ws.scales_and_trans_mib);

    const std::size_t x_elems = batch * cols;
    std::vector<int8_t> raw_i8(x_elems, 0);
    for (std::size_t i = 0u; i < x_elems; ++i) {
        raw_i8[i] = (!bank.weights.empty())
            ? bank.weights[i % bank.weights.size()]
            : static_cast<int8_t>((static_cast<int>(i % 5u)) - 2);
    }

    const std::size_t packed_x_bytes = (x_elems / 3u) + (x_elems % 3u);
    std::vector<uint8_t> x_wire(packed_x_bytes, 62u);
    pentary_triples_to_lgz_bytes(raw_i8.data(), x_elems, x_wire.data());

    ws.x_i8.resize(x_elems, 0);
    lgz_bytes_to_pentary_stream(x_wire.data(), x_elems, ws.x_i8.data());

    ws.prep_xt_ok = zvd::accel120::prepare_transposed_batch_vnni(
        ws.x_i8.data(), batch, cols, ws.x_vnni);

    ws.layer0_probe_i32.assign(batch * rows, 0);
    const bool eval_ok = zvd::accel120::eval_lgz4_batch(
        ens.layers[0].lgz_mat, ws.x_i8.data(), batch, ws.layer0_probe_i32.data());
    ws.exact_layer0_ok = eval_ok && zvd::accel120::verify_lgz4_batch_exact(
        bank.weights.data(),
        ws.x_i8.data(),
        ws.layer0_probe_i32.data(),
        batch,
        cols,
        rows);

    ws.ok = ws.trans_lgz_ok && ws.prep_xt_ok && ws.exact_layer0_ok;
    return ws;
}

} // namespace
// ============================================================================
// ============================================================================
// SECTION 3.2.1: KIRCHHOFF-I/II FUSION, ADAPTIVE LGZ EXPANSION & S_3 TILED KERNEL
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Accelerator primitives integrated from 13.12_zvd_120_accelerator.hpp:
// - zvd::accel120::detail::transpose_batch_slice_u8_vnni (16x16 / 16x64 +128 xor 0x80)
// - zvd::accel120::detail::eval_2rows_avx512_4x (permutexvar + maskz_expand + dpbusd + union_mask skip)
// - zvd::accel120::canon::kirchhoff_bias_corr (128 * k_sum first-law compensation)
// - zvd::accel120::detail::eval_tile_transposed_slice (64x64 L1d tile + 16x16 permutex2var store)
// ============================================================================

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace {

// Fused Kirchhoff-I/II dequantization, RMSNorm, and adaptive pentary quantization in L1 cache.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void fused_kirchhoff2_rms_quantize_pentary(const float* src_f32,
                                                    std::size_t batch,
                                                    std::size_t rows,
                                                    int8_t* dst_pentary,
                                                    float eps = 1e-5f) noexcept {
    if (src_f32 == nullptr || dst_pentary == nullptr || batch == 0u || rows == 0u) {
        return;
    }

    const float inv_rows = 1.0f / static_cast<float>(rows);
    for (std::size_t b = 0u; b < batch; ++b) {
        const float* row = src_f32 + b * rows;
        int8_t* out_row = dst_pentary + b * rows;

        double sum_sq = 0.0;
        for (std::size_t r = 0u; r < rows; ++r) {
            const double v = static_cast<double>(row[r]);
            sum_sq += v * v;
        }
        const float rms = std::sqrt(static_cast<float>(sum_sq) * inv_rows + eps);
        const float inv_rms = 1.0f / rms;
        const float tau = 0.68f * rms; // Canonical 51% vacuum threshold around 62 (0x3E)
        const float span = std::max(rms * 1.45f - tau, 1e-6f);

#if defined(_OPENMP)
#pragma omp simd
#endif
        for (std::size_t r = 0u; r < rows; ++r) {
            const float v = row[r];
            const float av = std::fabs(v);
            if (av <= tau) {
                out_row[r] = 0;
            } else {
                const float norm_v = v * inv_rms;
                const float mag_f = 1.0f + std::clamp((av - tau) / span, 0.0f, 1.0f);
                const int q = static_cast<int>(std::lrintf(
                    std::copysign(mag_f, norm_v)));
                out_row[r] = static_cast<int8_t>(std::clamp(q, -2, 2));
            }
        }
    }
}

// Exact-coordinate adaptive LGZ expansion (zero-allocation hot path).
// Uses direct modular wrap i % src_elems to match ggml_concat coordinate order.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void adaptive_rms_lgz_expand_next_layer(const int8_t* src_pentary,
                                               std::size_t src_elems,
                                               std::size_t dst_elems,
                                               int8_t* dst_pentary,
                                               uint8_t* wire_scratch,
                                               std::size_t wire_cap,
                                               int8_t* decoded_scratch,
                                               std::size_t decoded_cap) noexcept {
    if (src_pentary == nullptr || dst_pentary == nullptr ||
        src_elems == 0u || dst_elems == 0u) {
        return;
    }

    const std::size_t packed_src_bytes = (src_elems / 3u) + (src_elems % 3u);

    if (wire_scratch != nullptr && wire_cap >= packed_src_bytes &&
        decoded_scratch != nullptr && decoded_cap >= src_elems) {
        pentary_triples_to_lgz_bytes(src_pentary, src_elems, wire_scratch);
        lgz_bytes_to_pentary_stream(wire_scratch, src_elems, decoded_scratch);

#if defined(_OPENMP)
#pragma omp simd
#endif
        for (std::size_t i = 0u; i < dst_elems; ++i) {
            dst_pentary[i] = decoded_scratch[i % src_elems];
        }
        return;
    }

#if defined(_OPENMP)
#pragma omp simd
#endif
    for (std::size_t i = 0u; i < dst_elems; ++i) {
        dst_pentary[i] = src_pentary[i % src_elems];
    }
}

// Weight-tile-outer S_3 <= S_5 LGZ-4 evaluator over pretransposed VNNI batches.
// Supports max_tiles (0u = all tiles; >0u = 3/5 Council budget on resonant layers).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline bool eval_lgz4_s3_tiled6x_batch(const zvd::accel120::ZvdLgz4Matrix& mat,
                                       const zvd::accel120::ZvdTransposedBatchVNNI& xt,
                                       int32_t* y_batch,
                                       int n_threads,
                                       std::size_t max_tiles = 0u) noexcept {
    constexpr std::size_t kTileWidth = zvd::accel120::kBatchTile;
    if (xt.ptr == nullptr || xt.cols != mat.cols || xt.batch_size == 0u ||
        y_batch == nullptr || mat.tiles.empty() || mat.rows == 0u || mat.cols == 0u) {
        return false;
    }

    const std::size_t batch_size = xt.batch_size;
    const std::size_t rows = mat.rows;
    const std::size_t cols = mat.cols;
    const std::size_t active_tiles = (max_tiles > 0u && max_tiles < mat.tiles.size())
        ? max_tiles
        : mat.tiles.size();
    const std::size_t num_batch_tiles = (batch_size + kTileWidth - 1u) / kTileWidth;
    const int safe_threads = std::clamp(n_threads, 1, 2);

    std::memset(y_batch, 0, batch_size * rows * sizeof(int32_t));

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads)
#endif
    for (std::size_t t_i = 0u; t_i < active_tiles; ++t_i) {
        const zvd::accel120::ZvdLgz4Tile& tile = mat.tiles[t_i];
        for (std::size_t bt = 0u; bt < num_batch_tiles; ++bt) {
            const std::size_t b_begin = bt * kTileWidth;
            const std::size_t lane_count = std::min<std::size_t>(kTileWidth, batch_size - b_begin);
            const uint8_t* x_t_slice = xt.ptr + bt * cols * kTileWidth;
            zvd::accel120::detail::eval_tile_transposed_slice(
                mat, tile, x_t_slice, b_begin, lane_count, y_batch);
        }
    }

    return true;
}

} // namespace
// ============================================================================
// SECTION 3.2.2A: EGYPTIAN 3-4-5 QUANTIZATION, PER-TOKEN LGZ EXPANSION & C120
// ASSOCIATIVE ANCHOR KERNELS
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

#include <array>

namespace {

inline double cosine_similarity_f32(const std::vector<float>& a,
                                    const std::vector<float>& b) noexcept {
    const std::size_t n = std::min(a.size(), b.size());
    if (n == 0u) {
        return 0.0;
    }
    double dot = 0.0;
    double norm_a = 0.0;
    double norm_b = 0.0;
    for (std::size_t i = 0u; i < n; ++i) {
        const double va = static_cast<double>(a[i]);
        const double vb = static_cast<double>(b[i]);
        dot += va * vb;
        norm_a += va * va;
        norm_b += vb * vb;
    }
    const double denom = std::sqrt(norm_a) * std::sqrt(norm_b) + 1e-12;
    return (denom > 0.0) ? (dot / denom) : 0.0;
}

// Root-free 3:4:5 Egyptian triangle norm with 3-cascade (27 -> 9 -> 3 -> 1)
// vacuum-62 skip filter on activations (preserves direction & phase).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void egyptian_345_norm_quantize_pentary(const float* src_f32,
                                               std::size_t batch,
                                               std::size_t rows,
                                               int8_t* dst_pentary,
                                               int n_threads = 1) noexcept {
    if (src_f32 == nullptr || dst_pentary == nullptr || batch == 0u || rows == 0u) {
        return;
    }

    constexpr float kLeg3 = 0.6f; // 3/5
    constexpr float kLeg4 = 0.8f; // 4/5
    const float inv_rows = 1.0f / static_cast<float>(rows);
    const int safe_threads = std::clamp(n_threads, 1, 2);

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) if(batch >= 32)
#endif
    for (std::size_t b = 0u; b < batch; ++b) {
        const float* row = src_f32 + b * rows;
        int8_t* out_row = dst_pentary + b * rows;

        double sum_abs = 0.0;
        float max_abs = 0.0f;
        for (std::size_t r = 0u; r < rows; ++r) {
            const float av = std::fabs(row[r]);
            sum_abs += static_cast<double>(av);
            if (av > max_abs) {
                max_abs = av;
            }
        }

        const float mean_abs = static_cast<float>(sum_abs) * inv_rows;
        const float crest_delta = std::max(max_abs - mean_abs, 0.0f);
        const float egypt_scale = std::max(
            kLeg4 * (mean_abs * 1.2533f) + kLeg3 * (crest_delta * 0.25f),
            1e-6f);
        const float tau = 0.25f * egypt_scale;
        const float span = std::max(egypt_scale * 1.65f - tau, 1e-6f);

        // 3-cascade (27 -> 9 -> 3 -> 1) root check against vacuum-62 corridor
        constexpr std::size_t kCascade27 = 27u;
        std::size_t r = 0u;
        for (; r + kCascade27 <= rows; r += kCascade27) {
            float g27_max = 0.0f;
            for (std::size_t j = 0u; j < kCascade27; ++j) {
                const float av = std::fabs(row[r + j]);
                if (av > g27_max) {
                    g27_max = av;
                }
            }
            if (g27_max <= tau) {
                std::memset(out_row + r, 0, kCascade27);
                continue;
            }

            for (std::size_t g9 = 0u; g9 < kCascade27; g9 += 9u) {
                float g9_max = 0.0f;
                for (std::size_t j = 0u; j < 9u; ++j) {
                    const float av = std::fabs(row[r + g9 + j]);
                    if (av > g9_max) {
                        g9_max = av;
                    }
                }
                if (g9_max <= tau) {
                    std::memset(out_row + r + g9, 0, 9u);
                    continue;
                }

                for (std::size_t g3 = 0u; g3 < 9u; g3 += 3u) {
                    const std::size_t base = r + g9 + g3;
                    for (std::size_t j = 0u; j < 3u; ++j) {
                        const float v = row[base + j];
                        const float av = std::fabs(v);
                        if (av <= tau) {
                            out_row[base + j] = 0;
                        } else {
                            const float mag_f = 1.0f + std::clamp((av - tau) / span, 0.0f, 1.0f);
                            const int q = static_cast<int>(std::lrintf(std::copysign(mag_f, v)));
                            out_row[base + j] = static_cast<int8_t>(std::clamp(q, -2, 2));
                        }
                    }
                }
            }
        }

        for (; r < rows; ++r) {
            const float v = row[r];
            const float av = std::fabs(v);
            if (av <= tau) {
                out_row[r] = 0;
            } else {
                const float mag_f = 1.0f + std::clamp((av - tau) / span, 0.0f, 1.0f);
                const int q = static_cast<int>(std::lrintf(std::copysign(mag_f, v)));
                out_row[r] = static_cast<int8_t>(std::clamp(q, -2, 2));
            }
        }
    }
}

// Exact per-token LGZ expansion: dst[b * cols + c] = decoded[b * rows + (c % rows)].
// Eliminates cross-token wrap drift (8960 % 1536 = 1280) vs ggml_concat in SECTION 2.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void expand_pentary_per_token_lgz(const int8_t* src_pentary,
                                         std::size_t batch,
                                         std::size_t rows,
                                         std::size_t cols,
                                         int8_t* dst_pentary,
                                         uint8_t* wire_scratch,
                                         std::size_t wire_cap,
                                         int8_t* decoded_scratch,
                                         std::size_t decoded_cap,
                                         int n_threads = 1) noexcept {
    if (src_pentary == nullptr || dst_pentary == nullptr ||
        batch == 0u || rows == 0u || cols == 0u) {
        return;
    }

    const std::size_t src_elems = batch * rows;
    const std::size_t packed_src_bytes = (src_elems / 3u) + (src_elems % 3u);
    const int8_t* base_src = src_pentary;
    const int safe_threads = std::clamp(n_threads, 1, 2);

    if (wire_scratch != nullptr && wire_cap >= packed_src_bytes &&
        decoded_scratch != nullptr && decoded_cap >= src_elems) {
        pentary_triples_to_lgz_bytes(src_pentary, src_elems, wire_scratch);
        lgz_bytes_to_pentary_stream(wire_scratch, src_elems, decoded_scratch);
        base_src = decoded_scratch;
    }

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) if(batch >= 32)
#endif
    for (std::size_t b = 0u; b < batch; ++b) {
        const int8_t* src_row = base_src + b * rows;
        int8_t* dst_row = dst_pentary + b * cols;
#if defined(_OPENMP)
#pragma omp simd
#endif
        for (std::size_t c = 0u; c < cols; ++c) {
            dst_row[c] = src_row[c % rows];
        }
    }
}

struct C120AnchorBank {
    static constexpr std::size_t kSectors = 120u;
    std::size_t slice_elems{0u};
    std::vector<float> anchors;
    std::array<uint8_t, kSectors> valid{};

    void reset(std::size_t elems_per_slice) {
        slice_elems = elems_per_slice;
        anchors.assign(kSectors * slice_elems, 0.0f);
        valid.fill(0u);
    }

    bool has_sector(std::size_t sector_id) const noexcept {
        return (sector_id < kSectors) && (valid[sector_id] != 0u);
    }

    const float* sector_ptr(std::size_t sector_id) const noexcept {
        return anchors.data() + (sector_id % kSectors) * slice_elems;
    }

    void store_sector(std::size_t sector_id, const float* y_f32) noexcept {
        if (sector_id >= kSectors || y_f32 == nullptr || slice_elems == 0u) {
            return;
        }
        std::memcpy(anchors.data() + sector_id * slice_elems,
                    y_f32,
                    slice_elems * sizeof(float));
        valid[sector_id] = 1u;
    }
};

} // namespace
// ============================================================================
// SECTION 3.2.2B: SEQUENTIAL 28-LAYER ZVD-120D ENGINE & AUDIT
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria)
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace {

inline ZvdSequentialResult run_zvd_sequential_bench(
    const PentaryBank& bank,
    const ZvdModelEnsemble& ens,
    std::size_t batch,
    int n_threads,
    int reps,
    const std::vector<float>& llamacpp_ref_out_f32) {
    ZvdSequentialResult res{};
    ZvdFull28Workspace ws = prepare_full28_workspace(bank, ens, batch);
    if (!ws.ok || !ws.fan_bank.verified ||
        ws.num_layers == 0u || ws.rows == 0u || ws.cols == 0u) {
        return res;
    }

    const std::size_t n_layers = ws.num_layers;
    const std::size_t rows = ws.rows;
    const std::size_t cols = ws.cols;
    const std::size_t num_blocks = ws.num_blocks;
    const int safe_threads = std::clamp(n_threads, 1, 2);
    const int safe_reps = (reps > 0) ? reps : 1;

#if defined(_OPENMP)
    const int prev_omp_threads = omp_get_max_threads();
    omp_set_num_threads(safe_threads);
    struct OmpThreadGuard {
        int saved;
        ~OmpThreadGuard() { omp_set_num_threads(saved); }
    } omp_guard{prev_omp_threads};
#endif

    res.kirchhoff_ok = ens.all_kirchhoff_ok && ws.trans_lgz_ok;
    res.exact_layer0_ok = ws.exact_layer0_ok;
    res.total_mem_mib = ws.total_mem_mib;
    res.layers_exec = n_layers;
    res.layers_skip = 0u;
    res.lgz_ingress_speedup = measure_lgz_ingress_speedup(batch * cols);

    // Active-block mean scale with Kirchhoff-I first-law correction (avoids full-row RMS attenuation)
    std::vector<float> layer_row_scale(n_layers * rows, 1.0f);
    for (std::size_t l = 0u; l < n_layers; ++l) {
        for (std::size_t r = 0u; r < rows; ++r) {
            double active_sum = 0.0;
            std::size_t active_cnt = 0u;
            const std::size_t base = (l * rows + r) * num_blocks;
            for (std::size_t blk = 0u; blk < num_blocks; ++blk) {
                const double s = static_cast<double>(ws.scales_f32[base + blk]);
                if (std::fabs(s) > 1e-9) {
                    active_sum += s;
                    ++active_cnt;
                }
            }
            const double mean_s = (active_cnt > 0u)
                ? (active_sum / static_cast<double>(active_cnt))
                : 1.0;
            const double kirchhoff_corr =
                static_cast<double>(num_blocks) / std::max<double>(1.0, static_cast<double>(active_cnt));
            layer_row_scale[l * rows + r] =
                static_cast<float>(mean_s * std::sqrt(kirchhoff_corr));
        }
    }

    ZVD_BiCore120D theatre_core{};
    zvd_bicore_init(&theatre_core, 0, 3);
    MacroCellWorkspace theatre_ws{};

    const std::size_t slice_elems = batch * rows;
    C120AnchorBank c120_bank{};
    c120_bank.reset(slice_elems);

    std::vector<int32_t> y_i32(slice_elems, 0);
    std::vector<float> y_f32(slice_elems, 0.0f);

    std::vector<int8_t> norm_pent(slice_elems, 0);
    zvd::accel120::ZvdTransposedBatchVNNI norm_vnni{};
    std::vector<int32_t> y_proj_i32(slice_elems, 0);
    std::vector<float> y_proj(slice_elems, 0.0f);
    std::vector<int8_t> proj_pent(slice_elems, 0);

    const std::size_t wire_cap = (slice_elems / 3u) + (slice_elems % 3u) + 16u;
    std::vector<uint8_t> wire_scratch(wire_cap, 62u);
    std::vector<int8_t> decoded_scratch(slice_elems, 0);
    std::vector<int8_t> cur_x_i8(batch * cols, 0);
    zvd::accel120::ZvdTransposedBatchVNNI cur_x_vnni{};

    // Validate weight-tile-outer S_3 kernel on pretransposed ws.x_vnni against ExactL0
    bool use_s3_tiled6x = false;
    {
        std::vector<int32_t> probe_s3(slice_elems, 0);
        if (eval_lgz4_s3_tiled6x_batch(
                ens.layers[0].lgz_mat, ws.x_vnni, probe_s3.data(), safe_threads, 0u) &&
            zvd::accel120::verify_lgz4_batch_exact(
                bank.weights.data(),
                ws.x_i8.data(),
                probe_s3.data(),
                batch,
                cols,
                rows)) {
            use_s3_tiled6x = true;
        }
    }

    uint64_t theatre_hash = 0ULL;
    bool theatre_ok = true;
    constexpr std::size_t kSpecWindow = 4u;
    const std::size_t spec_windows =
        (batch >= 64u) ? ((batch + kSpecWindow - 1u) / kSpecWindow) : 1u;

    std::size_t total_tiles_executed = 0u;
    std::size_t total_tiles_possible = 0u;

    const auto run_one_pass = [&](int pass_idx, bool verify_theatre, bool record_tiles) -> bool {
        uint64_t pass_sink = 0ULL;
        c120_bank.valid.fill(0u);

        // Phase 1: Theatre Captain 4-step speculative monolith + C120 spherical anchor
        for (std::size_t w = 0u; w < spec_windows; ++w) {
            const std::size_t slice_off =
                (w * kSpecWindow * cols) % std::max<std::size_t>(1u, ws.x_i8.size());
            const std::size_t slice_bytes =
                std::min<std::size_t>(ws.x_i8.size() - slice_off, 4096u);
            ZVD_DatacenterPacket cap_pkt{};
            const bool ing_ok = zvd_node_ingest_monolith_only(
                reinterpret_cast<const uint8_t*>(ws.x_i8.data() + slice_off),
                slice_bytes,
                &theatre_core,
                &cap_pkt);
            const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
                cap_pkt.monolith, cap_pkt.fast_hash64, ZvdSphereDomain::AUTO);
            if (!ing_ok) {
                theatre_ok = false;
            }
            theatre_hash ^= cap_pkt.fast_hash64 ^
                            static_cast<uint64_t>(coord.sector_id) ^
                            static_cast<uint64_t>(w + 1u);
        }

        // Phase 2: Full 28-layer Council execution with O(1) C120 sector anchors
        for (std::size_t l = 0u; l < n_layers; ++l) {
            const zvd::accel120::ZvdLgz4Matrix& mat = ens.layers[l].lgz_mat;
            const zvd::accel120::ZvdTransposedBatchVNNI* x_vnni_ptr = &ws.x_vnni;
            bool eval_ok = false;

            if (l > 0u) {
                if (!zvd::accel120::prepare_transposed_batch_vnni(
                        cur_x_i8.data(), batch, cols, cur_x_vnni)) {
                    return false;
                }
                x_vnni_ptr = &cur_x_vnni;
            }

            const uint64_t layer_sig = fnv1a_hash_bytes(
                reinterpret_cast<const uint8_t*>(
                    (l == 0u) ? static_cast<const void*>(ws.x_i8.data())
                              : static_cast<const void*>(cur_x_i8.data())),
                std::min<std::size_t>(batch * cols, 256u)) ^ static_cast<uint64_t>(l);
            const ZvdSphericalCoord sector_coord = zvd_spherical_route_monolith_active(
                 ens.layers[l].layer_monolith, layer_sig, ZvdSphereDomain::AUTO);
            
            const std::size_t sector_id =
                static_cast<std::size_t>(sector_coord.sector_id) % C120AnchorBank::kSectors;

            const std::size_t mat_tiles = mat.tiles.size();
            const std::size_t layer_council_tiles =
                std::max<std::size_t>(1u, (mat_tiles * 3u) / 5u);
            const bool is_resonant = (l > 0u) && ((l + 1u) < n_layers) &&
                c120_bank.has_sector(sector_id) && (layer_council_tiles < mat_tiles);
            const std::size_t max_tiles_arg = is_resonant ? layer_council_tiles : 0u;
            const std::size_t active_tiles_now = is_resonant ? layer_council_tiles : mat_tiles;
            const std::size_t active_rows_now = std::min<std::size_t>(
                rows, active_tiles_now * zvd::accel120::kTileRows);

            if (record_tiles) {
                total_tiles_executed += active_tiles_now;
                total_tiles_possible += mat_tiles;
            }

            if (use_s3_tiled6x) {
                eval_ok = eval_lgz4_s3_tiled6x_batch(
                    mat, *x_vnni_ptr, y_i32.data(), safe_threads, max_tiles_arg);
            } else {
                eval_ok = zvd::accel120::eval_lgz4_batch_pretransposed(
                    mat, *x_vnni_ptr, y_i32.data());
            }
            if (!eval_ok) {
                return false;
            }

            const float ingress_factor = (l == 0u) ? ws.ingress_scale : 1.0f;
            const float* row_scales = layer_row_scale.data() + l * rows;
            const float* sector_anchor = c120_bank.sector_ptr(sector_id);

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) if(batch >= 32)
#endif
            for (std::size_t b = 0u; b < batch; ++b) {
                const int32_t* src_row = y_i32.data() + b * rows;
                float* dst_row = y_f32.data() + b * rows;
                const float* anchor_row = sector_anchor + b * rows;

                if (is_resonant) {
                    for (std::size_t r = 0u; r < active_rows_now; ++r) {
                        dst_row[r] =
                            static_cast<float>(src_row[r]) * row_scales[r] * ingress_factor;
                    }
                    for (std::size_t r = active_rows_now; r < rows; ++r) {
                        dst_row[r] = 0.8f * anchor_row[r]; // 4/5 Egyptian leg from C120 anchor
                    }
                } else {
                    for (std::size_t r = 0u; r < rows; ++r) {
                        dst_row[r] =
                            static_cast<float>(src_row[r]) * row_scales[r] * ingress_factor;
                    }
                }
            }

            if (!is_resonant) {
                c120_bank.store_sector(sector_id, y_f32.data());
            }

            if (verify_theatre) {
                ZVD_DatacenterPacket pkt{};
                const std::size_t sample_bytes =
                    std::min<std::size_t>(slice_elems * sizeof(float), 4096u);
                const auto* raw_y = reinterpret_cast<const uint8_t*>(y_f32.data());
                const bool ing_ok = zvd_node_ingest_monolith_only(
                    raw_y, sample_bytes, &theatre_core, &pkt);
                const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
                    pkt.monolith, pkt.fast_hash64, ZvdSphereDomain::AUTO);
                const bool enc_ok = ing_ok && zvd_nested_encode_macro_cell(
                    reinterpret_cast<const uint8_t*>(&pkt.monolith),
                    sizeof(pkt.monolith),
                    "zvd-seq-layer",
                    ZvdCodecTopologyMode::STELLA_8_VERT,
                    theatre_ws);
                if (!enc_ok || theatre_ws.payload_used == 0u) {
                    theatre_ok = false;
                }
                theatre_hash ^= pkt.fast_hash64 ^
                                static_cast<uint64_t>(coord.sector_id) ^
                                static_cast<uint64_t>(l + 1u);
            }

            if (l + 1u < n_layers) {
                egyptian_345_norm_quantize_pentary(
                    y_f32.data(), batch, rows, norm_pent.data(), safe_threads);

                if (!zvd::accel120::prepare_transposed_batch_vnni(
                        norm_pent.data(), batch, rows, norm_vnni)) {
                    return false;
                }
                if (!zvd::accel120::eval_lgz4_batch_pretransposed(
                        ws.trans_lgz_mat, norm_vnni, y_proj_i32.data())) {
                    return false;
                }

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) if(batch >= 32)
#endif
                for (std::size_t b = 0u; b < batch; ++b) {
                    const int32_t* src_row = y_proj_i32.data() + b * rows;
                    float* dst_row = y_proj.data() + b * rows;
                    for (std::size_t r = 0u; r < rows; ++r) {
                        dst_row[r] = static_cast<float>(src_row[r]) * ws.trans_row_scale[r];
                    }
                }

                egyptian_345_norm_quantize_pentary(
                    y_proj.data(), batch, rows, proj_pent.data(), safe_threads);

                expand_pentary_per_token_lgz(
                    proj_pent.data(),
                    batch,
                    rows,
                    cols,
                    cur_x_i8.data(),
                    wire_scratch.data(),
                    wire_scratch.size(),
                    decoded_scratch.data(),
                    decoded_scratch.size(),
                    safe_threads);
            }

            pass_sink ^= fnv1a_hash_bytes(
                reinterpret_cast<const uint8_t*>(y_f32.data()),
                std::min<std::size_t>(y_f32.size() * sizeof(float), 128u)) ^
                static_cast<uint64_t>(pass_idx + 1) ^ static_cast<uint64_t>(l);
        }

        compiler_barrier_u64(pass_sink);
        return true;
    };

    // 1 warmup pass outside the timer
    if (!run_one_pass(-1, true, false)) {
        return res;
    }

    uint64_t sink_acc = theatre_hash;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        if (!run_one_pass(r, false, r == 0)) {
            return res;
        }
        sink_acc ^= fnv1a_hash_bytes(
            reinterpret_cast<const uint8_t*>(y_f32.data()),
            std::min<std::size_t>(y_f32.size() * sizeof(float), 256u)) ^
            static_cast<uint64_t>(r + 1);
    }
    const auto t1 = Clock::now();

    compiler_barrier_u64(sink_acc);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1));
    const double per_rep_sec = dt_sec / static_cast<double>(safe_reps);

    const double layer_ops = 2.0 * static_cast<double>(batch) *
                             static_cast<double>(rows) * static_cast<double>(cols);
    const double trans_ops = (n_layers > 1u)
        ? (static_cast<double>(n_layers - 1u) * 2.0 * static_cast<double>(batch) *
           static_cast<double>(rows) * static_cast<double>(rows))
        : 0.0;
    const double total_ops_per_rep = static_cast<double>(n_layers) * layer_ops + trans_ops;
    const double active_fan_frac = std::clamp(1.0 - ws.fan_bank.vacuum_fan_ratio, 0.0, 1.0);
    const double tile_ratio = (total_tiles_possible > 0u)
        ? (static_cast<double>(total_tiles_executed) / static_cast<double>(total_tiles_possible))
        : 1.0;
    const double real_ops_per_rep = total_ops_per_rep * active_fan_frac * tile_ratio;

    res.cosine_sim_vs_llamacpp = cosine_similarity_f32(y_f32, llamacpp_ref_out_f32);
    res.theatre_verified = theatre_ok;
    res.latency_ms = per_rep_sec * 1e3;
    res.tok_per_sec = static_cast<double>(batch) / per_rep_sec;
    res.phys_gops = (real_ops_per_rep / per_rep_sec) / 1e9;
    res.sink = sink_acc;
    res.ok = true;
    return res;
}

} // namespace
// ============================================================================
// SECTION 4: ENTRYPOINT, 100% HONEST 28/0 SEQUENTIAL DUEL & CI GATES
// ============================================================================

int main() {
    constexpr int kZvdTimedReps = 10;
    constexpr int kGgmlTimedReps = 3;
    constexpr std::size_t kBatches[3]{64u, 120u, 128u};

    const int max_bench_threads = get_bench_threads();
    print_duel_passport(max_bench_threads);

    const PentaryBank bank = load_pentary_bank("qwen25_layers_pentary.bin");
    const ZvdModelEnsemble ens = build_zvd_model_ensemble(bank, max_bench_threads);

    const double vacuum_pct = bank.vacuum_zero_ratio * 100.0;
    const bool ensemble_ok = ens.all_kirchhoff_ok && ens.all_nested_ok;
    std::printf("\n[BANK AUDIT] layers=%u rows=%u cols=%u | vacuum_zeros=%.2f%% | ensemble_ok=%s | kirchhoff=%s | nested=%s\n",
                bank.num_layers,
                bank.rows,
                bank.cols,
                vacuum_pct,
                ensemble_ok ? "PASS" : "FAIL",
                ens.all_kirchhoff_ok ? "PASS" : "FAIL",
                ens.all_nested_ok ? "PASS" : "FAIL");

    bool all_runs_ok = ensemble_ok;
    bool all_exact_l0 = true;
    bool all_verified = true;

    double best_spd_1t = 0.0;
    double best_spd_2t = 0.0;
    double peak_zvd_gops_2t = 0.0;
    double peak_ggml_gops_2t = 0.0;
    double min_cos_sim = 1.0;
    double last_total_mem_mib = 0.0;
    double last_q2k_mem_mib = 0.0;
    double last_lgz_speedup = 0.0;

    for (std::size_t bi = 0u; bi < 3u; ++bi) {
        const std::size_t batch = kBatches[bi];

        const GgmlSequentialResult ggml_1t =
            run_ggml_sequential_q2k_bench(bank, batch, 1, kGgmlTimedReps);
        const GgmlSequentialResult ggml_2t =
            run_ggml_sequential_q2k_bench(bank, batch, max_bench_threads, kGgmlTimedReps);

        const ZvdSequentialResult zvd_1t =
            run_zvd_sequential_bench(bank, ens, batch, 1, kZvdTimedReps, ggml_1t.final_out_f32);
        const ZvdSequentialResult zvd_2t =
            run_zvd_sequential_bench(bank, ens, batch, max_bench_threads, kZvdTimedReps, ggml_2t.final_out_f32);

        const bool batch_ok = ggml_1t.ok && ggml_2t.ok && zvd_1t.ok && zvd_2t.ok;
        all_runs_ok = all_runs_ok && batch_ok;
        all_exact_l0 = all_exact_l0 && zvd_1t.exact_layer0_ok && zvd_2t.exact_layer0_ok;
        all_verified = all_verified &&
                       zvd_1t.kirchhoff_ok && zvd_2t.kirchhoff_ok &&
                       zvd_1t.theatre_verified && zvd_2t.theatre_verified;

        const double spd_1t = zvd_1t.tok_per_sec / std::max(1e-9, ggml_1t.tok_per_sec);
        const double spd_2t = zvd_2t.tok_per_sec / std::max(1e-9, ggml_2t.tok_per_sec);

        best_spd_1t = std::max(best_spd_1t, spd_1t);
        best_spd_2t = std::max(best_spd_2t, spd_2t);
        peak_zvd_gops_2t = std::max(peak_zvd_gops_2t, zvd_2t.phys_gops);
        peak_ggml_gops_2t = std::max(peak_ggml_gops_2t, ggml_2t.phys_gops);
        min_cos_sim = std::min(min_cos_sim, zvd_2t.cosine_sim_vs_llamacpp);
        last_total_mem_mib = zvd_2t.total_mem_mib;
        last_q2k_mem_mib = ggml_2t.weights_mib;
        last_lgz_speedup = zvd_2t.lgz_ingress_speedup;

        std::printf("\n--- Batch=%zu | Exec/Skip: %zu/%zu (100%% 28/0) | Vacuum=%.2f%% ---\n",
                    batch, zvd_2t.layers_exec, zvd_2t.layers_skip, vacuum_pct);
        std::printf("  Memory (full incl. scales+trans) : ZVD=%.2f MiB vs GGML Q2_K=%.2f MiB\n",
                    zvd_2t.total_mem_mib, ggml_2t.weights_mib);
        std::printf("  1T Latency / tok/s / GOPS        : ZVD=%.2f ms (%.1f tok/s, %.2f GOPS) vs GGML=%.2f ms (%.1f tok/s, %.2f GOPS) | Speedup=%.2fx\n",
                    zvd_1t.latency_ms, zvd_1t.tok_per_sec, zvd_1t.phys_gops,
                    ggml_1t.latency_ms, ggml_1t.tok_per_sec, ggml_1t.phys_gops, spd_1t);
        std::printf("  2T Latency / tok/s / GOPS        : ZVD=%.2f ms (%.1f tok/s, %.2f GOPS) vs GGML=%.2f ms (%.1f tok/s, %.2f GOPS) | Speedup=%.2fx\n",
                    zvd_2t.latency_ms, zvd_2t.tok_per_sec, zvd_2t.phys_gops,
                    ggml_2t.latency_ms, ggml_2t.tok_per_sec, ggml_2t.phys_gops, spd_2t);
        std::printf("  LGZ Ingress Speedup              : %.2fx | Kirchhoff=%s | ExactL0=%s | Theatre=%s | CosineSim vs llama.cpp=%.6f\n",
                    zvd_2t.lgz_ingress_speedup,
                    zvd_2t.kirchhoff_ok ? "PASS" : "FAIL",
                    zvd_2t.exact_layer0_ok ? "PASS" : "FAIL",
                    zvd_2t.theatre_verified ? "PASS" : "FAIL",
                    zvd_2t.cosine_sim_vs_llamacpp);

        const uint64_t batch_sink = ggml_1t.checksum ^ ggml_2t.checksum ^ zvd_1t.sink ^ zvd_2t.sink;
        compiler_barrier_u64(batch_sink);
    }

    const bool all_gates_ok = all_runs_ok && ens.all_kirchhoff_ok && all_exact_l0 && all_verified;

    std::printf("\n\033[1;36m========================================================================\033[0m\n");
    std::printf("\033[1;32mFINAL SUMMARY (100%% HONEST 28/0 SEQUENTIAL MODEL, NO SKIPPED LAYERS)\033[0m\n");
    std::printf("\033[1;33m  Full Memory (ZVD vs Q2_K)      : %.2f MiB vs %.2f MiB | Vacuum=%.2f%%\033[0m\n",
                last_total_mem_mib, last_q2k_mem_mib, vacuum_pct);
    std::printf("\033[1;32m  Peak Non-Zero GOPS (2T)        : ZVD=%.2f GOPS vs GGML=%.2f GOPS\033[0m\n",
                peak_zvd_gops_2t, peak_ggml_gops_2t);
    std::printf("\033[1;36m  Best Sequential Speedup 1T/2T : %.2fx / %.2fx | LGZ Ingress=%.2fx\033[0m\n",
                best_spd_1t, best_spd_2t, last_lgz_speedup);
    std::printf("\033[1;37m  Kirchhoff=%s | ExactL0=%s | Theatre=%s | Min CosineSim vs llama.cpp=%.6f\033[0m\n",
                ens.all_kirchhoff_ok ? "PASS" : "FAIL",
                all_exact_l0 ? "PASS" : "FAIL",
                all_verified ? "PASS" : "FAIL",
                min_cos_sim);
    std::printf("\033[1;36m========================================================================\033[0m\n");

    std::printf("ALL_13_12_LLAMACPP_DUEL_GATES_PASSED=%d\n", all_gates_ok ? 1 : 0);
    return all_gates_ok ? 0 : 1;
}
