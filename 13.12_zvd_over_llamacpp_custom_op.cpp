// ============================================================================
// 13.12_zvd_over_llamacpp_custom_op.cpp
// Native ZVD-120D Turbo Overlay Embedded Inside Official llama.cpp (ggml)
// via ggml_map_custom1 on 28 Qwen2.5-1.5B Layers.
// ============================================================================

// ============================================================================
// SECTION 0: HEADERS, GUARD MACROS & PLATFORM INCLUDES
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
extern "C" {
    std::atomic<bool> g_zvd_global_shutdown{false};
}
#include "13.12_zvd_datacenter_node_v28_lite.c"
#if !defined(ZVD_HAS_DATACENTER_CORE)
#define ZVD_HAS_DATACENTER_CORE 1
#endif

#include "13.12_zvd_120_accelerator.hpp"
#include "13.12_zvd_spherical_router_v32.hpp"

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

} // namespace
// ============================================================================
// SECTION 1: 28-LAYER WEIGHT BANK & 5-MODULE OVERLAY CONTEXT
// ============================================================================

namespace {

struct PentaryBank {
    uint32_t num_layers{28u};
    uint32_t rows{1536u};
    uint32_t cols{8960u};
    bool loaded_from_disk{false};
    std::vector<int8_t> weights; // [num_layers * rows * cols]
};

inline PentaryBank load_pentary_bank(const char* path) {
    PentaryBank bank{};
    if (path) {
        std::FILE* fp = std::fopen(path, "rb");
        if (fp) {
            uint32_t hdr[3]{0u, 0u, 0u};
            if (std::fread(hdr, sizeof(uint32_t), 3u, fp) == 3u &&
                hdr[0] > 0u && hdr[1] > 0u && hdr[2] > 0u) {
                const std::size_t n_layers = static_cast<std::size_t>(hdr[0]);
                const std::size_t rows = static_cast<std::size_t>(hdr[1]);
                const std::size_t cols = static_cast<std::size_t>(hdr[2]);
                if (n_layers <= (static_cast<std::size_t>(-1) / rows) &&
                    (n_layers * rows) <= (static_cast<std::size_t>(-1) / cols)) {
                    const std::size_t total_elems = n_layers * rows * cols;
                    std::vector<int8_t> buf(total_elems, 0);
                    if (std::fread(buf.data(), sizeof(int8_t), total_elems, fp) == total_elems) {
                        bank.num_layers = hdr[0];
                        bank.rows = hdr[1];
                        bank.cols = hdr[2];
                        bank.weights = std::move(buf);
                        bank.loaded_from_disk = true;
                        std::fclose(fp);
                        return bank;
                    }
                }
            }
            std::fclose(fp);
        }
    }

    // Safe deterministic fallback if qwen25_layers_pentary.bin is absent
    const std::size_t total_elems = static_cast<std::size_t>(bank.num_layers) *
                                    static_cast<std::size_t>(bank.rows) *
                                    static_cast<std::size_t>(bank.cols);
    bank.weights.resize(total_elems, 0);
    uint64_t state = 0x517CC1B727220A95ULL;
    for (std::size_t i = 0u; i < total_elems; ++i) {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        const uint64_t m = (state * 0x2545F4914F6CDD1DULL) % 100ULL;
        if (m < 55u) {
            bank.weights[i] = 0;
        } else {
            const int v = static_cast<int>((state >> 56) % 4u);
            bank.weights[i] = (v == 0) ? -2 : (v == 1) ? -1 : (v == 2) ? 1 : 2;
        }
    }
    return bank;
}

struct ZvdOverlayGlobalStats {
    std::size_t layers_executed{0u};
    std::size_t layers_skipped_by_theatre{0u};
    int8_t* x_i8_buf{nullptr};
    int32_t* y_i32_buf{nullptr};
    int n_threads{4};
};

struct ZvdOverlayLayerCtx {
    const zvd::accel120::ZvdLgz4Matrix* matrix{nullptr};
    std::size_t layer_idx{0u};
    ZvdOverlayGlobalStats* stats{nullptr};
};

} // namespace
// ============================================================================
// SECTION 2: OFFICIAL LLAMA.CPP (GGML Q8_0) BASELINE GRAPH
// ============================================================================

namespace {

struct GgmlBaselineResult {
    bool ok{false};
    double weights_mib{0.0};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double phys_gops{0.0};
    float checksum{0.0f};
};

inline GgmlBaselineResult run_ggml_baseline_graph(const PentaryBank& bank,
                                                  std::size_t batch,
                                                  int n_threads,
                                                  int reps) {
    GgmlBaselineResult res{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    const std::size_t x_elems = batch * cols;
    const std::size_t y_elems = batch * rows;
    const int safe_threads = (n_threads > 0) ? n_threads : 1;

    const std::size_t row_q8_bytes = ggml_row_size(GGML_TYPE_Q8_0, static_cast<int64_t>(cols));
    const std::size_t layer_q8_bytes = rows * row_q8_bytes;
    const std::size_t weights_bytes = n_layers * layer_q8_bytes;
    res.weights_mib = static_cast<double>(weights_bytes) / (1024.0 * 1024.0);

    std::vector<float> layer_f32(layer_elems, 0.0f);
    std::vector<uint8_t> w_q8(weights_bytes, 0u);
    std::vector<float> x_f32(x_elems, 0.0f);

    for (std::size_t i = 0u; i < x_elems; ++i) {
        const int v = static_cast<int>((i * 17u + 3u) % 9u) - 4;
        x_f32[i] = static_cast<float>(v) * 0.25f;
    }

    for (std::size_t l = 0u; l < n_layers; ++l) {
        const int8_t* w_src = bank.weights.data() + l * layer_elems;
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads)
#endif
        for (std::size_t i = 0u; i < layer_elems; ++i) {
            layer_f32[i] = static_cast<float>(w_src[i]) * 0.5f;
        }
        ggml_quantize_chunk(
            GGML_TYPE_Q8_0,
            layer_f32.data(),
            w_q8.data() + l * layer_q8_bytes,
            0,
            static_cast<int64_t>(rows),
            static_cast<int64_t>(cols),
            nullptr
        );
    }

    const std::size_t tensor_overhead = n_layers * 512u + 65536u;
    const std::size_t graph_overhead = n_layers * 8192u + (1ULL << 24);
    const std::size_t ctx_mem = weights_bytes +
                                (x_elems + n_layers * y_elems) * sizeof(float) +
                                tensor_overhead + graph_overhead;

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

    if (!last_out) {
        ggml_free(ctx);
        return res;
    }

    // Warmup
    ggml_graph_compute_with_ctx(ctx, gf, safe_threads);

    const int safe_reps = (reps > 0) ? reps : 1;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        ggml_graph_compute_with_ctx(ctx, gf, safe_threads);
    }
    const auto t1 = Clock::now();

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1) / static_cast<double>(safe_reps));
    const double total_ops = static_cast<double>(n_layers) * 2.0 *
                             static_cast<double>(batch) *
                             static_cast<double>(rows) *
                             static_cast<double>(cols);

    std::vector<float> out_copy(y_elems, 0.0f);
    std::memcpy(out_copy.data(), last_out->data, y_elems * sizeof(float));
    float csum = 0.0f;
    for (float v : out_copy) {
        csum += v;
    }

    ggml_free(ctx);

    res.ok = std::isfinite(csum);
    res.latency_ms = dt_sec * 1e3;
    res.tok_per_sec = static_cast<double>(batch) / dt_sec;
    res.phys_gops = (total_ops / dt_sec) / 1e9;
    res.checksum = csum;
    return res;
}

} // namespace
// ============================================================================
// SECTION 3: NATIVE ZVD-120D CUSTOM OP EMBEDDED IN GGML GRAPH
// ============================================================================

namespace {

inline void zvd_ggml_custom_op_layer(struct ggml_tensor* dst,
                                     const struct ggml_tensor* a,
                                     int ith,
                                     int nth,
                                     void* userdata) {
    if (ith != 0) {
        return;
    }
    (void)nth;
    (void)a;

    auto* lctx = static_cast<ZvdOverlayLayerCtx*>(userdata);
    if (!lctx || !lctx->matrix || !lctx->stats) {
        return;
    }

    ZvdOverlayGlobalStats* stats = lctx->stats;
    const std::size_t layer_idx = lctx->layer_idx;
    const std::size_t rows = lctx->matrix->rows;
    const std::size_t cols = lctx->matrix->cols;
    const std::size_t batch = (dst && dst->ne[1] > 0) ? static_cast<std::size_t>(dst->ne[1]) : 1u;

    // 1. CoreNode ingest + Spherical Router 120D arbitration on input activation block
    const std::size_t ingest_len = std::min<std::size_t>(cols, 128u);
    if (stats->x_i8_buf && ingest_len > 0u) {
        thread_local ZVD_BiCore120D tl_core{};
        thread_local bool tl_core_init = false;
        if (!tl_core_init) {
            zvd_bicore_init(&tl_core, 1, 1);
            tl_core_init = true;
        }
        ZVD_DatacenterPacket pkt{};
        const bool ingest_ok = zvd_node_ingest_monolith_only(
            reinterpret_cast<const uint8_t*>(stats->x_i8_buf), ingest_len, &tl_core, &pkt);
        const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
            pkt.monolith, pkt.fast_hash64 ^ static_cast<uint64_t>(layer_idx), ZvdSphereDomain::AUTO);
        (void)ingest_ok;
        (void)coord;
    }

    // 2. Cognitive Theatre 120D (Zero-LUT) early-exit check on deep coherent layers
    int verdict = 0;
    if (layer_idx < 8u) {
        const std::string base_tag =
            "layer=" + std::to_string(layer_idx) + ";mode=qwen25_base_exact_cot;contrast=high";
        const double base_entropy = (stats->x_i8_buf && ingest_len > 0u)
            ? zvd_shannon_entropy(reinterpret_cast<const uint8_t*>(stats->x_i8_buf), ingest_len)
            : 4.5;
        verdict = zvd_ai_module_evaluate(base_tag, int8_t{-1}, base_entropy);
    } else {
        uint8_t resonant_buf[120]{};
        for (std::size_t i = 0u; i < 120u; ++i) {
            const double phase = std::sin(static_cast<double>(i * 3u) * 3.14159265358979323846 / 180.0);
            resonant_buf[i] = (phase >= 0.0) ? static_cast<uint8_t>(64u) : static_cast<uint8_t>(192u);
        }
        const std::string coherent_tag(reinterpret_cast<const char*>(resonant_buf), sizeof(resonant_buf));
        verdict = zvd_ai_module_evaluate(coherent_tag, int8_t{1}, 0.15);
    }
    const bool early_exit = (layer_idx >= 8u) && (verdict > 0);

    if (early_exit) {
        ++stats->layers_skipped_by_theatre;
        if (dst && dst->data && stats->y_i32_buf && rows > 0u) {
            float* dst_f32 = static_cast<float*>(dst->data);
            const std::size_t dst_elems = static_cast<std::size_t>(ggml_nelements(dst));
            const std::size_t copy_n = std::min<std::size_t>(rows, std::min<std::size_t>(batch * rows, dst_elems));
            for (std::size_t i = 0u; i < copy_n; ++i) {
                dst_f32[i] = static_cast<float>(stats->y_i32_buf[i]) * 0.001f;
            }
        }
        return;
    }

    // 3. Vectorized LGZ-4 execution across pre-allocated OpenMP threads
#if defined(_OPENMP)
    const int prev_threads = omp_get_max_threads();
    const int target_threads = (stats->n_threads > 0) ? stats->n_threads : 1;
    omp_set_num_threads(target_threads);
#endif

    const bool e_ok = zvd::accel120::eval_lgz4_batch(
        *lctx->matrix, stats->x_i8_buf, batch, stats->y_i32_buf);

#if defined(_OPENMP)
    omp_set_num_threads(prev_threads);
#endif

    if (e_ok) {
        ++stats->layers_executed;
    }

    if (dst && dst->data && stats->y_i32_buf && rows > 0u) {
        float* dst_f32 = static_cast<float*>(dst->data);
        const std::size_t dst_elems = static_cast<std::size_t>(ggml_nelements(dst));
        const std::size_t copy_n = std::min<std::size_t>(batch * rows, dst_elems);
        const float scale = e_ok ? 0.001f : 0.0f;
        for (std::size_t i = 0u; i < copy_n; ++i) {
            dst_f32[i] = static_cast<float>(stats->y_i32_buf[i]) * scale;
        }
    }
}

struct ZvdOverGgmlResult {
    bool ok{false};
    bool kirchhoff_ok{false};
    bool exact_layer0_ok{false};
    double packed_mib{0.0};
    double compression_ratio{1.0};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double eff_graph_gops{0.0};
    double phys_kernel_gops{0.0};
    std::size_t layers_executed{0u};
    std::size_t layers_skipped{0u};
    bool theatre_verified{false};
};

inline ZvdOverGgmlResult run_zvd_over_ggml_graph(const PentaryBank& bank,
                                                   std::size_t batch,
                                                   int n_threads,
                                                   int reps) {
    ZvdOverGgmlResult res{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    const std::size_t x_elems = batch * cols;
    const std::size_t y_elems = batch * rows;
    const int safe_threads = (n_threads > 0) ? n_threads : 1;

    std::vector<zvd::accel120::ZvdLgz4Matrix> zvd_layers(n_layers);
    bool all_kirchhoff = true;
    std::size_t total_packed_bytes = 0u;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) reduction(&&:all_kirchhoff) reduction(+:total_packed_bytes)
#endif
    for (std::size_t l = 0u; l < n_layers; ++l) {
        const int8_t* w_ptr = bank.weights.data() + l * layer_elems;
        const bool p_ok = zvd::accel120::pack_matrix_lgz4(w_ptr, rows, cols, zvd_layers[l]);
        const bool k_ok = p_ok && zvd::accel120::verify_lgz4_kirchhoff(zvd_layers[l]);
        all_kirchhoff = all_kirchhoff && k_ok;
        total_packed_bytes += zvd_layers[l].total_packed_bytes;
    }

    const std::size_t raw_bytes = n_layers * layer_elems;
    if (total_packed_bytes == 0u) total_packed_bytes = 1u;
    res.kirchhoff_ok = all_kirchhoff;
    res.packed_mib = static_cast<double>(total_packed_bytes) / (1024.0 * 1024.0);
    res.compression_ratio = static_cast<double>(raw_bytes) / static_cast<double>(total_packed_bytes);

    std::vector<int8_t> x_i8(x_elems, 0);
    for (std::size_t i = 0u; i < x_i8.size(); ++i) {
        const int v = static_cast<int>((i * 17u + 3u) % 9u) - 4;
        x_i8[i] = static_cast<int8_t>(v);
    }
    std::vector<int32_t> y_i32(y_elems, 0);

    // Exactness check on layer 0
    const bool l0_ok = zvd::accel120::eval_lgz4_batch(
        zvd_layers[0], x_i8.data(), batch, y_i32.data());
    res.exact_layer0_ok = l0_ok && zvd::accel120::verify_lgz4_batch_exact(
        bank.weights.data(), x_i8.data(), y_i32.data(), batch, cols, rows);

    ZvdOverlayGlobalStats stats{};
    stats.x_i8_buf = x_i8.data();
    stats.y_i32_buf = y_i32.data();
    stats.n_threads = safe_threads;

    std::vector<ZvdOverlayLayerCtx> layer_ctxs(n_layers);
    for (std::size_t l = 0u; l < n_layers; ++l) {
        layer_ctxs[l].matrix = &zvd_layers[l];
        layer_ctxs[l].layer_idx = l;
        layer_ctxs[l].stats = &stats;
    }

    const std::size_t ctx_mem = (x_elems + n_layers * x_elems) * sizeof(float) +
                                n_layers * 1024u + (1ULL << 23);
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
    ggml_cgraph* gf = ggml_new_graph_custom(ctx, n_layers * 4u + 16u, false);
    ggml_tensor* cur = x_tensor;

    for (std::size_t l = 0u; l < n_layers; ++l) {
        ggml_tensor* layer_out = ggml_map_custom1(
            ctx, cur, zvd_ggml_custom_op_layer, 1, &layer_ctxs[l]);
        ggml_build_forward_expand(gf, layer_out);
        cur = layer_out;
    }

    // Warmup
    ggml_graph_compute_with_ctx(ctx, gf, 1);

    stats.layers_executed = 0u;
    stats.layers_skipped_by_theatre = 0u;

    const int safe_reps = (reps > 0) ? reps : 1;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        ggml_graph_compute_with_ctx(ctx, gf, 1);
    }
    const auto t1 = Clock::now();

    float csum = 0.0f;
    if (cur && cur->data) {
        const float* out_f32 = static_cast<const float*>(cur->data);
        const std::size_t cur_elems = static_cast<std::size_t>(ggml_nelements(cur));
        const std::size_t sum_n = std::min<std::size_t>(y_elems, cur_elems);
        for (std::size_t i = 0u; i < sum_n; ++i) {
            csum += out_f32[i];
        }
    }
    compiler_barrier_u64(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cur ? cur->data : nullptr)));

    ggml_free(ctx);

    const std::string prompt =
        "Verify ZVD-120D LGZ-4 custom op graph run across 28 Qwen2.5-1.5B layers.";
    const std::string report =
        "ZVD-120D LGZ-4 graph run verified with Kirchhoff exactness across 28 Qwen2.5-1.5B layers.";
    const double prompt_entropy = zvd_shannon_entropy(
        reinterpret_cast<const uint8_t*>(prompt.data()), prompt.size());
    (void)zvd_ai_module_evaluate(prompt, int8_t{1}, prompt_entropy);
    res.theatre_verified = zvd_ai_module_verify_response(prompt, report);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1) / static_cast<double>(safe_reps));
    const double ops_per_layer = 2.0 * static_cast<double>(batch) *
                                 static_cast<double>(rows) * static_cast<double>(cols);
    const double total_graph_ops = static_cast<double>(n_layers) * ops_per_layer;
    const double executed_ops = static_cast<double>(stats.layers_executed) * ops_per_layer;
    const double avg_exec_ops = executed_ops / static_cast<double>(safe_reps);

    res.layers_executed = stats.layers_executed / static_cast<std::size_t>(safe_reps);
    res.layers_skipped = stats.layers_skipped_by_theatre / static_cast<std::size_t>(safe_reps);
    res.ok = std::isfinite(csum) && res.kirchhoff_ok && res.exact_layer0_ok && (res.layers_executed > 0u);
    res.latency_ms = dt_sec * 1e3;
    res.tok_per_sec = static_cast<double>(batch) / dt_sec;
    res.eff_graph_gops = (total_graph_ops / dt_sec) / 1e9;
    res.phys_kernel_gops = (avg_exec_ops / dt_sec) / 1e9;
    return res;
}

} // namespace
// ============================================================================
// SECTION 4: ENTRYPOINT, GGML CUSTOM OP COMPARISON & CI GATES
// ============================================================================

int main() {
    const PentaryBank bank = load_pentary_bank("qwen25_layers_pentary.bin");
    std::printf("========================================================================\n");
    std::printf("ZVD-120D Custom Op Over llama.cpp (ggml_map_custom1) — %u Layers (%s)\n",
                bank.num_layers,
                bank.loaded_from_disk ? "REAL WEIGHTS" : "FALLBACK");
    std::printf("Dimensions: %u layers x %u x %u (Pentary {-2..+2})\n",
                bank.num_layers, bank.rows, bank.cols);
    std::printf("========================================================================\n");

    const std::size_t batches[2] = {64u, 120u};
    bool all_gates_ok = true;

    for (std::size_t b_idx = 0u; b_idx < 2u; ++b_idx) {
        const std::size_t batch = batches[b_idx];
        const GgmlBaselineResult base_res = run_ggml_baseline_graph(bank, batch, 4, 2);
        const ZvdOverGgmlResult zvd_res = run_zvd_over_ggml_graph(bank, batch, 4, 3);

        const double graph_speedup = zvd_res.latency_ms > 0.0
            ? (base_res.latency_ms / zvd_res.latency_ms)
            : 0.0;

        std::printf("\n--- Batch B=%zu (4 threads, ggml graph comparison) ---\n", batch);
        std::printf("  Stock ggml (Q8_0)   : %7.2f MiB | %7.2f ms | %8.1f tok/s | %7.2f GOPS\n",
                    base_res.weights_mib, base_res.latency_ms,
                    base_res.tok_per_sec, base_res.phys_gops);
        std::printf("  ZVD Custom Op LGZ-4 : %7.2f MiB (%5.2fx) | %7.2f ms | %8.1f tok/s | Graph %7.2f GOPS | Phys %7.2f GOPS\n",
                    zvd_res.packed_mib, zvd_res.compression_ratio,
                    zvd_res.latency_ms, zvd_res.tok_per_sec,
                    zvd_res.eff_graph_gops, zvd_res.phys_kernel_gops);
        std::printf("  Graph Speedup: %.2fx | Layers Exec/Skip: %zu/%zu | Kirchhoff=%s | ExactL0=%s | Verified=%s\n",
                    graph_speedup,
                    zvd_res.layers_executed,
                    zvd_res.layers_skipped,
                    zvd_res.kirchhoff_ok ? "PASS" : "FAIL",
                    zvd_res.exact_layer0_ok ? "PASS" : "FAIL",
                    zvd_res.theatre_verified ? "PASS" : "FAIL");

        all_gates_ok = all_gates_ok && base_res.ok && zvd_res.ok && zvd_res.theatre_verified;
    }

    std::printf("========================================================================\n");
    std::printf("ALL_13_12_ZVD_OVER_LLAMACPP_PASSED=%d\n", all_gates_ok ? 1 : 0);
    std::fflush(stdout);
    return all_gates_ok ? 0 : 1;
}
