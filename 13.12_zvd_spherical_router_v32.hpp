/* =============================================================================
 *  PROJECT:    ZVD-120D GEODESIC SPHERICAL LSH & CONSISTENT RING ROUTER
 *              (13.12_zvd_spherical_router_v32.hpp - V32.6-13.12-C20)
 *  FILENAME:   13.12_zvd_spherical_router_v32.hpp
 *  VERSION:    2026.12-V32.6-13.12-C20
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

#if !defined(ZVD_DATACENTER_NODE_V28_INCLUDED)
#if defined(__has_include)
#if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#endif
extern "C" {
#include "13.12_zvd_datacenter_node_v28_lite.c"
}
#endif
#endif
#endif

#if !defined(ZVD_HAS_NESTED_STORAGE_CODEC) && !defined(ZVD_HAS_NESTED_CODEC_V32)
#if defined(__has_include) && __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
#include "13.12_zvd_nested_storage_codec_v32.hpp"
#endif
#endif

#include <array>
#ifdef _OPENMP
#include <omp.h>
#endif
#include <cmath>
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

struct alignas(8) ZvdSphericalCoord {
    uint8_t sector_id      = 0;   // 0..59 (CODE) or 60..119 (DATA)
    uint8_t shell_id       = 0;   // 0..15 (3-4-5 amplitude shell)
    uint8_t domain         = 1;   // 1 = CODE, 2 = DATA
    uint8_t weakest_bit    = 0;   // 0..2 (axis X=0, Y=1, Z=2 with smallest |projection|)
    uint8_t resonance_lock = 0;   // 0..255 (phase lock across icosahedral harmonics)
    int8_t  gl_invariant   = 0;   // Godel-Lukasiewicz invariant from ZVD_DatacenterPacket
};
// =====================================================================
// SECTION 2A: ZERO-LUT SPHERE Q15, FIBONACCI O(1) SEARCH & C120 GRAPH
// =====================================================================
namespace ZvdSphericalDetail {

struct alignas(8) SphereNodeQ15 {
    int16_t  x;
    int16_t  y;
    int16_t  z;
    uint16_t id;
};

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

constexpr int16_t zvd_clamp_i16(int64_t v) noexcept {
    if (v > 32767LL) return 32767;
    if (v < -32767LL) return -32767;
    return static_cast<int16_t>(v);
}

// Fast Q15 sine/cosine via Horner polynomial on u in [0, 32768] representing [0, pi/2].
// sin(pi/2 * t) ~ t * (c1 + t^2 * (c3 + t^2 * c5)), with t in [0, 1] in Q15.
constexpr int32_t zvd_sin_q15_quadrant(uint32_t t_q15) noexcept {
    if (t_q15 >= 32768U) return 32767;
    const int64_t t  = static_cast<int64_t>(t_q15);
    const int64_t t2 = (t * t) >> 15; // Q15

    // Coefficients scaled for pi/2 radians in Q15:
    // pi/2 = 1.5707963 -> c1 = 51472 (1.570796 * 32768)
    // -(pi/2)^3 / 6 = -0.645964 -> c3 = -21166
    // (pi/2)^5 / 120 = 0.0796926 -> c5 = 2611
    constexpr int64_t C1 = 51472LL;
    constexpr int64_t C3 = -21166LL;
    constexpr int64_t C5 = 2611LL;

    const int64_t h3 = C3 + ((C5 * t2) >> 15);
    const int64_t h1 = C1 + ((h3 * t2) >> 15);
    int64_t s  = (t * h1) >> 15;
    if (s > 32767LL) s = 32767LL;
    if (s < 0LL) s = 0LL;
    return static_cast<int32_t>(s);
}

constexpr void zvd_sincos_q15_from_phase32(uint32_t phase32, int32_t* out_sin_q15, int32_t* out_cos_q15) noexcept {
    // Top 2 bits select quadrant [0..3], remaining 30 bits map to [0, pi/2)
    const uint32_t quad  = phase32 >> 30;
    const uint32_t rem30 = phase32 & 0x3FFFFFFFU;
    const uint32_t u_q15 = rem30 >> 15; // [0..32767]

    const uint32_t sin_arg = ((quad & 1U) == 0U) ? u_q15 : (32768U - u_q15);
    const uint32_t cos_arg = ((quad & 1U) == 0U) ? (32768U - u_q15) : u_q15;

    int32_t s = zvd_sin_q15_quadrant(sin_arg);
    int32_t c = zvd_sin_q15_quadrant(cos_arg);

    if (quad == 1U || quad == 2U) {
        c = -c;
    }
    if (quad == 2U || quad == 3U) {
        s = -s;
    }

    *out_sin_q15 = s;
    *out_cos_q15 = c;
}

constexpr SphereNodeQ15 zvd_c120_node_q15(uint8_t sector_id) noexcept {
    const uint16_t sec = static_cast<uint16_t>(sector_id % ZVD_SPHERE_SECTORS);
    const bool south = (sec >= ZVD_SPHERE_HEMISPHERE_SECTORS);
    const uint16_t i = south ? static_cast<uint16_t>(sec - ZVD_SPHERE_HEMISPHERE_SECTORS) : sec;

    // z_raw in [-119..+119] on scale 120 (2 * 60)
    constexpr int64_t SCALE = static_cast<int64_t>(ZVD_SPHERE_HEMISPHERE_SECTORS) * 2LL;
    const int64_t z_raw = SCALE - (2LL * static_cast<int64_t>(i) + 1LL);
    const uint64_t r2_scaled = static_cast<uint64_t>(SCALE * SCALE - z_raw * z_raw);
    const uint64_t r_scaled = zvd_isqrt_u64(r2_scaled);

    // Golden angle step in 32-bit phase: round(2^32 / phi^2) = 1640531527
    constexpr uint32_t GOLDEN_PHASE32 = 1640531527U;
    const uint32_t phase32 = static_cast<uint32_t>(i) * GOLDEN_PHASE32;

    int32_t sin_q15 = 0;
    int32_t cos_q15 = 0;
    zvd_sincos_q15_from_phase32(phase32, &sin_q15, &cos_q15);

    // x_q15 = (r_scaled / 120) * cos_q15, z_q15 = (z_raw / 120) * 32767
    const int64_t r_q15 = (static_cast<int64_t>(r_scaled) * 32767LL) / SCALE;
    int64_t x = (r_q15 * static_cast<int64_t>(cos_q15)) >> 15;
    int64_t y = (r_q15 * static_cast<int64_t>(sin_q15)) >> 15;
    int64_t z = (z_raw * 32767LL) / SCALE;

    if (south) {
        x = -x;
        y = -y;
        z = -z;
    }

    return SphereNodeQ15{
        zvd_clamp_i16(x),
        zvd_clamp_i16(y),
        zvd_clamp_i16(z),
        sec
    };
}

inline void zvd_c120_neighbors(uint8_t sector_id, uint8_t out_nb[3]) noexcept {
    constexpr uint8_t M = static_cast<uint8_t>(ZVD_SPHERE_HEMISPHERE_SECTORS);
    const uint8_t sec = static_cast<uint8_t>(sector_id % ZVD_SPHERE_SECTORS);
    const uint8_t base = (sec >= M) ? M : 0U;
    const uint8_t local = static_cast<uint8_t>(sec - base);

    // Steps 23 and 37 are coprime with 60 (gcd(23, 60) = 1), plus +30 involution chord
    out_nb[0] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 23U) % M));
    out_nb[1] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 37U) % M));
    out_nb[2] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 30U) % M));
}

inline uint8_t nearest_hemisphere_node(
    int64_t px, int64_t py, int64_t pz,
    ZvdSphereDomain domain
) noexcept {
    constexpr int M = static_cast<int>(ZVD_SPHERE_HEMISPHERE_SECTORS);
    const uint8_t base = (domain == ZvdSphereDomain::DATA) ? static_cast<uint8_t>(M) : 0U;

    const int64_t px14 = px >> 1;
    const int64_t py14 = py >> 1;
    const int64_t pz14 = pz >> 1;

    // Initial index estimate along z: z goes from +1 (i=0) to -1 (i=59)
    int64_t clamped_z = pz;
    if (clamped_z > 32767LL) clamped_z = 32767LL;
    if (clamped_z < -32767LL) clamped_z = -32767LL;

    int64_t est = ((32767LL - clamped_z) * static_cast<int64_t>(M - 1)) / 65534LL;
    if (est < 0LL) est = 0LL;
    if (est >= static_cast<int64_t>(M)) est = static_cast<int64_t>(M - 1);
    const int i0 = static_cast<int>(est);

    constexpr int FIB_OFFSETS[11] = {-8, -5, -3, -2, -1, 0, 1, 2, 3, 5, 8};

    uint8_t best_sector = static_cast<uint8_t>(base + static_cast<uint8_t>(i0));
    int64_t best_dot = -9223372036854775807LL;

    for (int k = 0; k < 11; ++k) {
        int cand = (i0 + FIB_OFFSETS[k]) % M;
        if (cand < 0) cand += M;
        const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(cand));
        const SphereNodeQ15 node = zvd_c120_node_q15(sec);

        const int64_t d = px14 * static_cast<int64_t>(node.x) +
                          py14 * static_cast<int64_t>(node.y) +
                          pz14 * static_cast<int64_t>(node.z);
        if (d > best_dot) {
            best_dot = d;
            best_sector = sec;
        }
    }

    return best_sector;
}

} // namespace ZvdSphericalDetail
// =====================================================================
// SECTION 2B: ZERO-LUT HARMONIC CASCADE (2!..5! + 150) & 3-4-5 METRICS
// =====================================================================
namespace ZvdSphericalDetail {

struct alignas(8) PosHarmonicQ8 {
    int16_t gx;
    int16_t gy;
    int16_t gz;
    int16_t pad;
};

constexpr int16_t zvd_clamp_q8_i16(int64_t v) noexcept {
    if (v > 512LL) return 512;
    if (v < -512LL) return -512;
    return static_cast<int16_t>(v);
}

// Factorial-Horner cascade (2!, 3!, 4!, 5!) + bridge 150 = 3! + 4! + 5! + 150
// using incremental pos_sq (pos_sq_next = pos_sq + (pos << 1) + 1) in int64_t.
inline PosHarmonicQ8 zvd_eval_pos_harmonic_q8(size_t pos, int64_t pos_sq) noexcept {
    constexpr int64_t FACT_2 = 2LL;
    constexpr int64_t FACT_3 = 6LL;
    constexpr int64_t FACT_4 = 24LL;
    constexpr int64_t FACT_5 = 120LL;
    constexpr int64_t BRIDGE_150 = 150LL; // (128 + 16 + 4 + 2)

    const int64_t p = static_cast<int64_t>(pos);
    const int64_t u_q8 = static_cast<int64_t>((pos * 29U) & 0xFFU) - 128LL; // [-128..+127]

    // Horner cascade over factorials 2!..5! in Q8 fixed-point
    int64_t h5 = FACT_5 * u_q8;
    int64_t h4 = (FACT_4 << 8) + ((h5 * u_q8) >> 8);
    int64_t h3 = (FACT_3 << 8) + ((h4 * u_q8) >> 8);
    int64_t h2 = (FACT_2 << 8) + ((h3 * u_q8) >> 8);
    int64_t horner_q8 = (h2 * u_q8) >> 8;

    // Combine with incremental Newton difference pos_sq and bridge 150
    const int64_t bridge_term = (BRIDGE_150 * (p + 1LL)) + ((pos_sq * BRIDGE_150) >> 9);
    const int64_t base_wave = (horner_q8 >> 4) + (bridge_term >> 6);

    const size_t phase = pos % 10u;
    const int32_t sx = ((phase % 2u) == 0u) ? 1 : -1;
    const int32_t sy = ((phase % 3u) == 1u) ? -1 : 1;
    const int32_t sz = ((phase % 5u) >= 2u) ? -1 : 1;
    const int32_t blk_sign = (((pos / 10u) & 1u) != 0u) ? -1 : 1;

    const int32_t w0 = static_cast<int32_t>((pos % 5u)) + 1;
    const int32_t w1 = static_cast<int32_t>((pos + 1u) % 5u) + 1;
    const int32_t w2 = static_cast<int32_t>((pos + 2u) % 5u) + 1;

    const int64_t raw_x = (base_wave * static_cast<int64_t>(w0 * sx * blk_sign)) / 5LL;
    const int64_t raw_y = (base_wave * static_cast<int64_t>(w1 * sy * blk_sign)) / 5LL;
    const int64_t raw_z = (base_wave * static_cast<int64_t>(w2 * sz * blk_sign)) / 5LL;

    return PosHarmonicQ8{
        zvd_clamp_q8_i16(raw_x >> 3),
        zvd_clamp_q8_i16(raw_y >> 3),
        zvd_clamp_q8_i16(raw_z >> 3),
        0
    };
}

inline int32_t zvd_route_sign_x(size_t i) noexcept {
    const int32_t v = static_cast<int32_t>((static_cast<uint32_t>(i) * 13U + 7U) % 2U);
    return (v * 2) - 1;
}

inline int32_t zvd_route_sign_y(size_t i) noexcept {
    const int32_t v = static_cast<int32_t>((static_cast<uint32_t>(i) * 29U + 11U) % 3U);
    return v - 1;
}

inline int32_t zvd_route_sign_z(size_t i) noexcept {
    const int32_t v = static_cast<int32_t>((static_cast<uint32_t>(i) * 47U + 19U) % 5U);
    return v - 2;
}

inline void unpack_layer_500(const uint8_t packed[167], int8_t out_pentads[500]) noexcept {
    if (!packed || !out_pentads) return;
    size_t idx = 0;
    int8_t tri[3]{0, 0, 0};

    for (size_t b = 0; b < 166u; ++b) {
        uint8_t code = packed[b];
        if (code >= 125u) code = static_cast<uint8_t>(code - 125u);
        zvd_unpack_base5_triplet(code, tri);
        out_pentads[idx++] = tri[0];
        out_pentads[idx++] = tri[1];
        out_pentads[idx++] = tri[2];
    }

    uint8_t tail_code = static_cast<uint8_t>(packed[166u] % 25u);
    zvd_unpack_base5_triplet(tail_code, tri);
    out_pentads[idx++] = tri[0];
    out_pentads[idx++] = tri[1];
}

constexpr uint8_t zvd_shell_from_345_metric(int64_t sx, int64_t sy, int64_t sz) noexcept {
    const uint64_t ax = static_cast<uint64_t>(sx < 0 ? -sx : sx);
    const uint64_t ay = static_cast<uint64_t>(sy < 0 ? -sy : sy);
    const uint64_t az = static_cast<uint64_t>(sz < 0 ? -sz : sz);
    const uint64_t m345 = (3ULL * ax) + (4ULL * ay) + (5ULL * az);
    return static_cast<uint8_t>((m345 >> 12) & 0x0Fu);
}

} // namespace ZvdSphericalDetail
// =====================================================================
// SECTION 3: ZERO-LUT V3 ROUTING, PACKET ENTRY & SUB-CELL PROJECTION
// =====================================================================
inline ZvdSphericalCoord zvd_spherical_route_monolith_v3(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    int64_t acc_fx = 0LL, acc_fy = 0LL, acc_fz = 0LL;
    int64_t acc_vx = 0LL, acc_vy = 0LL, acc_vz = 0LL;
    int64_t face_energy = 0LL;
    int64_t vertex_energy = 0LL;

    const uint8_t* __restrict__ f_ptr = mono.face_packed;
    const uint8_t* __restrict__ v_ptr = mono.vertex_packed;

    int64_t f_sum_x = 0LL, f_sum_y = 0LL, f_sum_z = 0LL;
    int64_t v_sum_x = 0LL, v_sum_y = 0LL, v_sum_z = 0LL;
    int64_t pos_sq = 0LL;

    for (size_t b = 0; b < static_cast<size_t>(ZVD_SPHERE_TRIAD_BYTES); ++b) {
        const int64_t dq = (static_cast<int64_t>(b) << 1) + 1LL;

        uint8_t fcode = f_ptr[b];
        if (fcode >= 125u) fcode = static_cast<uint8_t>(fcode - 125u);

        uint8_t vcode = v_ptr[b];
        if (vcode >= 125u) vcode = static_cast<uint8_t>(vcode - 125u);

        if (fcode == 62u && vcode == 62u) {
            pos_sq += dq;
            continue;
        }

        int8_t f_tri[3]{0, 0, 0};
        int8_t v_tri[3]{0, 0, 0};
        ZvdSphericalDetail::zvd_unpack_base5_triplet(fcode, f_tri);
        ZvdSphericalDetail::zvd_unpack_base5_triplet(vcode, v_tri);

        const int64_t fa = static_cast<int64_t>(f_tri[0]);
        const int64_t fb = static_cast<int64_t>(f_tri[1]);
        const int64_t fc = static_cast<int64_t>(f_tri[2]);

        const int64_t va = static_cast<int64_t>(v_tri[0]);
        const int64_t vb = static_cast<int64_t>(v_tri[1]);
        const int64_t vc = static_cast<int64_t>(v_tri[2]);

        const int64_t fx3 = (fa << 1) + fa;
        const int64_t fy4 = fb << 2;
        const int64_t fz5 = (fc << 2) + fc;

        const int64_t vx3 = (va << 1) + va;
        const int64_t vy4 = vb << 2;
        const int64_t vz5 = (vc << 2) + vc;

        const int64_t afx3 = fx3 < 0LL ? -fx3 : fx3;
        const int64_t afy4 = fy4 < 0LL ? -fy4 : fy4;
        const int64_t afz5 = fz5 < 0LL ? -fz5 : fz5;

        const int64_t avx3 = vx3 < 0LL ? -vx3 : vx3;
        const int64_t avy4 = vy4 < 0LL ? -vy4 : vy4;
        const int64_t avz5 = vz5 < 0LL ? -vz5 : vz5;

        face_energy   += afx3 + afy4 + afz5;
        vertex_energy += avx3 + avy4 + avz5;

        const ZvdSphericalDetail::PosHarmonicQ8 hk =
            ZvdSphericalDetail::zvd_eval_pos_harmonic_q8(b, pos_sq);

        f_sum_x += fx3 * static_cast<int64_t>(hk.gx);
        f_sum_y += fy4 * static_cast<int64_t>(hk.gy);
        f_sum_z += fz5 * static_cast<int64_t>(hk.gz);

        v_sum_x += vx3 * static_cast<int64_t>(hk.gx);
        v_sum_y += vy4 * static_cast<int64_t>(hk.gy);
        v_sum_z += vz5 * static_cast<int64_t>(hk.gz);

        pos_sq += dq;
    }

    acc_fx = f_sum_x >> 8;
    acc_fy = f_sum_y >> 8;
    acc_fz = f_sum_z >> 8;

    acc_vx = v_sum_x >> 8;
    acc_vy = v_sum_y >> 8;
    acc_vz = v_sum_z >> 8;

    const uint8_t f_tail = static_cast<uint8_t>(mono.face_packed[166u] % 25u);
    const uint8_t v_tail = static_cast<uint8_t>(mono.vertex_packed[166u] % 25u);
    int8_t f_tri_tail[3]{0, 0, 0};
    int8_t v_tri_tail[3]{0, 0, 0};
    ZvdSphericalDetail::zvd_unpack_base5_triplet(f_tail, f_tri_tail);
    ZvdSphericalDetail::zvd_unpack_base5_triplet(v_tail, v_tri_tail);

    const int64_t ft0 = static_cast<int64_t>(f_tri_tail[0]);
    const int64_t ft1 = static_cast<int64_t>(f_tri_tail[1]);
    const int64_t vt0 = static_cast<int64_t>(v_tri_tail[0]);
    const int64_t vt1 = static_cast<int64_t>(v_tri_tail[1]);

    const int64_t aft0 = ft0 < 0LL ? -ft0 : ft0;
    const int64_t aft1 = ft1 < 0LL ? -ft1 : ft1;
    const int64_t avt0 = vt0 < 0LL ? -vt0 : vt0;
    const int64_t avt1 = vt1 < 0LL ? -vt1 : vt1;

    face_energy   += (aft0 << 2) + aft0 + (aft1 << 2);
    vertex_energy += (avt0 << 2) + avt0 + (avt1 << 2);

    acc_fx += (ft0 << 3) + (ft0 << 2) - ((ft1 << 4) - ft1);
    acc_fy += ((ft0 << 4) - ft0) + (ft1 << 4);
    acc_fz += (ft0 << 4) - ((ft1 << 3) + (ft1 << 2));

    acc_vx += (vt0 << 3) + (vt0 << 2) + ((vt1 << 4) - vt1);
    acc_vy += ((vt0 << 4) - vt0) - (vt1 << 4);
    acc_vz += (vt0 << 4) + ((vt1 << 3) + (vt1 << 2));

    const int64_t sum_plus_x  = acc_fx + acc_vx;
    const int64_t sum_plus_y  = acc_fy + acc_vy;
    const int64_t sum_plus_z  = acc_fz + acc_vz;
    const int64_t sum_minus_x = acc_fx - acc_vx;
    const int64_t sum_minus_y = acc_fy - acc_vy;
    const int64_t sum_minus_z = acc_fz - acc_vz;

    ZvdSphereDomain resolved = domain;
    if (resolved == ZvdSphereDomain::AUTO) {
        resolved = (face_energy >= vertex_energy) ? ZvdSphereDomain::CODE : ZvdSphereDomain::DATA;
    }

    const int64_t sum_x = (resolved == ZvdSphereDomain::CODE) ? sum_minus_x : sum_plus_x;
    const int64_t sum_y = (resolved == ZvdSphereDomain::CODE) ? sum_minus_y : sum_plus_y;
    const int64_t sum_z = (resolved == ZvdSphereDomain::CODE) ? sum_minus_z : sum_plus_z;

    // Integer-only Q15 normalization with overflow guard before squaring into uint64_t
    int64_t sx = sum_x;
    int64_t sy = sum_y;
    int64_t sz = sum_z;
    constexpr int64_t kSafeAbsMax = 1500000000LL;
    while (true) {
        const uint64_t ax = static_cast<uint64_t>(sx < 0LL ? -sx : sx);
        const uint64_t ay = static_cast<uint64_t>(sy < 0LL ? -sy : sy);
        const uint64_t az = static_cast<uint64_t>(sz < 0LL ? -sz : sz);
        uint64_t max_a = ax;
        if (ay > max_a) max_a = ay;
        if (az > max_a) max_a = az;
        if (max_a <= static_cast<uint64_t>(kSafeAbsMax)) break;
        sx >>= 1;
        sy >>= 1;
        sz >>= 1;
    }

    const uint64_t ux = static_cast<uint64_t>(sx < 0LL ? -sx : sx);
    const uint64_t uy = static_cast<uint64_t>(sy < 0LL ? -sy : sy);
    const uint64_t uz = static_cast<uint64_t>(sz < 0LL ? -sz : sz);
    const uint64_t norm2 = (ux * ux) + (uy * uy) + (uz * uz);
    const uint64_t norm = ZvdSphericalDetail::zvd_isqrt_u64(norm2);

    int64_t qx = 32767LL, qy = 0LL, qz = 0LL;
    if (norm > 0ULL) {
        const int64_t n_i64 = static_cast<int64_t>(norm);
        qx = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sx * 32767LL) / n_i64));
        qy = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sy * 32767LL) / n_i64));
        qz = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sz * 32767LL) / n_i64));
    }

    uint8_t weakest = 0u;
    int64_t min_abs = qx < 0LL ? -qx : qx;
    const int64_t ay_q = qy < 0LL ? -qy : qy;
    const int64_t az_q = qz < 0LL ? -qz : qz;
    if (ay_q < min_abs) { min_abs = ay_q; weakest = 1u; }
    if (az_q < min_abs) { min_abs = az_q; weakest = 2u; }

    const uint8_t sector = ZvdSphericalDetail::nearest_hemisphere_node(qx, qy, qz, resolved);
    const uint64_t mix_shell = ZvdSphericalDetail::zvd_shell_from_345_metric(sum_x, sum_y, sum_z);
    const uint8_t shell = static_cast<uint8_t>((mix_shell ^ ((root_hash64 ^ (root_hash64 >> 32)) & 0x0FULL)) & 0x0FULL);

    const uint64_t afx = static_cast<uint64_t>(acc_fx < 0LL ? -acc_fx : acc_fx);
    const uint64_t afy = static_cast<uint64_t>(acc_fy < 0LL ? -acc_fy : acc_fy);
    const uint64_t afz = static_cast<uint64_t>(acc_fz < 0LL ? -acc_fz : acc_fz);
    const uint64_t avx = static_cast<uint64_t>(acc_vx < 0LL ? -acc_vx : acc_vx);
    const uint64_t avy = static_cast<uint64_t>(acc_vy < 0LL ? -acc_vy : acc_vy);
    const uint64_t avz = static_cast<uint64_t>(acc_vz < 0LL ? -acc_vz : acc_vz);

    const uint64_t f_mag = (3ULL * afx) + (4ULL * afy) + (5ULL * afz);
    const uint64_t v_mag = (3ULL * avx) + (4ULL * avy) + (5ULL * avz);

    const uint64_t same_axes =
        static_cast<uint64_t>(((acc_fx ^ acc_vx) >= 0LL) ? 1u : 0u) +
        static_cast<uint64_t>(((acc_fy ^ acc_vy) >= 0LL) ? 1u : 0u) +
        static_cast<uint64_t>(((acc_fz ^ acc_vz) >= 0LL) ? 1u : 0u);

    uint8_t lock_val = 0u;
    const uint64_t max_mag = (f_mag >= v_mag) ? f_mag : v_mag;
    const uint64_t min_mag = (f_mag <  v_mag) ? f_mag : v_mag;
    if (max_mag > 0ULL && same_axes > 0ULL) {
        const uint64_t raw_lock = (min_mag * (same_axes * 85ULL)) / max_mag;
        lock_val = static_cast<uint8_t>(raw_lock > 255ULL ? 255ULL : raw_lock);
    }

    return ZvdSphericalCoord{
        sector,
        shell,
        static_cast<uint8_t>(resolved == ZvdSphereDomain::DATA ? 2u : 1u),
        weakest,
        lock_val,
        0
    };
}

inline ZvdSphericalCoord zvd_spherical_route_monolith_v2(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    int8_t f_vals[500]{};
    int8_t v_vals[500]{};
    ZvdSphericalDetail::unpack_layer_500(mono.face_packed, f_vals);
    ZvdSphericalDetail::unpack_layer_500(mono.vertex_packed, v_vals);

    uint32_t face_energy = 0u;
    uint32_t vertex_energy = 0u;
    for (size_t i = 0; i < 500u; ++i) {
        const int32_t af = f_vals[i] < 0 ? -static_cast<int32_t>(f_vals[i]) : static_cast<int32_t>(f_vals[i]);
        const int32_t av = v_vals[i] < 0 ? -static_cast<int32_t>(v_vals[i]) : static_cast<int32_t>(v_vals[i]);
        face_energy   += static_cast<uint32_t>(af);
        vertex_energy += static_cast<uint32_t>(av);
    }

    ZvdSphereDomain resolved = domain;
    if (resolved == ZvdSphereDomain::AUTO) {
        resolved = (face_energy >= vertex_energy) ? ZvdSphereDomain::CODE : ZvdSphereDomain::DATA;
    }

    int64_t sum_x = 0LL, sum_y = 0LL, sum_z = 0LL;
    for (size_t i = 0; i < 500u; ++i) {
        const int32_t term = (resolved == ZvdSphereDomain::CODE)
            ? (static_cast<int32_t>(f_vals[i]) - static_cast<int32_t>(v_vals[i]))
            : (static_cast<int32_t>(f_vals[i]) + static_cast<int32_t>(v_vals[i]));

        const int64_t sx = static_cast<int64_t>(ZvdSphericalDetail::zvd_route_sign_x(i));
        const int64_t sy = static_cast<int64_t>(ZvdSphericalDetail::zvd_route_sign_y(i));
        const int64_t sz = static_cast<int64_t>(ZvdSphericalDetail::zvd_route_sign_z(i));

        sum_x += static_cast<int64_t>(term) * sx;
        sum_y += static_cast<int64_t>(term) * sy;
        sum_z += static_cast<int64_t>(term) * sz;
    }

    const int64_t abs_x = sum_x < 0LL ? -sum_x : sum_x;
    const int64_t abs_y = sum_y < 0LL ? -sum_y : sum_y;
    const int64_t abs_z = sum_z < 0LL ? -sum_z : sum_z;
    int64_t max_abs = abs_x;
    if (abs_y > max_abs) max_abs = abs_y;
    if (abs_z > max_abs) max_abs = abs_z;

    int64_t qx = 0LL, qy = 0LL, qz = 0LL;
    if (max_abs > 0LL) {
        qx = (sum_x * 32767LL) / max_abs;
        qy = (sum_y * 32767LL) / max_abs;
        qz = (sum_z * 32767LL) / max_abs;
    } else {
        qx = 32767LL;
    }

    uint8_t weakest = 0u;
    int64_t min_abs = qx < 0LL ? -qx : qx;
    const int64_t ay = qy < 0LL ? -qy : qy;
    const int64_t az = qz < 0LL ? -qz : qz;
    if (ay < min_abs) { min_abs = ay; weakest = 1u; }
    if (az < min_abs) { min_abs = az; weakest = 2u; }

    const uint8_t sector = ZvdSphericalDetail::nearest_hemisphere_node(qx, qy, qz, resolved);
    const uint8_t shell  = static_cast<uint8_t>((root_hash64 ^ (root_hash64 >> 32)) & 0x0FULL);

    return ZvdSphericalCoord{
        sector,
        shell,
        static_cast<uint8_t>(resolved == ZvdSphereDomain::DATA ? 2u : 1u),
        weakest,
        128u,
        0
    };
}

inline ZvdSphericalCoord zvd_spherical_route_monolith(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    return zvd_spherical_route_monolith_v2(mono, root_hash64, domain);
}

#ifndef ZVD_ROUTER_USE_V3
#define ZVD_ROUTER_USE_V3 1
#endif

// Default routes via V3; pass -DZVD_ROUTER_USE_V3=0 to select V2.
inline ZvdSphericalCoord zvd_spherical_route_monolith_active(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
#if ZVD_ROUTER_USE_V3
    return zvd_spherical_route_monolith_v3(mono, root_hash64, domain);
#else
    return zvd_spherical_route_monolith_v2(mono, root_hash64, domain);
#endif
}

inline ZvdSphericalCoord zvd_spherical_route_packet(
    const ZVD_DatacenterPacket& pkt,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(pkt.monolith, pkt.fast_hash64, domain);
    coord.gl_invariant = pkt.gl_invariant;
    const uint32_t geo_lock = static_cast<uint32_t>(coord.resonance_lock);
    const uint32_t core_lock = static_cast<uint32_t>(pkt.resonance_lock);
    const uint32_t fused = ((geo_lock * 3u) + (core_lock * 5u) + 4u) >> 3;
    coord.resonance_lock = static_cast<uint8_t>(fused > 255u ? 255u : fused);
    return coord;
}

// Array-free integer sub-cell projection using cyclic rotations of (12, 15, 16)
// and sign bits from cube_idx / geo_id, normalized via zvd_isqrt_u64.
constexpr ZvdSphericalDetail::SphereNodeQ15 zvd_spherical_project_subcell(
    ZvdSphericalCoord macro_coord,
    uint16_t cube_idx,
    uint16_t geo_id
) noexcept {
    const uint8_t base_id = static_cast<uint8_t>(macro_coord.sector_id % ZVD_SPHERE_SECTORS);
    const ZvdSphericalDetail::SphereNodeQ15 base = ZvdSphericalDetail::zvd_c120_node_q15(base_id);

    const uint32_t c_mod = static_cast<uint32_t>(cube_idx % 6u);
    const uint32_t g_mod = static_cast<uint32_t>(geo_id % 12u);

    const uint32_t c_rot = c_mod % 3u;
    const int64_t cb0 = (c_rot == 0u) ? 12LL : ((c_rot == 1u) ? 15LL : 16LL);
    const int64_t cb1 = (c_rot == 0u) ? 15LL : ((c_rot == 1u) ? 16LL : 12LL);
    const int64_t cb2 = (c_rot == 0u) ? 16LL : ((c_rot == 1u) ? 12LL : 15LL);

    const int64_t cx = ((c_mod & 1u) != 0u) ? -cb0 : cb0;
    const int64_t cy = ((c_mod & 2u) != 0u) ? -cb1 : cb1;
    const int64_t cz = ((c_mod == 4u || c_mod == 5u)) ? -cb2 : cb2;

    const uint32_t g_rot = g_mod % 3u;
    const int64_t tb0 = (g_rot == 0u) ? 16LL : ((g_rot == 1u) ? 15LL : 12LL);
    const int64_t tb1 = (g_rot == 0u) ? 12LL : ((g_rot == 1u) ? 16LL : 15LL);
    const int64_t tb2 = (g_rot == 0u) ? 15LL : ((g_rot == 1u) ? 12LL : 16LL);

    const int64_t tx = ((g_mod & 1u) != 0u) ? -tb0 : tb0;
    const int64_t ty = ((g_mod & 2u) != 0u) ? -tb1 : tb1;
    const int64_t tz = ((g_mod & 4u) != 0u) ? -tb2 : tb2;

    const int64_t ox = cx + tx;
    const int64_t oy = cy + ty;
    const int64_t oz = cz + tz;

    const int64_t q_ox = (ox * 32767LL) / 50LL;
    const int64_t q_oy = (oy * 32767LL) / 50LL;
    const int64_t q_oz = (oz * 32767LL) / 50LL;

    const int64_t bx = ((static_cast<int64_t>(base.x) * 7LL) + q_ox) >> 3;
    const int64_t by = ((static_cast<int64_t>(base.y) * 7LL) + q_oy) >> 3;
    const int64_t bz = ((static_cast<int64_t>(base.z) * 7LL) + q_oz) >> 3;

    const uint64_t ux = static_cast<uint64_t>(bx < 0LL ? -bx : bx);
    const uint64_t uy = static_cast<uint64_t>(by < 0LL ? -by : by);
    const uint64_t uz = static_cast<uint64_t>(bz < 0LL ? -bz : bz);
    const uint64_t norm2 = (ux * ux) + (uy * uy) + (uz * uz);
    const uint64_t norm = ZvdSphericalDetail::zvd_isqrt_u64(norm2);

    int16_t rx = base.x;
    int16_t ry = base.y;
    int16_t rz = base.z;
    if (norm > 0ULL) {
        const int64_t n_i64 = static_cast<int64_t>(norm);
        rx = ZvdSphericalDetail::zvd_clamp_i16((bx * 32767LL) / n_i64);
        ry = ZvdSphericalDetail::zvd_clamp_i16((by * 32767LL) / n_i64);
        rz = ZvdSphericalDetail::zvd_clamp_i16((bz * 32767LL) / n_i64);
    }

    return ZvdSphericalDetail::SphereNodeQ15{rx, ry, rz, base.id};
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
    const int n = std::snprintf(out_dir, 512, "%s/S%03u/R%02u",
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
#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)
inline bool zvd_spherical_put_encoded_cell(
    const char* vault_dir,
    const MacroCellWorkspace& ws,
    const uint8_t* data,
    size_t len,
    const char* master_key,
    ZvdCodecTopologyMode mode,
    char out_path[512],
    ZvdSphericalCoord* out_coord = nullptr,
    bool* out_deduplicated = nullptr,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    if (!vault_dir || !data || len == 0) return false;

    const ZvdSphericalCoord coord =
        zvd_spherical_route_monolith_active(ws.root_monolith, ws.root_hash64, domain);
    if (out_coord) *out_coord = coord;

    char shard_dir[512]{};
    if (!zvd_spherical_shard_dir(vault_dir, coord, shard_dir)) return false;

    return zvd_storage_put_nested_cell(
        shard_dir, data, len, master_key, mode, out_path, out_deduplicated
    );
}
#endif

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
#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)
    if (!vault_dir || !data || len == 0 || len > ZVD_MAX_MACRO_CELL_BYTES) return false;

    alignas(64) static thread_local MacroCellWorkspace probe_ws;
    if (!zvd_nested_encode_macro_cell(data, len, master_key, mode, probe_ws)) {
        probe_ws.icosa_anchor_120.fill(0);
        return false;
    }

    const ZvdSphericalCoord coord =
        zvd_spherical_route_monolith_active(probe_ws.root_monolith, probe_ws.root_hash64, domain);
    if (out_coord) *out_coord = coord;

    char shard_dir[512]{};
    if (!zvd_spherical_shard_dir(vault_dir, coord, shard_dir)) {
        probe_ws.icosa_anchor_120.fill(0);
        return false;
    }

    const bool ok = zvd_storage_put_nested_cell(
        shard_dir, data, len, master_key, mode, out_path, out_deduplicated
    );
    probe_ws.icosa_anchor_120.fill(0);
    return ok;
#else
    (void)vault_dir;
    (void)data;
    (void)len;
    (void)master_key;
    (void)mode;
    (void)out_path;
    (void)out_coord;
    (void)out_deduplicated;
    (void)domain;
    return false;
#endif
}

inline void zvd_spherical_replication_peers(
    uint8_t sector_id,
    uint8_t out_replica_sectors[2]
) noexcept {
    if (!out_replica_sectors) return;
    const uint8_t s = static_cast<uint8_t>(sector_id % ZVD_SPHERE_SECTORS);
    uint8_t nb[3]{0u, 0u, 0u};
    ZvdSphericalDetail::zvd_c120_neighbors(s, nb);
    out_replica_sectors[0] = nb[0];
    out_replica_sectors[1] = static_cast<uint8_t>((s + ZVD_SPHERE_HEMISPHERE_SECTORS) % ZVD_SPHERE_SECTORS);
}

// =====================================================================
// SECTION 5: RESONANCE-AWARE PETAL SEARCH & BATCH ROUTING
// =====================================================================
inline bool zvd_spherical_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    char out_best_path[512],
    double* out_best_score,
    MacroCellDiskHeader* out_best_header = nullptr,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO,
    uint64_t expected_root_hash64 = 0ULL
) noexcept {
#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)
    if (!vault_dir || !out_best_path) return false;

    const ZvdSphericalCoord base = zvd_spherical_route_monolith_active(query_monolith, 0ULL, domain);
    const ZvdSphereDomain target_domain = (base.sector_id >= ZVD_SPHERE_HEMISPHERE_SECTORS)
        ? ZvdSphereDomain::DATA
        : ZvdSphereDomain::CODE;

    const ZvdSphericalDetail::SphereNodeQ15 base_node =
        ZvdSphericalDetail::zvd_c120_node_q15(base.sector_id);
    int64_t rx = static_cast<int64_t>(base_node.x);
    int64_t ry = static_cast<int64_t>(base_node.y);
    int64_t rz = static_cast<int64_t>(base_node.z);
    if (base.weakest_bit == 0u) rx = -rx;
    else if (base.weakest_bit == 1u) ry = -ry;
    else rz = -rz;

    const uint8_t probe_flip =
        ZvdSphericalDetail::nearest_hemisphere_node(rx, ry, rz, target_domain);

    uint8_t nb[3]{0u, 0u, 0u};
    ZvdSphericalDetail::zvd_c120_neighbors(base.sector_id, nb);

    const bool high_lock = (base.resonance_lock >= 180u);
    uint8_t petal[5]{};
    if (high_lock) {
        petal[0] = base.sector_id;
        petal[1] = probe_flip;
        petal[2] = nb[0];
        petal[3] = nb[1];
        petal[4] = nb[2];
    } else {
        petal[0] = base.sector_id;
        petal[1] = nb[0];
        petal[2] = nb[1];
        petal[3] = nb[2];
        petal[4] = probe_flip;
    }

    uint64_t mask_lo = 0ULL;
    uint64_t mask_hi = 0ULL;

    bool found = false;
    bool exact_root_matched = false;
    double best_score = -1.0;
    char cand_path[512]{};
    MacroCellDiskHeader cand_hdr{};

    for (uint8_t p = 0u; p < 5u; ++p) {
        const uint8_t sec = petal[p];
        if (sec >= ZVD_SPHERE_SECTORS) continue;

        const uint64_t bit = (sec < 64u) ? (1ULL << sec) : (1ULL << (sec - 64u));
        uint64_t& word = (sec < 64u) ? mask_lo : mask_hi;
        if ((word & bit) != 0ULL) continue;
        word |= bit;

        char sec_dir[512]{};
        const int sn = std::snprintf(
            sec_dir, sizeof(sec_dir), "%s/S%03u", vault_dir, static_cast<unsigned>(sec)
        );
        if (sn <= 0 || sn >= static_cast<int>(sizeof(sec_dir))) continue;

#ifndef _WIN32
        if (::access(sec_dir, F_OK) != 0) continue;
#endif

        for (uint8_t r = 0u; r < ZVD_SPHERE_SHELLS; ++r) {
            char shard_dir[512]{};
            const ZvdSphericalCoord probe_coord{
                sec,
                r,
                static_cast<uint8_t>(target_domain),
                base.weakest_bit,
                base.resonance_lock,
                base.gl_invariant
            };
            if (!zvd_spherical_shard_dir(vault_dir, probe_coord, shard_dir)) {
                continue;
            }
            double sc = -1.0;
            if (zvd_storage_search_by_vector(
                    shard_dir, query_monolith, query_gl_inv, cand_path, &sc, &cand_hdr)) {
                const bool hash_ok =
                    (expected_root_hash64 == 0ULL) || (cand_hdr.root_hash64 == expected_root_hash64);
                if (expected_root_hash64 != 0ULL && sc >= 0.9999) {
                    if (hash_ok) {
                        found = true;
                        exact_root_matched = true;
                        best_score = sc;
                        std::snprintf(out_best_path, 512, "%s", cand_path);
                        if (out_best_header) *out_best_header = cand_hdr;
                        break;
                    }
                    continue;
                }
                if (!found || sc > best_score) {
                    found = true;
                    best_score = sc;
                    std::snprintf(out_best_path, 512, "%s", cand_path);
                    if (out_best_header) *out_best_header = cand_hdr;
                }
            }
        }

        if (exact_root_matched) {
            break;
        }
        if (expected_root_hash64 == 0ULL && high_lock && found && p <= 1u && best_score >= 0.92) {
            break;
        }
    }

    if (found) {
        if (out_best_score) *out_best_score = best_score;
        return true;
    }
    return zvd_storage_search_by_vector(
        vault_dir, query_monolith, query_gl_inv, out_best_path, out_best_score, out_best_header
    );
#else
    (void)vault_dir;
    (void)query_monolith;
    (void)query_gl_inv;
    (void)out_best_path;
    (void)out_best_score;
    (void)out_best_header;
    (void)domain;
    (void)expected_root_hash64;
    return false;
#endif
}

inline size_t zvd_spherical_route_batch_mt(
    const ZVD_Monolith334* monos,
    const uint64_t* hashes,
    size_t count,
    ZvdSphericalCoord* out_coords,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    if (!monos || !out_coords || count == 0u) return 0u;

    const size_t n = count;
#if defined(_OPENMP)
    if (n >= 64u) {
#pragma omp parallel for schedule(static)
        for (size_t i = 0u; i < n; ++i) {
            const uint64_t h = hashes ? hashes[i] : 0ULL;
            out_coords[i] = zvd_spherical_route_monolith_active(monos[i], h, domain);
        }
        return n;
    }
#endif

    for (size_t i = 0u; i < n; ++i) {
        const uint64_t h = hashes ? hashes[i] : 0ULL;
        out_coords[i] = zvd_spherical_route_monolith_active(monos[i], h, domain);
    }
    return n;
}

// =====================================================================
// END OF FILE: 13.12_zvd_spherical_router_v32.hpp
// =====================================================================
