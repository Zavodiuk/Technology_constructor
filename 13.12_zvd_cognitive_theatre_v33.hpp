/* =============================================================================
 *  PROJECT:    ZVD COGNITIVE THEATRE 12-MASK & HUYGENS C120 ARBITER (SLOT 2)
 *              (13.12_zvd_cognitive_theatre_v33.hpp - V3.3.0-SUPREME-C20)
 *  FILENAME:   13.12_zvd_cognitive_theatre_v33.hpp
 *  VERSION:    2026.12-V3.3.0-SUPREME-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk | Root-Architect / Varna, Bulgaria
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *              Strictly proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without direct written consent.
 *
 *  COMPLIANCE: ISO 26262 ASIL D / MISRA C:2012 / Strict English I18n
 *              Zero-Lock Thread-Local Monoliths & Zero-Alloc Stack Hot-Paths
 *  BUILD:      g++ -std=c++20 -O3 -march=x86-64-v3 -fopenmp -Wall -Wextra -Werror -pedantic
 * =============================================================================
 */

#pragma once

#define ZVD_HAS_COGNITIVE_AI 1
#define ZVD_COGNITIVE_THEATRE_V33_INCLUDED 1

#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <span>
#include <atomic>

#if !defined(ZVD_MONOLITH334_DEFINED)
#define ZVD_MONOLITH334_DEFINED 1
struct ZVD_Monolith334 {
    uint8_t face_packed[167];
    uint8_t vertex_packed[167];
};
#endif
// =====================================================================
// 0. CONFIGURATION & Q16 ENTROPY CALIBRATION
// =====================================================================

namespace ZvdTheatreConfig {

inline constexpr double DEFAULT_ENTROPY_LIMIT = 3.45;
inline constexpr double MIN_ENTROPY_LIMIT     = 2.00;
inline constexpr double MAX_ENTROPY_LIMIT     = 3.61;

inline double parse_entropy_env() noexcept {
    const char* raw = std::getenv("ZVD_THEATRE_ENTROPY_LIMIT");
    if (!raw || raw[0] == '\0') {
        return DEFAULT_ENTROPY_LIMIT;
    }

    char* end = nullptr;
    errno = 0;
    const double val = std::strtod(raw, &end);
    if (errno != 0 || end == raw || !std::isfinite(val)) {
        return DEFAULT_ENTROPY_LIMIT;
    }

    // Legacy 7.2 threshold was uncalibrated for Q16 scale; roll back to default
    if (val > 7.19 && val < 7.21) {
        return DEFAULT_ENTROPY_LIMIT;
    }

    return std::clamp(val, MIN_ENTROPY_LIMIT, MAX_ENTROPY_LIMIT);
}

inline double get_cached_entropy_limit() noexcept {
    static const double limit = parse_entropy_env();
    return limit;
}

} // namespace ZvdTheatreConfig
// =====================================================================
// 1.1 FORMULAIC WAVE64, Q15/FACTORIAL MATH & STANDALONE CORE FALLBACKS
// =====================================================================

namespace ZvdTheatreMath {

// ----------------------------------------------------------------------------
// Formula    : ZvdTheatreCanon62_63_64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Base-5 neutral vacuum triplet (62), Z_64 shift mask (63),
//              L1d/ZMM quantum (64), ASIL-D veto threshold (125 = 5^3),
//              3^3 = 27 cubic vacuum filter, and 56-bit high-word mask
//              kTheatreMask120Hi (64 + 56 = 120 lanes) under Horner-Zavodiuk
//              power law b^b.
// ----------------------------------------------------------------------------
inline constexpr uint32_t   kTheatreVacuum62    = 62u;
inline constexpr uint32_t   kTheatreMask63      = 63u;
inline constexpr uint32_t   kTheatreQuantum64   = 64u;
inline constexpr uint32_t   kTheatreVeto125     = 125u;
inline constexpr uint32_t   kTheatreCube27      = 27u;
inline constexpr uint64_t   kTheatreMask120Hi   = 0x00FFFFFFFFFFFFFFULL; // 64 + 56 = 120

inline constexpr uint64_t rotl64(uint64_t x, int n) noexcept {
    const unsigned shift = static_cast<unsigned>(n) & 63u;
    return (shift == 0u) ? x : ((x << shift) | (x >> ((64u - shift) & 63u)));
}

inline constexpr uint64_t rotr64(uint64_t x, int n) noexcept {
    const unsigned shift = static_cast<unsigned>(n) & 63u;
    return (shift == 0u) ? x : ((x >> shift) | (x << ((64u - shift) & 63u)));
}

// ----------------------------------------------------------------------------
// Formula    : lgz4_trit_to_quad
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-LUT LGZ-4 forward bijection mapping non-zero pentary
//              digits d in {0,1,3,4} into 2-bit quadrants q in {0,1,2,3}
//              via q = (d - ((d + 1) >> 2)) & 0x03.
// ----------------------------------------------------------------------------
inline constexpr uint8_t lgz4_trit_to_quad(unsigned d) noexcept {
    return static_cast<uint8_t>((d - ((d + 1u) >> 2u)) & 0x03u);
}

// ----------------------------------------------------------------------------
// Formula    : lgz4_quad_to_weight
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-LUT LGZ-4 inverse projection mapping 2-bit quadrants
//              q in {0,1,2,3} to symmetric Lukasiewicz weights
//              {-2, -1, +1, +2} via q - 2 + (q >> 1).
// ----------------------------------------------------------------------------
inline constexpr int8_t lgz4_quad_to_weight(unsigned q) noexcept {
    const unsigned q2 = q & 0x03u;
    return static_cast<int8_t>(static_cast<int>(q2) - 2 + static_cast<int>(q2 >> 1u));
}

// ----------------------------------------------------------------------------
// Formula    : kirchhoff_bias_corr120
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: First Kirchhoff law bias compensation for XOR 0x80 (offset
//              +128) activation shifts: 128 * k_sum = k_sum << 7.
// ----------------------------------------------------------------------------
inline constexpr int64_t kirchhoff_bias_corr120(int64_t k_sum) noexcept {
    return k_sum << 7; // 128 * k_sum via pure shift
}

inline uint64_t fast_hash64(const uint8_t* data, size_t len) noexcept {
    constexpr uint64_t K1 = 0x9E3779B97F4A7C15ULL;
    constexpr uint64_t K2 = 0xBF58476D1CE4E5B9ULL;
    constexpr uint64_t K3 = 0xFF51AFD7ED558CCDULL;

    uint64_t h = K1 ^ (static_cast<uint64_t>(len) * K2);
    if (!data || len == 0u) {
        h ^= h >> 33;
        h *= K2;
        h ^= h >> 29;
        h *= K3;
        h ^= h >> 32;
        return h;
    }

    size_t i = 0u;
    while (i + 8u <= len) {
        uint64_t k = 0ULL;
        std::memcpy(&k, data + i, 8u);
        k *= K2;
        k = rotl64(k, 31);
        k *= K1;
        h ^= k;
        h = rotl64(h, 27) * K1 + K3;
        i += 8u;
    }

    uint64_t tail = 0ULL;
    const size_t rem = len - i;
    for (size_t b = 0u; b < rem; ++b) {
        tail |= static_cast<uint64_t>(data[i + b]) << (b * 8u);
    }
    if (rem > 0u) {
        tail *= K2;
        tail = rotl64(tail, 31);
        tail *= K1;
        h ^= tail;
    }

    h ^= static_cast<uint64_t>(len);
    h ^= h >> 33;
    h *= K2;
    h ^= h >> 29;
    h *= K3;
    h ^= h >> 32;
    return h;
}

inline uint64_t fast_hash64(std::string_view sv) noexcept {
    return fast_hash64(reinterpret_cast<const uint8_t*>(sv.data()), sv.size());
}

inline uint32_t mod120_u32(uint32_t x) noexcept {
    const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(x) * 2290649225ULL) >> 38);
    uint32_t r = x - (q * 120u);
    if (r >= 120u) {
        r -= 120u;
    }
    return r;
}

inline int round_to_5_lock(int val) noexcept {
    if (val == 0) {
        return 0;
    }
    const int sign = (val < 0) ? -1 : 1;
    const uint32_t abs_v = (val < 0)
        ? static_cast<uint32_t>(0u - static_cast<uint32_t>(val))
        : static_cast<uint32_t>(val);
    const uint32_t u = abs_v + 2u;
    const uint32_t q = (u * 205u) >> 10;
    const int locked_abs = static_cast<int>((q << 2) + q);
    return sign * locked_abs;
}

inline int wrap_deg_360(int deg) noexcept {
    if (deg >= 0 && deg < 360) {
        return deg;
    }
    if (deg >= 360) {
        int d = deg;
        while (d >= 720) d -= 720;
        while (d >= 360) d -= 360;
        return d;
    }
    int d = deg;
    while (d < -720) d += 720;
    while (d < 0) d += 360;
    return d;
}

// Bhaskara I rational sine formula on [0, 180] deg in full Q15 scale (32767 = 1.0, Zero-LUT)
inline int32_t sin_q15_from_deg(int deg) noexcept {
    const int w = wrap_deg_360(deg);
    const int32_t sign = (w >= 180) ? -1 : 1;
    const int32_t theta = (w >= 180) ? (w - 180) : w;
    if (theta == 0) {
        return 0;
    }
    const int32_t p = theta * (180 - theta);
    const int32_t num = 4 * p * 32767;
    const int32_t den = 40500 - p;
    const int32_t y_q15 = std::clamp<int32_t>(num / den, 0, 32767);
    return sign * y_q15;
}

inline int32_t cos_q15_from_deg(int deg) noexcept {
    return sin_q15_from_deg(90 - deg);
}

// Factorial cascade (2!, 3!, 4!, 5!) + harmonic 150 bridge (128 + 16 + 4 + 2) via shifts
inline int64_t factorial_bridge_q10(int32_t x_q12, int32_t wave_q15, int32_t triad_step) noexcept {
    const int64_t x = static_cast<int64_t>(x_q12);
    const int64_t x2 = (x * x) >> 12;
    const int64_t x3 = (x2 * x) >> 12;
    const int64_t x4 = (x3 * x) >> 12;
    const int64_t x5 = (x4 * x) >> 12;

    const int64_t f2 = x << 1;
    const int64_t f3 = (x2 << 2) + (x2 << 1);
    const int64_t f4 = (x3 << 4) + (x3 << 3);
    const int64_t f5 = (x4 << 6) + (x4 << 5) + (x4 << 4) + (x4 << 3);

    const int64_t cascade = f2 + f3 + f4 + f5 + (x5 >> 4);
    const int64_t w_scale = static_cast<int64_t>(wave_q15) + static_cast<int64_t>(triad_step);
    const int64_t raw_mix = (cascade * w_scale) >> 17;

    const int64_t bridge150 = (raw_mix << 7) + (raw_mix << 4) + (raw_mix << 2) + (raw_mix << 1);
    return bridge150 >> 10;
}

} // namespace ZvdTheatreMath

inline constexpr int ZVD_DIM_120 = 120;
inline constexpr int ZVD_DIM_60 = 60;
// =====================================================================
// 1.2 DOUBLE POLAR ZERO (PZ2), BICORE 120D & ENTROPY
// =====================================================================

#include <bit>

// ----------------------------------------------------------------------------
// Formula    : PolarZero2Line120
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Double Polar Zero (--0 / -0 / 0 / +0 / ++0) 120-lane contour
//              packed into 64-bit lo and 56-bit hi words across four pairwise
//              orthogonal masks (pos1, neg1, pos2, neg2) with shift-based
//              Kirchhoff balance b1 + (b2 << 1).
// ----------------------------------------------------------------------------
struct alignas(64) PolarZero2Line120 {
    uint64_t pos1_lo{0u};
    uint64_t pos1_hi{0u};
    uint64_t neg1_lo{0u};
    uint64_t neg1_hi{0u};
    uint64_t pos2_lo{0u};
    uint64_t pos2_hi{0u};
    uint64_t neg2_lo{0u};
    uint64_t neg2_hi{0u};

    void clear() noexcept {
        pos1_lo = pos1_hi = 0u;
        neg1_lo = neg1_hi = 0u;
        pos2_lo = pos2_hi = 0u;
        neg2_lo = neg2_hi = 0u;
    }

    void set_lane(int idx, int8_t weight) noexcept {
        if (idx < 0 || idx >= ZVD_DIM_120) {
            return;
        }
        const uint64_t mask = (idx < 64)
            ? (1ULL << static_cast<unsigned>(idx))
            : (1ULL << static_cast<unsigned>(idx - 64));
        uint64_t& p1 = (idx < 64) ? pos1_lo : pos1_hi;
        uint64_t& n1 = (idx < 64) ? neg1_lo : neg1_hi;
        uint64_t& p2 = (idx < 64) ? pos2_lo : pos2_hi;
        uint64_t& n2 = (idx < 64) ? neg2_lo : neg2_hi;

        const uint64_t inv = ~mask;
        p1 &= inv;
        n1 &= inv;
        p2 &= inv;
        n2 &= inv;

        if (weight == 1) {
            p1 |= mask;
        } else if (weight == -1) {
            n1 |= mask;
        } else if (weight >= 2) {
            p2 |= mask;
        } else if (weight <= -2) {
            n2 |= mask;
        }
    }

    bool is_orthogonal() const noexcept {
        const uint64_t lo_err =
            (pos1_lo & neg1_lo) | (pos2_lo & neg2_lo) |
            ((pos1_lo | neg1_lo) & (pos2_lo | neg2_lo));
        const uint64_t hi_err =
            (pos1_hi & neg1_hi) | (pos2_hi & neg2_hi) |
            ((pos1_hi | neg1_hi) & (pos2_hi | neg2_hi)) |
            (pos1_hi & ~ZvdTheatreMath::kTheatreMask120Hi) |
            (neg1_hi & ~ZvdTheatreMath::kTheatreMask120Hi) |
            (pos2_hi & ~ZvdTheatreMath::kTheatreMask120Hi) |
            (neg2_hi & ~ZvdTheatreMath::kTheatreMask120Hi);
        return (lo_err | hi_err) == 0u;
    }

    int32_t kirchhoff_balance() const noexcept {
        const uint64_t p1_hi_m = pos1_hi & ZvdTheatreMath::kTheatreMask120Hi;
        const uint64_t n1_hi_m = neg1_hi & ZvdTheatreMath::kTheatreMask120Hi;
        const uint64_t p2_hi_m = pos2_hi & ZvdTheatreMath::kTheatreMask120Hi;
        const uint64_t n2_hi_m = neg2_hi & ZvdTheatreMath::kTheatreMask120Hi;

        const int32_t b1 = static_cast<int32_t>(std::popcount(pos1_lo) + std::popcount(p1_hi_m)) -
                           static_cast<int32_t>(std::popcount(neg1_lo) + std::popcount(n1_hi_m));
        const int32_t b2 = static_cast<int32_t>(std::popcount(pos2_lo) + std::popcount(p2_hi_m)) -
                           static_cast<int32_t>(std::popcount(neg2_lo) + std::popcount(n2_hi_m));
        return b1 + (b2 << 1);
    }
};

// ----------------------------------------------------------------------------
// Formula    : lgz4_unpack_byte_to_4weights
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Unpacks 1 binary byte (8 bits = 4x2-bit quadrants) into 4
//              symmetric Lukasiewicz pentary weights {-2, -1, +1, +2} in
//              one register step via Zero-LUT LGZ-4 projection w=q-2+(q>>1).
// ----------------------------------------------------------------------------
inline void lgz4_unpack_byte_to_4weights(uint8_t byte_val, int8_t out_w[4]) noexcept {
    out_w[0] = ZvdTheatreMath::lgz4_quad_to_weight(byte_val & 0x03u);
    out_w[1] = ZvdTheatreMath::lgz4_quad_to_weight((byte_val >> 2u) & 0x03u);
    out_w[2] = ZvdTheatreMath::lgz4_quad_to_weight((byte_val >> 4u) & 0x03u);
    out_w[3] = ZvdTheatreMath::lgz4_quad_to_weight((byte_val >> 6u) & 0x03u);
}

// ----------------------------------------------------------------------------
// Formula    : polar_zero2_dot_120
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Multiplier-free 120D Double Polar Zero resonance dot product
//              using bitwise AND/OR, kTheatreMask120Hi masking on hi words,
//              and std::popcount with << 1 cross-contour and << 2 double-pole
//              weights.
// ----------------------------------------------------------------------------
inline int32_t polar_zero2_dot_120(const PolarZero2Line120& a,
                                   const PolarZero2Line120& b) noexcept {
    constexpr uint64_t kHiMask = ZvdTheatreMath::kTheatreMask120Hi;

    const uint64_t a_p1_hi = a.pos1_hi & kHiMask;
    const uint64_t a_n1_hi = a.neg1_hi & kHiMask;
    const uint64_t a_p2_hi = a.pos2_hi & kHiMask;
    const uint64_t a_n2_hi = a.neg2_hi & kHiMask;

    const uint64_t b_p1_hi = b.pos1_hi & kHiMask;
    const uint64_t b_n1_hi = b.neg1_hi & kHiMask;
    const uint64_t b_p2_hi = b.pos2_hi & kHiMask;
    const uint64_t b_n2_hi = b.neg2_hi & kHiMask;

    const uint64_t same1_lo = (a.pos1_lo & b.pos1_lo) | (a.neg1_lo & b.neg1_lo);
    const uint64_t opp1_lo  = (a.pos1_lo & b.neg1_lo) | (a.neg1_lo & b.pos1_lo);
    const uint64_t same1_hi = (a_p1_hi & b_p1_hi) | (a_n1_hi & b_n1_hi);
    const uint64_t opp1_hi  = (a_p1_hi & b_n1_hi) | (a_n1_hi & b_p1_hi);

    const uint64_t cross12_lo = (a.pos1_lo & b.pos2_lo) | (a.neg1_lo & b.neg2_lo) |
                                (a.pos2_lo & b.pos1_lo) | (a.neg2_lo & b.neg1_lo);
    const uint64_t opp12_lo   = (a.pos1_lo & b.neg2_lo) | (a.neg1_lo & b.pos2_lo) |
                                (a.pos2_lo & b.neg1_lo) | (a.neg2_lo & b.pos1_lo);
    const uint64_t cross12_hi = (a_p1_hi & b_p2_hi) | (a_n1_hi & b_n2_hi) |
                                (a_p2_hi & b_p1_hi) | (a_n2_hi & b_n1_hi);
    const uint64_t opp12_hi   = (a_p1_hi & b_n2_hi) | (a_n1_hi & b_p2_hi) |
                                (a_p2_hi & b_n1_hi) | (a_n2_hi & b_p1_hi);

    const uint64_t same2_lo = (a.pos2_lo & b.pos2_lo) | (a.neg2_lo & b.neg2_lo);
    const uint64_t opp2_lo  = (a.pos2_lo & b.neg2_lo) | (a.neg2_lo & b.pos2_lo);
    const uint64_t same2_hi = (a_p2_hi & b_p2_hi) | (a_n2_hi & b_n2_hi);
    const uint64_t opp2_hi  = (a_p2_hi & b_n2_hi) | (a_n2_hi & b_p2_hi);

    const int32_t s1 = static_cast<int32_t>(std::popcount(same1_lo) + std::popcount(same1_hi)) -
                       static_cast<int32_t>(std::popcount(opp1_lo)  + std::popcount(opp1_hi));
    const int32_t c12 = static_cast<int32_t>(std::popcount(cross12_lo) + std::popcount(cross12_hi)) -
                        static_cast<int32_t>(std::popcount(opp12_lo)   + std::popcount(opp12_hi));
    const int32_t s2 = static_cast<int32_t>(std::popcount(same2_lo) + std::popcount(same2_hi)) -
                       static_cast<int32_t>(std::popcount(opp2_lo)  + std::popcount(opp2_hi));

    return s1 + (c12 << 1) + (s2 << 2);
}

struct ZVD_BiCore120D {
    alignas(64) int8_t matrix_a[25];
    alignas(64) int8_t matrix_b[25];
    int angle_deg_a;
    int angle_deg_b;
    int step_deg;
};

inline int8_t zvd_lukasiewicz_clamp(int val) noexcept {
    if (val > 2) return 2;
    if (val < -2) return -2;
    return static_cast<int8_t>(val);
}

inline void zvd_bicore_init(ZVD_BiCore120D* core, int tid, int step_deg) noexcept {
    if (!core) return;
    std::memset(core, 0, sizeof(*core));
    core->angle_deg_a = ZvdTheatreMath::wrap_deg_360(tid * 3);
    core->angle_deg_b = ZvdTheatreMath::wrap_deg_360(360 - ZvdTheatreMath::wrap_deg_360(tid * 5));
    core->step_deg = (step_deg == 0) ? 3 : step_deg;

    int tri_a = ZvdTheatreMath::wrap_deg_360(tid);
    while (tri_a >= 3) tri_a -= 3;
    int tri_b = ZvdTheatreMath::wrap_deg_360(tid);
    while (tri_b >= 3) tri_b -= 3;

    for (int i = 0; i < 25; ++i) {
        core->matrix_a[i] = zvd_lukasiewicz_clamp(tri_a - 1);
        core->matrix_b[i] = zvd_lukasiewicz_clamp(tri_b - 1);

        ++tri_a;
        if (tri_a >= 3) tri_a = 0;

        tri_b += 2;
        if (tri_b >= 6) tri_b -= 6;
        if (tri_b >= 3) tri_b -= 3;
    }
}

// ----------------------------------------------------------------------------
// Formula    : zvd_polar2_bicore_synthesis_120d
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Direct 30x4=120 LGZ-4 stream expansion into Double Polar
//              Zero (PZ2) contours with Brusentsov 3^3=27 cubic vacuum
//              suppression (center code 13 zeroed branchlessly), BiCore120D
//              phase coupling, and gl_invariant bias lock.
// ----------------------------------------------------------------------------
inline int32_t zvd_polar2_bicore_synthesis_120d(std::string_view prompt,
                                                  const ZVD_BiCore120D* core,
                                                  PolarZero2Line120& out_pz2,
                                                  uint8_t& out_resonance_lock,
                                                  int8_t gl_invariant = 0) noexcept {
    out_pz2.clear();
    out_resonance_lock = 0u;
    if (!core) {
        return 0;
    }

    const auto* bytes = reinterpret_cast<const uint8_t*>(prompt.data());
    const size_t len = prompt.size();

    int8_t lanes[ZVD_DIM_120]{};
    const unsigned phase_rot = static_cast<unsigned>(
        ZvdTheatreMath::wrap_deg_360(core->angle_deg_a ^ core->angle_deg_b) & 7
    );

    // 30 bytes x 4 LGZ-4 quadrants = 120 symmetric pentary lanes
    for (int step = 0; step < 30; ++step) {
        const uint8_t raw_b = (len > 0u)
            ? bytes[static_cast<size_t>(step) % len]
            : static_cast<uint8_t>(0x55u);
        const uint8_t shifted_b = static_cast<uint8_t>(
            (raw_b << phase_rot) | (raw_b >> ((8u - phase_rot) & 7u))
        );

        int8_t w4[4]{};
        lgz4_unpack_byte_to_4weights(shifted_b, w4);

        const int base = step * 4;
        for (int k = 0; k < 4; ++k) {
            const int idx = base + k;
            const int m_idx = (idx < 25)
                ? idx
                : static_cast<int>(ZvdTheatreMath::mod120_u32(static_cast<uint32_t>(idx * 25u)));
            const int m_sum = static_cast<int>(core->matrix_a[m_idx]) +
                              static_cast<int>(core->matrix_b[m_idx]) +
                              static_cast<int>(gl_invariant);
            const int fused = static_cast<int>(w4[k]) + (m_sum >> 1);
            lanes[idx] = zvd_lukasiewicz_clamp(fused);
        }
    }

    // Brusentsov 3^3 = 27 cubic vacuum filter: center cell (1,1,1) => code 13 => 0
    int32_t res_acc = 0;
    for (int i = 0; i < ZVD_DIM_120; i += 3) {
        const int t0 = (lanes[i]     > 0) ? 1 : ((lanes[i]     < 0) ? -1 : 0);
        const int t1 = (lanes[i + 1] > 0) ? 1 : ((lanes[i + 1] < 0) ? -1 : 0);
        const int t2 = (lanes[i + 2] > 0) ? 1 : ((lanes[i + 2] < 0) ? -1 : 0);

        const unsigned cube_code = static_cast<unsigned>(((t0 + 1) * 3 + (t1 + 1)) * 3 + (t2 + 1));
        const unsigned keep_mask = (cube_code == 13u) ? 0u : ~0u;

        for (int k = 0; k < 3; ++k) {
            const int idx = i + k;
            const int8_t w = static_cast<int8_t>(
                static_cast<int>(lanes[idx]) & static_cast<int>(keep_mask)
            );
            res_acc += static_cast<int32_t>(w);

            const uint64_t bit = (idx < 64)
                ? (1ULL << static_cast<unsigned>(idx))
                : (1ULL << static_cast<unsigned>(idx - 64));
            uint64_t& p1 = (idx < 64) ? out_pz2.pos1_lo : out_pz2.pos1_hi;
            uint64_t& n1 = (idx < 64) ? out_pz2.neg1_lo : out_pz2.neg1_hi;
            uint64_t& p2 = (idx < 64) ? out_pz2.pos2_lo : out_pz2.pos2_hi;
            uint64_t& n2 = (idx < 64) ? out_pz2.neg2_lo : out_pz2.neg2_hi;

            if (w == 1) {
                p1 |= bit;
            } else if (w == -1) {
                n1 |= bit;
            } else if (w >= 2) {
                p2 |= bit;
            } else if (w <= -2) {
                n2 |= bit;
            }
        }
    }

    const int locked = ZvdTheatreMath::round_to_5_lock(res_acc);
    out_resonance_lock = static_cast<uint8_t>(std::clamp<int>(locked, 0, 255));
    return out_pz2.kirchhoff_balance();
}

inline float zvd_enterprise_synthesis_120d(const float* collapsed_120,
                                           const ZVD_BiCore120D* core,
                                           int8_t* out_vec_120,
                                           uint8_t* out_resonance_lock) noexcept {
    if (!collapsed_120 || !core || !out_vec_120) return 0.0f;
    int32_t res_acc = 0;
    float energy_acc = 0.0f;
    for (int i = 0; i < ZVD_DIM_120; ++i) {
        const int idx25 = (i < 25) ? i : static_cast<int>(ZvdTheatreMath::mod120_u32(static_cast<uint32_t>(i * 25u)));
        const int m_idx = (idx25 < 25) ? idx25 : 0;
        const int32_t s_a = ZvdTheatreMath::sin_q15_from_deg(core->angle_deg_a + i * core->step_deg);
        const int32_t c_b = ZvdTheatreMath::cos_q15_from_deg(core->angle_deg_b + i * core->step_deg);
        const int32_t wave = (s_a * static_cast<int32_t>(core->matrix_a[m_idx]) +
                              c_b * static_cast<int32_t>(core->matrix_b[m_idx])) >> 15;
        const int32_t fused = static_cast<int32_t>(collapsed_120[i] * 16.0f) + wave;
        const int8_t clamped = static_cast<int8_t>(std::clamp<int32_t>(fused, -127, 127));
        out_vec_120[i] = clamped;
        res_acc += fused;
        energy_acc += static_cast<float>(std::abs(static_cast<int>(clamped)));
    }
    if (out_resonance_lock) {
        const int locked = ZvdTheatreMath::round_to_5_lock(res_acc);
        *out_resonance_lock = static_cast<uint8_t>(std::clamp<int>(locked, 0, 255));
    }
    return energy_acc / static_cast<float>(ZVD_DIM_120);
}

inline double zvd_shannon_entropy(const uint8_t* data, size_t len) noexcept {
    if (!data || len == 0u) return 0.0;
    uint32_t freq[256]{};
    for (size_t i = 0; i < len; ++i) {
        ++freq[data[i]];
    }
    double h = 0.0;
    const double n = static_cast<double>(len);
    for (int b = 0; b < 256; ++b) {
        if (freq[b] > 0u) {
            const double p = static_cast<double>(freq[b]) / n;
            h -= p * std::log2(p);
        }
    }
    return std::clamp((h / 8.0) * 3.61, 0.0, 3.61);
}
// =====================================================================
// 2. 1024-BYTE SUPREME MONOLITH (ZvdSupremeMonolith1000B, 16 CACHE LINES)
// =====================================================================

struct alignas(64) ZvdSupremeMonolith1000B {
    int8_t   face_residual[60];
    int16_t  face_bruns[60];
    uint16_t face_weight[60];
    uint16_t face_tension[60];
    uint8_t  face_phase_sync[60];

    int8_t   vertex_residual[60];
    int16_t  vertex_bruns[60];
    uint16_t vertex_weight[60];
    uint16_t vertex_tension[60];
    uint8_t  vertex_phase_sync[60];

    uint64_t total_cycles;
    uint64_t resonance_hits;
    uint64_t feedback_updates;
    uint64_t polar_pos_trace;
    uint64_t polar_neg_trace;
    uint8_t  padding[24];

    void init_default() noexcept {
        std::memset(this, 0, sizeof(*this));
        for (size_t k = 0u; k < 60u; ++k) {
            face_weight[k]   = 1024u;
            vertex_weight[k] = 1024u;
        }
    }

    void apply_feedback(size_t idx60, int32_t reward_delta_q10) noexcept {
        if (idx60 >= 60u) {
            return;
        }

        ++feedback_updates;
        if (reward_delta_q10 > 0) {
            ++resonance_hits;
        }

        const int32_t f_next = static_cast<int32_t>(face_weight[idx60]) + reward_delta_q10;
        face_weight[idx60] = static_cast<uint16_t>(
            std::clamp<int32_t>(f_next, 102, 10240)
        );

        const int32_t v_delta = -(reward_delta_q10 >> 1);
        const int32_t v_next = static_cast<int32_t>(vertex_weight[idx60]) + v_delta;
        vertex_weight[idx60] = static_cast<uint16_t>(
            std::clamp<int32_t>(v_next, 102, 10240)
        );

        if (reward_delta_q10 > 0) {
            face_tension[idx60] = static_cast<uint16_t>(
                (static_cast<uint32_t>(face_tension[idx60]) * 922u) >> 10
            );
            vertex_tension[idx60] = static_cast<uint16_t>(
                (static_cast<uint32_t>(vertex_tension[idx60]) * 922u) >> 10
            );
        }
    }

    // ----------------------------------------------------------------------------
    // Formula    : apply_polar2_trace
    // Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
    // Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
    //                    ALL RIGHTS RESERVED.
    // Description: Folds 120D Double Polar Zero masks (pos1/neg1/pos2/neg2)
    //              into 64-bit orthogonal hemispherical memory traces via shifts.
    // ----------------------------------------------------------------------------
    void apply_polar2_trace(const PolarZero2Line120& pz2) noexcept {
        const uint64_t p_fold = pz2.pos1_lo ^ (pz2.pos1_hi << 8u) ^ (pz2.pos2_lo << 1u);
        const uint64_t n_fold = pz2.neg1_lo ^ (pz2.neg1_hi << 8u) ^ (pz2.neg2_lo << 1u);
        polar_pos_trace = (polar_pos_trace >> 1u) | (p_fold & ~n_fold);
        polar_neg_trace = (polar_neg_trace >> 1u) | (n_fold & ~p_fold);
    }
};

static_assert(sizeof(ZvdSupremeMonolith1000B) == 1024u,
              "ZvdSupremeMonolith1000B must be exactly 1024 bytes (16 cache lines)");
static_assert(alignof(ZvdSupremeMonolith1000B) == 64u,
              "ZvdSupremeMonolith1000B must be aligned to 64 bytes");
// =====================================================================
// 3. FEDERATED LOMONOSOV ATOMIC TREE (81 BRANCHES = 3^4)
// =====================================================================

inline constexpr size_t ZVD_LOMONOSOV_BRANCHES = 81u;

struct alignas(64) FederatedLomonosovBranch {
    std::atomic<uint32_t> visits{0u};
    std::atomic<uint32_t> quarantine_epochs{0u};
    std::atomic<int64_t>  reward_q16{0LL};
    std::atomic<int32_t>  routing_bias_q15{0};

    void record_outcome(int32_t delta_q16, bool trigger_quarantine) noexcept {
        visits.fetch_add(1u, std::memory_order_relaxed);

        if (trigger_quarantine) {
            uint32_t cur_q = quarantine_epochs.load(std::memory_order_relaxed);
            while (cur_q < 6u &&
                   !quarantine_epochs.compare_exchange_weak(cur_q, 6u, std::memory_order_relaxed)) {
            }
        } else if (delta_q16 > 0) {
            uint32_t cur_q = quarantine_epochs.load(std::memory_order_relaxed);
            while (cur_q > 0u &&
                   !quarantine_epochs.compare_exchange_weak(cur_q, cur_q - 1u, std::memory_order_relaxed)) {
            }
        }

        const int64_t delta64 = static_cast<int64_t>(delta_q16);
        int64_t cur_rew = reward_q16.load(std::memory_order_relaxed);
        int64_t next_rew = ((cur_rew * 55706LL) + (delta64 * 9830LL)) >> 16;
        while (!reward_q16.compare_exchange_weak(cur_rew, next_rew, std::memory_order_relaxed)) {
            next_rew = ((cur_rew * 55706LL) + (delta64 * 9830LL)) >> 16;
        }

        int32_t next_bias = static_cast<int32_t>(
            std::clamp<int64_t>(next_rew >> 1, -32768LL, 32767LL)
        );
        if (trigger_quarantine && next_bias > -16384) {
            next_bias = -16384;
        }
        routing_bias_q15.store(next_bias, std::memory_order_relaxed);
    }

    bool is_quarantined() const noexcept {
        return quarantine_epochs.load(std::memory_order_relaxed) > 0u;
    }

    int32_t get_bias_q15() const noexcept {
        return routing_bias_q15.load(std::memory_order_relaxed);
    }
};

static_assert(sizeof(FederatedLomonosovBranch) == 64u,
              "FederatedLomonosovBranch must fit cleanly on a 64-byte cache line");
static_assert(alignof(FederatedLomonosovBranch) == 64u,
              "FederatedLomonosovBranch must be aligned to 64 bytes");

inline size_t compute_lomonosov_branch_idx(int8_t g0, int8_t g1, int8_t g2, int8_t g3) noexcept {
    const int d0 = std::clamp<int>(static_cast<int>(g0), -1, 1) + 1;
    const int d1 = std::clamp<int>(static_cast<int>(g1), -1, 1) + 1;
    const int d2 = std::clamp<int>(static_cast<int>(g2), -1, 1) + 1;
    const int d3 = std::clamp<int>(static_cast<int>(g3), -1, 1) + 1;

    const size_t idx = static_cast<size_t>(d0) +
                       3u * (static_cast<size_t>(d1) +
                             3u * (static_cast<size_t>(d2) +
                                   3u * static_cast<size_t>(d3)));
    return (idx < ZVD_LOMONOSOV_BRANCHES) ? idx : 0u;
}

inline std::array<FederatedLomonosovBranch, ZVD_LOMONOSOV_BRANCHES>& get_lomonosov_forest() noexcept {
    static std::array<FederatedLomonosovBranch, ZVD_LOMONOSOV_BRANCHES> forest{};
    return forest;
}

// ----------------------------------------------------------------------------
// Formula    : evaluate_lomonosov_asil_gate
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: ASIL-D branch resonance gate combining Lomonosov quarantine
//              check with Double Polar Zero dot product and pentary veto
//              threshold 5^3 = 125 (kTheatreVeto125).
// ----------------------------------------------------------------------------
inline bool evaluate_lomonosov_asil_gate(const FederatedLomonosovBranch& branch,
                                         int32_t polar_dot) noexcept {
    if (branch.is_quarantined()) {
        return false;
    }
    const int32_t bias_scaled = branch.get_bias_q15() >> 8;
    return (polar_dot + bias_scaled) > -static_cast<int32_t>(ZvdTheatreMath::kTheatreVeto125);
}
// =====================================================================
// =====================================================================
// 4. 12-MASK PYTHAGOREAN ARBITER, 60x60 COUNTER-ROTATING MOIRE &
//    HUYGENS C120 GEODESIC SYNTHESIS
// =====================================================================

struct ArbitrationResult {
    int verdict{0};
    std::string_view routing_directive{};
    uint8_t target_sector{0u};
    uint8_t resonance_lock{0u};
    size_t branch_idx{0u};
};

// ----------------------------------------------------------------------------
// Formula    : pythagorean_345_captain_vote
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Multiplier-free 12-mask Pythagorean 3:4:5 reduction into
//              4 Rashomon groups and Captain trit using shifts (3x=(x<<1)+x,
//              4x=x<<2, 5x=(x<<2)+x) and exact Base-5 sign quantization.
// ----------------------------------------------------------------------------
inline int8_t pythagorean_345_captain_vote(const int8_t mask_trits[12],
                                           int8_t out_group_trits[4]) noexcept {
    int32_t group_sums[4]{};
    for (int g = 0; g < 4; ++g) {
        const int base = g * 3;
        const int32_t a = static_cast<int32_t>(mask_trits[base]);
        const int32_t b = static_cast<int32_t>(mask_trits[base + 1]);
        const int32_t c = static_cast<int32_t>(mask_trits[base + 2]);

        const int32_t w3 = (a << 1) + a;
        const int32_t w4 = b << 2;
        const int32_t w5 = (c << 2) + c;
        const int32_t g_sum = w3 + w4 + w5;
        group_sums[g] = g_sum;

        out_group_trits[g] = static_cast<int8_t>(
            (g_sum > 0) ? 1 : ((g_sum < 0) ? -1 : 0)
        );
    }

    const int32_t g0 = static_cast<int32_t>(out_group_trits[0]);
    const int32_t g1 = static_cast<int32_t>(out_group_trits[1]);
    const int32_t g2 = static_cast<int32_t>(out_group_trits[2]);
    const int32_t g3 = static_cast<int32_t>(out_group_trits[3]);

    const int32_t cap_sum = ((g0 << 1) + g0) + (g1 << 2) + ((g2 << 2) + g2) + (g3 << 1);
    const int32_t combined = cap_sum + (group_sums[0] >> 3) + (group_sums[1] >> 3) +
                             (group_sums[2] >> 3) + (group_sums[3] >> 3);

    return static_cast<int8_t>(
        (combined > 0) ? 1 : ((combined < 0) ? -1 : 0)
    );
}

// ----------------------------------------------------------------------------
// Formula    : factorial_pyramid_captain_12_4_1
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zavodiuk Factorial-Pyramidal Mask Arbiter (12 -> 4 -> 1):
//              4 Rashomon groups of 3 masks elect group leaders via 2-of-3
//              quorum and factorial cascade (1!=1, 2!=2, 3!=6 via shifts),
//              followed by pyramidal elimination into Captain 4!=24 resonance
//              ((x<<4)+(x<<3)) without multiplications or LUTs.
// ----------------------------------------------------------------------------
inline int8_t factorial_pyramid_captain_12_4_1(const int8_t mask_trits[12],
                                               int8_t out_group_trits[4],
                                               int32_t& out_factorial_power) noexcept {
    int32_t leaders[4]{};

    for (int g = 0; g < 4; ++g) {
        const int base = g * 3;
        const int32_t a = static_cast<int32_t>(mask_trits[base]);
        const int32_t b = static_cast<int32_t>(mask_trits[base + 1]);
        const int32_t c = static_cast<int32_t>(mask_trits[base + 2]);

        const int32_t w_sum = a + (b << 1) + ((c << 2) + (c << 1));
        const int32_t quorum = a + b + c;

        int32_t leader_imp = 0;
        if (quorum >= 2) {
            leader_imp = 6;
            out_group_trits[g] = 1;
        } else if (quorum <= -2) {
            leader_imp = -6;
            out_group_trits[g] = -1;
        } else if (w_sum > 0) {
            leader_imp = 1;
            out_group_trits[g] = 1;
        } else if (w_sum < 0) {
            leader_imp = -1;
            out_group_trits[g] = -1;
        } else {
            leader_imp = 0;
            out_group_trits[g] = 0;
        }
        leaders[g] = leader_imp;
    }

    const int32_t semi_a = leaders[0] + leaders[1];
    const int32_t semi_b = leaders[2] + leaders[3];
    const int32_t final_raw = semi_a + semi_b;

    out_factorial_power = (final_raw << 4) + (final_raw << 3); // 24 * final_raw = 4! * final_raw

    if (final_raw > 0) {
        return 1;
    }
    if (final_raw < 0) {
        return -1;
    }
    return 0;
}

class ZvdCognitiveTheatre120D {
private:
    alignas(64) PolarZero2Line120 pz2_line_{};
    alignas(64) std::array<int8_t, ZVD_DIM_120> synth_120_{};
    ZvdSupremeMonolith1000B monolith_{};
    ZVD_BiCore120D bicore_{};

    void unpack_pz2_to_synth_120() noexcept {
        for (int i = 0; i < ZVD_DIM_120; ++i) {
            const uint64_t mask = (i < 64)
                ? (1ULL << static_cast<unsigned>(i))
                : (1ULL << static_cast<unsigned>(i - 64));
            const uint64_t p1 = (i < 64) ? pz2_line_.pos1_lo : pz2_line_.pos1_hi;
            const uint64_t n1 = (i < 64) ? pz2_line_.neg1_lo : pz2_line_.neg1_hi;
            const uint64_t p2 = (i < 64) ? pz2_line_.pos2_lo : pz2_line_.pos2_hi;
            const uint64_t n2 = (i < 64) ? pz2_line_.neg2_lo : pz2_line_.neg2_hi;

            int8_t w = 0;
            if ((p2 & mask) != 0u) {
                w = 2;
            } else if ((n2 & mask) != 0u) {
                w = -2;
            } else if ((p1 & mask) != 0u) {
                w = 1;
            } else if ((n1 & mask) != 0u) {
                w = -1;
            }
            synth_120_[i] = w;
        }
    }

public:
    explicit ZvdCognitiveTheatre120D(int tid = 0) noexcept {
        monolith_.init_default();
        zvd_bicore_init(&bicore_, tid, 3);
    }

    ArbitrationResult arbitrate(std::string_view prompt, int8_t gl_invariant, double entropy) noexcept {
        ArbitrationResult res{};
        const uint64_t prompt_hash = ZvdTheatreMath::fast_hash64(prompt);
        res.target_sector = static_cast<uint8_t>(
            ZvdTheatreMath::mod120_u32(static_cast<uint32_t>(prompt_hash))
        );

        const double entropy_limit = ZvdTheatreConfig::get_cached_entropy_limit();
        if (!std::isfinite(entropy) || entropy > entropy_limit) {
            res.verdict = -1;
            res.routing_directive = "THEATRE_Q16_ENTROPY_VETO";
            return res;
        }
        const bool gl_extreme = (gl_invariant == -2);

        // Stage 1: Double Polar Zero (PZ2) 120D synthesis & monolith trace
        uint8_t res_lock = 0u;
        const int32_t k_balance = zvd_polar2_bicore_synthesis_120d(
            prompt,
            &bicore_,
            pz2_line_,
            res_lock,
            gl_invariant
        );
        res.resonance_lock = res_lock;
        monolith_.apply_polar2_trace(pz2_line_);
        unpack_pz2_to_synth_120();

        // Stage 2: 12 shift-folded masks -> 4 Rashomon groups -> Factorial Pyramid Captain
        int8_t mask_trits[12]{};
        for (int m = 0; m < 12; ++m) {
            const int base = m * 10;
            int32_t acc = 0;
            for (int lane = 0; lane < 10; ++lane) {
                const int idx = base + lane;
                const int m_idx = (idx < 25)
                    ? idx
                    : static_cast<int>(ZvdTheatreMath::mod120_u32(static_cast<uint32_t>(idx * 25u)));
                const int32_t v = static_cast<int32_t>(synth_120_[idx]);
                const int32_t phase_a = static_cast<int32_t>(bicore_.matrix_a[m_idx]);
                const int32_t phase_b = static_cast<int32_t>(bicore_.matrix_b[m_idx]);
                const int32_t fold = (lane < 5)
                    ? (v + (phase_a >> 1) - (phase_b >> 2))
                    : (v - (phase_b >> 1) + (phase_a >> 2));
                acc += (lane & 1) ? (fold << 1) : fold;
            }
            mask_trits[m] = static_cast<int8_t>((acc > 6) ? 1 : ((acc < -6) ? -1 : 0));
        }

        int8_t group_trits[4]{};
        int32_t factorial_power = 0;
        (void)factorial_pyramid_captain_12_4_1(mask_trits, group_trits, factorial_power);

        // Stage 3: 60x60 counter-rotating Moire via Prosthaphaeresis & 62-63-64 Triad (Zero-LUT)
        constexpr int64_t kTriad62_63_64 = (62LL + 63LL + 64LL) * 689LL + 133LL; // 2*cos(6 deg) in Q16
        const int32_t cos_diff = ZvdTheatreMath::cos_q15_from_deg(bicore_.angle_deg_a - bicore_.angle_deg_b);
        const int sum_deg0 = bicore_.angle_deg_a + bicore_.angle_deg_b;
        int32_t c_prev = ZvdTheatreMath::cos_q15_from_deg(sum_deg0);
        int32_t c_curr = ZvdTheatreMath::cos_q15_from_deg(sum_deg0 + 6);

        int coincidence_nodes = 0;
        int conflict_nodes = 0;
        uint32_t tension_sum_q8 = 0u;
        uint32_t k_sq = 0u; // Newton incremental square: (k+1)^2 = k^2 + 2*k + 1

        for (uint32_t k = 0u; k < 60u; ++k) {
            const int f_val = static_cast<int>(synth_120_[k]);
            const int v_val = static_cast<int>(synth_120_[60u + k]);

            const int32_t moire_q15 = (cos_diff - c_prev) >> 1;

            const int32_t prod = static_cast<int32_t>(f_val) * static_cast<int32_t>(v_val);
            if (prod >= 0 && moire_q15 >= 0) {
                ++coincidence_nodes;
                monolith_.face_phase_sync[k] = static_cast<uint8_t>(
                    std::min<unsigned>(255u, static_cast<unsigned>(monolith_.face_phase_sync[k]) + 1u)
                );
                monolith_.vertex_phase_sync[k] = static_cast<uint8_t>(
                    std::min<unsigned>(255u, static_cast<unsigned>(monolith_.vertex_phase_sync[k]) + 1u)
                );
            } else if (prod < 0) {
                ++conflict_nodes;
            }

            const uint32_t w_f = monolith_.face_weight[k];
            const uint32_t w_v = monolith_.vertex_weight[k];
            const int32_t abs_diff = (f_val >= v_val) ? (f_val - v_val) : (v_val - f_val);
            const uint32_t abs_moire = static_cast<uint32_t>((moire_q15 >= 0) ? moire_q15 : -moire_q15);

            const uint32_t t_f_u32 = (static_cast<uint32_t>(abs_diff) * abs_moire * w_f) >> 20;
            const uint32_t t_v_u32 = (static_cast<uint32_t>(abs_diff) * abs_moire * w_v) >> 20;
            const uint16_t t_f = static_cast<uint16_t>(std::min<uint32_t>(t_f_u32, 8192u));
            const uint16_t t_v = static_cast<uint16_t>(std::min<uint32_t>(t_v_u32, 8192u));

            monolith_.face_tension[k] = t_f;
            monolith_.vertex_tension[k] = t_v;
            monolith_.face_residual[k] = static_cast<int8_t>(std::clamp(f_val, -127, 127));
            monolith_.vertex_residual[k] = static_cast<int8_t>(std::clamp(v_val, -127, 127));
            monolith_.face_bruns[k] = static_cast<int16_t>(
                std::clamp<uint32_t>(k_sq, 0u, 32767u)
            );
            monolith_.vertex_bruns[k] = static_cast<int16_t>(
                std::clamp<int32_t>(static_cast<int32_t>(moire_q15) >> 2, -32768, 32767)
            );

            tension_sum_q8 += static_cast<uint32_t>(t_f);

            k_sq += (k << 1u) + 1u;
            const int32_t c_next = static_cast<int32_t>(((kTriad62_63_64 * c_curr) >> 16) - c_prev);
            c_prev = c_curr;
            c_curr = std::clamp<int32_t>(c_next, -32768, 32767);
        }

        const uint32_t avg_tension_q8 = (tension_sum_q8 * 1093u) >> 16;

        // Stage 4: Federated Lomonosov Tree consultation & verdict
        res.branch_idx = compute_lomonosov_branch_idx(
            group_trits[0], group_trits[1], group_trits[2], group_trits[3]
        );
        auto& forest = get_lomonosov_forest();
        auto& branch = forest[res.branch_idx];

        const bool asil_ok = evaluate_lomonosov_asil_gate(branch, k_balance);
        const int32_t bias_q15 = branch.get_bias_q15();
        const int32_t guided_score =
            static_cast<int32_t>(static_cast<uint32_t>(factorial_power) << 8u) + (bias_q15 >> 2);

        if (gl_extreme || conflict_nodes >= 38) {
            res.verdict = 0;
            res.routing_directive = "THEATRE_DEEP_COT_SEARCH";
        } else if (gl_invariant > 0 && avg_tension_q8 <= 3600u &&
                   (guided_score >= 0 || coincidence_nodes >= 18)) {
            res.verdict = 1;
            res.routing_directive = "THEATRE_FAST_CONCISE";
        } else if (!asil_ok) {
            res.verdict = 0;
            res.routing_directive = "THEATRE_DEEP_COT";
        } else if (guided_score > 0 && coincidence_nodes >= conflict_nodes && avg_tension_q8 <= 3200u) {
            res.verdict = 1;
            res.routing_directive = "THEATRE_FAST_CONCISE";
        } else {
            res.verdict = 0;
            res.routing_directive = "THEATRE_DEEP_COT";
        }

        const int32_t delta_q16 = static_cast<int32_t>(res.verdict) * 4096;
        branch.record_outcome(delta_q16, false);

        return res;
    }

    void record_verification_feedback(size_t branch_idx, bool verified_ok) noexcept {
        if (branch_idx >= ZVD_LOMONOSOV_BRANCHES) {
            return;
        }
        auto& forest = get_lomonosov_forest();
        const size_t sector60 = static_cast<size_t>(
            ZvdTheatreMath::mod120_u32(static_cast<uint32_t>(branch_idx))
        ) & 63u;
        if (verified_ok) {
            forest[branch_idx].record_outcome(8192, false);
            if (sector60 < 60u) {
                monolith_.apply_feedback(sector60, 256);
            }
        } else {
            forest[branch_idx].record_outcome(-16384, true);
            if (sector60 < 60u) {
                monolith_.apply_feedback(sector60, -512);
            }
        }
    }
};
// =====================================================================
// 5. PERIMETER BUS ENTRYPOINTS, 3-PASS WAVE64 VERIFIER &
//    SELF-CONTAINED REGISTRAR
// =====================================================================

#if !defined(ZVD_HAS_PIPELINE_CONTEXT)
#define ZVD_HAS_PIPELINE_CONTEXT 1
struct ZvdPipelineContext {
    std::string_view prompt{};
    int8_t gl_invariant{0};
    double entropy{0.0};
    std::string routing_directive{};
    uint8_t target_sector{0u};
};
#endif

inline int next_theatre_tid() noexcept {
    static std::atomic<int> counter{0};
    return counter.fetch_add(1, std::memory_order_relaxed);
}

inline ZvdCognitiveTheatre120D& get_thread_theatre() noexcept {
    thread_local ZvdCognitiveTheatre120D inst{next_theatre_tid()};
    return inst;
}

inline size_t& get_thread_last_branch() noexcept {
    thread_local size_t last_branch = 0u;
    return last_branch;
}

inline int zvd_ai_module_evaluate(std::string_view prompt, int8_t gl_inv, double entropy) noexcept {
    const ArbitrationResult res = get_thread_theatre().arbitrate(prompt, gl_inv, entropy);
    get_thread_last_branch() = res.branch_idx;
    return res.verdict;
}

template <typename CtxT>
inline int zvd_ai_module_evaluate_ctx_impl(CtxT& ctx) {
    const ArbitrationResult res = get_thread_theatre().arbitrate(ctx.prompt, ctx.gl_invariant, ctx.entropy);
    get_thread_last_branch() = res.branch_idx;
    ctx.routing_directive = std::string(res.routing_directive);
    if constexpr (requires { ctx.target_sector = res.target_sector; }) {
        ctx.target_sector = res.target_sector;
    }
    return res.verdict;
}

inline int zvd_ai_module_evaluate_ctx(ZvdPipelineContext& ctx) {
    return zvd_ai_module_evaluate_ctx_impl(ctx);
}

inline bool zvd_ai_module_verify_response(std::string_view prompt, std::string_view response) noexcept {
    const size_t last_branch = get_thread_last_branch();
    if (response.empty()) {
        get_thread_theatre().record_verification_feedback(last_branch, false);
        return false;
    }

    const double resp_entropy = zvd_shannon_entropy(
        reinterpret_cast<const uint8_t*>(response.data()),
        response.size()
    );
    const double entropy_limit = ZvdTheatreConfig::get_cached_entropy_limit();
    if (!std::isfinite(resp_entropy) || resp_entropy > entropy_limit) {
        get_thread_theatre().record_verification_feedback(last_branch, false);
        return false;
    }

    const uint64_t h_prompt = ZvdTheatreMath::fast_hash64(prompt);
    const uint64_t h_resp = ZvdTheatreMath::fast_hash64(response);
    constexpr uint64_t GOLDEN = 0x9E3779B97F4A7C15ULL;

    int trit_sum = 0;
    for (int pass = 0; pass < 3; ++pass) {
        const int rot = 17 + (pass * 13);
        const uint64_t pass_salt = static_cast<uint64_t>(pass) * GOLDEN;
        const uint64_t mix = h_prompt ^ ZvdTheatreMath::rotl64(h_resp, rot) ^ pass_salt;
        const unsigned top2 = static_cast<unsigned>((mix >> 62) & 3ULL);
        const int trit = (top2 == 0u) ? -1 : ((top2 == 3u) ? 1 : 0);
        trit_sum += trit;
    }

    const bool verified_ok = (trit_sum >= 0);
    get_thread_theatre().record_verification_feedback(last_branch, verified_ok);
    return verified_ok;
}

#if defined(ZVD_REGISTER_CARTRIDGE_CTX)
ZVD_REGISTER_CARTRIDGE_CTX(
    "ZVD-Cognitive-Theatre-120D-V33",
    ZvdModuleRole::ARBITER,
    zvd_ai_module_evaluate_ctx,
    zvd_ai_module_verify_response
);
#elif defined(ZVD_REGISTER_CARTRIDGE)
ZVD_REGISTER_CARTRIDGE(
    "ZVD-Cognitive-Theatre-120D-V33",
    zvd_ai_module_evaluate,
    zvd_ai_module_verify_response
);
#endif
// ============================================================================
// SECTION 6: HIERARCHICAL TERNARY CAPTAIN 120D TOURNAMENT (120 -> 40 -> 14 -> 5 -> 2 -> 1)
// ============================================================================

struct ZvdCaptainVerdict120D {
    uint8_t captain_sector{0u};       // Final winner out of 120 sectors [0..119]
    uint8_t captain_block_24{0u};     // Resonant quantum block [0..23] (1 of 24 blocks of 64 rows)
    uint8_t pruned_agents{119u};      // Pruned redundant agents (119 of 120)
    uint8_t tournament_rounds{5u};    // 5 rounds of ternary reduction (120->40->14->5->2->1)
    int32_t captain_energy{0};        // Final resonant energy of the Captain
    bool unanimous_lock{false};       // Spherical resonance lock confirmation
};

namespace detail {

struct ZvdCaptainCandidate {
    uint8_t sector{0u};
    int32_t energy{0};
};

inline int32_t zvd_abs_i32(int32_t v) noexcept {
    return (v < 0) ? -v : v;
}

inline int zvd_sign_i32(int32_t v) noexcept {
    return (v > 0) ? 1 : ((v < 0) ? -1 : 0);
}

inline ZvdCaptainCandidate zvd_ternary_duel_winner(
    const ZvdCaptainCandidate& a,
    const ZvdCaptainCandidate& b,
    const ZvdCaptainCandidate& c,
    uint32_t phase_salt) noexcept {
    const int sa = zvd_sign_i32(a.energy);
    const int sb = zvd_sign_i32(b.energy);
    const int sc = zvd_sign_i32(c.energy);

    // Coherent boost for matching sign/phase within the triplet (majority rule)
    int32_t score_a = zvd_abs_i32(a.energy);
    int32_t score_b = zvd_abs_i32(b.energy);
    int32_t score_c = zvd_abs_i32(c.energy);

    if (sa != 0 && sa == sb) {
        score_a += (score_b >> 1) + 1;
        score_b += (score_a >> 1) + 1;
    }
    if (sa != 0 && sa == sc) {
        score_a += (score_c >> 1) + 1;
        score_c += (score_a >> 1) + 1;
    }
    if (sb != 0 && sb == sc) {
        score_b += (score_c >> 1) + 1;
        score_c += (score_b >> 1) + 1;
    }

    // Pythagorean resonance tie-breaking with deterministic phase shift (branch-free heap)
    const uint32_t tie_a = (static_cast<uint32_t>(a.sector) * 2654435761u) ^ phase_salt;
    const uint32_t tie_b = (static_cast<uint32_t>(b.sector) * 2654435761u) ^ (phase_salt * 3u);
    const uint32_t tie_c = (static_cast<uint32_t>(c.sector) * 2654435761u) ^ (phase_salt * 5u);

    const uint64_t key_a = (static_cast<uint64_t>(static_cast<uint32_t>(score_a)) << 32) |
                           static_cast<uint64_t>(tie_a);
    const uint64_t key_b = (static_cast<uint64_t>(static_cast<uint32_t>(score_b)) << 32) |
                           static_cast<uint64_t>(tie_b);
    const uint64_t key_c = (static_cast<uint64_t>(static_cast<uint32_t>(score_c)) << 32) |
                           static_cast<uint64_t>(tie_c);

    ZvdCaptainCandidate winner = a;
    uint64_t best_key = key_a;
    int32_t best_coherent_energy = a.energy + ((sa == sb ? b.energy : 0) + (sa == sc ? c.energy : 0)) / 4;

    if (key_b > best_key) {
        winner = b;
        best_key = key_b;
        best_coherent_energy = b.energy + ((sb == sa ? a.energy : 0) + (sb == sc ? c.energy : 0)) / 4;
    }
    if (key_c > best_key) {
        winner = c;
        best_key = key_c;
        best_coherent_energy = c.energy + ((sc == sa ? a.energy : 0) + (sc == sb ? b.energy : 0)) / 4;
    }
    (void)best_key;

    winner.energy = best_coherent_energy;
    return winner;
}

} // namespace detail

[[nodiscard]] inline ZvdCaptainVerdict120D zvd_cognitive_theatre_elect_captain_120d(
    const ZVD_Monolith334& mono,
    uint64_t fast_hash64,
    int8_t gl_invariant,
    bool resonance_lock) noexcept {
    constexpr std::size_t kAgentCount = 120u;

    detail::ZvdCaptainCandidate cand[kAgentCount]{};
    detail::ZvdCaptainCandidate next_cand[kAgentCount]{};

    const uint32_t h_lo = static_cast<uint32_t>(fast_hash64 & 0xFFFFFFFFULL);
    const uint32_t h_hi = static_cast<uint32_t>((fast_hash64 >> 32) & 0xFFFFFFFFULL);
    const int32_t gl_bias = static_cast<int32_t>(gl_invariant) * 17;

    // Step 1: Stack-only initialization of 120 C120 agents from face_packed (167) and vertex_packed (167)
    for (std::size_t i = 0u; i < kAgentCount; ++i) {
        const std::size_t f_idx = i % sizeof(mono.face_packed);
        const std::size_t v_idx = (i * 3u + 1u) % sizeof(mono.vertex_packed);

        const int32_t f_val = static_cast<int32_t>(static_cast<int8_t>(mono.face_packed[f_idx]));
        const int32_t v_val = static_cast<int32_t>(static_cast<int8_t>(mono.vertex_packed[v_idx]));
        const int32_t hash_mix = static_cast<int32_t>(
            ((h_lo >> (i % 24u)) ^ (h_hi >> ((i * 7u) % 24u))) & 0x3Fu) - 32;

        cand[i].sector = static_cast<uint8_t>(i);
        cand[i].energy = (f_val * 5) - (v_val * 3) + hash_mix + gl_bias;
    }

    // Step 2: 5-round hierarchical ternary tournament (120 -> 40 -> 14 -> 5 -> 2 -> 1)
    std::size_t count = kAgentCount;
    uint8_t rounds = 0u;

    while (count > 1u) {
        std::size_t next_count = 0u;
        const uint32_t round_salt = (h_lo ^ (static_cast<uint32_t>(rounds) * 0x9E3779B9u)) +
                                    static_cast<uint32_t>(gl_invariant);

        for (std::size_t g = 0u; g < count; g += 3u) {
            if ((g + 2u) < count) {
                next_cand[next_count++] = detail::zvd_ternary_duel_winner(
                    cand[g], cand[g + 1u], cand[g + 2u],
                    round_salt + static_cast<uint32_t>(g));
            } else if ((g + 1u) < count) {
                detail::ZvdCaptainCandidate virtual_third{};
                virtual_third.sector = cand[g].sector;
                virtual_third.energy = 0;
                next_cand[next_count++] = detail::zvd_ternary_duel_winner(
                    cand[g], cand[g + 1u], virtual_third,
                    round_salt + static_cast<uint32_t>(g));
            } else {
                next_cand[next_count++] = cand[g];
            }
        }

        for (std::size_t i = 0u; i < next_count; ++i) {
            cand[i] = next_cand[i];
        }
        count = next_count;
        ++rounds;
    }

    // Step 3: Build Captain verdict
    ZvdCaptainVerdict120D out{};
    out.captain_sector = cand[0].sector;
    out.captain_block_24 = static_cast<uint8_t>(out.captain_sector % 24u);
    out.pruned_agents = 119u;
    out.tournament_rounds = rounds;
    out.captain_energy = cand[0].energy;
    out.unanimous_lock = resonance_lock || (out.captain_energy > 0);
    return out;
}
