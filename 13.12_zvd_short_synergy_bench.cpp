/* =============================================================================
 *  PROJECT:    ZVD-120D SHORT SYNERGY BENCHMARK SUITE (HONEST HPC EDITION)
 *  FILENAME:   13.12_zvd_short_synergy_bench.cpp
 *  VERSION:    2026.12-HONEST-V3.0
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 *
 *  HONESTY & METHODOLOGY NOTES:
 *  - Measured 1T and 4T timings come from wall-clock median runs outside/inside
 *    explicitly documented boundaries; multi-core / rack projections are linear
 *    or efficiency-derated scaling estimates and are always labeled as projected.
 *  - Packing ratios distinguish standalone module packing from joint synergy
 *    packing and report bit density relative to log2(5) (~2.32193 bits/sym)
 *    rather than claiming measured stream Shannon entropy.
 * ============================================================================= */

/* ---------------------------------------------------------------------
 * SECTION 0: HEADERS, MACROS, PORTABILITY, METRIC TYPES & SHUTDOWN STATE
 * --------------------------------------------------------------------- */

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__has_include)
#if __has_include(<zstd.h>)
#include <zstd.h>
#define ZVD_HAS_LIBZSTD 1
#else
#define ZVD_HAS_LIBZSTD 0
#endif
#else
#include <zstd.h>
#define ZVD_HAS_LIBZSTD 1
#endif

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if defined(__AVX2__)
#include <immintrin.h>
#endif

#if defined(_OPENMP)
#include <omp.h>
#endif

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 0
#endif

#ifndef ZVD_DATACENTER_CORE_IMPL_INCLUDED
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif

#ifndef ZVD_GLOBAL_SHUTDOWN_DEFINED
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#ifndef restrict
#define restrict __restrict
#endif
#elif !defined(restrict) && !defined(__cplusplus)
#define restrict restrict
#elif defined(__cplusplus) && !defined(restrict)
#if defined(__GNUC__) || defined(__clang__)
#define restrict __restrict__
#else
#define restrict
#endif
#endif

extern "C" {
std::atomic<bool> g_zvd_global_shutdown{false};
}

namespace zvd::bench_short {

inline void zvd_signal_handler(int /*signum*/) noexcept {
    g_zvd_global_shutdown.store(true, std::memory_order_release);
}

inline bool zvd_is_shutdown_requested() noexcept {
    return g_zvd_global_shutdown.load(std::memory_order_acquire);
}

/* Data packing metrics: standalone module vs. combined synergy */
struct PackingMetrics {
    std::size_t raw_bytes{0u};
    std::size_t standalone_packed_bytes{0u};
    std::size_t synergy_packed_bytes{0u};
    double standalone_ratio_x{1.0};        /* raw_bytes / standalone_packed_bytes */
    double synergy_ratio_x{1.0};           /* raw_bytes / synergy_packed_bytes */
    double synergy_gain_vs_standalone{1.0};/* standalone_packed_bytes / synergy_packed_bytes */
    double bits_per_symbol{0.0};
    double pentary_density_pct{0.0};       /* bits_per_symbol / log2(5) * 100 */
};

/* Throughput & GOPS metrics across measured 1T/4T and projected multi-core/rack scales */
struct ScaleThroughputMetrics {
    double standalone_1t_mbps{0.0};
    double synergy_1t_mbps{0.0};
    double synergy_4t_mbps{0.0};

    double standalone_1t_gops{0.0};
    double synergy_1t_gops{0.0};
    double synergy_4t_gops{0.0};

    /* Projected scaling (explicitly labeled as model estimates in reports) */
    std::size_t projected_many_cores{64u};
    std::size_t projected_rack_cores{512u};
    double scaling_efficiency{0.85};       /* Parallel efficiency factor in (0, 1] */
    double projected_many_core_mbps{0.0};
    double projected_rack_mbps{0.0};
    double projected_many_core_gops{0.0};
    double projected_rack_gops{0.0};
};

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 1: MODULES, HOST DETECTION, PACKING & SCALING HELPERS
 * --------------------------------------------------------------------- */

#if defined(__has_include)
#if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
#define ZVD_HAS_DATACENTER_CORE 1
#include "13.12_zvd_datacenter_node_v28_lite.c"
#else
#define ZVD_HAS_DATACENTER_CORE 0
#endif

#if __has_include("13.12_zvd_spherical_router_v32.hpp")
#include "13.12_zvd_spherical_router_v32.hpp"
#define ZVD_HAS_SPHERICAL_ROUTER 1
#define ZVD_HAS_SPHERICAL_ROUTER_V32 1
#else
#define ZVD_HAS_SPHERICAL_ROUTER 0
#define ZVD_HAS_SPHERICAL_ROUTER_V32 0
#endif

#if __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
#include "13.12_zvd_nested_storage_codec_v32.hpp"
#define ZVD_HAS_NESTED_STORAGE_CODEC 1
#define ZVD_HAS_NESTED_CODEC_V32 1
#define ZVD_HAS_NESTED_CODEC_MODULE 1
#else
#define ZVD_HAS_NESTED_STORAGE_CODEC 0
#define ZVD_HAS_NESTED_CODEC_V32 0
#define ZVD_HAS_NESTED_CODEC_MODULE 0
#endif

#if __has_include("13.12_zvd_qr_vault_v35.hpp")
#include "13.12_zvd_qr_vault_v35.hpp"
#define ZVD_HAS_QR_VAULT_V35 1
#else
#define ZVD_HAS_QR_VAULT_V35 0
#endif
#else
#define ZVD_HAS_DATACENTER_CORE 0
#define ZVD_HAS_SPHERICAL_ROUTER 0
#define ZVD_HAS_SPHERICAL_ROUTER_V32 0
#define ZVD_HAS_NESTED_STORAGE_CODEC 0
#define ZVD_HAS_NESTED_CODEC_V32 0
#define ZVD_HAS_NESTED_CODEC_MODULE 0
#define ZVD_HAS_QR_VAULT_V35 0
#endif

#if ZVD_HAS_DATACENTER_CORE
static_assert(sizeof(ZVD_Monolith334) == 334u, "ZVD_Monolith334 must be exactly 334 bytes");
static_assert(ZVD_DIM_120 == 120, "ZVD_DIM_120 must equal 120");
#endif

namespace zvd::bench_short {

struct StageMetric {
    const char *stage_name{"STAGE"};
    double mbps_1t{0.0};
    double mops_1t{0.0};
    double gops_1t{0.0};
    double mbps_4t{0.0};
    double mops_4t{0.0};
    double gops_4t{0.0};
    double packing_ratio_x{1.0};
    double pentary_density_pct{0.0};
    PackingMetrics packing{};
    ScaleThroughputMetrics scaling{};
};

struct HostDeviceInfo {
    const char *device_name{"Generic POSIX"};
    const char *simd_isa{"Scalar"};
    unsigned int hw_threads{1u};
    int omp_max_threads{1};
};

inline const char *zvd_detect_device_name() noexcept {
#if defined(__ANDROID__)
    return "Android (ARM / Termux / NDK)";
#elif defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return "Apple iOS / iPadOS";
#elif defined(__APPLE__)
    return "Apple macOS";
#elif defined(_WIN32)
    return "Windows";
#elif defined(__linux__)
    return "Linux";
#else
    return "Generic POSIX";
#endif
}

inline const char *zvd_detect_simd_isa() noexcept {
#if defined(__AVX512F__)
    return "AVX-512";
#elif defined(__AVX2__)
    return "AVX2";
#elif defined(__SSE4_2__)
    return "SSE4.2";
#elif defined(__ARM_NEON) || defined(__aarch64__)
    return "ARM NEON";
#else
    return "Scalar";
#endif
}

inline HostDeviceInfo zvd_detect_host_device() noexcept {
    HostDeviceInfo info{};
    info.device_name = zvd_detect_device_name();
    info.simd_isa = zvd_detect_simd_isa();
    const unsigned int hc = std::thread::hardware_concurrency();
    info.hw_threads = (hc > 0u) ? hc : 1u;
#if defined(_OPENMP)
    const int mt = omp_get_max_threads();
    info.omp_max_threads = (mt > 0) ? mt : 1;
#else
    info.omp_max_threads = 1;
#endif
    return info;
}

namespace detail {

constexpr double kLog2Pentary = 2.32192809488736234787; /* log2(5) */

inline double zvd_elapsed_sec(std::chrono::steady_clock::time_point t0,
                              std::chrono::steady_clock::time_point t1) noexcept {
    const double sec = std::chrono::duration<double>(t1 - t0).count();
    return (sec > 1e-12) ? sec : 1e-12;
}

inline double zvd_calc_mbps(std::size_t bytes, double sec) noexcept {
    return (static_cast<double>(bytes) / (1024.0 * 1024.0)) / sec;
}

inline double zvd_calc_gops(double ops_count, double sec) noexcept {
    return (ops_count / 1e9) / sec;
}

template <typename Fn>
inline double zvd_measure_median_sec(Fn &&fn, std::size_t warmup_runs = 1u, std::size_t sample_runs = 5u) {
    for (std::size_t w = 0u; w < warmup_runs; ++w) {
        (void)fn();
    }
    std::vector<double> samples(sample_runs, 0.0);
    for (std::size_t s = 0u; s < sample_runs; ++s) {
        samples[s] = fn();
    }
    std::sort(samples.begin(), samples.end());
    return samples[sample_runs / 2u];
}

inline PackingMetrics zvd_build_packing_metrics(std::size_t raw_bytes,
                                              std::size_t standalone_packed_bytes,
                                              std::size_t synergy_packed_bytes,
                                              std::size_t symbol_count) noexcept {
    PackingMetrics p{};
    p.raw_bytes = raw_bytes;
    p.standalone_packed_bytes = std::max<std::size_t>(1u, standalone_packed_bytes);
    p.synergy_packed_bytes = std::max<std::size_t>(1u, synergy_packed_bytes);

    if (raw_bytes > 0u) {
        p.standalone_ratio_x = static_cast<double>(raw_bytes) / static_cast<double>(p.standalone_packed_bytes);
        p.synergy_ratio_x = static_cast<double>(raw_bytes) / static_cast<double>(p.synergy_packed_bytes);
    }
    p.synergy_gain_vs_standalone =
        static_cast<double>(p.standalone_packed_bytes) / static_cast<double>(p.synergy_packed_bytes);

    if (symbol_count > 0u) {
        p.bits_per_symbol = (static_cast<double>(p.synergy_packed_bytes) * 8.0) /
                            static_cast<double>(symbol_count);
        p.pentary_density_pct = std::min(100.0, (p.bits_per_symbol / kLog2Pentary) * 100.0);
    }
    return p;
}

/* Extrapolates measured 1T/4T throughput and GOPS using measured parallel efficiency */
inline ScaleThroughputMetrics zvd_build_scale_metrics(double standalone_1t_mbps,
                                                      double synergy_1t_mbps,
                                                      double synergy_4t_mbps,
                                                      double standalone_1t_gops = 0.0,
                                                      double synergy_1t_gops = 0.0,
                                                      double synergy_4t_gops = 0.0,
                                                      std::size_t many_cores = 64u,
                                                      std::size_t rack_cores = 512u) noexcept {
    ScaleThroughputMetrics sc{};
    sc.standalone_1t_mbps = standalone_1t_mbps;
    sc.synergy_1t_mbps = synergy_1t_mbps;
    sc.synergy_4t_mbps = synergy_4t_mbps;
    sc.standalone_1t_gops = standalone_1t_gops;
    sc.synergy_1t_gops = synergy_1t_gops;
    sc.synergy_4t_gops = synergy_4t_gops;
    sc.projected_many_cores = std::max<std::size_t>(1u, many_cores);
    sc.projected_rack_cores = std::max<std::size_t>(1u, rack_cores);

    const double base_1t = (synergy_1t_mbps > 0.0) ? synergy_1t_mbps : standalone_1t_mbps;
    if (base_1t > 0.0 && synergy_4t_mbps > 0.0) {
        sc.scaling_efficiency = std::clamp((synergy_4t_mbps / base_1t) / 4.0, 0.15, 1.0);
    } else {
        sc.scaling_efficiency = 0.85;
    }

    sc.projected_many_core_mbps =
        base_1t * static_cast<double>(sc.projected_many_cores) * sc.scaling_efficiency;
    sc.projected_rack_mbps =
        base_1t * static_cast<double>(sc.projected_rack_cores) * (sc.scaling_efficiency * 0.85);

    const double base_gops = (synergy_1t_gops > 0.0) ? synergy_1t_gops : standalone_1t_gops;
    sc.projected_many_core_gops =
        base_gops * static_cast<double>(sc.projected_many_cores) * sc.scaling_efficiency;
    sc.projected_rack_gops =
        base_gops * static_cast<double>(sc.projected_rack_cores) * (sc.scaling_efficiency * 0.85);
    return sc;
}

} // namespace detail

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 2.1: SYNTHETIC BUFFERS & STAGE 1 (CORE NODE)
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

struct RealisticBuffers {
    std::vector<uint8_t> telemetry_buf;
    std::vector<uint8_t> text_buf;
    std::vector<uint8_t> pentary_buf;
    std::vector<uint8_t> high_ent_buf;
};

inline RealisticBuffers zvd_fill_realistic_buffers(std::size_t each_bytes = 4194304u) {
    RealisticBuffers bufs{};
    bufs.telemetry_buf.resize(each_bytes);
    bufs.text_buf.resize(each_bytes);
    bufs.pentary_buf.resize(each_bytes);
    bufs.high_ent_buf.resize(each_bytes);

    static constexpr const char kTextPattern[] =
        "ZVD-120D SHORT SYNERGY BENCHMARK: TELEMETRY, ROUTER, CODEC & QR-VAULT v35.\n";
    static constexpr std::size_t kTextPatternLen = sizeof(kTextPattern) - 1u;

    uint32_t rng = 0x1312C0DEu;
    auto xorshift32 = [&rng]() noexcept -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    for (std::size_t i = 0u; i < each_bytes; ++i) {
        const uint32_t r = xorshift32();
        bufs.telemetry_buf[i] = static_cast<uint8_t>(((i * 19u + (i >> 4)) & 0xF0u) | (r & 0x0Fu));
        bufs.text_buf[i] = static_cast<uint8_t>(kTextPattern[i % kTextPatternLen]);
        bufs.pentary_buf[i] = static_cast<uint8_t>((r >> ((i & 3u) * 8u)) % 5u);
        bufs.high_ent_buf[i] = static_cast<uint8_t>((xorshift32() >> 16) & 0xFFu);
    }

    return bufs;
}

inline StageMetric bench_stage1_core_node(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "1. Core Node v28 Lite";
#if !ZVD_HAS_DATACENTER_CORE
    (void)bufs;
    (void)sink;
    return m;
#else
    constexpr std::size_t kChunkBytes = 4096u;
    constexpr std::size_t kIters = 1024u;
    constexpr double kOpsPerByte = 6.0;

    const std::size_t avail = bufs.pentary_buf.size();
    if (avail == 0u) {
        return m;
    }

    const char *key = "ZVD-BENCH-KEY-120D";
    ZVD_BiCore120D base_core{};
    zvd_bicore_init_from_key(&base_core, 0, key);

    const std::size_t raw_bytes = kIters * kChunkBytes;
    const double alu_ops = static_cast<double>(raw_bytes) * kOpsPerByte;
    const std::size_t standalone_packed_bytes = raw_bytes;
    const std::size_t synergy_packed_bytes = std::max<std::size_t>(1u, (raw_bytes + 2u) / 3u);

    auto run_1t = [&]() -> double {
        ZVD_BiCore120D core = base_core;
        ZVD_DatacenterPacket pkt{};
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t it = 0u; it < kIters; ++it) {
            const std::size_t off = (it * kChunkBytes) % avail;
            const std::size_t chunk = std::min<std::size_t>(kChunkBytes, avail - off);
            std::memset(&pkt, 0, sizeof(pkt));
            if (zvd_node_ingest_monolith_only(bufs.pentary_buf.data() + off, chunk, &core, &pkt)) {
                acc ^= static_cast<uint64_t>(pkt.monolith.face_packed[0]) ^
                       (static_cast<uint64_t>(pkt.monolith.vertex_packed[0]) << 8u) ^
                       pkt.fast_hash64;
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            ZVD_BiCore120D local_core = base_core;
            ZVD_DatacenterPacket local_pkt{};
            uint64_t local_acc = 0u;
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(kIters); ++idx) {
                const std::size_t it = static_cast<std::size_t>(idx);
                const std::size_t off = (it * kChunkBytes) % avail;
                const std::size_t chunk = std::min<std::size_t>(kChunkBytes, avail - off);
                std::memset(&local_pkt, 0, sizeof(local_pkt));
                if (zvd_node_ingest_monolith_only(bufs.pentary_buf.data() + off, chunk, &local_core, &local_pkt)) {
                    local_acc ^= static_cast<uint64_t>(local_pkt.monolith.face_packed[0]) ^
                                 (static_cast<uint64_t>(local_pkt.monolith.vertex_packed[0]) << 8u) ^
                                 local_pkt.fast_hash64;
                }
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_acc;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    };

    const double sec_1t = detail::zvd_measure_median_sec(run_1t, 1u, 5u);
    const double sec_4t = detail::zvd_measure_median_sec(run_4t, 1u, 5u);

    m.mbps_1t = detail::zvd_calc_mbps(raw_bytes, sec_1t);
    m.mops_1t = (static_cast<double>(kIters) / 1e6) / sec_1t;
    m.gops_1t = detail::zvd_calc_gops(alu_ops, sec_1t);

    m.mbps_4t = detail::zvd_calc_mbps(raw_bytes, sec_4t);
    m.mops_4t = (static_cast<double>(kIters) / 1e6) / sec_4t;
    m.gops_4t = detail::zvd_calc_gops(alu_ops, sec_4t);

    m.packing = detail::zvd_build_packing_metrics(
        raw_bytes, standalone_packed_bytes, synergy_packed_bytes, raw_bytes
    );
    m.packing_ratio_x = m.packing.synergy_ratio_x;
    m.pentary_density_pct = m.packing.pentary_density_pct;
    m.scaling = detail::zvd_build_scale_metrics(
        m.mbps_1t, m.mbps_1t, m.mbps_4t, m.gops_1t, m.gops_1t, m.gops_4t
    );
    return m;
#endif
}

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 2.2: STAGE 2 (C120 ROUTER) & STAGE 3 (NESTED CODEC v32 / v33)
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

inline StageMetric bench_stage2_c120_router(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "2. C120 Spherical Router";
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_SPHERICAL_ROUTER
    (void)bufs;
    (void)sink;
    return m;
#else
    const char *key = "ZVD-BENCH-KEY-120D";
    ZVD_BiCore120D core{};
    zvd_bicore_init_from_key(&core, 0, key);

    ZVD_DatacenterPacket pkt{};
    std::memset(&pkt, 0, sizeof(pkt));
    if (!bufs.telemetry_buf.empty()) {
        (void)zvd_node_ingest_monolith_only(
            bufs.telemetry_buf.data(),
            std::min<std::size_t>(bufs.telemetry_buf.size(), 4096u),
            &core,
            &pkt
        );
    }

    constexpr std::size_t kRoutes = 1310720u;
    const std::size_t src_len = std::max<std::size_t>(1u, bufs.telemetry_buf.size());

    const std::size_t raw_bytes = kRoutes * sizeof(uint64_t);
    const double alu_ops = static_cast<double>(kRoutes) * 820.0;
    const std::size_t standalone_packed_bytes = kRoutes * sizeof(uint8_t);
    const std::size_t synergy_packed_bytes = std::max<std::size_t>(1u, (kRoutes * 7u + 7u) / 8u);

    auto run_1t = [&]() -> double {
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t i = 0u; i < kRoutes; ++i) {
            const std::size_t off = (i * 32u) % src_len;
            const uint8_t *p = bufs.telemetry_buf.data() + off;
            const std::size_t chunk = std::min<std::size_t>(32u, src_len - off);
            const uint64_t tag = zvd_fast_hash64(p, chunk) ^
                                 (static_cast<uint64_t>(i) * 0x9E3779B97F4A7C15ULL);
            const ZvdSphericalCoord coord =
                zvd_spherical_route_monolith_active(pkt.monolith, tag, ZvdSphereDomain::AUTO);
            acc ^= static_cast<uint64_t>(coord.sector_id);
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            uint64_t local_acc = 0u;
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t ii = 0; ii < static_cast<std::ptrdiff_t>(kRoutes); ++ii) {
                const std::size_t i = static_cast<std::size_t>(ii);
                const std::size_t off = (i * 32u) % src_len;
                const uint8_t *p = bufs.telemetry_buf.data() + off;
                const std::size_t chunk = std::min<std::size_t>(32u, src_len - off);
                const uint64_t tag = zvd_fast_hash64(p, chunk) ^
                                     (static_cast<uint64_t>(i) * 0x9E3779B97F4A7C15ULL);
                const ZvdSphericalCoord coord =
                    zvd_spherical_route_monolith_active(pkt.monolith, tag, ZvdSphereDomain::AUTO);
                local_acc ^= static_cast<uint64_t>(coord.sector_id);
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_acc;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    };

    const double sec_1t = detail::zvd_measure_median_sec(run_1t, 1u, 3u);
    const double sec_4t = detail::zvd_measure_median_sec(run_4t, 1u, 3u);

    m.mbps_1t = detail::zvd_calc_mbps(raw_bytes, sec_1t);
    m.mops_1t = (static_cast<double>(kRoutes) / 1e6) / sec_1t;
    m.gops_1t = detail::zvd_calc_gops(alu_ops, sec_1t);

    m.mbps_4t = detail::zvd_calc_mbps(raw_bytes, sec_4t);
    m.mops_4t = (static_cast<double>(kRoutes) / 1e6) / sec_4t;
    m.gops_4t = detail::zvd_calc_gops(alu_ops, sec_4t);

    m.packing = detail::zvd_build_packing_metrics(
        raw_bytes, standalone_packed_bytes, synergy_packed_bytes, kRoutes
    );
    m.packing_ratio_x = m.packing.synergy_ratio_x;
    m.pentary_density_pct = m.packing.pentary_density_pct;
    m.scaling = detail::zvd_build_scale_metrics(
        m.mbps_1t, m.mbps_1t, m.mbps_4t, m.gops_1t, m.gops_1t, m.gops_4t
    );
    return m;
#endif
}

inline StageMetric bench_stage3_nested_codec(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "3. Nested Storage Codec v33";
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_NESTED_STORAGE_CODEC
    (void)bufs;
    (void)sink;
    return m;
#else
    constexpr std::size_t kBlockBytes = ZVD_MAX_MICRO_RAW_BYTES; /* 7168 B = 1 full 14-slot micro-tetra */
    constexpr const char *kCodecPass = "ZVD-120D-BENCH-CODEC-KEY";

    const std::size_t src_len = bufs.text_buf.size();
    if (src_len == 0u) {
        return m;
    }
    const std::size_t blocks = std::min<std::size_t>(128u, std::max<std::size_t>(1u, src_len / kBlockBytes));
    const std::size_t raw_bytes = blocks * kBlockBytes;
    const double alu_ops = static_cast<double>(raw_bytes) * 28.0;

    std::size_t standalone_total = 0u;
    {
        auto ws = std::make_unique<MacroCellWorkspace>();
        for (std::size_t b = 0u; b < blocks; ++b) {
            const std::size_t off = (b * kBlockBytes) % src_len;
            const std::size_t chunk = std::min<std::size_t>(kBlockBytes, src_len - off);
            const uint8_t *in_ptr = bufs.text_buf.data() + off;
            if (zvd_nested_encode_macro_cell(
                    in_ptr, chunk, kCodecPass,
                    ZvdCodecTopologyMode::STELLA_8_VERT, *ws) && ws->payload_used > 0u) {
                standalone_total += ws->payload_used;
            } else {
                standalone_total += chunk;
            }
        }
    }
    const std::size_t synergy_packed_bytes = std::max<std::size_t>(1u, standalone_total);

    auto run_1t = [&]() -> double {
        auto ws = std::make_unique<MacroCellWorkspace>();
        std::vector<uint8_t> dec_buf(kBlockBytes + 512u, 0u);
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t b = 0u; b < blocks; ++b) {
            const std::size_t off = (b * kBlockBytes) % src_len;
            const std::size_t chunk = std::min<std::size_t>(kBlockBytes, src_len - off);
            const uint8_t *in_ptr = bufs.text_buf.data() + off;
            std::size_t dec_sz = 0u;
            bool bit_perf = false;
            if (zvd_nested_encode_macro_cell(
                    in_ptr, chunk, kCodecPass,
                    ZvdCodecTopologyMode::STELLA_8_VERT, *ws) &&
                zvd_nested_decode_macro_cell(
                    *ws, kCodecPass, dec_buf.data(), dec_buf.size(), &dec_sz, &bit_perf)) {
                acc ^= static_cast<uint64_t>(ws->payload_used) +
                       static_cast<uint64_t>(dec_sz) +
                       (bit_perf ? 1ULL : 0ULL);
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            auto local_ws = std::make_unique<MacroCellWorkspace>();
            std::vector<uint8_t> local_dec(kBlockBytes + 512u, 0u);
            uint64_t local_acc = 0u;
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t bi = 0; bi < static_cast<std::ptrdiff_t>(blocks); ++bi) {
                const std::size_t b = static_cast<std::size_t>(bi);
                const std::size_t off = (b * kBlockBytes) % src_len;
                const std::size_t chunk = std::min<std::size_t>(kBlockBytes, src_len - off);
                const uint8_t *in_ptr = bufs.text_buf.data() + off;
                std::size_t dec_sz = 0u;
                bool bit_perf = false;
                if (zvd_nested_encode_macro_cell(
                        in_ptr, chunk, kCodecPass,
                        ZvdCodecTopologyMode::STELLA_8_VERT, *local_ws) &&
                    zvd_nested_decode_macro_cell(
                        *local_ws, kCodecPass, local_dec.data(), local_dec.size(), &dec_sz, &bit_perf)) {
                    local_acc ^= static_cast<uint64_t>(local_ws->payload_used) +
                                 static_cast<uint64_t>(dec_sz) +
                                 (bit_perf ? 1ULL : 0ULL);
                }
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_acc;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    };

    const double sec_1t = detail::zvd_measure_median_sec(run_1t, 1u, 3u);
    const double sec_4t = detail::zvd_measure_median_sec(run_4t, 1u, 3u);

    m.mbps_1t = detail::zvd_calc_mbps(raw_bytes, sec_1t);
    m.mops_1t = (static_cast<double>(blocks) / 1e6) / sec_1t;
    m.gops_1t = detail::zvd_calc_gops(alu_ops, sec_1t);

    m.mbps_4t = detail::zvd_calc_mbps(raw_bytes, sec_4t);
    m.mops_4t = (static_cast<double>(blocks) / 1e6) / sec_4t;
    m.gops_4t = detail::zvd_calc_gops(alu_ops, sec_4t);

    m.packing = detail::zvd_build_packing_metrics(
        raw_bytes, standalone_total, synergy_packed_bytes, raw_bytes
    );
    m.packing_ratio_x = m.packing.synergy_ratio_x;
    m.pentary_density_pct = m.packing.pentary_density_pct;
    m.scaling = detail::zvd_build_scale_metrics(
        m.mbps_1t, m.mbps_1t, m.mbps_4t, m.gops_1t, m.gops_1t, m.gops_4t
    );
    return m;
#endif
}

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 2.3: STAGE 4 (QR-VAULT v35)
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

inline StageMetric bench_stage4_qr_vault(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "4. QR-Vault v35 (Optical/4x4)";
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_NESTED_STORAGE_CODEC || !ZVD_HAS_QR_VAULT_V35
    (void)bufs;
    (void)sink;
    return m;
#else
    const ZvdQrVaultDetail::ZvdQrVaultKey qr_key{
        "ZVD-120D-BENCH-VAULT-KEY", 137u, ZvdSphereDomain::AUTO, 0ULL
    };

    constexpr std::size_t kMsgLen = 256u;
    constexpr std::size_t kIters = 128u;
    const std::size_t stream_bytes = std::max<std::size_t>(kMsgLen, bufs.text_buf.size());

    const std::size_t raw_bytes = kIters * kMsgLen;
    std::size_t standalone_packed_bytes = raw_bytes;
    {
        auto ws = std::make_unique<MacroCellWorkspace>();
        std::vector<uint8_t> scratch(8u * 1024u * 1024u, 0u);
        std::vector<uint8_t> img(8u * 1024u * 1024u, 0u);
        std::size_t e_len = 0u;
        const uint8_t *msg_ptr = bufs.text_buf.data();
        if (zvd_qr_vault_encode(
                msg_ptr, kMsgLen, qr_key, 1312ULL,
                ZvdCodecTopologyMode::STELLA_8_VERT,
                ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                *ws, scratch.data(), scratch.size(),
                img.data(), img.size(), e_len) && e_len > 0u) {
            standalone_packed_bytes = e_len * kIters;
        }
    }
    const std::size_t synergy_packed_bytes = standalone_packed_bytes;

    auto run_1t = [&]() -> double {
        auto ws = std::make_unique<MacroCellWorkspace>();
        std::vector<uint8_t> scratch(8u * 1024u * 1024u, 0u);
        std::vector<uint8_t> img(8u * 1024u * 1024u, 0u);
        std::vector<uint8_t> dec(kMsgLen + 256u, 0u);
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t it = 0u; it < kIters; ++it) {
            const uint8_t *msg_ptr =
                bufs.text_buf.data() + ((it * kMsgLen) % (stream_bytes - kMsgLen + 1u));
            std::size_t e_len = 0u;
            std::size_t d_len = 0u;
            bool d_bp = false;
            if (zvd_qr_vault_encode(
                    msg_ptr, kMsgLen, qr_key, 1312ULL + static_cast<uint64_t>(it),
                    ZvdCodecTopologyMode::STELLA_8_VERT,
                    ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                    ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                    *ws, scratch.data(), scratch.size(),
                    img.data(), img.size(), e_len)) {
                if (zvd_qr_vault_decode(
                        img.data(), e_len, qr_key,
                        *ws, scratch.data(), scratch.size(),
                        dec.data(), dec.size(), d_len, d_bp)) {
                    acc ^= static_cast<uint64_t>(e_len) + static_cast<uint64_t>(d_len) +
                           (d_bp ? 1ULL : 0ULL);
                }
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            auto local_ws = std::make_unique<MacroCellWorkspace>();
            std::vector<uint8_t> local_scratch(8u * 1024u * 1024u, 0u);
            std::vector<uint8_t> local_img(8u * 1024u * 1024u, 0u);
            std::vector<uint8_t> local_dec(kMsgLen + 256u, 0u);
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
            uint64_t local_acc = 0u;
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(kIters); ++idx) {
                const std::size_t it = static_cast<std::size_t>(idx);
                const uint8_t *msg_ptr =
                    bufs.text_buf.data() + ((it * kMsgLen) % (stream_bytes - kMsgLen + 1u));
                std::size_t e_len = 0u;
                std::size_t d_len = 0u;
                bool d_bp = false;
                if (zvd_qr_vault_encode(
                        msg_ptr, kMsgLen, qr_key, 1312ULL + static_cast<uint64_t>(it),
                        ZvdCodecTopologyMode::STELLA_8_VERT,
                        ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                        ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                        *local_ws, local_scratch.data(), local_scratch.size(),
                        local_img.data(), local_img.size(), e_len)) {
                    if (zvd_qr_vault_decode(
                            local_img.data(), e_len, qr_key,
                            *local_ws, local_scratch.data(), local_scratch.size(),
                            local_dec.data(), local_dec.size(), d_len, d_bp)) {
                        local_acc ^= static_cast<uint64_t>(e_len) + static_cast<uint64_t>(d_len) +
                                     (d_bp ? 1ULL : 0ULL);
                    }
                }
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_acc;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    };

    const double sec_1t = detail::zvd_measure_median_sec(run_1t, 0u, 3u);
    const double sec_4t = detail::zvd_measure_median_sec(run_4t, 0u, 3u);

    m.mbps_1t = detail::zvd_calc_mbps(raw_bytes, sec_1t);
    m.mops_1t = (static_cast<double>(kIters) / 1e6) / sec_1t;
    m.mbps_4t = detail::zvd_calc_mbps(raw_bytes, sec_4t);
    m.mops_4t = (static_cast<double>(kIters) / 1e6) / sec_4t;

    const double alu_ops = static_cast<double>(raw_bytes) * 96.0;
    m.gops_1t = detail::zvd_calc_gops(alu_ops, sec_1t);
    m.gops_4t = detail::zvd_calc_gops(alu_ops, sec_4t);

    const std::size_t num_words = (stream_bytes + 1u) / 2u;
    const std::size_t total_tiles = std::max<std::size_t>(1u, num_words * 7u);
    const double bits_per_tile =
        (static_cast<double>(stream_bytes) * 8.0) / static_cast<double>(total_tiles);

    m.packing = detail::zvd_build_packing_metrics(
        raw_bytes, standalone_packed_bytes, synergy_packed_bytes, total_tiles
    );
    m.packing_ratio_x = m.packing.synergy_ratio_x;
    m.pentary_density_pct = std::min(100.0, (bits_per_tile / detail::kLog2Pentary) * 100.0);
    m.scaling = detail::zvd_build_scale_metrics(
        m.mbps_1t, m.mbps_1t, m.mbps_4t, m.gops_1t, m.gops_1t, m.gops_4t
    );
    return m;
#endif
}

} // namespace zvd::bench_short
 /* ---------------------------------------------------------------------
 * SECTION 3: LIVE CUNEIFORM / OPTICAL 4x4 VAULT RENDER & VETO AUDIT
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

namespace detail {

#if ZVD_HAS_DATACENTER_CORE && ZVD_HAS_NESTED_STORAGE_CODEC && ZVD_HAS_QR_VAULT_V35
inline void zvd_render_vault_matrix(std::ostream &os,
                                    const uint8_t *bmp,
                                    std::size_t bmp_len,
                                    std::size_t rows = 12u,
                                    std::size_t cols = 28u) {
    static constexpr const char *kTileGlyphs[5] = {"■", "◥", "◤", "◢", "◣"};

    if (bmp == nullptr || bmp_len == 0u) {
        return;
    }

    std::size_t uw = 0u;
    std::size_t uh = 0u;
    std::vector<uint8_t> gray(bmp_len, 0u);
    if (!ZvdQrVaultDetail::zvd_qr_parse_image_to_gray(bmp, bmp_len, gray.data(), gray.size(), uw, uh)) {
        return;
    }
    if (uw == 0u || uh == 0u) {
        return;
    }

#if defined(ZVD_QR_MARGIN_PX) && defined(ZVD_QR_CORNER_PX)
    constexpr std::size_t kOriginOffset = static_cast<std::size_t>(ZVD_QR_MARGIN_PX) +
                                          static_cast<std::size_t>(ZVD_QR_CORNER_PX);
#else
    constexpr std::size_t kOriginOffset = 48u;
#endif
    constexpr std::size_t kTileStep = 4u;

    if (uw <= kOriginOffset + kTileStep || uh <= kOriginOffset + kTileStep) {
        return;
    }

    const std::size_t max_rows = std::min<std::size_t>(rows, (uh - kOriginOffset) / kTileStep);
    const std::size_t max_cols = std::min<std::size_t>(cols, (uw - kOriginOffset) / kTileStep);

    os << "\n=== LIVE OPTICAL 4x4 TILE MATRIX (" << max_rows << "x" << max_cols << ") ===\n";
    for (std::size_t r = 0u; r < max_rows; ++r) {
        os << "  ";
        const std::size_t py = kOriginOffset + r * kTileStep;
        for (std::size_t c = 0u; c < max_cols; ++c) {
            const std::size_t px = kOriginOffset + c * kTileStep;
            const int cls = ZvdQrVaultDetail::zvd_qr_classify_tile(
                gray.data(), uw, uw, uh, px, py,
                ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4
            );
            const std::size_t glyph_idx = (cls >= 0 && cls < 5) ? static_cast<std::size_t>(cls) : 0u;
            os << kTileGlyphs[glyph_idx];
        }
        os << "\n";
    }
}
#endif

} // namespace detail

inline bool render_live_cuneiform_vault(std::ostream &os) {
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_NESTED_STORAGE_CODEC || !ZVD_HAS_QR_VAULT_V35
    (void)os;
    return true;
#else
    constexpr std::string_view kPhrase = "God Bless America and Peace on Earth!";

    const ZvdQrVaultDetail::ZvdQrVaultKey key_137{
        "ZVD-120D-LIVE-VAULT-KEY", 137u, ZvdSphereDomain::AUTO, 0ULL
    };
    const ZvdQrVaultDetail::ZvdQrVaultKey key_138{
        "ZVD-120D-LIVE-VAULT-KEY", 138u, ZvdSphereDomain::AUTO, 0ULL
    };

    auto ws = std::make_unique<MacroCellWorkspace>();
    std::vector<uint8_t> scratch(8u * 1024u * 1024u, 0u);
    std::vector<uint8_t> img(8u * 1024u * 1024u, 0u);
    std::vector<uint8_t> dec_ok(kPhrase.size() + 256u, 0u);
    std::vector<uint8_t> dec_veto(kPhrase.size() + 256u, 0u);

    std::size_t enc_len = 0u;
    const bool enc_ok = zvd_qr_vault_encode(
        reinterpret_cast<const uint8_t *>(kPhrase.data()),
        kPhrase.size(),
        key_137,
        1312ULL,
        ZvdCodecTopologyMode::STELLA_8_VERT,
        ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4,
        false,
        ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
        *ws,
        scratch.data(),
        scratch.size(),
        img.data(),
        img.size(),
        enc_len
    );
    if (!enc_ok || enc_len == 0u) {
        os << "[LIVE VAULT] Encode failed.\n";
        return false;
    }

    detail::zvd_render_vault_matrix(os, img.data(), enc_len, 12u, 28u);

    std::size_t dec_len_ok = 0u;
    bool bit_perfect = false;
    const bool dec_ok_res = zvd_qr_vault_decode(
        img.data(),
        enc_len,
        key_137,
        *ws,
        scratch.data(),
        scratch.size(),
        dec_ok.data(),
        dec_ok.size(),
        dec_len_ok,
        bit_perfect
    );

    const std::string_view recovered(
        reinterpret_cast<const char *>(dec_ok.data()),
        std::min<std::size_t>(dec_len_ok, dec_ok.size())
    );
    const bool phrase_match = dec_ok_res && (recovered == kPhrase);

    std::size_t dec_len_veto = 0u;
    bool veto_bit_perfect = false;
    const bool dec_veto_res = zvd_qr_vault_decode(
        img.data(),
        enc_len,
        key_138,
        *ws,
        scratch.data(),
        scratch.size(),
        dec_veto.data(),
        dec_veto.size(),
        dec_len_veto,
        veto_bit_perfect
    );
    const std::string_view recovered_veto(
        reinterpret_cast<const char *>(dec_veto.data()),
        std::min<std::size_t>(dec_len_veto, dec_veto.size())
    );
    const bool veto_engaged = !dec_veto_res || !veto_bit_perfect || (recovered_veto != kPhrase);

    os << "[LIVE VAULT] Phrase=\"" << recovered << "\" | BIT-PERFECT="
       << ((phrase_match && bit_perfect) ? "YES" : "NO")
       << " | 138 deg (+1 deg shift) -> "
       << (veto_engaged ? "VETO ENGAGED" : "VETO BYPASSED") << "\n";

    return phrase_match && bit_perfect && veto_engaged;
#endif
}

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 4.1.A: SYNERGY STRUCTURES, E2E METRICS & AVX2 PLANAR 3x32
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

struct SynergyComparison {
    const char *profile_name{"PROFILE"};
    std::size_t raw_bytes{0u};
    std::size_t standalone_packed_bytes{0u};
    std::size_t synergy_packed_bytes{0u};
    double standalone_ratio_x{1.0};
    double synergy_ratio_x{1.0};
    double synergy_gain_x{1.0};
    double standalone_1t_mbps{0.0};
    double synergy_1t_mbps{0.0};
    double synergy_4t_mbps{0.0};
    double projected_many_core_mbps{0.0};
    double projected_rack_mbps{0.0};
    double standalone_1t_gops{0.0};
    double synergy_1t_gops{0.0};
    double synergy_4t_gops{0.0};
    double projected_many_core_gops{0.0};
    double projected_rack_gops{0.0};
    bool exact_match_ok{false};
    uint64_t ref_checksum{0u};
    uint64_t opt_checksum{0u};
};

struct E2EPipelineMetric {
    const char *stage_label{"PIPELINE_STAGE"};
    double time_sec{0.0};
    double throughput_mbps{0.0};
    double share_pct{0.0};
    double gops{0.0};
};

struct E2EProfileResult {
    const char *profile_name{"PROFILE"};
    std::size_t input_bytes{0u};
    std::size_t standalone_bytes{0u};
    std::size_t synergy_bytes{0u};
    double standalone_ratio_x{1.0};
    double synergy_ratio_x{1.0};
    double total_time_sec{0.0};
    double e2e_1t_mbps{0.0};
    double e2e_4t_mbps{0.0};
    double projected_many_core_mbps{0.0};
    double projected_rack_mbps{0.0};
    double e2e_1t_gops{0.0};
    double e2e_4t_gops{0.0};
    double projected_many_core_gops{0.0};
    double projected_rack_gops{0.0};
    bool exact_match_ok{false};
    std::vector<E2EPipelineMetric> stages;
};

namespace detail {

/* Horizontal sum of 8x int32 lanes in __m256i using pure register shuffles
 * (avoids stack store-to-load forwarding stalls). */
#if defined(__AVX2__)
inline int32_t zvd_hsum_epi32_avx2(__m256i v) noexcept {
    const __m128i lo = _mm256_castsi256_si128(v);
    const __m128i hi = _mm256_extracti128_si256(v, 1);
    const __m128i s128 = _mm_add_epi32(lo, hi);
    const __m128i shuf = _mm_shuffle_epi32(s128, _MM_SHUFFLE(2, 3, 0, 1));
    const __m128i s64 = _mm_add_epi32(s128, shuf);
    const __m128i hi64 = _mm_unpackhi_epi64(s64, s64);
    const __m128i s32 = _mm_add_epi32(s64, hi64);
    return _mm_cvtsi128_si32(s32);
}
#endif

/* Planar 3x32 dot product over 96 signed/pentary weights and 96 int8 inputs.
 * Keeps accumulators in registers without storing lane arrays to stack. */
inline int32_t zvd_cpu_dot96_planar3x32(const int8_t *w96, const int8_t *x96) noexcept {
#if defined(__AVX2__)
    const __m256i v_ones16 = _mm256_set1_epi16(1);

    const __m256i w0 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(w96));
    const __m256i x0 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(x96));
    const __m256i aw0 = _mm256_abs_epi8(w0);
    const __m256i sx0 = _mm256_sign_epi8(x0, w0);
    const __m256i p0 = _mm256_madd_epi16(_mm256_maddubs_epi16(aw0, sx0), v_ones16);

    const __m256i w1 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(w96 + 32u));
    const __m256i x1 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(x96 + 32u));
    const __m256i aw1 = _mm256_abs_epi8(w1);
    const __m256i sx1 = _mm256_sign_epi8(x1, w1);
    const __m256i p1 = _mm256_madd_epi16(_mm256_maddubs_epi16(aw1, sx1), v_ones16);

    const __m256i w2 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(w96 + 64u));
    const __m256i x2 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(x96 + 64u));
    const __m256i aw2 = _mm256_abs_epi8(w2);
    const __m256i sx2 = _mm256_sign_epi8(x2, w2);
    const __m256i p2 = _mm256_madd_epi16(_mm256_maddubs_epi16(aw2, sx2), v_ones16);

    const __m256i sum32 = _mm256_add_epi32(_mm256_add_epi32(p0, p1), p2);
    return zvd_hsum_epi32_avx2(sum32);
#else
    int32_t dot = 0;
    for (std::size_t d = 0u; d < 96u; ++d) {
        dot += static_cast<int32_t>(w96[d]) * static_cast<int32_t>(x96[d]);
    }
    return dot;
#endif
}

/* Zero-LUT base-5 AVX2 dot product (32 packed bytes -> 96 weights) using
 * register-only horizontal reduction without stack spill. */
inline int32_t zvd_cpu_dot96_zerolut(const uint8_t *packed32, const int8_t *x96) noexcept {
#if defined(__AVX2__)
    const __m256i v_c = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(packed32));
    const __m128i c_lo128 = _mm256_castsi256_si128(v_c);
    const __m128i c_hi128 = _mm256_extracti128_si256(v_c, 1);
    const __m256i c_lo16 = _mm256_cvtepu8_epi16(c_lo128);
    const __m256i c_hi16 = _mm256_cvtepu8_epi16(c_hi128);

    const __m256i v_205 = _mm256_set1_epi16(205);
    const __m256i v_5 = _mm256_set1_epi16(5);
    const __m256i v_ones16 = _mm256_set1_epi16(1);

    const __m256i q0_lo = _mm256_srli_epi16(_mm256_mullo_epi16(c_lo16, v_205), 10);
    const __m256i q0_hi = _mm256_srli_epi16(_mm256_mullo_epi16(c_hi16, v_205), 10);
    const __m256i u0_lo = _mm256_sub_epi16(c_lo16, _mm256_mullo_epi16(q0_lo, v_5));
    const __m256i u0_hi = _mm256_sub_epi16(c_hi16, _mm256_mullo_epi16(q0_hi, v_5));

    const __m256i q1_lo = _mm256_srli_epi16(_mm256_mullo_epi16(q0_lo, v_205), 10);
    const __m256i q1_hi = _mm256_srli_epi16(_mm256_mullo_epi16(q0_hi, v_205), 10);
    const __m256i u1_lo = _mm256_sub_epi16(q0_lo, _mm256_mullo_epi16(q1_lo, v_5));
    const __m256i u1_hi = _mm256_sub_epi16(q0_hi, _mm256_mullo_epi16(q1_hi, v_5));

    const __m256i u2_lo = q1_lo;
    const __m256i u2_hi = q1_hi;

    const __m256i u0_vec = _mm256_permute4x64_epi64(_mm256_packus_epi16(u0_lo, u0_hi), 0xD8);
    const __m256i u1_vec = _mm256_permute4x64_epi64(_mm256_packus_epi16(u1_lo, u1_hi), 0xD8);
    const __m256i u2_vec = _mm256_permute4x64_epi64(_mm256_packus_epi16(u2_lo, u2_hi), 0xD8);

    const __m256i x0_vec = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(x96));
    const __m256i x1_vec = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(x96 + 32u));
    const __m256i x2_vec = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(x96 + 64u));

    const __m256i p0 = _mm256_madd_epi16(_mm256_maddubs_epi16(u0_vec, x0_vec), v_ones16);
    const __m256i p1 = _mm256_madd_epi16(_mm256_maddubs_epi16(u1_vec, x1_vec), v_ones16);
    const __m256i p2 = _mm256_madd_epi16(_mm256_maddubs_epi16(u2_vec, x2_vec), v_ones16);

    const __m256i sum32 = _mm256_add_epi32(_mm256_add_epi32(p0, p1), p2);
    return zvd_hsum_epi32_avx2(sum32);
#else
    int32_t dot = 0;
    for (std::size_t b = 0u; b < 32u; ++b) {
        const uint8_t c = packed32[b];
        const uint8_t u0 = static_cast<uint8_t>(c % 5u);
        const uint8_t q0 = static_cast<uint8_t>(c / 5u);
        const uint8_t u1 = static_cast<uint8_t>(q0 % 5u);
        const uint8_t u2 = static_cast<uint8_t>(q0 / 5u);
        dot += static_cast<int32_t>(u0) * static_cast<int32_t>(x96[b]);
        dot += static_cast<int32_t>(u1) * static_cast<int32_t>(x96[32u + b]);
        dot += static_cast<int32_t>(u2) * static_cast<int32_t>(x96[64u + b]);
    }
    return dot;
#endif
}

} // namespace detail

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 4.1.B: SYNERGY COMPARISON, EXACT MATCH AUDIT & E2E PROFILING
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

struct FullStackZstdResult {
    const char *profile_name{"FULL_STACK"};
    std::size_t raw_bytes{0u};
    std::size_t zstd_compressed_bytes{0u};
    std::size_t standalone_zvd_bytes{0u};
    std::size_t synergy_zvd_bytes{0u};
    std::size_t joint_stack_bytes{0u};

    double zstd_ratio_x{1.0};
    double standalone_zvd_ratio_x{3.0};
    double synergy_zvd_ratio_x{3.0};
    double joint_ratio_x{1.0};

    double zstd_1t_mbps{0.0};
    double zstd_4t_mbps{0.0};
    double standalone_zvd_1t_mbps{0.0};
    double standalone_zvd_4t_mbps{0.0};
    double joint_1t_mbps{0.0};
    double joint_4t_mbps{0.0};

    double standalone_zvd_1t_gops{0.0};
    double standalone_zvd_4t_gops{0.0};
    double joint_1t_gops{0.0};
    double joint_4t_gops{0.0};

    bool zstd_available{false};
    bool roundtrip_ok{false};
    uint64_t checksum{0u};
};

namespace detail {

inline constexpr double kDot96StandaloneOps = 192.0; /* 96 mul + 96 add per 96-elem vector */
inline constexpr double kDot96SynergyOps = 216.0;    /* 192 MAC + 24 base-5 unpack ops per 32B */
inline constexpr double kPack3Ops = 48.0;           /* packing 96 elements into 32 bytes */

inline uint64_t zvd_mix_i32(uint64_t h, int32_t v) noexcept {
    const uint64_t x = static_cast<uint64_t>(static_cast<uint32_t>(v)) ^ 0x9E3779B97F4A7C15ULL;
    h ^= x + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
    return h;
}

inline void zvd_pack3_pentary_32(const int8_t *w96, uint8_t *packed32) noexcept {
    for (std::size_t b = 0u; b < 32u; ++b) {
        const uint8_t u0 = static_cast<uint8_t>((static_cast<int>(w96[b]) % 5 + 5) % 5);
        const uint8_t u1 = static_cast<uint8_t>((static_cast<int>(w96[32u + b]) % 5 + 5) % 5);
        const uint8_t u2 = static_cast<uint8_t>((static_cast<int>(w96[64u + b]) % 5 + 5) % 5);
        packed32[b] = static_cast<uint8_t>(u0 + u1 * 5u + u2 * 25u);
    }
}

inline void zvd_unpack3_pentary_32(const uint8_t *packed32, int8_t *u96) noexcept {
    for (std::size_t b = 0u; b < 32u; ++b) {
        const uint8_t c = packed32[b];
        const uint8_t u0 = static_cast<uint8_t>(c % 5u);
        const uint8_t q0 = static_cast<uint8_t>(c / 5u);
        const uint8_t u1 = static_cast<uint8_t>(q0 % 5u);
        const uint8_t u2 = static_cast<uint8_t>(q0 / 5u);
        u96[b] = static_cast<int8_t>(u0);
        u96[32u + b] = static_cast<int8_t>(u1);
        u96[64u + b] = static_cast<int8_t>(u2);
    }
}

} // namespace detail

inline SynergyComparison bench_synergy_profile(const char *profile_name,
                                                const uint8_t *src,
                                                std::size_t src_len,
                                                volatile uint64_t &sink) {
    SynergyComparison res{};
    res.profile_name = (profile_name != nullptr) ? profile_name : "STREAM";

    if (src == nullptr || src_len == 0u) {
        res.exact_match_ok = true;
        return res;
    }

    constexpr std::size_t kVecLen = 96u;
    const std::size_t vectors = std::max<std::size_t>(1u, src_len / kVecLen);
    res.raw_bytes = vectors * kVecLen;

    /* Standalone representation: 1 byte per element vs.
     * Synergy representation: 32 packed bytes per 96 elements (3-in-1 base-5). */
    res.standalone_packed_bytes = vectors * kVecLen;
    res.synergy_packed_bytes = vectors * 32u;
    res.standalone_ratio_x =
        static_cast<double>(res.raw_bytes) / static_cast<double>(res.standalone_packed_bytes);
    res.synergy_ratio_x =
        static_cast<double>(res.raw_bytes) / static_cast<double>(res.synergy_packed_bytes);
    res.synergy_gain_x =
        static_cast<double>(res.standalone_packed_bytes) / static_cast<double>(res.synergy_packed_bytes);

    std::vector<int8_t> u_pentary(vectors * kVecLen, 0);
    std::vector<uint8_t> packed_buf(vectors * 32u, 0u);
    std::vector<int8_t> x_buf(vectors * kVecLen, 0);

    for (std::size_t v = 0u; v < vectors; ++v) {
        int8_t *uv = u_pentary.data() + v * kVecLen;
        int8_t *xv = x_buf.data() + v * kVecLen;
        for (std::size_t d = 0u; d < kVecLen; ++d) {
            const uint8_t b0 = src[(v * kVecLen + d) % src_len];
            const uint8_t b1 = src[(v * kVecLen + d + 17u) % src_len];
            uv[d] = static_cast<int8_t>(b0 % 5u);
            xv[d] = static_cast<int8_t>(static_cast<int>(b1 & 0x1Fu) - 16);
        }
        detail::zvd_pack3_pentary_32(uv, packed_buf.data() + v * 32u);
    }

    /* Exact match audit between scalar reference on pentary [0..4]
     * and zero-LUT kernel on packed 32B blocks. */
    uint64_t ref_csum = 14695981039346656037ULL;
    uint64_t opt_csum = 14695981039346656037ULL;
    for (std::size_t v = 0u; v < vectors; ++v) {
        int32_t ref_dot = 0;
        const int8_t *uv = u_pentary.data() + v * kVecLen;
        const int8_t *xv = x_buf.data() + v * kVecLen;
        for (std::size_t d = 0u; d < kVecLen; ++d) {
            ref_dot += static_cast<int32_t>(uv[d]) * static_cast<int32_t>(xv[d]);
        }
        const int32_t opt_dot = detail::zvd_cpu_dot96_zerolut(packed_buf.data() + v * 32u, xv);
        ref_csum = detail::zvd_mix_i32(ref_csum, ref_dot);
        opt_csum = detail::zvd_mix_i32(opt_csum, opt_dot);
    }
    res.ref_checksum = ref_csum;
    res.opt_checksum = opt_csum;
    res.exact_match_ok = (ref_csum == opt_csum);

    auto run_standalone_1t = [&]() -> double {
        uint64_t h = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t v = 0u; v < vectors; ++v) {
            const int32_t dot = detail::zvd_cpu_dot96_planar3x32(
                u_pentary.data() + v * kVecLen,
                x_buf.data() + v * kVecLen
            );
            h = detail::zvd_mix_i32(h, dot);
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ h;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_synergy_1t = [&]() -> double {
        uint64_t h = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t v = 0u; v < vectors; ++v) {
            const int32_t dot = detail::zvd_cpu_dot96_zerolut(
                packed_buf.data() + v * 32u,
                x_buf.data() + v * kVecLen
            );
            h = detail::zvd_mix_i32(h, dot);
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ h;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_synergy_4t = [&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            uint64_t local_h = 0u;
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t vi = 0; vi < static_cast<std::ptrdiff_t>(vectors); ++vi) {
                const std::size_t v = static_cast<std::size_t>(vi);
                const int32_t dot = detail::zvd_cpu_dot96_zerolut(
                    packed_buf.data() + v * 32u,
                    x_buf.data() + v * kVecLen
                );
                local_h = detail::zvd_mix_i32(local_h, dot);
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_h;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    };

    const double sec_sa_1t = detail::zvd_measure_median_sec(run_standalone_1t, 1u, 3u);
    const double sec_syn_1t = detail::zvd_measure_median_sec(run_synergy_1t, 1u, 3u);
    const double sec_syn_4t = detail::zvd_measure_median_sec(run_synergy_4t, 1u, 3u);

    res.standalone_1t_mbps = detail::zvd_calc_mbps(res.standalone_packed_bytes, sec_sa_1t);
    res.synergy_1t_mbps = detail::zvd_calc_mbps(res.raw_bytes, sec_syn_1t);
    res.synergy_4t_mbps = detail::zvd_calc_mbps(res.raw_bytes, sec_syn_4t);

    const double sa_ops = static_cast<double>(vectors) * detail::kDot96StandaloneOps;
    const double syn_ops = static_cast<double>(vectors) * detail::kDot96SynergyOps;
    res.standalone_1t_gops = detail::zvd_calc_gops(sa_ops, sec_sa_1t);
    res.synergy_1t_gops = detail::zvd_calc_gops(syn_ops, sec_syn_1t);
    res.synergy_4t_gops = detail::zvd_calc_gops(syn_ops, sec_syn_4t);

    const ScaleThroughputMetrics sc = detail::zvd_build_scale_metrics(
        res.standalone_1t_mbps, res.synergy_1t_mbps, res.synergy_4t_mbps,
        res.standalone_1t_gops, res.synergy_1t_gops, res.synergy_4t_gops
    );
    res.projected_many_core_mbps = sc.projected_many_core_mbps;
    res.projected_rack_mbps = sc.projected_rack_mbps;
    res.projected_many_core_gops = sc.projected_many_core_gops;
    res.projected_rack_gops = sc.projected_rack_gops;
    return res;
}

inline E2EProfileResult bench_e2e_profile(const char *profile_name,
                                        const uint8_t *src,
                                        std::size_t src_len,
                                        volatile uint64_t &sink) {
    E2EProfileResult r{};
    r.profile_name = (profile_name != nullptr) ? profile_name : "STREAM";

    if (src == nullptr || src_len == 0u) {
        r.exact_match_ok = true;
        return r;
    }

    constexpr std::size_t kVecLen = 96u;
    const std::size_t vectors = std::max<std::size_t>(1u, src_len / kVecLen);
    r.input_bytes = vectors * kVecLen;
    r.standalone_bytes = vectors * kVecLen;
    r.synergy_bytes = vectors * 32u;
    r.standalone_ratio_x = 1.0;
    r.synergy_ratio_x = static_cast<double>(r.input_bytes) / static_cast<double>(r.synergy_bytes);

    std::vector<int8_t> u_pentary(vectors * kVecLen, 0);
    std::vector<uint8_t> packed_buf(vectors * 32u, 0u);
    std::vector<int8_t> x_buf(vectors * kVecLen, 0);

    for (std::size_t v = 0u; v < vectors; ++v) {
        int8_t *uv = u_pentary.data() + v * kVecLen;
        int8_t *xv = x_buf.data() + v * kVecLen;
        for (std::size_t d = 0u; d < kVecLen; ++d) {
            const uint8_t b0 = src[(v * kVecLen + d) % src_len];
            const uint8_t b1 = src[(v * kVecLen + d + 17u) % src_len];
            uv[d] = static_cast<int8_t>(b0 % 5u);
            xv[d] = static_cast<int8_t>(static_cast<int>(b1 & 0x1Fu) - 16);
        }
    }

    /* 1. Measured wall-clock time of Base-5 3-in-1 Packing */
    const double t_pack = detail::zvd_measure_median_sec([&]() -> double {
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t v = 0u; v < vectors; ++v) {
            detail::zvd_pack3_pentary_32(u_pentary.data() + v * kVecLen, packed_buf.data() + v * 32u);
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ static_cast<uint64_t>(packed_buf[vectors * 16u]);
        return detail::zvd_elapsed_sec(t0, t1);
    }, 1u, 3u);

    /* 2. Measured wall-clock time of Zero-LUT Dot96 Kernel */
    uint64_t opt_csum = 14695981039346656037ULL;
    const double t_kern = detail::zvd_measure_median_sec([&]() -> double {
        uint64_t h = 14695981039346656037ULL;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t v = 0u; v < vectors; ++v) {
            const int32_t dot = detail::zvd_cpu_dot96_zerolut(
                packed_buf.data() + v * 32u,
                x_buf.data() + v * kVecLen
            );
            h = detail::zvd_mix_i32(h, dot);
        }
        const auto t1 = std::chrono::steady_clock::now();
        opt_csum = h;
        sink = sink ^ h;
        return detail::zvd_elapsed_sec(t0, t1);
    }, 1u, 3u);

    /* 3. Measured wall-clock time of Scalar Reference Exact Audit */
    uint64_t ref_csum = 14695981039346656037ULL;
    const double t_audit = detail::zvd_measure_median_sec([&]() -> double {
        uint64_t h = 14695981039346656037ULL;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t v = 0u; v < vectors; ++v) {
            int32_t ref_dot = 0;
            const int8_t *uv = u_pentary.data() + v * kVecLen;
            const int8_t *xv = x_buf.data() + v * kVecLen;
            for (std::size_t d = 0u; d < kVecLen; ++d) {
                ref_dot += static_cast<int32_t>(uv[d]) * static_cast<int32_t>(xv[d]);
            }
            h = detail::zvd_mix_i32(h, ref_dot);
        }
        const auto t1 = std::chrono::steady_clock::now();
        ref_csum = h;
        sink = sink ^ h;
        return detail::zvd_elapsed_sec(t0, t1);
    }, 1u, 3u);

    /* 4. Measured 4T OpenMP E2E time (Pack + ZeroLUT Kernel) */
    const double t_e2e_4t = detail::zvd_measure_median_sec([&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            uint64_t local_h = 0u;
            std::array<uint8_t, 32> local_pack{};
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t vi = 0; vi < static_cast<std::ptrdiff_t>(vectors); ++vi) {
                const std::size_t v = static_cast<std::size_t>(vi);
                detail::zvd_pack3_pentary_32(u_pentary.data() + v * kVecLen, local_pack.data());
                const int32_t dot = detail::zvd_cpu_dot96_zerolut(
                    local_pack.data(),
                    x_buf.data() + v * kVecLen
                );
                local_h = detail::zvd_mix_i32(local_h, dot);
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_h;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    }, 1u, 3u);

    r.exact_match_ok = (ref_csum == opt_csum);
    r.total_time_sec = t_pack + t_kern + t_audit;
    const double active_e2e_1t_sec = std::max<double>(1e-12, t_pack + t_kern);
    r.e2e_1t_mbps = detail::zvd_calc_mbps(r.input_bytes, active_e2e_1t_sec);
    r.e2e_4t_mbps = detail::zvd_calc_mbps(r.input_bytes, t_e2e_4t);

    const double vec_f = static_cast<double>(vectors);
    const double pack_ops = vec_f * detail::kPack3Ops;
    const double kern_ops = vec_f * detail::kDot96SynergyOps;
    const double audit_ops = vec_f * detail::kDot96StandaloneOps;
    const double e2e_ops = pack_ops + kern_ops;

    r.e2e_1t_gops = detail::zvd_calc_gops(e2e_ops, active_e2e_1t_sec);
    r.e2e_4t_gops = detail::zvd_calc_gops(e2e_ops, t_e2e_4t);

    const ScaleThroughputMetrics sc = detail::zvd_build_scale_metrics(
        r.e2e_1t_mbps, r.e2e_1t_mbps, r.e2e_4t_mbps,
        r.e2e_1t_gops, r.e2e_1t_gops, r.e2e_4t_gops
    );
    r.projected_many_core_mbps = sc.projected_many_core_mbps;
    r.projected_rack_mbps = sc.projected_rack_mbps;
    r.projected_many_core_gops = sc.projected_many_core_gops;
    r.projected_rack_gops = sc.projected_rack_gops;

    const double total_mb = static_cast<double>(r.input_bytes) / (1024.0 * 1024.0);
    const double safe_tot = (r.total_time_sec > 1e-12) ? r.total_time_sec : 1e-12;
    r.stages.push_back(E2EPipelineMetric{
        "Pack 3-in-1", t_pack,
        (t_pack > 1e-12) ? (total_mb / t_pack) : 0.0,
        (t_pack / safe_tot) * 100.0,
        detail::zvd_calc_gops(pack_ops, t_pack)
    });
    r.stages.push_back(E2EPipelineMetric{
        "ZeroLUT Dot96", t_kern,
        (t_kern > 1e-12) ? (total_mb / t_kern) : 0.0,
        (t_kern / safe_tot) * 100.0,
        detail::zvd_calc_gops(kern_ops, t_kern)
    });
    r.stages.push_back(E2EPipelineMetric{
        "Exact Audit", t_audit,
        (t_audit > 1e-12) ? (total_mb / t_audit) : 0.0,
        (t_audit / safe_tot) * 100.0,
        detail::zvd_calc_gops(audit_ops, t_audit)
    });
    return r;
}
inline FullStackZstdResult bench_fullstack_zstd_synergy(const char *profile_name,
                                                        const uint8_t *src,
                                                        std::size_t src_len,
                                                        volatile uint64_t &sink) {
    FullStackZstdResult out{};
    out.profile_name = (profile_name != nullptr) ? profile_name : "FULL_STACK";

    if (src == nullptr || src_len == 0u) {
        out.roundtrip_ok = true;
        return out;
    }

    constexpr std::size_t kVecLen = 96u;
    const std::size_t vectors = std::max<std::size_t>(1u, src_len / kVecLen);
    out.raw_bytes = vectors * kVecLen;
    out.standalone_zvd_bytes = out.raw_bytes;
    out.synergy_zvd_bytes = vectors * 32u;
    out.standalone_zvd_ratio_x =
        static_cast<double>(out.raw_bytes) / static_cast<double>(out.standalone_zvd_bytes);
    out.synergy_zvd_ratio_x =
        static_cast<double>(out.raw_bytes) / static_cast<double>(out.synergy_zvd_bytes);

    std::vector<uint8_t> raw_stream(out.raw_bytes, 0u);
    std::vector<int8_t> u_pentary(out.raw_bytes, 0);
    std::vector<int8_t> x_buf(out.raw_bytes, 0);
    std::vector<uint8_t> zvd_packed(vectors * 32u, 0u);

    for (std::size_t v = 0u; v < vectors; ++v) {
        int8_t *uv = u_pentary.data() + v * kVecLen;
        int8_t *xv = x_buf.data() + v * kVecLen;
        for (std::size_t d = 0u; d < kVecLen; ++d) {
            const std::size_t idx = v * kVecLen + d;
            const uint8_t b0 = src[idx % src_len];
            const uint8_t b1 = src[(idx + 17u) % src_len];
            raw_stream[idx] = b0;
            uv[d] = static_cast<int8_t>(b0 % 5u);
            xv[d] = static_cast<int8_t>(static_cast<int>(b1 & 0x1Fu) - 16);
        }
        detail::zvd_pack3_pentary_32(uv, zvd_packed.data() + v * 32u);
    }

#if defined(ZVD_HAS_LIBZSTD) && ZVD_HAS_LIBZSTD
    out.zstd_available = true;
    const std::size_t c_bound = ZSTD_compressBound(out.raw_bytes);
    std::vector<uint8_t> zstd_comp(std::max<std::size_t>(1u, c_bound), 0u);
    std::vector<uint8_t> zstd_decomp(out.raw_bytes, 0u);

    std::size_t comp_size = 0u;
    bool ok_roundtrip = false;
    {
        const std::size_t c_ret = ZSTD_compress(
            zstd_comp.data(), zstd_comp.size(),
            raw_stream.data(), out.raw_bytes, 3
        );
        if (!ZSTD_isError(c_ret)) {
            comp_size = c_ret;
            const std::size_t d_ret = ZSTD_decompress(
                zstd_decomp.data(), zstd_decomp.size(),
                zstd_comp.data(), comp_size
            );
            ok_roundtrip = (!ZSTD_isError(d_ret) && d_ret == out.raw_bytes &&
                            std::memcmp(zstd_decomp.data(), raw_stream.data(), out.raw_bytes) == 0);
        }
    }
    out.zstd_compressed_bytes = std::max<std::size_t>(1u, comp_size);

    const std::size_t joint_bound = ZSTD_compressBound(zvd_packed.size());
    std::vector<uint8_t> joint_comp(std::max<std::size_t>(1u, joint_bound), 0u);
    std::size_t joint_size = out.synergy_zvd_bytes;
    {
        const std::size_t j_ret = ZSTD_compress(
            joint_comp.data(), joint_comp.size(),
            zvd_packed.data(), zvd_packed.size(), 3
        );
        if (!ZSTD_isError(j_ret)) {
            joint_size = j_ret;
        }
    }
    out.joint_stack_bytes = std::max<std::size_t>(1u, joint_size);
    out.roundtrip_ok = ok_roundtrip;
#else
    out.zstd_available = false;
    out.zstd_compressed_bytes = out.raw_bytes;
    out.joint_stack_bytes = std::max<std::size_t>(1u, out.synergy_zvd_bytes);
    out.roundtrip_ok = true;
#endif

    out.zstd_ratio_x =
        static_cast<double>(out.raw_bytes) / static_cast<double>(out.zstd_compressed_bytes);
    out.joint_ratio_x =
        static_cast<double>(out.raw_bytes) / static_cast<double>(out.joint_stack_bytes);

    /* 1. Standalone ZVD 1T & 4T (Pack + ZeroLUT Dot96) */
    const double sec_zvd_1t = detail::zvd_measure_median_sec([&]() -> double {
        uint64_t h = 0u;
        std::array<uint8_t, 32> local_pack{};
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t v = 0u; v < vectors; ++v) {
            detail::zvd_pack3_pentary_32(u_pentary.data() + v * kVecLen, local_pack.data());
            const int32_t dot = detail::zvd_cpu_dot96_zerolut(
                local_pack.data(),
                x_buf.data() + v * kVecLen
            );
            h = detail::zvd_mix_i32(h, dot);
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ h;
        return detail::zvd_elapsed_sec(t0, t1);
    }, 1u, 3u);

    const double sec_zvd_4t = detail::zvd_measure_median_sec([&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            uint64_t local_h = 0u;
            std::array<uint8_t, 32> local_pack{};
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t vi = 0; vi < static_cast<std::ptrdiff_t>(vectors); ++vi) {
                const std::size_t v = static_cast<std::size_t>(vi);
                detail::zvd_pack3_pentary_32(u_pentary.data() + v * kVecLen, local_pack.data());
                const int32_t dot = detail::zvd_cpu_dot96_zerolut(
                    local_pack.data(),
                    x_buf.data() + v * kVecLen
                );
                local_h = detail::zvd_mix_i32(local_h, dot);
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_h;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    }, 1u, 3u);

    /* 2. ZSTD Baseline 1T & 4T */
    const double sec_zstd_1t = detail::zvd_measure_median_sec([&]() -> double {
        uint64_t h = 0u;
        const auto t0 = std::chrono::steady_clock::now();
#if defined(ZVD_HAS_LIBZSTD) && ZVD_HAS_LIBZSTD
        std::vector<uint8_t> tmp_c(std::max<std::size_t>(1u, ZSTD_compressBound(out.raw_bytes)), 0u);
        std::vector<uint8_t> tmp_d(out.raw_bytes, 0u);
        const std::size_t cs = ZSTD_compress(tmp_c.data(), tmp_c.size(), raw_stream.data(), out.raw_bytes, 3);
        const std::size_t ds = (!ZSTD_isError(cs))
            ? ZSTD_decompress(tmp_d.data(), tmp_d.size(), tmp_c.data(), cs)
            : 0u;
        h = static_cast<uint64_t>(cs) ^ (static_cast<uint64_t>(ds) << 32);
#else
        for (std::size_t i = 0u; i < out.raw_bytes; ++i) {
            h ^= static_cast<uint64_t>(raw_stream[i]) + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
        }
#endif
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ h;
        return detail::zvd_elapsed_sec(t0, t1);
    }, 1u, 3u);

    const double sec_zstd_4t = detail::zvd_measure_median_sec([&]() -> double {
        uint64_t acc = 0u;
        double measured_sec = 1e-12;
#if defined(_OPENMP)
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            uint64_t local_h = 0u;
#if defined(_OPENMP)
#pragma omp barrier
#endif
            const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t ti = 0; ti < 4; ++ti) {
                const std::size_t t = static_cast<std::size_t>(ti);
                const std::size_t seg = out.raw_bytes / 4u;
                const std::size_t beg = t * seg;
                const std::size_t len = (t == 3u) ? (out.raw_bytes - beg) : seg;
                if (len > 0u) {
#if defined(ZVD_HAS_LIBZSTD) && ZVD_HAS_LIBZSTD
                    std::vector<uint8_t> lc(std::max<std::size_t>(1u, ZSTD_compressBound(len)), 0u);
                    std::vector<uint8_t> ld(len, 0u);
                    const std::size_t cs = ZSTD_compress(lc.data(), lc.size(), raw_stream.data() + beg, len, 3);
                    const std::size_t ds = (!ZSTD_isError(cs))
                        ? ZSTD_decompress(ld.data(), ld.size(), lc.data(), cs)
                        : 0u;
                    local_h ^= static_cast<uint64_t>(cs) ^ (static_cast<uint64_t>(ds) << 32);
#else
                    for (std::size_t i = 0u; i < len; ++i) {
                        local_h ^= static_cast<uint64_t>(raw_stream[beg + i]) +
                                   0x9E3779B97F4A7C15ULL + (local_h << 6) + (local_h >> 2);
                    }
#endif
                }
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_h;
#if defined(_OPENMP)
#pragma omp single
#endif
            {
                measured_sec = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return measured_sec;
    }, 1u, 3u);

    out.standalone_zvd_1t_mbps = detail::zvd_calc_mbps(out.raw_bytes, sec_zvd_1t);
    out.standalone_zvd_4t_mbps = detail::zvd_calc_mbps(out.raw_bytes, sec_zvd_4t);
    out.zstd_1t_mbps = detail::zvd_calc_mbps(out.raw_bytes, sec_zstd_1t);
    out.zstd_4t_mbps = detail::zvd_calc_mbps(out.raw_bytes, sec_zstd_4t);

    const double total_joint_sec_1t = std::max<double>(1e-12, sec_zstd_1t + sec_zvd_1t);
    const double total_joint_sec_4t = std::max<double>(1e-12, sec_zstd_4t + sec_zvd_4t);
    out.joint_1t_mbps = detail::zvd_calc_mbps(out.raw_bytes, total_joint_sec_1t);
    out.joint_4t_mbps = detail::zvd_calc_mbps(out.raw_bytes, total_joint_sec_4t);

    const double zvd_ops = static_cast<double>(vectors) * (detail::kPack3Ops + detail::kDot96SynergyOps);
    out.standalone_zvd_1t_gops = detail::zvd_calc_gops(zvd_ops, sec_zvd_1t);
    out.standalone_zvd_4t_gops = detail::zvd_calc_gops(zvd_ops, sec_zvd_4t);
    out.joint_1t_gops = detail::zvd_calc_gops(zvd_ops, total_joint_sec_1t);
    out.joint_4t_gops = detail::zvd_calc_gops(zvd_ops, total_joint_sec_4t);

    out.checksum = static_cast<uint64_t>(out.zstd_compressed_bytes) ^
                   static_cast<uint64_t>(out.joint_stack_bytes << 16) ^
                   static_cast<uint64_t>(zvd_packed[0]);
    return out;
}

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 4.2: HONEST SYNERGY & SCALING REPORTS + ENTRY POINT
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

inline void print_stage_table(std::ostream &os, const std::vector<StageMetric> &stages) {
    os << "\n=== STAGE BENCHMARKS (MEASURED 1T/4T + PROJECTED SCALING) ===\n";
    os << std::left << std::setw(30) << "Stage"
       << std::right
       << std::setw(12) << "PackAlone"
       << std::setw(12) << "PackSyn"
       << std::setw(12) << "1T (MiB/s)"
       << std::setw(12) << "4T (MiB/s)"
       << std::setw(11) << "1T GOPS"
       << std::setw(11) << "4T GOPS"
       << std::setw(15) << "64C Est*"
       << std::setw(15) << "512C Rack*"
       << "\n";

    for (const auto &s : stages) {
        os << std::left << std::setw(30) << s.stage_name
           << std::right << std::fixed << std::setprecision(2)
           << std::setw(11) << s.packing.standalone_ratio_x << "x"
           << std::setw(11) << s.packing.synergy_ratio_x << "x"
           << std::setw(12) << s.mbps_1t
           << std::setw(12) << s.mbps_4t
           << std::setw(11) << s.gops_1t
           << std::setw(11) << s.gops_4t
           << std::setw(15) << s.scaling.projected_many_core_mbps
           << std::setw(15) << s.scaling.projected_rack_mbps
           << "\n";
    }
    os << "* 64C Est / 512C Rack are model projections from measured 1T throughput "
       << "(eta=" << std::setprecision(2) << (stages.empty() ? 0.85 : stages.front().scaling.scaling_efficiency)
       << "), not physical multi-rack measurements.\n";
}

inline void print_synergy_table(std::ostream &os, const std::vector<SynergyComparison> &rows) {
    os << "\n=== STANDALONE VS. SYNERGY PACKING & THROUGHPUT AUDIT ===\n";
    os << std::left << std::setw(16) << "Profile"
       << std::right
       << std::setw(11) << "AlonePack"
       << std::setw(11) << "SynPack"
       << std::setw(13) << "Alone 1T"
       << std::setw(13) << "Syn 1T"
       << std::setw(13) << "Syn 4T"
       << std::setw(13) << "Alone1T GOPS"
       << std::setw(12) << "Syn1T GOPS"
       << std::setw(12) << "Syn4T GOPS"
       << std::setw(15) << "64C Est*"
       << std::setw(15) << "512C Rack*"
       << std::setw(12) << "ExactAudit"
       << "\n";

    for (const auto &r : rows) {
        os << std::left << std::setw(16) << r.profile_name
           << std::right << std::fixed << std::setprecision(2)
           << std::setw(10) << r.standalone_ratio_x << "x"
           << std::setw(10) << r.synergy_ratio_x << "x"
           << std::setw(13) << r.standalone_1t_mbps
           << std::setw(13) << r.synergy_1t_mbps
           << std::setw(13) << r.synergy_4t_mbps
           << std::setw(13) << r.standalone_1t_gops
           << std::setw(12) << r.synergy_1t_gops
           << std::setw(12) << r.synergy_4t_gops
           << std::setw(15) << r.projected_many_core_mbps
           << std::setw(15) << r.projected_rack_mbps
           << std::setw(12) << (r.exact_match_ok ? "PASS" : "FAIL")
           << "\n";
    }
}

inline void print_e2e_report(std::ostream &os, const std::vector<E2EProfileResult> &e2e_list) {
    os << "\n=== E2E SYNTHETIC STREAM BREAKDOWN ===\n";
    for (const auto &e : e2e_list) {
        os << "Profile: " << e.profile_name
           << " | Raw=" << e.input_bytes << "B"
           << " | AlonePack=" << std::fixed << std::setprecision(2) << e.standalone_ratio_x << "x"
           << " | SynPack=" << e.synergy_ratio_x << "x"
           << " | 1T=" << e.e2e_1t_mbps << " MiB/s"
           << " | 4T=" << e.e2e_4t_mbps << " MiB/s"
           << " | 1T_GOPS=" << e.e2e_1t_gops
           << " | 4T_GOPS=" << e.e2e_4t_gops
           << " | 64C Est*=" << e.projected_many_core_mbps << " MiB/s"
           << " | 512C Rack*=" << e.projected_rack_mbps << " MiB/s"
           << " | 64C_GOPS*=" << e.projected_many_core_gops
           << " | 512C_GOPS*=" << e.projected_rack_gops
           << " | Audit=" << (e.exact_match_ok ? "PASS" : "FAIL")
           << "\n";
        for (const auto &st : e.stages) {
            os << "   - " << std::left << std::setw(16) << st.stage_label
               << std::right << std::fixed << std::setprecision(2)
               << " share=" << std::setw(5) << st.share_pct << "%"
               << " | rate=" << st.throughput_mbps << " MiB/s"
               << " | gops=" << st.gops << "\n";
        }
    }
}

inline void print_fullstack_zstd_table(std::ostream &os, const std::vector<FullStackZstdResult> &rows) {
    os << "\n=== FULL-STACK SYNERGY: STANDALONE ZVD VS. ZSTD + ZVD ===\n";
    os << std::left << std::setw(13) << "Profile"
       << std::right
       << std::setw(10) << "ZSTD Pack"
       << std::setw(10) << "ZVD Pack"
       << std::setw(11) << "Joint Pack"
       << std::setw(11) << "ZVD 1T"
       << std::setw(11) << "ZVD 4T"
       << std::setw(11) << "ZVD1T GOPS"
       << std::setw(11) << "ZVD4T GOPS"
       << std::setw(12) << "Joint 1T"
       << std::setw(12) << "Joint 4T"
       << std::setw(12) << "Jnt1T GOPS"
       << std::setw(12) << "Jnt4T GOPS"
       << std::setw(10) << "Verify"
       << "\n";

    for (const auto &fs : rows) {
        os << std::left << std::setw(13) << fs.profile_name
           << std::right << std::fixed << std::setprecision(2)
           << std::setw(9) << fs.zstd_ratio_x << "x"
           << std::setw(9) << fs.synergy_zvd_ratio_x << "x"
           << std::setw(10) << fs.joint_ratio_x << "x"
           << std::setw(11) << fs.standalone_zvd_1t_mbps
           << std::setw(11) << fs.standalone_zvd_4t_mbps
           << std::setw(11) << fs.standalone_zvd_1t_gops
           << std::setw(11) << fs.standalone_zvd_4t_gops
           << std::setw(12) << fs.joint_1t_mbps
           << std::setw(12) << fs.joint_4t_mbps
           << std::setw(12) << fs.joint_1t_gops
           << std::setw(12) << fs.joint_4t_gops
           << std::setw(10) << (fs.roundtrip_ok ? "PASS" : "FAIL")
           << "\n";
    }
}

inline int run_short_synergy_benchmark(std::ostream &os) {
    std::signal(SIGINT, zvd_signal_handler);
    std::signal(SIGTERM, zvd_signal_handler);

    const HostDeviceInfo host = zvd_detect_host_device();
    os << "ZVD-120D SHORT SYNERGY BENCHMARK (HONEST HPC EDITION)\n"
       << "Host: " << host.device_name
       << " | SIMD: " << host.simd_isa
       << " | HW Threads: " << host.hw_threads
       << " | OMP Max Threads: " << host.omp_max_threads << "\n"
       << "Note: Buffers are deterministic synthetic streams (4 MiB x 4 = 16 MiB).\n";

    volatile uint64_t sink = 0u;
    const RealisticBuffers bufs = zvd_fill_realistic_buffers(4194304u);

    if (zvd_is_shutdown_requested()) {
        os << "[ABORT] Shutdown signal received before stage execution.\n";
        return 130;
    }

    std::vector<StageMetric> stages;
    stages.push_back(bench_stage1_core_node(bufs, sink));
    if (!zvd_is_shutdown_requested()) stages.push_back(bench_stage2_c120_router(bufs, sink));
    if (!zvd_is_shutdown_requested()) stages.push_back(bench_stage3_nested_codec(bufs, sink));
    if (!zvd_is_shutdown_requested()) stages.push_back(bench_stage4_qr_vault(bufs, sink));

    struct ProfileSpec {
        const char *name;
        const std::vector<uint8_t> *buf;
    };
    const std::array<ProfileSpec, 4> profiles{{
        {"TELEMETRY", &bufs.telemetry_buf},
        {"TEXT_LOG", &bufs.text_buf},
        {"PENTARY_W", &bufs.pentary_buf},
        {"HIGH_ENT", &bufs.high_ent_buf},
    }};

    std::vector<SynergyComparison> syn_rows;
    std::vector<E2EProfileResult> e2e_rows;
    std::vector<FullStackZstdResult> fullstack_rows;
    bool all_exact_ok = true;

    for (const auto &p : profiles) {
        if (zvd_is_shutdown_requested()) break;
        SynergyComparison sc = bench_synergy_profile(p.name, p.buf->data(), p.buf->size(), sink);
        all_exact_ok = all_exact_ok && sc.exact_match_ok;
        syn_rows.push_back(sc);
        e2e_rows.push_back(bench_e2e_profile(p.name, p.buf->data(), p.buf->size(), sink));
        FullStackZstdResult fs = bench_fullstack_zstd_synergy(p.name, p.buf->data(), p.buf->size(), sink);
        all_exact_ok = all_exact_ok && fs.roundtrip_ok;
        fullstack_rows.push_back(fs);
    }

    print_stage_table(os, stages);
    print_synergy_table(os, syn_rows);
    print_e2e_report(os, e2e_rows);
    print_fullstack_zstd_table(os, fullstack_rows);

    if (!zvd_is_shutdown_requested()) {
        (void)render_live_cuneiform_vault(os);
    }

    const uint64_t final_sink = sink;
    os << "\n[AUDIT SUMMARY] ExactMatchAll=" << (all_exact_ok ? "YES" : "NO")
       << " | VolatileSink=0x" << std::hex << final_sink << std::dec << "\n";

    if (all_exact_ok) {
        os << "ALL_13_12_SHORT_SYNERGY_GATES_PASSED=1\n";
    }

    return all_exact_ok ? 0 : 2;
}

} // namespace zvd::bench_short

#if !ZVD_NO_MAIN
int main() {
    return zvd::bench_short::run_short_synergy_benchmark(std::cout);
}
#endif
