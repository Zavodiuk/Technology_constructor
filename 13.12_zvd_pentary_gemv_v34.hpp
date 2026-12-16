// ============================================================================
// SECTION 0: HEADER, GUARDS, SIMD/OPENMP DETECTORS, CONSTANTS & STRUCTS
// ============================================================================

/* =============================================================================
 *  MODULE:     ZVD PENTARY GEMV KERNEL (PLANAR-120D / PLANAR-960D)
 *  FILE:       13.12_zvd_pentary_gemv_v34.hpp
 *  VERSION:    V34.0-13.12-SUPREME-C20
 *  STANDARD:   C++20 | alignas(64) | Zero-Heap Hot Paths
 *
 *  Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
 *  Location:   Varna, Bulgaria
 *
 *  Proprietary and confidential architecture of the ZVD-120D computing stack.
 *  Unauthorized copying, modification, distribution, or reverse engineering
 *  of this file or any portion thereof is strictly prohibited without prior
 *  written permission of the copyright holder.
 * ============================================================================= */

#pragma once
#ifndef ZVD_PENTARY_GEMV_V34_INCLUDED
#define ZVD_PENTARY_GEMV_V34_INCLUDED

#ifndef ZVD_HAS_PENTARY_GEMV
#define ZVD_HAS_PENTARY_GEMV 1
#endif

#ifndef ZVD_HAS_PENTARY_GEMV_V34
#define ZVD_HAS_PENTARY_GEMV_V34 1
#endif

#ifndef ZVD_PENTARY_GEMV_13_12
#define ZVD_PENTARY_GEMV_13_12 1
#endif

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string_view>

#if defined(__AVX2__) || (defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VL__))
#include <immintrin.h>
#endif

#if defined(_OPENMP)
#include <omp.h>
#endif

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VL__)
#define ZVD_GEMV_HAS_AVX512BW 1
#else
#define ZVD_GEMV_HAS_AVX512BW 0
#endif

#if defined(__AVX2__)
#define ZVD_GEMV_HAS_AVX2 1
#else
#define ZVD_GEMV_HAS_AVX2 0
#endif

#define ZVD_GEMV_NOEXCEPT noexcept

#if defined(_MSC_VER)
#define ZVD_GEMV_RESTRICT __restrict
#elif defined(__GNUC__) || defined(__clang__)
#define ZVD_GEMV_RESTRICT __restrict__
#else
#define ZVD_GEMV_RESTRICT
#endif

#if !defined(ZVD_NO_MAIN)
#define ZVD_NO_MAIN 1
#endif

#if defined(ZVD_DATACENTER_NODE_V28_INCLUDED) || defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#if !defined(ZVD_HAS_DATACENTER_CORE)
#define ZVD_HAS_DATACENTER_CORE 1
#endif
#if !defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif
#elif defined(__has_include)
#if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
#include "13.12_zvd_datacenter_node_v28_lite.c"
#if !defined(ZVD_HAS_DATACENTER_CORE)
#define ZVD_HAS_DATACENTER_CORE 1
#endif
#if !defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif
#endif
#endif

#if defined(ZVD_SPHERICAL_ROUTER_V32_INCLUDED)
#if !defined(ZVD_HAS_SPHERICAL_ROUTER)
#define ZVD_HAS_SPHERICAL_ROUTER 1
#endif
#if !defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
#define ZVD_HAS_SPHERICAL_ROUTER_V32 1
#endif
#elif !defined(ZVD_HAS_SPHERICAL_ROUTER) && defined(__has_include)
#if __has_include("13.12_zvd_spherical_router_v32.hpp")
#include "13.12_zvd_spherical_router_v32.hpp"
#if !defined(ZVD_HAS_SPHERICAL_ROUTER)
#define ZVD_HAS_SPHERICAL_ROUTER 1
#endif
#if !defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
#define ZVD_HAS_SPHERICAL_ROUTER_V32 1
#endif
#endif
#endif

#if !defined(ZVD_HAS_SPHERICAL_ROUTER) && !defined(ZVD_SPHERICAL_ROUTER_V32_INCLUDED)
struct alignas(8) ZvdSphericalCoord {
    uint8_t sector_id;
    uint8_t shell_id;
    uint8_t domain;
    uint8_t weakest_bit;
    uint8_t resonance_lock;
    int8_t gl_invariant;
    uint8_t reserved[2];
};
static_assert(sizeof(ZvdSphericalCoord) == 8u, "Fallback ZvdSphericalCoord must be 8 bytes");
#endif

namespace zvd::gemv34 {

inline constexpr std::size_t kCacheLineBytes = 64u;

inline constexpr std::size_t kDim120 = 120u;
inline constexpr std::size_t kDim60 = 60u;
inline constexpr std::size_t kFact2 = 2u;
inline constexpr std::size_t kFact3 = 6u;
inline constexpr std::size_t kFact4 = 24u;
inline constexpr std::size_t kFact5 = 120u;
inline constexpr std::size_t kBridge150 = 150u;

inline constexpr int kPentaryMinWeight = -2;
inline constexpr int kPentaryMaxWeight = 2;
inline constexpr int kPentaryBias = 2;
inline constexpr std::size_t kPentaryRadix = 5u;
inline constexpr std::size_t kPentaryWeightsPerByte = 3u;
inline constexpr std::size_t kPentaryMaxCode = 124u;
inline constexpr std::size_t kPentaryCodeSpace = 125u;
inline constexpr uint8_t kZeroTripletByte = 62u; // 25*2 + 5*2 + 2
inline constexpr uint16_t kRecip5Q10 = 205u;     // floor(1024/5) + 1

inline constexpr std::size_t kSuperblockElems120 = 120u;
inline constexpr std::size_t kSuperblockPackedBytes40 = 40u;
inline constexpr std::size_t kSuperblockStripes3 = 3u;
inline constexpr std::size_t kSuperblockStripeElems40 = 40u;
inline constexpr std::size_t kSparseMaskBits40 = 40u;
inline constexpr uint64_t kSparseMask40AllOnes = (1ULL << kSparseMaskBits40) - 1ULL;

inline constexpr std::size_t kMacroBlockMultiplier8 = 8u;
inline constexpr std::size_t kMacroBlockElems960 = kSuperblockElems120 * kMacroBlockMultiplier8;
inline constexpr std::size_t kMacroBlockPackedBytes320 =
    kSuperblockPackedBytes40 * kMacroBlockMultiplier8; // 320 B = 5 * 64 B

static_assert(kDim120 == kFact5, "kDim120 must equal 5!");
static_assert(kBridge150 == kFact3 + kFact4 + kFact5, "kBridge150 must equal 3! + 4! + 5!");
static_assert(kZeroTripletByte == 25u * 2u + 5u * 2u + 2u, "Zero triplet byte must be 62");
static_assert(kPentaryMaxCode * kRecip5Q10 < 32768u, "Q10 multiply must fit in signed int16");
static_assert((kMacroBlockPackedBytes320 % kCacheLineBytes) == 0u,
              "Macroblock packed size (320 B) must be cache-line aligned");
static_assert((kMacroBlockPackedBytes320 % kSuperblockPackedBytes40) == 0u,
              "Macroblock packed size must be an exact multiple of 40 B");

#if defined(ZVD_DIM_120)
static_assert(static_cast<std::size_t>(ZVD_DIM_120) == kDim120, "ZVD_DIM_120 mismatch");
#endif
#if defined(ZVD_FACT_5)
static_assert(static_cast<std::size_t>(ZVD_FACT_5) == kFact5, "ZVD_FACT_5 mismatch");
#endif

struct alignas(kCacheLineBytes) ZvdPentaryDenseMatrix {
    const uint8_t* ZVD_GEMV_RESTRICT packed_weights{nullptr};
    std::size_t rows{0u};
    std::size_t cols{0u};
    std::size_t row_stride_packed{0u};
};

struct alignas(kCacheLineBytes) ZvdPentarySparse120Matrix {
    const uint8_t* ZVD_GEMV_RESTRICT packed_weights{nullptr};
    const uint64_t* ZVD_GEMV_RESTRICT nonzero_masks40{nullptr};
    const std::size_t* ZVD_GEMV_RESTRICT row_nz_offsets{nullptr};
    std::size_t rows{0u};
    std::size_t cols{0u};
    std::size_t superblocks_per_row{0u};
};

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 0
// ============================================================================
// ============================================================================
// SECTION 1A: ZERO-LUT BASE-5 CODEC & LGZ-345 DECOMPOSITION
// ============================================================================
namespace zvd::gemv34 {

constexpr int8_t clamp_pentary(int v) ZVD_GEMV_NOEXCEPT {
    return static_cast<int8_t>(v < -2 ? -2 : (v > 2 ? 2 : v));
}

constexpr uint8_t pack_triplet_base5(int8_t w0, int8_t w1, int8_t w2) ZVD_GEMV_NOEXCEPT {
    const unsigned d0 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w0)) + 2);
    const unsigned d1 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w1)) + 2);
    const unsigned d2 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w2)) + 2);
    return static_cast<uint8_t>((d0 * 25u) + (d1 * 5u) + d2);
}

constexpr bool unpack_triplet_zerolut(uint8_t code, int8_t out_w[3]) ZVD_GEMV_NOEXCEPT {
    if (!out_w || code >= kPentaryCodeSpace) {
        return false;
    }
    const unsigned u = static_cast<unsigned>(code);
    const unsigned q01 = (u * kRecip5Q10) >> 10u;
    const unsigned d2 = u - ((q01 << 2u) + q01);
    const unsigned d0 = (q01 * kRecip5Q10) >> 10u;
    const unsigned d1 = q01 - ((d0 << 2u) + d0);

    out_w[0] = static_cast<int8_t>(static_cast<int>(d0) - 2);
    out_w[1] = static_cast<int8_t>(static_cast<int>(d1) - 2);
    out_w[2] = static_cast<int8_t>(static_cast<int>(d2) - 2);
    return true;
}

constexpr void decompose_pentary_lgz345(int8_t w, int8_t& out_t3, uint8_t& out_q4) ZVD_GEMV_NOEXCEPT {
    const int8_t cw = clamp_pentary(static_cast<int>(w));
    if (cw > 0) {
        out_t3 = 1;
        out_q4 = (cw == 2) ? 1u : 0u;
    } else if (cw < 0) {
        out_t3 = -1;
        out_q4 = (cw == -2) ? 1u : 0u;
    } else {
        out_t3 = 0;
        out_q4 = 0u;
    }
}

constexpr std::size_t calc_dense_row_stride_bytes(std::size_t cols) ZVD_GEMV_NOEXCEPT {
    const std::size_t triplets = (cols + 2u) / 3u;
    const std::size_t aligned = ((triplets + kCacheLineBytes - 1u) / kCacheLineBytes) * kCacheLineBytes;
    return (aligned > 0u) ? aligned : 64u;
}

constexpr std::size_t calc_superblocks_per_row(std::size_t cols) ZVD_GEMV_NOEXCEPT {
    return (cols + kSuperblockElems120 - 1u) / kSuperblockElems120;
}

inline bool pack_row_planar_dense(
    const int8_t* ZVD_GEMV_RESTRICT row_w,
    std::size_t cols,
    uint8_t* ZVD_GEMV_RESTRICT dst_packed,
    std::size_t dst_stride_bytes) ZVD_GEMV_NOEXCEPT {
    if (!dst_packed) {
        return false;
    }
    const std::size_t min_stride = calc_dense_row_stride_bytes(cols);
    if (dst_stride_bytes < min_stride) {
        return false;
    }
    for (std::size_t i = 0u; i < dst_stride_bytes; ++i) {
        dst_packed[i] = kZeroTripletByte;
    }
    if (cols == 0u) {
        return true;
    }
    if (!row_w) {
        return false;
    }

    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
        const std::size_t base_col = mb * kMacroBlockElems960;
        uint8_t* dst_mb = dst_packed + mb * kMacroBlockPackedBytes320;
        for (std::size_t t = 0u; t < kMacroBlockPackedBytes320; ++t) {
            const int8_t w0 = row_w[base_col + t];
            const int8_t w1 = row_w[base_col + t + kMacroBlockPackedBytes320];
            const int8_t w2 = row_w[base_col + t + (2u * kMacroBlockPackedBytes320)];
            dst_mb[t] = pack_triplet_base5(w0, w1, w2);
        }
    }

    const std::size_t rem_start = macro_blocks * kMacroBlockElems960;
    const std::size_t rem_cols = cols - rem_start;
    if (rem_cols > 0u) {
        uint8_t* dst_rem = dst_packed + macro_blocks * kMacroBlockPackedBytes320;
        const std::size_t rem_triplets = (rem_cols + 2u) / 3u;
        for (std::size_t t = 0u; t < rem_triplets; ++t) {
            const std::size_t idx0 = rem_start + t;
            const std::size_t idx1 = idx0 + rem_triplets;
            const std::size_t idx2 = idx1 + rem_triplets;
            const int8_t w0 = (idx0 < cols) ? row_w[idx0] : int8_t{0};
            const int8_t w1 = (idx1 < cols) ? row_w[idx1] : int8_t{0};
            const int8_t w2 = (idx2 < cols) ? row_w[idx2] : int8_t{0};
            dst_rem[t] = pack_triplet_base5(w0, w1, w2);
        }
    }
    return true;
}

inline bool pack_row_sparse120(
    const int8_t* ZVD_GEMV_RESTRICT row_w,
    std::size_t cols,
    uint64_t* ZVD_GEMV_RESTRICT out_masks,
    std::size_t mask_cap,
    uint8_t* ZVD_GEMV_RESTRICT out_nz_packed,
    std::size_t nz_cap_bytes,
    std::size_t* out_row_nz_count = nullptr) ZVD_GEMV_NOEXCEPT {
    if (out_row_nz_count) {
        *out_row_nz_count = 0u;
    }
    const std::size_t sb_cnt = calc_superblocks_per_row(cols);
    if (sb_cnt == 0u) {
        return true;
    }
    if (!row_w || !out_masks || mask_cap < sb_cnt || !out_nz_packed) {
        return false;
    }

    std::size_t written = 0u;
    for (std::size_t sb = 0u; sb < sb_cnt; ++sb) {
        uint64_t mask = 0ULL;
        const std::size_t base_col = sb * kSuperblockElems120;
        for (std::size_t t = 0u; t < kSuperblockPackedBytes40; ++t) {
            const std::size_t idx0 = base_col + t;
            const std::size_t idx1 = idx0 + kSuperblockPackedBytes40;
            const std::size_t idx2 = idx1 + kSuperblockPackedBytes40;
            const int8_t w0 = (idx0 < cols) ? clamp_pentary(row_w[idx0]) : int8_t{0};
            const int8_t w1 = (idx1 < cols) ? clamp_pentary(row_w[idx1]) : int8_t{0};
            const int8_t w2 = (idx2 < cols) ? clamp_pentary(row_w[idx2]) : int8_t{0};
            if (w0 != 0 || w1 != 0 || w2 != 0) {
                mask |= (1ULL << t);
                if (written >= nz_cap_bytes) {
                    return false;
                }
                out_nz_packed[written++] = pack_triplet_base5(w0, w1, w2);
            }
        }
        out_masks[sb] = mask;
    }
    if (out_row_nz_count) {
        *out_row_nz_count = written;
    }
    return true;
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 1A
// ============================================================================
// ============================================================================
// SECTION 1B: FACTORIAL S5 HORNER, KIRCHHOFF PREDICATE & SWAR ZERO-WORD
// ============================================================================
namespace zvd::gemv34 {

constexpr std::size_t kFactorial4Count = 24u;
constexpr std::size_t kFactorial5Count = 120u;
constexpr std::size_t kBridge150PyramidSum = 150u;
constexpr uint64_t kZeroFactorial24Word = 0x3E3E3E3E3E3E3E3EULL;

constexpr bool kirchhoff_triplet_is_balanced(uint8_t code) ZVD_GEMV_NOEXCEPT {
    return (code >= 26u) && (code <= 98u) && (((code - kZeroTripletByte) & 3u) == 0u);
}

constexpr bool is_zero_factorial24_word(uint64_t w64) ZVD_GEMV_NOEXCEPT {
    return w64 == kZeroFactorial24Word;
}

constexpr uint8_t horner_factorial_s5_encode(
    uint8_t c4,
    uint8_t c3,
    uint8_t c2,
    uint8_t c1) ZVD_GEMV_NOEXCEPT {
    const unsigned d4 = static_cast<unsigned>(c4) % 5u;
    const unsigned d3 = static_cast<unsigned>(c3) % 4u;
    const unsigned d2 = static_cast<unsigned>(c2) % 3u;
    const unsigned d1 = static_cast<unsigned>(c1) % 2u;

    unsigned acc = d4;
    acc = (acc << 2u) + d3;          // *4 + d3
    acc = acc + (acc << 1u) + d2;    // *3 + d2
    acc = (acc << 1u) + d1;          // *2 + d1
    return static_cast<uint8_t>(acc); // 0..119 in S_5
}

constexpr uint32_t bridge150_factorial_hash(
    const int8_t* ZVD_GEMV_RESTRICT w120) ZVD_GEMV_NOEXCEPT {
    if (!w120) {
        return 0u;
    }
    uint32_t acc = 0x811C9DC5u;
    for (std::size_t blk = 0u; blk < 24u; ++blk) {
        int blk_sum = 0;
        for (std::size_t j = 0u; j < 5u; ++j) {
            blk_sum += static_cast<int>(clamp_pentary(w120[blk * 5u + j]));
        }
        const unsigned u = static_cast<unsigned>(blk_sum + 50);
        const uint32_t q = (u * kRecip5Q10) >> 10u;
        const uint32_t digit = u - ((q << 2u) + q);

        const uint8_t d4 = static_cast<uint8_t>(static_cast<int>(clamp_pentary(w120[blk * 5u + 0u])) + 2);
        const uint8_t d3 = static_cast<uint8_t>(static_cast<int>(clamp_pentary(w120[blk * 5u + 1u])) + 2);
        const uint8_t d2 = static_cast<uint8_t>(static_cast<int>(clamp_pentary(w120[blk * 5u + 2u])) + 2);
        const uint8_t d1 = static_cast<uint8_t>(static_cast<int>(clamp_pentary(w120[blk * 5u + 3u])) + 2);
        const uint8_t h_enc = horner_factorial_s5_encode(d4, d3, d2, d1);

        acc ^= static_cast<uint32_t>(h_enc) | (digit << 8u);
        acc = (acc * 16777619u) ^ (digit + static_cast<uint32_t>(blk * 13u));
    }
    return acc;
}

inline bool pack_row_factorial_s5(
    const int8_t* ZVD_GEMV_RESTRICT weights,
    std::size_t cols,
    uint8_t* ZVD_GEMV_RESTRICT out_headers5,
    uint64_t* ZVD_GEMV_RESTRICT out_nz_words24,
    std::size_t* out_word_count) ZVD_GEMV_NOEXCEPT {
    if (out_word_count) {
        *out_word_count = 0u;
    }
    if (cols == 0u) {
        return true;
    }
    if (!weights || !out_headers5 || !out_nz_words24) {
        return false;
    }

    const std::size_t word_count = (cols + kFactorial4Count - 1u) / kFactorial4Count;
    for (std::size_t w_idx = 0u; w_idx < word_count; ++w_idx) {
        const std::size_t base = w_idx * kFactorial4Count;
        uint64_t word = 0ULL;
        uint8_t hdr_mask = 0u;

        for (std::size_t lane = 0u; lane < 8u; ++lane) {
            uint64_t lane_byte = static_cast<uint64_t>(kZeroTripletByte);
            const std::size_t grp_off = base + lane * 3u;
            if (grp_off < cols) {
                const int8_t w0 = (grp_off < cols) ? weights[grp_off] : int8_t{0};
                const int8_t w1 = (grp_off + 1u < cols) ? weights[grp_off + 1u] : int8_t{0};
                const int8_t w2 = (grp_off + 2u < cols) ? weights[grp_off + 2u] : int8_t{0};
                if (w0 != 0 || w1 != 0 || w2 != 0) {
                    hdr_mask = static_cast<uint8_t>(hdr_mask | (1u << (lane & 7u)));
                }
                lane_byte = static_cast<uint64_t>(pack_triplet_base5(w0, w1, w2));
            }
            word |= (lane_byte << (lane * 8u));
        }

        const std::size_t h_base = w_idx * 5u;
        const uint8_t c4 = static_cast<uint8_t>((h_base < cols) ? (static_cast<unsigned>(clamp_pentary(weights[h_base]) + 2) & 7u) : 2u);
        const uint8_t c3 = static_cast<uint8_t>((h_base + 1u < cols) ? (static_cast<unsigned>(clamp_pentary(weights[h_base + 1u]) + 2) & 7u) : 2u);
        const uint8_t c2 = static_cast<uint8_t>((h_base + 2u < cols) ? (static_cast<unsigned>(clamp_pentary(weights[h_base + 2u]) + 2) & 7u) : 2u);
        const uint8_t c1 = static_cast<uint8_t>((h_base + 3u < cols) ? (static_cast<unsigned>(clamp_pentary(weights[h_base + 3u]) + 2) & 7u) : 2u);
        out_headers5[w_idx] = static_cast<uint8_t>(horner_factorial_s5_encode(c4, c3, c2, c1) ^ hdr_mask);
        out_nz_words24[w_idx] = word;
    }

    if (out_word_count) {
        *out_word_count = word_count;
    }
    return true;
}

constexpr int64_t kirchhoff_node_flux_120d(
    const int8_t* ZVD_GEMV_RESTRICT w120) ZVD_GEMV_NOEXCEPT {
    if (!w120) {
        return 0LL;
    }
    int64_t flux = 0LL;
    for (std::size_t i = 0u; i < kSuperblockElems120; ++i) {
        flux += static_cast<int64_t>(clamp_pentary(w120[i]));
    }
    return flux;
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 1B
// ============================================================================
// ============================================================================
// SECTION 2: SCALAR REFERENCE KERNELS & SPARSE120 SCALAR
// ============================================================================
namespace zvd::gemv34 {

inline bool gemv_dense_row_scalar(
    const uint8_t* ZVD_GEMV_RESTRICT packed_row,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y) ZVD_GEMV_NOEXCEPT {
    out_y = 0;
    if (cols == 0u) {
        return true;
    }
    if (!packed_row || !x) {
        return false;
    }

    int64_t acc = 0;
    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    const std::size_t macro_cols = macro_blocks * kMacroBlockElems960;

    for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
        const uint8_t* w_ptr = packed_row + mb * kMacroBlockPackedBytes320;
        const int8_t* x_base = x + mb * kMacroBlockElems960;

        for (std::size_t b8_off = 0u; b8_off < kMacroBlockPackedBytes320; b8_off += 8u) {
            uint64_t w64 = 0ULL;
            std::memcpy(&w64, w_ptr + b8_off, sizeof(uint64_t));
            if (is_zero_factorial24_word(w64)) {
                continue;
            }

            const std::size_t base_t = b8_off;
            for (unsigned lane = 0u; lane < 8u; ++lane) {
                const uint8_t code = static_cast<uint8_t>((w64 >> (lane * 8u)) & 0xFFu);
                if (code > kPentaryMaxCode) {
                    return false;
                }
                if (code == kZeroTripletByte) {
                    continue;
                }

                const unsigned u = static_cast<unsigned>(code);
                const unsigned q1 = (u * kRecip5Q10) >> 10u;
                const unsigned d2 = u - ((q1 << 2u) + q1);
                const unsigned d0 = (q1 * kRecip5Q10) >> 10u;
                const unsigned d1 = q1 - ((d0 << 2u) + d0);

                const int64_t w0 = static_cast<int64_t>(static_cast<int>(d0) - 2);
                const int64_t w1 = static_cast<int64_t>(static_cast<int>(d1) - 2);
                const int64_t w2 = static_cast<int64_t>(static_cast<int>(d2) - 2);

                const std::size_t t = base_t + static_cast<std::size_t>(lane);
                const std::size_t c0 = t;
                const std::size_t c1 = t + kMacroBlockPackedBytes320;
                const std::size_t c2 = t + 2u * kMacroBlockPackedBytes320;

                acc += w0 * static_cast<int64_t>(x_base[c0]);
                acc += w1 * static_cast<int64_t>(x_base[c1]);
                acc += w2 * static_cast<int64_t>(x_base[c2]);
            }
        }
    }

    const std::size_t rem = cols - macro_cols;
    if (rem > 0u) {
        const uint8_t* rem_ptr = packed_row + macro_blocks * kMacroBlockPackedBytes320;
        const int8_t* rem_x = x + macro_cols;
        const std::size_t rem_triplets = (rem + 2u) / 3u;

        for (std::size_t k = 0u; k < rem_triplets; ++k) {
            const uint8_t code = rem_ptr[k];
            if (code > kPentaryMaxCode) {
                return false;
            }
            if (code == kZeroTripletByte) {
                continue;
            }

            const unsigned u = static_cast<unsigned>(code);
            const unsigned q1 = (u * kRecip5Q10) >> 10u;
            const unsigned d2 = u - ((q1 << 2u) + q1);
            const unsigned d0 = (q1 * kRecip5Q10) >> 10u;
            const unsigned d1 = q1 - ((d0 << 2u) + d0);

            const int64_t w0 = static_cast<int64_t>(static_cast<int>(d0) - 2);
            const int64_t w1 = static_cast<int64_t>(static_cast<int>(d1) - 2);
            const int64_t w2 = static_cast<int64_t>(static_cast<int>(d2) - 2);

            const std::size_t idx0 = k;
            const std::size_t idx1 = k + rem_triplets;
            const std::size_t idx2 = k + 2u * rem_triplets;

            if (idx0 < rem) {
                acc += w0 * static_cast<int64_t>(rem_x[idx0]);
            }
            if (idx1 < rem) {
                acc += w1 * static_cast<int64_t>(rem_x[idx1]);
            }
            if (idx2 < rem) {
                acc += w2 * static_cast<int64_t>(rem_x[idx2]);
            }
        }
    }

    out_y = static_cast<int32_t>(acc);
    return true;
}

inline bool gemv_dense_matrix_scalar(
    const ZvdPentaryDenseMatrix& mat,
    const int8_t* ZVD_GEMV_RESTRICT x,
    int32_t* ZVD_GEMV_RESTRICT y,
    bool* out_asil_d_veto = nullptr) ZVD_GEMV_NOEXCEPT {
    if (out_asil_d_veto) {
        *out_asil_d_veto = false;
    }
    if (mat.rows == 0u || mat.cols == 0u) {
        return true;
    }
    if (!mat.packed_weights || !x || !y || mat.row_stride_packed == 0u) {
        return false;
    }

    bool ok = true;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(&&:ok)
#endif
    for (std::ptrdiff_t r_idx = 0; r_idx < static_cast<std::ptrdiff_t>(mat.rows); ++r_idx) {
        const std::size_t r = static_cast<std::size_t>(r_idx);
        int32_t row_y = 0;
        if (!gemv_dense_row_scalar(
                mat.packed_weights + r * mat.row_stride_packed, x, mat.cols, row_y)) {
            ok = false;
        } else {
            y[r] = row_y;
        }
    }

    if (!ok && out_asil_d_veto) {
        *out_asil_d_veto = true;
    }
    return ok;
}

inline bool gemv_sparse120_row_scalar(
    const uint8_t* ZVD_GEMV_RESTRICT nz_bytes,
    const uint64_t* ZVD_GEMV_RESTRICT masks40,
    std::size_t sb_row,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y) ZVD_GEMV_NOEXCEPT {
    out_y = 0;
    if (cols == 0u || sb_row == 0u) {
        return true;
    }
    if (!masks40 || !x) {
        return false;
    }

    int64_t acc = 0;
    std::size_t nz_cursor = 0u;

    for (std::size_t sb = 0u; sb < sb_row; ++sb) {
        const std::size_t col_start = sb * kSuperblockElems120;
        if (col_start >= cols) {
            break;
        }
        const bool is_full_sb = (col_start + kSuperblockElems120 <= cols);
        const std::size_t valid_elems =
            is_full_sb ? kSuperblockElems120 : (cols - col_start);
        const int8_t* x_sb = x + col_start;
        const uint64_t mask40 = masks40[sb] & 0x000000FFFFFFFFFFULL;

        uint64_t m = mask40;
        if (is_full_sb) {
            while (m != 0ULL) {
                const unsigned t = static_cast<unsigned>(std::countr_zero(m));
                if (!nz_bytes) {
                    return false;
                }
                const uint8_t code = nz_bytes[nz_cursor++];
                if (code > kPentaryMaxCode) {
                    return false;
                }

                const unsigned u = static_cast<unsigned>(code);
                const unsigned q1 = (u * kRecip5Q10) >> 10u;
                const unsigned d2 = u - ((q1 << 2u) + q1);
                const unsigned d0 = (q1 * kRecip5Q10) >> 10u;
                const unsigned d1 = q1 - ((d0 << 2u) + d0);

                const int64_t w0 = static_cast<int64_t>(static_cast<int>(d0) - 2);
                const int64_t w1 = static_cast<int64_t>(static_cast<int>(d1) - 2);
                const int64_t w2 = static_cast<int64_t>(static_cast<int>(d2) - 2);

                const std::size_t idx0 = static_cast<std::size_t>(t);
                const std::size_t idx1 = idx0 + kSuperblockPackedBytes40;
                const std::size_t idx2 = idx0 + 2u * kSuperblockPackedBytes40;

                acc += w0 * static_cast<int64_t>(x_sb[idx0]);
                acc += w1 * static_cast<int64_t>(x_sb[idx1]);
                acc += w2 * static_cast<int64_t>(x_sb[idx2]);

                m &= (m - 1ULL);
            }
        } else {
            while (m != 0ULL) {
                const unsigned t = static_cast<unsigned>(std::countr_zero(m));
                if (!nz_bytes) {
                    return false;
                }
                const uint8_t code = nz_bytes[nz_cursor++];
                if (code > kPentaryMaxCode) {
                    return false;
                }

                const unsigned u = static_cast<unsigned>(code);
                const unsigned q1 = (u * kRecip5Q10) >> 10u;
                const unsigned d2 = u - ((q1 << 2u) + q1);
                const unsigned d0 = (q1 * kRecip5Q10) >> 10u;
                const unsigned d1 = q1 - ((d0 << 2u) + d0);

                const int64_t w0 = static_cast<int64_t>(static_cast<int>(d0) - 2);
                const int64_t w1 = static_cast<int64_t>(static_cast<int>(d1) - 2);
                const int64_t w2 = static_cast<int64_t>(static_cast<int>(d2) - 2);

                const std::size_t idx0 = static_cast<std::size_t>(t);
                const std::size_t idx1 = idx0 + kSuperblockPackedBytes40;
                const std::size_t idx2 = idx0 + 2u * kSuperblockPackedBytes40;

                if (idx0 < valid_elems) {
                    acc += w0 * static_cast<int64_t>(x_sb[idx0]);
                }
                if (idx1 < valid_elems) {
                    acc += w1 * static_cast<int64_t>(x_sb[idx1]);
                }
                if (idx2 < valid_elems) {
                    acc += w2 * static_cast<int64_t>(x_sb[idx2]);
                }

                m &= (m - 1ULL);
            }
        }
    }

    out_y = static_cast<int32_t>(acc);
    return true;
}

inline bool gemv_sparse120_matrix_scalar(
    const ZvdPentarySparse120Matrix& mat,
    const int8_t* ZVD_GEMV_RESTRICT x,
    int32_t* ZVD_GEMV_RESTRICT y,
    bool* out_asil_d_veto = nullptr) ZVD_GEMV_NOEXCEPT {
    if (out_asil_d_veto) {
        *out_asil_d_veto = false;
    }
    if (mat.rows == 0u || mat.cols == 0u) {
        return true;
    }
    if (!mat.nonzero_masks40 || !mat.row_nz_offsets || !x || !y || mat.superblocks_per_row == 0u) {
        return false;
    }

    bool ok = true;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(&&:ok)
#endif
    for (std::ptrdiff_t r_idx = 0; r_idx < static_cast<std::ptrdiff_t>(mat.rows); ++r_idx) {
        const std::size_t r = static_cast<std::size_t>(r_idx);
        const std::size_t nz_s = mat.row_nz_offsets[r];
        const std::size_t nz_e = mat.row_nz_offsets[r + 1u];
        if (nz_e > nz_s && !mat.packed_weights) {
            ok = false;
            continue;
        }
        const uint8_t* row_nz = (nz_e > nz_s) ? (mat.packed_weights + nz_s) : nullptr;

        int32_t row_y = 0;
        if (!gemv_sparse120_row_scalar(
                row_nz,
                mat.nonzero_masks40 + r * mat.superblocks_per_row,
                mat.superblocks_per_row,
                x,
                mat.cols,
                row_y)) {
            ok = false;
        } else {
            y[r] = row_y;
        }
    }

    if (!ok && out_asil_d_veto) {
        *out_asil_d_veto = true;
    }
    return ok;
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 2
// ============================================================================
// ============================================================================
// SECTION 3A: AVX2 ZERO-BIAS UNPACK & VECTOR SUM HELPERS
// ============================================================================
namespace zvd::gemv34 {

#if ZVD_GEMV_HAS_AVX2

namespace detail {

inline __m256i div5_u8_to_u8_avx2(__m256i v8, __m256i v_recip) ZVD_GEMV_NOEXCEPT {
    const __m256i v_even_mask = _mm256_set1_epi16(0x00FF);
    const __m256i even_16 = _mm256_and_si256(v8, v_even_mask);
    const __m256i odd_16 = _mm256_srli_epi16(v8, 8u);

    const __m256i q_even = _mm256_srli_epi16(_mm256_mullo_epi16(even_16, v_recip), 10u);
    const __m256i q_odd = _mm256_srli_epi16(_mm256_mullo_epi16(odd_16, v_recip), 10u);

    return _mm256_or_si256(q_even, _mm256_slli_epi16(q_odd, 8u));
}

inline __m256i mod5_u8_no_shift_avx2(__m256i b8, __m256i q8) ZVD_GEMV_NOEXCEPT {
    const __m256i q2 = _mm256_add_epi8(q8, q8);
    const __m256i q4 = _mm256_add_epi8(q2, q2);
    const __m256i mul5_q = _mm256_add_epi8(q4, q8);
    return _mm256_sub_epi8(b8, mul5_q);
}

inline void unpack_32bytes_base5_u8_avx2(
    __m256i b8,
    __m256i v_recip,
    __m256i& out_d0,
    __m256i& out_d1,
    __m256i& out_d2) ZVD_GEMV_NOEXCEPT {
    const __m256i q1 = div5_u8_to_u8_avx2(b8, v_recip);
    out_d2 = mod5_u8_no_shift_avx2(b8, q1);

    const __m256i q2 = div5_u8_to_u8_avx2(q1, v_recip);
    out_d1 = mod5_u8_no_shift_avx2(q1, q2);
    out_d0 = q2;
}

inline int32_t hsum_epi32_256(__m256i v) ZVD_GEMV_NOEXCEPT {
    const __m128i lo = _mm256_castsi256_si128(v);
    const __m128i hi = _mm256_extracti128_si256(v, 1);
    const __m128i s128 = _mm_add_epi32(lo, hi);
    const __m128i shuf = _mm_shuffle_epi32(s128, _MM_SHUFFLE(1, 0, 3, 2));
    const __m128i s64 = _mm_add_epi32(s128, shuf);
    const __m128i shuf2 = _mm_shuffle_epi32(s64, _MM_SHUFFLE(2, 3, 0, 1));
    const __m128i s32 = _mm_add_epi32(s64, shuf2);
    return _mm_cvtsi128_si32(s32);
}

inline void flush_acc16_to_32_avx2(
    __m256i acc_dx_16,
    __m256i& acc_dx_32) ZVD_GEMV_NOEXCEPT {
    const __m256i lo = _mm256_cvtepi16_epi32(_mm256_castsi256_si128(acc_dx_16));
    const __m256i hi = _mm256_cvtepi16_epi32(_mm256_extracti128_si256(acc_dx_16, 1));
    acc_dx_32 = _mm256_add_epi32(acc_dx_32, _mm256_add_epi32(lo, hi));
}

inline int64_t sum_int8_vec_avx2_i64(
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols) ZVD_GEMV_NOEXCEPT {
    if (!x || cols == 0u) {
        return 0LL;
    }
    int64_t acc = 0LL;
    std::size_t i = 0u;
    const __m256i v_u128 = _mm256_set1_epi8(static_cast<char>(0x80u));
    const __m256i v_zero8 = _mm256_setzero_si256();
    __m256i v_sum32 = _mm256_setzero_si256();

    for (; i + 32u <= cols; i += 32u) {
        const __m256i raw = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x + i));
        const __m256i shifted = _mm256_xor_si256(raw, v_u128);
        v_sum32 = _mm256_add_epi32(v_sum32, _mm256_sad_epu8(shifted, v_zero8));
    }
    if (i > 0u) {
        acc += static_cast<int64_t>(hsum_epi32_256(v_sum32)) - (128LL * static_cast<int64_t>(i));
    }
    for (; i < cols; ++i) {
        acc += static_cast<int64_t>(x[i]);
    }
    return acc;
}

inline void step_row_32_nobias_avx2(
    const uint8_t* w_ptr,
    __m256i x0,
    __m256i x1,
    __m256i x2,
    __m256i v_zero62,
    __m256i v_recip,
    __m256i& v_max_code,
    __m256i& acc_dx_16) ZVD_GEMV_NOEXCEPT {
    const __m256i b8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(w_ptr));
    if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(b8, v_zero62)) == -1) {
        return;
    }

    v_max_code = _mm256_max_epu8(v_max_code, b8);

    __m256i d0 = _mm256_setzero_si256();
    __m256i d1 = _mm256_setzero_si256();
    __m256i d2 = _mm256_setzero_si256();
    unpack_32bytes_base5_u8_avx2(b8, v_recip, d0, d1, d2);

    const __m256i p0 = _mm256_maddubs_epi16(d0, x0);
    const __m256i p1 = _mm256_maddubs_epi16(d1, x1);
    const __m256i p2 = _mm256_maddubs_epi16(d2, x2);
    const __m256i prod_sum = _mm256_adds_epi16(_mm256_adds_epi16(p0, p1), p2);
    acc_dx_16 = _mm256_adds_epi16(acc_dx_16, prod_sum);
}

} // namespace detail

#endif // ZVD_GEMV_HAS_AVX2

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 3A
// ============================================================================
// ============================================================================
// SECTION 3B: AVX2 ZERO-BIAS DENSE ROW, 4-ROW & MATRIX KERNELS
// ============================================================================
namespace zvd::gemv34 {

#if ZVD_GEMV_HAS_AVX2

inline bool gemv_dense_row_avx2(
    const uint8_t* ZVD_GEMV_RESTRICT packed_row,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y) ZVD_GEMV_NOEXCEPT {
    out_y = 0;
    if (cols == 0u) {
        return true;
    }
    if (!packed_row || !x) {
        return false;
    }

    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    const std::size_t macro_cols = macro_blocks * kMacroBlockElems960;
    const std::size_t macro_packed_bytes = macro_blocks * kMacroBlockPackedBytes320;

    int32_t net_total = 0;

    if (macro_blocks > 0u) {
        const __m256i v_zero62 = _mm256_set1_epi8(static_cast<char>(kZeroTripletByte));
        const __m256i v_recip = _mm256_set1_epi16(static_cast<int16_t>(kRecip5Q10));
        const __m256i v_max_valid = _mm256_set1_epi8(static_cast<char>(kPentaryMaxCode));

        __m256i acc_dx_32 = _mm256_setzero_si256();
        __m256i v_max_code = _mm256_setzero_si256();

        for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
            const uint8_t* w_ptr = packed_row + mb * kMacroBlockPackedBytes320;
            const int8_t* x_base = x + mb * kMacroBlockElems960;

            __m256i acc_dx_16 = _mm256_setzero_si256();

            for (std::size_t k = 0u; k < kMacroBlockPackedBytes320; k += 32u) {
                const __m256i x0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_base + k));
                const __m256i x1 = _mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(x_base + k + kMacroBlockPackedBytes320));
                const __m256i x2 = _mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(x_base + k + 2u * kMacroBlockPackedBytes320));

                detail::step_row_32_nobias_avx2(
                    w_ptr + k, x0, x1, x2, v_zero62, v_recip, v_max_code, acc_dx_16);
            }

            detail::flush_acc16_to_32_avx2(acc_dx_16, acc_dx_32);
        }

        const __m256i max_gt = _mm256_subs_epu8(v_max_code, v_max_valid);
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(max_gt, _mm256_setzero_si256())) != -1) {
            return false;
        }

        const int64_t sum_dx = static_cast<int64_t>(detail::hsum_epi32_256(acc_dx_32));
        const int64_t sum_x = detail::sum_int8_vec_avx2_i64(x, macro_cols);
        net_total = static_cast<int32_t>(sum_dx - 2LL * sum_x);
    }

    const std::size_t rem_cols = cols - macro_cols;
    if (rem_cols > 0u) {
        int32_t tail_y = 0;
        if (!gemv_dense_row_scalar(packed_row + macro_packed_bytes, x + macro_cols, rem_cols, tail_y)) {
            return false;
        }
        out_y = net_total + tail_y;
        return true;
    }

    out_y = net_total;
    return true;
}

inline bool gemv_dense_4rows_avx2(
    const uint8_t* ZVD_GEMV_RESTRICT row0,
    const uint8_t* ZVD_GEMV_RESTRICT row1,
    const uint8_t* ZVD_GEMV_RESTRICT row2,
    const uint8_t* ZVD_GEMV_RESTRICT row3,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y0,
    int32_t& out_y1,
    int32_t& out_y2,
    int32_t& out_y3) ZVD_GEMV_NOEXCEPT {
    out_y0 = 0;
    out_y1 = 0;
    out_y2 = 0;
    out_y3 = 0;
    if (cols == 0u) {
        return true;
    }
    if (!row0 || !row1 || !row2 || !row3 || !x) {
        return false;
    }

    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    const std::size_t macro_cols = macro_blocks * kMacroBlockElems960;
    const std::size_t macro_packed_bytes = macro_blocks * kMacroBlockPackedBytes320;

    int32_t net[4]{0, 0, 0, 0};

    if (macro_blocks > 0u) {
        const __m256i v_zero62 = _mm256_set1_epi8(static_cast<char>(kZeroTripletByte));
        const __m256i v_recip = _mm256_set1_epi16(static_cast<int16_t>(kRecip5Q10));
        const __m256i v_max_valid = _mm256_set1_epi8(static_cast<char>(kPentaryMaxCode));

        __m256i acc_dx_32[4]{
            _mm256_setzero_si256(), _mm256_setzero_si256(),
            _mm256_setzero_si256(), _mm256_setzero_si256()};
        __m256i v_max_code = _mm256_setzero_si256();

        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};

        for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
            const int8_t* x_base = x + mb * kMacroBlockElems960;
            const std::size_t mb_off = mb * kMacroBlockPackedBytes320;

            __m256i acc_dx_16[4]{
                _mm256_setzero_si256(), _mm256_setzero_si256(),
                _mm256_setzero_si256(), _mm256_setzero_si256()};

            for (std::size_t k = 0u; k < kMacroBlockPackedBytes320; k += 32u) {
                const __m256i x0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_base + k));
                const __m256i x1 = _mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(x_base + k + kMacroBlockPackedBytes320));
                const __m256i x2 = _mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(x_base + k + 2u * kMacroBlockPackedBytes320));

                for (std::size_t lane = 0u; lane < 4u; ++lane) {
                    detail::step_row_32_nobias_avx2(
                        r_ptrs[lane] + mb_off + k, x0, x1, x2,
                        v_zero62, v_recip, v_max_code, acc_dx_16[lane]);
                }
            }

            for (std::size_t lane = 0u; lane < 4u; ++lane) {
                detail::flush_acc16_to_32_avx2(acc_dx_16[lane], acc_dx_32[lane]);
            }
        }

        const __m256i max_gt = _mm256_subs_epu8(v_max_code, v_max_valid);
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(max_gt, _mm256_setzero_si256())) != -1) {
            return false;
        }

        const int64_t sum_x = detail::sum_int8_vec_avx2_i64(x, macro_cols);
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            const int64_t sum_dx = static_cast<int64_t>(detail::hsum_epi32_256(acc_dx_32[lane]));
            net[lane] = static_cast<int32_t>(sum_dx - 2LL * sum_x);
        }
    }

    const std::size_t rem_cols = cols - macro_cols;
    if (rem_cols > 0u) {
        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};
        int32_t* outs[4]{&out_y0, &out_y1, &out_y2, &out_y3};
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            int32_t tail_y = 0;
            if (!gemv_dense_row_scalar(r_ptrs[lane] + macro_packed_bytes, x + macro_cols, rem_cols, tail_y)) {
                return false;
            }
            *outs[lane] = net[lane] + tail_y;
        }
        return true;
    }

    out_y0 = net[0];
    out_y1 = net[1];
    out_y2 = net[2];
    out_y3 = net[3];
    return true;
}

inline bool gemv_dense_matrix_avx2(
    const ZvdPentaryDenseMatrix& mat,
    const int8_t* ZVD_GEMV_RESTRICT x,
    int32_t* ZVD_GEMV_RESTRICT y,
    bool* out_asil_d_veto = nullptr) ZVD_GEMV_NOEXCEPT {
    if (out_asil_d_veto) {
        *out_asil_d_veto = false;
    }
    if (mat.rows == 0u || mat.cols == 0u) {
        return true;
    }
    if (!mat.packed_weights || !x || !y || mat.row_stride_packed == 0u) {
        return false;
    }

    const std::size_t quad_rows = mat.rows / 4u;
    const std::size_t rem_rows = mat.rows - quad_rows * 4u;
    bool ok = true;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(&&:ok)
#endif
    for (std::ptrdiff_t q_idx = 0; q_idx < static_cast<std::ptrdiff_t>(quad_rows); ++q_idx) {
        const std::size_t r0 = static_cast<std::size_t>(q_idx) * 4u;
        const uint8_t* p0 = mat.packed_weights + r0 * mat.row_stride_packed;
        const uint8_t* p1 = p0 + mat.row_stride_packed;
        const uint8_t* p2 = p1 + mat.row_stride_packed;
        const uint8_t* p3 = p2 + mat.row_stride_packed;

        int32_t y0 = 0;
        int32_t y1 = 0;
        int32_t y2 = 0;
        int32_t y3 = 0;
        if (!gemv_dense_4rows_avx2(p0, p1, p2, p3, x, mat.cols, y0, y1, y2, y3)) {
            ok = false;
        } else {
            y[r0] = y0;
            y[r0 + 1u] = y1;
            y[r0 + 2u] = y2;
            y[r0 + 3u] = y3;
        }
    }

    if (ok && rem_rows > 0u) {
        const std::size_t tail_start = quad_rows * 4u;
        for (std::size_t r = tail_start; r < mat.rows; ++r) {
            const uint8_t* row_ptr = mat.packed_weights + r * mat.row_stride_packed;
            int32_t row_y = 0;
            if (!gemv_dense_row_avx2(row_ptr, x, mat.cols, row_y)) {
                ok = false;
                break;
            }
            y[r] = row_y;
        }
    }

    if (!ok && out_asil_d_veto) {
        *out_asil_d_veto = true;
    }
    return ok;
}

#endif // ZVD_GEMV_HAS_AVX2

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 3B
// ============================================================================
// ============================================================================
// SECTION 4A: AVX-512BW BASE PRIMITIVES & UNPACKERS
// ============================================================================
namespace zvd::gemv34 {

#if ZVD_GEMV_HAS_AVX512BW

namespace detail {

inline __m512i div5_u8_to_u8_avx512(__m512i v8, __m512i v_recip) ZVD_GEMV_NOEXCEPT {
    const __m512i v_even_mask = _mm512_set1_epi16(0x00FF);
    const __m512i even_16 = _mm512_and_si512(v8, v_even_mask);
    const __m512i odd_16 = _mm512_srli_epi16(v8, 8u);

    const __m512i q_even = _mm512_srli_epi16(_mm512_mullo_epi16(even_16, v_recip), 10u);
    const __m512i q_odd = _mm512_srli_epi16(_mm512_mullo_epi16(odd_16, v_recip), 10u);

    return _mm512_or_si512(q_even, _mm512_slli_epi16(q_odd, 8u));
}

inline __m512i mod5_u8_no_shift_avx512(__m512i b8, __m512i q8) ZVD_GEMV_NOEXCEPT {
    const __m512i q2 = _mm512_add_epi8(q8, q8);
    const __m512i q4 = _mm512_add_epi8(q2, q2);
    const __m512i mul5_q = _mm512_add_epi8(q4, q8);
    return _mm512_sub_epi8(b8, mul5_q);
}

inline void unpack_64bytes_base5_u8_avx512(
    __m512i b8,
    __m512i v_recip,
    __m512i& out_d0,
    __m512i& out_d1,
    __m512i& out_d2) ZVD_GEMV_NOEXCEPT {
    const __m512i q1 = div5_u8_to_u8_avx512(b8, v_recip);
    out_d2 = mod5_u8_no_shift_avx512(b8, q1);

    const __m512i q2 = div5_u8_to_u8_avx512(q1, v_recip);
    out_d1 = mod5_u8_no_shift_avx512(q1, q2);
    out_d0 = q2;
}

inline void flush_acc16_to_32_avx512(
    __m512i acc_dx_16,
    __m512i& acc_dx_32) ZVD_GEMV_NOEXCEPT {
    const __m512i lo_dx = _mm512_cvtepi16_epi32(_mm512_castsi512_si256(acc_dx_16));
    const __m512i hi_dx = _mm512_cvtepi16_epi32(_mm512_extracti64x4_epi64(acc_dx_16, 1));
    acc_dx_32 = _mm512_add_epi32(acc_dx_32, _mm512_add_epi32(lo_dx, hi_dx));
}

inline int64_t sum_int8_vec_avx512_i64(
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols) ZVD_GEMV_NOEXCEPT {
    if (!x || cols == 0u) {
        return 0LL;
    }
    int64_t acc = 0LL;
    std::size_t i = 0u;
    const __m512i v_u128 = _mm512_set1_epi8(static_cast<char>(0x80u));
    const __m512i v_zero8 = _mm512_setzero_si512();
    __m512i v_sum64 = _mm512_setzero_si512();

    for (; i + 64u <= cols; i += 64u) {
        const __m512i raw = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x + i));
        const __m512i shifted = _mm512_xor_si512(raw, v_u128);
        v_sum64 = _mm512_add_epi64(v_sum64, _mm512_sad_epu8(shifted, v_zero8));
    }
    if (i > 0u) {
        const uint64_t sad_u64 = _mm512_reduce_add_epi64(v_sum64);
        acc += static_cast<int64_t>(sad_u64) - (128LL * static_cast<int64_t>(i));
    }
    for (; i < cols; ++i) {
        acc += static_cast<int64_t>(x[i]);
    }
    return acc;
}

inline void step_reg_64_nobias_avx512(
    __m512i b8,
    __m512i x0,
    __m512i x1,
    __m512i x2,
    __m512i v_recip,
    __m512i& v_max_code,
    __m512i& acc_dx_16) ZVD_GEMV_NOEXCEPT {
    v_max_code = _mm512_max_epu8(v_max_code, b8);

    __m512i d0 = _mm512_setzero_si512();
    __m512i d1 = _mm512_setzero_si512();
    __m512i d2 = _mm512_setzero_si512();
    unpack_64bytes_base5_u8_avx512(b8, v_recip, d0, d1, d2);

    const __m512i p0 = _mm512_maddubs_epi16(d0, x0);
    const __m512i p1 = _mm512_maddubs_epi16(d1, x1);
    const __m512i p2 = _mm512_maddubs_epi16(d2, x2);
    const __m512i prod_sum = _mm512_adds_epi16(_mm512_adds_epi16(p0, p1), p2);
    acc_dx_16 = _mm512_adds_epi16(acc_dx_16, prod_sum);
}

inline void step_row_64_nobias_avx512(
    const uint8_t* w_ptr,
    __m512i x0,
    __m512i x1,
    __m512i x2,
    __m512i v_zero62,
    __m512i v_recip,
    __m512i& v_max_code,
    __m512i& acc_dx_16) ZVD_GEMV_NOEXCEPT {
    const __m512i b8_raw = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(w_ptr));
    const __mmask64 nz_mask = _mm512_cmpneq_epi8_mask(b8_raw, v_zero62);
    if (nz_mask == 0ULL) {
        return;
    }

    const __m512i b8 = _mm512_mask_mov_epi8(v_zero62, nz_mask, b8_raw);
    step_reg_64_nobias_avx512(b8, x0, x1, x2, v_recip, v_max_code, acc_dx_16);
}

// Compatibility wrappers for SECTION 4C and SECTION 5C until migrated.
inline void unpack_64bytes_base5_avx512(
    __m512i b8,
    __m512i v_recip,
    __m512i v_two,
    __m512i& out_w0,
    __m512i& out_w1,
    __m512i& out_w2) ZVD_GEMV_NOEXCEPT {
    __m512i d0 = _mm512_setzero_si512();
    __m512i d1 = _mm512_setzero_si512();
    __m512i d2 = _mm512_setzero_si512();
    unpack_64bytes_base5_u8_avx512(b8, v_recip, d0, d1, d2);
    out_w0 = _mm512_sub_epi8(d0, v_two);
    out_w1 = _mm512_sub_epi8(d1, v_two);
    out_w2 = _mm512_sub_epi8(d2, v_two);
}

inline void step_reg_64_maddubs_nobias_avx512(
    __m512i b8,
    __m512i ux0,
    __m512i ux1,
    __m512i ux2,
    __m512i v_zero8,
    __m512i v_six,
    __m512i v_recip,
    __m512i v_two,
    __m512i& v_max_code,
    __m512i& acc_ux_16,
    __m512i& acc_wsum_64,
    std::size_t& non_skipped_bytes) ZVD_GEMV_NOEXCEPT {
    v_max_code = _mm512_max_epu8(v_max_code, b8);

    __m512i w0 = _mm512_setzero_si512();
    __m512i w1 = _mm512_setzero_si512();
    __m512i w2 = _mm512_setzero_si512();
    unpack_64bytes_base5_avx512(b8, v_recip, v_two, w0, w1, w2);

    const __m512i p0 = _mm512_maddubs_epi16(ux0, w0);
    const __m512i p1 = _mm512_maddubs_epi16(ux1, w1);
    const __m512i p2 = _mm512_maddubs_epi16(ux2, w2);
    const __m512i prod_sum = _mm512_adds_epi16(_mm512_adds_epi16(p0, p1), p2);
    acc_ux_16 = _mm512_adds_epi16(acc_ux_16, prod_sum);

    const __m512i w_sum = _mm512_add_epi8(_mm512_add_epi8(w0, w1), w2);
    const __m512i w_shifted = _mm512_add_epi8(w_sum, v_six);
    acc_wsum_64 = _mm512_add_epi64(acc_wsum_64, _mm512_sad_epu8(w_shifted, v_zero8));
    non_skipped_bytes += 64u;
}

inline void step_row_64_maddubs_nobias_avx512(
    const uint8_t* w_ptr,
    __m512i ux0,
    __m512i ux1,
    __m512i ux2,
    __m512i v_zero62,
    __m512i v_zero8,
    __m512i v_six,
    __m512i v_recip,
    __m512i v_two,
    __m512i& v_max_code,
    __m512i& acc_ux_16,
    __m512i& acc_wsum_64,
    std::size_t& non_skipped_bytes) ZVD_GEMV_NOEXCEPT {
    const __m512i b8_raw = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(w_ptr));
    const __mmask64 nz_mask = _mm512_cmpneq_epi8_mask(b8_raw, v_zero62);
    if (nz_mask == 0ULL) {
        return;
    }

    const __m512i b8 = _mm512_mask_mov_epi8(v_zero62, nz_mask, b8_raw);
    step_reg_64_maddubs_nobias_avx512(
        b8, ux0, ux1, ux2, v_zero8, v_six, v_recip, v_two,
        v_max_code, acc_ux_16, acc_wsum_64, non_skipped_bytes);
}

inline int32_t finalize_nobias_row_sum_avx512(
    __m512i acc_ux_32,
    __m512i acc_wsum_64,
    std::size_t non_skipped_bytes) ZVD_GEMV_NOEXCEPT {
    const int64_t sum_ux = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_ux_32));
    const int64_t sad_total = static_cast<int64_t>(_mm512_reduce_add_epi64(acc_wsum_64));
    const int64_t sum_w = sad_total - 6LL * static_cast<int64_t>(non_skipped_bytes);
    const int64_t bias_total = sum_w << 7;
    return static_cast<int32_t>(sum_ux - bias_total);
}

} // namespace detail

#endif // ZVD_GEMV_HAS_AVX512BW

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 4A
// ============================================================================
// ============================================================================
// SECTION 4B: AVX-512BW DENSE PLANAR-960D KERNELS (4-ROW BLOCKING)
// ============================================================================
namespace zvd::gemv34 {

#if ZVD_GEMV_HAS_AVX512BW

inline bool gemv_dense_row_avx512bw(
    const uint8_t* ZVD_GEMV_RESTRICT packed_row,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y) ZVD_GEMV_NOEXCEPT {
    out_y = 0;
    if (cols == 0u) {
        return true;
    }
    if (!packed_row || !x) {
        return false;
    }

    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    const std::size_t macro_cols = macro_blocks * kMacroBlockElems960;
    const std::size_t macro_packed_bytes = macro_blocks * kMacroBlockPackedBytes320;

    int32_t net_total = 0;

    if (macro_blocks > 0u) {
        const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kZeroTripletByte));
        const __m512i v_recip = _mm512_set1_epi16(static_cast<int16_t>(kRecip5Q10));
        const __m512i v_max_valid = _mm512_set1_epi8(static_cast<char>(kPentaryMaxCode));

        __m512i acc_dx_32 = _mm512_setzero_si512();
        __m512i v_max_code = _mm512_setzero_si512();

        for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
            const uint8_t* w_ptr = packed_row + mb * kMacroBlockPackedBytes320;
            const int8_t* x_base = x + mb * kMacroBlockElems960;

            __m512i acc_dx_16 = _mm512_setzero_si512();

            for (std::size_t k = 0u; k < kMacroBlockPackedBytes320; k += 64u) {
                const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_base + k));
                const __m512i x1 = _mm512_loadu_si512(
                    reinterpret_cast<const __m512i*>(x_base + k + kMacroBlockPackedBytes320));
                const __m512i x2 = _mm512_loadu_si512(
                    reinterpret_cast<const __m512i*>(x_base + k + 2u * kMacroBlockPackedBytes320));

                detail::step_row_64_nobias_avx512(
                    w_ptr + k, x0, x1, x2, v_zero62, v_recip, v_max_code, acc_dx_16);
            }

            detail::flush_acc16_to_32_avx512(acc_dx_16, acc_dx_32);
        }

        if (_mm512_cmpgt_epu8_mask(v_max_code, v_max_valid) != 0ULL) {
            return false;
        }

        const int64_t sum_dx = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_dx_32));
        const int64_t sum_x = detail::sum_int8_vec_avx512_i64(x, macro_cols);
        net_total = static_cast<int32_t>(sum_dx - 2LL * sum_x);
    }

    const std::size_t rem_cols = cols - macro_cols;
    if (rem_cols > 0u) {
        int32_t tail_y = 0;
        if (!gemv_dense_row_scalar(packed_row + macro_packed_bytes, x + macro_cols, rem_cols, tail_y)) {
            return false;
        }
        out_y = net_total + tail_y;
        return true;
    }

    out_y = net_total;
    return true;
}

inline bool gemv_dense_4rows_avx512bw(
    const uint8_t* ZVD_GEMV_RESTRICT row0,
    const uint8_t* ZVD_GEMV_RESTRICT row1,
    const uint8_t* ZVD_GEMV_RESTRICT row2,
    const uint8_t* ZVD_GEMV_RESTRICT row3,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y0,
    int32_t& out_y1,
    int32_t& out_y2,
    int32_t& out_y3) ZVD_GEMV_NOEXCEPT {
    out_y0 = 0;
    out_y1 = 0;
    out_y2 = 0;
    out_y3 = 0;
    if (cols == 0u) {
        return true;
    }
    if (!row0 || !row1 || !row2 || !row3 || !x) {
        return false;
    }

    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    const std::size_t macro_cols = macro_blocks * kMacroBlockElems960;
    const std::size_t macro_packed_bytes = macro_blocks * kMacroBlockPackedBytes320;

    int32_t net[4]{0, 0, 0, 0};

    if (macro_blocks > 0u) {
        const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kZeroTripletByte));
        const __m512i v_recip = _mm512_set1_epi16(static_cast<int16_t>(kRecip5Q10));
        const __m512i v_max_valid = _mm512_set1_epi8(static_cast<char>(kPentaryMaxCode));

        __m512i acc_dx_32[4]{
            _mm512_setzero_si512(), _mm512_setzero_si512(),
            _mm512_setzero_si512(), _mm512_setzero_si512()};
        __m512i v_max_code = _mm512_setzero_si512();

        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};

        for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
            const int8_t* x_base = x + mb * kMacroBlockElems960;
            const std::size_t mb_off = mb * kMacroBlockPackedBytes320;

            __m512i acc_dx_16[4]{
                _mm512_setzero_si512(), _mm512_setzero_si512(),
                _mm512_setzero_si512(), _mm512_setzero_si512()};

            for (std::size_t k = 0u; k < kMacroBlockPackedBytes320; k += 64u) {
                const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_base + k));
                const __m512i x1 = _mm512_loadu_si512(
                    reinterpret_cast<const __m512i*>(x_base + k + kMacroBlockPackedBytes320));
                const __m512i x2 = _mm512_loadu_si512(
                    reinterpret_cast<const __m512i*>(x_base + k + 2u * kMacroBlockPackedBytes320));

                for (std::size_t lane = 0u; lane < 4u; ++lane) {
                    detail::step_row_64_nobias_avx512(
                        r_ptrs[lane] + mb_off + k, x0, x1, x2,
                        v_zero62, v_recip, v_max_code, acc_dx_16[lane]);
                }
            }

            for (std::size_t lane = 0u; lane < 4u; ++lane) {
                detail::flush_acc16_to_32_avx512(acc_dx_16[lane], acc_dx_32[lane]);
            }
        }

        if (_mm512_cmpgt_epu8_mask(v_max_code, v_max_valid) != 0ULL) {
            return false;
        }

        const int64_t sum_x = detail::sum_int8_vec_avx512_i64(x, macro_cols);
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            const int64_t sum_dx = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_dx_32[lane]));
            net[lane] = static_cast<int32_t>(sum_dx - 2LL * sum_x);
        }
    }

    const std::size_t rem_cols = cols - macro_cols;
    if (rem_cols > 0u) {
        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};
        int32_t* outs[4]{&out_y0, &out_y1, &out_y2, &out_y3};
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            int32_t tail_y = 0;
            if (!gemv_dense_row_scalar(r_ptrs[lane] + macro_packed_bytes, x + macro_cols, rem_cols, tail_y)) {
                return false;
            }
            *outs[lane] = net[lane] + tail_y;
        }
        return true;
    }

    out_y0 = net[0];
    out_y1 = net[1];
    out_y2 = net[2];
    out_y3 = net[3];
    return true;
}

inline bool gemv_dense_matrix_avx512bw(
    const ZvdPentaryDenseMatrix& mat,
    const int8_t* ZVD_GEMV_RESTRICT x,
    int32_t* ZVD_GEMV_RESTRICT y,
    bool* out_asil_d_veto = nullptr) ZVD_GEMV_NOEXCEPT {
    if (out_asil_d_veto) {
        *out_asil_d_veto = false;
    }
    if (mat.rows == 0u || mat.cols == 0u) {
        return true;
    }
    if (!mat.packed_weights || !x || !y || mat.row_stride_packed == 0u) {
        return false;
    }

    const std::size_t quad_rows = mat.rows / 4u;
    const std::size_t rem_rows = mat.rows - quad_rows * 4u;
    bool ok = true;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(&&:ok)
#endif
    for (std::ptrdiff_t q_idx = 0; q_idx < static_cast<std::ptrdiff_t>(quad_rows); ++q_idx) {
        const std::size_t r0 = static_cast<std::size_t>(q_idx) * 4u;
        const uint8_t* p0 = mat.packed_weights + r0 * mat.row_stride_packed;
        const uint8_t* p1 = p0 + mat.row_stride_packed;
        const uint8_t* p2 = p1 + mat.row_stride_packed;
        const uint8_t* p3 = p2 + mat.row_stride_packed;

        int32_t y0 = 0;
        int32_t y1 = 0;
        int32_t y2 = 0;
        int32_t y3 = 0;
        if (!gemv_dense_4rows_avx512bw(p0, p1, p2, p3, x, mat.cols, y0, y1, y2, y3)) {
            ok = false;
        } else {
            y[r0] = y0;
            y[r0 + 1u] = y1;
            y[r0 + 2u] = y2;
            y[r0 + 3u] = y3;
        }
    }

    if (ok && rem_rows > 0u) {
        const std::size_t tail_start = quad_rows * 4u;
        for (std::size_t r = tail_start; r < mat.rows; ++r) {
            const uint8_t* row_ptr = mat.packed_weights + r * mat.row_stride_packed;
            int32_t row_y = 0;
            if (!gemv_dense_row_avx512bw(row_ptr, x, mat.cols, row_y)) {
                ok = false;
                break;
            }
            y[r] = row_y;
        }
    }

    if (!ok && out_asil_d_veto) {
        *out_asil_d_veto = true;
    }
    return ok;
}

#endif // ZVD_GEMV_HAS_AVX512BW

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 4B
// ============================================================================
// ============================================================================
// SECTION 4C: AVX-512BW FACTORIAL S5 SPARSE120 KERNELS (4-ROW BLOCKING)
// ============================================================================
namespace zvd::gemv34 {

#if ZVD_GEMV_HAS_AVX512BW

namespace detail {

inline __m512i expand_superblock40_factorial_s5_reg(
    uint64_t mask40,
    const uint8_t* ZVD_GEMV_RESTRICT nz_ptr,
    std::size_t& out_consumed) ZVD_GEMV_NOEXCEPT {
    out_consumed = 0u;
    const uint64_t m40 = mask40 & 0x000000FFFFFFFFFFULL;

#if defined(__AVX512VBMI2__)
    const __mmask64 m64 = static_cast<__mmask64>(m40);
    const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kZeroTripletByte));
    if (m40 == 0ULL || !nz_ptr) {
        return v_zero62;
    }
    out_consumed = static_cast<std::size_t>(std::popcount(m40));
    const __m512i expanded = _mm512_maskz_expandloadu_epi8(m64, nz_ptr);
    return _mm512_mask_mov_epi8(v_zero62, m64, expanded);
#else
    uint64_t words[5]{
        kZeroFactorial24Word,
        kZeroFactorial24Word,
        kZeroFactorial24Word,
        kZeroFactorial24Word,
        kZeroFactorial24Word};

    if (m40 == 0ULL || !nz_ptr) {
        return _mm512_set_epi64(
            static_cast<long long>(kZeroFactorial24Word),
            static_cast<long long>(kZeroFactorial24Word),
            static_cast<long long>(kZeroFactorial24Word),
            static_cast<long long>(words[4]),
            static_cast<long long>(words[3]),
            static_cast<long long>(words[2]),
            static_cast<long long>(words[1]),
            static_cast<long long>(words[0]));
    }

    std::size_t consumed = 0u;
    for (std::size_t p = 0u; p < 5u; ++p) {
        uint8_t m8 = static_cast<uint8_t>((m40 >> (p * 8u)) & 0xFFu);
        if (m8 == 0u) {
            continue;
        }
        uint64_t w64 = words[p];
        while (m8 != 0u) {
            const unsigned bit = static_cast<unsigned>(std::countr_zero(m8));
            const uint64_t byte_val = static_cast<uint64_t>(nz_ptr[consumed++]);
            const uint64_t shift = static_cast<uint64_t>(bit) * 8u;
            w64 = (w64 & ~(0xFFULL << shift)) | (byte_val << shift);
            m8 = static_cast<uint8_t>(m8 & static_cast<uint8_t>(m8 - 1u));
        }
        words[p] = w64;
    }

    out_consumed = consumed;
    return _mm512_set_epi64(
        static_cast<long long>(kZeroFactorial24Word),
        static_cast<long long>(kZeroFactorial24Word),
        static_cast<long long>(kZeroFactorial24Word),
        static_cast<long long>(words[4]),
        static_cast<long long>(words[3]),
        static_cast<long long>(words[2]),
        static_cast<long long>(words[1]),
        static_cast<long long>(words[0]));
#endif
}

} // namespace detail

inline bool gemv_sparse120_row_avx512bw(
    const uint8_t* ZVD_GEMV_RESTRICT nz_bytes,
    const uint64_t* ZVD_GEMV_RESTRICT masks40,
    std::size_t sb_row,
    std::size_t nz_start_idx,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y) ZVD_GEMV_NOEXCEPT {
    out_y = 0;
    if (cols == 0u || sb_row == 0u) {
        return true;
    }
    if (!masks40 || !x) {
        return false;
    }

    const std::size_t full_sb = cols / kSuperblockElems120;
    const std::size_t full_sb_aligned8 = (full_sb / 8u) * 8u;

    const __m512i v_recip = _mm512_set1_epi16(static_cast<int16_t>(kRecip5Q10));
    const __m512i v_max_valid = _mm512_set1_epi8(static_cast<char>(kPentaryMaxCode));
    constexpr __mmask64 kMask40 = 0x000000FFFFFFFFFFULL;

    __m512i acc_dx_32 = _mm512_setzero_si512();
    __m512i v_max_code = _mm512_setzero_si512();
    int64_t row_sum_x = 0LL;
    std::size_t nz_idx = nz_start_idx;

    for (std::size_t grp = 0u; grp < full_sb_aligned8; grp += 8u) {
        __m512i acc_dx_16 = _mm512_setzero_si512();

        for (std::size_t j = 0u; j < 8u; ++j) {
            const std::size_t sb = grp + j;
            const uint64_t mask40 = masks40[sb] & kMask40;
            if (mask40 == 0ULL) {
                continue;
            }
            if (!nz_bytes) {
                return false;
            }

            std::size_t consumed = 0u;
            const __m512i b8 = detail::expand_superblock40_factorial_s5_reg(
                mask40, nz_bytes + nz_idx, consumed);
            nz_idx += consumed;

            const int8_t* x_sb = x + sb * kSuperblockElems120;
            const __m512i x0 = _mm512_maskz_loadu_epi8(kMask40, x_sb);
            const __m512i x1 = _mm512_maskz_loadu_epi8(kMask40, x_sb + kSuperblockPackedBytes40);
            const __m512i x2 = _mm512_maskz_loadu_epi8(kMask40, x_sb + 2u * kSuperblockPackedBytes40);

            detail::step_reg_64_nobias_avx512(
                b8, x0, x1, x2, v_recip, v_max_code, acc_dx_16);
            row_sum_x += detail::sum_int8_vec_avx512_i64(x_sb, kSuperblockElems120);
        }

        detail::flush_acc16_to_32_avx512(acc_dx_16, acc_dx_32);
    }

    if (_mm512_cmpgt_epu8_mask(v_max_code, v_max_valid) != 0ULL) {
        return false;
    }

    const int64_t sum_dx = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_dx_32));
    const int32_t vec_y = static_cast<int32_t>(sum_dx - 2LL * row_sum_x);

    int32_t tail_y = 0;
    if (full_sb_aligned8 < sb_row) {
        const std::size_t tail_col_offset = full_sb_aligned8 * kSuperblockElems120;
        const std::size_t tail_cols = (tail_col_offset < cols) ? (cols - tail_col_offset) : 0u;
        if (!gemv_sparse120_row_scalar(
                nz_bytes ? (nz_bytes + nz_idx) : nullptr,
                masks40 + full_sb_aligned8,
                sb_row - full_sb_aligned8,
                x + tail_col_offset,
                tail_cols,
                tail_y)) {
            return false;
        }
    }

    out_y = vec_y + tail_y;
    return true;
}

inline bool gemv_sparse120_4rows_avx512bw(
    const uint8_t* ZVD_GEMV_RESTRICT nz_bytes0,
    const uint8_t* ZVD_GEMV_RESTRICT nz_bytes1,
    const uint8_t* ZVD_GEMV_RESTRICT nz_bytes2,
    const uint8_t* ZVD_GEMV_RESTRICT nz_bytes3,
    const uint64_t* ZVD_GEMV_RESTRICT masks0,
    const uint64_t* ZVD_GEMV_RESTRICT masks1,
    const uint64_t* ZVD_GEMV_RESTRICT masks2,
    const uint64_t* ZVD_GEMV_RESTRICT masks3,
    std::size_t sb_row,
    const std::size_t nz_start[4],
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y0,
    int32_t& out_y1,
    int32_t& out_y2,
    int32_t& out_y3) ZVD_GEMV_NOEXCEPT {
    out_y0 = 0;
    out_y1 = 0;
    out_y2 = 0;
    out_y3 = 0;
    if (cols == 0u || sb_row == 0u) {
        return true;
    }
    if (!masks0 || !masks1 || !masks2 || !masks3 || !nz_start || !x) {
        return false;
    }

    const std::size_t full_sb = cols / kSuperblockElems120;
    const std::size_t full_sb_aligned8 = (full_sb / 8u) * 8u;

    const __m512i v_recip = _mm512_set1_epi16(static_cast<int16_t>(kRecip5Q10));
    const __m512i v_max_valid = _mm512_set1_epi8(static_cast<char>(kPentaryMaxCode));
    constexpr __mmask64 kMask40 = 0x000000FFFFFFFFFFULL;

    __m512i acc_dx_32[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512()};
    int64_t row_sum_x[4]{0LL, 0LL, 0LL, 0LL};
    std::size_t nz_idx[4]{nz_start[0], nz_start[1], nz_start[2], nz_start[3]};
    __m512i v_max_code = _mm512_setzero_si512();

    const uint8_t* nz_ptrs[4]{nz_bytes0, nz_bytes1, nz_bytes2, nz_bytes3};
    const uint64_t* m_ptrs[4]{masks0, masks1, masks2, masks3};

    for (std::size_t grp = 0u; grp < full_sb_aligned8; grp += 8u) {
        __m512i acc_dx_16[4]{
            _mm512_setzero_si512(), _mm512_setzero_si512(),
            _mm512_setzero_si512(), _mm512_setzero_si512()};

        for (std::size_t j = 0u; j < 8u; ++j) {
            const std::size_t sb = grp + j;
            const int8_t* x_sb = x + sb * kSuperblockElems120;
            const __m512i x0 = _mm512_maskz_loadu_epi8(kMask40, x_sb);
            const __m512i x1 = _mm512_maskz_loadu_epi8(kMask40, x_sb + kSuperblockPackedBytes40);
            const __m512i x2 = _mm512_maskz_loadu_epi8(kMask40, x_sb + 2u * kSuperblockPackedBytes40);

            const uint64_t m_lane[4]{
                m_ptrs[0][sb] & kMask40,
                m_ptrs[1][sb] & kMask40,
                m_ptrs[2][sb] & kMask40,
                m_ptrs[3][sb] & kMask40};

            const bool any_active =
                (m_lane[0] != 0ULL) || (m_lane[1] != 0ULL) ||
                (m_lane[2] != 0ULL) || (m_lane[3] != 0ULL);
            const int64_t sb_sum_x = any_active
                ? detail::sum_int8_vec_avx512_i64(x_sb, kSuperblockElems120)
                : 0LL;

            for (std::size_t lane = 0u; lane < 4u; ++lane) {
                const uint64_t mask40 = m_lane[lane];
                if (mask40 == 0ULL) {
                    continue;
                }
                if (!nz_ptrs[lane]) {
                    return false;
                }

                std::size_t consumed = 0u;
                const __m512i b8 = detail::expand_superblock40_factorial_s5_reg(
                    mask40, nz_ptrs[lane] + nz_idx[lane], consumed);
                nz_idx[lane] += consumed;

                detail::step_reg_64_nobias_avx512(
                    b8, x0, x1, x2, v_recip, v_max_code, acc_dx_16[lane]);
                row_sum_x[lane] += sb_sum_x;
            }
        }

        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            detail::flush_acc16_to_32_avx512(acc_dx_16[lane], acc_dx_32[lane]);
        }
    }

    if (_mm512_cmpgt_epu8_mask(v_max_code, v_max_valid) != 0ULL) {
        return false;
    }

    int32_t vec_y[4]{0, 0, 0, 0};
    for (std::size_t lane = 0u; lane < 4u; ++lane) {
        const int64_t sum_dx = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_dx_32[lane]));
        vec_y[lane] = static_cast<int32_t>(sum_dx - 2LL * row_sum_x[lane]);
    }

    int32_t* outs[4]{&out_y0, &out_y1, &out_y2, &out_y3};
    if (full_sb_aligned8 < sb_row) {
        const std::size_t tail_col_offset = full_sb_aligned8 * kSuperblockElems120;
        const std::size_t tail_cols = (tail_col_offset < cols) ? (cols - tail_col_offset) : 0u;
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            int32_t tail_y = 0;
            if (!gemv_sparse120_row_scalar(
                    nz_ptrs[lane] ? (nz_ptrs[lane] + nz_idx[lane]) : nullptr,
                    m_ptrs[lane] + full_sb_aligned8,
                    sb_row - full_sb_aligned8,
                    x + tail_col_offset,
                    tail_cols,
                    tail_y)) {
                return false;
            }
            *outs[lane] = vec_y[lane] + tail_y;
        }
        return true;
    }

    for (std::size_t lane = 0u; lane < 4u; ++lane) {
        *outs[lane] = vec_y[lane];
    }
    return true;
}

inline bool gemv_sparse120_matrix_avx512bw(
    const ZvdPentarySparse120Matrix& mat,
    const int8_t* ZVD_GEMV_RESTRICT x,
    int32_t* ZVD_GEMV_RESTRICT y,
    bool* out_asil_d_veto = nullptr) ZVD_GEMV_NOEXCEPT {
    if (out_asil_d_veto) {
        *out_asil_d_veto = false;
    }
    if (mat.rows == 0u || mat.cols == 0u) {
        return true;
    }
    if (!mat.nonzero_masks40 || !mat.row_nz_offsets || !x || !y || mat.superblocks_per_row == 0u) {
        return false;
    }

    const std::size_t quad_rows = mat.rows / 4u;
    const std::size_t rem_rows = mat.rows - quad_rows * 4u;
    bool ok = true;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(&&:ok)
#endif
    for (std::ptrdiff_t q_idx = 0; q_idx < static_cast<std::ptrdiff_t>(quad_rows); ++q_idx) {
        const std::size_t r0 = static_cast<std::size_t>(q_idx) * 4u;
        const std::size_t nz_s0 = mat.row_nz_offsets[r0];
        const std::size_t nz_e0 = mat.row_nz_offsets[r0 + 1u];
        const std::size_t nz_s1 = mat.row_nz_offsets[r0 + 1u];
        const std::size_t nz_e1 = mat.row_nz_offsets[r0 + 2u];
        const std::size_t nz_s2 = mat.row_nz_offsets[r0 + 2u];
        const std::size_t nz_e2 = mat.row_nz_offsets[r0 + 3u];
        const std::size_t nz_s3 = mat.row_nz_offsets[r0 + 3u];
        const std::size_t nz_e3 = mat.row_nz_offsets[r0 + 4u];

        const bool need_nz =
            (nz_e0 > nz_s0) || (nz_e1 > nz_s1) || (nz_e2 > nz_s2) || (nz_e3 > nz_s3);
        if (need_nz && !mat.packed_weights) {
            ok = false;
            continue;
        }

        const std::size_t nz_start[4]{nz_s0, nz_s1, nz_s2, nz_s3};
        const uint64_t* m0 = mat.nonzero_masks40 + r0 * mat.superblocks_per_row;
        const uint64_t* m1 = m0 + mat.superblocks_per_row;
        const uint64_t* m2 = m1 + mat.superblocks_per_row;
        const uint64_t* m3 = m2 + mat.superblocks_per_row;

        int32_t y0 = 0;
        int32_t y1 = 0;
        int32_t y2 = 0;
        int32_t y3 = 0;
        if (!gemv_sparse120_4rows_avx512bw(
                mat.packed_weights, mat.packed_weights, mat.packed_weights, mat.packed_weights,
                m0, m1, m2, m3,
                mat.superblocks_per_row, nz_start, x, mat.cols, y0, y1, y2, y3)) {
            ok = false;
        } else {
            y[r0] = y0;
            y[r0 + 1u] = y1;
            y[r0 + 2u] = y2;
            y[r0 + 3u] = y3;
        }
    }

    if (ok && rem_rows > 0u) {
        const std::size_t tail_start = quad_rows * 4u;
        for (std::size_t r = tail_start; r < mat.rows; ++r) {
            const std::size_t nz_s = mat.row_nz_offsets[r];
            const std::size_t nz_e = mat.row_nz_offsets[r + 1u];
            if (nz_e > nz_s && !mat.packed_weights) {
                ok = false;
                break;
            }
            int32_t row_y = 0;
            if (!gemv_sparse120_row_avx512bw(
                    mat.packed_weights,
                    mat.nonzero_masks40 + r * mat.superblocks_per_row,
                    mat.superblocks_per_row,
                    nz_s,
                    x,
                    mat.cols,
                    row_y)) {
                ok = false;
                break;
            }
            y[r] = row_y;
        }
    }

    if (!ok && out_asil_d_veto) {
        *out_asil_d_veto = true;
    }
    return ok;
}

#endif // ZVD_GEMV_HAS_AVX512BW

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 4C
// ============================================================================
// ============================================================================
// SECTION 5A: BACKEND DISPATCH, MOE-120 ROUTER & C-ABI
// ============================================================================
namespace zvd::gemv34 {

inline constexpr std::size_t kSphereSectors120 = 120u;
inline constexpr std::size_t kSphereHemisphere60 = 60u;
inline constexpr uint8_t kMoeHighLockThreshold = 220u;
inline constexpr uint8_t kMoeFibonacciThreshold = 140u;

inline constexpr std::size_t kTriadMaxBatchSize = 1024u;
inline constexpr std::size_t kTriadMaxNodes = kTriadMaxBatchSize * 4u;
inline constexpr std::size_t kTriadStackSlotElems = 4096u;

enum class ZvdGemvBackend : uint8_t {
    Auto = 0u,
    Scalar = 1u,
    Avx2 = 2u,
    Avx512Bw = 3u
};

struct alignas(kCacheLineBytes) ZvdPentaryMoeResult {
    ZvdSphericalCoord coord{};
    uint8_t active_experts[4]{0u, 0u, 0u, 0u};
    uint8_t active_count{0u};
    uint8_t weights_q3[4]{0u, 0u, 0u, 0u};
    bool ok{false};
    bool asil_d_veto{false};
};

struct alignas(kCacheLineBytes) ZvdTriadBatchStats {
    std::size_t batch_size{0u};
    std::size_t active_sectors{0u};
    std::size_t total_expert_evals{0u};
    bool ok{false};
    bool asil_d_veto{false};
};

inline ZvdGemvBackend resolve_gemv_backend(ZvdGemvBackend requested = ZvdGemvBackend::Auto) ZVD_GEMV_NOEXCEPT {
    if (requested == ZvdGemvBackend::Scalar) {
        return ZvdGemvBackend::Scalar;
    }
    if (requested == ZvdGemvBackend::Avx2) {
#if ZVD_GEMV_HAS_AVX2
        return ZvdGemvBackend::Avx2;
#else
        return ZvdGemvBackend::Scalar;
#endif
    }
    if (requested == ZvdGemvBackend::Avx512Bw) {
#if ZVD_GEMV_HAS_AVX512BW
        return ZvdGemvBackend::Avx512Bw;
#elif ZVD_GEMV_HAS_AVX2
        return ZvdGemvBackend::Avx2;
#else
        return ZvdGemvBackend::Scalar;
#endif
    }

#if ZVD_GEMV_HAS_AVX512BW
    return ZvdGemvBackend::Avx512Bw;
#elif ZVD_GEMV_HAS_AVX2
    return ZvdGemvBackend::Avx2;
#else
    return ZvdGemvBackend::Scalar;
#endif
}

inline const char* active_gemv_backend_name(ZvdGemvBackend requested = ZvdGemvBackend::Auto) ZVD_GEMV_NOEXCEPT {
    switch (resolve_gemv_backend(requested)) {
        case ZvdGemvBackend::Avx512Bw:
            return "AVX-512BW";
        case ZvdGemvBackend::Avx2:
            return "AVX2";
        case ZvdGemvBackend::Scalar:
        case ZvdGemvBackend::Auto:
        default:
            return "SCALAR-C20";
    }
}

inline bool gemv_dense_row_dispatch(
    const uint8_t* ZVD_GEMV_RESTRICT packed_row,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    int32_t& out_y,
    ZvdGemvBackend backend = ZvdGemvBackend::Auto) ZVD_GEMV_NOEXCEPT {
    switch (resolve_gemv_backend(backend)) {
        case ZvdGemvBackend::Avx512Bw:
#if ZVD_GEMV_HAS_AVX512BW
            return gemv_dense_row_avx512bw(packed_row, x, cols, out_y);
#endif
            [[fallthrough]];
        case ZvdGemvBackend::Avx2:
#if ZVD_GEMV_HAS_AVX2
            return gemv_dense_row_avx2(packed_row, x, cols, out_y);
#endif
            [[fallthrough]];
        case ZvdGemvBackend::Scalar:
        case ZvdGemvBackend::Auto:
        default:
            return gemv_dense_row_scalar(packed_row, x, cols, out_y);
    }
}

inline bool gemv_dense_matrix(
    const ZvdPentaryDenseMatrix& mat,
    const int8_t* ZVD_GEMV_RESTRICT x,
    int32_t* ZVD_GEMV_RESTRICT y,
    bool* out_asil_d_veto = nullptr,
    ZvdGemvBackend backend = ZvdGemvBackend::Auto) ZVD_GEMV_NOEXCEPT {
    switch (resolve_gemv_backend(backend)) {
        case ZvdGemvBackend::Avx512Bw:
#if ZVD_GEMV_HAS_AVX512BW
            return gemv_dense_matrix_avx512bw(mat, x, y, out_asil_d_veto);
#endif
            [[fallthrough]];
        case ZvdGemvBackend::Avx2:
#if ZVD_GEMV_HAS_AVX2
            return gemv_dense_matrix_avx2(mat, x, y, out_asil_d_veto);
#endif
            [[fallthrough]];
        case ZvdGemvBackend::Scalar:
        case ZvdGemvBackend::Auto:
        default:
            return gemv_dense_matrix_scalar(mat, x, y, out_asil_d_veto);
    }
}

inline bool gemv_sparse120_matrix(
    const ZvdPentarySparse120Matrix& mat,
    const int8_t* ZVD_GEMV_RESTRICT x,
    int32_t* ZVD_GEMV_RESTRICT y,
    bool* out_asil_d_veto = nullptr) ZVD_GEMV_NOEXCEPT {
#if ZVD_GEMV_HAS_AVX512BW
    return gemv_sparse120_matrix_avx512bw(mat, x, y, out_asil_d_veto);
#else
    return gemv_sparse120_matrix_scalar(mat, x, y, out_asil_d_veto);
#endif
}

namespace detail {

inline void fill_moe_weights_q3(
    uint8_t resonance_lock,
    bool top1_only,
    uint8_t& out_count,
    uint8_t out_weights_q3[4]) ZVD_GEMV_NOEXCEPT {
    if (top1_only || resonance_lock >= kMoeHighLockThreshold) {
        out_count = 1u;
        out_weights_q3[0] = 8u;
        out_weights_q3[1] = 0u;
        out_weights_q3[2] = 0u;
        out_weights_q3[3] = 0u;
        return;
    }

    out_count = 4u;
    if (resonance_lock >= kMoeFibonacciThreshold) {
        out_weights_q3[0] = 4u;
        out_weights_q3[1] = 2u;
        out_weights_q3[2] = 1u;
        out_weights_q3[3] = 1u;
    } else {
        const uint8_t b = static_cast<uint8_t>(resonance_lock & 1u);
        out_weights_q3[0] = static_cast<uint8_t>(3u + b);
        out_weights_q3[1] = 2u;
        out_weights_q3[2] = static_cast<uint8_t>(2u - b);
        out_weights_q3[3] = 1u;
    }
}

inline void compute_geodesic_quartet_120(
    uint8_t primary_sector,
    uint8_t resonance_lock,
    bool top1_only,
    uint8_t out_experts[4],
    uint8_t& out_count,
    uint8_t out_weights_q3[4]) ZVD_GEMV_NOEXCEPT {
    const unsigned s0 = static_cast<unsigned>(primary_sector) % static_cast<unsigned>(kSphereSectors120);
    const unsigned hemi_base = (s0 >= kSphereHemisphere60) ? static_cast<unsigned>(kSphereHemisphere60) : 0u;
    const unsigned local = s0 - hemi_base;

    out_experts[0] = static_cast<uint8_t>(s0);
    out_experts[1] = static_cast<uint8_t>(hemi_base + ((local + 13u) % static_cast<unsigned>(kSphereHemisphere60)));
    out_experts[2] = static_cast<uint8_t>(hemi_base + ((local + 23u) % static_cast<unsigned>(kSphereHemisphere60)));
    out_experts[3] = static_cast<uint8_t>(hemi_base + ((local + 37u) % static_cast<unsigned>(kSphereHemisphere60)));
    fill_moe_weights_q3(resonance_lock, top1_only, out_count, out_weights_q3);
}

inline ZvdSphericalCoord route_120d_fallback(
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t x_len,
    uint8_t domain) ZVD_GEMV_NOEXCEPT {
    uint64_t hash = 0x9E3779B97F4A7C15ULL ^ static_cast<uint64_t>(domain);
    uint64_t energy = 0ULL;
    const std::size_t n_route = (x_len < kSphereSectors120) ? x_len : kSphereSectors120;

    for (std::size_t i = 0u; i < n_route; ++i) {
        const uint64_t v = static_cast<uint64_t>(static_cast<uint8_t>(x ? x[i] : 0));
        hash ^= (v + 0x9E3779B97F4A7C15ULL + (hash << 6u) + (hash >> 2u));
        const int32_t sv = static_cast<int32_t>(x ? x[i] : 0);
        energy += static_cast<uint64_t>((sv >= 0) ? sv : -sv);
    }

    const uint8_t sector = static_cast<uint8_t>(hash % static_cast<uint64_t>(kSphereSectors120));
    ZvdSphericalCoord coord{};
    coord.sector_id = sector;
    coord.shell_id = static_cast<uint8_t>((hash >> 8u) & 0x07u);
    coord.domain = domain;
    coord.weakest_bit = static_cast<uint8_t>((hash >> 16u) & 0x3Fu);
    coord.resonance_lock = static_cast<uint8_t>(energy & 0xFFu);
    coord.gl_invariant = static_cast<int8_t>(static_cast<int>(sector % 5u) - 2);
    coord.reserved[0] = 0u;
    coord.reserved[1] = 0u;
    return coord;
}

inline void route_120d_dispatch(
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t x_len,
    uint8_t domain,
    bool top1_only,
    ZvdSphericalCoord& out_coord,
    uint8_t out_experts[4],
    uint8_t& out_count,
    uint8_t out_weights_q3[4]) ZVD_GEMV_NOEXCEPT {
#if defined(ZVD_HAS_SPHERICAL_ROUTER)
    if (x && x_len >= kDim120) {
        out_coord = ::zvd_spherical_route_120d_fast(
            x, 0ULL, 0u, 0, static_cast<::ZvdSphereDomain>(domain));
        uint8_t nb[3]{0u, 0u, 0u};
        ::ZvdSphericalDetail::zvd_c120_neighbors(out_coord.sector_id, nb);
        out_experts[0] = out_coord.sector_id;
        out_experts[1] = nb[0];
        out_experts[2] = nb[1];
        out_experts[3] = nb[2];
        fill_moe_weights_q3(out_coord.resonance_lock, top1_only, out_count, out_weights_q3);
        return;
    }
#endif
    out_coord = route_120d_fallback(x, x_len, domain);
    compute_geodesic_quartet_120(
        out_coord.sector_id, out_coord.resonance_lock, top1_only,
        out_experts, out_count, out_weights_q3);
}

inline int32_t round_shr3_i32(int64_t weighted_sum) ZVD_GEMV_NOEXCEPT {
    if (weighted_sum >= 0) {
        return static_cast<int32_t>((weighted_sum + 4) >> 3);
    }
    return static_cast<int32_t>(-(((-weighted_sum) + 4) >> 3));
}

template <typename ExpertMatrixT, typename RunExpertFn>
inline bool gemv_moe120_impl(
    const ExpertMatrixT* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t x_len,
    int32_t* ZVD_GEMV_RESTRICT y_out,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_rows,
    bool top1_only,
    uint8_t domain,
    ZvdPentaryMoeResult* out_result,
    RunExpertFn&& run_expert) ZVD_GEMV_NOEXCEPT {
    ZvdPentaryMoeResult res{};
    if (!experts_120 || !x || !y_out) {
        if (out_result) *out_result = res;
        return false;
    }
    const std::size_t rows = experts_120[0].rows;
    const std::size_t cols = experts_120[0].cols;
    if (rows == 0u || cols == 0u || x_len < cols) {
        if (out_result) *out_result = res;
        return false;
    }
    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        if (experts_120[s].rows != rows || experts_120[s].cols != cols) {
            if (out_result) *out_result = res;
            return false;
        }
    }
    route_120d_dispatch(
        x, x_len, domain, top1_only,
        res.coord, res.active_experts, res.active_count, res.weights_q3);
    if (res.active_count == 1u) {
        bool veto = false;
        const bool ok = run_expert(experts_120[res.active_experts[0]], y_out, veto);
        res.ok = ok;
        res.asil_d_veto = veto;
        if (out_result) *out_result = res;
        return ok;
    }
    alignas(kCacheLineBytes) int32_t stack_buf[kTriadStackSlotElems]{};
    int32_t* buf_base = scratch_4x_rows;
    if (!buf_base) {
        if (rows * 4u > kTriadStackSlotElems) {
            if (out_result) *out_result = res;
            return false;
        }
        buf_base = stack_buf;
    }
    bool any_veto = false;
    for (std::size_t slot = 0u; slot < 4u; ++slot) {
        bool slot_veto = false;
        if (!run_expert(experts_120[res.active_experts[slot]], buf_base + slot * rows, slot_veto)) {
            res.ok = false;
            res.asil_d_veto = slot_veto;
            if (out_result) *out_result = res;
            return false;
        }
        if (slot_veto) any_veto = true;
    }
    const int64_t w0 = static_cast<int64_t>(res.weights_q3[0]);
    const int64_t w1 = static_cast<int64_t>(res.weights_q3[1]);
    const int64_t w2 = static_cast<int64_t>(res.weights_q3[2]);
    const int64_t w3 = static_cast<int64_t>(res.weights_q3[3]);
    for (std::size_t r = 0u; r < rows; ++r) {
        const int64_t acc =
            w0 * static_cast<int64_t>(buf_base[r]) +
            w1 * static_cast<int64_t>(buf_base[rows + r]) +
            w2 * static_cast<int64_t>(buf_base[2u * rows + r]) +
            w3 * static_cast<int64_t>(buf_base[3u * rows + r]);
        y_out[r] = round_shr3_i32(acc);
    }
    res.ok = true;
    res.asil_d_veto = any_veto;
    if (out_result) *out_result = res;
    return true;
}

} // namespace detail

inline bool gemv_moe120_dense(
    const ZvdPentaryDenseMatrix* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t x_len,
    int32_t* ZVD_GEMV_RESTRICT y_out,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_rows = nullptr,
    bool top1_only = false,
    uint8_t domain = 0u,
    ZvdGemvBackend backend = ZvdGemvBackend::Auto,
    ZvdPentaryMoeResult* out_result = nullptr) ZVD_GEMV_NOEXCEPT {
    if (!experts_120) {
        if (out_result) *out_result = ZvdPentaryMoeResult{};
        return false;
    }
    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        if (!experts_120[s].packed_weights) {
            if (out_result) *out_result = ZvdPentaryMoeResult{};
            return false;
        }
    }
    return detail::gemv_moe120_impl(
        experts_120, x, x_len, y_out, scratch_4x_rows, top1_only, domain, out_result,
        [x, backend](const ZvdPentaryDenseMatrix& m, int32_t* dst_y, bool& veto) ZVD_GEMV_NOEXCEPT {
            return gemv_dense_matrix(m, x, dst_y, &veto, backend);
        });
}

inline bool gemv_moe120_sparse(
    const ZvdPentarySparse120Matrix* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t x_len,
    int32_t* ZVD_GEMV_RESTRICT y_out,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_rows = nullptr,
    bool top1_only = false,
    uint8_t domain = 0u,
    ZvdPentaryMoeResult* out_result = nullptr) ZVD_GEMV_NOEXCEPT {
    if (!experts_120) {
        if (out_result) *out_result = ZvdPentaryMoeResult{};
        return false;
    }
    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        if (!experts_120[s].nonzero_masks40 || !experts_120[s].row_nz_offsets) {
            if (out_result) *out_result = ZvdPentaryMoeResult{};
            return false;
        }
    }
    return detail::gemv_moe120_impl(
        experts_120, x, x_len, y_out, scratch_4x_rows, top1_only, domain, out_result,
        [x](const ZvdPentarySparse120Matrix& m, int32_t* dst_y, bool& veto) ZVD_GEMV_NOEXCEPT {
            return gemv_sparse120_matrix(m, x, dst_y, &veto);
        });
}

} // namespace zvd::gemv34

extern "C" {

inline int zvd_pentary_gemv_dense_c(
    const uint8_t* packed_weights,
    std::size_t rows,
    std::size_t cols,
    std::size_t row_stride_packed,
    const int8_t* x,
    int32_t* y,
    int backend_code) ZVD_GEMV_NOEXCEPT {
    zvd::gemv34::ZvdPentaryDenseMatrix mat{};
    mat.packed_weights = packed_weights;
    mat.rows = rows;
    mat.cols = cols;
    mat.row_stride_packed = row_stride_packed;

    const auto backend = static_cast<zvd::gemv34::ZvdGemvBackend>(backend_code);
    bool veto = false;
    const bool ok = zvd::gemv34::gemv_dense_matrix(mat, x, y, &veto, backend);
    return ok ? 0 : (veto ? -2 : -1);
}

inline int zvd_pentary_gemv_sparse120_c(
    const uint8_t* packed_weights,
    const uint64_t* nonzero_masks40,
    const std::size_t* row_nz_offsets,
    std::size_t rows,
    std::size_t cols,
    std::size_t superblocks_per_row,
    const int8_t* x,
    int32_t* y) ZVD_GEMV_NOEXCEPT {
    zvd::gemv34::ZvdPentarySparse120Matrix mat{};
    mat.packed_weights = packed_weights;
    mat.nonzero_masks40 = nonzero_masks40;
    mat.row_nz_offsets = row_nz_offsets;
    mat.rows = rows;
    mat.cols = cols;
    mat.superblocks_per_row = superblocks_per_row;

    bool veto = false;
    const bool ok = zvd::gemv34::gemv_sparse120_matrix(mat, x, y, &veto);
    return ok ? 0 : (veto ? -2 : -1);
}

} // extern "C"
// ============================================================================
// END OF SECTION 5A
// ============================================================================
// ============================================================================
// SECTION 5B: TRIAD 120D L1/L2 CACHE-LOCAL BATCH KERNEL (DENSE & SPARSE120)
// ============================================================================
namespace zvd::gemv34 {

namespace detail {

inline void route_triad_item_120d(
    const int8_t* ZVD_GEMV_RESTRICT x,
    std::size_t cols,
    uint8_t domain,
    bool top1_only,
    ZvdSphericalCoord& out_coord,
    uint8_t out_experts[4],
    uint8_t& out_count,
    uint8_t out_weights_q3[4]) ZVD_GEMV_NOEXCEPT {
#if defined(ZVD_HAS_SPHERICAL_ROUTER)
    if (x && cols >= kDim120) {
        out_coord = ::zvd_spherical_route_120d_fast(
            x, 0ULL, 0u, 0, static_cast<::ZvdSphereDomain>(domain));
        uint8_t nb[3]{0u, 0u, 0u};
        ::ZvdSphericalDetail::zvd_c120_neighbors(out_coord.sector_id, nb);
        out_experts[0] = out_coord.sector_id;
        out_experts[1] = nb[0];
        out_experts[2] = nb[1];
        out_experts[3] = nb[2];
        fill_moe_weights_q3(out_coord.resonance_lock, top1_only, out_count, out_weights_q3);
        return;
    }
#endif
    const uint8_t s5_seed = (x && cols >= 4u)
        ? horner_factorial_s5_encode(
              static_cast<uint8_t>(static_cast<int>(clamp_pentary(x[0])) + kPentaryBias),
              static_cast<uint8_t>(static_cast<int>(clamp_pentary(x[1])) + kPentaryBias),
              static_cast<uint8_t>(static_cast<int>(clamp_pentary(x[2])) + kPentaryBias),
              static_cast<uint8_t>(static_cast<int>(clamp_pentary(x[3])) + kPentaryBias))
        : 0u;
    const uint32_t b150 = (x && cols >= kDim120) ? bridge150_factorial_hash(x) : 0u;

    out_coord = route_120d_fallback(x, cols, domain);
    const uint8_t mixed_sector = static_cast<uint8_t>(
        (static_cast<uint32_t>(out_coord.sector_id) + static_cast<uint32_t>(s5_seed) + b150) %
        static_cast<uint32_t>(kSphereSectors120));
    out_coord.sector_id = mixed_sector;

    compute_geodesic_quartet_120(
        mixed_sector, out_coord.resonance_lock, top1_only,
        out_experts, out_count, out_weights_q3);
}

template <typename ExpertMatrixT, typename ValidateFn, typename RouteItemFn, typename EvalExpertFn>
inline bool gemv_triad_batch_impl(
    const ExpertMatrixT* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x_batch,
    std::size_t batch_size,
    int32_t* ZVD_GEMV_RESTRICT y_batch,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_batch_rows,
    ZvdTriadBatchStats* out_stats,
    ValidateFn&& validate_experts,
    RouteItemFn&& route_item,
    EvalExpertFn&& eval_expert) ZVD_GEMV_NOEXCEPT {
    ZvdTriadBatchStats stats{};
    stats.batch_size = batch_size;
    if (batch_size == 0u) {
        stats.ok = true;
        if (out_stats) *out_stats = stats;
        return true;
    }
    if (!experts_120 || !x_batch || !y_batch || batch_size > kTriadMaxBatchSize) {
        if (out_stats) *out_stats = stats;
        return false;
    }
    const std::size_t rows = experts_120[0].rows;
    const std::size_t cols = experts_120[0].cols;
    if (rows == 0u || cols == 0u || !validate_experts(experts_120, rows, cols)) {
        if (out_stats) *out_stats = stats;
        return false;
    }

    alignas(kCacheLineBytes) int16_t sector_head[kSphereSectors120];
    alignas(kCacheLineBytes) int16_t next_in_sector[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint16_t node_req_idx[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint8_t node_slot_idx[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint8_t req_active_count[kTriadMaxBatchSize];
    alignas(kCacheLineBytes) uint8_t req_weights_q3[kTriadMaxBatchSize][4];
    for (std::size_t s = 0u; s < kSphereSectors120; ++s) sector_head[s] = -1;

    std::size_t node_count = 0u;
    for (std::size_t b = 0u; b < batch_size; ++b) {
        uint8_t exp_ids[4]{0u, 0u, 0u, 0u}, w_q3[4]{0u, 0u, 0u, 0u}, cnt = 0u;
        route_item(b, x_batch + b * cols, cols, exp_ids, cnt, w_q3);
        const unsigned w_sum =
            static_cast<unsigned>(w_q3[0]) + static_cast<unsigned>(w_q3[1]) +
            static_cast<unsigned>(w_q3[2]) + static_cast<unsigned>(w_q3[3]);
        if (cnt == 0u || cnt > 4u || w_sum != 8u) {
            stats.asil_d_veto = true;
            if (out_stats) *out_stats = stats;
            return false;
        }
        req_active_count[b] = cnt;
        for (std::size_t slot = 0u; slot < 4u; ++slot) req_weights_q3[b][slot] = w_q3[slot];
        for (std::size_t slot = 0u; slot < static_cast<std::size_t>(cnt); ++slot) {
            const std::size_t sec = static_cast<std::size_t>(exp_ids[slot]) % kSphereSectors120;
            node_req_idx[node_count] = static_cast<uint16_t>(b);
            node_slot_idx[node_count] = static_cast<uint8_t>(slot);
            next_in_sector[node_count] = sector_head[sec];
            sector_head[sec] = static_cast<int16_t>(node_count++);
        }
    }

    const bool all_top1 = (node_count == batch_size);
    alignas(kCacheLineBytes) int32_t stack_scratch[kTriadStackSlotElems]{};
    int32_t* quartet_buf = scratch_4x_batch_rows;
    if (!all_top1 && !quartet_buf) {
        if (batch_size * 4u * rows > kTriadStackSlotElems) {
            if (out_stats) *out_stats = stats;
            return false;
        }
        quartet_buf = stack_scratch;
    }

    std::size_t active_sec_cnt = 0u;
    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        if (sector_head[s] >= 0) ++active_sec_cnt;
    }

    bool ok = true, any_veto = false;
#if defined(_OPENMP)
#pragma omp parallel for schedule(dynamic, 1) reduction(&&:ok) reduction(||:any_veto)
#endif
    for (std::ptrdiff_t s_idx = 0; s_idx < static_cast<std::ptrdiff_t>(kSphereSectors120); ++s_idx) {
        const std::size_t s = static_cast<std::size_t>(s_idx);
        int16_t cur = sector_head[s];
        if (cur < 0) continue;
        const ExpertMatrixT& expert_mat = experts_120[s];
        while (cur >= 0) {
            const std::size_t nid = static_cast<std::size_t>(cur);
            const std::size_t b = static_cast<std::size_t>(node_req_idx[nid]);
            const std::size_t slot = static_cast<std::size_t>(node_slot_idx[nid]);
            int32_t* dst_y = all_top1 ? (y_batch + b * rows) : (quartet_buf + (b * 4u + slot) * rows);
            bool local_veto = false;
            if (!eval_expert(expert_mat, x_batch + b * cols, dst_y, local_veto)) {
                ok = false;
                if (local_veto) any_veto = true;
                break;
            }
            cur = next_in_sector[nid];
        }
    }

    if (ok && !all_top1) {
        for (std::size_t b = 0u; b < batch_size; ++b) {
            int32_t* dst_y = y_batch + b * rows;
            if (req_active_count[b] == 1u) {
                const int32_t* src0 = quartet_buf + (b * 4u) * rows;
                for (std::size_t r = 0u; r < rows; ++r) dst_y[r] = src0[r];
                continue;
            }
            const int64_t w0 = static_cast<int64_t>(req_weights_q3[b][0]);
            const int64_t w1 = static_cast<int64_t>(req_weights_q3[b][1]);
            const int64_t w2 = static_cast<int64_t>(req_weights_q3[b][2]);
            const int64_t w3 = static_cast<int64_t>(req_weights_q3[b][3]);
            const int32_t* y0 = quartet_buf + (b * 4u + 0u) * rows;
            const int32_t* y1 = quartet_buf + (b * 4u + 1u) * rows;
            const int32_t* y2 = quartet_buf + (b * 4u + 2u) * rows;
            const int32_t* y3 = quartet_buf + (b * 4u + 3u) * rows;
            for (std::size_t r = 0u; r < rows; ++r) {
                const int64_t acc =
                    w0 * static_cast<int64_t>(y0[r]) + w1 * static_cast<int64_t>(y1[r]) +
                    w2 * static_cast<int64_t>(y2[r]) + w3 * static_cast<int64_t>(y3[r]);
                dst_y[r] = round_shr3_i32(acc);
            }
        }
    }

    stats.active_sectors = active_sec_cnt;
    stats.total_expert_evals = node_count;
    stats.ok = ok;
    stats.asil_d_veto = any_veto;
    if (out_stats) *out_stats = stats;
    return ok;
}

} // namespace detail

inline bool gemv_triad_batch_120d(
    const ZvdPentaryDenseMatrix* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x_batch,
    std::size_t batch_size,
    int32_t* ZVD_GEMV_RESTRICT y_batch,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_batch_rows = nullptr,
    bool top1_only = true,
    uint8_t domain = 0u,
    ZvdGemvBackend backend = ZvdGemvBackend::Auto,
    ZvdTriadBatchStats* out_stats = nullptr) ZVD_GEMV_NOEXCEPT {
    return detail::gemv_triad_batch_impl(
        experts_120, x_batch, batch_size, y_batch, scratch_4x_batch_rows, out_stats,
        [](const ZvdPentaryDenseMatrix* ex, std::size_t rows, std::size_t cols) ZVD_GEMV_NOEXCEPT {
            for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
                if (!ex[s].packed_weights || ex[s].rows != rows ||
                    ex[s].cols != cols || ex[s].row_stride_packed == 0u) return false;
            }
            return true;
        },
        [domain, top1_only](
            std::size_t, const int8_t* xv, std::size_t c,
            uint8_t exp_ids[4], uint8_t& cnt, uint8_t w_q3[4]) ZVD_GEMV_NOEXCEPT {
            ZvdSphericalCoord coord{};
            detail::route_triad_item_120d(xv, c, domain, top1_only, coord, exp_ids, cnt, w_q3);
        },
        [backend](
            const ZvdPentaryDenseMatrix& m, const int8_t* xv,
            int32_t* dst_y, bool& veto) ZVD_GEMV_NOEXCEPT {
            return gemv_dense_matrix(m, xv, dst_y, &veto, backend);
        });
}

inline bool gemv_triad_sparse120_batch_fan345(
    const ZvdPentarySparse120Matrix* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x_batch,
    std::size_t batch_size,
    int32_t* ZVD_GEMV_RESTRICT y_batch,
    const uint8_t* ZVD_GEMV_RESTRICT pre_routed_sectors = nullptr,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_batch_rows = nullptr,
    bool top1_only = true,
    uint8_t domain = 0u,
    ZvdTriadBatchStats* out_stats = nullptr) ZVD_GEMV_NOEXCEPT {
    return detail::gemv_triad_batch_impl(
        experts_120, x_batch, batch_size, y_batch, scratch_4x_batch_rows, out_stats,
        [](const ZvdPentarySparse120Matrix* ex, std::size_t rows, std::size_t cols) ZVD_GEMV_NOEXCEPT {
            for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
                if (!ex[s].nonzero_masks40 || !ex[s].row_nz_offsets ||
                    ex[s].rows != rows || ex[s].cols != cols ||
                    ex[s].superblocks_per_row == 0u) return false;
            }
            return true;
        },
        [pre_routed_sectors, domain, top1_only](
            std::size_t b, const int8_t* xv, std::size_t c,
            uint8_t exp_ids[4], uint8_t& cnt, uint8_t w_q3[4]) ZVD_GEMV_NOEXCEPT {
            if (pre_routed_sectors) {
                detail::compute_geodesic_quartet_120(
                    pre_routed_sectors[b], 0u, top1_only, exp_ids, cnt, w_q3);
            } else {
                ZvdSphericalCoord coord{};
                detail::route_triad_item_120d(xv, c, domain, top1_only, coord, exp_ids, cnt, w_q3);
            }
        },
        [](const ZvdPentarySparse120Matrix& m, const int8_t* xv,
           int32_t* dst_y, bool& veto) ZVD_GEMV_NOEXCEPT {
            return gemv_sparse120_matrix(m, xv, dst_y, &veto);
        });
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 5B
// ============================================================================
// ============================================================================
// SECTION 5C: TRIAD 4x4 ZMM REGISTER-TILED MULTI-VECTOR KERNEL (300-500+ GOPS)
// ============================================================================
namespace zvd::gemv34 {

#if ZVD_GEMV_HAS_AVX512BW

inline bool gemm_dense_4rows_4vecs_avx512bw(
    const uint8_t* ZVD_GEMV_RESTRICT row0,
    const uint8_t* ZVD_GEMV_RESTRICT row1,
    const uint8_t* ZVD_GEMV_RESTRICT row2,
    const uint8_t* ZVD_GEMV_RESTRICT row3,
    const int8_t* ZVD_GEMV_RESTRICT x0,
    const int8_t* ZVD_GEMV_RESTRICT x1,
    const int8_t* ZVD_GEMV_RESTRICT x2,
    const int8_t* ZVD_GEMV_RESTRICT x3,
    std::size_t cols,
    int32_t out_y[4][4]) ZVD_GEMV_NOEXCEPT {
    for (std::size_t r = 0u; r < 4u; ++r) {
        for (std::size_t v = 0u; v < 4u; ++v) {
            out_y[r][v] = 0;
        }
    }
    if (cols == 0u) {
        return true;
    }
    if (!row0 || !row1 || !row2 || !row3 || !x0 || !x1 || !x2 || !x3) {
        return false;
    }

    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    const std::size_t macro_cols = macro_blocks * kMacroBlockElems960;
    const std::size_t macro_packed_bytes = macro_blocks * kMacroBlockPackedBytes320;

    int32_t net[4][4]{};

    if (macro_blocks > 0u) {
        const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kZeroTripletByte));
        const __m512i v_zero8 = _mm512_setzero_si512();
        const __m512i v_six = _mm512_set1_epi8(6);
        const __m512i v_u128 = _mm512_set1_epi8(static_cast<char>(0x80u));
        const __m512i v_recip = _mm512_set1_epi16(static_cast<int16_t>(kRecip5Q10));
        const __m512i v_two = _mm512_set1_epi8(static_cast<char>(kPentaryBias));
        const __m512i v_max_valid = _mm512_set1_epi8(static_cast<char>(kPentaryMaxCode));

        __m512i acc_ux_32[4][4]{};
        __m512i acc_wsum_64[4]{
            _mm512_setzero_si512(), _mm512_setzero_si512(),
            _mm512_setzero_si512(), _mm512_setzero_si512()};
        std::size_t non_skipped[4]{0u, 0u, 0u, 0u};
        __m512i v_max_code = _mm512_setzero_si512();

        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};
        const int8_t* x_ptrs[4]{x0, x1, x2, x3};

        for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
            const std::size_t x_mb_off = mb * kMacroBlockElems960;
            const std::size_t w_mb_off = mb * kMacroBlockPackedBytes320;

            __m512i acc_ux_16[4][4]{};

            for (std::size_t k = 0u; k < kMacroBlockPackedBytes320; k += 64u) {
                __m512i ux_p0[4];
                __m512i ux_p1[4];
                __m512i ux_p2[4];

                for (std::size_t v = 0u; v < 4u; ++v) {
                    const int8_t* xb = x_ptrs[v] + x_mb_off + k;
                    ux_p0[v] = _mm512_xor_si512(
                        _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xb)), v_u128);
                    ux_p1[v] = _mm512_xor_si512(
                        _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xb + kMacroBlockPackedBytes320)),
                        v_u128);
                    ux_p2[v] = _mm512_xor_si512(
                        _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xb + 2u * kMacroBlockPackedBytes320)),
                        v_u128);
                }

                for (std::size_t lane = 0u; lane < 4u; ++lane) {
                    const __m512i b8_raw = _mm512_loadu_si512(
                        reinterpret_cast<const __m512i*>(r_ptrs[lane] + w_mb_off + k));
                    const __mmask64 nz_mask = _mm512_cmpneq_epi8_mask(b8_raw, v_zero62);
                    if (nz_mask == 0ULL) {
                        continue;
                    }

                    const __m512i b8 = _mm512_mask_mov_epi8(v_zero62, nz_mask, b8_raw);
                    v_max_code = _mm512_max_epu8(v_max_code, b8);

                    __m512i w0 = _mm512_setzero_si512();
                    __m512i w1 = _mm512_setzero_si512();
                    __m512i w2 = _mm512_setzero_si512();
                    detail::unpack_64bytes_base5_avx512(b8, v_recip, v_two, w0, w1, w2);

                    const __m512i w_sum = _mm512_add_epi8(_mm512_add_epi8(w0, w1), w2);
                    const __m512i w_shifted = _mm512_add_epi8(w_sum, v_six);
                    acc_wsum_64[lane] = _mm512_add_epi64(
                        acc_wsum_64[lane], _mm512_sad_epu8(w_shifted, v_zero8));
                    non_skipped[lane] += 64u;

                    for (std::size_t v = 0u; v < 4u; ++v) {
                        const __m512i p0 = _mm512_maddubs_epi16(ux_p0[v], w0);
                        const __m512i p1 = _mm512_maddubs_epi16(ux_p1[v], w1);
                        const __m512i p2 = _mm512_maddubs_epi16(ux_p2[v], w2);
                        const __m512i prod = _mm512_adds_epi16(_mm512_adds_epi16(p0, p1), p2);
                        acc_ux_16[lane][v] = _mm512_adds_epi16(acc_ux_16[lane][v], prod);
                    }
                }
            }

            for (std::size_t lane = 0u; lane < 4u; ++lane) {
                for (std::size_t v = 0u; v < 4u; ++v) {
                    detail::flush_acc16_to_32_avx512(acc_ux_16[lane][v], acc_ux_32[lane][v]);
                }
            }
        }

        if (_mm512_cmpgt_epu8_mask(v_max_code, v_max_valid) != 0ULL) {
            return false;
        }

        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            const int64_t sad_total = static_cast<int64_t>(_mm512_reduce_add_epi64(acc_wsum_64[lane]));
            const int64_t sum_w = sad_total - 6LL * static_cast<int64_t>(non_skipped[lane]);
            const int64_t bias_total = sum_w << 7;
            for (std::size_t v = 0u; v < 4u; ++v) {
                const int64_t sum_ux = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_ux_32[lane][v]));
                net[lane][v] = static_cast<int32_t>(sum_ux - bias_total);
            }
        }
    }

    const std::size_t rem_cols = cols - macro_cols;
    if (rem_cols > 0u) {
        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};
        const int8_t* x_ptrs[4]{x0, x1, x2, x3};
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            for (std::size_t v = 0u; v < 4u; ++v) {
                int32_t tail_y = 0;
                if (!gemv_dense_row_scalar(
                        r_ptrs[lane] + macro_packed_bytes, x_ptrs[v] + macro_cols, rem_cols, tail_y)) {
                    return false;
                }
                out_y[lane][v] = net[lane][v] + tail_y;
            }
        }
        return true;
    }

    for (std::size_t lane = 0u; lane < 4u; ++lane) {
        for (std::size_t v = 0u; v < 4u; ++v) {
            out_y[lane][v] = net[lane][v];
        }
    }
    return true;
}

inline bool gemm_dense_4vecs_avx512bw(
    const ZvdPentaryDenseMatrix& mat,
    const int8_t* const x_vecs[4],
    int32_t* const y_vecs[4],
    bool* out_asil_d_veto = nullptr) ZVD_GEMV_NOEXCEPT {
    if (out_asil_d_veto) {
        *out_asil_d_veto = false;
    }
    if (mat.rows == 0u || mat.cols == 0u) {
        return true;
    }
    if (!mat.packed_weights || !x_vecs || !y_vecs || mat.row_stride_packed == 0u ||
        !x_vecs[0] || !x_vecs[1] || !x_vecs[2] || !x_vecs[3] ||
        !y_vecs[0] || !y_vecs[1] || !y_vecs[2] || !y_vecs[3]) {
        return false;
    }

    const std::size_t quad_rows = mat.rows / 4u;
    const std::size_t rem_rows = mat.rows - quad_rows * 4u;
    bool ok = true;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(&&:ok)
#endif
    for (std::ptrdiff_t q_idx = 0; q_idx < static_cast<std::ptrdiff_t>(quad_rows); ++q_idx) {
        const std::size_t r0 = static_cast<std::size_t>(q_idx) * 4u;
        const uint8_t* p0 = mat.packed_weights + r0 * mat.row_stride_packed;
        const uint8_t* p1 = p0 + mat.row_stride_packed;
        const uint8_t* p2 = p1 + mat.row_stride_packed;
        const uint8_t* p3 = p2 + mat.row_stride_packed;

        int32_t tile_y[4][4]{};
        if (!gemm_dense_4rows_4vecs_avx512bw(
                p0, p1, p2, p3,
                x_vecs[0], x_vecs[1], x_vecs[2], x_vecs[3],
                mat.cols, tile_y)) {
            ok = false;
        } else {
            for (std::size_t lane = 0u; lane < 4u; ++lane) {
                for (std::size_t v = 0u; v < 4u; ++v) {
                    y_vecs[v][r0 + lane] = tile_y[lane][v];
                }
            }
        }
    }

    if (ok && rem_rows > 0u) {
        const std::size_t tail_start = quad_rows * 4u;
        for (std::size_t r = tail_start; r < mat.rows; ++r) {
            const uint8_t* row_ptr = mat.packed_weights + r * mat.row_stride_packed;
            for (std::size_t v = 0u; v < 4u; ++v) {
                int32_t row_y = 0;
                if (!gemv_dense_row_avx512bw(row_ptr, x_vecs[v], mat.cols, row_y)) {
                    ok = false;
                    break;
                }
                y_vecs[v][r] = row_y;
            }
            if (!ok) {
                break;
            }
        }
    }

    if (!ok && out_asil_d_veto) {
        *out_asil_d_veto = true;
    }
    return ok;
}

#endif // ZVD_GEMV_HAS_AVX512BW

inline bool gemm_dense_4vecs_dispatch(
    const ZvdPentaryDenseMatrix& mat,
    const int8_t* const x_vecs[4],
    int32_t* const y_vecs[4],
    bool* out_asil_d_veto = nullptr,
    ZvdGemvBackend backend = ZvdGemvBackend::Auto) ZVD_GEMV_NOEXCEPT {
#if ZVD_GEMV_HAS_AVX512BW
    if (resolve_gemv_backend(backend) == ZvdGemvBackend::Avx512Bw) {
        return gemm_dense_4vecs_avx512bw(mat, x_vecs, y_vecs, out_asil_d_veto);
    }
#endif
    for (std::size_t v = 0u; v < 4u; ++v) {
        if (!gemv_dense_matrix(mat, x_vecs[v], y_vecs[v], out_asil_d_veto, backend)) {
            return false;
        }
    }
    return true;
}

inline bool gemv_triad_batch_120d_tiled(
    const ZvdPentaryDenseMatrix* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x_batch,
    std::size_t batch_size,
    int32_t* ZVD_GEMV_RESTRICT y_batch,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_batch_rows = nullptr,
    bool top1_only = true,
    uint8_t domain = 0u,
    ZvdGemvBackend backend = ZvdGemvBackend::Auto,
    ZvdTriadBatchStats* out_stats = nullptr) ZVD_GEMV_NOEXCEPT {
    ZvdTriadBatchStats stats{};
    stats.batch_size = batch_size;

    if (batch_size == 0u) {
        stats.ok = true;
        if (out_stats) {
            *out_stats = stats;
        }
        return true;
    }
    if (!experts_120 || !x_batch || !y_batch || batch_size > kTriadMaxBatchSize) {
        if (out_stats) {
            *out_stats = stats;
        }
        return false;
    }

    const std::size_t rows = experts_120[0].rows;
    const std::size_t cols = experts_120[0].cols;
    if (rows == 0u || cols == 0u) {
        if (out_stats) {
            *out_stats = stats;
        }
        return false;
    }

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        if (!experts_120[s].packed_weights ||
            experts_120[s].rows != rows ||
            experts_120[s].cols != cols ||
            experts_120[s].row_stride_packed == 0u) {
            if (out_stats) {
                *out_stats = stats;
            }
            return false;
        }
    }

    alignas(kCacheLineBytes) int16_t sector_head[kSphereSectors120];
    alignas(kCacheLineBytes) int16_t next_in_sector[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint16_t node_req_idx[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint8_t node_slot_idx[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint8_t req_active_count[kTriadMaxBatchSize];
    alignas(kCacheLineBytes) uint8_t req_weights_q3[kTriadMaxBatchSize][4];

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        sector_head[s] = -1;
    }

    std::size_t node_count = 0u;
    for (std::size_t b = 0u; b < batch_size; ++b) {
        ZvdSphericalCoord coord{};
        uint8_t exp_ids[4]{0u, 0u, 0u, 0u};
        uint8_t w_q3[4]{0u, 0u, 0u, 0u};
        uint8_t cnt = 0u;
        detail::route_triad_item_120d(
            x_batch + b * cols, cols, domain, top1_only,
            coord, exp_ids, cnt, w_q3);

        const unsigned w_sum =
            static_cast<unsigned>(w_q3[0]) +
            static_cast<unsigned>(w_q3[1]) +
            static_cast<unsigned>(w_q3[2]) +
            static_cast<unsigned>(w_q3[3]);
        if (cnt == 0u || cnt > 4u || w_sum != 8u) {
            stats.asil_d_veto = true;
            if (out_stats) {
                *out_stats = stats;
            }
            return false;
        }

        req_active_count[b] = cnt;
        for (std::size_t slot = 0u; slot < 4u; ++slot) {
            req_weights_q3[b][slot] = w_q3[slot];
        }

        for (std::size_t slot = 0u; slot < static_cast<std::size_t>(cnt); ++slot) {
            const std::size_t sec = static_cast<std::size_t>(exp_ids[slot]) % kSphereSectors120;
            const int16_t nid = static_cast<int16_t>(node_count);
            node_req_idx[node_count] = static_cast<uint16_t>(b);
            node_slot_idx[node_count] = static_cast<uint8_t>(slot);
            next_in_sector[node_count] = sector_head[sec];
            sector_head[sec] = nid;
            ++node_count;
        }
    }

    const bool all_top1 = (node_count == batch_size);
    alignas(kCacheLineBytes) int32_t stack_scratch[kTriadStackSlotElems]{};
    int32_t* quartet_buf = scratch_4x_batch_rows;
    if (!all_top1 && !quartet_buf) {
        if (batch_size * 4u * rows > kTriadStackSlotElems) {
            if (out_stats) {
                *out_stats = stats;
            }
            return false;
        }
        quartet_buf = stack_scratch;
    }

    std::size_t active_sec_cnt = 0u;
    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        if (sector_head[s] < 0) {
            continue;
        }
        ++active_sec_cnt;
        const ZvdPentaryDenseMatrix& expert_mat = experts_120[s];
        int16_t cur = sector_head[s];
        while (cur >= 0) {
            const int8_t* x_q[4]{nullptr, nullptr, nullptr, nullptr};
            int32_t* y_q[4]{nullptr, nullptr, nullptr, nullptr};
            std::size_t q_cnt = 0u;
            while (cur >= 0 && q_cnt < 4u) {
                const std::size_t nid = static_cast<std::size_t>(cur);
                const std::size_t b = static_cast<std::size_t>(node_req_idx[nid]);
                const std::size_t slot = static_cast<std::size_t>(node_slot_idx[nid]);
                x_q[q_cnt] = x_batch + b * cols;
                y_q[q_cnt] = all_top1
                    ? (y_batch + b * rows)
                    : (quartet_buf + (b * 4u + slot) * rows);
                ++q_cnt;
                cur = next_in_sector[nid];
            }

            bool local_veto = false;
            if (q_cnt == 4u) {
                if (!gemm_dense_4vecs_dispatch(expert_mat, x_q, y_q, &local_veto, backend)) {
                    stats.asil_d_veto = local_veto;
                    if (out_stats) {
                        *out_stats = stats;
                    }
                    return false;
                }
            } else {
                for (std::size_t v = 0u; v < q_cnt; ++v) {
                    if (!gemv_dense_matrix(expert_mat, x_q[v], y_q[v], &local_veto, backend)) {
                        stats.asil_d_veto = local_veto;
                        if (out_stats) {
                            *out_stats = stats;
                        }
                        return false;
                    }
                }
            }
        }
    }

    if (!all_top1) {
        for (std::size_t b = 0u; b < batch_size; ++b) {
            int32_t* dst_y = y_batch + b * rows;
            if (req_active_count[b] == 1u) {
                const int32_t* src0 = quartet_buf + (b * 4u) * rows;
                for (std::size_t r = 0u; r < rows; ++r) {
                    dst_y[r] = src0[r];
                }
                continue;
            }
            const int64_t w0 = static_cast<int64_t>(req_weights_q3[b][0]);
            const int64_t w1 = static_cast<int64_t>(req_weights_q3[b][1]);
            const int64_t w2 = static_cast<int64_t>(req_weights_q3[b][2]);
            const int64_t w3 = static_cast<int64_t>(req_weights_q3[b][3]);
            const int32_t* y0 = quartet_buf + (b * 4u + 0u) * rows;
            const int32_t* y1 = quartet_buf + (b * 4u + 1u) * rows;
            const int32_t* y2 = quartet_buf + (b * 4u + 2u) * rows;
            const int32_t* y3 = quartet_buf + (b * 4u + 3u) * rows;
            for (std::size_t r = 0u; r < rows; ++r) {
                const int64_t acc =
                    w0 * static_cast<int64_t>(y0[r]) +
                    w1 * static_cast<int64_t>(y1[r]) +
                    w2 * static_cast<int64_t>(y2[r]) +
                    w3 * static_cast<int64_t>(y3[r]);
                dst_y[r] = detail::round_shr3_i32(acc);
            }
        }
    }

    stats.active_sectors = active_sec_cnt;
    stats.total_expert_evals = node_count;
    stats.ok = true;
    stats.asil_d_veto = false;
    if (out_stats) {
        *out_stats = stats;
    }
    return true;
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 5C
// ===========================================================================
// ============================================================================
// SECTION 5D: FAN-345 RESONANT TRIAD 4x8 ZERO-BIAS ZMM KERNEL
// ============================================================================
namespace zvd::gemv34 {

#if ZVD_GEMV_HAS_AVX512BW

namespace detail {

inline int64_t sum_int8_vec_i64(const int8_t* ZVD_GEMV_RESTRICT x, std::size_t cols) ZVD_GEMV_NOEXCEPT {
    if (!x || cols == 0u) {
        return 0LL;
    }
    int64_t acc = 0LL;
    std::size_t i = 0u;
    const __m512i v_u128 = _mm512_set1_epi8(static_cast<char>(0x80u));
    const __m512i v_zero8 = _mm512_setzero_si512();
    __m512i v_sum64 = _mm512_setzero_si512();

    for (; i + 64u <= cols; i += 64u) {
        const __m512i raw = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x + i));
        const __m512i shifted = _mm512_xor_si512(raw, v_u128);
        v_sum64 = _mm512_add_epi64(v_sum64, _mm512_sad_epu8(shifted, v_zero8));
    }
    if (i > 0u) {
        const uint64_t sad_u64 = _mm512_reduce_add_epi64(v_sum64);
        acc += static_cast<int64_t>(sad_u64) - (128LL * static_cast<int64_t>(i));
    }
    for (; i < cols; ++i) {
        acc += static_cast<int64_t>(x[i]);
    }
    return acc;
}

} // namespace detail

inline bool gemm_dense_4rows_8vecs_nobias_avx512bw(
    const uint8_t* ZVD_GEMV_RESTRICT row0,
    const uint8_t* ZVD_GEMV_RESTRICT row1,
    const uint8_t* ZVD_GEMV_RESTRICT row2,
    const uint8_t* ZVD_GEMV_RESTRICT row3,
    const int8_t* const ZVD_GEMV_RESTRICT x_vecs[8],
    const int64_t sum_x[8],
    std::size_t cols,
    std::size_t active_vecs,
    int32_t out_y[4][8]) ZVD_GEMV_NOEXCEPT {
    for (std::size_t r = 0u; r < 4u; ++r) {
        for (std::size_t v = 0u; v < 8u; ++v) {
            out_y[r][v] = 0;
        }
    }
    if (cols == 0u || active_vecs == 0u) {
        return true;
    }
    if (!row0 || !row1 || !row2 || !row3 || !x_vecs || !sum_x || active_vecs > 8u) {
        return false;
    }
    for (std::size_t v = 0u; v < 8u; ++v) {
        if (!x_vecs[v]) {
            return false;
        }
    }

    const std::size_t macro_blocks = cols / kMacroBlockElems960;
    const std::size_t macro_cols = macro_blocks * kMacroBlockElems960;
    const std::size_t macro_packed_bytes = macro_blocks * kMacroBlockPackedBytes320;
    int32_t net[4][8]{};

    if (macro_blocks > 0u) {
        const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kZeroTripletByte));
        const __m512i v_recip = _mm512_set1_epi16(static_cast<int16_t>(kRecip5Q10));
        const __m512i v_max_valid = _mm512_set1_epi8(static_cast<char>(kPentaryMaxCode));
        const __m512i v_zero = _mm512_setzero_si512();

        __m512i acc_dx_32[4][8]{};
        __m512i v_max_code = v_zero;
        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};

        for (std::size_t mb = 0u; mb < macro_blocks; ++mb) {
            const std::size_t x_mb_off = mb * kMacroBlockElems960;
            const std::size_t w_mb_off = mb * kMacroBlockPackedBytes320;
            __m512i acc_dx_16[4][8]{};

            for (std::size_t k = 0u; k < kMacroBlockPackedBytes320; k += 64u) {
                __m512i xv_p0[8];
                __m512i xv_p1[8];
                __m512i xv_p2[8];
                for (std::size_t v = 0u; v < 8u; ++v) {
                    const int8_t* xb = x_vecs[v] + x_mb_off + k;
                    xv_p0[v] = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xb));
                    xv_p1[v] = _mm512_loadu_si512(
                        reinterpret_cast<const __m512i*>(xb + kMacroBlockPackedBytes320));
                    xv_p2[v] = _mm512_loadu_si512(
                        reinterpret_cast<const __m512i*>(xb + 2u * kMacroBlockPackedBytes320));
                }

                for (std::size_t lane = 0u; lane < 4u; ++lane) {
                    const __m512i b8_raw = _mm512_loadu_si512(
                        reinterpret_cast<const __m512i*>(r_ptrs[lane] + w_mb_off + k));
                    const __mmask64 nz_mask = _mm512_cmpneq_epi8_mask(b8_raw, v_zero62);
                    if (nz_mask == 0ULL) {
                        continue;
                    }

                    v_max_code = _mm512_max_epu8(v_max_code, b8_raw);
                    const __m512i b8 = _mm512_mask_mov_epi8(v_zero62, nz_mask, b8_raw);

                    __m512i d0 = v_zero;
                    __m512i d1 = v_zero;
                    __m512i d2 = v_zero;
                    detail::unpack_64bytes_base5_u8_avx512(b8, v_recip, d0, d1, d2);

                    for (std::size_t v = 0u; v < 8u; ++v) {
                        const __m512i p0 = _mm512_maddubs_epi16(d0, xv_p0[v]);
                        const __m512i p1 = _mm512_maddubs_epi16(d1, xv_p1[v]);
                        const __m512i p2 = _mm512_maddubs_epi16(d2, xv_p2[v]);
                        const __m512i prod = _mm512_add_epi16(_mm512_add_epi16(p0, p1), p2);
                        acc_dx_16[lane][v] = _mm512_add_epi16(acc_dx_16[lane][v], prod);
                    }
                }
            }

            for (std::size_t lane = 0u; lane < 4u; ++lane) {
                for (std::size_t v = 0u; v < 8u; ++v) {
                    detail::flush_acc16_to_32_avx512(acc_dx_16[lane][v], acc_dx_32[lane][v]);
                }
            }
        }

        if (_mm512_cmpgt_epu8_mask(v_max_code, v_max_valid) != 0ULL) {
            return false;
        }

        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            for (std::size_t v = 0u; v < active_vecs; ++v) {
                const int64_t sum_dx = static_cast<int64_t>(_mm512_reduce_add_epi32(acc_dx_32[lane][v]));
                net[lane][v] = static_cast<int32_t>(sum_dx - 2LL * sum_x[v]);
            }
        }
    }

    const std::size_t rem_cols = cols - macro_cols;
    if (rem_cols > 0u) {
        const uint8_t* r_ptrs[4]{row0, row1, row2, row3};
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            for (std::size_t v = 0u; v < active_vecs; ++v) {
                int32_t tail_y = 0;
                if (!gemv_dense_row_scalar(
                        r_ptrs[lane] + macro_packed_bytes, x_vecs[v] + macro_cols, rem_cols, tail_y)) {
                    return false;
                }
                out_y[lane][v] = net[lane][v] + tail_y;
            }
        }
        return true;
    }

    for (std::size_t lane = 0u; lane < 4u; ++lane) {
        for (std::size_t v = 0u; v < active_vecs; ++v) {
            out_y[lane][v] = net[lane][v];
        }
    }
    return true;
}

inline bool gemm_dense_8vecs_nobias_avx512bw(
    const ZvdPentaryDenseMatrix& mat,
    const int8_t* const x_vecs[8],
    int32_t* const y_vecs[8],
    bool* out_asil_d_veto = nullptr,
    std::size_t active_vecs = 8u) ZVD_GEMV_NOEXCEPT {
    if (out_asil_d_veto) {
        *out_asil_d_veto = false;
    }
    if (mat.rows == 0u || mat.cols == 0u || active_vecs == 0u) {
        return true;
    }
    if (!mat.packed_weights || !x_vecs || !y_vecs || mat.row_stride_packed == 0u || active_vecs > 8u) {
        return false;
    }
    for (std::size_t v = 0u; v < 8u; ++v) {
        if (!x_vecs[v] || !y_vecs[v]) {
            return false;
        }
    }

    const std::size_t macro_cols = (mat.cols / kMacroBlockElems960) * kMacroBlockElems960;
    int64_t sum_x[8]{0LL, 0LL, 0LL, 0LL, 0LL, 0LL, 0LL, 0LL};
    for (std::size_t v = 0u; v < active_vecs; ++v) {
        sum_x[v] = detail::sum_int8_vec_i64(x_vecs[v], macro_cols);
    }

    const std::size_t quad_rows = mat.rows / 4u;
    const std::size_t rem_rows = mat.rows - quad_rows * 4u;
    bool ok = true;

    for (std::size_t q_idx = 0u; q_idx < quad_rows; ++q_idx) {
        const std::size_t r0 = q_idx * 4u;
        const uint8_t* p0 = mat.packed_weights + r0 * mat.row_stride_packed;
        const uint8_t* p1 = p0 + mat.row_stride_packed;
        const uint8_t* p2 = p1 + mat.row_stride_packed;
        const uint8_t* p3 = p2 + mat.row_stride_packed;

        int32_t tile_y[4][8]{};
        if (!gemm_dense_4rows_8vecs_nobias_avx512bw(
                p0, p1, p2, p3, x_vecs, sum_x, mat.cols, active_vecs, tile_y)) {
            ok = false;
            break;
        }
        for (std::size_t lane = 0u; lane < 4u; ++lane) {
            for (std::size_t v = 0u; v < active_vecs; ++v) {
                y_vecs[v][r0 + lane] = tile_y[lane][v];
            }
        }
    }

    if (ok && rem_rows > 0u) {
        const std::size_t tail_start = quad_rows * 4u;
        for (std::size_t r = tail_start; r < mat.rows; ++r) {
            const uint8_t* row_ptr = mat.packed_weights + r * mat.row_stride_packed;
            for (std::size_t v = 0u; v < active_vecs; ++v) {
                int32_t row_y = 0;
                if (!gemv_dense_row_avx512bw(row_ptr, x_vecs[v], mat.cols, row_y)) {
                    ok = false;
                    break;
                }
                y_vecs[v][r] = row_y;
            }
            if (!ok) {
                break;
            }
        }
    }

    if (!ok && out_asil_d_veto) {
        *out_asil_d_veto = true;
    }
    return ok;
}

#endif // ZVD_GEMV_HAS_AVX512BW

inline bool gemv_triad_batch_120d_fan345(
    const ZvdPentaryDenseMatrix* ZVD_GEMV_RESTRICT experts_120,
    const int8_t* ZVD_GEMV_RESTRICT x_batch,
    std::size_t batch_size,
    int32_t* ZVD_GEMV_RESTRICT y_batch,
    int32_t* ZVD_GEMV_RESTRICT scratch_4x_batch_rows = nullptr,
    bool top1_only = true,
    bool fan_345_resonant = true,
    uint8_t domain = 0u,
    ZvdGemvBackend backend = ZvdGemvBackend::Auto,
    ZvdTriadBatchStats* out_stats = nullptr,
    const uint8_t* ZVD_GEMV_RESTRICT pre_routed_sectors = nullptr) ZVD_GEMV_NOEXCEPT {
    ZvdTriadBatchStats stats{};
    stats.batch_size = batch_size;

    if (batch_size == 0u) {
        stats.ok = true;
        if (out_stats) {
            *out_stats = stats;
        }
        return true;
    }
    if (!experts_120 || !x_batch || !y_batch || batch_size > kTriadMaxBatchSize) {
        if (out_stats) {
            *out_stats = stats;
        }
        return false;
    }

    const std::size_t rows = experts_120[0].rows;
    const std::size_t cols = experts_120[0].cols;
    if (rows == 0u || cols == 0u) {
        if (out_stats) {
            *out_stats = stats;
        }
        return false;
    }

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        if (!experts_120[s].packed_weights ||
            experts_120[s].rows != rows ||
            experts_120[s].cols != cols ||
            experts_120[s].row_stride_packed == 0u) {
            if (out_stats) {
                *out_stats = stats;
            }
            return false;
        }
    }

    alignas(kCacheLineBytes) int16_t sector_head[kSphereSectors120];
    alignas(kCacheLineBytes) int16_t next_in_sector[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint16_t node_req_idx[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint8_t node_slot_idx[kTriadMaxNodes];
    alignas(kCacheLineBytes) uint8_t req_active_count[kTriadMaxBatchSize];
    alignas(kCacheLineBytes) uint8_t req_weights_q3[kTriadMaxBatchSize][4];

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        sector_head[s] = -1;
    }

    std::size_t node_count = 0u;
    for (std::size_t b = 0u; b < batch_size; ++b) {
        uint8_t exp_ids[4]{0u, 0u, 0u, 0u};
        uint8_t w_q3[4]{0u, 0u, 0u, 0u};
        uint8_t cnt = 0u;

        if (pre_routed_sectors != nullptr && top1_only) {
            exp_ids[0] = static_cast<uint8_t>(pre_routed_sectors[b] % kSphereSectors120);
            cnt = 1u;
            w_q3[0] = 8u;
        } else {
            ZvdSphericalCoord coord{};
            detail::route_triad_item_120d(
                x_batch + b * cols, cols, domain, top1_only,
                coord, exp_ids, cnt, w_q3);
        }

        const unsigned w_sum =
            static_cast<unsigned>(w_q3[0]) +
            static_cast<unsigned>(w_q3[1]) +
            static_cast<unsigned>(w_q3[2]) +
            static_cast<unsigned>(w_q3[3]);
        if (cnt == 0u || cnt > 4u || w_sum != 8u) {
            stats.asil_d_veto = true;
            if (out_stats) {
                *out_stats = stats;
            }
            return false;
        }

        req_active_count[b] = cnt;
        for (std::size_t slot = 0u; slot < 4u; ++slot) {
            req_weights_q3[b][slot] = w_q3[slot];
        }

        for (std::size_t slot = 0u; slot < static_cast<std::size_t>(cnt); ++slot) {
            const std::size_t raw_sec = static_cast<std::size_t>(exp_ids[slot]) % kSphereSectors120;
            const std::size_t sec = fan_345_resonant ? (raw_sec % 12u) : raw_sec;
            const int16_t nid = static_cast<int16_t>(node_count);
            node_req_idx[node_count] = static_cast<uint16_t>(b);
            node_slot_idx[node_count] = static_cast<uint8_t>(slot);
            next_in_sector[node_count] = sector_head[sec];
            sector_head[sec] = nid;
            ++node_count;
        }
    }

    const bool all_top1 = (node_count == batch_size);
    alignas(kCacheLineBytes) int32_t stack_scratch[kTriadStackSlotElems]{};
    int32_t* quartet_buf = scratch_4x_batch_rows;
    if (!all_top1 && !quartet_buf) {
        if (batch_size * 4u * rows > kTriadStackSlotElems) {
            if (out_stats) {
                *out_stats = stats;
            }
            return false;
        }
        quartet_buf = stack_scratch;
    }

    std::size_t active_sec_cnt = 0u;
    bool any_fail = false;
    bool any_veto = false;

#if defined(_OPENMP)
#pragma omp parallel for schedule(dynamic, 1) reduction(+:active_sec_cnt)
#endif
    for (std::ptrdiff_t s_idx = 0; s_idx < static_cast<std::ptrdiff_t>(kSphereSectors120); ++s_idx) {
        const std::size_t s = static_cast<std::size_t>(s_idx);
        if (sector_head[s] < 0) {
            continue;
        }
        active_sec_cnt += 1u;
        const ZvdPentaryDenseMatrix& expert_mat = experts_120[s];
        alignas(kCacheLineBytes) int32_t dummy_y[kTriadMaxBatchSize < 256u ? 256u : 1u]{};
        (void)dummy_y;

        int16_t cur = sector_head[s];
        while (cur >= 0) {
            const int8_t* x_q[8]{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
            int32_t* y_q[8]{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
            std::size_t q_cnt = 0u;
            while (cur >= 0 && q_cnt < 8u) {
                const std::size_t nid = static_cast<std::size_t>(cur);
                const std::size_t b = static_cast<std::size_t>(node_req_idx[nid]);
                const std::size_t slot = static_cast<std::size_t>(node_slot_idx[nid]);
                x_q[q_cnt] = x_batch + b * cols;
                y_q[q_cnt] = all_top1
                    ? (y_batch + b * rows)
                    : (quartet_buf + (b * 4u + slot) * rows);
                ++q_cnt;
                cur = next_in_sector[nid];
            }

            bool local_veto = false;
#if ZVD_GEMV_HAS_AVX512BW
            if (resolve_gemv_backend(backend) == ZvdGemvBackend::Avx512Bw) {
                alignas(kCacheLineBytes) int32_t pad_y[8][256]{};
                for (std::size_t pad = q_cnt; pad < 8u; ++pad) {
                    x_q[pad] = x_q[0];
                    y_q[pad] = (rows <= 256u) ? pad_y[pad] : y_q[0];
                }
                if (!gemm_dense_8vecs_nobias_avx512bw(
                        expert_mat, x_q, y_q, &local_veto, q_cnt)) {
#if defined(_OPENMP)
#pragma omp critical(zvd_fan345_err)
#endif
                    {
                        any_fail = true;
                        any_veto = any_veto || local_veto;
                    }
                    break;
                }
                continue;
            }
#endif
            for (std::size_t v = 0u; v < q_cnt; ++v) {
                if (!gemv_dense_matrix(expert_mat, x_q[v], y_q[v], &local_veto, backend)) {
#if defined(_OPENMP)
#pragma omp critical(zvd_fan345_err)
#endif
                    {
                        any_fail = true;
                        any_veto = any_veto || local_veto;
                    }
                    cur = -1;
                    break;
                }
            }
        }
    }

    if (any_fail) {
        stats.asil_d_veto = any_veto;
        if (out_stats) {
            *out_stats = stats;
        }
        return false;
    }

    if (!all_top1) {
        for (std::size_t b = 0u; b < batch_size; ++b) {
            int32_t* dst_y = y_batch + b * rows;
            if (req_active_count[b] == 1u) {
                const int32_t* src0 = quartet_buf + (b * 4u) * rows;
                for (std::size_t r = 0u; r < rows; ++r) {
                    dst_y[r] = src0[r];
                }
                continue;
            }
            const int64_t w0 = static_cast<int64_t>(req_weights_q3[b][0]);
            const int64_t w1 = static_cast<int64_t>(req_weights_q3[b][1]);
            const int64_t w2 = static_cast<int64_t>(req_weights_q3[b][2]);
            const int64_t w3 = static_cast<int64_t>(req_weights_q3[b][3]);
            const int32_t* y0 = quartet_buf + (b * 4u + 0u) * rows;
            const int32_t* y1 = quartet_buf + (b * 4u + 1u) * rows;
            const int32_t* y2 = quartet_buf + (b * 4u + 2u) * rows;
            const int32_t* y3 = quartet_buf + (b * 4u + 3u) * rows;
            for (std::size_t r = 0u; r < rows; ++r) {
                const int64_t acc =
                    w0 * static_cast<int64_t>(y0[r]) +
                    w1 * static_cast<int64_t>(y1[r]) +
                    w2 * static_cast<int64_t>(y2[r]) +
                    w3 * static_cast<int64_t>(y3[r]);
                dst_y[r] = detail::round_shr3_i32(acc);
            }
        }
    }

    stats.active_sectors = active_sec_cnt;
    stats.total_expert_evals = node_count;
    stats.ok = true;
    stats.asil_d_veto = false;
    if (out_stats) {
        *out_stats = stats;
    }
    return true;
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 5D
// ============================================================================
// ============================================================================
// SECTION 6: LUKASIEWICZ-GODEL-ZAVODIUK 5TH-DEGREE CONVOLUTION (LGZ-5)
// ============================================================================
namespace zvd::gemv34 {

inline constexpr std::size_t kLgzBinaryDeg = 2u;
inline constexpr std::size_t kLgzTernaryDeg = 3u;
inline constexpr std::size_t kLgzQuaternaryDeg = 4u;
inline constexpr std::size_t kLgzPentaryDeg = 5u;

inline constexpr uint16_t kPentaryQuintetSpace = 3125u;      // 5^5
inline constexpr uint16_t kPentaryQuintetMaxCode = 3124u;    // 5^5 - 1
inline constexpr uint16_t kPentaryQuintetZeroCenter = 1562u; // (5^5 - 1) / 2
inline constexpr uint32_t kRecip5Q16 = 13108u;               // ceil(65536 / 5)

static_assert(kPentaryQuintetSpace == 5u * 5u * 5u * 5u * 5u,
              "Quintet code space must equal 5^5 = 3125");
static_assert(kPentaryQuintetZeroCenter == (kPentaryQuintetSpace - 1u) / 2u,
              "Godel zero center for 5^5 must equal 1562");
static_assert(static_cast<uint64_t>(kPentaryQuintetMaxCode) * static_cast<uint64_t>(kRecip5Q16) <
                  (1ULL << 32),
              "Quintet Q16 multiply must stay within uint32_t");
static_assert(static_cast<uint32_t>(kPentaryQuintetMaxCode) * static_cast<uint32_t>(kRecip5Q10) <
                  (1ULL << 32),
              "Quintet Q10 Horner division must stay within uint32_t");

constexpr uint16_t pack_quintet_base5(
    int8_t w0,
    int8_t w1,
    int8_t w2,
    int8_t w3,
    int8_t w4) ZVD_GEMV_NOEXCEPT {
    const unsigned d0 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w0)) + kPentaryBias);
    const unsigned d1 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w1)) + kPentaryBias);
    const unsigned d2 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w2)) + kPentaryBias);
    const unsigned d3 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w3)) + kPentaryBias);
    const unsigned d4 = static_cast<unsigned>(static_cast<int>(clamp_pentary(w4)) + kPentaryBias);

    unsigned acc = d0;
    acc = (acc << 2u) + acc + d1; // *5 + d1
    acc = (acc << 2u) + acc + d2; // *5 + d2
    acc = (acc << 2u) + acc + d3; // *5 + d3
    acc = (acc << 2u) + acc + d4; // *5 + d4
    return static_cast<uint16_t>(acc);
}

inline bool unpack_quintet_zerolut(uint16_t q, int8_t out_w[5]) ZVD_GEMV_NOEXCEPT {
    if (!out_w || static_cast<std::size_t>(q) >= static_cast<std::size_t>(kPentaryQuintetSpace)) {
        return false;
    }
    if (q == kPentaryQuintetZeroCenter) {
        out_w[0] = 0;
        out_w[1] = 0;
        out_w[2] = 0;
        out_w[3] = 0;
        out_w[4] = 0;
        return true;
    }

    const uint32_t recip10 = static_cast<uint32_t>(kRecip5Q10);

    const uint32_t v0 = static_cast<uint32_t>(q);
    const uint32_t q1 = (v0 * kRecip5Q16) >> 16u;
    const uint32_t d4 = v0 - ((q1 << 2u) + q1);

    const uint32_t q2 = (q1 * recip10) >> 10u;
    const uint32_t d3 = q1 - ((q2 << 2u) + q2);

    const uint32_t q3 = (q2 * recip10) >> 10u;
    const uint32_t d2 = q2 - ((q3 << 2u) + q3);

    const uint32_t q4 = (q3 * recip10) >> 10u;
    const uint32_t d1 = q3 - ((q4 << 2u) + q4);
    const uint32_t d0 = q4;

    out_w[0] = static_cast<int8_t>(static_cast<int>(d0) - kPentaryBias);
    out_w[1] = static_cast<int8_t>(static_cast<int>(d1) - kPentaryBias);
    out_w[2] = static_cast<int8_t>(static_cast<int>(d2) - kPentaryBias);
    out_w[3] = static_cast<int8_t>(static_cast<int>(d3) - kPentaryBias);
    out_w[4] = static_cast<int8_t>(static_cast<int>(d4) - kPentaryBias);
    return true;
}

namespace detail {

inline int32_t sat_i64_to_i32(int64_t val) ZVD_GEMV_NOEXCEPT {
    constexpr int64_t kMin32 = -2147483648LL;
    constexpr int64_t kMax32 = 2147483647LL;
    if (val < kMin32) return static_cast<int32_t>(kMin32);
    if (val > kMax32) return static_cast<int32_t>(kMax32);
    return static_cast<int32_t>(val);
}

inline int64_t arith_shr_i64(int64_t val, int shift) ZVD_GEMV_NOEXCEPT {
    if (shift <= 0) return val;
    if (shift >= 62) {
        return (val < 0) ? -1LL : 0LL;
    }
    if (val >= 0) {
        return val >> shift;
    }
    const uint64_t mag = static_cast<uint64_t>(-(val + 1)) + 1ULL;
    const uint64_t q = mag >> shift;
    return -static_cast<int64_t>(q);
}

} // namespace detail

inline int32_t lgz_quintic_resonance_i32(int32_t z, int32_t norm_shift = 4) ZVD_GEMV_NOEXCEPT {
    if (z == 0) {
        return 0;
    }
    const int s1 = (norm_shift < 1) ? 1 : ((norm_shift > 12) ? 12 : norm_shift);
    const int s2 = s1 * 2;

    if (z >= 16384) {
        return 2147483647;
    }
    if (z <= -16384) {
        return -2147483647 - 1;
    }

    const int64_t x = static_cast<int64_t>(z);
    const int64_t x2 = x * x;           // <= 2.68e8 (fits in int64_t)
    const int64_t x3 = x2 * x;          // <= 4.39e12 (fits in int64_t)
    const int64_t x3_scaled = detail::arith_shr_i64(x3, s1);
    const int64_t x5_scaled = detail::arith_shr_i64(x3, s2) * x2;
    const int64_t sum = x + x3_scaled + x5_scaled;
    return detail::sat_i64_to_i32(sum);
}

inline bool lgz_convolve5_120d_to_pentary(
    const int32_t* ZVD_GEMV_RESTRICT y_in,
    std::size_t len,
    int8_t* ZVD_GEMV_RESTRICT x_next_out,
    int32_t quant_threshold = 1,
    int32_t norm_shift = 4) ZVD_GEMV_NOEXCEPT {
    if (len == 0u) {
        return true;
    }
    if (!y_in || !x_next_out) {
        return false;
    }

    const int32_t thr = (quant_threshold < 1) ? 1 : quant_threshold;
    const int64_t thr64 = static_cast<int64_t>(thr);

    // 5-point symmetric kernel [1, 2, 2, 2, 1] / 8 across 120D superblock boundary
    for (std::size_t i = 0u; i < len; ++i) {
        const std::size_t sb_start = (i / kSuperblockElems120) * kSuperblockElems120;
        const std::size_t sb_end_plus1 =
            (sb_start + kSuperblockElems120 < len) ? (sb_start + kSuperblockElems120) : len;

        auto sample_sb = [&](std::ptrdiff_t pos) ZVD_GEMV_NOEXCEPT -> int64_t {
            const std::ptrdiff_t lo = static_cast<std::ptrdiff_t>(sb_start);
            const std::ptrdiff_t hi = static_cast<std::ptrdiff_t>(sb_end_plus1) - 1;
            const std::ptrdiff_t clamped = (pos < lo) ? lo : ((pos > hi) ? hi : pos);
            return static_cast<int64_t>(y_in[static_cast<std::size_t>(clamped)]);
        };

        const std::ptrdiff_t idx = static_cast<std::ptrdiff_t>(i);
        const int64_t conv5 =
            sample_sb(idx - 2) +
            2LL * sample_sb(idx - 1) +
            2LL * sample_sb(idx) +
            2LL * sample_sb(idx + 1) +
            sample_sb(idx + 2);

        const int32_t conv_norm = detail::sat_i64_to_i32(detail::arith_shr_i64(conv5 + 4LL, 3));
        const int32_t phi5 = lgz_quintic_resonance_i32(conv_norm, norm_shift);
        const int64_t val = static_cast<int64_t>(phi5);

        int w = 0;
        if (val >= 2LL * thr64) {
            w = 2;
        } else if (val >= thr64) {
            w = 1;
        } else if (val <= -2LL * thr64) {
            w = -2;
        } else if (val <= -thr64) {
            w = -1;
        }
        x_next_out[i] = static_cast<int8_t>(w);
    }

    return true;
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 6
// ============================================================================
// ============================================================================
// SECTION 6B: FULL LGZ-3/4/5 TRIAD & BALANCED KIRCHHOFF 120D CONVOLUTION
// ============================================================================
namespace zvd::gemv34 {

inline constexpr uint8_t kTernaryQuartetSpace = 81u;       // 3^4
inline constexpr uint8_t kTernaryQuartetMaxCode = 80u;     // 3^4 - 1
inline constexpr uint8_t kTernaryQuartetZeroCenter = 40u;  // (3^4 - 1) / 2
inline constexpr uint16_t kRecip3Q10 = 342u;               // ceil(1024 / 3)
inline constexpr uint16_t kQuaternaryQuartetSpace = 256u;  // 4^4

static_assert(kTernaryQuartetSpace == 3u * 3u * 3u * 3u,
              "Ternary quartet space must equal 3^4 = 81");
static_assert(kTernaryQuartetZeroCenter == (kTernaryQuartetSpace - 1u) / 2u,
              "Ternary zero center must equal 40");
static_assert(static_cast<uint32_t>(kTernaryQuartetMaxCode) * static_cast<uint32_t>(kRecip3Q10) < 32768u,
              "Ternary Q10 multiply must fit in signed int16");
static_assert(kQuaternaryQuartetSpace == 4u * 4u * 4u * 4u,
              "Quaternary quartet space must equal 4^4 = 256");

constexpr int8_t clamp_ternary(int8_t v) ZVD_GEMV_NOEXCEPT {
    if (v < -1) return static_cast<int8_t>(-1);
    if (v > 1) return static_cast<int8_t>(1);
    return v;
}

constexpr uint8_t pack_quartet_base3(int8_t t0, int8_t t1, int8_t t2, int8_t t3) ZVD_GEMV_NOEXCEPT {
    const unsigned d0 = static_cast<unsigned>(static_cast<int>(clamp_ternary(t0)) + 1);
    const unsigned d1 = static_cast<unsigned>(static_cast<int>(clamp_ternary(t1)) + 1);
    const unsigned d2 = static_cast<unsigned>(static_cast<int>(clamp_ternary(t2)) + 1);
    const unsigned d3 = static_cast<unsigned>(static_cast<int>(clamp_ternary(t3)) + 1);

    unsigned acc = d0;
    acc = (acc << 1u) + acc + d1; // *3 + d1
    acc = (acc << 1u) + acc + d2; // *3 + d2
    acc = (acc << 1u) + acc + d3; // *3 + d3
    return static_cast<uint8_t>(acc);
}

inline bool unpack_quartet_base3_zerolut(uint8_t code, int8_t out_t[4]) ZVD_GEMV_NOEXCEPT {
    if (!out_t || static_cast<unsigned>(code) >= static_cast<unsigned>(kTernaryQuartetSpace)) {
        return false;
    }
    if (code == kTernaryQuartetZeroCenter) {
        out_t[0] = 0;
        out_t[1] = 0;
        out_t[2] = 0;
        out_t[3] = 0;
        return true;
    }

    const uint32_t recip = static_cast<uint32_t>(kRecip3Q10);
    const uint32_t v0 = static_cast<uint32_t>(code);
    const uint32_t q1 = (v0 * recip) >> 10u;
    const uint32_t d3 = v0 - ((q1 << 1u) + q1);

    const uint32_t q2 = (q1 * recip) >> 10u;
    const uint32_t d2 = q1 - ((q2 << 1u) + q2);

    const uint32_t q3 = (q2 * recip) >> 10u;
    const uint32_t d1 = q2 - ((q3 << 1u) + q3);
    const uint32_t d0 = q3;

    out_t[0] = static_cast<int8_t>(static_cast<int>(d0) - 1);
    out_t[1] = static_cast<int8_t>(static_cast<int>(d1) - 1);
    out_t[2] = static_cast<int8_t>(static_cast<int>(d2) - 1);
    out_t[3] = static_cast<int8_t>(static_cast<int>(d3) - 1);
    return true;
}

constexpr uint8_t pack_quartet_base4(uint8_t q0, uint8_t q1, uint8_t q2, uint8_t q3) ZVD_GEMV_NOEXCEPT {
    return static_cast<uint8_t>(
        ((q0 & 0x03u) << 6u) |
        ((q1 & 0x03u) << 4u) |
        ((q2 & 0x03u) << 2u) |
        (q3 & 0x03u));
}

inline int32_t lgz_cubic_resonance_i32(int32_t z, int32_t norm_shift = 4) ZVD_GEMV_NOEXCEPT {
    if (z == 0) {
        return 0;
    }
    const int s = (norm_shift < 1) ? 1 : ((norm_shift > 16) ? 16 : norm_shift);
    if (z >= 262144) {
        return 2147483647;
    }
    if (z <= -262144) {
        return -2147483647 - 1;
    }

    const int64_t x = static_cast<int64_t>(z);
    const int64_t x3 = x * x * x;
    const int64_t sum = x + detail::arith_shr_i64(x3, s);
    return detail::sat_i64_to_i32(sum);
}

inline int8_t lgz_ternary_arbitrate_i8(
    int32_t z,
    int32_t threshold = 1,
    int32_t norm_shift = 4) ZVD_GEMV_NOEXCEPT {
    const int32_t thr = (threshold < 1) ? 1 : threshold;
    const int32_t phi3 = lgz_cubic_resonance_i32(z, norm_shift);
    if (phi3 >= thr) return static_cast<int8_t>(1);
    if (phi3 <= -thr) return static_cast<int8_t>(-1);
    return static_cast<int8_t>(0);
}

inline uint32_t lgz_quartic_energy_u32(int32_t z, int32_t norm_shift = 4) ZVD_GEMV_NOEXCEPT {
    if (z == 0) {
        return 0u;
    }
    const int s2 = ((norm_shift < 1) ? 1 : ((norm_shift > 12) ? 12 : norm_shift)) * 2;
    const uint64_t mag = (z >= 0)
        ? static_cast<uint64_t>(z)
        : (static_cast<uint64_t>(-(static_cast<int64_t>(z) + 1LL)) + 1ULL);
    if (mag >= 65536ULL) {
        return 0xFFFFFFFFu;
    }

    const uint64_t z2 = mag * mag;
    const uint64_t z4_scaled = (z2 * z2) >> s2;
    const uint64_t total = z2 + z4_scaled;
    return (total > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : static_cast<uint32_t>(total);
}

inline bool kirchhoff_convolve5_120d_to_pentary(
    const int32_t* ZVD_GEMV_RESTRICT y_in,
    std::size_t len,
    int8_t* ZVD_GEMV_RESTRICT x_next_out,
    int32_t quant_threshold = 1,
    int32_t norm_shift = 4) ZVD_GEMV_NOEXCEPT {
    if (len == 0u) {
        return true;
    }
    if (!y_in || !x_next_out) {
        return false;
    }

    const int32_t thr = (quant_threshold < 1) ? 1 : quant_threshold;
    const int64_t thr64 = static_cast<int64_t>(thr);

    // Zero-sum Kirchhoff Laplacian kernel [-1, -2, +6, -2, -1] / 8 (sum = 0: DC-offset immune)
    for (std::size_t i = 0u; i < len; ++i) {
        const std::size_t sb_start = (i / kSuperblockElems120) * kSuperblockElems120;
        const std::size_t sb_end_plus1 =
            (sb_start + kSuperblockElems120 < len) ? (sb_start + kSuperblockElems120) : len;

        auto sample_sb = [&](std::ptrdiff_t pos) ZVD_GEMV_NOEXCEPT -> int64_t {
            const std::ptrdiff_t lo = static_cast<std::ptrdiff_t>(sb_start);
            const std::ptrdiff_t hi = static_cast<std::ptrdiff_t>(sb_end_plus1) - 1;
            const std::ptrdiff_t clamped = (pos < lo) ? lo : ((pos > hi) ? hi : pos);
            return static_cast<int64_t>(y_in[static_cast<std::size_t>(clamped)]);
        };

        const std::ptrdiff_t idx = static_cast<std::ptrdiff_t>(i);
        const int64_t flux =
            -sample_sb(idx - 2) -
            2LL * sample_sb(idx - 1) +
            6LL * sample_sb(idx) -
            2LL * sample_sb(idx + 1) -
            sample_sb(idx + 2);

        const int32_t flux_norm = detail::sat_i64_to_i32(detail::arith_shr_i64(flux + 4LL, 3));
        const int32_t phi5 = lgz_quintic_resonance_i32(flux_norm, norm_shift);
        const int64_t val = static_cast<int64_t>(phi5);

        int w = 0;
        if (val >= 2LL * thr64) {
            w = 2;
        } else if (val >= thr64) {
            w = 1;
        } else if (val <= -2LL * thr64) {
            w = -2;
        } else if (val <= -thr64) {
            w = -1;
        }
        x_next_out[i] = static_cast<int8_t>(w);
    }

    return true;
}

} // namespace zvd::gemv34
// ============================================================================
// END OF SECTION 6B
// ============================================================================
#endif // ZVD_PENTARY_GEMV_V34_INCLUDED
