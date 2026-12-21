// ============================================================================
// 13.12_zvd_llamacpp_overlay_bench.cpp
// Head-to-Head Platform Benchmark: Official llama.cpp (ggml Q8_0) vs ZVD-120D
// Overlay (LGZ-4 + Cognitive Theatre 120D) on 28 Qwen2.5-1.5B layers.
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
// SECTION 1: 28-LAYER PENTARY WEIGHT BANK LOADER (Qwen2.5-1.5B)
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

} // namespace
// ============================================================================
// SECTION 2: OFFICIAL LLAMA.CPP (GGML Q8_0) MULTILAYER BASELINE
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

    const std::size_t row_q8_bytes = ggml_row_size(GGML_TYPE_Q8_0, static_cast<int64_t>(cols));
    const std::size_t layer_q8_bytes = rows * row_q8_bytes;
    const std::size_t weights_bytes = n_layers * layer_q8_bytes;
    res.weights_mib = static_cast<double>(weights_bytes) / (1024.0 * 1024.0);

    // Prepare quantized Q8_0 layers and FP32 activations for ggml_mul_mat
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
#pragma omp parallel for schedule(static) num_threads(n_threads)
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
    ggml_graph_compute_with_ctx(ctx, gf, n_threads);

    const int safe_reps = (reps > 0) ? reps : 1;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        ggml_graph_compute_with_ctx(ctx, gf, n_threads);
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
// SECTION 3: ZVD-120D LGZ-4 + COGNITIVE THEATRE HYBRID RUNNER (NO BARRIERS)
// ============================================================================

namespace {

struct ZvdBenchResult {
    bool ok{false};
    bool kirchhoff_ok{false};
    bool exact_layer0_ok{false};
    double packed_mib{0.0};
    double compression_ratio{1.0};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double phys_gops{0.0};
    int arbiter_verdict{0};
    bool theatre_verified{false};
    uint64_t sink{0ULL};
};

inline ZvdBenchResult run_zvd_multilayer_bench(const PentaryBank& bank,
                                                 std::size_t batch,
                                                 int n_threads,
                                                 int reps) {
    ZvdBenchResult res{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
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

    std::vector<int8_t> x_i8(batch * cols, 0);
    for (std::size_t i = 0u; i < x_i8.size(); ++i) {
        const int v = static_cast<int>((i * 17u + 3u) % 9u) - 4;
        x_i8[i] = static_cast<int8_t>(v);
    }
    std::vector<int32_t> y_i32(batch * rows, 0);

    // Exactness check on layer 0
    const bool l0_ok = zvd::accel120::eval_lgz4_batch(
        zvd_layers[0], x_i8.data(), batch, y_i32.data());
    res.exact_layer0_ok = l0_ok && zvd::accel120::verify_lgz4_batch_exact(
        bank.weights.data(), x_i8.data(), y_i32.data(), batch, cols, rows);

    // Cognitive Theatre 120D arbitration on prompt
    const std::string prompt =
        "Evaluate 28-layer Qwen2.5-1.5B pentary LGZ-4 execution against ggml Q8_0 baseline.";
    const double entropy = zvd_shannon_entropy(
        reinterpret_cast<const uint8_t*>(prompt.data()), prompt.size());
    const int verdict = zvd_ai_module_evaluate(prompt, int8_t{1}, entropy);
    res.arbiter_verdict = verdict;

    // Pre-allocate per-thread output buffers to avoid heap allocations in the hot loop
    std::vector<std::vector<int32_t>> thread_y_bufs(
        static_cast<std::size_t>(safe_threads),
        std::vector<int32_t>(batch * rows, 0)
    );

    auto run_once = [&](uint64_t& sink) -> bool {
        bool ok = true;
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) reduction(&&:ok)
#endif
        for (std::size_t l = 0u; l < n_layers; ++l) {
#if defined(_OPENMP)
            const std::size_t tid = static_cast<std::size_t>(omp_get_thread_num()) % thread_y_bufs.size();
#else
            const std::size_t tid = 0u;
#endif
            auto& y_local = thread_y_bufs[tid];
            const bool e_ok = zvd::accel120::eval_lgz4_batch(
                zvd_layers[l], x_i8.data(), batch, y_local.data());
            ok = ok && e_ok;
        }
        sink ^= static_cast<uint64_t>(thread_y_bufs[0][0]) ^ static_cast<uint64_t>(ok ? 1u : 0u);
        return ok;
    };

    uint64_t sink = 0ULL;
    const bool warmup_ok = run_once(sink);
    compiler_barrier_u64(sink);

    const int safe_reps = (reps > 0) ? reps : 1;
    bool reps_ok = warmup_ok;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        reps_ok = reps_ok && run_once(sink);
    }
    const auto t1 = Clock::now();
    compiler_barrier_u64(sink);

    const std::string_view resp_view(
        reinterpret_cast<const char*>(y_i32.data()),
        std::min<std::size_t>(y_i32.size() * sizeof(int32_t), 256u));
    res.theatre_verified = zvd_ai_module_verify_response(prompt, resp_view);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1) / static_cast<double>(safe_reps));
    const double total_ops = static_cast<double>(n_layers) * 2.0 *
                             static_cast<double>(batch) *
                             static_cast<double>(rows) *
                             static_cast<double>(cols);

    res.ok = reps_ok && res.kirchhoff_ok && res.exact_layer0_ok;
    res.latency_ms = dt_sec * 1e3;
    res.tok_per_sec = static_cast<double>(batch) / dt_sec;
    res.phys_gops = (total_ops / dt_sec) / 1e9;
    res.sink = sink;
    return res;
}

} // namespace
// ============================================================================
// SECTION 4: ENTRYPOINT, HEAD-TO-HEAD DUEL & CI GATES
// ============================================================================

int main() {
    const PentaryBank bank = load_pentary_bank("qwen25_layers_pentary.bin");
    std::printf("========================================================================\n");
    std::printf("ZVD-120D vs llama.cpp (ggml Q8_0) — %u-Layer Qwen2.5-1.5B Duel (%s)\n",
                bank.num_layers,
                bank.loaded_from_disk ? "REAL WEIGHTS" : "FALLBACK");
    std::printf("Dimensions: %u layers x %u x %u (Pentary {-2..+2})\n",
                bank.num_layers, bank.rows, bank.cols);
    std::printf("========================================================================\n");

    const std::size_t batches[2] = {64u, 120u};
    bool all_gates_ok = true;

    for (std::size_t b_idx = 0u; b_idx < 2u; ++b_idx) {
        const std::size_t batch = batches[b_idx];
        const GgmlBenchResult ggml_res = run_ggml_multilayer_bench(bank, batch, 4, 2);
        const ZvdBenchResult zvd_res = run_zvd_multilayer_bench(bank, batch, 4, 3);

        const double speedup = zvd_res.latency_ms > 0.0
            ? (ggml_res.latency_ms / zvd_res.latency_ms)
            : 0.0;

        std::printf("\n--- Batch B=%zu (4 threads, measured physical metrics) ---\n", batch);
        std::printf("  ggml (Q8_0)   : %7.2f MiB | %7.2f ms | %8.1f tok/s | %7.2f GOPS\n",
                    ggml_res.weights_mib, ggml_res.latency_ms,
                    ggml_res.tok_per_sec, ggml_res.phys_gops);
        std::printf("  ZVD-120D LGZ-4: %7.2f MiB (%5.2fx) | %7.2f ms | %8.1f tok/s | %7.2f GOPS (%.4f TOPS)\n",
                    zvd_res.packed_mib, zvd_res.compression_ratio,
                    zvd_res.latency_ms, zvd_res.tok_per_sec,
                    zvd_res.phys_gops, zvd_res.phys_gops / 1000.0);
        std::printf("  Speedup vs ggml: %.2fx | Kirchhoff=%s | ExactL0=%s | Arbiter=%d | Verified=%s\n",
                    speedup,
                    zvd_res.kirchhoff_ok ? "PASS" : "FAIL",
                    zvd_res.exact_layer0_ok ? "PASS" : "FAIL",
                    zvd_res.arbiter_verdict,
                    zvd_res.theatre_verified ? "PASS" : "FAIL");

        all_gates_ok = all_gates_ok && ggml_res.ok && zvd_res.ok;
    }

    std::printf("========================================================================\n");
    std::printf("ALL_13_12_LLAMACPP_DUEL_GATES_PASSED=%d\n", all_gates_ok ? 1 : 0);
    std::fflush(stdout);
    return all_gates_ok ? 0 : 1;
}
