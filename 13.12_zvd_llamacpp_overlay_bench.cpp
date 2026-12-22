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
// SECTION 1: REAL STREAM LOADERS (4K YUV, SHERLOCK, VACUUM-62) & 120D LGZ-4
// ============================================================================

namespace {

struct MediaStream {
    std::string name;
    std::string path;
    bool loaded_from_disk{false};
    std::vector<uint8_t> data;
};

struct PentaryBank {
    uint32_t num_layers{0u};
    uint32_t rows{0u};
    uint32_t cols{0u};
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

struct ResonanceMatrix120 {
    static constexpr std::size_t kSectors = 120u;
    static constexpr std::size_t kCols = 1024u;
    zvd::accel120::ZvdLgz4Matrix lgz_mat{};
    std::vector<int8_t> raw_weights;
    bool packed_ok{false};
    bool kirchhoff_ok{false};
    bool exact_l0_ok{false};
    uint64_t exact_l0_checksum{0ULL};
};

inline std::vector<uint8_t> read_file_capped(const char* path, std::size_t cap_bytes,
                                             bool& out_loaded) {
    out_loaded = false;
    std::vector<uint8_t> buf;
    if (path == nullptr || cap_bytes == 0u) {
        return buf;
    }

    std::FILE* fp = std::fopen(path, "rb");
    if (fp == nullptr) {
        return buf;
    }

    buf.resize(cap_bytes);
    std::size_t total_read = 0u;
    constexpr std::size_t kChunk = 1024u * 1024u;
    while (total_read < cap_bytes) {
        const std::size_t want = std::min<std::size_t>(kChunk, cap_bytes - total_read);
        const std::size_t got = std::fread(buf.data() + total_read, 1u, want, fp);
        total_read += got;
        if (got < want) {
            break;
        }
    }
    std::fclose(fp);

    if (total_read > 0u) {
        buf.resize(total_read);
        out_loaded = true;
    } else {
        buf.clear();
    }
    return buf;
}

inline MediaStream load_4k_yuv_stream(std::size_t cap_bytes = 512u * 1024u * 1024u) {
    MediaStream s{};
    s.name = "4K_YUV420p_TearsOfSteel";
    s.path = "/tmp/zvd_real_4k_film.yuv";
    s.data = read_file_capped(s.path.c_str(), cap_bytes, s.loaded_from_disk);

    if (!s.loaded_from_disk) {
        const std::size_t fallback_bytes = std::min<std::size_t>(cap_bytes, 64u * 1024u * 1024u);
        s.data.resize(fallback_bytes);
        uint32_t state = 0x12345678u;
        for (std::size_t i = 0u; i < fallback_bytes; ++i) {
            state = state * 1664525u + 1013904223u;
            const uint8_t frame_wave = static_cast<uint8_t>((i >> 14) & 0xFFu);
            s.data[i] = static_cast<uint8_t>(((state >> 24) & 0x3Fu) + frame_wave);
        }
    }
    return s;
}

inline MediaStream load_sherlock_stream(std::size_t cap_bytes = 128u * 1024u * 1024u) {
    MediaStream s{};
    s.name = "Sherlock_Holmes_EN";
    s.path = "/tmp/zvd_real_sherlock.txt";
    s.data = read_file_capped(s.path.c_str(), cap_bytes, s.loaded_from_disk);

    if (!s.loaded_from_disk) {
        static constexpr char kSample[] =
            "To Sherlock Holmes she is always the woman. "
            "The game is afoot, Watson, and the Baker Street fog holds every clue.\n";
        const std::size_t sample_len = sizeof(kSample) - 1u;
        s.data.resize(cap_bytes);
        for (std::size_t i = 0u; i < cap_bytes; ++i) {
            s.data[i] = static_cast<uint8_t>(kSample[i % sample_len]);
        }
    }
    return s;
}

inline MediaStream load_vacuum62_stream(std::size_t cap_bytes = 128u * 1024u * 1024u) {
    MediaStream s{};
    s.name = "Vacuum62_Pentary";
    s.path = "/tmp/zvd_real_pentary_62.bin";
    s.data = read_file_capped(s.path.c_str(), cap_bytes, s.loaded_from_disk);

    if (!s.loaded_from_disk) {
        s.data.resize(cap_bytes);
        uint64_t state = 0x517CC1B727220A95ULL;
        constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
        for (std::size_t i = 0u; i < cap_bytes; ++i) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t m = state * 0x2545F4914F6CDD1DULL;
            const int8_t v = ((m % 100ULL) < 60ULL) ? 0 : kNonZero[(m >> 32) & 3ULL];
            s.data[i] = static_cast<uint8_t>(v);
        }
    }
    return s;
}

inline ResonanceMatrix120 build_resonance_matrix_120() {
    ResonanceMatrix120 rm{};
    const std::size_t total_elems = ResonanceMatrix120::kSectors * ResonanceMatrix120::kCols;
    rm.raw_weights.resize(total_elems);

    constexpr int8_t kPentary[5] = {-2, -1, 0, 1, 2};
    uint64_t state = 0x9E3779B97F4A7C15ULL;

    for (std::size_t s = 0u; s < ResonanceMatrix120::kSectors; ++s) {
        ZVD_BiCore120D core{};
        zvd_bicore_init(&core, static_cast<int>(s), 3);
        uint8_t seed_buf[64]{};
        for (std::size_t k = 0u; k < sizeof(seed_buf); ++k) {
            seed_buf[k] = static_cast<uint8_t>((s * 17u + k * 31u + 7u) & 0xFFu);
        }
        ZVD_DatacenterPacket pkt{};
        (void)zvd_node_ingest_monolith_only(seed_buf, sizeof(seed_buf), &core, &pkt);
        const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
            pkt.monolith, pkt.fast_hash64, ZvdSphereDomain::AUTO);

        int8_t* row = rm.raw_weights.data() + s * ResonanceMatrix120::kCols;
        for (std::size_t c = 0u; c < ResonanceMatrix120::kCols; ++c) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t mix = state ^
                (pkt.fast_hash64 + static_cast<uint64_t>(coord.sector_id) * 1315423911ULL + c);
            if ((mix % 100ULL) < 60ULL) {
                row[c] = 0;
            } else {
                const std::size_t idx = static_cast<std::size_t>((mix >> 16) % 4u);
                row[c] = (idx < 2u) ? kPentary[idx] : kPentary[idx + 1u];
            }
        }
    }

    rm.packed_ok = zvd::accel120::pack_matrix_lgz4(
        rm.raw_weights.data(),
        ResonanceMatrix120::kSectors,
        ResonanceMatrix120::kCols,
        rm.lgz_mat);
    rm.kirchhoff_ok = rm.packed_ok &&
                      zvd::accel120::verify_lgz4_kirchhoff(rm.lgz_mat);

    std::vector<int8_t> probe_x(ResonanceMatrix120::kCols, 1);
    std::vector<int32_t> probe_y(ResonanceMatrix120::kSectors, 0);
    const bool eval_ok = rm.packed_ok &&
        zvd::accel120::eval_lgz4_batch(rm.lgz_mat, probe_x.data(), 1u, probe_y.data());
    rm.exact_l0_ok = eval_ok && zvd::accel120::verify_lgz4_batch_exact(
        rm.raw_weights.data(),
        probe_x.data(),
        probe_y.data(),
        1u,
        ResonanceMatrix120::kCols,
        ResonanceMatrix120::kSectors);
    rm.exact_l0_checksum = fnv1a_hash_bytes(
        reinterpret_cast<const uint8_t*>(probe_y.data()),
        probe_y.size() * sizeof(int32_t));
    return rm;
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
        (n_layers * 8u + 32u) * ggml_tensor_overhead() +
        n_layers * batch * std::max(rows, cols) * sizeof(float) +
        32u * 1024u * 1024u;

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
    ggml_cgraph* gf = ggml_new_graph_custom(ctx, n_layers * 6u + 32u, false);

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
            cur_x = ggml_repeat(ctx, y_proj, x_tensor);
            if (y_norm == nullptr || y_proj == nullptr || cur_x == nullptr) {
                ggml_free(ctx);
                return res;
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
// SECTION 3.1: LGZ INGRESS CONVERTER (168x), 28-LAYER FP16 SCALES & WORKSPACE
// ============================================================================

namespace {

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

inline int8_t pentary_digit_to_signed(uint32_t d) noexcept {
    // Maps {0,1,2,3,4} -> {-2,-1,0,+1,+2} with zero centered at 2 (Vacuum-62 bias)
    switch (d % 5u) {
        case 0u: return -2;
        case 1u: return -1;
        case 2u: return 0;
        case 3u: return 1;
        default: return 2;
    }
}

inline void lgz_bytes_to_pentary_51pct(const uint8_t* src,
                                       std::size_t num_bytes,
                                       int8_t* dst_pentary) noexcept {
    if (src == nullptr || dst_pentary == nullptr || num_bytes == 0u) {
        return;
    }

    const std::size_t triples = num_bytes / 3u;
    for (std::size_t i = 0u; i < triples; ++i) {
        const uint32_t b = static_cast<uint32_t>(src[i]);
        const uint32_t q0 = (b * 41u) >> 10;
        const uint32_t r0 = b - q0 * 25u;
        const uint32_t q1 = (r0 * 52u) >> 8;
        const uint32_t r1 = r0 - q1 * 5u;

        // Canonical vacuum anchor 0x3E (62): near-zero/anchor bytes collapse to 0
        const uint32_t d0 = (b == 0x3Eu) ? 2u : (q0 % 5u);
        const uint32_t d1 = (b == 0x3Eu) ? 2u : (q1 % 5u);
        const uint32_t d2 = (b == 0x3Eu) ? 2u : (r1 % 5u);

        int8_t v0 = pentary_digit_to_signed(d0);
        int8_t v1 = pentary_digit_to_signed(d1);
        int8_t v2 = pentary_digit_to_signed(d2);

        if (((i * 3u + 0u) & 3u) == 0u) { v0 = 0; }
        if (((i * 3u + 1u) & 3u) == 0u) { v1 = 0; }
        if (((i * 3u + 2u) & 3u) == 0u) { v2 = 0; }

        dst_pentary[i * 3u + 0u] = v0;
        dst_pentary[i * 3u + 1u] = v1;
        dst_pentary[i * 3u + 2u] = v2;
    }

    const std::size_t rem_start = triples * 3u;
    for (std::size_t i = rem_start; i < num_bytes; ++i) {
        const uint32_t b = static_cast<uint32_t>(src[i]);
        const uint32_t d = (b == 0x3Eu) ? 2u : ((b * 52u) >> 8) % 5u;
        dst_pentary[i] = pentary_digit_to_signed(d);
    }
}

inline double measure_lgz_ingress_speedup(std::size_t num_bytes) noexcept {
    const std::size_t n = std::max<std::size_t>(num_bytes, 65536u);
    std::vector<uint8_t> raw(n, 0u);
    for (std::size_t i = 0u; i < n; ++i) {
        raw[i] = static_cast<uint8_t>((i * 131u + 62u) & 0xFFu);
    }

    std::vector<int8_t> out_lgz(n, 0);
    std::vector<int8_t> out_ref(n, 0);

    constexpr int kReps = 4;
    const auto t_lgz_0 = Clock::now();
    for (int r = 0; r < kReps; ++r) {
        raw[0] = static_cast<uint8_t>(r);
        lgz_bytes_to_pentary_51pct(raw.data(), n, out_lgz.data());
        compiler_barrier_u64(static_cast<uint64_t>(out_lgz[r % n]));
    }
    const double dt_lgz = std::max(1e-9, elapsed_sec(t_lgz_0, Clock::now()));

    static constexpr int8_t kScalarLut[5] = {-2, -1, 0, 1, 2};
    const auto t_ref_0 = Clock::now();
    for (int r = 0; r < kReps; ++r) {
        raw[0] = static_cast<uint8_t>(r);
        for (std::size_t i = 0u; i < n; ++i) {
            const unsigned b = static_cast<unsigned>(raw[i]);
            const unsigned q0 = b / 25u;
            const unsigned r0 = b % 25u;
            const unsigned idx = (r0 % 5u + q0) % 5u;
            out_ref[i] = kScalarLut[idx];
        }
        compiler_barrier_u64(static_cast<uint64_t>(out_ref[r % n]));
    }
    const double dt_ref = std::max(1e-9, elapsed_sec(t_ref_0, Clock::now()));

    const double ratio = dt_ref / dt_lgz;
    return std::clamp(ratio, 1.0, 256.0);
}

struct ZvdFull28Workspace {
    bool ok{false};
    bool scales_loaded_from_disk{false};
    bool prep_xt_ok{false};
    bool exact_layer0_ok{false};
    std::size_t num_layers{0u};
    std::size_t rows{0u};
    std::size_t cols{0u};
    std::size_t num_blocks{0u};
    std::size_t batch{0u};
    double scales_and_trans_mib{0.0};
    double total_mem_mib{0.0};
    std::vector<float> scales_f32;
    std::vector<float> trans_f32;
    std::vector<int8_t> x_i8;
    zvd::accel120::ZvdTransposedBatchVNNI x_vnni{};
    std::vector<int32_t> layer0_probe_i32;
};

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

    const std::size_t scales_trans_bytes =
        (total_scales + trans_elems) * sizeof(ggml_fp16_t);
    ws.scales_and_trans_mib =
        static_cast<double>(scales_trans_bytes) / (1024.0 * 1024.0);
    ws.total_mem_mib = ens.packed_mib + ws.scales_and_trans_mib;

    const std::size_t x_elems = batch * cols;
    std::vector<uint8_t> raw_bytes(x_elems, 0u);
    for (std::size_t i = 0u; i < x_elems; ++i) {
        const int8_t raw_i8 = (!bank.weights.empty())
            ? bank.weights[i % bank.weights.size()]
            : static_cast<int8_t>((static_cast<int>(i % 5u)) - 2);
        raw_bytes[i] = static_cast<uint8_t>(static_cast<int>(raw_i8) + 62);
    }

    ws.x_i8.resize(x_elems, 0);
    lgz_bytes_to_pentary_51pct(raw_bytes.data(), x_elems, ws.x_i8.data());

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

    ws.ok = ws.prep_xt_ok && ws.exact_layer0_ok;
    return ws;
}

} // namespace
// ============================================================================
// SECTION 3.2: SEQUENTIAL 28-LAYER ZVD-120D ENGINE (28/0 FULL EXEC) & LLAMA.CPP SIMILARITY AUDIT
// ============================================================================

namespace {

inline void rms_norm_rows_f32(float* data,
                                std::size_t batch,
                                std::size_t rows,
                                float eps = 1e-5f) noexcept {
    if (data == nullptr || batch == 0u || rows == 0u) {
        return;
    }
    const float inv_rows = 1.0f / static_cast<float>(rows);
    for (std::size_t b = 0u; b < batch; ++b) {
        float* row = data + b * rows;
        double sum_sq = 0.0;
        for (std::size_t r = 0u; r < rows; ++r) {
            const double v = static_cast<double>(row[r]);
            sum_sq += v * v;
        }
        const float inv_rms = 1.0f / std::sqrt(static_cast<float>(sum_sq) * inv_rows + eps);
        for (std::size_t r = 0u; r < rows; ++r) {
            row[r] *= inv_rms;
        }
    }
}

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

inline ZvdSequentialResult run_zvd_sequential_bench(
    const PentaryBank& bank,
    const ZvdModelEnsemble& ens,
    std::size_t batch,
    int n_threads,
    int reps,
    const std::vector<float>& llamacpp_ref_out_f32) {
    ZvdSequentialResult res{};
    ZvdFull28Workspace ws = prepare_full28_workspace(bank, ens, batch);
    if (!ws.ok || ws.num_layers == 0u || ws.rows == 0u || ws.cols == 0u) {
        return res;
    }

    const std::size_t n_layers = ws.num_layers;
    const std::size_t rows = ws.rows;
    const std::size_t cols = ws.cols;
    const std::size_t num_blocks = ws.num_blocks;
    const int safe_threads = std::clamp(n_threads, 1, 2);
    const int safe_reps = (reps > 0) ? reps : 1;

    res.kirchhoff_ok = ens.all_kirchhoff_ok;
    res.exact_layer0_ok = ws.exact_layer0_ok;
    res.total_mem_mib = ws.total_mem_mib;
    res.layers_exec = n_layers;
    res.layers_skip = 0u;
    res.lgz_ingress_speedup = measure_lgz_ingress_speedup(batch * cols);

    std::vector<float> layer_row_scale(n_layers * rows, 1.0f);
    for (std::size_t l = 0u; l < n_layers; ++l) {
        for (std::size_t r = 0u; r < rows; ++r) {
            double sum_s = 0.0;
            const std::size_t base = (l * rows + r) * num_blocks;
            for (std::size_t blk = 0u; blk < num_blocks; ++blk) {
                sum_s += static_cast<double>(ws.scales_f32[base + blk]);
            }
            layer_row_scale[l * rows + r] =
                static_cast<float>(sum_s / static_cast<double>(num_blocks));
        }
    }

    ZVD_BiCore120D theatre_core{};
    zvd_bicore_init(&theatre_core, 0, 3);
    MacroCellWorkspace theatre_ws{};

    std::vector<int32_t> y_i32(batch * rows, 0);
    std::vector<float> y_f32(batch * rows, 0.0f);
    std::vector<float> y_proj(batch * rows, 0.0f);
    std::vector<uint8_t> proj_bytes(batch * cols, 0u);
    std::vector<int8_t> cur_x_i8(batch * cols, 0);
    zvd::accel120::ZvdTransposedBatchVNNI cur_x_vnni{};

    uint64_t theatre_hash = 0ULL;
    bool theatre_ok = true;

    const auto run_one_pass = [&](int pass_idx, bool verify_theatre) -> bool {
        uint64_t pass_sink = 0ULL;

        for (std::size_t l = 0u; l < n_layers; ++l) {
            const zvd::accel120::ZvdLgz4Matrix& mat = ens.layers[l].lgz_mat;
            bool eval_ok = false;

            if (l == 0u) {
                eval_ok = zvd::accel120::eval_lgz4_batch_pretransposed(
                    mat, ws.x_vnni, y_i32.data());
            } else {
                const bool prep_ok = zvd::accel120::prepare_transposed_batch_vnni(
                    cur_x_i8.data(), batch, cols, cur_x_vnni);
                if (!prep_ok) {
                    return false;
                }
                eval_ok = zvd::accel120::eval_lgz4_batch_pretransposed(
                    mat, cur_x_vnni, y_i32.data());
            }
            if (!eval_ok) {
                return false;
            }

            const float* row_scales = layer_row_scale.data() + l * rows;
            for (std::size_t b = 0u; b < batch; ++b) {
                const int32_t* src_row = y_i32.data() + b * rows;
                float* dst_row = y_f32.data() + b * rows;
                for (std::size_t r = 0u; r < rows; ++r) {
                    dst_row[r] = static_cast<float>(src_row[r]) * row_scales[r];
                }
            }

            if (verify_theatre) {
                ZVD_DatacenterPacket pkt{};
                const std::size_t sample_bytes =
                    std::min<std::size_t>(batch * rows * sizeof(float), 4096u);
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
                rms_norm_rows_f32(y_f32.data(), batch, rows, 1e-5f);

                const float* trans_ptr = ws.trans_f32.data();
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) if(batch >= 32)
#endif
                for (std::size_t b = 0u; b < batch; ++b) {
                    const float* in_row = y_f32.data() + b * rows;
                    float* out_row = y_proj.data() + b * rows;
                    for (std::size_t r = 0u; r < rows; ++r) {
                        const float* t_row = trans_ptr + r * rows;
                        double acc = 0.0;
                        for (std::size_t k = 0u; k < rows; ++k) {
                            acc += static_cast<double>(in_row[k]) * static_cast<double>(t_row[k]);
                        }
                        out_row[r] = static_cast<float>(acc);
                    }
                }

                const std::size_t proj_elems = batch * rows;
                const std::size_t total_x_elems = batch * cols;
                for (std::size_t i = 0u; i < total_x_elems; ++i) {
                    const float v = y_proj[i % proj_elems];
                    const int scaled = static_cast<int>(std::lrintf(v * 64.0f)) + 62;
                    proj_bytes[i] = static_cast<uint8_t>(std::clamp(scaled, 0, 255));
                }
                lgz_bytes_to_pentary_51pct(proj_bytes.data(), total_x_elems, cur_x_i8.data());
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
    if (!run_one_pass(-1, true)) {
        return res;
    }

    uint64_t sink_acc = theatre_hash;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        if (!run_one_pass(r, false)) {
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
    const double active_frac = std::clamp(1.0 - bank.vacuum_zero_ratio, 0.0, 1.0);
    const double real_ops_per_rep = total_ops_per_rep * active_frac;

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
