// ============================================================================
// ZVD-120D BENCHMARK #1: Datacenter Core + Cognitive Theatre (12-Mask & 81-Tree)
// Author: Vladimir Zavodiuk | Verification & Throughput Suite
// ============================================================================

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>

#ifdef _OPENMP
#include <omp.h>
#endif

// C17 'restrict' compatibility for C++20 unity compilation
#ifndef restrict
#define restrict __restrict__
#endif

// Required integration defines for Layer 0 + Layer 2 Cognitive Theatre
#ifndef ZVD_GLOBAL_SHUTDOWN_DEFINED
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
inline std::atomic<bool> g_zvd_global_shutdown{false};
#endif

#define ZVD_NO_MAIN 1
#define ZVD_HAS_DATACENTER_CORE 1

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "13.11_zvd_datacenter_node_v28_lite.c"
#pragma GCC diagnostic pop

// Minimal pipeline context shim so Cognitive Theatre runs standalone with Layer 0
struct ZvdPipelineContext {
    std::string_view prompt{};
    int8_t gl_invariant{0};
    double entropy{0.0};
    std::string routing_directive{};
};

#include "13.11_zvd_cognitive_theatre.hpp"

int main() {
    std::cout << "====================================================================\n";
    std::cout << " ZVD-120D BENCHMARK #1: Cognitive Theatre + 120D Core\n";
    std::cout << "====================================================================\n";

    zvd_ensure_luts();

    // 1. Functional & Safety VETO Verification
    ZvdCognitiveTheatre120D theatre;
    const std::string_view normal_prompt =
        "Analyze 120D geometric lattice stability and ternary-pentary state convergence.";
    const std::string_view normal_resp =
        "Lattice convergence verified within symmetric bounds [-2, +2].";

    auto res_norm     = theatre.arbitrate_full(normal_prompt, 0, 4.1, true);
    auto res_veto_ent = theatre.arbitrate_full(normal_prompt, 0, 7.95, true);
    auto res_veto_gl  = theatre.arbitrate_full(normal_prompt, -2, 3.5, true);
    bool verify_ok    = zvd_ai_module_verify_response(normal_prompt, normal_resp);

    std::cout << "[CHECK] Normal arbitration verdict : " << res_norm.verdict
              << " (" << res_norm.routing_directive << ")\n";
    std::cout << "[CHECK] High-entropy VETO verdict  : " << res_veto_ent.verdict
              << " (" << res_veto_ent.routing_directive << ")\n";
    std::cout << "[CHECK] GL=-2 invariant VETO       : " << res_veto_gl.verdict
              << " (" << res_veto_gl.routing_directive << ")\n";
    std::cout << "[CHECK] 3-Cycle Response Verify    : " << (verify_ok ? "PASS" : "FAIL") << "\n\n";

    if (res_veto_ent.verdict != -1 || res_veto_gl.verdict != -1 || !verify_ok) {
        std::cerr << "[ERROR] Functional safety check failed!\n";
        return 1;
    }

    // 2. Single-Thread Throughput Benchmark (1,000,000 arbitrations)
    constexpr size_t ITERS_ST = 1'000'000;
    volatile int sink = 0;

    auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < ITERS_ST; ++i) {
        int8_t gl = static_cast<int8_t>((i % 3) - 1);
        double ent = 3.5 + static_cast<double>(i & 7) * 0.3;
        auto r = theatre.arbitrate_full(normal_prompt, gl, ent, true);
        sink += r.verdict;
    }
    auto t1 = std::chrono::steady_clock::now();

    double st_ns = static_cast<double>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    double ns_per_op = st_ns / static_cast<double>(ITERS_ST);
    double st_mops = 1000.0 / ns_per_op;

    std::cout << "[BENCH 1T] 12-Mask + 81-Tree Arbitration (1,000,000 ops):\n";
    std::cout << "           Latency    : " << ns_per_op << " ns / req\n";
    std::cout << "           Throughput : " << st_mops << " M req/sec (1 core)\n\n";

    // 3. Multi-Thread OpenMP Contention Benchmark (4,000,000 arbitrations)
    constexpr size_t ITERS_MT = 4'000'000;
    int threads = 1;
#ifdef _OPENMP
    threads = omp_get_max_threads();
#endif

    auto t2 = std::chrono::steady_clock::now();
#pragma omp parallel
    {
        ZvdCognitiveTheatre120D local_theatre;
        int local_sink = 0;
#pragma omp for schedule(static)
        for (size_t i = 0; i < ITERS_MT; ++i) {
            int8_t gl = static_cast<int8_t>((i % 3) - 1);
            double ent = 3.5 + static_cast<double>(i & 7) * 0.3;
            auto r = local_theatre.arbitrate_full(normal_prompt, gl, ent, true);
            local_sink += r.verdict;
        }
#pragma omp atomic
        sink += local_sink;
    }
    auto t3 = std::chrono::steady_clock::now();

    double mt_sec = std::chrono::duration<double>(t3 - t2).count();
    double mt_mops = (static_cast<double>(ITERS_MT) / 1e6) / mt_sec;

    std::cout << "[BENCH MT] OpenMP Parallel Arbitration (" << threads << " threads, 4,000,000 ops):\n";
    std::cout << "           Total time : " << mt_sec << " sec\n";
    std::cout << "           Throughput : " << mt_mops << " M req/sec\n";
    std::cout << "====================================================================\n";

    return (sink == 123456789) ? 1 : 0;
}
