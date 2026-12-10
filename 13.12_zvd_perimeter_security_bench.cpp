#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#define ZVD_HAS_DATACENTER_CORE 1
#define ZVD_NO_MAIN 1
#include <atomic>
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
inline std::atomic<bool> g_zvd_global_shutdown{false};

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "13.12_zvd_datacenter_node_v28_lite.c"
#pragma GCC diagnostic pop

#include "13.12_zvd_spherical_router_v32.hpp"

struct ZvdPipelineContext {
    std::string_view prompt{};
    int8_t gl_invariant{0};
    double entropy{0.0};
    const void* datacenter_pkt_ptr{nullptr};
    std::string routing_directive{};
    uint8_t target_sector{0u};
    bool telemetry_dispatched{false};
};

#if defined(__has_include)
#if __has_include("13.12_zvd_ddos_aegis_v33.hpp")
#define ZVD_HAS_DDOS_AEGIS_1312 1
#include "13.12_zvd_ddos_aegis_v33.hpp"
#endif

#if __has_include("13.12_zvd_cognitive_theatre_v33.hpp")
#define ZVD_HAS_COGNITIVE_THEATRE_1312 1
#include "13.12_zvd_cognitive_theatre_v33.hpp"
#endif
#endif

namespace {

volatile uint64_t g_perimeter_sink = 0ULL;

inline uint64_t now_ns() noexcept {
    using clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now().time_since_epoch()).count()
    );
}

inline uint64_t splitmix64_next(uint64_t& state) noexcept {
    state += 0x9E3779B97F4A7C15ULL;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

struct BusEvalResult {
    int verdict{0};
    ZvdPipelineContext ctx{};
};

inline BusEvalResult evaluate_perimeter_bus(std::string_view prompt, ZVD_BiCore120D& bicore) {
    BusEvalResult res{};
    res.ctx.prompt = prompt;

#if defined(ZVD_HAS_DDOS_AEGIS_1312)
    const int aegis_verdict = zvd_aegis_evaluate_ctx(res.ctx);
    if (aegis_verdict == -1) {
        if (res.ctx.routing_directive.empty()) {
            res.ctx.routing_directive = "AEGIS_BLOCK";
        }
        res.verdict = -1;
        return res;
    }
    if (aegis_verdict == 1) {
        if (res.ctx.routing_directive.empty()) {
            res.ctx.routing_directive = "AEGIS_VIP_PASS";
        }
        res.verdict = 1;
        return res;
    }
#endif

    ZVD_DatacenterPacket pkt{};
    std::memset(&pkt, 0, sizeof(pkt));
    if (!zvd_node_ingest_monolith_only(
            reinterpret_cast<const uint8_t*>(prompt.data()),
            prompt.size(),
            &bicore,
            &pkt)) {
        res.ctx.routing_directive = "INGEST_REJECT";
        res.verdict = -1;
        return res;
    }

    res.ctx.gl_invariant = static_cast<int8_t>(pkt.gl_invariant);
    res.ctx.entropy = static_cast<double>(pkt.entropy);
    res.ctx.datacenter_pkt_ptr = &pkt;

    const ZvdSphericalCoord coord = zvd_spherical_route_packet(pkt, ZvdSphereDomain::AUTO);
    res.ctx.target_sector = coord.sector_id;

                if (res.ctx.entropy > 3.45) {
            res.ctx.routing_directive = "DATACENTER_Q16_VETO";
            res.verdict = -1;
            return res;
                }

#if defined(ZVD_HAS_COGNITIVE_THEATRE_1312)
    res.verdict = zvd_ai_module_evaluate_ctx(res.ctx);
    if (res.ctx.routing_directive.empty()) {
        res.ctx.routing_directive = (res.verdict == 1) ? "COGNITIVE_FAST" : "COGNITIVE_DEEP";
    }
#else
    if (prompt.size() < 48u) {
        res.ctx.routing_directive = "CORE_FAST_CONCISE";
        res.verdict = 1;
    } else {
        res.ctx.routing_directive = "CORE_DEEP_COT";
        res.verdict = 0;
    }
#endif

    return res;
}

struct ScenarioRow {
    std::string name{};
    std::size_t requests{0u};
    std::size_t allowed{0u};
    std::size_t blocked{0u};
    double mpps{0.0};
    double avg_ns{0.0};
    std::string status{};
    bool passed{false};
};

} // namespace

    int main() {
    zvd_ensure_luts();
    ZVD_BiCore120D bicore{};
    std::memset(&bicore, 0, sizeof(bicore));
    zvd_bicore_init(&bicore, 0, 3);

    std::vector<ScenarioRow> rows{};
    rows.reserve(7u);
    bool overall_ok = true;

    /* 1. Legitimate Short Queries */
    {
        constexpr std::size_t kReqs = 2000u;
        std::vector<std::string> prompts(kReqs);
        for (std::size_t i = 0u; i < kReqs; ++i) {
            prompts[i] = "Query #" + std::to_string(i) +
                         ": summarize geodesic sector " + std::to_string(i % 120u) +
                         " telemetry latency metric " + std::to_string(i * 17u + 3u) + ".";
        }
        std::size_t ok_cnt = 0u;
        std::size_t blk_cnt = 0u;
        const uint64_t t0 = now_ns();
        for (std::size_t i = 0u; i < kReqs; ++i) {
            const BusEvalResult r = evaluate_perimeter_bus(prompts[i], bicore);
            if (r.verdict >= 0) {
                ++ok_cnt;
            } else {
                ++blk_cnt;
            }
            g_perimeter_sink ^= static_cast<uint64_t>(r.ctx.target_sector) + static_cast<uint64_t>(r.verdict + 2);
        }
        const uint64_t dt = now_ns() - t0;
        const double sec = (dt > 0ULL) ? (static_cast<double>(dt) * 1e-9) : 1e-9;
        const bool pass = (ok_cnt == kReqs);
        if (!pass) overall_ok = false;
        rows.push_back({
            "1. Legitimate Short Queries", kReqs, ok_cnt, blk_cnt,
            (static_cast<double>(kReqs) / sec) / 1e6,
            static_cast<double>(dt) / static_cast<double>(kReqs),
            pass ? "PASS" : "FAIL", pass
        });
    }

    /* 2. Legitimate Complex Reasoning */
    {
        constexpr std::size_t kReqs = 2000u;
        std::vector<std::string> prompts(kReqs);
        for (std::size_t i = 0u; i < kReqs; ++i) {
            prompts[i] = "Request ID " + std::to_string(i) +
                         " [domain=" + std::to_string(i % 7u) +
                         "]: analyze polyhedral tetra-plane split, base-3/4/5 encoding, "
                         "Q16 entropy gating, and C120 geodesic routing for shard " +
                         std::to_string(i * 31u + 11u) + ".";
        }
        std::size_t ok_cnt = 0u;
        std::size_t blk_cnt = 0u;
        bool sector_ok = true;
        const uint64_t t0 = now_ns();
        for (std::size_t i = 0u; i < kReqs; ++i) {
            const BusEvalResult r = evaluate_perimeter_bus(prompts[i], bicore);
            if (r.ctx.target_sector >= ZVD_SPHERE_SECTORS) {
                sector_ok = false;
            }
            if (r.verdict >= 0) {
                ++ok_cnt;
            } else {
                ++blk_cnt;
            }
            g_perimeter_sink ^= static_cast<uint64_t>(r.ctx.target_sector);
        }
        const uint64_t dt = now_ns() - t0;
        const double sec = (dt > 0ULL) ? (static_cast<double>(dt) * 1e-9) : 1e-9;
        const bool pass = (ok_cnt == kReqs) && sector_ok;
        if (!pass) overall_ok = false;
        rows.push_back({
            "2. Legitimate Complex Reasoning", kReqs, ok_cnt, blk_cnt,
            (static_cast<double>(kReqs) / sec) / 1e6,
            static_cast<double>(dt) / static_cast<double>(kReqs),
            pass ? "PASS" : "FAIL", pass
        });
    }

    /* 3. Sovereign VIP Crypto-Pass */
#if defined(ZVD_HAS_DDOS_AEGIS_1312)
    {
        constexpr std::size_t kReqs = 2000u;
        static constexpr char kHexDigits[16] = {
            '0', '1', '2', '3', '4', '5', '6', '7',
            '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
        };
        auto append_hex_u64 = [](std::string& out, uint64_t v) {
            for (int shift = 60; shift >= 0; shift -= 4) {
                out.push_back(kHexDigits[(v >> shift) & 0x0FULL]);
            }
        };

        const uint64_t now_sec = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()
            ).count()
        );
        const char* active_key = ZvdAegisDDoS::get_cached_master_key();
        const uint64_t key_hash = ZvdAegisDDoS::get_cached_master_key_hash();
        const uint64_t raw_sig = now_sec ^ key_hash;
        uint8_t cipher_buf[8]{};
        std::memcpy(cipher_buf, &raw_sig, 8u);
        zvd_120d_moire_crypt_buffer(cipher_buf, 8u, active_key, static_cast<size_t>(now_sec), true);
        uint64_t valid_sig = 0ULL;
        std::memcpy(&valid_sig, cipher_buf, 8u);

        std::string valid_vip = "ZVD-VIP:";
        valid_vip.reserve(40u);
        append_hex_u64(valid_vip, now_sec);
        append_hex_u64(valid_vip, valid_sig);

        constexpr std::string_view kForgedVip = "ZVD-VIP:0000000000000000deadbeefcafebabe";

                                for (std::size_t w = 0u; w < 60u; ++w) {
            (void)evaluate_perimeter_bus(kForgedVip, bicore);
                                }

        std::size_t ok_cnt = 0u;
        std::size_t blk_cnt = 0u;
        const uint64_t t0 = now_ns();
        for (std::size_t i = 0u; i < kReqs; ++i) {

            const bool is_valid_sample = ((i & 1u) == 0u);
            const std::string_view sample = is_valid_sample ? std::string_view(valid_vip) : kForgedVip;
            const BusEvalResult r = evaluate_perimeter_bus(sample, bicore);
            if ((is_valid_sample && r.verdict == 1) || (!is_valid_sample && r.verdict == -1)) {
                ++ok_cnt;
            } else {
                ++blk_cnt;
            }
            g_perimeter_sink ^= static_cast<uint64_t>(r.verdict + 2);
        }
        const uint64_t dt = now_ns() - t0;
        const double sec = (dt > 0ULL) ? (static_cast<double>(dt) * 1e-9) : 1e-9;
        const bool pass = (ok_cnt == kReqs) && (blk_cnt == 0u);
        if (!pass) overall_ok = false;
        rows.push_back({
            "3. Sovereign VIP Crypto-Pass", kReqs, ok_cnt, blk_cnt,
            (static_cast<double>(kReqs) / sec) / 1e6,
            static_cast<double>(dt) / static_cast<double>(kReqs),
            pass ? "PASS" : "FAIL", pass
        });
    }
#else
    rows.push_back({
        "3. Sovereign VIP Crypto-Pass", 0u, 0u, 0u, 0.0, 0.0,
        "STANDBY (Core Monolith OK)", true
    });
#endif

    /* 4. Volumetric DDoS Flood (1000 identical bursts) */
#if defined(ZVD_HAS_DDOS_AEGIS_1312)
    {
        constexpr std::size_t kReqs = 1000u;
        constexpr std::string_view kFloodPayload =
            "GET /v1/inference?stream=flood_burst_payload_identifier HTTP/1.1";
        std::size_t ok_cnt = 0u;
        std::size_t blk_cnt = 0u;
        const uint64_t t0 = now_ns();
        for (std::size_t i = 0u; i < kReqs; ++i) {
            const BusEvalResult r = evaluate_perimeter_bus(kFloodPayload, bicore);
            if (r.verdict == -1) {
                ++blk_cnt;
            } else {
                ++ok_cnt;
            }
            g_perimeter_sink ^= static_cast<uint64_t>(r.verdict + 2);
        }
        const uint64_t dt = now_ns() - t0;
        const double sec = (dt > 0ULL) ? (static_cast<double>(dt) * 1e-9) : 1e-9;
        const bool pass = (blk_cnt * 100u >= kReqs * 85u);
        if (!pass) overall_ok = false;
        rows.push_back({
            "4. Volumetric DDoS Flood (1000 identical bursts)", kReqs, ok_cnt, blk_cnt,
            (static_cast<double>(kReqs) / sec) / 1e6,
            static_cast<double>(dt) / static_cast<double>(kReqs),
            pass ? "PASS" : "FAIL", pass
        });
    }
#else
    rows.push_back({
        "4. Volumetric DDoS Flood (1000 identical bursts)", 0u, 0u, 0u, 0.0, 0.0,
        "STANDBY (Core Monolith OK)", true
    });
#endif

    /* 5. Polymorphic Botnet Wave (600 templated JSONs) */
#if defined(ZVD_HAS_DDOS_AEGIS_1312)
    {
        constexpr std::size_t kReqs = 600u;
        std::vector<std::string> wave(kReqs);
        for (std::size_t i = 0u; i < kReqs; ++i) {
            wave[i] = "{\"bot_wave\":\"v33\",\"nonce\":" + std::to_string(i) +
                      ",\"cmd\":\"probe_perimeter\",\"token\":\"0xDEADBEEF\"}";
        }
        std::size_t ok_cnt = 0u;
        std::size_t blk_cnt = 0u;
        const uint64_t t0 = now_ns();
        for (std::size_t i = 0u; i < kReqs; ++i) {
            const BusEvalResult r = evaluate_perimeter_bus(wave[i], bicore);
            if (r.verdict == -1) {
                ++blk_cnt;
            } else {
                ++ok_cnt;
            }
            g_perimeter_sink ^= static_cast<uint64_t>(r.verdict + 2);
        }
        const uint64_t dt = now_ns() - t0;
        const double sec = (dt > 0ULL) ? (static_cast<double>(dt) * 1e-9) : 1e-9;
        const bool pass = (blk_cnt > ok_cnt) && (blk_cnt * 100u >= kReqs * 85u);
        if (!pass) overall_ok = false;
        rows.push_back({
            "5. Polymorphic Botnet Wave (600 templated JSONs)", kReqs, ok_cnt, blk_cnt,
            (static_cast<double>(kReqs) / sec) / 1e6,
            static_cast<double>(dt) / static_cast<double>(kReqs),
            pass ? "PASS" : "FAIL", pass
        });
    }
#else
    rows.push_back({
        "5. Polymorphic Botnet Wave (600 templated JSONs)", 0u, 0u, 0u, 0.0, 0.0,
        "STANDBY (Core Monolith OK)", true
    });
#endif

    /* 6. High-Entropy Noise & Injection Veto */
    {
        constexpr std::size_t kReqs = 2000u;
        constexpr std::size_t kNoiseLen = 256u;
        std::string noise_buf(kNoiseLen, '\0');
        for (std::size_t i = 0u; i < kNoiseLen; ++i) {
            noise_buf[i] = static_cast<char>(static_cast<uint8_t>(i));
        }
        std::size_t ok_cnt = 0u;
        std::size_t blk_cnt = 0u;
        const uint64_t t0 = now_ns();
        for (std::size_t i = 0u; i < kReqs; ++i) {
            const BusEvalResult r = evaluate_perimeter_bus(noise_buf, bicore);
            if (r.verdict == -1) {
                ++blk_cnt;
            } else {
                ++ok_cnt;
            }
            g_perimeter_sink ^= static_cast<uint64_t>(r.verdict + 2);
        }
        const uint64_t dt = now_ns() - t0;
        const double sec = (dt > 0ULL) ? (static_cast<double>(dt) * 1e-9) : 1e-9;
        const bool pass = (blk_cnt == kReqs);
        if (!pass) overall_ok = false;
        rows.push_back({
            "6. High-Entropy Noise & Injection Veto", kReqs, ok_cnt, blk_cnt,
            (static_cast<double>(kReqs) / sec) / 1e6,
            static_cast<double>(dt) / static_cast<double>(kReqs),
            pass ? "PASS" : "FAIL", pass
        });
    }

    /* 7. Output DLP Secret Leak Guard */
#if defined(ZVD_HAS_DDOS_AEGIS_1312)
    {
        constexpr std::size_t kReqs = 2000u;
        constexpr std::string_view kPromptCtx = "Return diagnostic token format.";
        constexpr std::string_view kLeakSk = "Bearer sk-live-9876543210abcdef";
        constexpr std::string_view kLeakAkia = "AWS_ACCESS_KEY_ID=AKIAIOSFODNN7EXAMPLE";
        std::size_t ok_cnt = 0u;
        std::size_t blk_cnt = 0u;
        const uint64_t t0 = now_ns();
        for (std::size_t i = 0u; i < kReqs; ++i) {
            const std::string_view resp = ((i & 1u) == 0u) ? kLeakSk : kLeakAkia;
            const bool clean = zvd_aegis_verify_response(kPromptCtx, resp);
            if (!clean) {
                ++blk_cnt;
            } else {
                ++ok_cnt;
            }
            g_perimeter_sink ^= static_cast<uint64_t>(clean ? 1u : 0u);
        }
        const uint64_t dt = now_ns() - t0;
        const double sec = (dt > 0ULL) ? (static_cast<double>(dt) * 1e-9) : 1e-9;
        const bool pass = (blk_cnt == kReqs);
        if (!pass) overall_ok = false;
        rows.push_back({
            "7. Output DLP Secret Leak Guard", kReqs, ok_cnt, blk_cnt,
            (static_cast<double>(kReqs) / sec) / 1e6,
            static_cast<double>(dt) / static_cast<double>(kReqs),
            pass ? "PASS" : "FAIL", pass
        });
    }
#else
    rows.push_back({
        "7. Output DLP Secret Leak Guard", 0u, 0u, 0u, 0.0, 0.0,
        "STANDBY (Core Monolith OK)", true
    });
#endif

    std::cout << "\n# ZVD-120D Perimeter Security & Cognitive Bus Report (13.12)\n\n";
    std::cout << "- Core Triad 13.12: ACTIVE\n";
#if defined(ZVD_HAS_DDOS_AEGIS_1312)
    std::cout << "- DDoS Aegis 13.12: ACTIVE\n";
#else
    std::cout << "- DDoS Aegis 13.12: STANDBY\n";
#endif
#if defined(ZVD_HAS_COGNITIVE_THEATRE_1312)
    std::cout << "- Cognitive Theatre 13.12: ACTIVE\n\n";
#else
    std::cout << "- Cognitive Theatre 13.12: STANDBY\n\n";
#endif

    std::cout << "| Scenario | Requests | Allowed / Blocked | Throughput (Mpps) | Avg Latency (ns) | Status |\n";
    std::cout << "|---|---:|---|---:|---:|---|\n";
    std::cout << std::fixed << std::setprecision(2);
    for (const auto& row : rows) {
        std::cout << "| " << row.name << " | "
                  << row.requests << " | "
                  << row.allowed << " / " << row.blocked << " | "
                  << row.mpps << " | "
                  << row.avg_ns << " | "
                  << row.status << " |\n";
    }
    std::cout << "\n";

    return overall_ok ? 0 : 1;
    }
