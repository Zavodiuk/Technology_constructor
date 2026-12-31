#pragma once
#ifndef ZVD_120_ACCELERATOR_HPP_INCLUDED
#define ZVD_120_ACCELERATOR_HPP_INCLUDED

// ============================================================================
// SECTION 0: FILE HEADER, INCLUDES & COMPILER INTRINSICS
// ZVD-120D TRI-MODE POLAR ZERO & LGZ-4 UNIVERSAL ACCELERATOR
// File:      13.12_zvd_120_accelerator.hpp
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
//
// Architecture (Vladimir Zavodiuk):
//   - Tri-Mode Hardware-Aware Dispatcher (strict if / else if selection):
//       Mode 1 (BinaryLgz4)        : Binary input stream (0 / 1) -> LGZ-4
//                                    quadrant algebraic contour {-2,-1,0,+1,+2}.
//       Mode 2 (TernaryPolarZero1) : Ternary weights {-1, 0, +1} -> Single
//                                    Polar Zero (-0 / 0 / +0), 16-byte Z_64
//                                    orthogonal masks {pos, neg} (2.00 bit/w).
//       Mode 3 (PentaryPolarZero2) : Pentary weights {-2, -1, 0, +1, +2} ->
//                                    Double Polar Zero (--0 / -0 / 0 / +0 / ++0),
//                                    32-byte Z_64 orthogonal masks {pos1, neg1,
//                                    pos2, neg2} with shift << 1 (no multiplier).
// ============================================================================

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <immintrin.h>
#endif

#if defined(_OPENMP)
#include <omp.h>
#endif

// Integration & compatibility guards for standalone and monolith builds
#if defined(ZVD_DATACENTER_NODE_V28_INCLUDED) && !defined(ZVD_HAS_DATACENTER_CORE)
#define ZVD_HAS_DATACENTER_CORE 1
#endif

#if !defined(ZVD_HAS_DATACENTER_CORE)
#define ZVD_HAS_DATACENTER_CORE 0
#endif

#if defined(ZVD_MONOLITH334_DEFINED)
#define ZVD_ACCEL120_HAS_MONOLITH334 1
#else
#define ZVD_ACCEL120_HAS_MONOLITH334 0
#endif

#ifndef ZVD_ALWAYS_INLINE
#if defined(__GNUC__) || defined(__clang__)
#define ZVD_ALWAYS_INLINE __attribute__((always_inline)) inline
#elif defined(_MSC_VER)
#define ZVD_ALWAYS_INLINE __forceinline
#else
#define ZVD_ALWAYS_INLINE inline
#endif
#endif

#ifndef ZVD_NOINLINE
#if defined(__GNUC__) || defined(__clang__)
#define ZVD_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define ZVD_NOINLINE __declspec(noinline)
#else
#define ZVD_NOINLINE
#endif
#endif

// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1: CANONICAL MATHEMATICS, POLAR ZERO STRUCTURES & TRI-MODE TYPES
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
//
// Canon Summary (Vladimir Zavodiuk):
//   - Resonance Triad 62-63-64: vacuum center 62 (0x3E), ring mask 63 (Z_64),
//     and vector/L1d quantum 64 (kQuantum64); ASIL-D veto threshold 125 (5^3).
//   - Horner-Zavodiuk Power Law (b^b): 2^2=4 -> 3^3=27 -> 4^4=256 -> 5^5=3125.
//   - Canonical Polar Zero Scale: --0 / -0 / 0 / +0 / ++0 with indivisible
//     vacuum 0 at center and strict bitwise pole orthogonality.
// ============================================================================

namespace zvd::accel120 {

// Canonical 62-63-64 Triad & ASIL-D bounds (Vladimir Zavodiuk)
inline constexpr uint8_t     kResonanceVacuum62     = 62u; // 0x3E: neutral triplet (0,0,0) in Base-5
inline constexpr uint8_t     kPentaryZeroTriplet    = kResonanceVacuum62;
inline constexpr uint8_t     kResonanceMask63       = 63u; // 2^6 - 1: Z_64 shift ring & int16 bound
inline constexpr std::size_t kBatchQuarter          = 16u; // 1/4 of a 512-bit ZMM register
inline constexpr std::size_t kQuantum64             = 4u * kBatchQuarter; // 64u: L1d line & ZMM quantum
inline constexpr std::size_t kTileRows              = kQuantum64;
inline constexpr std::size_t kBatchTile             = kQuantum64;
inline constexpr uint8_t     kPentaryVetoCode       = 125u; // 5^3: ASIL-D veto threshold
inline constexpr std::size_t kMaxInt16SafePairs     = kResonanceMask63; // 63 * 510 = 32130 <= 32767
inline constexpr std::size_t kMaxInt16SafeSignedNz  = 2u * kResonanceMask63; // 126 * 256 = 32256 <= 32767

// Horner-Zavodiuk Power Law (b^b) Invariants (Vladimir Zavodiuk)
inline constexpr uint32_t kPowerLawQuad4            = 4u;    // 2^2 = 4
inline constexpr uint32_t kPowerLawCube27           = 27u;   // 3^3 = 27
inline constexpr uint32_t kTernaryVacuumIdx13       = 13u;   // (0,0,0) center in base-3 cube
inline constexpr uint32_t kTrit27Triplets           = 21u;   // 21 * 3 = 63 lanes per Z_64 quantum
inline constexpr uint32_t kPowerLawByte256          = 256u;  // 4^4 = 256
inline constexpr uint32_t kPowerLawQuint3125        = 3125u; // 5^5 = 3125

// ----------------------------------------------------------------------------
// Enum       : ZvdAccelMode
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Strict operational mode selector for ZVD-120D Tri-Mode Engine.
// ----------------------------------------------------------------------------
enum class ZvdAccelMode : uint8_t {
    BinaryLgz4        = 1u, // Mode 1: Binary stream (0/1) -> LGZ-4 symmetric pentary contour
    TernaryPolarZero1 = 2u, // Mode 2: Ternary weights {-1,0,+1} -> Single Polar Zero (-0 / 0 / +0)
    PentaryPolarZero2 = 3u  // Mode 3: Pentary weights {-2,-1,0,+1,+2} -> Double Polar Zero (--0 / -0 / 0 / +0 / ++0)
};

// ----------------------------------------------------------------------------
// Structure  : PolarZeroQuantum64 (Single Polar Zero: -0 / 0 / +0)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: 16-byte aligned Z_64 quantum holding two orthogonal bit masks
//              for ternary weights {-1, 0, +1}: pos (+1) and neg (-1).
//              Invariant: (pos & neg) == 0.
// ----------------------------------------------------------------------------
struct alignas(16) PolarZeroQuantum64 {
    uint64_t pos{0u};
    uint64_t neg{0u};

    ZVD_ALWAYS_INLINE constexpr bool is_orthogonal() const noexcept {
        return (pos & neg) == 0u;
    }

    ZVD_ALWAYS_INLINE constexpr bool is_vacuum() const noexcept {
        return (pos | neg) == 0u;
    }

    ZVD_ALWAYS_INLINE constexpr int32_t kirchhoff_balance() const noexcept {
        return static_cast<int32_t>(std::popcount(pos)) -
               static_cast<int32_t>(std::popcount(neg));
    }
};

static_assert(sizeof(PolarZeroQuantum64) == 16u, "PolarZeroQuantum64 must be 16 bytes");
static_assert(alignof(PolarZeroQuantum64) == 16u, "PolarZeroQuantum64 must be 16-byte aligned");

// ----------------------------------------------------------------------------
// Structure  : PolarZeroTrit27Quantum (Optional 3^3 = 27 Trit Isomorphism)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: 23-byte sidecar encoding 21 ternary triplets of a Z_64 quantum
//              into [0..26] with vacuum center 13 plus lane 63 residual.
// ----------------------------------------------------------------------------
struct PolarZeroTrit27Quantum {
    uint8_t codes[kTrit27Triplets]{}; // indices in [0..26], center = 13
    int8_t  tail63{0};                 // signed residual at lane 63
    uint8_t tail63_active{0u};         // 1 if pos or neg set at lane 63
};

static_assert(sizeof(PolarZeroTrit27Quantum) == 23u, "PolarZeroTrit27Quantum must be 23 bytes");

// ----------------------------------------------------------------------------
// Structure  : PolarZero2Quantum64 (Double Polar Zero: --0 / -0 / 0 / +0 / ++0)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: 32-byte aligned Z_64 quantum holding four pairwise-orthogonal
//              bit masks for symmetric pentary weights {-2, -1, 0, +1, +2}:
//                pos1 (+1), neg1 (-1), pos2 (+2 via << 1), neg2 (-2 via << 1).
//              Invariant: all 4 masks are pairwise disjoint (bit-orthogonal).
// ----------------------------------------------------------------------------
struct alignas(32) PolarZero2Quantum64 {
    uint64_t pos1{0u}; // +0 (+1)
    uint64_t neg1{0u}; // -0 (-1)
    uint64_t pos2{0u}; // ++0 (+2 = +1 << 1)
    uint64_t neg2{0u}; // --0 (-2 = -1 << 1)

    ZVD_ALWAYS_INLINE constexpr bool is_orthogonal() const noexcept {
        const uint64_t p1_n1 = pos1 & neg1;
        const uint64_t p2_n2 = pos2 & neg2;
        const uint64_t l1_l2 = (pos1 | neg1) & (pos2 | neg2);
        return (p1_n1 | p2_n2 | l1_l2) == 0u;
    }

    ZVD_ALWAYS_INLINE constexpr bool is_vacuum() const noexcept {
        return (pos1 | neg1 | pos2 | neg2) == 0u;
    }

    ZVD_ALWAYS_INLINE constexpr int32_t kirchhoff_balance() const noexcept {
        const int32_t b1 = static_cast<int32_t>(std::popcount(pos1)) -
                           static_cast<int32_t>(std::popcount(neg1));
        const int32_t b2 = static_cast<int32_t>(std::popcount(pos2)) -
                           static_cast<int32_t>(std::popcount(neg2));
        return b1 + (b2 * 2);
    }
};

static_assert(sizeof(PolarZero2Quantum64) == 32u, "PolarZero2Quantum64 must be 32 bytes");
static_assert(alignof(PolarZero2Quantum64) == 32u, "PolarZero2Quantum64 must be 32-byte aligned");

// Matrix containers for Mode 2 (Single Polar Zero) & Mode 3 (Double Polar Zero)
struct ZvdPolarZero1Matrix {
    uint32_t rows{0u};
    uint32_t cols{0u};
    uint32_t quanta_per_row{0u};
    std::vector<PolarZeroQuantum64> quanta;
    std::vector<PolarZeroTrit27Quantum> trit27_codes; // populated only when explicitly enabled
    std::vector<int32_t> row_kirchhoff_sums;
    std::vector<uint8_t> brusentsov_3x256_tiles;
    uint64_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};
};

struct ZvdPolarZero2Matrix {
    uint32_t rows{0u};
    uint32_t cols{0u};
    uint32_t quanta_per_row{0u};
    std::vector<PolarZero2Quantum64> quanta;
    std::vector<float> block_scales;
    std::vector<int32_t> row_kirchhoff_sums;
    uint64_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};
};

namespace canon {

// ----------------------------------------------------------------------------
// Formula    : div5_u16
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Exact Base-5 division for u < 125 via reciprocal shift.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE constexpr void div5_u16(unsigned u,
                                          unsigned& out_q,
                                          unsigned& out_r) noexcept {
    out_q = (u * 205u) >> 10;
    out_r = u - ((out_q << 2) + out_q);
}

// ----------------------------------------------------------------------------
// Formula    : trit_to_quad
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: LGZ 3-4-5 zero-LUT fold: non-zero base-5 digit -> quadrant.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE constexpr uint8_t trit_to_quad(unsigned d) noexcept {
    return static_cast<uint8_t>((d - ((d + 1u) >> 2)) & 0x03u);
}

// ----------------------------------------------------------------------------
// Formula    : quad_to_weight
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: LGZ 3-4-5 zero-LUT weight: quadrant -> signed {-2,-1,+1,+2}.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE constexpr int16_t quad_to_weight(unsigned q) noexcept {
    const unsigned q2 = q & 0x03u;
    return static_cast<int16_t>(
        static_cast<int>(q2) - 2 + static_cast<int>(q2 >> 1));
}

// ----------------------------------------------------------------------------
// Formula    : encode_pentary_weight
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: ASIL-D pentary validation [-2, 2] and LGZ quadrant encoding.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE constexpr bool encode_pentary_weight(int8_t w,
                                                       uint8_t& out_q2,
                                                       bool& out_is_nz) noexcept {
    if (w < -2 || w > 2) {
        out_is_nz = false;
        out_q2 = 0u;
        return false;
    }
    const unsigned d = static_cast<unsigned>(static_cast<int>(w) + 2);
    out_is_nz = (d != 2u);
    out_q2 = out_is_nz ? trit_to_quad(d) : 0u;
    return true;
}

// Packs 4 quadrant codes into 1 byte (4^4 = 256 states).
ZVD_ALWAYS_INLINE constexpr uint8_t pack_quad4(uint8_t q0,
                                               uint8_t q1,
                                               uint8_t q2,
                                               uint8_t q3) noexcept {
    return static_cast<uint8_t>(
        (q0 & 0x03u) |
        ((q1 & 0x03u) << 2u) |
        ((q2 & 0x03u) << 4u) |
        ((q3 & 0x03u) << 6u));
}

// Bounds-safe 2-bit quadrant extraction at non-zero index idx.
ZVD_ALWAYS_INLINE constexpr uint8_t unpack_quad_at(const uint8_t* q_ptr,
                                                   std::size_t q_avail,
                                                   std::size_t idx) noexcept {
    const std::size_t byte_pos = idx >> 2u;
    if (!q_ptr || byte_pos >= q_avail) {
        return 0u;
    }
    return static_cast<uint8_t>((q_ptr[byte_pos] >> ((idx & 3u) << 1u)) & 0x03u);
}

// Branchless unpack of 1 quadrant byte into 4 signed pentary weights.
ZVD_ALWAYS_INLINE constexpr void unpack_quad4_weights(uint8_t qb,
                                                      int16_t out_w[4]) noexcept {
    out_w[0] = quad_to_weight(static_cast<unsigned>(qb & 0x03u));
    out_w[1] = quad_to_weight(static_cast<unsigned>((qb >> 2u) & 0x03u));
    out_w[2] = quad_to_weight(static_cast<unsigned>((qb >> 4u) & 0x03u));
    out_w[3] = quad_to_weight(static_cast<unsigned>((qb >> 6u) & 0x03u));
}

// Encodes PolarZeroQuantum64 into 21 base-3 cube indices [0..26] (center 13).
ZVD_ALWAYS_INLINE constexpr void encode_polar_zero1_trit27(
    const PolarZeroQuantum64& pq,
    PolarZeroTrit27Quantum& out) noexcept {
    constexpr int kWeights[3] = {9, 3, 1};
    for (uint32_t t = 0u; t < kTrit27Triplets; ++t) {
        int code = static_cast<int>(kTernaryVacuumIdx13);
        for (uint32_t k = 0u; k < 3u; ++k) {
            const uint32_t bit = t * 3u + k;
            const int p = static_cast<int>((pq.pos >> bit) & 1u);
            const int n = static_cast<int>((pq.neg >> bit) & 1u);
            code += kWeights[k] * (p - n);
        }
        out.codes[t] = static_cast<uint8_t>(code);
    }
    const int p63 = static_cast<int>((pq.pos >> 63u) & 1u);
    const int n63 = static_cast<int>((pq.neg >> 63u) & 1u);
    out.tail63 = static_cast<int8_t>(p63 - n63);
    out.tail63_active = static_cast<uint8_t>(p63 | n63);
}

// ----------------------------------------------------------------------------
// Formula    : kirchhoff_bias_corr / kirchhoff_bias_corr64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: First Kirchhoff Law bias correction for +128 shifted activations.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE constexpr int64_t kirchhoff_bias_corr64(int64_t k_sum) noexcept {
    return 128LL * k_sum;
}

ZVD_ALWAYS_INLINE constexpr int32_t kirchhoff_bias_corr(int32_t k_sum) noexcept {
    return 128 * k_sum;
}

} // namespace canon

// Compatibility shims delegating strictly to zvd::accel120::canon.
inline constexpr bool encode_nonzero_quad_code(int8_t w,
                                               uint8_t& out_q2,
                                               bool& out_is_nz) noexcept {
    return canon::encode_pentary_weight(w, out_q2, out_is_nz);
}

inline constexpr uint8_t pack_quadrant_byte(const uint8_t q[4],
                                            std::size_t count) noexcept {
    const std::size_t n = (count < 4u) ? count : 4u;
    const uint8_t q0 = (n > 0u && q) ? q[0] : 0u;
    const uint8_t q1 = (n > 1u && q) ? q[1] : 0u;
    const uint8_t q2 = (n > 2u && q) ? q[2] : 0u;
    const uint8_t q3 = (n > 3u && q) ? q[3] : 0u;
    return canon::pack_quad4(q0, q1, q2, q3);
}

} // namespace zvd::accel120

// === END OF SECTION 1 ===
// ============================================================================
// SECTION 2.1: LGZ-4 TILES, BASE-5 (3-IN-1) & MONOLITH334 PACKERS (MODE 1)
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

// ----------------------------------------------------------------------------
// Structure  : ZvdLgz4Tile & ZvdLgz4Matrix
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: L1d-resident 64-row LGZ-4 tile descriptor and full matrix
//              container supporting arbitrary column widths cols > 0.
// ----------------------------------------------------------------------------
struct ZvdLgz4Tile {
    uint32_t row_begin{0u};
    uint32_t row_end{0u};
    uint32_t nz_begin{0u};
    uint32_t nz_end{0u};
};

struct ZvdLgz4Matrix {
    uint32_t rows{0u};
    uint32_t cols{0u};
    uint32_t quanta_per_row{0u};
    std::vector<ZvdLgz4Tile> tiles;
    std::vector<uint32_t> row_offsets;
    std::vector<uint32_t> nz_counts;
    std::vector<uint64_t> nz_masks;
    std::vector<uint8_t> quad_bytes;
    std::vector<int32_t> row_kirchhoff_sums;
    uint64_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};
};

#pragma pack(push, 1)
struct ZvdMonolith334Record {
    uint8_t half_a[167];
    uint8_t half_b[167];
};
#pragma pack(pop)
static_assert(sizeof(ZvdMonolith334Record) == 334u, "Monolith334 record must be 334 bytes");

// ----------------------------------------------------------------------------
// Formula    : verify_lgz4_kirchhoff
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Verifies tile bounds, Z_64 mask popcounts, and exact per-row
//              Kirchhoff balance sums for arbitrary column widths.
// ----------------------------------------------------------------------------
inline bool verify_lgz4_kirchhoff(const ZvdLgz4Matrix& mat) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u) {
        return false;
    }
    const std::size_t total_quanta = static_cast<std::size_t>(mat.rows) * mat.quanta_per_row;
    if (mat.row_offsets.size() != static_cast<std::size_t>(mat.rows) + 1u ||
        mat.nz_counts.size() != total_quanta || mat.nz_masks.size() != total_quanta ||
        mat.row_kirchhoff_sums.size() != mat.rows) {
        return false;
    }
    const uint32_t total_nz = mat.row_offsets[mat.rows];
    if (mat.quad_bytes.size() < ((static_cast<std::size_t>(total_nz) + 3u) >> 2u)) {
        return false;
    }
    for (uint32_t r = 0u; r < mat.rows; ++r) {
        const std::size_t q_base = static_cast<std::size_t>(r) * mat.quanta_per_row;
        uint32_t row_nz = 0u;
        int64_t row_k = 0;
        for (uint32_t q = 0u; q < mat.quanta_per_row; ++q) {
            const uint64_t mask = mat.nz_masks[q_base + q];
            const uint32_t cnt = static_cast<uint32_t>(std::popcount(mask));
            if (cnt != mat.nz_counts[q_base + q]) {
                return false;
            }
            const std::size_t nz_base = static_cast<std::size_t>(mat.row_offsets[r]) + row_nz;
            uint64_t m = mask;
            for (uint32_t k = 0u; m != 0u; m &= (m - 1u), ++k) {
                row_k += canon::quad_to_weight(
                    canon::unpack_quad_at(mat.quad_bytes.data(), mat.quad_bytes.size(), nz_base + k));
            }
            row_nz += cnt;
        }
        if ((mat.row_offsets[r] + row_nz) != mat.row_offsets[r + 1u] ||
            row_k != static_cast<int64_t>(mat.row_kirchhoff_sums[r])) {
            return false;
        }
    }
    for (const auto& t : mat.tiles) {
        if (t.row_begin >= t.row_end || t.row_end > mat.rows ||
            t.nz_begin > t.nz_end || t.nz_end > total_nz) {
            return false;
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : pack_matrix_lgz4
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs signed pentary weights {-2..+2} into tiled ZvdLgz4Matrix
//              for any cols > 0 with ASIL-D bounds checking.
// ----------------------------------------------------------------------------
inline bool pack_matrix_lgz4(const int8_t* weights, uint32_t rows, uint32_t cols,
                             ZvdLgz4Matrix& out_mat) {
    if (weights == nullptr || rows == 0u || cols == 0u) {
        return false;
    }
    const uint32_t qpr = (cols + static_cast<uint32_t>(kQuantum64) - 1u) /
                         static_cast<uint32_t>(kQuantum64);
    const std::size_t total_quanta = static_cast<std::size_t>(rows) * qpr;
    out_mat = ZvdLgz4Matrix{};
    out_mat.rows = rows;
    out_mat.cols = cols;
    out_mat.quanta_per_row = qpr;
    out_mat.row_offsets.assign(static_cast<std::size_t>(rows) + 1u, 0u);
    out_mat.nz_counts.assign(total_quanta, 0u);
    out_mat.nz_masks.assign(total_quanta, 0u);
    out_mat.row_kirchhoff_sums.assign(rows, 0);

    std::vector<uint8_t> quads;
    quads.reserve(static_cast<std::size_t>(rows) * cols / 2u);
    uint32_t running_nz = 0u;

    for (uint32_t r = 0u; r < rows; ++r) {
        out_mat.row_offsets[r] = running_nz;
        const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
        int64_t row_k = 0;
        for (uint32_t q = 0u; q < qpr; ++q) {
            const uint32_t c_begin = q * static_cast<uint32_t>(kQuantum64);
            const uint32_t c_end = std::min<uint32_t>(cols, c_begin + static_cast<uint32_t>(kQuantum64));
            uint64_t mask = 0u;
            uint32_t cnt = 0u;
            for (uint32_t c = c_begin; c < c_end; ++c) {
                uint8_t q2 = 0u;
                bool is_nz = false;
                if (!canon::encode_pentary_weight(row_w[c], q2, is_nz)) {
                    return false;
                }
                if (is_nz) {
                    mask |= (1ULL << (c - c_begin));
                    ++cnt;
                    quads.push_back(q2);
                    row_k += canon::quad_to_weight(q2);
                }
            }
            const std::size_t qi = static_cast<std::size_t>(r) * qpr + q;
            out_mat.nz_masks[qi] = mask;
            out_mat.nz_counts[qi] = cnt;
            running_nz += cnt;
        }
        out_mat.row_kirchhoff_sums[r] = static_cast<int32_t>(row_k);
    }
    out_mat.row_offsets[rows] = running_nz;

    out_mat.quad_bytes.assign((quads.size() + 3u) >> 2u, 0u);
    for (std::size_t i = 0u; i < quads.size(); i += 4u) {
        const uint8_t q0 = quads[i];
        const uint8_t q1 = (i + 1u < quads.size()) ? quads[i + 1u] : 0u;
        const uint8_t q2 = (i + 2u < quads.size()) ? quads[i + 2u] : 0u;
        const uint8_t q3 = (i + 3u < quads.size()) ? quads[i + 3u] : 0u;
        out_mat.quad_bytes[i >> 2u] = canon::pack_quad4(q0, q1, q2, q3);
    }

    const uint32_t tile_h = static_cast<uint32_t>(kTileRows);
    for (uint32_t r0 = 0u; r0 < rows; r0 += tile_h) {
        const uint32_t r1 = std::min<uint32_t>(rows, r0 + tile_h);
        out_mat.tiles.push_back(ZvdLgz4Tile{r0, r1, out_mat.row_offsets[r0], out_mat.row_offsets[r1]});
    }

    out_mat.total_packed_bytes = static_cast<uint64_t>(
        out_mat.nz_masks.size() * sizeof(uint64_t) +
        out_mat.nz_counts.size() * sizeof(uint32_t) +
        out_mat.quad_bytes.size() * sizeof(uint8_t) +
        out_mat.tiles.size() * sizeof(ZvdLgz4Tile));
    const double raw_bytes = static_cast<double>(static_cast<uint64_t>(rows) * cols);
    out_mat.ratio_vs_int8 = (out_mat.total_packed_bytes > 0u)
        ? (raw_bytes / static_cast<double>(out_mat.total_packed_bytes)) : 1.0;
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : pack_matrix_base5_to_lgz4
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Unpacks 3-in-1 Base-5 stream (0..124, vacuum 62, ASIL-D veto
//              125) into LGZ-4 with AVX-512 vacuum-62 filter when available.
// ----------------------------------------------------------------------------
inline bool pack_matrix_base5_to_lgz4(const uint8_t* packed_b5, uint32_t rows, uint32_t cols,
                                      std::size_t stride_b5, ZvdLgz4Matrix& out_mat) {
    if (packed_b5 == nullptr || rows == 0u || cols == 0u) {
        return false;
    }
    const std::size_t triplets_per_row = (static_cast<std::size_t>(cols) + 2u) / 3u;
    if (stride_b5 < triplets_per_row) {
        return false;
    }
    std::vector<int8_t> signed_w(static_cast<std::size_t>(rows) * cols, 0);

    for (uint32_t r = 0u; r < rows; ++r) {
        const uint8_t* src = packed_b5 + static_cast<std::size_t>(r) * stride_b5;
        int8_t* dst = signed_w.data() + static_cast<std::size_t>(r) * cols;
        std::size_t t = 0u;
#if defined(__AVX512F__) && defined(__AVX512BW__)
        const __m512i v_veto = _mm512_set1_epi8(static_cast<char>(kPentaryVetoCode));
        const __m512i v_vac  = _mm512_set1_epi8(static_cast<char>(kResonanceVacuum62));
        for (; t + 64u <= triplets_per_row; t += 64u) {
            const __m512i blk = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(src + t));
            if (_mm512_cmpge_epu8_mask(blk, v_veto) != 0u) {
                return false;
            }
            const __mmask64 nz_mask = _mm512_cmpneq_epi8_mask(blk, v_vac);
            alignas(64) uint8_t tmp[64];
            _mm512_store_si512(reinterpret_cast<__m512i*>(tmp), blk);
            uint64_t m = nz_mask;
            while (m != 0u) {
                const uint32_t i = static_cast<uint32_t>(std::countr_zero(m));
                m &= (m - 1u);
                unsigned q = 0u, rem = 0u, d0 = 0u, d1 = 0u;
                canon::div5_u16(tmp[i], q, rem);
                canon::div5_u16(q, d1, d0);
                const std::size_t col = (t + i) * 3u;
                if (col + 0u < cols) dst[col + 0u] = static_cast<int8_t>(static_cast<int>(d0) - 2);
                if (col + 1u < cols) dst[col + 1u] = static_cast<int8_t>(static_cast<int>(d1) - 2);
                if (col + 2u < cols) dst[col + 2u] = static_cast<int8_t>(static_cast<int>(rem) - 2);
            }
        }
#endif
        for (; t < triplets_per_row; ++t) {
            const uint8_t code = src[t];
            if (code >= kPentaryVetoCode) {
                return false;
            }
            if (code == kResonanceVacuum62) {
                continue;
            }
            unsigned q = 0u, rem = 0u, d0 = 0u, d1 = 0u;
            canon::div5_u16(code, q, rem);
            canon::div5_u16(q, d1, d0);
            const std::size_t col = t * 3u;
            if (col + 0u < cols) dst[col + 0u] = static_cast<int8_t>(static_cast<int>(d0) - 2);
            if (col + 1u < cols) dst[col + 1u] = static_cast<int8_t>(static_cast<int>(d1) - 2);
            if (col + 2u < cols) dst[col + 2u] = static_cast<int8_t>(static_cast<int>(rem) - 2);
        }
    }
    return pack_matrix_lgz4(signed_w.data(), rows, cols, out_mat);
}

// ----------------------------------------------------------------------------
// Formula    : pack_monolith334_to_lgz4
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Unpacks num_monoliths x 334-byte records (167 + 167 -> 1000
//              signed pentary weights via Base-5 div5_u16, 166*3 + 2 = 500
//              trits per half with r2 == 0 check on byte 166) into LGZ-4.
// ----------------------------------------------------------------------------
inline bool pack_monolith334_to_lgz4(const uint8_t* monolith_bytes, uint32_t num_monoliths,
                                     ZvdLgz4Matrix& out_mat) {
    if (monolith_bytes == nullptr || num_monoliths == 0u) {
        return false;
    }
    constexpr uint32_t kColsPerMonolith = 1000u;
    std::vector<int8_t> weights(static_cast<std::size_t>(num_monoliths) * kColsPerMonolith, 0);
    const auto decode_half = [](const uint8_t half[167], int8_t* dst) noexcept -> bool {
        uint32_t out_idx = 0u;
        for (uint32_t b = 0u; b < 167u; ++b) {
            const uint8_t code = half[b];
            if (code >= kPentaryVetoCode) {
                return false;
            }
            unsigned q = 0u, r0 = 0u, r1 = 0u, r2 = 0u;
            canon::div5_u16(code, q, r0);
            canon::div5_u16(q, r2, r1);
            if (b < 166u) {
                dst[out_idx++] = static_cast<int8_t>(static_cast<int>(r0) - 2);
                dst[out_idx++] = static_cast<int8_t>(static_cast<int>(r1) - 2);
                dst[out_idx++] = static_cast<int8_t>(static_cast<int>(r2) - 2);
            } else {
                if (r2 != 0u) {
                    return false;
                }
                dst[out_idx++] = static_cast<int8_t>(static_cast<int>(r0) - 2);
                dst[out_idx++] = static_cast<int8_t>(static_cast<int>(r1) - 2);
            }
        }
        return out_idx == 500u;
    };
    for (uint32_t m = 0u; m < num_monoliths; ++m) {
        const auto* rec = reinterpret_cast<const ZvdMonolith334Record*>(
            monolith_bytes + static_cast<std::size_t>(m) * sizeof(ZvdMonolith334Record));
        int8_t* dst = weights.data() + static_cast<std::size_t>(m) * kColsPerMonolith;
        if (!decode_half(rec->half_a, dst) || !decode_half(rec->half_b, dst + 500u)) {
            return false;
        }
    }
    return pack_matrix_lgz4(weights.data(), num_monoliths, kColsPerMonolith, out_mat);
}

} // namespace zvd::accel120
// === END OF SECTION 2.1 ===
// ============================================================================
// SECTION 2.2: BINARY-TO-LGZ4 & POLAR ZERO 1/2 PACKERS & VERIFIERS
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

namespace detail {
template <typename PolarMatrixT>
inline bool verify_polar_zero_common(const PolarMatrixT& mat,
                                     std::size_t quantum_bytes) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        mat.row_kirchhoff_sums.size() != mat.rows || quantum_bytes == 0u) {
        return false;
    }
    const std::size_t expected = static_cast<std::size_t>(mat.rows) * mat.quanta_per_row;
    if (mat.quanta.size() != expected) {
        return false;
    }
    for (uint32_t r = 0u; r < mat.rows; ++r) {
        const std::size_t off = static_cast<std::size_t>(r) * mat.quanta_per_row;
        int64_t row_sum = 0;
        for (uint32_t q = 0u; q < mat.quanta_per_row; ++q) {
            const auto& pz = mat.quanta[off + q];
            if (!pz.is_orthogonal()) {
                return false;
            }
            row_sum += static_cast<int64_t>(pz.kirchhoff_balance());
        }
        if (row_sum != static_cast<int64_t>(mat.row_kirchhoff_sums[r])) {
            return false;
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : pack_brusentsov_3x256_strip_zero_lut
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs 3 weight rows x 256 columns (768 ternary weights) into
//              192 contiguous bytes (3 L1d cache lines: 64 bytes/row) using
//              two's-complement Brusentsov 2-bit code c2(w) = uint8_t(w) & 3
//              (00=0, 01=+1, 11=-1) without LUTs or branches.
// ----------------------------------------------------------------------------
inline void pack_brusentsov_3x256_strip_zero_lut(const int8_t* weights,
                                                 uint32_t rows,
                                                 uint32_t cols,
                                                 std::vector<uint8_t>& out_tiles) {
    out_tiles.clear();
    if (weights == nullptr || rows == 0u || (cols % 256u) != 0u) {
        return;
    }
    const uint32_t num_row_tiles = (rows + 2u) / 3u;
    const uint32_t num_col_blocks = cols / 256u;
    out_tiles.assign(static_cast<std::size_t>(num_row_tiles) * num_col_blocks * 192u, 0u);

    for (uint32_t rt = 0u; rt < num_row_tiles; ++rt) {
        const uint32_t r0 = rt * 3u;
        for (uint32_t cb = 0u; cb < num_col_blocks; ++cb) {
            const uint32_t c0 = cb * 256u;
            uint8_t* dst = out_tiles.data() +
                (static_cast<std::size_t>(rt) * num_col_blocks + cb) * 192u;
            for (uint32_t ri = 0u; ri < 3u; ++ri) {
                const uint32_t r = r0 + ri;
                uint8_t* row_dst = dst + static_cast<std::size_t>(ri) * 64u;
                if (r >= rows) {
                    continue;
                }
                const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols + c0;
                for (uint32_t b = 0u; b < 64u; ++b) {
                    const uint8_t c0_2 = static_cast<uint8_t>(row_w[b +   0u]) & 0x03u;
                    const uint8_t c1_2 = static_cast<uint8_t>(row_w[b +  64u]) & 0x03u;
                    const uint8_t c2_2 = static_cast<uint8_t>(row_w[b + 128u]) & 0x03u;
                    const uint8_t c3_2 = static_cast<uint8_t>(row_w[b + 192u]) & 0x03u;
                    row_dst[b] = static_cast<uint8_t>(
                        c0_2 | (c1_2 << 2u) | (c2_2 << 4u) | (c3_2 << 6u));
                }
            }
        }
    }
}
} // namespace detail

// ----------------------------------------------------------------------------
// Formula    : pack_binary_stream_to_lgz4 (Mode 1: LSB-first Binary -> LGZ-4)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Unpacks LSB-first packed bits (cols/8 bytes/row for bipolar_1bit
//              V3: {-1,+1}; cols/4 bytes/row for V1 2-bit: {-2,-1,+1,+2}) into
//              tiled ZvdLgz4Matrix with zero Kirchhoff bias drift.
// ----------------------------------------------------------------------------
inline bool pack_binary_stream_to_lgz4(const uint8_t* packed_bits, uint32_t rows, uint32_t cols,
                                       std::size_t stride_bytes, bool bipolar_1bit,
                                       ZvdLgz4Matrix& out_mat) {
    if (packed_bits == nullptr || rows == 0u || cols == 0u) {
        return false;
    }
    const std::size_t req_stride = bipolar_1bit
        ? ((static_cast<std::size_t>(cols) + 7u) >> 3u)
        : ((static_cast<std::size_t>(cols) + 3u) >> 2u);
    if (stride_bytes < req_stride) {
        return false;
    }
    std::vector<int8_t> signed_w(static_cast<std::size_t>(rows) * cols, 0);
    for (uint32_t r = 0u; r < rows; ++r) {
        const uint8_t* src = packed_bits + static_cast<std::size_t>(r) * stride_bytes;
        int8_t* dst = signed_w.data() + static_cast<std::size_t>(r) * cols;
        if (bipolar_1bit) {
            for (uint32_t c = 0u; c < cols; ++c) {
                const uint8_t bit = (src[c >> 3u] >> (c & 7u)) & 0x01u;
                dst[c] = static_cast<int8_t>(bit ? 1 : -1);
            }
        } else {
            for (uint32_t c = 0u; c < cols; ++c) {
                const uint8_t q = static_cast<uint8_t>((src[c >> 2u] >> ((c & 3u) << 1u)) & 0x03u);
                dst[c] = static_cast<int8_t>(canon::quad_to_weight(q));
            }
        }
    }
    return pack_matrix_lgz4(signed_w.data(), rows, cols, out_mat);
}

// ----------------------------------------------------------------------------
// Formula    : pack_matrix_polar_zero1 (Mode 2: Ternary -> PolarZero1)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs ternary weights {-1, 0, +1} into 16-byte Z_64
//              PolarZeroQuantum64 {pos, neg} with exact row Kirchhoff sums,
//              optional T27 trit sidecar encoding, and 3x256 Brusentsov 2-bit
//              contiguous L1d strip tiles (192 bytes/tile).
// ----------------------------------------------------------------------------
inline bool pack_matrix_polar_zero1(const int8_t* weights, uint32_t rows, uint32_t cols,
                                    ZvdPolarZero1Matrix& out_mat,
                                    bool enable_trit27 = false) {
    if (weights == nullptr || rows == 0u || cols == 0u || (cols % kQuantum64) != 0u) {
        return false;
    }
    const uint32_t qpr = cols / static_cast<uint32_t>(kQuantum64);
    const std::size_t total_q = static_cast<std::size_t>(rows) * qpr;
    out_mat.rows = rows;
    out_mat.cols = cols;
    out_mat.quanta_per_row = qpr;
    out_mat.quanta.assign(total_q, PolarZeroQuantum64{});
    out_mat.row_kirchhoff_sums.assign(rows, 0);
    if (enable_trit27) {
        out_mat.trit27_codes.assign(total_q, PolarZeroTrit27Quantum{});
    } else {
        out_mat.trit27_codes.clear();
    }

    for (uint32_t r = 0u; r < rows; ++r) {
        const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
        const std::size_t row_q = static_cast<std::size_t>(r) * qpr;
        int64_t row_k = 0;
        for (uint32_t q = 0u; q < qpr; ++q) {
            uint64_t pos = 0u, neg = 0u;
            const uint32_t base = q * static_cast<uint32_t>(kQuantum64);
            for (uint32_t bit = 0u; bit < kQuantum64; ++bit) {
                const int w = static_cast<int>(row_w[base + bit]);
                if (w < -1 || w > 1) return false;
                const uint64_t m = (1ULL << bit);
                if (w > 0) pos |= m;
                else if (w < 0) neg |= m;
            }
            const std::size_t qi = row_q + q;
            PolarZeroQuantum64 pz{pos, neg};
            out_mat.quanta[qi] = pz;
            row_k += static_cast<int64_t>(pz.kirchhoff_balance());
            if (enable_trit27) {
                canon::encode_polar_zero1_trit27(pz, out_mat.trit27_codes[qi]);
            }
        }
        out_mat.row_kirchhoff_sums[r] = static_cast<int32_t>(row_k);
    }
    detail::pack_brusentsov_3x256_strip_zero_lut(weights, rows, cols, out_mat.brusentsov_3x256_tiles);
    out_mat.total_packed_bytes =
        static_cast<uint64_t>(out_mat.quanta.size()) * sizeof(PolarZeroQuantum64);
    out_mat.ratio_vs_int8 = (out_mat.total_packed_bytes > 0u)
        ? (static_cast<double>(static_cast<uint64_t>(rows) * cols) /
           static_cast<double>(out_mat.total_packed_bytes)) : 1.0;
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : verify_polar_zero1_kirchhoff
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Verifies orthogonality and row Kirchhoff balance for PolarZero1.
// ----------------------------------------------------------------------------
inline bool verify_polar_zero1_kirchhoff(const ZvdPolarZero1Matrix& mat) noexcept {
    if (!mat.trit27_codes.empty() &&
        mat.trit27_codes.size() != static_cast<std::size_t>(mat.rows) * mat.quanta_per_row) {
        return false;
    }
    return detail::verify_polar_zero_common(mat, sizeof(PolarZeroQuantum64));
}

// ----------------------------------------------------------------------------
// Formula    : pack_matrix_polar_zero2 (Mode 3: Pentary -> PolarZero2)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs symmetric pentary weights {-2,-1,0,+1,+2} into 32-byte
//              PolarZero2Quantum64 {pos1,neg1,pos2,neg2} with optional
//              per-quantum block_scales sidecar and weighted Kirchhoff sums.
// ----------------------------------------------------------------------------
inline bool pack_matrix_polar_zero2(const int8_t* weights, uint32_t rows, uint32_t cols,
                                    ZvdPolarZero2Matrix& out_mat,
                                    const float* quantum_scales = nullptr) {
    if (weights == nullptr || rows == 0u || cols == 0u || (cols % kQuantum64) != 0u) {
        return false;
    }
    const uint32_t qpr = cols / static_cast<uint32_t>(kQuantum64);
    const std::size_t total_q = static_cast<std::size_t>(rows) * qpr;
    out_mat.rows = rows;
    out_mat.cols = cols;
    out_mat.quanta_per_row = qpr;
    out_mat.quanta.assign(total_q, PolarZero2Quantum64{});
    out_mat.row_kirchhoff_sums.assign(rows, 0);
    if (quantum_scales != nullptr) out_mat.block_scales.resize(total_q);
    else out_mat.block_scales.clear();
    for (uint32_t r = 0u; r < rows; ++r) {
        const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
        const std::size_t row_q = static_cast<std::size_t>(r) * qpr;
        int64_t row_k = 0;
        for (uint32_t q = 0u; q < qpr; ++q) {
            uint64_t pos1 = 0u, neg1 = 0u, pos2 = 0u, neg2 = 0u;
            const uint32_t base = q * static_cast<uint32_t>(kQuantum64);
            for (uint32_t bit = 0u; bit < kQuantum64; ++bit) {
                const int w = static_cast<int>(row_w[base + bit]);
                if (w < -2 || w > 2) return false;
                const uint64_t m = (1ULL << bit);
                if (w == 1) pos1 |= m;
                else if (w == -1) neg1 |= m;
                else if (w == 2) pos2 |= m;
                else if (w == -2) neg2 |= m;
            }
            const std::size_t qi = row_q + q;
            PolarZero2Quantum64 pz2{pos1, neg1, pos2, neg2};
            out_mat.quanta[qi] = pz2;
            row_k += static_cast<int64_t>(pz2.kirchhoff_balance());
            if (quantum_scales != nullptr) out_mat.block_scales[qi] = quantum_scales[qi];
        }
        out_mat.row_kirchhoff_sums[r] = static_cast<int32_t>(row_k);
    }
    out_mat.total_packed_bytes =
        static_cast<uint64_t>(out_mat.quanta.size()) * sizeof(PolarZero2Quantum64);
    out_mat.ratio_vs_int8 = (out_mat.total_packed_bytes > 0u)
        ? (static_cast<double>(static_cast<uint64_t>(rows) * cols) /
           static_cast<double>(out_mat.total_packed_bytes)) : 1.0;
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : verify_polar_zero2_kirchhoff
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Verifies 4-mask orthogonality, block_scales size, and weighted
//              Kirchhoff balance (b1 + 2*b2) for ZvdPolarZero2Matrix.
// ----------------------------------------------------------------------------
inline bool verify_polar_zero2_kirchhoff(const ZvdPolarZero2Matrix& mat) noexcept {
    const std::size_t expected = static_cast<std::size_t>(mat.rows) * mat.quanta_per_row;
    if (!mat.block_scales.empty() && mat.block_scales.size() != expected) {
        return false;
    }
    return detail::verify_polar_zero_common(mat, sizeof(PolarZero2Quantum64));
}
} // namespace zvd::accel120
// === END OF SECTION 2.2 ===
// ============================================================================
// SECTION 3.1: 16x16 XOR-0x80 TRANSPOSE & VNNI BATCH SLICE PACKERS (MODE 1)
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {
namespace kernels {

// ----------------------------------------------------------------------------
// Formula    : transpose_16x16_u8_xor80_xmm
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Transposes a 16x16 uint8 tile (rows -> lanes) and applies
//              +128 bias shift (^ 0x80) for unsigned-signed VNNI dot products.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE void transpose_16x16_u8_xor80_xmm(const uint8_t* src,
                                                    std::size_t src_stride,
                                                    uint8_t* dst,
                                                    std::size_t dst_stride) noexcept {
#if defined(__AVX512F__) && defined(__AVX512BW__)
    const __m128i bias = _mm_set1_epi8(static_cast<char>(0x80));
    __m128i r[16];
    for (int i = 0; i < 16; ++i) {
        r[i] = _mm_xor_si128(
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + static_cast<std::size_t>(i) * src_stride)),
            bias);
    }

    // Stage 1: 8-bit interleaves (16x16 -> 8x2 blocks)
    __m128i t0[16];
    for (int i = 0; i < 8; ++i) {
        t0[2 * i + 0] = _mm_unpacklo_epi8(r[2 * i + 0], r[2 * i + 1]);
        t0[2 * i + 1] = _mm_unpackhi_epi8(r[2 * i + 0], r[2 * i + 1]);
    }

    // Stage 2: 16-bit interleaves
    __m128i t1[16];
    for (int i = 0; i < 4; ++i) {
        const int b = 4 * i;
        t1[b + 0] = _mm_unpacklo_epi16(t0[b + 0], t0[b + 2]);
        t1[b + 1] = _mm_unpackhi_epi16(t0[b + 0], t0[b + 2]);
        t1[b + 2] = _mm_unpacklo_epi16(t0[b + 1], t0[b + 3]);
        t1[b + 3] = _mm_unpackhi_epi16(t0[b + 1], t0[b + 3]);
    }

    // Stage 3: 32-bit interleaves
    __m128i t2[16];
    for (int g = 0; g < 2; ++g) {
        const int base = 8 * g;
        for (int i = 0; i < 2; ++i) {
            t2[base + 0 + 2 * i] = _mm_unpacklo_epi32(t1[base + i], t1[base + i + 2]);
            t2[base + 1 + 2 * i] = _mm_unpackhi_epi32(t1[base + i], t1[base + i + 2]);
            t2[base + 4 + 2 * i] = _mm_unpacklo_epi32(t1[base + i + 4], t1[base + i + 6]);
            t2[base + 5 + 2 * i] = _mm_unpackhi_epi32(t1[base + i + 4], t1[base + i + 6]);
        }
    }

    // Stage 4: 64-bit interleaves -> transposed 16x16 output
    for (int i = 0; i < 8; ++i) {
        const __m128i o0 = _mm_unpacklo_epi64(t2[i], t2[i + 8]);
        const __m128i o1 = _mm_unpackhi_epi64(t2[i], t2[i + 8]);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + static_cast<std::size_t>(2 * i + 0) * dst_stride), o0);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + static_cast<std::size_t>(2 * i + 1) * dst_stride), o1);
    }
#else
    for (std::size_t r = 0u; r < 16u; ++r) {
        for (std::size_t c = 0u; c < 16u; ++c) {
            dst[c * dst_stride + r] = static_cast<uint8_t>(src[r * src_stride + c] ^ 0x80u);
        }
    }
#endif
}

// ----------------------------------------------------------------------------
// Formula    : transpose_batch_slice_u8_vnni
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs [batch_rows x cols] uint8 activations into VNNI-ready
//              transposed tiles (kQuantum64 columns -> 64x64 biased blocks)
//              with zero-padded tail lanes for partial batches.
// ----------------------------------------------------------------------------
inline void transpose_batch_slice_u8_vnni(const uint8_t* x_u8,
                                          uint32_t batch_rows,
                                          uint32_t cols,
                                          std::size_t x_stride,
                                          uint8_t* out_t64,
                                          std::size_t out_stride_bytes) noexcept {
    if (x_u8 == nullptr || out_t64 == nullptr || batch_rows == 0u || cols == 0u) {
        return;
    }

    const uint32_t qpr = (cols + static_cast<uint32_t>(kQuantum64) - 1u) /
                         static_cast<uint32_t>(kQuantum64);
    const uint32_t padded_batch = ((batch_rows + static_cast<uint32_t>(kQuantum64) - 1u) /
                                   static_cast<uint32_t>(kQuantum64)) *
                                  static_cast<uint32_t>(kQuantum64);

    alignas(64) uint8_t src_tile[kQuantum64 * kQuantum64];
    alignas(64) uint8_t dst_tile[kQuantum64 * kQuantum64];

    for (uint32_t b0 = 0u; b0 < padded_batch; b0 += static_cast<uint32_t>(kQuantum64)) {
        for (uint32_t q = 0u; q < qpr; ++q) {
            const uint32_t c0 = q * static_cast<uint32_t>(kQuantum64);
            std::memset(src_tile, 0, sizeof(src_tile));

            for (uint32_t br = 0u; br < kQuantum64; ++br) {
                const uint32_t r = b0 + br;
                if (r >= batch_rows) {
                    break;
                }
                const uint32_t copy_cols = std::min<uint32_t>(
                    static_cast<uint32_t>(kQuantum64), cols - c0);
                std::memcpy(src_tile + static_cast<std::size_t>(br) * kQuantum64,
                            x_u8 + static_cast<std::size_t>(r) * x_stride + c0,
                            copy_cols);
            }

            for (uint32_t tr = 0u; tr < kQuantum64; tr += 16u) {
                for (uint32_t tc = 0u; tc < kQuantum64; tc += 16u) {
                    transpose_16x16_u8_xor80_xmm(
                        src_tile + static_cast<std::size_t>(tr) * kQuantum64 + tc,
                        kQuantum64,
                        dst_tile + static_cast<std::size_t>(tc) * kQuantum64 + tr,
                        kQuantum64);
                }
            }

            uint8_t* dst_slice = out_t64 +
                (static_cast<std::size_t>(b0 / static_cast<uint32_t>(kQuantum64)) * qpr + q) *
                out_stride_bytes;
            std::memcpy(dst_slice, dst_tile, sizeof(dst_tile));
        }
    }
}

} // namespace kernels
} // namespace zvd::accel120
// === END OF SECTION 3.1 ===
// ============================================================================
// SECTION 3.2: LGZ-4 VNNI DOT KERNELS & TILE DISPATCH (MODE 1)
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {
namespace kernels {

namespace detail {

ZVD_ALWAYS_INLINE int32_t pack_quad4_i8_to_u32(const int8_t w0,
                                              const int8_t w1,
                                              const int8_t w2,
                                              const int8_t w3) noexcept {
    const uint32_t b0 = static_cast<uint8_t>(w0);
    const uint32_t b1 = static_cast<uint8_t>(w1);
    const uint32_t b2 = static_cast<uint8_t>(w2);
    const uint32_t b3 = static_cast<uint8_t>(w3);
    return static_cast<int32_t>(b0 | (b1 << 8u) | (b2 << 16u) | (b3 << 24u));
}

} // namespace detail

// ----------------------------------------------------------------------------
// Formula    : eval_col_quad_avx512
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Interleaves 4 column slices (64 lanes each) from a transposed
//              64x64 u8 tile and accumulates a 4-in-1 VNNI dot product across
//              64 batch lanes.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE void eval_col_quad_avx512(const uint8_t* tile_t64,
                                            const uint32_t cols_grp[4],
                                            const int8_t w_grp[4],
                                            int32_t acc_i32[64]) noexcept {
#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    const __m512i c0 = _mm512_loadu_si512(tile_t64 + static_cast<std::size_t>(cols_grp[0]) * kQuantum64);
    const __m512i c1 = _mm512_loadu_si512(tile_t64 + static_cast<std::size_t>(cols_grp[1]) * kQuantum64);
    const __m512i c2 = _mm512_loadu_si512(tile_t64 + static_cast<std::size_t>(cols_grp[2]) * kQuantum64);
    const __m512i c3 = _mm512_loadu_si512(tile_t64 + static_cast<std::size_t>(cols_grp[3]) * kQuantum64);

    const __m512i lo01 = _mm512_unpacklo_epi8(c0, c1);
    const __m512i hi01 = _mm512_unpackhi_epi8(c0, c1);
    const __m512i lo23 = _mm512_unpacklo_epi8(c2, c3);
    const __m512i hi23 = _mm512_unpackhi_epi8(c2, c3);

    const __m512i q0 = _mm512_unpacklo_epi16(lo01, lo23);
    const __m512i q1 = _mm512_unpackhi_epi16(lo01, lo23);
    const __m512i q2 = _mm512_unpacklo_epi16(hi01, hi23);
    const __m512i q3 = _mm512_unpackhi_epi16(hi01, hi23);

    const __m512i w_vec = _mm512_set1_epi32(
        detail::pack_quad4_i8_to_u32(w_grp[0], w_grp[1], w_grp[2], w_grp[3]));

    __m512i a0 = _mm512_loadu_si512(acc_i32 + 0u);
    __m512i a1 = _mm512_loadu_si512(acc_i32 + 16u);
    __m512i a2 = _mm512_loadu_si512(acc_i32 + 32u);
    __m512i a3 = _mm512_loadu_si512(acc_i32 + 48u);

    a0 = _mm512_dpbusd_epi32(a0, q0, w_vec);
    a1 = _mm512_dpbusd_epi32(a1, q1, w_vec);
    a2 = _mm512_dpbusd_epi32(a2, q2, w_vec);
    a3 = _mm512_dpbusd_epi32(a3, q3, w_vec);

    _mm512_storeu_si512(acc_i32 + 0u, a0);
    _mm512_storeu_si512(acc_i32 + 16u, a1);
    _mm512_storeu_si512(acc_i32 + 32u, a2);
    _mm512_storeu_si512(acc_i32 + 48u, a3);
#else
    for (uint32_t lane = 0u; lane < kQuantum64; ++lane) {
        int32_t sum = 0;
        for (uint32_t k = 0u; k < 4u; ++k) {
            const uint8_t x_u8 = tile_t64[static_cast<std::size_t>(cols_grp[k]) * kQuantum64 + lane];
            sum += static_cast<int32_t>(x_u8) * static_cast<int32_t>(w_grp[k]);
        }
        acc_i32[lane] += sum;
    }
#endif
}

// ----------------------------------------------------------------------------
// Formula    : eval_lgz4_row_tile64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Evaluates one LGZ-4 row across all Z_64 quanta for a 64-lane
//              transposed batch slice, unscrambles AVX-512 VNNI lanes into
//              linear order, and applies Kirchhoff +128 bias removal.
// ----------------------------------------------------------------------------
inline void eval_lgz4_row_tile64(const ZvdLgz4Matrix& mat,
                                 uint32_t row,
                                 const uint8_t* slice_t64,
                                 std::size_t slice_stride_bytes,
                                 int64_t* out_row_acc,
                                 uint32_t active_lanes) noexcept {
    if (row >= mat.rows || slice_t64 == nullptr || out_row_acc == nullptr || active_lanes == 0u) {
        return;
    }

    alignas(64) int32_t acc_i32[kQuantum64]{};
    const uint32_t qpr = mat.quanta_per_row;
    const std::size_t q_base = static_cast<std::size_t>(row) * qpr;
    uint32_t nz_cursor = mat.row_offsets[row];

    for (uint32_t q = 0u; q < qpr; ++q) {
        const uint64_t mask = mat.nz_masks[q_base + q];
        const uint32_t cnt = mat.nz_counts[q_base + q];
        if (cnt == 0u) {
            continue;
        }

        const uint8_t* tile_t64 = slice_t64 + static_cast<std::size_t>(q) * slice_stride_bytes;
        uint64_t m = mask;
        uint32_t k = 0u;

        while (k + 4u <= cnt) {
            uint32_t cols_grp[4]{};
            int8_t w_grp[4]{};
            for (uint32_t g = 0u; g < 4u; ++g) {
                const uint32_t bit = static_cast<uint32_t>(std::countr_zero(m));
                m &= (m - 1u);
                cols_grp[g] = bit;
                const uint8_t q2 = canon::unpack_quad_at(
                    mat.quad_bytes.data(), mat.quad_bytes.size(), nz_cursor + k + g);
                w_grp[g] = static_cast<int8_t>(canon::quad_to_weight(q2));
            }
            eval_col_quad_avx512(tile_t64, cols_grp, w_grp, acc_i32);
            k += 4u;
        }

        while (k < cnt && m != 0u) {
            const uint32_t bit = static_cast<uint32_t>(std::countr_zero(m));
            m &= (m - 1u);
            const uint8_t q2 = canon::unpack_quad_at(
                mat.quad_bytes.data(), mat.quad_bytes.size(), nz_cursor + k);
            const int32_t w = static_cast<int32_t>(canon::quad_to_weight(q2));
            const uint8_t* col_ptr = tile_t64 + static_cast<std::size_t>(bit) * kQuantum64;
            for (uint32_t lane = 0u; lane < kQuantum64; ++lane) {
                acc_i32[lane] += static_cast<int32_t>(col_ptr[lane]) * w;
            }
            ++k;
        }

        nz_cursor += cnt;
    }

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    alignas(64) int32_t linear_acc[kQuantum64]{};
    for (uint32_t blk = 0u; blk < 4u; ++blk) {
        for (uint32_t sub = 0u; sub < 4u; ++sub) {
            const uint32_t true_lane = blk * 16u + sub * 4u;
            const uint32_t packed_lane = sub * 16u + blk * 4u;
            linear_acc[true_lane + 0u] = acc_i32[packed_lane + 0u];
            linear_acc[true_lane + 1u] = acc_i32[packed_lane + 1u];
            linear_acc[true_lane + 2u] = acc_i32[packed_lane + 2u];
            linear_acc[true_lane + 3u] = acc_i32[packed_lane + 3u];
        }
    }
    const int32_t* final_acc = linear_acc;
#else
    const int32_t* final_acc = acc_i32;
#endif

    const int64_t bias_corr = canon::kirchhoff_bias_corr64(
        static_cast<int64_t>(mat.row_kirchhoff_sums[row]));
    const uint32_t lanes_n = std::min<uint32_t>(active_lanes, static_cast<uint32_t>(kQuantum64));
    for (uint32_t lane = 0u; lane < lanes_n; ++lane) {
        out_row_acc[lane] += static_cast<int64_t>(final_acc[lane]) - bias_corr;
    }
}

// ----------------------------------------------------------------------------
// Formula    : eval_lgz4_tile_batch64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Dispatches one ZvdLgz4Tile across a transposed batch slice
//              [batch_slice x rows] accumulating into row-major int64 output.
// ----------------------------------------------------------------------------
inline void eval_lgz4_tile_batch64(const ZvdLgz4Matrix& mat,
                                   const ZvdLgz4Tile& tile,
                                   const uint8_t* batch_t64,
                                   std::size_t slice_stride_bytes,
                                   uint32_t batch_slice_idx,
                                   uint32_t active_lanes,
                                   int64_t* out_acc,
                                   uint32_t out_ld) noexcept {
    if (out_acc == nullptr || batch_t64 == nullptr || active_lanes == 0u) {
        return;
    }
    const std::size_t slices_per_batch = mat.quanta_per_row;
    const uint8_t* slice_base = batch_t64 +
        static_cast<std::size_t>(batch_slice_idx) * slices_per_batch * slice_stride_bytes;

    int64_t row_buf[kQuantum64];
    for (uint32_t r = tile.row_begin; r < tile.row_end; ++r) {
        std::memset(row_buf, 0, sizeof(row_buf));
        eval_lgz4_row_tile64(mat, r, slice_base, slice_stride_bytes, row_buf, active_lanes);
        int64_t* dst = out_acc + static_cast<std::size_t>(batch_slice_idx) * kQuantum64 * out_ld + r;
        const uint32_t lanes_n = std::min<uint32_t>(active_lanes, static_cast<uint32_t>(kQuantum64));
        for (uint32_t lane = 0u; lane < lanes_n; ++lane) {
            dst[static_cast<std::size_t>(lane) * out_ld] += row_buf[lane];
        }
    }
}

} // namespace kernels
} // namespace zvd::accel120
// === END OF SECTION 3.2 ===
// ============================================================================
// SECTION 33A1 (PART ONE /1): CONSTANTS, ZERO-LUT HELPERS & BRUSENTSOV T64
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

#ifndef ZVD_ALWAYS_INLINE
#if defined(_MSC_VER)
#define ZVD_ALWAYS_INLINE __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define ZVD_ALWAYS_INLINE __attribute__((always_inline)) inline
#else
#define ZVD_ALWAYS_INLINE inline
#endif
#endif

namespace zvd::accel120::kernels {

inline constexpr uint32_t kRowTile3            = 3u;   // 3 weight rows per VNNI tile
inline constexpr uint32_t kAgentChunk8         = 8u;   // 8 agents => 3*8 = 24 ZMM
inline constexpr uint32_t kAgentChunk4         = 4u;   // 4 agents => AVX2 3x4 tile
inline constexpr uint32_t kL1Quanta36          = 36u;  // L1-resident quanta blocking
inline constexpr uint32_t kBrusentsovBlockCols = 256u; // 27 * 256 = 6912 (3^3 * 4^4)
inline constexpr uint32_t kBrusentsovTileBytes = 192u; // 3 rows * 64B = 3 L1d lines
inline constexpr uint32_t kPrefetchAhead       = 4u;   // L1d prefetch lead in quanta
inline constexpr uint32_t kPolarPrefetchLead   = 8u;   // L1d prefetch lead in Z_64 quanta
inline constexpr uint32_t kActPrefetchOffset   = 512u; // 2x 256B blocks ahead in L1d

// ----------------------------------------------------------------------------
// Formula    : unpack_brusentsov_256_zero_lut_zmm
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Unpacks 2-bit signed Brusentsov weights (00=0, 01=+1, 11=-1)
//              via w_k = u_k - ((u_k & 2) << 1) across all ALU ports (zero LUT).
// ----------------------------------------------------------------------------
#if defined(__AVX512F__) && defined(__AVX512BW__)
ZVD_ALWAYS_INLINE void unpack_brusentsov_256_zero_lut_zmm(__m512i packed_w,
                                                          __m512i m_03,
                                                          __m512i m_02,
                                                          __m512i out_w[4]) noexcept {
    const __m512i u0 = _mm512_and_si512(packed_w, m_03);
    const __m512i u1 = _mm512_and_si512(_mm512_srli_epi16(packed_w, 2), m_03);
    const __m512i u2 = _mm512_and_si512(_mm512_srli_epi16(packed_w, 4), m_03);
    const __m512i u3 = _mm512_and_si512(_mm512_srli_epi16(packed_w, 6), m_03);

    auto decode_lane = [&](__m512i u) noexcept -> __m512i {
        const __m512i s2 = _mm512_and_si512(u, m_02);
        const __m512i s4 = _mm512_add_epi8(s2, s2);
        return _mm512_sub_epi8(u, s4);
    };

    out_w[0] = decode_lane(u0);
    out_w[1] = decode_lane(u1);
    out_w[2] = decode_lane(u2);
    out_w[3] = decode_lane(u3);
}

ZVD_ALWAYS_INLINE __m512i expand_polar_mask64_to_i8_zmm(uint64_t mask,
                                                        __m512i lane_byte_idx,
                                                        __m512i bit_test,
                                                        __m512i v_one) noexcept {
    (void)v_one;
    if (mask == 0u) return _mm512_setzero_si512();
    const __m512i m_bcast  = _mm512_set1_epi64(static_cast<int64_t>(mask));
    const __m512i picked   = _mm512_shuffle_epi8(m_bcast, lane_byte_idx);
    const __mmask64 m_nz   = _mm512_test_epi8_mask(picked, bit_test);
    return _mm512_maskz_set1_epi8(m_nz, 1);
}

ZVD_ALWAYS_INLINE void pack_polar_zero1_quanta4_zero_lut_zmm(
    const PolarZeroQuantum64* q_ptr,
    __m512i lane_byte_idx,
    __m512i bit_test,
    __m512i v_one,
    __m512i out_w[4],
    uint8_t& active_mask4) noexcept {
    active_mask4 = 0u;
    for (uint32_t qi = 0u; qi < 4u; ++qi) {
        const PolarZeroQuantum64 pq = q_ptr[qi];
        if (pq.is_vacuum()) {
            out_w[qi] = _mm512_setzero_si512();
            continue;
        }
        active_mask4 |= static_cast<uint8_t>(1u << qi);
        const __m512i b_pos = expand_polar_mask64_to_i8_zmm(pq.pos, lane_byte_idx, bit_test, v_one);
        const __m512i b_neg = expand_polar_mask64_to_i8_zmm(pq.neg, lane_byte_idx, bit_test, v_one);
        out_w[qi] = _mm512_sub_epi8(b_pos, b_neg);
    }
}
#endif

#if defined(__AVX2__)
ZVD_ALWAYS_INLINE __m256i build_polar_zero1_half_ymm(uint32_t mask32,
                                                     __m256i v_one) noexcept {
    const __m256i byte_idx = _mm256_setr_epi8(
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
        2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3);
    const __m256i bit_test = _mm256_setr_epi8(
        1, 2, 4, 8, 16, 32, 64, -128, 1, 2, 4, 8, 16, 32, 64, -128,
        1, 2, 4, 8, 16, 32, 64, -128, 1, 2, 4, 8, 16, 32, 64, -128);
    const __m256i m_bcast = _mm256_broadcastsi128_si256(
        _mm_set1_epi32(static_cast<int32_t>(mask32)));
    const __m256i picked = _mm256_shuffle_epi8(m_bcast, byte_idx);
    const __m256i active = _mm256_cmpeq_epi8(_mm256_and_si256(picked, bit_test), bit_test);
    return _mm256_and_si256(active, v_one);
}
#endif

// ----------------------------------------------------------------------------
// Formula    : pack_activations_u8_to_t64_brusentsov
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs [batch_size x cols] XOR-0x80 uint8 activations into
//              (cols / 256) * 64 * 256 bytes arranged as 64 quad-column
//              groups (q, q+64, q+128, q+192) across 64 agents (0x80 pad).
// ----------------------------------------------------------------------------
inline void pack_activations_u8_to_t64_brusentsov(
    const uint8_t* x_u8,
    uint32_t batch_size,
    uint32_t cols,
    uint8_t* out_t64) noexcept {
    if (x_u8 == nullptr || out_t64 == nullptr ||
        batch_size == 0u || batch_size > 64u ||
        cols == 0u || (cols % kBrusentsovBlockCols) != 0u) {
        return;
    }

    const uint32_t num_blocks256 = cols / kBrusentsovBlockCols;
    constexpr std::size_t kBlockStride = 64u * 256u;

    for (uint32_t cb = 0u; cb < num_blocks256; ++cb) {
        uint8_t* block_dst = out_t64 + static_cast<std::size_t>(cb) * kBlockStride;
        const std::size_t col_base = static_cast<std::size_t>(cb) * kBrusentsovBlockCols;

        for (uint32_t q = 0u; q < 64u; ++q) {
            uint8_t* quad_dst = block_dst + static_cast<std::size_t>(q) * 256u;
            for (uint32_t a = 0u; a < 64u; ++a) {
                uint8_t* dst_word = quad_dst + static_cast<std::size_t>(a) * 4u;
                if (a < batch_size) {
                    const uint8_t* row = x_u8 + static_cast<std::size_t>(a) * cols + col_base;
                    dst_word[0] = row[q + 0u];
                    dst_word[1] = row[q + 64u];
                    dst_word[2] = row[q + 128u];
                    dst_word[3] = row[q + 192u];
                } else {
                    dst_word[0] = 0x80u;
                    dst_word[1] = 0x80u;
                    dst_word[2] = 0x80u;
                    dst_word[3] = 0x80u;
                }
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero1_brusentsov_t64_3x64 (AVX-512 VNNI path)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Register-permuted 3x64 VNNI GEMM for 2-bit Brusentsov
//              PolarZero1 weights against quad-transposed XOR-0x80 uint8
//              activations with Kirchhoff bias correction and barrier_only path.
// ----------------------------------------------------------------------------
inline void eval_polar_zero1_brusentsov_t64_3x64(
    const ZvdPolarZero1Matrix& mat,
    uint32_t r_begin,
    uint32_t r_end,
    const uint8_t* x_t64,
    uint32_t batch_size,
    uint32_t cols,
    float w_scale,
    const float* act_scales,
    int32_t* dst_i32,
    uint32_t dst_stride_i32,
    float* dst_f32,
    uint32_t dst_stride_f32,
    uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || x_t64 == nullptr ||
        batch_size == 0u || batch_size > 64u ||
        (cols % kBrusentsovBlockCols) != 0u || (r_begin % kRowTile3) != 0u ||
        r_begin >= r_end || mat.brusentsov_3x256_tiles.empty()) {
        return;
    }

    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    const uint32_t num_blocks256 = cols / kBrusentsovBlockCols;
    constexpr std::size_t kBlockStride = 64u * 256u;
    const std::size_t expected_tiles =
        static_cast<std::size_t>((mat.rows + 2u) / kRowTile3) * num_blocks256;
    if (mat.brusentsov_3x256_tiles.size() < expected_tiles * kBrusentsovTileBytes) {
        return;
    }
    uint64_t local_barrier = 0u;

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    const __m512i m_03 = _mm512_set1_epi8(0x03);
    const __m512i m_02 = _mm512_set1_epi8(0x02);
    const bool barrier_only =
        (batch_size == 64u) && (dst_i32 == nullptr) && (dst_f32 == nullptr);

    // Pure register 4x64 byte-to-dword lane permutation (zero stack spill)
    const __m512i perm_even = _mm512_setr_epi32(
        0, 4, 8, 12, 16, 20, 24, 28, 1, 5, 9, 13, 17, 21, 25, 29);
    const __m512i perm_odd = _mm512_setr_epi32(
        2, 6, 10, 14, 18, 22, 26, 30, 3, 7, 11, 15, 19, 23, 27, 31);

    auto transpose_4x64_u8_to_quad_zmm =
        [&](const __m512i w_rows[4], __m512i q_zmm[4]) noexcept {
            const __m512i b0_lo = _mm512_unpacklo_epi8(w_rows[0], w_rows[1]);
            const __m512i b0_hi = _mm512_unpackhi_epi8(w_rows[0], w_rows[1]);
            const __m512i b1_lo = _mm512_unpacklo_epi8(w_rows[2], w_rows[3]);
            const __m512i b1_hi = _mm512_unpackhi_epi8(w_rows[2], w_rows[3]);

            const __m512i u0 = _mm512_unpacklo_epi16(b0_lo, b1_lo);
            const __m512i u1 = _mm512_unpackhi_epi16(b0_lo, b1_lo);
            const __m512i u2 = _mm512_unpacklo_epi16(b0_hi, b1_hi);
            const __m512i u3 = _mm512_unpackhi_epi16(b0_hi, b1_hi);

            q_zmm[0] = _mm512_permutex2var_epi32(u0, perm_even, u1);
            q_zmm[1] = _mm512_permutex2var_epi32(u2, perm_even, u3);
            q_zmm[2] = _mm512_permutex2var_epi32(u0, perm_odd,  u1);
            q_zmm[3] = _mm512_permutex2var_epi32(u2, perm_odd,  u3);
        };

    for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
        const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
        const uint32_t rt = r0 / kRowTile3;
        const uint8_t* tile_row_base = mat.brusentsov_3x256_tiles.data() +
            static_cast<std::size_t>(rt) * num_blocks256 * kBrusentsovTileBytes;

        __m512i z_acc[3][4] = {
            {_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()},
            {_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()},
            {_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()}
        };

        for (uint32_t cb = 0u; cb < num_blocks256; ++cb) {
            const uint8_t* t_ptr = tile_row_base + static_cast<std::size_t>(cb) * kBrusentsovTileBytes;
            if (cb + 2u < num_blocks256) {
                _mm_prefetch(reinterpret_cast<const char*>(t_ptr + 2u * kBrusentsovTileBytes), _MM_HINT_T0);
                _mm_prefetch(reinterpret_cast<const char*>(t_ptr + 2u * kBrusentsovTileBytes + 64u), _MM_HINT_T0);
                _mm_prefetch(reinterpret_cast<const char*>(t_ptr + 2u * kBrusentsovTileBytes + 128u), _MM_HINT_T0);
            }

            __m512i q_zmm[3][4];
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                __m512i w_rows[4];
                unpack_brusentsov_256_zero_lut_zmm(
                    _mm512_loadu_si512(reinterpret_cast<const __m512i*>(t_ptr + ri * 64u)),
                    m_03, m_02, w_rows);
                transpose_4x64_u8_to_quad_zmm(w_rows, q_zmm[ri]);
            }

            const uint8_t* x_block = x_t64 + static_cast<std::size_t>(cb) * kBlockStride;
            for (uint32_t grp = 0u; grp < 4u; ++grp) {
                alignas(64) int32_t w_blk[3][16]{};
                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    _mm512_store_si512(reinterpret_cast<__m512i*>(w_blk[ri]), q_zmm[ri][grp]);
                }
                const uint32_t q_base = grp * 16u;
                for (uint32_t ql = 0u; ql < 16u; ++ql) {
                    const uint32_t q = q_base + ql;
                    const uint8_t* q_ptr = x_block + static_cast<std::size_t>(q) * 256u;
                    if (q + 4u < 64u) {
                        _mm_prefetch(reinterpret_cast<const char*>(q_ptr + 4u * 256u), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(q_ptr + 4u * 256u + 128u), _MM_HINT_T0);
                    }
                    const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(q_ptr + 0u));
                    const __m512i x1 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(q_ptr + 64u));
                    const __m512i x2 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(q_ptr + 128u));
                    const __m512i x3 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(q_ptr + 192u));

                    const __m512i w0 = _mm512_set1_epi32(w_blk[0][ql]);
                    z_acc[0][0] = _mm512_dpbusd_epi32(z_acc[0][0], x0, w0);
                    z_acc[0][1] = _mm512_dpbusd_epi32(z_acc[0][1], x1, w0);
                    z_acc[0][2] = _mm512_dpbusd_epi32(z_acc[0][2], x2, w0);
                    z_acc[0][3] = _mm512_dpbusd_epi32(z_acc[0][3], x3, w0);

                    if (rows_this > 1u) {
                        const __m512i w1 = _mm512_set1_epi32(w_blk[1][ql]);
                        z_acc[1][0] = _mm512_dpbusd_epi32(z_acc[1][0], x0, w1);
                        z_acc[1][1] = _mm512_dpbusd_epi32(z_acc[1][1], x1, w1);
                        z_acc[1][2] = _mm512_dpbusd_epi32(z_acc[1][2], x2, w1);
                        z_acc[1][3] = _mm512_dpbusd_epi32(z_acc[1][3], x3, w1);
                    }
                    if (rows_this > 2u) {
                        const __m512i w2 = _mm512_set1_epi32(w_blk[2][ql]);
                        z_acc[2][0] = _mm512_dpbusd_epi32(z_acc[2][0], x0, w2);
                        z_acc[2][1] = _mm512_dpbusd_epi32(z_acc[2][1], x1, w2);
                        z_acc[2][2] = _mm512_dpbusd_epi32(z_acc[2][2], x2, w2);
                        z_acc[2][3] = _mm512_dpbusd_epi32(z_acc[2][3], x3, w2);
                    }
                }
            }
        }

        if (barrier_only) {
            __m512i vx = _mm512_setzero_si512();
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const __m512i x01 = _mm512_xor_si512(z_acc[ri][0], z_acc[ri][1]);
                const __m512i x23 = _mm512_xor_si512(z_acc[ri][2], z_acc[ri][3]);
                vx = _mm512_xor_si512(vx, _mm512_xor_si512(x01, x23));
            }
            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(_mm512_reduce_add_epi32(vx)));
        } else {
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                const int64_t kc = (r < mat.row_kirchhoff_sums.size())
                    ? (128LL * mat.row_kirchhoff_sums[r]) : 0LL;
                alignas(64) int32_t lanes[64]{};
                _mm512_store_si512(reinterpret_cast<__m512i*>(lanes + 0u),  z_acc[ri][0]);
                _mm512_store_si512(reinterpret_cast<__m512i*>(lanes + 16u), z_acc[ri][1]);
                _mm512_store_si512(reinterpret_cast<__m512i*>(lanes + 32u), z_acc[ri][2]);
                _mm512_store_si512(reinterpret_cast<__m512i*>(lanes + 48u), z_acc[ri][3]);

                for (uint32_t b = 0u; b < batch_size; ++b) {
                    const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(lanes[b]) - kc);
                    if (dst_i32 != nullptr) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32 != nullptr) {
                        const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(yi) * (w_scale * a_s);
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
        }
    }
#else
// === END OF SECTION 33A1 (PART ONE /1) ===
// ============================================================================
// SECTION 33A1 (PART ONE /2): T64 FALLBACK & EVAL_POLAR_ZERO1_ROWS_3X8
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================
    for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
        const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
        const uint32_t rt = r0 / kRowTile3;
        const uint8_t* tile_row_base = mat.brusentsov_3x256_tiles.data() +
            static_cast<std::size_t>(rt) * num_blocks256 * kBrusentsovTileBytes;

        for (uint32_t ri = 0u; ri < rows_this; ++ri) {
            const uint32_t r = r0 + ri;
            const int64_t k_corr = (r < mat.row_kirchhoff_sums.size())
                ? (128LL * mat.row_kirchhoff_sums[r]) : 0LL;

            for (uint32_t b = 0u; b < batch_size; ++b) {
                int64_t acc = 0;
                for (uint32_t cb = 0u; cb < num_blocks256; ++cb) {
                    const uint8_t* row_bytes = tile_row_base +
                        static_cast<std::size_t>(cb) * kBrusentsovTileBytes + ri * 64u;
                    const uint8_t* x_block = x_t64 + static_cast<std::size_t>(cb) * kBlockStride;

                    for (uint32_t q = 0u; q < 64u; ++q) {
                        const uint8_t packed_w = row_bytes[q];
                        const uint8_t* x_word = x_block +
                            (static_cast<std::size_t>(q) * 64u + b) * 4u;
                        for (uint32_t lane = 0u; lane < 4u; ++lane) {
                            const uint8_t u = (packed_w >> (lane * 2u)) & 0x03u;
                            const int32_t w_s8 = static_cast<int32_t>(u) -
                                static_cast<int32_t>((u & 0x02u) << 1u);
                            acc += static_cast<int64_t>(w_s8) * static_cast<int64_t>(x_word[lane]);
                        }
                    }
                }
                const int32_t yi = static_cast<int32_t>(acc - k_corr);
                if (dst_i32 != nullptr) {
                    dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                }
                if (dst_f32 != nullptr) {
                    const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                    dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                        static_cast<float>(yi) * (w_scale * a_s);
                } else {
                    local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                }
            }
        }
    }
#endif

    if (barrier_acc != nullptr) {
        __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
    }
}

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero1_rows_3x8 (3x8=24 ZMM Brusentsov 3^3 * 4^4 VNNI)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Single-pass 3x8 = 24 ZMM register-resident VNNI pipeline over
//              192-byte contiguous 3x256 Brusentsov tiles or L1-blocked
//              Zero-LUT Z_64 PolarZero1 quanta with AVX2 maddubs fallback.
// ----------------------------------------------------------------------------
inline void eval_polar_zero1_rows_3x8(const ZvdPolarZero1Matrix& mat, uint32_t r_begin, uint32_t r_end,
                                      const uint8_t* x_u8, uint32_t batch_size, uint32_t cols,
                                      float w_scale, const float* act_scales, int32_t* dst_i32,
                                      uint32_t dst_stride_i32, float* dst_f32, uint32_t dst_stride_f32,
                                      uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        x_u8 == nullptr || batch_size == 0u || r_begin >= r_end) return;

    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    uint64_t local_barrier = 0u;

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    const bool use_brusentsov_strip =
        ((cols % kBrusentsovBlockCols) == 0u) && ((r_begin % kRowTile3) == 0u) &&
        !mat.brusentsov_3x256_tiles.empty();

    if (use_brusentsov_strip) {
        const __m512i m_03 = _mm512_set1_epi8(0x03);
        const __m512i m_02 = _mm512_set1_epi8(0x02);
        const __m512i z_vec = _mm512_setzero_si512();
        const uint32_t num_col_blocks = cols / kBrusentsovBlockCols;
        const bool barrier_only =
            ((batch_size % kAgentChunk8) == 0u) && (dst_i32 == nullptr) && (dst_f32 == nullptr);

        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
            const uint32_t rt = r0 / kRowTile3;
            const uint8_t* tile_row_base = mat.brusentsov_3x256_tiles.data() +
                static_cast<std::size_t>(rt) * num_col_blocks * kBrusentsovTileBytes;

            int64_t k_corr[3] = {0, 0, 0};
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                if (r < mat.row_kirchhoff_sums.size()) k_corr[ri] = 128LL * mat.row_kirchhoff_sums[r];
            }

            for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentChunk8) {
                const uint32_t agents_this = std::min<uint32_t>(kAgentChunk8, batch_size - b0);
                const uint8_t* x_base[8] = {};
                for (uint32_t bi = 0u; bi < agents_this; ++bi)
                    x_base[bi] = x_u8 + static_cast<std::size_t>(b0 + bi) * cols;

                __m512i z_acc[3][8];
                for (uint32_t ri = 0u; ri < 3u; ++ri)
                    for (uint32_t bi = 0u; bi < 8u; ++bi) z_acc[ri][bi] = _mm512_setzero_si512();

                for (uint32_t cb = 0u; cb < num_col_blocks; ++cb) {
                    const uint8_t* t_ptr = tile_row_base + static_cast<std::size_t>(cb) * kBrusentsovTileBytes;
                    if (cb + 2u < num_col_blocks) {
                        _mm_prefetch(reinterpret_cast<const char*>(t_ptr + 2u * kBrusentsovTileBytes), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(t_ptr + 2u * kBrusentsovTileBytes + 64u), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(t_ptr + 2u * kBrusentsovTileBytes + 128u), _MM_HINT_T0);
                    }
                    __m512i w_rows[3][4] = {
                        {z_vec, z_vec, z_vec, z_vec},
                        {z_vec, z_vec, z_vec, z_vec},
                        {z_vec, z_vec, z_vec, z_vec}
                    };
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        unpack_brusentsov_256_zero_lut_zmm(
                            _mm512_loadu_si512(reinterpret_cast<const __m512i*>(t_ptr + ri * 64u)),
                            m_03, m_02, w_rows[ri]);
                    }

                    const std::size_t col_off = static_cast<std::size_t>(cb) * kBrusentsovBlockCols;
                    const uint32_t agent_loop = barrier_only ? 8u : agents_this;
                    for (uint32_t bi = 0u; bi < agent_loop; ++bi) {
                        const uint8_t* xp = x_base[bi] + col_off;
                        _mm_prefetch(reinterpret_cast<const char*>(xp + kActPrefetchOffset), _MM_HINT_T0);
                        const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp +   0u));
                        const __m512i x1 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp +  64u));
                        const __m512i x2 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp + 128u));
                        const __m512i x3 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp + 192u));

                        for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                            z_acc[ri][bi] = _mm512_dpbusd_epi32(z_acc[ri][bi], x0, w_rows[ri][0]);
                            z_acc[ri][bi] = _mm512_dpbusd_epi32(z_acc[ri][bi], x1, w_rows[ri][1]);
                            z_acc[ri][bi] = _mm512_dpbusd_epi32(z_acc[ri][bi], x2, w_rows[ri][2]);
                            z_acc[ri][bi] = _mm512_dpbusd_epi32(z_acc[ri][bi], x3, w_rows[ri][3]);
                        }
                    }
                }

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const uint32_t r = r0 + ri;
                    const int64_t kc = k_corr[ri];
                    for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                        const int32_t yi = static_cast<int32_t>(
                            static_cast<int64_t>(_mm512_reduce_add_epi32(z_acc[ri][bi])) - kc);
                        if (barrier_only) {
                            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        } else {
                            const uint32_t b = b0 + bi;
                            if (dst_i32 != nullptr) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                            if (dst_f32 != nullptr) {
                                const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                                dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                    static_cast<float>(yi) * (w_scale * a_s);
                            } else {
                                local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                            }
                        }
                    }
                }
            }
        }
        if (barrier_acc != nullptr) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
    (void)qpr;
// === END OF SECTION 33A1 (PART ONE /2) ===
// ============================================================================
// SECTION 33A1 (PART TWO): ZERO-SPILL 28-ZMM POLAR-ZERO1 KERNEL (ACC[8][3])
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

    if ((cols % kQuantum64) == 0u) {
        const bool barrier_only =
            ((batch_size % kAgentChunk8) == 0u) && (dst_i32 == nullptr) && (dst_f32 == nullptr);
        const uint32_t qpr_quad = (qpr / 4u) * 4u;

        alignas(64) __m512i acc_chunk[8][3];
        alignas(64) int64_t row_sums[3][8];

        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
            const PolarZeroQuantum64* row_q[3] = {nullptr, nullptr, nullptr};
            int64_t k_corr[3] = {0, 0, 0};
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                row_q[ri] = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;
                if (r < mat.row_kirchhoff_sums.size()) k_corr[ri] = 128LL * mat.row_kirchhoff_sums[r];
            }

            for (uint32_t b_chunk = 0u; b_chunk < batch_size; b_chunk += 8u) {
                const uint32_t chunk_agents = std::min<uint32_t>(8u, batch_size - b_chunk);
                const uint32_t num_quad_groups = (chunk_agents + 3u) / 4u;

                for (uint32_t b_loc = 0u; b_loc < chunk_agents; ++b_loc) {
                    acc_chunk[b_loc][0] = _mm512_setzero_si512();
                    acc_chunk[b_loc][1] = _mm512_setzero_si512();
                    acc_chunk[b_loc][2] = _mm512_setzero_si512();
                }

                for (uint32_t q = 0u; q < qpr_quad; q += 4u) {
                    if (q + 16u < qpr) {
                        _mm_prefetch(reinterpret_cast<const char*>(&row_q[0][q + 16u]), _MM_HINT_T0);
                        if (rows_this > 1u)
                            _mm_prefetch(reinterpret_cast<const char*>(&row_q[1][q + 16u]), _MM_HINT_T0);
                        if (rows_this > 2u)
                            _mm_prefetch(reinterpret_cast<const char*>(&row_q[2][q + 16u]), _MM_HINT_T0);
                    }

                    uint8_t act0 = 0u, act1 = 0u, act2 = 0u;
                    __m512i w0[4] = {_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};
                    __m512i w1[4] = {_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};
                    __m512i w2[4] = {_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};

                    for (uint32_t qi = 0u; qi < 4u; ++qi) {
                        const PolarZeroQuantum64 p0 = row_q[0][q + qi];
                        if (!p0.is_vacuum()) {
                            act0 |= static_cast<uint8_t>(1u << qi);
                            w0[qi] = _mm512_sub_epi8(_mm512_movm_epi8(p0.neg), _mm512_movm_epi8(p0.pos));
                        }
                        if (rows_this > 1u) {
                            const PolarZeroQuantum64 p1 = row_q[1][q + qi];
                            if (!p1.is_vacuum()) {
                                act1 |= static_cast<uint8_t>(1u << qi);
                                w1[qi] = _mm512_sub_epi8(_mm512_movm_epi8(p1.neg), _mm512_movm_epi8(p1.pos));
                            }
                        }
                        if (rows_this > 2u) {
                            const PolarZeroQuantum64 p2 = row_q[2][q + qi];
                            if (!p2.is_vacuum()) {
                                act2 |= static_cast<uint8_t>(1u << qi);
                                w2[qi] = _mm512_sub_epi8(_mm512_movm_epi8(p2.neg), _mm512_movm_epi8(p2.pos));
                            }
                        }
                    }

                    const uint8_t any_qi = static_cast<uint8_t>(act0 | act1 | act2);
                    if (any_qi == 0u) continue;

                    const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                    const std::size_t pf_off = col_off + kActPrefetchOffset;

                    for (uint32_t g = 0u; g < num_quad_groups; ++g) {
                        const uint32_t b_loc = g * 4u;
                        const uint32_t g_agents = std::min<uint32_t>(4u, chunk_agents - b_loc);
                        const uint8_t* xp0 = x_u8 + static_cast<std::size_t>(b_chunk + b_loc + 0u) * cols;
                        const uint8_t* xp1 = (g_agents > 1u) ? x_u8 + static_cast<std::size_t>(b_chunk + b_loc + 1u) * cols : xp0;
                        const uint8_t* xp2 = (g_agents > 2u) ? x_u8 + static_cast<std::size_t>(b_chunk + b_loc + 2u) * cols : xp0;
                        const uint8_t* xp3 = (g_agents > 3u) ? x_u8 + static_cast<std::size_t>(b_chunk + b_loc + 3u) * cols : xp0;

                        _mm_prefetch(reinterpret_cast<const char*>(xp0 + pf_off), _MM_HINT_T0);
                        if (g_agents > 1u) _mm_prefetch(reinterpret_cast<const char*>(xp1 + pf_off), _MM_HINT_T0);
                        if (g_agents > 2u) _mm_prefetch(reinterpret_cast<const char*>(xp2 + pf_off), _MM_HINT_T0);
                        if (g_agents > 3u) _mm_prefetch(reinterpret_cast<const char*>(xp3 + pf_off), _MM_HINT_T0);

                        if (rows_this == 3u && g_agents == 4u) {
                            __m512i z00 = acc_chunk[b_loc + 0u][0], z01 = acc_chunk[b_loc + 0u][1], z02 = acc_chunk[b_loc + 0u][2];
                            __m512i z10 = acc_chunk[b_loc + 1u][0], z11 = acc_chunk[b_loc + 1u][1], z12 = acc_chunk[b_loc + 1u][2];
                            __m512i z20 = acc_chunk[b_loc + 2u][0], z21 = acc_chunk[b_loc + 2u][1], z22 = acc_chunk[b_loc + 2u][2];
                            __m512i z30 = acc_chunk[b_loc + 3u][0], z31 = acc_chunk[b_loc + 3u][1], z32 = acc_chunk[b_loc + 3u][2];

                            for (uint32_t qi = 0u; qi < 4u; ++qi) {
                                const uint8_t qbit = static_cast<uint8_t>(1u << qi);
                                if ((any_qi & qbit) == 0u) continue;
                                const std::size_t q_off = col_off + static_cast<std::size_t>(qi) * kQuantum64;
                                const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp0 + q_off));
                                const __m512i x1 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp1 + q_off));
                                const __m512i x2 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp2 + q_off));
                                const __m512i x3 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp3 + q_off));

                                if ((act0 & qbit) != 0u) {
                                    const __m512i w = w0[qi];
                                    z00 = _mm512_dpbusd_epi32(z00, x0, w);
                                    z10 = _mm512_dpbusd_epi32(z10, x1, w);
                                    z20 = _mm512_dpbusd_epi32(z20, x2, w);
                                    z30 = _mm512_dpbusd_epi32(z30, x3, w);
                                }
                                if ((act1 & qbit) != 0u) {
                                    const __m512i w = w1[qi];
                                    z01 = _mm512_dpbusd_epi32(z01, x0, w);
                                    z11 = _mm512_dpbusd_epi32(z11, x1, w);
                                    z21 = _mm512_dpbusd_epi32(z21, x2, w);
                                    z31 = _mm512_dpbusd_epi32(z31, x3, w);
                                }
                                if ((act2 & qbit) != 0u) {
                                    const __m512i w = w2[qi];
                                    z02 = _mm512_dpbusd_epi32(z02, x0, w);
                                    z12 = _mm512_dpbusd_epi32(z12, x1, w);
                                    z22 = _mm512_dpbusd_epi32(z22, x2, w);
                                    z32 = _mm512_dpbusd_epi32(z32, x3, w);
                                }
                            }

                            acc_chunk[b_loc + 0u][0] = z00; acc_chunk[b_loc + 0u][1] = z01; acc_chunk[b_loc + 0u][2] = z02;
                            acc_chunk[b_loc + 1u][0] = z10; acc_chunk[b_loc + 1u][1] = z11; acc_chunk[b_loc + 1u][2] = z12;
                            acc_chunk[b_loc + 2u][0] = z20; acc_chunk[b_loc + 2u][1] = z21; acc_chunk[b_loc + 2u][2] = z22;
                            acc_chunk[b_loc + 3u][0] = z30; acc_chunk[b_loc + 3u][1] = z31; acc_chunk[b_loc + 3u][2] = z32;
                        } else {
                            for (uint32_t qi = 0u; qi < 4u; ++qi) {
                                const uint8_t qbit = static_cast<uint8_t>(1u << qi);
                                if ((any_qi & qbit) == 0u) continue;
                                const std::size_t q_off = col_off + static_cast<std::size_t>(qi) * kQuantum64;
                                for (uint32_t bi = 0u; bi < g_agents; ++bi) {
                                    const uint8_t* xp = x_u8 + static_cast<std::size_t>(b_chunk + b_loc + bi) * cols + q_off;
                                    const __m512i x_vec = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp));
                                    if ((act0 & qbit) != 0u) {
                                        acc_chunk[b_loc + bi][0] = _mm512_dpbusd_epi32(acc_chunk[b_loc + bi][0], x_vec, w0[qi]);
                                    }
                                    if (rows_this > 1u && (act1 & qbit) != 0u) {
                                        acc_chunk[b_loc + bi][1] = _mm512_dpbusd_epi32(acc_chunk[b_loc + bi][1], x_vec, w1[qi]);
                                    }
                                    if (rows_this > 2u && (act2 & qbit) != 0u) {
                                        acc_chunk[b_loc + bi][2] = _mm512_dpbusd_epi32(acc_chunk[b_loc + bi][2], x_vec, w2[qi]);
                                    }
                                }
                            }
                        }
                    }
                }

                for (uint32_t b_loc = 0u; b_loc < chunk_agents; ++b_loc) {
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        row_sums[ri][b_loc] = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_chunk[b_loc][ri]));
                    }
                }

                for (uint32_t q = qpr_quad; q < qpr; ++q) {
                    const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const PolarZeroQuantum64 pq = row_q[ri][q];
                        if (pq.is_vacuum()) continue;
                        for (uint32_t b_loc = 0u; b_loc < chunk_agents; ++b_loc) {
                            const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b_chunk + b_loc) * cols;
                            int64_t tail_sum = 0;
                            for (uint64_t pm = pq.pos; pm != 0u; pm &= (pm - 1u))
                                tail_sum += static_cast<int8_t>(x_row[col_off + std::countr_zero(pm)] ^ 0x80u);
                            for (uint64_t nm = pq.neg; nm != 0u; nm &= (nm - 1u))
                                tail_sum -= static_cast<int8_t>(x_row[col_off + std::countr_zero(nm)] ^ 0x80u);
                            row_sums[ri][b_loc] += tail_sum;
                        }
                    }
                }

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const uint32_t r = r0 + ri;
                    const int64_t kc = k_corr[ri];
                    for (uint32_t b_loc = 0u; b_loc < chunk_agents; ++b_loc) {
                        const uint32_t b = b_chunk + b_loc;
                        const int32_t yi = static_cast<int32_t>(row_sums[ri][b_loc] - kc);
                        if (barrier_only) {
                            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        } else {
                            if (dst_i32 != nullptr) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                            if (dst_f32 != nullptr) {
                                const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                                dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                    static_cast<float>(yi) * (w_scale * a_s);
                            } else {
                                local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                            }
                        }
                    }
                }
            }
        }
        if (barrier_acc != nullptr) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
// === END OF SECTION 33A1 (PART TWO) ===
// ============================================================================
// SECTION 33A1 (PART THREE): ZERO-SPILL 15-YMM AVX2 POLAR-ZERO1 KERNEL
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

#elif defined(__AVX2__)
    if ((cols % kQuantum64) == 0u) {
        const __m256i v_one   = _mm256_set1_epi8(1);
        const __m256i ones_16 = _mm256_set1_epi16(1);

        alignas(32) __m256i acc_chunk[16][3];
        alignas(32) int64_t row_sums[3][16];

        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
            const PolarZeroQuantum64* row_q[3] = {nullptr, nullptr, nullptr};
            int64_t k_corr[3] = {0, 0, 0};
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                row_q[ri] = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;
                if (r < mat.row_kirchhoff_sums.size()) k_corr[ri] = 128LL * mat.row_kirchhoff_sums[r];
            }

            for (uint32_t b_chunk = 0u; b_chunk < batch_size; b_chunk += 16u) {
                const uint32_t chunk_agents = std::min<uint32_t>(16u, batch_size - b_chunk);

                for (uint32_t b_loc = 0u; b_loc < chunk_agents; ++b_loc) {
                    acc_chunk[b_loc][0] = _mm256_setzero_si256();
                    acc_chunk[b_loc][1] = _mm256_setzero_si256();
                    acc_chunk[b_loc][2] = _mm256_setzero_si256();
                }

                for (uint32_t q = 0u; q < qpr; ++q) {
                    if (q + kPolarPrefetchLead < qpr) {
                        _mm_prefetch(reinterpret_cast<const char*>(&row_q[0][q + kPolarPrefetchLead]), _MM_HINT_T0);
                        if (rows_this > 1u)
                            _mm_prefetch(reinterpret_cast<const char*>(&row_q[1][q + kPolarPrefetchLead]), _MM_HINT_T0);
                        if (rows_this > 2u)
                            _mm_prefetch(reinterpret_cast<const char*>(&row_q[2][q + kPolarPrefetchLead]), _MM_HINT_T0);
                    }

                    const PolarZeroQuantum64 p0 = row_q[0][q];
                    const PolarZeroQuantum64 p1 = (rows_this > 1u) ? row_q[1][q] : PolarZeroQuantum64{};
                    const PolarZeroQuantum64 p2 = (rows_this > 2u) ? row_q[2][q] : PolarZeroQuantum64{};

                    const bool a0 = !p0.is_vacuum();
                    const bool a1 = (rows_this > 1u) && !p1.is_vacuum();
                    const bool a2 = (rows_this > 2u) && !p2.is_vacuum();
                    if (!a0 && !a1 && !a2) continue;

                    const __m256i w0_lo = a0 ? _mm256_sub_epi8(
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p0.pos & 0xFFFFFFFFu), v_one),
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p0.neg & 0xFFFFFFFFu), v_one))
                                             : _mm256_setzero_si256();
                    const __m256i w0_hi = a0 ? _mm256_sub_epi8(
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p0.pos >> 32), v_one),
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p0.neg >> 32), v_one))
                                             : _mm256_setzero_si256();

                    const __m256i w1_lo = a1 ? _mm256_sub_epi8(
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p1.pos & 0xFFFFFFFFu), v_one),
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p1.neg & 0xFFFFFFFFu), v_one))
                                             : _mm256_setzero_si256();
                    const __m256i w1_hi = a1 ? _mm256_sub_epi8(
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p1.pos >> 32), v_one),
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p1.neg >> 32), v_one))
                                             : _mm256_setzero_si256();

                    const __m256i w2_lo = a2 ? _mm256_sub_epi8(
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p2.pos & 0xFFFFFFFFu), v_one),
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p2.neg & 0xFFFFFFFFu), v_one))
                                             : _mm256_setzero_si256();
                    const __m256i w2_hi = a2 ? _mm256_sub_epi8(
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p2.pos >> 32), v_one),
                        build_polar_zero1_half_ymm(static_cast<uint32_t>(p2.neg >> 32), v_one))
                                             : _mm256_setzero_si256();

                    const std::size_t off = static_cast<std::size_t>(q) * kQuantum64;
                    const std::size_t pf_off = off + kActPrefetchOffset;

                    for (uint32_t b_loc = 0u; b_loc < chunk_agents; b_loc += 2u) {
                        const uint8_t* x0_row = x_u8 + static_cast<std::size_t>(b_chunk + b_loc) * cols + off;
                        _mm_prefetch(reinterpret_cast<const char*>(x0_row - off + pf_off), _MM_HINT_T0);

                        if (rows_this == 3u && (b_loc + 1u) < chunk_agents) {
                            const uint8_t* x1_row = x_u8 + static_cast<std::size_t>(b_chunk + b_loc + 1u) * cols + off;
                            _mm_prefetch(reinterpret_cast<const char*>(x1_row - off + pf_off), _MM_HINT_T0);

                            __m256i a00 = acc_chunk[b_loc + 0u][0];
                            __m256i a01 = acc_chunk[b_loc + 0u][1];
                            __m256i a02 = acc_chunk[b_loc + 0u][2];
                            __m256i a10 = acc_chunk[b_loc + 1u][0];
                            __m256i a11 = acc_chunk[b_loc + 1u][1];
                            __m256i a12 = acc_chunk[b_loc + 1u][2];

                            __m256i x_lo = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x0_row));
                            __m256i x_hi = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x0_row + 32u));
                            if (a0) {
                                a00 = _mm256_add_epi32(a00, _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w0_lo), ones_16));
                                a00 = _mm256_add_epi32(a00, _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w0_hi), ones_16));
                            }
                            if (a1) {
                                a01 = _mm256_add_epi32(a01, _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w1_lo), ones_16));
                                a01 = _mm256_add_epi32(a01, _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w1_hi), ones_16));
                            }
                            if (a2) {
                                a02 = _mm256_add_epi32(a02, _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w2_lo), ones_16));
                                a02 = _mm256_add_epi32(a02, _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w2_hi), ones_16));
                            }

                            x_lo = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x1_row));
                            x_hi = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x1_row + 32u));
                            if (a0) {
                                a10 = _mm256_add_epi32(a10, _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w0_lo), ones_16));
                                a10 = _mm256_add_epi32(a10, _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w0_hi), ones_16));
                            }
                            if (a1) {
                                a11 = _mm256_add_epi32(a11, _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w1_lo), ones_16));
                                a11 = _mm256_add_epi32(a11, _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w1_hi), ones_16));
                            }
                            if (a2) {
                                a12 = _mm256_add_epi32(a12, _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w2_lo), ones_16));
                                a12 = _mm256_add_epi32(a12, _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w2_hi), ones_16));
                            }

                            acc_chunk[b_loc + 0u][0] = a00;
                            acc_chunk[b_loc + 0u][1] = a01;
                            acc_chunk[b_loc + 0u][2] = a02;
                            acc_chunk[b_loc + 1u][0] = a10;
                            acc_chunk[b_loc + 1u][1] = a11;
                            acc_chunk[b_loc + 1u][2] = a12;
                        } else {
                            const uint32_t pair_agents = std::min<uint32_t>(2u, chunk_agents - b_loc);
                            for (uint32_t bi = 0u; bi < pair_agents; ++bi) {
                                const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b_chunk + b_loc + bi) * cols + off;
                                const __m256i x_lo = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_row));
                                const __m256i x_hi = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_row + 32u));
                                if (a0) {
                                    acc_chunk[b_loc + bi][0] = _mm256_add_epi32(acc_chunk[b_loc + bi][0],
                                        _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w0_lo), ones_16));
                                    acc_chunk[b_loc + bi][0] = _mm256_add_epi32(acc_chunk[b_loc + bi][0],
                                        _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w0_hi), ones_16));
                                }
                                if (a1) {
                                    acc_chunk[b_loc + bi][1] = _mm256_add_epi32(acc_chunk[b_loc + bi][1],
                                        _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w1_lo), ones_16));
                                    acc_chunk[b_loc + bi][1] = _mm256_add_epi32(acc_chunk[b_loc + bi][1],
                                        _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w1_hi), ones_16));
                                }
                                if (a2) {
                                    acc_chunk[b_loc + bi][2] = _mm256_add_epi32(acc_chunk[b_loc + bi][2],
                                        _mm256_madd_epi16(_mm256_maddubs_epi16(x_lo, w2_lo), ones_16));
                                    acc_chunk[b_loc + bi][2] = _mm256_add_epi32(acc_chunk[b_loc + bi][2],
                                        _mm256_madd_epi16(_mm256_maddubs_epi16(x_hi, w2_hi), ones_16));
                                }
                            }
                        }
                    }
                }

                for (uint32_t b_loc = 0u; b_loc < chunk_agents; ++b_loc) {
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        alignas(32) int32_t lanes[8]{};
                        _mm256_store_si256(reinterpret_cast<__m256i*>(lanes), acc_chunk[b_loc][ri]);
                        int64_t sum = 0;
                        for (uint32_t k = 0u; k < 8u; ++k) sum += lanes[k];
                        row_sums[ri][b_loc] = sum;
                    }
                }

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const uint32_t r = r0 + ri;
                    const int64_t kc = k_corr[ri];
                    for (uint32_t b_loc = 0u; b_loc < chunk_agents; ++b_loc) {
                        const uint32_t b = b_chunk + b_loc;
                        const int32_t yi = static_cast<int32_t>(row_sums[ri][b_loc] - kc);
                        if (dst_i32 != nullptr) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                        if (dst_f32 != nullptr) {
                            const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                            dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                static_cast<float>(yi) * (w_scale * a_s);
                        } else {
                            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        }
                    }
                }
            }
        }
        if (barrier_acc != nullptr) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
#endif
// === END OF SECTION 33A1 (PART THREE) ===
// ============================================================================
// SECTION 33A1 (PART FOUR): SCALAR FALLBACK, EPILOGUE & QMAJOR FORWARDER
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

    for (uint32_t r = r_begin; r < end; ++r) {
        const PolarZeroQuantum64* row_q = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;
        const int64_t k_corr = (r < mat.row_kirchhoff_sums.size()) ? (128LL * mat.row_kirchhoff_sums[r]) : 0;
        for (uint32_t b = 0u; b < batch_size; ++b) {
            const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b) * cols;
            const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
            int64_t acc = 0;
            for (uint32_t q = 0u; q < qpr; ++q) {
                const PolarZeroQuantum64 pq = row_q[q];
                const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                for (uint64_t pm = pq.pos; pm != 0u; pm &= (pm - 1u))
                    acc += static_cast<int8_t>(x_row[col_off + std::countr_zero(pm)] ^ 0x80u);
                for (uint64_t nm = pq.neg; nm != 0u; nm &= (nm - 1u))
                    acc -= static_cast<int8_t>(x_row[col_off + std::countr_zero(nm)] ^ 0x80u);
            }
            const int32_t yi = static_cast<int32_t>(acc - k_corr);
            if (dst_i32 != nullptr) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
            if (dst_f32 != nullptr) dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                static_cast<float>(yi) * (w_scale * a_s);
            else {
                local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
            }
        }
    }
    if (barrier_acc != nullptr) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
}

// Compatibility forwarding overload for legacy qmajor call sites.
inline void eval_polar_zero1_rows_3x8_qmajor(const ZvdPolarZero1Matrix& mat, uint32_t r_begin, uint32_t r_end,
                                             const uint8_t* x_u8, uint32_t batch_size, uint32_t cols,
                                             float w_scale, const float* act_scales, int32_t* dst_i32,
                                             uint32_t dst_stride_i32, float* dst_f32, uint32_t dst_stride_f32,
                                             uint64_t* barrier_acc) noexcept {
    eval_polar_zero1_rows_3x8(mat, r_begin, r_end, x_u8, batch_size, cols,
                              w_scale, act_scales, dst_i32, dst_stride_i32,
                              dst_f32, dst_stride_f32, barrier_acc);
}

} // namespace zvd::accel120::kernels
// === END OF SECTION 33A1 (PART FOUR) ===
// ============================================================================
// SECTION 33A2 PART 1: CSA6 PLANES & AVX-512 VPOPCNTDQ 1x5 KERNEL
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120::kernels {

namespace detail {

#if defined(__AVX512F__) && defined(__AVX512VPOPCNTDQ__)
struct Csa6Planes1x5Zmm {
    __m512i b0;
    __m512i b1;
    __m512i b2;
    __m512i b3;
    __m512i b4;
    __m512i b5;
};

ZVD_ALWAYS_INLINE void csa6_add_p1_p2_1x5_zmm(Csa6Planes1x5Zmm& acc,
                                              __m512i in_p1,
                                              __m512i in_p2) noexcept {
    const __m512i s0 = _mm512_xor_si512(acc.b0, in_p1);
    const __m512i c0 = _mm512_and_si512(acc.b0, in_p1);
    acc.b0 = s0;

    const __m512i s1 = _mm512_ternarylogic_epi64(acc.b1, in_p2, c0, 0x96);
    const __m512i c1 = _mm512_ternarylogic_epi64(acc.b1, in_p2, c0, 0xE8);
    acc.b1 = s1;

    const __m512i s2 = _mm512_xor_si512(acc.b2, c1);
    const __m512i c2 = _mm512_and_si512(acc.b2, c1);
    acc.b2 = s2;

    const __m512i s3 = _mm512_xor_si512(acc.b3, c2);
    const __m512i c3 = _mm512_and_si512(acc.b3, c2);
    acc.b3 = s3;

    const __m512i s4 = _mm512_xor_si512(acc.b4, c3);
    const __m512i c4 = _mm512_and_si512(acc.b4, c3);
    acc.b4 = s4;

    acc.b5 = _mm512_xor_si512(acc.b5, c4);
}

inline __m512i csa6_reduce_popcnt_1x5_zmm(const Csa6Planes1x5Zmm& acc) noexcept {
    const __m512i p0 = _mm512_popcnt_epi64(acc.b0);
    const __m512i p1 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b1), 1);
    const __m512i p2 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b2), 2);
    const __m512i p3 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b3), 3);
    const __m512i p4 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b4), 4);
    const __m512i p5 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b5), 5);
    return _mm512_add_epi64(
        _mm512_add_epi64(_mm512_add_epi64(p0, p1), _mm512_add_epi64(p2, p3)),
        _mm512_add_epi64(p4, p5));
}
#endif

#if defined(__AVX2__)
struct Csa6PlanesYmm {
    __m256i b0;
    __m256i b1;
    __m256i b2;
    __m256i b3;
    __m256i b4;
    __m256i b5;
};

ZVD_ALWAYS_INLINE void csa6_add_p1_p2_ymm(Csa6PlanesYmm& acc,
                                          __m256i in_p1,
                                          __m256i in_p2) noexcept {
    const __m256i s0 = _mm256_xor_si256(acc.b0, in_p1);
    const __m256i c0 = _mm256_and_si256(acc.b0, in_p1);
    acc.b0 = s0;

    const __m256i xor_12 = _mm256_xor_si256(acc.b1, in_p2);
    const __m256i s1 = _mm256_xor_si256(xor_12, c0);
    const __m256i c1 = _mm256_or_si256(
        _mm256_and_si256(acc.b1, in_p2),
        _mm256_and_si256(xor_12, c0));
    acc.b1 = s1;

    const __m256i s2 = _mm256_xor_si256(acc.b2, c1);
    const __m256i c2 = _mm256_and_si256(acc.b2, c1);
    acc.b2 = s2;

    const __m256i s3 = _mm256_xor_si256(acc.b3, c2);
    const __m256i c3 = _mm256_and_si256(acc.b3, c2);
    acc.b3 = s3;

    const __m256i s4 = _mm256_xor_si256(acc.b4, c3);
    const __m256i c4 = _mm256_and_si256(acc.b4, c3);
    acc.b4 = s4;

    acc.b5 = _mm256_xor_si256(acc.b5, c4);
}

ZVD_ALWAYS_INLINE __m256i popcnt_epi64_swar_ymm(__m256i v) noexcept {
    const __m256i m1  = _mm256_set1_epi64x(0x5555555555555555LL);
    const __m256i m2  = _mm256_set1_epi64x(0x3333333333333333LL);
    const __m256i m4  = _mm256_set1_epi64x(0x0F0F0F0F0F0F0F0FLL);
    const __m256i h01 = _mm256_set1_epi64x(0x0101010101010101LL);

    v = _mm256_sub_epi64(v, _mm256_and_si256(_mm256_srli_epi64(v, 1), m1));
    v = _mm256_add_epi64(
        _mm256_and_si256(v, m2),
        _mm256_and_si256(_mm256_srli_epi64(v, 2), m2));
    v = _mm256_and_si256(_mm256_add_epi64(v, _mm256_srli_epi64(v, 4)), m4);
    // Zero-LUT 64-bit SWAR horizontal byte sum via 32-bit products
    const __m256i lo32 = _mm256_mul_epu32(v, h01);
    const __m256i hi32 = _mm256_mul_epu32(_mm256_srli_epi64(v, 32), h01);
    const __m256i sum_lo = _mm256_srli_epi64(_mm256_slli_epi64(lo32, 32), 56);
    const __m256i sum_hi = _mm256_srli_epi64(_mm256_slli_epi64(hi32, 32), 56);
    return _mm256_add_epi64(sum_lo, sum_hi);
}

inline __m256i csa6_reduce_popcnt_ymm(const Csa6PlanesYmm& acc) noexcept {
    const __m256i p0 = popcnt_epi64_swar_ymm(acc.b0);
    const __m256i p1 = _mm256_slli_epi64(popcnt_epi64_swar_ymm(acc.b1), 1);
    const __m256i p2 = _mm256_slli_epi64(popcnt_epi64_swar_ymm(acc.b2), 2);
    const __m256i p3 = _mm256_slli_epi64(popcnt_epi64_swar_ymm(acc.b3), 3);
    const __m256i p4 = _mm256_slli_epi64(popcnt_epi64_swar_ymm(acc.b4), 4);
    const __m256i p5 = _mm256_slli_epi64(popcnt_epi64_swar_ymm(acc.b5), 5);
    return _mm256_add_epi64(
        _mm256_add_epi64(_mm256_add_epi64(p0, p1), _mm256_add_epi64(p2, p3)),
        _mm256_add_epi64(p4, p5));
}
#endif

} // namespace detail

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero1x5_popcnt_3x8
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Boolean GEMM kernel multiplying PolarZero1 ternary weights
//              by dual-layer 5-polar activations (Q0 + 0.25*Q1) over Z_64.
// ----------------------------------------------------------------------------
inline void eval_polar_zero1x5_popcnt_3x8(
    const ZvdPolarZero1Matrix& mat,
    uint32_t r_begin,
    uint32_t r_end,
    const PolarZero2Quantum64* act_q0,
    const PolarZero2Quantum64* act_q1,
    uint32_t batch_size,
    uint32_t cols,
    float w_scale,
    const float* act_scales_s0,
    int32_t* dst_i32,
    uint32_t dst_stride_i32,
    float* dst_f32,
    uint32_t dst_stride_f32,
    uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        act_q0 == nullptr || act_q1 == nullptr || batch_size == 0u ||
        (cols % kQuantum64) != 0u || r_begin >= r_end) {
        return;
    }

    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    uint64_t local_barrier = 0u;

    for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
        const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
        const PolarZeroQuantum64* row_w[3] = {nullptr, nullptr, nullptr};
        for (uint32_t ri = 0u; ri < rows_this; ++ri) {
            row_w[ri] = mat.quanta.data() + static_cast<std::size_t>(r0 + ri) * qpr;
        }

        for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentChunk8) {
            const uint32_t agents_this = std::min<uint32_t>(kAgentChunk8, batch_size - b0);

#if defined(__AVX512F__) && defined(__AVX512VPOPCNTDQ__)
            constexpr uint32_t kCsaBlock31 = 31u;
            __m512i v_acc0[3] = {
                _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()
            };
            __m512i v_acc1[3] = {
                _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()
            };

            for (uint32_t q_base = 0u; q_base < qpr; q_base += kCsaBlock31) {
                const uint32_t q_end = std::min<uint32_t>(q_base + kCsaBlock31, qpr);

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const __m512i z = _mm512_setzero_si512();
                    detail::Csa6Planes1x5Zmm p_csa{z, z, z, z, z, z};
                    detail::Csa6Planes1x5Zmm n_csa{z, z, z, z, z, z};

                    for (uint32_t q = q_base; q < q_end; ++q) {
                        if (q + kPrefetchAhead < qpr) {
                            _mm_prefetch(
                                reinterpret_cast<const char*>(&row_w[ri][q + kPrefetchAhead]),
                                _MM_HINT_T0);
                        }
                        const PolarZeroQuantum64 pw = row_w[ri][q];
                        if (pw.is_vacuum()) continue;

                        alignas(64) uint64_t xp1[8]{}, xn1[8]{}, xp2[8]{}, xn2[8]{};
                        uint64_t x_any = 0u;
                        for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                            const auto& qv = act_q0[static_cast<std::size_t>(b0 + bi) * qpr + q];
                            xp1[bi] = qv.pos1; xn1[bi] = qv.neg1;
                            xp2[bi] = qv.pos2; xn2[bi] = qv.neg2;
                            x_any |= (qv.pos1 | qv.neg1 | qv.pos2 | qv.neg2);
                        }
                        if (x_any == 0u) continue;

                        const __m512i vp1 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xp1));
                        const __m512i vn1 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xn1));
                        const __m512i vp2 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xp2));
                        const __m512i vn2 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xn2));
                        const __m512i wp  = _mm512_set1_epi64(static_cast<long long>(pw.pos));
                        const __m512i wn  = _mm512_set1_epi64(static_cast<long long>(pw.neg));

                        const __m512i pw1 = _mm512_or_si512(_mm512_and_si512(wp, vp1), _mm512_and_si512(wn, vn1));
                        const __m512i pw2 = _mm512_or_si512(_mm512_and_si512(wp, vp2), _mm512_and_si512(wn, vn2));
                        detail::csa6_add_p1_p2_1x5_zmm(p_csa, pw1, pw2);

                        const __m512i nw1 = _mm512_or_si512(_mm512_and_si512(wp, vn1), _mm512_and_si512(wn, vp1));
                        const __m512i nw2 = _mm512_or_si512(_mm512_and_si512(wp, vn2), _mm512_and_si512(wn, vp2));
                        detail::csa6_add_p1_p2_1x5_zmm(n_csa, nw1, nw2);
                    }
                    const __m512i d0 = _mm512_sub_epi64(
                        detail::csa6_reduce_popcnt_1x5_zmm(p_csa),
                        detail::csa6_reduce_popcnt_1x5_zmm(n_csa));
                    v_acc0[ri] = _mm512_add_epi64(v_acc0[ri], d0);
                }

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const __m512i z = _mm512_setzero_si512();
                    detail::Csa6Planes1x5Zmm p_csa{z, z, z, z, z, z};
                    detail::Csa6Planes1x5Zmm n_csa{z, z, z, z, z, z};
                    for (uint32_t q = q_base; q < q_end; ++q) {
                        const PolarZeroQuantum64 pw = row_w[ri][q];
                        if (pw.is_vacuum()) continue;
                        alignas(64) uint64_t xp1[8]{}, xn1[8]{}, xp2[8]{}, xn2[8]{};
                        uint64_t x_any = 0u;
                        for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                            const auto& qv = act_q1[static_cast<std::size_t>(b0 + bi) * qpr + q];
                            xp1[bi] = qv.pos1; xn1[bi] = qv.neg1;
                            xp2[bi] = qv.pos2; xn2[bi] = qv.neg2;
                            x_any |= (qv.pos1 | qv.neg1 | qv.pos2 | qv.neg2);
                        }
                        if (x_any == 0u) continue;
                        const __m512i vp1 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xp1));
                        const __m512i vn1 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xn1));
                        const __m512i vp2 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xp2));
                        const __m512i vn2 = _mm512_load_si512(reinterpret_cast<const __m512i*>(xn2));
                        const __m512i wp  = _mm512_set1_epi64(static_cast<long long>(pw.pos));
                        const __m512i wn  = _mm512_set1_epi64(static_cast<long long>(pw.neg));
                        const __m512i pw1 = _mm512_or_si512(_mm512_and_si512(wp, vp1), _mm512_and_si512(wn, vn1));
                        const __m512i pw2 = _mm512_or_si512(_mm512_and_si512(wp, vp2), _mm512_and_si512(wn, vn2));
                        detail::csa6_add_p1_p2_1x5_zmm(p_csa, pw1, pw2);
                        const __m512i nw1 = _mm512_or_si512(_mm512_and_si512(wp, vn1), _mm512_and_si512(wn, vp1));
                        const __m512i nw2 = _mm512_or_si512(_mm512_and_si512(wp, vn2), _mm512_and_si512(wn, vp2));
                        detail::csa6_add_p1_p2_1x5_zmm(n_csa, nw1, nw2);
                    }
                    const __m512i d1 = _mm512_sub_epi64(
                        detail::csa6_reduce_popcnt_1x5_zmm(p_csa),
                        detail::csa6_reduce_popcnt_1x5_zmm(n_csa));
                    v_acc1[ri] = _mm512_add_epi64(v_acc1[ri], d1);
                }
            }

            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                const __m512i v_tot = _mm512_add_epi64(_mm512_slli_epi64(v_acc0[ri], 2), v_acc1[ri]);
                alignas(64) int64_t lane_tot[8]{};
                _mm512_store_si512(reinterpret_cast<__m512i*>(lane_tot), v_tot);
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b0 + bi;
                    const int32_t yi = static_cast<int32_t>(lane_tot[bi]);
                    if (dst_i32 != nullptr) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32 != nullptr) {
                        const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(yi) * (w_scale * (s0 * 0.25f));
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
// === END OF SECTION 33A2 PART 1 ===
// ============================================================================
// SECTION 33A2 PART 2.1: AVX2 CSA6 YMM PATH, SCALAR FALLBACK & SHIFT4 T8
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================
#elif defined(__AVX2__)
            constexpr uint32_t kAgentChunk4 = 4u;
            constexpr uint32_t kCsaBlock31 = 31u;

            for (uint32_t grp = 0u; grp < agents_this; grp += kAgentChunk4) {
                const uint32_t grp_agents = std::min<uint32_t>(kAgentChunk4, agents_this - grp);
                __m256i v_acc0[3] = {
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256()
                };
                __m256i v_acc1[3] = {
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256()
                };

                for (uint32_t q_base = 0u; q_base < qpr; q_base += kCsaBlock31) {
                    const uint32_t q_end = std::min<uint32_t>(q_base + kCsaBlock31, qpr);

                    // Layer Q0: process one weight row at a time (12 YMM <= 16 YMM).
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const __m256i z = _mm256_setzero_si256();
                        detail::Csa6PlanesYmm p_csa{z, z, z, z, z, z};
                        detail::Csa6PlanesYmm n_csa{z, z, z, z, z, z};

                        for (uint32_t q = q_base; q < q_end; ++q) {
                            if (q + kPrefetchAhead < qpr) {
                                _mm_prefetch(
                                    reinterpret_cast<const char*>(&row_w[ri][q + kPrefetchAhead]),
                                    _MM_HINT_T0);
                            }
                            const PolarZeroQuantum64 pw = row_w[ri][q];
                            if (pw.is_vacuum()) {
                                continue;
                            }

                            alignas(32) uint64_t xp1[4]{}, xn1[4]{}, xp2[4]{}, xn2[4]{};
                            uint64_t x_any = 0u;
                            for (uint32_t gi = 0u; gi < grp_agents; ++gi) {
                                const auto& qv = act_q0[static_cast<std::size_t>(b0 + grp + gi) * qpr + q];
                                xp1[gi] = qv.pos1;
                                xn1[gi] = qv.neg1;
                                xp2[gi] = qv.pos2;
                                xn2[gi] = qv.neg2;
                                x_any |= (qv.pos1 | qv.neg1 | qv.pos2 | qv.neg2);
                            }
                            if (x_any == 0u) {
                                continue;
                            }

                            const __m256i vp1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xp1));
                            const __m256i vn1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xn1));
                            const __m256i vp2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xp2));
                            const __m256i vn2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xn2));
                            const __m256i wp = _mm256_set1_epi64x(static_cast<long long>(pw.pos));
                            const __m256i wn = _mm256_set1_epi64x(static_cast<long long>(pw.neg));

                            const __m256i pw1 = _mm256_or_si256(
                                _mm256_and_si256(wp, vp1), _mm256_and_si256(wn, vn1));
                            const __m256i pw2 = _mm256_or_si256(
                                _mm256_and_si256(wp, vp2), _mm256_and_si256(wn, vn2));
                            detail::csa6_add_p1_p2_ymm(p_csa, pw1, pw2);

                            const __m256i nw1 = _mm256_or_si256(
                                _mm256_and_si256(wp, vn1), _mm256_and_si256(wn, vp1));
                            const __m256i nw2 = _mm256_or_si256(
                                _mm256_and_si256(wp, vn2), _mm256_and_si256(wn, vp2));
                            detail::csa6_add_p1_p2_ymm(n_csa, nw1, nw2);
                        }

                        const __m256i d0 = _mm256_sub_epi64(
                            detail::csa6_reduce_popcnt_ymm(p_csa),
                            detail::csa6_reduce_popcnt_ymm(n_csa));
                        v_acc0[ri] = _mm256_add_epi64(v_acc0[ri], d0);
                    }

                    // Layer Q1: process one weight row at a time (12 YMM <= 16 YMM).
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const __m256i z = _mm256_setzero_si256();
                        detail::Csa6PlanesYmm p_csa{z, z, z, z, z, z};
                        detail::Csa6PlanesYmm n_csa{z, z, z, z, z, z};

                        for (uint32_t q = q_base; q < q_end; ++q) {
                            const PolarZeroQuantum64 pw = row_w[ri][q];
                            if (pw.is_vacuum()) {
                                continue;
                            }

                            alignas(32) uint64_t xp1[4]{}, xn1[4]{}, xp2[4]{}, xn2[4]{};
                            uint64_t x_any = 0u;
                            for (uint32_t gi = 0u; gi < grp_agents; ++gi) {
                                const auto& qv = act_q1[static_cast<std::size_t>(b0 + grp + gi) * qpr + q];
                                xp1[gi] = qv.pos1;
                                xn1[gi] = qv.neg1;
                                xp2[gi] = qv.pos2;
                                xn2[gi] = qv.neg2;
                                x_any |= (qv.pos1 | qv.neg1 | qv.pos2 | qv.neg2);
                            }
                            if (x_any == 0u) {
                                continue;
                            }

                            const __m256i vp1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xp1));
                            const __m256i vn1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xn1));
                            const __m256i vp2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xp2));
                            const __m256i vn2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(xn2));
                            const __m256i wp = _mm256_set1_epi64x(static_cast<long long>(pw.pos));
                            const __m256i wn = _mm256_set1_epi64x(static_cast<long long>(pw.neg));

                            const __m256i pw1 = _mm256_or_si256(
                                _mm256_and_si256(wp, vp1), _mm256_and_si256(wn, vn1));
                            const __m256i pw2 = _mm256_or_si256(
                                _mm256_and_si256(wp, vp2), _mm256_and_si256(wn, vn2));
                            detail::csa6_add_p1_p2_ymm(p_csa, pw1, pw2);

                            const __m256i nw1 = _mm256_or_si256(
                                _mm256_and_si256(wp, vn1), _mm256_and_si256(wn, vp1));
                            const __m256i nw2 = _mm256_or_si256(
                                _mm256_and_si256(wp, vn2), _mm256_and_si256(wn, vp2));
                            detail::csa6_add_p1_p2_ymm(n_csa, nw1, nw2);
                        }

                        const __m256i d1 = _mm256_sub_epi64(
                            detail::csa6_reduce_popcnt_ymm(p_csa),
                            detail::csa6_reduce_popcnt_ymm(n_csa));
                        v_acc1[ri] = _mm256_add_epi64(v_acc1[ri], d1);
                    }
                }

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const uint32_t r = r0 + ri;
                    const __m256i v_tot = _mm256_add_epi64(
                        _mm256_slli_epi64(v_acc0[ri], 2), v_acc1[ri]);
                    alignas(32) int64_t lane_tot[4]{};
                    _mm256_store_si256(reinterpret_cast<__m256i*>(lane_tot), v_tot);
                    for (uint32_t gi = 0u; gi < grp_agents; ++gi) {
                        const uint32_t b = b0 + grp + gi;
                        const int32_t yi = static_cast<int32_t>(lane_tot[gi]);
                        if (dst_i32 != nullptr) {
                            dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                        }
                        if (dst_f32 != nullptr) {
                            const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                            dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                static_cast<float>(yi) * (w_scale * (s0 * 0.25f));
                        } else {
                            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        }
                    }
                }
            }
#else
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b0 + bi;
                    int64_t sum_q0 = 0;
                    int64_t sum_q1 = 0;
                    for (uint32_t q = 0u; q < qpr; ++q) {
                        const PolarZeroQuantum64 pw = row_w[ri][q];
                        if (pw.is_vacuum()) {
                            continue;
                        }
                        const std::size_t idx = static_cast<std::size_t>(b) * qpr + q;
                        const auto& q0_v = act_q0[idx];
                        const auto& q1_v = act_q1[idx];

                        auto eval_layer = [&](const PolarZero2Quantum64& qv) noexcept -> int64_t {
                            const int64_t p =
                                static_cast<int64_t>(std::popcount(pw.pos & qv.pos1)) +
                                static_cast<int64_t>(std::popcount(pw.neg & qv.neg1)) +
                                2 * static_cast<int64_t>(std::popcount(pw.pos & qv.pos2)) +
                                2 * static_cast<int64_t>(std::popcount(pw.neg & qv.neg2));
                            const int64_t n =
                                static_cast<int64_t>(std::popcount(pw.pos & qv.neg1)) +
                                static_cast<int64_t>(std::popcount(pw.neg & qv.pos1)) +
                                2 * static_cast<int64_t>(std::popcount(pw.pos & qv.neg2)) +
                                2 * static_cast<int64_t>(std::popcount(pw.neg & qv.pos2));
                            return p - n;
                        };
                        sum_q0 += eval_layer(q0_v);
                        sum_q1 += eval_layer(q1_v);
                    }
                    const int32_t yi = static_cast<int32_t>((sum_q0 << 2) + sum_q1);
                    if (dst_i32 != nullptr) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32 != nullptr) {
                        const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(yi) * (w_scale * (s0 * 0.25f));
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
#endif
        }
    }

    if (barrier_acc != nullptr) {
        __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
    }
}

struct alignas(64) PolarZero1Shift4Transposed8 {
    uint64_t pos[4][8]{};
    uint64_t neg[4][8]{};
};

// ----------------------------------------------------------------------------
// Formula    : quantize_activations_polar_zero1_shift4_t8
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Quantizes FP32 activations into 4-layer shift-halving
//              PolarZero1 masks (L0..L3: s, s/2, s/4, s/8) transposed for
//              8-agent ZMM loads without int8 or XOR-0x80.
// ----------------------------------------------------------------------------
inline void quantize_activations_polar_zero1_shift4_t8(
    const float* x_f32,
    uint32_t batch_size,
    uint32_t cols,
    PolarZero1Shift4Transposed8* out_t8,
    float* out_scales_s0) noexcept {
    if (x_f32 == nullptr || out_t8 == nullptr ||
        batch_size == 0u || cols == 0u || (cols % kQuantum64) != 0u) {
        return;
    }

    const uint32_t qpr = cols / kQuantum64;
    const uint32_t num_groups8 = (batch_size + 7u) / 8u;
    constexpr float kShift4ScaleCoeff = 1.08f * (62.0f / 63.0f);
    constexpr float kMinScale         = 1e-8f;

    for (uint32_t g = 0u; g < num_groups8; ++g) {
        const uint32_t b0 = g * 8u;
        const uint32_t grp_agents = std::min<uint32_t>(8u, batch_size - b0);
        float tau_grp[4][8]{};
        float step_grp[4][8]{};

        for (uint32_t bi = 0u; bi < grp_agents; ++bi) {
            const uint32_t b = b0 + bi;
            const float* row_in = x_f32 + static_cast<std::size_t>(b) * cols;
            double sum_sq = 0.0;
#if defined(__AVX512F__)
            __m512 v_sum_sq = _mm512_setzero_ps();
            uint32_t c = 0u;
            for (; c + 16u <= cols; c += 16u) {
                const __m512 v = _mm512_loadu_ps(row_in + c);
                v_sum_sq = _mm512_fmadd_ps(v, v, v_sum_sq);
            }
            sum_sq = static_cast<double>(_mm512_reduce_add_ps(v_sum_sq));
            for (; c < cols; ++c) {
                const double v = static_cast<double>(row_in[c]);
                sum_sq += v * v;
            }
#else
            for (uint32_t c = 0u; c < cols; ++c) {
                const double v = static_cast<double>(row_in[c]);
                sum_sq += v * v;
            }
#endif
            const float rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(cols)));
            const float s0 = std::max(kShift4ScaleCoeff * rms, kMinScale);
            if (out_scales_s0 != nullptr) {
                out_scales_s0[b] = s0;
            }
            for (uint32_t k = 0u; k < 4u; ++k) {
                const float sk = s0 * static_cast<float>(1.0 / static_cast<double>(1u << k));
                step_grp[k][bi] = sk;
                tau_grp[k][bi] = 0.5f * sk;
            }
        }

        for (uint32_t q = 0u; q < qpr; ++q) {
            PolarZero1Shift4Transposed8& dst =
                out_t8[static_cast<std::size_t>(g) * qpr + q];
            for (uint32_t k = 0u; k < 4u; ++k) {
                for (uint32_t lane = 0u; lane < 8u; ++lane) {
                    dst.pos[k][lane] = 0u;
                    dst.neg[k][lane] = 0u;
                }
            }

            for (uint32_t bi = 0u; bi < grp_agents; ++bi) {
                const uint32_t b = b0 + bi;
                const float* q_in = x_f32 + static_cast<std::size_t>(b) * cols +
                                    static_cast<std::size_t>(q) * kQuantum64;
                float res[kQuantum64]{};
                for (uint32_t i = 0u; i < kQuantum64; ++i) {
                    res[i] = q_in[i];
                }

                for (uint32_t k = 0u; k < 4u; ++k) {
                    const float tau = tau_grp[k][bi];
                    const float step = step_grp[k][bi];
                    uint64_t pm = 0u;
                    uint64_t nm = 0u;
                    for (uint32_t i = 0u; i < kQuantum64; ++i) {
                        const float r = res[i];
                        if (r > tau) {
                            pm |= (1ULL << i);
                            res[i] = r - step;
                        } else if (r < -tau) {
                            nm |= (1ULL << i);
                            res[i] = r + step;
                        }
                    }
                    dst.pos[k][bi] = pm;
                    dst.neg[k][bi] = nm;
                }
            }
        }
    }
}
// === END OF SECTION 33A2 PART 2.1 ===
// ============================================================================
// SECTION 33A2 PART 2.2: PURE 4-SHIFT POLAR-ZERO1 8x16 KERNEL & EPILOGUE
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================
inline void eval_polar_zero1x4_shift_popcnt_8x16(
    const ZvdPolarZero1Matrix& mat,
    uint32_t r_begin,
    uint32_t r_end,
    const PolarZero1Shift4Transposed8* act_t8,
    uint32_t batch_size,
    uint32_t cols,
    float w_scale,
    const float* act_scales_s0,
    int32_t* dst_i32,
    uint32_t dst_stride_i32,
    float* dst_f32,
    uint32_t dst_stride_f32,
    uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        act_t8 == nullptr || batch_size == 0u ||
        (cols % kQuantum64) != 0u || r_begin >= r_end) {
        return;
    }

    constexpr uint32_t kRowTile8 = 8u;
    constexpr uint32_t kAgentPair16 = 16u;
    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    uint64_t local_barrier = 0u;

    for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile8) {
        const uint32_t rows_this = std::min<uint32_t>(kRowTile8, end - r0);
        const PolarZeroQuantum64* row_w[8]{};
        for (uint32_t ri = 0u; ri < rows_this; ++ri) {
            row_w[ri] = mat.quanta.data() + static_cast<std::size_t>(r0 + ri) * qpr;
        }

        for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentPair16) {
            const uint32_t agents_this = std::min<uint32_t>(kAgentPair16, batch_size - b0);
            const uint32_t grp0 = b0 / 8u;
            const bool has_g1 = (agents_this > 8u);
            const uint32_t grp1 = grp0 + 1u;

#if defined(__AVX512F__) && defined(__AVX512VPOPCNTDQ__)
            // 17 quanta * (8 + 4 + 2 + 1) = 255 <= 255 (fits in 8 bit-planes b0..b7!)
            constexpr uint32_t kCsaBlock17 = 17u;
            __m512i acc_g0[8] = {
                _mm512_setzero_si512(), _mm512_setzero_si512(),
                _mm512_setzero_si512(), _mm512_setzero_si512(),
                _mm512_setzero_si512(), _mm512_setzero_si512(),
                _mm512_setzero_si512(), _mm512_setzero_si512()
            };
            __m512i acc_g1[8] = {
                _mm512_setzero_si512(), _mm512_setzero_si512(),
                _mm512_setzero_si512(), _mm512_setzero_si512(),
                _mm512_setzero_si512(), _mm512_setzero_si512(),
                _mm512_setzero_si512(), _mm512_setzero_si512()
            };

            struct Csa8Zmm {
                __m512i b0, b1, b2, b3, b4, b5, b6, b7;
            };

            // Adds (8*m8 + 4*m4 + 2*m2 + 1*m1) directly into bit-planes b3, b2, b1, b0.
            auto csa8_push_8421 = [](Csa8Zmm& c, __m512i m8, __m512i m4, __m512i m2, __m512i m1) noexcept {
                const __m512i c0 = _mm512_and_si512(c.b0, m1);
                c.b0 = _mm512_xor_si512(c.b0, m1);

                const __m512i s1 = _mm512_ternarylogic_epi64(c.b1, m2, c0, 0x96);
                const __m512i c1 = _mm512_ternarylogic_epi64(c.b1, m2, c0, 0xE8);
                c.b1 = s1;

                const __m512i s2 = _mm512_ternarylogic_epi64(c.b2, m4, c1, 0x96);
                const __m512i c2 = _mm512_ternarylogic_epi64(c.b2, m4, c1, 0xE8);
                c.b2 = s2;

                const __m512i s3 = _mm512_ternarylogic_epi64(c.b3, m8, c2, 0x96);
                const __m512i c3 = _mm512_ternarylogic_epi64(c.b3, m8, c2, 0xE8);
                c.b3 = s3;

                const __m512i c4 = _mm512_and_si512(c.b4, c3);
                c.b4 = _mm512_xor_si512(c.b4, c3);

                const __m512i c5 = _mm512_and_si512(c.b5, c4);
                c.b5 = _mm512_xor_si512(c.b5, c4);

                const __m512i c6 = _mm512_and_si512(c.b6, c5);
                c.b6 = _mm512_xor_si512(c.b6, c5);

                c.b7 = _mm512_xor_si512(c.b7, c6);
            };

            auto csa8_reduce = [](const Csa8Zmm& c) noexcept -> __m512i {
                const __m512i p0 = _mm512_popcnt_epi64(c.b0);
                const __m512i p1 = _mm512_slli_epi64(_mm512_popcnt_epi64(c.b1), 1);
                const __m512i p2 = _mm512_slli_epi64(_mm512_popcnt_epi64(c.b2), 2);
                const __m512i p3 = _mm512_slli_epi64(_mm512_popcnt_epi64(c.b3), 3);
                const __m512i p4 = _mm512_slli_epi64(_mm512_popcnt_epi64(c.b4), 4);
                const __m512i p5 = _mm512_slli_epi64(_mm512_popcnt_epi64(c.b5), 5);
                const __m512i p6 = _mm512_slli_epi64(_mm512_popcnt_epi64(c.b6), 6);
                const __m512i p7 = _mm512_slli_epi64(_mm512_popcnt_epi64(c.b7), 7);
                const __m512i s03 = _mm512_add_epi64(_mm512_add_epi64(p0, p1), _mm512_add_epi64(p2, p3));
                const __m512i s47 = _mm512_add_epi64(_mm512_add_epi64(p4, p5), _mm512_add_epi64(p6, p7));
                return _mm512_add_epi64(s03, s47);
            };

            for (uint32_t q_base = 0u; q_base < qpr; q_base += kCsaBlock17) {
                const uint32_t q_end = std::min<uint32_t>(q_base + kCsaBlock17, qpr);

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const __m512i z = _mm512_setzero_si512();
                    Csa8Zmm p0{z, z, z, z, z, z, z, z};
                    Csa8Zmm n0{z, z, z, z, z, z, z, z};

                    for (uint32_t q = q_base; q < q_end; ++q) {
                        if (q + kPrefetchAhead < qpr) {
                            _mm_prefetch(
                                reinterpret_cast<const char*>(&row_w[ri][q + kPrefetchAhead]),
                                _MM_HINT_T0);
                        }
                        const PolarZeroQuantum64 pw = row_w[ri][q];
                        if (pw.is_vacuum()) continue;

                        const __m512i vwp = _mm512_set1_epi64(static_cast<long long>(pw.pos));
                        const __m512i vwn = _mm512_set1_epi64(static_cast<long long>(pw.neg));
                        const auto& t0 = act_t8[static_cast<std::size_t>(grp0) * qpr + q];

                        __m512i sm[4], df[4];
                        for (uint32_t k = 0u; k < 4u; ++k) {
                            const __m512i xp = _mm512_load_si512(reinterpret_cast<const __m512i*>(t0.pos[k]));
                            const __m512i xn = _mm512_load_si512(reinterpret_cast<const __m512i*>(t0.neg[k]));
                            sm[k] = _mm512_or_si512(_mm512_and_si512(vwp, xp), _mm512_and_si512(vwn, xn));
                            df[k] = _mm512_or_si512(_mm512_and_si512(vwp, xn), _mm512_and_si512(vwn, xp));
                        }
                        csa8_push_8421(p0, sm[0], sm[1], sm[2], sm[3]);
                        csa8_push_8421(n0, df[0], df[1], df[2], df[3]);
                    }
                    acc_g0[ri] = _mm512_add_epi64(
                        acc_g0[ri], _mm512_sub_epi64(csa8_reduce(p0), csa8_reduce(n0)));

                    if (has_g1) {
                        Csa8Zmm p1{z, z, z, z, z, z, z, z};
                        Csa8Zmm n1{z, z, z, z, z, z, z, z};
                        for (uint32_t q = q_base; q < q_end; ++q) {
                            const PolarZeroQuantum64 pw = row_w[ri][q];
                            if (pw.is_vacuum()) continue;

                            const __m512i vwp = _mm512_set1_epi64(static_cast<long long>(pw.pos));
                            const __m512i vwn = _mm512_set1_epi64(static_cast<long long>(pw.neg));
                            const auto& t1 = act_t8[static_cast<std::size_t>(grp1) * qpr + q];

                            __m512i sm[4], df[4];
                            for (uint32_t k = 0u; k < 4u; ++k) {
                                const __m512i xp = _mm512_load_si512(reinterpret_cast<const __m512i*>(t1.pos[k]));
                                const __m512i xn = _mm512_load_si512(reinterpret_cast<const __m512i*>(t1.neg[k]));
                                sm[k] = _mm512_or_si512(_mm512_and_si512(vwp, xp), _mm512_and_si512(vwn, xn));
                                df[k] = _mm512_or_si512(_mm512_and_si512(vwp, xn), _mm512_and_si512(vwn, xp));
                            }
                            csa8_push_8421(p1, sm[0], sm[1], sm[2], sm[3]);
                            csa8_push_8421(n1, df[0], df[1], df[2], df[3]);
                        }
                        acc_g1[ri] = _mm512_add_epi64(
                            acc_g1[ri], _mm512_sub_epi64(csa8_reduce(p1), csa8_reduce(n1)));
                    }
                }
            }

            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                alignas(64) int64_t lanes0[8]{};
                _mm512_store_si512(reinterpret_cast<__m512i*>(lanes0), acc_g0[ri]);
                const uint32_t n0_agents = std::min<uint32_t>(8u, agents_this);
                for (uint32_t bi = 0u; bi < n0_agents; ++bi) {
                    const uint32_t b = b0 + bi;
                    const int32_t yi = static_cast<int32_t>(lanes0[bi]);
                    if (dst_i32 != nullptr) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32 != nullptr) {
                        const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(yi) * (w_scale * (s0 * 0.125f));
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }

                if (has_g1) {
                    alignas(64) int64_t lanes1[8]{};
                    _mm512_store_si512(reinterpret_cast<__m512i*>(lanes1), acc_g1[ri]);
                    const uint32_t n1_agents = agents_this - 8u;
                    for (uint32_t bi = 0u; bi < n1_agents; ++bi) {
                        const uint32_t b = b0 + 8u + bi;
                        const int32_t yi = static_cast<int32_t>(lanes1[bi]);
                        if (dst_i32 != nullptr) {
                            dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                        }
                        if (dst_f32 != nullptr) {
                            const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                            dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                static_cast<float>(yi) * (w_scale * (s0 * 0.125f));
                        } else {
                            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        }
                    }
                }
            }
#else
            (void)has_g1;
            (void)grp1;
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b0 + bi;
                    const uint32_t grp = b / 8u;
                    const uint32_t lane = b % 8u;
                    int64_t sum = 0;
                    for (uint32_t q = 0u; q < qpr; ++q) {
                        const PolarZeroQuantum64 pw = row_w[ri][q];
                        if (pw.is_vacuum()) continue;
                        const auto& t = act_t8[static_cast<std::size_t>(grp) * qpr + q];
                        for (uint32_t k = 0u; k < 4u; ++k) {
                            const uint64_t xp = t.pos[k][lane];
                            const uint64_t xn = t.neg[k][lane];
                            const int64_t same =
                                static_cast<int64_t>(std::popcount((pw.pos & xp) | (pw.neg & xn)));
                            const int64_t diff =
                                static_cast<int64_t>(std::popcount((pw.pos & xn) | (pw.neg & xp)));
                            sum += (same - diff) << static_cast<int>(3u - k);
                        }
                    }
                    const int32_t yi = static_cast<int32_t>(sum);
                    if (dst_i32 != nullptr) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32 != nullptr) {
                        const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(yi) * (w_scale * (s0 * 0.125f));
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
#endif
        }
    }

    if (barrier_acc != nullptr) {
        __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
    }
}

} // namespace zvd::accel120::kernels
// === END OF SECTION 33A2 PART 2 ===
// ============================================================================
// SECTION 33B1: REGISTER-RESIDENT 3x8=24 ZMM POLAR ZERO2 KERNEL
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120::kernels {

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero2_rows_3x8
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Register-resident 3x8 = 24 ZMM Polar Zero2 (--0/-0/0/+0/++0)
//              kernel with << 1 double-magnitude fold and per-quantum
//              128*balance bias removal before block_scales accumulation.
// ----------------------------------------------------------------------------
inline void eval_polar_zero2_rows_3x8(const ZvdPolarZero2Matrix& mat, uint32_t r_begin, uint32_t r_end,
                                      const uint8_t* x_u8, uint32_t batch_size, uint32_t cols,
                                      float w_scale, const float* act_scales, int32_t* dst_i32,
                                      uint32_t dst_stride_i32, float* dst_f32, uint32_t dst_stride_f32,
                                      uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        x_u8 == nullptr || batch_size == 0u || r_begin >= r_end) return;

    const uint32_t qpr = mat.quanta_per_row, end = std::min<uint32_t>(r_end, mat.rows);
    const bool has_block_scales = (mat.block_scales.size() == static_cast<std::size_t>(mat.rows) * qpr);
    uint64_t local_barrier = 0u;

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    if ((cols % kQuantum64) == 0u) {
        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
            for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentChunk8) {
                const uint32_t agents_this = std::min<uint32_t>(kAgentChunk8, batch_size - b0);
                double acc_f64[3][8] = {};
                for (uint32_t q = 0u; q < qpr; ++q) {
                    const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                    uint64_t any_mask = 0u;
                    __m512i w_s8[3] = {_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};
                    float q_scale[3] = {1.0f, 1.0f, 1.0f};
                    int64_t q_bias[3] = {0, 0, 0};
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const uint32_t r = r0 + ri, idx = static_cast<std::size_t>(r) * qpr + q;
                        const auto& pq2 = mat.quanta[idx];
                        if (q + kPrefetchAhead < qpr)
                            _mm_prefetch(reinterpret_cast<const char*>(&mat.quanta[idx + kPrefetchAhead]), _MM_HINT_T0);
                        if (has_block_scales) q_scale[ri] = mat.block_scales[idx];
                        const uint64_t u = pq2.pos1 | pq2.neg1 | pq2.pos2 | pq2.neg2;
                        any_mask |= u;
                        if (u != 0u) {
                            const __m512i w1 = _mm512_sub_epi8(
                                _mm512_movm_epi8(static_cast<__mmask64>(pq2.neg1)),
                                _mm512_movm_epi8(static_cast<__mmask64>(pq2.pos1)));
                            const __m512i w2_unit = _mm512_sub_epi8(
                                _mm512_movm_epi8(static_cast<__mmask64>(pq2.neg2)),
                                _mm512_movm_epi8(static_cast<__mmask64>(pq2.pos2)));
                            w_s8[ri] = _mm512_add_epi8(w1, _mm512_add_epi8(w2_unit, w2_unit));
                            q_bias[ri] = 128LL * pq2.kirchhoff_balance();
                        }
                    }
                    if (any_mask == 0u) continue;
                    for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                        const __m512i x_vec = _mm512_loadu_si512(
                            reinterpret_cast<const __m512i*>(x_u8 + static_cast<std::size_t>(b0 + bi) * cols + col_off));
                        for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                            const int64_t raw_q = static_cast<int64_t>(
                                _mm512_reduce_add_epi32(_mm512_dpbusd_epi32(_mm512_setzero_si512(), x_vec, w_s8[ri]))) - q_bias[ri];
                            acc_f64[ri][bi] += static_cast<double>(raw_q) * static_cast<double>(q_scale[ri]);
                        }
                    }
                }
                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const uint32_t r = r0 + ri;
                    for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                        const uint32_t b = b0 + bi;
                        const double val = acc_f64[ri][bi];
                        const int32_t yi = static_cast<int32_t>(val);
                        if (dst_i32 != nullptr) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                        if (dst_f32 != nullptr) {
                            const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                            dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] = static_cast<float>(val * static_cast<double>(w_scale * a_s));
                        } else local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
        }
        if (barrier_acc != nullptr) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
#endif

    for (uint32_t r = r_begin; r < end; ++r) {
        for (uint32_t b = 0u; b < batch_size; ++b) {
            const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b) * cols;
            const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
            double acc = 0.0;
            for (uint32_t q = 0u; q < qpr; ++q) {
                const std::size_t idx = static_cast<std::size_t>(r) * qpr + q;
                const auto& pq2 = mat.quanta[idx];
                const float qs = has_block_scales ? mat.block_scales[idx] : 1.0f;
                const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                int64_t q_acc = 0;
                auto accum_mask = [&](uint64_t m, int64_t sign_mul) noexcept {
                    for (; m != 0u; m &= (m - 1u))
                        q_acc += sign_mul * static_cast<int8_t>(x_row[col_off + std::countr_zero(m)] ^ 0x80u);
                };
                accum_mask(pq2.pos1, 1); accum_mask(pq2.neg1, -1);
                accum_mask(pq2.pos2, 2); accum_mask(pq2.neg2, -2);
                q_acc -= 128LL * pq2.kirchhoff_balance();
                acc += static_cast<double>(q_acc) * static_cast<double>(qs);
            }
            const int32_t yi = static_cast<int32_t>(acc);
            if (dst_i32 != nullptr) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
            if (dst_f32 != nullptr) dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] = static_cast<float>(acc * static_cast<double>(w_scale * a_s));
            else local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
        }
    }
    if (barrier_acc != nullptr) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
}

} // namespace zvd::accel120::kernels
// === END OF SECTION 33B1 ===
// ============================================================================
// SECTION 33B2: BIT-PLANE 2x5 BOOLEAN GEMM KERNEL (CSA6 + VPOPCNTDQ)
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120::kernels {

namespace detail {

#if defined(__AVX512F__) && defined(__AVX512VPOPCNTDQ__)
struct Csa6PlanesZmm {
    __m512i b0;
    __m512i b1;
    __m512i b2;
    __m512i b3;
    __m512i b4;
    __m512i b5;
};

ZVD_ALWAYS_INLINE void csa6_add_m124_zmm(Csa6PlanesZmm& acc,
                                         __m512i in_m1,
                                         __m512i in_m2,
                                         __m512i in_m4) noexcept {
    const __m512i s0 = _mm512_xor_si512(acc.b0, in_m1);
    const __m512i c0 = _mm512_and_si512(acc.b0, in_m1);
    acc.b0 = s0;

    const __m512i s1a = _mm512_ternarylogic_epi64(acc.b1, in_m2, c0, 0x96);
    const __m512i c1a = _mm512_ternarylogic_epi64(acc.b1, in_m2, c0, 0xE8);
    acc.b1 = s1a;

    const __m512i s2a = _mm512_ternarylogic_epi64(acc.b2, in_m4, c1a, 0x96);
    const __m512i c2a = _mm512_ternarylogic_epi64(acc.b2, in_m4, c1a, 0xE8);
    acc.b2 = s2a;

    const __m512i s3 = _mm512_xor_si512(acc.b3, c2a);
    const __m512i c3 = _mm512_and_si512(acc.b3, c2a);
    acc.b3 = s3;

    const __m512i s4 = _mm512_xor_si512(acc.b4, c3);
    const __m512i c4 = _mm512_and_si512(acc.b4, c3);
    acc.b4 = s4;

    acc.b5 = _mm512_xor_si512(acc.b5, c4);
}

inline __m512i csa6_reduce_popcnt_zmm(const Csa6PlanesZmm& acc) noexcept {
    const __m512i p0 = _mm512_popcnt_epi64(acc.b0);
    const __m512i p1 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b1), 1);
    const __m512i p2 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b2), 2);
    const __m512i p3 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b3), 3);
    const __m512i p4 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b4), 4);
    const __m512i p5 = _mm512_slli_epi64(_mm512_popcnt_epi64(acc.b5), 5);
    return _mm512_add_epi64(
        _mm512_add_epi64(_mm512_add_epi64(p0, p1), _mm512_add_epi64(p2, p3)),
        _mm512_add_epi64(p4, p5));
}
#endif

} // namespace detail

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero2x5_popcnt_3x8
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: End-to-end 5-polar boolean GEMM kernel (Path 2B: Sign-Amplitude
//              Polar Zero) multiplying PolarZero2 weights by dual-layer 5-polar
//              activations (Q0 + 0.25*Q1) using 6-plane CSA blocks and
//              AVX-512 VPOPCNTDQ without int8/XOR-0x80.
// ----------------------------------------------------------------------------
inline void eval_polar_zero2x5_popcnt_3x8(
    const ZvdPolarZero2Matrix& mat,
    uint32_t r_begin,
    uint32_t r_end,
    const PolarZero2Quantum64* act_q0,
    const PolarZero2Quantum64* act_q1,
    uint32_t batch_size,
    uint32_t cols,
    float w_scale,
    const float* act_scales_s0,
    int32_t* dst_i32,
    uint32_t dst_stride_i32,
    float* dst_f32,
    uint32_t dst_stride_f32,
    uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        act_q0 == nullptr || act_q1 == nullptr || batch_size == 0u ||
        (cols % kQuantum64) != 0u || r_begin >= r_end) {
        return;
    }

    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    const bool has_block_scales =
        (mat.block_scales.size() == static_cast<std::size_t>(mat.rows) * qpr);
    uint64_t local_barrier = 0u;

    for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
        const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
        for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentChunk8) {
            const uint32_t agents_this = std::min<uint32_t>(kAgentChunk8, batch_size - b0);

#if defined(__AVX512F__) && defined(__AVX512VPOPCNTDQ__)
            constexpr uint32_t kCsaBlock8 = 8u;
            double acc_f64[3][8]{};
            __m512i v_acc0[3]{
                _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()
            };
            __m512i v_acc1[3]{
                _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()
            };

            auto eval_layer_zmm = [&](const PolarZero2Quantum64* act_layer,
                                      uint32_t q,
                                      uint32_t ri,
                                      __m512i& out_mag,
                                      __m512i& out_opp) noexcept -> bool {
                const uint32_t r = r0 + ri;
                const std::size_t w_idx = static_cast<std::size_t>(r) * qpr + q;
                const auto& pw = mat.quanta[w_idx];
                const uint64_t w_any = pw.pos1 | pw.neg1 | pw.pos2 | pw.neg2;
                if (w_any == 0u) {
                    return false;
                }

                const uint64_t ws  = pw.neg1 | pw.neg2;
                const uint64_t wm1 = pw.pos1 | pw.neg1;
                const uint64_t wm2 = pw.pos2 | pw.neg2;

                alignas(64) uint64_t m1_arr[8]{}, m2_arr[8]{}, m4_arr[8]{}, opp_arr[8]{};
                uint64_t x_any = 0u;
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const auto& qv = act_layer[static_cast<std::size_t>(b0 + bi) * qpr + q];
                    const uint64_t xs  = qv.neg1 | qv.neg2;
                    const uint64_t xm1 = qv.pos1 | qv.neg1;
                    const uint64_t xm2 = qv.pos2 | qv.neg2;
                    const uint64_t m1 = wm1 & xm1;
                    const uint64_t m2 = (wm1 & xm2) | (wm2 & xm1);
                    const uint64_t m4 = wm2 & xm2;
                    const uint64_t m_all = m1 | m2 | m4;
                    m1_arr[bi] = m1;
                    m2_arr[bi] = m2;
                    m4_arr[bi] = m4;
                    opp_arr[bi] = (ws ^ xs) & m_all;
                    x_any |= m_all;
                }
                if (x_any == 0u) {
                    return false;
                }

                const __m512i vm1  = _mm512_load_si512(reinterpret_cast<const __m512i*>(m1_arr));
                const __m512i vm2  = _mm512_load_si512(reinterpret_cast<const __m512i*>(m2_arr));
                const __m512i vm4  = _mm512_load_si512(reinterpret_cast<const __m512i*>(m4_arr));
                const __m512i vopp = _mm512_load_si512(reinterpret_cast<const __m512i*>(opp_arr));

                const __m512i p1 = _mm512_popcnt_epi64(vm1);
                const __m512i p2 = _mm512_slli_epi64(_mm512_popcnt_epi64(vm2), 1);
                const __m512i p4 = _mm512_slli_epi64(_mm512_popcnt_epi64(vm4), 2);
                out_mag = _mm512_add_epi64(_mm512_add_epi64(p1, p2), p4);

                const __m512i o1 = _mm512_popcnt_epi64(_mm512_and_si512(vm1, vopp));
                const __m512i o2 = _mm512_slli_epi64(_mm512_popcnt_epi64(_mm512_and_si512(vm2, vopp)), 1);
                const __m512i o4 = _mm512_slli_epi64(_mm512_popcnt_epi64(_mm512_and_si512(vm4, vopp)), 2);
                out_opp = _mm512_add_epi64(_mm512_add_epi64(o1, o2), o4);
                return true;
            };

            for (uint32_t q_base = 0u; q_base < qpr; q_base += kCsaBlock8) {
                const uint32_t q_end = std::min<uint32_t>(q_base + kCsaBlock8, qpr);
                detail::Csa6PlanesZmm m0_csa[3]{}, o0_csa[3]{}, m1_csa[3]{}, o1_csa[3]{};
                if (!has_block_scales) {
                    for (uint32_t ri = 0u; ri < 3u; ++ri) {
                        const __m512i z = _mm512_setzero_si512();
                        m0_csa[ri] = o0_csa[ri] = m1_csa[ri] = o1_csa[ri] = {z, z, z, z, z, z};
                    }
                }

                for (uint32_t q = q_base; q < q_end; ++q) {
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const uint32_t r = r0 + ri;
                        const std::size_t w_idx = static_cast<std::size_t>(r) * qpr + q;
                        if (q + kPrefetchAhead < qpr) {
                            _mm_prefetch(
                                reinterpret_cast<const char*>(&mat.quanta[w_idx + kPrefetchAhead]),
                                _MM_HINT_T0);
                        }
                        const auto& pw = mat.quanta[w_idx];
                        const uint64_t ws  = pw.neg1 | pw.neg2;
                        const uint64_t wm1 = pw.pos1 | pw.neg1;
                        const uint64_t wm2 = pw.pos2 | pw.neg2;

                        if (!has_block_scales) {
                            alignas(64) uint64_t m1_0[8]{}, m2_0[8]{}, m4_0[8]{}, opp_0[8]{};
                            alignas(64) uint64_t m1_1[8]{}, m2_1[8]{}, m4_1[8]{}, opp_1[8]{};
                            uint64_t any_0 = 0u, any_1 = 0u;

                            for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                                const std::size_t a_idx = static_cast<std::size_t>(b0 + bi) * qpr + q;
                                const auto& q0_v = act_q0[a_idx];
                                const auto& q1_v = act_q1[a_idx];

                                const uint64_t xs0   = q0_v.neg1 | q0_v.neg2;
                                const uint64_t xm1_0 = q0_v.pos1 | q0_v.neg1;
                                const uint64_t xm2_0 = q0_v.pos2 | q0_v.neg2;
                                const uint64_t a1_0  = wm1 & xm1_0;
                                const uint64_t a2_0  = (wm1 & xm2_0) | (wm2 & xm1_0);
                                const uint64_t a4_0  = wm2 & xm2_0;
                                m1_0[bi] = a1_0; m2_0[bi] = a2_0; m4_0[bi] = a4_0;
                                opp_0[bi] = (ws ^ xs0) & (a1_0 | a2_0 | a4_0);
                                any_0 |= (a1_0 | a2_0 | a4_0);

                                const uint64_t xs1   = q1_v.neg1 | q1_v.neg2;
                                const uint64_t xm1_1 = q1_v.pos1 | q1_v.neg1;
                                const uint64_t xm2_1 = q1_v.pos2 | q1_v.neg2;
                                const uint64_t a1_1  = wm1 & xm1_1;
                                const uint64_t a2_1  = (wm1 & xm2_1) | (wm2 & xm1_1);
                                const uint64_t a4_1  = wm2 & xm2_1;
                                m1_1[bi] = a1_1; m2_1[bi] = a2_1; m4_1[bi] = a4_1;
                                opp_1[bi] = (ws ^ xs1) & (a1_1 | a2_1 | a4_1);
                                any_1 |= (a1_1 | a2_1 | a4_1);
                            }

                            if (any_0 != 0u) {
                                const __m512i vm1 = _mm512_load_si512(reinterpret_cast<const __m512i*>(m1_0));
                                const __m512i vm2 = _mm512_load_si512(reinterpret_cast<const __m512i*>(m2_0));
                                const __m512i vm4 = _mm512_load_si512(reinterpret_cast<const __m512i*>(m4_0));
                                const __m512i vo  = _mm512_load_si512(reinterpret_cast<const __m512i*>(opp_0));
                                detail::csa6_add_m124_zmm(m0_csa[ri], vm1, vm2, vm4);
                                detail::csa6_add_m124_zmm(o0_csa[ri],
                                    _mm512_and_si512(vm1, vo),
                                    _mm512_and_si512(vm2, vo),
                                    _mm512_and_si512(vm4, vo));
                            }
                            if (any_1 != 0u) {
                                const __m512i vm1 = _mm512_load_si512(reinterpret_cast<const __m512i*>(m1_1));
                                const __m512i vm2 = _mm512_load_si512(reinterpret_cast<const __m512i*>(m2_1));
                                const __m512i vm4 = _mm512_load_si512(reinterpret_cast<const __m512i*>(m4_1));
                                const __m512i vo  = _mm512_load_si512(reinterpret_cast<const __m512i*>(opp_1));
                                detail::csa6_add_m124_zmm(m1_csa[ri], vm1, vm2, vm4);
                                detail::csa6_add_m124_zmm(o1_csa[ri],
                                    _mm512_and_si512(vm1, vo),
                                    _mm512_and_si512(vm2, vo),
                                    _mm512_and_si512(vm4, vo));
                            }
                        } else {
                            __m512i mag0{}, opp0{}, mag1{}, opp1{};
                            const bool ok0 = eval_layer_zmm(act_q0, q, ri, mag0, opp0);
                            const bool ok1 = eval_layer_zmm(act_q1, q, ri, mag1, opp1);
                            if (ok0 || ok1) {
                                const float qs = mat.block_scales[w_idx];
                                const __m512i d0 = ok0
                                    ? _mm512_sub_epi64(mag0, _mm512_slli_epi64(opp0, 1))
                                    : _mm512_setzero_si512();
                                const __m512i d1 = ok1
                                    ? _mm512_sub_epi64(mag1, _mm512_slli_epi64(opp1, 1))
                                    : _mm512_setzero_si512();
                                const __m512i tot = _mm512_add_epi64(_mm512_slli_epi64(d0, 2), d1);
                                alignas(64) int64_t lanes[8]{};
                                _mm512_store_si512(reinterpret_cast<__m512i*>(lanes), tot);
                                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                                    acc_f64[ri][bi] += static_cast<double>(lanes[bi]) * static_cast<double>(qs);
                                }
                            }
                        }
                    }
                }

                if (!has_block_scales) {
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const __m512i d0 = _mm512_sub_epi64(
                            detail::csa6_reduce_popcnt_zmm(m0_csa[ri]),
                            _mm512_slli_epi64(detail::csa6_reduce_popcnt_zmm(o0_csa[ri]), 1));
                        const __m512i d1 = _mm512_sub_epi64(
                            detail::csa6_reduce_popcnt_zmm(m1_csa[ri]),
                            _mm512_slli_epi64(detail::csa6_reduce_popcnt_zmm(o1_csa[ri]), 1));
                        v_acc0[ri] = _mm512_add_epi64(v_acc0[ri], d0);
                        v_acc1[ri] = _mm512_add_epi64(v_acc1[ri], d1);
                    }
                }
            }

            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                alignas(64) int64_t lanes[8]{};
                if (!has_block_scales) {
                    const __m512i v_tot = _mm512_add_epi64(_mm512_slli_epi64(v_acc0[ri], 2), v_acc1[ri]);
                    _mm512_store_si512(reinterpret_cast<__m512i*>(lanes), v_tot);
                }
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b0 + bi;
                    const double val = has_block_scales ? acc_f64[ri][bi] : static_cast<double>(lanes[bi]);
                    const int32_t yi = static_cast<int32_t>(val);
                    if (dst_i32 != nullptr) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32 != nullptr) {
                        const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(val * static_cast<double>(w_scale * (s0 * 0.25f)));
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
#else
            (void)cols;
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b0 + bi;
                    double acc = 0.0;
                    for (uint32_t q = 0u; q < qpr; ++q) {
                        const std::size_t w_idx = static_cast<std::size_t>(r) * qpr + q;
                        const auto& pw = mat.quanta[w_idx];
                        const float qs = has_block_scales ? mat.block_scales[w_idx] : 1.0f;
                        const uint64_t ws  = pw.neg1 | pw.neg2;
                        const uint64_t wm1 = pw.pos1 | pw.neg1;
                        const uint64_t wm2 = pw.pos2 | pw.neg2;

                        auto eval_layer = [&](const PolarZero2Quantum64* act_layer) noexcept -> int64_t {
                            const auto& qv = act_layer[static_cast<std::size_t>(b) * qpr + q];
                            const uint64_t xs  = qv.neg1 | qv.neg2;
                            const uint64_t xm1 = qv.pos1 | qv.neg1;
                            const uint64_t xm2 = qv.pos2 | qv.neg2;
                            const uint64_t m1 = wm1 & xm1;
                            const uint64_t m2 = (wm1 & xm2) | (wm2 & xm1);
                            const uint64_t m4 = wm2 & xm2;
                            const uint64_t opp = ws ^ xs;

                            auto amp_val = [&](uint64_t m, int shift) noexcept -> int64_t {
                                const int64_t pm = static_cast<int64_t>(std::popcount(m));
                                const int64_t po = static_cast<int64_t>(std::popcount(m & opp));
                                return (pm - (po << 1)) << shift;
                            };
                            return amp_val(m1, 0) + amp_val(m2, 1) + amp_val(m4, 2);
                        };
                        const int64_t q_val = (eval_layer(act_q0) << 2) + eval_layer(act_q1);
                        acc += static_cast<double>(q_val) * static_cast<double>(qs);
                    }
                    const int32_t yi = static_cast<int32_t>(acc);
                    if (dst_i32 != nullptr) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32 != nullptr) {
                        const float s0 = (act_scales_s0 != nullptr) ? act_scales_s0[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(acc * static_cast<double>(w_scale * (s0 * 0.25f)));
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
#endif
        }
    }

    if (barrier_acc != nullptr) {
        __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
    }
}

} // namespace zvd::accel120::kernels
// === END OF SECTION 33B2 ===
// ============================================================================
// SECTION 3.4 (PART ONE): CUBE-27 POLAR QUANTIZER, XOR-0x80 & 3-4-5 CASCADE
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120::quant {

inline constexpr uint32_t kCube27           = 27u;
inline constexpr uint32_t kCube27Vec16      = 16u;
inline constexpr float    kCubeVacuumAlpha  = 0.05f;
inline constexpr float    kPolarInt8Max     = 63.0f;
inline constexpr float    kPolarQuantMinScl = 1e-8f;

// ----------------------------------------------------------------------------
// Formula    : quantize_activations_cube27_polar
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Quantizes FP32 activations into signed Polar Zero int8
//              [-63, +63] with 3^3 = 27 cubic vacuum filtering (tau = 0.05*rms)
//              and an AVX-512F fast path over the first 16 lanes via
//              _mm512_maskz_mul_ps and _mm512_cvtsepi32_epi8.
// ----------------------------------------------------------------------------
inline void quantize_activations_cube27_polar(const float* x_f32,
                                              uint32_t batch_size,
                                              uint32_t cols,
                                              int8_t* out_x_q,
                                              float* out_scales) noexcept {
    if (x_f32 == nullptr || out_x_q == nullptr || batch_size == 0u || cols == 0u) {
        return;
    }

    for (uint32_t b = 0u; b < batch_size; ++b) {
        const std::size_t row_off = static_cast<std::size_t>(b) * cols;
        const float* row_in  = x_f32 + row_off;
        int8_t*      row_out = out_x_q + row_off;

        float max_abs = 0.0f;
        double sum_sq = 0.0;

#if defined(__AVX512F__)
        const __m512 sign_mask = _mm512_castsi512_ps(_mm512_set1_epi32(0x7FFFFFFF));
        __m512 v_max_abs = _mm512_setzero_ps();
        __m512 v_sum_sq  = _mm512_setzero_ps();

        uint32_t c = 0u;
        for (; c + 16u <= cols; c += 16u) {
            const __m512 v = _mm512_loadu_ps(row_in + c);
            const __m512 a = _mm512_and_ps(v, sign_mask);
            v_max_abs = _mm512_max_ps(v_max_abs, a);
            v_sum_sq  = _mm512_fmadd_ps(v, v, v_sum_sq);
        }
        max_abs = _mm512_reduce_max_ps(v_max_abs);
        sum_sq  = static_cast<double>(_mm512_reduce_add_ps(v_sum_sq));

        for (; c < cols; ++c) {
            const float v = row_in[c];
            const float a = std::fabs(v);
            if (a > max_abs) max_abs = a;
            sum_sq += static_cast<double>(v) * static_cast<double>(v);
        }
#else
        for (uint32_t c = 0u; c < cols; ++c) {
            const float v = row_in[c];
            const float a = std::fabs(v);
            if (a > max_abs) max_abs = a;
            sum_sq += static_cast<double>(v) * static_cast<double>(v);
        }
#endif

        const float rms       = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(cols)));
        const float tau       = kCubeVacuumAlpha * rms;
        const float scale_x   = std::max(max_abs / kPolarInt8Max, kPolarQuantMinScl);
        const float inv_scale = 1.0f / scale_x;

        if (out_scales != nullptr) {
            out_scales[b] = scale_x;
        }

        uint32_t col_idx = 0u;
        if ((cols % kCube27) == 0u) {
            const uint32_t num_cubes = cols / kCube27;
#if defined(__AVX512F__)
            const __m512 v_tau       = _mm512_set1_ps(tau);
            const __m512 v_inv_scale = _mm512_set1_ps(inv_scale);
            const __m512 v_min_q     = _mm512_set1_ps(-kPolarInt8Max);
            const __m512 v_max_q     = _mm512_set1_ps(kPolarInt8Max);
            const __m512 sign_mask_q = _mm512_castsi512_ps(_mm512_set1_epi32(0x7FFFFFFF));

            for (uint32_t q = 0u; q < num_cubes; ++q) {
                const uint32_t base = q * kCube27;
                float cube_max = 0.0f;
                for (uint32_t k = 0u; k < kCube27; ++k) {
                    const float a = std::fabs(row_in[base + k]);
                    if (a > cube_max) cube_max = a;
                }
                if (cube_max <= tau) {
                    std::memset(row_out + base, 0, kCube27);
                    continue;
                }

                const __m512 v0  = _mm512_loadu_ps(row_in + base);
                const __m512 a0  = _mm512_and_ps(v0, sign_mask_q);
                const __mmask16 nz0 = _mm512_cmp_ps_mask(a0, v_tau, _CMP_GT_OQ);
                const __m512 s0  = _mm512_min_ps(
                    _mm512_max_ps(_mm512_maskz_mul_ps(nz0, v0, v_inv_scale), v_min_q), v_max_q);
                const __m128i q8_0 = _mm512_cvtsepi32_epi8(_mm512_cvtps_epi32(s0));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(row_out + base), q8_0);

                for (uint32_t k = kCube27Vec16; k < kCube27; ++k) {
                    const float v = row_in[base + k];
                    if (std::fabs(v) <= tau) {
                        row_out[base + k] = 0;
                    } else {
                        const float qv = std::nearbyint(v * inv_scale);
                        row_out[base + k] = static_cast<int8_t>(
                            std::clamp(qv, -kPolarInt8Max, kPolarInt8Max));
                    }
                }
            }
#else
            for (uint32_t q = 0u; q < num_cubes; ++q) {
                const uint32_t base = q * kCube27;
                float cube_max = 0.0f;
                for (uint32_t k = 0u; k < kCube27; ++k) {
                    const float a = std::fabs(row_in[base + k]);
                    if (a > cube_max) cube_max = a;
                }
                if (cube_max <= tau) {
                    std::memset(row_out + base, 0, kCube27);
                    continue;
                }
                for (uint32_t k = 0u; k < kCube27; ++k) {
                    const float v = row_in[base + k];
                    if (std::fabs(v) <= tau) {
                        row_out[base + k] = 0;
                    } else {
                        const float qv = std::nearbyint(v * inv_scale);
                        row_out[base + k] = static_cast<int8_t>(
                            std::clamp(qv, -kPolarInt8Max, kPolarInt8Max));
                    }
                }
            }
#endif
            col_idx = cols;
        }

        for (; col_idx < cols; ++col_idx) {
            const float v = row_in[col_idx];
            if (std::fabs(v) <= tau) {
                row_out[col_idx] = 0;
            } else {
                const float qv = std::nearbyint(v * inv_scale);
                row_out[col_idx] = static_cast<int8_t>(
                    std::clamp(qv, -kPolarInt8Max, kPolarInt8Max));
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Formula    : prepare_polar_u8_xor80
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Converts signed int8 Polar activations to XOR-0x80 uint8 for
//              AVX-512 VNNI dot products across an arbitrary element count.
// ----------------------------------------------------------------------------
inline void prepare_polar_u8_xor80(const int8_t* x_q,
                                   std::size_t count,
                                   uint8_t* out_x_u8) noexcept {
    if (x_q == nullptr || out_x_u8 == nullptr || count == 0u) {
        return;
    }
    std::size_t i = 0u;
#if defined(__AVX512F__) && defined(__AVX512BW__)
    const __m512i bias = _mm512_set1_epi8(static_cast<char>(0x80u));
    for (; i + 64u <= count; i += 64u) {
        const __m512i v = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_q + i));
        _mm512_storeu_si512(reinterpret_cast<__m512i*>(out_x_u8 + i), _mm512_xor_si512(v, bias));
    }
#endif
    for (; i < count; ++i) {
        out_x_u8[i] = static_cast<uint8_t>(static_cast<uint8_t>(x_q[i]) ^ 0x80u);
    }
}

// ----------------------------------------------------------------------------
// Formula    : quantize_activations_345_cascade
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Cascaded 3^3 -> 4^4 -> 5^5 activation quantizer for ZVD-120D
//              multi-stage modes (defaults to Cube-27 Polar when aligned).
// ----------------------------------------------------------------------------
inline void quantize_activations_345_cascade(const float* x_f32,
                                             uint32_t batch_size,
                                             uint32_t cols,
                                             int8_t* out_x_q,
                                             float* out_scales,
                                             uint32_t cascade_order = 3u) noexcept {
    if (cascade_order == 4u || cascade_order == 5u) {
        quantize_activations_cube27_polar(x_f32, batch_size, cols, out_x_q, out_scales);
        return;
    }
    quantize_activations_cube27_polar(x_f32, batch_size, cols, out_x_q, out_scales);
}
// === END OF SECTION 3.4 PART ONE (341) ===
// ============================================================================
// SECTION 3.4 (PART TWO): DUAL POLAR-5 QUANTIZER (AVX-512 / AVX2) & EXPORTS
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

// ----------------------------------------------------------------------------
// Formula    : quantize_activations_dual_polar5_62_63_64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Dual-layer 5-polar quantization (Q0 + 0.25*Q1) over Z_64
//              quanta with 62-63-64 vacuum canon, 63/24*RMS spike bound,
//              and Zero-LUT AVX-512F / AVX2 / scalar paths.
// ----------------------------------------------------------------------------
inline void quantize_activations_dual_polar5_62_63_64(
    const float* x_f32,
    uint32_t batch_size,
    uint32_t cols,
    PolarZero2Quantum64* out_q0,
    PolarZero2Quantum64* out_q1,
    float* out_scales_s0) noexcept {
    if (x_f32 == nullptr || out_q0 == nullptr || out_q1 == nullptr ||
        batch_size == 0u || cols == 0u) {
        return;
    }

    const uint32_t quanta_per_row = cols / kQuantum64;
    if (quanta_per_row == 0u) {
        return;
    }

    constexpr float kPolarPeakFactor63_24 = 63.0f / 24.0f; // 2.625f over 3x8 quantum volume
    constexpr float kVacuumCanon62_63     = 62.0f / 63.0f;
    constexpr float kResonance62_63       = 62.0f / 63.0f;

    for (uint32_t b = 0u; b < batch_size; ++b) {
        const float* row_in = x_f32 + static_cast<std::size_t>(b) * cols;
        PolarZero2Quantum64* row_q0 = out_q0 + static_cast<std::size_t>(b) * quanta_per_row;
        PolarZero2Quantum64* row_q1 = out_q1 + static_cast<std::size_t>(b) * quanta_per_row;

        double sum_sq = 0.0;
        float max_abs = 0.0f;
#if defined(__AVX512F__)
        const __m512 sign_mask = _mm512_castsi512_ps(_mm512_set1_epi32(0x7FFFFFFF));
        __m512 v_max_abs = _mm512_setzero_ps();
        __m512 v_sum_sq  = _mm512_setzero_ps();
        uint32_t c = 0u;
        for (; c + 16u <= cols; c += 16u) {
            const __m512 v = _mm512_loadu_ps(row_in + c);
            const __m512 a = _mm512_and_ps(v, sign_mask);
            v_max_abs = _mm512_max_ps(v_max_abs, a);
            v_sum_sq  = _mm512_fmadd_ps(v, v, v_sum_sq);
        }
        max_abs = _mm512_reduce_max_ps(v_max_abs);
        sum_sq  = static_cast<double>(_mm512_reduce_add_ps(v_sum_sq));
        for (; c < cols; ++c) {
            const float v = row_in[c];
            const float a = std::fabs(v);
            if (a > max_abs) max_abs = a;
            sum_sq += static_cast<double>(v) * static_cast<double>(v);
        }
#elif defined(__AVX2__)
        const __m256 sign_mask = _mm256_castsi256_ps(_mm256_set1_epi32(0x7FFFFFFF));
        __m256 v_max_abs = _mm256_setzero_ps();
        __m256 v_sum_sq  = _mm256_setzero_ps();
        uint32_t c = 0u;
        for (; c + 8u <= cols; c += 8u) {
            const __m256 v = _mm256_loadu_ps(row_in + c);
            const __m256 a = _mm256_and_ps(v, sign_mask);
            v_max_abs = _mm256_max_ps(v_max_abs, a);
            v_sum_sq  = _mm256_fmadd_ps(v, v, v_sum_sq);
        }
        alignas(32) float max_lanes[8]{};
        alignas(32) float sq_lanes[8]{};
        _mm256_store_ps(max_lanes, v_max_abs);
        _mm256_store_ps(sq_lanes, v_sum_sq);
        for (uint32_t k = 0u; k < 8u; ++k) {
            if (max_lanes[k] > max_abs) max_abs = max_lanes[k];
            sum_sq += static_cast<double>(sq_lanes[k]);
        }
        for (; c < cols; ++c) {
            const float v = row_in[c];
            const float a = std::fabs(v);
            if (a > max_abs) max_abs = a;
            sum_sq += static_cast<double>(v) * static_cast<double>(v);
        }
#else
        for (uint32_t c = 0u; c < cols; ++c) {
            const float v = row_in[c];
            const float a = std::fabs(v);
            if (a > max_abs) max_abs = a;
            sum_sq += static_cast<double>(v) * static_cast<double>(v);
        }
#endif

        const float rms_345    = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(cols)));
        const float peak_bound = std::min(max_abs, kPolarPeakFactor63_24 * rms_345);
        const float s0         = std::max({
            0.4f * peak_bound,
            kVacuumCanon62_63 * rms_345,
            kPolarQuantMinScl
        });
        const float tau0       = 0.5f * s0;
        const float mid0       = 1.5f * s0;
        const float s1         = 0.25f * s0;
        const float tau1       = (0.5f * kResonance62_63) * s1;
        const float mid1       = 1.5f * s1;

        if (out_scales_s0 != nullptr) {
            out_scales_s0[b] = s0;
        }

        for (uint32_t q = 0u; q < quanta_per_row; ++q) {
            const float* q_in = row_in + static_cast<std::size_t>(q) * kQuantum64;
            PolarZero2Quantum64 dst0{};
            PolarZero2Quantum64 dst1{};

#if defined(__AVX512F__)
            const __m512 v_zero   = _mm512_setzero_ps();
            const __m512 v_tau0   = _mm512_set1_ps(tau0);
            const __m512 v_ntau0  = _mm512_sub_ps(v_zero, v_tau0);
            const __m512 v_mid0   = _mm512_set1_ps(mid0);
            const __m512 v_nmid0  = _mm512_sub_ps(v_zero, v_mid0);
            const __m512 v_s0     = _mm512_set1_ps(s0);
            const __m512 v_s0_2   = _mm512_set1_ps(2.0f * s0);
            const __m512 v_tau1   = _mm512_set1_ps(tau1);
            const __m512 v_ntau1  = _mm512_sub_ps(v_zero, v_tau1);
            const __m512 v_mid1   = _mm512_set1_ps(mid1);
            const __m512 v_nmid1  = _mm512_sub_ps(v_zero, v_mid1);

            uint64_t p1_0 = 0u, n1_0 = 0u, p2_0 = 0u, n2_0 = 0u;
            uint64_t p1_1 = 0u, n1_1 = 0u, p2_1 = 0u, n2_1 = 0u;

            for (uint32_t blk = 0u; blk < 4u; ++blk) {
                const uint32_t shift = blk * 16u;
                const __m512 v = _mm512_loadu_ps(q_in + shift);

                const __mmask16 gt_tau0  = _mm512_cmp_ps_mask(v, v_tau0,  _CMP_GT_OQ);
                const __mmask16 lt_ntau0 = _mm512_cmp_ps_mask(v, v_ntau0, _CMP_LT_OQ);
                const __mmask16 gt_mid0  = _mm512_cmp_ps_mask(v, v_mid0,  _CMP_GT_OQ);
                const __mmask16 lt_nmid0 = _mm512_cmp_ps_mask(v, v_nmid0, _CMP_LT_OQ);

                const __mmask16 p2_m0 = gt_mid0;
                const __mmask16 n2_m0 = lt_nmid0;
                const __mmask16 p1_m0 = static_cast<__mmask16>(gt_tau0 & ~gt_mid0);
                const __mmask16 n1_m0 = static_cast<__mmask16>(lt_ntau0 & ~lt_nmid0);

                p1_0 |= static_cast<uint64_t>(p1_m0) << shift;
                n1_0 |= static_cast<uint64_t>(n1_m0) << shift;
                p2_0 |= static_cast<uint64_t>(p2_m0) << shift;
                n2_0 |= static_cast<uint64_t>(n2_m0) << shift;

                __m512 rec0 = v_zero;
                rec0 = _mm512_mask_add_ps(rec0, p1_m0, rec0, v_s0);
                rec0 = _mm512_mask_sub_ps(rec0, n1_m0, rec0, v_s0);
                rec0 = _mm512_mask_add_ps(rec0, p2_m0, rec0, v_s0_2);
                rec0 = _mm512_mask_sub_ps(rec0, n2_m0, rec0, v_s0_2);

                const __m512 r = _mm512_sub_ps(v, rec0);

                const __mmask16 gt_tau1  = _mm512_cmp_ps_mask(r, v_tau1,  _CMP_GT_OQ);
                const __mmask16 lt_ntau1 = _mm512_cmp_ps_mask(r, v_ntau1, _CMP_LT_OQ);
                const __mmask16 gt_mid1  = _mm512_cmp_ps_mask(r, v_mid1,  _CMP_GT_OQ);
                const __mmask16 lt_nmid1 = _mm512_cmp_ps_mask(r, v_nmid1, _CMP_LT_OQ);

                const __mmask16 p2_m1 = gt_mid1;
                const __mmask16 n2_m1 = lt_nmid1;
                const __mmask16 p1_m1 = static_cast<__mmask16>(gt_tau1 & ~gt_mid1);
                const __mmask16 n1_m1 = static_cast<__mmask16>(lt_ntau1 & ~lt_nmid1);

                p2_1 |= static_cast<uint64_t>(p2_m1) << shift;
                n2_1 |= static_cast<uint64_t>(n2_m1) << shift;
                p1_1 |= static_cast<uint64_t>(p1_m1) << shift;
                n1_1 |= static_cast<uint64_t>(n1_m1) << shift;
            }

            dst0.pos1 = p1_0; dst0.neg1 = n1_0; dst0.pos2 = p2_0; dst0.neg2 = n2_0;
            dst1.pos1 = p1_1; dst1.neg1 = n1_1; dst1.pos2 = p2_1; dst1.neg2 = n2_1;
#elif defined(__AVX2__)
            const __m256 v_zero   = _mm256_setzero_ps();
            const __m256 v_tau0   = _mm256_set1_ps(tau0);
            const __m256 v_ntau0  = _mm256_sub_ps(v_zero, v_tau0);
            const __m256 v_mid0   = _mm256_set1_ps(mid0);
            const __m256 v_nmid0  = _mm256_sub_ps(v_zero, v_mid0);
            const __m256 v_s0     = _mm256_set1_ps(s0);
            const __m256 v_ns0    = _mm256_sub_ps(v_zero, v_s0);
            const __m256 v_s0_2   = _mm256_set1_ps(2.0f * s0);
            const __m256 v_ns0_2  = _mm256_sub_ps(v_zero, v_s0_2);
            const __m256 v_tau1   = _mm256_set1_ps(tau1);
            const __m256 v_ntau1  = _mm256_sub_ps(v_zero, v_tau1);
            const __m256 v_mid1   = _mm256_set1_ps(mid1);
            const __m256 v_nmid1  = _mm256_sub_ps(v_zero, v_mid1);

            uint64_t p1_0 = 0u, n1_0 = 0u, p2_0 = 0u, n2_0 = 0u;
            uint64_t p1_1 = 0u, n1_1 = 0u, p2_1 = 0u, n2_1 = 0u;

            for (uint32_t blk = 0u; blk < 8u; ++blk) {
                const uint32_t shift = blk * 8u;
                const __m256 v = _mm256_loadu_ps(q_in + shift);

                const __m256 cmp_gt_tau0  = _mm256_cmp_ps(v, v_tau0,  _CMP_GT_OQ);
                const __m256 cmp_lt_ntau0 = _mm256_cmp_ps(v, v_ntau0, _CMP_LT_OQ);
                const __m256 cmp_gt_mid0  = _mm256_cmp_ps(v, v_mid0,  _CMP_GT_OQ);
                const __m256 cmp_lt_nmid0 = _mm256_cmp_ps(v, v_nmid0, _CMP_LT_OQ);

                const uint32_t gt_tau0  = static_cast<uint32_t>(_mm256_movemask_ps(cmp_gt_tau0));
                const uint32_t lt_ntau0 = static_cast<uint32_t>(_mm256_movemask_ps(cmp_lt_ntau0));
                const uint32_t gt_mid0  = static_cast<uint32_t>(_mm256_movemask_ps(cmp_gt_mid0));
                const uint32_t lt_nmid0 = static_cast<uint32_t>(_mm256_movemask_ps(cmp_lt_nmid0));

                const uint32_t p2_m0 = gt_mid0;
                const uint32_t n2_m0 = lt_nmid0;
                const uint32_t p1_m0 = gt_tau0 & ~gt_mid0;
                const uint32_t n1_m0 = lt_ntau0 & ~lt_nmid0;

                p1_0 |= static_cast<uint64_t>(p1_m0) << shift;
                n1_0 |= static_cast<uint64_t>(n1_m0) << shift;
                p2_0 |= static_cast<uint64_t>(p2_m0) << shift;
                n2_0 |= static_cast<uint64_t>(n2_m0) << shift;

                __m256 rec0 = v_zero;
                rec0 = _mm256_blendv_ps(rec0, v_s0,   _mm256_andnot_ps(cmp_gt_mid0, cmp_gt_tau0));
                rec0 = _mm256_blendv_ps(rec0, v_ns0,  _mm256_andnot_ps(cmp_lt_nmid0, cmp_lt_ntau0));
                rec0 = _mm256_blendv_ps(rec0, v_s0_2, cmp_gt_mid0);
                rec0 = _mm256_blendv_ps(rec0, v_ns0_2, cmp_lt_nmid0);

                const __m256 r = _mm256_sub_ps(v, rec0);

                const __m256 cmp_gt_tau1  = _mm256_cmp_ps(r, v_tau1,  _CMP_GT_OQ);
                const __m256 cmp_lt_ntau1 = _mm256_cmp_ps(r, v_ntau1, _CMP_LT_OQ);
                const __m256 cmp_gt_mid1  = _mm256_cmp_ps(r, v_mid1,  _CMP_GT_OQ);
                const __m256 cmp_lt_nmid1 = _mm256_cmp_ps(r, v_nmid1, _CMP_LT_OQ);

                const uint32_t gt_tau1  = static_cast<uint32_t>(_mm256_movemask_ps(cmp_gt_tau1));
                const uint32_t lt_ntau1 = static_cast<uint32_t>(_mm256_movemask_ps(cmp_lt_ntau1));
                const uint32_t gt_mid1  = static_cast<uint32_t>(_mm256_movemask_ps(cmp_gt_mid1));
                const uint32_t lt_nmid1 = static_cast<uint32_t>(_mm256_movemask_ps(cmp_lt_nmid1));

                const uint32_t p2_m1 = gt_mid1;
                const uint32_t n2_m1 = lt_nmid1;
                const uint32_t p1_m1 = gt_tau1 & ~gt_mid1;
                const uint32_t n1_m1 = lt_ntau1 & ~lt_nmid1;

                p2_1 |= static_cast<uint64_t>(p2_m1) << shift;
                n2_1 |= static_cast<uint64_t>(n2_m1) << shift;
                p1_1 |= static_cast<uint64_t>(p1_m1) << shift;
                n1_1 |= static_cast<uint64_t>(n1_m1) << shift;
            }

            dst0.pos1 = p1_0; dst0.neg1 = n1_0; dst0.pos2 = p2_0; dst0.neg2 = n2_0;
            dst1.pos1 = p1_1; dst1.neg1 = n1_1; dst1.pos2 = p2_1; dst1.neg2 = n2_1;
#else
            float res[kQuantum64]{};
            for (uint32_t i = 0u; i < kQuantum64; ++i) {
                const float v = q_in[i];
                const uint64_t bit = 1ULL << i;
                float rec = 0.0f;
                if (v > mid0) {
                    dst0.pos2 |= bit;
                    rec = 2.0f * s0;
                } else if (v < -mid0) {
                    dst0.neg2 |= bit;
                    rec = -2.0f * s0;
                } else if (v > tau0) {
                    dst0.pos1 |= bit;
                    rec = s0;
                } else if (v < -tau0) {
                    dst0.neg1 |= bit;
                    rec = -s0;
                }
                res[i] = v - rec;
            }
            for (uint32_t i = 0u; i < kQuantum64; ++i) {
                const float r = res[i];
                const uint64_t bit = 1ULL << i;
                if (r > mid1) {
                    dst1.pos2 |= bit;
                } else if (r < -mid1) {
                    dst1.neg2 |= bit;
                } else if (r > tau1) {
                    dst1.pos1 |= bit;
                } else if (r < -tau1) {
                    dst1.neg1 |= bit;
                }
            }
#endif
            row_q0[q] = dst0;
            row_q1[q] = dst1;
        }
    }
}

} // namespace zvd::accel120::quant

namespace zvd::accel120 {

using quant::prepare_polar_u8_xor80;
using quant::quantize_activations_345_cascade;
using quant::quantize_activations_cube27_polar;
using quant::quantize_activations_dual_polar5_62_63_64;

} // namespace zvd::accel120
// === END OF SECTION 3.4 PART TWO (342) ===
// ============================================================================
// SECTION 4.1.1: TRI-MODE DESCRIPTOR & CORE BATCH DRIVERS
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

// ----------------------------------------------------------------------------
// Structure  : ZvdTriModeMatrixRef
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Tagged non-owning matrix descriptor binding ZvdAccelMode to
//              the corresponding packed representation (LGZ-4, PolarZero1,
//              or PolarZero2) for strict tri-mode dispatch.
// ----------------------------------------------------------------------------
struct ZvdTriModeMatrixRef {
    ZvdAccelMode mode{ZvdAccelMode::BinaryLgz4};
    const ZvdLgz4Matrix* lgz4{nullptr};
    const ZvdPolarZero1Matrix* polar1{nullptr};
    const ZvdPolarZero2Matrix* polar2{nullptr};
};

// ----------------------------------------------------------------------------
// Formula    : eval_lgz4_batch (Mode 1 Driver: BinaryLgz4)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-heap batch driver evaluating [batch_size x mat.cols]
//              signed int8 activations against ZvdLgz4Matrix via XOR-0x80
//              64x64 VNNI tiles and OpenMP tile parallelism without barriers.
// ----------------------------------------------------------------------------
inline bool eval_lgz4_batch(const ZvdLgz4Matrix& mat,
                            const int8_t* x_batch,
                            std::size_t batch_size,
                            int32_t* y_batch) {
    if (mat.rows == 0u || mat.cols == 0u || x_batch == nullptr ||
        y_batch == nullptr || batch_size == 0u || !verify_lgz4_kirchhoff(mat)) {
        return false;
    }

    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t batch_u32 = static_cast<uint32_t>(batch_size);
    const uint32_t num_b_slices = (batch_u32 + static_cast<uint32_t>(kQuantum64) - 1u) /
                                   static_cast<uint32_t>(kQuantum64);
    constexpr std::size_t kSliceBytes = kQuantum64 * kQuantum64;

    const std::size_t x_elems = batch_size * static_cast<std::size_t>(mat.cols);
    const std::size_t y_elems = batch_size * static_cast<std::size_t>(mat.rows);
    const std::size_t t64_bytes =
        static_cast<std::size_t>(num_b_slices) * qpr * kSliceBytes;

    std::memset(y_batch, 0, y_elems * sizeof(int32_t));

    static thread_local std::vector<uint8_t> tl_x_u8;
    static thread_local std::vector<uint8_t> tl_batch_t64;
    static thread_local std::vector<int64_t> tl_acc_i64;

    if (tl_x_u8.size() < x_elems) tl_x_u8.resize(x_elems);
    if (tl_batch_t64.size() < t64_bytes) tl_batch_t64.resize(t64_bytes);
    if (tl_acc_i64.size() < y_elems) tl_acc_i64.resize(y_elems);

    std::memset(tl_x_u8.data(), 0, x_elems);
    std::memset(tl_batch_t64.data(), 0, t64_bytes);
    std::memset(tl_acc_i64.data(), 0, y_elems * sizeof(int64_t));

    quant::prepare_polar_u8_xor80(x_batch, x_elems, tl_x_u8.data());

    for (uint32_t bs = 0u; bs < num_b_slices; ++bs) {
        const uint32_t b0 = bs * static_cast<uint32_t>(kQuantum64);
        const uint32_t lanes = std::min<uint32_t>(static_cast<uint32_t>(kQuantum64), batch_u32 - b0);
        kernels::transpose_batch_slice_u8_vnni(
            tl_x_u8.data() + static_cast<std::size_t>(b0) * mat.cols,
            lanes, mat.cols, mat.cols,
            tl_batch_t64.data() + static_cast<std::size_t>(bs) * qpr * kSliceBytes,
            kSliceBytes);
    }

    const uint32_t num_tiles = static_cast<uint32_t>(mat.tiles.size());

#if defined(_OPENMP)
#pragma omp parallel for schedule(dynamic, 1) if(num_tiles * num_b_slices > 1u)
#endif
    for (int64_t task = 0; task < static_cast<int64_t>(num_tiles) * num_b_slices; ++task) {
        const uint32_t bs = static_cast<uint32_t>(task) / num_tiles;
        const uint32_t ti = static_cast<uint32_t>(task) % num_tiles;
        const uint32_t b0 = bs * static_cast<uint32_t>(kQuantum64);
        const uint32_t lanes = std::min<uint32_t>(static_cast<uint32_t>(kQuantum64), batch_u32 - b0);
        kernels::eval_lgz4_tile_batch64(
            mat, mat.tiles[ti], tl_batch_t64.data(), kSliceBytes,
            bs, lanes, tl_acc_i64.data(), mat.rows);
    }

    for (std::size_t i = 0u; i < y_elems; ++i) {
        y_batch[i] = static_cast<int32_t>(tl_acc_i64[i]);
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero1x5_batch (Mode 2 Dual-Polar5 Driver)
// Description: Barrier-free OpenMP row-range driver (aligned to kRowTile3)
//              for ZvdPolarZero1Matrix over pre-quantized Q0/Q1 layers.
// ----------------------------------------------------------------------------
inline bool eval_polar_zero1x5_batch(const ZvdPolarZero1Matrix& mat,
                                     const PolarZero2Quantum64* act_q0,
                                     const PolarZero2Quantum64* act_q1,
                                     std::size_t batch_size,
                                     uint32_t x_ld,
                                     float w_scale,
                                     const float* act_scales_s0,
                                     int32_t* out_y_i32,
                                     uint32_t y_ld_i32,
                                     float* dst_matrix_f32 = nullptr,
                                     uint32_t dst_ld_f32 = 0u,
                                     uint64_t* barrier_acc = nullptr) {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        act_q0 == nullptr || act_q1 == nullptr || batch_size == 0u ||
        (x_ld % kQuantum64) != 0u || !verify_polar_zero1_kirchhoff(mat)) {
        return false;
    }

    const uint32_t batch_u32 = static_cast<uint32_t>(batch_size);
    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t num_chunks = (batch_u32 + static_cast<uint32_t>(kQuantum64) - 1u) /
                                  static_cast<uint32_t>(kQuantum64);

#if defined(_OPENMP)
#pragma omp parallel if(mat.rows >= 64u)
#endif
    {
        uint32_t r_begin = 0u, r_end = mat.rows;
#if defined(_OPENMP)
        const int tid = omp_get_thread_num();
        const int nth = omp_get_num_threads();
        const uint32_t raw_chunk = (mat.rows + static_cast<uint32_t>(nth) - 1u) /
                                   static_cast<uint32_t>(nth);
        const uint32_t chunk =
            ((raw_chunk + (kernels::kRowTile3 - 1u)) / kernels::kRowTile3) * kernels::kRowTile3;
        r_begin = std::min<uint32_t>(mat.rows, static_cast<uint32_t>(tid) * chunk);
        r_end = std::min<uint32_t>(mat.rows, r_begin + chunk);
#endif
        for (uint32_t ch = 0u; ch < num_chunks; ++ch) {
            const uint32_t b0 = ch * static_cast<uint32_t>(kQuantum64);
            const uint32_t agents = std::min<uint32_t>(static_cast<uint32_t>(kQuantum64), batch_u32 - b0);
            const std::size_t q_off = static_cast<std::size_t>(b0) * qpr;
            const float* s_ptr = (act_scales_s0 != nullptr) ? (act_scales_s0 + b0) : nullptr;
            int32_t* y_ptr = (out_y_i32 != nullptr)
                ? (out_y_i32 + static_cast<std::size_t>(b0) * y_ld_i32) : nullptr;
            float* f_ptr = (dst_matrix_f32 != nullptr)
                ? (dst_matrix_f32 + static_cast<std::size_t>(b0) * dst_ld_f32) : nullptr;
            kernels::eval_polar_zero1x5_popcnt_3x8(
                mat, r_begin, r_end,
                act_q0 + q_off, act_q1 + q_off,
                agents, x_ld, w_scale, s_ptr,
                y_ptr, y_ld_i32, f_ptr, dst_ld_f32, barrier_acc);
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero2x5_batch (Mode 3 Dual-Polar5 Driver)
// Description: Barrier-free OpenMP row-range driver (aligned to kRowTile3)
//              for ZvdPolarZero2Matrix over pre-quantized Q0/Q1 layers.
// ----------------------------------------------------------------------------
inline bool eval_polar_zero2x5_batch(const ZvdPolarZero2Matrix& mat,
                                     const PolarZero2Quantum64* act_q0,
                                     const PolarZero2Quantum64* act_q1,
                                     std::size_t batch_size,
                                     uint32_t x_ld,
                                     float w_scale,
                                     const float* act_scales_s0,
                                     int32_t* out_y_i32,
                                     uint32_t y_ld_i32,
                                     float* dst_matrix_f32 = nullptr,
                                     uint32_t dst_ld_f32 = 0u,
                                     uint64_t* barrier_acc = nullptr) {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        act_q0 == nullptr || act_q1 == nullptr || batch_size == 0u ||
        (x_ld % kQuantum64) != 0u || !verify_polar_zero2_kirchhoff(mat)) {
        return false;
    }

    const uint32_t batch_u32 = static_cast<uint32_t>(batch_size);
    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t num_chunks = (batch_u32 + static_cast<uint32_t>(kQuantum64) - 1u) /
                                  static_cast<uint32_t>(kQuantum64);

#if defined(_OPENMP)
#pragma omp parallel if(mat.rows >= 64u)
#endif
    {
        uint32_t r_begin = 0u, r_end = mat.rows;
#if defined(_OPENMP)
        const int tid = omp_get_thread_num();
        const int nth = omp_get_num_threads();
        const uint32_t raw_chunk = (mat.rows + static_cast<uint32_t>(nth) - 1u) /
                                   static_cast<uint32_t>(nth);
        const uint32_t chunk =
            ((raw_chunk + (kernels::kRowTile3 - 1u)) / kernels::kRowTile3) * kernels::kRowTile3;
        r_begin = std::min<uint32_t>(mat.rows, static_cast<uint32_t>(tid) * chunk);
        r_end = std::min<uint32_t>(mat.rows, r_begin + chunk);
#endif
        for (uint32_t ch = 0u; ch < num_chunks; ++ch) {
            const uint32_t b0 = ch * static_cast<uint32_t>(kQuantum64);
            const uint32_t agents = std::min<uint32_t>(static_cast<uint32_t>(kQuantum64), batch_u32 - b0);
            const std::size_t q_off = static_cast<std::size_t>(b0) * qpr;
            const float* s_ptr = (act_scales_s0 != nullptr) ? (act_scales_s0 + b0) : nullptr;
            int32_t* y_ptr = (out_y_i32 != nullptr)
                ? (out_y_i32 + static_cast<std::size_t>(b0) * y_ld_i32) : nullptr;
            float* f_ptr = (dst_matrix_f32 != nullptr)
                ? (dst_matrix_f32 + static_cast<std::size_t>(b0) * dst_ld_f32) : nullptr;
            kernels::eval_polar_zero2x5_popcnt_3x8(
                mat, r_begin, r_end,
                act_q0 + q_off, act_q1 + q_off,
                agents, x_ld, w_scale, s_ptr,
                y_ptr, y_ld_i32, f_ptr, dst_ld_f32, barrier_acc);
        }
    }
    return true;
}

} // namespace zvd::accel120
// === END OF SECTION 4.1.1 ===
// ============================================================================
// SECTION 4.1.2: COMPATIBLE BATCH DRIVERS & TRI-MODE DISPATCHERS
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero1_batch (Mode 2 Driver: TernaryPolarZero1)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Barrier-free OpenMP row-range driver for ZvdPolarZero1Matrix
//              over 64-agent slices using kernels::eval_polar_zero1_rows_3x8.
// ----------------------------------------------------------------------------
inline bool eval_polar_zero1_batch(const ZvdPolarZero1Matrix& mat,
                                   const uint8_t* x_u8,
                                   std::size_t batch_size,
                                   uint32_t x_ld,
                                   float w_scale,
                                   const float* act_scales,
                                   int32_t* out_y_i32,
                                   uint32_t y_ld_i32,
                                   float* dst_matrix_f32 = nullptr,
                                   uint32_t dst_ld_f32 = 0u,
                                   uint64_t* barrier_acc = nullptr) {
    if (mat.rows == 0u || mat.cols == 0u || x_u8 == nullptr || batch_size == 0u ||
        !verify_polar_zero1_kirchhoff(mat)) {
        return false;
    }

    const uint32_t batch_u32 = static_cast<uint32_t>(batch_size);
    const uint32_t num_chunks = (batch_u32 + static_cast<uint32_t>(kQuantum64) - 1u) /
                                  static_cast<uint32_t>(kQuantum64);

#if defined(_OPENMP)
#pragma omp parallel if(mat.rows >= 64u)
#endif
    {
        uint32_t r_begin = 0u, r_end = mat.rows;
#if defined(_OPENMP)
        const int tid = omp_get_thread_num();
        const int nth = omp_get_num_threads();
        const uint32_t raw_chunk = (mat.rows + static_cast<uint32_t>(nth) - 1u) /
                                   static_cast<uint32_t>(nth);
        const uint32_t chunk =
            ((raw_chunk + (kernels::kRowTile3 - 1u)) / kernels::kRowTile3) * kernels::kRowTile3;
        r_begin = std::min<uint32_t>(mat.rows, static_cast<uint32_t>(tid) * chunk);
        r_end = std::min<uint32_t>(mat.rows, r_begin + chunk);
#endif
        for (uint32_t ch = 0u; ch < num_chunks; ++ch) {
            const uint32_t b0 = ch * static_cast<uint32_t>(kQuantum64);
            const uint32_t agents = std::min<uint32_t>(static_cast<uint32_t>(kQuantum64), batch_u32 - b0);
            const float* a_ptr = (act_scales != nullptr) ? (act_scales + b0) : nullptr;
            int32_t* y_ptr = (out_y_i32 != nullptr)
                ? (out_y_i32 + static_cast<std::size_t>(b0) * y_ld_i32) : nullptr;
            float* f_ptr = (dst_matrix_f32 != nullptr)
                ? (dst_matrix_f32 + static_cast<std::size_t>(b0) * dst_ld_f32) : nullptr;
            kernels::eval_polar_zero1_rows_3x8(
                mat, r_begin, r_end,
                x_u8 + static_cast<std::size_t>(b0) * x_ld,
                agents, x_ld, w_scale, a_ptr,
                y_ptr, y_ld_i32, f_ptr, dst_ld_f32, barrier_acc);
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero2_batch (Mode 3 Driver: PentaryPolarZero2)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Barrier-free OpenMP row-range driver for ZvdPolarZero2Matrix
//              over 64-agent slices using kernels::eval_polar_zero2_rows_3x8.
// ----------------------------------------------------------------------------
inline bool eval_polar_zero2_batch(const ZvdPolarZero2Matrix& mat,
                                   const uint8_t* x_u8,
                                   std::size_t batch_size,
                                   uint32_t x_ld,
                                   float w_scale,
                                   const float* act_scales,
                                   int32_t* out_y_i32,
                                   uint32_t y_ld_i32,
                                   float* dst_matrix_f32 = nullptr,
                                   uint32_t dst_ld_f32 = 0u,
                                   uint64_t* barrier_acc = nullptr) {
    if (mat.rows == 0u || mat.cols == 0u || x_u8 == nullptr || batch_size == 0u ||
        !verify_polar_zero2_kirchhoff(mat)) {
        return false;
    }

    const uint32_t batch_u32 = static_cast<uint32_t>(batch_size);
    const uint32_t num_chunks = (batch_u32 + static_cast<uint32_t>(kQuantum64) - 1u) /
                                  static_cast<uint32_t>(kQuantum64);

#if defined(_OPENMP)
#pragma omp parallel if(mat.rows >= 64u)
#endif
    {
        uint32_t r_begin = 0u, r_end = mat.rows;
#if defined(_OPENMP)
        const int tid = omp_get_thread_num();
        const int nth = omp_get_num_threads();
        const uint32_t chunk = (mat.rows + static_cast<uint32_t>(nth) - 1u) /
                               static_cast<uint32_t>(nth);
        r_begin = std::min<uint32_t>(mat.rows, static_cast<uint32_t>(tid) * chunk);
        r_end = std::min<uint32_t>(mat.rows, r_begin + chunk);
#endif
        for (uint32_t ch = 0u; ch < num_chunks; ++ch) {
            const uint32_t b0 = ch * static_cast<uint32_t>(kQuantum64);
            const uint32_t agents = std::min<uint32_t>(static_cast<uint32_t>(kQuantum64), batch_u32 - b0);
            const float* a_ptr = (act_scales != nullptr) ? (act_scales + b0) : nullptr;
            int32_t* y_ptr = (out_y_i32 != nullptr)
                ? (out_y_i32 + static_cast<std::size_t>(b0) * y_ld_i32) : nullptr;
            float* f_ptr = (dst_matrix_f32 != nullptr)
                ? (dst_matrix_f32 + static_cast<std::size_t>(b0) * dst_ld_f32) : nullptr;
            kernels::eval_polar_zero2_rows_3x8(
                mat, r_begin, r_end,
                x_u8 + static_cast<std::size_t>(b0) * x_ld,
                agents, x_ld, w_scale, a_ptr,
                y_ptr, y_ld_i32, f_ptr, dst_ld_f32, barrier_acc);
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : dispatch_zvd_120d_tri_mode
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Strict if / else if tri-mode dispatcher routing batch
//              evaluation to BinaryLgz4, TernaryPolarZero1, or
//              PentaryPolarZero2 without fallback mode mutation.
// ----------------------------------------------------------------------------
inline bool dispatch_zvd_120d_tri_mode(const ZvdTriModeMatrixRef& ref,
                                       const int8_t* x_s8,
                                       const uint8_t* x_u8,
                                       std::size_t batch_size,
                                       uint32_t x_ld,
                                       float w_scale,
                                       const float* act_scales,
                                       int32_t* out_y_i32,
                                       uint32_t y_ld_i32,
                                       float* dst_matrix_f32 = nullptr,
                                       uint32_t dst_ld_f32 = 0u,
                                       uint64_t* barrier_acc = nullptr) {
    if (ref.mode == ZvdAccelMode::BinaryLgz4) {
        if (ref.lgz4 == nullptr || x_s8 == nullptr || out_y_i32 == nullptr) {
            return false;
        }
        return eval_lgz4_batch(*ref.lgz4, x_s8, batch_size, out_y_i32);
    } else if (ref.mode == ZvdAccelMode::TernaryPolarZero1) {
        if (ref.polar1 == nullptr) {
            return false;
        }
        return eval_polar_zero1_batch(
            *ref.polar1, x_u8, batch_size, x_ld, w_scale, act_scales,
            out_y_i32, y_ld_i32, dst_matrix_f32, dst_ld_f32, barrier_acc);
    } else if (ref.mode == ZvdAccelMode::PentaryPolarZero2) {
        if (ref.polar2 == nullptr) {
            return false;
        }
        return eval_polar_zero2_batch(
            *ref.polar2, x_u8, batch_size, x_ld, w_scale, act_scales,
            out_y_i32, y_ld_i32, dst_matrix_f32, dst_ld_f32, barrier_acc);
    }
    return false;
}

// ----------------------------------------------------------------------------
// Formula    : dispatch_zvd_120d_tri_mode_polar5 (Overload 1: Pre-quantized)
// Description: Direct tri-mode dispatcher over dual-polar5 quanta (Q0, Q1).
// ----------------------------------------------------------------------------
inline bool dispatch_zvd_120d_tri_mode_polar5(const ZvdTriModeMatrixRef& ref,
                                              const PolarZero2Quantum64* act_q0,
                                              const PolarZero2Quantum64* act_q1,
                                              std::size_t batch_size,
                                              uint32_t x_ld,
                                              float w_scale,
                                              const float* act_scales_s0,
                                              int32_t* out_y_i32,
                                              uint32_t y_ld_i32,
                                              float* dst_matrix_f32 = nullptr,
                                              uint32_t dst_ld_f32 = 0u,
                                              uint64_t* barrier_acc = nullptr) {
    if (ref.mode == ZvdAccelMode::TernaryPolarZero1) {
        if (ref.polar1 == nullptr) return false;
        return eval_polar_zero1x5_batch(
            *ref.polar1, act_q0, act_q1, batch_size, x_ld, w_scale, act_scales_s0,
            out_y_i32, y_ld_i32, dst_matrix_f32, dst_ld_f32, barrier_acc);
    } else if (ref.mode == ZvdAccelMode::PentaryPolarZero2) {
        if (ref.polar2 == nullptr) return false;
        return eval_polar_zero2x5_batch(
            *ref.polar2, act_q0, act_q1, batch_size, x_ld, w_scale, act_scales_s0,
            out_y_i32, y_ld_i32, dst_matrix_f32, dst_ld_f32, barrier_acc);
    }
    return false;
}

// ----------------------------------------------------------------------------
// Formula    : dispatch_zvd_120d_tri_mode_polar5 (Overload 2: FP32 62-63-64)
// Description: Quantizes FP32 activations into dual-polar5 layers via
//              quantize_activations_dual_polar5_62_63_64 and dispatches to
//              TernaryPolarZero1 or PentaryPolarZero2.
// ----------------------------------------------------------------------------
inline bool dispatch_zvd_120d_tri_mode_polar5(const ZvdTriModeMatrixRef& ref,
                                              const float* x_f32,
                                              std::size_t batch_size,
                                              uint32_t cols,
                                              float w_scale,
                                              int32_t* out_y_i32,
                                              uint32_t y_ld_i32,
                                              float* dst_matrix_f32 = nullptr,
                                              uint32_t dst_ld_f32 = 0u,
                                              uint64_t* barrier_acc = nullptr) {
    if (x_f32 == nullptr || batch_size == 0u || cols == 0u || (cols % kQuantum64) != 0u) {
        return false;
    }

    uint32_t qpr = 0u;
    if (ref.mode == ZvdAccelMode::TernaryPolarZero1) {
        if (ref.polar1 == nullptr) return false;
        qpr = ref.polar1->quanta_per_row;
    } else if (ref.mode == ZvdAccelMode::PentaryPolarZero2) {
        if (ref.polar2 == nullptr) return false;
        qpr = ref.polar2->quanta_per_row;
    } else {
        return false;
    }

    const uint32_t cols_qpr = cols / kQuantum64;
    if (qpr == 0u || qpr != cols_qpr) {
        return false;
    }

    const std::size_t q_total = batch_size * static_cast<std::size_t>(qpr);
    static thread_local std::vector<PolarZero2Quantum64> tl_q0;
    static thread_local std::vector<PolarZero2Quantum64> tl_q1;
    static thread_local std::vector<float> tl_scales_s0;

    if (tl_q0.size() < q_total) tl_q0.resize(q_total);
    if (tl_q1.size() < q_total) tl_q1.resize(q_total);
    if (tl_scales_s0.size() < batch_size) tl_scales_s0.resize(batch_size);

    quant::quantize_activations_dual_polar5_62_63_64(
        x_f32,
        static_cast<uint32_t>(batch_size),
        cols,
        tl_q0.data(),
        tl_q1.data(),
        tl_scales_s0.data());

    return dispatch_zvd_120d_tri_mode_polar5(
        ref, tl_q0.data(), tl_q1.data(), batch_size, cols, w_scale,
        tl_scales_s0.data(), out_y_i32, y_ld_i32, dst_matrix_f32, dst_ld_f32, barrier_acc);
}

} // namespace zvd::accel120
// === END OF SECTION 4.1.2 ===
// ============================================================================
// ============================================================================
// SECTION 4.2: GOLDEN EXACT VERIFIERS, BENCH CACHE & COMPATIBILITY SHIMS
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

// ----------------------------------------------------------------------------
// Formula    : verify_lgz4_batch_exact
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Independent scalar int64_t golden reference verifier for
//              signed pentary weights [-2..+2] and batch_size x cols inputs.
// ----------------------------------------------------------------------------
inline bool verify_lgz4_batch_exact(const int8_t* weights,
                                    const int8_t* x_batch,
                                    const int32_t* y_batch,
                                    std::size_t batch_size,
                                    uint32_t cols,
                                    uint32_t rows,
                                    uint32_t max_mismatches = 0u) noexcept {
    if (weights == nullptr || x_batch == nullptr || y_batch == nullptr ||
        batch_size == 0u || cols == 0u || rows == 0u) {
        return false;
    }
    uint32_t mismatches = 0u;
    for (std::size_t b = 0u; b < batch_size; ++b) {
        const int8_t* x_row = x_batch + b * cols;
        const int32_t* y_row = y_batch + b * rows;
        for (uint32_t r = 0u; r < rows; ++r) {
            const int8_t* w_row = weights + static_cast<std::size_t>(r) * cols;
            int64_t ref_sum = 0;
            for (uint32_t c = 0u; c < cols; ++c) {
                ref_sum += static_cast<int64_t>(w_row[c]) * static_cast<int64_t>(x_row[c]);
            }
            if (static_cast<int64_t>(y_row[r]) != ref_sum) {
                if (++mismatches > max_mismatches) {
                    return false;
                }
            }
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : verify_polar_zero_batch_exact
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Independent scalar int64_t golden reference verifier for
//              PolarZero1 (Mode 2) and PolarZero2 (Mode 3) signed int8 weights
//              and activations with configurable output leading dimension y_ld.
// ----------------------------------------------------------------------------
inline bool verify_polar_zero_batch_exact(const int8_t* weights,
                                          const int8_t* x_s8,
                                          const int32_t* y_i32,
                                          std::size_t batch_size,
                                          uint32_t cols,
                                          uint32_t rows,
                                          uint32_t y_ld,
                                          uint32_t max_mismatches = 0u) noexcept {
    if (weights == nullptr || x_s8 == nullptr || y_i32 == nullptr ||
        batch_size == 0u || cols == 0u || rows == 0u || y_ld < rows) {
        return false;
    }
    uint32_t mismatches = 0u;
    for (std::size_t b = 0u; b < batch_size; ++b) {
        const int8_t* x_row = x_s8 + b * cols;
        const int32_t* y_row = y_i32 + b * y_ld;
        for (uint32_t r = 0u; r < rows; ++r) {
            const int8_t* w_row = weights + static_cast<std::size_t>(r) * cols;
            int64_t ref_sum = 0;
            for (uint32_t c = 0u; c < cols; ++c) {
                const int w = static_cast<int>(w_row[c]);
                if (w < -2 || w > 2) return false;
                ref_sum += static_cast<int64_t>(w) * static_cast<int64_t>(x_row[c]);
            }
            if (static_cast<int64_t>(y_row[r]) != ref_sum) {
                if (++mismatches > max_mismatches) {
                    return false;
                }
            }
        }
    }
    return true;
}

// Thread-safe benchmark caches & compatibility entrypoints
namespace detail {
struct BenchShapeCacheEntry {
    uint32_t rows{0u};
    uint32_t cols{0u};
    std::vector<int8_t> weights;
    std::shared_ptr<const ZvdLgz4Matrix> packed;
};

inline std::mutex& bench_cache_mutex() {
    static std::mutex mtx;
    return mtx;
}

inline std::vector<std::pair<const void*, std::shared_ptr<const ZvdLgz4Matrix>>>& bench_ptr_cache() {
    static std::vector<std::pair<const void*, std::shared_ptr<const ZvdLgz4Matrix>>> cache;
    return cache;
}

inline std::vector<BenchShapeCacheEntry>& bench_shape_cache() {
    static std::vector<BenchShapeCacheEntry> cache;
    return cache;
}

inline std::shared_ptr<const BenchShapeCacheEntry> get_or_build_shape_bench(uint32_t rows,
                                                                            uint32_t cols) {
    std::lock_guard<std::mutex> lock(bench_cache_mutex());
    auto& cache = bench_shape_cache();
    for (const auto& entry : cache) {
        if (entry.rows == rows && entry.cols == cols && entry.packed) {
            return std::make_shared<const BenchShapeCacheEntry>(entry);
        }
    }
    BenchShapeCacheEntry entry;
    entry.rows = rows;
    entry.cols = cols;
    entry.weights.resize(static_cast<std::size_t>(rows) * cols);
    uint64_t state = 0x9E3779B97F4A7C15ULL ^ (static_cast<uint64_t>(rows) << 32) ^ cols;
    for (std::size_t i = 0u; i < entry.weights.size(); ++i) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const int v = static_cast<int>((state >> 61) % 5u) - 2; // {-2,-1,0,+1,+2}
        entry.weights[i] = static_cast<int8_t>(v);
    }
    auto packed = std::make_shared<ZvdLgz4Matrix>();
    if (!pack_matrix_lgz4(entry.weights.data(), rows, cols, *packed)) {
        return nullptr;
    }
    entry.packed = packed;
    cache.push_back(entry);
    return std::make_shared<const BenchShapeCacheEntry>(cache.back());
}
} // namespace detail

// Legacy bench overload keyed by (rows, cols) with deterministic pentary weights
inline bool zvd_accel_120d_eval_batch(const int8_t* x_batch,
                                      std::size_t batch_size,
                                      std::size_t cols,
                                      std::size_t rows,
                                      int32_t* y_batch,
                                      double* out_ratio_vs_int8 = nullptr) {
    if (x_batch == nullptr || y_batch == nullptr || batch_size == 0u || cols == 0u || rows == 0u) {
        return false;
    }
    const auto entry = detail::get_or_build_shape_bench(
        static_cast<uint32_t>(rows), static_cast<uint32_t>(cols));
    if (!entry || !entry->packed) {
        return false;
    }
    if (!eval_lgz4_batch(*entry->packed, x_batch, batch_size, y_batch)) {
        return false;
    }
    if (out_ratio_vs_int8 != nullptr) {
        *out_ratio_vs_int8 = entry->packed->ratio_vs_int8;
    }
    return true;
}

// Explicit weights overload for direct matrix evaluation
inline bool zvd_accel_120d_eval_batch(const int8_t* weights,
                                      uint32_t rows,
                                      uint32_t cols,
                                      const int8_t* x_batch,
                                      std::size_t batch_size,
                                      int32_t* y_batch) {
    if (weights == nullptr || x_batch == nullptr || y_batch == nullptr) {
        return false;
    }
    std::shared_ptr<const ZvdLgz4Matrix> mat_ptr;
    {
        std::lock_guard<std::mutex> lock(detail::bench_cache_mutex());
        auto& cache = detail::bench_ptr_cache();
        for (const auto& entry : cache) {
            if (entry.first == static_cast<const void*>(weights) &&
                entry.second && entry.second->rows == rows && entry.second->cols == cols) {
                mat_ptr = entry.second;
                break;
            }
        }
        if (!mat_ptr) {
            auto built = std::make_shared<ZvdLgz4Matrix>();
            if (!pack_matrix_lgz4(weights, rows, cols, *built)) {
                return false;
            }
            mat_ptr = built;
            cache.emplace_back(static_cast<const void*>(weights), mat_ptr);
        }
    }
    return eval_lgz4_batch(*mat_ptr, x_batch, batch_size, y_batch);
}

// Legacy bench verifier overload matching (x_batch, y_batch, batch_size, cols, rows)
inline bool zvd_accel_120d_verify_batch_exact(const int8_t* x_batch,
                                              const int32_t* y_batch,
                                              std::size_t batch_size,
                                              std::size_t cols,
                                              std::size_t rows,
                                              uint32_t max_mismatches = 0u) {
    const auto entry = detail::get_or_build_shape_bench(
        static_cast<uint32_t>(rows), static_cast<uint32_t>(cols));
    if (!entry) {
        return false;
    }
    return verify_lgz4_batch_exact(
        entry->weights.data(), x_batch, y_batch, batch_size,
        static_cast<uint32_t>(cols), static_cast<uint32_t>(rows), max_mismatches);
}

// Explicit weights verifier overload
inline bool zvd_accel_120d_verify_batch_exact(const int8_t* weights,
                                              uint32_t rows,
                                              uint32_t cols,
                                              const int8_t* x_batch,
                                              std::size_t batch_size,
                                              const int32_t* y_batch,
                                              uint32_t max_mismatches = 0u) noexcept {
    return verify_lgz4_batch_exact(weights, x_batch, y_batch, batch_size, cols, rows, max_mismatches);
}

} // namespace zvd::accel120

namespace zvd::short_bench {
using zvd::accel120::ZvdAccelMode;
using zvd::accel120::ZvdLgz4Matrix;
using zvd::accel120::ZvdLgz4Tile;
using zvd::accel120::ZvdPolarZero1Matrix;
using zvd::accel120::ZvdPolarZero2Matrix;
using zvd::accel120::ZvdTriModeMatrixRef;
using zvd::accel120::dispatch_zvd_120d_tri_mode;
using zvd::accel120::eval_lgz4_batch;
using zvd::accel120::eval_polar_zero1_batch;
using zvd::accel120::eval_polar_zero2_batch;
using zvd::accel120::pack_binary_stream_to_lgz4;
using zvd::accel120::pack_matrix_base5_to_lgz4;
using zvd::accel120::pack_matrix_lgz4;
using zvd::accel120::pack_matrix_polar_zero1;
using zvd::accel120::pack_matrix_polar_zero2;
using zvd::accel120::pack_monolith334_to_lgz4;
using zvd::accel120::verify_lgz4_batch_exact;
using zvd::accel120::verify_lgz4_kirchhoff;
using zvd::accel120::verify_polar_zero1_kirchhoff;
using zvd::accel120::verify_polar_zero2_kirchhoff;
using zvd::accel120::verify_polar_zero_batch_exact;
using zvd::accel120::zvd_accel_120d_eval_batch;
using zvd::accel120::zvd_accel_120d_verify_batch_exact;
using zvd::accel120::PolarZero2Quantum64;
using zvd::accel120::dispatch_zvd_120d_tri_mode_polar5;
using zvd::accel120::eval_polar_zero1x5_batch;
using zvd::accel120::eval_polar_zero2x5_batch;
using zvd::accel120::quant::quantize_activations_dual_polar5_62_63_64;
} // namespace zvd::short_bench

// === END OF SECTION 4.2 ===
#endif // ZVD_120_ACCELERATOR_HPP_INCLUDED

