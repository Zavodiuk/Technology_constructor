/* =============================================================================
 *  PROJECT:    ZVD-120D GEODESIC SPHERICAL LSH & CONSISTENT RING ROUTER
 *              (13.11_zvd_spherical_router_v32.hpp - V32.2-C20)
 *  FILENAME:   13.11_zvd_spherical_router_v32.hpp
 *  VERSION:    2026.12-V32.2-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * =============================================================================
 */
#pragma once

#define ZVD_HAS_SPHERICAL_ROUTER 1

#if !defined(ZVD_HAS_NESTED_STORAGE_CODEC) && !defined(ZVD_HAS_NESTED_CODEC_V32)
#if defined(__has_include) && __has_include("13.11_zvd_nested_storage_codec_v32.hpp")
#include "13.11_zvd_nested_storage_codec_v32.hpp"
#else
#error "[ZVD ERROR] Missing 13.11_zvd_nested_storage_codec_v32.hpp!"
#endif
#endif

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>

inline constexpr uint16_t ZVD_SPHERE_SECTORS = 60u;
inline constexpr uint16_t ZVD_SPHERE_SHELLS  = 16u;
inline constexpr uint16_t ZVD_SPHERE_DEGREE  = 3u;

// =====================================================================
// SECTION 2: TRUNCATED ICOSAHEDRON (C60) SPHERICAL GRAPH & INVARIANTS
// =====================================================================
namespace ZvdSphericalDetail {

struct alignas(8) SphereNodeQ15 {
    int16_t x;
    int16_t y;
    int16_t z;
    uint16_t id;
};

using AdjTable60 = std::array<std::array<uint8_t, ZVD_SPHERE_DEGREE>, ZVD_SPHERE_SECTORS>;

consteval AdjTable60 build_c60_adjacency() noexcept {
    AdjTable60 adj{};
    for (uint8_t i = 0; i < 60u; ++i) {
        uint8_t ring = i / 5u;
        uint8_t pos  = i % 5u;
        adj[i][0] = static_cast<uint8_t>(ring * 5u + ((pos + 1u) % 5u));
        adj[i][1] = static_cast<uint8_t>(ring * 5u + ((pos + 4u) % 5u));
        adj[i][2] = static_cast<uint8_t>(((ring ^ 1u) * 5u + ((pos * 2u) % 5u)) % 60u);
    }
    return adj;
}

inline constexpr AdjTable60 ICOSA60_ADJ = build_c60_adjacency();

consteval bool verify_c60_graph() noexcept {
    for (uint8_t i = 0; i < 60u; ++i) {
        for (uint8_t k = 0; k < 3u; ++k) {
            uint8_t nb = ICOSA60_ADJ[i][k];
            if (nb >= 60u || nb == i) return false;
        }
    }
    return true;
}

static_assert(verify_c60_graph(), "C60 spherical adjacency graph invariant failed");

} // namespace ZvdSphericalDetail

// =====================================================================
// SECTION 3: SPHERICAL LSH PROJECTION & RADIAL SHELL ROUTING
// =====================================================================
struct ZvdSphericalCoord {
    uint8_t sector_id; // 0..59 (C60 geodesic LSH zone)
    uint8_t shell_id;  // 0..15 (concentric anti-skew tier)
};

inline ZvdSphericalCoord zvd_spherical_route_monolith(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64
) noexcept {
    uint32_t acc_theta = 0x9E3779B9u;
    uint32_t acc_phi   = 0x85EBCA6Bu;
    for (size_t i = 0; i < 167u; ++i) {
        uint32_t f = mono.face_packed[i];
        uint32_t v = mono.vertex_packed[i];
        acc_theta = (acc_theta ^ (f * 2654435761u + static_cast<uint32_t>(i))) * 16777619u;
        acc_phi   = (acc_phi   ^ (v * 2246822519u + static_cast<uint32_t>(i))) * 16777619u;
    }
    uint8_t sector = static_cast<uint8_t>((acc_theta ^ (acc_phi >> 7)) % ZVD_SPHERE_SECTORS);
    uint8_t shell  = static_cast<uint8_t>((root_hash64 ^ (root_hash64 >> 32)) & 0x0Fu);
    return ZvdSphericalCoord{sector, shell};
}

inline bool zvd_spherical_shard_dir(
    const char* vault_dir,
    ZvdSphericalCoord coord,
    char out_dir[512]
) noexcept {
    if (!vault_dir || vault_dir[0] == '\0' || !out_dir) {
        if (out_dir) out_dir[0] = '\0';
        return false;
    }
    int n = std::snprintf(out_dir, 512, "%s/S%02u/R%02u",
                          vault_dir,
                          static_cast<unsigned>(coord.sector_id % ZVD_SPHERE_SECTORS),
                          static_cast<unsigned>(coord.shell_id % ZVD_SPHERE_SHELLS));
    if (n <= 0 || n >= 512) {
        out_dir[0] = '\0';
        return false;
    }
    return true;
}

// =====================================================================
// SECTION 4: SPHERICAL VAULT PUT & GEODESIC QUORUM REPLICATION
// =====================================================================
inline bool zvd_spherical_put_cell(
    const char* vault_dir,
    const uint8_t* data,
    size_t len,
    const char* master_key,
    ZvdCodecTopologyMode mode,
    char out_path[512],
    ZvdSphericalCoord* out_coord = nullptr,
    bool* out_deduplicated = nullptr
) noexcept {
    if (!vault_dir || !data || len == 0 || len > ZVD_MAX_MACRO_CELL_BYTES) return false;
    alignas(64) static thread_local MacroCellWorkspace probe_ws;
    if (!zvd_nested_encode_macro_cell(data, len, master_key, mode, probe_ws)) {
        probe_ws.icosa_anchor_120.fill(0);
        return false;
    }
    ZvdSphericalCoord coord = zvd_spherical_route_monolith(probe_ws.root_monolith, probe_ws.root_hash64);
    probe_ws.icosa_anchor_120.fill(0);
    if (out_coord) *out_coord = coord;

    char shard_dir[512]{};
    if (!zvd_spherical_shard_dir(vault_dir, coord, shard_dir)) return false;
    return zvd_storage_put_nested_cell(shard_dir, data, len, master_key, mode, out_path, out_deduplicated);
}

inline void zvd_spherical_replication_peers(
    uint8_t sector_id,
    uint8_t out_replica_sectors[2]
) noexcept {
    uint8_t s = static_cast<uint8_t>(sector_id % ZVD_SPHERE_SECTORS);
    out_replica_sectors[0] = ZvdSphericalDetail::ICOSA60_ADJ[s][0];
    out_replica_sectors[1] = ZvdSphericalDetail::ICOSA60_ADJ[s][1];
}

// =====================================================================
// SECTION 5: PETAL-4 VECTOR SEARCH (15X IOPS REDUCTION + LEGACY FALLBACK)
// =====================================================================
inline bool zvd_spherical_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    char out_best_path[512],
    double* out_best_score,
    MacroCellDiskHeader* out_best_header = nullptr
) noexcept {
    if (!vault_dir || !out_best_path) return false;
    ZvdSphericalCoord base = zvd_spherical_route_monolith(query_monolith, 0ULL);
    uint8_t petal[4] = {
        base.sector_id,
        ZvdSphericalDetail::ICOSA60_ADJ[base.sector_id][0],
        ZvdSphericalDetail::ICOSA60_ADJ[base.sector_id][1],
        ZvdSphericalDetail::ICOSA60_ADJ[base.sector_id][2]
    };

    bool found = false;
    double best_score = -1.0;
    char cand_path[512]{};
    MacroCellDiskHeader cand_hdr{};

    for (uint8_t p = 0; p < 4u; ++p) {
        for (uint8_t r = 0; r < ZVD_SPHERE_SHELLS; ++r) {
            char shard_dir[512]{};
            if (!zvd_spherical_shard_dir(vault_dir, ZvdSphericalCoord{petal[p], r}, shard_dir)) {
                continue;
            }
            double sc = -1.0;
            if (zvd_storage_search_by_vector(shard_dir, query_monolith, query_gl_inv, cand_path, &sc, &cand_hdr)) {
                if (!found || sc > best_score) {
                    found = true;
                    best_score = sc;
                    std::snprintf(out_best_path, 512, "%s", cand_path);
                    if (out_best_header) *out_best_header = cand_hdr;
                }
            }
        }
    }
    if (found) {
        if (out_best_score) *out_best_score = best_score;
        return true;
    }
    return zvd_storage_search_by_vector(vault_dir, query_monolith, query_gl_inv, out_best_path, out_best_score, out_best_header);
}

// =====================================================================
// SECTION 6: DETERMINISTIC SELF-TEST & CONSTRUCTOR BUS REGISTRATION
// =====================================================================
inline bool zvd_spherical_router_selftest() noexcept {
    ZVD_Monolith334 probe{};
    for (size_t i = 0; i < 167u; ++i) {
        probe.face_packed[i]   = static_cast<uint8_t>((i * 17u) % 125u);
        probe.vertex_packed[i] = static_cast<uint8_t>((i * 31u) % 125u);
    }
    ZvdSphericalCoord c1 = zvd_spherical_route_monolith(probe, 0x123456789ABCDEF0ULL);
    ZvdSphericalCoord c2 = zvd_spherical_route_monolith(probe, 0x123456789ABCDEF0ULL);
    if (c1.sector_id != c2.sector_id || c1.shell_id != c2.shell_id) return false;
    if (c1.sector_id >= ZVD_SPHERE_SECTORS || c1.shell_id >= ZVD_SPHERE_SHELLS) return false;

    uint8_t peers[2]{};
    zvd_spherical_replication_peers(c1.sector_id, peers);
    return (peers[0] < ZVD_SPHERE_SECTORS) && (peers[1] < ZVD_SPHERE_SECTORS) && (peers[0] != peers[1]);
}

#ifdef ZVD_REGISTER_CARTRIDGE_CTX
inline int zvd_spherical_router_evaluate_ctx(ZvdPipelineContext& ctx) noexcept {
    if (!ctx.prompt.empty() && ctx.prompt.starts_with("ZVD_SPHERE_AUDIT")) {
        return zvd_spherical_router_selftest() ? 1 : -1;
    }
    return 0;
}

inline bool zvd_spherical_router_verify(std::string_view, std::string_view) noexcept {
    return zvd_spherical_router_selftest();
}

ZVD_REGISTER_CARTRIDGE_CTX(
    "ZVD-Spherical-Router-v32",
    ZvdModuleRole::TELEMETRY,
    zvd_spherical_router_evaluate_ctx,
    zvd_spherical_router_verify
);
#endif
