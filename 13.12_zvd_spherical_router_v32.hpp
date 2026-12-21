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
#include "13.12_zvd_datacenter_node_v28_lite.c"
#endif
#endif
#endif

#if defined(ZVD_ROUTER_ENABLE_NESTED_CODEC) && !defined(ZVD_HAS_NESTED_STORAGE_CODEC) && !defined(ZVD_HAS_NESTED_CODEC_V32)
#if defined(__has_include) && __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
#include "13.12_zvd_nested_storage_codec_v32.hpp"
#endif
#endif

#include <array>
#include <bit>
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
// SECTION 1: SPHERICAL COORDINATE TYPES & DOMAIN CONSTANTS
// =====================================================================
enum class ZvdSphereDomain : uint8_t {
    AUTO = 0,
    CODE = 1,
    DATA = 2
};

struct alignas(8) ZvdSphericalCoord {
    uint8_t sector_id;
    uint8_t shell_id;
    uint8_t domain;
    uint8_t weakest_bit;
    uint8_t resonance_lock;
    int8_t  gl_invariant;
    uint8_t reserved[2];
};

static_assert(sizeof(ZvdSphericalCoord) == 8, "ZvdSphericalCoord must be 8 bytes");

constexpr uint16_t ZVD_SPHERE_SECTORS = 120U;
constexpr uint16_t ZVD_SPHERE_HEMISPHERE_SECTORS = 60U;
constexpr uint8_t  ZVD_SPHERE_SHELLS = 16U;
constexpr uint16_t ZVD_SPHERE_TRIAD_BYTES = 166U;
 #if defined(__AVX2__)
#include <immintrin.h>
#endif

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
    if (n <= 1ULL) return n;
    const unsigned shift = (63u - static_cast<unsigned>(std::countl_zero(n))) >> 1;
    const uint64_t s = 1ULL << shift;
    uint64_t x = (s + n / s) >> 1;
    uint64_t y = (x + n / x) >> 1;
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

// 5th-order Horner polynomial for r(z) = sqrt(1 - u) in Q15, where u = z^2 in [0, 32768].
constexpr int32_t zvd_radius_horner5_q15(uint32_t u_q15) noexcept {
    if (u_q15 >= 32768U) return 0;
    const int64_t u = static_cast<int64_t>(u_q15);

    constexpr int64_t C1 = 16384LL;
    constexpr int64_t C2 = 4096LL;
    constexpr int64_t C3 = 2048LL;
    constexpr int64_t C4 = 1280LL;
    constexpr int64_t C5 = 1150LL;

    const int64_t h4 = C4 + ((u * C5) >> 15);
    const int64_t h3 = C3 + ((u * h4) >> 15);
    const int64_t h2 = C2 + ((u * h3) >> 15);
    const int64_t h1 = C1 + ((u * h2) >> 15);
    const int64_t r  = 32767LL - ((u * h1) >> 15);
    return (r > 0LL) ? static_cast<int32_t>(r) : 0;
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

    // Fibonacci / coprime steps on 60-node hemisphere: +13, +23, +37
    out_nb[0] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 13U) % M));
    out_nb[1] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 23U) % M));
    out_nb[2] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 37U) % M));
}

struct alignas(64) Sphere120SoA {
    int16_t nx[128];
    int16_t ny[128];
    int16_t nz[128];
    uint8_t coh_boost[128]; // 1 if Huygens coherence > 29490, else 0
};

constexpr Sphere120SoA build_sphere_120_soa() noexcept {
    constexpr uint32_t GOLDEN_PHASE32 = 1640531527U;
    constexpr uint32_t HUYGENS_PLUS_36_PHASE32 = 0x19999999U;
    constexpr uint32_t HUYGENS_MINUS_72_PHASE32 = 0xCCCCCCCCU;
    constexpr int64_t HUYGENS_COH_THRESHOLD = 29490LL;
    constexpr uint16_t M = static_cast<uint16_t>(ZVD_SPHERE_HEMISPHERE_SECTORS);

    Sphere120SoA lut{};
    for (uint16_t sec = 0u; sec < ZVD_SPHERE_SECTORS; ++sec) {
        const SphereNodeQ15 node = zvd_c120_node_q15(static_cast<uint8_t>(sec));
        lut.nx[sec] = node.x;
        lut.ny[sec] = node.y;
        lut.nz[sec] = node.z;

        const uint16_t i = (sec >= M) ? static_cast<uint16_t>(sec - M) : sec;
        const uint32_t phi = static_cast<uint32_t>(i) * GOLDEN_PHASE32;
        const uint32_t p5 = (phi + HUYGENS_PLUS_36_PHASE32) * 5U;
        const uint32_t p3 = (phi + HUYGENS_MINUS_72_PHASE32) * 3U;

        int32_t s5 = 0, c5 = 0;
        int32_t s3 = 0, c3 = 0;
        zvd_sincos_q15_from_phase32(p5, &s5, &c5);
        zvd_sincos_q15_from_phase32(p3, &s3, &c3);
        (void)s5;
        (void)s3;

        const int64_t raw_coh = static_cast<int64_t>(c5) + (static_cast<int64_t>(c3) >> 1);
        const int64_t coh = (raw_coh < 0LL) ? -raw_coh : raw_coh;
        lut.coh_boost[sec] = (coh > HUYGENS_COH_THRESHOLD) ? 1u : 0u;
    }
    return lut;
}

inline constexpr Sphere120SoA kSphere120SoA = build_sphere_120_soa();

inline uint8_t nearest_hemisphere_node(
    int64_t px, int64_t py, int64_t pz,
    ZvdSphereDomain domain
) noexcept {
    constexpr int kHemisphereCount = 60;
    const bool is_data = (domain == ZvdSphereDomain::DATA);
    const uint8_t base = is_data ? 60u : 0u;

    const int16_t qx16 = zvd_clamp_i16(px >> 1);
    const int16_t qy16 = zvd_clamp_i16(py >> 1);
    const int16_t qz16 = zvd_clamp_i16(pz >> 1);

    alignas(64) int32_t dots[64]{};

#if defined(__AVX2__)
    const __m256i vqx = _mm256_set1_epi16(qx16);
    const __m256i vqy = _mm256_set1_epi16(qy16);
    const __m256i vqz = _mm256_set1_epi16(qz16);

    for (int i = 0; i < 64; i += 16) {
        const __m256i vnx = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(kSphere120SoA.nx + base + i));
        const __m256i vny = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(kSphere120SoA.ny + base + i));
        const __m256i vnz = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(kSphere120SoA.nz + base + i));

        const __m256i px_lo = _mm256_mullo_epi16(vqx, vnx);
        const __m256i px_hi = _mm256_mulhi_epi16(vqx, vnx);
        const __m256i py_lo = _mm256_mullo_epi16(vqy, vny);
        const __m256i py_hi = _mm256_mulhi_epi16(vqy, vny);
        const __m256i pz_lo = _mm256_mullo_epi16(vqz, vnz);
        const __m256i pz_hi = _mm256_mulhi_epi16(vqz, vnz);

        const __m256i sx_lo = _mm256_unpacklo_epi16(px_lo, px_hi);
        const __m256i sx_hi = _mm256_unpackhi_epi16(px_lo, px_hi);
        const __m256i sy_lo = _mm256_unpacklo_epi16(py_lo, py_hi);
        const __m256i sy_hi = _mm256_unpackhi_epi16(py_lo, py_hi);
        const __m256i sz_lo = _mm256_unpacklo_epi16(pz_lo, pz_hi);
        const __m256i sz_hi = _mm256_unpackhi_epi16(pz_lo, pz_hi);

        const __m256i dot_lo = _mm256_add_epi32(_mm256_add_epi32(sx_lo, sy_lo), sz_lo);
        const __m256i dot_hi = _mm256_add_epi32(_mm256_add_epi32(sx_hi, sy_hi), sz_hi);

        _mm256_store_si256(reinterpret_cast<__m256i*>(dots + i), dot_lo);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dots + i + 8), dot_hi);
    }
#else
    for (int i = 0; i < kHemisphereCount; ++i) {
        const std::size_t idx = static_cast<std::size_t>(base) + static_cast<std::size_t>(i);
        dots[i] = static_cast<int32_t>(qx16) * static_cast<int32_t>(kSphere120SoA.nx[idx]) +
                  static_cast<int32_t>(qy16) * static_cast<int32_t>(kSphere120SoA.ny[idx]) +
                  static_cast<int32_t>(qz16) * static_cast<int32_t>(kSphere120SoA.nz[idx]);
    }
#endif

    int best_i = 0;
    int64_t best_dot = (-9223372036854775807LL - 1);

    for (int i = 0; i < kHemisphereCount; ++i) {
        const std::size_t idx = static_cast<std::size_t>(base) + static_cast<std::size_t>(i);
        int64_t dot = static_cast<int64_t>(dots[i]);
        if (kSphere120SoA.coh_boost[idx] != 0u && dot > 0LL) {
            dot += (dot * 46LL) >> 8;
        }
        if (dot > best_dot) {
            best_dot = dot;
            best_i = i;
        }
    }

    return static_cast<uint8_t>(base + static_cast<uint8_t>(best_i));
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
// using incremental pos_sq and phase counters without division or modulo.
inline PosHarmonicQ8 zvd_eval_pos_harmonic_q8(
    size_t pos,
    int64_t pos_sq,
    int32_t p3,
    int32_t p5,
    int32_t p10,
    int32_t blk_sign
) noexcept {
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

    const int32_t sx = ((p10 & 1) == 0) ? 1 : -1;
    const int32_t sy = (p3 == 1) ? -1 : 1;
    const int32_t sz = (p5 >= 2) ? -1 : 1;

    const int32_t w0 = p5 + 1;
    const int32_t w1 = (p5 == 4) ? 1 : (p5 + 2);
    const int32_t w2 = (p5 >= 3) ? (p5 - 2) : (p5 + 3);

    const int64_t q4_0 = static_cast<int64_t>((w0 << 1) + w0 + (w0 >> 1));
    const int64_t q4_1 = static_cast<int64_t>((w1 << 1) + w1 + (w1 >> 1));
    const int64_t q4_2 = static_cast<int64_t>((w2 << 1) + w2 + (w2 >> 1));

    const int64_t raw_x = base_wave * q4_0 * static_cast<int64_t>(sx * blk_sign);
    const int64_t raw_y = base_wave * q4_1 * static_cast<int64_t>(sy * blk_sign);
    const int64_t raw_z = base_wave * q4_2 * static_cast<int64_t>(sz * blk_sign);

    return PosHarmonicQ8{
        zvd_clamp_q8_i16(raw_x >> 7),
        zvd_clamp_q8_i16(raw_y >> 7),
        zvd_clamp_q8_i16(raw_z >> 7),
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
        ::zvd_unpack_base5_triplet(code, tri);
        out_pentads[idx++] = tri[0];
        out_pentads[idx++] = tri[1];
        out_pentads[idx++] = tri[2];
    }

    uint8_t tail_code = static_cast<uint8_t>(packed[166u] % 25u);
    ::zvd_unpack_base5_triplet(tail_code, tri);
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
// SECTION 3.1: EGYPT 3-4-5 NORM, KIRCHHOFF-HUYGENS LOCK & GL INVARIANT
// =====================================================================
namespace ZvdSphericalDetail {

constexpr uint64_t zvd_hypot2d_egypt345_u64(uint64_t a, uint64_t b) noexcept {
    const uint64_t hi = (a >= b) ? a : b;
    const uint64_t lo = (a <  b) ? a : b;
    const uint64_t m1 = hi + (lo >> 1);
    const uint64_t m2 = ((hi * 7ULL) + (lo * 5ULL)) >> 3;
    return (m1 >= m2) ? m1 : m2;
}

constexpr uint64_t zvd_norm3d_egypt345_u64(int64_t sx, int64_t sy, int64_t sz) noexcept {
    const uint64_t ux = static_cast<uint64_t>(sx < 0LL ? -sx : sx);
    const uint64_t uy = static_cast<uint64_t>(sy < 0LL ? -sy : sy);
    const uint64_t uz = static_cast<uint64_t>(sz < 0LL ? -sz : sz);
    const uint64_t h_xy = zvd_hypot2d_egypt345_u64(ux, uy);
    return zvd_hypot2d_egypt345_u64(h_xy, uz);
}

constexpr uint8_t zvd_kirchhoff_huygens_lock_u8(
    int64_t acc_fx, int64_t acc_fy, int64_t acc_fz,
    int64_t acc_vx, int64_t acc_vy, int64_t acc_vz
) noexcept {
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

    const uint64_t max_mag = (f_mag >= v_mag) ? f_mag : v_mag;
    const uint64_t min_mag = (f_mag <  v_mag) ? f_mag : v_mag;
    if (max_mag == 0ULL || same_axes == 0ULL) {
        return 0u;
    }

    uint64_t raw_lock = (min_mag * (same_axes * 85ULL)) / max_mag;

    // Kirchhoff 1st-law nodal balance + Huygens constructive phase capture (+18%)
    const int64_t sum_x = acc_fx + acc_vx;
    const int64_t sum_y = acc_fy + acc_vy;
    const int64_t sum_z = acc_fz + acc_vz;
    const int64_t nodal_sum = sum_x + sum_y + sum_z;
    const uint64_t imbalance = static_cast<uint64_t>(nodal_sum < 0LL ? -nodal_sum : nodal_sum);
    const uint64_t total_amp = afx + afy + afz + avx + avy + avz + 1ULL;

    if (same_axes >= 2ULL && (imbalance * 2ULL) <= total_amp) {
        raw_lock += (raw_lock * 46ULL) >> 8;
    }

    // Kirchhoff 2nd-law closed-loop X -> Y -> Z -> X potential balance (Egypt 3-4-5)
    const int64_t u_xy = sum_x - sum_y;
    const int64_t u_yz = sum_y - sum_z;
    const int64_t u_zx = sum_z - sum_x;

    const uint64_t abs_xy = static_cast<uint64_t>(u_xy < 0LL ? -u_xy : u_xy);
    const uint64_t abs_yz = static_cast<uint64_t>(u_yz < 0LL ? -u_yz : u_yz);
    const uint64_t abs_zx = static_cast<uint64_t>(u_zx < 0LL ? -u_zx : u_zx);
    const uint64_t loop_emf = (3ULL * abs_xy) + (4ULL * abs_yz) + (5ULL * abs_zx);

    if (same_axes >= 2ULL && loop_emf <= (total_amp * 4ULL)) {
        raw_lock += (raw_lock * 31ULL) >> 8;
    }

    return static_cast<uint8_t>(raw_lock > 255ULL ? 255ULL : raw_lock);
}

constexpr int8_t zvd_route_gl_invariant_i8(
    int64_t face_energy,
    int64_t vertex_energy,
    int64_t sum_x,
    int64_t sum_y,
    int64_t sum_z
) noexcept {
    const int64_t energy_diff = face_energy - vertex_energy;
    const int64_t signed_flux = sum_x + sum_y + sum_z;

    int32_t q = 0;
    if (energy_diff > 512LL) {
        q += 1;
    } else if (energy_diff < -512LL) {
        q -= 1;
    }

    if (signed_flux > 4096LL) {
        q += 1;
    } else if (signed_flux < -4096LL) {
        q -= 1;
    }

    if (q > 2) q = 2;
    if (q < -2) q = -2;
    return static_cast<int8_t>(q);
}

} // namespace ZvdSphericalDetail
// =====================================================================
// SECTION 3.2: MONOLITH V3 ROUTER (LGZ 3-4-5 64-BIT CASCADE) & WRAPPERS
// =====================================================================
namespace ZvdSphericalDetail {

inline uint64_t zvd_rotl64_u64(uint64_t v, unsigned r) noexcept {
    return (v << r) | (v >> (64u - r));
}

inline void eval_monolith_body160_simd(
    const uint8_t* __restrict__ f_ptr,
    const uint8_t* __restrict__ v_ptr,
    int64_t& acc_fx,
    int64_t& acc_fy,
    int64_t& acc_fz,
    int64_t& acc_vx,
    int64_t& acc_vy,
    int64_t& acc_vz,
    int64_t& face_energy,
    int64_t& vertex_energy
) noexcept {
    static constexpr int64_t kSign20[20] = {
         1LL,  1LL,  1LL,  1LL,  1LL,
        -1LL, -1LL, -1LL, -1LL, -1LL,
         1LL,  1LL,  1LL,  1LL,  1LL,
        -1LL, -1LL, -1LL, -1LL, -1LL
    };

#if defined(__AVX2__)
    const __m256i v_vac62 = _mm256_set1_epi8(0x3E);
    const __m256i v_c150  = _mm256_set1_epi64x(150LL);

    for (size_t w = 0u; w < 20u; w += 4u) {
        const __m256i fw4 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(f_ptr + (w << 3)));
        const __m256i vw4 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(v_ptr + (w << 3)));

        const __m256i cmp_f = _mm256_cmpeq_epi8(fw4, v_vac62);
        const __m256i cmp_v = _mm256_cmpeq_epi8(vw4, v_vac62);
        const unsigned mask_f = static_cast<unsigned>(_mm256_movemask_epi8(cmp_f));
        const unsigned mask_v = static_cast<unsigned>(_mm256_movemask_epi8(cmp_v));
        if ((mask_f == 0xFFFFFFFFu) && (mask_v == 0xFFFFFFFFu)) {
            continue;
        }

        const __m256i fw_x2 = _mm256_slli_epi64(fw4, 1);
        const __m256i fw_x3 = _mm256_add_epi64(fw_x2, fw4);
        const __m256i vw_x4 = _mm256_slli_epi64(vw4, 2);
        const __m256i xored = _mm256_xor_si256(fw4, vw4);
        const __m256i xor_x4 = _mm256_slli_epi64(xored, 2);
        const __m256i xor_x5 = _mm256_add_epi64(xor_x4, xored);

        const __m256i mix4 = _mm256_add_epi64(
            _mm256_add_epi64(_mm256_add_epi64(fw_x3, vw_x4), xor_x5),
            v_c150
        );

        const __m256i r6_4 = _mm256_or_si256(
            _mm256_slli_epi64(mix4, 6),
            _mm256_srli_epi64(mix4, 58)
        );
        const __m256i fm4 = _mm256_xor_si256(fw4, mix4);
        const __m256i r24_4 = _mm256_or_si256(
            _mm256_slli_epi64(fm4, 24),
            _mm256_srli_epi64(fm4, 40)
        );
        const __m256i vm4 = _mm256_xor_si256(vw4, mix4);
        const __m256i r56_4 = _mm256_or_si256(
            _mm256_slli_epi64(vm4, 56),
            _mm256_srli_epi64(vm4, 8)
        );

        alignas(32) uint64_t r6_arr[4]{};
        alignas(32) uint64_t r24_arr[4]{};
        alignas(32) uint64_t r56_arr[4]{};
        _mm256_store_si256(reinterpret_cast<__m256i*>(r6_arr), r6_4);
        _mm256_store_si256(reinterpret_cast<__m256i*>(r24_arr), r24_4);
        _mm256_store_si256(reinterpret_cast<__m256i*>(r56_arr), r56_4);

        for (size_t lane = 0u; lane < 4u; ++lane) {
            const uint64_t r6  = r6_arr[lane];
            const uint64_t r24 = r24_arr[lane];
            const uint64_t r56 = r56_arr[lane];

            const int64_t s_mul = kSign20[w + lane];
            const int64_t fx_lane = static_cast<int64_t>(static_cast<int16_t>(r6 & 0xFFFFULL));
            const int64_t fy_lane = static_cast<int64_t>(static_cast<int16_t>((r6 >> 16) & 0xFFFFULL));
            const int64_t fz_lane = static_cast<int64_t>(static_cast<int16_t>((r6 >> 32) & 0xFFFFULL));

            const int64_t vx_lane = static_cast<int64_t>(static_cast<int16_t>(r24 & 0xFFFFULL));
            const int64_t vy_lane = static_cast<int64_t>(static_cast<int16_t>((r24 >> 16) & 0xFFFFULL));
            const int64_t vz_lane = static_cast<int64_t>(static_cast<int16_t>(r56 & 0xFFFFULL));

            acc_fx += (fx_lane * s_mul) >> 4;
            acc_fy += (fy_lane * s_mul) >> 4;
            acc_fz += (fz_lane * s_mul) >> 4;

            acc_vx += (vx_lane * s_mul) >> 4;
            acc_vy += (vy_lane * s_mul) >> 4;
            acc_vz += (vz_lane * s_mul) >> 4;

            const uint64_t f_hi = ((r6 >> 48) ^ (r24 >> 48)) & 0xFFULL;
            const uint64_t v_hi = ((r24 >> 32) ^ (r56 >> 48)) & 0xFFULL;
            face_energy   += static_cast<int64_t>(f_hi) + 3LL;
            vertex_energy += static_cast<int64_t>(v_hi) + 3LL;
        }
    }
#else
    constexpr uint64_t kVac62Word64 = 0x3E3E3E3E3E3E3E3EULL;

    for (size_t w = 0u; w < 20u; ++w) {
        uint64_t fw = 0ULL;
        uint64_t vw = 0ULL;
        std::memcpy(&fw, f_ptr + (w << 3), sizeof(fw));
        std::memcpy(&vw, v_ptr + (w << 3), sizeof(vw));

        if ((fw == kVac62Word64) && (vw == kVac62Word64)) {
            continue;
        }

        const uint64_t mix = (3ULL * fw) + (4ULL * vw) + (5ULL * (fw ^ vw)) + 150ULL;
        const uint64_t r6  = zvd_rotl64_u64(mix, 6u);
        const uint64_t r24 = zvd_rotl64_u64(fw ^ mix, 24u);
        const uint64_t r56 = zvd_rotl64_u64(vw ^ mix, 56u);

        const int64_t s_mul = kSign20[w];
        const int64_t fx_lane = static_cast<int64_t>(static_cast<int16_t>(r6 & 0xFFFFULL));
        const int64_t fy_lane = static_cast<int64_t>(static_cast<int16_t>((r6 >> 16) & 0xFFFFULL));
        const int64_t fz_lane = static_cast<int64_t>(static_cast<int16_t>((r6 >> 32) & 0xFFFFULL));

        const int64_t vx_lane = static_cast<int64_t>(static_cast<int16_t>(r24 & 0xFFFFULL));
        const int64_t vy_lane = static_cast<int64_t>(static_cast<int16_t>((r24 >> 16) & 0xFFFFULL));
        const int64_t vz_lane = static_cast<int64_t>(static_cast<int16_t>(r56 & 0xFFFFULL));

        acc_fx += (fx_lane * s_mul) >> 4;
        acc_fy += (fy_lane * s_mul) >> 4;
        acc_fz += (fz_lane * s_mul) >> 4;

        acc_vx += (vx_lane * s_mul) >> 4;
        acc_vy += (vy_lane * s_mul) >> 4;
        acc_vz += (vz_lane * s_mul) >> 4;

        const uint64_t f_hi = ((r6 >> 48) ^ (r24 >> 48)) & 0xFFULL;
        const uint64_t v_hi = ((r24 >> 32) ^ (r56 >> 48)) & 0xFFULL;
        face_energy   += static_cast<int64_t>(f_hi) + 3LL;
        vertex_energy += static_cast<int64_t>(v_hi) + 3LL;
    }
#endif
}

} // namespace ZvdSphericalDetail

inline ZvdSphericalCoord zvd_spherical_route_monolith_v3(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    (void)root_hash64;

    const uint8_t* __restrict__ f_ptr = mono.face_packed;
    const uint8_t* __restrict__ v_ptr = mono.vertex_packed;

    int64_t acc_fx = 0LL, acc_fy = 0LL, acc_fz = 0LL;
    int64_t acc_vx = 0LL, acc_vy = 0LL, acc_vz = 0LL;
    int64_t face_energy = 0LL;
    int64_t vertex_energy = 0LL;

    ZvdSphericalDetail::eval_monolith_body160_simd(
        f_ptr, v_ptr,
        acc_fx, acc_fy, acc_fz,
        acc_vx, acc_vy, acc_vz,
        face_energy, vertex_energy
    );

    // After 20 words (4 blocks of 5 words: +1, -1, +1, -1), blk_sign is -1.
    constexpr int64_t blk_sign = -1LL;

    // Tail bytes [160..166] (7 bytes): direct base-5 unpack around Vacuum-62
    for (size_t b = 160u; b < static_cast<size_t>(ZVD_SPHERE_TRIAD_BYTES); ++b) {
        uint8_t fcode = f_ptr[b];
        if (fcode >= 125u) fcode = static_cast<uint8_t>(fcode - 125u);

        uint8_t vcode = v_ptr[b];
        if (vcode >= 125u) vcode = static_cast<uint8_t>(vcode - 125u);

        if ((fcode == 62u) && (vcode == 62u)) {
            continue;
        }

        const uint32_t fq1 = (static_cast<uint32_t>(fcode) * 205u) >> 10u;
        const int64_t fa = static_cast<int64_t>(fcode - ((fq1 << 2u) + fq1)) - 2LL;
        const uint32_t fq2 = (fq1 * 205u) >> 10u;
        const int64_t fb = static_cast<int64_t>(fq1 - ((fq2 << 2u) + fq2)) - 2LL;
        const int64_t fc = static_cast<int64_t>(fq2) - 2LL;

        const uint32_t vq1 = (static_cast<uint32_t>(vcode) * 205u) >> 10u;
        const int64_t va = static_cast<int64_t>(vcode - ((vq1 << 2u) + vq1)) - 2LL;
        const uint32_t vq2 = (vq1 * 205u) >> 10u;
        const int64_t vb = static_cast<int64_t>(vq1 - ((vq2 << 2u) + vq2)) - 2LL;
        const int64_t vc = static_cast<int64_t>(vq2) - 2LL;

        const int64_t fx3 = (fa << 1) + fa;
        const int64_t fy4 = fb << 2;
        const int64_t fz5 = (fc << 2) + fc;

        const int64_t vx3 = (va << 1) + va;
        const int64_t vy4 = vb << 2;
        const int64_t vz5 = (vc << 2) + vc;

        acc_fx += fx3 * blk_sign;
        acc_fy += fy4 * blk_sign;
        acc_fz += fz5 * blk_sign;

        acc_vx += vx3 * blk_sign;
        acc_vy += vy4 * blk_sign;
        acc_vz += vz5 * blk_sign;

        face_energy +=
            (fx3 < 0LL ? -fx3 : fx3) +
            (fy4 < 0LL ? -fy4 : fy4) +
            (fz5 < 0LL ? -fz5 : fz5);
        vertex_energy +=
            (vx3 < 0LL ? -vx3 : vx3) +
            (vy4 < 0LL ? -vy4 : vy4) +
            (vz5 < 0LL ? -vz5 : vz5);

        if ((static_cast<unsigned>(fcode) + static_cast<unsigned>(vcode)) == 124u) {
            face_energy += 6LL;
            vertex_energy += 6LL;
        }
    }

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

    const uint64_t norm = ZvdSphericalDetail::zvd_norm3d_egypt345_u64(sx, sy, sz);

    int64_t qx = 32767LL, qy = 0LL, qz = 0LL;
    if (norm > 0ULL) {
        if (norm <= (1ULL << 31)) {
            const int64_t inv_norm_q31 = static_cast<int64_t>((32767ULL << 31) / norm);
            qx = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sx * inv_norm_q31) >> 31));
            qy = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sy * inv_norm_q31) >> 31));
            qz = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sz * inv_norm_q31) >> 31));
        } else {
            const int64_t n_i64 = static_cast<int64_t>(norm);
            qx = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sx * 32767LL) / n_i64));
            qy = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sy * 32767LL) / n_i64));
            qz = static_cast<int64_t>(ZvdSphericalDetail::zvd_clamp_i16((sz * 32767LL) / n_i64));
        }
    }

    uint8_t weakest = 0u;
    int64_t min_abs = qx < 0LL ? -qx : qx;
    const int64_t ay_q = qy < 0LL ? -qy : qy;
    const int64_t az_q = qz < 0LL ? -qz : qz;
    if (ay_q < min_abs) { min_abs = ay_q; weakest = 1u; }
    if (az_q < min_abs) { min_abs = az_q; weakest = 2u; }

    const uint8_t sector = ZvdSphericalDetail::nearest_hemisphere_node(qx, qy, qz, resolved);
    const uint64_t mix_shell = ZvdSphericalDetail::zvd_shell_from_345_metric(sum_x, sum_y, sum_z);
    const uint8_t shell = static_cast<uint8_t>(mix_shell & 0x0FULL);

    const uint8_t lock_val = ZvdSphericalDetail::zvd_kirchhoff_huygens_lock_u8(
        acc_fx, acc_fy, acc_fz, acc_vx, acc_vy, acc_vz
    );
    const int8_t gl_inv = ZvdSphericalDetail::zvd_route_gl_invariant_i8(
        face_energy, vertex_energy, sum_x, sum_y, sum_z
    );

    return ZvdSphericalCoord{
        sector,
        shell,
        static_cast<uint8_t>(resolved == ZvdSphereDomain::DATA ? 2u : 1u),
        weakest,
        lock_val,
        gl_inv,
        {0u, 0u}
    };
}

inline ZvdSphericalCoord zvd_spherical_route_monolith_active(
    const ZVD_Monolith334& mono,
    uint64_t root_hash64,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    return zvd_spherical_route_monolith_v3(mono, root_hash64, domain);
}

inline ZvdSphericalCoord zvd_spherical_route_packet(
    const ZVD_DatacenterPacket& pkt,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    ZvdSphericalCoord c = zvd_spherical_route_monolith_active(pkt.monolith, pkt.fast_hash64, domain);
    const uint32_t pkt_lock = static_cast<uint32_t>(pkt.resonance_lock);
    const uint32_t sph_lock = static_cast<uint32_t>(c.resonance_lock);
    const uint32_t fused_lock = ((pkt_lock * 3u) + (sph_lock * 5u)) >> 3;
    c.resonance_lock = static_cast<uint8_t>(fused_lock > 255u ? 255u : fused_lock);
    c.gl_invariant = pkt.gl_invariant;
    return c;
}
// =====================================================================
// SECTION 3.3: FAST 120D PATH, SUB-CELL PROJECTION & SHARD DIRECTORY
// =====================================================================
inline ZvdSphericalCoord zvd_spherical_route_120d_fast(
    const int8_t vec_120[120],
    uint64_t root_hash64,
    uint8_t core_lock = 0u,
    int8_t gl_inv = 0,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    (void)root_hash64;

    if (!vec_120) {
        return ZvdSphericalCoord{0u, 0u, 1u, 0u, 0u, gl_inv, {0u, 0u}};
    }

    int64_t code_x = 0LL, code_y = 0LL, code_z = 0LL;
    int64_t data_x = 0LL, data_y = 0LL, data_z = 0LL;
    int64_t code_energy = 0LL, data_energy = 0LL;
    int64_t pos_sq = 0LL;
    int32_t p3 = 0, p5 = 0, p10 = 0, blk_sign = 1;

    for (size_t t = 0u; t < 40u; ++t) {
        const size_t idx = (t << 1) + t; // t * 3
        const int64_t v0 = static_cast<int64_t>(vec_120[idx]);
        const int64_t v1 = static_cast<int64_t>(vec_120[idx + 1u]);
        const int64_t v2 = static_cast<int64_t>(vec_120[idx + 2u]);

        const int64_t w0 = (v0 << 1) + v0; // 3 * v0
        const int64_t w1 = v1 << 2;        // 4 * v1
        const int64_t w2 = (v2 << 2) + v2; // 5 * v2

        const int64_t aw0 = w0 < 0LL ? -w0 : w0;
        const int64_t aw1 = w1 < 0LL ? -w1 : w1;
        const int64_t aw2 = w2 < 0LL ? -w2 : w2;
        const int64_t e345 = aw0 + aw1 + aw2;

        const int64_t dq = (static_cast<int64_t>(t) << 1) + 1LL;
        const int64_t h_mod = ((pos_sq & 127LL) + 1LL) * static_cast<int64_t>(blk_sign);
        const int64_t sx = ((p10 & 1) == 0) ? 1LL : -1LL;
        const int64_t sy = (p3 == 1) ? -1LL : 1LL;
        const int64_t sz = (p5 >= 2) ? -1LL : 1LL;

        const int64_t dx = w0 * sx * h_mod;
        const int64_t dy = w1 * sy * h_mod;
        const int64_t dz = w2 * sz * h_mod;

        if (t < 20u) {
            code_x += dx;
            code_y += dy;
            code_z += dz;
            code_energy += e345;
        } else {
            data_x += dx;
            data_y += dy;
            data_z += dz;
            data_energy += e345;
        }

        pos_sq += dq;
        if (++p3 == 3) p3 = 0;
        if (++p5 == 5) p5 = 0;
        if (++p10 == 10) { p10 = 0; blk_sign = -blk_sign; }
    }

    const int64_t sx_raw = code_x >> 6;
    const int64_t sy_raw = code_y >> 6;
    const int64_t sz_raw = code_z >> 6;
    const int64_t dx_raw = data_x >> 6;
    const int64_t dy_raw = data_y >> 6;
    const int64_t dz_raw = data_z >> 6;

    ZvdSphereDomain resolved = domain;
    if (resolved == ZvdSphereDomain::AUTO) {
        resolved = (code_energy >= data_energy) ? ZvdSphereDomain::CODE : ZvdSphereDomain::DATA;
    }

    int64_t sx = (resolved == ZvdSphereDomain::CODE) ? (sx_raw - dx_raw) : (sx_raw + dx_raw);
    int64_t sy = (resolved == ZvdSphereDomain::CODE) ? (sy_raw - dy_raw) : (sy_raw + dy_raw);
    int64_t sz = (resolved == ZvdSphereDomain::CODE) ? (sz_raw - dz_raw) : (sz_raw + dz_raw);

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

    const uint64_t norm = ZvdSphericalDetail::zvd_norm3d_egypt345_u64(sx, sy, sz);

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
    const uint64_t mix_shell = ZvdSphericalDetail::zvd_shell_from_345_metric(sx, sy, sz);
    const uint8_t shell = static_cast<uint8_t>(mix_shell & 0x0FULL);

    const uint8_t geo_lock = ZvdSphericalDetail::zvd_kirchhoff_huygens_lock_u8(
        sx_raw, sy_raw, sz_raw, dx_raw, dy_raw, dz_raw
    );
    const uint32_t fused_lock = ((static_cast<uint32_t>(geo_lock) * 3u) +
                                   (static_cast<uint32_t>(core_lock) * 5u) + 4u) >> 3;
    const uint8_t lock_val = static_cast<uint8_t>(fused_lock > 255u ? 255u : fused_lock);

    return ZvdSphericalCoord{
        sector,
        shell,
        static_cast<uint8_t>(resolved == ZvdSphereDomain::DATA ? 2u : 1u),
        weakest,
        lock_val,
        gl_inv,
        {0u, 0u}
    };
}

inline uint8_t zvd_spherical_project_subcell(
    const ZVD_Monolith334& mono,
    const ZvdSphericalCoord& coord,
    uint8_t subcell_idx
) noexcept {
    int8_t f_pent[500]{0};
    int8_t v_pent[500]{0};
    ZvdSphericalDetail::unpack_layer_500(mono.face_packed, f_pent);
    ZvdSphericalDetail::unpack_layer_500(mono.vertex_packed, v_pent);

    const uint32_t base_idx =
        (static_cast<uint32_t>(coord.sector_id % ZVD_SPHERE_SECTORS) * 7u +
         static_cast<uint32_t>(coord.shell_id & 0x0Fu) * 19u +
         static_cast<uint32_t>(subcell_idx) * 29u) % 500u;

    int64_t acc_fx = 0LL, acc_fy = 0LL, acc_fz = 0LL;
    int64_t acc_vx = 0LL, acc_vy = 0LL, acc_vz = 0LL;

    for (uint32_t k = 0u; k < 25u; ++k) {
        const uint32_t idx = (base_idx + k * 13u) % 500u;
        const int64_t fv = static_cast<int64_t>(f_pent[idx]);
        const int64_t vv = static_cast<int64_t>(v_pent[idx]);

        const int64_t sx = static_cast<int64_t>(ZvdSphericalDetail::zvd_route_sign_x(idx));
        const int64_t sy = static_cast<int64_t>(ZvdSphericalDetail::zvd_route_sign_y(idx));
        const int64_t sz = static_cast<int64_t>(ZvdSphericalDetail::zvd_route_sign_z(idx));

        acc_fx += fv * sx;
        acc_fy += fv * sy;
        acc_fz += fv * sz;

        acc_vx += vv * sx;
        acc_vy += vv * sy;
        acc_vz += vv * sz;
    }

    const int64_t m345 =
        3LL * ((acc_fx < 0LL ? -acc_fx : acc_fx) + (acc_vx < 0LL ? -acc_vx : acc_vx)) +
        4LL * ((acc_fy < 0LL ? -acc_fy : acc_fy) + (acc_vy < 0LL ? -acc_vy : acc_vy)) +
        5LL * ((acc_fz < 0LL ? -acc_fz : acc_fz) + (acc_vz < 0LL ? -acc_vz : acc_vz));

    return static_cast<uint8_t>((m345 ^ static_cast<int64_t>(subcell_idx * 37u)) & 0xFFu);
}

inline bool zvd_spherical_shard_dir(
    const char* vault_dir,
    const ZvdSphericalCoord& coord,
    char out_dir[512]
) noexcept {
    if (!vault_dir || vault_dir[0] == '\0' || !out_dir) return false;
    const uint8_t sec = static_cast<uint8_t>(coord.sector_id % ZVD_SPHERE_SECTORS);
    const uint8_t shl = static_cast<uint8_t>(coord.shell_id & 0x0Fu);
    const int n = std::snprintf(
        out_dir,
        512,
        "%s/S%03u/R%02u",
        vault_dir,
        static_cast<unsigned>(sec),
        static_cast<unsigned>(shl)
    );
    return (n > 0 && n < 512);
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
    if (!vault_dir || !data || len == 0 || !out_path) return false;
    (void)master_key;
    (void)mode;

    const ZvdSphericalCoord coord =
        zvd_spherical_route_monolith_active(ws.root_monolith, ws.root_hash64, domain);
    if (out_coord) *out_coord = coord;

    char shard_dir[512]{};
    if (!zvd_spherical_shard_dir(vault_dir, coord, shard_dir)) return false;

    return zvd_storage_put_encoded_workspace(
        shard_dir, ws, out_path, out_deduplicated
    );
}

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
    if (!vault_dir || !data || len == 0 || len > ZVD_MAX_MACRO_CELL_BYTES || !out_path) return false;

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

    const bool ok = zvd_storage_put_encoded_workspace(
        shard_dir, probe_ws, out_path, out_deduplicated
    );
    probe_ws.icosa_anchor_120.fill(0);
    return ok;
}
#endif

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
#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)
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
    const bool dual_kirchhoff_lock = (base.resonance_lock >= 205u);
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
    uint8_t unique_petal[5]{};
    size_t unique_count = 0u;

    for (uint8_t p = 0u; p < 5u; ++p) {
        const uint8_t sec = petal[p];
        if (sec >= ZVD_SPHERE_SECTORS) continue;

        const uint64_t bit = (sec < 64u) ? (1ULL << sec) : (1ULL << (sec - 64u));
        uint64_t& word = (sec < 64u) ? mask_lo : mask_hi;
        if ((word & bit) != 0ULL) continue;
        word |= bit;
        unique_petal[unique_count++] = sec;
    }

    uint8_t shell_order[ZVD_SPHERE_SHELLS]{};
    const uint8_t base_shl = static_cast<uint8_t>(base.shell_id & 0x0Fu);
    shell_order[0] = base_shl;
    shell_order[1] = static_cast<uint8_t>((base_shl + 1u) & 0x0Fu);
    shell_order[2] = static_cast<uint8_t>((base_shl + 15u) & 0x0Fu);
    size_t shl_pos = 3u;
    for (uint8_t r = 0u; r < ZVD_SPHERE_SHELLS; ++r) {
        if (r == shell_order[0] || r == shell_order[1] || r == shell_order[2]) continue;
        shell_order[shl_pos++] = r;
    }

    bool found = false;
    bool exact_root_matched = false;
    double best_score = -1.0;
    char cand_path[512]{};
    MacroCellDiskHeader cand_hdr{};

    auto can_early_exit = [&]() noexcept -> bool {
        if (expected_root_hash64 != 0ULL || !found) return false;
        return (dual_kirchhoff_lock && best_score >= 0.88) ||
               (high_lock && best_score >= 0.92);
    };

    auto scan_shell_range = [&](size_t r_begin, size_t r_end, bool allow_early_exit) noexcept {
        for (size_t r_idx = r_begin; r_idx < r_end; ++r_idx) {
            const uint8_t r = shell_order[r_idx];
            for (size_t u_idx = 0u; u_idx < unique_count; ++u_idx) {
                const uint8_t sec = unique_petal[u_idx];

                char shard_dir[512]{};
                const ZvdSphericalCoord probe_coord{
                    sec,
                    r,
                    static_cast<uint8_t>(target_domain),
                    base.weakest_bit,
                    base.resonance_lock,
                    base.gl_invariant,
                    {0u, 0u}
                };
                if (!zvd_spherical_shard_dir(vault_dir, probe_coord, shard_dir)) {
                    continue;
                }
#ifndef _WIN32
                if (::access(shard_dir, F_OK) != 0) continue;
#endif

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
                            return;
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
                return;
            }
            if (allow_early_exit && can_early_exit()) {
                return;
            }
        }
    };

    // Fast path: target shell and immediate neighbors (r, r+1, r-1 mod 16)
    scan_shell_range(0u, 3u, true);

    // Fallback path: remaining shells if no exact match or early-exit threshold was not met
    if (!exact_root_matched && !can_early_exit()) {
        scan_shell_range(3u, static_cast<size_t>(ZVD_SPHERE_SHELLS), false);
    }

    if (found) {
        if (out_best_score) *out_best_score = best_score;
        return true;
    }
    return zvd_storage_search_by_vector(
        vault_dir, query_monolith, query_gl_inv, out_best_path, out_best_score, out_best_header
    );
}
#endif

inline size_t zvd_spherical_route_batch_mt(
    const ZVD_Monolith334* monos,
    const uint64_t* hashes,
    size_t count,
    ZvdSphericalCoord* out_coords,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
    if (!monos || !out_coords || count == 0u) return 0u;

    constexpr size_t kRouterQuantum64 = 64u;
    const size_t n = count;
    const size_t num_tiles = (n + kRouterQuantum64 - 1u) / kRouterQuantum64;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) if(n >= kRouterQuantum64)
#endif
    for (size_t t_idx = 0u; t_idx < num_tiles; ++t_idx) {
        const size_t i_begin = t_idx * kRouterQuantum64;
        const size_t i_end = (i_begin + kRouterQuantum64 < n) ? (i_begin + kRouterQuantum64) : n;

        for (size_t i = i_begin; i < i_end; ++i) {
#if defined(__GNUC__) || defined(__clang__)
            if (i + 2u < i_end) {
                __builtin_prefetch(&monos[i + 2u], 0, 3);
            }
#endif
            const uint64_t h = hashes ? hashes[i] : 0ULL;
            out_coords[i] = zvd_spherical_route_monolith_active(monos[i], h, domain);
        }
    }

    return n;
}

// =====================================================================
// END OF FILE: 13.12_zvd_spherical_router_v32.hpp
// =====================================================================
        
