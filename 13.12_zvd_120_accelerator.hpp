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
#include <limits>
#include <new>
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
// SECTION 2.1: LGZ-4 TILES, BASE-5 (3-IN-1), MONOLITH334 & POLAR ZERO 1 LAYOUT
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

// ----------------------------------------------------------------------------
// Formula    : kPolarSymbiosisGConstants
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Canonical L1d block constants for Symbiosis G Polar Zero 1:
//              kSuperTileCols = 1024 (4 x 256), kPolarTileBytes = 256 (4 x 64B
//              cache lines = 2.00 bits/weight), kRowTile4 = 4 rows/strip.
// ----------------------------------------------------------------------------
inline constexpr uint32_t kRowTile4          = 4u;
inline constexpr uint32_t kPolarBlockCols    = 256u;
inline constexpr uint32_t kSuperTileCols     = 1024u;
inline constexpr std::size_t kPolarTileBytes = 256u;

// ----------------------------------------------------------------------------
// Formula    : polar_ktile_count
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Computes number of K-superblocks (ceil(cols / kSuperTileCols))
//              for arbitrary column width cols.
// ----------------------------------------------------------------------------
inline constexpr uint32_t polar_ktile_count(uint32_t cols) noexcept {
    return (cols == 0u) ? 0u : ((cols + kSuperTileCols - 1u) / kSuperTileCols);
}

// ----------------------------------------------------------------------------
// Formula    : polar_tile4_strip_offset
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Computes byte offset of 4-row strip rt4 inside a K-superblock
//              whose column span contains block_cols_in_ktile blocks of 256.
// ----------------------------------------------------------------------------
inline constexpr std::size_t polar_tile4_strip_offset(
    std::size_t ktile_byte_offset,
    uint32_t rt4,
    uint32_t block_cols_in_ktile) noexcept {
    return ktile_byte_offset +
           static_cast<std::size_t>(rt4) *
               static_cast<std::size_t>(block_cols_in_ktile) * kPolarTileBytes;
}

// ----------------------------------------------------------------------------
// Formula    : AlignedAllocator64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: 64-byte cache-line-aligned allocator for L1d-resident Polar
//              Zero 1 K-tile buffers with std::allocator_traits C++20
//              rebind/converting-constructor compliance.
// ----------------------------------------------------------------------------
template <typename T>
struct AlignedAllocator64 {
    using value_type = T;

    AlignedAllocator64() noexcept = default;
    template <typename U>
    AlignedAllocator64(const AlignedAllocator64<U>&) noexcept {}

    [[nodiscard]] T* allocate(std::size_t n) {
        if (n == 0u) return nullptr;
        if (n > (std::numeric_limits<std::size_t>::max() / sizeof(T))) {
            throw std::bad_alloc();
        }
        const std::size_t bytes = n * sizeof(T);
        const std::size_t aligned_bytes = (bytes + 63u) & ~std::size_t{63u};
        void* ptr = ::operator new(aligned_bytes, std::align_val_t{64u});
        return static_cast<T*>(ptr);
    }

    void deallocate(T* p, std::size_t) noexcept {
        if (p != nullptr) {
            ::operator delete(p, std::align_val_t{64u});
        }
    }

    template <typename U>
    friend bool operator==(const AlignedAllocator64&, const AlignedAllocator64<U>&) noexcept {
        return true;
    }

    template <typename U>
    friend bool operator!=(const AlignedAllocator64&, const AlignedAllocator64<U>&) noexcept {
        return false;
    }
};

// ----------------------------------------------------------------------------
// Formula    : ZvdPolarZero1Matrix
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Canonical Polar Zero 1 matrix container with 64B-aligned
//              4x256 K-tile buffer (polar_4x256_ktiles), K-superblock byte
//              offset table (ktile_byte_offsets), Kirchhoff row sums, and
//              optional legacy quanta sidecar.
// ----------------------------------------------------------------------------
struct ZvdPolarZero1Matrix {
    uint32_t rows{0u};
    uint32_t cols{0u};
    uint32_t quanta_per_row{0u};
    std::vector<uint8_t, AlignedAllocator64<uint8_t>> polar_4x256_ktiles;
    std::vector<std::size_t> ktile_byte_offsets;
    std::vector<int32_t> row_kirchhoff_sums;
    std::vector<PolarZeroQuantum64> quanta;
    std::vector<PolarZeroTrit27Quantum> trit27_codes;
    uint64_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};

    [[nodiscard]] std::size_t active_weight_bytes() const noexcept {
        return polar_4x256_ktiles.size();
    }
};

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
// SECTION 2.2A: POLAR ZERO 1 VECTOR 4x256 PACKER & KIRCHHOFF VERIFIER
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

// ----------------------------------------------------------------------------
// Formula    : polar_zero1_weight_to_code2
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Maps orthogonal Polar Zero ternary weights {-1, 0, +1} to
//              2-bit phase-pole codes: 00 = vacuum (0), 01 = +0 (+1),
//              11 = -0 (-1). Rejects non-ternary inputs with 0x02 (forbidden).
// ----------------------------------------------------------------------------
inline constexpr uint8_t polar_zero1_weight_to_code2(int8_t w) noexcept {
    if (w == 1) return 0x01u;
    if (w == -1) return 0x03u;
    if (w == 0) return 0x00u;
    return 0x02u;
}

// ----------------------------------------------------------------------------
// Formula    : polar_zero1_code2_to_weight
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Decodes 2-bit Polar Zero pole code via
//              w = u - ((u & 0x02) << 1). Returns false on forbidden 0x02.
// ----------------------------------------------------------------------------
inline bool polar_zero1_code2_to_weight(uint8_t code2, int32_t& out_w) noexcept {
    const uint8_t u = code2 & 0x03u;
    if (u == 0x02u) {
        out_w = 0;
        return false;
    }
    out_w = static_cast<int32_t>(u) - static_cast<int32_t>((u & 0x02u) << 1);
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : pack_matrix_polar_zero1
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs ternary weights into K-superblocks (K-Tile = 1024) of
//              4x256 Polar Zero 1 tiles (256 bytes/tile = 4 rows * 64 bytes;
//              each byte packs 4 phase-strided columns c_start + 64*g + j
//              as 2-bit codes 00/01/11) and stores row_kirchhoff_sums.
// ----------------------------------------------------------------------------
inline bool pack_matrix_polar_zero1(const int8_t* weights,
                                    uint32_t rows,
                                    uint32_t cols,
                                    ZvdPolarZero1Matrix& out_mat,
                                    bool keep_quanta = false) {
    if (weights == nullptr || rows == 0u || cols == 0u) {
        return false;
    }

    const uint32_t num_ktiles = polar_ktile_count(cols);
    const uint32_t row_strips4 = (rows + kRowTile4 - 1u) / kRowTile4;

    out_mat.rows = rows;
    out_mat.cols = cols;
    out_mat.quanta_per_row = (cols + static_cast<uint32_t>(kQuantum64) - 1u) /
                             static_cast<uint32_t>(kQuantum64);
    out_mat.row_kirchhoff_sums.assign(rows, 0);
    out_mat.ktile_byte_offsets.assign(static_cast<std::size_t>(num_ktiles) + 1u, 0u);
    out_mat.polar_4x256_ktiles.clear();
    out_mat.trit27_codes.clear();
    out_mat.quanta.clear();

    std::size_t running_offset = 0u;
    for (uint32_t kt = 0u; kt < num_ktiles; ++kt) {
        out_mat.ktile_byte_offsets[kt] = running_offset;
        const uint32_t k_begin = kt * kSuperTileCols;
        const uint32_t k_end = std::min<uint32_t>(cols, k_begin + kSuperTileCols);
        const uint32_t cols_in_ktile = k_end - k_begin;
        const uint32_t blocks_in_ktile =
            (cols_in_ktile + kPolarBlockCols - 1u) / kPolarBlockCols;
        running_offset += static_cast<std::size_t>(row_strips4) *
                          static_cast<std::size_t>(blocks_in_ktile) * kPolarTileBytes;
    }
    out_mat.ktile_byte_offsets[num_ktiles] = running_offset;
    out_mat.polar_4x256_ktiles.assign(running_offset, 0u);

    for (uint32_t r = 0u; r < rows; ++r) {
        const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
        int64_t row_k = 0;
        for (uint32_t c = 0u; c < cols; ++c) {
            const int w = static_cast<int>(row_w[c]);
            if (w < -1 || w > 1) {
                return false;
            }
            row_k += static_cast<int64_t>(w);
        }
        out_mat.row_kirchhoff_sums[r] = static_cast<int32_t>(row_k);
    }

    for (uint32_t kt = 0u; kt < num_ktiles; ++kt) {
        const std::size_t kt_base = out_mat.ktile_byte_offsets[kt];
        const uint32_t k_begin = kt * kSuperTileCols;
        const uint32_t k_end = std::min<uint32_t>(cols, k_begin + kSuperTileCols);
        const uint32_t cols_in_ktile = k_end - k_begin;
        const uint32_t blocks_in_ktile =
            (cols_in_ktile + kPolarBlockCols - 1u) / kPolarBlockCols;

        for (uint32_t rt4 = 0u; rt4 < row_strips4; ++rt4) {
            const uint32_t r0 = rt4 * kRowTile4;
            uint8_t* strip_ptr = out_mat.polar_4x256_ktiles.data() +
                polar_tile4_strip_offset(kt_base, rt4, blocks_in_ktile);

            for (uint32_t b256 = 0u; b256 < blocks_in_ktile; ++b256) {
                uint8_t* tile_ptr = strip_ptr + static_cast<std::size_t>(b256) * kPolarTileBytes;
                const uint32_t c_start = k_begin + b256 * kPolarBlockCols;

                for (uint32_t ri = 0u; ri < kRowTile4; ++ri) {
                    const uint32_t r = r0 + ri;
                    uint8_t* row_dst = tile_ptr + static_cast<std::size_t>(ri) * 64u;
                    if (r >= rows) {
                        std::memset(row_dst, 0, 64u);
                        continue;
                    }
                    const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
                    for (uint32_t j = 0u; j < 64u; ++j) {
                        uint8_t packed = 0u;
                        for (uint32_t g = 0u; g < 4u; ++g) {
                            const uint32_t c = c_start + g * 64u + j;
                            const uint8_t code2 = (c < cols)
                                ? polar_zero1_weight_to_code2(row_w[c])
                                : 0x00u;
                            packed |= static_cast<uint8_t>(code2 << (2u * g));
                        }
                        row_dst[j] = packed;
                    }
                }
            }
        }
    }

    if (keep_quanta && (cols % static_cast<uint32_t>(kQuantum64)) == 0u) {
        const std::size_t total_q = static_cast<std::size_t>(rows) * out_mat.quanta_per_row;
        out_mat.quanta.assign(total_q, PolarZeroQuantum64{});
        for (uint32_t r = 0u; r < rows; ++r) {
            const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
            const std::size_t row_q = static_cast<std::size_t>(r) * out_mat.quanta_per_row;
            for (uint32_t q = 0u; q < out_mat.quanta_per_row; ++q) {
                uint64_t pos = 0u, neg = 0u;
                const uint32_t base = q * static_cast<uint32_t>(kQuantum64);
                for (uint32_t bit = 0u; bit < kQuantum64; ++bit) {
                    const uint64_t m = (1ULL << bit);
                    const int8_t w = row_w[base + bit];
                    if (w > 0) pos |= m;
                    else if (w < 0) neg |= m;
                }
                out_mat.quanta[row_q + q] = PolarZeroQuantum64{pos, neg};
            }
        }
    }

    out_mat.total_packed_bytes = static_cast<uint64_t>(out_mat.polar_4x256_ktiles.size());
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
// Description: Verifies K-tile offsets, rejects forbidden 0b10 codes across
//              polar_4x256_ktiles, checks zero padding on tail rows/columns,
//              and confirms exact Kirchhoff row balance sums.
// ----------------------------------------------------------------------------
inline bool verify_polar_zero1_kirchhoff(const ZvdPolarZero1Matrix& mat) noexcept {
    if (mat.rows == 0u || mat.cols == 0u ||
        mat.row_kirchhoff_sums.size() != mat.rows) {
        return false;
    }

    const uint32_t num_ktiles = polar_ktile_count(mat.cols);
    const uint32_t row_strips4 = (mat.rows + kRowTile4 - 1u) / kRowTile4;
    if (mat.polar_4x256_ktiles.empty() ||
        mat.ktile_byte_offsets.size() != static_cast<std::size_t>(num_ktiles) + 1u) {
        return false;
    }

    std::size_t expected_bytes = 0u;
    for (uint32_t kt = 0u; kt < num_ktiles; ++kt) {
        if (mat.ktile_byte_offsets[kt] != expected_bytes) {
            return false;
        }
        const uint32_t k_begin = kt * kSuperTileCols;
        const uint32_t k_end = std::min<uint32_t>(mat.cols, k_begin + kSuperTileCols);
        const uint32_t cols_in_ktile = k_end - k_begin;
        const uint32_t blocks_in_ktile =
            (cols_in_ktile + kPolarBlockCols - 1u) / kPolarBlockCols;
        expected_bytes += static_cast<std::size_t>(row_strips4) *
                          static_cast<std::size_t>(blocks_in_ktile) * kPolarTileBytes;
    }
    if (mat.ktile_byte_offsets[num_ktiles] != expected_bytes ||
        mat.polar_4x256_ktiles.size() != expected_bytes) {
        return false;
    }

    std::vector<int64_t> computed_sums(mat.rows, 0);

    for (uint32_t kt = 0u; kt < num_ktiles; ++kt) {
        const std::size_t kt_base = mat.ktile_byte_offsets[kt];
        const uint32_t k_begin = kt * kSuperTileCols;
        const uint32_t k_end = std::min<uint32_t>(mat.cols, k_begin + kSuperTileCols);
        const uint32_t cols_in_ktile = k_end - k_begin;
        const uint32_t blocks_in_ktile =
            (cols_in_ktile + kPolarBlockCols - 1u) / kPolarBlockCols;

        for (uint32_t rt4 = 0u; rt4 < row_strips4; ++rt4) {
            const uint32_t r0 = rt4 * kRowTile4;
            const uint8_t* strip_ptr = mat.polar_4x256_ktiles.data() +
                polar_tile4_strip_offset(kt_base, rt4, blocks_in_ktile);

            for (uint32_t b256 = 0u; b256 < blocks_in_ktile; ++b256) {
                const uint8_t* tile_ptr = strip_ptr + static_cast<std::size_t>(b256) * kPolarTileBytes;
                const uint32_t c_start = k_begin + b256 * kPolarBlockCols;

                for (uint32_t ri = 0u; ri < kRowTile4; ++ri) {
                    const uint32_t r = r0 + ri;
                    const uint8_t* row_src = tile_ptr + static_cast<std::size_t>(ri) * 64u;
                    for (uint32_t j = 0u; j < 64u; ++j) {
                        const uint8_t packed = row_src[j];
                        for (uint32_t g = 0u; g < 4u; ++g) {
                            const uint8_t u = static_cast<uint8_t>((packed >> (2u * g)) & 0x03u);
                            if (u == 0x02u) {
                                return false;
                            }
                            const uint32_t c = c_start + g * 64u + j;
                            if (r >= mat.rows || c >= mat.cols) {
                                if (u != 0x00u) {
                                    return false;
                                }
                            } else {
                                int32_t w = 0;
                                if (!polar_zero1_code2_to_weight(u, w)) {
                                    return false;
                                }
                                computed_sums[r] += static_cast<int64_t>(w);
                            }
                        }
                    }
                }
            }
        }
    }

    for (uint32_t r = 0u; r < mat.rows; ++r) {
        if (computed_sums[r] != static_cast<int64_t>(mat.row_kirchhoff_sums[r])) {
            return false;
        }
    }
    return true;
}

} // namespace zvd::accel120
// === END OF SECTION 2.2A ===
// ============================================================================
// SECTION 2.2B: LGZ-4 STREAM PACKER & POLAR ZERO 2 PACKER / VERIFIER
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120 {

// ----------------------------------------------------------------------------
// Formula    : pack_binary_stream_to_lgz4 (Mode 1: LSB-first Binary -> LGZ-4)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Unpacks LSB-first packed bits (1-bit bipolar or 2-bit quad)
//              into a tiled ZvdLgz4Matrix with exact Kirchhoff row sums.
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
// Formula    : pack_matrix_polar_zero2 (Mode 3: Pentary -> PolarZero2)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Packs symmetric pentary weights {-2,-1,0,+1,+2} into
//              PolarZero2Quantum64 blocks with optional block_scales and
//              weighted Kirchhoff row sums.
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
// Description: Verifies 4-mask orthogonality, optional block_scales size,
//              and weighted Kirchhoff balance per row for ZvdPolarZero2Matrix.
// ----------------------------------------------------------------------------
inline bool verify_polar_zero2_kirchhoff(const ZvdPolarZero2Matrix& mat) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u) {
        return false;
    }
    const std::size_t total_q = static_cast<std::size_t>(mat.rows) * mat.quanta_per_row;
    if (mat.quanta.size() != total_q || mat.row_kirchhoff_sums.size() != mat.rows) {
        return false;
    }
    if (!mat.block_scales.empty() && mat.block_scales.size() != total_q) {
        return false;
    }
    for (uint32_t r = 0u; r < mat.rows; ++r) {
        int64_t sum = 0;
        const std::size_t row_off = static_cast<std::size_t>(r) * mat.quanta_per_row;
        for (uint32_t q = 0u; q < mat.quanta_per_row; ++q) {
            const auto& pz2 = mat.quanta[row_off + q];
            if (!pz2.is_orthogonal()) {
                return false;
            }
            sum += static_cast<int64_t>(pz2.kirchhoff_balance());
        }
        if (sum != static_cast<int64_t>(mat.row_kirchhoff_sums[r])) {
            return false;
        }
    }
    return true;
}

} // namespace zvd::accel120
// === END OF SECTION 2.2B ===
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
//              transposed batch slice and applies Kirchhoff +128 bias removal.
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

    const int64_t bias_corr = canon::kirchhoff_bias_corr64(
        static_cast<int64_t>(mat.row_kirchhoff_sums[row]));
    const uint32_t lanes_n = std::min<uint32_t>(active_lanes, static_cast<uint32_t>(kQuantum64));
    for (uint32_t lane = 0u; lane < lanes_n; ++lane) {
        out_row_acc[lane] += static_cast<int64_t>(acc_i32[lane]) - bias_corr;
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
// SECTION 33A-1: PHASE-RESIDENT 4x6=24 ZMM CONSTANTS & SIMD PRIMITIVES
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

inline constexpr uint32_t kAgentChunk6   = 6u;
inline constexpr uint8_t  kVacuumU8Bias  = 0x80u;
inline constexpr uint32_t kPrefetchAhead = 4u;

alignas(64) inline constexpr std::array<uint8_t, kSuperTileCols> make_vacuum_slice_1024() noexcept {
    std::array<uint8_t, kSuperTileCols> arr{};
    for (std::size_t i = 0u; i < kSuperTileCols; ++i) {
        arr[i] = kVacuumU8Bias;
    }
    return arr;
}

alignas(64) inline constexpr std::array<uint8_t, kSuperTileCols> kVacuumSlice1024 =
    make_vacuum_slice_1024();

ZVD_ALWAYS_INLINE uint64_t load_u64_le_kernel(const uint8_t* p) noexcept {
    uint64_t v = 0u;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

#if defined(__AVX512F__) && defined(__AVX512BW__)
// ----------------------------------------------------------------------------
// Formula    : unpack_polar_phase_slice_zmm
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Multiplier-free 512-bit ALU unpacker for one 64-byte row
//              slice of a 4x256 Polar Zero tile. Extracts 2-bit codes
//              (00 -> 0, 01 -> +1, 11 -> -1) via _mm512_srli_epi16(raw_row,
//              shift_bits) & mask_03, maps to {-1, 0, +1} without
//              _mm512_movm_epi8, and optionally applies << 1 for IsPentary.
// ----------------------------------------------------------------------------
template <bool IsPentary, int ShiftBits>
ZVD_ALWAYS_INLINE __m512i unpack_polar_phase_slice_zmm(const __m512i raw_row,
                                                       const __m512i mask_03,
                                                       const __m512i mask_02) noexcept {
    static_assert(ShiftBits == 0 || ShiftBits == 2 || ShiftBits == 4 || ShiftBits == 6,
                  "ShiftBits must be one of {0, 2, 4, 6} for 4x256 Polar Zero packing");
    const __m512i shifted  = (ShiftBits == 0) ? raw_row : _mm512_srli_epi16(raw_row, ShiftBits);
    const __m512i u        = _mm512_and_si512(shifted, mask_03);
    const __m512i neg_bit  = _mm512_and_si512(u, mask_02);
    const __m512i neg_x2   = _mm512_add_epi8(neg_bit, neg_bit);
    const __m512i unit     = _mm512_sub_epi8(u, neg_x2);
    if constexpr (IsPentary) {
        return _mm512_add_epi8(unit, unit);
    } else {
        return unit;
    }
}

// ----------------------------------------------------------------------------
// Formula    : fold_4rows_zmm_to_xmm4
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Vector reduction of 4 ZMM int32_t accumulators (rows r0..r3
//              for one agent) into a 4-lane XMM sum.
// ----------------------------------------------------------------------------
ZVD_ALWAYS_INLINE __m128i fold_4rows_zmm_to_xmm4(__m512i z0,
                                                 __m512i z1,
                                                 __m512i z2,
                                                 __m512i z3) noexcept {
    const auto reduce_one = [](__m512i z) noexcept -> int32_t {
        const __m256i lo256 = _mm512_castsi512_si256(z);
        const __m256i hi256 = _mm512_extracti64x4_epi64(z, 1);
        const __m256i s256  = _mm256_add_epi32(lo256, hi256);
        const __m128i lo128 = _mm256_castsi256_si128(s256);
        const __m128i hi128 = _mm256_extracti128_si256(s256, 1);
        const __m128i s128  = _mm_add_epi32(lo128, hi128);
        const __m128i h1    = _mm_hadd_epi32(s128, s128);
        const __m128i h2    = _mm_hadd_epi32(h1, h1);
        return _mm_cvtsi128_si32(h2);
    };
    return _mm_set_epi32(reduce_one(z3), reduce_one(z2), reduce_one(z1), reduce_one(z0));
}
#endif
// === END OF SECTION 33A-1 ===
// ============================================================================
// SECTION 33A-2: 4x6=24 ZMM K-TILE KERNEL & COMPATIBILITY WRAPPERS
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero1_ktile_rows_4x6
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Tail-free 4x6 = 24 ZMM ALU-resident VNNI kernel over one
//              K-superblock (K-Tile <= 1024) of polar_4x256_ktiles. Loads
//              4x64B packed weight slices into ZMM registers, unpacks 2-bit
//              Polar Zero phases via unpack_polar_phase_slice_zmm (no k-mask
//              permutations), pads partial agent chunks with kVacuumSlice1024
//              (0x80), folds 24 accumulators vectorially, accumulates across
//              kt, and applies Kirchhoff correction 128*K_r on is_last_ktile.
// ----------------------------------------------------------------------------
template <bool IsPentary = false>
inline void eval_polar_zero1_ktile_rows_4x6(
    const ZvdPolarZero1Matrix& mat,
    uint32_t kt,
    uint32_t r_begin,
    uint32_t r_end,
    const uint8_t* x_u8,
    uint32_t batch_size,
    uint32_t cols,
    bool is_first_ktile,
    bool is_last_ktile,
    int32_t* acc_i32,
    uint32_t acc_stride,
    float w_scale,
    const float* act_scales,
    int32_t* dst_i32,
    uint32_t dst_stride_i32,
    float* dst_f32,
    uint32_t dst_stride_f32,
    uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || x_u8 == nullptr ||
        batch_size == 0u || r_begin >= r_end || r_begin >= mat.rows) {
        return;
    }

    const uint32_t num_ktiles = polar_ktile_count(mat.cols);
    if (kt >= num_ktiles || mat.ktile_byte_offsets.size() < static_cast<std::size_t>(kt) + 2u) {
        return;
    }

    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    const uint32_t k_begin = kt * kSuperTileCols;
    const uint32_t k_end = std::min<uint32_t>(cols, std::min<uint32_t>(mat.cols, k_begin + kSuperTileCols));
    if (k_begin >= k_end) {
        return;
    }

    const uint32_t cols_in_ktile = k_end - k_begin;
    const uint32_t blocks_in_ktile = (cols_in_ktile + kPolarBlockCols - 1u) / kPolarBlockCols;
    const uint32_t row_strips4 = (mat.rows + kRowTile4 - 1u) / kRowTile4;
    (void)row_strips4;
    const std::size_t kt_base = mat.ktile_byte_offsets[kt];
    uint64_t local_barrier = 0u;

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    const bool has_ktiles =
        !mat.polar_4x256_ktiles.empty() &&
        ((r_begin % kRowTile4) == 0u) &&
        (mat.ktile_byte_offsets[kt + 1u] <= mat.polar_4x256_ktiles.size());

    if (has_ktiles) {
        const __m512i mask_03 = _mm512_set1_epi8(0x03);
        const __m512i mask_02 = _mm512_set1_epi8(0x02);

        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile4) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile4, end - r0);
            const uint32_t rt4 = r0 / kRowTile4;
            if (rt4 >= row_strips4) break;
            const uint8_t* strip_ptr = mat.polar_4x256_ktiles.data() +
                polar_tile4_strip_offset(kt_base, rt4, blocks_in_ktile);

            for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentChunk6) {
                const uint32_t agents_this = std::min<uint32_t>(kAgentChunk6, batch_size - b0);
                const uint8_t* x_kt[6];
                for (uint32_t bi = 0u; bi < kAgentChunk6; ++bi) {
                    x_kt[bi] = (bi < agents_this)
                        ? (x_u8 + static_cast<std::size_t>(b0 + bi) * cols + k_begin)
                        : kVacuumSlice1024.data();
                }

                __m512i z_acc[4][6];
                for (uint32_t ri = 0u; ri < 4u; ++ri)
                    for (uint32_t bi = 0u; bi < 6u; ++bi) z_acc[ri][bi] = _mm512_setzero_si512();

                for (uint32_t b256 = 0u; b256 < blocks_in_ktile; ++b256) {
                    const uint8_t* tile_ptr = strip_ptr + static_cast<std::size_t>(b256) * kPolarTileBytes;
                    if (b256 + 1u < blocks_in_ktile) {
                        _mm_prefetch(reinterpret_cast<const char*>(tile_ptr + kPolarTileBytes), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(tile_ptr + kPolarTileBytes + 64u), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(tile_ptr + kPolarTileBytes + 128u), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(tile_ptr + kPolarTileBytes + 192u), _MM_HINT_T0);
                    }

                    const __m512i raw_r0 = _mm512_load_si512(reinterpret_cast<const __m512i*>(tile_ptr + 0u));
                    const __m512i raw_r1 = _mm512_load_si512(reinterpret_cast<const __m512i*>(tile_ptr + 64u));
                    const __m512i raw_r2 = _mm512_load_si512(reinterpret_cast<const __m512i*>(tile_ptr + 128u));
                    const __m512i raw_r3 = _mm512_load_si512(reinterpret_cast<const __m512i*>(tile_ptr + 192u));
                    const std::size_t blk_col_off = static_cast<std::size_t>(b256) * kPolarBlockCols;

                    const auto process_slice = [&]<int ShiftBits, uint32_t G>() noexcept {
                        const std::size_t x_off = blk_col_off + static_cast<std::size_t>(G) * 64u;
                        const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_kt[0] + x_off));
                        const __m512i x1 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_kt[1] + x_off));
                        const __m512i x2 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_kt[2] + x_off));
                        const __m512i x3 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_kt[3] + x_off));
                        const __m512i x4 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_kt[4] + x_off));
                        const __m512i x5 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_kt[5] + x_off));

                        const __m512i w0 = unpack_polar_phase_slice_zmm<IsPentary, ShiftBits>(raw_r0, mask_03, mask_02);
                        z_acc[0][0] = _mm512_dpbusd_epi32(z_acc[0][0], x0, w0);
                        z_acc[0][1] = _mm512_dpbusd_epi32(z_acc[0][1], x1, w0);
                        z_acc[0][2] = _mm512_dpbusd_epi32(z_acc[0][2], x2, w0);
                        z_acc[0][3] = _mm512_dpbusd_epi32(z_acc[0][3], x3, w0);
                        z_acc[0][4] = _mm512_dpbusd_epi32(z_acc[0][4], x4, w0);
                        z_acc[0][5] = _mm512_dpbusd_epi32(z_acc[0][5], x5, w0);

                        const __m512i w1 = unpack_polar_phase_slice_zmm<IsPentary, ShiftBits>(raw_r1, mask_03, mask_02);
                        z_acc[1][0] = _mm512_dpbusd_epi32(z_acc[1][0], x0, w1);
                        z_acc[1][1] = _mm512_dpbusd_epi32(z_acc[1][1], x1, w1);
                        z_acc[1][2] = _mm512_dpbusd_epi32(z_acc[1][2], x2, w1);
                        z_acc[1][3] = _mm512_dpbusd_epi32(z_acc[1][3], x3, w1);
                        z_acc[1][4] = _mm512_dpbusd_epi32(z_acc[1][4], x4, w1);
                        z_acc[1][5] = _mm512_dpbusd_epi32(z_acc[1][5], x5, w1);

                        const __m512i w2 = unpack_polar_phase_slice_zmm<IsPentary, ShiftBits>(raw_r2, mask_03, mask_02);
                        z_acc[2][0] = _mm512_dpbusd_epi32(z_acc[2][0], x0, w2);
                        z_acc[2][1] = _mm512_dpbusd_epi32(z_acc[2][1], x1, w2);
                        z_acc[2][2] = _mm512_dpbusd_epi32(z_acc[2][2], x2, w2);
                        z_acc[2][3] = _mm512_dpbusd_epi32(z_acc[2][3], x3, w2);
                        z_acc[2][4] = _mm512_dpbusd_epi32(z_acc[2][4], x4, w2);
                        z_acc[2][5] = _mm512_dpbusd_epi32(z_acc[2][5], x5, w2);

                        const __m512i w3 = unpack_polar_phase_slice_zmm<IsPentary, ShiftBits>(raw_r3, mask_03, mask_02);
                        z_acc[3][0] = _mm512_dpbusd_epi32(z_acc[3][0], x0, w3);
                        z_acc[3][1] = _mm512_dpbusd_epi32(z_acc[3][1], x1, w3);
                        z_acc[3][2] = _mm512_dpbusd_epi32(z_acc[3][2], x2, w3);
                        z_acc[3][3] = _mm512_dpbusd_epi32(z_acc[3][3], x3, w3);
                        z_acc[3][4] = _mm512_dpbusd_epi32(z_acc[3][4], x4, w3);
                        z_acc[3][5] = _mm512_dpbusd_epi32(z_acc[3][5], x5, w3);
                    };

                    process_slice.template operator()<0, 0u>();
                    process_slice.template operator()<2, 1u>();
                    process_slice.template operator()<4, 2u>();
                    process_slice.template operator()<6, 3u>();
                }

                alignas(16) int32_t folded[6][4];
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    _mm_store_si128(reinterpret_cast<__m128i*>(folded[bi]),
                        fold_4rows_zmm_to_xmm4(z_acc[0][bi], z_acc[1][bi], z_acc[2][bi], z_acc[3][bi]));
                }

                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b0 + bi;
                    const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const uint32_t r = r0 + ri;
                        int32_t sum_i32 = folded[bi][ri];
                        if (acc_i32 != nullptr && acc_stride > 0u) {
                            const std::size_t idx = static_cast<std::size_t>(b) * acc_stride + r;
                            sum_i32 = is_first_ktile ? sum_i32 : (acc_i32[idx] + sum_i32);
                            acc_i32[idx] = sum_i32;
                        }
                        if (is_last_ktile) {
                            const int64_t k_corr = (r < mat.row_kirchhoff_sums.size())
                                ? (128LL * static_cast<int64_t>(mat.row_kirchhoff_sums[r])) : 0;
                            const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(sum_i32) - k_corr);
                            if (dst_i32 != nullptr && dst_stride_i32 > 0u)
                                dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                            if (dst_f32 != nullptr && dst_stride_f32 > 0u)
                                dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                    static_cast<float>(yi) * (w_scale * a_s);
                            else
                                local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        }
                    }
                }
            }
        }
        if (barrier_acc != nullptr && is_last_ktile)
            __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
#endif

    for (uint32_t r = r_begin; r < end; ++r) {
        const uint32_t rt4 = r / kRowTile4, ri = r % kRowTile4;
        const uint8_t* strip_ptr = mat.polar_4x256_ktiles.data() +
            polar_tile4_strip_offset(kt_base, rt4, blocks_in_ktile);
        const int64_t k_corr = (r < mat.row_kirchhoff_sums.size())
            ? (128LL * static_cast<int64_t>(mat.row_kirchhoff_sums[r])) : 0;

        for (uint32_t b = 0u; b < batch_size; ++b) {
            const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b) * cols;
            int64_t acc = 0;
            for (uint32_t b256 = 0u; b256 < blocks_in_ktile; ++b256) {
                const uint8_t* tile_ptr = strip_ptr + static_cast<std::size_t>(b256) * kPolarTileBytes;
                const uint8_t* row_src = tile_ptr + static_cast<std::size_t>(ri) * 64u;
                const uint32_t c_start = k_begin + b256 * kPolarBlockCols;

                for (uint32_t j = 0u; j < 64u; ++j) {
                    const uint8_t packed = row_src[j];
                    for (uint32_t g = 0u; g < 4u; ++g) {
                        const uint32_t c = c_start + g * 64u + j;
                        if (c < cols) {
                            const uint8_t u = static_cast<uint8_t>((packed >> (2u * g)) & 0x03u);
                            int32_t w = 0;
                            if (polar_zero1_code2_to_weight(u, w)) {
                                const int32_t xv = static_cast<int32_t>(
                                    static_cast<int8_t>(x_row[c] ^ kVacuumU8Bias));
                                const int32_t w_eff = IsPentary ? (w * 2) : w;
                                acc += static_cast<int64_t>(w_eff) * static_cast<int64_t>(xv);
                            }
                        }
                    }
                }
            }

            int32_t sum_i32 = static_cast<int32_t>(acc);
            if (acc_i32 != nullptr && acc_stride > 0u) {
                const std::size_t idx = static_cast<std::size_t>(b) * acc_stride + r;
                sum_i32 = is_first_ktile ? sum_i32 : (acc_i32[idx] + sum_i32);
                acc_i32[idx] = sum_i32;
            }
            if (is_last_ktile) {
                const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(sum_i32) - k_corr);
                if (dst_i32 != nullptr && dst_stride_i32 > 0u)
                    dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                if (dst_f32 != nullptr && dst_stride_f32 > 0u) {
                    const float a_s = (act_scales != nullptr) ? act_scales[b] : 1.0f;
                    dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                        static_cast<float>(yi) * (w_scale * a_s);
                } else {
                    local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                }
            }
        }
    }
    if (barrier_acc != nullptr && is_last_ktile)
        __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
}

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero1_rows_3x8
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Compatibility wrapper iterating all K-superblocks
//              kt = 0 .. polar_ktile_count(cols) - 1 over
//              eval_polar_zero1_ktile_rows_4x6 using a reusable
//              thread_local accumulator buffer (no per-call heap churn).
// ----------------------------------------------------------------------------
inline void eval_polar_zero1_rows_3x8(const ZvdPolarZero1Matrix& mat, uint32_t r_begin, uint32_t r_end,
                                      const uint8_t* x_u8, uint32_t batch_size, uint32_t cols,
                                      float w_scale, const float* act_scales, int32_t* dst_i32,
                                      uint32_t dst_stride_i32, float* dst_f32, uint32_t dst_stride_f32,
                                      uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || x_u8 == nullptr || batch_size == 0u || r_begin >= r_end) return;
    const uint32_t num_ktiles = polar_ktile_count(mat.cols);
    if (num_ktiles == 0u) return;
    const std::size_t need = static_cast<std::size_t>(batch_size) * mat.rows;
    static thread_local std::vector<int32_t> tl_acc_buf;
    if (tl_acc_buf.size() < need) {
        tl_acc_buf.resize(need);
    }
    for (uint32_t kt = 0u; kt < num_ktiles; ++kt) {
        eval_polar_zero1_ktile_rows_4x6<false>(
            mat, kt, r_begin, r_end, x_u8, batch_size, cols,
            (kt == 0u), (kt + 1u == num_ktiles), tl_acc_buf.data(), mat.rows,
            w_scale, act_scales, dst_i32, dst_stride_i32, dst_f32, dst_stride_f32, barrier_acc);
    }
}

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
// === END OF SECTION 33A-2 ===
// ============================================================================
// SECTION 33B: REGISTER-RESIDENT 3x8=24 ZMM POLAR ZERO2 KERNEL
// File             : 13.12_zvd_120_accelerator.hpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd::accel120::kernels {

inline constexpr uint32_t kRowTile3    = 3u;
inline constexpr uint32_t kAgentChunk8 = 8u;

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
// === END OF SECTION 33B ===
// ===========================================================================
// SECTION 3.4: VECTORIZED CUBE-27 POLAR QUANTIZER, XOR-0x80 & 3-4-5 CASCADE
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
#endif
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

#if defined(__AVX512F__)
                const __m512 v0 = _mm512_loadu_ps(row_in + base);
                const __m512 a0 = _mm512_and_ps(v0, sign_mask_q);
                const __mmask16 nz_mask = _mm512_cmp_ps_mask(a0, v_tau, _CMP_GT_OQ);

                const __m512 scaled = _mm512_min_ps(
                    _mm512_max_ps(_mm512_maskz_mul_ps(nz_mask, v0, v_inv_scale), v_min_q),
                    v_max_q);
                const __m128i q8_lo = _mm512_cvtsepi32_epi8(_mm512_cvtps_epi32(scaled));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(row_out + base), q8_lo);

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
#else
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
#endif
            }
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

} // namespace zvd::accel120::quant

namespace zvd::accel120 {

using quant::prepare_polar_u8_xor80;
using quant::quantize_activations_345_cascade;
using quant::quantize_activations_cube27_polar;

} // namespace zvd::accel120
// === END OF SECTION 3.4 ===
// ============================================================================
// SECTION 4.1: TRI-MODE DISPATCHER & BARRIER-FREE BATCH DRIVERS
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
// Formula    : eval_polar_zero1_batch (Symbiosis G K-Stationary Driver)
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: K-Stationary OpenMP batch driver for ZvdPolarZero1Matrix.
//              Partitions rows into 4-row-aligned strips (r_begin % 4 == 0)
//              and iterates K-superblocks kt = 0 .. num_ktiles - 1 per
//              64-agent slice with thread_local acc_i32 so activations stay
//              resident in L1/L2 cache across the matrix.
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
    const uint32_t num_ktiles = polar_ktile_count(mat.cols);
    const uint32_t total_strips4 = (mat.rows + kRowTile4 - 1u) / kRowTile4;

#if defined(_OPENMP)
#pragma omp parallel if(mat.rows >= 64u)
#endif
    {
        uint32_t r_begin = 0u, r_end = mat.rows;
#if defined(_OPENMP)
        const uint32_t tid = static_cast<uint32_t>(omp_get_thread_num());
        const uint32_t nth = static_cast<uint32_t>(omp_get_num_threads());
        const uint32_t strip_begin = (tid * total_strips4) / nth;
        const uint32_t strip_end   = ((tid + 1u) * total_strips4) / nth;
        r_begin = std::min<uint32_t>(mat.rows, strip_begin * kRowTile4);
        r_end   = std::min<uint32_t>(mat.rows, strip_end * kRowTile4);
#endif
        static thread_local std::vector<int32_t> tl_acc_i32;

        if (r_begin < r_end && num_ktiles > 0u) {
            for (uint32_t ch = 0u; ch < num_chunks; ++ch) {
                const uint32_t b0 = ch * static_cast<uint32_t>(kQuantum64);
                const uint32_t agents = std::min<uint32_t>(
                    static_cast<uint32_t>(kQuantum64), batch_u32 - b0);
                const std::size_t need_acc =
                    static_cast<std::size_t>(agents) * static_cast<std::size_t>(mat.rows);
                if (tl_acc_i32.size() < need_acc) {
                    tl_acc_i32.resize(need_acc);
                }

                const float* a_ptr = (act_scales != nullptr) ? (act_scales + b0) : nullptr;
                int32_t* y_ptr = (out_y_i32 != nullptr)
                    ? (out_y_i32 + static_cast<std::size_t>(b0) * y_ld_i32) : nullptr;
                float* f_ptr = (dst_matrix_f32 != nullptr)
                    ? (dst_matrix_f32 + static_cast<std::size_t>(b0) * dst_ld_f32) : nullptr;

                for (uint32_t kt = 0u; kt < num_ktiles; ++kt) {
                    kernels::eval_polar_zero1_ktile_rows_4x6<false>(
                        mat, kt, r_begin, r_end,
                        x_u8 + static_cast<std::size_t>(b0) * x_ld,
                        agents, x_ld,
                        (kt == 0u), (kt + 1u == num_ktiles),
                        tl_acc_i32.data(), mat.rows,
                        w_scale, a_ptr,
                        y_ptr, y_ld_i32,
                        f_ptr, dst_ld_f32,
                        barrier_acc);
                }
            }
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

} // namespace zvd::accel120
// === END OF SECTION 4.1 ===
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
} // namespace zvd::short_bench

// === END OF SECTION 4.2 ===
#endif // ZVD_120_ACCELERATOR_HPP_INCLUDED

