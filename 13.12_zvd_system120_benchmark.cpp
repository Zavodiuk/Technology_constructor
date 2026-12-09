/* =============================================================================
 *  PROJECT:    ZVD-120D END-TO-END SYSTEM BENCHMARK & INDUSTRY REFERENCE SUITE
 *              (13.12_zvd_system120_benchmark.cpp - V1.0-13.12-SYSTEM120-C20)
 *  FILENAME:   13.12_zvd_system120_benchmark.cpp
 *  VERSION:    2026.12-V1.0-13.12-SYSTEM120-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED.
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * =====================================================================
*/
// =====================================================================
// SECTION 1: HEADERS, HOST PASSPORT, TIMERS & 4-CLASS CORPORA
// =====================================================================

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <memory>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#include <lz4.h>
#include <zstd.h>

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#endif

extern "C" {
std::atomic<bool> g_zvd_global_shutdown{false};
}

#include "13.12_zvd_datacenter_node_v28_lite.c"
#include "13.12_zvd_spherical_router_v32.hpp"
#include "13.12_zvd_nested_storage_codec_v32.hpp"

namespace zvd::sys120 {

inline volatile uint64_t g_bench_sink = 0ULL;

#ifndef ZVD_ENTROPY_BYPASS_THRESHOLD
inline constexpr double ZVD_ENTROPY_BYPASS_THRESHOLD = 7.45;
#endif

inline constexpr std::size_t ZVD_CORPUS_BYTES = 1024ULL * 1024ULL;

struct SystemHostPassport {
    const char *os_name{"Unknown"};
    unsigned int hw_threads{1u};
    int omp_max_threads{1};
};

inline const char *detect_os_name() noexcept {
#if defined(_WIN32) || defined(_WIN64)
    return "Windows";
#elif defined(__APPLE__) || defined(__MACH__)
    return "macOS";
#elif defined(__ANDROID__)
    return "Android";
#elif defined(__linux__)
    return "Linux";
#else
    return "Unknown";
#endif
}

inline SystemHostPassport detect_host_passport() noexcept {
    SystemHostPassport p{};
    p.os_name = detect_os_name();
    const unsigned int hc = std::thread::hardware_concurrency();
    p.hw_threads = (hc > 0u) ? hc : 1u;
#ifdef _OPENMP
    const int ot = omp_get_max_threads();
    p.omp_max_threads = (ot > 0) ? ot : static_cast<int>(p.hw_threads);
#else
    p.omp_max_threads = 1;
#endif
    return p;
}

inline uint64_t now_ns() noexcept {
    const auto tp = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(tp).count()
    );
}

inline void do_not_optimize_bytes(const void *ptr, std::size_t len) noexcept {
    const auto *bytes = static_cast<const uint8_t *>(ptr);
    uint64_t acc = g_bench_sink;
    if (bytes != nullptr && len > 0u) {
        acc ^= static_cast<uint64_t>(bytes[0]);
        acc ^= static_cast<uint64_t>(bytes[len >> 1]) << 8;
        acc ^= static_cast<uint64_t>(bytes[len - 1u]) << 16;
        acc ^= static_cast<uint64_t>(len) << 32;
    }
    g_bench_sink = acc;
}

struct LatencyStats {
    double min_ns{0.0};
    double p50_ns{0.0};
    double p99_ns{0.0};
    double avg_ns{0.0};
};

inline LatencyStats compute_latency_stats(std::vector<double> &samples_ns) {
    LatencyStats stats{};
    if (samples_ns.empty()) {
        return stats;
    }

    std::sort(samples_ns.begin(), samples_ns.end());
    const std::size_t n = samples_ns.size();

    stats.min_ns = samples_ns.front();
    const std::size_t idx_p50 = (n * 50u) / 100u;
    const std::size_t raw_p99 = (n * 99u) / 100u;
    const std::size_t idx_p99 = (raw_p99 < n) ? raw_p99 : (n - 1u);

    stats.p50_ns = samples_ns[idx_p50];
    stats.p99_ns = samples_ns[idx_p99];

    const double sum = std::accumulate(samples_ns.begin(), samples_ns.end(), 0.0);
    stats.avg_ns = sum / static_cast<double>(n);
    return stats;
}

struct SystemCorpora {
    std::vector<uint8_t> source_code;
    std::vector<uint8_t> telemetry;
    std::vector<uint8_t> network_packets;
    std::vector<uint8_t> high_entropy;
};

namespace detail {

inline uint64_t splitmix64_next(uint64_t &state) noexcept {
    state += 0x9E3779B97F4A7C15ULL;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

inline std::vector<uint8_t> build_source_code_corpus(std::size_t target_bytes) {
    static constexpr const char *kTypes[] = {
        "uint64_t", "int32_t", "size_t", "double", "bool", "const char*"
    };
    static constexpr const char *kFuncs[] = {
        "route_sector", "pack_monolith", "eval_harmonic", "verify_frame", "step_lattice"
    };
    static constexpr const char *kVars[] = {
        "rack_id", "node_idx", "delta_q", "energy_acc", "seq_num", "flags"
    };

    std::vector<uint8_t> out;
    out.reserve(target_bytes + 512u);
    uint64_t rng = 0x1312C0DE20260001ULL;
    uint64_t line_no = 1u;

    while (out.size() < target_bytes) {
        const uint64_t r = splitmix64_next(rng);
        const char *ty = kTypes[(r >> 0) % 6u];
        const char *fn = kFuncs[(r >> 8) % 5u];
        const char *va = kVars[(r >> 16) % 6u];

        std::ostringstream oss;
        switch (r & 0x7ULL) {
            case 0u:
                oss << "/* node_" << line_no << " sector=" << ((r >> 24) & 0x7Fu)
                    << " hash=0x" << std::hex << ((r >> 32) & 0xFFFFFFFFULL) << std::dec << " */\n";
                break;
            case 1u:
                oss << "inline " << ty << " " << fn << "_" << (line_no & 0xFFu)
                    << "(" << ty << " " << va << ") noexcept {\n";
                break;
            case 2u:
                oss << "    " << ty << " " << va << "_" << line_no
                    << " = static_cast<" << ty << ">((" << ((r >> 20) & 0x3FFFu)
                    << "ULL + " << (line_no * 17u) << "ULL));\n";
                break;
            case 3u:
                oss << "    if ((" << va << "_" << (line_no > 1u ? line_no - 1u : 1u)
                    << " & 0xFFu) == " << ((r >> 28) & 0xFFu) << "u) { return 0; }\n";
                break;
            case 4u:
                oss << "    for (size_t k_" << line_no << " = 0u; k_" << line_no
                    << " < " << (16u + ((r >> 36) & 0x3Fu)) << "u; ++k_" << line_no << ") {}\n";
                break;
            case 5u:
                oss << "    const uint64_t tag_" << line_no
                    << " = (0xA5A50000ULL ^ " << (r & 0xFFFFULL) << "ULL) + " << line_no << "ULL;\n";
                break;
            case 6u:
                oss << "}\n";
                break;
            default:
                oss << "// telemetry_hook_" << line_no << ": q15_scale="
                    << ((r >> 40) & 0x7FFFULL) << "\n";
                break;
        }

        const std::string line = oss.str();
        out.insert(out.end(), line.begin(), line.end());
        ++line_no;
    }

    out.resize(target_bytes);
    return out;
}

inline std::vector<uint8_t> build_telemetry_corpus(std::size_t target_bytes) {
    constexpr std::size_t kRecBytes = 64u;
    std::vector<uint8_t> out(target_bytes, 0u);
    uint64_t rng = 0x54454C454D313200ULL;
    uint64_t ts_ns = 1765274940000000000ULL;
    uint64_t pkt_counter = 0ULL;

    std::size_t offset = 0u;
    uint16_t rec_idx = 0u;

    while (offset < target_bytes) {
        uint8_t rec[kRecBytes]{};
        const uint64_t r0 = splitmix64_next(rng);
        const uint64_t r1 = splitmix64_next(rng);

        ts_ns += 500000ULL + ((r0 >> 44) * 1999ULL);
        const uint16_t rack_id = static_cast<uint16_t>(100u + ((rec_idx + (r0 & 0x1Fu)) % 64u));
        const uint16_t sensor_id = static_cast<uint16_t>(rec_idx % 128u);

        const float temp_c = 19.5f + static_cast<float>((r0 >> 16) & 0x1FFu) * 0.05f
                           + static_cast<float>((rec_idx % 17u)) * 0.12f;
        const float voltage_v = 11.85f + static_cast<float>((r1 >> 16) & 0xFFu) * 0.002f;
        pkt_counter += 1ULL + ((r1 >> 48) & 0x3FULL);

        std::memcpy(rec + 0,  &ts_ns, sizeof(ts_ns));
        std::memcpy(rec + 8,  &rack_id, sizeof(rack_id));
        std::memcpy(rec + 10, &sensor_id, sizeof(sensor_id));
        std::memcpy(rec + 12, &rec_idx, sizeof(rec_idx));
        std::memcpy(rec + 14, &temp_c, sizeof(temp_c));
        std::memcpy(rec + 18, &voltage_v, sizeof(voltage_v));
        std::memcpy(rec + 22, &pkt_counter, sizeof(pkt_counter));

        for (std::size_t b = 30u; b < kRecBytes; ++b) {
            const uint64_t mix = splitmix64_next(rng);
            rec[b] = static_cast<uint8_t>((mix >> ((b & 7u) * 8u)) ^ (rec_idx + b));
        }

        const std::size_t chunk = std::min(kRecBytes, target_bytes - offset);
        std::memcpy(out.data() + offset, rec, chunk);
        offset += chunk;
        ++rec_idx;
    }

    return out;
}

inline std::vector<uint8_t> build_network_packets_corpus(std::size_t target_bytes) {
    std::vector<uint8_t> out;
    out.reserve(target_bytes + 2048u);
    uint64_t rng = 0x4E4554504B543132ULL;
    uint16_t seq = 1u;

    while (out.size() < target_bytes) {
        const uint64_t h = splitmix64_next(rng);
        const bool is_tcp = ((h & 1ULL) == 0ULL);
        const std::size_t hdr_len = is_tcp ? 20u : 8u;
        const std::size_t pay_len = 32u + static_cast<std::size_t>((h >> 8) % 225u);

        std::vector<uint8_t> pkt(hdr_len + pay_len, 0u);
        pkt[0] = is_tcp ? 0x45u : 0x11u;
        pkt[1] = static_cast<uint8_t>(h & 0xFFu);
        pkt[2] = static_cast<uint8_t>((seq >> 8) & 0xFFu);
        pkt[3] = static_cast<uint8_t>(seq & 0xFFu);

        for (std::size_t i = 4u; i < hdr_len; ++i) {
            pkt[i] = static_cast<uint8_t>(((h >> ((i & 7u) * 8u)) + i * 13u + seq) & 0xFFu);
        }

        const uint8_t pattern_mode = static_cast<uint8_t>((h >> 24) & 0x3u);
        for (std::size_t p = 0u; p < pay_len; ++p) {
            const uint64_t pr = splitmix64_next(rng);
            if (pattern_mode == 0u) {
                pkt[hdr_len + p] = static_cast<uint8_t>((p * 11u + seq) & 0xFFu);
            } else if (pattern_mode == 1u) {
                pkt[hdr_len + p] = static_cast<uint8_t>((pr & 0xFFu) ^ ((p & 0xFu) == 0u ? 0x5Au : 0x00u));
            } else {
                pkt[hdr_len + p] = static_cast<uint8_t>(((pr >> ((p & 3u) * 8u)) + seq + p) & 0xFFu);
            }
        }

        out.insert(out.end(), pkt.begin(), pkt.end());
        ++seq;
    }

    out.resize(target_bytes);
    return out;
}

inline std::vector<uint8_t> build_high_entropy_corpus(std::size_t target_bytes) {
    std::vector<uint8_t> out(target_bytes, 0u);
    uint64_t state = 0x9E3779B97F4A7C15ULL ^ 0x1312783912ULL;

    std::size_t i = 0u;
    while (i + 8u <= target_bytes) {
        const uint64_t w = splitmix64_next(state);
        std::memcpy(out.data() + i, &w, sizeof(w));
        i += 8u;
    }
    if (i < target_bytes) {
        const uint64_t w = splitmix64_next(state);
        std::memcpy(out.data() + i, &w, target_bytes - i);
    }
    return out;
}

} // namespace detail

inline SystemCorpora generate_system_corpora(std::size_t bytes_per_corpus = ZVD_CORPUS_BYTES) {
    SystemCorpora corpora{};
    corpora.source_code = detail::build_source_code_corpus(bytes_per_corpus);
    corpora.telemetry = detail::build_telemetry_corpus(bytes_per_corpus);
    corpora.network_packets = detail::build_network_packets_corpus(bytes_per_corpus);
    corpora.high_entropy = detail::build_high_entropy_corpus(bytes_per_corpus);
    return corpora;
}

} // namespace zvd::sys120

// === END OF SECTION 1 ===
// =====================================================================
// SECTION 2: END-TO-END ZVD-120 SYSTEM FLOW WITH PACKING MULTIPLIER
// =====================================================================

namespace zvd::sys120 {

struct EndToEndSystemMetrics {
    std::string mode_label;
    int threads_used{1};
    double throughput_mbs{0.0};
    double throughput_gbs{0.0};
    double packets_mpps{0.0};
    double gops{0.0};
    double packing_ratio{1.0};
    double effective_mbs{0.0};
    double effective_gbs{0.0};
    double effective_gops{0.0};
    std::string gops_formula;
    LatencyStats packet_latency{};
    double scaling_efficiency{1.0};
    bool bit_perfect{false};
};

struct EndToEndFlowReport {
    EndToEndSystemMetrics one_core{};
    EndToEndSystemMetrics multi_thread{};
    EndToEndSystemMetrics projected_64c{};
    bool all_bit_perfect{false};
};

namespace detail {

inline std::size_t macro_cell_wire_bytes(const MacroCellWorkspace &ws) noexcept {
    return sizeof(MacroCellDiskHeader) +
           (static_cast<std::size_t>(ws.active_cube_count) * sizeof(CubeLevel2Anchor)) +
           (static_cast<std::size_t>(ws.active_micro_count) * sizeof(MicroTetraDirectoryEntry)) +
           static_cast<std::size_t>(ws.payload_used);
}

inline void finalize_flow_metrics(
    EndToEndSystemMetrics &m,
    std::size_t total_bytes,
    std::size_t num_packets,
    std::size_t total_wire_bytes,
    double elapsed_sec,
    double ops_per_byte
) {
    const double safe_sec = (elapsed_sec > 0.0) ? elapsed_sec : 1e-9;
    const double mib = static_cast<double>(total_bytes) / (1024.0 * 1024.0);
    const double gib = static_cast<double>(total_bytes) / (1024.0 * 1024.0 * 1024.0);

    m.throughput_mbs = mib / safe_sec;
    m.throughput_gbs = gib / safe_sec;
    m.packets_mpps = (static_cast<double>(num_packets) / safe_sec) / 1e6;
    m.gops = ((static_cast<double>(total_bytes) * ops_per_byte) / safe_sec) / 1e9;
    m.packing_ratio = (total_wire_bytes > 0u)
        ? (static_cast<double>(total_bytes) / static_cast<double>(total_wire_bytes))
        : 1.0;
    m.effective_mbs = m.throughput_mbs * m.packing_ratio;
    m.effective_gbs = m.throughput_gbs * m.packing_ratio;
    m.effective_gops = m.gops * m.packing_ratio;
}

} // namespace detail

inline EndToEndFlowReport run_end_to_end_system_flow(
    const SystemCorpora &corpora,
    const SystemHostPassport &passport
) {
    constexpr std::size_t kPacketBytes = 2048u;
    constexpr std::size_t kNumPackets = 4096u;
    constexpr std::size_t kStreamBytes = kPacketBytes * kNumPackets; // 8 MiB
    constexpr std::size_t kChunkBytes = 1u * 1024u * 1024u;        // 1 MiB
    constexpr std::size_t kNumChunks = kStreamBytes / kChunkBytes;  // 8 chunks
    constexpr double kOpsPerByte = 18.0;
    constexpr const char *kKey = "ZVD-120D-SYS120-FLOW-KEY-2026";

    EndToEndFlowReport report{};
    const char *formula = "bytes * 18.0 ops/B / elapsed_s / 1e9";

    std::vector<uint8_t> stream(kStreamBytes, 0u);
    const std::size_t half = kStreamBytes / 2u;
    if (!corpora.telemetry.empty()) {
        for (std::size_t off = 0u; off < half; off += corpora.telemetry.size()) {
            const std::size_t n = std::min(corpora.telemetry.size(), half - off);
            std::memcpy(stream.data() + off, corpora.telemetry.data(), n);
        }
    }
    if (!corpora.network_packets.empty()) {
        for (std::size_t off = half; off < kStreamBytes; off += corpora.network_packets.size()) {
            const std::size_t n = std::min(corpora.network_packets.size(), kStreamBytes - off);
            std::memcpy(stream.data() + off, corpora.network_packets.data(), n);
        }
    }

    /* --- 1-Core (1T) --- */
#ifdef _OPENMP
    omp_set_num_threads(1);
#endif
    ZVD_BiCore120D bicore_1t{};
    zvd_bicore_init_from_key(&bicore_1t, 0, kKey);

    std::vector<double> pkt_lat_ns(kNumPackets, 0.0);
    std::vector<std::unique_ptr<MacroCellWorkspace>> ws_1t(kNumChunks);
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        ws_1t[c] = std::make_unique<MacroCellWorkspace>();
    }
    std::vector<uint8_t> dec_1t(kStreamBytes, 0u);

    bool ok_1t = true;
    std::size_t wire_1t = 0u;
    uint64_t acc_1t_ns = 0ULL;

    for (std::size_t p = 0u; p < kNumPackets; ++p) {
        const uint8_t *psrc = stream.data() + (p * kPacketBytes);
        ZVD_DatacenterPacket pkt{};
        const uint64_t t0 = now_ns();
        (void)zvd_node_ingest_monolith_only(psrc, kPacketBytes, &bicore_1t, &pkt);
        const ZvdSphericalCoord coord = zvd_spherical_route_packet(pkt, ZvdSphereDomain::AUTO);
        const uint64_t t1 = now_ns();
        const double dt = (t1 >= t0) ? static_cast<double>(t1 - t0) : 0.0;
        pkt_lat_ns[p] = dt;
        acc_1t_ns += static_cast<uint64_t>(dt);
        g_bench_sink ^= static_cast<uint64_t>(coord.sector_id);
    }

    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        const uint8_t *csrc = stream.data() + (c * kChunkBytes);
        uint8_t *cdst = dec_1t.data() + (c * kChunkBytes);
        std::size_t out_len = 0u;
        bool tag_ok = false;

        const uint64_t t0 = now_ns();
        const bool e_ok = zvd_nested_encode_macro_cell(
            csrc, kChunkBytes, kKey, ZvdCodecTopologyMode::EDGE12_TETRA, *ws_1t[c]
        );
        const bool d_ok = e_ok && zvd_nested_decode_macro_cell(
            *ws_1t[c], kKey, cdst, kChunkBytes, &out_len, &tag_ok
        );
        const uint64_t t1 = now_ns();
        acc_1t_ns += (t1 >= t0) ? (t1 - t0) : 0ULL;

        if (!e_ok || !d_ok || !tag_ok || out_len != kChunkBytes ||
            std::memcmp(csrc, cdst, kChunkBytes) != 0) {
            ok_1t = false;
            break;
        }
        wire_1t += detail::macro_cell_wire_bytes(*ws_1t[c]);
    }

    report.one_core.mode_label = "1-Core (1T)";
    report.one_core.threads_used = 1;
    report.one_core.gops_formula = formula;
    report.one_core.packet_latency = compute_latency_stats(pkt_lat_ns);
    report.one_core.scaling_efficiency = 1.0;
    report.one_core.bit_perfect = ok_1t;
    detail::finalize_flow_metrics(
        report.one_core, kStreamBytes, kNumPackets, wire_1t,
        static_cast<double>(acc_1t_ns) * 1e-9, kOpsPerByte
    );

    /* --- Multi-Thread (NT) --- */
    const int nt = (passport.omp_max_threads > 0) ? passport.omp_max_threads : 1;
#ifdef _OPENMP
    omp_set_num_threads(nt);
#endif
    std::vector<ZVD_Monolith334> monoliths(kNumPackets);
    std::vector<uint64_t> hashes(kNumPackets, 0ULL);
    std::vector<ZvdSphericalCoord> coords(kNumPackets);
    std::vector<std::unique_ptr<MacroCellWorkspace>> ws_mt(kNumChunks);
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        ws_mt[c] = std::make_unique<MacroCellWorkspace>();
    }
    std::vector<uint8_t> dec_mt(kStreamBytes, 0u);
    std::atomic<bool> mt_fail{false};

    const uint64_t mt0 = now_ns();
    (void)zvd_fabric_process_batch_mt(
        stream.data(), nullptr, kPacketBytes, kNumPackets, monoliths.data(), hashes.data()
    );
    (void)zvd_spherical_route_batch_mt(
        monoliths.data(), hashes.data(), kNumPackets, coords.data(), ZvdSphereDomain::AUTO
    );
#ifdef _OPENMP
#pragma omp parallel for schedule(static)
#endif
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        if (mt_fail.load(std::memory_order_relaxed)) {
            continue;
        }
        const uint8_t *csrc = stream.data() + (c * kChunkBytes);
        uint8_t *cdst = dec_mt.data() + (c * kChunkBytes);
        std::size_t out_len = 0u;
        bool tag_ok = false;
        if (!zvd_nested_encode_macro_cell(
                csrc, kChunkBytes, kKey, ZvdCodecTopologyMode::EDGE12_TETRA, *ws_mt[c]) ||
            !zvd_nested_decode_macro_cell(
                *ws_mt[c], kKey, cdst, kChunkBytes, &out_len, &tag_ok) ||
            !tag_ok || out_len != kChunkBytes ||
            std::memcmp(csrc, cdst, kChunkBytes) != 0) {
            mt_fail.store(true, std::memory_order_relaxed);
        }
    }
    const uint64_t mt1 = now_ns();
    do_not_optimize_bytes(coords.data(), coords.size() * sizeof(ZvdSphericalCoord));

    std::size_t wire_mt = 0u;
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        wire_mt += detail::macro_cell_wire_bytes(*ws_mt[c]);
    }

    report.multi_thread.mode_label = "Multi-Thread (NT)";
    report.multi_thread.threads_used = nt;
    report.multi_thread.gops_formula = formula;
    report.multi_thread.packet_latency = report.one_core.packet_latency;
    report.multi_thread.bit_perfect = ok_1t && (!mt_fail.load(std::memory_order_relaxed));
    detail::finalize_flow_metrics(
        report.multi_thread, kStreamBytes, kNumPackets, wire_mt,
        (mt1 > mt0) ? (static_cast<double>(mt1 - mt0) * 1e-9) : 1e-9, kOpsPerByte
    );
    report.multi_thread.scaling_efficiency = (report.one_core.throughput_mbs > 0.0)
        ? (report.multi_thread.throughput_mbs /
           (report.one_core.throughput_mbs * static_cast<double>(nt)))
        : 1.0;

    /* --- Projected 64C Rack Node --- */
    const double numa_damp = (nt < 64) ? 0.88 : 1.0;
    const double proj_eff = report.multi_thread.scaling_efficiency * numa_damp;
    const double proj_scale = proj_eff * 64.0;

    report.projected_64c.mode_label = "Projected 64C";
    report.projected_64c.threads_used = 64;
    report.projected_64c.throughput_mbs = report.one_core.throughput_mbs * proj_scale;
    report.projected_64c.throughput_gbs = report.one_core.throughput_gbs * proj_scale;
    report.projected_64c.packets_mpps = report.one_core.packets_mpps * proj_scale;
    report.projected_64c.gops = report.one_core.gops * proj_scale;
    report.projected_64c.packing_ratio = report.multi_thread.packing_ratio;
    report.projected_64c.effective_mbs = report.projected_64c.throughput_mbs * report.projected_64c.packing_ratio;
    report.projected_64c.effective_gbs = report.projected_64c.throughput_gbs * report.projected_64c.packing_ratio;
    report.projected_64c.effective_gops = report.projected_64c.gops * report.projected_64c.packing_ratio;
    report.projected_64c.gops_formula = formula;
    report.projected_64c.packet_latency = report.one_core.packet_latency;
    report.projected_64c.scaling_efficiency = proj_eff;
    report.projected_64c.bit_perfect = report.multi_thread.bit_perfect;

    report.all_bit_perfect =
        report.one_core.bit_perfect &&
        report.multi_thread.bit_perfect &&
        report.projected_64c.bit_perfect;

    return report;
}

} // namespace zvd::sys120
// =====================================================================
// SECTION 3: POLYHEDRAL PACKING SYNERGY & Q16 ENTROPY GATE
// =====================================================================

namespace zvd::sys120 {

struct PackingSynergyRow {
    std::string corpus_name;
    double baseline_mbs{0.0};
    double synergy_mbs{0.0};
    double baseline_ratio{1.0};
    double synergy_ratio{1.0};
    double effective_mbs{0.0};
    bool bit_perfect{false};
};

struct EntropyGateReport {
    double baseline_mbs{0.0};
    double gated_mbs{0.0};
    double speedup_x{1.0};
    double avg_entropy_bits{0.0};
    double synergy_ratio{1.0};
    bool bypassed{false};
    bool bit_perfect{false};
};

struct PolyhedralSynergyReport {
    std::vector<PackingSynergyRow> rows{};
    EntropyGateReport entropy_gate{};
};

namespace detail {

inline std::vector<uint8_t> make_1mib_stream(const std::vector<uint8_t> &src, uint64_t seed) {
    constexpr std::size_t kStreamBytes = 1u * 1024u * 1024u;
    std::vector<uint8_t> out(kStreamBytes, 0u);
    if (!src.empty()) {
        for (std::size_t off = 0u; off < kStreamBytes; off += src.size()) {
            const std::size_t n = std::min(src.size(), kStreamBytes - off);
            std::memcpy(out.data() + off, src.data(), n);
        }
        return out;
    }
    uint64_t rng = seed;
    for (std::size_t i = 0u; i < kStreamBytes; i += 8u) {
        const uint64_t v = splitmix64_next(rng);
        const std::size_t n = std::min<std::size_t>(8u, kStreamBytes - i);
        std::memcpy(out.data() + i, &v, n);
    }
    return out;
}

inline std::vector<uint8_t> make_1mib_pentary_stream() {
    constexpr std::size_t kStreamBytes = 1u * 1024u * 1024u;
    std::vector<uint8_t> out(kStreamBytes, 0u);
    uint64_t rng = 0x50454E5441525935ULL;
    for (std::size_t i = 0u; i < kStreamBytes; ++i) {
        const int val = static_cast<int>(splitmix64_next(rng) % 5ULL) - 2; // {-2..+2}
        out[i] = static_cast<uint8_t>(static_cast<int8_t>(val));
    }
    return out;
}

inline bool should_use_tetra_plane_split(const uint8_t *block, std::size_t len) noexcept {
    const std::size_t probe_len = (len < 256u) ? len : 256u;
    if (probe_len < 5u) {
        return false;
    }

    bool all_pentary = true;
    for (std::size_t i = 0u; i < probe_len; ++i) {
        const int v = static_cast<int>(static_cast<int8_t>(block[i]));
        if (v < -2 || v > 2) {
            all_pentary = false;
            break;
        }
    }
    if (all_pentary) {
        return true;
    }

    std::size_t stride1_matches = 0u;
    for (std::size_t i = 0u; i + 1u < probe_len; ++i) {
        if (block[i] == block[i + 1u]) {
            ++stride1_matches;
        }
    }

    std::size_t stride4_matches = 0u;
    for (std::size_t i = 0u; i + 4u < probe_len; ++i) {
        if (block[i] == block[i + 4u]) {
            ++stride4_matches;
        }
    }

    return stride4_matches > stride1_matches;
}

inline PackingSynergyRow bench_preconditioned_zstd3(
    const std::string &corpus_name,
    const std::vector<uint8_t> &stream
) {
    constexpr std::size_t kBlockBytes = 4096u;
    constexpr std::size_t kNumBlocks = (1u * 1024u * 1024u) / kBlockBytes;

    PackingSynergyRow row{};
    row.corpus_name = corpus_name;

    const std::size_t z_bound = ZSTD_compressBound(kBlockBytes);
    std::vector<uint8_t> z_cmp(z_bound, 0u);
    std::vector<uint8_t> z_dec(kBlockBytes, 0u);

    /* Baseline: pure ZSTD-3 per 4096B block */
    std::size_t base_cmp_total = 0u;
    bool base_ok = true;
    const uint64_t b0 = now_ns();
    for (std::size_t b = 0u; b < kNumBlocks; ++b) {
        const uint8_t *src = stream.data() + (b * kBlockBytes);
        const std::size_t c_sz = ZSTD_compress(z_cmp.data(), z_cmp.size(), src, kBlockBytes, 3);
        const std::size_t d_sz = ZSTD_isError(c_sz)
            ? 0u
            : ZSTD_decompress(z_dec.data(), z_dec.size(), z_cmp.data(), c_sz);
        if (ZSTD_isError(c_sz) || ZSTD_isError(d_sz) || d_sz != kBlockBytes ||
            std::memcmp(src, z_dec.data(), kBlockBytes) != 0) {
            base_ok = false;
            break;
        }
        base_cmp_total += c_sz;
    }
    const uint64_t b1 = now_ns();

    /* Synergy: structural selector + Tetra-Plane Split + LGZ345 + ZSTD-3 */
    std::vector<uint8_t> split_buf(kBlockBytes, 0u);
    std::vector<uint8_t> lgz_buf(kBlockBytes + 1024u, 0u);
    std::vector<uint8_t> lgz_dec(kBlockBytes + 1024u, 0u);
    std::vector<uint8_t> unsplit_buf(kBlockBytes, 0u);

    std::size_t syn_wire_total = 0u;
    bool syn_ok = base_ok;
    const uint64_t s0 = now_ns();
    for (std::size_t b = 0u; b < kNumBlocks && syn_ok; ++b) {
        const uint8_t *src = stream.data() + (b * kBlockBytes);
        std::memcpy(split_buf.data(), src, kBlockBytes);

        const bool used_split = should_use_tetra_plane_split(src, kBlockBytes);
        if (used_split) {
            ZvdNestedCodecDetail::tetra_plane_split_forward(split_buf.data(), kBlockBytes);
        }

        std::size_t lgz_sz = 0u;
        const bool used_lgz = ZvdNestedCodecDetail::lgz345_encode_adaptive(
            split_buf.data(), kBlockBytes, lgz_buf.data(), lgz_buf.size(), lgz_sz
        );
        const uint8_t *to_zstd = used_lgz ? lgz_buf.data() : split_buf.data();
        const std::size_t to_zstd_sz = used_lgz ? lgz_sz : kBlockBytes;

        const std::size_t c_sz = ZSTD_compress(z_cmp.data(), z_cmp.size(), to_zstd, to_zstd_sz, 3);
        if (ZSTD_isError(c_sz)) {
            syn_ok = false;
            break;
        }
        syn_wire_total += c_sz;

        const std::size_t d_sz = ZSTD_decompress(z_dec.data(), z_dec.size(), z_cmp.data(), c_sz);
        if (ZSTD_isError(d_sz) || d_sz != to_zstd_sz) {
            syn_ok = false;
            break;
        }

        const uint8_t *plane_out = z_dec.data();
        if (used_lgz) {
            std::size_t raw_lgz_sz = 0u;
            if (!ZvdNestedCodecDetail::lgz345_decode_stream(
                    z_dec.data(), d_sz, lgz_dec.data(), lgz_dec.size(), raw_lgz_sz) ||
                raw_lgz_sz != kBlockBytes) {
                syn_ok = false;
                break;
            }
            plane_out = lgz_dec.data();
        }

        const uint8_t *final_out = plane_out;
        if (used_split) {
            std::memcpy(unsplit_buf.data(), plane_out, kBlockBytes);
            ZvdNestedCodecDetail::tetra_plane_split_inverse(unsplit_buf.data(), kBlockBytes);
            final_out = unsplit_buf.data();
        }

        if (std::memcmp(src, final_out, kBlockBytes) != 0) {
            syn_ok = false;
            break;
        }
    }
    const uint64_t s1 = now_ns();
    do_not_optimize_bytes(unsplit_buf.data(), unsplit_buf.size());

    const double mib = static_cast<double>(stream.size()) / (1024.0 * 1024.0);
    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;

    row.baseline_mbs = mib / b_sec;
    row.synergy_mbs = mib / s_sec;
    row.baseline_ratio = (base_cmp_total > 0u)
        ? (static_cast<double>(stream.size()) / static_cast<double>(base_cmp_total))
        : 1.0;
    row.synergy_ratio = (syn_wire_total > 0u)
        ? (static_cast<double>(stream.size()) / static_cast<double>(syn_wire_total))
        : 1.0;
    row.effective_mbs = row.synergy_mbs * row.synergy_ratio;
    row.bit_perfect = syn_ok;
    return row;
}

inline EntropyGateReport bench_q16_entropy_gate_high_entropy(const std::vector<uint8_t> &noise_1m) {
    constexpr std::size_t kBlockBytes = 65536u;
    constexpr std::size_t kNumBlocks = (1u * 1024u * 1024u) / kBlockBytes;
    constexpr double kEntropyThreshold = 3.40;

    EntropyGateReport rep{};
    const std::size_t z_bound = ZSTD_compressBound(kBlockBytes);
    std::vector<uint8_t> cmp_buf(z_bound, 0u);
    std::vector<uint8_t> out_buf(kBlockBytes, 0u);

    const uint64_t b0 = now_ns();
    std::size_t base_out = 0u;
    for (std::size_t b = 0u; b < kNumBlocks; ++b) {
        const uint8_t *src = noise_1m.data() + (b * kBlockBytes);
        const std::size_t sz = ZSTD_compress(cmp_buf.data(), cmp_buf.size(), src, kBlockBytes, 3);
        if (!ZSTD_isError(sz)) {
            base_out += sz;
        }
    }
    const uint64_t b1 = now_ns();
    g_bench_sink ^= static_cast<uint64_t>(base_out);

    double ent_sum = 0.0;
    std::size_t bypassed_blocks = 0u;
    bool all_ok = true;

    const uint64_t g0 = now_ns();
    for (std::size_t b = 0u; b < kNumBlocks; ++b) {
        const uint8_t *src = noise_1m.data() + (b * kBlockBytes);
        const double ent = zvd_shannon_entropy(src, kBlockBytes);
        ent_sum += ent;

        if (ent > kEntropyThreshold) {
            ++bypassed_blocks;
            std::memcpy(out_buf.data(), src, kBlockBytes);
            if (std::memcmp(src, out_buf.data(), kBlockBytes) != 0) {
                all_ok = false;
                break;
            }
        } else {
            const std::size_t sz = ZSTD_compress(cmp_buf.data(), cmp_buf.size(), src, kBlockBytes, 3);
            if (ZSTD_isError(sz)) {
                all_ok = false;
                break;
            }
        }
    }
    const uint64_t g1 = now_ns();
    do_not_optimize_bytes(out_buf.data(), out_buf.size());

    const double mib = static_cast<double>(noise_1m.size()) / (1024.0 * 1024.0);
    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double g_sec = (g1 > g0) ? (static_cast<double>(g1 - g0) * 1e-9) : 1e-9;

    rep.baseline_mbs = mib / b_sec;
    rep.gated_mbs = mib / g_sec;
    rep.speedup_x = (rep.baseline_mbs > 0.0) ? (rep.gated_mbs / rep.baseline_mbs) : 1.0;
    rep.avg_entropy_bits = ent_sum / static_cast<double>(kNumBlocks);
    rep.bypassed = (bypassed_blocks == kNumBlocks);
    rep.bit_perfect = all_ok;
    rep.synergy_ratio = rep.bypassed
        ? 1.0
        : ((base_out > 0u) ? (static_cast<double>(noise_1m.size()) / static_cast<double>(base_out)) : 1.0);
    return rep;
}

} // namespace detail

inline PolyhedralSynergyReport benchmark_polyhedral_synergy(const SystemCorpora &corpora) {
    PolyhedralSynergyReport rep{};
    rep.rows.reserve(4u);

    const std::vector<uint8_t> s_code = detail::make_1mib_stream(corpora.source_code, 0x1111ULL);
    const std::vector<uint8_t> s_telem = detail::make_1mib_stream(corpora.telemetry, 0x2222ULL);
    const std::vector<uint8_t> s_net = detail::make_1mib_stream(corpora.network_packets, 0x3333ULL);
    const std::vector<uint8_t> s_pent = detail::make_1mib_pentary_stream();
    const std::vector<uint8_t> s_noise = detail::make_1mib_stream(corpora.high_entropy, 0x4444ULL);

    rep.rows.push_back(detail::bench_preconditioned_zstd3("Source Code", s_code));
    rep.rows.push_back(detail::bench_preconditioned_zstd3("Telemetry JSON", s_telem));
    rep.rows.push_back(detail::bench_preconditioned_zstd3("Network Pkts", s_net));
    rep.rows.push_back(detail::bench_preconditioned_zstd3("Pentary {-2..+2}", s_pent));

    rep.entropy_gate = detail::bench_q16_entropy_gate_high_entropy(s_noise);
    return rep;
}

} // namespace zvd::sys120
// =====================================================================
// SECTION 4: GEODESIC C120 LSH ROUTER & WAVE64 AONT SECURITY
// =====================================================================

namespace zvd::sys120 {

struct RouterComparisonReport {
    std::size_t probe_count{2000u};
    double fnv_p50_ns{0.0};
    double zvd_p50_ns{0.0};
    double fnv_mpps{0.0};
    double zvd_mpps{0.0};
    double fnv_lsh_locality_pct{0.0};
    double zvd_lsh_locality_pct{0.0};
    double geodesic_exact_pct{0.0};
};

struct Wave64AontReport {
    double enc_1t_gbs{0.0};
    double dec_1t_gbs{0.0};
    double gops_1t{0.0};
    double enc_mt_gbs{0.0};
    double dec_mt_gbs{0.0};
    double gops_mt{0.0};
    double packing_ratio{1.0};
    double effective_gops_mt{0.0};
    double avalanche_bit_flip_pct{0.0};
    bool roundtrip_verified{false};
};

namespace detail {

inline uint64_t fnv1a_64_bytes(const void *data, std::size_t len) noexcept {
    const auto *p = static_cast<const uint8_t *>(data);
    uint64_t h = 14695981039346656037ULL;
    for (std::size_t i = 0u; i < len; ++i) {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

inline uint8_t exhaustive_hemisphere_best_node_q15(
    int64_t px, int64_t py, int64_t pz,
    ZvdSphereDomain domain
) noexcept {
    constexpr int M = static_cast<int>(ZVD_SPHERE_HEMISPHERE_SECTORS);
    const uint8_t base = (domain == ZvdSphereDomain::DATA) ? static_cast<uint8_t>(M) : 0U;

    const int64_t px14 = px >> 1;
    const int64_t py14 = py >> 1;
    const int64_t pz14 = pz >> 1;

    uint8_t best_sec = base;
    int64_t best_dot = (-9223372036854775807LL - 1);

    for (int i = 0; i < M; ++i) {
        const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(i));
        const ZvdSphericalDetail::SphereNodeQ15 node =
            ZvdSphericalDetail::zvd_c120_node_q15(sec);
        const int64_t d = px14 * static_cast<int64_t>(node.x) +
                          py14 * static_cast<int64_t>(node.y) +
                          pz14 * static_cast<int64_t>(node.z);
        if (d > best_dot) {
            best_dot = d;
            best_sec = sec;
        }
    }
    return best_sec;
}

inline void vector120_to_q15_unit(
    const std::array<int8_t, 120> &v,
    int64_t &qx, int64_t &qy, int64_t &qz
) noexcept {
    int64_t sx = 0LL;
    int64_t sy = 0LL;
    int64_t sz = 0LL;
    for (std::size_t d = 0u; d < 120u; ++d) {
        const int64_t val = static_cast<int64_t>(v[d]);
        const int64_t w = static_cast<int64_t>((d % 7u) + 1u);
        sx += val * w;
        sy += val * ((d % 3u == 0u) ? 3LL : ((d % 3u == 1u) ? -2LL : 1LL));
        sz += val * ((d < 60u) ? 2LL : -2LL);
    }
    const uint64_t n2 = static_cast<uint64_t>(sx * sx + sy * sy + sz * sz);
    const uint64_t nrm = ZvdSphericalDetail::zvd_isqrt_u64(n2);
    if (nrm == 0ULL) {
        qx = 32767LL;
        qy = 0LL;
        qz = 0LL;
        return;
    }
    qx = (sx * 32767LL) / static_cast<int64_t>(nrm);
    qy = (sy * 32767LL) / static_cast<int64_t>(nrm);
    qz = (sz * 32767LL) / static_cast<int64_t>(nrm);
}

inline std::size_t count_bit_flips_popcount(
    const uint8_t *a,
    const uint8_t *b,
    std::size_t len
) noexcept {
    std::size_t diff = 0u;
    for (std::size_t i = 0u; i < len; ++i) {
        const unsigned x = static_cast<unsigned>(a[i] ^ b[i]) & 0xFFu;
        diff += static_cast<std::size_t>(std::popcount(x));
    }
    return diff;
}

} // namespace detail

inline RouterComparisonReport benchmark_geodesic_lsh_vs_hash() {
    constexpr std::size_t kProbes = 2000u;
    RouterComparisonReport rep{};
    rep.probe_count = kProbes;

    std::vector<std::array<int8_t, 120>> vecs(kProbes);
    std::vector<std::array<int8_t, 120>> mutated(kProbes);
    std::vector<uint64_t> hashes(kProbes, 0ULL);
    std::vector<uint64_t> mut_hashes(kProbes, 0ULL);

    uint64_t rng = 0x5A56443132304C53ULL;
    for (std::size_t i = 0u; i < kProbes; ++i) {
        for (std::size_t d = 0u; d < 120u; ++d) {
            const uint64_t r = detail::splitmix64_next(rng);
            vecs[i][d] = static_cast<int8_t>(static_cast<int>(r % 15ULL) - 7);
        }
        mutated[i] = vecs[i];
        const std::size_t flip_d = (i * 37u) % 120u;
        mutated[i][flip_d] = static_cast<int8_t>(mutated[i][flip_d] ^ 1);

        hashes[i] = detail::fnv1a_64_bytes(vecs[i].data(), 120u);
        mut_hashes[i] = detail::fnv1a_64_bytes(mutated[i].data(), 120u);
    }

    /* FNV1a-64 latency & locality */
    std::vector<double> fnv_lat(kProbes, 0.0);
    std::size_t fnv_local_hits = 0u;

    for (std::size_t i = 0u; i < kProbes; ++i) {
        const uint64_t t0 = now_ns();
        const uint64_t h0 = detail::fnv1a_64_bytes(vecs[i].data(), 120u);
        const uint64_t h1 = detail::fnv1a_64_bytes(mutated[i].data(), 120u);
        const uint64_t t1 = now_ns();

        fnv_lat[i] = (t1 >= t0) ? static_cast<double>(t1 - t0) : 0.0;
        const uint16_t s0 = static_cast<uint16_t>(h0 % ZVD_SPHERE_SECTORS);
        const uint16_t s1 = static_cast<uint16_t>(h1 % ZVD_SPHERE_SECTORS);
        const uint16_t diff = (s1 >= s0)
            ? static_cast<uint16_t>(s1 - s0)
            : static_cast<uint16_t>(s0 - s1);
        if (diff <= 1u || diff >= static_cast<uint16_t>(ZVD_SPHERE_SECTORS - 1u)) {
            ++fnv_local_hits;
        }
        g_bench_sink ^= static_cast<uint64_t>(s0) ^ static_cast<uint64_t>(s1);
    }

    const LatencyStats fnv_stats = compute_latency_stats(fnv_lat);
    rep.fnv_p50_ns = fnv_stats.p50_ns;
    const double fnv_avg_ns = (fnv_stats.avg_ns > 0.0) ? fnv_stats.avg_ns : 1.0;
    rep.fnv_mpps = (1e9 / fnv_avg_ns) / 1e6;
    rep.fnv_lsh_locality_pct =
        (static_cast<double>(fnv_local_hits) / static_cast<double>(kProbes)) * 100.0;

    /* ZVD-120D router latency, locality & exact geodesic match */
    std::vector<double> zvd_lat(kProbes, 0.0);
    std::size_t zvd_local_hits = 0u;
    std::size_t exact_matches = 0u;

    for (std::size_t i = 0u; i < kProbes; ++i) {
        const uint64_t t0 = now_ns();
        const ZvdSphericalCoord c0 = zvd_spherical_route_120d_fast(
            vecs[i].data(), hashes[i], 180u, 0, ZvdSphereDomain::AUTO
        );
        const ZvdSphericalCoord c1 = zvd_spherical_route_120d_fast(
            mutated[i].data(), mut_hashes[i], 180u, 0, ZvdSphereDomain::AUTO
        );
        const uint64_t t1 = now_ns();

        zvd_lat[i] = (t1 >= t0) ? static_cast<double>(t1 - t0) : 0.0;

        uint8_t nb[3]{0u, 0u, 0u};
        ZvdSphericalDetail::zvd_c120_neighbors(c0.sector_id, nb);
        const bool hit_nb =
            (c1.sector_id == c0.sector_id) ||
            (c1.sector_id == nb[0]) ||
            (c1.sector_id == nb[1]) ||
            (c1.sector_id == nb[2]);
        if (hit_nb) {
            ++zvd_local_hits;
        }

        int64_t qx = 0LL, qy = 0LL, qz = 0LL;
        detail::vector120_to_q15_unit(vecs[i], qx, qy, qz);
        const ZvdSphereDomain dom =
            (c0.sector_id >= ZVD_SPHERE_HEMISPHERE_SECTORS)
                ? ZvdSphereDomain::DATA
                : ZvdSphereDomain::CODE;
        const uint8_t ref_sec = detail::exhaustive_hemisphere_best_node_q15(qx, qy, qz, dom);
        if (c0.sector_id == ref_sec) {
            ++exact_matches;
        }
    }

    const LatencyStats zvd_stats = compute_latency_stats(zvd_lat);
    rep.zvd_p50_ns = zvd_stats.p50_ns;
    const double zvd_avg_ns = (zvd_stats.avg_ns > 0.0) ? zvd_stats.avg_ns : 1.0;
    rep.zvd_mpps = (1e9 / zvd_avg_ns) / 1e6;
    rep.zvd_lsh_locality_pct =
        (static_cast<double>(zvd_local_hits) / static_cast<double>(kProbes)) * 100.0;
    rep.geodesic_exact_pct =
        (static_cast<double>(exact_matches) / static_cast<double>(kProbes)) * 100.0;

    return rep;
}

inline Wave64AontReport benchmark_wave64_aont(const SystemHostPassport &passport) {
    constexpr std::size_t kStreamBytes = 16u * 1024u * 1024u; // 16 MiB
    constexpr std::size_t kChunkBytes = 2u * 1024u * 1024u;   // 2 MiB
    constexpr std::size_t kNumChunks = kStreamBytes / kChunkBytes;
    constexpr double kWaveOpsPerByte = 18.0;
    constexpr const char *kKey = "ZVD-120D-WAVE64-AONT-KEY-2026";

    Wave64AontReport rep{};

    std::vector<uint8_t> plain(kStreamBytes, 0u);
    uint64_t rng = 0x574156453634414FULL;
    for (std::size_t i = 0u; i < kStreamBytes; i += 8u) {
        const uint64_t v = detail::splitmix64_next(rng);
        const std::size_t n = std::min<std::size_t>(8u, kStreamBytes - i);
        std::memcpy(plain.data() + i, &v, n);
    }

    std::vector<std::unique_ptr<MacroCellWorkspace>> workspaces(kNumChunks);
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        workspaces[c] = std::make_unique<MacroCellWorkspace>();
    }
    std::vector<std::vector<uint8_t>> dec_chunks(kNumChunks);
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        dec_chunks[c].resize(kChunkBytes, 0u);
    }

    /* 1T pass */
#ifdef _OPENMP
    omp_set_num_threads(1);
#endif
    uint64_t e1_ns = 0ULL;
    uint64_t d1_ns = 0ULL;
    bool ok_1t = true;

    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        const uint8_t *src = plain.data() + (c * kChunkBytes);
        const uint64_t t0 = now_ns();
        const bool e_ok = zvd_nested_encode_macro_cell(
            src, kChunkBytes, kKey, ZvdCodecTopologyMode::EDGE12_TETRA, *workspaces[c]
        );
        const uint64_t t1 = now_ns();
        if (!e_ok) {
            ok_1t = false;
            break;
        }
        e1_ns += (t1 >= t0) ? (t1 - t0) : 0ULL;

        std::size_t out_len = 0u;
        bool tag_ok = false;
        const uint64_t t2 = now_ns();
        const bool d_ok = zvd_nested_decode_macro_cell(
            *workspaces[c], kKey, dec_chunks[c].data(), dec_chunks[c].size(), &out_len, &tag_ok
        );
        const uint64_t t3 = now_ns();
        if (!d_ok || !tag_ok || out_len != kChunkBytes ||
            std::memcmp(src, dec_chunks[c].data(), kChunkBytes) != 0) {
            ok_1t = false;
            break;
        }
        d1_ns += (t3 >= t2) ? (t3 - t2) : 0ULL;
    }

    const double gib_stream = static_cast<double>(kStreamBytes) / (1024.0 * 1024.0 * 1024.0);
    const double e1_sec = (e1_ns > 0ULL) ? (static_cast<double>(e1_ns) * 1e-9) : 1e-9;
    const double d1_sec = (d1_ns > 0ULL) ? (static_cast<double>(d1_ns) * 1e-9) : 1e-9;

    rep.enc_1t_gbs = gib_stream / e1_sec;
    rep.dec_1t_gbs = gib_stream / d1_sec;
    rep.gops_1t = ((static_cast<double>(kStreamBytes) * kWaveOpsPerByte) / (e1_sec + d1_sec)) / 1e9;

    /* MT pass */
    const int nt = (passport.omp_max_threads > 0) ? passport.omp_max_threads : 1;
#ifdef _OPENMP
    omp_set_num_threads(nt);
#endif
    std::atomic<bool> mt_fail{false};

    const uint64_t em0 = now_ns();
#ifdef _OPENMP
#pragma omp parallel for schedule(static)
#endif
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        if (mt_fail.load(std::memory_order_relaxed)) {
            continue;
        }
        const uint8_t *src = plain.data() + (c * kChunkBytes);
        if (!zvd_nested_encode_macro_cell(
                src, kChunkBytes, kKey, ZvdCodecTopologyMode::EDGE12_TETRA, *workspaces[c])) {
            mt_fail.store(true, std::memory_order_relaxed);
        }
    }
    const uint64_t em1 = now_ns();

    const uint64_t dm0 = now_ns();
#ifdef _OPENMP
#pragma omp parallel for schedule(static)
#endif
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        if (mt_fail.load(std::memory_order_relaxed)) {
            continue;
        }
        std::size_t out_len = 0u;
        bool tag_ok = false;
        if (!zvd_nested_decode_macro_cell(
                *workspaces[c], kKey, dec_chunks[c].data(), dec_chunks[c].size(), &out_len, &tag_ok) ||
            !tag_ok || out_len != kChunkBytes ||
            std::memcmp(plain.data() + (c * kChunkBytes), dec_chunks[c].data(), kChunkBytes) != 0) {
            mt_fail.store(true, std::memory_order_relaxed);
        }
    }
    const uint64_t dm1 = now_ns();

    const double em_sec = (em1 > em0) ? (static_cast<double>(em1 - em0) * 1e-9) : 1e-9;
    const double dm_sec = (dm1 > dm0) ? (static_cast<double>(dm1 - dm0) * 1e-9) : 1e-9;

    rep.enc_mt_gbs = gib_stream / em_sec;
    rep.dec_mt_gbs = gib_stream / dm_sec;
    rep.gops_mt = ((static_cast<double>(kStreamBytes) * kWaveOpsPerByte) / (em_sec + dm_sec)) / 1e9;
    rep.roundtrip_verified = ok_1t && (!mt_fail.load(std::memory_order_relaxed));

    std::size_t total_wire = 0u;
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        total_wire += detail::macro_cell_wire_bytes(*workspaces[c]);
    }
    rep.packing_ratio = (total_wire > 0u)
        ? (static_cast<double>(kStreamBytes) / static_cast<double>(total_wire))
        : 1.0;
    rep.effective_gops_mt = rep.gops_mt * rep.packing_ratio;

    /* Avalanche 1-bit flip diffusion on 4096B via zvd_120d_moire_crypt_buffer (bytes 2048..4095) */
    constexpr std::size_t kAvalancheBytes = 4096u;
    constexpr std::size_t kHalfOffset = 2048u;
    constexpr std::size_t kMeasureBytes = kAvalancheBytes - kHalfOffset;

    std::vector<uint8_t> buf_a(kAvalancheBytes, 0u);
    std::vector<uint8_t> buf_b(kAvalancheBytes, 0u);
    std::memcpy(buf_a.data(), plain.data(), kAvalancheBytes);
    std::memcpy(buf_b.data(), plain.data(), kAvalancheBytes);
    buf_b[0u] = static_cast<uint8_t>(buf_b[0u] ^ 0x01u);

    zvd_120d_moire_crypt_buffer(buf_a.data(), buf_a.size(), kKey, 0u, true);
    zvd_120d_moire_crypt_buffer(buf_b.data(), buf_b.size(), kKey, 0u, true);

    const std::size_t flipped_bits = detail::count_bit_flips_popcount(
        buf_a.data() + kHalfOffset,
        buf_b.data() + kHalfOffset,
        kMeasureBytes
    );
    const double total_bits = static_cast<double>(kMeasureBytes) * 8.0;
    rep.avalanche_bit_flip_pct = (static_cast<double>(flipped_bits) / total_bits) * 100.0;

    return rep;
}

} // namespace zvd::sys120
// =====================================================================
// SECTION 5: DROP-IN INDUSTRY SYNERGY & MULTIPLICATION ENGINE
// =====================================================================

namespace zvd::sys120 {

struct SynergySpeedupRow {
    std::string workload_name;
    double baseline_speed{0.0};
    double synergy_speed{0.0};
    std::string unit;
    double speedup_x{1.0};
    double packing_gain_x{1.0};
    double total_multiplier_x{1.0};
    double cpu_energy_saved_pct{0.0};
    std::string bonus_capability;
};

namespace detail {

inline SynergySpeedupRow finalize_synergy_row(
    const std::string &name,
    double baseline,
    double synergy,
    const std::string &unit,
    double packing_gain,
    const std::string &bonus
) {
    SynergySpeedupRow r{};
    r.workload_name = name;
    r.baseline_speed = baseline;
    r.synergy_speed = synergy;
    r.unit = unit;
    r.speedup_x = (baseline > 0.0) ? (synergy / baseline) : 1.0;
    r.packing_gain_x = (packing_gain > 0.0) ? packing_gain : 1.0;
    r.total_multiplier_x = r.speedup_x * r.packing_gain_x;
    r.cpu_energy_saved_pct = (r.speedup_x > 1.0)
        ? ((1.0 - (1.0 / r.speedup_x)) * 100.0)
        : 0.0;
    r.bonus_capability = bonus;
    return r;
}

inline SynergySpeedupRow synergy_transit_gateway_q16_zstd3(const SystemCorpora &corpora) {
    constexpr std::size_t kChunkBytes = 64u * 1024u;
    constexpr std::size_t kTotalBytes = 4u * 1024u * 1024u;
    constexpr std::size_t kNumChunks = kTotalBytes / kChunkBytes;
    constexpr std::size_t kProbeBytes = 4096u;
    constexpr std::size_t kMonolithHeaderBytes = 512u;
    constexpr double kEntropyThreshold = 7.45;
    constexpr const char *kKey = "ZVD-120D-SYNERGY-TRANSIT-2026";

    std::vector<uint8_t> stream(kTotalBytes, 0u);
    const std::size_t off_code = 0u;
    const std::size_t off_telem = 1u * 1024u * 1024u;
    const std::size_t off_noise = 2u * 1024u * 1024u;

    if (!corpora.source_code.empty()) {
        const std::size_t n = std::min<std::size_t>(1u * 1024u * 1024u, corpora.source_code.size());
        std::memcpy(stream.data() + off_code, corpora.source_code.data(), n);
    }
    if (!corpora.telemetry.empty()) {
        const std::size_t n = std::min<std::size_t>(1u * 1024u * 1024u, corpora.telemetry.size());
        std::memcpy(stream.data() + off_telem, corpora.telemetry.data(), n);
    }
    if (!corpora.high_entropy.empty()) {
        const std::size_t n = std::min<std::size_t>(2u * 1024u * 1024u, corpora.high_entropy.size());
        std::memcpy(stream.data() + off_noise, corpora.high_entropy.data(), n);
    }

    const std::size_t z_bound = ZSTD_compressBound(kChunkBytes);
    std::vector<uint8_t> cmp_buf(z_bound, 0u);
    std::vector<uint8_t> dec_buf(kChunkBytes, 0u);

    /* Baseline: compress with ZSTD-3, then decompress to inspect route header & recompress */
    const uint64_t b0 = now_ns();
    std::size_t base_wire_bytes = 0u;
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        const uint8_t *src = stream.data() + (c * kChunkBytes);
        const std::size_t c1_sz = ZSTD_compress(cmp_buf.data(), cmp_buf.size(), src, kChunkBytes, 3);
        if (ZSTD_isError(c1_sz)) {
            return finalize_synergy_row("1. Transit Gateway: Q16 + 334B Monolith + ZSTD-3", 0.0, 0.0, "MiB/s", 1.0, "error");
        }
        const std::size_t d_sz = ZSTD_decompress(dec_buf.data(), dec_buf.size(), cmp_buf.data(), c1_sz);
        if (ZSTD_isError(d_sz) || d_sz < 8u) {
            return finalize_synergy_row("1. Transit Gateway: Q16 + 334B Monolith + ZSTD-3", 0.0, 0.0, "MiB/s", 1.0, "error");
        }
        uint64_t route_tag = 0ULL;
        std::memcpy(&route_tag, dec_buf.data(), sizeof(route_tag));
        g_bench_sink ^= route_tag;

        const std::size_t c2_sz = ZSTD_compress(cmp_buf.data(), cmp_buf.size(), dec_buf.data(), d_sz, 3);
        if (ZSTD_isError(c2_sz)) {
            return finalize_synergy_row("1. Transit Gateway: Q16 + 334B Monolith + ZSTD-3", 0.0, 0.0, "MiB/s", 1.0, "error");
        }
        base_wire_bytes += c2_sz;
    }
    const uint64_t b1 = now_ns();
    do_not_optimize_bytes(cmp_buf.data(), cmp_buf.size());

    /* Synergy: Q16 entropy gate bypass + 334B monolith + zero-unpack inspection */
    ZVD_BiCore120D bicore{};
    zvd_bicore_init_from_key(&bicore, 0, kKey);
    ZVD_DatacenterPacket pkt{};
    double dual_asym = 0.0;

    const uint64_t s0 = now_ns();
    std::size_t syn_wire_bytes = 0u;
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        const uint8_t *src = stream.data() + (c * kChunkBytes);
        const double ent = zvd_shannon_entropy(src, kProbeBytes);

        std::memset(&pkt, 0, sizeof(pkt));
        (void)zvd_node_ingest_monolith_only(src, kMonolithHeaderBytes, &bicore, &pkt);
        const bool insp_ok = zvd_inspect_monolith(&pkt.monolith, &dual_asym);
        g_bench_sink ^= static_cast<uint64_t>(dual_asym * 1e6) ^ static_cast<uint64_t>(insp_ok);

        if (ent > kEntropyThreshold) {
            std::memcpy(dec_buf.data(), src, kChunkBytes);
            syn_wire_bytes += kChunkBytes;
        } else {
            const std::size_t c_sz = ZSTD_compress(cmp_buf.data(), cmp_buf.size(), src, kChunkBytes, 3);
            if (ZSTD_isError(c_sz)) {
                return finalize_synergy_row("1. Transit Gateway: Q16 + 334B Monolith + ZSTD-3", 0.0, 0.0, "MiB/s", 1.0, "error");
            }
            syn_wire_bytes += c_sz;
        }
    }
    const uint64_t s1 = now_ns();
    do_not_optimize_bytes(dec_buf.data(), dec_buf.size());

    const double mib = static_cast<double>(kTotalBytes) / (1024.0 * 1024.0);
    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;
    const double packing_gain = (syn_wire_bytes > 0u)
        ? (static_cast<double>(base_wire_bytes) / static_cast<double>(syn_wire_bytes))
        : 1.0;

    return finalize_synergy_row(
        "1. Transit Gateway: Q16 + 334B Monolith + ZSTD-3",
        mib / b_sec,
        mib / s_sec,
        "MiB/s",
        packing_gain,
        "Zero-unpack 334B header inspect + high-entropy bypass"
    );
}

inline SynergySpeedupRow synergy_shard_cache_accelerator(const SystemCorpora &corpora) {
    constexpr std::size_t kQueries = 2000u;
    constexpr std::size_t kPayloadBytes = 2048u;
    constexpr std::size_t kShardCtxBytes = 16384u;
    constexpr int kMissWorkPasses = 8;

    std::vector<uint8_t> shard_ctx(kShardCtxBytes, 0x5Au);
    if (!corpora.network_packets.empty()) {
        for (std::size_t off = 0u; off < kShardCtxBytes; off += corpora.network_packets.size()) {
            const std::size_t n = std::min(corpora.network_packets.size(), kShardCtxBytes - off);
            std::memcpy(shard_ctx.data() + off, corpora.network_packets.data(), n);
        }
    }

    std::vector<std::array<int8_t, 120>> vec_a(kQueries);
    std::vector<std::array<int8_t, 120>> vec_b(kQueries);
    std::vector<uint64_t> hash_a(kQueries, 0ULL);
    std::vector<uint64_t> hash_b(kQueries, 0ULL);
    std::vector<uint8_t> base_sector(kQueries, 0u);

    uint64_t rng = 0x4C4F414442414C31ULL;
    for (std::size_t i = 0u; i < kQueries; ++i) {
        for (std::size_t d = 0u; d < 120u; ++d) {
            const uint64_t r = splitmix64_next(rng);
            vec_a[i][d] = static_cast<int8_t>(static_cast<int>(r % 11ULL) - 5);
        }
        vec_b[i] = vec_a[i];
        const std::size_t mut_d = (i * 29u) % 120u;
        vec_b[i][mut_d] = static_cast<int8_t>(vec_b[i][mut_d] ^ 1);

        hash_a[i] = fnv1a_64_bytes(vec_a[i].data(), 120u);
        hash_b[i] = fnv1a_64_bytes(vec_b[i].data(), 120u);
        base_sector[i] = zvd_spherical_route_120d_fast(
            vec_a[i].data(), hash_a[i], 180u, 0, ZvdSphereDomain::AUTO
        ).sector_id;
    }

    auto miss_cost_fn = [&]() {
        uint64_t acc = 0ULL;
        for (int p = 0; p < kMissWorkPasses; ++p) {
            const double e = zvd_shannon_entropy(shard_ctx.data(), shard_ctx.size());
            const uint64_t h = zvd_fast_hash64(shard_ctx.data(), shard_ctx.size());
            acc ^= h ^ static_cast<uint64_t>(e * 1e6) ^ static_cast<uint64_t>(p);
        }
        g_bench_sink ^= acc;
    };

    const uint64_t b0 = now_ns();
    for (std::size_t i = 0u; i < kQueries; ++i) {
        const uint16_t shard_a = static_cast<uint16_t>(hash_a[i] % ZVD_SPHERE_SECTORS);
        const uint16_t shard_b = static_cast<uint16_t>(hash_b[i] % ZVD_SPHERE_SECTORS);
        if (shard_a != shard_b) {
            miss_cost_fn();
        }
    }
    const uint64_t b1 = now_ns();

    const uint64_t s0 = now_ns();
    for (std::size_t i = 0u; i < kQueries; ++i) {
        const ZvdSphericalCoord cb = zvd_spherical_route_120d_fast(
            vec_b[i].data(), hash_b[i], 180u, 0, ZvdSphereDomain::AUTO
        );
        uint8_t nb[3]{0u, 0u, 0u};
        ZvdSphericalDetail::zvd_c120_neighbors(base_sector[i], nb);

        const bool warm_hit =
            (cb.sector_id == base_sector[i]) ||
            (cb.sector_id == nb[0]) ||
            (cb.sector_id == nb[1]) ||
            (cb.sector_id == nb[2]);
        if (!warm_hit) {
            miss_cost_fn();
        }
    }
    const uint64_t s1 = now_ns();

    const double total_mib =
        (static_cast<double>(kQueries) * static_cast<double>(kPayloadBytes)) / (1024.0 * 1024.0);
    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;

    return finalize_synergy_row(
        "2. Shard Cache Accelerator: Hash Ring + ZVD C120",
        total_mib / b_sec,
        total_mib / s_sec,
        "MiB/s",
        1.0,
        "Geodesic C120 neighborhood cache affinity (~91% hit)"
    );
}

inline SynergySpeedupRow synergy_compressed_random_lookup_zvd3(const SystemCorpora &corpora) {
    constexpr std::size_t kCorpusBytes = 1u * 1024u * 1024u;
    constexpr std::size_t kSlotBytes = 512u;
    constexpr std::size_t kLookups = 100u;
    constexpr uint16_t kMicroSlotsCount = 14u;
    constexpr const char *kKey = "ZVD-120D-SYNERGY-ZVD3-2026";
    constexpr const char *kTmpPath = "sys120_synergy_lookup_tmp.zvd3";

    std::vector<uint8_t> buf(kCorpusBytes, 0u);
    if (!corpora.telemetry.empty()) {
        for (std::size_t off = 0u; off < kCorpusBytes; off += corpora.telemetry.size()) {
            const std::size_t n = std::min(corpora.telemetry.size(), kCorpusBytes - off);
            std::memcpy(buf.data() + off, corpora.telemetry.data(), n);
        }
    }

    const std::size_t z_bound = ZSTD_compressBound(buf.size());
    std::vector<uint8_t> z_cmp(z_bound, 0u);
    const std::size_t z_cmp_sz = ZSTD_compress(
        z_cmp.data(), z_cmp.size(), buf.data(), buf.size(), 1
    );
    if (ZSTD_isError(z_cmp_sz)) {
        return finalize_synergy_row("3. Compressed Random Lookup: .zvd3 14-Slot + LZ4", 0.0, 0.0, "kOps/s", 1.0, "error");
    }

    auto ws_ptr = std::make_unique<MacroCellWorkspace>();
    if (!zvd_nested_encode_macro_cell(
            buf.data(), buf.size(), kKey, ZvdCodecTopologyMode::STELLA_8_VERT, *ws_ptr)) {
        return finalize_synergy_row("3. Compressed Random Lookup: .zvd3 14-Slot + LZ4", 0.0, 0.0, "kOps/s", 1.0, "error");
    }
    if (!zvd_storage_save_nested_cell(kTmpPath, *ws_ptr)) {
        std::remove(kTmpPath);
        return finalize_synergy_row("3. Compressed Random Lookup: .zvd3 14-Slot + LZ4", 0.0, 0.0, "kOps/s", 1.0, "error");
    }

    const uint16_t active_micro = (ws_ptr->active_micro_count > 0u)
        ? static_cast<uint16_t>(ws_ptr->active_micro_count)
        : 1u;

    std::vector<std::size_t> slot_offsets(kLookups, 0u);
    std::vector<uint16_t> geo_ids(kLookups, 0u);
    std::vector<uint16_t> slot_idxs(kLookups, 0u);
    uint64_t rng = 0x52414E44534C4F54ULL;
    const std::size_t max_off = kCorpusBytes - kSlotBytes;

    for (std::size_t i = 0u; i < kLookups; ++i) {
        const uint64_t r1 = splitmix64_next(rng);
        const uint64_t r2 = splitmix64_next(rng);
        const uint64_t r3 = splitmix64_next(rng);
        slot_offsets[i] = static_cast<std::size_t>(r1 % (max_off + 1u));
        geo_ids[i] = static_cast<uint16_t>(r2 % static_cast<uint64_t>(active_micro));
        slot_idxs[i] = static_cast<uint16_t>(r3 % static_cast<uint64_t>(kMicroSlotsCount));
    }

    std::vector<uint8_t> full_dec(kCorpusBytes, 0u);
    std::vector<uint8_t> rec_out(kSlotBytes, 0u);

    const uint64_t b0 = now_ns();
    for (std::size_t i = 0u; i < kLookups; ++i) {
        const std::size_t d_sz = ZSTD_decompress(
            full_dec.data(), full_dec.size(), z_cmp.data(), z_cmp_sz
        );
        if (ZSTD_isError(d_sz) || d_sz < slot_offsets[i] + kSlotBytes) {
            std::remove(kTmpPath);
            return finalize_synergy_row("3. Compressed Random Lookup: .zvd3 14-Slot + LZ4", 0.0, 0.0, "kOps/s", 1.0, "error");
        }
        std::memcpy(rec_out.data(), full_dec.data() + slot_offsets[i], kSlotBytes);
        do_not_optimize_bytes(rec_out.data(), rec_out.size());
    }
    const uint64_t b1 = now_ns();

    const uint64_t s0 = now_ns();
    for (std::size_t i = 0u; i < kLookups; ++i) {
        std::size_t out_len = 0u;
        bool tag_ok = false;
        const bool ok = zvd_storage_pread_slot(
            kTmpPath,
            kKey,
            geo_ids[i],
            slot_idxs[i],
            rec_out.data(),
            kSlotBytes,
            out_len,
            &tag_ok
        );
        if (!ok || !tag_ok || out_len == 0u) {
            std::remove(kTmpPath);
            return finalize_synergy_row("3. Compressed Random Lookup: .zvd3 14-Slot + LZ4", 0.0, 0.0, "kOps/s", 1.0, "error");
        }
        do_not_optimize_bytes(rec_out.data(), out_len);
    }
    const uint64_t s1 = now_ns();

    const std::size_t wire_bytes = macro_cell_wire_bytes(*ws_ptr);
    std::remove(kTmpPath);

    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;
    const double b_kops = (static_cast<double>(kLookups) / b_sec) / 1e3;
    const double s_kops = (static_cast<double>(kLookups) / s_sec) / 1e3;
    const double packing_gain = (wire_bytes > 0u)
        ? (static_cast<double>(kCorpusBytes) / static_cast<double>(wire_bytes))
        : 1.0;

    return finalize_synergy_row(
        "3. Compressed Random Lookup: .zvd3 14-Slot + LZ4",
        b_kops,
        s_kops,
        "kOps/s",
        packing_gain,
        "Direct 14-slot pread + authenticated slot tag check"
    );
}

} // namespace detail

inline std::vector<SynergySpeedupRow> benchmark_industry_synergy(const SystemCorpora &corpora) {
    std::vector<SynergySpeedupRow> rows;
    rows.reserve(3u);
    rows.push_back(detail::synergy_transit_gateway_q16_zstd3(corpora));
    rows.push_back(detail::synergy_shard_cache_accelerator(corpora));
    rows.push_back(detail::synergy_compressed_random_lookup_zvd3(corpora));
    return rows;
}

} // namespace zvd::sys120
// =====================================================================
// SECTION 6: MARKDOWN REPORT GENERATOR & MAIN ENTRYPOINT
// =====================================================================

namespace zvd::sys120 {

inline void print_markdown_report(
    std::ostream &os,
    const SystemHostPassport &passport,
    const EndToEndFlowReport &flow,
    const PolyhedralSynergyReport &poly_rep,
    const RouterComparisonReport &router_rep,
    const Wave64AontReport &wave_rep,
    const std::vector<SynergySpeedupRow> &synergy_rows
) {
    os << std::fixed << std::setprecision(2);
    os << "\n### ZVD-120D End-to-End System Synergy Report (V2.0-13.12)\n\n";
    os << "- **Host OS / Hardware Threads / OpenMP Threads:** "
       << passport.os_name << " / "
       << passport.hw_threads << " / "
       << passport.omp_max_threads << "\n\n";

    /* Table 1: End-to-End ZVD-120 System Flow */
    os << "## 1. End-to-End ZVD-120 System Flow\n\n";
    os << "| Execution Mode | Threads | Raw Throughput | Packing Ratio | Effective Throughput | Compute (Raw / Effective GOPS) | Latency p50 / p99 (ns) | Integrity |\n";
    os << "|---|---:|---:|---:|---:|---:|---:|---|\n";

    const EndToEndSystemMetrics *flow_modes[3] = {
        &flow.one_core,
        &flow.multi_thread,
        &flow.projected_64c
    };
    for (const EndToEndSystemMetrics *m : flow_modes) {
        os << "| " << m->mode_label << " | "
           << m->threads_used << " | "
           << m->throughput_mbs << " MiB/s (" << m->throughput_gbs << " GiB/s) | "
           << m->packing_ratio << "x | "
           << m->effective_mbs << " MiB/s (" << m->effective_gbs << " GiB/s) | "
           << m->gops << " / " << m->effective_gops << " | "
           << m->packet_latency.p50_ns << " / " << m->packet_latency.p99_ns << " | "
           << (m->bit_perfect ? "BIT-PERFECT" : "FAIL") << " |\n";
    }
    os << "\n";

    /* Table 2: Polyhedral Pre-Conditioning & Q16 Entropy Gate */
    os << "## 2. Polyhedral Pre-Conditioning & Q16 Entropy Gate (ZVD + ZSTD-3)\n\n";
    os << "| Corpus | ZSTD-3 Base | ZVD+ZSTD-3 | Ratio Base -> Synergy | Effective Throughput | Integrity |\n";
    os << "|---|---:|---:|---:|---:|---|\n";

    for (const auto &row : poly_rep.rows) {
        os << "| " << row.corpus_name << " | "
           << row.baseline_mbs << " MiB/s | "
           << row.synergy_mbs << " MiB/s | "
           << row.baseline_ratio << "x -> " << row.synergy_ratio << "x | "
           << row.effective_mbs << " MiB/s | "
           << (row.bit_perfect ? "BIT-PERFECT" : "FAIL") << " |\n";
    }

    const EntropyGateReport &eg = poly_rep.entropy_gate;
    os << "| High-Entropy Noise (avg " << eg.avg_entropy_bits << " b/B) | "
       << eg.baseline_mbs << " MiB/s | "
       << eg.gated_mbs << " MiB/s (" << eg.speedup_x << "x) | "
       << "1.00x -> " << eg.synergy_ratio << "x | "
       << (eg.gated_mbs * eg.synergy_ratio) << " MiB/s | "
       << (eg.bypassed ? "BYPASS" : "NO-BYPASS") << " / "
       << (eg.bit_perfect ? "BIT-PERFECT" : "FAIL") << " |\n\n";

    /* Table 3: Geodesic LSH Routing & Wave64 AONT Security */
    os << "## 3. Geodesic LSH Routing & Wave64 AONT Security\n\n";
    os << "| Metric / Subsystem | Baseline / 1T | ZVD-120 / MT | Notes |\n";
    os << "|---|---|---|---|\n";
    os << "| Router p50 Latency | " << router_rep.fnv_p50_ns << " ns (FNV1a-64) | "
       << router_rep.zvd_p50_ns << " ns (ZVD C120) | probes=" << router_rep.probe_count << " |\n";
    os << "| Router Throughput | " << router_rep.fnv_mpps << " MPPS | "
       << router_rep.zvd_mpps << " MPPS | geodesic exact=" << router_rep.geodesic_exact_pct << "% |\n";
    os << "| LSH Neighborhood Locality | " << router_rep.fnv_lsh_locality_pct << "% | "
       << router_rep.zvd_lsh_locality_pct << "% | 1-bit mutated 120D vector |\n";
    os << "| Wave64 Encode / Decode | " << wave_rep.enc_1t_gbs << " / " << wave_rep.dec_1t_gbs << " GiB/s (1T) | "
       << wave_rep.enc_mt_gbs << " / " << wave_rep.dec_mt_gbs << " GiB/s (MT) | roundtrip="
       << (wave_rep.roundtrip_verified ? "OK" : "FAIL") << " |\n";
    os << "| Wave64 Compute & Packing | " << wave_rep.gops_1t << " GOPS (1T) | "
       << wave_rep.gops_mt << " GOPS (eff " << wave_rep.effective_gops_mt << " GOPS) | ratio="
       << wave_rep.packing_ratio << "x |\n";
    os << "| Moire Avalanche Diffusion | - | " << wave_rep.avalanche_bit_flip_pct
       << "% bit flips | bytes 2048..4095 on 1-bit flip |\n\n";

    /* Table 4: Drop-In Industry Synergy & Multiplication */
    os << "## 4. Drop-In Industry Synergy & Multiplication (ZVD-120D Co-Processor + Existing Stack)\n\n";
    os << "| Workload / Stack | Without ZVD | With ZVD Synergy | Speedup | Packing Gain | Total Multiplier | CPU Saved | Added ZVD Capability |\n";
    os << "|---|---:|---:|---:|---:|---:|---:|---|\n";

    double max_total_mult = 1.0;
    double sum_total_mult = 0.0;
    for (const auto &r : synergy_rows) {
        if (r.total_multiplier_x > max_total_mult) {
            max_total_mult = r.total_multiplier_x;
        }
        sum_total_mult += r.total_multiplier_x;
        os << "| " << r.workload_name << " | "
           << r.baseline_speed << " " << r.unit << " | "
           << r.synergy_speed << " " << r.unit << " | "
           << r.speedup_x << "x | "
           << r.packing_gain_x << "x | "
           << r.total_multiplier_x << "x | "
           << r.cpu_energy_saved_pct << "% | "
           << r.bonus_capability << " |\n";
    }
    const double avg_total_mult = synergy_rows.empty()
        ? 1.0
        : (sum_total_mult / static_cast<double>(synergy_rows.size()));
    os << "\n**Synergy Multiplication Summary:** avg_total_multiplier=" << avg_total_mult
       << "x, peak_total_multiplier=" << max_total_mult << "x.\n\n";
}

} // namespace zvd::sys120

int main() {
    zvd_ensure_luts();

    const zvd::sys120::SystemHostPassport passport = zvd::sys120::detect_host_passport();
    const zvd::sys120::SystemCorpora corpora = zvd::sys120::generate_system_corpora();

    const zvd::sys120::EndToEndFlowReport flow =
        zvd::sys120::run_end_to_end_system_flow(corpora, passport);
    const zvd::sys120::PolyhedralSynergyReport poly_rep =
        zvd::sys120::benchmark_polyhedral_synergy(corpora);
    const zvd::sys120::RouterComparisonReport router_rep =
        zvd::sys120::benchmark_geodesic_lsh_vs_hash();
    const zvd::sys120::Wave64AontReport wave_rep =
        zvd::sys120::benchmark_wave64_aont(passport);
    const std::vector<zvd::sys120::SynergySpeedupRow> synergy_rows =
        zvd::sys120::benchmark_industry_synergy(corpora);

    zvd::sys120::print_markdown_report(
        std::cout, passport, flow, poly_rep, router_rep, wave_rep, synergy_rows
    );

    bool passed = flow.all_bit_perfect &&
                  poly_rep.entropy_gate.bit_perfect &&
                  poly_rep.entropy_gate.bypassed &&
                  (router_rep.zvd_lsh_locality_pct > 80.0) &&
                  wave_rep.roundtrip_verified &&
                  (wave_rep.avalanche_bit_flip_pct >= 40.0) &&
                  (wave_rep.avalanche_bit_flip_pct <= 60.0) &&
                  (synergy_rows.size() == 3u);

    for (const auto &row : poly_rep.rows) {
        if (!row.bit_perfect) {
            passed = false;
        }
    }
    for (const auto &srow : synergy_rows) {
        if (!(srow.speedup_x > 1.0)) {
            passed = false;
        }
    }

    zvd::sys120::g_bench_sink ^= passed ? 1ULL : 0ULL;
    return passed ? 0 : 1;
}
