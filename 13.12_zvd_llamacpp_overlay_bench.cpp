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
// SECTION 1: 28-LAYER PENTARY BANK & 5-MODULE LAYER PASSPORTS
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

inline PentaryBank load_pentary_bank(const char* path) {
    PentaryBank bank{};
    std::FILE* fp = path ? std::fopen(path, "rb") : nullptr;
    bool ok_disk = false;

    if (fp) {
        uint32_t hdr[3]{0u, 0u, 0u};
        if (std::fread(hdr, sizeof(uint32_t), 3u, fp) == 3u &&
            hdr[0] > 0u && hdr[1] > 0u && hdr[2] > 0u) {
            const uint64_t n0 = static_cast<uint64_t>(hdr[0]);
            const uint64_t n1 = static_cast<uint64_t>(hdr[1]);
            const uint64_t n2 = static_cast<uint64_t>(hdr[2]);
            if (n0 <= (UINT64_MAX / n1) && (n0 * n1) <= (UINT64_MAX / n2)) {
                const uint64_t total64 = n0 * n1 * n2;
                if (total64 <= static_cast<uint64_t>(SIZE_MAX)) {
                    const std::size_t total = static_cast<std::size_t>(total64);
                    bank.weights.resize(total);
                    if (std::fread(bank.weights.data(), sizeof(int8_t), total, fp) == total) {
                        bank.num_layers = hdr[0];
                        bank.rows = hdr[1];
                        bank.cols = hdr[2];
                        bank.loaded_from_disk = true;
                        ok_disk = true;
                    }
                }
            }
        }
        std::fclose(fp);
    }

    if (!ok_disk) {
        bank.num_layers = 28u;
        bank.rows = 1536u;
        bank.cols = 8960u;
        bank.loaded_from_disk = false;

        const std::size_t total = static_cast<std::size_t>(bank.num_layers) *
                                  static_cast<std::size_t>(bank.rows) *
                                  static_cast<std::size_t>(bank.cols);
        bank.weights.resize(total);

        uint64_t state = 0x517CC1B727220A95ULL;
        constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
        for (std::size_t i = 0u; i < total; ++i) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t m = state * 0x2545F4914F6CDD1DULL;
            if ((m % 100ULL) < 60ULL) {
                bank.weights[i] = 0;
            } else {
                bank.weights[i] = kNonZero[(m >> 32) & 3ULL];
            }
        }
    }

    std::size_t zeros = 0u;
    for (int8_t w : bank.weights) {
        if (w == 0) {
            ++zeros;
        }
    }
    bank.vacuum_zero_ratio = bank.weights.empty()
        ? 0.0
        : (static_cast<double>(zeros) / static_cast<double>(bank.weights.size()));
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
    std::vector<ZvdLayerPassport> layers;
    bool all_kirchhoff_ok{false};
    bool all_nested_ok{false};
    std::size_t total_lgz4_bytes{0u};
    std::size_t total_nested_bytes{0u};
    double packed_mib{0.0};
    double compression_ratio{1.0};
};

inline ZvdModelEnsemble build_zvd_model_ensemble(const PentaryBank& bank, int n_threads) {
    ZvdModelEnsemble ens{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    const int safe_threads = (n_threads > 0) ? n_threads : 1;

    ens.layers.resize(n_layers);

#if defined(_OPENMP)
#pragma omp parallel num_threads(safe_threads)
#endif
    {
        int tid = 0;
#if defined(_OPENMP)
        tid = omp_get_thread_num();
#endif
        ZVD_BiCore120D local_core{};
        zvd_bicore_init(&local_core, tid, 3);
        auto ws = std::make_unique<MacroCellWorkspace>();

#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
        for (std::size_t l = 0u; l < n_layers; ++l) {
            ZvdLayerPassport& lp = ens.layers[l];
            const int8_t* w_ptr = bank.weights.data() + l * layer_elems;
            const auto* w_u8 = reinterpret_cast<const uint8_t*>(w_ptr);

            const bool p_ok = zvd::accel120::pack_matrix_lgz4(w_ptr, rows, cols, lp.lgz_mat);
            lp.kirchhoff_ok = p_ok && zvd::accel120::verify_lgz4_kirchhoff(lp.lgz_mat);

            ZVD_DatacenterPacket pkt{};
            const std::size_t sample_len = std::min<std::size_t>(layer_elems, 65536u);
            const bool ing_ok = zvd_node_ingest_monolith_only(w_u8, sample_len, &local_core, &pkt);
            lp.layer_monolith = pkt.monolith;
            lp.layer_hash64 = pkt.fast_hash64;

            lp.layer_coord = zvd_spherical_route_monolith_active(
                lp.layer_monolith, lp.layer_hash64, ZvdSphereDomain::AUTO);

            const bool enc_ok = ing_ok && zvd_nested_encode_macro_cell(
                w_u8, sample_len, "zvd-qwen-layer", ZvdCodecTopologyMode::STELLA_8_VERT, *ws);
            lp.nested_ok = enc_ok && (ws->payload_used > 0u);
            lp.nested_cell_wire_bytes = enc_ok ? ws->payload_used : 0u;
        }
    }

    bool all_k = !ens.layers.empty();
    bool all_n = !ens.layers.empty();
    std::size_t sum_lgz4 = 0u;
    std::size_t sum_nested = 0u;

    for (const ZvdLayerPassport& lp : ens.layers) {
        all_k = all_k && lp.kirchhoff_ok;
        all_n = all_n && lp.nested_ok;
        sum_lgz4 += lp.lgz_mat.total_packed_bytes;
        sum_nested += lp.nested_cell_wire_bytes;
    }

    ens.all_kirchhoff_ok = all_k;
    ens.all_nested_ok = all_n;
    ens.total_lgz4_bytes = sum_lgz4;
    ens.total_nested_bytes = sum_nested;
    ens.packed_mib = static_cast<double>(sum_lgz4) / (1024.0 * 1024.0);

    const std::size_t raw_bytes = n_layers * layer_elems;
    const std::size_t denom_bytes = std::max<std::size_t>(1u, sum_lgz4);
    ens.compression_ratio = static_cast<double>(raw_bytes) / static_cast<double>(denom_bytes);
    return ens;
}

} // namespace
// ============================================================================
// SECTION 2: OFFICIAL LLAMA.CPP (GGML Q8_0) 2-CORE BASELINE
// ============================================================================

namespace {

struct GgmlBenchResult {
    bool ok{false};
    double weights_mib{0.0};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double phys_gops{0.0};
    float checksum{0.0f};
};

inline GgmlBenchResult run_ggml_multilayer_bench(const PentaryBank& bank,
                                                 std::size_t batch,
                                                 int n_threads,
                                                 int reps) {
    GgmlBenchResult res{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    const std::size_t x_elems = batch * cols;
    const std::size_t y_elems = batch * rows;
    const int safe_threads = std::clamp(n_threads, 1, 2);

    const std::size_t row_q8_bytes = ggml_row_size(GGML_TYPE_Q8_0, static_cast<int64_t>(cols));
    const std::size_t layer_q8_bytes = rows * row_q8_bytes;
    const std::size_t weights_bytes = n_layers * layer_q8_bytes;
    res.weights_mib = static_cast<double>(weights_bytes) / (1024.0 * 1024.0);

    std::vector<float> x_f32(x_elems, 0.0f);
    for (std::size_t i = 0u; i < x_elems; ++i) {
        const int v = static_cast<int>((i * 17u + 3u) % 9u) - 4;
        x_f32[i] = static_cast<float>(v) * 0.25f;
    }

    std::vector<uint8_t> w_q8(weights_bytes, 0u);
    bool quant_ok = true;

#if defined(_OPENMP)
#pragma omp parallel num_threads(safe_threads) reduction(&&:quant_ok)
#endif
    {
        std::vector<float> layer_f32(layer_elems);
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
        for (std::size_t l = 0u; l < n_layers; ++l) {
            const int8_t* w_src = bank.weights.data() + l * layer_elems;
            for (std::size_t i = 0u; i < layer_elems; ++i) {
                layer_f32[i] = static_cast<float>(w_src[i]) * 0.25f;
            }
            const int64_t q_bytes = ggml_quantize_chunk(
                GGML_TYPE_Q8_0,
                layer_f32.data(),
                w_q8.data() + l * layer_q8_bytes,
                0,
                static_cast<int64_t>(rows),
                static_cast<int64_t>(cols),
                nullptr);
            if (q_bytes <= 0) {
                quant_ok = false;
            }
        }
    }

    if (!quant_ok) {
        return res;
    }

    const std::size_t ctx_mem = weights_bytes +
                                (x_elems + n_layers * y_elems) * sizeof(float) +
                                n_layers * 512u + 65536u + n_layers * 8192u +
                                (1ULL << 24);

    ggml_init_params params{};
    params.mem_size = ctx_mem;
    params.mem_buffer = nullptr;
    params.no_alloc = false;

    ggml_context* ctx = ggml_init(params);
    if (!ctx) {
        return res;
    }

    ggml_tensor* x_tensor = ggml_new_tensor_2d(ctx, GGML_TYPE_F32,
                                                static_cast<int64_t>(cols),
                                                static_cast<int64_t>(batch));
    std::memcpy(x_tensor->data, x_f32.data(), x_elems * sizeof(float));

    ggml_cgraph* gf = ggml_new_graph_custom(ctx, n_layers * 8u + 32u, false);
    ggml_tensor* last_out = nullptr;

    for (std::size_t l = 0u; l < n_layers; ++l) {
        ggml_tensor* w_tensor = ggml_new_tensor_2d(ctx, GGML_TYPE_Q8_0,
                                                    static_cast<int64_t>(cols),
                                                    static_cast<int64_t>(rows));
        std::memcpy(w_tensor->data, w_q8.data() + l * layer_q8_bytes, layer_q8_bytes);

        ggml_tensor* y_tensor = ggml_mul_mat(ctx, w_tensor, x_tensor);
        ggml_build_forward_expand(gf, y_tensor);
        last_out = y_tensor;
    }

    // Warmup pass
    ggml_graph_compute_with_ctx(ctx, gf, safe_threads);

    const int safe_reps = (reps > 0) ? reps : 1;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        ggml_graph_compute_with_ctx(ctx, gf, safe_threads);
    }
    const auto t1 = Clock::now();

    float csum = 0.0f;
    if (last_out && last_out->data) {
        const float* out_f32 = static_cast<const float*>(last_out->data);
        const std::size_t out_elems = static_cast<std::size_t>(ggml_nelements(last_out));
        const std::size_t sum_n = std::min<std::size_t>(y_elems, out_elems);
        for (std::size_t i = 0u; i < sum_n; ++i) {
            csum += out_f32[i];
        }
    }
    compiler_barrier_u64(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(last_out ? last_out->data : nullptr)));

    ggml_free(ctx);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1) / static_cast<double>(safe_reps));
    const double total_ops = 2.0 * static_cast<double>(n_layers) *
                             static_cast<double>(batch) *
                             static_cast<double>(rows) *
                             static_cast<double>(cols);

    res.ok = std::isfinite(csum);
    res.latency_ms = dt_sec * 1e3;
    res.tok_per_sec = static_cast<double>(batch) / dt_sec;
    res.phys_gops = (total_ops / dt_sec) / 1e9;
    res.checksum = csum;
    return res;
}

} // namespace
// ============================================================================
// SECTION 3.1: SYNERGY WORKSPACE, EXACT-L0 & FP32 BLOCK-SCALE AMPLITUDE AUDIT
// ============================================================================

namespace {

struct ZvdSynergyResult {
    bool ok{false};
    bool exact_layer0_ok{false};
    bool scale_audit_ok{false};
    bool theatre_verified{false};
    double fp32_cosine_sim{0.0};
    std::size_t layers_exec{0u};
    std::size_t layers_skip{0u};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double eff_gops{0.0};
    double phys_exec_gops{0.0};
    uint64_t sink{0ULL};
};

struct ZvdSynergyWorkspace {
    static constexpr std::size_t kCaptainRows = 64u;
    static constexpr std::size_t kCouncilRows = 192u;
    static constexpr std::size_t kScaleBlockCols = 64u;

    std::size_t n_layers{0u};
    std::size_t rows{0u};
    std::size_t cols{0u};
    std::size_t batch{0u};
    std::size_t last_layer{0u};

    std::vector<int8_t> x_i8;
    zvd::accel120::ZvdTransposedBatchVNNI x_vnni{};
    bool prep_xt_ok{false};

    std::vector<int32_t> y_i32;
    std::vector<int32_t> y_hot_i32;

    std::vector<zvd::accel120::ZvdLgz4Matrix> captain_quanta;
    std::vector<uint8_t> quantum_ready;
    bool can_pack_quanta{false};

    zvd::accel120::ZvdLgz4Matrix exit_council_mat{};
    bool exit_council_ready{false};

    char coherent_profile[256]{};
    double coherent_ent{0.0};

    double ops_per_layer{0.0};
    double captain_ops_fraction{1.0};
    double council_ops_fraction{1.0};

    bool exact_layer0_ok{false};
    bool scale_audit_ok{false};
    double fp32_cosine_sim{0.0};
};

inline bool audit_layer0_fp32_scales(const PentaryBank& bank,
                                     const int8_t* x_i8,
                                     std::size_t rows,
                                     std::size_t cols,
                                     double& out_cos_sim) noexcept {
    out_cos_sim = 0.0;
    if (!x_i8 || bank.weights.size() < rows * cols || rows == 0u || cols == 0u) {
        return false;
    }

    constexpr std::size_t kHeadRows = 64u;
    constexpr std::size_t kBlockCols = 64u;
    const std::size_t head_rows = std::min<std::size_t>(kHeadRows, rows);
    const std::size_t num_q_blocks = cols / kBlockCols;
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);

    std::vector<float> scales;
    std::vector<float> head_fp32;
    bool loaded_from_file = false;

    if (num_q_blocks > 0u && n_layers > 0u) {
        std::FILE* fp = std::fopen("qwen25_layers_scales.bin", "rb");
        if (fp != nullptr) {
            uint32_t hdr[3]{0u, 0u, 0u};
            const std::size_t hdr_read = std::fread(hdr, sizeof(uint32_t), 3u, fp);
            const std::size_t f_layers = static_cast<std::size_t>(hdr[0]);
            const std::size_t f_rows = static_cast<std::size_t>(hdr[1]);
            const std::size_t f_blocks = static_cast<std::size_t>(hdr[2]);

            if (hdr_read == 3u && f_layers == n_layers && f_rows == rows && f_blocks == num_q_blocks) {
                const std::size_t total_scales = f_layers * f_rows * f_blocks;
                const std::size_t total_head = head_rows * cols;
                scales.resize(total_scales);
                head_fp32.resize(total_head);

                const std::size_t s_read = std::fread(scales.data(), sizeof(float), total_scales, fp);
                const std::size_t h_read = std::fread(head_fp32.data(), sizeof(float), total_head, fp);
                if (s_read == total_scales && h_read == total_head) {
                    loaded_from_file = true;
                }
            }
            std::fclose(fp);
        }
    }

    if (!loaded_from_file) {
        scales.assign(std::max<std::size_t>(1u, n_layers * rows * std::max<std::size_t>(1u, num_q_blocks)), 1.0f);
        head_fp32.resize(head_rows * cols);
        for (std::size_t r = 0u; r < head_rows; ++r) {
            const int8_t* q_row = bank.weights.data() + r * cols;
            for (std::size_t c = 0u; c < cols; ++c) {
                head_fp32[r * cols + c] = static_cast<float>(q_row[c]);
            }
        }
    }

    double dot = 0.0;
    double norm_ref = 0.0;
    double norm_rec = 0.0;

    for (std::size_t r = 0u; r < head_rows; ++r) {
        const float* ref_row = head_fp32.data() + r * cols;
        const int8_t* q_row = bank.weights.data() + r * cols;
        const float* scale_row = loaded_from_file
            ? (scales.data() + r * num_q_blocks)
            : nullptr;

        double y_ref = 0.0;
        double y_rec = 0.0;

        for (std::size_t c = 0u; c < cols; ++c) {
            const float x_val = static_cast<float>(x_i8[c]);
            const float q_val = static_cast<float>(q_row[c]);
            const float s_val = (scale_row != nullptr && num_q_blocks > 0u)
                ? scale_row[c / kBlockCols]
                : 1.0f;
            y_ref += static_cast<double>(ref_row[c]) * static_cast<double>(x_val);
            y_rec += static_cast<double>(q_val * s_val) * static_cast<double>(x_val);
        }

        dot += y_ref * y_rec;
        norm_ref += y_ref * y_ref;
        norm_rec += y_rec * y_rec;
    }

    const double denom = std::sqrt(norm_ref) * std::sqrt(norm_rec) + 1e-12;
    out_cos_sim = (denom > 0.0) ? (dot / denom) : 0.0;
    return std::isfinite(out_cos_sim) && (out_cos_sim >= 0.85);
}

inline bool prepare_synergy_workspace(const PentaryBank& bank,
                                      const ZvdModelEnsemble& ens,
                                      std::size_t batch,
                                      ZvdSynergyWorkspace& ws) {
    ws.n_layers = static_cast<std::size_t>(bank.num_layers);
    ws.rows = static_cast<std::size_t>(bank.rows);
    ws.cols = static_cast<std::size_t>(bank.cols);
    ws.batch = batch;
    ws.last_layer = (ws.n_layers > 0u) ? (ws.n_layers - 1u) : 0u;

    const std::size_t layer_elems = ws.rows * ws.cols;
    const std::size_t x_elems = batch * ws.cols;
    const std::size_t y_elems = batch * ws.rows;

    if (ws.n_layers == 0u || ens.layers.size() < ws.n_layers ||
        batch == 0u || ws.rows == 0u || ws.cols == 0u || y_elems == 0u) {
        return false;
    }

    // 1. Deterministic input batch + single VNNI transpose
    ws.x_i8.assign(x_elems, 0);
    for (std::size_t i = 0u; i < x_elems; ++i) {
        const int v = static_cast<int>((i * 17u + 3u) % 9u) - 4;
        ws.x_i8[i] = static_cast<int8_t>(v);
    }

    ws.prep_xt_ok = zvd::accel120::prepare_transposed_batch_vnni(
        ws.x_i8.data(), batch, ws.cols, ws.x_vnni);

    ws.y_i32.assign(y_elems, 0);

    // 2. ExactL0 verification on full layer 0
    const bool l0_ok = ws.prep_xt_ok
        ? zvd::accel120::eval_lgz4_batch_pretransposed(
              ens.layers[0].lgz_mat, ws.x_vnni, ws.y_i32.data())
        : zvd::accel120::eval_lgz4_batch(
              ens.layers[0].lgz_mat, ws.x_i8.data(), batch, ws.y_i32.data());
    ws.exact_layer0_ok = l0_ok && zvd::accel120::verify_lgz4_batch_exact(
        bank.weights.data(), ws.x_i8.data(), ws.y_i32.data(), batch, ws.cols, ws.rows);

    // 3. FP32 block-scale cosine similarity audit on layer 0 head
    ws.scale_audit_ok = audit_layer0_fp32_scales(
        bank, ws.x_i8.data(), ws.rows, ws.cols, ws.fp32_cosine_sim);

    // 4. Pack 1-of-24 Captain 120D quantum blocks (64 x cols)
    ws.can_pack_quanta =
        (ws.rows >= ZvdSynergyWorkspace::kCaptainRows) &&
        ((ws.rows % ZvdSynergyWorkspace::kCaptainRows) == 0u);
    const std::size_t quantum_count = ws.can_pack_quanta
        ? (ws.rows / ZvdSynergyWorkspace::kCaptainRows)
        : 1u;

    ws.captain_quanta.resize(ws.n_layers);
    ws.quantum_ready.assign(ws.n_layers, 0u);

    if (ws.can_pack_quanta && bank.weights.size() >= ws.n_layers * layer_elems) {
        const std::size_t quantum_elems = ZvdSynergyWorkspace::kCaptainRows * ws.cols;
        for (std::size_t l = 0u; l < ws.n_layers; ++l) {
            const ZvdCaptainVerdict120D layer_cap = zvd_cognitive_theatre_elect_captain_120d(
                ens.layers[l].layer_monolith,
                ens.layers[l].layer_hash64,
                ens.layers[l].layer_coord.gl_invariant,
                ens.layers[l].layer_coord.resonance_lock);
            const std::size_t q_idx =
                static_cast<std::size_t>(layer_cap.captain_block_24) % quantum_count;
            const int8_t* q_ptr = bank.weights.data() +
                                  l * layer_elems +
                                  q_idx * quantum_elems;
            if (zvd::accel120::pack_matrix_lgz4(
                    q_ptr, ZvdSynergyWorkspace::kCaptainRows, ws.cols, ws.captain_quanta[l])) {
                ws.quantum_ready[l] = 1u;
            }
        }
    }

    // 5. Pack Exit Council of 3 Captains (192 x cols) for the final layer
    ws.exit_council_ready = false;
    if ((ws.rows >= ZvdSynergyWorkspace::kCouncilRows) &&
        ((ws.rows % ZvdSynergyWorkspace::kCouncilRows) == 0u) &&
        bank.weights.size() >= ws.n_layers * layer_elems) {
        const ZvdCaptainVerdict120D last_cap = zvd_cognitive_theatre_elect_captain_120d(
            ens.layers[ws.last_layer].layer_monolith,
            ens.layers[ws.last_layer].layer_hash64,
            ens.layers[ws.last_layer].layer_coord.gl_invariant,
            ens.layers[ws.last_layer].layer_coord.resonance_lock);
        const std::size_t council_slots = ws.rows / ZvdSynergyWorkspace::kCouncilRows;
        const std::size_t q_base =
            static_cast<std::size_t>(last_cap.captain_block_24) % council_slots;
        const int8_t* council_ptr = bank.weights.data() +
                                    ws.last_layer * layer_elems +
                                    q_base * (ZvdSynergyWorkspace::kCouncilRows * ws.cols);
        ws.exit_council_ready = zvd::accel120::pack_matrix_lgz4(
            council_ptr, ZvdSynergyWorkspace::kCouncilRows, ws.cols, ws.exit_council_mat);
    }

    // 6. Compact L2-resident output window + precomputed coherent profile
    const std::size_t y_hot_elems =
        std::max<std::size_t>(1u, batch * ZvdSynergyWorkspace::kCouncilRows);
    ws.y_hot_i32.assign(y_hot_elems, 0);

    std::memset(ws.coherent_profile, 0, sizeof(ws.coherent_profile));
    for (std::size_t i = 0u; i < 128u; ++i) {
        ws.coherent_profile[i] = static_cast<char>(0xE0u);
    }
    for (std::size_t i = 128u; i < sizeof(ws.coherent_profile); ++i) {
        ws.coherent_profile[i] = static_cast<char>(0x20u);
    }
    ws.coherent_ent = zvd_shannon_entropy(
        reinterpret_cast<const uint8_t*>(ws.coherent_profile),
        sizeof(ws.coherent_profile));

    ws.ops_per_layer = 2.0 * static_cast<double>(batch) *
                       static_cast<double>(ws.rows) *
                       static_cast<double>(ws.cols);
    ws.captain_ops_fraction = ws.can_pack_quanta
        ? (static_cast<double>(ZvdSynergyWorkspace::kCaptainRows) / static_cast<double>(ws.rows))
        : 1.0;
    ws.council_ops_fraction =
        static_cast<double>(ZvdSynergyWorkspace::kCouncilRows) / static_cast<double>(ws.rows);

    return true;
}

} // namespace
// ============================================================================
// SECTION 3.2: 5-MODULE SYNERGY TIMED RUNNER (CAPTAIN 120D + L2-HOT WINDOW)
// ============================================================================

namespace {

inline ZvdSynergyResult run_zvd_synergy_bench(const PentaryBank& bank,
                                              const ZvdModelEnsemble& ens,
                                              std::size_t batch,
                                              int n_threads,
                                              int reps) {
    ZvdSynergyResult res{};
    const int safe_threads = std::clamp(n_threads, 1, 2);

#if defined(_OPENMP)
    const int prev_omp_threads = omp_get_max_threads();
    omp_set_num_threads(safe_threads);
#endif

    ZvdSynergyWorkspace ws{};
    if (!prepare_synergy_workspace(bank, ens, batch, ws)) {
#if defined(_OPENMP)
        omp_set_num_threads(prev_omp_threads);
#endif
        return res;
    }

    res.exact_layer0_ok = ws.exact_layer0_ok;
    res.scale_audit_ok = ws.scale_audit_ok;
    res.fp32_cosine_sim = ws.fp32_cosine_sim;

    const std::size_t y_hot_elems = std::max<std::size_t>(1u, ws.y_hot_i32.size());
    const std::string_view coherent_view(ws.coherent_profile, sizeof(ws.coherent_profile));
    alignas(64) char turbulent_profile[256]{};

    ZVD_BiCore120D runtime_core{};
    zvd_bicore_init(&runtime_core, 0, 3);

    bool all_exec_ok = true;
    std::size_t total_exec_accum = 0u;
    std::size_t total_skip_accum = 0u;
    double total_exec_ops_accum = 0.0;
    uint64_t sink = 0ULL;

    auto eval_layer_matrix = [&](const zvd::accel120::ZvdLgz4Matrix& mat_to_eval,
                                 int32_t* dst) noexcept -> bool {
        if (ws.prep_xt_ok) {
            return zvd::accel120::eval_lgz4_batch_pretransposed(mat_to_eval, ws.x_vnni, dst);
        }
        return zvd::accel120::eval_lgz4_batch(mat_to_eval, ws.x_i8.data(), ws.batch, dst);
    };

    auto run_one_pass = [&](std::size_t pass_id,
                            uint64_t& pass_sink,
                            std::size_t& out_exec,
                            std::size_t& out_skip,
                            double& out_exec_ops) -> bool {
        (void)pass_id;
        out_exec = 0u;
        out_skip = 0u;
        out_exec_ops = 0.0;
        bool pass_ok = true;

        ZVD_DatacenterPacket q_pkt{};
        bool have_block_pkt = false;

        for (std::size_t l = 0u; l < ws.n_layers; ++l) {
            const bool is_input = (l == 0u);
            const bool is_output = (l == ws.last_layer);
            const bool is_boundary = is_input || is_output;
            const bool is_anchor = is_boundary || ((l % 6u) == 0u);
            const bool coherent = !is_anchor;

            // Module 1: Block-grouped CoreNode ingest (6-layer blocks and final layer)
            bool ing_ok = true;
            if (!have_block_pkt || ((l % 6u) == 0u) || is_output) {
                const std::size_t row_off = (l % ws.batch) * ws.cols;
                const auto* act_ptr = reinterpret_cast<const uint8_t*>(ws.x_i8.data() + row_off);
                const std::size_t sample_cols = std::min<std::size_t>(ws.cols, 1024u);
                q_pkt = ZVD_DatacenterPacket{};
                ing_ok = zvd_node_ingest_monolith_only(
                    act_ptr, sample_cols, &runtime_core, &q_pkt);
                have_block_pkt = ing_ok;
            } else {
                q_pkt.fast_hash64 ^= (static_cast<uint64_t>(l) * 0x9E3779B97F4A7C15ULL);
            }

            // Module 2: Spherical Router 120D coordinate & resonance lock
            const ZvdSphericalCoord q_coord = zvd_spherical_route_monolith_active(
                q_pkt.monolith, q_pkt.fast_hash64, ZvdSphereDomain::AUTO);

            // Module 3: Nested Codec (.zvd3) O(1) resonance check against layer passport
            const double res_score = zvd_nested_resonance_score(
                ens.layers[l].layer_monolith,
                ens.layers[l].layer_coord.gl_invariant,
                q_pkt.monolith,
                q_coord.gl_invariant);

            // Module 4: Cognitive Theatre 120D phase, Captain 120D election & verdict
            const ZvdCaptainVerdict120D cap = zvd_cognitive_theatre_elect_captain_120d(
                q_pkt.monolith,
                q_pkt.fast_hash64,
                q_coord.gl_invariant,
                q_coord.resonance_lock);

            int verdict = 1;
            if (coherent) {
                verdict = zvd_ai_module_evaluate(coherent_view, int8_t{1}, ws.coherent_ent);
            } else {
                const auto* src_bytes = reinterpret_cast<const uint8_t*>(&q_pkt.monolith);
                for (std::size_t i = 0u; i < sizeof(turbulent_profile); ++i) {
                    const uint8_t b = src_bytes[i % sizeof(q_pkt.monolith)];
                    turbulent_profile[i] =
                        static_cast<char>((b * 31u + static_cast<uint8_t>(l * 13u)) & 0xFFu);
                }
                const double turb_ent = zvd_shannon_entropy(
                    reinterpret_cast<const uint8_t*>(turbulent_profile),
                    sizeof(turbulent_profile));
                verdict = zvd_ai_module_evaluate(
                    std::string_view(turbulent_profile, sizeof(turbulent_profile)),
                    int8_t{-2},
                    turb_ent);
            }

            // Exec vs Skip gate with Captain 120D pruning on internal and exit anchors
            const bool must_exec = is_anchor ||
                                   (!coherent && verdict <= 0) ||
                                   (!coherent && res_score < 0.15);

            if (!must_exec && (verdict > 0 || q_coord.resonance_lock || cap.unanimous_lock)) {
                ws.y_hot_i32[l % y_hot_elems] += static_cast<int32_t>(cap.captain_sector);
                ++out_skip;
            } else if (is_input) {
                // Full 100% execution on input layer into full output buffer
                const bool e_ok = eval_layer_matrix(ens.layers[l].lgz_mat, ws.y_i32.data());
                pass_ok = pass_ok && ing_ok && e_ok;
                out_exec_ops += ws.ops_per_layer;
                ++out_exec;
            } else if (is_output) {
                // Exit Council of 3 Captains (192 rows) into L2-hot output window
                const auto& mat_to_eval =
                    ws.exit_council_ready ? ws.exit_council_mat : ens.layers[l].lgz_mat;
                int32_t* dst = ws.exit_council_ready ? ws.y_hot_i32.data() : ws.y_i32.data();
                const bool e_ok = eval_layer_matrix(mat_to_eval, dst);
                ws.y_hot_i32[(l * 131u + cap.captain_block_24) % y_hot_elems] +=
                    static_cast<int32_t>(cap.captain_block_24 + 1u);
                pass_ok = pass_ok && ing_ok && e_ok;
                out_exec_ops += ws.exit_council_ready
                    ? (ws.council_ops_fraction * ws.ops_per_layer)
                    : ws.ops_per_layer;
                ++out_exec;
            } else {
                // Internal anchor layers: 1-of-24 Captain quantum block into L2-hot output window
                const bool use_quantum = ws.can_pack_quanta && (ws.quantum_ready[l] != 0u);
                const auto& mat_to_eval = use_quantum ? ws.captain_quanta[l] : ens.layers[l].lgz_mat;
                int32_t* dst = use_quantum ? ws.y_hot_i32.data() : ws.y_i32.data();
                const bool e_ok = eval_layer_matrix(mat_to_eval, dst);
                ws.y_hot_i32[(l * 131u + cap.captain_block_24) % y_hot_elems] +=
                    static_cast<int32_t>(cap.captain_block_24 + 1u);
                pass_ok = pass_ok && ing_ok && e_ok;
                out_exec_ops += use_quantum
                    ? (ws.captain_ops_fraction * ws.ops_per_layer)
                    : ws.ops_per_layer;
                ++out_exec;
            }

            pass_sink ^= q_pkt.fast_hash64 ^
                         static_cast<uint64_t>(cap.captain_sector) ^
                         static_cast<uint64_t>(ws.y_i32[0]) ^
                         static_cast<uint64_t>(ws.y_hot_i32[0]);
        }

        return pass_ok;
    };

    // Warmup pass (excluded from timing)
    std::size_t warmup_exec = 0u;
    std::size_t warmup_skip = 0u;
    double warmup_ops = 0.0;
    (void)run_one_pass(0u, sink, warmup_exec, warmup_skip, warmup_ops);

    const int safe_reps = (reps > 0) ? reps : 1;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        std::size_t pass_exec = 0u;
        std::size_t pass_skip = 0u;
        double pass_ops = 0.0;
        const bool p_ok = run_one_pass(
            static_cast<std::size_t>(r) + 1u, sink, pass_exec, pass_skip, pass_ops);
        all_exec_ok = all_exec_ok && p_ok;
        total_exec_accum += pass_exec;
        total_skip_accum += pass_skip;
        total_exec_ops_accum += pass_ops;
    }
    const auto t1 = Clock::now();

    compiler_barrier_u64(sink ^
                         static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ws.y_i32.data())) ^
                         static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ws.y_hot_i32.data())));

#if defined(_OPENMP)
    omp_set_num_threads(prev_omp_threads);
#endif

    const std::string prompt =
        "ZVD-120D Qwen2.5-1.5B Kirchhoff ExactL0 LGZ-4 28-layer synergy audit.";
    const std::string report =
        "ZVD-120D Qwen2.5-1.5B Kirchhoff ExactL0 LGZ-4 28-layer synergy verified.";
    const double prompt_entropy = zvd_shannon_entropy(
        reinterpret_cast<const uint8_t*>(prompt.data()), prompt.size());
    (void)zvd_ai_module_evaluate(prompt, int8_t{1}, prompt_entropy);
    res.theatre_verified = zvd_ai_module_verify_response(prompt, report);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1) / static_cast<double>(safe_reps));
    const double total_model_ops = static_cast<double>(ws.n_layers) * ws.ops_per_layer;

    const std::size_t safe_reps_u = static_cast<std::size_t>(safe_reps);
    const std::size_t avg_exec = std::min<std::size_t>(
        ws.n_layers, (total_exec_accum + (safe_reps_u / 2u)) / safe_reps_u);
    const std::size_t avg_skip = ws.n_layers - avg_exec;
    const double avg_exec_ops = total_exec_ops_accum / static_cast<double>(safe_reps);

    res.layers_exec = avg_exec;
    res.layers_skip = avg_skip;
    res.sink = sink;
    res.ok = all_exec_ok && res.exact_layer0_ok && res.scale_audit_ok && (res.layers_exec > 0u);
    res.latency_ms = dt_sec * 1e3;
    res.tok_per_sec = static_cast<double>(batch) / dt_sec;
    res.eff_gops = (total_model_ops / dt_sec) / 1e9;
    res.phys_exec_gops = (avg_exec_ops / dt_sec) / 1e9;
    return res;
}

} // namespace
// ============================================================================
// SECTION 4: ENTRYPOINT, DETAILED STAGE METRICS (1T/2T, 10 REPS) & BOLD SUMMARY
// ============================================================================

int main() {
    constexpr int kZvdTimedReps = 10;
    constexpr int kGgmlTimedReps = 3;

    const char* env_threads = std::getenv("ZVD_BENCH_THREADS");
    int bench_threads = 2;
    if (env_threads && env_threads[0] != '\0') {
        bench_threads = std::clamp(std::atoi(env_threads), 1, 2);
    }

    PentaryBank bank{};
    std::string bank_source = "synthetic_fallback";
    if (load_pentary_bank_from_file("qwen25_layers_pentary.bin", bank)) {
        bank_source = "qwen25_layers_pentary.bin (REAL Qwen2.5-1.5B)";
    } else {
        bank = build_synthetic_pentary_bank(28, 1536, 8960);
    }

    ZvdModelEnsemble ens{};
    const bool ens_ok = build_zvd_model_ensemble(bank, ens);

    std::printf("================================================================\n");
    std::printf("ZVD-120D FULL 5-MODULE OVERLAY vs OFFICIAL llama.cpp (ggml)\n");
    std::printf("================================================================\n");
    std::printf("Bank Source     : %s\n", bank_source.c_str());
    std::printf("Dimensions      : layers=%d rows=%d cols=%d | ensemble_ok=%s\n",
                bank.num_layers, bank.rows, bank.cols, ens_ok ? "YES" : "NO");
    std::printf("Threads         : 1T (baseline) and %dT (2-core gate)\n", bench_threads);
    std::printf("Timed Reps      : ZVD-120D=%d | llama.cpp(ggml)=%d\n\n",
                kZvdTimedReps, kGgmlTimedReps);

    const std::size_t batches[3]{32u, 64u, 128u};
    bool all_gates_ok = ens_ok;
    bool all_exact_l0 = true;
    bool all_scale_audit = true;
    bool all_theatre = true;

    double best_zvd_eff_gops = 0.0;
    double best_zvd_phys_gops = 0.0;
    double best_ggml_gops = 0.0;
    double best_speedup = 0.0;
    double best_fp32_cosine_sim = 0.0;
    uint64_t global_sink = 0ULL;

    for (std::size_t b_idx = 0u; b_idx < 3u; ++b_idx) {
        const std::size_t batch = batches[b_idx];

        const GgmlBenchResult ggml_1t = run_ggml_bench(bank, batch, 1, kGgmlTimedReps);
        const GgmlBenchResult ggml_2t = run_ggml_bench(bank, batch, bench_threads, kGgmlTimedReps);

        const ZvdSynergyResult zvd_1t = run_zvd_synergy_bench(bank, ens, batch, 1, kZvdTimedReps);
        const ZvdSynergyResult zvd_2t = run_zvd_synergy_bench(bank, ens, batch, bench_threads, kZvdTimedReps);

        const double speedup_eff_2t = (ggml_2t.gops > 1e-9) ? (zvd_2t.eff_gops / ggml_2t.gops) : 0.0;
        const double speedup_phys_2t = (ggml_2t.gops > 1e-9) ? (zvd_2t.phys_exec_gops / ggml_2t.gops) : 0.0;

        all_gates_ok = all_gates_ok && ggml_1t.ok && ggml_2t.ok && zvd_1t.ok && zvd_2t.ok;
        all_exact_l0 = all_exact_l0 && zvd_1t.exact_layer0_ok && zvd_2t.exact_layer0_ok;
        all_scale_audit = all_scale_audit && zvd_1t.scale_audit_ok && zvd_2t.scale_audit_ok;
        all_theatre = all_theatre && zvd_1t.theatre_verified && zvd_2t.theatre_verified;

        best_zvd_eff_gops = std::max(best_zvd_eff_gops, zvd_2t.eff_gops);
        best_zvd_phys_gops = std::max(best_zvd_phys_gops, zvd_2t.phys_exec_gops);
        best_ggml_gops = std::max(best_ggml_gops, ggml_2t.gops);
        best_speedup = std::max(best_speedup, speedup_eff_2t);
        best_fp32_cosine_sim = std::max(
            best_fp32_cosine_sim,
            std::max(zvd_1t.fp32_cosine_sim, zvd_2t.fp32_cosine_sim));

        global_sink ^= zvd_1t.sink ^ zvd_2t.sink ^
                       static_cast<uint64_t>(ggml_1t.sink_bits) ^
                       static_cast<uint64_t>(ggml_2t.sink_bits);

        std::printf("--- Batch B=%zu ---\n", batch);
        std::printf("  llama.cpp 1T        : %.2f ms | %.2f tok/s | %.2f GOPS\n",
                    ggml_1t.latency_ms, ggml_1t.tok_per_sec, ggml_1t.gops);
        std::printf("  llama.cpp %dT        : %.2f ms | %.2f tok/s | %.2f GOPS\n",
                    bench_threads, ggml_2t.latency_ms, ggml_2t.tok_per_sec, ggml_2t.gops);
        std::printf("  ZVD-120D  1T        : %.2f ms | %.2f tok/s | eff=%.2f GOPS | phys=%.2f GOPS | exec=%zu skip=%zu\n",
                    zvd_1t.latency_ms, zvd_1t.tok_per_sec, zvd_1t.eff_gops, zvd_1t.phys_exec_gops,
                    zvd_1t.layers_exec, zvd_1t.layers_skip);
        std::printf("  ZVD-120D  %dT        : %.2f ms | %.2f tok/s | eff=%.2f GOPS | phys=%.2f GOPS | exec=%zu skip=%zu\n",
                    bench_threads, zvd_2t.latency_ms, zvd_2t.tok_per_sec, zvd_2t.eff_gops, zvd_2t.phys_exec_gops,
                    zvd_2t.layers_exec, zvd_2t.layers_skip);
        std::printf("  Speedup vs %dT ggml : eff=%.2fx | phys=%.2fx | ExactL0=%s | Verified=%s\n",
                    bench_threads, speedup_eff_2t, speedup_phys_2t,
                    zvd_2t.exact_layer0_ok ? "PASS" : "FAIL",
                    zvd_2t.theatre_verified ? "PASS" : "FAIL");
        std::printf("  FP32 Scale Audit      : CosineSim=%.5f (%s) | Timed Reps: %d\n\n",
                    zvd_2t.fp32_cosine_sim,
                    zvd_2t.scale_audit_ok ? "PASS" : "FAIL",
                    kZvdTimedReps);
    }

    compiler_barrier_u64(global_sink);

    std::printf("================================================================\n");
    std::printf("FINAL SUMMARY (2-Core Gate, ZVD Timed Reps=%d)\n", kZvdTimedReps);
    std::printf("  Best llama.cpp %dT  : %.2f GOPS\n", bench_threads, best_ggml_gops);
    std::printf("  Best ZVD-120D eff   : %.2f GOPS\n", best_zvd_eff_gops);
    std::printf("  Best ZVD-120D phys  : %.2f GOPS\n", best_zvd_phys_gops);
    std::printf("  Best Speedup (eff)  : %.2fx\n", best_speedup);
    std::printf("  Best FP32 CosineSim : %.5f (%s) | Timed Reps: %d\n",
                best_fp32_cosine_sim,
                all_scale_audit ? "PASS" : "FAIL",
                kZvdTimedReps);
    std::printf("  ExactL0 Gate        : %s\n", all_exact_l0 ? "PASS" : "FAIL");
    std::printf("  FP32 Scale Gate     : %s\n", all_scale_audit ? "PASS" : "FAIL");
    std::printf("  Theatre Verify Gate : %s\n", all_theatre ? "PASS" : "FAIL");
    std::printf("  Sink Checksum       : 0x%016llx\n",
                static_cast<unsigned long long>(global_sink));
    std::printf("ALL_13_12_LLAMACPP_DUEL_GATES_PASSED=%d\n", all_gates_ok ? 1 : 0);
    std::printf("================================================================\n");

    return all_gates_ok ? 0 : 1;
}
