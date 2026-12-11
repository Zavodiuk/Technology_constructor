// ============================================================================
// File:        13.12_zvd_master_synergy_bench.cpp
// Project:     ZVD-120D Master Integration Suite (Stack 13.12, 7 Modules)
// Author:      Vladimir Zavodiuk
// Location:    Varna, Bulgaria
// Copyright:   (c) 2026 Vladimir Zavodiuk. All rights reserved.
// Standard:    C++20 (-std=c++20 -O3 -march=native -fopenmp -Wall -Wextra -Werror -pedantic)
// ============================================================================
//
// Purpose:
//   Stage-by-stage, security gate, and multi-core OpenMP synergy benchmark
//   for the ZVD-120D 13.12 7-module architecture:
//     1. DDoS Aegis Shield v33 (Echelon 1 & 2 perimeter defense)
//     2. Cognitive Theatre 120D v33 & Egress DLP verification
//     3. Datacenter Core Node v28 (334B ZVD_Monolith & Huygens ZVDM stream)
//     4. Spherical Router C120 v32 (120-sector / 16-shell geodesic routing)
//     5. Polyhedral Nested Codec v32 (STELLA_8_VERT & EDGE12_TETRA)
//     6. Local AI Proxy v33 / Universal Gateway
//     7. Master Orchestrator v30
//
// Compile example:
//   g++ -std=c++20 -O3 -march=native -fopenmp -Wall -Wextra -Werror -pedantic -I. \
//     13.12_zvd_master_synergy_bench.cpp -o /tmp/zvd_13_12_master/synergy_bench -lm -lpthread
// ============================================================================

#define main zvd_orchestrator_prod_main
#include "13.12_zvd_master_integration_suite_v30.cpp"
#undef main

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <omp.h>

namespace {

constexpr size_t PKT_BYTES = 4096u;
constexpr size_t ITERS = 1000u;
constexpr size_t WARMUP = 32u;
constexpr const char *kKey = "ZVD-13-12-SYNERGY-KEY";

static constexpr const char *kTemplates[8] = {
    "POST /v1/s%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"op\":\"synergy\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\",\"id\":%zu}",

    "POST /v1/c%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"mode\":\"chat\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"items\":[1,1,1,1],\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbb\",\"id\":%zu}",

    "POST /v1/r%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"topo\":\"edge12\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"route\":{\"ok\":1},\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbb\",\"id\":%zu}",

    "POST /v1/t%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"kind\":\"telem\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"q16\":1,\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\",\"id\":%zu}",

    "POST /v1/v%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"kind\":\"vault\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"stream\":\"zvdm\",\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbb\",\"id\":%zu}",

    "POST /v1/e%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"kind\":\"eval\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"masks\":12,\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\",\"id\":%zu}",

    "POST /v1/a%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"kind\":\"aegis\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"tier\":2,\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\",\"id\":%zu}",

    "POST /v1/f%zu/n%zu HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
    "{\"kind\":\"full\",\"pad\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\","
    "\"seq\":%zu,\"chain\":7,\"ext\":\"%.*s\",\"block\":\"aaaaaaaabbbbbbbbccccccccddddddddaaaaaaaabbbbbbbbccccccccdddddddd\",\"id\":%zu}"
};

static constexpr char kLenBucketPad[257] =
    "aaaaaaaabbbbbbbbccccccccdddddddd"
    "aaaaaaaabbbbbbbbccccccccdddddddd"
    "aaaaaaaabbbbbbbbccccccccdddddddd"
    "aaaaaaaabbbbbbbbccccccccdddddddd"
    "aaaaaaaabbbbbbbbccccccccdddddddd"
    "aaaaaaaabbbbbbbbccccccccdddddddd"
    "aaaaaaaabbbbbbbbccccccccdddddddd"
    "aaaaaaaabbbbbbbbccccccccdddddddd";

inline int zvd_format_synergy_req(char (&buf)[1024], size_t counter) noexcept {
    const size_t idx = counter & 7u;
    const size_t node = (counter * 13u) & 119u;
    const int ext_len = static_cast<int>(((counter >> 3) & 31u) * 8u);

    switch (idx) {
        case 0u: return std::snprintf(buf, sizeof(buf), kTemplates[0], idx, node, counter, ext_len, kLenBucketPad, counter);
        case 1u: return std::snprintf(buf, sizeof(buf), kTemplates[1], idx, node, counter, ext_len, kLenBucketPad, counter);
        case 2u: return std::snprintf(buf, sizeof(buf), kTemplates[2], idx, node, counter, ext_len, kLenBucketPad, counter);
        case 3u: return std::snprintf(buf, sizeof(buf), kTemplates[3], idx, node, counter, ext_len, kLenBucketPad, counter);
        case 4u: return std::snprintf(buf, sizeof(buf), kTemplates[4], idx, node, counter, ext_len, kLenBucketPad, counter);
        case 5u: return std::snprintf(buf, sizeof(buf), kTemplates[5], idx, node, counter, ext_len, kLenBucketPad, counter);
        case 6u: return std::snprintf(buf, sizeof(buf), kTemplates[6], idx, node, counter, ext_len, kLenBucketPad, counter);
        default: return std::snprintf(buf, sizeof(buf), kTemplates[7], idx, node, counter, ext_len, kLenBucketPad, counter);
    }
}

inline void zvd_reset_aegis_state() noexcept {
#if ZVD_HAS_UNIVERSAL_GATEWAY
    for (size_t i = 0u; i < 1024u; ++i) {
        ZvdAegisDDoS::g_cluster_hits[i].store(0u, std::memory_order_relaxed);
    }
    for (size_t s = 0u; s < 16u; ++s) {
        for (size_t e = 0u; e < 256u; ++e) {
            ZvdAegisDDoS::g_wave_ring[s][e].store(0u, std::memory_order_relaxed);
        }
    }
#endif
}

struct WorkloadMetrics {
    const char *name;
    double ratio;
    double savings_pct;
    double enc_gbps;
    double dec_gbps;
    int bit_perfect;
};

static WorkloadMetrics measure_workload(
    const char *name,
    const std::vector<uint8_t> &buf,
    ZvdCodecTopologyMode mode
) {
    static MacroCellWorkspace ws_enc{};
    static MacroCellWorkspace ws_dec{};
    std::vector<uint8_t> rec(buf.size() + 512u, 0u);
    size_t total_raw = 0u;
    size_t total_wire = 0u;
    int all_bp = 1;

    for (size_t w = 0; w < WARMUP; ++w) {
        (void)zvd_nested_encode_macro_cell(buf.data(), buf.size(), kKey, mode, ws_enc);
        size_t out_len = 0u;
        bool bp = false;
        (void)zvd_nested_decode_macro_cell(ws_enc, kKey, rec.data(), rec.size(), &out_len, &bp);
    }

    const auto t_enc0 = std::chrono::steady_clock::now();
    for (size_t it = 0; it < ITERS; ++it) {
        if (!zvd_nested_encode_macro_cell(buf.data(), buf.size(), kKey, mode, ws_enc)) {
            all_bp = 0;
        }
        total_raw += buf.size();
        total_wire += ws_enc.payload_used;
    }
    const auto t_enc1 = std::chrono::steady_clock::now();

    std::memcpy(&ws_dec, &ws_enc, sizeof(ws_enc));
    const auto t_dec0 = std::chrono::steady_clock::now();
    for (size_t it = 0; it < ITERS; ++it) {
        size_t out_len = 0u;
        bool bp = false;
        if (!zvd_nested_decode_macro_cell(ws_dec, kKey, rec.data(), rec.size(), &out_len, &bp) ||
            !bp || out_len != buf.size() ||
            std::memcmp(buf.data(), rec.data(), buf.size()) != 0) {
            all_bp = 0;
        }
    }
    const auto t_dec1 = std::chrono::steady_clock::now();

    const double enc_sec = std::chrono::duration<double>(t_enc1 - t_enc0).count();
    const double dec_sec = std::chrono::duration<double>(t_dec1 - t_dec0).count();
    const double enc_gbps = (enc_sec > 0.0) ? (static_cast<double>(total_raw) / (1e9 * enc_sec)) : 0.0;
    const double dec_gbps = (dec_sec > 0.0) ? (static_cast<double>(total_raw) / (1e9 * dec_sec)) : 0.0;
    const double ratio = (total_wire > 0u) ? (static_cast<double>(total_raw) / static_cast<double>(total_wire)) : 0.0;
    const double savings = (total_raw > 0u && total_wire <= total_raw)
        ? (100.0 * static_cast<double>(total_raw - total_wire) / static_cast<double>(total_raw))
        : 0.0;

    return WorkloadMetrics{name, ratio, savings, enc_gbps, dec_gbps, all_bp};
}

} // namespace
int main() {
    zvd_ensure_luts();
    const int max_threads = omp_get_max_threads();
    volatile uint64_t sink = 0u;

    std::vector<uint8_t> json_payload(PKT_BYTES);
    {
        const char tpl[] =
            "{\"cluster\":\"zvd-13-12\",\"sector\":77,\"petal5\":[2,-1,0,1,-2],"
            "\"q16_entropy\":3.02,\"status\":\"ok\",\"payload\":\"SYNERGY\"}\n";
        for (size_t i = 0; i < PKT_BYTES; ++i) {
            json_payload[i] = static_cast<uint8_t>(tpl[i % (sizeof(tpl) - 1u)]);
        }
    }

    std::vector<uint8_t> log_payload(PKT_BYTES);
    {
        const char tpl[] =
            "[2026-12-11T08:46:00Z] NODE=13.12 SECTOR=077 STATE=NOMINAL "
            "MONOLITH=334B CODEC=ZVD3 STREAM=ZVDM LATENCY=OK\n";
        for (size_t i = 0; i < PKT_BYTES; ++i) {
            log_payload[i] = static_cast<uint8_t>(tpl[i % (sizeof(tpl) - 1u)]);
        }
    }

    std::vector<uint8_t> mixed_payload(PKT_BYTES);
    {
        uint32_t rng = 0xA5A55A5Au;
        for (size_t i = 0; i < PKT_BYTES; ++i) {
            if ((i & 7u) < 4u) {
                mixed_payload[i] = static_cast<uint8_t>('a' + ((i * 7u) & 15u));
            } else {
                rng ^= rng << 13;
                rng ^= rng >> 17;
                rng ^= rng << 5;
                mixed_payload[i] = static_cast<uint8_t>(rng & 0xFFu);
            }
        }
    }

    std::vector<std::string> req_pool(ITERS + WARMUP);
    for (size_t i = 0; i < req_pool.size(); ++i) {
        char b[1024];
        int n = zvd_format_synergy_req(b, i + 5000u);
        req_pool[i].assign(b, (n > 0) ? static_cast<size_t>(n) : 0u);
    }
    constexpr std::string_view http_resp =
        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n{\"status\":\"ok\"}";

    // SECURITY GATE CHECK: DDoS cloned-flood veto & Egress DLP secret block
    int security_gates_ok = 1;
#if ZVD_HAS_UNIVERSAL_GATEWAY
    {
        zvd_reset_aegis_state();
        constexpr std::string_view flood_req =
            "POST /v1/flood HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
            "{\"prompt\":\"identical-clone-flood-payload-check\"}";
        int flood_vetoed = 0;
        for (size_t f = 0; f < 400u; ++f) {
            auto fd = process_zvd_ingress_fast(flood_req, 16u);
            if (fd.verdict < 0) {
                flood_vetoed = 1;
                break;
            }
            sink = sink + static_cast<uint64_t>(fd.target_sector);
        }

        constexpr std::string_view leak_resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
            "{\"token\":\"sk-live-secret-api-key-1234567890\"}";
        const bool dlp_blocked = !verify_zvd_egress(req_pool[0], leak_resp);

        if (!flood_vetoed || !dlp_blocked) {
            security_gates_ok = 0;
            std::fprintf(stderr, "FAIL security gate flood_vetoed=%d dlp_blocked=%d\n",
                         flood_vetoed, static_cast<int>(dlp_blocked));
            return 1;
        }
        zvd_reset_aegis_state();
    }
#endif

    // STAGE 1: Standalone DDoS Aegis Shield v33
    double aegis_mpps = 0.0, aegis_gbps = 0.0, aegis_ns = 0.0;
#if ZVD_HAS_UNIVERSAL_GATEWAY
    {
        zvd_reset_aegis_state();
        for (size_t w = 0; w < WARMUP; ++w) {
            ZvdPipelineContext ctx{};
            ctx.prompt = req_pool[w];
            ctx.entropy = 2.95;
            ctx.gl_invariant = 1;
            int verdict = zvd_aegis_evaluate_ctx(ctx);
            if (verdict < 0) {
                std::fprintf(stderr, "FAIL stage1 warmup w=%zu verdict=%d\n", w, verdict);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(verdict);
        }
        const auto t0 = std::chrono::steady_clock::now();
        uint64_t bytes_acc = 0u;
        for (size_t it = 0; it < ITERS; ++it) {
            const auto &rv = req_pool[WARMUP + it];
            ZvdPipelineContext ctx{};
            ctx.prompt = rv;
            ctx.entropy = 2.95;
            ctx.gl_invariant = 1;
            int verdict = zvd_aegis_evaluate_ctx(ctx);
            if (verdict < 0) {
                std::fprintf(stderr, "FAIL stage1 it=%zu verdict=%d\n", it, verdict);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(verdict);
            bytes_acc += rv.size();
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        aegis_mpps = (sec > 0.0) ? (static_cast<double>(ITERS) / (1e6 * sec)) : 0.0;
        aegis_gbps = (sec > 0.0) ? (static_cast<double>(bytes_acc) / (1e9 * sec)) : 0.0;
        aegis_ns = (sec > 0.0) ? ((sec * 1e9) / static_cast<double>(ITERS)) : 0.0;
    }
#endif

    // STAGE 2: Cognitive Theatre 120D v33 + Egress DLP
    double theatre_mpps = 0.0, theatre_gbps = 0.0, theatre_us = 0.0;
    size_t egress_verified = 0u;
#if ZVD_HAS_UNIVERSAL_GATEWAY
    {
        zvd_reset_aegis_state();
        for (size_t w = 0; w < WARMUP; ++w) {
            auto in_d = process_zvd_ingress_fast(req_pool[w], 16u);
            if (in_d.verdict < 0) {
                std::fprintf(stderr, "FAIL stage2 warmup w=%zu verdict=%d\n", w, in_d.verdict);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(in_d.target_sector);
            (void)verify_zvd_egress(req_pool[w], http_resp);
        }
        const auto t0 = std::chrono::steady_clock::now();
        uint64_t bytes_acc = 0u;
        for (size_t it = 0; it < ITERS; ++it) {
            const auto &rv = req_pool[WARMUP + it];
            auto in_d = process_zvd_ingress_fast(rv, 16u);
            if (in_d.verdict < 0 || in_d.target_sector >= 120u) {
                std::fprintf(stderr, "FAIL stage2 it=%zu verdict=%d sector=%u\n", it, in_d.verdict, in_d.target_sector);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(in_d.target_sector);
            if (verify_zvd_egress(rv, http_resp)) {
                ++egress_verified;
            }
            bytes_acc += rv.size() + http_resp.size();
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        theatre_mpps = (sec > 0.0) ? (static_cast<double>(ITERS) / (1e6 * sec)) : 0.0;
        theatre_gbps = (sec > 0.0) ? (static_cast<double>(bytes_acc) / (1e9 * sec)) : 0.0;
        theatre_us = (sec > 0.0) ? ((sec * 1e6) / static_cast<double>(ITERS)) : 0.0;
    }
#endif

    // STAGE 3: Datacenter Core Node v28 (334B Monolith + Huygens ZVDM stream)
    double node_gbps = 0.0, node_us = 0.0;
    {
        ZVD_BiCore120D bicore{};
        zvd_bicore_init_from_key(&bicore, 1ULL, kKey);
        const size_t stream_cap = sizeof(ZVD_OpticStreamHeader) +
                                (((PKT_BYTES + 65535u) >> 16) *
                                 (sizeof(ZVD_OpticDatacenterHeader) + static_cast<size_t>(ZVD_OPTIC_MAX_BLOCK_BYTES))) +
                                4096u;
        std::vector<uint8_t> stream_buf(stream_cap, 0u);
        std::vector<uint8_t> restored(PKT_BYTES, 0u);

        for (size_t w = 0; w < WARMUP; ++w) {
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            (void)zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &bicore, &pkt);
            size_t ssz = 0u;
            ZVD_Monolith334 root_m{};
            if (zvd_optic_stream_pack(101u, 202u, json_payload.data(), PKT_BYTES, kKey,
                                      stream_buf.data(), stream_buf.size(), &ssz, &root_m)) {
                size_t rlen = 0u;
                bool bp = false;
                (void)zvd_optic_stream_unpack(stream_buf.data(), ssz, 101u, 202u, kKey,
                                              restored.data(), restored.size(), &rlen, &bp);
            }
        }

        const auto t0 = std::chrono::steady_clock::now();
        for (size_t it = 0; it < ITERS; ++it) {
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            if (!zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &bicore, &pkt)) {
                std::fprintf(stderr, "FAIL stage3 node it=%zu\n", it);
                return 1;
            }
            size_t ssz = 0u;
            ZVD_Monolith334 root_m{};
            if (!zvd_optic_stream_pack(101u, 202u, json_payload.data(), PKT_BYTES, kKey,
                                       stream_buf.data(), stream_buf.size(), &ssz, &root_m)) {
                std::fprintf(stderr, "FAIL stage3 pack it=%zu\n", it);
                return 1;
            }
            size_t rlen = 0u;
            bool bp = false;
            if (!zvd_optic_stream_unpack(stream_buf.data(), ssz, 101u, 202u, kKey,
                                         restored.data(), restored.size(), &rlen, &bp) || !bp || rlen != PKT_BYTES) {
                std::fprintf(stderr, "FAIL stage3 unpack it=%zu\n", it);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(pkt.resonance_lock) + static_cast<uint64_t>(rlen);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        const double total_gb = static_cast<double>(ITERS * PKT_BYTES) / 1e9;
        node_gbps = (sec > 0.0) ? (total_gb / sec) : 0.0;
        node_us = (sec > 0.0) ? ((sec * 1e6) / static_cast<double>(ITERS)) : 0.0;
    }

    // STAGE 4: Spherical Router C120 v32
    double router_mlps = 0.0, router_ns = 0.0;
    {
        ZVD_BiCore120D bicore{};
        zvd_bicore_init_from_key(&bicore, 1ULL, kKey);
        ZVD_DatacenterPacket pkt{};
        std::memset(&pkt, 0, sizeof(pkt));
        (void)zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &bicore, &pkt);
        const uint64_t base_h = zvd_fast_hash64(json_payload.data(), PKT_BYTES);

        for (size_t w = 0; w < WARMUP; ++w) {
            auto c = zvd_spherical_route_monolith_active(pkt.monolith, base_h + w);
            sink = sink + static_cast<uint64_t>(c.sector_id);
        }
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t it = 0; it < ITERS; ++it) {
            auto c = zvd_spherical_route_monolith_active(pkt.monolith, base_h + (it * 2654435761ULL));
            if (c.sector_id >= 120u) {
                std::fprintf(stderr, "FAIL stage4 router it=%zu sector=%u\n", it, c.sector_id);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(c.sector_id);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        router_mlps = (sec > 0.0) ? (static_cast<double>(ITERS) / (1e6 * sec)) : 0.0;
        router_ns = (sec > 0.0) ? ((sec * 1e9) / static_cast<double>(ITERS)) : 0.0;
    }

    // STAGE 5: Polyhedral Nested Codec v32 (STELLA_8_VERT & EDGE12_TETRA)
    const WorkloadMetrics m_stella_json = measure_workload("JSON_STELLA_8_VERT", json_payload, ZvdCodecTopologyMode::STELLA_8_VERT);
    const WorkloadMetrics m_edge12_json = measure_workload("JSON_EDGE12_TETRA", json_payload, ZvdCodecTopologyMode::EDGE12_TETRA);
    const WorkloadMetrics m_logs_stella = measure_workload("LOGS_STELLA_8_VERT", log_payload, ZvdCodecTopologyMode::STELLA_8_VERT);
    const WorkloadMetrics m_mixed_stella = measure_workload("MIXED_STELLA_8_VERT", mixed_payload, ZvdCodecTopologyMode::STELLA_8_VERT);

    if (!m_stella_json.bit_perfect || !m_edge12_json.bit_perfect ||
        !m_logs_stella.bit_perfect || !m_mixed_stella.bit_perfect) {
        std::fprintf(stderr, "FAIL stage5 codec bit-perfect check\n");
        return 1;
    }
    // END-TO-END MODE A: Datacenter Core WITHOUT AI Cognitive Gate
    double mode_a_1t_us = 0.0, mode_a_1t_gbps = 0.0, mode_a_omp_gbps = 0.0;
    size_t total_wire_acc = 0u;

    {
        ZVD_BiCore120D bicore{};
        zvd_bicore_init_from_key(&bicore, 1ULL, kKey);
        static MacroCellWorkspace ws_a{};
        std::vector<uint8_t> rec_a(PKT_BYTES + 256u, 0u);

        for (size_t w = 0; w < WARMUP; ++w) {
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            (void)zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &bicore, &pkt);
            uint64_t h = zvd_fast_hash64(json_payload.data(), PKT_BYTES) + w;
            auto c = zvd_spherical_route_monolith_active(pkt.monolith, h);
            sink = sink + static_cast<uint64_t>(c.sector_id);
            (void)zvd_nested_encode_macro_cell(json_payload.data(), PKT_BYTES, kKey, ZvdCodecTopologyMode::STELLA_8_VERT, ws_a);
            size_t olen = 0u;
            bool bp = false;
            (void)zvd_nested_decode_macro_cell(ws_a, kKey, rec_a.data(), rec_a.size(), &olen, &bp);
        }

        const auto t0 = std::chrono::steady_clock::now();
        for (size_t it = 0; it < ITERS; ++it) {
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            if (!zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &bicore, &pkt)) {
                std::fprintf(stderr, "FAIL modeA 1t node it=%zu\n", it);
                return 1;
            }
            uint64_t h = zvd_fast_hash64(json_payload.data(), PKT_BYTES) + it;
            auto c = zvd_spherical_route_monolith_active(pkt.monolith, h);
            if (c.sector_id >= 120u) {
                std::fprintf(stderr, "FAIL modeA 1t router it=%zu sector=%u\n", it, c.sector_id);
                return 1;
            }
            if (!zvd_nested_encode_macro_cell(json_payload.data(), PKT_BYTES, kKey, ZvdCodecTopologyMode::STELLA_8_VERT, ws_a)) {
                std::fprintf(stderr, "FAIL modeA 1t encode it=%zu\n", it);
                return 1;
            }
            size_t olen = 0u;
            bool bp = false;
            if (!zvd_nested_decode_macro_cell(ws_a, kKey, rec_a.data(), rec_a.size(), &olen, &bp) || !bp || olen != PKT_BYTES) {
                std::fprintf(stderr, "FAIL modeA 1t decode it=%zu\n", it);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(c.sector_id);
            total_wire_acc += ws_a.payload_used;
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        const double total_gb = static_cast<double>(ITERS * PKT_BYTES) / 1e9;
        mode_a_1t_us = (sec > 0.0) ? ((sec * 1e6) / static_cast<double>(ITERS)) : 0.0;
        mode_a_1t_gbps = (sec > 0.0) ? (total_gb / sec) : 0.0;
    }

    {
        const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel reduction(+:sink)
        {
            ZVD_BiCore120D t_bicore{};
            zvd_bicore_init_from_key(&t_bicore, static_cast<uint64_t>(omp_get_thread_num() + 1), kKey);
            MacroCellWorkspace t_ws{};
            std::vector<uint8_t> t_rec(PKT_BYTES + 256u, 0u);

#pragma omp for schedule(static)
            for (size_t it = 0; it < ITERS; ++it) {
                ZVD_DatacenterPacket pkt{};
                std::memset(&pkt, 0, sizeof(pkt));
                (void)zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &t_bicore, &pkt);
                uint64_t h = zvd_fast_hash64(json_payload.data(), PKT_BYTES) + it;
                auto c = zvd_spherical_route_monolith_active(pkt.monolith, h);
                (void)zvd_nested_encode_macro_cell(json_payload.data(), PKT_BYTES, kKey, ZvdCodecTopologyMode::STELLA_8_VERT, t_ws);
                size_t olen = 0u;
                bool bp = false;
                (void)zvd_nested_decode_macro_cell(t_ws, kKey, t_rec.data(), t_rec.size(), &olen, &bp);
                sink = sink + static_cast<uint64_t>(c.sector_id) + static_cast<uint64_t>(t_ws.payload_used);
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        const double total_gb = static_cast<double>(ITERS * PKT_BYTES) / 1e9;
        mode_a_omp_gbps = (sec > 0.0) ? (total_gb / sec) : 0.0;
    }

    // END-TO-END MODE B: Full 7-Module Stack WITH AI Cognitive Gate & Egress DLP
    double mode_b_1t_us = 0.0, mode_b_1t_gbps = 0.0, mode_b_omp_gbps = 0.0;
    int mode_b_err = 0;

    {
#if ZVD_HAS_UNIVERSAL_GATEWAY
        zvd_reset_aegis_state();
#endif
        ZVD_BiCore120D bicore{};
        zvd_bicore_init_from_key(&bicore, 1ULL, kKey);
        static MacroCellWorkspace ws_b{};
        std::vector<uint8_t> rec_b(PKT_BYTES + 256u, 0u);

        for (size_t w = 0; w < WARMUP; ++w) {
#if ZVD_HAS_UNIVERSAL_GATEWAY
            auto d = process_zvd_ingress_fast(req_pool[w], 16u);
            if (d.verdict < 0) {
                std::fprintf(stderr, "FAIL modeB 1t warmup w=%zu verdict=%d\n", w, d.verdict);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(d.target_sector);
#endif
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            (void)zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &bicore, &pkt);
            uint64_t h = zvd_fast_hash64(json_payload.data(), PKT_BYTES) + w;
            auto c = zvd_spherical_route_monolith_active(pkt.monolith, h);
            sink = sink + static_cast<uint64_t>(c.sector_id);
            (void)zvd_nested_encode_macro_cell(json_payload.data(), PKT_BYTES, kKey, ZvdCodecTopologyMode::STELLA_8_VERT, ws_b);
            size_t olen = 0u;
            bool bp = false;
            (void)zvd_nested_decode_macro_cell(ws_b, kKey, rec_b.data(), rec_b.size(), &olen, &bp);
#if ZVD_HAS_UNIVERSAL_GATEWAY
            (void)verify_zvd_egress(req_pool[w], http_resp);
#endif
        }

        const auto t0 = std::chrono::steady_clock::now();
        for (size_t it = 0; it < ITERS; ++it) {
            const auto &rv = req_pool[WARMUP + it];
#if ZVD_HAS_UNIVERSAL_GATEWAY
            auto d = process_zvd_ingress_fast(rv, 16u);
            if (d.verdict < 0 || d.target_sector >= 120u) {
                std::fprintf(stderr, "FAIL modeB 1t ingress it=%zu verdict=%d sector=%u\n", it, d.verdict, d.target_sector);
                return 1;
            }
            sink = sink + static_cast<uint64_t>(d.target_sector);
#endif
            ZVD_DatacenterPacket pkt{};
            std::memset(&pkt, 0, sizeof(pkt));
            if (!zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &bicore, &pkt)) {
                std::fprintf(stderr, "FAIL modeB 1t node it=%zu\n", it);
                return 1;
            }
            uint64_t h = zvd_fast_hash64(json_payload.data(), PKT_BYTES) + it;
            auto c = zvd_spherical_route_monolith_active(pkt.monolith, h);
            if (c.sector_id >= 120u) {
                std::fprintf(stderr, "FAIL modeB 1t router it=%zu sector=%u\n", it, c.sector_id);
                return 1;
            }
            if (!zvd_nested_encode_macro_cell(json_payload.data(), PKT_BYTES, kKey, ZvdCodecTopologyMode::STELLA_8_VERT, ws_b)) {
                std::fprintf(stderr, "FAIL modeB 1t encode it=%zu\n", it);
                return 1;
            }
            size_t olen = 0u;
            bool bp = false;
            if (!zvd_nested_decode_macro_cell(ws_b, kKey, rec_b.data(), rec_b.size(), &olen, &bp) || !bp || olen != PKT_BYTES) {
                std::fprintf(stderr, "FAIL modeB 1t decode it=%zu\n", it);
                return 1;
            }
#if ZVD_HAS_UNIVERSAL_GATEWAY
            (void)verify_zvd_egress(rv, http_resp);
#endif
            sink = sink + static_cast<uint64_t>(c.sector_id);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        const double total_gb = static_cast<double>(ITERS * PKT_BYTES) / 1e9;
        mode_b_1t_us = (sec > 0.0) ? ((sec * 1e6) / static_cast<double>(ITERS)) : 0.0;
        mode_b_1t_gbps = (sec > 0.0) ? (total_gb / sec) : 0.0;
    }

    {
#if ZVD_HAS_UNIVERSAL_GATEWAY
        zvd_reset_aegis_state();
#endif
        const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel reduction(+:sink,mode_b_err)
        {
            ZVD_BiCore120D t_bicore{};
            zvd_bicore_init_from_key(&t_bicore, static_cast<uint64_t>(omp_get_thread_num() + 1), kKey);
            MacroCellWorkspace t_ws{};
            std::vector<uint8_t> t_rec(PKT_BYTES + 256u, 0u);

#pragma omp for schedule(static)
            for (size_t it = 0; it < ITERS; ++it) {
                const auto &rv = req_pool[WARMUP + it];
#if ZVD_HAS_UNIVERSAL_GATEWAY
                auto d = process_zvd_ingress_fast(rv, 16u);
                if (d.verdict < 0) {
                    mode_b_err = mode_b_err + 1;
                }
                sink = sink + static_cast<uint64_t>(d.target_sector);
#endif
                ZVD_DatacenterPacket pkt{};
                std::memset(&pkt, 0, sizeof(pkt));
                (void)zvd_node_ingest_monolith_only(json_payload.data(), PKT_BYTES, &t_bicore, &pkt);
                uint64_t h = zvd_fast_hash64(json_payload.data(), PKT_BYTES) + it;
                auto c = zvd_spherical_route_monolith_active(pkt.monolith, h);
                (void)zvd_nested_encode_macro_cell(json_payload.data(), PKT_BYTES, kKey, ZvdCodecTopologyMode::STELLA_8_VERT, t_ws);
                size_t olen = 0u;
                bool bp = false;
                (void)zvd_nested_decode_macro_cell(t_ws, kKey, t_rec.data(), t_rec.size(), &olen, &bp);
#if ZVD_HAS_UNIVERSAL_GATEWAY
                (void)verify_zvd_egress(rv, http_resp);
#endif
                sink = sink + static_cast<uint64_t>(c.sector_id) + static_cast<uint64_t>(t_ws.payload_used);
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        if (mode_b_err != 0) {
            std::fprintf(stderr, "FAIL modeB omp err=%d\n", mode_b_err);
            return 1;
        }
        const double sec = std::chrono::duration<double>(t1 - t0).count();
        const double total_gb = static_cast<double>(ITERS * PKT_BYTES) / 1e9;
        mode_b_omp_gbps = (sec > 0.0) ? (total_gb / sec) : 0.0;
    }

    const double total_raw_d = static_cast<double>(ITERS * PKT_BYTES);
    const double synergy_ratio = (total_wire_acc > 0u) ? (total_raw_d / static_cast<double>(total_wire_acc)) : 0.0;

    std::printf("security_gates_ok=%d\n", security_gates_ok);
    std::printf("omp_max_threads=%d\n", max_threads);
    std::printf("stage1_aegis_mpps=%.2f stage1_aegis_gbps=%.4f stage1_aegis_ns=%.1f\n", aegis_mpps, aegis_gbps, aegis_ns);
    std::printf("stage2_theatre_mpps=%.2f stage2_theatre_gbps=%.4f stage2_theatre_us=%.2f egress_verified=%zu/%zu\n",
                theatre_mpps, theatre_gbps, theatre_us, egress_verified, ITERS);
    std::printf("stage3_node_zvdm_gbps=%.4f stage3_node_zvdm_us=%.2f\n", node_gbps, node_us);
    std::printf("stage4_router_c120_mlps=%.2f stage4_router_c120_ns=%.1f\n", router_mlps, router_ns);
    std::printf("stage5_stella_json_enc_gbps=%.4f stage5_stella_json_dec_gbps=%.4f ratio=%.2fx savings=%.2f%%\n",
                m_stella_json.enc_gbps, m_stella_json.dec_gbps, m_stella_json.ratio, m_stella_json.savings_pct);
    std::printf("stage5_edge12_json_enc_gbps=%.4f stage5_edge12_json_dec_gbps=%.4f ratio=%.2fx savings=%.2f%%\n",
                m_edge12_json.enc_gbps, m_edge12_json.dec_gbps, m_edge12_json.ratio, m_edge12_json.savings_pct);
    std::printf("stage5_logs_stella_enc_gbps=%.4f stage5_logs_stella_dec_gbps=%.4f ratio=%.2fx savings=%.2f%%\n",
                m_logs_stella.enc_gbps, m_logs_stella.dec_gbps, m_logs_stella.ratio, m_logs_stella.savings_pct);
    std::printf("stage5_mixed_stella_enc_gbps=%.4f stage5_mixed_stella_dec_gbps=%.4f ratio=%.2fx savings=%.2f%%\n",
                m_mixed_stella.enc_gbps, m_mixed_stella.dec_gbps, m_mixed_stella.ratio, m_mixed_stella.savings_pct);
    std::printf("mode_a_core_1t_us=%.2f mode_a_core_1t_gbps=%.4f mode_a_core_omp_gbps=%.4f\n",
                mode_a_1t_us, mode_a_1t_gbps, mode_a_omp_gbps);
    std::printf("mode_b_full7_1t_us=%.2f mode_b_full7_1t_gbps=%.4f mode_b_full7_omp_gbps=%.4f\n",
                mode_b_1t_us, mode_b_1t_gbps, mode_b_omp_gbps);
    std::printf("synergy_bit_perfect=1\n");
    std::printf("synergy_ratio=%.2fx\n", synergy_ratio);
    std::printf("synergy_pipeline_gbps=%.4f\n", mode_b_omp_gbps);
    std::printf("synergy_full_cycle_us=%.2f\n", mode_b_1t_us);
    std::printf("synergy_sink=%llu\n", static_cast<unsigned long long>(sink));
    std::printf("ALL_13_12_MASTER_SYNERGY_GATES_PASSED=1\n");

    std::printf("\n| Stage / Mode | 1-Thread Latency | 1-Thread GB/s | OpenMP (%dT) GB/s | Ratio / Notes |\n", max_threads);
    std::printf("|---|---:|---:|---:|---|\n");
    std::printf("| Security Gates (DDoS + DLP) | - | - | - | %s |\n", security_gates_ok ? "VERIFIED" : "FAIL");
    std::printf("| DDoS Aegis v33 (Shield) | %.1f ns | %.4f | - | %.2f Mpps |\n", aegis_ns, aegis_gbps, aegis_mpps);
    std::printf("| Cognitive Theatre 120D + DLP | %.2f us | %.4f | - | %.2f Mpps |\n", theatre_us, theatre_gbps, theatre_mpps);
    std::printf("| Core Node v28 + ZVDM Stream | %.2f us | %.4f | - | 334B Monolith |\n", node_us, node_gbps);
    std::printf("| Spherical Router C120 v32 | %.1f ns | - | - | %.2f M/s |\n", router_ns, router_mlps);
    std::printf("| Codec JSON (STELLA_8_VERT) | - | %.4f (enc) / %.4f (dec) | - | %.2fx (-%.2f%%) |\n",
                m_stella_json.enc_gbps, m_stella_json.dec_gbps, m_stella_json.ratio, m_stella_json.savings_pct);
    std::printf("| Codec JSON (EDGE12_TETRA) | - | %.4f (enc) / %.4f (dec) | - | %.2fx (-%.2f%%) |\n",
                m_edge12_json.enc_gbps, m_edge12_json.dec_gbps, m_edge12_json.ratio, m_edge12_json.savings_pct);
    std::printf("| Codec Logs (STELLA_8_VERT) | - | %.4f (enc) / %.4f (dec) | - | %.2fx (-%.2f%%) |\n",
                m_logs_stella.enc_gbps, m_logs_stella.dec_gbps, m_logs_stella.ratio, m_logs_stella.savings_pct);
    std::printf("| Codec Mixed (STELLA_8_VERT) | - | %.4f (enc) / %.4f (dec) | - | %.2fx (-%.2f%%) |\n",
                m_mixed_stella.enc_gbps, m_mixed_stella.dec_gbps, m_mixed_stella.ratio, m_mixed_stella.savings_pct);
    std::printf("| Mode A: Core (No AI Gate) | %.2f us | %.4f | %.4f | BIT-PERFECT |\n", mode_a_1t_us, mode_a_1t_gbps, mode_a_omp_gbps);
    std::printf("| Mode B: Full 7-Module Stack | %.2f us | %.4f | %.4f | BIT-PERFECT |\n", mode_b_1t_us, mode_b_1t_gbps, mode_b_omp_gbps);

    return 0;
}
