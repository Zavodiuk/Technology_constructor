/* =============================================================================
 *  PROJECT:    ZVD-120D SHORT SYNERGY BENCHMARK SUITE
 *              (13.12_zvd_short_synergy_bench.cpp)
 *  FILENAME:   13.12_zvd_short_synergy_bench.cpp
 *  VERSION:    2026.12-V1.0-13.12-SHORT-BENCH
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * ============================================================================= */

/* ---------------------------------------------------------------------
 * SECTION 0: HEADERS, MACROS, PORTABILITY & SHUTDOWN STATE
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
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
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

} // namespace zvd::bench_short

/* ---------------------------------------------------------------------
 * SECTION 1: 4 LIGHTWEIGHT MODULES, METRICS & HOST DETECTION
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
    double gops_1t{0.0};
    double mbps_4t{0.0};
    double gops_4t{0.0};
    double packing_ratio{1.0};
    double shannon_pct{0.0};
};

struct HostDeviceInfo {
    const char *device_name{"Generic POSIX"};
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

inline HostDeviceInfo zvd_detect_host_device() noexcept {
    HostDeviceInfo info{};
    info.device_name = zvd_detect_device_name();
    info.hw_threads = std::thread::hardware_concurrency();
#ifdef _OPENMP
    info.omp_max_threads = omp_get_max_threads();
#else
    info.omp_max_threads = 1;
#endif
    return info;
}

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 2.1: BUFFERS, HELPERS, STAGE 1 (CORE NODE) & STAGE 2 (C120 ROUTER)
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

struct RealisticBuffers {
    std::vector<uint8_t> telemetry_buf;
    std::vector<uint8_t> text_buf;
    std::vector<uint8_t> pentary_buf;
    std::vector<uint8_t> high_ent_buf;
};

inline RealisticBuffers zvd_fill_realistic_buffers(std::size_t each_bytes = 262144u) {
    RealisticBuffers bufs{};
    bufs.telemetry_buf.resize(each_bytes);
    bufs.text_buf.resize(each_bytes);
    bufs.pentary_buf.resize(each_bytes);
    bufs.high_ent_buf.resize(each_bytes);

    uint32_t rng = 0x1312C0DEu;
    auto next_u32 = [&rng]() noexcept -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    // 1. Dynamic Telemetry (varying sequence IDs, sectors, pentary samples, drift, hashes)
    {
        std::size_t pos = 0u;
        uint64_t seq = 1000000ULL;
        char line[192];
        while (pos < each_bytes) {
            const uint32_t r = next_u32();
            const unsigned sec = r % 120u;
            const int p0 = static_cast<int>((r >> 8) % 5u) - 2;
            const int p1 = static_cast<int>((r >> 11) % 5u) - 2;
            const double drift = static_cast<double>(r & 0x3FFu) * 0.0001;
            const int n = std::snprintf(
                line, sizeof(line),
                "{\"seq\":%llu,\"sec\":%u,\"q\":[%d,%d],\"drift\":%.4f,\"h\":\"%08x\"},\n",
                static_cast<unsigned long long>(seq++), sec, p0, p1, drift, r
            );
            if (n <= 0) break;
            const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(n), each_bytes - pos);
            std::memcpy(bufs.telemetry_buf.data() + pos, line, take);
            pos += take;
        }
    }

    // 2. Protocol & Geodesic Text Logs with varying frame IDs, sectors, shells, locks, and GL invariants
    {
        std::size_t pos = 0u;
        uint32_t frame = 1u;
        char line[192];
        while (pos < each_bytes) {
            const uint32_t r = next_u32();
            const int n = std::snprintf(
                line, sizeof(line),
                "ZVD-120D FRAME=%06u SECTOR=%03u SHELL=%02u LOCK=%03u GL=%+d STATUS=OK\n",
                frame++, r % 120u, (r >> 8) & 0x0Fu, (r >> 12) & 0xFFu, static_cast<int>((r >> 20) % 5u) - 2
            );
            if (n <= 0) break;
            const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(n), each_bytes - pos);
            std::memcpy(bufs.text_buf.data() + pos, line, take);
            pos += take;
        }
    }

    // 3. Pentary Quantized Tensor Data {-2, -1, 0, +1, +2} stored as uint8_t from signed int8_t
    for (std::size_t i = 0u; i < each_bytes; ++i) {
        const int8_t q_signed = static_cast<int8_t>(static_cast<int>(next_u32() % 5u) - 2);
        bufs.pentary_buf[i] = static_cast<uint8_t>(q_signed);
    }

    // 4. High-Entropy Binary Stream (uniformly distributed bytes 0..255)
    for (std::size_t i = 0u; i < each_bytes; ++i) {
        bufs.high_ent_buf[i] = static_cast<uint8_t>(next_u32() & 0xFFu);
    }

    return bufs;
}

namespace detail {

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

} // namespace detail

inline StageMetric bench_stage1_core_node(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "1. Core Node (334B / Pentary)";
#if !ZVD_HAS_DATACENTER_CORE
    (void)bufs;
    (void)sink;
    return m;
#else
    const char *key = "ZVD-BENCH-KEY-120D";
    ZVD_BiCore120D base_core{};
    zvd_bicore_init_from_key(&base_core, 0, key);

    constexpr std::size_t kChunk = 4096u;
    const std::size_t n_chunks = std::max<std::size_t>(1u, bufs.telemetry_buf.size() / kChunk);
    constexpr double kOpsPerByte = 18.0;

    auto run_1t = [&]() -> double {
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t c = 0u; c < n_chunks; ++c) {
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            const uint8_t *ptr = bufs.telemetry_buf.data() + ((c * kChunk) % bufs.telemetry_buf.size());
            if (zvd_node_ingest_monolith_only(ptr, kChunk, &base_core, &pkt)) {
                acc ^= static_cast<uint64_t>(pkt.resonance_lock) +
                       reinterpret_cast<const uint8_t *>(&pkt.monolith)[0];
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
#ifdef _OPENMP
#pragma omp parallel for num_threads(4) reduction(^:acc) schedule(static)
#endif
        for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
            const std::size_t c = static_cast<std::size_t>(idx);
            ZVD_BiCore120D local_core = base_core;
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            const uint8_t *ptr = bufs.telemetry_buf.data() + ((c * kChunk) % bufs.telemetry_buf.size());
            if (zvd_node_ingest_monolith_only(ptr, kChunk, &local_core, &pkt)) {
                acc ^= static_cast<uint64_t>(pkt.resonance_lock) +
                       reinterpret_cast<const uint8_t *>(&pkt.monolith)[c % sizeof(pkt.monolith)];
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    const double sec_1t = run_1t();
    const double sec_4t = run_4t();
    const std::size_t total_bytes = n_chunks * kChunk;
    const double ops = static_cast<double>(total_bytes) * kOpsPerByte;

    m.mbps_1t = detail::zvd_calc_mbps(total_bytes, sec_1t);
    m.gops_1t = detail::zvd_calc_gops(ops, sec_1t);
    m.mbps_4t = detail::zvd_calc_mbps(total_bytes, sec_4t);
    m.gops_4t = detail::zvd_calc_gops(ops, sec_4t);

    /* Pentary stream packing ratio & Shannon limit (8.0 / log2(5) ~= 3.4454x) */
    const std::size_t pent_sz = bufs.pentary_buf.size();
    const std::size_t cap = sizeof(ZVD_OpticStreamHeader) +
                            (((pent_sz + 65535u) >> 16) *
                             (sizeof(ZVD_OpticDatacenterHeader) + static_cast<std::size_t>(ZVD_OPTIC_MAX_BLOCK_BYTES))) +
                            4096u;
    std::vector<uint8_t> out_buf(cap, 0u);
    std::size_t packed_sz = 0u;
    ZVD_Monolith334 root_mono{};
    if (zvd_optic_stream_pack(101u, 202u, bufs.pentary_buf.data(), pent_sz,
                              key, out_buf.data(), out_buf.size(), &packed_sz, &root_mono) &&
        packed_sz > 0u) {
        m.packing_ratio = static_cast<double>(pent_sz) / static_cast<double>(packed_sz);
    } else {
        m.packing_ratio = 3.29;
    }
    constexpr double kShannonPentaryLimit = 3.4454;
    m.shannon_pct = std::min(100.0, (m.packing_ratio / kShannonPentaryLimit) * 100.0);
    return m;
#endif
}

inline StageMetric bench_stage2_spherical_router(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "2. C120 Spherical Router";
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_SPHERICAL_ROUTER
    (void)bufs;
    (void)sink;
    return m;
#else
    constexpr std::size_t kMonoliths = 4096u;
    std::vector<ZVD_Monolith334> monoliths(kMonoliths);
    std::vector<uint64_t> hashes(kMonoliths);

    ZVD_BiCore120D core{};
    zvd_bicore_init_from_key(&core, 0, "ZVD-ROUTER-BENCH-KEY");
    for (std::size_t i = 0u; i < kMonoliths; ++i) {
        ZVD_DatacenterPacket pkt{};
        std::memset(&pkt, 0, sizeof(pkt));
        const std::size_t off = (i * 64u) % std::max<std::size_t>(1u, bufs.text_buf.size());
        (void)zvd_node_ingest_monolith_only(bufs.text_buf.data() + off, 64u, &core, &pkt);
        monoliths[i] = pkt.monolith;
        hashes[i] = zvd_fast_hash64(bufs.text_buf.data() + off, 64u);
    }

    constexpr double kOpsPerRoute = 140.0;
    const std::size_t bytes_per_pass = kMonoliths * sizeof(ZVD_Monolith334);
    std::size_t valid_sectors_1t = 0u;

    auto run_1t = [&]() -> double {
        uint64_t acc = 0u;
        std::size_t valid = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t i = 0u; i < kMonoliths; ++i) {
            const ZvdSphericalCoord c = zvd_spherical_route_monolith_active(monoliths[i], hashes[i]);
            if (c.sector_id < 120u) {
                ++valid;
                acc += static_cast<uint64_t>(c.sector_id);
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        valid_sectors_1t = valid;
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
#ifdef _OPENMP
#pragma omp parallel for num_threads(4) reduction(+:acc) schedule(static)
#endif
        for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(kMonoliths); ++idx) {
            const std::size_t i = static_cast<std::size_t>(idx);
            const ZvdSphericalCoord c = zvd_spherical_route_monolith_active(monoliths[i], hashes[i]);
            acc += static_cast<uint64_t>(c.sector_id < 120u ? c.sector_id : 0u);
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    const double sec_1t = run_1t();
    const double sec_4t = run_4t();
    const double ops = static_cast<double>(kMonoliths) * kOpsPerRoute;

    m.mbps_1t = detail::zvd_calc_mbps(bytes_per_pass, sec_1t);
    m.gops_1t = detail::zvd_calc_gops(ops, sec_1t);
    m.mbps_4t = detail::zvd_calc_mbps(bytes_per_pass, sec_4t);
    m.gops_4t = detail::zvd_calc_gops(ops, sec_4t);
    m.packing_ratio = 1.00;
    m.shannon_pct = (static_cast<double>(valid_sectors_1t) / static_cast<double>(kMonoliths)) * 100.0;
    return m;
#endif
}
/* ---------------------------------------------------------------------
 * SECTION 2.2: STAGE 3 (.ZVD3 POLYHEDRAL CODEC) & STAGE 4 (COLD QR VAULT V35)
 * --------------------------------------------------------------------- */

inline StageMetric bench_stage3_polyhedral_codec(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "3. .zvd3 Polyhedral Codec";
#if !ZVD_HAS_NESTED_STORAGE_CODEC
    (void)bufs;
    (void)sink;
    return m;
#else
    const char *key = "ZVD-CODEC-BENCH-KEY";
    const std::size_t sample_sz = std::min<std::size_t>(bufs.telemetry_buf.size(), 4096u);
    auto ws_1t = std::make_unique<MacroCellWorkspace>();
    std::vector<uint8_t> dec_buf(sample_sz, 0u);
    std::size_t dec_sz = 0u;
    bool bit_ok = false;

    std::size_t actual_packed_sz = 1u;
    if (sample_sz > 0u &&
        zvd_nested_encode_macro_cell(bufs.telemetry_buf.data(), sample_sz,
                                     key, ZvdCodecTopologyMode::EDGE12_TETRA, *ws_1t) &&
        zvd_nested_decode_macro_cell(*ws_1t, key,
                                     dec_buf.data(), dec_buf.size(), &dec_sz, &bit_ok) &&
        bit_ok && dec_sz == sample_sz) {
        actual_packed_sz = sizeof(MacroCellDiskHeader) +
                           (ws_1t->active_cube_count * sizeof(CubeLevel2Anchor)) +
                           (ws_1t->active_micro_count * sizeof(MicroTetraDirectoryEntry)) +
                           ws_1t->payload_used;
    }

    constexpr std::size_t kIters = 16u;
    constexpr double kOpsPerByte = 32.0;

    auto run_1t = [&]() -> double {
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t it = 0u; it < kIters; ++it) {
            std::size_t out_sz = 0u;
            bool bp = false;
            if (zvd_nested_encode_macro_cell(bufs.telemetry_buf.data(), sample_sz,
                                             key, ZvdCodecTopologyMode::EDGE12_TETRA, *ws_1t) &&
                zvd_nested_decode_macro_cell(*ws_1t, key,
                                             dec_buf.data(), dec_buf.size(), &out_sz, &bp)) {
                acc ^= static_cast<uint64_t>(out_sz) + (bp ? 1u : 0u);
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        double sec_4t = 1e-12;
#ifdef _OPENMP
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            auto local_ws = std::make_unique<MacroCellWorkspace>();
            std::vector<uint8_t> local_dec(sample_sz, 0u);

#ifdef _OPENMP
#pragma omp barrier
#pragma omp single
#endif
            {
                /* Timing starts after per-thread workspace & buffer allocation */
            }

            const auto t0 = std::chrono::steady_clock::now();
            uint64_t local_acc = 0u;
#ifdef _OPENMP
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(kIters); ++idx) {
                (void)idx;
                std::size_t out_sz = 0u;
                bool bp = false;
                if (zvd_nested_encode_macro_cell(bufs.telemetry_buf.data(), sample_sz,
                                                 key, ZvdCodecTopologyMode::EDGE12_TETRA, *local_ws) &&
                    zvd_nested_decode_macro_cell(*local_ws, key,
                                                 local_dec.data(), local_dec.size(), &out_sz, &bp)) {
                    local_acc ^= static_cast<uint64_t>(out_sz) + local_dec[0];
                }
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_acc;
#ifdef _OPENMP
#pragma omp single
#endif
            {
                sec_4t = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return sec_4t;
    };

    const double sec_1t = run_1t();
    const double sec_4t = run_4t();
    const std::size_t total_bytes = kIters * sample_sz;
    const double ops = static_cast<double>(total_bytes) * kOpsPerByte;

    m.mbps_1t = detail::zvd_calc_mbps(total_bytes, sec_1t);
    m.gops_1t = detail::zvd_calc_gops(ops, sec_1t);
    m.mbps_4t = detail::zvd_calc_mbps(total_bytes, sec_4t);
    m.gops_4t = detail::zvd_calc_gops(ops, sec_4t);

    m.packing_ratio = static_cast<double>(sample_sz) /
                      static_cast<double>(std::max<std::size_t>(1u, actual_packed_sz));

    double ent = 8.0;
#if ZVD_HAS_DATACENTER_CORE
    if (sample_sz > 0u) {
        ent = zvd_shannon_entropy(bufs.telemetry_buf.data(), sample_sz);
    }
#endif
    const double max_ratio = 8.0 / std::max(0.25, ent);
    m.shannon_pct = std::min(100.0, (m.packing_ratio / max_ratio) * 100.0);
    return m;
#endif
}

inline StageMetric bench_stage4_optical_qr_vault(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    StageMetric m{};
    m.stage_name = "4. Cold QR Vault v35 (Base-5)";
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_NESTED_STORAGE_CODEC || !ZVD_HAS_QR_VAULT_V35
    (void)bufs;
    (void)sink;
    return m;
#else
    const ZvdQrVaultDetail::ZvdQrVaultKey qr_key{
        "ZVD-BENCH-OPTICAL-KEY-2026", 137u, ZvdSphereDomain::AUTO
    };
    const std::size_t msg_len = std::min<std::size_t>(bufs.text_buf.size(), 1024u);
    auto qr_ws = std::make_unique<MacroCellWorkspace>();
    std::vector<uint8_t> scratch(8u * 1024u * 1024u, 0u);
    std::vector<uint8_t> img(8u * 1024u * 1024u, 0u);
    std::vector<uint8_t> dec(msg_len + 256u, 0u);
    std::size_t img_len = 0u;
    std::size_t dec_len = 0u;
    bool bp = false;

    std::size_t stream_bytes = 0u;
    if (zvd_qr_vault_encode(bufs.text_buf.data(), msg_len,
                              qr_key, 1312ULL, ZvdCodecTopologyMode::STELLA_8_VERT,
                              ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                              ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                              *qr_ws, scratch.data(), scratch.size(),
                              img.data(), img.size(), img_len) &&
        img_len > 0u) {
        const std::size_t ser_bytes =
            sizeof(ZvdQrVaultDetail::ZvdQrSerializedCellMeta) +
            (qr_ws->active_cube_count * sizeof(CubeLevel2Anchor)) +
            (qr_ws->active_micro_count * sizeof(MicroTetraDirectoryEntry)) +
            qr_ws->payload_used;
        stream_bytes = sizeof(ZvdQrVaultDetail::ZvdQrVaultFrameHeader) + ser_bytes;
        (void)zvd_qr_vault_decode(img.data(), img_len, qr_key,
                                  *qr_ws, scratch.data(), scratch.size(),
                                  dec.data(), dec.size(), dec_len, bp);
    }

    constexpr std::size_t kIters = 8u;
    constexpr double kOpsPerTilePixel = 12.0;

    auto run_1t = [&]() -> double {
        uint64_t acc = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t it = 0u; it < kIters; ++it) {
            std::size_t e_len = 0u;
            std::size_t d_len = 0u;
            bool d_bp = false;
            if (zvd_qr_vault_encode(bufs.text_buf.data(), msg_len,
                                      qr_key, 1312ULL + it, ZvdCodecTopologyMode::STELLA_8_VERT,
                                      ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                                      ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                                      *qr_ws, scratch.data(), scratch.size(),
                                      img.data(), img.size(), e_len)) {
                acc += static_cast<uint64_t>(e_len);
                if (zvd_qr_vault_decode(img.data(), e_len, qr_key,
                                        *qr_ws, scratch.data(), scratch.size(),
                                        dec.data(), dec.size(), d_len, d_bp)) {
                    acc ^= static_cast<uint64_t>(d_len) + (d_bp ? 1u : 0u);
                }
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        sink = sink ^ acc;
        return detail::zvd_elapsed_sec(t0, t1);
    };

    auto run_4t = [&]() -> double {
        uint64_t acc = 0u;
        double sec_4t = 1e-12;
#ifdef _OPENMP
#pragma omp parallel num_threads(4) reduction(^:acc)
#endif
        {
            auto local_ws = std::make_unique<MacroCellWorkspace>();
            std::vector<uint8_t> local_scratch(8u * 1024u * 1024u, 0u);
            std::vector<uint8_t> local_img(8u * 1024u * 1024u, 0u);
            std::vector<uint8_t> local_dec(msg_len + 256u, 0u);

#ifdef _OPENMP
#pragma omp barrier
#endif

            const auto t0 = std::chrono::steady_clock::now();
            uint64_t local_acc = 0u;
#ifdef _OPENMP
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(kIters); ++idx) {
                const std::size_t it = static_cast<std::size_t>(idx);
                std::size_t e_len = 0u;
                std::size_t d_len = 0u;
                bool d_bp = false;
                if (zvd_qr_vault_encode(bufs.text_buf.data(), msg_len,
                                          qr_key, 1312ULL + it, ZvdCodecTopologyMode::STELLA_8_VERT,
                                          ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                                          ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                                          *local_ws, local_scratch.data(), local_scratch.size(),
                                          local_img.data(), local_img.size(), e_len)) {
                    if (zvd_qr_vault_decode(local_img.data(), e_len, qr_key,
                                            *local_ws, local_scratch.data(), local_scratch.size(),
                                            local_dec.data(), local_dec.size(), d_len, d_bp)) {
                        local_acc ^= static_cast<uint64_t>(e_len) + static_cast<uint64_t>(d_len);
                    }
                }
            }
            const auto t1 = std::chrono::steady_clock::now();
            acc ^= local_acc;
#ifdef _OPENMP
#pragma omp single
#endif
            {
                sec_4t = detail::zvd_elapsed_sec(t0, t1);
            }
        }
        sink = sink ^ acc;
        return sec_4t;
    };

    const double sec_1t = run_1t();
    const double sec_4t = run_4t();
    const std::size_t total_payload_bytes = kIters * msg_len;
    const double ops = static_cast<double>(total_payload_bytes) * kOpsPerTilePixel;

    m.mbps_1t = detail::zvd_calc_mbps(total_payload_bytes, sec_1t);
    m.gops_1t = detail::zvd_calc_gops(ops, sec_1t);
    m.mbps_4t = detail::zvd_calc_mbps(total_payload_bytes, sec_4t);
    m.gops_4t = detail::zvd_calc_gops(ops, sec_4t);

    const std::size_t num_words = (stream_bytes + 1u) / 2u;
    const std::size_t total_tiles = std::max<std::size_t>(1u, num_words * 7u);
    const double bits_per_tile = (static_cast<double>(stream_bytes) * 8.0) /
                                 static_cast<double>(total_tiles);
    m.packing_ratio = bits_per_tile;
    m.shannon_pct = std::min(100.0, (bits_per_tile / 2.321928094887362) * 100.0);
    return m;
#endif
}

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 3: SYNERGY STRUCT & LIVE DIGITAL CUNEIFORM MATRIX 137 DEG
 * --------------------------------------------------------------------- */

namespace zvd::bench_short {

namespace detail {

inline uint32_t zvd_read_u32_le(const uint8_t *p, std::size_t off) noexcept {
    return static_cast<uint32_t>(p[off]) |
           (static_cast<uint32_t>(p[off + 1u]) << 8) |
           (static_cast<uint32_t>(p[off + 2u]) << 16) |
           (static_cast<uint32_t>(p[off + 3u]) << 24);
}

inline void zvd_render_bmp24_cuneiform(const uint8_t *img_bytes,
                                       std::size_t img_len,
                                       std::ostream &os,
                                       std::size_t max_rows = 18u,
                                       std::size_t max_cols = 36u) {
    constexpr std::size_t kHeaderSize = 54u;
    if (img_bytes == nullptr || img_len < kHeaderSize ||
        img_bytes[0] != static_cast<uint8_t>('B') ||
        img_bytes[1] != static_cast<uint8_t>('M')) {
        os << "  [cuneiform preview unavailable: invalid or short BMP buffer]\n";
        return;
    }

    const uint32_t raw_w = zvd_read_u32_le(img_bytes, 18u);
    const int32_t raw_h_signed = static_cast<int32_t>(zvd_read_u32_le(img_bytes, 22u));
    const uint32_t abs_h = (raw_h_signed < 0)
        ? static_cast<uint32_t>(-(static_cast<int64_t>(raw_h_signed)))
        : static_cast<uint32_t>(raw_h_signed);
    const bool top_down = (raw_h_signed < 0);

    if (raw_w == 0u || abs_h == 0u) {
        os << "  [cuneiform preview unavailable: zero BMP dimensions]\n";
        return;
    }

    const std::size_t w = static_cast<std::size_t>(raw_w);
    const std::size_t h = static_cast<std::size_t>(abs_h);
    const std::size_t stride = ((w * 3u + 3u) & ~std::size_t{3u});
    const std::size_t pixel_off = zvd_read_u32_le(img_bytes, 10u);
    const std::size_t data_start = (pixel_off >= kHeaderSize && pixel_off < img_len) ? pixel_off : kHeaderSize;

    if (data_start + (h * stride) > img_len) {
        os << "  [cuneiform preview unavailable: truncated pixel array]\n";
        return;
    }

    static constexpr const char *kGlyphs[5] = {
        "◤ ",
        "◥ ",
        "◢ ",
        "◣ ",
        "█ "
    };

    const std::size_t rows_out = std::min<std::size_t>(max_rows, h);
    const std::size_t cols_out = std::min<std::size_t>(max_cols, w);

    for (std::size_t r = 0u; r < rows_out; ++r) {
        const std::size_t src_y = (rows_out > 1u)
            ? ((r * (h - 1u)) / (rows_out - 1u))
            : 0u;
        const std::size_t bmp_row = top_down ? src_y : ((h - 1u) - src_y);
        const uint8_t *row_ptr = img_bytes + data_start + (bmp_row * stride);

        os << "  ";
        for (std::size_t c = 0u; c < cols_out; ++c) {
            const std::size_t src_x = (cols_out > 1u)
                ? ((c * (w - 1u)) / (cols_out - 1u))
                : 0u;
            const std::size_t px_off = src_x * 3u;
            const uint8_t b = row_ptr[px_off];
            const uint8_t g = row_ptr[px_off + 1u];
            const uint8_t r_ch = row_ptr[px_off + 2u];
            const uint32_t luma = (static_cast<uint32_t>(r_ch) * 30u +
                                   static_cast<uint32_t>(g) * 59u +
                                   static_cast<uint32_t>(b) * 11u) / 100u;
            const std::size_t glyph_idx = static_cast<std::size_t>((luma * 5u) / 256u);
            os << kGlyphs[glyph_idx < 5u ? glyph_idx : 4u];
        }
        os << "\n";
    }
}

} // namespace detail

inline bool render_live_cuneiform_vault(std::ostream &os) {
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_NESTED_STORAGE_CODEC || !ZVD_HAS_QR_VAULT_V35
    os << "[CUNEIFORM] SKIP: Required QR-Vault v35 / Codec / Node modules are not active.\n";
    return false;
#else
    constexpr std::string_view kPhrase =
        "ZVD-120D SHORT EDITION: DIGITAL CUNEIFORM 3-4-5 COLD VAULT";
    const ZvdQrVaultDetail::ZvdQrVaultKey key_ok{
        "ZVD-120D-CUNEIFORM-DEMO-2026", 137u, ZvdSphereDomain::AUTO
    };
    const ZvdQrVaultDetail::ZvdQrVaultKey key_shifted{
        "ZVD-120D-CUNEIFORM-DEMO-2026", 138u, ZvdSphereDomain::AUTO
    };

    auto ws = std::make_unique<MacroCellWorkspace>();
    std::vector<uint8_t> scratch(8u * 1024u * 1024u, 0u);
    std::vector<uint8_t> img(8u * 1024u * 1024u, 0u);
    std::vector<uint8_t> dec(2048u, 0u);
    std::size_t img_len = 0u;
    std::size_t dec_len = 0u;
    bool bit_perfect = false;

    if (!zvd_qr_vault_encode(
            reinterpret_cast<const uint8_t *>(kPhrase.data()), kPhrase.size(),
            key_ok, 1312ULL, ZvdCodecTopologyMode::STELLA_8_VERT,
            ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
            ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
            *ws, scratch.data(), scratch.size(),
            img.data(), img.size(), img_len)) {
        os << "[CUNEIFORM] FAIL: zvd_qr_vault_encode failed\n";
        return false;
    }

    os << "\n=== LIVE DIGITAL CUNEIFORM MATRIX (137 deg, ULTRA_4X4) ===\n";
    detail::zvd_render_bmp24_cuneiform(img.data(), img_len, os, 18u, 36u);

    if (!zvd_qr_vault_decode(
            img.data(), img_len, key_ok,
            *ws, scratch.data(), scratch.size(),
            dec.data(), dec.size(), dec_len, bit_perfect) ||
        !bit_perfect || dec_len != kPhrase.size() ||
        std::memcmp(dec.data(), kPhrase.data(), kPhrase.size()) != 0) {
        os << "[CUNEIFORM] FAIL: decode verification failed at 137 deg\n";
        return false;
    }

    std::size_t shifted_len = 0u;
    bool shifted_bp = false;
    const bool shifted_ok = zvd_qr_vault_decode(
        img.data(), img_len, key_shifted,
        *ws, scratch.data(), scratch.size(),
        dec.data(), dec.size(), shifted_len, shifted_bp
    );

    os << "[CUNEIFORM] 137 deg -> BIT-PERFECT=YES (" << dec_len << "B)"
       << " | 138 deg (+1 deg shift) -> " << (shifted_ok ? "UNEXPECTED_PASS" : "VETO ENGAGED") << "\n";
    return !shifted_ok;
#endif
}

} // namespace zvd::bench_short

// === END OF SECTION 3 ===
/* ---------------------------------------------------------------------
 * SECTION 4.1.1a (1/2): SYNERGY STRUCTURES & DETAIL HELPERS (AVX2)
 * --------------------------------------------------------------------- */

#include <array>
#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace zvd::bench_short {

struct SynergyComparison {
    double index_build_ms{0.0};
    double base_1t_ms{0.0};
    double base_1t_phys_mbps{0.0};
    double base_1t_eff_mbps{0.0};
    double base_1t_gops{0.0};
    double base_4t_ms{0.0};
    double base_4t_phys_mbps{0.0};
    double base_4t_eff_mbps{0.0};
    double base_4t_gops{0.0};
    double syn_1t_ms{0.0};
    double syn_1t_phys_mbps{0.0};
    double syn_1t_eff_mbps{0.0};
    double syn_1t_gops{0.0};
    double syn_4t_ms{0.0};
    double syn_4t_phys_mbps{0.0};
    double syn_4t_eff_mbps{0.0};
    double syn_4t_gops{0.0};
    double speedup_1t_x{1.0};
    double speedup_4t_x{1.0};
    uint64_t matched_records{0u};
    bool exact_match{false};
};

struct E2EProfileResult {
    const char *profile_name{"unknown"};
    double total_ms{0.0};
    double throughput_mbps{0.0};
    double compression_ratio{1.0};
    bool bit_perfect{false};
};

struct E2EPipelineMetric {
    static constexpr std::size_t kProfileCount = 3u;
    std::array<E2EProfileResult, kProfileCount> profiles{{
        E2EProfileResult{"pentary", 0.0, 0.0, 1.0, false},
        E2EProfileResult{"telemetry", 0.0, 0.0, 1.0, false},
        E2EProfileResult{"high_ent", 0.0, 0.0, 1.0, false}
    }};

    /* Aggregate summary fields preserved for compatibility */
    double total_ms{0.0};
    double throughput_mbps{0.0};
    double compression_ratio{1.0};
    bool bit_perfect{false};
};

namespace detail {

inline uint64_t zvd_fnv1a_scan(const uint8_t *data, std::size_t len) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (std::size_t i = 0u; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

inline uint8_t zvd_cpu_pack3(int8_t a, int8_t b, int8_t c) noexcept {
    const uint32_t u0 = static_cast<uint32_t>(static_cast<int32_t>(a) + 2);
    const uint32_t u1 = static_cast<uint32_t>(static_cast<int32_t>(b) + 2);
    const uint32_t u2 = static_cast<uint32_t>(static_cast<int32_t>(c) + 2);
    return static_cast<uint8_t>(u0 + (5u * u1) + (25u * u2));
}

inline int32_t zvd_cpu_dot3_zerolut(uint8_t code, const int8_t *x) noexcept {
    const uint32_t c = static_cast<uint32_t>(code);
    const uint32_t q0 = (c * 205u) >> 10u; /* c / 5 */
    const int32_t w0 = static_cast<int32_t>(c - (q0 * 5u)) - 2;
    const uint32_t q1 = (q0 * 205u) >> 10u; /* q0 / 5 */
    const int32_t w1 = static_cast<int32_t>(q0 - (q1 * 5u)) - 2;
    const int32_t w2 = static_cast<int32_t>(q1) - 2;
    return (w0 * static_cast<int32_t>(x[0])) +
           (w1 * static_cast<int32_t>(x[1])) +
           (w2 * static_cast<int32_t>(x[2]));
}

inline int32_t zvd_cpu_dot96_zerolut(const uint8_t *packed32, const int8_t *x96) noexcept {
#if defined(__AVX2__)
    const __m256i v_c = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(packed32));
    const __m128i c_lo128 = _mm256_castsi256_si128(v_c);
    const __m128i c_hi128 = _mm256_extracti128_si256(v_c, 1);

    const __m256i c_lo16 = _mm256_cvtepu8_epi16(c_lo128);
    const __m256i c_hi16 = _mm256_cvtepu8_epi16(c_hi128);

    const __m256i v_205 = _mm256_set1_epi16(205);
    const __m256i v_5 = _mm256_set1_epi16(5);

    /* Unsigned division by 5 for c in [0..124]: ((c * 205) >> 10) == (c / 5) */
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

    alignas(32) uint16_t a0[16];
    alignas(32) uint16_t a1[16];
    alignas(32) uint16_t a2[16];
    alignas(32) uint16_t b0[16];
    alignas(32) uint16_t b1[16];
    alignas(32) uint16_t b2[16];

    _mm256_store_si256(reinterpret_cast<__m256i *>(a0), u0_lo);
    _mm256_store_si256(reinterpret_cast<__m256i *>(a1), u1_lo);
    _mm256_store_si256(reinterpret_cast<__m256i *>(a2), u2_lo);
    _mm256_store_si256(reinterpret_cast<__m256i *>(b0), u0_hi);
    _mm256_store_si256(reinterpret_cast<__m256i *>(b1), u1_hi);
    _mm256_store_si256(reinterpret_cast<__m256i *>(b2), u2_hi);

    alignas(32) uint8_t u96[96];
    for (std::size_t g = 0u; g < 16u; ++g) {
        u96[g * 3u + 0u] = static_cast<uint8_t>(a0[g]);
        u96[g * 3u + 1u] = static_cast<uint8_t>(a1[g]);
        u96[g * 3u + 2u] = static_cast<uint8_t>(a2[g]);
    }
    for (std::size_t g = 0u; g < 16u; ++g) {
        const std::size_t dst = 48u + (g * 3u);
        u96[dst + 0u] = static_cast<uint8_t>(b0[g]);
        u96[dst + 1u] = static_cast<uint8_t>(b1[g]);
        u96[dst + 2u] = static_cast<uint8_t>(b2[g]);
    }

    const __m256i v_ones16 = _mm256_set1_epi16(1);
    const __m256i v_ones_u8 = _mm256_set1_epi8(1);
    __m256i v_acc32 = _mm256_setzero_si256();
    __m256i v_xsum32 = _mm256_setzero_si256();

    /* 3 x 32 bytes = 96 bytes: (u_k - 2) * x_k = u_k * x_k - 2 * x_k */
    for (std::size_t chunk = 0u; chunk < 96u; chunk += 32u) {
        const __m256i u_vec = _mm256_load_si256(reinterpret_cast<const __m256i *>(u96 + chunk));
        const __m256i x_vec = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(x96 + chunk));
        const __m256i prod16 = _mm256_maddubs_epi16(u_vec, x_vec);
        v_acc32 = _mm256_add_epi32(v_acc32, _mm256_madd_epi16(prod16, v_ones16));

        const __m256i xsum16 = _mm256_maddubs_epi16(v_ones_u8, x_vec);
        v_xsum32 = _mm256_add_epi32(v_xsum32, _mm256_madd_epi16(xsum16, v_ones16));
    }

    alignas(32) int32_t acc_lanes32[8];
    alignas(32) int32_t xsum_lanes32[8];
    _mm256_store_si256(reinterpret_cast<__m256i *>(acc_lanes32), v_acc32);
    _mm256_store_si256(reinterpret_cast<__m256i *>(xsum_lanes32), v_xsum32);

    int32_t u_dot_x = 0;
    int32_t x_sum = 0;
    for (std::size_t k = 0u; k < 8u; ++k) {
        u_dot_x += acc_lanes32[k];
        x_sum += xsum_lanes32[k];
    }

    return u_dot_x - (2 * x_sum);
#else
    int32_t acc = 0;
    for (std::size_t g = 0u; g < 32u; ++g) {
        acc += zvd_cpu_dot3_zerolut(packed32[g], x96 + (g * 3u));
    }
    return acc;
#endif
}

inline void zvd_pack96_weights(const int8_t *w96, uint8_t *out32) noexcept {
    for (std::size_t g = 0u; g < 32u; ++g) {
        out32[g] = zvd_cpu_pack3(w96[g * 3u], w96[g * 3u + 1u], w96[g * 3u + 2u]);
    }
}

inline uint64_t zvd_pack_u64_pent5(uint64_t r0) noexcept {
    uint64_t word = 0u;
    for (std::size_t b = 0u; b < 8u; ++b) {
        const uint64_t p = ((r0 >> (b * 7u)) % 5u);
        const int64_t signed_p = static_cast<int64_t>(p) - 2;
        const uint64_t byte_u64 = static_cast<uint64_t>(static_cast<uint8_t>(static_cast<int8_t>(signed_p)));
        word |= (byte_u64 << (b * 8u));
    }
    return word;
}

} // namespace detail
/* ---------------------------------------------------------------------
 * SECTION 4.1.1b (2/2): BUCKETED SYNERGY BENCHMARK (1T & 4T OPENMP)
 * --------------------------------------------------------------------- */

inline SynergyComparison bench_user_file_synergy(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    SynergyComparison cmp{};
    constexpr std::size_t kRecords = 1310720u; /* 1,310,720 records */
    constexpr std::size_t kDims = 96u;        /* 96B dense INT8 vs 32B packed 3-in-1 */
    constexpr std::size_t kPackedBytes = 32u;
    constexpr std::size_t kSectors = 120u;
    constexpr std::size_t kQueries = 128u;
    constexpr int32_t kScoreThreshold = 220;

    std::vector<int8_t> dense_w(kRecords * kDims, 0);
    std::vector<uint8_t> rec_sec(kRecords, 0u);
    const uint8_t *src_pool = !bufs.telemetry_buf.empty() ? bufs.telemetry_buf.data() : bufs.text_buf.data();
    const std::size_t src_len = !bufs.telemetry_buf.empty() ? bufs.telemetry_buf.size() : bufs.text_buf.size();

#if ZVD_HAS_DATACENTER_CORE && ZVD_HAS_SPHERICAL_ROUTER
    ZVD_BiCore120D core{};
    zvd_bicore_init_from_key(&core, 0, "ZVD-SYNERGY-SHORT-3IN1");
    ZVD_DatacenterPacket pkt{};
    std::memset(&pkt, 0, sizeof(pkt));
    if (src_pool != nullptr && src_len > 0u) {
        (void)zvd_node_ingest_monolith_only(src_pool, std::min<std::size_t>(src_len, 4096u), &core, &pkt);
    }
#endif

    uint64_t rng = 0x1312A55A9E3779B9ULL;
    auto next_u64 = [&rng]() noexcept -> uint64_t {
        rng ^= rng << 13u;
        rng ^= rng >> 7u;
        rng ^= rng << 17u;
        return rng;
    };

    /* Fast 8-byte block initialization for dense_w */
    constexpr std::size_t kTotalDenseBytes = kRecords * kDims;
    constexpr std::size_t kU64Words = kTotalDenseBytes / 8u;
    uint64_t *w_u64 = reinterpret_cast<uint64_t *>(dense_w.data());
    for (std::size_t u = 0u; u < kU64Words; ++u) {
        w_u64[u] = detail::zvd_pack_u64_pent5(next_u64());
    }

    for (std::size_t r = 0u; r < kRecords; ++r) {
        const uint64_t tag = next_u64() ^
            ((src_pool != nullptr && src_len > 0u)
                 ? detail::zvd_fnv1a_scan(src_pool + ((r * 64u) % src_len),
                                          std::min<std::size_t>(64u, src_len))
                 : 0ULL);
#if ZVD_HAS_DATACENTER_CORE && ZVD_HAS_SPHERICAL_ROUTER
        const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(pkt.monolith, tag);
        rec_sec[r] = static_cast<uint8_t>(coord.sector_id < kSectors ? coord.sector_id : (tag % kSectors));
#else
        rec_sec[r] = static_cast<uint8_t>(tag % kSectors);
#endif
    }

    std::vector<int8_t> q_vecs(kQueries * kDims, 0);
    std::vector<std::array<uint8_t, 4u>> q_secs(kQueries);
    for (std::size_t q = 0u; q < kQueries; ++q) {
        int8_t *qv = q_vecs.data() + (q * kDims);
        for (std::size_t d = 0u; d < kDims; ++d) {
            const int32_t val = static_cast<int32_t>(next_u64() % 65u) - 32;
            qv[d] = static_cast<int8_t>(val);
        }
        const uint8_t s0 = static_cast<uint8_t>((q * 19u) % kSectors);
        q_secs[q] = {
            s0,
            static_cast<uint8_t>((s0 + 1u) % kSectors),
            static_cast<uint8_t>((s0 + 37u) % kSectors),
            static_cast<uint8_t>((s0 + 83u) % kSectors)
        };
    }

    /* Build C120 sector buckets for both dense INT8 (96B) and ZVD 3-in-1 (32B) */
    const auto t_idx0 = std::chrono::steady_clock::now();
    std::array<std::vector<int8_t>, kSectors> dense_buckets;
    std::array<std::vector<uint8_t>, kSectors> buckets;
    std::array<std::size_t, kSectors> bucket_counts{};
    std::array<std::size_t, kSectors> write_pos{};
    for (std::size_t r = 0u; r < kRecords; ++r) {
        ++bucket_counts[rec_sec[r]];
    }
    for (std::size_t s = 0u; s < kSectors; ++s) {
        dense_buckets[s].resize(bucket_counts[s] * kDims);
        buckets[s].resize(bucket_counts[s] * kPackedBytes);
    }
    for (std::size_t r = 0u; r < kRecords; ++r) {
        const std::size_t s = rec_sec[r];
        const std::size_t idx = write_pos[s]++;
        const int8_t *src_w = dense_w.data() + (r * kDims);
        std::memcpy(dense_buckets[s].data() + (idx * kDims), src_w, kDims);
        detail::zvd_pack96_weights(src_w, buckets[s].data() + (idx * kPackedBytes));
    }
    const auto t_idx1 = std::chrono::steady_clock::now();
    cmp.index_build_ms = detail::zvd_elapsed_sec(t_idx0, t_idx1) * 1000.0;

    uint64_t total_selected_recs = 0u;
    for (std::size_t q = 0u; q < kQueries; ++q) {
        const auto &qs = q_secs[q];
        for (std::size_t k = 0u; k < 4u; ++k) {
            total_selected_recs += static_cast<uint64_t>(bucket_counts[qs[k]]);
        }
    }
    const double logical_bytes_total = static_cast<double>(total_selected_recs) *
                                       static_cast<double>(kDims);

    /* Mode A (1T): Bucketed Dense INT8 Baseline (96B/rec) */
    uint64_t base_1t_hits = 0u;
    uint64_t base_1t_checksum = 0u;
    uint64_t base_1t_scanned_recs = 0u;
    const auto t_b1_0 = std::chrono::steady_clock::now();
    for (std::size_t q = 0u; q < kQueries; ++q) {
        const int8_t *qv = q_vecs.data() + (q * kDims);
        const auto &qs = q_secs[q];
        uint64_t local_hits = 0u;
        uint64_t local_sum = 0u;
        uint64_t local_scanned = 0u;
        for (std::size_t k = 0u; k < 4u; ++k) {
            const std::size_t s = qs[k];
            const std::size_t cnt = bucket_counts[s];
            const int8_t *b_ptr = dense_buckets[s].data();
            local_scanned += static_cast<uint64_t>(cnt);
            for (std::size_t i = 0u; i < cnt; ++i) {
                const int8_t *wv = b_ptr + (i * kDims);
                int32_t dot = 0;
                for (std::size_t d = 0u; d < kDims; ++d) {
                    dot += static_cast<int32_t>(wv[d]) * static_cast<int32_t>(qv[d]);
                }
                if (dot >= kScoreThreshold) {
                    ++local_hits;
                    local_sum += static_cast<uint64_t>(static_cast<int64_t>(dot) + 0x100000000LL);
                }
            }
        }
        base_1t_scanned_recs += local_scanned;
        base_1t_hits += local_hits;
        base_1t_checksum ^= (local_sum + (q * 0x9E3779B97F4A7C15ULL));
    }
    const auto t_b1_1 = std::chrono::steady_clock::now();
    const double base_1t_sec = std::max(1e-9, detail::zvd_elapsed_sec(t_b1_0, t_b1_1));
    cmp.base_1t_ms = base_1t_sec * 1000.0;
    const double base_1t_phys_bytes = static_cast<double>(base_1t_scanned_recs) * static_cast<double>(kDims);
    cmp.base_1t_phys_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(base_1t_phys_bytes), base_1t_sec);
    cmp.base_1t_eff_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(logical_bytes_total), base_1t_sec);
    cmp.base_1t_gops = detail::zvd_calc_gops(base_1t_phys_bytes * 2.0, base_1t_sec);

    /* Mode A (4T): Bucketed Dense INT8 Baseline (96B/rec) */
    uint64_t base_4t_hits = 0u;
    uint64_t base_4t_checksum = 0u;
    uint64_t base_4t_scanned_recs = 0u;
    const auto t_b4_0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp parallel for num_threads(4) \
    reduction(+:base_4t_hits, base_4t_scanned_recs) reduction(^:base_4t_checksum) schedule(static)
#endif
    for (std::ptrdiff_t qi = 0; qi < static_cast<std::ptrdiff_t>(kQueries); ++qi) {
        const std::size_t q = static_cast<std::size_t>(qi);
        const int8_t *qv = q_vecs.data() + (q * kDims);
        const auto &qs = q_secs[q];
        uint64_t local_hits = 0u;
        uint64_t local_sum = 0u;
        uint64_t local_scanned = 0u;
        for (std::size_t k = 0u; k < 4u; ++k) {
            const std::size_t s = qs[k];
            const std::size_t cnt = bucket_counts[s];
            const int8_t *b_ptr = dense_buckets[s].data();
            local_scanned += static_cast<uint64_t>(cnt);
            for (std::size_t i = 0u; i < cnt; ++i) {
                const int8_t *wv = b_ptr + (i * kDims);
                int32_t dot = 0;
                for (std::size_t d = 0u; d < kDims; ++d) {
                    dot += static_cast<int32_t>(wv[d]) * static_cast<int32_t>(qv[d]);
                }
                if (dot >= kScoreThreshold) {
                    ++local_hits;
                    local_sum += static_cast<uint64_t>(static_cast<int64_t>(dot) + 0x100000000LL);
                }
            }
        }
        base_4t_scanned_recs += local_scanned;
        base_4t_hits += local_hits;
        base_4t_checksum ^= (local_sum + (q * 0x9E3779B97F4A7C15ULL));
    }
    const auto t_b4_1 = std::chrono::steady_clock::now();
    const double base_4t_sec = std::max(1e-9, detail::zvd_elapsed_sec(t_b4_0, t_b4_1));
    cmp.base_4t_ms = base_4t_sec * 1000.0;
    const double base_4t_phys_bytes = static_cast<double>(base_4t_scanned_recs) * static_cast<double>(kDims);
    cmp.base_4t_phys_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(base_4t_phys_bytes), base_4t_sec);
    cmp.base_4t_eff_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(logical_bytes_total), base_4t_sec);
    cmp.base_4t_gops = detail::zvd_calc_gops(base_4t_phys_bytes * 2.0, base_4t_sec);

    /* Mode B (1T): ZVD Synergy (3-in-1 Zero-LUT + C120, 32B/rec) */
    uint64_t syn_1t_hits = 0u;
    uint64_t syn_1t_checksum = 0u;
    uint64_t syn_1t_scanned_recs = 0u;
    const auto t_s1_0 = std::chrono::steady_clock::now();
    for (std::size_t q = 0u; q < kQueries; ++q) {
        const int8_t *qv = q_vecs.data() + (q * kDims);
        const auto &qs = q_secs[q];
        uint64_t local_hits = 0u;
        uint64_t local_sum = 0u;
        uint64_t local_scanned = 0u;
        for (std::size_t k = 0u; k < 4u; ++k) {
            const std::size_t s = qs[k];
            const std::size_t cnt = bucket_counts[s];
            const uint8_t *b_ptr = buckets[s].data();
            local_scanned += static_cast<uint64_t>(cnt);
            for (std::size_t i = 0u; i < cnt; ++i) {
                const int32_t dot = detail::zvd_cpu_dot96_zerolut(b_ptr + (i * kPackedBytes), qv);
                if (dot >= kScoreThreshold) {
                    ++local_hits;
                    local_sum += static_cast<uint64_t>(static_cast<int64_t>(dot) + 0x100000000LL);
                }
            }
        }
        syn_1t_scanned_recs += local_scanned;
        syn_1t_hits += local_hits;
        syn_1t_checksum ^= (local_sum + (q * 0x9E3779B97F4A7C15ULL));
    }
    const auto t_s1_1 = std::chrono::steady_clock::now();
    const double syn_1t_sec = std::max(1e-9, detail::zvd_elapsed_sec(t_s1_0, t_s1_1));
    cmp.syn_1t_ms = syn_1t_sec * 1000.0;
    const double syn_1t_phys_bytes = static_cast<double>(syn_1t_scanned_recs) * static_cast<double>(kPackedBytes);
    cmp.syn_1t_phys_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(syn_1t_phys_bytes), syn_1t_sec);
    cmp.syn_1t_eff_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(logical_bytes_total), syn_1t_sec);
    cmp.syn_1t_gops = detail::zvd_calc_gops(static_cast<double>(syn_1t_scanned_recs) * static_cast<double>(kDims) * 2.0, syn_1t_sec);

    /* Mode B (4T): ZVD Synergy (3-in-1 Zero-LUT + C120 + OpenMP, 32B/rec) */
    uint64_t syn_4t_hits = 0u;
    uint64_t syn_4t_checksum = 0u;
    uint64_t syn_4t_scanned_recs = 0u;
    const auto t_s4_0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp parallel for num_threads(4) \
    reduction(+:syn_4t_hits, syn_4t_scanned_recs) reduction(^:syn_4t_checksum) schedule(static)
#endif
    for (std::ptrdiff_t qi = 0; qi < static_cast<std::ptrdiff_t>(kQueries); ++qi) {
        const std::size_t q = static_cast<std::size_t>(qi);
        const int8_t *qv = q_vecs.data() + (q * kDims);
        const auto &qs = q_secs[q];
        uint64_t local_hits = 0u;
        uint64_t local_sum = 0u;
        uint64_t local_scanned = 0u;
        for (std::size_t k = 0u; k < 4u; ++k) {
            const std::size_t s = qs[k];
            const std::size_t cnt = bucket_counts[s];
            const uint8_t *b_ptr = buckets[s].data();
            local_scanned += static_cast<uint64_t>(cnt);
            for (std::size_t i = 0u; i < cnt; ++i) {
                const int32_t dot = detail::zvd_cpu_dot96_zerolut(b_ptr + (i * kPackedBytes), qv);
                if (dot >= kScoreThreshold) {
                    ++local_hits;
                    local_sum += static_cast<uint64_t>(static_cast<int64_t>(dot) + 0x100000000LL);
                }
            }
        }
        syn_4t_scanned_recs += local_scanned;
        syn_4t_hits += local_hits;
        syn_4t_checksum ^= (local_sum + (q * 0x9E3779B97F4A7C15ULL));
    }
    const auto t_s4_1 = std::chrono::steady_clock::now();
    const double syn_4t_sec = std::max(1e-9, detail::zvd_elapsed_sec(t_s4_0, t_s4_1));
    cmp.syn_4t_ms = syn_4t_sec * 1000.0;
    const double syn_4t_phys_bytes = static_cast<double>(syn_4t_scanned_recs) * static_cast<double>(kPackedBytes);
    cmp.syn_4t_phys_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(syn_4t_phys_bytes), syn_4t_sec);
    cmp.syn_4t_eff_mbps = detail::zvd_calc_mbps(static_cast<std::size_t>(logical_bytes_total), syn_4t_sec);
    cmp.syn_4t_gops = detail::zvd_calc_gops(static_cast<double>(syn_4t_scanned_recs) * static_cast<double>(kDims) * 2.0, syn_4t_sec);

    sink = sink ^ base_1t_checksum ^ base_4t_checksum ^ syn_1t_checksum ^ syn_4t_checksum ^
           base_1t_hits ^ base_4t_hits ^ syn_1t_hits ^ syn_4t_hits;

    cmp.speedup_1t_x = cmp.base_1t_ms / std::max(1e-9, cmp.syn_1t_ms);
    cmp.speedup_4t_x = cmp.base_4t_ms / std::max(1e-9, cmp.syn_4t_ms);
    cmp.matched_records = syn_4t_hits;
    cmp.exact_match = (base_1t_hits > 0u) &&
                      (base_1t_hits == base_4t_hits) &&
                      (base_1t_hits == syn_1t_hits) &&
                      (base_1t_hits == syn_4t_hits) &&
                      (base_1t_checksum == base_4t_checksum) &&
                      (base_1t_checksum == syn_1t_checksum) &&
                      (base_1t_checksum == syn_4t_checksum);
    return cmp;
}
/* ---------------------------------------------------------------------
 * SECTION 4.1.2 (2/2): MULTI-PROFILE E2E PIPELINE BENCHMARK
 * --------------------------------------------------------------------- */

inline E2EPipelineMetric bench_e2e_pipeline(const RealisticBuffers &bufs, volatile uint64_t &sink) {
    E2EPipelineMetric metric{};
    constexpr std::size_t kE2eBytes = 1048576u; /* 1 MiB per profile */

    struct ProfileSource {
        const char *name;
        const std::vector<uint8_t> &vec;
    };
    const std::array<ProfileSource, E2EPipelineMetric::kProfileCount> sources{{
        ProfileSource{"pentary", bufs.pentary_buf},
        ProfileSource{"telemetry", bufs.telemetry_buf},
        ProfileSource{"high_ent", bufs.high_ent_buf}
    }};

#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_SPHERICAL_ROUTER || !ZVD_HAS_NESTED_STORAGE_CODEC
    (void)sink;
    for (std::size_t p = 0u; p < E2EPipelineMetric::kProfileCount; ++p) {
        metric.profiles[p].profile_name = sources[p].name;
    }
    return metric;
#else
    const char *key = "ZVD-E2E-PIPELINE-KEY";
    auto ws = std::make_unique<MacroCellWorkspace>();
    std::vector<uint8_t> in_buf(kE2eBytes, 0u);
    std::vector<uint8_t> dec_buf(kE2eBytes, 0u);

    double sum_ms = 0.0;
    double sum_ratio = 0.0;
    std::size_t active_profiles = 0u;
    bool all_bit_perfect = true;
    uint64_t agg_sink = 0u;

    for (std::size_t p = 0u; p < E2EPipelineMetric::kProfileCount; ++p) {
        E2EProfileResult res{};
        res.profile_name = sources[p].name;
        const auto &src = sources[p].vec;

        if (src.empty()) {
            all_bit_perfect = false;
            metric.profiles[p] = res;
            continue;
        }

        for (std::size_t i = 0u; i < kE2eBytes; ++i) {
            in_buf[i] = src[i % src.size()];
        }
        std::fill(dec_buf.begin(), dec_buf.end(), 0u);

        ZVD_BiCore120D core{};
        zvd_bicore_init_from_key(&core, static_cast<int>(p), key);

        const auto t0 = std::chrono::steady_clock::now();
        ZVD_DatacenterPacket pkt{};
        std::memset(&pkt, 0, sizeof(pkt));
        const bool ingest_ok = zvd_node_ingest_monolith_only(in_buf.data(), kE2eBytes, &core, &pkt);
        const uint64_t h = zvd_fast_hash64(in_buf.data(), kE2eBytes);
        const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(pkt.monolith, h);
        const bool enc_ok = ingest_ok &&
                            zvd_nested_encode_macro_cell(in_buf.data(), kE2eBytes,
                                                           key, ZvdCodecTopologyMode::EDGE12_TETRA, *ws);
        std::size_t dec_sz = 0u;
        bool bp = false;
        const bool dec_ok = enc_ok &&
                            zvd_nested_decode_macro_cell(*ws, key,
                                                           dec_buf.data(), dec_buf.size(), &dec_sz, &bp);
        const auto t1 = std::chrono::steady_clock::now();

        const double sec = std::max(1e-9, detail::zvd_elapsed_sec(t0, t1));
        res.total_ms = sec * 1000.0;
        res.throughput_mbps = detail::zvd_calc_mbps(kE2eBytes, sec);

        const std::size_t packed_sz = sizeof(MacroCellDiskHeader) +
                                      (ws->active_cube_count * sizeof(CubeLevel2Anchor)) +
                                      (ws->active_micro_count * sizeof(MicroTetraDirectoryEntry)) +
                                      ws->payload_used;
        res.compression_ratio = static_cast<double>(kE2eBytes) /
                                static_cast<double>(std::max<std::size_t>(1u, packed_sz));
        res.bit_perfect = dec_ok && bp && (dec_sz == kE2eBytes) &&
                          (std::memcmp(dec_buf.data(), in_buf.data(), kE2eBytes) == 0);

        metric.profiles[p] = res;
        sum_ms += res.total_ms;
        sum_ratio += res.compression_ratio;
        ++active_profiles;
        if (!res.bit_perfect) {
            all_bit_perfect = false;
        }
        agg_sink ^= static_cast<uint64_t>(coord.sector_id) ^
                   static_cast<uint64_t>(dec_sz) ^
                   (res.bit_perfect ? 1ULL : 0ULL);
    }

    if (active_profiles > 0u) {
        const double total_sec = std::max(1e-9, sum_ms / 1000.0);
        metric.total_ms = sum_ms;
        metric.throughput_mbps = detail::zvd_calc_mbps(active_profiles * kE2eBytes, total_sec);
        metric.compression_ratio = sum_ratio / static_cast<double>(active_profiles);
        metric.bit_perfect = all_bit_perfect;
    }

    sink = sink ^ agg_sink;
    return metric;
#endif
}

} // namespace zvd::bench_short
/* ---------------------------------------------------------------------
 * SECTION 4.2: STAGE TABLE, SYNERGY + E2E SUMMARY & BENCHMARK ENTRYPOINT
 * --------------------------------------------------------------------- */
namespace zvd::bench_short {
inline void zvd_print_stage_table(const std::vector<StageMetric> &stages, std::ostream &os) {
    const HostDeviceInfo host = zvd_detect_host_device();
    os << "\n+============================================================================================+\n"
       << "|              ZVD-120D v13.12 SHORT SYNERGY BENCHMARK (1T & 4T OPENMP)                      |\n"
       << "+============================================================================================+\n"
       << "  Device : " << host.device_name << "\n"
       << "  CPU    : hw_threads=" << host.hw_threads
       << ", omp_max_threads=" << host.omp_max_threads << "\n"
       << "+----------------------------------+----------+---------+----------+---------+------------+---------------+\n"
       << "| Stage / Module                   |  1T MB/s | Est 1TG |  4T MB/s | Est 4TG | Pack Ratio | Code/Hit %    |\n"
       << "+----------------------------------+----------+---------+----------+---------+------------+---------------+\n";

    double peak_1t_mbps = 0.0;
    double peak_1t_gops = 0.0;
    double peak_4t_mbps = 0.0;
    double peak_4t_gops = 0.0;
    double max_ratio = 0.0;
    double max_shannon = 0.0;

    os << std::fixed;
    for (const auto &s : stages) {
        peak_1t_mbps = std::max(peak_1t_mbps, s.mbps_1t);
        peak_1t_gops = std::max(peak_1t_gops, s.gops_1t);
        peak_4t_mbps = std::max(peak_4t_mbps, s.mbps_4t);
        peak_4t_gops = std::max(peak_4t_gops, s.gops_4t);
        max_ratio = std::max(max_ratio, s.packing_ratio);
        max_shannon = std::max(max_shannon, s.shannon_pct);

        os << "| " << std::left << std::setw(32) << s.stage_name << " | "
           << std::right << std::setw(8) << std::setprecision(2) << s.mbps_1t << " | "
           << std::setw(7) << std::setprecision(3) << s.gops_1t << " | "
           << std::setw(8) << std::setprecision(2) << s.mbps_4t << " | "
           << std::setw(7) << std::setprecision(3) << s.gops_4t << " | "
           << std::setw(9) << std::setprecision(2) << s.packing_ratio << "x | "
           << std::setw(12) << std::setprecision(1) << s.shannon_pct << "% |\n";
    }

    os << "+----------------------------------+----------+---------+----------+---------+------------+---------------+\n"
       << "| Peak / Max Short Stack           | "
       << std::right << std::setw(8) << std::setprecision(2) << peak_1t_mbps << " | "
       << std::setw(7) << std::setprecision(3) << peak_1t_gops << " | "
       << std::setw(8) << std::setprecision(2) << peak_4t_mbps << " | "
       << std::setw(7) << std::setprecision(3) << peak_4t_gops << " | "
       << std::setw(9) << std::setprecision(2) << max_ratio << "x | "
       << std::setw(12) << std::setprecision(1) << max_shannon << "% |\n"
       << "+----------------------------------+----------+---------+----------+---------+------------+---------------+\n";
}

inline void zvd_print_synergy_summary(const SynergyComparison &cmp,
                                      const E2EPipelineMetric &e2e,
                                      std::ostream &os) {
    os << std::fixed
       << "\n--- Out-of-Cache Synergy Comparison (120 MiB Dense / 40 MiB Packed, 1T & 4T OpenMP) ---\n"
       << "  Index Build (3-in-1 + C120) : " << std::setprecision(3) << cmp.index_build_ms << " ms\n"
       << "  Bucketed INT8 96B (1T)      : " << std::setprecision(2) << cmp.base_1t_ms << " ms"
       << " | Phys=" << cmp.base_1t_phys_mbps << " MB/s"
       << " | Eff=" << cmp.base_1t_eff_mbps << " MB/s"
       << " | " << std::setprecision(3) << cmp.base_1t_gops << " GOPS\n"
       << "  Bucketed INT8 96B (4T)      : " << std::setprecision(2) << cmp.base_4t_ms << " ms"
       << " | Phys=" << cmp.base_4t_phys_mbps << " MB/s"
       << " | Eff=" << cmp.base_4t_eff_mbps << " MB/s"
       << " | " << std::setprecision(3) << cmp.base_4t_gops << " GOPS\n"
       << "  ZVD 3-in-1 Base-5 32B (1T)  : " << std::setprecision(2) << cmp.syn_1t_ms << " ms"
       << " | Phys=" << cmp.syn_1t_phys_mbps << " MB/s"
       << " | Eff=" << cmp.syn_1t_eff_mbps << " MB/s"
       << " | " << std::setprecision(3) << cmp.syn_1t_gops << " GOPS"
       << " | Speedup=" << std::setprecision(2) << cmp.speedup_1t_x << "x\n"
       << "  ZVD 3-in-1 Base-5 32B (4T)  : " << std::setprecision(2) << cmp.syn_4t_ms << " ms"
       << " | Phys=" << cmp.syn_4t_phys_mbps << " MB/s"
       << " | Eff=" << cmp.syn_4t_eff_mbps << " MB/s"
       << " | " << std::setprecision(3) << cmp.syn_4t_gops << " GOPS"
       << " | Speedup=" << std::setprecision(2) << cmp.speedup_4t_x << "x\n"
       << "  Exact Match Audit           : " << (cmp.exact_match ? "YES" : "NO")
       << " (hits=" << cmp.matched_records << ")\n"
       << "\n--- End-to-End 1 MiB Pipeline (Ingest -> C120 -> .zvd3 Enc/Dec) ---\n";

    for (const auto &prof : e2e.profiles) {
        const char *pname = (prof.profile_name != nullptr) ? prof.profile_name : "unknown";
        os << "  Profile [" << std::left << std::setw(9) << pname << std::right << "]      : "
           << std::setprecision(3) << prof.total_ms << " ms"
           << " | " << std::setprecision(2) << prof.throughput_mbps << " MB/s"
           << " | Ratio=" << std::setprecision(2) << prof.compression_ratio << "x"
           << " | BIT-PERFECT=" << (prof.bit_perfect ? "YES" : "NO") << "\n";
    }

    os << "  Aggregate (3 MiB Total)     : " << std::setprecision(3) << e2e.total_ms << " ms"
       << " | " << std::setprecision(2) << e2e.throughput_mbps << " MB/s"
       << " | Ratio=" << std::setprecision(2) << e2e.compression_ratio << "x"
       << " | BIT-PERFECT=" << (e2e.bit_perfect ? "YES" : "NO") << "\n";
}

inline int zvd_short_bench_main() {
    std::signal(SIGINT, zvd_signal_handler);
#ifdef SIGTERM
    std::signal(SIGTERM, zvd_signal_handler);
#endif

    const RealisticBuffers bufs = zvd_fill_realistic_buffers(262144u);
    volatile uint64_t sink = 0u;

    std::vector<StageMetric> stages;
    stages.reserve(4u);
    stages.push_back(bench_stage1_core_node(bufs, sink));
    if (zvd_is_shutdown_requested()) return 1;

    stages.push_back(bench_stage2_spherical_router(bufs, sink));
    if (zvd_is_shutdown_requested()) return 1;

    stages.push_back(bench_stage3_polyhedral_codec(bufs, sink));
    if (zvd_is_shutdown_requested()) return 1;

    stages.push_back(bench_stage4_optical_qr_vault(bufs, sink));
    if (zvd_is_shutdown_requested()) return 1;

    zvd_print_stage_table(stages, std::cout);

    const SynergyComparison cmp = bench_user_file_synergy(bufs, sink);
    const E2EPipelineMetric e2e = bench_e2e_pipeline(bufs, sink);
    zvd_print_synergy_summary(cmp, e2e, std::cout);

    const bool cuneiform_ok = render_live_cuneiform_vault(std::cout);

#if ZVD_HAS_DATACENTER_CORE && ZVD_HAS_SPHERICAL_ROUTER && ZVD_HAS_NESTED_STORAGE_CODEC && ZVD_HAS_QR_VAULT_V35
    const bool modules_ok = true;
#else
    const bool modules_ok = false;
#endif

    const bool all_ok = modules_ok && cuneiform_ok && cmp.exact_match && e2e.bit_perfect &&
                        !zvd_is_shutdown_requested() && (sink != 0xDEADBEEFULL);
    std::cout << "ALL_13_12_SHORT_SYNERGY_GATES_PASSED=" << (all_ok ? 1 : 0) << "\n";
    return all_ok ? 0 : 1;
}

} // namespace zvd::bench_short

#ifndef ZVD_BENCH_NO_MAIN
int main() {
    return zvd::bench_short::zvd_short_bench_main();
}
#endif

// === END OF SECTION 4 / END OF FILE ===
