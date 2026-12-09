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
// =====================================================================
// SECTION 2A: ZERO-LUT SPHERE Q15, FIBONACCI O(1) SEARCH & C120 GRAPH
// =====================================================================
#if defined(__AVX512F__) || defined(__AVX2__)
#include <immintrin.h>
#elif defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace ZvdSphericalDetail {

#if defined(__AVX512F__)
inline constexpr int ZVD_ROUTER_SIMD_LANES = 16;
#elif defined(__AVX2__)
inline constexpr int ZVD_ROUTER_SIMD_LANES = 8;
#elif defined(__ARM_NEON) || defined(__aarch64__)
inline constexpr int ZVD_ROUTER_SIMD_LANES = 4;
#else
inline constexpr int ZVD_ROUTER_SIMD_LANES = 1;
#endif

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

    // Steps 23 and 37 are coprime with 60 (gcd(23, 60) = 1), plus +30 involution chord
    out_nb[0] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 23U) % M));
    out_nb[1] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 37U) % M));
    out_nb[2] = static_cast<uint8_t>(base + static_cast<uint8_t>((local + 30U) % M));
}

namespace simd_detail {

inline uint64_t err345_scalar_u64(
    int64_t px, int64_t py, int64_t pz,
    const SphereNodeQ15& node
) noexcept {
    const int64_t dx = px - static_cast<int64_t>(node.x);
    const int64_t dy = py - static_cast<int64_t>(node.y);
    const int64_t dz = pz - static_cast<int64_t>(node.z);

    const uint64_t ax = static_cast<uint64_t>(dx < 0LL ? -dx : dx);
    const uint64_t ay = static_cast<uint64_t>(dy < 0LL ? -dy : dy);
    const uint64_t az = static_cast<uint64_t>(dz < 0LL ? -dz : dz);

    const uint64_t term3 = (ax << 1) + ax;
    const uint64_t term4 = ay << 2;
    const uint64_t term5 = (az << 2) + az;
    return term3 + term4 + term5;
}

inline void consider_top2_err(
    int cand_i,
    uint64_t err,
    int& best1_i,
    int& best2_i,
    uint64_t& best1_err,
    uint64_t& best2_err
) noexcept {
    if (err < best1_err) {
        best2_err = best1_err;
        best2_i = best1_i;
        best1_err = err;
        best1_i = cand_i;
    } else if (err < best2_err && cand_i != best1_i) {
        best2_err = err;
        best2_i = cand_i;
    }
}

#if defined(__AVX2__)
inline void eval_err345_x8_avx2(
    int64_t px, int64_t py, int64_t pz,
    const int32_t nx[8], const int32_t ny[8], const int32_t nz[8],
    uint64_t out_err[8]
) noexcept {
    const __m256i v_px = _mm256_set1_epi32(static_cast<int32_t>(px));
    const __m256i v_py = _mm256_set1_epi32(static_cast<int32_t>(py));
    const __m256i v_pz = _mm256_set1_epi32(static_cast<int32_t>(pz));

    const __m256i v_nx = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(nx));
    const __m256i v_ny = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(ny));
    const __m256i v_nz = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(nz));

    const __m256i ax = _mm256_abs_epi32(_mm256_sub_epi32(v_px, v_nx));
    const __m256i ay = _mm256_abs_epi32(_mm256_sub_epi32(v_py, v_ny));
    const __m256i az = _mm256_abs_epi32(_mm256_sub_epi32(v_pz, v_nz));

    const __m256i term3 = _mm256_add_epi32(_mm256_slli_epi32(ax, 1), ax);
    const __m256i term4 = _mm256_slli_epi32(ay, 2);
    const __m256i term5 = _mm256_add_epi32(_mm256_slli_epi32(az, 2), az);
    const __m256i sum32 = _mm256_add_epi32(_mm256_add_epi32(term3, term4), term5);

    alignas(32) int32_t tmp[8]{0, 0, 0, 0, 0, 0, 0, 0};
    _mm256_store_si256(reinterpret_cast<__m256i*>(tmp), sum32);
    for (int k = 0; k < 8; ++k) {
        out_err[k] = static_cast<uint64_t>(static_cast<uint32_t>(tmp[k]));
    }
}

inline void eval_dot_x8_avx2(
    int64_t px14, int64_t py14, int64_t pz14,
    const int32_t cx[8], const int32_t cy[8], const int32_t cz[8],
    int64_t out_dot[8]
) noexcept {
    const __m256i v_px14 = _mm256_set1_epi32(static_cast<int32_t>(px14));
    const __m256i v_py14 = _mm256_set1_epi32(static_cast<int32_t>(py14));
    const __m256i v_pz14 = _mm256_set1_epi32(static_cast<int32_t>(pz14));

    const __m256i v_cx = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(cx));
    const __m256i v_cy = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(cy));
    const __m256i v_cz = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(cz));

    const __m256i px_cx = _mm256_mullo_epi32(v_px14, v_cx);
    const __m256i py_cy = _mm256_mullo_epi32(v_py14, v_cy);
    const __m256i pz_cz = _mm256_mullo_epi32(v_pz14, v_cz);
    const __m256i dot32 = _mm256_add_epi32(_mm256_add_epi32(px_cx, py_cy), pz_cz);

    alignas(32) int32_t tmp[8]{0, 0, 0, 0, 0, 0, 0, 0};
    _mm256_store_si256(reinterpret_cast<__m256i*>(tmp), dot32);
    for (int k = 0; k < 8; ++k) {
        out_dot[k] = static_cast<int64_t>(tmp[k]);
    }
}
#elif defined(__ARM_NEON) || defined(__aarch64__)
inline void eval_err345_x4_neon(
    int64_t px, int64_t py, int64_t pz,
    const int32_t nx[4], const int32_t ny[4], const int32_t nz[4],
    uint64_t out_err[4]
) noexcept {
    const int32x4_t v_px = vdupq_n_s32(static_cast<int32_t>(px));
    const int32x4_t v_py = vdupq_n_s32(static_cast<int32_t>(py));
    const int32x4_t v_pz = vdupq_n_s32(static_cast<int32_t>(pz));

    const int32x4_t v_nx = vld1q_s32(nx);
    const int32x4_t v_ny = vld1q_s32(ny);
    const int32x4_t v_nz = vld1q_s32(nz);

    const int32x4_t ax = vabsq_s32(vsubq_s32(v_px, v_nx));
    const int32x4_t ay = vabsq_s32(vsubq_s32(v_py, v_ny));
    const int32x4_t az = vabsq_s32(vsubq_s32(v_pz, v_nz));

    const int32x4_t term3 = vaddq_s32(vshlq_n_s32(ax, 1), ax);
    const int32x4_t term4 = vshlq_n_s32(ay, 2);
    const int32x4_t term5 = vaddq_s32(vshlq_n_s32(az, 2), az);
    const int32x4_t sum32 = vaddq_s32(vaddq_s32(term3, term4), term5);

    int32_t tmp[4]{0, 0, 0, 0};
    vst1q_s32(tmp, sum32);
    for (int k = 0; k < 4; ++k) {
        out_err[k] = static_cast<uint64_t>(static_cast<uint32_t>(tmp[k]));
    }
}
#endif

} // namespace simd_detail

inline uint8_t nearest_hemisphere_node(
    int64_t px, int64_t py, int64_t pz,
    ZvdSphereDomain domain
) noexcept {
    constexpr int M = static_cast<int>(ZVD_SPHERE_HEMISPHERE_SECTORS);
    constexpr int FACT_3 = 6; // 3! = 6 -> 10 coarse samples across 60 nodes
    const uint8_t base = (domain == ZvdSphereDomain::DATA) ? static_cast<uint8_t>(M) : 0U;

    const int64_t px14 = px >> 1;
    const int64_t py14 = py >> 1;
    const int64_t pz14 = pz >> 1;

    int64_t clamped_z = pz;
    if (clamped_z > 32767LL) clamped_z = 32767LL;
    if (clamped_z < -32767LL) clamped_z = -32767LL;

    int64_t est = ((32767LL - clamped_z) * 59LL) >> 16;
    if (est < 0LL) est = 0LL;
    if (est >= static_cast<int64_t>(M)) est = static_cast<int64_t>(M - 1);
    const int i0 = static_cast<int>(est);

    int best1_i = 0;
    int best2_i = FACT_3;
    uint64_t best1_err = ~0ULL;
    uint64_t best2_err = ~0ULL;

#if defined(__AVX2__)
    int32_t nx8[8]{0, 0, 0, 0, 0, 0, 0, 0};
    int32_t ny8[8]{0, 0, 0, 0, 0, 0, 0, 0};
    int32_t nz8[8]{0, 0, 0, 0, 0, 0, 0, 0};
    int idx8[8]{0, 0, 0, 0, 0, 0, 0, 0};

    for (int lane = 0; lane < 8; ++lane) {
        const int ci = lane * FACT_3;
        const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(ci));
        const SphereNodeQ15 node = zvd_c120_node_q15(sec);
        idx8[lane] = ci;
        nx8[lane] = static_cast<int32_t>(node.x);
        ny8[lane] = static_cast<int32_t>(node.y);
        nz8[lane] = static_cast<int32_t>(node.z);
    }

    uint64_t errs8[8]{0, 0, 0, 0, 0, 0, 0, 0};
    simd_detail::eval_err345_x8_avx2(px, py, pz, nx8, ny8, nz8, errs8);
    for (int lane = 0; lane < 8; ++lane) {
        simd_detail::consider_top2_err(
            idx8[lane], errs8[lane], best1_i, best2_i, best1_err, best2_err
        );
    }

    for (int i = 8 * FACT_3; i < M; i += FACT_3) {
        const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(i));
        const SphereNodeQ15 node = zvd_c120_node_q15(sec);
        const uint64_t err = simd_detail::err345_scalar_u64(px, py, pz, node);
        simd_detail::consider_top2_err(i, err, best1_i, best2_i, best1_err, best2_err);
    }
#elif defined(__ARM_NEON) || defined(__aarch64__)
    for (int i = 0; i + (4 * FACT_3) <= M; i += (4 * FACT_3)) {
        int32_t nx4[4]{0, 0, 0, 0};
        int32_t ny4[4]{0, 0, 0, 0};
        int32_t nz4[4]{0, 0, 0, 0};
        int idx4[4]{0, 0, 0, 0};

        for (int lane = 0; lane < 4; ++lane) {
            const int ci = i + lane * FACT_3;
            const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(ci));
            const SphereNodeQ15 node = zvd_c120_node_q15(sec);
            idx4[lane] = ci;
            nx4[lane] = static_cast<int32_t>(node.x);
            ny4[lane] = static_cast<int32_t>(node.y);
            nz4[lane] = static_cast<int32_t>(node.z);
        }

        uint64_t errs4[4]{0, 0, 0, 0};
        simd_detail::eval_err345_x4_neon(px, py, pz, nx4, ny4, nz4, errs4);
        for (int lane = 0; lane < 4; ++lane) {
            simd_detail::consider_top2_err(
                idx4[lane], errs4[lane], best1_i, best2_i, best1_err, best2_err
            );
        }
    }

    for (int i = (M / (4 * FACT_3)) * (4 * FACT_3); i < M; i += FACT_3) {
        const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(i));
        const SphereNodeQ15 node = zvd_c120_node_q15(sec);
        const uint64_t err = simd_detail::err345_scalar_u64(px, py, pz, node);
        simd_detail::consider_top2_err(i, err, best1_i, best2_i, best1_err, best2_err);
    }
#else
    for (int i = 0; i < M; i += FACT_3) {
        const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(i));
        const SphereNodeQ15 node = zvd_c120_node_q15(sec);
        const uint64_t err = simd_detail::err345_scalar_u64(px, py, pz, node);
        simd_detail::consider_top2_err(i, err, best1_i, best2_i, best1_err, best2_err);
    }
#endif

    // Level 2: Collect unique candidates around {best1_i, best2_i, i0} with offsets {-3..+3}
    constexpr int REFINEMENT_OFFSETS[7] = {-3, -2, -1, 0, 1, 2, 3};
    const int anchors[3] = {best1_i, best2_i, i0};

    uint64_t visited_mask = 0ULL;
    int cand_indices[21]{};
    int32_t cx[21]{};
    int32_t cy[21]{};
    int32_t cz[21]{};
    int num_cands = 0;

    for (int a = 0; a < 3; ++a) {
        const int anchor = anchors[a];
        for (int k = 0; k < 7; ++k) {
            int cand = (anchor + REFINEMENT_OFFSETS[k]) % M;
            if (cand < 0) cand += M;

            const uint64_t bit = 1ULL << static_cast<unsigned>(cand);
            if ((visited_mask & bit) != 0ULL) {
                continue;
            }
            visited_mask |= bit;

            const uint8_t sec = static_cast<uint8_t>(base + static_cast<uint8_t>(cand));
            const SphereNodeQ15 node = zvd_c120_node_q15(sec);

            cand_indices[num_cands] = cand;
            cx[num_cands] = static_cast<int32_t>(node.x);
            cy[num_cands] = static_cast<int32_t>(node.y);
            cz[num_cands] = static_cast<int32_t>(node.z);
            ++num_cands;
        }
    }

    int best_i = best1_i;
    int64_t best_dot = (-9223372036854775807LL - 1);

#if defined(__AVX2__)
    int idx = 0;
    for (; idx + 8 <= num_cands; idx += 8) {
        int64_t dots8[8]{0, 0, 0, 0, 0, 0, 0, 0};
        simd_detail::eval_dot_x8_avx2(
            px14, py14, pz14, &cx[idx], &cy[idx], &cz[idx], dots8
        );
        for (int lane = 0; lane < 8; ++lane) {
            if (dots8[lane] > best_dot) {
                best_dot = dots8[lane];
                best_i = cand_indices[idx + lane];
            }
        }
    }
    for (; idx < num_cands; ++idx) {
        const int64_t d = px14 * static_cast<int64_t>(cx[idx]) +
                          py14 * static_cast<int64_t>(cy[idx]) +
                          pz14 * static_cast<int64_t>(cz[idx]);
        if (d > best_dot) {
            best_dot = d;
            best_i = cand_indices[idx];
        }
    }
#else
    for (int idx = 0; idx < num_cands; ++idx) {
        const int64_t d = px14 * static_cast<int64_t>(cx[idx]) +
                          py14 * static_cast<int64_t>(cy[idx]) +
                          pz14 * static_cast<int64_t>(cz[idx]);
        if (d > best_dot) {
            best_dot = d;
            best_i = cand_indices[idx];
        }
    }
#endif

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
// SECTION 3: ZERO-LUT V3 ROUTING, FAST 120D PATH & SUB-CELL PROJECTION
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
    int32_t p3 = 0, p5 = 0, p10 = 0, blk_sign = 1;

    for (size_t b = 0; b < static_cast<size_t>(ZVD_SPHERE_TRIAD_BYTES); ++b) {
        const int64_t dq = (static_cast<int64_t>(b) << 1) + 1LL;

        uint8_t fcode = f_ptr[b];
        if (fcode >= 125u) fcode = static_cast<uint8_t>(fcode - 125u);

        uint8_t vcode = v_ptr[b];
        if (vcode >= 125u) vcode = static_cast<uint8_t>(vcode - 125u);

        if (fcode == 62u && vcode == 62u) {
            pos_sq += dq;
            if (++p3 == 3) p3 = 0;
            if (++p5 == 5) p5 = 0;
            if (++p10 == 10) { p10 = 0; blk_sign = -blk_sign; }
            continue;
        }

        int8_t f_tri[3]{0, 0, 0};
        int8_t v_tri[3]{0, 0, 0};
        ::zvd_unpack_base5_triplet(fcode, f_tri);
        ::zvd_unpack_base5_triplet(vcode, v_tri);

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
            ZvdSphericalDetail::zvd_eval_pos_harmonic_q8(b, pos_sq, p3, p5, p10, blk_sign);

        f_sum_x += fx3 * static_cast<int64_t>(hk.gx);
        f_sum_y += fy4 * static_cast<int64_t>(hk.gy);
        f_sum_z += fz5 * static_cast<int64_t>(hk.gz);

        v_sum_x += vx3 * static_cast<int64_t>(hk.gx);
        v_sum_y += vy4 * static_cast<int64_t>(hk.gy);
        v_sum_z += vz5 * static_cast<int64_t>(hk.gz);

        pos_sq += dq;
        if (++p3 == 3) p3 = 0;
        if (++p5 == 5) p5 = 0;
        if (++p10 == 10) { p10 = 0; blk_sign = -blk_sign; }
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
    ::zvd_unpack_base5_triplet(f_tail, f_tri_tail);
    ::zvd_unpack_base5_triplet(v_tail, v_tri_tail);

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
        0,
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

inline ZvdSphericalCoord zvd_spherical_route_120d_fast(
    const int8_t vec_120[120],
    uint64_t root_hash64,
    uint8_t core_lock = 0u,
    int8_t gl_inv = 0,
    ZvdSphereDomain domain = ZvdSphereDomain::AUTO
) noexcept {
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

    constexpr uint64_t kSafeAbsMax = 1500000000ULL;
    while (true) {
        const uint64_t ax = static_cast<uint64_t>(sx < 0LL ? -sx : sx);
        const uint64_t ay = static_cast<uint64_t>(sy < 0LL ? -sy : sy);
        const uint64_t az = static_cast<uint64_t>(sz < 0LL ? -sz : sz);
        uint64_t max_a = ax;
        if (ay > max_a) max_a = ay;
        if (az > max_a) max_a = az;
        if (max_a <= kSafeAbsMax) break;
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
    const uint64_t mix_shell = ZvdSphericalDetail::zvd_shell_from_345_metric(sx, sy, sz);
    const uint8_t shell = static_cast<uint8_t>((mix_shell ^ ((root_hash64 ^ (root_hash64 >> 32)) & 0x0FULL)) & 0x0FULL);

    const uint64_t c_mag = (3ULL * static_cast<uint64_t>(sx_raw < 0LL ? -sx_raw : sx_raw)) +
                           (4ULL * static_cast<uint64_t>(sy_raw < 0LL ? -sy_raw : sy_raw)) +
                           (5ULL * static_cast<uint64_t>(sz_raw < 0LL ? -sz_raw : sz_raw));
    const uint64_t d_mag = (3ULL * static_cast<uint64_t>(dx_raw < 0LL ? -dx_raw : dx_raw)) +
                           (4ULL * static_cast<uint64_t>(dy_raw < 0LL ? -dy_raw : dy_raw)) +
                           (5ULL * static_cast<uint64_t>(dz_raw < 0LL ? -dz_raw : dz_raw));

    const uint64_t same_axes =
        static_cast<uint64_t>(((sx_raw ^ dx_raw) >= 0LL) ? 1u : 0u) +
        static_cast<uint64_t>(((sy_raw ^ dy_raw) >= 0LL) ? 1u : 0u) +
        static_cast<uint64_t>(((sz_raw ^ dz_raw) >= 0LL) ? 1u : 0u);

    uint8_t geo_lock = 0u;
    const uint64_t max_mag = (c_mag >= d_mag) ? c_mag : d_mag;
    const uint64_t min_mag = (c_mag <  d_mag) ? c_mag : d_mag;
    if (max_mag > 0ULL && same_axes > 0ULL) {
        const uint64_t raw_lock = (min_mag * (same_axes * 85ULL)) / max_mag;
        geo_lock = static_cast<uint8_t>(raw_lock > 255ULL ? 255ULL : raw_lock);
    }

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
                base.gl_invariant,
                {0u, 0u}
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
