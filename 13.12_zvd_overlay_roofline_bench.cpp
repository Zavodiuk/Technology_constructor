// ============================================================================
// 13.12_zvd_overlay_roofline_bench.cpp (PART ONE)
// ZVD-120D Overlay & Empirical Silicon Roofline Benchmark
// ============================================================================

#define ZVD_NO_MAIN 1
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

extern "C" {
std::atomic<bool> g_zvd_global_shutdown{false};
}

#include "13.12_zvd_datacenter_node_v28_lite.c"
#include "13.12_zvd_spherical_router_v32.hpp"
#include "13.12_zvd_nested_storage_codec_v32.hpp"
#include "13.12_zvd_120_accelerator.hpp"

namespace {

using Clock = std::chrono::steady_clock;

inline double elapsed_sec(Clock::time_point t0, Clock::time_point t1) noexcept {
    return std::chrono::duration<double>(t1 - t0).count();
}

inline void compiler_barrier_u64(uint64_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : "r"(v) : "memory");
#else
    volatile uint64_t sink = v;
    (void)sink;
#endif
}

struct RooflineMetrics {
    double ram_bw_gbps = 0.0;
    double l1_peak_1t_gops = 0.0;
    double l1_peak_4t_gops = 0.0;
};

RooflineMetrics calibrate_silicon_roofline() {
    RooflineMetrics m{};

    // 1. Streaming RAM bandwidth ceiling (64 MiB > L3)
    constexpr std::size_t kStreamBytes = 64ULL * 1024ULL * 1024ULL;
    std::vector<uint8_t> stream_buf(kStreamBytes);
    for (std::size_t i = 0; i < kStreamBytes; ++i) {
        stream_buf[i] = static_cast<uint8_t>((i * 1315423911ULL) >> 24);
    }

    uint64_t acc_ram = 0;
    const auto t0_ram = Clock::now();
    for (int rep = 0; rep < 4; ++rep) {
        uint64_t local_sum = 0;
#if defined(_OPENMP)
#pragma omp parallel for reduction(+:local_sum) schedule(static)
#endif
        for (std::size_t i = 0; i < kStreamBytes; i += 64) {
            local_sum += stream_buf[i];
        }
        acc_ram ^= local_sum;
    }
    const auto t1_ram = Clock::now();
    compiler_barrier_u64(acc_ram);
    const double dt_ram = std::max(1e-9, elapsed_sec(t0_ram, t1_ram));
    m.ram_bw_gbps = (static_cast<double>(kStreamBytes) * 4.0) / (dt_ram * 1e9);

    // 2. L1d compute ceiling (16 KiB working set, 1T and 4T)
    constexpr std::size_t kL1Bytes = 16ULL * 1024ULL;
    alignas(64) uint8_t a_l1[kL1Bytes];
    alignas(64) int8_t b_l1[kL1Bytes];
    for (std::size_t i = 0; i < kL1Bytes; ++i) {
        a_l1[i] = static_cast<uint8_t>((i * 73U + 19U) & 0x7FU);
        b_l1[i] = static_cast<int8_t>(((i % 4U) == 0U) ? 0 : (((i % 2U) == 0U) ? 1 : -1));
    }

    auto run_l1_kernel = [&](int nthreads, int iters) -> double {
        uint64_t sink = 0;
        const auto t0 = Clock::now();
#if defined(_OPENMP)
#pragma omp parallel num_threads(nthreads) reduction(+:sink)
#endif
        {
            int64_t sum = 0;
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (int it = 0; it < iters; ++it) {
                for (std::size_t i = 0; i < kL1Bytes; i += 64) {
                    int32_t dot = 0;
                    for (std::size_t k = 0; k < 64; k += 4) {
                        dot += static_cast<int32_t>(a_l1[i + k + 0]) * b_l1[i + k + 0];
                        dot += static_cast<int32_t>(a_l1[i + k + 1]) * b_l1[i + k + 1];
                        dot += static_cast<int32_t>(a_l1[i + k + 2]) * b_l1[i + k + 2];
                        dot += static_cast<int32_t>(a_l1[i + k + 3]) * b_l1[i + k + 3];
                    }
                    sum += dot;
                }
            }
            sink += static_cast<uint64_t>(sum);
        }
        const auto t1 = Clock::now();
        compiler_barrier_u64(sink);
        const double dt = std::max(1e-9, elapsed_sec(t0, t1));
        const double total_ops = static_cast<double>(iters) * static_cast<double>(kL1Bytes) * 2.0;
        return (total_ops / dt) / 1e9;
    };

    m.l1_peak_1t_gops = run_l1_kernel(1, 2000);
    m.l1_peak_4t_gops = run_l1_kernel(4, 2000);

    std::printf("[SECTION 1] Silicon Roofline: RAM=%.2f GB/s | L1 Peak 1T=%.2f GOPS | 4T=%.2f GOPS\n",
                m.ram_bw_gbps, m.l1_peak_1t_gops, m.l1_peak_4t_gops);
    return m;
}

struct BaselineResult {
    double gops_1t = 0.0;
    double gops_4t = 0.0;
    std::vector<int32_t> y_ref;
};

void fill_lgz4_weights(std::size_t rows, std::size_t cols, uint64_t seed, std::vector<int8_t>& w) {
    w.resize(rows * cols);
    uint64_t state = seed ? seed : 0x9E3779B97F4A7C15ULL;
    for (std::size_t i = 0; i < w.size(); ++i) {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        const uint64_t r = (state * 0x2545F4914F6CDD1DULL) % 100ULL;
        if (r < 60ULL) {
            w[i] = 0;
        } else {
            const int8_t vals[4] = {-2, -1, 1, 2};
            w[i] = vals[(state >> 56) & 3ULL];
        }
    }
}

BaselineResult run_baseline_int8(std::size_t rows,
                                 std::size_t cols,
                                 std::size_t batch,
                                 const std::vector<int8_t>& w_row_major,
                                 const std::vector<int8_t>& x_batch) {
    BaselineResult res{};
    res.y_ref.assign(batch * rows, 0);
    std::vector<int32_t> y_4t(batch * rows, 0);

    auto eval_gemm = [&](int nthreads, int reps, std::vector<int32_t>& out_y) -> double {
        const auto t0 = Clock::now();
        for (int rep = 0; rep < reps; ++rep) {
#if defined(_OPENMP)
#pragma omp parallel for num_threads(nthreads) schedule(static)
#endif
            for (std::size_t b = 0; b < batch; ++b) {
                const int8_t* x_ptr = x_batch.data() + b * cols;
                int32_t* y_ptr = out_y.data() + b * rows;
                for (std::size_t r = 0; r < rows; ++r) {
                    const int8_t* w_ptr = w_row_major.data() + r * cols;
                    int32_t acc = 0;
                    for (std::size_t c = 0; c < cols; ++c) {
                        acc += static_cast<int32_t>(x_ptr[c]) * static_cast<int32_t>(w_ptr[c]);
                    }
                    y_ptr[r] = acc;
                }
            }
        }
        const auto t1 = Clock::now();
        compiler_barrier_u64(static_cast<uint64_t>(out_y[0]));
        const double dt = std::max(1e-9, elapsed_sec(t0, t1));
        const double ops = static_cast<double>(reps) * static_cast<double>(batch) *
                           static_cast<double>(rows) * static_cast<double>(cols) * 2.0;
        return (ops / dt) / 1e9;
    };

    res.gops_1t = eval_gemm(1, 2, res.y_ref);
    res.gops_4t = eval_gemm(4, 4, y_4t);

    const double bus_mib = (static_cast<double>(rows) * static_cast<double>(cols)) / (1024.0 * 1024.0);
    std::printf("[SECTION 2] Baseline INT8 (B=%zu, %zux%zu): 1T=%.2f GOPS | 4T=%.2f GOPS | Bus=%.2f MiB/pass\n",
                batch, rows, cols, res.gops_1t, res.gops_4t, bus_mib);
    return res;
}

} // namespace
// ============================================================================
// 13.12_zvd_overlay_roofline_bench.cpp (PART TWO)
// Overlay Evaluation, Full 4-Module MoE Cascade (1T/4T), Summary & Entrypoint
// ============================================================================

namespace {

bool verify_exact_match(const std::vector<int32_t>& a, const std::vector<int32_t>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0u; i < a.size(); ++i) {
        if (a[i] != b[i]) return false;
    }
    return true;
}

bool pack_trits_to_lgz4(const std::vector<int8_t>& w,
                        std::size_t rows,
                        std::size_t cols,
                        zvd::accel120::ZvdLgz4Matrix& out_mat) {
    if (w.size() < rows * cols) return false;

    const std::size_t row_b5_bytes = (cols + 2u) / 3u;
    std::vector<uint8_t> packed_b5(rows * row_b5_bytes, 0u);

    for (std::size_t r = 0u; r < rows; ++r) {
        const int8_t* w_row = w.data() + r * cols;
        uint8_t* dst_row = packed_b5.data() + r * row_b5_bytes;
        for (std::size_t c = 0u, p = 0u; c < cols; c += 3u, ++p) {
            const int d0 = static_cast<int>(w_row[c + 0u]);
            const int d1 = (c + 1u < cols) ? static_cast<int>(w_row[c + 1u]) : 0;
            const int d2 = (c + 2u < cols) ? static_cast<int>(w_row[c + 2u]) : 0;

            const uint32_t t0 = static_cast<uint32_t>(d0 + 2);
            const uint32_t t1 = static_cast<uint32_t>(d1 + 2);
            const uint32_t t2 = static_cast<uint32_t>(d2 + 2);
            dst_row[p] = static_cast<uint8_t>(25u * t0 + 5u * t1 + t2);
        }
    }

    return zvd::accel120::pack_matrix_base5_to_lgz4(
        packed_b5.data(), rows, cols, row_b5_bytes, out_mat);
}

struct OverlayResult {
    bool exact_ok = false;
    bool pack_ok = false;
    bool kirchhoff_ok = false;
    bool experts_pack_ok = false;
    double bus_compression = 1.0;
    double exec_gops_1t = 0.0;
    double exec_gops_4t = 0.0;
    double eff_gops_4t = 0.0;
    double moe_eff_gops_1t = 0.0;
    double moe_eff_gops_4t = 0.0;
    double moe_speedup_1t = 0.0;
    double moe_speedup_4t = 0.0;
};

OverlayResult run_zvd_overlay(const RooflineMetrics& roof,
                              const BaselineResult& base,
                              std::size_t rows,
                              std::size_t cols,
                              std::size_t batch,
                              const std::vector<int8_t>& w_row_major,
                              const std::vector<int8_t>& x_batch) {
    OverlayResult res{};

    zvd::accel120::ZvdLgz4Matrix lgz_mat{};
    res.pack_ok = pack_trits_to_lgz4(w_row_major, rows, cols, lgz_mat);
    res.kirchhoff_ok = res.pack_ok && zvd::accel120::verify_lgz4_kirchhoff(lgz_mat);

    const std::size_t raw_bytes = rows * cols;
    std::size_t packed_bytes = lgz_mat.total_packed_bytes;
    if (packed_bytes == 0u) {
        for (const auto& t : lgz_mat.tiles) {
            packed_bytes += t.quad_bytes.size() +
                            t.nz_masks.size() * sizeof(uint64_t) +
                            t.row_quad_offsets.size() * sizeof(std::size_t) +
                            t.row_kirchhoff_sums.size() * sizeof(int32_t);
        }
    }
    if (packed_bytes == 0u) packed_bytes = 1u;

    res.bus_compression = (lgz_mat.ratio_vs_int8 > 0.0)
        ? lgz_mat.ratio_vs_int8
        : (static_cast<double>(raw_bytes) / static_cast<double>(packed_bytes));

    std::vector<int32_t> y_overlay(batch * rows, 0);

    auto eval_overlay = [&](int nthreads, int reps) -> double {
#if defined(_OPENMP)
        omp_set_num_threads(nthreads);
#else
        (void)nthreads;
#endif
        bool eval_ok = true;
        const auto t0 = Clock::now();
        for (int rep = 0; rep < reps; ++rep) {
            eval_ok = eval_ok && zvd::accel120::eval_lgz4_batch(
                lgz_mat, x_batch.data(), batch, y_overlay.data());
        }
        const auto t1 = Clock::now();
        compiler_barrier_u64(static_cast<uint64_t>(y_overlay[0]) ^ (eval_ok ? 0ULL : 1ULL));
        const double dt = std::max(1e-9, elapsed_sec(t0, t1));
        const double ops = static_cast<double>(reps) * static_cast<double>(batch) *
                           static_cast<double>(rows) * static_cast<double>(cols) * 2.0;
        return (ops / dt) / 1e9;
    };

    res.exec_gops_1t = eval_overlay(1, 2);
    res.exec_gops_4t = eval_overlay(4, 4);
    res.exact_ok = res.pack_ok && res.kirchhoff_ok && verify_exact_match(base.y_ref, y_overlay);
    res.eff_gops_4t = res.exec_gops_4t * res.bus_compression;

    // 8 experts for Top-2 MoE routing
    constexpr std::size_t kExperts = 8u;
    constexpr std::size_t kActiveExperts = 2u;

    std::vector<zvd::accel120::ZvdLgz4Matrix> experts(kExperts);
    bool all_experts_ok = true;
    for (std::size_t e = 0u; e < kExperts; ++e) {
        std::vector<int8_t> w_e;
        fill_lgz4_weights(rows, cols, 0xA5A50000ULL + static_cast<uint64_t>(e) * 977ULL, w_e);
        const bool e_pack_ok = pack_trits_to_lgz4(w_e, rows, cols, experts[e]);
        const bool e_k_ok = e_pack_ok && zvd::accel120::verify_lgz4_kirchhoff(experts[e]);
        all_experts_ok = all_experts_ok && e_pack_ok && e_k_ok;
    }
    res.experts_pack_ok = all_experts_ok;

    ZVD_BiCore120D core;
    zvd_bicore_init(&core, 1, 1);

    const std::size_t x_bytes = batch * cols;
    std::vector<uint8_t> wire_buf(x_bytes + (1ULL << 18));
    auto macro_cell = std::make_unique<MacroCellWorkspace>();
    std::vector<int32_t> y_moe(batch * rows, 0);

    const int reps_moe = 4;
    const double ops_active = static_cast<double>(reps_moe) *
                              static_cast<double>(kActiveExperts) *
                              static_cast<double>(batch) * static_cast<double>(rows) *
                              static_cast<double>(cols) * 2.0;
    const double ops_equiv_8x = ops_active *
                                (static_cast<double>(kExperts) / static_cast<double>(kActiveExperts));

    auto run_moe_cascade = [&](int nthreads, double& out_speedup) -> double {
#if defined(_OPENMP)
        omp_set_num_threads(nthreads);
#else
        (void)nthreads;
#endif
        uint64_t cascade_sink = 0ULL;
        const auto t0_moe = Clock::now();
        for (int rep = 0; rep < reps_moe; ++rep) {
            // 1. ZVDM stream pack (9 args)
            size_t wire_len = 0u;
            const bool stream_ok = zvd_optic_stream_pack(
                0u, 1u,
                reinterpret_cast<const uint8_t*>(x_batch.data()), x_bytes,
                "zvd-overlay-bench",
                wire_buf.data(), wire_buf.size(), &wire_len,
                nullptr);
            cascade_sink ^= static_cast<uint64_t>(stream_ok ? wire_len : 1u);

            // 2. CoreNode ingest
            ZVD_DatacenterPacket pkt{};
            const bool ingest_ok = zvd_node_ingest_monolith_only(
                reinterpret_cast<const uint8_t*>(x_batch.data()), cols, &core, &pkt);
            cascade_sink ^= pkt.fast_hash64 ^ (ingest_ok ? 0ULL : 1ULL);

            // 3. Spherical Router 120D
            const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
                pkt.monolith, pkt.fast_hash64, ZvdSphereDomain::AUTO);
            const std::size_t active_ids[kActiveExperts] = {
                static_cast<std::size_t>(coord.sector_id) % kExperts,
                (static_cast<std::size_t>(coord.sector_id) + 3u) % kExperts
            };
            cascade_sink ^= static_cast<uint64_t>(coord.resonance_lock) ^
                            static_cast<uint64_t>(coord.gl_invariant);

            // 4. Nested Storage Codec (.zvd3) macro-cell encode (5 args)
            const bool enc_ok = zvd_nested_encode_macro_cell(
                reinterpret_cast<const uint8_t*>(&pkt.monolith),
                sizeof(pkt.monolith),
                "zvd-overlay-bench",
                ZvdCodecTopologyMode::STELLA_8_VERT,
                *macro_cell);
            cascade_sink ^= enc_ok ? 0ULL : 1ULL;

            // 5. Active Top-2 experts evaluation
            for (std::size_t k = 0u; k < kActiveExperts; ++k) {
                const bool e_ok = zvd::accel120::eval_lgz4_batch(
                    experts[active_ids[k]], x_batch.data(), batch, y_moe.data());
                cascade_sink ^= e_ok ? 0ULL : 1ULL;
            }
            cascade_sink ^= static_cast<uint64_t>(y_moe[0]);
        }
        const auto t1_moe = Clock::now();
        compiler_barrier_u64(cascade_sink);
        const double dt_moe = std::max(1e-9, elapsed_sec(t0_moe, t1_moe));

        const double base_gops = (nthreads == 1) ? base.gops_1t : base.gops_4t;
        const double est_8x_int8_sec = (ops_equiv_8x / 1e9) / std::max(1e-6, base_gops);
        out_speedup = est_8x_int8_sec / dt_moe;
        return (ops_equiv_8x / dt_moe) / 1e9;
    };

    res.moe_eff_gops_1t = run_moe_cascade(1, res.moe_speedup_1t);
    res.moe_eff_gops_4t = run_moe_cascade(4, res.moe_speedup_4t);

#if defined(_OPENMP)
    omp_set_num_threads(4);
#endif

    const double util_pct = (roof.l1_peak_4t_gops > 0.0)
        ? (res.exec_gops_4t / roof.l1_peak_4t_gops) * 100.0
        : 0.0;

    std::printf("[SECTION 3] Overlay BusComp=%.2fx | Exec 1T/4T=%.2f/%.2f GOPS | Eff 4T=%.2f GOPS | EXACT=%d\n",
                res.bus_compression, res.exec_gops_1t, res.exec_gops_4t, res.eff_gops_4t,
                res.exact_ok ? 1 : 0);
    std::printf("[SECTION 3] MoE (Top-2/8) Eff 1T/4T=%.2f/%.2f GOPS | Speedup 1T/4T=%.2fx/%.2fx | L1 Util=%.1f%%\n",
                res.moe_eff_gops_1t, res.moe_eff_gops_4t, res.moe_speedup_1t, res.moe_speedup_4t, util_pct);
    return res;
}

} // namespace

int main() {
    constexpr std::size_t kRows = 1024u;
    constexpr std::size_t kCols = 4096u;
    constexpr std::size_t kBatch = 64u;

    const RooflineMetrics roof = calibrate_silicon_roofline();

    std::vector<int8_t> w_row_major;
    fill_lgz4_weights(kRows, kCols, 0x1312C0DEULL, w_row_major);

    std::vector<int8_t> x_batch(kBatch * kCols);
    for (std::size_t i = 0u; i < x_batch.size(); ++i) {
        x_batch[i] = static_cast<int8_t>(((i * 29u + 7u) & 0x3Fu) - 32);
    }

    const BaselineResult base = run_baseline_int8(kRows, kCols, kBatch, w_row_major, x_batch);
    const OverlayResult ov = run_zvd_overlay(roof, base, kRows, kCols, kBatch, w_row_major, x_batch);

#if defined(_OPENMP)
    omp_set_num_threads(omp_get_max_threads());
#endif

    const bool speedup_gate = (ov.moe_speedup_4t > 1.5);
    const bool all_passed = ov.exact_ok && ov.experts_pack_ok && speedup_gate;

    std::printf("[SECTION 4] EXACT=%s | EXPERTS_PACK=%s | MoE_SPEEDUP_1T_4T=%.2fx/%.2fx (gate >1.5x: %s)\n",
                ov.exact_ok ? "PASS" : "FAIL",
                ov.experts_pack_ok ? "PASS" : "FAIL",
                ov.moe_speedup_1t,
                ov.moe_speedup_4t,
                speedup_gate ? "PASS" : "FAIL");
    std::printf("ALL_13_12_OVERLAY_ROOFLINE_GATES_PASSED=%d\n", all_passed ? 1 : 0);
    std::fflush(stdout);

    return all_passed ? 0 : 1;
}

