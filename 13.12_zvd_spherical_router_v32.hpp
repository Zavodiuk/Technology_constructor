/* =============================================================================
 *  PROJECT:    ZVD-120D GEODESIC SPHERICAL LSH & CONSISTENT RING ROUTER
 *              (13.12_zvd_spherical_router_v32.hpp - V32.5-13.12-C20)
 *  FILENAME:   13.12_zvd_spherical_router_v32.hpp
 *  VERSION:    2026.12-V32.5-13.12-C20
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
#define ZVD_SPHERICAL_ROUTER_13_12 1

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
inline constexpr uint16_t ZVD_SPHERE_SECTORS            = 120u; // 0..59 CODE, 60..119 DATA
inline constexpr uint16_t ZVD_SPHERE_SHELLS             = 16u;
inline constexpr uint16_t ZVD_SPHERE_DEGREE             = 3u;
inline constexpr uint16_t ZVD_SPHERE_TRIAD_BYTES        = 166u;
inline constexpr uint16_t ZVD_SPHERE_PENTAD_BASE        = 125u;

enum class ZvdSphereDomain : uint8_t {
    AUTO = 0, // Auto-select by monolith layer energy (CODE vs DATA)
    CODE = 1, // Northern hemisphere S000..S059
    DATA = 2  // Southern hemisphere S060..S119
};

struct ZvdSphericalCoord {
    uint8_t sector_id      = 0;   // 0..59 (CODE) or 60..119 (DATA)
    uint8_t shell_id       = 0;   // 0..15 (3-4-5 amplitude shell)
    uint8_t domain         = 1;   // 1 = CODE, 2 = DATA
    uint8_t weakest_bit    = 0;   // 0..2 (axis X=0, Y=1, Z=2 with smallest |projection|)
    uint8_t resonance_lock = 0;   // 0..255 (phase lock across icosahedral harmonics)
};

// =====================================================================
// SECTION 2A: CONSTEVAL C120 GRAPH & SOA COORDINATE ARRAYS
// =====================================================================
namespace ZvdSphericalDetail {

struct alignas(8) SphereNodeQ15 {
    int16_t  x;
    int16_t  y;
    int16_t  z;
    uint16_t id;
};

using NodeTable120 = std::array<SphereNodeQ15, ZVD_SPHERE_SECTORS>;
using CoordSoA120  = std::array<int16_t, ZVD_SPHERE_SECTORS>;
using AdjTable120  = std::array<std::array<uint8_t, ZVD_SPHERE_DEGREE>, ZVD_SPHERE_SECTORS>;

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

constexpr int16_t zvd_clamp_i16(int64_t v) noexcept {
    if (v > 32767LL) return 32767;
    if (v < -32767LL) return -32767;
    return static_cast<int16_t>(v);
}

consteval NodeTable120 build_sphere120_nodes() noexcept {
    NodeTable120 nodes{};
    constexpr double GOLDEN_ANGLE = 2.39996322972865332396;
    constexpr uint16_t N_HEMI     = ZVD_SPHERE_HEMISPHERE_SECTORS;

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

consteval CoordSoA120 extract_sphere_x(const NodeTable120& nodes) noexcept {
    CoordSoA120 out{};
    for (size_t i = 0; i < nodes.size(); ++i) out[i] = nodes[i].x;
    return out;
}

consteval CoordSoA120 extract_sphere_y(const NodeTable120& nodes) noexcept {
    CoordSoA120 out{};
    for (size_t i = 0; i < nodes.size(); ++i) out[i] = nodes[i].y;
    return out;
}

consteval CoordSoA120 extract_sphere_z(const NodeTable120& nodes) noexcept {
    CoordSoA120 out{};
    for (size_t i = 0; i < nodes.size(); ++i) out[i] = nodes[i].z;
    return out;
}

inline constexpr NodeTable120 SPHERE120_NODES = build_sphere120_nodes();

alignas(64) inline constexpr CoordSoA120 SPHERE_X = extract_sphere_x(SPHERE120_NODES);
alignas(64) inline constexpr CoordSoA120 SPHERE_Y = extract_sphere_y(SPHERE120_NODES);
alignas(64) inline constexpr CoordSoA120 SPHERE_Z = extract_sphere_z(SPHERE120_NODES);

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

} // namespace ZvdSphericalDetail
// =====================================================================
// SECTION 2B: EGYPTIAN TRIANGLE (3-4-5), ICOSA WAVE & S5 TABLES
// =====================================================================
namespace ZvdSphericalDetail {

// Counter-rotating dual icosahedron standing-wave bank (5 symmetry angles + 36 deg half-steps)
consteval std::array<double, 10> build_icosa_standing_wave_gains() noexcept {
    constexpr double DEG2RAD = 0.017453292519943295769236907684886;
    constexpr double ANGLES_DEG[10] = {
        0.0, 36.0, 72.0, 108.0, 144.0, 180.0, 216.0, 252.0, 288.0, 324.0
    };
    std::array<double, 10> gains{};
    for (size_t k = 0; k < 10u; ++k) {
        double phi = ANGLES_DEG[k] * DEG2RAD;
        double wave_cw  = zvd_ce_cos(5.0 * phi) + 0.5 * zvd_ce_cos(3.0 * phi);
        double wave_ccw = zvd_ce_cos(-5.0 * phi) + 0.5 * zvd_ce_cos(-3.0 * phi);
        gains[k] = 0.5 * (wave_cw + wave_ccw);
    }
    return gains;
}

inline constexpr std::array<double, 10> ICOSA_STANDING_WAVE_GAINS = build_icosa_standing_wave_gains();

// 5! = 120 permutation group canonical weights across the 5 pentad lanes
consteval std::array<std::array<int32_t, 5>, 120> build_s5_canonical_weights() noexcept {
    std::array<std::array<int32_t, 5>, 120> table{};
    int p[5] = {0, 1, 2, 3, 4};
    size_t row = 0;

    while (row < 120u) {
        for (int c = 0; c < 5; ++c) {
            int sign = ((p[c] + c) % 2 == 0) ? 1 : -1;
            int mag  = p[c] + 1;
            table[row][c] = sign * mag;
        }
        ++row;

        int i = 3;
        while (i >= 0 && p[i] >= p[i + 1]) --i;
        if (i < 0) break;
        int j = 4;
        while (p[j] <= p[i]) --j;
        int tmp = p[i]; p[i] = p[j]; p[j] = tmp;
        int l = i + 1, r = 4;
        while (l < r) {
            int t = p[l]; p[l] = p[r]; p[r] = t;
            ++l; --r;
        }
    }
    return table;
}

inline constexpr std::array<std::array<int32_t, 5>, 120> S5_CANONICAL_WEIGHTS = build_s5_canonical_weights();

// Flat 125-element Egyptian triangle (3-4-5) lookup tables in L1 cache:
// code = a + 5*b + 25*c, with a, b, c in {-2, -1, 0, +1, +2}.
// Cathetus 3 -> 3*a (X), Cathetus 4 -> 4*b (Y), Hypotenuse 5 -> 5*c (Z) and energy 3|a| + 4|b| + 5|c|.
struct Triad345Luts {
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> a3{};
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> b4{};
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> c5{};
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> e345{};
};

consteval Triad345Luts build_triad_345_luts() noexcept {
    Triad345Luts out{};
    for (uint16_t code = 0; code < ZVD_SPHERE_PENTAD_BASE; ++code) {
        const int32_t a = static_cast<int32_t>(code % 5u) - 2;
        const int32_t b = static_cast<int32_t>((code / 5u) % 5u) - 2;
        const int32_t c = static_cast<int32_t>(code / 25u) - 2;

        const int32_t va = 3 * a;
        const int32_t vb = 4 * b;
        const int32_t vc = 5 * c;

        const int32_t aa = va < 0 ? -va : va;
        const int32_t ab = vb < 0 ? -vb : vb;
        const int32_t ac = vc < 0 ? -vc : vc;

        out.a3[code]   = static_cast<int16_t>(va);
        out.b4[code]   = static_cast<int16_t>(vb);
        out.c5[code]   = static_cast<int16_t>(vc);
        out.e345[code] = static_cast<int16_t>(aa + ab + ac);
    }
    return out;
}

inline constexpr Triad345Luts TRIAD_345_LUTS = build_triad_345_luts();

alignas(64) inline constexpr auto LUT_A_3   = TRIAD_345_LUTS.a3;
alignas(64) inline constexpr auto LUT_B_4   = TRIAD_345_LUTS.b4;
alignas(64) inline constexpr auto LUT_C_5   = TRIAD_345_LUTS.c5;
alignas(64) inline constexpr auto LUT_E_345 = TRIAD_345_LUTS.e345;

// Per-position icosahedral standing-wave + S5 harmonic gains for 166 triad bytes (Q8 fixed point)
struct PosHarmonicQ8 {
    int16_t gx;
    int16_t gy;
    int16_t gz;
    int16_t pad;
};

consteval std::array<PosHarmonicQ8, ZVD_SPHERE_TRIAD_BYTES> build_pos_harmonic_q8() noexcept {
    std::array<PosHarmonicQ8, ZVD_SPHERE_TRIAD_BYTES> out{};
    for (size_t pos = 0; pos < ZVD_SPHERE_TRIAD_BYTES; ++pos) {
        const size_t phase = pos % 10u;
        const auto& s5_row = S5_CANONICAL_WEIGHTS[pos % 120u];
        const double w_gain = ICOSA_STANDING_WAVE_GAINS[phase];
        const int32_t wave_q8 = static_cast<int32_t>(w_gain * 256.0 + (w_gain >= 0.0 ? 0.5 : -0.5));
        const int32_t amp = 256 + wave_q8;

        const int32_t sx = ((phase % 2u) == 0u) ? 1 : -1;
        const int32_t sy = ((phase % 3u) == 1u) ? -1 : 1;
        const int32_t sz = ((phase % 5u) >= 2u) ? -1 : 1;
        const int32_t blk_sign = (((pos / 10u) & 1u) != 0u) ? -1 : 1;

        const int32_t w0 = s5_row[pos % 5u];
        const int32_t w1 = s5_row[(pos + 1u) % 5u];
        const int32_t w2 = s5_row[(pos + 2u) % 5u];

        out[pos] = PosHarmonicQ8{
            static_cast<int16_t>(((amp * w0 * sx * blk_sign) / 5)),
            static_cast<int16_t>(((amp * w1 * sy * blk_sign) / 5)),
            static_cast<int16_t>(((amp * w2 * sz * blk_sign) / 5)),
            0
        };
    }
    return out;
}

alignas(64) inline constexpr auto POS_HARMONIC_Q8 = build_pos_harmonic_q8();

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

constexpr uint64_t zvd_isqrt_u64(uint64_t n) noexcept {
    if (n == 0ULL) return 0ULL;
    uint64_t x = n;
    uint64_t y = (x + 1ULL) >> 1;
    while (y < x) {
        x = y;
        y = (x + n / x) >> 1;
    }
    return x;
}

inline void unpack_layer_500(const uint8_t packed[167], int8_t out_pentads[500]) noexcept {
    size_t idx = 0;
    for (size_t b = 0; b < 166u; ++b) {
        uint8_t code = packed[b];
        if (code >= 125u) code = static_cast<uint8_t>(code - 125u);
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
    const uint8_t lo = (domain == ZvdSphereDomain::DATA) ? 60u : 0u;
    const uint8_t hi = static_cast<uint8_t>(lo + ZVD_SPHERE_HEMISPHERE_SECTORS);

    const int16_t* __restrict__ sx = SPHERE_X.data();
    const int16_t* __restrict__ sy = SPHERE_Y.data();
    const int16_t* __restrict__ sz = SPHERE_Z.data();

    const int32_t px14 = static_cast<int32_t>(px >> 1);
    const int32_t py14 = static_cast<int32_t>(py >> 1);
    const int32_t pz14 = static_cast<int32_t>(pz >> 1);

    uint8_t best = lo;
    int32_t best_dot = px14 * static_cast<int32_t>(sx[lo]) +
                       py14 * static_cast<int32_t>(sy[lo]) +
                       pz14 * static_cast<int32_t>(sz[lo]);

    for (uint8_t i = static_cast<uint8_t>(lo + 1u); i < hi; ++i) {
        int32_t d = px14 * static_cast<int32_t>(sx[i]) +
                    py14 * static_cast<int32_t>(sy[i]) +
                    pz14 * static_cast<int32_t>(sz[i]);
        if (d > best_dot) {
            best_dot = d;
            best = i;
        }
    }
    return best;
}

constexpr uint8_t zvd_shell_from_345_metric(int64_t sx, int64_t sy, int64_t sz) noexcept {
    const uint64_t ax = static_cast<uint64_t>(sx < 0 ? -sx : sx);
    const uint64_t ay = static_cast<uint64_t>(sy < 0 ? -sy : sy);
    const uint64_t az = static_cast<uint64_t>(sz < 0 ? -sz : sz);
    const uint64_t m345 = 3ULL * ax + 4ULL * ay + 5ULL * az;
    return static_cast<uint8_t>((m345 >> 12) & 0x0Fu);
}

} // namespace ZvdSphericalDetail

 // =====================================================================
// SECTION 2B: EGYPTIAN TRIANGLE (3-4-5), ICOSA WAVE & S5 TABLES
// =====================================================================
namespace ZvdSphericalDetail {

// Counter-rotating dual icosahedron standing-wave bank (5 symmetry angles + 36 deg half-steps)
consteval std::array<double, 10> build_icosa_standing_wave_gains() noexcept {
    constexpr double DEG2RAD = 0.017453292519943295769236907684886;
    constexpr double ANGLES_DEG[10] = {
        0.0, 36.0, 72.0, 108.0, 144.0, 180.0, 216.0, 252.0, 288.0, 324.0
    };
    std::array<double, 10> gains{};
    for (size_t k = 0; k < 10u; ++k) {
        double phi = ANGLES_DEG[k] * DEG2RAD;
        double wave_cw  = zvd_ce_cos(5.0 * phi) + 0.5 * zvd_ce_cos(3.0 * phi);
        double wave_ccw = zvd_ce_cos(-5.0 * phi) + 0.5 * zvd_ce_cos(-3.0 * phi);
        gains[k] = 0.5 * (wave_cw + wave_ccw);
    }
    return gains;
}

inline constexpr std::array<double, 10> ICOSA_STANDING_WAVE_GAINS = build_icosa_standing_wave_gains();

// 5! = 120 permutation group canonical weights across the 5 pentad lanes
consteval std::array<std::array<int32_t, 5>, 120> build_s5_canonical_weights() noexcept {
    std::array<std::array<int32_t, 5>, 120> table{};
    int p[5] = {0, 1, 2, 3, 4};
    size_t row = 0;

    while (row < 120u) {
        for (int c = 0; c < 5; ++c) {
            int sign = ((p[c] + c) % 2 == 0) ? 1 : -1;
            int mag  = p[c] + 1;
            table[row][c] = sign * mag;
        }
        ++row;

        int i = 3;
        while (i >= 0 && p[i] >= p[i + 1]) --i;
        if (i < 0) break;
        int j = 4;
        while (p[j] <= p[i]) --j;
        int tmp = p[i]; p[i] = p[j]; p[j] = tmp;
        int l = i + 1, r = 4;
        while (l < r) {
            int t = p[l]; p[l] = p[r]; p[r] = t;
            ++l; --r;
        }
    }
    return table;
}

inline constexpr std::array<std::array<int32_t, 5>, 120> S5_CANONICAL_WEIGHTS = build_s5_canonical_weights();

// Flat 125-element Egyptian triangle (3-4-5) lookup tables in L1 cache:
// code = a + 5*b + 25*c, with a, b, c in {-2, -1, 0, +1, +2}.
// Cathetus 3 -> 3*a (X), Cathetus 4 -> 4*b (Y), Hypotenuse 5 -> 5*c (Z) and energy 3|a| + 4|b| + 5|c|.
struct Triad345Luts {
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> a3{};
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> b4{};
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> c5{};
    std::array<int16_t, ZVD_SPHERE_PENTAD_BASE> e345{};
};

consteval Triad345Luts build_triad_345_luts() noexcept {
    Triad345Luts out{};
    for (uint16_t code = 0; code < ZVD_SPHERE_PENTAD_BASE; ++code) {
        const int32_t a = static_cast<int32_t>(code % 5u) - 2;
        const int32_t b = static_cast<int32_t>((code / 5u) % 5u) - 2;
        const int32_t c = static_cast<int32_t>(code / 25u) - 2;

        const int32_t va = 3 * a;
        const int32_t vb = 4 * b;
        const int32_t vc = 5 * c;

        const int32_t aa = va < 0 ? -va : va;
        const int32_t ab = vb < 0 ? -vb : vb;
        const int32_t ac = vc < 0 ? -vc : vc;

        out.a3[code]   = static_cast<int16_t>(va);
        out.b4[code]   = static_cast<int16_t>(vb);
        out.c5[code]   = static_cast<int16_t>(vc);
        out.e345[code] = static_cast<int16_t>(aa + ab + ac);
    }
    return out;
}

inline constexpr Triad345Luts TRIAD_345_LUTS = build_triad_345_luts();

alignas(64) inline constexpr auto LUT_A_3   = TRIAD_345_LUTS.a3;
alignas(64) inline constexpr auto LUT_B_4   = TRIAD_345_LUTS.b4;
alignas(64) inline constexpr auto LUT_C_5   = TRIAD_345_LUTS.c5;
alignas(64) inline constexpr auto LUT_E_345 = TRIAD_345_LUTS.e345;

// Per-position icosahedral standing-wave + S5 harmonic gains for 166 triad bytes (Q8 fixed point)
struct PosHarmonicQ8 {
    int16_t gx;
    int16_t gy;
    int16_t gz;
    int16_t pad;
};

consteval std::array<PosHarmonicQ8, ZVD_SPHERE_TRIAD_BYTES> build_pos_harmonic_q8() noexcept {
    std::array<PosHarmonicQ8, ZVD_SPHERE_TRIAD_BYTES> out{};
    for (size_t pos = 0; pos < ZVD_SPHERE_TRIAD_BYTES; ++pos) {
        const size_t phase = pos % 10u;
        const auto& s5_row = S5_CANONICAL_WEIGHTS[pos % 120u];
        const double w_gain = ICOSA_STANDING_WAVE_GAINS[phase];
        const int32_t wave_q8 = static_cast<int32_t>(w_gain * 256.0 + (w_gain >= 0.0 ? 0.5 : -0.5));
        const int32_t amp = 256 + wave_q8;

        const int32_t sx = ((phase % 2u) == 0u) ? 1 : -1;
        const int32_t sy = ((phase % 3u) == 1u) ? -1 : 1;
        const int32_t sz = ((phase % 5u) >= 2u) ? -1 : 1;
        const int32_t blk_sign = (((pos / 10u) & 1u) != 0u) ? -1 : 1;

        const int32_t w0 = s5_row[pos % 5u];
        const int32_t w1 = s5_row[(pos + 1u) % 5u];
        const int32_t w2 = s5_row[(pos + 2u) % 5u];

        out[pos] = PosHarmonicQ8{
            static_cast<int16_t>(((amp * w0 * sx * blk_sign) / 5)),
            static_cast<int16_t>(((amp * w1 * sy * blk_sign) / 5)),
            static_cast<int16_t>(((amp * w2 * sz * blk_sign) / 5)),
            0
        };
    }
    return out;
}

alignas(64) inline constexpr auto POS_HARMONIC_Q8 = build_pos_harmonic_q8();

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

constexpr uint64_t zvd_isqrt_u64(uint64_t n) noexcept {
    if (n == 0ULL) return 0ULL;
    uint64_t x = n;
    uint64_t y = (x + 1ULL) >> 1;
    while (y < x) {
        x = y;
        y = (x + n / x) >> 1;
    }
    return x;
}

inline void unpack_layer_500(const uint8_t packed[167], int8_t out_pentads[500]) noexcept {
    size_t idx = 0;
    for (size_t b = 0; b < 166u; ++b) {
        uint8_t code = packed[b];
        if (code >= 125u) code = static_cast<uint8_t>(code - 125u);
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
    const uint8_t lo = (domain == ZvdSphereDomain::DATA) ? 60u : 0u;
    const uint8_t hi = static_cast<uint8_t>(lo + ZVD_SPHERE_HEMISPHERE_SECTORS);

    const int16_t* __restrict__ sx = SPHERE_X.data();
    const int16_t* __restrict__ sy = SPHERE_Y.data();
    const int16_t* __restrict__ sz = SPHERE_Z.data();

    const int32_t px14 = static_cast<int32_t>(px >> 1);
    const int32_t py14 = static_cast<int32_t>(py >> 1);
    const int32_t pz14 = static_cast<int32_t>(pz >> 1);

    uint8_t best = lo;
    int32_t best_dot = px14 * static_cast<int32_t>(sx[lo]) +
                       py14 * static_cast<int32_t>(sy[lo]) +
                       pz14 * static_cast<int32_t>(sz[lo]);

    for (uint8_t i = static_cast<uint8_t>(lo + 1u); i < hi; ++i) {
        int32_t d = px14 * static_cast<int32_t>(sx[i]) +
                    py14 * static_cast<int32_t>(sy[i]) +
                    pz14 * static_cast<int32_t>(sz[i]);
        if (d > best_dot) {
            best_dot = d;
            best = i;
        }
    }
    return best;
}

constexpr uint8_t zvd_shell_from_345_metric(int64_t sx, int64_t sy, int64_t sz) noexcept {
    const uint64_t ax = static_cast<uint64_t>(sx < 0 ? -sx : sx);
    const uint64_t ay = static_cast<uint64_t>(sy < 0 ? -sy : sy);
    const uint64_t az = static_cast<uint64_t>(sz < 0 ? -sz : sz);
    const uint64_t m345 = 3ULL * ax + 4ULL * ay + 5ULL * az;
    return static_cast<uint8_t>((m345 >> 12) & 0x0Fu);
}

} // namespace ZvdSphericalDetail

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
// SECTION 5: RESONANCE-AWARE PETAL SEARCH & DIRECTORY PRUNING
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

    const bool high_lock = (base.resonance_lock >= 180u);
    uint8_t petal[5]{};
    if (high_lock) {
        petal[0] = base.sector_id;
        petal[1] = probe_flip;
        petal[2] = ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][0];
        petal[3] = ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][1];
        petal[4] = ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][2];
    } else {
        petal[0] = base.sector_id;
        petal[1] = ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][0];
        petal[2] = ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][1];
        petal[3] = ZvdSphericalDetail::SPHERE120_ADJ[base.sector_id][2];
        petal[4] = probe_flip;
    }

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
            if (!zvd_spherical_shard_dir(vault_dir, ZvdSphericalCoord{sec, r, static_cast<uint8_t>(target_domain), base.weakest_bit, base.resonance_lock}, shard_dir)) {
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

        if (high_lock && found && p <= 1u && best_score >= 0.92) {
            break;
        }
    }

    if (found) {
        if (out_best_score) *out_best_score = best_score;
        return true;
    }
    return zvd_storage_search_by_vector(vault_dir, query_monolith, query_gl_inv, out_best_path, out_best_score, out_best_header);
}

// =====================================================================
// END OF FILE: 13.12_zvd_spherical_router_v32.hpp
// =====================================================================
