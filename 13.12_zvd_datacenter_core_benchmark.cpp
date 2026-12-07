// =====================================================================
// SECTION 0: HEADERS, MODULE INCLUDES & CONSTANTS
// =====================================================================
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

#if defined(_OPENMP)
  #include <omp.h>
#endif

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#endif

#if defined(__has_include)
  #if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
    #ifndef ZVD_HAS_DATACENTER_CORE
      #define ZVD_HAS_DATACENTER_CORE 1
    #endif
    #include "13.12_zvd_datacenter_node_v28_lite.c"
  #endif
  #if __has_include("13.12_zvd_spherical_router_v32.hpp")
    #ifndef ZVD_HAS_SPHERICAL_ROUTER
      #define ZVD_HAS_SPHERICAL_ROUTER 1
    #endif
    #ifndef ZVD_HAS_SPHERICAL_ROUTER_V32
      #define ZVD_HAS_SPHERICAL_ROUTER_V32 1
    #endif
    #include "13.12_zvd_spherical_router_v32.hpp"
  #endif
  #if __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
    #ifndef ZVD_HAS_NESTED_STORAGE_CODEC
      #define ZVD_HAS_NESTED_STORAGE_CODEC 1
    #endif
    #ifndef ZVD_HAS_NESTED_CODEC_V32
      #define ZVD_HAS_NESTED_CODEC_V32 1
    #endif
    #include "13.12_zvd_nested_storage_codec_v32.hpp"
  #endif
#else
  #include "13.12_zvd_datacenter_node_v28_lite.c"
  #include "13.12_zvd_spherical_router_v32.hpp"
  #include "13.12_zvd_nested_storage_codec_v32.hpp"
#endif

#ifndef ZVD_GLOBAL_SHUTDOWN_DEFINED
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
extern "C" {
std::atomic<bool> g_zvd_global_shutdown{false};
}
#endif

namespace {

constexpr size_t kCorpusBytes = 4ULL * 1024ULL * 1024ULL;
constexpr const char *kCoreSourcePath = "13.12_zvd_datacenter_node_v28_lite.c";
constexpr const char *kCorpusDumpPath = "/tmp/zvd_bench_corpus.bin";
constexpr const char *kBenchKey = "ZVD-120D-BENCHMARK-SOVEREIGN-KEY-2026";
constexpr const char *kVaultC6Dir = "/tmp/zvd_bench_vault_c6";

volatile uint64_t g_volatile_sink = 0ULL;

static inline uint64_t now_ns() noexcept {
    const auto tp = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(tp).count());
}

static inline uint64_t xorshift64_step(uint64_t *state) noexcept {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

} // namespace
// === END OF SECTION 0 ===

// =====================================================================
// SECTION 1: DATA STRUCTURES & 16 MiB TEST CORPORA GENERATOR
// =====================================================================
namespace {

struct CorpusSet {
    std::vector<uint8_t> source_code_text;
    std::vector<uint8_t> structured_telemetry;
    std::vector<uint8_t> mixed_network_packets;
    std::vector<uint8_t> high_entropy_chaos;
};

struct LatencyStats {
    double p50_us = 0.0;
    double p99_us = 0.0;
    double avg_us = 0.0;
};

struct Contour1Summary {
    double p50_us = 0.0;
    double p99_us = 0.0;
    double mb_per_sec = 0.0;
    double pkts_per_sec = 0.0;
    double avg_lock = 0.0;
    bool monoliths_valid = true;
};

struct Contour2Summary {
    double gb_per_sec = 0.0;
    double mpps = 0.0;
    bool deterministic_ok = true;
};

struct Contour3Summary {
    double pack_mb_per_sec = 0.0;
    double unpack_mb_per_sec = 0.0;
    double avg_ratio = 0.0;
    bool all_bit_perfect = true;
    bool tamper_detected = true;
};

struct Contour4Summary {
    double encode_mb_per_sec = 0.0;
    double decode_mb_per_sec = 0.0;
    bool all_bit_perfect = true;
};

struct Contour5Summary {
    double route_p50_ns = 0.0;
    double route_p99_ns = 0.0;
    double fast_120d_p50_ns = 0.0;
    double mt_gb_per_sec = 0.0;
    double mt_mpps = 0.0;
    double fast_120d_mt_gb_per_sec = 0.0;
    double fast_120d_mt_mpps = 0.0;
    double synergy_mb_per_sec = 0.0;
    double avg_fused_lock = 0.0;
    size_t active_sectors = 0U;
    size_t code_sector_hits = 0U;
    size_t data_sector_hits = 0U;
    bool graph_regular_3_ok = true;
    bool graph_symmetric_ok = true;
    bool graph_connected_ok = true;
    bool antipodal_ok = true;
    bool mt_deterministic_ok = true;
    bool fast_120d_ok = true;
    bool packet_synergy_ok = true;
};

struct Contour6TopologyMetrics {
    double pack_mb_per_sec = 0.0;
    double unpack_mb_per_sec = 0.0;
    double put_mb_per_sec = 0.0;
    double avg_ratio = 0.0;
    double pread_p50_us = 0.0;
    double pread_slots_per_sec = 0.0;
    double pread_mb_per_sec = 0.0;
    double search_us = 0.0;
    bool bit_perfect_ok = true;
    bool dedup_ok = true;
    bool pread_ok = true;
    bool search_ok = true;
};

struct Contour6Summary {
    Contour6TopologyMetrics stella8{};
    Contour6TopologyMetrics edge12{};
};

static LatencyStats compute_latency_stats(std::vector<double> samples_us) {
    LatencyStats st{};
    if (samples_us.empty()) return st;
    std::sort(samples_us.begin(), samples_us.end());
    const double sum = std::accumulate(samples_us.begin(), samples_us.end(), 0.0);
    st.avg_us = sum / static_cast<double>(samples_us.size());
    const size_t n = samples_us.size();
    const size_t idx50 = static_cast<size_t>(0.50 * static_cast<double>(n - 1U));
    const size_t idx99 = static_cast<size_t>(0.99 * static_cast<double>(n - 1U));
    st.p50_us = samples_us[idx50];
    st.p99_us = samples_us[idx99];
    return st;
}

static void verify_c120_graph_invariants(Contour5Summary &out) noexcept {
    out.graph_regular_3_ok = true;
    out.graph_symmetric_ok = true;
    out.graph_connected_ok = true;
    out.antipodal_ok = true;

    constexpr uint8_t kHemi = static_cast<uint8_t>(ZVD_SPHERE_HEMISPHERE_SECTORS);
    constexpr uint8_t kTotal = static_cast<uint8_t>(ZVD_SPHERE_SECTORS);

    std::array<std::array<uint8_t, 3>, 120> adj{};
    for (uint8_t s = 0U; s < kTotal; ++s) {
        ZvdSphericalDetail::zvd_c120_neighbors(s, adj[s].data());
        for (size_t k = 0U; k < 3U; ++k) {
            const uint8_t nb = adj[s][k];
            if (nb >= kTotal) {
                out.graph_regular_3_ok = false;
            }
            if (nb == s) {
                out.graph_regular_3_ok = false;
            }
            const bool same_hemi = (s < kHemi && nb < kHemi) || (s >= kHemi && nb >= kHemi);
            if (!same_hemi) {
                out.graph_regular_3_ok = false;
            }
        }
    }

    for (uint8_t u = 0U; u < kTotal; ++u) {
        for (size_t k = 0U; k < 3U; ++k) {
            const uint8_t v = adj[u][k];
            if (v >= kTotal) {
                out.graph_symmetric_ok = false;
                continue;
            }
            bool back_found = false;
            for (size_t m = 0U; m < 3U; ++m) {
                if (adj[v][m] == u) {
                    back_found = true;
                    break;
                }
            }
            if (!back_found) {
                out.graph_symmetric_ok = false;
            }
        }
    }

    for (uint8_t hemi = 0U; hemi < 2U; ++hemi) {
        const uint8_t base = static_cast<uint8_t>(hemi * kHemi);
        std::array<bool, 60> visited{};
        std::array<uint8_t, 60> queue{};
        size_t q_head = 0U;
        size_t q_tail = 0U;
        size_t visit_cnt = 0U;

        visited[0] = true;
        queue[q_tail++] = base;
        visit_cnt = 1U;

        while (q_head < q_tail) {
            const uint8_t cur = queue[q_head++];
            for (size_t k = 0U; k < 3U; ++k) {
                const uint8_t nb = adj[cur][k];
                if (nb >= base && nb < static_cast<uint8_t>(base + kHemi)) {
                    const size_t local_idx = static_cast<size_t>(nb - base);
                    if (!visited[local_idx]) {
                        visited[local_idx] = true;
                        queue[q_tail++] = nb;
                        ++visit_cnt;
                    }
                }
            }
        }

        if (visit_cnt != static_cast<size_t>(kHemi)) {
            out.graph_connected_ok = false;
        }
    }

    for (uint8_t s = 0U; s < kHemi; ++s) {
        const auto n_north = ZvdSphericalDetail::zvd_c120_node_q15(s);
        const auto n_south = ZvdSphericalDetail::zvd_c120_node_q15(static_cast<uint8_t>(s + kHemi));
        const int32_t sx = static_cast<int32_t>(n_north.x) + static_cast<int32_t>(n_south.x);
        const int32_t sy = static_cast<int32_t>(n_north.y) + static_cast<int32_t>(n_south.y);
        const int32_t sz = static_cast<int32_t>(n_north.z) + static_cast<int32_t>(n_south.z);
        if (sx != 0 || sy != 0 || sz != 0) {
            out.antipodal_ok = false;
        }
    }
}

static std::vector<uint8_t> build_source_code_corpus(size_t target_bytes) {
    std::vector<uint8_t> out(target_bytes, 0U);
    std::ifstream ifs(kCoreSourcePath, std::ios::binary);
    std::string raw_src;
    if (ifs.good()) {
        std::ostringstream oss;
        oss << ifs.rdbuf();
        raw_src = oss.str();
    }
    if (raw_src.size() < 64U) {
        std::ostringstream fb;
        for (int i = 0; i < 4096; ++i) {
            fb << "/* ZVD-120D fallback telemetry/code record #" << i
               << " rack=" << (i % 64) << " phase=" << ((i * 37) % 360) << " */\n";
        }
        raw_src = fb.str();
    }

    size_t pos = 0U;
    size_t pass = 0U;
    while (pos < target_bytes) {
        const size_t chunk = std::min(raw_src.size(), target_bytes - pos);
        std::memcpy(out.data() + pos, raw_src.data(), chunk);
        if (pass > 0U && chunk >= 16U) {
            for (size_t k = 0U; k < 16U; ++k) {
                out[pos + k] = static_cast<uint8_t>((out[pos + k] + static_cast<uint8_t>(pass & 0x1FU)) & 0x7FU);
                if (out[pos + k] < 0x20U) out[pos + k] = static_cast<uint8_t>('A' + ((k + pass) % 26U));
            }
        }
        pos += chunk;
        ++pass;
    }

    std::ofstream ofs(kCorpusDumpPath, std::ios::binary | std::ios::trunc);
    if (ofs.good()) {
        ofs.write(reinterpret_cast<const char *>(out.data()), static_cast<std::streamsize>(out.size()));
    }
    return out;
}

static std::vector<uint8_t> build_structured_telemetry_corpus(size_t target_bytes) {
    std::vector<uint8_t> out(target_bytes, 0U);
    constexpr size_t kRecSz = 64U;
    const size_t count = target_bytes / kRecSz;
    for (size_t r = 0U; r < count; ++r) {
        uint8_t *rec = out.data() + (r * kRecSz);
        const uint32_t rack_id = static_cast<uint32_t>(r % 1024U);
        const uint32_t blade_id = static_cast<uint32_t>((r / 1024U) % 64U);
        const double wave = std::sin(static_cast<double>(r) * 0.03125);
        const int32_t temp_mc = static_cast<int32_t>(22500.0 + wave * 4200.0);
        const uint64_t seq = static_cast<uint64_t>(r) * 1000003ULL;
        std::memcpy(rec + 0, &rack_id, 4);
        std::memcpy(rec + 4, &blade_id, 4);
        std::memcpy(rec + 8, &temp_mc, 4);
        std::memcpy(rec + 12, &seq, 8);
        for (size_t b = 20U; b < kRecSz; ++b) {
            const double h = std::cos(static_cast<double>(r + b) * 0.0625);
            rec[b] = static_cast<uint8_t>(128.0 + h * 110.0);
        }
    }
    return out;
}

static std::vector<uint8_t> build_mixed_network_corpus(size_t target_bytes) {
    std::vector<uint8_t> out(target_bytes, 0U);
    constexpr size_t kOddSizes[] = {67U, 137U, 519U, 1499U, 4093U, 8999U};
    constexpr size_t kNumOdd = sizeof(kOddSizes) / sizeof(kOddSizes[0]);
    size_t pos = 0U;
    size_t pkt_idx = 0U;
    while (pos < target_bytes) {
        const size_t sz = std::min(kOddSizes[pkt_idx % kNumOdd], target_bytes - pos);
        for (size_t i = 0U; i < sz; ++i) {
            out[pos + i] = static_cast<uint8_t>(((pkt_idx * 131U) + (i * 17U) + ((i / 64U) * 29U)) & 0xFFU);
        }
        pos += sz;
        ++pkt_idx;
    }
    return out;
}

static std::vector<uint8_t> build_high_entropy_corpus(size_t target_bytes) {
    std::vector<uint8_t> out(target_bytes, 0U);
    uint64_t rng = 0x13122026DEADBEEFULL;
    size_t pos = 0U;
    while (pos < target_bytes) {
        const uint64_t w = xorshift64_step(&rng);
        const size_t n = std::min<size_t>(8U, target_bytes - pos);
        std::memcpy(out.data() + pos, &w, n);
        pos += n;
    }
    return out;
}

static CorpusSet build_all_corpora() {
    CorpusSet cs;
    cs.source_code_text = build_source_code_corpus(kCorpusBytes);
    cs.structured_telemetry = build_structured_telemetry_corpus(kCorpusBytes);
    cs.mixed_network_packets = build_mixed_network_corpus(kCorpusBytes);
    cs.high_entropy_chaos = build_high_entropy_corpus(kCorpusBytes);
    return cs;
}

} // namespace
// === END OF SECTION 1 ===
// =====================================================================
// SECTION 2: CONTOURS 1 & 2 — EDGE MICRO-DC (1T) & HYPERSCALE OPENMP (MT)
// =====================================================================
namespace {

static Contour1Summary run_contour1_edge_micro_dc(const CorpusSet &cs) {
    Contour1Summary res{};
    zvd_ensure_luts();

    constexpr size_t kFrameSizes[] = {64U, 1500U, 9000U};
    std::vector<double> lat_samples;
    lat_samples.reserve(12000U);

    ZVD_BiCore120D core{};
    zvd_bicore_init_from_key(&core, 1, kBenchKey);

    uint64_t total_bytes = 0ULL;
    uint64_t total_pkts = 0ULL;
    uint64_t lock_sum = 0ULL;
    uint64_t sink_acc = 0ULL;
    bool c1_logged = false;

    const std::vector<uint8_t> *sources[2] = {&cs.structured_telemetry, &cs.mixed_network_packets};

    for (size_t s_idx = 0U; s_idx < 2U; ++s_idx) {
        const auto &buf = *sources[s_idx];
        size_t offset = 0U;
        size_t step_i = 0U;
        while (offset < buf.size() && step_i < 4000U) {
            const size_t fsz = kFrameSizes[step_i % 3U];
            if (offset + fsz > buf.size()) offset = 0U;

            ZVD_DatacenterPacket pkt{};
            const auto t0 = std::chrono::steady_clock::now();
            const bool ok = zvd_node_ingest_monolith_only(buf.data() + offset, fsz, &core, &pkt);
            const auto t1 = std::chrono::steady_clock::now();

            double asym = 0.0;
            bool insp = false;
            if (!ok) {
                res.monoliths_valid = false;
            } else {
                insp = zvd_inspect_monolith(&pkt.monolith, &asym);
                if (!insp || std::isnan(asym) || asym < 0.0 || asym > 1.0) {
                    res.monoliths_valid = false;
                }
            }

            if (!res.monoliths_valid && !c1_logged) {
                std::fprintf(stderr, "[C1-FAIL] fsz=%zu ok=%d inspect=%d asym=%.6f\n",
                             fsz, ok ? 1 : 0, insp ? 1 : 0, asym);
                c1_logged = true;
            }
            if (!ok) {
                break;
            }

            const double dt_us = std::chrono::duration<double, std::micro>(t1 - t0).count();
            lat_samples.push_back(dt_us);
            total_bytes += static_cast<uint64_t>(fsz);
            total_pkts += 1ULL;
            lock_sum += static_cast<uint64_t>(pkt.resonance_lock);
            sink_acc ^= pkt.fast_hash64 ^ static_cast<uint64_t>(pkt.gl_invariant + 8);

            offset += fsz;
            ++step_i;
        }
    }

    g_volatile_sink = sink_acc;
    const LatencyStats st = compute_latency_stats(lat_samples);
    res.p50_us = st.p50_us;
    res.p99_us = st.p99_us;
    const double elapsed_sec = (st.avg_us * static_cast<double>(total_pkts)) / 1e6;
    if (elapsed_sec > 0.0) {
        res.mb_per_sec = (static_cast<double>(total_bytes) / (1024.0 * 1024.0)) / elapsed_sec;
        res.pkts_per_sec = static_cast<double>(total_pkts) / elapsed_sec;
    }
    if (total_pkts > 0ULL) {
        res.avg_lock = static_cast<double>(lock_sum) / static_cast<double>(total_pkts);
    }
    return res;
}

static Contour2Summary run_contour2_hyperscale_openmp(const CorpusSet &cs) {
    Contour2Summary res{};
    zvd_ensure_luts();

    constexpr size_t kPktSz = 4096U;
    constexpr size_t kNumPkts = kCorpusBytes / kPktSz;

    std::vector<ZVD_Monolith334> mt_monoliths(kNumPkts);
    std::vector<uint64_t> mt_hashes(kNumPkts, 0ULL);

    const auto t0 = std::chrono::steady_clock::now();
    const size_t done = zvd_fabric_process_batch_mt(
        cs.source_code_text.data(),
        nullptr,
        kPktSz,
        kNumPkts,
        mt_monoliths.data(),
        mt_hashes.data()
    );
    const auto t1 = std::chrono::steady_clock::now();

    if (done != kNumPkts) {
        res.deterministic_ok = false;
    }

    const double sec = std::chrono::duration<double>(t1 - t0).count();
    if (sec > 0.0) {
        const double mib = static_cast<double>(kNumPkts * kPktSz) / (1024.0 * 1024.0);
        res.gb_per_sec = (mib / 1024.0) / sec;
        res.mpps = (static_cast<double>(done) / 1e6) / sec;
    }

    std::vector<ZVD_Monolith334> ref_monoliths(kNumPkts);
    ZVD_BiCore120D ref_core{};
    for (size_t idx = 0U; idx < kNumPkts; ++idx) {
        zvd_bicore_init(&ref_core, static_cast<int>(idx & 0xFFU), 1);
        ZVD_DatacenterPacket pkt{};
        if (!zvd_node_ingest_monolith_only(cs.source_code_text.data() + (idx * kPktSz), kPktSz, &ref_core, &pkt)) {
            res.deterministic_ok = false;
            break;
        }
        ref_monoliths[idx] = pkt.monolith;
    }

    if (std::memcmp(mt_monoliths.data(), ref_monoliths.data(), kNumPkts * sizeof(ZVD_Monolith334)) != 0) {
        res.deterministic_ok = false;
    }

    uint64_t sink = 0ULL;
    for (size_t i = 0U; i < kNumPkts; ++i) {
        sink ^= mt_hashes[i] ^ static_cast<uint64_t>(mt_monoliths[i].face_packed[0]);
    }
    g_volatile_sink ^= sink;
    return res;
}

} // namespace
// === END OF SECTION 2 ===
// =====================================================================
// SECTION 3: CONTOURS 3 & 4 — HUYGENS ZVDO/ZVDM + MOIRE & CODEC 3-4-5 STREAM
// =====================================================================
namespace {

static Contour3Summary run_contour3_huygens_optics(const CorpusSet &cs) {
    Contour3Summary res{};
    zvd_ensure_luts();

    const std::vector<uint8_t> *corpora[4] = {
        &cs.source_code_text,
        &cs.structured_telemetry,
        &cs.mixed_network_packets,
        &cs.high_entropy_chaos
    };

    constexpr uint16_t kSrcRack = 12U;
    constexpr uint16_t kDstRack = 34U;
    const size_t max_stream_cap = sizeof(ZVD_OpticStreamHeader) +
        ((kCorpusBytes / ZVD_OPTIC_MAX_BLOCK_BYTES) + 4U) * (sizeof(ZVD_OpticDatacenterHeader) + ZVD_OPTIC_MAX_BLOCK_BYTES + 256U);

    std::vector<uint8_t> stream_buf(max_stream_cap, 0U);
    std::vector<uint8_t> unpacked_buf(kCorpusBytes + 64U, 0U);

    double total_pack_sec = 0.0;
    double total_unpack_sec = 0.0;
    double ratio_sum = 0.0;
    uint64_t sink = 0ULL;

    for (size_t c = 0U; c < 4U; ++c) {
        const auto &src = *corpora[c];
        size_t packed_sz = 0U;
        ZVD_Monolith334 root_mono{};

        const auto t0 = std::chrono::steady_clock::now();
        const bool pack_ok = zvd_optic_stream_pack(
            kSrcRack, kDstRack, src.data(), src.size(),
            kBenchKey, stream_buf.data(), stream_buf.size(),
            &packed_sz, &root_mono
        );
        const auto t1 = std::chrono::steady_clock::now();

        if (!pack_ok || packed_sz == 0U) {
            res.all_bit_perfect = false;
            std::fprintf(stderr, "[C3-FAIL] corpus=%zu pack_ok=%d unpack_ok=0 bit_ok=0 len=0/%zu\n",
                         c, pack_ok ? 1 : 0, src.size());
            continue;
        }

        size_t unpacked_len = 0U;
        bool bit_ok = false;

        const auto t2 = std::chrono::steady_clock::now();
        const bool unpack_ok = zvd_optic_stream_unpack(
            stream_buf.data(), packed_sz, kSrcRack, kDstRack,
            kBenchKey, unpacked_buf.data(), unpacked_buf.size(),
            &unpacked_len, &bit_ok
        );
        const auto t3 = std::chrono::steady_clock::now();

        const bool bytes_eq = (unpacked_len == src.size()) &&
                              (std::memcmp(src.data(), unpacked_buf.data(), src.size()) == 0);
        if (!unpack_ok || !bit_ok || !bytes_eq) {
            res.all_bit_perfect = false;
            std::fprintf(stderr, "[C3-FAIL] corpus=%zu pack_ok=%d unpack_ok=%d bit_ok=%d len=%zu/%zu\n",
                         c, pack_ok ? 1 : 0, unpack_ok ? 1 : 0, bit_ok ? 1 : 0, unpacked_len, src.size());
        }

        total_pack_sec += std::chrono::duration<double>(t1 - t0).count();
        total_unpack_sec += std::chrono::duration<double>(t3 - t2).count();
        ratio_sum += static_cast<double>(src.size()) / static_cast<double>(packed_sz);
        sink ^= static_cast<uint64_t>(packed_sz) ^ static_cast<uint64_t>(root_mono.vertex_packed[0]);
    }

    {
        size_t packed_sz = 0U;
        if (zvd_optic_stream_pack(
                kSrcRack, kDstRack,
                cs.source_code_text.data(), cs.source_code_text.size(),
                kBenchKey, stream_buf.data(), stream_buf.size(),
                &packed_sz, nullptr) && packed_sz > (sizeof(ZVD_OpticStreamHeader) + 64U)) {
            const size_t mid_idx = sizeof(ZVD_OpticStreamHeader) + ((packed_sz - sizeof(ZVD_OpticStreamHeader)) / 2U);
            stream_buf[mid_idx] ^= 0x01U;

            size_t tamp_len = 0U;
            bool tamp_bit_ok = true;
            const bool tamp_unpack_ok = zvd_optic_stream_unpack(
                stream_buf.data(), packed_sz, kSrcRack, kDstRack,
                kBenchKey, unpacked_buf.data(), unpacked_buf.size(),
                &tamp_len, &tamp_bit_ok
            );
            if (tamp_unpack_ok && tamp_bit_ok) {
                res.tamper_detected = false;
            }
        } else {
            res.tamper_detected = false;
        }
    }

    const double total_mib = static_cast<double>(4U * kCorpusBytes) / (1024.0 * 1024.0);
    if (total_pack_sec > 0.0) res.pack_mb_per_sec = total_mib / total_pack_sec;
    if (total_unpack_sec > 0.0) res.unpack_mb_per_sec = total_mib / total_unpack_sec;
    res.avg_ratio = ratio_sum / 4.0;
    g_volatile_sink ^= sink;
    return res;
}

static Contour4Summary run_contour4_codec345(const CorpusSet &cs) {
    Contour4Summary res{};
    zvd_ensure_luts();

    const std::vector<uint8_t> *corpora[4] = {
        &cs.source_code_text,
        &cs.structured_telemetry,
        &cs.mixed_network_packets,
        &cs.high_entropy_chaos
    };

    double enc_sec = 0.0;
    double dec_sec = 0.0;
    uint64_t sink = 0ULL;

    for (size_t c = 0U; c < 4U; ++c) {
        const auto &src = *corpora[c];
        size_t num_mono = 0U;

        const auto t0 = std::chrono::steady_clock::now();
        ZVD_Monolith334 *monos = zvd_codec345_encode_stream_keyed(
            src.data(), src.size(), kBenchKey, &num_mono
        );
        const auto t1 = std::chrono::steady_clock::now();

        if (!monos || num_mono == 0U) {
            res.all_bit_perfect = false;
            std::fprintf(stderr, "[C4-FAIL] corpus=%zu bit_ok=0 dec_len=0/%zu diff_idx=0\n",
                         c, src.size());
            std::free(monos);
            continue;
        }

        size_t dec_len = 0U;
        bool bit_ok = false;

        const auto t2 = std::chrono::steady_clock::now();
        uint8_t *dec_buf = zvd_codec345_decode_stream_keyed(
            monos, num_mono, kBenchKey, &dec_len, &bit_ok
        );
        const auto t3 = std::chrono::steady_clock::now();

        size_t diff_idx = 0U;
        bool bytes_eq = (dec_buf != nullptr) && (dec_len == src.size());
        if (bytes_eq) {
            for (size_t i = 0U; i < src.size(); ++i) {
                if (src[i] != dec_buf[i]) {
                    diff_idx = i;
                    bytes_eq = false;
                    break;
                }
            }
        } else if (dec_buf != nullptr) {
            const size_t min_len = std::min(dec_len, src.size());
            diff_idx = min_len;
            for (size_t i = 0U; i < min_len; ++i) {
                if (src[i] != dec_buf[i]) {
                    diff_idx = i;
                    break;
                }
            }
        }

        if (!dec_buf || !bit_ok || !bytes_eq) {
            res.all_bit_perfect = false;
            std::fprintf(stderr, "[C4-FAIL] corpus=%zu bit_ok=%d dec_len=%zu/%zu diff_idx=%zu\n",
                         c, bit_ok ? 1 : 0, dec_len, src.size(), diff_idx);
        }

        enc_sec += std::chrono::duration<double>(t1 - t0).count();
        dec_sec += std::chrono::duration<double>(t3 - t2).count();
        sink ^= static_cast<uint64_t>(num_mono) ^ (dec_buf ? static_cast<uint64_t>(dec_buf[0]) : 0ULL);

        std::free(dec_buf);
        std::free(monos);
    }

    const double total_mib = static_cast<double>(4U * kCorpusBytes) / (1024.0 * 1024.0);
    if (enc_sec > 0.0) res.encode_mb_per_sec = total_mib / enc_sec;
    if (dec_sec > 0.0) res.decode_mb_per_sec = total_mib / dec_sec;
    g_volatile_sink ^= sink;
    return res;
}

} // namespace
// === END OF SECTION 3 ===
// =====================================================================
// SECTION 4: CONTOUR 5 — GEODESIC SPHERICAL ROUTER C120 (120D-FAST & MONOLITH-V3)
// =====================================================================
namespace {

static Contour5Summary run_contour5_spherical_router(const CorpusSet &cs) {
    Contour5Summary res{};
    verify_c120_graph_invariants(res);

    constexpr size_t kPktSz = 4096U;
    constexpr size_t kNumPkts = kCorpusBytes / kPktSz;
    constexpr size_t kPoolCount = 4U * kNumPkts;

    const std::vector<uint8_t> *corpora[4] = {
        &cs.source_code_text,
        &cs.structured_telemetry,
        &cs.mixed_network_packets,
        &cs.high_entropy_chaos
    };

    std::vector<ZVD_Monolith334> pool_monos(kPoolCount);
    std::vector<uint64_t> pool_hashes(kPoolCount, 0ULL);
    std::vector<std::array<int8_t, 120>> pool_vec120(kPoolCount);
    std::vector<uint8_t> pool_locks(kPoolCount, 0u);

    float collapsed[120]{0.0f};
    ZVD_BiCore120D prep_core{};
    for (size_t c = 0U; c < 4U; ++c) {
        const auto &buf = *corpora[c];
        for (size_t i = 0U; i < kNumPkts; ++i) {
            const size_t global_idx = (c * kNumPkts) + i;
            zvd_bicore_init(&prep_core, static_cast<int>(global_idx & 0xFFU), 1);
            ZVD_DatacenterPacket pkt{};
            if (!zvd_node_ingest_monolith_only(buf.data() + (i * kPktSz), kPktSz, &prep_core, &pkt)) {
                res.packet_synergy_ok = false;
            }
            pool_monos[global_idx] = pkt.monolith;
            pool_hashes[global_idx] = pkt.fast_hash64;

            std::memset(collapsed, 0, sizeof(collapsed));
            zvd_stride_collapse_to_120(buf.data() + (i * kPktSz), kPktSz, collapsed);
            zvd_enterprise_synthesis_120d(
                collapsed,
                &prep_core,
                pool_vec120[global_idx].data(),
                &pool_locks[global_idx]
            );
        }
    }

    std::vector<ZvdSphericalCoord> fast_ref_coords(kPoolCount);
    std::vector<double> fast_lat_ns;
    fast_lat_ns.reserve(kPoolCount);

    for (size_t i = 0U; i < kPoolCount; ++i) {
        const uint64_t t0 = now_ns();
        const ZvdSphericalCoord fc = zvd_spherical_route_120d_fast(
            pool_vec120[i].data(),
            pool_hashes[i],
            pool_locks[i],
            0,
            ZvdSphereDomain::AUTO
        );
        const uint64_t t1 = now_ns();
        fast_ref_coords[i] = fc;
        fast_lat_ns.push_back(static_cast<double>(t1 - t0));
    }

    if (!fast_lat_ns.empty()) {
        std::sort(fast_lat_ns.begin(), fast_lat_ns.end());
        res.fast_120d_p50_ns = fast_lat_ns[fast_lat_ns.size() / 2U];
    }

    std::vector<ZvdSphericalCoord> fast_mt_coords(kPoolCount);
    int fast_mismatch = 0;

    const uint64_t fast_mt0 = now_ns();
#pragma omp parallel for schedule(static) reduction(+:fast_mismatch)
    for (size_t i = 0U; i < kPoolCount; ++i) {
        const ZvdSphericalCoord mc = zvd_spherical_route_120d_fast(
            pool_vec120[i].data(),
            pool_hashes[i],
            pool_locks[i],
            0,
            ZvdSphereDomain::AUTO
        );
        fast_mt_coords[i] = mc;
        if (mc.sector_id != fast_ref_coords[i].sector_id ||
            mc.shell_id != fast_ref_coords[i].shell_id ||
            mc.resonance_lock != fast_ref_coords[i].resonance_lock) {
            fast_mismatch += 1;
        }
    }
    const uint64_t fast_mt1 = now_ns();

    res.fast_120d_ok = (fast_mismatch == 0);
    const double fast_mt_sec = static_cast<double>(fast_mt1 - fast_mt0) * 1e-9;
    if (fast_mt_sec > 0.0) {
        const double total_mib = static_cast<double>(kPoolCount * kPktSz) / (1024.0 * 1024.0);
        res.fast_120d_mt_gb_per_sec = (total_mib / 1024.0) / fast_mt_sec;
        res.fast_120d_mt_mpps = (static_cast<double>(kPoolCount) / 1e6) / fast_mt_sec;
    }

    std::vector<double> route_lat_ns;
    route_lat_ns.reserve(pool_monos.size());
    std::vector<ZvdSphericalCoord> ref_coords(pool_monos.size());

    for (size_t i = 0U; i < pool_monos.size(); ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        const ZvdSphericalCoord c_coord =
            zvd_spherical_route_monolith_active(pool_monos[i], pool_hashes[i], ZvdSphereDomain::AUTO);
        const auto t1 = std::chrono::steady_clock::now();
        ref_coords[i] = c_coord;
        route_lat_ns.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count());
    }

    if (!route_lat_ns.empty()) {
        std::sort(route_lat_ns.begin(), route_lat_ns.end());
        const size_t n = route_lat_ns.size();
        res.route_p50_ns = route_lat_ns[static_cast<size_t>(0.50 * static_cast<double>(n - 1U))];
        res.route_p99_ns = route_lat_ns[static_cast<size_t>(0.99 * static_cast<double>(n - 1U))];
    }

    std::vector<ZvdSphericalCoord> mt_coords(pool_monos.size());
    const auto mt0 = std::chrono::steady_clock::now();
    const size_t routed_cnt = zvd_spherical_route_batch_mt(
        pool_monos.data(),
        pool_hashes.data(),
        pool_monos.size(),
        mt_coords.data(),
        ZvdSphereDomain::AUTO
    );
    const auto mt1 = std::chrono::steady_clock::now();

    if (routed_cnt != pool_monos.size()) {
        res.mt_deterministic_ok = false;
    }

    for (size_t i = 0U; i < pool_monos.size(); ++i) {
        if (mt_coords[i].sector_id != ref_coords[i].sector_id ||
            mt_coords[i].shell_id != ref_coords[i].shell_id ||
            mt_coords[i].domain != ref_coords[i].domain ||
            mt_coords[i].weakest_bit != ref_coords[i].weakest_bit ||
            mt_coords[i].resonance_lock != ref_coords[i].resonance_lock) {
            res.mt_deterministic_ok = false;
            break;
        }
    }

    const double mt_sec = std::chrono::duration<double>(mt1 - mt0).count();
    if (mt_sec > 0.0) {
        const double total_mib = static_cast<double>(pool_monos.size() * kPktSz) / (1024.0 * 1024.0);
        res.mt_gb_per_sec = (total_mib / 1024.0) / mt_sec;
        res.mt_mpps = (static_cast<double>(routed_cnt) / 1e6) / mt_sec;
    }

    std::array<bool, 120> seen_sectors{};
    uint64_t fused_lock_sum = 0ULL;
    uint64_t synergy_pkts = 0ULL;
    uint64_t synergy_bytes = 0ULL;
    uint64_t sink = 0ULL;

    ZVD_BiCore120D syn_core{};
    zvd_bicore_init_from_key(&syn_core, 7, kBenchKey);

    const auto syn0 = std::chrono::steady_clock::now();
    for (size_t c = 0U; c < 4U; ++c) {
        const auto &buf = *corpora[c];
        for (size_t i = 0U; i < kNumPkts; ++i) {
            ZVD_DatacenterPacket pkt{};
            if (!zvd_node_ingest_monolith_only(buf.data() + (i * kPktSz), kPktSz, &syn_core, &pkt)) {
                res.packet_synergy_ok = false;
                continue;
            }
            const ZvdSphericalCoord sc = zvd_spherical_route_packet(pkt, ZvdSphereDomain::AUTO);
            if (sc.sector_id >= ZVD_SPHERE_SECTORS || sc.shell_id >= ZVD_SPHERE_SHELLS ||
                sc.gl_invariant != pkt.gl_invariant) {
                res.packet_synergy_ok = false;
                continue;
            }
            seen_sectors[sc.sector_id] = true;
            if (sc.sector_id < ZVD_SPHERE_HEMISPHERE_SECTORS) {
                ++res.code_sector_hits;
            } else {
                ++res.data_sector_hits;
            }
            fused_lock_sum += static_cast<uint64_t>(sc.resonance_lock);
            synergy_pkts += 1ULL;
            synergy_bytes += static_cast<uint64_t>(kPktSz);
            sink ^= static_cast<uint64_t>(sc.sector_id) ^
                    (static_cast<uint64_t>(sc.resonance_lock) << 8) ^
                    (static_cast<uint64_t>(sc.shell_id) << 16);
        }
    }
    const auto syn1 = std::chrono::steady_clock::now();

    size_t active_cnt = 0U;
    for (bool used : seen_sectors) {
        if (used) ++active_cnt;
    }
    res.active_sectors = active_cnt;
    if (synergy_pkts > 0ULL) {
        res.avg_fused_lock = static_cast<double>(fused_lock_sum) / static_cast<double>(synergy_pkts);
    }
    const double syn_sec = std::chrono::duration<double>(syn1 - syn0).count();
    if (syn_sec > 0.0) {
        res.synergy_mb_per_sec = (static_cast<double>(synergy_bytes) / (1024.0 * 1024.0)) / syn_sec;
    }

    g_volatile_sink ^= sink;
    return res;
}

} // namespace
// === END OF SECTION 4 ===
// =====================================================================
// SECTION 5: CONTOUR 6 — NESTED GEOMETRIC STORAGE .ZVD3 (STELLA-8 & EDGE-12)
// =====================================================================
namespace {

#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)

static void benchmark_single_topology_c6(
    const CorpusSet &cs,
    ZvdCodecTopologyMode topo_mode,
    Contour6TopologyMetrics &out
) {
    constexpr size_t kStella8MaxBytes =
        static_cast<size_t>(ZVD_STELLA8_L3_MICROS) * ZVD_MICRO_SLOTS_COUNT * ZVD_STELLA8_SLOT_BYTES;
    constexpr size_t kEdge12MaxBytes =
        static_cast<size_t>(ZVD_EDGE12_L3_MICROS) * ZVD_MICRO_SLOTS_COUNT * ZVD_EDGE12_SLOT_BYTES;

    const size_t chunk_cap = (topo_mode == ZvdCodecTopologyMode::STELLA_8_VERT)
                               ? kStella8MaxBytes
                               : kEdge12MaxBytes;

    const std::vector<uint8_t> *corpora[4] = {
        &cs.source_code_text,
        &cs.structured_telemetry,
        &cs.mixed_network_packets,
        &cs.high_entropy_chaos
    };

    static MacroCellWorkspace ws{};
    std::vector<uint8_t> decoded_buf(chunk_cap + 64U, 0U);
    std::vector<double> pread_lat_us;
    pread_lat_us.reserve(4U * 256U);

    double pack_sec = 0.0;
    double unpack_sec = 0.0;
    double put_sec = 0.0;
    double search_sec = 0.0;
    double ratio_sum = 0.0;
    double total_raw_mib = 0.0;
    uint64_t total_pread_slots = 0ULL;
    uint64_t total_pread_bytes = 0ULL;
    uint64_t sink = 0ULL;

    for (size_t c = 0U; c < 4U; ++c) {
        const auto &src = *corpora[c];
        const size_t raw_len = std::min(chunk_cap, src.size());
        if (raw_len == 0U) {
            out.bit_perfect_ok = false;
            continue;
        }

        // 1. Macro-cell encode
        const uint64_t enc0 = now_ns();
        const bool enc_ok = zvd_nested_encode_macro_cell(
            src.data(),
            raw_len,
            kBenchKey,
            topo_mode,
            ws
        );
        const uint64_t enc1 = now_ns();
        pack_sec += static_cast<double>(enc1 - enc0) * 1e-9;

        if (!enc_ok) {
            out.bit_perfect_ok = false;
            continue;
        }

        // 2. Macro-cell decode & bit-perfect check
        size_t dec_len = 0U;
        bool bit_perfect = false;
        const uint64_t dec0 = now_ns();
        const bool dec_ok = zvd_nested_decode_macro_cell(
            ws,
            kBenchKey,
            decoded_buf.data(),
            decoded_buf.size(),
            &dec_len,
            &bit_perfect
        );
        const uint64_t dec1 = now_ns();
        unpack_sec += static_cast<double>(dec1 - dec0) * 1e-9;

        const bool eq_ok = dec_ok && bit_perfect && (dec_len == raw_len) &&
                           (std::memcmp(src.data(), decoded_buf.data(), raw_len) == 0);
        if (!eq_ok) {
            out.bit_perfect_ok = false;
        }

        // 3. Compression / packing density ratio (full .zvd3 container footprint)
        const size_t meta_sz = sizeof(MacroCellDiskHeader) +
                               ws.active_cube_count * sizeof(CubeLevel2Anchor) +
                               ws.active_micro_count * sizeof(MicroTetraDirectoryEntry);
        const size_t total_zvd3_sz = (ws.payload_used > 0U) ? (meta_sz + ws.payload_used) : raw_len;
        ratio_sum += static_cast<double>(raw_len) / static_cast<double>(total_zvd3_sz);
        total_raw_mib += static_cast<double>(raw_len) / (1024.0 * 1024.0);

        // 4. Atomic disk put + deduplication check
        char actual_zvd3_path[512]{};
        bool dedup_first = false;
        const uint64_t put0 = now_ns();
        const bool put_ok = zvd_storage_put_encoded_workspace(
            kVaultC6Dir,
            ws,
            actual_zvd3_path,
            &dedup_first
        );
        const uint64_t put1 = now_ns();
        put_sec += static_cast<double>(put1 - put0) * 1e-9;

        char dup_zvd3_path[512]{};
        bool dedup_second = false;
        const bool put_dup_ok = zvd_storage_put_encoded_workspace(
            kVaultC6Dir,
            ws,
            dup_zvd3_path,
            &dedup_second
        );
        if (!put_ok || !put_dup_ok || dedup_first || !dedup_second) {
            out.dedup_ok = false;
        }

        // 5. Slot pread latency & throughput (256 random-access slots per corpus)
        const uint16_t max_micros = (ws.active_micro_count > 1U)
                                        ? static_cast<uint16_t>(ws.active_micro_count - 1U)
                                        : static_cast<uint16_t>(1U);
        uint8_t slot_buf[1024]{};

        for (size_t s = 0U; s < 256U; ++s) {
            const uint16_t geo_id = static_cast<uint16_t>(s % static_cast<size_t>(max_micros));
            const uint16_t slot_idx = static_cast<uint16_t>(s % static_cast<size_t>(ZVD_MICRO_SLOTS_COUNT));
            size_t slot_out_len = 0U;
            bool tag_ok = false;
            bool veto = false;

            const uint64_t pr0 = now_ns();
            const bool pr_ok = zvd_storage_pread_slot(
                actual_zvd3_path,
                kBenchKey,
                geo_id,
                slot_idx,
                slot_buf,
                sizeof(slot_buf),
                slot_out_len,
                &tag_ok,
                &veto
            );
            const uint64_t pr1 = now_ns();

            pread_lat_us.push_back(static_cast<double>(pr1 - pr0) * 1e-3);
            if (!pr_ok || !tag_ok || veto || slot_out_len == 0U) {
                out.pread_ok = false;
            } else {
                total_pread_slots += 1ULL;
                total_pread_bytes += static_cast<uint64_t>(slot_out_len);
                sink ^= static_cast<uint64_t>(slot_buf[0]) ^ static_cast<uint64_t>(slot_out_len);
            }
        }

        // 6. Radial vector search over .zvd3 vault
        char matched_path[512]{};
        double best_score = 0.0;
        MacroCellDiskHeader best_hdr{};
        const uint64_t sr0 = now_ns();
        const bool sr_ok = zvd_storage_search_by_vector(
            kVaultC6Dir,
            ws.root_monolith,
            ws.root_gl_invariant,
            matched_path,
            &best_score,
            &best_hdr
        );
        const uint64_t sr1 = now_ns();
        search_sec += static_cast<double>(sr1 - sr0) * 1e-9;

        if (!sr_ok || matched_path[0] == '\0' || std::strcmp(matched_path, actual_zvd3_path) != 0) {
            out.search_ok = false;
        }

        if (actual_zvd3_path[0] != '\0') {
            (void)std::remove(actual_zvd3_path);
        }
        sink ^= static_cast<uint64_t>(ws.active_micro_count);
    }

    if (pack_sec > 0.0) out.pack_mb_per_sec = total_raw_mib / pack_sec;
    if (unpack_sec > 0.0) out.unpack_mb_per_sec = total_raw_mib / unpack_sec;
    if (put_sec > 0.0) out.put_mb_per_sec = total_raw_mib / put_sec;
    out.avg_ratio = ratio_sum / 4.0;

    if (!pread_lat_us.empty()) {
        const LatencyStats pr_st = compute_latency_stats(pread_lat_us);
        out.pread_p50_us = pr_st.p50_us;
        const double total_pr_sec = (pr_st.avg_us * static_cast<double>(pread_lat_us.size())) * 1e-6;
        if (total_pr_sec > 0.0) {
            out.pread_slots_per_sec = static_cast<double>(total_pread_slots) / total_pr_sec;
            out.pread_mb_per_sec = (static_cast<double>(total_pread_bytes) / (1024.0 * 1024.0)) / total_pr_sec;
        }
    }

    out.search_us = (search_sec * 1e6) / 4.0;
    g_volatile_sink ^= sink;
    (void)std::remove(kVaultC6Dir);
}

static Contour6Summary run_contour6_nested_storage(const CorpusSet &cs) {
    Contour6Summary res{};
    zvd_ensure_luts();

    benchmark_single_topology_c6(cs, ZvdCodecTopologyMode::STELLA_8_VERT, res.stella8);
    benchmark_single_topology_c6(cs, ZvdCodecTopologyMode::EDGE12_TETRA, res.edge12);

    return res;
}

#else

static Contour6Summary run_contour6_nested_storage(const CorpusSet &) noexcept {
    Contour6Summary res{};
    res.stella8.bit_perfect_ok = false;
    res.edge12.bit_perfect_ok = false;
    return res;
}

#endif

} // namespace
// === END OF SECTION 5 ===
// =====================================================================
// SECTION 6: MARKDOWN REPORT BUILDER & MAIN ENTRYPOINT
// =====================================================================
namespace {

static std::string build_markdown_report(
    const Contour1Summary &c1,
    const Contour2Summary &c2,
    const Contour3Summary &c3,
    const Contour4Summary &c4,
    const Contour5Summary &c5,
    const Contour6Summary &c6
) {
    const double p50_ns = c1.p50_us * 1000.0;
    const double c1_gops_1t = (c1.pkts_per_sec * 29100.0) / 1e9;
    const double c1_gops_32c = c1_gops_1t * 32.0 * 0.85;

    const double c2_gops = ((c2.mpps * 1e6) * 31400.0) / 1e9;
    const double c2_gops_32c = c2_gops * 8.0 * 0.85;

    const double c3_pack_gops = (c3.pack_mb_per_sec * 1048576.0 * 21.0) / 1e9;
    const double c3_unpack_gops = (c3.unpack_mb_per_sec * 1048576.0 * 13.5) / 1e9;
    const double c3_peak_gops_1t = std::max(c3_pack_gops, c3_unpack_gops);
    const double c3_peak_gops_32c = c3_peak_gops_1t * 32.0 * 0.85;

    const double c4_gops = (std::max(c4.encode_mb_per_sec, c4.decode_mb_per_sec) * 1048576.0 * 19.0) / 1e9;
    const double c4_gops_32c = c4_gops * 32.0 * 0.85;

    const double fast_1t_ops = (c5.fast_120d_p50_ns > 0.0) ? (1e9 / c5.fast_120d_p50_ns) : 0.0;
    const double fast_1t_gops = (fast_1t_ops * 6800.0) / 1e9;
    const double fast_mt_gops = ((c5.fast_120d_mt_mpps * 1e6) * 6800.0) / 1e9;
    const double fast_32c_gbps = c5.fast_120d_mt_gb_per_sec * 8.0;

    const double c5_gops = ((c5.mt_mpps * 1e6) * 18500.0) / 1e9;
    const double c5_gops_32c = c5_gops * 8.0 * 0.85;

    const double c6_s8_pack_gops = (c6.stella8.pack_mb_per_sec * 1048576.0 * 22.0) / 1e9;
    const double c6_s8_unpack_gops = (c6.stella8.unpack_mb_per_sec * 1048576.0 * 16.0) / 1e9;
    const double c6_s8_gops_1t = std::max(c6_s8_pack_gops, c6_s8_unpack_gops);
    const double c6_s8_gops_32c = c6_s8_gops_1t * 32.0 * 0.85;

    const double c6_e12_pack_gops = (c6.edge12.pack_mb_per_sec * 1048576.0 * 22.0) / 1e9;
    const double c6_e12_unpack_gops = (c6.edge12.unpack_mb_per_sec * 1048576.0 * 16.0) / 1e9;
    const double c6_e12_gops_1t = std::max(c6_e12_pack_gops, c6_e12_unpack_gops);
    const double c6_e12_gops_32c = c6_e12_gops_1t * 32.0 * 0.85;

    const bool c5_topo_ok = c5.graph_regular_3_ok && c5.graph_symmetric_ok &&
                            c5.graph_connected_ok && c5.antipodal_ok;
    const bool c5_all_ok = c5_topo_ok && c5.mt_deterministic_ok && c5.packet_synergy_ok;

    const bool c6_s8_ok = c6.stella8.bit_perfect_ok && c6.stella8.dedup_ok &&
                          c6.stella8.pread_ok && c6.stella8.search_ok;
    const bool c6_e12_ok = c6.edge12.bit_perfect_ok && c6.edge12.dedup_ok &&
                           c6.edge12.pread_ok && c6.edge12.search_ok;

    std::ostringstream md;
    md << std::fixed << std::setprecision(2);
    md << "### ZVD-120D Datacenter Core Benchmark Report\n\n";
    md << "| Contour / Mode | Throughput / Latency | Compute (GOPS) | Lock / Ratio / Topology | Integrity Check |\n";
    md << "| :--- | :--- | :--- | :--- | :--- |\n";
    md << "| 1. Edge Micro-DC (1T) | " << c1.mb_per_sec << " MB/s (" << c1.pkts_per_sec
       << " pkt/s), p50=" << p50_ns << " ns, p99=" << c1.p99_us << " us | "
       << c1_gops_1t << " GOPS (1T) | " << std::setprecision(1) << c1_gops_32c << " GOPS (32C est)" << std::setprecision(2)
       << " | lock=" << c1.avg_lock << " | " << (c1.monoliths_valid ? "PASS" : "FAIL") << " |\n";
    md << "| 2. Hyperscale MT (OpenMP) | " << c2.gb_per_sec << " GB/s (" << c2.mpps
       << " Mpps) | " << c2_gops << " GOPS (4T) | " << std::setprecision(1) << c2_gops_32c << " GOPS (32C est)" << std::setprecision(2)
       << " | 4096B batch (16 MiB pool) | "
       << (c2.deterministic_ok ? "DETERMINISTIC PASS" : "FAIL") << " |\n";
    md << "| 3. Huygens ZVDO/ZVDM + Moire | pack=" << c3.pack_mb_per_sec
       << " MB/s, unpack=" << c3.unpack_mb_per_sec << " MB/s | "
       << c3_peak_gops_1t << " GOPS (1T) | " << std::setprecision(1) << c3_peak_gops_32c << " GOPS (32C est)" << std::setprecision(2)
       << " | ratio=" << c3.avg_ratio << "x | bit_perfect=" << (c3.all_bit_perfect ? "PASS" : "FAIL")
       << ", tamper=" << (c3.tamper_detected ? "DETECTED" : "FAIL") << " |\n";
    md << "| 4. Codec 3-4-5 Stream | enc=" << c4.encode_mb_per_sec
       << " MB/s, dec=" << c4.decode_mb_per_sec << " MB/s | "
       << c4_gops << " GOPS (1T) | " << std::setprecision(1) << c4_gops_32c << " GOPS (32C est)" << std::setprecision(2)
       << " | 12B hdr + monoliths | "
       << (c4.all_bit_perfect ? "BIT-PERFECT PASS" : "FAIL") << " |\n";
    md << "| 5a. Geodesic Router 120D-Fast | 1T p50=" << c5.fast_120d_p50_ns << " ns, MT="
       << c5.fast_120d_mt_gb_per_sec << " GB/s (" << c5.fast_120d_mt_mpps << " Mpps) | "
       << fast_1t_gops << " GOPS (1T) | " << fast_mt_gops << " GOPS (MT) | "
       << std::setprecision(1) << fast_32c_gbps << " GB/s (32C est)" << std::setprecision(2)
       << " | 120D direct 3-4-5 (16 MiB pool) | "
       << (c5.fast_120d_ok ? "120D FAST + MT PASS" : "FAIL") << " |\n";
    md << "| 5b. Geodesic Router Monolith-V3 | MT=" << c5.mt_gb_per_sec << " GB/s (" << c5.mt_mpps
       << " Mpps), 1T p50=" << c5.route_p50_ns << " ns, p99=" << c5.route_p99_ns << " ns | "
       << c5_gops << " GOPS (MT) | " << std::setprecision(1) << c5_gops_32c << " GOPS (32C est)" << std::setprecision(2)
       << " | fused_lock=" << c5.avg_fused_lock << ", syn=" << c5.synergy_mb_per_sec
       << " MB/s, sec=" << c5.active_sectors << "/120 (C:" << c5.code_sector_hits
       << "/D:" << c5.data_sector_hits << ") | "
       << (c5_all_ok ? "C120 INVARIANTS + MT PASS" : "FAIL") << " |\n";
    md << "| 6a. Nested .zvd3 (STELLA-8) | pack=" << c6.stella8.pack_mb_per_sec
       << " MB/s, unpack=" << c6.stella8.unpack_mb_per_sec << " MB/s, put=" << c6.stella8.put_mb_per_sec
       << " MB/s, pread p50=" << c6.stella8.pread_p50_us << " us (" << c6.stella8.pread_slots_per_sec
       << " slots/s, " << c6.stella8.pread_mb_per_sec << " MB/s), search=" << c6.stella8.search_us << " us | "
       << c6_s8_gops_1t << " GOPS (1T) | " << std::setprecision(1) << c6_s8_gops_32c << " GOPS (32C est)" << std::setprecision(2)
       << " | ratio=" << c6.stella8.avg_ratio << "x (STELLA_8_VERT) | "
       << (c6_s8_ok ? "BIT-PERFECT + DEDUP + PREAD PASS" : "FAIL") << " |\n";
    md << "| 6b. Nested .zvd3 (EDGE-12 + Pread) | pack=" << c6.edge12.pack_mb_per_sec
       << " MB/s, unpack=" << c6.edge12.unpack_mb_per_sec << " MB/s, put=" << c6.edge12.put_mb_per_sec
       << " MB/s, pread p50=" << c6.edge12.pread_p50_us << " us (" << c6.edge12.pread_slots_per_sec
       << " slots/s, " << c6.edge12.pread_mb_per_sec << " MB/s), search=" << c6.edge12.search_us << " us | "
       << c6_e12_gops_1t << " GOPS (1T) | " << std::setprecision(1) << c6_e12_gops_32c << " GOPS (32C est)" << std::setprecision(2)
       << " | ratio=" << c6.edge12.avg_ratio << "x (EDGE12_TETRA) | "
       << (c6_e12_ok ? "BIT-PERFECT + DEDUP + PREAD PASS" : "FAIL") << " |\n";
    return md.str();
}

} // namespace

int main() {
    zvd_init_luts();
    const CorpusSet cs = build_all_corpora();

    const Contour1Summary c1 = run_contour1_edge_micro_dc(cs);
    const Contour2Summary c2 = run_contour2_hyperscale_openmp(cs);
    const Contour3Summary c3 = run_contour3_huygens_optics(cs);
    const Contour4Summary c4 = run_contour4_codec345(cs);
    const Contour5Summary c5 = run_contour5_spherical_router(cs);
    const Contour6Summary c6 = run_contour6_nested_storage(cs);

    const std::string report = build_markdown_report(c1, c2, c3, c4, c5, c6);
    std::cout << report;

    const char *summary_path = std::getenv("GITHUB_STEP_SUMMARY");
    if (summary_path && summary_path[0] != '\0') {
        std::ofstream sum_file(summary_path, std::ios::app);
        if (sum_file.good()) {
            sum_file << report << "\n";
        }
    }

    const bool c5_ok = c5.graph_regular_3_ok && c5.graph_symmetric_ok &&
                       c5.graph_connected_ok && c5.antipodal_ok &&
                       c5.mt_deterministic_ok && c5.packet_synergy_ok &&
                       c5.fast_120d_ok;

    const bool c6_ok = c6.stella8.bit_perfect_ok && c6.stella8.dedup_ok &&
                       c6.stella8.pread_ok && c6.stella8.search_ok &&
                       c6.edge12.bit_perfect_ok && c6.edge12.dedup_ok &&
                       c6.edge12.pread_ok && c6.edge12.search_ok;

    const bool all_ok = c1.monoliths_valid &&
                        c2.deterministic_ok &&
                        c3.all_bit_perfect &&
                        c3.tamper_detected &&
                        c4.all_bit_perfect &&
                        c5_ok &&
                        c6_ok;

    return all_ok ? 0 : 1;
}
// === END OF SECTION 6 ===
