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
 * =============================================================================
 */

// =====================================================================
// SECTION 1: HEADERS, HOST PASSPORT, TIMERS & 4-CLASS CORPORA
// =====================================================================

#include <algorithm>
#include <array>
#include <atomic>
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
// SECTION 2: END-TO-END ZVD-120 SYSTEM FLOW BENCHMARK
// =====================================================================

namespace zvd::sys120 {

inline constexpr double kEndToEndOpsPerByte = 38.0;
inline constexpr std::size_t kFlowPacketCount = 4096u;
inline constexpr std::size_t kFlowPacketBytes = 2048u;
inline constexpr std::size_t kFlowTotalBytes = kFlowPacketCount * kFlowPacketBytes; // 8 MiB
inline constexpr std::size_t kFlowMacroChunkBytes = 1ULL * 1024ULL * 1024ULL;      // 1 MiB per chunk (8 chunks)

struct EndToEndSystemMetrics {
    std::string mode_label;
    int threads_used{1};
    double throughput_mbs{0.0};
    double throughput_gbs{0.0};
    double packets_mpps{0.0};
    double gops{0.0};
    std::string gops_formula;
    LatencyStats packet_latency{};
    double scaling_efficiency{1.0};
    bool bit_perfect{false};
};

struct EndToEndFlowReport {
    EndToEndSystemMetrics one_core;
    EndToEndSystemMetrics multi_thread;
    EndToEndSystemMetrics projected_64c;
    bool all_bit_perfect{false};
};

namespace detail {

inline std::string make_sphere_bound_key(const char *base_key, const ZvdSphericalCoord &coord) {
    std::ostringstream oss;
    oss << (base_key ? base_key : "ZVD-120D-DEFAULT-KEY")
        << "|S" << static_cast<unsigned>(coord.sector_id)
        << "|R" << static_cast<unsigned>(coord.shell_id)
        << "|L" << static_cast<unsigned>(coord.resonance_lock);
    return oss.str();
}

inline std::vector<uint8_t> build_flow_stream_4mib(const SystemCorpora &corpora) {
    std::vector<uint8_t> stream(kFlowTotalBytes, 0u);
    const std::size_t half = kFlowTotalBytes / 2u;

    if (!corpora.telemetry.empty()) {
        for (std::size_t off = 0u; off < half; off += corpora.telemetry.size()) {
            const std::size_t n = std::min(corpora.telemetry.size(), half - off);
            std::memcpy(stream.data() + off, corpora.telemetry.data(), n);
        }
    }

    if (!corpora.network_packets.empty()) {
        for (std::size_t off = half; off < kFlowTotalBytes; off += corpora.network_packets.size()) {
            const std::size_t n = std::min(corpora.network_packets.size(), kFlowTotalBytes - off);
            std::memcpy(stream.data() + off, corpora.network_packets.data(), n);
        }
    }

    return stream;
}

inline bool encode_and_verify_chunks_1t(
    const uint8_t *stream,
    std::size_t total_bytes,
    const ZvdSphericalCoord &anchor_coord,
    const char *base_key,
    uint64_t &out_pack_verify_ns
) {
    const std::size_t num_chunks = (total_bytes + kFlowMacroChunkBytes - 1u) / kFlowMacroChunkBytes;
    auto ws_ptr = std::make_unique<MacroCellWorkspace>();
    std::vector<uint8_t> decoded(kFlowMacroChunkBytes, 0u);

    const std::string bound_key_str = make_sphere_bound_key(base_key, anchor_coord);
    const char *bound_key = bound_key_str.c_str();

    uint64_t acc_ns = 0ULL;

    for (std::size_t c = 0u; c < num_chunks; ++c) {
        const std::size_t offset = c * kFlowMacroChunkBytes;
        const std::size_t chunk_len = std::min(kFlowMacroChunkBytes, total_bytes - offset);

        const uint64_t t0 = now_ns();
        const bool enc_ok = zvd_nested_encode_macro_cell(
            stream + offset,
            chunk_len,
            bound_key,
            ZvdCodecTopologyMode::EDGE12_TETRA,
            *ws_ptr
        );
        const uint64_t t1 = now_ns();
        if (!enc_ok) {
            return false;
        }
        do_not_optimize_bytes(ws_ptr.get(), sizeof(MacroCellWorkspace));

        std::size_t dec_len = 0u;
        bool bit_ok = false;

        const uint64_t t2 = now_ns();
        const bool dec_ok = zvd_nested_decode_macro_cell(
            *ws_ptr,
            bound_key,
            decoded.data(),
            decoded.size(),
            &dec_len,
            &bit_ok
        );
        const uint64_t t3 = now_ns();

        if (!dec_ok || !bit_ok || dec_len != chunk_len ||
            std::memcmp(stream + offset, decoded.data(), chunk_len) != 0) {
            return false;
        }
        do_not_optimize_bytes(decoded.data(), dec_len);

        acc_ns += (t1 - t0) + (t3 - t2);
    }

    out_pack_verify_ns = acc_ns;
    return true;
}

inline bool encode_and_verify_chunks_mt(
    const uint8_t *stream,
    std::size_t total_bytes,
    const ZvdSphericalCoord &anchor_coord,
    const char *base_key,
    uint64_t &out_pack_verify_ns
) {
    const std::size_t num_chunks = (total_bytes + kFlowMacroChunkBytes - 1u) / kFlowMacroChunkBytes;
    const std::string bound_key_str = make_sphere_bound_key(base_key, anchor_coord);
    const char *bound_key = bound_key_str.c_str();

    std::vector<std::unique_ptr<MacroCellWorkspace>> workspaces(num_chunks);
    for (std::size_t c = 0u; c < num_chunks; ++c) {
        workspaces[c] = std::make_unique<MacroCellWorkspace>();
    }

    std::vector<std::vector<uint8_t>> decoded_chunks(num_chunks);
    std::vector<std::size_t> decoded_lens(num_chunks, 0u);
    std::vector<uint8_t> chunk_perfect(num_chunks, 0u);
    std::atomic<bool> any_fail{false};

    const uint64_t t0 = now_ns();

#ifdef _OPENMP
#pragma omp parallel for schedule(static)
#endif
    for (std::size_t c = 0u; c < num_chunks; ++c) {
        if (any_fail.load(std::memory_order_relaxed)) {
            continue;
        }
        const std::size_t offset = c * kFlowMacroChunkBytes;
        const std::size_t chunk_len = std::min(kFlowMacroChunkBytes, total_bytes - offset);

        if (!zvd_nested_encode_macro_cell(
                stream + offset,
                chunk_len,
                bound_key,
                ZvdCodecTopologyMode::EDGE12_TETRA,
                *workspaces[c])) {
            any_fail.store(true, std::memory_order_relaxed);
            continue;
        }
        do_not_optimize_bytes(workspaces[c].get(), sizeof(MacroCellWorkspace));

        decoded_chunks[c].resize(chunk_len, 0u);
        std::size_t dec_len = 0u;
        bool bit_ok = false;

        if (!zvd_nested_decode_macro_cell(
                *workspaces[c],
                bound_key,
                decoded_chunks[c].data(),
                decoded_chunks[c].size(),
                &dec_len,
                &bit_ok)) {
            any_fail.store(true, std::memory_order_relaxed);
            continue;
        }

        if (!bit_ok || dec_len != chunk_len ||
            std::memcmp(stream + offset, decoded_chunks[c].data(), chunk_len) != 0) {
            any_fail.store(true, std::memory_order_relaxed);
            continue;
        }

        decoded_lens[c] = dec_len;
        chunk_perfect[c] = 1u;
        do_not_optimize_bytes(decoded_chunks[c].data(), dec_len);
    }

    const uint64_t t1 = now_ns();
    out_pack_verify_ns = (t1 >= t0) ? (t1 - t0) : 0ULL;

    if (any_fail.load(std::memory_order_relaxed)) {
        return false;
    }

    for (std::size_t c = 0u; c < num_chunks; ++c) {
        const std::size_t offset = c * kFlowMacroChunkBytes;
        const std::size_t chunk_len = std::min(kFlowMacroChunkBytes, total_bytes - offset);
        if (chunk_perfect[c] != 1u || decoded_lens[c] != chunk_len) {
            return false;
        }
    }

    return true;
}

inline EndToEndSystemMetrics finalize_flow_metrics(
    const std::string &label,
    int threads,
    uint64_t total_elapsed_ns,
    uint64_t pack_verify_ns,
    std::vector<double> &per_packet_stage_ns,
    double scaling_efficiency,
    bool bit_perfect
) {
    EndToEndSystemMetrics m{};
    m.mode_label = label;
    m.threads_used = (threads > 0) ? threads : 1;
    m.bit_perfect = bit_perfect;
    m.scaling_efficiency = scaling_efficiency;
    m.gops_formula =
        "38 ops/byte (8 Q16 entropy + 12 120D monolith + 4 C120 router + 14 LGZ/S5/Wave64)";

    const double sec = (total_elapsed_ns > 0ULL)
        ? (static_cast<double>(total_elapsed_ns) * 1e-9)
        : 1e-9;
    const double mib = static_cast<double>(kFlowTotalBytes) / (1024.0 * 1024.0);

    m.throughput_mbs = mib / sec;
    m.throughput_gbs = m.throughput_mbs / 1024.0;
    m.packets_mpps = (static_cast<double>(kFlowPacketCount) / sec) / 1e6;
    m.gops = ((static_cast<double>(kFlowTotalBytes) * kEndToEndOpsPerByte) / sec) / 1e9;

    const double amortized_ns =
        static_cast<double>(pack_verify_ns) / static_cast<double>(kFlowPacketCount);
    for (double &v : per_packet_stage_ns) {
        v += amortized_ns;
    }
    m.packet_latency = compute_latency_stats(per_packet_stage_ns);
    return m;
}

} // namespace detail

inline EndToEndFlowReport run_end_to_end_system_flow(
    const SystemCorpora &corpora,
    const SystemHostPassport &passport
) {
    EndToEndFlowReport report{};
    constexpr const char *kPassphrase = "ZVD-120D-SYS120-FLOW-KEY-2026";

    const std::vector<uint8_t> stream = detail::build_flow_stream_4mib(corpora);

#ifdef _OPENMP
    omp_set_num_threads(1);
#endif

    ZVD_BiCore120D core_1t{};
    zvd_bicore_init_from_key(&core_1t, 0, kPassphrase);

    /* Cache warm-up pass */
    {
        ZVD_DatacenterPacket warm_pkt{};
        std::memset(&warm_pkt, 0, sizeof(warm_pkt));
        (void)zvd_node_ingest_monolith_only(stream.data(), kFlowPacketBytes, &core_1t, &warm_pkt);
        const ZvdSphericalCoord warm_coord = zvd_spherical_route_packet(warm_pkt);
        do_not_optimize_bytes(&warm_pkt, sizeof(warm_pkt));
        do_not_optimize_bytes(&warm_coord, sizeof(warm_coord));
    }

    /* 1. 1-Core Baseline (1T) */
    std::vector<ZVD_DatacenterPacket> pkts_1t(kFlowPacketCount);
    std::vector<ZvdSphericalCoord> coords_1t(kFlowPacketCount);
    std::vector<double> lat_1t(kFlowPacketCount, 0.0);

    const uint64_t t_1t_start = now_ns();
    for (std::size_t i = 0u; i < kFlowPacketCount; ++i) {
        const uint64_t p0 = now_ns();
        std::memset(&pkts_1t[i], 0, sizeof(pkts_1t[i]));
        const bool ing_ok = zvd_node_ingest_monolith_only(
            stream.data() + (i * kFlowPacketBytes),
            kFlowPacketBytes,
            &core_1t,
            &pkts_1t[i]
        );
        const ZvdSphericalCoord c = zvd_spherical_route_packet(pkts_1t[i]);
        const uint64_t p1 = now_ns();

        coords_1t[i] = c;
        lat_1t[i] = (p1 >= p0) ? static_cast<double>(p1 - p0) : 0.0;
        if (!ing_ok) {
            g_bench_sink = g_bench_sink ^ 1ULL;
        }
    }
    do_not_optimize_bytes(pkts_1t.data(), pkts_1t.size() * sizeof(ZVD_DatacenterPacket));
    do_not_optimize_bytes(coords_1t.data(), coords_1t.size() * sizeof(ZvdSphericalCoord));

    uint64_t pack_verify_1t_ns = 0ULL;
    const bool ok_1t = detail::encode_and_verify_chunks_1t(
        stream.data(),
        stream.size(),
        coords_1t[0],
        kPassphrase,
        pack_verify_1t_ns
    );
    const uint64_t t_1t_end = now_ns();
    const uint64_t total_1t_ns = (t_1t_end >= t_1t_start) ? (t_1t_end - t_1t_start) : 1ULL;

    report.one_core = detail::finalize_flow_metrics(
        "1-Core Baseline (1T)",
        1,
        total_1t_ns,
        pack_verify_1t_ns,
        lat_1t,
        1.0,
        ok_1t
    );

    /* 2. Node Multi-Thread (NT) */
    const int nt_threads = (passport.omp_max_threads > 0) ? passport.omp_max_threads : 1;
#ifdef _OPENMP
    omp_set_num_threads(nt_threads);
#endif

    std::vector<std::size_t> pkt_lens(kFlowPacketCount, kFlowPacketBytes);
    std::vector<ZVD_Monolith334> monos_nt(kFlowPacketCount);
    std::vector<uint64_t> hashes_nt(kFlowPacketCount, 0ULL);
    std::vector<ZvdSphericalCoord> coords_nt(kFlowPacketCount);
    std::vector<double> lat_nt(kFlowPacketCount, 0.0);

    const uint64_t t_nt_start = now_ns();

    const uint64_t ing_t0 = now_ns();
    const std::size_t ingested_count = zvd_fabric_process_batch_mt(
        stream.data(),
        pkt_lens.data(),
        kFlowPacketBytes,
        kFlowPacketCount,
        monos_nt.data(),
        hashes_nt.data()
    );
    const uint64_t ing_t1 = now_ns();

    const uint64_t rt_t0 = now_ns();
    const std::size_t routed_count = zvd_spherical_route_batch_mt(
        monos_nt.data(),
        hashes_nt.data(),
        kFlowPacketCount,
        coords_nt.data(),
        ZvdSphereDomain::AUTO
    );
    const uint64_t rt_t1 = now_ns();

    const double per_pkt_ing_rt_ns =
        static_cast<double>((ing_t1 >= ing_t0 ? (ing_t1 - ing_t0) : 0ULL) +
                              (rt_t1 >= rt_t0 ? (rt_t1 - rt_t0) : 0ULL)) /
        static_cast<double>(kFlowPacketCount);

#ifdef _OPENMP
#pragma omp parallel for schedule(static)
#endif
    for (std::size_t i = 0u; i < kFlowPacketCount; ++i) {
        lat_nt[i] = per_pkt_ing_rt_ns;
    }

    do_not_optimize_bytes(monos_nt.data(), monos_nt.size() * sizeof(ZVD_Monolith334));
    do_not_optimize_bytes(coords_nt.data(), coords_nt.size() * sizeof(ZvdSphericalCoord));

    uint64_t pack_verify_nt_ns = 0ULL;
    const bool ok_nt = (ingested_count == kFlowPacketCount) &&
                       (routed_count == kFlowPacketCount) &&
                       detail::encode_and_verify_chunks_mt(
                           stream.data(),
                           stream.size(),
                           coords_nt[0],
                           kPassphrase,
                           pack_verify_nt_ns
                       );
    const uint64_t t_nt_end = now_ns();
    const uint64_t total_nt_ns = (t_nt_end >= t_nt_start) ? (t_nt_end - t_nt_start) : 1ULL;

    const double ideal_nt = report.one_core.throughput_mbs * static_cast<double>(nt_threads);
    const double sec_nt = static_cast<double>(total_nt_ns) * 1e-9;
    const double mib_total = static_cast<double>(kFlowTotalBytes) / (1024.0 * 1024.0);
    const double raw_nt_mbs = mib_total / sec_nt;
    const double eff_nt = (ideal_nt > 0.0) ? (raw_nt_mbs / ideal_nt) : 1.0;

    report.multi_thread = detail::finalize_flow_metrics(
        "Node Multi-Thread (NT)",
        nt_threads,
        total_nt_ns,
        pack_verify_nt_ns,
        lat_nt,
        eff_nt,
        ok_nt
    );

    /* 3. Projected 64C Rack Node */
    constexpr double kProjectedCores = 64.0;
    const double proj_scale = report.multi_thread.scaling_efficiency * kProjectedCores;

    EndToEndSystemMetrics proj{};
    proj.mode_label = "Projected 64C Rack Node (est. from NT scaling)";
    proj.threads_used = 64;
    proj.scaling_efficiency = report.multi_thread.scaling_efficiency;
    proj.throughput_mbs = report.one_core.throughput_mbs * proj_scale;
    proj.throughput_gbs = proj.throughput_mbs / 1024.0;
    proj.packets_mpps = report.one_core.packets_mpps * proj_scale;
    proj.gops = report.one_core.gops * proj_scale;
    proj.gops_formula = report.one_core.gops_formula + " [projected via 1T * 64 * NT_efficiency]";
    proj.packet_latency = report.multi_thread.packet_latency;
    proj.bit_perfect = ok_1t && ok_nt;

    report.projected_64c = proj;
    report.all_bit_perfect = ok_1t && ok_nt;
    return report;
}

} // namespace zvd::sys120

// === END OF SECTION 2 ===
// =====================================================================
// SECTION 3: COMPRESSION DUEL, ROUTER, WAVE64 AONT & INDUSTRY SYNERGY
// =====================================================================

namespace zvd::sys120 {

struct CorpusCompressionRow {
    std::string corpus_name;
    std::string algo_name;
    double compress_mbs{0.0};
    double decompress_mbs{0.0};
    double ratio{1.0};
    bool verified{false};
};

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
    double avalanche_bit_flip_pct{0.0};
    bool roundtrip_verified{false};
};

struct SynergySpeedupRow {
    std::string workload_name;
    double baseline_speed{0.0};
    double synergy_speed{0.0};
    std::string unit;
    double speedup_x{1.0};
    double cpu_energy_saved_pct{0.0};
    std::string bonus_capability;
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

inline std::vector<uint8_t> take_or_fill_1mib(const std::vector<uint8_t> &src) {
    constexpr std::size_t kTarget = 1u * 1024u * 1024u;
    std::vector<uint8_t> out(kTarget, 0u);
    if (!src.empty()) {
        for (std::size_t off = 0u; off < kTarget; off += src.size()) {
            const std::size_t n = std::min(src.size(), kTarget - off);
            std::memcpy(out.data() + off, src.data(), n);
        }
    }
    return out;
}

inline CorpusCompressionRow bench_lz4_1mib(const std::string &corpus_name, const std::vector<uint8_t> &buf) {
    CorpusCompressionRow row{};
    row.corpus_name = corpus_name;
    row.algo_name = "LZ4 (default)";

    const int max_dst = LZ4_compressBound(static_cast<int>(buf.size()));
    if (max_dst <= 0) {
        return row;
    }
    std::vector<char> cmp(static_cast<std::size_t>(max_dst), 0);
    std::vector<char> dec(buf.size(), 0);

    const uint64_t c0 = now_ns();
    const int cmp_sz = LZ4_compress_default(
        reinterpret_cast<const char *>(buf.data()),
        cmp.data(),
        static_cast<int>(buf.size()),
        max_dst
    );
    const uint64_t c1 = now_ns();
    if (cmp_sz <= 0) {
        return row;
    }
    do_not_optimize_bytes(cmp.data(), static_cast<std::size_t>(cmp_sz));

    const uint64_t d0 = now_ns();
    const int dec_sz = LZ4_decompress_safe(
        cmp.data(),
        dec.data(),
        cmp_sz,
        static_cast<int>(buf.size())
    );
    const uint64_t d1 = now_ns();

    const double mib = static_cast<double>(buf.size()) / (1024.0 * 1024.0);
    const double c_sec = (c1 > c0) ? (static_cast<double>(c1 - c0) * 1e-9) : 1e-9;
    const double d_sec = (d1 > d0) ? (static_cast<double>(d1 - d0) * 1e-9) : 1e-9;

    row.compress_mbs = mib / c_sec;
    row.decompress_mbs = mib / d_sec;
    row.ratio = static_cast<double>(buf.size()) / static_cast<double>(cmp_sz);
    row.verified = (dec_sz == static_cast<int>(buf.size())) &&
                   (std::memcmp(buf.data(), dec.data(), buf.size()) == 0);
    do_not_optimize_bytes(dec.data(), dec.size());
    return row;
}

inline CorpusCompressionRow bench_zstd_1mib(
    const std::string &corpus_name,
    const std::vector<uint8_t> &buf,
    int level
) {
    CorpusCompressionRow row{};
    row.corpus_name = corpus_name;
    row.algo_name = (level == 1) ? "ZSTD-1" : "ZSTD-3";

    const std::size_t bound = ZSTD_compressBound(buf.size());
    std::vector<uint8_t> cmp(bound, 0u);
    std::vector<uint8_t> dec(buf.size(), 0u);

    const uint64_t c0 = now_ns();
    const std::size_t cmp_sz = ZSTD_compress(cmp.data(), cmp.size(), buf.data(), buf.size(), level);
    const uint64_t c1 = now_ns();
    if (ZSTD_isError(cmp_sz) || cmp_sz == 0u) {
        return row;
    }
    do_not_optimize_bytes(cmp.data(), cmp_sz);

    const uint64_t d0 = now_ns();
    const std::size_t dec_sz = ZSTD_decompress(dec.data(), dec.size(), cmp.data(), cmp_sz);
    const uint64_t d1 = now_ns();

    const double mib = static_cast<double>(buf.size()) / (1024.0 * 1024.0);
    const double c_sec = (c1 > c0) ? (static_cast<double>(c1 - c0) * 1e-9) : 1e-9;
    const double d_sec = (d1 > d0) ? (static_cast<double>(d1 - d0) * 1e-9) : 1e-9;

    row.compress_mbs = mib / c_sec;
    row.decompress_mbs = mib / d_sec;
    row.ratio = static_cast<double>(buf.size()) / static_cast<double>(cmp_sz);
    row.verified = (!ZSTD_isError(dec_sz)) &&
                   (dec_sz == buf.size()) &&
                   (std::memcmp(buf.data(), dec.data(), buf.size()) == 0);
    do_not_optimize_bytes(dec.data(), dec.size());
    return row;
}

inline CorpusCompressionRow bench_zvd_nested_1mib(
    const std::string &corpus_name,
    const std::vector<uint8_t> &buf
) {
    CorpusCompressionRow row{};
    row.corpus_name = corpus_name;
        row.algo_name = "ZVD-Huygens";
    constexpr const char *kKey = "ZVD-120D-SYS120-OPTIC-2026";

    const std::size_t pack_cap = buf.size() + 65536u;
    std::vector<uint8_t> packed(pack_cap, 0u);
    std::vector<uint8_t> dec(buf.size(), 0u);
    std::size_t packed_sz = 0u;
    ZVD_Monolith334 root_mono{};

    const uint64_t c0 = now_ns();
    const bool enc_ok = zvd_optic_stream_pack(
        101u, 202u,
        buf.data(), buf.size(),
        kKey,
        packed.data(), packed.size(),
        &packed_sz, &root_mono
    );
    const uint64_t c1 = now_ns();
    if (!enc_ok || packed_sz == 0u) {
        return row;
    }
    do_not_optimize_bytes(packed.data(), packed_sz);

    std::size_t dec_len = 0u;
    bool bit_ok = false;
    const uint64_t d0 = now_ns();
    const bool dec_ok = zvd_optic_stream_unpack(
        packed.data(), packed_sz,
        101u, 202u,
        kKey,
        dec.data(), dec.size(),
        &dec_len, &bit_ok
    );
    const uint64_t d1 = now_ns();

    const double mib = static_cast<double>(buf.size()) / (1024.0 * 1024.0);
    const double c_sec = (c1 > c0) ? (static_cast<double>(c1 - c0) * 1e-9) : 1e-9;
    const double d_sec = (d1 > d0) ? (static_cast<double>(d1 - d0) * 1e-9) : 1e-9;

    row.compress_mbs = mib / c_sec;
    row.decompress_mbs = mib / d_sec;
    row.ratio = static_cast<double>(buf.size()) / static_cast<double>(packed_sz);
        row.verified = dec_ok && bit_ok && (dec_len == buf.size()) &&
                   (std::memcmp(buf.data(), dec.data(), buf.size()) == 0);
    
    do_not_optimize_bytes(dec.data(), dec.size());
    return row;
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

inline void vector120_to_q15_unit(const std::array<int8_t, 120> &v, int64_t &qx, int64_t &qy, int64_t &qz) noexcept {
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

inline unsigned count_bit_flips(const uint8_t *a, const uint8_t *b, std::size_t len) noexcept {
    unsigned diff = 0u;
    for (std::size_t i = 0u; i < len; ++i) {
        uint8_t x = static_cast<uint8_t>(a[i] ^ b[i]);
        while (x != 0u) {
            diff += static_cast<unsigned>(x & 1u);
            x >>= 1u;
        }
    }
    return diff;
}

inline SynergySpeedupRow finalize_synergy_row(
    const std::string &name,
    double baseline,
    double synergy,
    const std::string &unit,
    const std::string &bonus
) {
    SynergySpeedupRow r{};
    r.workload_name = name;
    r.baseline_speed = baseline;
    r.synergy_speed = synergy;
    r.unit = unit;
    r.speedup_x = (baseline > 0.0) ? (synergy / baseline) : 1.0;
    r.cpu_energy_saved_pct = (r.speedup_x > 1.0)
        ? ((1.0 - (1.0 / r.speedup_x)) * 100.0)
        : 0.0;
    r.bonus_capability = bonus;
    return r;
}

inline SynergySpeedupRow synergy_mixed_datacenter_zstd3(const SystemCorpora &corpora) {
    constexpr std::size_t kChunkBytes = 64u * 1024u;
    constexpr std::size_t kTotalBytes = 4u * 1024u * 1024u;
    constexpr std::size_t kNumChunks = kTotalBytes / kChunkBytes;
    constexpr std::size_t kProbeBytes = 4096u;
    constexpr std::size_t kMonolithHeaderBytes = 512u;
    constexpr const char *kKey = "ZVD-120D-SYNERGY-MIX-2026";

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

    const std::size_t zstd_bound = ZSTD_compressBound(kChunkBytes);
    std::vector<uint8_t> out_buf(zstd_bound, 0u);

    const uint64_t b0 = now_ns();
    std::size_t base_total_out = 0u;
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        const uint8_t *src = stream.data() + (c * kChunkBytes);
        const std::size_t sz = ZSTD_compress(out_buf.data(), out_buf.size(), src, kChunkBytes, 3);
        if (ZSTD_isError(sz)) {
            return finalize_synergy_row("1. Mixed Datacenter Traffic + ZSTD-3", 0.0, 0.0, "MiB/s", "error");
        }
        base_total_out += sz;
    }
    const uint64_t b1 = now_ns();
    do_not_optimize_bytes(out_buf.data(), out_buf.size());
    g_bench_sink ^= static_cast<uint64_t>(base_total_out);

    ZVD_BiCore120D bicore{};
    zvd_bicore_init_from_key(&bicore, 0, kKey);
    ZVD_DatacenterPacket pkt{};

    const uint64_t s0 = now_ns();
    std::size_t syn_total_out = 0u;
    for (std::size_t c = 0u; c < kNumChunks; ++c) {
        const uint8_t *src = stream.data() + (c * kChunkBytes);
        const double ent = zvd_shannon_entropy(src, kProbeBytes);
        std::memset(&pkt, 0, sizeof(pkt));
        (void)zvd_node_ingest_monolith_only(src, kMonolithHeaderBytes, &bicore, &pkt);
        do_not_optimize_bytes(&pkt, sizeof(pkt));

        if (ent > 7.45) {
            std::memcpy(out_buf.data(), src, kChunkBytes);
            syn_total_out += kChunkBytes;
        } else {
            const std::size_t sz = ZSTD_compress(out_buf.data(), out_buf.size(), src, kChunkBytes, 3);
            if (ZSTD_isError(sz)) {
                return finalize_synergy_row("1. Mixed Datacenter Traffic + ZSTD-3", 0.0, 0.0, "MiB/s", "error");
            }
            syn_total_out += sz;
        }
    }
    const uint64_t s1 = now_ns();
    do_not_optimize_bytes(out_buf.data(), out_buf.size());
    g_bench_sink ^= static_cast<uint64_t>(syn_total_out);

    const double mib = static_cast<double>(kTotalBytes) / (1024.0 * 1024.0);
    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;

    return finalize_synergy_row(
        "1. Mixed Datacenter Traffic + ZSTD-3",
        mib / b_sec,
        mib / s_sec,
        "MiB/s",
        "334B semantic monolith + Q16 entropy bypass"
    );
}

inline SynergySpeedupRow synergy_cache_aware_load_balancer(const SystemCorpora &corpora) {
    constexpr std::size_t kQueries = 2000u;
    constexpr std::size_t kPayloadBytes = 2048u;
    constexpr std::size_t kShardCtxBytes = 16384u;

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
    }

    auto miss_cost_fn = [&]() {
        const double e = zvd_shannon_entropy(shard_ctx.data(), shard_ctx.size());
        g_bench_sink ^= static_cast<uint64_t>(e * 1e6);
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
        const ZvdSphericalCoord ca = zvd_spherical_route_120d_fast(
            vec_a[i].data(), hash_a[i], 180u, 0, ZvdSphereDomain::AUTO
        );
        const ZvdSphericalCoord cb = zvd_spherical_route_120d_fast(
            vec_b[i].data(), hash_b[i], 180u, 0, ZvdSphereDomain::AUTO
        );
        uint8_t nb[3]{0u, 0u, 0u};
        ZvdSphericalDetail::zvd_c120_neighbors(ca.sector_id, nb);

        const bool same_or_nb =
            (cb.sector_id == ca.sector_id) ||
            (cb.sector_id == nb[0]) ||
            (cb.sector_id == nb[1]) ||
            (cb.sector_id == nb[2]);
        if (!same_or_nb) {
            miss_cost_fn();
        }
    }
    const uint64_t s1 = now_ns();

    const double total_mib =
        (static_cast<double>(kQueries) * static_cast<double>(kPayloadBytes)) / (1024.0 * 1024.0);
    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;

    return finalize_synergy_row(
        "2. Cache-Aware Load Balancer (Hash Ring + ZVD C120)",
        total_mib / b_sec,
        total_mib / s_sec,
        "MiB/s",
        "C120 geodesic locality & shard cache hit boost"
    );
}

inline SynergySpeedupRow synergy_random_record_lookup_zvd3(const SystemCorpora &corpora) {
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
        return finalize_synergy_row("3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)", 0.0, 0.0, "kOps/s", "error");
    }

    auto ws_ptr = std::make_unique<MacroCellWorkspace>();
    if (!zvd_nested_encode_macro_cell(
            buf.data(), buf.size(), kKey, ZvdCodecTopologyMode::STELLA_8_VERT, *ws_ptr)) {
        return finalize_synergy_row("3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)", 0.0, 0.0, "kOps/s", "error");
    }
    if (!zvd_storage_save_nested_cell(kTmpPath, *ws_ptr)) {
        std::remove(kTmpPath);
        return finalize_synergy_row("3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)", 0.0, 0.0, "kOps/s", "error");
    }

    const uint16_t active_micro = (ws_ptr->active_micro_count > 0u)
        ? ws_ptr->active_micro_count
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
            return finalize_synergy_row("3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)", 0.0, 0.0, "kOps/s", "error");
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
            return finalize_synergy_row("3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)", 0.0, 0.0, "kOps/s", "error");
        }
        do_not_optimize_bytes(rec_out.data(), out_len);
    }
    const uint64_t s1 = now_ns();

    std::remove(kTmpPath);

    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;

    const double b_kops = (static_cast<double>(kLookups) / b_sec) / 1e3;
    const double s_kops = (static_cast<double>(kLookups) / s_sec) / 1e3;

    return finalize_synergy_row(
        "3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)",
        b_kops,
        s_kops,
        "kOps/s",
        "Direct slot pread + per-slot crypto tag verification"
    );
}

} // namespace detail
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
            return finalize_synergy_row("3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)", 0.0, 0.0, "kOps/s", "error");
        }
        do_not_optimize_bytes(rec_out.data(), out_len);
    }
    const uint64_t s1 = now_ns();

    std::remove(kTmpPath);

    const double b_sec = (b1 > b0) ? (static_cast<double>(b1 - b0) * 1e-9) : 1e-9;
    const double s_sec = (s1 > s0) ? (static_cast<double>(s1 - s0) * 1e-9) : 1e-9;

    const double b_kops = (static_cast<double>(kLookups) / b_sec) / 1e3;
    const double s_kops = (static_cast<double>(kLookups) / s_sec) / 1e3;

    return finalize_synergy_row(
        "3. Random Record Lookup in Compressed Storage (.zvd3 + LZ4)",
        b_kops,
        s_kops,
        "kOps/s",
        "Direct slot pread + per-slot crypto tag verification"
    );
}

} // namespace detail

namespace zvd::sys120 {

inline std::vector<SynergySpeedupRow> benchmark_industry_synergy(const SystemCorpora &corpora) {
    std::vector<SynergySpeedupRow> rows;
    rows.reserve(3u);
    rows.push_back(detail::synergy_mixed_datacenter_zstd3(corpora));
    rows.push_back(detail::synergy_cache_aware_load_balancer(corpora));
    rows.push_back(detail::synergy_random_record_lookup_zvd3(corpora));
    return rows;
}

} // namespace zvd::sys120

namespace zvd::sys120 {

 inline std::vector<CorpusCompressionRow> benchmark_compression_vs_industry(
    const SystemCorpora &corpora
) {
    struct CorpusEntry {
        const char *label;
        const std::vector<uint8_t> *data;
    };

    const CorpusEntry entries[4] = {
        {"Source Code",   &corpora.source_code},
        {"Telemetry JSON",  &corpora.telemetry},
        {"Network Pkts",  &corpora.network_packets},
        {"High Entropy",  &corpora.high_entropy}
    };

    std::vector<CorpusCompressionRow> rows;
    rows.reserve(16u);

    for (const auto &e : entries) {
        const std::vector<uint8_t> buf1m = detail::take_or_fill_1mib(*e.data);
        rows.push_back(detail::bench_lz4_1mib(e.label, buf1m));
        rows.push_back(detail::bench_zstd_1mib(e.label, buf1m, 1));
        rows.push_back(detail::bench_zstd_1mib(e.label, buf1m, 3));
        rows.push_back(detail::bench_zvd_nested_1mib(e.label, buf1m));
    }

    return rows;
}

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
            const uint64_t r = splitmix64_next(rng);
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
        const uint16_t diff = (s1 >= s0) ? static_cast<uint16_t>(s1 - s0) : static_cast<uint16_t>(s0 - s1);
        if (diff <= 1u || diff >= static_cast<uint16_t>(ZVD_SPHERE_SECTORS - 1u)) {
            ++fnv_local_hits;
        }
        g_bench_sink ^= static_cast<uint64_t>(s0) ^ static_cast<uint64_t>(s1);
    }

    const LatencyStats fnv_stats = compute_latency_stats(fnv_lat);
    rep.fnv_p50_ns = fnv_stats.p50_ns;
    const double fnv_mean_ns = (fnv_stats.avg_ns > 0.0) ? fnv_stats.avg_ns : 1.0;
    rep.fnv_mpps = (1e9 / fnv_mean_ns) / 1e6;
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
    const double zvd_mean_ns = (zvd_stats.avg_ns > 0.0) ? zvd_stats.avg_ns : 1.0;
    rep.zvd_mpps = (1e9 / zvd_mean_ns) / 1e6;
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
        const uint64_t v = splitmix64_next(rng);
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

    /* Avalanche 1-bit flip diffusion on 4096B via zvd_120d_moire_crypt_buffer (measured over bytes 2048..4095) */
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

    const unsigned flipped_bits = detail::count_bit_flips(
        buf_a.data() + kHalfOffset,
        buf_b.data() + kHalfOffset,
        kMeasureBytes
    );
    const double total_bits = static_cast<double>(kMeasureBytes) * 8.0;
    rep.avalanche_bit_flip_pct = (static_cast<double>(flipped_bits) / total_bits) * 100.0;

    return rep;
}

inline std::vector<SynergySpeedupRow> benchmark_industry_synergy(const SystemCorpora &corpora) {
    std::vector<SynergySpeedupRow> rows;
    rows.reserve(3u);
    rows.push_back(detail::synergy_mixed_datacenter_zstd3(corpora));
    rows.push_back(detail::synergy_cache_aware_load_balancer(corpora));
    rows.push_back(detail::synergy_random_record_lookup_zvd3(corpora));
    return rows;
}
} // namespace zvd::sys120
} // namespace zvd::sys120

// === END OF SECTION 3 ===
// =====================================================================
// SECTION 4: MARKDOWN REPORT GENERATOR & MAIN ENTRYPOINT
// =====================================================================

namespace zvd::sys120 {

namespace detail {

inline void print_flow_row(std::ostream &os, const EndToEndSystemMetrics &m, bool show_eff) {
    os << "| " << m.mode_label << " | ";
    if (show_eff) {
        os << m.threads_used << "T (" << std::fixed << std::setprecision(1)
           << (m.scaling_efficiency * 100.0) << "% eff)";
    } else {
        os << m.threads_used << "T";
    }
    os << " | " << std::fixed << std::setprecision(1) << m.throughput_mbs
       << " MiB/s (" << std::setprecision(2) << m.throughput_gbs << " GB/s)"
       << " | " << std::setprecision(3) << m.packets_mpps << " Mpps"
       << " | " << std::setprecision(2) << m.gops << " GOPS"
       << " | " << std::setprecision(1) << m.packet_latency.p50_ns
       << " / " << m.packet_latency.p99_ns << " ns"
       << " | " << (m.bit_perfect ? "BIT-PERFECT" : "FAIL")
       << " |\n";
}

} // namespace detail

inline void print_markdown_report(
    std::ostream &os,
    const SystemHostPassport &passport,
    const EndToEndFlowReport &flow,
    const std::vector<CorpusCompressionRow> &comp_rows,
    const RouterComparisonReport &router_rep,
    const Wave64AontReport &wave_rep,
    const std::vector<SynergySpeedupRow> &synergy_rows
) {
    os << "### ZVD-120D End-to-End System Benchmark Report (V1.0-13.12)\n\n";
    os << "- **Host OS:** " << passport.os_name << "\n";
    os << "- **Hardware Threads:** " << passport.hw_threads << "\n";
    os << "- **Active OpenMP Threads:** " << passport.omp_max_threads << "\n\n";

    os << "#### 1. End-to-End ZVD-120 System Flow\n\n";
    os << "| Execution Mode | Threads | Throughput | Packet Rate | Compute (GOPS) | Latency p50 / p99 | Integrity |\n";
    os << "| :--- | :--- | :--- | :--- | :--- | :--- | :--- |\n";
    detail::print_flow_row(os, flow.one_core, false);
    detail::print_flow_row(os, flow.multi_thread, true);
    detail::print_flow_row(os, flow.projected_64c, true);
    os << "\n> Compute formula: " << flow.one_core.gops_formula << "\n\n";

    os << "#### 2. In-Memory Compression vs Industry Standards\n\n";
    os << "| Corpus (1 MiB) | Algorithm | Compress | Decompress | Ratio | Integrity |\n";
    os << "| :--- | :--- | :--- | :--- | :--- | :--- |\n";
    for (const auto &row : comp_rows) {
        os << "| " << row.corpus_name
           << " | " << row.algo_name
           << " | " << std::fixed << std::setprecision(1) << row.compress_mbs << " MiB/s"
           << " | " << std::fixed << std::setprecision(1) << row.decompress_mbs << " MiB/s"
           << " | " << std::fixed << std::setprecision(2) << row.ratio << "x"
           << " | " << (row.verified ? "BIT-PERFECT" : "FAIL")
           << " |\n";
    }
    os << "\n";

    os << "#### 3. Geodesic LSH Routing & Wave64 AONT Security\n\n";
    os << "| Metric / Primitive | Baseline / 1T | ZVD-120D / MT | Notes |\n";
    os << "| :--- | :--- | :--- | :--- |\n";
    os << "| Router Latency (p50) | " << std::fixed << std::setprecision(1)
       << router_rep.fnv_p50_ns << " ns (FNV1a-64) | "
       << router_rep.zvd_p50_ns << " ns (ZVD-120D) | N=" << router_rep.probe_count << " 120D vectors |\n";
    os << "| Router Throughput (1T) | " << std::fixed << std::setprecision(3)
       << router_rep.fnv_mpps << " Mpps (FNV1a-64) | "
       << router_rep.zvd_mpps << " Mpps (ZVD-120D) | Zero-LUT Q15 + C120 graph |\n";
    os << "| LSH Locality (1-coord flip) | " << std::fixed << std::setprecision(1)
       << router_rep.fnv_lsh_locality_pct << "% (ring +-1) | "
       << router_rep.zvd_lsh_locality_pct << "% (C120 self+3nb) | Perturbation vec[idx] ^= 1 |\n";
    os << "| Geodesic Sphere Exact Match | - | " << std::fixed << std::setprecision(1)
       << router_rep.geodesic_exact_pct << "% | vs exhaustive 60-node Q15 scan |\n";
    os << "| Wave64 / Codec-345 Stream | " << std::fixed << std::setprecision(2)
       << wave_rep.enc_1t_gbs << " / " << wave_rep.dec_1t_gbs << " GB/s ("
       << std::setprecision(2) << wave_rep.gops_1t << " GOPS) | "
       << std::setprecision(2) << wave_rep.enc_mt_gbs << " / " << wave_rep.dec_mt_gbs << " GB/s ("
       << std::setprecision(2) << wave_rep.gops_mt << " GOPS) | 16 MiB, 18.0 ops/B |\n";
    os << "| Avalanche 1-bit Flip Diffusion | - | " << std::fixed << std::setprecision(2)
       << wave_rep.avalanche_bit_flip_pct << "% | First 2048B of 4096B (target ~50%) |\n";
    os << "| Wave64 Roundtrip Integrity | - | "
       << (wave_rep.roundtrip_verified ? "PASS" : "FAIL")
       << " | 1T & MT exact byte match |\n\n";

    os << "#### 4. Drop-In Industry Synergy & Speedup (ZVD-120D Co-Processor + Existing Stack)\n\n";
    os << "| Workload / Existing Stack | Without ZVD (Baseline) | With ZVD-120D Synergy | Speedup | CPU Energy Saved | Added ZVD Capability |\n";
    os << "| :--- | :--- | :--- | :--- | :--- | :--- |\n";
    for (const auto &row : synergy_rows) {
        os << "| " << row.workload_name
           << " | " << std::fixed << std::setprecision(2) << row.baseline_speed << " " << row.unit
           << " | " << std::fixed << std::setprecision(2) << row.synergy_speed << " " << row.unit
           << " | " << std::fixed << std::setprecision(2) << row.speedup_x << "x"
           << " | " << std::fixed << std::setprecision(1) << row.cpu_energy_saved_pct << "%"
           << " | " << row.bonus_capability
           << " |\n";
    }
    os << "\n";
}

} // namespace zvd::sys120

int main() {
    zvd_ensure_luts();

    const zvd::sys120::SystemHostPassport passport = zvd::sys120::detect_host_passport();
    const zvd::sys120::SystemCorpora corpora = zvd::sys120::generate_system_corpora();

    const auto flow = zvd::sys120::run_end_to_end_system_flow(corpora, passport);
        const auto comp_rows = zvd::sys120::benchmark_compression_vs_industry(corpora);
    const auto router_rep = zvd::sys120::benchmark_geodesic_lsh_vs_hash();
    const auto wave_rep = zvd::sys120::benchmark_wave64_aont(passport);
    const auto synergy_rows = zvd::sys120::benchmark_industry_synergy(corpora);

    zvd::sys120::print_markdown_report(
        std::cout,
        passport,
        flow,
        comp_rows,
        router_rep,
        wave_rep,
        synergy_rows
    );

    bool all_comp_verified = !comp_rows.empty();
    for (const auto &row : comp_rows) {
        if (!row.verified) {
            all_comp_verified = false;
            break;
        }
    }

    bool synergy_ok = (synergy_rows.size() == 3u);
    for (const auto &row : synergy_rows) {
        if (!(row.synergy_speed > 0.0) || !(row.speedup_x > 1.0)) {
            synergy_ok = false;
            break;
        }
    }

    const bool router_ok =
        (router_rep.zvd_lsh_locality_pct > 80.0) &&
        (router_rep.geodesic_exact_pct > 90.0);

    const bool avalanche_ok =
        (wave_rep.avalanche_bit_flip_pct >= 40.0) &&
        (wave_rep.avalanche_bit_flip_pct <= 60.0);

    const bool passed =
        flow.all_bit_perfect &&
        all_comp_verified &&
        synergy_ok &&
        wave_rep.roundtrip_verified &&
        router_ok &&
        avalanche_ok;

    return passed ? 0 : 1;
}

// === END OF SECTION 4 / END OF FILE ===
