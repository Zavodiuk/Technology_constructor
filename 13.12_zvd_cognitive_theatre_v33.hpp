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

// ----------------------------------------------------------------------------
// Formula    : huygens_sin_q15
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: LUT-free, DIV-free, float-free Q15 sine over [0..359] deg
//              via quadrant symmetry and degree-5 Horner polynomial in int64_t.
// ----------------------------------------------------------------------------
inline int32_t huygens_sin_q15(int deg) noexcept {
    constexpr int64_t kQ15 = 32768LL;
    constexpr int64_t kPiHalfQ16 = 102944LL; // round(pi/2 * 65536)
    constexpr int64_t kInv90Q24 = 186414LL;   // round(2^24 / 90)
    constexpr int64_t kInv120Q16 = 546LL;
    constexpr int64_t kInv6Q16   = 10923LL;
    constexpr int64_t kOneQ16    = 65536LL;

    const int wrapped = wrap_deg_360(deg);
    int q_deg = 0;
    int sign = 1;

    if (wrapped <= 90) {
        q_deg = wrapped;
        sign = 1;
    } else if (wrapped < 180) {
        q_deg = 180 - wrapped;
        sign = 1;
    } else if (wrapped <= 270) {
        q_deg = wrapped - 180;
        sign = -1;
    } else {
        q_deg = 360 - wrapped;
        sign = -1;
    }

    if (q_deg == 0) {
        return 0;
    }
    if (q_deg == 90) {
        return (sign > 0) ? 32767 : -32768;
    }

    const int64_t t_q16 = (static_cast<int64_t>(q_deg) * kInv90Q24) >> 16; // in [0..65536]
    const int64_t x = (t_q16 * kPiHalfQ16) >> 16;                          // x in Q16 radians
    const int64_t x2 = (x * x) >> 16;                                       // x^2 in Q16

    // Horner degree-5 Taylor sine: sin(x) ≈ x * (1 - x^2/6 + x^4/120)
    const int64_t poly_q16 = kOneQ16 - ((x2 * (kInv6Q16 - ((x2 * kInv120Q16) >> 16))) >> 16);
    const int64_t sin_q16 = (x * poly_q16) >> 16;
    const int64_t raw_q15 = (sin_q16 * kQ15) >> 16;

    const int64_t signed_q15 = (sign < 0) ? -raw_q15 : raw_q15;
    if (signed_q15 > 32767LL) {
        return 32767;
    }
    if (signed_q15 < -32768LL) {
        return -32768;
    }
    return static_cast<int32_t>(signed_q15);
}

inline int32_t huygens_cos_q15(int deg) noexcept {
    return huygens_sin_q15(90 - deg);
}

inline int32_t huygens_sector_sin_q15(uint32_t sector) noexcept {
    const uint32_t s120 = mod120_u32(sector);
    const int deg = static_cast<int>((s120 << 1) + s120); // 3 * sector
    return huygens_sin_q15(deg);
}

inline int32_t huygens_interference_q15(int deg_a, int deg_b) noexcept {
    return huygens_cos_q15(deg_a - deg_b);
}

} // namespace ZvdTheatreMath

inline constexpr int ZVD_DIM_120 = 120;
// ==========
// ============================================================================
// SECTION 1.2: PENTARY POLAR-ZERO (+/-0, +/-00, 0) & PYTHAGOREAN 3:4:5 GATE
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

#include <algorithm>
#include <bit>
#include <cstring>

inline constexpr uint8_t  kResonanceVacuum62 = 62u;   // 0x3E: neutral triplet (0,0,0) in Base-5
inline constexpr uint8_t  kResonanceMask63   = 63u;   // 2^6 - 1: Z_64 shift ring
inline constexpr uint8_t  kPentaryVetoCode   = 125u;  // 5^3: ASIL-D veto threshold
inline constexpr uint32_t kPowerLawCube27    = 27u;   // 3^3 = 27
inline constexpr uint64_t kTheatreMask120Hi  = 0x00FFFFFFFFFFFFFFULL;
[[nodiscard]] constexpr uint32_t popcnt120(uint64_t hi, uint64_t lo) noexcept {
    return static_cast<uint32_t>(std::popcount(hi & kTheatreMask120Hi) + std::popcount(lo));
}
// ----------------------------------------------------------------------------
// Formula / Structure : quad_to_weight_lgz4
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Lukasiewicz-Godel-Zavodiuk LGZ-4 Zero-LUT projection
//                       w(q) = q - 2 + (q >> 1) in {-2, -1, +1, +2}.
// ----------------------------------------------------------------------------
[[nodiscard]] constexpr int8_t quad_to_weight_lgz4(uint8_t q) noexcept {
    const uint8_t q2 = q & 0x03u;
    return static_cast<int8_t>(static_cast<int>(q2) - 2 + static_cast<int>(q2 >> 1u));
}

// ----------------------------------------------------------------------------
// Formula / Structure : PolarZero2Line120
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : 120-lane pentary Double Polar Zero (--0 / -0 / 0 /
//                       +0 / ++0) contour with 56-bit masked hi words,
//                       active_count, energy_345, and Kirchhoff balance.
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
    uint16_t active_count{0u};
    uint16_t energy_345{0u};

    void clear() noexcept {
        pos1_lo = pos1_hi = 0u;
        neg1_lo = neg1_hi = 0u;
        pos2_lo = pos2_hi = 0u;
        neg2_lo = neg2_hi = 0u;
        active_count = 0u;
        energy_345 = 0u;
    }

    int32_t kirchhoff_balance() const noexcept {
        const uint64_t p1_hi_m = pos1_hi & kTheatreMask120Hi;
        const uint64_t n1_hi_m = neg1_hi & kTheatreMask120Hi;
        const uint64_t p2_hi_m = pos2_hi & kTheatreMask120Hi;
        const uint64_t n2_hi_m = neg2_hi & kTheatreMask120Hi;

        const int32_t b1 = static_cast<int32_t>(std::popcount(pos1_lo) + std::popcount(p1_hi_m)) -
                           static_cast<int32_t>(std::popcount(neg1_lo) + std::popcount(n1_hi_m));
        const int32_t b2 = static_cast<int32_t>(std::popcount(pos2_lo) + std::popcount(p2_hi_m)) -
                           static_cast<int32_t>(std::popcount(neg2_lo) + std::popcount(n2_hi_m));
        return b1 + (b2 << 1);
    }
};

// ----------------------------------------------------------------------------
// Formula / Structure : ZvdKirchhoffNodeStats
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Kirchhoff balance, 3^3 = 27 vacuum triplet count,
//                       120-lane active/polar2 statistics, energy_345, and
//                       Zero-DIV ASIL-D veto predicate.
// ----------------------------------------------------------------------------
struct ZvdKirchhoffNodeStats {
    int32_t k_balance{0};
    uint32_t vacuum_triplets{0u}; // out of 40 triplets (cube_code == 13u before zeroing)
    uint32_t active_lanes{0u};    // out of 120 lanes (masked hi words)
    uint32_t polar2_energy{0u};   // popcount(pos2) + popcount(neg2) (masked hi words)
    uint16_t energy_345{0u};      // Pythagorean 3:4:5 energy: 9 * E_phase + 16 * E_amp

    bool is_noise_vacuum() const noexcept {
        if (active_lanes < 4u || vacuum_triplets >= 36u) {
            return true;
        }
        return (active_lanes >= 96u) && (energy_345 < static_cast<uint16_t>(kPentaryVetoCode));
    }
};

// ----------------------------------------------------------------------------
// Formula / Structure : compute_pythagorean_345_energy
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Egyptian Pythagorean cascade 3:4:5 energy
//                       E_{3:4:5} = 9 * E_phase + 16 * E_amp over a toroidal
//                       120-bit ring with Zero-DIV unsigned balance.
// ----------------------------------------------------------------------------
[[nodiscard]] inline uint16_t compute_pythagorean_345_energy(const PolarZero2Line120& pz2) noexcept {
    const uint64_t p1_lo = pz2.pos1_lo;
    const uint64_t p1_hi = pz2.pos1_hi & kTheatreMask120Hi;
    const uint64_t n1_lo = pz2.neg1_lo;
    const uint64_t n1_hi = pz2.neg1_hi & kTheatreMask120Hi;
    const uint64_t p2_lo = pz2.pos2_lo;
    const uint64_t p2_hi = pz2.pos2_hi & kTheatreMask120Hi;
    const uint64_t n2_lo = pz2.neg2_lo;
    const uint64_t n2_hi = pz2.neg2_hi & kTheatreMask120Hi;

    const uint64_t p1_shift_lo = (p1_lo >> 1u) | ((p1_hi & 1ULL) << 63u);
    const uint64_t p1_shift_hi = ((p1_hi >> 1u) | ((p1_lo & 1ULL) << 55u)) & kTheatreMask120Hi;

    const uint64_t n1_shift_lo = (n1_lo >> 1u) | ((n1_hi & 1ULL) << 63u);
    const uint64_t n1_shift_hi = ((n1_hi >> 1u) | ((n1_lo & 1ULL) << 55u)) & kTheatreMask120Hi;

    const uint32_t e_phase =
        popcnt120(p1_hi & p1_shift_hi, p1_lo & p1_shift_lo) +
        popcnt120(n1_hi & n1_shift_hi, n1_lo & n1_shift_lo);

    const uint32_t p1 = popcnt120(p1_hi, p1_lo);
    const uint32_t n1 = popcnt120(n1_hi, n1_lo);
    const uint32_t p2 = popcnt120(p2_hi, p2_lo);
    const uint32_t n2 = popcnt120(n2_hi, n2_lo);

    const uint32_t pos_charge = p1 + (p2 << 1u);
    const uint32_t neg_charge = n1 + (n2 << 1u);
    const uint32_t abs_k = (pos_charge >= neg_charge)
        ? (pos_charge - neg_charge)
        : (neg_charge - pos_charge);

    const uint32_t e_amp = (p2 + n2) + abs_k;
    const uint32_t e345 = ((e_phase << 3u) + e_phase) + (e_amp << 4u);
    return static_cast<uint16_t>(e345 > 65535u ? 65535u : e345);
}

// ----------------------------------------------------------------------------
// Formula / Structure : is_noise_vacuum
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : ASIL-D 5^3 = 125 Pythagorean veto gate over
//                       PolarZero2Line120, rejecting degenerate empty
//                       inputs and dense unstructured white-noise chaos.
// ----------------------------------------------------------------------------
[[nodiscard]] inline bool is_noise_vacuum(const PolarZero2Line120& pz2) noexcept {
    if (pz2.active_count < 4u) {
        return true;
    }
    return (pz2.active_count >= 96u) && (pz2.energy_345 < static_cast<uint16_t>(kPentaryVetoCode));
}

// ----------------------------------------------------------------------------
// Formula / Structure : lgz4_unpack_byte_to_4weights
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Unpacks 1 byte (4 x 2-bit quadrants) into 4 LGZ-4
//                       pentary weights without lookup tables.
// ----------------------------------------------------------------------------
inline void lgz4_unpack_byte_to_4weights(uint8_t byte_val, int8_t out_w[4]) noexcept {
    out_w[0] = quad_to_weight_lgz4(byte_val & 0x03u);
    out_w[1] = quad_to_weight_lgz4(static_cast<uint8_t>(byte_val >> 2u));
    out_w[2] = quad_to_weight_lgz4(static_cast<uint8_t>(byte_val >> 4u));
    out_w[3] = quad_to_weight_lgz4(static_cast<uint8_t>(byte_val >> 6u));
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

namespace ZvdTheatreDetail {

inline constexpr uint8_t rotl8(uint8_t x, unsigned n) noexcept {
    const unsigned shift = n & 7u;
    return (shift == 0u) ? x : static_cast<uint8_t>((x << shift) | (x >> (8u - shift)));
}

} // namespace ZvdTheatreDetail

// ----------------------------------------------------------------------------
// Formula / Structure : zvd_polar2_bicore_synthesis_120d
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Zero-DIV, Zero-LUT 30-byte ring folding into 120
//                       LGZ-4 quadrants, Brusentsov 3^3 = 27 vacuum filter,
//                       and toroidal 3:4:5 energy computation.
// ----------------------------------------------------------------------------
inline int32_t zvd_polar2_bicore_synthesis_120d(std::string_view prompt,
                                                  const ZVD_BiCore120D* core,
                                                  PolarZero2Line120& out_pz2,
                                                  uint8_t& out_resonance_lock,
                                                  int8_t gl_invariant,
                                                  ZvdKirchhoffNodeStats& out_stats) noexcept {
    out_pz2.clear();
    out_resonance_lock = 0u;
    out_stats = ZvdKirchhoffNodeStats{};
    if (!core) {
        return 0;
    }

    const auto* bytes = reinterpret_cast<const uint8_t*>(prompt.data());
    const size_t len = prompt.size();
    if (len == 0u) {
        out_stats.vacuum_triplets = 40u;
        return 0;
    }

    uint8_t ring30[30]{};
    for (int i = 0; i < 30; ++i) {
        const uint8_t seed = static_cast<uint8_t>(0x5Au ^ static_cast<uint8_t>(static_cast<unsigned>(i) * 17u));
        ring30[i] = ZvdTheatreDetail::rotl8(seed, static_cast<unsigned>(i) & 7u);
    }

    int r_idx = 0;
    for (size_t pos = 0u; pos < len; ++pos) {
        const uint8_t b = bytes[pos];
        const unsigned rot = static_cast<unsigned>(pos & 7u);
        const uint8_t mix = static_cast<uint8_t>(
            ZvdTheatreDetail::rotl8(ring30[r_idx], 1u) ^
            ZvdTheatreDetail::rotl8(b, rot) ^
            static_cast<uint8_t>(pos & 0x1Fu)
        );
        ring30[r_idx] = mix;
        ++r_idx;
        if (r_idx == 30) {
            r_idx = 0;
        }
    }

    if (len < 30u) {
        for (int i = 1; i < 30; ++i) {
            ring30[i] = static_cast<uint8_t>(ring30[i] ^ ZvdTheatreDetail::rotl8(ring30[i - 1], 3u));
        }
    }

    int8_t lanes[ZVD_DIM_120]{};
    const unsigned phase_rot = static_cast<unsigned>(
        ZvdTheatreMath::wrap_deg_360(core->angle_deg_a ^ core->angle_deg_b) & 7
    );

    int m_tail = 5;

    for (int step = 0; step < 30; ++step) {
        const uint8_t raw_b = ring30[step];
        const uint8_t shifted_b = ZvdTheatreDetail::rotl8(raw_b, phase_rot);

        int8_t w4[4]{};
        lgz4_unpack_byte_to_4weights(shifted_b, w4);

        const int base = step * 4;
        for (int k = 0; k < 4; ++k) {
            const int idx = base + k;
            int m_idx = 0;
            if (idx < 25) {
                m_idx = idx;
            } else if (idx == 25) {
                m_idx = 0;
            } else {
                m_idx = m_tail;
                m_tail += 5;
                if (m_tail >= 25) {
                    m_tail -= 25;
                }
            }

            const int m_sum = static_cast<int>(core->matrix_a[m_idx]) +
                              static_cast<int>(core->matrix_b[m_idx]) +
                              static_cast<int>(gl_invariant);
            const int fused = static_cast<int>(w4[k]) + (m_sum >> 1);
            lanes[idx] = zvd_lukasiewicz_clamp(fused);
        }
    }

    int32_t res_acc = 0;
    uint32_t vacuum_cnt = 0u;
    for (int i = 0; i < ZVD_DIM_120; i += 3) {
        const int t0 = (lanes[i]     > 0) ? 1 : ((lanes[i]     < 0) ? -1 : 0);
        const int t1 = (lanes[i + 1] > 0) ? 1 : ((lanes[i + 1] < 0) ? -1 : 0);
        const int t2 = (lanes[i + 2] > 0) ? 1 : ((lanes[i + 2] < 0) ? -1 : 0);

        const unsigned cube_code = static_cast<unsigned>(((t0 + 1) * 3 + (t1 + 1)) * 3 + (t2 + 1));
        const bool is_center_vacuum = (cube_code == 13u);
        if (is_center_vacuum) {
            ++vacuum_cnt;
        }

        for (int k = 0; k < 3; ++k) {
            const int idx = i + k;
            const int8_t w = is_center_vacuum ? int8_t{0} : lanes[idx];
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

    out_pz2.pos1_hi &= kTheatreMask120Hi;
    out_pz2.neg1_hi &= kTheatreMask120Hi;
    out_pz2.pos2_hi &= kTheatreMask120Hi;
    out_pz2.neg2_hi &= kTheatreMask120Hi;

    const uint32_t active_total =
        popcnt120(out_pz2.pos1_hi, out_pz2.pos1_lo) +
        popcnt120(out_pz2.neg1_hi, out_pz2.neg1_lo) +
        popcnt120(out_pz2.pos2_hi, out_pz2.pos2_lo) +
        popcnt120(out_pz2.neg2_hi, out_pz2.neg2_lo);

    out_pz2.active_count = static_cast<uint16_t>(active_total > 65535u ? 65535u : active_total);
    out_pz2.energy_345 = compute_pythagorean_345_energy(out_pz2);

    out_stats.vacuum_triplets = vacuum_cnt;
    out_stats.active_lanes = active_total;
    out_stats.polar2_energy =
        popcnt120(out_pz2.pos2_hi, out_pz2.pos2_lo) +
        popcnt120(out_pz2.neg2_hi, out_pz2.neg2_lo);
    out_stats.energy_345 = out_pz2.energy_345;
    out_stats.k_balance = out_pz2.kirchhoff_balance();

    const int locked = ZvdTheatreMath::round_to_5_lock(res_acc);
    out_resonance_lock = static_cast<uint8_t>(std::clamp<int>(locked, 0, 255));
    return out_stats.k_balance;
}

inline int32_t zvd_polar2_bicore_synthesis_120d(std::string_view prompt,
                                                  const ZVD_BiCore120D* core,
                                                  PolarZero2Line120& out_pz2,
                                                  uint8_t& out_resonance_lock,
                                                  int8_t gl_invariant = 0) noexcept {
    ZvdKirchhoffNodeStats stats{};
    return zvd_polar2_bicore_synthesis_120d(
        prompt, core, out_pz2, out_resonance_lock, gl_invariant, stats
    );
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
// 4.1 12-MASK PYTHAGOREAN ARBITER & LOMONOSOV VOTE SYNTHESIS (PART 1)
// =====================================================================

// ----------------------------------------------------------------------------
// Formula / Structure : kHuygensPythagoreanAngle37 & kBrusentsovCubeAngle27
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Exact Pythagorean 3:4:5 resonance angle (37 deg),
//                       Brusentsov cube step (27 deg; 37 + 27 = 64 = Z_64),
//                       and Horner-Zavodiuk structural complexity gates
//                       (343 = 7^3 and 512 = 2 * 4^4).
// ----------------------------------------------------------------------------
inline constexpr uint32_t kHuygensPythagoreanAngle37 = 37u;
inline constexpr uint32_t kBrusentsovCubeAngle27     = 27u;
inline constexpr uint32_t kComplexityGateFast343     = 343u;
inline constexpr uint32_t kComplexityGateDeep512     = 512u;

// ----------------------------------------------------------------------------
// Formula / Structure : mod40_zero_div_u32
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Zero-DIV modulo-40 reduction over 81-branch Lomonosov
//                       hemispheres using reciprocal shift (x * 3277ULL) >> 17.
// ----------------------------------------------------------------------------
inline uint32_t mod40_zero_div_u32(uint32_t x) noexcept {
    const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(x) * 3277ULL) >> 17);
    const uint32_t mul40 = (q << 5u) + (q << 3u);
    const uint32_t r = (x >= mul40) ? (x - mul40) : 0u;
    return (r >= 40u) ? (r - 40u) : r;
}

// ----------------------------------------------------------------------------
// Formula / Structure : ArbitrationResult
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Routing verdict, directive, target sector, resonance
//                       lock, and selected Lomonosov branch index.
// ----------------------------------------------------------------------------
struct ArbitrationResult {
    int verdict{0};
    std::string_view routing_directive{};
    uint8_t target_sector{0u};
    uint8_t resonance_lock{0u};
    size_t branch_idx{0u};
};

// ----------------------------------------------------------------------------
// Formula / Structure : AutoregressiveStepVerdict
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Step-level Huygens convergence flags, resonance Q15,
//                       and Kirchhoff balance delta.
// ----------------------------------------------------------------------------
struct AutoregressiveStepVerdict {
    bool early_stop{false};
    bool escalate_deep{false};
    int32_t huygens_resonance_q15{0};
    int32_t kirchhoff_delta{0};
};

// ----------------------------------------------------------------------------
// Formula / Structure : pythagorean_345_captain_vote
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Multiplier-free 12-mask Pythagorean 3:4:5 reduction into
//                       4 Rashomon groups and Captain trit using shifts
//                       (3x=(x<<1)+x, 4x=x<<2, 5x=(x<<2)+x) and Zero-DIV sign
//                       quantization.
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
// Formula / Structure : zvd_egyptian_pair_fuse
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Multiplier-free, Zero-DIV, Zero-SQRT Egyptian 3:4:5
//                       pair fusion H_345(X,Y) = 4*max(|X|,|Y|) + 3*min(|X|,|Y|)
//                       with dominant-magnitude sign and hard_veto propagation.
// ----------------------------------------------------------------------------
inline int32_t zvd_egyptian_pair_fuse(int32_t x,
                                      int32_t y,
                                      int8_t& out_sign,
                                      bool& out_hard_veto) noexcept {
    constexpr int64_t kInt32Max = 2147483647LL;
    constexpr int64_t kInt32Min = -2147483647LL - 1LL;

    const int64_t x64 = static_cast<int64_t>(x);
    const int64_t y64 = static_cast<int64_t>(y);

    const uint64_t abs_x = (x64 < 0) ? static_cast<uint64_t>(0 - x64) : static_cast<uint64_t>(x64);
    const uint64_t abs_y = (y64 < 0) ? static_cast<uint64_t>(0 - y64) : static_cast<uint64_t>(y64);

    const uint64_t maj = (abs_x >= abs_y) ? abs_x : abs_y;
    const uint64_t min_v = (abs_x >= abs_y) ? abs_y : abs_x;

    // H_345 = 4 * maj + 3 * min_v = (maj << 2) + (min_v << 1) + min_v
    const uint64_t h345 = (maj << 2) + (min_v << 1) + min_v;

    if (x < 0 && y < 0) {
        out_hard_veto = true;
    }

    if (abs_x > abs_y) {
        out_sign = (x > 0) ? int8_t{1} : ((x < 0) ? int8_t{-1} : int8_t{0});
    } else if (abs_y > abs_x) {
        out_sign = (y > 0) ? int8_t{1} : ((y < 0) ? int8_t{-1} : int8_t{0});
    } else {
        const int64_t sum = x64 + y64;
        out_sign = (sum > 0) ? int8_t{1} : ((sum < 0) ? int8_t{-1} : int8_t{0});
    }

    const int64_t signed_h = (out_sign < 0) ? -static_cast<int64_t>(h345) : static_cast<int64_t>(h345);
    if (signed_h > kInt32Max) {
        return static_cast<int32_t>(kInt32Max);
    }
    if (signed_h < kInt32Min) {
        return static_cast<int32_t>(kInt32Min);
    }
    return static_cast<int32_t>(signed_h);
}

// ----------------------------------------------------------------------------
// Formula / Structure : factorial_pyramid_captain_12_4_1
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Zavodiuk Factorial-Pyramidal Mask Arbiter (12 -> 4 -> 1)
//                       with orthogonal Egyptian 3:4:5 pair fusion, consensus
//                       hard_veto detection, and 4! = 24 resonance scaling.
// ----------------------------------------------------------------------------
inline int8_t factorial_pyramid_captain_12_4_1(const int8_t mask_trits[12],
                                               int8_t out_group_trits[4],
                                               int32_t& out_factorial_power,
                                               bool& out_hard_veto) noexcept {
    constexpr int64_t kInt32Max = 2147483647LL;
    constexpr int64_t kInt32Min = -2147483647LL - 1LL;

    int32_t leaders[4]{};
    int veto_triads = 0;
    out_hard_veto = false;

    for (int g = 0; g < 4; ++g) {
        const int base = g * 3;
        const int32_t a = static_cast<int32_t>(mask_trits[base]);
        const int32_t b = static_cast<int32_t>(mask_trits[base + 1]);
        const int32_t c = static_cast<int32_t>(mask_trits[base + 2]);

        const int32_t w_sum = a + (b << 1) + ((c << 2) + (c << 1));
        const int32_t quorum = a + b + c;

        int32_t leader_imp = 0;
        if (quorum <= -3 || (a < 0 && b < 0 && c < 0)) {
            leader_imp = -6; // -3! = -6 (local triad veto)
            out_group_trits[g] = -1;
            ++veto_triads;
        } else if (quorum >= 2) {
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

    int8_t sign_ab = 0;
    int8_t sign_cd = 0;
    bool veto_ab = false;
    bool veto_cd = false;

    const int32_t h_ab = zvd_egyptian_pair_fuse(leaders[0], leaders[1], sign_ab, veto_ab);
    const int32_t h_cd = zvd_egyptian_pair_fuse(leaders[2], leaders[3], sign_cd, veto_cd);

    if (veto_triads >= 2 || (veto_ab && veto_cd)) {
        out_hard_veto = true;
    }

    const int64_t final_raw_64 = static_cast<int64_t>(h_ab) + static_cast<int64_t>(h_cd);
    // Captain 4! = 24 scaling via shifts: (x << 4) + (x << 3)
    const int64_t scaled_64 = (final_raw_64 << 4) + (final_raw_64 << 3);

    if (scaled_64 > kInt32Max) {
        out_factorial_power = static_cast<int32_t>(kInt32Max);
    } else if (scaled_64 < kInt32Min) {
        out_factorial_power = static_cast<int32_t>(kInt32Min);
    } else {
        out_factorial_power = static_cast<int32_t>(scaled_64);
    }

    if (out_hard_veto) {
        return -1;
    }
    if (final_raw_64 > 0) {
        return 1;
    }
    if (final_raw_64 < 0) {
        return -1;
    }
    return 0;
}

// ----------------------------------------------------------------------------
// Formula / Structure : get_thread_last_branch
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : Thread-local Lomonosov branch index storage for
//                       autoregressive Huygens feedback weighting.
// ----------------------------------------------------------------------------
inline size_t& get_thread_last_branch() noexcept {
    thread_local size_t last_branch = 0u;
    return last_branch;
}

namespace ZvdTheatreDetail {

// Branchless 10-bit window extraction across 120-bit (lo: 0..63, hi: 0..55) PZ2 mask.
inline uint64_t extract_win10_120(uint64_t lo, uint64_t hi, unsigned mask_idx) noexcept {
    constexpr uint64_t kHiMask = ZvdTheatreMath::kTheatreMask120Hi;
    const uint64_t hi_m = hi & kHiMask;

    const unsigned bit = mask_idx * 10u; // 0, 10, ..., 110
    const unsigned in_lo = static_cast<unsigned>(bit < 64u);
    const unsigned crosses = static_cast<unsigned>((bit < 64u) && ((bit + 10u) > 64u));
    const unsigned in_hi_only = static_cast<unsigned>(bit >= 64u);

    const uint64_t lo_shifted = lo >> (bit & 63u);
    const uint64_t lo_part = lo_shifted & static_cast<uint64_t>(0 - static_cast<uint64_t>(in_lo));

    const unsigned hi_left_shift = (64u - (bit & 63u)) & 63u;
    const uint64_t hi_cross_part = (hi_m << hi_left_shift) &
                                   static_cast<uint64_t>(0 - static_cast<uint64_t>(crosses));

    const unsigned hi_right_shift = (bit >= 64u) ? (bit - 64u) : 0u;
    const uint64_t hi_only_part = (hi_m >> hi_right_shift) &
                                  static_cast<uint64_t>(0 - static_cast<uint64_t>(in_hi_only));

    return (lo_part | hi_cross_part | hi_only_part) & 0x3FFULL;
}

inline int32_t swar_mask_charge_10(const PolarZero2Line120& pz2, unsigned mask_idx) noexcept {
    const uint64_t p1 = extract_win10_120(pz2.pos1_lo, pz2.pos1_hi, mask_idx);
    const uint64_t n1 = extract_win10_120(pz2.neg1_lo, pz2.neg1_hi, mask_idx);
    const uint64_t p2 = extract_win10_120(pz2.pos2_lo, pz2.pos2_hi, mask_idx);
    const uint64_t n2 = extract_win10_120(pz2.neg2_lo, pz2.neg2_hi, mask_idx);

    const int32_t pos_sum = static_cast<int32_t>(std::popcount(p1)) +
                            (static_cast<int32_t>(std::popcount(p2)) << 1);
    const int32_t neg_sum = static_cast<int32_t>(std::popcount(n1)) +
                            (static_cast<int32_t>(std::popcount(n2)) << 1);
    return pos_sum - neg_sum;
}

// Zero-DIV logarithmic-step normalization of arbitrary logit signal to [-64, +64].
inline int32_t normalize_token_signal_64(int32_t token_signal) noexcept {
    if (token_signal == 0) {
        return 0;
    }
    const bool neg = (token_signal < 0);
    const uint64_t abs_v = neg
        ? static_cast<uint64_t>(0u - static_cast<uint32_t>(token_signal))
        : static_cast<uint64_t>(token_signal);
    const unsigned bw = static_cast<unsigned>(std::bit_width(abs_v));
    int32_t mag = 0;
    if (bw <= 3u) {
        mag = 1;
    } else {
        const unsigned shift = (bw > 7u) ? (bw - 7u) : 0u;
        const uint64_t scaled = (shift == 0u) ? abs_v : (abs_v >> shift);
        mag = static_cast<int32_t>((scaled > 64ULL) ? 64ULL : scaled);
        if (mag == 0) {
            mag = 1;
        }
    }
    return neg ? -mag : mag;
}

} // namespace ZvdTheatreDetail

// ----------------------------------------------------------------------------
// Formula / Structure : ZvdCognitiveTheatre120D (SECTION 4.1)
// Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                       ALL RIGHTS RESERVED.
// Description         : 120D Cognitive Theatre class opening, Kirchhoff vacuum
//                       veto gate, signed 81-branch Lomonosov hemisphere
//                       routing, and C_task cascade arbitration with
//                       Horner-Zavodiuk gates (343 / 512).
// ----------------------------------------------------------------------------
class ZvdCognitiveTheatre120D {
private:
    alignas(64) PolarZero2Line120 pz2_line_{};
    ZvdSupremeMonolith1000B monolith_{};
    ZVD_BiCore120D bicore_{};
    int32_t prev_k_balance_{0};
    uint8_t active_sector_{0u};

public:
    struct TriadCoopVerdict {
        ArbitrationResult results[3]{};
        uint32_t adjusted_steps[3]{};
        uint8_t concentration_factorial{1u}; // 1 (1!), 2 (2!), or 6 (3!)
    };

    explicit ZvdCognitiveTheatre120D(int tid = 0) noexcept {
        monolith_.init_default();
        zvd_bicore_init(&bicore_, tid, 3);
    }

    // ------------------------------------------------------------------------
    // Formula / Structure : arbitrate
    // Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
    // Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
    //                       ALL RIGHTS RESERVED.
    // Description         : Synthesizes PZ2 & Kirchhoff stats, enforces the
    //                       single vacuum VETO gate, routes valid prompts across
    //                       81 Lomonosov branches by sign(K), and selects
    //                       1! / 2! / 3! directive via C_task with (energy_345>>3)
    //                       + polar2_energy + abs_k + min(len, 512).
    // ------------------------------------------------------------------------
    ArbitrationResult arbitrate(std::string_view prompt, int8_t gl_invariant, double entropy) noexcept {
        (void)entropy;
        ArbitrationResult res{};

        const uint64_t prompt_hash = ZvdTheatreMath::fast_hash64(prompt);
        res.target_sector = static_cast<uint8_t>(
            ZvdTheatreMath::mod120_u32(static_cast<uint32_t>(prompt_hash))
        );
        active_sector_ = res.target_sector;
        prev_k_balance_ = 0;

        uint8_t res_lock = 0u;
        ZvdKirchhoffNodeStats stats{};
        const int32_t k_balance = zvd_polar2_bicore_synthesis_120d(
            prompt,
            &bicore_,
            pz2_line_,
            res_lock,
            gl_invariant,
            stats
        );
        res.resonance_lock = res_lock;
        prev_k_balance_ = k_balance;

        if (gl_invariant <= -2 || stats.is_noise_vacuum()) {
            res.verdict = -1;
            res.routing_directive = "THEATRE_VETO";
            res.branch_idx = 40u;
            get_thread_last_branch() = res.branch_idx;
            return res;
        }

        monolith_.apply_polar2_trace(pz2_line_);

        // Polar hemisphere routing over 81 Lomonosov branches [0..80]:
        // [0..39] -> +0 / ++0 (K > 0), [40] -> 0 (K == 0), [41..80] -> -0 / --0 (K < 0)
        const uint32_t h_slot = mod40_zero_div_u32(
            static_cast<uint32_t>(prompt_hash ^ (static_cast<uint64_t>(res.target_sector) * 2654435761ULL))
        );
        if (k_balance > 0) {
            res.branch_idx = static_cast<size_t>(h_slot);
        } else if (k_balance < 0) {
            res.branch_idx = static_cast<size_t>(41u + h_slot);
        } else {
            res.branch_idx = 40u;
        }

        auto& forest = get_lomonosov_forest();
        const size_t safe_branch = (res.branch_idx < ZVD_LOMONOSOV_BRANCHES)
            ? res.branch_idx
            : (res.branch_idx % ZVD_LOMONOSOV_BRANCHES);
        res.branch_idx = safe_branch;
        const bool asil_ok = evaluate_lomonosov_asil_gate(forest[safe_branch], k_balance);

        const uint32_t abs_k = (k_balance < 0)
            ? static_cast<uint32_t>(0u - static_cast<uint32_t>(k_balance))
            : static_cast<uint32_t>(k_balance);
        const uint32_t prompt_len_cap = std::min<uint32_t>(
            static_cast<uint32_t>(prompt.size()),
            512u
        );
        const uint32_t c_task = (static_cast<uint32_t>(stats.energy_345) >> 3u) +
                                stats.polar2_energy +
                                abs_k +
                                prompt_len_cap;

        if (c_task < kComplexityGateFast343) {
            res.routing_directive = "THEATRE_FAST_CONCISE";
        } else if (c_task < kComplexityGateDeep512) {
            res.routing_directive = "THEATRE_DEEP_COT";
        } else {
            res.routing_directive = "THEATRE_DEEP_COT_SEARCH";
        }

        res.verdict = asil_ok ? 1 : 0;
        get_thread_last_branch() = res.branch_idx;
        return res;
    }
// =====================================================================
// 4.2 12-MASK PYTHAGOREAN ARBITER & LOMONOSOV VOTE SYNTHESIS (PART 2)
// =====================================================================

    // ------------------------------------------------------------------------
    // Formula / Structure : arbitrate_triad_coop
    // Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
    // Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
    //                       ALL RIGHTS RESERVED.
    // Description         : Cooperative triad budget redistribution (1! -> 2! -> 3!)
    //                       with Variant A base cap (12) and monotonic Huygens
    //                       early-stop clamping rem[k] = min(rem[k], cp << 2).
    // ------------------------------------------------------------------------
    TriadCoopVerdict arbitrate_triad_coop(const std::string_view prompts[3],
                                          const int8_t gl_invariants[3],
                                          const uint32_t base_budgets[3]) noexcept {
        constexpr uint32_t kBaseCap = 12u;
        constexpr uint64_t kInv3Q16 = 21846ULL;

        TriadCoopVerdict out{};
        uint32_t p1[3]{};
        uint32_t rem[3]{};
        uint32_t heavy_cnt = 0u;

        for (uint32_t k = 0u; k < 3u; ++k) {
            out.results[k] = arbitrate(prompts[k], gl_invariants[k], 0.0);
            const uint32_t b_k = (out.results[k].verdict < 0) ? 0u : base_budgets[k];
            p1[k] = (b_k < kBaseCap) ? b_k : kBaseCap;
            rem[k] = (b_k > kBaseCap) ? (b_k - kBaseCap) : 0u;
            if (rem[k] > 0u) {
                ++heavy_cnt;
            }
        }

        if (heavy_cnt == 1u) {
            out.concentration_factorial = 6u; // 3!
        } else if (heavy_cnt == 2u) {
            out.concentration_factorial = 2u; // 2!
        } else {
            out.concentration_factorial = 1u; // 1!
        }

        for (uint32_t k = 0u; k < 3u; ++k) {
            if (rem[k] == 0u) {
                out.adjusted_steps[k] = p1[k];
                continue;
            }

            if (heavy_cnt == 1u) {
                rem[k] = static_cast<uint32_t>((static_cast<uint64_t>(rem[k]) * kInv3Q16) >> 16);
            } else if (heavy_cnt == 2u) {
                rem[k] = static_cast<uint32_t>(
                    (static_cast<uint64_t>(rem[k] << 1u) * kInv3Q16) >> 16
                );
            }

            const int32_t token_sig = static_cast<int32_t>(rem[k] & 0x7Fu);
            const uint8_t sector = out.results[k].target_sector;
            for (uint32_t cp = 0u; cp < 8u; ++cp) {
                const AutoregressiveStepVerdict v = step_autoregressive(cp << 3u, token_sig, sector);
                if (v.early_stop) {
                    rem[k] = std::min<uint32_t>(rem[k], cp << 2u);
                    break;
                }
            }

            out.adjusted_steps[k] = p1[k] + rem[k];
        }

        return out;
    }

    // ------------------------------------------------------------------------
    // Formula / Structure : step_autoregressive
    // Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
    // Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
    //                       ALL RIGHTS RESERVED.
    // Description         : Overflow-safe int64_t Huygens phase interference
    //                       over phi_1 and phi_2 = phi_1 + 37 + step*27 with
    //                       mutually exclusive escalate_deep and positive-wave
    //                       early_stop convergence gating.
    // ------------------------------------------------------------------------
    AutoregressiveStepVerdict step_autoregressive(uint32_t step_idx,
                                                  int32_t token_signal,
                                                  uint8_t target_sector) noexcept {
        constexpr int64_t kInt32Max = 2147483647LL;
        constexpr int64_t kInt32Min = -2147483647LL - 1LL;

        AutoregressiveStepVerdict out{};

        const uint32_t s120 = ZvdTheatreMath::mod120_u32(static_cast<uint32_t>(target_sector));
        active_sector_ = static_cast<uint8_t>(s120);
        const size_t sector60 = (s120 >= 60u)
            ? static_cast<size_t>(s120 - 60u)
            : static_cast<size_t>(s120);

        const int32_t cur_k_balance = ZvdTheatreDetail::normalize_token_signal_64(token_signal);
        const int64_t delta_64 = static_cast<int64_t>(cur_k_balance) - static_cast<int64_t>(prev_k_balance_);
        out.kirchhoff_delta = static_cast<int32_t>(
            (delta_64 > kInt32Max) ? kInt32Max : ((delta_64 < kInt32Min) ? kInt32Min : delta_64)
        );
        prev_k_balance_ = cur_k_balance;

        ++monolith_.total_cycles;

        const int64_t base_deg = static_cast<int64_t>(s120) * 3LL +
                                static_cast<int64_t>(bicore_.angle_deg_a) +
                                static_cast<int64_t>(token_signal & 0x3F);
        const int64_t step_37 = static_cast<int64_t>(step_idx) * static_cast<int64_t>(kHuygensPythagoreanAngle37);
        const int64_t step_27 = static_cast<int64_t>(step_idx) * static_cast<int64_t>(kBrusentsovCubeAngle27);

        const int phi_1 = ZvdTheatreMath::wrap_deg_360(static_cast<int>(base_deg + step_37));
        const int phi_2 = ZvdTheatreMath::wrap_deg_360(
            static_cast<int>(static_cast<int64_t>(phi_1) +
                             static_cast<int64_t>(kHuygensPythagoreanAngle37) +
                             step_27)
        );

        const int32_t wave_q15 = ZvdTheatreMath::huygens_interference_q15(phi_1, phi_2);
        out.huygens_resonance_q15 = wave_q15;

        const int32_t phase_delta_i8 = wave_q15 >> 11;
        if (sector60 < 60u) {
            const int32_t face_next = static_cast<int32_t>(monolith_.face_phase_sync[sector60]) + phase_delta_i8;
            const int32_t vert_next = static_cast<int32_t>(monolith_.vertex_phase_sync[sector60]) - (phase_delta_i8 >> 1);
            monolith_.face_phase_sync[sector60] = static_cast<uint8_t>(
                (face_next > 255) ? 255 : ((face_next < 0) ? 0 : face_next)
            );
            monolith_.vertex_phase_sync[sector60] = static_cast<uint8_t>(
                (vert_next > 255) ? 255 : ((vert_next < 0) ? 0 : vert_next)
            );
        }

        const uint32_t abs_delta = (out.kirchhoff_delta < 0)
            ? static_cast<uint32_t>(0u - static_cast<uint32_t>(out.kirchhoff_delta))
            : static_cast<uint32_t>(out.kirchhoff_delta);
        const uint32_t abs_wave = (wave_q15 < 0)
            ? static_cast<uint32_t>(0 - static_cast<int64_t>(wave_q15))
            : static_cast<uint32_t>(wave_q15);

        const size_t safe_branch = (get_thread_last_branch() < ZVD_LOMONOSOV_BRANCHES)
            ? get_thread_last_branch()
            : 40u;
        const int32_t weight_q15 = get_lomonosov_forest()[safe_branch].get_bias_q15();
        const int64_t weighted_wave = (static_cast<int64_t>(abs_wave) * (32768LL + static_cast<int64_t>(weight_q15))) >> 15;

        if (step_idx >= 4u && wave_q15 < -16384) {
            out.escalate_deep = true;
        }
        if (!out.escalate_deep &&
            (wave_q15 > 0) &&
            step_idx >= 3u &&
            weighted_wave >= 16384LL &&
            abs_delta <= 4u) {
            out.early_stop = true;
        }

        return out;
    }

    // ------------------------------------------------------------------------
    // Formula / Structure : record_verification_feedback
    // Author & Inventor   : Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
    // Copyright           : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
    //                       ALL RIGHTS RESERVED.
    // Description         : Updates Lomonosov branch trust and Monolith face/
    //                       vertex feedback over the 60-sector ring.
    // ------------------------------------------------------------------------
    void record_verification_feedback(size_t branch_idx, bool verified_ok) noexcept {
        if (branch_idx >= ZVD_LOMONOSOV_BRANCHES) {
            return;
        }
        auto& forest = get_lomonosov_forest();
        const uint32_t sector60 = static_cast<uint32_t>(branch_idx % 60u);
        if (verified_ok) {
            forest[branch_idx].record_outcome(8192, false);
            monolith_.apply_feedback(sector60, 256);
        } else {
            forest[branch_idx].record_outcome(-16384, true);
            monolith_.apply_feedback(sector60, -512);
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

inline int zvd_ai_module_evaluate(std::string_view prompt, int8_t gl_inv, double entropy) noexcept {
    const ArbitrationResult res = get_thread_theatre().arbitrate(prompt, gl_inv, entropy);
    get_thread_last_branch() = res.branch_idx;
    return res.verdict;
}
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

    // Coherent boost for matching sign/phase within the triplet (symmetric majority rule)
    const int32_t orig_a = zvd_abs_i32(a.energy);
    const int32_t orig_b = zvd_abs_i32(b.energy);
    const int32_t orig_c = zvd_abs_i32(c.energy);

    int32_t score_a = orig_a;
    int32_t score_b = orig_b;
    int32_t score_c = orig_c;

    if (sa != 0 && sa == sb) {
        score_a += (orig_b >> 1) + 1;
        score_b += (orig_a >> 1) + 1;
    }
    if (sa != 0 && sa == sc) {
        score_a += (orig_c >> 1) + 1;
        score_c += (orig_a >> 1) + 1;
    }
    if (sb != 0 && sb == sc) {
        score_b += (orig_c >> 1) + 1;
        score_c += (orig_b >> 1) + 1;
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
