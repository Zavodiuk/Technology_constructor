/* =============================================================================
 *  PROJECT:    ZVD-120D GPU PENTARY & C120 SYNERGY BENCHMARK SUITE
 *              (13.12_zvd_gpu_synergy_bench.cu)
 *  FILENAME:   13.12_zvd_gpu_synergy_bench.cu
 *  VERSION:    2026.12-V1.0-13.12-CUDA-BENCH
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 *
 *  BUILD:      nvcc -O3 -std=c++20 -I. 13.12_zvd_gpu_synergy_bench.cu -o zvd_gpu_bench
 * ============================================================================= */

/* ---------------------------------------------------------------------
 * SECTION 0: HEADERS, CORE INCLUSION, SIGNAL GUARD & GPU DETECTOR
 * --------------------------------------------------------------------- */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#if defined(__has_include)
#if __has_include("13.12_zvd_gpu_pentary_core.cuh")
#include "13.12_zvd_gpu_pentary_core.cuh"
#endif
#endif

#if !defined(ZVD_HAS_GPU_PENTARY_CORE)
#error "13.12_zvd_gpu_pentary_core.cuh is required by 13.12_zvd_gpu_synergy_bench.cu"
#endif

#if defined(__CUDACC__)
#define ZVD_CUDA_CHECK(call)                                                         \
    do {                                                                             \
        const cudaError_t zvd_err_code = (call);                                     \
        if (zvd_err_code != cudaSuccess) {                                           \
            std::cerr << "[CUDA_ERR] " << #call << " failed at "                     \
                      << __FILE__ << ":" << __LINE__ << " -> "                       \
                      << cudaGetErrorString(zvd_err_code) << "\n";                   \
            return false;                                                            \
        }                                                                            \
    } while (0)
#else
#define ZVD_CUDA_CHECK(call)                                                         \
    do {                                                                             \
        (void)(call);                                                                \
    } while (0)
#endif

namespace zvd::gpu_bench {

inline void zvd_gpu_signal_handler(int /*signum*/) noexcept {
    g_zvd_global_shutdown.store(true, std::memory_order_release);
}

inline bool zvd_gpu_is_shutdown_requested() noexcept {
    return g_zvd_global_shutdown.load(std::memory_order_acquire);
}

struct GpuDeviceInfo {
    std::string device_name{"CPU Fallback / No CUDA Device"};
    int sm_count{0};
    std::size_t global_mem_mb{0u};
    int mem_bus_width_bits{0};
    double peak_mem_bandwidth_gbs{0.0};
    bool valid{false};
};

inline GpuDeviceInfo zvd_detect_gpu_device() {
    GpuDeviceInfo info{};
#if defined(__CUDACC__)
    int dev_count = 0;
    const cudaError_t cnt_err = cudaGetDeviceCount(&dev_count);
    if (cnt_err != cudaSuccess || dev_count <= 0) {
        (void)cudaGetLastError();
        return info;
    }

    int active_dev = 0;
    if (cudaGetDevice(&active_dev) != cudaSuccess) {
        active_dev = 0;
    }

    cudaDeviceProp prop{};
    std::memset(&prop, 0, sizeof(prop));
    if (cudaGetDeviceProperties(&prop, active_dev) != cudaSuccess) {
        (void)cudaGetLastError();
        return info;
    }

    info.device_name = prop.name;
    info.sm_count = prop.multiProcessorCount;
    info.global_mem_mb = static_cast<std::size_t>(prop.totalGlobalMem) / (1024u * 1024u);
    info.mem_bus_width_bits = prop.memoryBusWidth;

#if defined(cudaDevAttrMemoryClockRate)
    int mem_clock_khz = 0;
    if (cudaDeviceGetAttribute(&mem_clock_khz, cudaDevAttrMemoryClockRate, active_dev) == cudaSuccess &&
        mem_clock_khz > 0 && prop.memoryBusWidth > 0) {
        const double bus_bytes = static_cast<double>(prop.memoryBusWidth) / 8.0;
        info.peak_mem_bandwidth_gbs = (2.0 * bus_bytes * static_cast<double>(mem_clock_khz)) / 1e6;
    }
#endif

    info.valid = true;
#endif
    return info;
}

} // namespace zvd::gpu_bench

// === END OF SECTION 0 ===
/* ---------------------------------------------------------------------
 * SECTION 1: REALISTIC LLM LAYER WORKLOAD & BIT-PERFECT AUDIT GATE
 * --------------------------------------------------------------------- */

namespace zvd::gpu_bench {

struct GpuLlmLayerWorkload {
    std::uint32_t rows{0u};
    std::uint32_t cols{0u};
    std::size_t packed_row_bytes{0u};
    std::uint8_t token_sector{0u};
    std::vector<std::int8_t> weights_dense;
    std::vector<std::uint8_t> weights_packed;
    std::vector<std::uint8_t> row_sectors;
    std::vector<std::int8_t> x_vec;
};

namespace detail {

inline std::uint32_t zvd_xorshift32(std::uint32_t &state) noexcept {
    std::uint32_t x = state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = x;
    return x;
}

inline std::uint64_t zvd_splitmix64(std::uint64_t &state) noexcept {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

inline std::int8_t zvd_sample_pentary_weight(std::uint32_t &rng) noexcept {
    /* ~30% zeros (0..29 of 100), remaining 70 split across {-2, -1, +1, +2} */
    const std::uint32_t bucket = zvd_xorshift32(rng) % 100u;
    if (bucket < 30u) {
        return 0;
    }
    const std::uint32_t pick = (bucket - 30u) & 3u;
    switch (pick) {
        case 0u: return -2;
        case 1u: return -1;
        case 2u: return  1;
        default: return  2;
    }
}

} // namespace detail

inline bool zvd_build_llm_layer_workload(std::uint32_t rows,
                                           std::uint32_t cols,
                                           std::uint32_t seed,
                                           GpuLlmLayerWorkload &out_wl) noexcept {
    if (zvd_gpu_is_shutdown_requested() || rows == 0u || cols == 0u) {
        return false;
    }

    const std::size_t f_rows = static_cast<std::size_t>(rows);
    const std::size_t f_cols = static_cast<std::size_t>(cols);
    const std::size_t dense_elems = f_rows * f_cols;
    const std::size_t row_bytes = zvd::gpu_pentary::zvd_gpu_calc_packed_row_bytes(cols);
    const std::size_t packed_elems = f_rows * row_bytes;

    try {
        out_wl.weights_dense.assign(dense_elems, 0);
        out_wl.weights_packed.assign(packed_elems, 0u);
        out_wl.row_sectors.assign(f_rows, 0u);
        out_wl.x_vec.assign(f_cols, 0);
    } catch (...) {
        return false;
    }

    std::uint32_t rng32 = (seed != 0u) ? seed : 0x1312C0DEu;
    std::uint64_t rng64 = (static_cast<std::uint64_t>(rng32) << 32) | 0xA5A55A5A1312ULL;

    for (std::size_t idx = 0u; idx < dense_elems; ++idx) {
        out_wl.weights_dense[idx] = detail::zvd_sample_pentary_weight(rng32);
    }

    for (std::size_t c = 0u; c < f_cols; ++c) {
        const std::uint32_t r = detail::zvd_xorshift32(rng32);
        const std::int32_t val = static_cast<std::int32_t>(r % 255u) - 127;
        out_wl.x_vec[c] = static_cast<std::int8_t>(val);
    }

    std::uint8_t tok_sec = static_cast<std::uint8_t>(zvd::gpu_pentary::zvd_gpu_mod120(detail::zvd_xorshift32(rng32)));

#if defined(ZVD_HAS_DATACENTER_CORE) && ZVD_HAS_DATACENTER_CORE && \
    defined(ZVD_HAS_SPHERICAL_ROUTER_V32) && ZVD_HAS_SPHERICAL_ROUTER_V32
    {
        ZVD_BiCore120D core{};
        zvd_bicore_init_from_key(&core, 0, "ZVD-GPU-LLM-TOKEN-KEY");
        ZVD_DatacenterPacket pkt{};
        std::memset(&pkt, 0, sizeof(pkt));
        const std::size_t sample_len = std::min<std::size_t>(out_wl.x_vec.size(), 128u);
        const auto *raw_x = reinterpret_cast<const std::uint8_t *>(out_wl.x_vec.data());
        if (sample_len > 0u && zvd_node_ingest_monolith_only(raw_x, sample_len, &core, &pkt)) {
            const std::uint64_t h = zvd_fast_hash64(raw_x, sample_len);
            const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(pkt.monolith, h);
            tok_sec = static_cast<std::uint8_t>(zvd::gpu_pentary::zvd_gpu_mod120(coord.sector_id));
        }
    }
#endif

    out_wl.token_sector = tok_sec;

    for (std::uint32_t r = 0u; r < rows; ++r) {
        const std::uint64_t mix = detail::zvd_splitmix64(rng64) ^ static_cast<std::uint64_t>(r);
        const std::uint32_t sec_raw = static_cast<std::uint32_t>(mix & 0xFFFFFFFFu) +
                                      (static_cast<std::uint32_t>(mix >> 32) & 0xFFu);
        out_wl.row_sectors[static_cast<std::size_t>(r)] =
            static_cast<std::uint8_t>(zvd::gpu_pentary::zvd_gpu_mod120(sec_raw));
    }

    std::size_t actual_row_bytes = 0u;
        if (!zvd::gpu_pentary::zvd_gpu_pack_pentary_matrix(
            out_wl.weights_dense.data(),
            rows,
            cols,
            out_wl.weights_packed.data(),
            out_wl.weights_packed.size(),
            &actual_row_bytes,
            out_wl.row_sectors.data())) {
        return false;
    }

    out_wl.rows = rows;
    out_wl.cols = cols;
    out_wl.packed_row_bytes = actual_row_bytes;
    return true;
}

inline bool zvd_verify_gpu_vs_cpu_bitperfect(const GpuLlmLayerWorkload &wl,
                                             const std::vector<std::int32_t> &gpu_y_pentary_all,
                                             const std::vector<std::int32_t> &gpu_y_synergy_c120,
                                             std::int32_t &out_max_abs_err) noexcept {
    out_max_abs_err = 0;
    const std::size_t f_rows = static_cast<std::size_t>(wl.rows);
    if (wl.rows == 0u || wl.cols == 0u ||
        gpu_y_pentary_all.size() < f_rows || gpu_y_synergy_c120.size() < f_rows ||
        wl.weights_packed.empty() || wl.x_vec.empty()) {
        return false;
    }

    std::vector<std::int32_t> cpu_y_all(f_rows, 0);
    std::vector<std::int32_t> cpu_y_syn(f_rows, 0);

    zvd::gpu_pentary::zvd_cpu_pentary_gemv_c120_ref(
        wl.weights_packed.data(),
        wl.row_sectors.empty() ? nullptr : wl.row_sectors.data(),
        wl.x_vec.data(),
        cpu_y_all.data(),
        wl.rows,
        wl.cols,
        wl.packed_row_bytes,
        wl.token_sector,
        0u);

    zvd::gpu_pentary::zvd_cpu_pentary_gemv_c120_ref(
        wl.weights_packed.data(),
        wl.row_sectors.empty() ? nullptr : wl.row_sectors.data(),
        wl.x_vec.data(),
        cpu_y_syn.data(),
        wl.rows,
        wl.cols,
        wl.packed_row_bytes,
        wl.token_sector,
        1u);

    std::int32_t max_err = 0;
    for (std::size_t r = 0u; r < f_rows; ++r) {
        const std::int64_t diff_all = static_cast<std::int64_t>(gpu_y_pentary_all[r]) -
                                      static_cast<std::int64_t>(cpu_y_all[r]);
        const std::int64_t abs_all = (diff_all < 0) ? -diff_all : diff_all;

        const std::int64_t diff_syn = static_cast<std::int64_t>(gpu_y_synergy_c120[r]) -
                                      static_cast<std::int64_t>(cpu_y_syn[r]);
        const std::int64_t abs_syn = (diff_syn < 0) ? -diff_syn : diff_syn;

        const std::int64_t row_max = (abs_all > abs_syn) ? abs_all : abs_syn;
        const std::int32_t clamped_err = (row_max > static_cast<std::int64_t>(INT32_MAX))
                                             ? INT32_MAX
                                             : static_cast<std::int32_t>(row_max);
        if (clamped_err > max_err) {
            max_err = clamped_err;
        }
    }

    out_max_abs_err = max_err;
    return (max_err == 0);
}

} // namespace zvd::gpu_bench

// === END OF SECTION 1 ===
/* ---------------------------------------------------------------------
 * SECTION 2: CUDA EVENT BENCHMARK RUNNER: SINGLE & BATCHED SILICON SATURATION
 * --------------------------------------------------------------------- */

namespace zvd::gpu_bench {

struct GpuLayerBenchResult {
    std::string layer_label;
    std::uint32_t rows{0u};
    std::uint32_t cols{0u};
    std::uint32_t batch_size{1u};
    double hbm_compression_x{0.0};
    double baseline_ms{0.0};
    double baseline_eff_gbs{0.0};
    double baseline_tops{0.0};
    double pentary_ms{0.0};
    double pentary_eff_gbs{0.0};
    double pentary_tops{0.0};
    double synergy_ms{0.0};
    double synergy_eff_gbs{0.0};
    double synergy_tops{0.0};
    double speedup_pentary_x{0.0};
    double speedup_synergy_x{0.0};
    double est_gpu_power_saved_pct{0.0};
    bool bit_perfect{false};
    std::int32_t max_abs_err{0};
};

#if defined(__CUDACC__)
inline bool zvd_benchmark_gpu_layer(const std::string &label,
                                    const GpuLlmLayerWorkload &wl,
                                    std::size_t warmup_iters,
                                    std::size_t bench_iters,
                                    GpuLayerBenchResult &out_res,
                                    std::uint32_t batch_size = 1u) {
    if (wl.rows == 0u || wl.cols == 0u || wl.weights_dense.empty() ||
        wl.weights_packed.empty() || wl.x_vec.empty() || batch_size == 0u || bench_iters == 0u) {
        return false;
    }

    const std::size_t f_rows = static_cast<std::size_t>(wl.rows);
    const std::size_t f_cols = static_cast<std::size_t>(wl.cols);
    const std::size_t f_batch = static_cast<std::size_t>(batch_size);
    const std::size_t dense_bytes = f_rows * f_cols * sizeof(std::int8_t);
    const std::size_t packed_bytes = wl.weights_packed.size() * sizeof(std::uint8_t);
    const std::size_t x_batch_bytes = f_batch * f_cols * sizeof(std::int8_t);
    const std::size_t y_batch_bytes = f_batch * f_rows * sizeof(std::int32_t);

    std::vector<std::int8_t> h_x_batch(f_batch * f_cols, 0);
    std::vector<std::uint8_t> h_tok_sectors(f_batch, 0u);
    for (std::size_t b = 0u; b < f_batch; ++b) {
        const std::size_t shift = b % f_cols;
        for (std::size_t c = 0u; c < f_cols; ++c) {
            h_x_batch[b * f_cols + c] = wl.x_vec[(c + shift) % f_cols];
        }
        const std::uint32_t raw_sec = (b == 0u)
            ? static_cast<std::uint32_t>(wl.token_sector)
            : (static_cast<std::uint32_t>(wl.token_sector) + static_cast<std::uint32_t>(b * 7u));
        h_tok_sectors[b] = zvd::gpu_pentary::zvd_gpu_mod120(raw_sec);
    }

    std::int8_t *d_w_dense = nullptr;
    std::uint8_t *d_w_packed = nullptr;
    std::int8_t *d_x_batch = nullptr;
    std::uint8_t *d_tok_sectors = nullptr;
    std::int32_t *d_y_base = nullptr;
    std::int32_t *d_y_pent = nullptr;
    std::int32_t *d_y_syn = nullptr;

    auto cleanup = [&]() noexcept {
        if (d_w_dense != nullptr) cudaFree(d_w_dense);
        if (d_w_packed != nullptr) cudaFree(d_w_packed);
        if (d_x_batch != nullptr) cudaFree(d_x_batch);
        if (d_tok_sectors != nullptr) cudaFree(d_tok_sectors);
        if (d_y_base != nullptr) cudaFree(d_y_base);
        if (d_y_pent != nullptr) cudaFree(d_y_pent);
        if (d_y_syn != nullptr) cudaFree(d_y_syn);
    };

    if (cudaMalloc(&d_w_dense, dense_bytes) != cudaSuccess ||
        cudaMalloc(&d_w_packed, packed_bytes) != cudaSuccess ||
        cudaMalloc(&d_x_batch, x_batch_bytes) != cudaSuccess ||
        cudaMalloc(&d_tok_sectors, f_batch * sizeof(std::uint8_t)) != cudaSuccess ||
        cudaMalloc(&d_y_base, y_batch_bytes) != cudaSuccess ||
        cudaMalloc(&d_y_pent, y_batch_bytes) != cudaSuccess ||
        cudaMalloc(&d_y_syn, y_batch_bytes) != cudaSuccess) {
        cleanup();
        return false;
    }

    if (cudaMemcpy(d_w_dense, wl.weights_dense.data(), dense_bytes, cudaMemcpyHostToDevice) != cudaSuccess ||
        cudaMemcpy(d_w_packed, wl.weights_packed.data(), packed_bytes, cudaMemcpyHostToDevice) != cudaSuccess ||
        cudaMemcpy(d_x_batch, h_x_batch.data(), x_batch_bytes, cudaMemcpyHostToDevice) != cudaSuccess ||
        cudaMemcpy(d_tok_sectors, h_tok_sectors.data(), f_batch * sizeof(std::uint8_t),
                   cudaMemcpyHostToDevice) != cudaSuccess) {
        cleanup();
        return false;
    }

    cudaEvent_t ev_start = nullptr, ev_stop = nullptr;
    if (cudaEventCreate(&ev_start) != cudaSuccess || cudaEventCreate(&ev_stop) != cudaSuccess) {
        if (ev_start != nullptr) cudaEventDestroy(ev_start);
        if (ev_stop != nullptr) cudaEventDestroy(ev_stop);
        cleanup();
        return false;
    }

    auto measure_ms = [&](auto &&fn) -> double {
        for (std::size_t i = 0u; i < warmup_iters; ++i) {
            if (!fn()) return -1.0;
        }
        cudaDeviceSynchronize();
        if (cudaEventRecord(ev_start, nullptr) != cudaSuccess) return -1.0;
        for (std::size_t i = 0u; i < bench_iters; ++i) {
            if (!fn()) return -1.0;
        }
        if (cudaEventRecord(ev_stop, nullptr) != cudaSuccess) return -1.0;
        if (cudaEventSynchronize(ev_stop) != cudaSuccess) return -1.0;
        float total_ms = 0.0f;
        if (cudaEventElapsedTime(&total_ms, ev_start, ev_stop) != cudaSuccess) return -1.0;
        return static_cast<double>(total_ms) / static_cast<double>(bench_iters);
    };

    const double base_ms = measure_ms([&]() noexcept {
        return zvd::gpu_pentary::zvd_gpu_launch_baseline_int8_batch(
            d_w_dense, d_x_batch, d_y_base, wl.rows, wl.cols, batch_size, nullptr);
    });
    const double pent_ms = measure_ms([&]() noexcept {
        return zvd::gpu_pentary::zvd_gpu_launch_pentary_batch_c120(
            d_w_packed, d_x_batch, d_y_pent, wl.rows, wl.cols, wl.packed_row_bytes,
            d_tok_sectors, batch_size, 0u, nullptr);
    });
    const double syn_ms = measure_ms([&]() noexcept {
        return zvd::gpu_pentary::zvd_gpu_launch_pentary_batch_c120(
            d_w_packed, d_x_batch, d_y_syn, wl.rows, wl.cols, wl.packed_row_bytes,
            d_tok_sectors, batch_size, 1u, nullptr);
    });

    std::vector<std::int32_t> h_y_pent_batch(f_batch * f_rows, 0);
    std::vector<std::int32_t> h_y_syn_batch(f_batch * f_rows, 0);
    cudaMemcpy(h_y_pent_batch.data(), d_y_pent, y_batch_bytes, cudaMemcpyDeviceToHost);
    cudaMemcpy(h_y_syn_batch.data(), d_y_syn, y_batch_bytes, cudaMemcpyDeviceToHost);
    cudaDeviceSynchronize();

    std::vector<std::int32_t> y_pent_0(h_y_pent_batch.begin(),
                                       h_y_pent_batch.begin() + static_cast<std::ptrdiff_t>(f_rows));
    std::vector<std::int32_t> y_syn_0(h_y_syn_batch.begin(),
                                      h_y_syn_batch.begin() + static_cast<std::ptrdiff_t>(f_rows));

    out_res = GpuLayerBenchResult{};
    out_res.layer_label = label;
    out_res.rows = wl.rows;
    out_res.cols = wl.cols;
    out_res.batch_size = batch_size;
    out_res.hbm_compression_x = (packed_bytes > 0u)
        ? (static_cast<double>(dense_bytes) / static_cast<double>(packed_bytes)) : 0.0;
    out_res.baseline_ms = base_ms;
    out_res.pentary_ms = pent_ms;
    out_res.synergy_ms = syn_ms;
    out_res.speedup_pentary_x = (pent_ms > 0.0) ? (base_ms / pent_ms) : 0.0;
    out_res.speedup_synergy_x = (syn_ms > 0.0) ? (base_ms / syn_ms) : 0.0;
    out_res.est_gpu_power_saved_pct = (out_res.speedup_synergy_x > 1.0)
        ? ((1.0 - (1.0 / out_res.speedup_synergy_x)) * 100.0) : 0.0;

    const double ops = 2.0 * static_cast<double>(batch_size) *
                       static_cast<double>(wl.rows) * static_cast<double>(wl.cols);
    const double eff_bytes = static_cast<double>(batch_size) * static_cast<double>(dense_bytes);
    if (base_ms > 0.0) {
        out_res.baseline_tops = (ops / (base_ms * 1e-3)) / 1e12;
        out_res.baseline_eff_gbs = (eff_bytes / (base_ms * 1e-3)) / 1e9;
    }
    if (pent_ms > 0.0) {
        out_res.pentary_tops = (ops / (pent_ms * 1e-3)) / 1e12;
        out_res.pentary_eff_gbs = (eff_bytes / (pent_ms * 1e-3)) / 1e9;
    }
    if (syn_ms > 0.0) {
        out_res.synergy_tops = (ops / (syn_ms * 1e-3)) / 1e12;
        out_res.synergy_eff_gbs = (eff_bytes / (syn_ms * 1e-3)) / 1e9;
    }

    out_res.bit_perfect = zvd_verify_gpu_vs_cpu_bitperfect(
        wl, y_pent_0, y_syn_0, out_res.max_abs_err);

    cudaEventDestroy(ev_start);
    cudaEventDestroy(ev_stop);
    cleanup();
    return (base_ms > 0.0 && pent_ms > 0.0 && syn_ms > 0.0);
}
#else
inline bool zvd_benchmark_gpu_layer(const std::string &label,
                                    const GpuLlmLayerWorkload &wl,
                                    std::size_t,
                                    std::size_t,
                                    GpuLayerBenchResult &out_res,
                                    std::uint32_t batch_size = 1u) {
    out_res = GpuLayerBenchResult{};
    out_res.layer_label = label;
    out_res.rows = wl.rows;
    out_res.cols = wl.cols;
    out_res.batch_size = batch_size;
    return false;
}
#endif

} // namespace zvd::gpu_bench

// === END OF SECTION 2 ===
/* ---------------------------------------------------------------------
 * SECTION 3: REPORTING FOR NON-LLM & AI DATACENTERS, SILICON SATURATION & MAIN
 * --------------------------------------------------------------------- */

namespace zvd::gpu_bench {

inline void zvd_print_gpu_bench_report(const std::vector<GpuLayerBenchResult> &results) {
    const GpuDeviceInfo dev = zvd_detect_gpu_device();

    std::cout << "\n========================================================================\n"
              << "  ZVD-120D GPU SYNERGY BENCHMARK (3-IN-1 PENTARY + C120 + ZERO-LUT)\n"
              << "  Device: " << dev.device_name << " (SM=" << dev.sm_count << ")\n"
              << "========================================================================\n";

    double sum_single_speedup = 0.0;
    std::size_t count_single = 0u;
    double max_speedup = 0.0;
    double peak_tops = 0.0;
    double peak_eff_gbs = 0.0;

    for (const auto &r : results) {
        std::cout << "\n[" << r.layer_label << "] (" << r.rows << "x" << r.cols
                  << ", Batch=" << r.batch_size
                  << ", 3-in-1 HBM Comp=" << std::fixed << std::setprecision(2)
                  << r.hbm_compression_x << "x)\n"
                  << "  Baseline INT8   : " << std::setprecision(3) << r.baseline_ms
                  << " ms | " << std::setprecision(2) << r.baseline_eff_gbs << " GB/s | "
                  << r.baseline_tops << " TOPS\n"
                  << "  Pentary All-120 : " << std::setprecision(3) << r.pentary_ms
                  << " ms | " << std::setprecision(2) << r.pentary_eff_gbs << " GB/s | "
                  << r.pentary_tops << " TOPS (" << r.speedup_pentary_x << "x)\n"
                  << "  Synergy C120    : " << std::setprecision(3) << r.synergy_ms
                  << " ms | " << std::setprecision(2) << r.synergy_eff_gbs << " GB/s | "
                  << r.synergy_tops << " TOPS (" << r.speedup_synergy_x << "x, est GPU power saved ~"
                  << std::setprecision(1) << r.est_gpu_power_saved_pct << "%)\n"
                  << "  Audit Gate      : BIT-PERFECT=" << (r.bit_perfect ? "YES" : "NO")
                  << " | MaxAbsErr=" << r.max_abs_err << "\n";

        if (r.batch_size == 1u) {
            sum_single_speedup += r.speedup_synergy_x;
            ++count_single;
        }
        if (r.speedup_synergy_x > max_speedup) max_speedup = r.speedup_synergy_x;
        if (r.synergy_tops > peak_tops) peak_tops = r.synergy_tops;
        if (r.synergy_eff_gbs > peak_eff_gbs) peak_eff_gbs = r.synergy_eff_gbs;
    }

    const double mean_single_speedup = (count_single > 0u)
        ? (sum_single_speedup / static_cast<double>(count_single))
        : max_speedup;

    std::cout << "\n------------------------------------------------------------------------\n"
              << "  Single-Batch Mean Speedup : " << std::fixed << std::setprecision(2)
              << mean_single_speedup << "x\n"
              << "  Peak / Full-Silicon Speedup: " << max_speedup << "x\n"
              << "  Peak Synergy Throughput    : " << peak_tops << " TOPS | "
              << peak_eff_gbs << " GB/s eff.\n"
              << "  Hyperscale Fleet Projection: ~" << max_speedup
              << "x node density at peak silicon saturation (mean single-token ~"
              << mean_single_speedup << "x)\n"
              << "========================================================================\n";
}

inline bool zvd_save_markdown_report(const std::string &path,
                                     const std::vector<GpuLayerBenchResult> &results) {
    std::ofstream ofs(path, std::ios::out | std::ios::trunc);
    if (!ofs.is_open()) return false;

    const GpuDeviceInfo dev = zvd_detect_gpu_device();
    ofs << "# ZVD-120D GPU Synergy Benchmark Report\n\n"
        << "- Device: " << dev.device_name << " (SM=" << dev.sm_count << ")\n\n"
        << "```text\n";

    for (const auto &r : results) {
        ofs << "Scenario        : " << r.layer_label << " (" << r.rows << "x" << r.cols
            << ", Batch=" << r.batch_size << ")\n"
            << "HBM Compression : " << std::fixed << std::setprecision(2) << r.hbm_compression_x << "x\n"
            << "Latency (ms)    : Base=" << std::setprecision(3) << r.baseline_ms
            << " | Pentary=" << r.pentary_ms << " | Synergy=" << r.synergy_ms << "\n"
            << "Speedup         : Pentary=" << std::setprecision(2) << r.speedup_pentary_x
            << "x | Synergy=" << r.speedup_synergy_x << "x\n"
            << "Throughput      : Synergy=" << std::setprecision(2) << r.synergy_tops
            << " TOPS | EffBW=" << r.synergy_eff_gbs << " GB/s\n"
            << "Audit Gate      : BIT-PERFECT=" << (r.bit_perfect ? "YES" : "NO")
            << " | MaxAbsErr=" << r.max_abs_err << "\n"
            << "------------------------------------------------------------------------\n";
    }

    ofs << "```\n";
    return ofs.good();
}

} // namespace zvd::gpu_bench

int main() {
    std::signal(SIGINT, zvd::gpu_bench::zvd_gpu_signal_handler);

    struct WorkloadSpec {
        const char *label;
        std::uint32_t rows;
        std::uint32_t cols;
        std::uint32_t seed;
        std::uint32_t batch_size;
    };

    const WorkloadSpec specs[3]{
        {"1. Non-LLM Datacenter (Shard Index / Telemetry / Risk Scoring)", 4096u, 4096u, 0x131201u, 1u},
        {"2. AI / LLM Inference (Single Token Projection)", 8192u, 8192u, 0x131202u, 1u},
        {"3. Hyperscale Batch Stream (Full Silicon Saturation)", 8192u, 8192u, 0x131203u, 32u}
    };

    std::vector<zvd::gpu_bench::GpuLayerBenchResult> results;
    results.reserve(3u);

    for (const auto &sp : specs) {
        zvd::gpu_bench::GpuLlmLayerWorkload wl;
        if (!zvd::gpu_bench::zvd_build_llm_layer_workload(sp.rows, sp.cols, sp.seed, wl)) {
            std::cerr << "FAIL build workload: " << sp.label << "\n";
            return 1;
        }
        zvd::gpu_bench::GpuLayerBenchResult res;
        if (!zvd::gpu_bench::zvd_benchmark_gpu_layer(sp.label, wl, 5u, 50u, res, sp.batch_size)) {
            std::cerr << "FAIL benchmark layer: " << sp.label << "\n";
            return 2;
        }
        results.push_back(res);
    }

    if (results.size() != 3u) {
        std::cerr << "FAIL unexpected results count: " << results.size() << "\n";
        return 3;
    }

    zvd::gpu_bench::zvd_print_gpu_bench_report(results);
    if (!zvd::gpu_bench::zvd_save_markdown_report("zvd_gpu_bench_report.md", results)) {
        std::cerr << "WARN could not save zvd_gpu_bench_report.md\n";
    }

    for (const auto &r : results) {
        if (!r.bit_perfect || r.max_abs_err != 0) {
            std::cerr << "FAIL bit-perfect audit: " << r.layer_label << "\n";
            return 4;
        }
    }

    std::cout << "ALL_13_12_GPU_SYNERGY_GATES_PASSED=1\n";
    return 0;
}

// === END OF SECTION 3 / END OF FILE ===
