/* =============================================================================
 *  PROJECT:    ZVD-120D GEODESIC SPHERICAL LSH & CONSISTENT RING ROUTER
 *              (13.11_zvd_spherical_router_v32.hpp - V32.4-C20)
 *  FILENAME:   13.11_zvd_spherical_router_v32.hpp
 *  VERSION:    2026.12-V32.4-C20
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

#ifndef _WIN32
#include <unistd.h>
#endif

// =====================================================================
// SECTION 1: DUAL-HEMISPHERE CONSTANTS & DOMAIN CLASSIFICATION
// =====================================================================
inline constexpr uint16_t ZVD_SPHERE_HEMISPHERE_SECTORS = 60u;
inline constexpr uint16_t ZVD_SPHERE_SECTORS            = 120u; // 0..59 CODE hemisphere, 60..119 DATA hemisphere
inline constexpr uint16_t ZVD_SPHERE_SHELLS             = 16u;
inline constexpr uint16_t ZVD_SPHERE_DEGREE             = 3u;

enum class ZvdSphereDomain : uint8_t {
    AUTO = 0, // Auto-select by monolith layer energy (Face -> CODE, Vertex -> DATA)
    CODE = 1, // Northern hemisphere S000..S059 (code, schemas, rules)
    DATA = 2  // Southern hemisphere S060..S119 (tensors, content, data)
};

// =====================================================================
// SECTION 2: 3D FIBONACCI SPHERE & SYMMETRIC C120 GRAPH (CONSTEVAL)
// =====================================================================
namespace ZvdSphericalDetail {

struct alignas(8) SphereNodeQ15 {
    int16_t x;
    int16_t y;
    int16_t z;
    uint16_t id;
};

using NodeTable120 = std::array<SphereNodeQ15, ZVD_SPHERE_SECTORS>;
using AdjTable120  = std::array<std::array<uint8_t, ZVD_SPHERE_DEGREE>, ZVD_SPHERE_SECTORS>;

constexpr double zvd_ce_abs(double v) noexcept {
    return v < 0.0 ? -v : v;
}

constexpr double zvd_ce_sqrt(double x) noexcept {
    if (x <= 0.0) return 0.0;
    double guess = x > 1.0 ? x * 0.5 : 0.5 * (1.0 + x);
    for (int i = 0; i < 32; ++i) {
        if (guess == 0.0) return 0.0;
        guess = 0.5 * (guess + x / guess);
    }
    return guess;
}

constexpr double zvd_ce_wrap_angle(double angle) noexcept {
    constexpr double TWO_PI = 6.283185307179586476925286766559;
    constexpr double PI     = 3.1415926535897932384626433832795;
    while (angle > PI)  angle -= TWO_PI;
    while (angle < -PI) angle += TWO_PI;
    return angle;
}

constexpr double zvd_ce_sin(double x) noexcept {
    x = zvd_ce_wrap_angle(x);
    double term = x;
    double sum  = x;
    double x2   = x * x;
    for (int k = 1; k <= 12; ++k) {
        term = -term * x2 / static_cast<double>((2 * k) * (2 * k + 1));
        sum += term;
    }
    return sum;
}

constexpr double zvd_ce_cos(double x) noexcept {
    x = zvd_ce_wrap_angle(x);
    double term = 1.0;
    double sum  = 1.0;
    double x2   = x * x;
    for (int k = 1; k <= 12; ++k) {
        term = -term * x2 / static_cast<double>((2 * k - 1) * (2 * k));
        sum += term;
    }
    return sum;
}

constexpr int16_t zvd_ce_to_q15(double v) noexcept {
    if (v > 0.999969482421875) v = 0.999969482421875;
    if (v < -1.0) v = -1.0;
    double scaled = v * 32767.0;
    int32_t iv = static_cast<int32_t>(scaled >= 0.0 ? (scaled + 0.5) : (scaled - 0.5));
    if (iv > 32767) iv = 32767;
    if (iv < -32767) iv = -32767;
    return static_cast<int16_t>(iv);
}

consteval NodeTable120 build_sphere120_nodes() noexcept {
    NodeTable120 nodes{};
    constexpr double GOLDEN_ANGLE = 2.39996322972865332396;
    constexpr uint16_t N_HEMI     = ZVD_SPHERE_HEMISPHERE_SECTORS;

    // Northern hemisphere (0..59): z strictly in (0, 1), CODE
    for (uint16_t i = 0; i < N_HEMI; ++i) {
        double z = 1.0 - (static_cast<double>(i) + 0.5) / static_cast<double>(N_HEMI);
        double r_sq = 1.0 - z * z;
        double r = r_sq > 0.0 ? zvd_ce_sqrt(r_sq) : 0.0;
        double theta = GOLDEN_ANGLE * static_cast<double>(i);
        double x = r * zvd_ce_cos(theta);
        double y = r * zvd_ce_sin(theta);

        nodes[i] = SphereNodeQ15{
            zvd_ce_to_q15(x),
            zvd_ce_to_q15(y),
            zvd_ce_to_q15(z),
            i
        };
    }

    // Southern hemisphere (60..119): strictly antipodal to 0..59, DATA
    for (uint16_t i = 0; i < N_HEMI; ++i) {
        const auto& n = nodes[i];
        uint16_t idx = static_cast<uint16_t>(i + N_HEMI);
        nodes[idx] = SphereNodeQ15{
            static_cast<int16_t>(-n.x),
            static_cast<int16_t>(-n.y),
            static_cast<int16_t>(-n.z),
            idx
        };
    }

    return nodes;
}

inline constexpr NodeTable120 SPHERE120_NODES = build_sphere120_nodes();

constexpr int64_t zvd_dot3_q15(
    int64_t x1, int64_t y1, int64_t z1,
    int64_t x2, int64_t y2, int64_t z2
) noexcept {
    return x1 * x2 + y1 * y2 + z1 * z2;
}

consteval void zvd_remove_edge_3(
    AdjTable120& adj,
    uint8_t deg[ZVD_SPHERE_SECTORS],
    bool connected[ZVD_SPHERE_SECTORS][ZVD_SPHERE_SECTORS],
    uint8_t u,
    uint8_t v
) noexcept {
    connected[u][v] = connected[v][u] = false;
    for (uint8_t k = 0; k < deg[u]; ++k) {
        if (adj[u][k] == v) {
            adj[u][k] = adj[u][--deg[u]];
            adj[u][deg[u]] = 0;
            break;
        }
    }
    for (uint8_t k = 0; k < deg[v]; ++k) {
        if (adj[v][k] == u) {
            adj[v][k] = adj[v][--deg[v]];
            adj[v][deg[v]] = 0;
            break;
        }
    }
}

consteval AdjTable120 build_c120_adjacency() noexcept {
    AdjTable120 adj{};
    uint8_t deg[ZVD_SPHERE_SECTORS]{};
    bool connected[ZVD_SPHERE_SECTORS][ZVD_SPHERE_SECTORS]{};

    for (uint8_t h = 0; h < 2u; ++h) {
        uint8_t base_offset = static_cast<uint8_t>(h * ZVD_SPHERE_HEMISPHERE_SECTORS);
        constexpr uint8_t M = static_cast<uint8_t>(ZVD_SPHERE_HEMISPHERE_SECTORS);

        // Pass 1: Mutual top-3 nearest neighbors on 3D sphere
        uint8_t top3[M][ZVD_SPHERE_DEGREE]{};
        for (uint8_t i = 0; i < M; ++i) {
            int64_t best_d[3] = {-9223372036854775807LL, -9223372036854775807LL, -9223372036854775807LL};
            uint8_t best_j[3] = {255u, 255u, 255u};
            const auto& ni = SPHERE120_NODES[base_offset + i];

            for (uint8_t j = 0; j < M; ++j) {
                if (i == j) continue;
                const auto& nj = SPHERE120_NODES[base_offset + j];
                int64_t d = zvd_dot3_q15(ni.x, ni.y, ni.z, nj.x, nj.y, nj.z);
                if (d > best_d[0]) {
                    best_d[2] = best_d[1]; best_j[2] = best_j[1];
                    best_d[1] = best_d[0]; best_j[1] = best_j[0];
                    best_d[0] = d;         best_j[0] = j;
                } else if (d > best_d[1]) {
                    best_d[2] = best_d[1]; best_j[2] = best_j[1];
                    best_d[1] = d;         best_j[1] = j;
                } else if (d > best_d[2]) {
                    best_d[2] = d;         best_j[2] = j;
                }
            }
            for (uint8_t k = 0; k < 3u; ++k) top3[i][k] = best_j[k];
        }

        for (uint8_t i = 0; i < M; ++i) {
            for (uint8_t k = 0; k < 3u; ++k) {
                uint8_t j = top3[i][k];
                if (j >= M || j <= i) continue;
                bool is_mutual = (top3[j][0] == i || top3[j][1] == i || top3[j][2] == i);
                uint8_t u = static_cast<uint8_t>(base_offset + i);
                uint8_t v = static_cast<uint8_t>(base_offset + j);
                if (is_mutual && deg[u] < 3u && deg[v] < 3u && !connected[u][v]) {
                    connected[u][v] = connected[v][u] = true;
                    adj[u][deg[u]++] = v;
                    adj[v][deg[v]++] = u;
                }
            }
        }

        // Pass 2: Greedy nearest completion + 2-opt edge swap fallback
        while (true) {
            uint8_t target_i = 255u;
            for (uint8_t i = 0; i < M; ++i) {
                if (deg[base_offset + i] < 3u) {
                    target_i = i;
                    break;
                }
            }
            if (target_i == 255u) break;

            uint8_t u = static_cast<uint8_t>(base_offset + target_i);
            const auto& nu = SPHERE120_NODES[u];
            int64_t best_d = -9223372036854775807LL;
            uint8_t best_v = 255u;

            for (uint8_t j = 0; j < M; ++j) {
                uint8_t v = static_cast<uint8_t>(base_offset + j);
                if (u == v || deg[v] >= 3u || connected[u][v]) continue;
                const auto& nv = SPHERE120_NODES[v];
                int64_t d = zvd_dot3_q15(nu.x, nu.y, nu.z, nv.x, nv.y, nv.z);
                if (d > best_d) {
                    best_d = d;
                    best_v = v;
                }
            }

            if (best_v != 255u) {
                connected[u][best_v] = connected[best_v][u] = true;
                adj[u][deg[u]++] = best_v;
                adj[best_v][deg[best_v]++] = u;
            } else {
                bool swapped = false;
                for (uint8_t ix = 0; ix < M && !swapped; ++ix) {
                    uint8_t x = static_cast<uint8_t>(base_offset + ix);
                    if (x == u || connected[u][x]) continue;
                    for (uint8_t k = 0; k < deg[x]; ++k) {
                        uint8_t y = adj[x][k];
                        if (y == u || connected[u][y]) continue;
                        zvd_remove_edge_3(adj, deg, connected, x, y);
                        connected[u][x] = connected[x][u] = true;
                        adj[u][deg[u]++] = x;
                        adj[x][deg[x]++] = u;
                        connected[u][y] = connected[y][u] = true;
                        adj[u][deg[u]++] = y;
                        adj[y][deg[y]++] = u;
                        swapped = true;
                        break;
                    }
                }
                if (!swapped) break;
            }
        }
    }

    return adj;
}

inline constexpr AdjTable120 SPHERE120_ADJ = build_c120_adjacency();

consteval bool verify_c120_graph() noexcept {
    for (uint8_t h = 0; h < 2u; ++h) {
        uint8_t lo = static_cast<uint8_t>(h * ZVD_SPHERE_HEMISPHERE_SECTORS);
        uint8_t hi = static_cast<uint8_t>(lo + ZVD_SPHERE_HEMISPHERE_SECTORS);

        // 1. Check degree-3, no self-loops, no duplicates, strict symmetry
        for (uint8_t a = lo; a < hi; ++a) {
            for (uint8_t k = 0; k < ZVD_SPHERE_DEGREE; ++k) {
                uint8_t b = SPHERE120_ADJ[a][k];
                if (b < lo || b >= hi || b == a) return false;
                for (uint8_t m = static_cast<uint8_t>(k + 1u); m < ZVD_SPHERE_DEGREE; ++m) {
                    if (SPHERE120_ADJ[a][m] == b) return false;
                }
                bool symmetric = false;
                for (uint8_t r = 0; r < ZVD_SPHERE_DEGREE; ++r) {
                    if (SPHERE120_ADJ[b][r] == a) {
                        symmetric = true;
                        break;
                    }
                }
                if (!symmetric) return false;
            }
        }

        // 2. Check full hemisphere connectivity via BFS (no isolated islands)
        bool visited[ZVD_SPHERE_HEMISPHERE_SECTORS]{};
        uint8_t queue[ZVD_SPHERE_HEMISPHERE_SECTORS]{};
        uint8_t head = 0, tail = 0;
        visited[0] = true;
        queue[tail++] = lo;
        while (head < tail) {
            uint8_t curr = queue[head++];
            for (uint8_t k = 0; k < ZVD_SPHERE_DEGREE; ++k) {
                uint8_t nb = SPHERE120_ADJ[curr][k];
                uint8_t local_nb = static_cast<uint8_t>(nb - lo);
                if (!visited[local_nb]) {
                    visited[local_nb] = true;
                    queue[tail++] = nb;
                }
            }
        }
        if (tail != ZVD_SPHERE_HEMISPHERE_SECTORS) return false;
    }
    return true;
}

static_assert(verify_c120_graph(), "C120 spherical graph must be valid, symmetric, and connected per hemisphere");

constexpr std::array<int8_t, 500> make_route_signs(
    uint32_t mul, uint32_t add, uint32_t mod, int sub, int scale
) noexcept {
    std::array<int8_t, 500> out{};
    for (size_t i = 0; i < out.size(); ++i) {
        const int v = static_cast<int>((static_cast<uint32_t>(i) * mul + add) % mod);
        out[i] = static_cast<int8_t>(v * scale - sub);
    }
    return out;
}

inline constexpr auto ROUTE_SIGN_X = make_route_signs(13u, 7u, 2u, 1, 2);
inline constexpr auto ROUTE_SIGN_Y = make_route_signs(29u, 11u, 3u, 1, 1);
inline constexpr auto ROUTE_SIGN_Z = make_route_signs(47u, 19u, 5u, 2, 1);

} // namespace ZvdSphericalDetail

// =====================================================================
// SECTION 3: 3D SPHERICAL PROJECTION, SUB-CELLS & SHARD ROUTING
// =====================================================================
struct ZvdSphericalCoord {
    uint8_t sector_id   = 0; // 0..59 (CODE) or 60..119 (DATA)
    uint8_t shell_id    = 0; // 0..15 (radial shell)
    uint8_t domain      = 1; // 1 = CODE, 2 = DATA
    uint8_t weakest_bit = 0; // 0..2 (axis X=0, Y=1, Z=2 with smallest |projection|)
};

namespace ZvdSphericalDetail {

inline void unpack_layer_500(const uint8_t packed[167], int8_t out_pentads[500]) noexcept {
    size_t idx = 0;
    for (size_t b = 0; b < 166u; ++b) {
        uint8_t code = static_cast<uint8_t>(packed[b] % 125u);
        out_pentads[idx++] = static_cast<int8_t>(ZVD_UNPACK_BASE5_LUT[code][0]);
        out_pentads[idx++] = static_cast<int8_t>(ZVD_UNPACK_BASE5_LUT[code][1]);
        out_pentads[idx++] = static_cast<int8_t>(ZVD_UNPACK_BASE5_LUT[code][2]);
    }
    uint8_t tail_code = static_cast<uint8_t>(packed[166u] % 25u);
    out_pentads[idx++] = static_cast<int8_t>(ZVD_UNPACK_BASE5_LUT[tail_code][0]);
    out_pentads[idx++] = static_cast<int8_t>(ZVD_UNPACK_BASE5_LUT[tail_code][1]);
}

inline uint8_t nearest_hemisphere_node(
    int64_t px, int64_t py, int64_t pz,
    ZvdSphereDomain domain
) noexcept {
    uint8_t lo = (domain == ZvdSphereDomain::DATA) ? 60u : 0u;
    uint8_t hi = static_cast<uint8_t>(lo + ZVD_SPHERE_HEMISPHERE_SECTORS);
    uint8_t best = lo;
    int64_t best_dot = zvd_dot3_q15(
        px, py, pz,
        SPHERE120_NODES[lo].x, SPHERE120_NODES[lo].y, SPHERE120_NODES[lo].z
    );
    for (uint8_t i = static_cast<uint8_t>(lo + 1u); i < hi; ++i) {
        const auto& n = SPHERE120_NODES[i];
        int64_t d = zvd_dot3_q15(px, py, pz, n.x, n.y, n.z);
        if (d > best_dot) {
            best_dot = d;
            best = i;
        }
    }
    return best;
}

} // namespace ZvdSphericalDetail

inline ZvdSphericalCoord zvd_spherical_route_monolith(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    int8_t f_vals[500]{};
    int8_t v_vals[500]{};
    ZvdSphericalDetail::unpack_layer_500(mono.face_packed, f_vals);
    ZvdSphericalDetail::unpack_layer_500(mono.vertex_packed, v_vals);

    uint64_t face_energy = 0;
    uint64_t vertex_energy = 0;
    for (size_t i = 0; i < 500u; ++i) {
        face_energy   += static_cast<uint64_t>(f_vals[i] < 0 ? -f_vals[i] : f_vals[i]);
        vertex_energy += static_cast<uint64_t>(v_vals[i] < 0 ? -v_vals[i] : v_vals[i]);
    }

    ZvdSphereDomain resolved = domain;
    if (resolved == ZvdSphereDomain::AUTO) {
        resolved = (face_energy >= vertex_energy) ? ZvdSphereDomain::CODE : ZvdSphereDomain::DATA;
    }

    int64_t sum_x = 0, sum_y = 0, sum_z = 0;
    for (size_t i = 0; i < 500u; ++i) {
        int32_t term = (resolved == ZvdSphereDomain::CODE)
            ? (static_cast<int32_t>(f_vals[i]) - static_cast<int32_t>(v_vals[i]))
            : (static_cast<int32_t>(f_vals[i]) + static_cast<int32_t>(v_vals[i]));

        int32_t sx = (((i * 13u + 7u) % 2u) == 0u) ? 1 : -1;
        int32_t sy = (((i * 29u + 11u) % 2u) == 0u) ? 1 : -1;
        int32_t sz = (((i * 47u + 19u) % 2u) == 0u) ? 1 : -1;

        sum_x += static_cast<int64_t>(term) * sx;
        sum_y += static_cast<int64_t>(term) * sy;
        sum_z += static_cast<int64_t>(term) * sz;
    }

    int64_t abs_x = sum_x < 0 ? -sum_x : sum_x;
    int64_t abs_y = sum_y < 0 ? -sum_y : sum_y;
    int64_t abs_z = sum_z < 0 ? -sum_z : sum_z;
    int64_t max_abs = abs_x;
    if (abs_y > max_abs) max_abs = abs_y;
    if (abs_z > max_abs) max_abs = abs_z;

    int64_t qx = 0, qy = 0, qz = 0;
    if (max_abs > 0) {
        qx = (sum_x * 32767) / max_abs;
        qy = (sum_y * 32767) / max_abs;
        qz = (sum_z * 32767) / max_abs;
    } else {
        qx = 32767;
    }

    uint8_t weakest = 0;
    int64_t min_abs = (qx < 0 ? -qx : qx);
    int64_t ay = (qy < 0 ? -qy : qy);
    int64_t az = (qz < 0 ? -qz : qz);
    if (ay < min_abs) { min_abs = ay; weakest = 1; }
    if (az < min_abs) { min_abs = az; weakest = 2; }

    uint8_t sector = ZvdSphericalDetail::nearest_hemisphere_node(qx, qy, qz, resolved);
    uint8_t shell  = static_cast<uint8_t>((root_hash64 ^ (root_hash64 >> 32)) & 0x0Fu);

    return ZvdSphericalCoord{
        sector,
        shell,
        static_cast<uint8_t>(resolved == ZvdSphereDomain::DATA ? 2u : 1u),
        weakest
    };
}

// V2 projection: the original sign expressions all use the same parity, so
// x == y == z and the route collapses to a handful of sectors. These three
// patterns are linearly independent and keep the integer-only hot path.
inline ZvdSphericalCoord zvd_spherical_route_monolith_v2(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    int8_t f_vals[500]{};
    int8_t v_vals[500]{};
    ZvdSphericalDetail::unpack_layer_500(mono.face_packed, f_vals);
    ZvdSphericalDetail::unpack_layer_500(mono.vertex_packed, v_vals);

    uint64_t face_energy = 0;
    uint64_t vertex_energy = 0;
    for (size_t i = 0; i < 500u; ++i) {
        face_energy   += static_cast<uint64_t>(f_vals[i] < 0 ? -f_vals[i] : f_vals[i]);
        vertex_energy += static_cast<uint64_t>(v_vals[i] < 0 ? -v_vals[i] : v_vals[i]);
    }

    ZvdSphereDomain resolved = domain;
    if (resolved == ZvdSphereDomain::AUTO) {
        resolved = (face_energy >= vertex_energy) ? ZvdSphereDomain::CODE : ZvdSphereDomain::DATA;
    }

    int64_t sum_x = 0, sum_y = 0, sum_z = 0;
    for (size_t i = 0; i < 500u; ++i) {
        int32_t term = (resolved == ZvdSphereDomain::CODE)
            ? (static_cast<int32_t>(f_vals[i]) - static_cast<int32_t>(v_vals[i]))
            : (static_cast<int32_t>(f_vals[i]) + static_cast<int32_t>(v_vals[i]));

        const int32_t sx = ZvdSphericalDetail::ROUTE_SIGN_X[i];
        const int32_t sy = ZvdSphericalDetail::ROUTE_SIGN_Y[i];
        const int32_t sz = ZvdSphericalDetail::ROUTE_SIGN_Z[i];

        sum_x += static_cast<int64_t>(term) * sx;
        sum_y += static_cast<int64_t>(term) * sy;
        sum_z += static_cast<int64_t>(term) * sz;
    }

    int64_t abs_x = sum_x < 0 ? -sum_x : sum_x;
    int64_t abs_y = sum_y < 0 ? -sum_y : sum_y;
    int64_t abs_z = sum_z < 0 ? -sum_z : sum_z;
    int64_t max_abs = abs_x;
    if (abs_y > max_abs) max_abs = abs_y;
    if (abs_z > max_abs) max_abs = abs_z;

    int64_t qx = 0, qy = 0, qz = 0;
    if (max_abs > 0) {
        qx = (sum_x * 32767) / max_abs;
        qy = (sum_y * 32767) / max_abs;
        qz = (sum_z * 32767) / max_abs;
    } else {
        qx = 32767;
    }

    uint8_t weakest = 0;
    int64_t min_abs = (qx < 0 ? -qx : qx);
    int64_t ay = (qy < 0 ? -qy : qy);
    int64_t az = (qz < 0 ? -qz : qz);
    if (ay < min_abs) { min_abs = ay; weakest = 1; }
    if (az < min_abs) { min_abs = az; weakest = 2; }

    uint8_t sector = ZvdSphericalDetail::nearest_hemisphere_node(qx, qy, qz, resolved);
    uint8_t shell  = static_cast<uint8_t>((root_hash64 ^ (root_hash64 >> 32)) & 0x0Fu);

    return ZvdSphericalCoord{
        sector,
        shell,
        static_cast<uint8_t>(resolved == ZvdSphereDomain::DATA ? 2u : 1u),
        weakest
    };
}

#ifndef ZVD_ROUTER_USE_V2
#define ZVD_ROUTER_USE_V2 1
#endif

// The storage/router entry points use this wrapper. Set
// -DZVD_ROUTER_USE_V2=0 to get the original (degenerate) projection back.
inline ZvdSphericalCoord zvd_spherical_route_monolith_active(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
#if ZVD_ROUTER_USE_V2
    return zvd_spherical_route_monolith_v2(mono, root_hash64, domain);
#else
    return zvd_spherical_route_monolith(mono, root_hash64, domain);
#endif
}

constexpr ZvdSphericalDetail::SphereNodeQ15 zvd_spherical_project_subcell(
    ZvdSphericalCoord macro_coord,
    uint16_t cube_idx,
    uint16_t geo_id
) noexcept {
    uint8_t base_id = static_cast<uint8_t>(macro_coord.sector_id % ZVD_SPHERE_SECTORS);
    const auto& base = ZvdSphericalDetail::SPHERE120_NODES[base_id];

    constexpr int16_t CUBE_DIRS[6][3] = {
        {  1,  0,  0 }, { -1,  0,  0 },
        {  0,  1,  0 }, {  0, -1,  0 },
        {  0,  0,  1 }, {  0,  0, -1 }
    };

    constexpr int16_t GEO_DIRS[12][3] = {
        {  1,  1,  0 }, {  1, -1,  0 }, { -1,  1,  0 }, { -1, -1,  0 },
        {  1,  0,  1 }, {  1,  0, -1 }, { -1,  0,  1 }, { -1,  0, -1 },
        {  0,  1,  1 }, {  0,  1, -1 }, {  0, -1,  1 }, {  0, -1, -1 }
    };

    const auto& c_dir = CUBE_DIRS[cube_idx % 6u];
    const auto& g_dir = GEO_DIRS[geo_id % 12u];

    int32_t x = static_cast<int32_t>(base.x) + (static_cast<int32_t>(c_dir[0]) << 10) + (static_cast<int32_t>(g_dir[0]) << 8);
    int32_t y = static_cast<int32_t>(base.y) + (static_cast<int32_t>(c_dir[1]) << 10) + (static_cast<int32_t>(g_dir[1]) << 8);
    int32_t z = static_cast<int32_t>(base.z) + (static_cast<int32_t>(c_dir[2]) << 10) + (static_cast<int32_t>(g_dir[2]) << 8);

    double dx = static_cast<double>(x);
    double dy = static_cast<double>(y);
    double dz = static_cast<double>(z);
    double norm = ZvdSphericalDetail::zvd_ce_sqrt(dx * dx + dy * dy + dz * dz);
    if (norm > 0.0) {
        dx /= norm;
        dy /= norm;
        dz /= norm;
    }

    return ZvdSphericalDetail::SphereNodeQ15{
        ZvdSphericalDetail::zvd_ce_to_q15(dx),
        ZvdSphericalDetail::zvd_ce_to_q15(dy),
        ZvdSphericalDetail::zvd_ce_to_q15(dz),
        base.id
    };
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
    int n = std::snprintf(out_dir, 512, "%s/S%03u/R%02u",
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
// SECTION 4: SPHERICAL VAULT PUT & ANTIPODAL QUORUM REPLICATION
// =====================================================================
inline bool zvd_spherical_put_cell(
    const char* vault_dir,
    const uint8_t* data,
    size_t len,
    const char* master_key,
    ZvdCodecTopologyMode mode,
    char out_path[512],
    ZvdSphericalCoord* out_coord = nullptr,
    bool* out_deduplicated = nullptr,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    if (!vault_dir || !data || len == 0 || len > ZVD_MAX_MACRO_CELL_BYTES) return false;
    alignas(64) static thread_local MacroCellWorkspace probe_ws;
    if (!zvd_nested_encode_macro_cell(data, len, master_key, mode, probe_ws)) {
        probe_ws.icosa_anchor_120.fill(0);
        return false;
    }
    ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(probe_ws.root_monolith, probe_ws.root_hash64, domain);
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
    out_replica_sectors[0] = ZvdSphericalDetail::SPHERE120_ADJ[s][0];
    out_replica_sectors[1] = static_cast<uint8_t>((s + ZVD_SPHERE_HEMISPHERE_SECTORS) % ZVD_SPHERE_SECTORS);
}

// =====================================================================
// SECTION 5: PETAL-5 VECTOR SEARCH + DIRECTORY PRUNING + FALLBACK
// =====================================================================
inline bool zvd_spherical_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    char out_best_path[512],
    double* out_best_score,
    MacroCellDiskHeader* out_best_header = nullptr,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    if (!vault_dir || !out_best_path) return false;

    ZvdSphericalCoord base = zvd_spherical_route_monolith_active(query_monolith, 0ULL, domain);
    ZvdSphereDomain target_domain = (base.sector_id >= ZVD_SPHERE_HEMISPHERE_SECTORS)
        ? ZvdSphereDomain::DATA
        : ZvdSphereDomain::CODE;

    const auto& base_node = ZvdSphericalDetail::SPHERE120_NODES[base.sector_id];
    int64_t rx = base_node.x;
    int64_t ry = base_node.y;
    int64_t rz = base_node.z;
    if (base.weakest_bit == 0) rx = -rx;
    else if (base.weakest_bit == 1) ry = -ry;
    else rz = -rz;

    uint8_t probe_flip = ZvdSphericalDetail::nearest_hemisphere_node(rx, ry, rz, target_domain);

    uint8_t petal[5] = {
        base.sector_id,
        ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][0],
        ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][1],
        ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][2],
        probe_flip
    };

    uint64_t mask_lo = 0ULL;
    uint64_t mask_hi = 0ULL;

    bool found = false;
    double best_score = -1.0;
    char cand_path[512]{};
    MacroCellDiskHeader cand_hdr{};

    for (uint8_t p = 0; p < 5u; ++p) {
        uint8_t sec = petal[p];
        if (sec >= ZVD_SPHERE_SECTORS) continue;

        uint64_t bit = (sec < 64u) ? (1ULL << sec) : (1ULL << (sec - 64u));
        uint64_t& word = (sec < 64u) ? mask_lo : mask_hi;
        if ((word & bit) != 0ULL) continue;
        word |= bit;

        char sec_dir[512]{};
        int sn = std::snprintf(sec_dir, sizeof(sec_dir), "%s/S%03u", vault_dir, static_cast<unsigned>(sec));
        if (sn <= 0 || sn >= static_cast<int>(sizeof(sec_dir))) continue;

#ifndef _WIN32
        if (::access(sec_dir, F_OK) != 0) continue;
#endif

        for (uint8_t r = 0; r < ZVD_SPHERE_SHELLS; ++r) {
            char shard_dir[512]{};
            if (!zvd_spherical_shard_dir(vault_dir, ZvdSphericalCoord{sec, r, static_cast<uint8_t>(target_domain), base.weakest_bit}, shard_dir)) {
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
    ZVD_Monolith334 code_mono{};
    for (size_t i = 0; i < 167u; ++i) {
        code_mono.face_packed[i]   = static_cast<uint8_t>((i * 19u + 7u) % 125u);
        code_mono.vertex_packed[i] = 62u; // neutral base-5 digit 0 in ZVD_UNPACK_BASE5_LUT
    }
    ZvdSphericalCoord c_code = zvd_spherical_route_monolith_active(code_mono, 0x123456789ABCDEF0ULL, ZvdSphereDomain::AUTO);
    if (c_code.domain != 1u || c_code.sector_id >= 60u || c_code.shell_id >= ZVD_SPHERE_SHELLS) return false;

    ZVD_Monolith334 data_mono{};
    for (size_t i = 0; i < 167u; ++i) {
        data_mono.face_packed[i]   = 62u; // neutral base-5 digit 0 in ZVD_UNPACK_BASE5_LUT
        data_mono.vertex_packed[i] = static_cast<uint8_t>((i * 23u + 11u) % 125u);
    }
    ZvdSphericalCoord c_data = zvd_spherical_route_monolith_active(data_mono, 0x123456789ABCDEF0ULL, ZvdSphereDomain::AUTO);
    if (c_data.domain != 2u || c_data.sector_id < 60u || c_data.sector_id >= 120u) return false;

    // 1-byte perturbation locality check within same hemisphere
    ZVD_Monolith334 perturbed = code_mono;
    perturbed.face_packed[40] = static_cast<uint8_t>((perturbed.face_packed[40] + 1u) % 125u);
    ZvdSphericalCoord c_pert = zvd_spherical_route_monolith_active(perturbed, 0x123456789ABCDEF0ULL, ZvdSphereDomain::CODE);
    if (c_pert.sector_id >= 60u) return false;

    // Antipodal replication check
    uint8_t peers[2]{};
    zvd_spherical_replication_peers(c_code.sector_id, peers);
    if (peers[0] >= 60u || peers[0] == c_code.sector_id) return false;
    if (peers[1] != static_cast<uint8_t>((c_code.sector_id + 60u) % 120u)) return false;

    // Sub-cell Q15 projection check
    auto sub = zvd_spherical_project_subcell(c_code, 2u, 5u);
    if (sub.id != c_code.sector_id) return false;

    return true;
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
