#pragma once
// ============================================================================
// SECTION 0: FILE HEADER, INCLUDES & COMPILER INTRINSICS
// ZVD-120D UNIVERSAL QUADRANT ACCELERATOR (LGZ 3-4-5 & 62-63-64 RESONANCE METHOD)
// File:      13.12_zvd_120_accelerator.hpp
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - Unified C++20 & SIMD header consolidation (zero scattered includes below).
//   - L1d-resident horizontal row tiling with exact non-zero bitmasks, LGZ-4
//     quadrant packing, 62-63-64 resonance method, and Kirchhoff-sum
//     zero-bias accumulation with explicit ASIL-D veto handling.
// ============================================================================

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
#include <immintrin.h>

#if defined(_OPENMP)
#include <omp.h>
#endif

#if defined(__GNUC__) || defined(__clang__)
#define ZVD_ALWAYS_INLINE __attribute__((always_inline)) inline
#elif defined(_MSC_VER)
#define ZVD_ALWAYS_INLINE __forceinline
#else
#define ZVD_ALWAYS_INLINE inline
#endif

// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1: AUTHORIAL MATHEMATICAL CANON (ZAVODIUK 62-63-64, LGZ 3-4-5 & KIRCHHOFF)
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Canon Summary (Vladimir Zavodiuk):
//   - Resonance Triad 62-63-64: vacuum base-5 triplet 62 (0x3E), shift mask
//     63 (Z_64), and L1d/ZMM quantum 64 (kQuantum64); veto threshold 125 (5^3).
//   - LGZ 3-4-5 Algebra (Lukasiewicz-Godel-Zavodiuk): branchless zero-LUT
//     conversion between base-5 digits, 2-bit quadrant codes, and signed
//     pentary weights {-2, -1, +1, +2} packed 4-to-1 into 256-state bytes.
//   - Kirchhoff First Law: exact zero-bias compensation (-128 * sum(w)) and
//     row-level weight-sum verification.
// ============================================================================

namespace zvd::accel120 {

// Resonance Triad 62-63-64 & ASIL-D bounds (Vladimir Zavodiuk)
inline constexpr uint8_t     kResonanceVacuum62     = 62u; // 0x3E: neutral triplet (0,0,0) in Base-5
inline constexpr uint8_t     kPentaryZeroTriplet    = kResonanceVacuum62;
inline constexpr uint8_t     kResonanceMask63       = 63u; // 2^6 - 1: Z_64 shift ring & int16 pair bound
inline constexpr std::size_t kBatchQuarter          = 16u; // 1/4 of a 512-bit ZMM register
inline constexpr std::size_t kQuantum64             = 4u * kBatchQuarter; // 64u: L1d line, mask, ZMM
inline constexpr std::size_t kTileRows              = kQuantum64;
inline constexpr std::size_t kBatchTile             = kQuantum64;
inline constexpr uint8_t     kPentaryVetoCode       = 125u; // 5^3: ASIL-D veto threshold
inline constexpr std::size_t kMaxInt16SafePairs     = kResonanceMask63; // 63 * 510 = 32130 <= 32767
inline constexpr std::size_t kMaxInt16SafeSignedNz  = 2u * kResonanceMask63; // 126 * 256 = 32256 <= 32767

namespace canon {

// Exact Base-5 division for u < 125 via reciprocal shift (Vladimir Zavodiuk).
ZVD_ALWAYS_INLINE constexpr void div5_u16(unsigned u,
                                          unsigned& out_q,
                                          unsigned& out_r) noexcept {
    out_q = (u * 205u) >> 10;
    out_r = u - ((out_q << 2) + out_q);
}

// LGZ 3-4-5 zero-LUT fold: non-zero base-5 digit {0,1,3,4} -> quadrant {0,1,2,3}.
ZVD_ALWAYS_INLINE constexpr uint8_t trit_to_quad(unsigned d) noexcept {
    return static_cast<uint8_t>((d - ((d + 1u) >> 2)) & 0x03u);
}

// LGZ 3-4-5 zero-LUT weight: quadrant {0,1,2,3} -> signed weight {-2,-1,+1,+2}.
ZVD_ALWAYS_INLINE constexpr int16_t quad_to_weight(unsigned q) noexcept {
    const unsigned q2 = q & 0x03u;
    return static_cast<int16_t>(
        static_cast<int>(q2) - 2 + static_cast<int>(q2 >> 1));
}

// Validates pentary weight w in [-2, 2] (ASIL-D veto outside) and encodes LGZ quadrant.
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

// First Kirchhoff Law bias correction for +128 shifted uint8 activations.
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
// SECTION 2.1: L1D-TILED MATRIX STRUCTURES, KIRCHHOFF VERIFIER & INT8 PACKER
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - L1d-resident horizontal row tiling (kQuantum64 = 64 rows) with exact
//     non-zero bitmasks and 4-to-1 LGZ-4 quadrant byte packing.
//   - Zero-LUT delegation to zvd::accel120::canon and First Kirchhoff Law
//     row-sum verification without duplicated math primitives.
// ============================================================================

namespace zvd::accel120 {

struct ZvdLgz4Tile {
    std::size_t row_begin{0u};
    std::size_t row_count{0u};
    std::vector<uint64_t> nz_masks;
    std::vector<uint8_t> quad_bytes;
    std::vector<std::size_t> row_quad_offsets;
    std::vector<int32_t> row_kirchhoff_sums;
};

struct ZvdLgz4Matrix {
    std::size_t rows{0u};
    std::size_t cols{0u};
    std::vector<ZvdLgz4Tile> tiles;
    std::size_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};
};

namespace detail {

inline void finalize_lgz4_stats(ZvdLgz4Matrix& out_mat) noexcept {
    std::size_t bytes = 0u;
    for (const auto& t : out_mat.tiles) {
        bytes += t.nz_masks.size() * sizeof(uint64_t);
        bytes += t.quad_bytes.size() * sizeof(uint8_t);
        bytes += t.row_quad_offsets.size() * sizeof(std::size_t);
        bytes += t.row_kirchhoff_sums.size() * sizeof(int32_t);
    }
    out_mat.total_packed_bytes = bytes;
    const std::size_t raw_bytes = out_mat.rows * out_mat.cols;
    if (bytes > 0u && raw_bytes > 0u) {
        out_mat.ratio_vs_int8 =
            static_cast<double>(raw_bytes) / static_cast<double>(bytes);
    } else {
        out_mat.ratio_vs_int8 = 1.0;
    }
}

inline void flush_quad_acc_byte(uint64_t& q_acc,
                                unsigned& q_bits,
                                std::vector<uint8_t>& quad_bytes) {
    while (q_bits >= 8u) {
        quad_bytes.push_back(static_cast<uint8_t>(q_acc & 0xFFULL));
        q_acc >>= 8u;
        q_bits -= 8u;
    }
}

} // namespace detail

// ASIL-D integrity check (Vladimir Zavodiuk): verifies nz_masks popcount
// matches packed quadrant span and First Kirchhoff Law row sums.
inline bool verify_lgz4_kirchhoff(const ZvdLgz4Matrix& mat) noexcept {
    const std::size_t words_per_row = (mat.cols + kResonanceMask63) >> 6u;

    for (const auto& tile : mat.tiles) {
        if (tile.row_quad_offsets.size() != tile.row_count + 1u ||
            tile.row_kirchhoff_sums.size() != tile.row_count ||
            tile.nz_masks.size() != tile.row_count * words_per_row) {
            return false;
        }

        for (std::size_t lr = 0u; lr < tile.row_count; ++lr) {
            const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
            std::size_t mask_nz = 0u;
            for (std::size_t w = 0u; w < words_per_row; ++w) {
                mask_nz += static_cast<std::size_t>(std::popcount(mask_row[w]));
            }

            const std::size_t q_start = tile.row_quad_offsets[lr];
            const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
            if (q_end < q_start || q_end > tile.quad_bytes.size()) {
                return false;
            }

            const std::size_t q_span = q_end - q_start;
            const std::size_t max_possible_nz = q_span << 2u;
            const std::size_t min_possible_nz =
                (q_span == 0u) ? 0u : (((q_span - 1u) << 2u) + 1u);
            if (mask_nz < min_possible_nz || mask_nz > max_possible_nz) {
                return false;
            }

            const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
            int64_t sum_w = 0;
            for (std::size_t idx = 0u; idx < mask_nz; ++idx) {
                const uint8_t q = canon::unpack_quad_at(q_ptr, q_span, idx);
                sum_w += static_cast<int64_t>(canon::quad_to_weight(q));
            }

            if (sum_w != static_cast<int64_t>(tile.row_kirchhoff_sums[lr])) {
                return false;
            }
        }
    }

    return true;
}

// Packs a dense row-major int8_t pentary weight matrix into L1d-resident LGZ-4 tiles.
// Guaranteed not to throw or call std::terminate; returns false on invalid weights or OOM.
inline bool pack_matrix_lgz4(const int8_t* weights,
                             std::size_t rows,
                             std::size_t cols,
                             ZvdLgz4Matrix& out_mat) noexcept {
    try {
        out_mat.rows = 0u;
        out_mat.cols = 0u;
        out_mat.tiles.clear();
        out_mat.total_packed_bytes = 0u;
        out_mat.ratio_vs_int8 = 1.0;

        if (rows == 0u || cols == 0u) {
            return true;
        }
        if (!weights) {
            return false;
        }

        const std::size_t words_per_row = (cols + kResonanceMask63) >> 6u;
        const std::size_t num_tiles = (rows + kTileRows - 1u) / kTileRows;
        out_mat.tiles.reserve(num_tiles);

        for (std::size_t t_idx = 0u; t_idx < num_tiles; ++t_idx) {
            const std::size_t r_begin = t_idx * kTileRows;
            const std::size_t r_count = std::min<std::size_t>(kTileRows, rows - r_begin);

            ZvdLgz4Tile tile;
            tile.row_begin = r_begin;
            tile.row_count = r_count;
            tile.nz_masks.assign(r_count * words_per_row, 0ULL);
            tile.row_quad_offsets.assign(r_count + 1u, 0u);
            tile.row_kirchhoff_sums.assign(r_count, 0);

            for (std::size_t lr = 0u; lr < r_count; ++lr) {
                tile.row_quad_offsets[lr] = tile.quad_bytes.size();
                const int8_t* row_ptr = weights + (r_begin + lr) * cols;
                uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;

                uint64_t q_acc = 0ULL;
                unsigned q_bits = 0u;
                int64_t k_sum = 0;

                for (std::size_t c = 0u; c < cols; ++c) {
                    uint8_t q2 = 0u;
                    bool is_nz = false;
                    if (!canon::encode_pentary_weight(row_ptr[c], q2, is_nz)) {
                        return false;
                    }
                    if (is_nz) {
                        const std::size_t w_idx = c >> 6u;
                        const unsigned b_idx = static_cast<unsigned>(c & kResonanceMask63);
                        mask_row[w_idx] |= (1ULL << b_idx);

                        q_acc |= (static_cast<uint64_t>(q2) << q_bits);
                        q_bits += 2u;
                        detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                        k_sum += static_cast<int64_t>(canon::quad_to_weight(q2));
                    }
                }
                if (q_bits > 0u) {
                    tile.quad_bytes.push_back(static_cast<uint8_t>(q_acc & 0xFFULL));
                }
                tile.row_kirchhoff_sums[lr] = static_cast<int32_t>(k_sum);
            }
            tile.row_quad_offsets[r_count] = tile.quad_bytes.size();
            out_mat.tiles.push_back(std::move(tile));
        }

        out_mat.rows = rows;
        out_mat.cols = cols;
        detail::finalize_lgz4_stats(out_mat);
        return true;
    } catch (...) {
        out_mat.tiles.clear();
        out_mat.rows = 0u;
        out_mat.cols = 0u;
        out_mat.total_packed_bytes = 0u;
        out_mat.ratio_vs_int8 = 1.0;
        return false;
    }
}

} // namespace zvd::accel120

// === END OF SECTION 2.1 ===
// ============================================================================
// SECTION 2.2: ZERO-LUT BASE-5 & MONOLITH-334 PACKERS (AVX-512 62-FILTER & CANON)
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - Parallel L1d-tiled packing of native Base-5 3-in-1 streams and
//     ZVD_Monolith334 (334-byte face/vertex) buffers into LGZ-4 tiles.
//   - AVX-512BW 64-byte vacuum-62 skip (kResonanceVacuum62) and ASIL-D veto
//     (kPentaryVetoCode = 125) with atomic early exit.
//   - Zero-LUT delegation to zvd::accel120::canon (div5_u16, trit_to_quad,
//     quad_to_weight) and Z_64 ring constants (kQuantum64, kResonanceMask63).
// ============================================================================

namespace zvd::accel120 {

// Packs a native base-5 3-in-1 stream (stride_b5 packed bytes per row; each byte
// encodes 3 pentary digits in 0..124 as 25*d0 + 5*d1 + d2, with 62 representing
// (0, 0, 0) and >= 125 triggering an ASIL-D veto) into L1d-resident LGZ-4 tiles.
inline bool pack_matrix_base5_to_lgz4(const uint8_t* packed_b5,
                                      std::size_t rows,
                                      std::size_t cols,
                                      std::size_t stride_b5,
                                      ZvdLgz4Matrix& out_mat) noexcept {
    try {
        out_mat.rows = 0u;
        out_mat.cols = 0u;
        out_mat.tiles.clear();
        out_mat.total_packed_bytes = 0u;
        out_mat.ratio_vs_int8 = 1.0;

        if (rows == 0u || cols == 0u) {
            return true;
        }
        const std::size_t needed_bytes_per_row = (cols + 2u) / 3u;
        if (!packed_b5 || stride_b5 < needed_bytes_per_row) {
            return false;
        }

        const std::size_t words_per_row = (cols + kResonanceMask63) >> 6u;
        const std::size_t num_tiles = (rows + kTileRows - 1u) / kTileRows;
        out_mat.tiles.resize(num_tiles);

        std::atomic<bool> veto_triggered{false};

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) if(num_tiles >= 2u)
#endif
        for (std::ptrdiff_t t_i = 0; t_i < static_cast<std::ptrdiff_t>(num_tiles); ++t_i) {
            if (veto_triggered.load(std::memory_order_relaxed)) {
                continue;
            }

            const std::size_t t_idx = static_cast<std::size_t>(t_i);
            const std::size_t r_begin = t_idx * kTileRows;
            const std::size_t r_count = std::min<std::size_t>(kTileRows, rows - r_begin);

            ZvdLgz4Tile tile;
            tile.row_begin = r_begin;
            tile.row_count = r_count;
            tile.nz_masks.assign(r_count * words_per_row, 0ULL);
            tile.row_quad_offsets.assign(r_count + 1u, 0u);
            tile.row_kirchhoff_sums.assign(r_count, 0);
            tile.quad_bytes.reserve((r_count * words_per_row) << 1u);

            bool tile_veto = false;

            for (std::size_t lr = 0u; lr < r_count; ++lr) {
                tile.row_quad_offsets[lr] = tile.quad_bytes.size();
                const uint8_t* b5_row = packed_b5 + (r_begin + lr) * stride_b5;
                uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;

                uint64_t q_acc = 0ULL;
                unsigned q_bits = 0u;
                int64_t k_sum = 0;
                std::size_t b_idx = 0u;
                std::size_t c = 0u;

#if defined(__AVX512BW__)
                const __m512i v_veto = _mm512_set1_epi8(static_cast<char>(kPentaryVetoCode));
                const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kResonanceVacuum62));
                const __m512i v_mask_ff = _mm512_set1_epi16(0x00FF);
                const __m512i v_mul_205 = _mm512_set1_epi16(205);
                const __m512i v_mul_5 = _mm512_set1_epi16(5);

                for (; b_idx + kQuantum64 <= needed_bytes_per_row && c + 192u <= cols;
                     b_idx += kQuantum64, c += 192u) {
                    const __m512i v64 = _mm512_loadu_si512(
                        reinterpret_cast<const void*>(b5_row + b_idx));
                    if (_mm512_cmpge_epu8_mask(v64, v_veto) != 0ULL) {
                        tile_veto = true;
                        break;
                    }

                    uint64_t active_mask = _mm512_cmpneq_epu8_mask(v64, v_zero62);
                    if (active_mask == 0ULL) {
                        continue; // Vacuum-62 64-byte quantum skip.
                    }

                    const __m512i u_lo = _mm512_and_si512(v64, v_mask_ff);
                    const __m512i u_hi = _mm512_srli_epi16(v64, 8);

                    const __m512i q1_lo = _mm512_srli_epi16(_mm512_mullo_epi16(u_lo, v_mul_205), 10);
                    const __m512i r0_lo = _mm512_sub_epi16(u_lo, _mm512_mullo_epi16(q1_lo, v_mul_5));
                    const __m512i q2_lo = _mm512_srli_epi16(_mm512_mullo_epi16(q1_lo, v_mul_205), 10);
                    const __m512i r1_lo = _mm512_sub_epi16(q1_lo, _mm512_mullo_epi16(q2_lo, v_mul_5));

                    const __m512i q1_hi = _mm512_srli_epi16(_mm512_mullo_epi16(u_hi, v_mul_205), 10);
                    const __m512i r0_hi = _mm512_sub_epi16(u_hi, _mm512_mullo_epi16(q1_hi, v_mul_5));
                    const __m512i q2_hi = _mm512_srli_epi16(_mm512_mullo_epi16(q1_hi, v_mul_205), 10);
                    const __m512i r1_hi = _mm512_sub_epi16(q1_hi, _mm512_mullo_epi16(q2_hi, v_mul_5));

                    alignas(64) uint16_t r0_buf[32];
                    alignas(64) uint16_t r1_buf[32];
                    alignas(64) uint16_t r2_buf[32];
                    _mm512_store_si512(reinterpret_cast<void*>(r0_buf),
                        _mm512_packus_epi16(r0_lo, r0_hi));
                    _mm512_store_si512(reinterpret_cast<void*>(r1_buf),
                        _mm512_packus_epi16(r1_lo, r1_hi));
                    _mm512_store_si512(reinterpret_cast<void*>(r2_buf),
                        _mm512_packus_epi16(q2_lo, q2_hi));

                    const uint8_t* r0_bytes = reinterpret_cast<const uint8_t*>(r0_buf);
                    const uint8_t* r1_bytes = reinterpret_cast<const uint8_t*>(r1_buf);
                    const uint8_t* r2_bytes = reinterpret_cast<const uint8_t*>(r2_buf);

                    while (active_mask != 0ULL) {
                        const unsigned byte_pos = static_cast<unsigned>(
                            std::countr_zero(active_mask));
                        active_mask &= (active_mask - 1ULL);

                        const unsigned digits[3]{
                            static_cast<unsigned>(r2_bytes[byte_pos]),
                            static_cast<unsigned>(r1_bytes[byte_pos]),
                            static_cast<unsigned>(r0_bytes[byte_pos]),
                        };
                        const std::size_t trit_base = c + static_cast<std::size_t>(byte_pos) * 3u;

                        for (std::size_t k = 0u; k < 3u; ++k) {
                            const unsigned d = digits[k];
                            if (d != 2u) {
                                const std::size_t col = trit_base + k;
                                const std::size_t w_idx = col >> 6u;
                                const unsigned bit_idx = static_cast<unsigned>(
                                    col & kResonanceMask63);
                                mask_row[w_idx] |= (1ULL << bit_idx);

                                const uint8_t q_val = canon::trit_to_quad(d);
                                q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                                q_bits += 2u;
                                detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                                k_sum += static_cast<int64_t>(canon::quad_to_weight(q_val));
                            }
                        }
                    }
                }
                if (tile_veto) {
                    break;
                }
#endif

                for (; b_idx < needed_bytes_per_row && c < cols; ++b_idx) {
                    const uint8_t code = b5_row[b_idx];
                    if (code >= kPentaryVetoCode) {
                        tile_veto = true;
                        break;
                    }
                    if (code == kResonanceVacuum62) {
                        c += 3u;
                        continue;
                    }

                    const unsigned ucode = static_cast<unsigned>(code);
                    unsigned q1 = 0u;
                    unsigned r0 = 0u;
                    unsigned r2 = 0u;
                    unsigned r1 = 0u;
                    canon::div5_u16(ucode, q1, r0);
                    canon::div5_u16(q1, r2, r1);

                    const unsigned digits[3]{r2, r1, r0};

                    for (std::size_t k = 0u; k < 3u && c < cols; ++k, ++c) {
                        const unsigned d = digits[k];
                        if (d != 2u) {
                            const std::size_t w_idx = c >> 6u;
                            const unsigned bit_idx = static_cast<unsigned>(
                                c & kResonanceMask63);
                            mask_row[w_idx] |= (1ULL << bit_idx);

                            const uint8_t q_val = canon::trit_to_quad(d);
                            q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                            q_bits += 2u;
                            detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                            k_sum += static_cast<int64_t>(canon::quad_to_weight(q_val));
                        }
                    }
                }
                if (tile_veto) {
                    break;
                }

                if (q_bits > 0u) {
                    tile.quad_bytes.push_back(static_cast<uint8_t>(q_acc & 0xFFULL));
                }
                tile.row_kirchhoff_sums[lr] = static_cast<int32_t>(k_sum);
            }

            if (tile_veto) {
                veto_triggered.store(true, std::memory_order_relaxed);
                continue;
            }

            tile.row_quad_offsets[r_count] = tile.quad_bytes.size();
            out_mat.tiles[t_idx] = std::move(tile);
        }

        if (veto_triggered.load(std::memory_order_relaxed)) {
            out_mat.tiles.clear();
            return false;
        }

        out_mat.rows = rows;
        out_mat.cols = cols;
        detail::finalize_lgz4_stats(out_mat);
        return true;
    } catch (...) {
        out_mat.tiles.clear();
        out_mat.rows = 0u;
        out_mat.cols = 0u;
        out_mat.total_packed_bytes = 0u;
        out_mat.ratio_vs_int8 = 1.0;
        return false;
    }
}

// Direct zero-LUT bridge for ZVD_Monolith334 arrays:
// Each monolith is 334 bytes (167-byte face layer + 167-byte vertex layer),
// mapped to 1 row x 1000 cols (500 trits per layer). Reverse digit order
// (r0, r1, r2) is used, and byte 166 of each layer holds only 2 trits (r2 == 0).
inline bool pack_monolith334_to_lgz4(const uint8_t* monolith_bytes,
                                     std::size_t num_monoliths,
                                     ZvdLgz4Matrix& out_mat) noexcept {
    try {
        out_mat.rows = 0u;
        out_mat.cols = 0u;
        out_mat.tiles.clear();
        out_mat.total_packed_bytes = 0u;
        out_mat.ratio_vs_int8 = 1.0;

        if (num_monoliths == 0u) {
            return true;
        }
        if (!monolith_bytes) {
            return false;
        }

        constexpr std::size_t kMonolithBytes = 334u;
        constexpr std::size_t kLayerBytes = 167u;
        constexpr std::size_t kLayerTrits = 500u;
        constexpr std::size_t kCols = kLayerTrits * 2u; // 1000
        constexpr std::size_t kWordsPerRow = (kCols + kResonanceMask63) >> 6u;

        const std::size_t num_tiles = (num_monoliths + kTileRows - 1u) / kTileRows;
        out_mat.tiles.resize(num_tiles);

        std::atomic<bool> veto_triggered{false};

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) if(num_tiles >= 2u)
#endif
        for (std::ptrdiff_t t_i = 0; t_i < static_cast<std::ptrdiff_t>(num_tiles); ++t_i) {
            if (veto_triggered.load(std::memory_order_relaxed)) {
                continue;
            }

            const std::size_t t_idx = static_cast<std::size_t>(t_i);
            const std::size_t r_begin = t_idx * kTileRows;
            const std::size_t r_count = std::min<std::size_t>(kTileRows, num_monoliths - r_begin);

            ZvdLgz4Tile tile;
            tile.row_begin = r_begin;
            tile.row_count = r_count;
            tile.nz_masks.assign(r_count * kWordsPerRow, 0ULL);
            tile.row_quad_offsets.assign(r_count + 1u, 0u);
            tile.row_kirchhoff_sums.assign(r_count, 0);
            tile.quad_bytes.reserve((r_count * kWordsPerRow) << 1u);

            bool tile_veto = false;

            for (std::size_t lr = 0u; lr < r_count; ++lr) {
                tile.row_quad_offsets[lr] = tile.quad_bytes.size();
                const uint8_t* mono = monolith_bytes + (r_begin + lr) * kMonolithBytes;
                uint64_t* mask_row = tile.nz_masks.data() + lr * kWordsPerRow;

                uint64_t q_acc = 0ULL;
                unsigned q_bits = 0u;
                int64_t k_sum = 0;

                for (std::size_t layer = 0u; layer < 2u; ++layer) {
                    const uint8_t* layer_ptr = mono + layer * kLayerBytes;
                    const std::size_t col_base = layer * kLayerTrits;
                    std::size_t b_idx = 0u;

#if defined(__AVX512BW__)
                    const __m512i v_veto = _mm512_set1_epi8(static_cast<char>(kPentaryVetoCode));
                    const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kResonanceVacuum62));

                    for (; b_idx + kQuantum64 <= 128u; b_idx += kQuantum64) {
                        const __m512i v64 = _mm512_loadu_si512(
                            reinterpret_cast<const void*>(layer_ptr + b_idx));
                        if (_mm512_cmpge_epu8_mask(v64, v_veto) != 0ULL) {
                            tile_veto = true;
                            break;
                        }
                        uint64_t active_mask = _mm512_cmpneq_epu8_mask(v64, v_zero62);
                        if (active_mask == 0ULL) {
                            continue;
                        }

                        while (active_mask != 0ULL) {
                            const unsigned byte_pos = static_cast<unsigned>(
                                std::countr_zero(active_mask));
                            active_mask &= (active_mask - 1ULL);

                            const std::size_t abs_b = b_idx + static_cast<std::size_t>(byte_pos);
                            const unsigned ucode = static_cast<unsigned>(layer_ptr[abs_b]);
                            unsigned q1 = 0u;
                            unsigned r0 = 0u;
                            unsigned r2 = 0u;
                            unsigned r1 = 0u;
                            canon::div5_u16(ucode, q1, r0);
                            canon::div5_u16(q1, r2, r1);

                            const unsigned digits[3]{r0, r1, r2};
                            const std::size_t trit_base = col_base + abs_b * 3u;

                            for (std::size_t k = 0u; k < 3u; ++k) {
                                const unsigned d = digits[k];
                                if (d != 2u) {
                                    const std::size_t col = trit_base + k;
                                    const std::size_t w_idx = col >> 6u;
                                    const unsigned bit_idx = static_cast<unsigned>(
                                        col & kResonanceMask63);
                                    mask_row[w_idx] |= (1ULL << bit_idx);

                                    const uint8_t q_val = canon::trit_to_quad(d);
                                    q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                                    q_bits += 2u;
                                    detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                                    k_sum += static_cast<int64_t>(canon::quad_to_weight(q_val));
                                }
                            }
                        }
                    }
                    if (tile_veto) {
                        break;
                    }
#endif

                    for (; b_idx < kLayerBytes; ++b_idx) {
                        const uint8_t code = layer_ptr[b_idx];
                        if (code >= kPentaryVetoCode) {
                            tile_veto = true;
                            break;
                        }
                        if (code == kResonanceVacuum62) {
                            continue;
                        }

                        const unsigned ucode = static_cast<unsigned>(code);
                        unsigned q1 = 0u;
                        unsigned r0 = 0u;
                        unsigned r2 = 0u;
                        unsigned r1 = 0u;
                        canon::div5_u16(ucode, q1, r0);
                        canon::div5_u16(q1, r2, r1);

                        const bool is_last_byte = (b_idx + 1u == kLayerBytes);
                        if (is_last_byte && r2 != 0u) {
                            tile_veto = true;
                            break;
                        }

                        const std::size_t lane_count = is_last_byte ? 2u : 3u;
                        const unsigned digits[3]{r0, r1, r2};
                        const std::size_t trit_base = col_base + b_idx * 3u;

                        for (std::size_t k = 0u; k < lane_count; ++k) {
                            const unsigned d = digits[k];
                            if (d != 2u) {
                                const std::size_t col = trit_base + k;
                                const std::size_t w_idx = col >> 6u;
                                const unsigned bit_idx = static_cast<unsigned>(
                                    col & kResonanceMask63);
                                mask_row[w_idx] |= (1ULL << bit_idx);

                                const uint8_t q_val = canon::trit_to_quad(d);
                                q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                                q_bits += 2u;
                                detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                                k_sum += static_cast<int64_t>(canon::quad_to_weight(q_val));
                            }
                        }
                    }
                    if (tile_veto) {
                        break;
                    }
                }
                if (tile_veto) {
                    break;
                }

                if (q_bits > 0u) {
                    tile.quad_bytes.push_back(static_cast<uint8_t>(q_acc & 0xFFULL));
                }
                tile.row_kirchhoff_sums[lr] = static_cast<int32_t>(k_sum);
            }

            if (tile_veto) {
                veto_triggered.store(true, std::memory_order_relaxed);
                continue;
            }

            tile.row_quad_offsets[r_count] = tile.quad_bytes.size();
            out_mat.tiles[t_idx] = std::move(tile);
        }

        if (veto_triggered.load(std::memory_order_relaxed)) {
            out_mat.tiles.clear();
            return false;
        }

        out_mat.rows = num_monoliths;
        out_mat.cols = kCols;
        detail::finalize_lgz4_stats(out_mat);
        return true;
    } catch (...) {
        out_mat.tiles.clear();
        out_mat.rows = 0u;
        out_mat.cols = 0u;
        out_mat.total_packed_bytes = 0u;
        out_mat.ratio_vs_int8 = 1.0;
        return false;
    }
}

} // namespace zvd::accel120

// === END OF SECTION 2.2 ===
// ============================================================================
// ============================================================================
// SECTION 3.1: BRANCHLESS ZERO-BIAS SIMD KERNEL - TRANSPOSE 16X16 / 16X64
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - Zero-LUT 16x16 uint8_t transpose with +128 (xor 0x80) bias flip for
//     AVX-512 VNNI / zero-bias evaluation and Kirchhoff First Law correction.
//   - Unified verified 128-bit unpack cascade (t8 -> t16 -> t32 -> t64) across
//     AVX-512 (with 64-byte ZMM prefetch/load) and AVX2, plus scalar tails.
// ============================================================================

namespace zvd::accel120::detail {

#if defined(__AVX512F__) || defined(__AVX2__)
ZVD_ALWAYS_INLINE void transpose_16x16_u8_xor80_xmm(const __m128i r[16],
                                                    std::size_t col_base,
                                                    std::size_t blk,
                                                    uint8_t* x_t,
                                                    const __m128i v_xor80_128) noexcept {
    // Cascade 1: 8-bit interleave.
    __m128i t8[16];
    for (std::size_t i = 0u; i < 8u; ++i) {
        t8[2u * i + 0u] = _mm_unpacklo_epi8(r[2u * i], r[2u * i + 1u]);
        t8[2u * i + 1u] = _mm_unpackhi_epi8(r[2u * i], r[2u * i + 1u]);
    }

    // Cascade 2: 16-bit interleave.
    __m128i t16[16];
    for (std::size_t q = 0u; q < 4u; ++q) {
        const std::size_t base = q * 4u;
        t16[base + 0u] = _mm_unpacklo_epi16(t8[base + 0u], t8[base + 2u]);
        t16[base + 1u] = _mm_unpackhi_epi16(t8[base + 0u], t8[base + 2u]);
        t16[base + 2u] = _mm_unpacklo_epi16(t8[base + 1u], t8[base + 3u]);
        t16[base + 3u] = _mm_unpackhi_epi16(t8[base + 1u], t8[base + 3u]);
    }

    // Cascade 3: 32-bit interleave.
    __m128i t32[16];
    for (std::size_t h = 0u; h < 2u; ++h) {
        const std::size_t base = h * 8u;
        for (std::size_t i = 0u; i < 4u; ++i) {
            t32[base + 2u * i + 0u] = _mm_unpacklo_epi32(
                t16[base + i], t16[base + i + 4u]);
            t32[base + 2u * i + 1u] = _mm_unpackhi_epi32(
                t16[base + i], t16[base + i + 4u]);
        }
    }

    // Cascade 4: 64-bit interleave -> columns 0..15 with +128 xor.
    for (std::size_t s = 0u; s < 8u; ++s) {
        const __m128i col_even = _mm_xor_si128(
            _mm_unpacklo_epi64(t32[s], t32[s + 8u]), v_xor80_128);
        const __m128i col_odd = _mm_xor_si128(
            _mm_unpackhi_epi64(t32[s], t32[s + 8u]), v_xor80_128);

        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(x_t + (col_base + 2u * s + 0u) * kBatchTile + blk),
            col_even);
        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(x_t + (col_base + 2u * s + 1u) * kBatchTile + blk),
            col_odd);
    }
}
#endif

// Transposes [lane_count x cols] -> [cols x kBatchTile] in uint8_t with +128 (xor 0x80)
// for direct VNNI / zero-bias evaluation + Kirchhoff First Law correction.
inline void transpose_batch_slice_u8_vnni(const int8_t* x_batch,
                                          std::size_t b_begin,
                                          std::size_t lane_count,
                                          std::size_t cols,
                                          uint8_t* x_t) noexcept {
    static constexpr uint8_t kZeroBiasU8 = 0x80u;

    if (lane_count == kBatchTile) {
        std::size_t c = 0u;
#if defined(__AVX512F__) && defined(__AVX512BW__)
        const __m128i v_xor80_128 = _mm_set1_epi8(static_cast<char>(kZeroBiasU8));

        // 4 quarters x 16 columns (64 columns per pass) using full 64-byte ZMM loads.
        for (; c + kBatchTile <= cols; c += kBatchTile) {
            for (std::size_t blk = 0u; blk < kBatchTile; blk += kBatchQuarter) {
                __m128i q_rows[4][kBatchQuarter];
                for (std::size_t r = 0u; r < kBatchQuarter; ++r) {
                    const int8_t* src = x_batch + (b_begin + blk + r) * cols + c;
                    const __m512i zrow = _mm512_loadu_si512(
                        reinterpret_cast<const void*>(src));
                    q_rows[0][r] = _mm512_extracti32x4_epi32(zrow, 0);
                    q_rows[1][r] = _mm512_extracti32x4_epi32(zrow, 1);
                    q_rows[2][r] = _mm512_extracti32x4_epi32(zrow, 2);
                    q_rows[3][r] = _mm512_extracti32x4_epi32(zrow, 3);
                }

                for (std::size_t q = 0u; q < 4u; ++q) {
                    transpose_16x16_u8_xor80_xmm(
                        q_rows[q], c + q * kBatchQuarter, blk, x_t, v_xor80_128);
                }
            }
        }

        // Remainder 16-column quarters.
        for (; c + kBatchQuarter <= cols; c += kBatchQuarter) {
            for (std::size_t blk = 0u; blk < kBatchTile; blk += kBatchQuarter) {
                __m128i rows[kBatchQuarter];
                for (std::size_t r = 0u; r < kBatchQuarter; ++r) {
                    const int8_t* src = x_batch + (b_begin + blk + r) * cols + c;
                    rows[r] = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
                }
                transpose_16x16_u8_xor80_xmm(rows, c, blk, x_t, v_xor80_128);
            }
        }
#elif defined(__AVX2__)
        const __m128i v_xor80_128 = _mm_set1_epi8(static_cast<char>(kZeroBiasU8));

        for (; c + kBatchQuarter <= cols; c += kBatchQuarter) {
            for (std::size_t blk = 0u; blk < kBatchTile; blk += kBatchQuarter) {
                __m128i r[kBatchQuarter];
                for (std::size_t row = 0u; row < kBatchQuarter; ++row) {
                    const int8_t* src = x_batch + (b_begin + blk + row) * cols + c;
                    r[row] = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
                }
                transpose_16x16_u8_xor80_xmm(r, c, blk, x_t, v_xor80_128);
            }
        }
#endif
        for (; c < cols; ++c) {
            uint8_t* dst_col = x_t + c * kBatchTile;
            for (std::size_t k = 0u; k < kBatchTile; ++k) {
                const uint8_t s = static_cast<uint8_t>(x_batch[(b_begin + k) * cols + c]);
                dst_col[k] = static_cast<uint8_t>(s ^ kZeroBiasU8);
            }
        }
        return;
    }

    for (std::size_t c = 0u; c < cols; ++c) {
        uint8_t* dst_col = x_t + c * kBatchTile;
        for (std::size_t k = 0u; k < lane_count; ++k) {
            const uint8_t s = static_cast<uint8_t>(x_batch[(b_begin + k) * cols + c]);
            dst_col[k] = static_cast<uint8_t>(s ^ kZeroBiasU8);
        }
        for (std::size_t k = lane_count; k < kBatchTile; ++k) {
            dst_col[k] = kZeroBiasU8;
        }
    }
}

} // namespace zvd::accel120::detail

// === END OF SECTION 3.1 ===
// ============================================================================
// SECTION 3.2.A.1: BRANCHLESS ZERO-BIAS SIMD KERNEL - SINGLE-ROW EVALUATORS
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - Zero-LUT row evaluators over L1d-transposed uint8_t (+128 xor 0x80)
//     batch slices with First Kirchhoff Law bias compensation.
//   - Upfront 64-bit mask column clipping eliminates per-element bounds checks
//     and branchy group counters inside the inner hot loops.
//   - Direct delegation to zvd::accel120::canon (unpack_quad4_weights,
//     unpack_quad_at, quad_to_weight, kirchhoff_bias_corr) without local
//     duplication or anonymous namespaces.
// ============================================================================

namespace zvd::accel120::detail {

#if defined(__AVX512BW__) && defined(__AVX512F__)
ZVD_ALWAYS_INLINE uint32_t make_weight_quad_u32(int16_t w0,
                                                int16_t w1,
                                                int16_t w2,
                                                int16_t w3) noexcept {
    const uint32_t b0 = static_cast<uint32_t>(static_cast<uint8_t>(static_cast<int8_t>(w0)));
    const uint32_t b1 = static_cast<uint32_t>(static_cast<uint8_t>(static_cast<int8_t>(w1)));
    const uint32_t b2 = static_cast<uint32_t>(static_cast<uint8_t>(static_cast<int8_t>(w2)));
    const uint32_t b3 = static_cast<uint32_t>(static_cast<uint8_t>(static_cast<int8_t>(w3)));
    return b0 | (b1 << 8u) | (b2 << 16u) | (b3 << 24u);
}

ZVD_ALWAYS_INLINE __m512i dpbusd_or_vnni_fallback_avx512(__m512i acc32,
                                                         __m512i xu8,
                                                         __m512i ws8) noexcept {
#if defined(__AVX512VNNI__)
    return _mm512_dpbusd_epi32(acc32, xu8, ws8);
#else
    const __m512i ones16 = _mm512_set1_epi16(1);
    const __m512i prod16 = _mm512_maddubs_epi16(xu8, ws8);
    return _mm512_add_epi32(acc32, _mm512_madd_epi16(prod16, ones16));
#endif
}

ZVD_ALWAYS_INLINE void eval_col_quad_avx512(const uint8_t* x_t,
                                         const std::size_t (&cols_grp)[4],
                                         uint32_t w_quad_u32,
                                         __m512i (&vacc32)[4]) noexcept {
    const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const void*>(x_t + cols_grp[0] * kBatchTile));
    const __m512i x1 = _mm512_loadu_si512(reinterpret_cast<const void*>(x_t + cols_grp[1] * kBatchTile));
    const __m512i x2 = _mm512_loadu_si512(reinterpret_cast<const void*>(x_t + cols_grp[2] * kBatchTile));
    const __m512i x3 = _mm512_loadu_si512(reinterpret_cast<const void*>(x_t + cols_grp[3] * kBatchTile));

    const __m512i t01_lo = _mm512_unpacklo_epi8(x0, x1);
    const __m512i t01_hi = _mm512_unpackhi_epi8(x0, x1);
    const __m512i t23_lo = _mm512_unpacklo_epi8(x2, x3);
    const __m512i t23_hi = _mm512_unpackhi_epi8(x2, x3);

    const __m512i q0 = _mm512_unpacklo_epi16(t01_lo, t23_lo);
    const __m512i q1 = _mm512_unpackhi_epi16(t01_lo, t23_lo);
    const __m512i q2 = _mm512_unpacklo_epi16(t01_hi, t23_hi);
    const __m512i q3 = _mm512_unpackhi_epi16(t01_hi, t23_hi);

    const __m512i vw_quad = _mm512_set1_epi32(static_cast<int32_t>(w_quad_u32));

    vacc32[0] = dpbusd_or_vnni_fallback_avx512(vacc32[0], q0, vw_quad);
    vacc32[1] = dpbusd_or_vnni_fallback_avx512(vacc32[1], q1, vw_quad);
    vacc32[2] = dpbusd_or_vnni_fallback_avx512(vacc32[2], q2, vw_quad);
    vacc32[3] = dpbusd_or_vnni_fallback_avx512(vacc32[3], q3, vw_quad);
}

ZVD_ALWAYS_INLINE void eval_row_avx512_4x(const ZvdLgz4Matrix& mat,
                                           const ZvdLgz4Tile& tile,
                                           std::size_t lr,
                                           std::size_t words_per_row,
                                           const uint8_t* x_t,
                                           int32_t* dst_row64) noexcept {
    const std::size_t cols = mat.cols;
    const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
    const std::size_t q_start = tile.row_quad_offsets[lr];
    const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
    const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
    const std::size_t q_avail = q_end - q_start;

    std::size_t nz_idx = 0u;

    __m512i vacc32[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        const std::size_t col_base = w_idx << 6u;
        if (col_base >= cols) {
            break;
        }
        uint64_t mask = mask_row[w_idx];
        const std::size_t rem_cols = cols - col_base;
        if (rem_cols < kQuantum64) {
            mask &= ((1ULL << rem_cols) - 1ULL);
        }

        while (mask != 0ULL) {
            const int pop = std::popcount(mask);
            if ((nz_idx & 3u) == 0u && (nz_idx >> 2u) < q_avail && pop >= 4) {
                const uint8_t qb = q_ptr[nz_idx >> 2u];
                nz_idx += 4u;
                int16_t w_grp[4]{0, 0, 0, 0};
                canon::unpack_quad4_weights(qb, w_grp);

                std::size_t cols_grp[4]{0u, 0u, 0u, 0u};
                for (std::size_t m = 0u; m < 4u; ++m) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    mask &= (mask - 1ULL);
                    cols_grp[m] = col_base + static_cast<std::size_t>(bit_pos);
                }

                eval_col_quad_avx512(
                    x_t, cols_grp,
                    make_weight_quad_u32(w_grp[0], w_grp[1], w_grp[2], w_grp[3]),
                    vacc32);
            } else {
                const int n_valid = std::min(pop, 4);
                std::size_t cols_tail[4]{0u, 0u, 0u, 0u};
                int16_t w_tail[4]{0, 0, 0, 0};

                for (int m = 0; m < n_valid; ++m) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    mask &= (mask - 1ULL);
                    cols_tail[m] = col_base + static_cast<std::size_t>(bit_pos);
                    w_tail[m] = canon::quad_to_weight(
                        canon::unpack_quad_at(q_ptr, q_avail, nz_idx++));
                }
                for (int m = n_valid; m < 4; ++m) {
                    cols_tail[m] = cols_tail[0];
                    w_tail[m] = 0;
                }

                eval_col_quad_avx512(
                    x_t, cols_tail,
                    make_weight_quad_u32(w_tail[0], w_tail[1], w_tail[2], w_tail[3]),
                    vacc32);
            }
        }
    }

    const int32_t k_sum = (lr < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr]
        : 0;
    const __m512i v_corr = _mm512_set1_epi32(canon::kirchhoff_bias_corr(k_sum));
    for (std::size_t m = 0u; m < 4u; ++m) {
        vacc32[m] = _mm512_sub_epi32(vacc32[m], v_corr);
    }

    // vacc32[m] stores 128-bit groups at offsets [4m..4m+3] within each 16-batch lane.
    for (int lane = 0; lane < 4; ++lane) {
        const __m128i g0 = _mm512_extracti32x4_epi32(vacc32[0], lane);
        const __m128i g1 = _mm512_extracti32x4_epi32(vacc32[1], lane);
        const __m128i g2 = _mm512_extracti32x4_epi32(vacc32[2], lane);
        const __m128i g3 = _mm512_extracti32x4_epi32(vacc32[3], lane);

        int32_t* dst = dst_row64 + static_cast<std::size_t>(lane) * 16u;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 0u), g0);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 4u), g1);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 8u), g2);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + 12u), g3);
    }
}
#elif defined(__AVX2__)
ZVD_ALWAYS_INLINE uint16_t make_weight_pair_u16(int16_t w0, int16_t w1) noexcept {
    const uint16_t b0 = static_cast<uint16_t>(static_cast<uint8_t>(static_cast<int8_t>(w0)));
    const uint16_t b1 = static_cast<uint16_t>(static_cast<uint8_t>(static_cast<int8_t>(w1)));
    return static_cast<uint16_t>(b0 | (b1 << 8u));
}

ZVD_ALWAYS_INLINE void flush_i16_to_i32_avx2(__m256i (&acc16)[4],
                                            __m256i (&vacc32)[4][2],
                                            std::size_t& pairs_since_flush) noexcept {
    // Lane order of _mm256_unpack{lo,hi}_epi8 across two 128-bit lanes:
    //   acc16[0]: [0..7] (lo128), [16..23] (hi128)
    //   acc16[1]: [8..15] (lo128), [24..31] (hi128)
    //   acc16[2]: [32..39] (lo128), [48..55] (hi128)
    //   acc16[3]: [40..47] (lo128), [56..63] (hi128)
    const __m128i p0_lo = _mm256_castsi256_si128(acc16[0]);
    const __m128i p0_hi = _mm256_extracti128_si256(acc16[0], 1);
    const __m128i p1_lo = _mm256_castsi256_si128(acc16[1]);
    const __m128i p1_hi = _mm256_extracti128_si256(acc16[1], 1);
    const __m128i p2_lo = _mm256_castsi256_si128(acc16[2]);
    const __m128i p2_hi = _mm256_extracti128_si256(acc16[2], 1);
    const __m128i p3_lo = _mm256_castsi256_si128(acc16[3]);
    const __m128i p3_hi = _mm256_extracti128_si256(acc16[3], 1);

    vacc32[0][0] = _mm256_add_epi32(vacc32[0][0], _mm256_cvtepi16_epi32(p0_lo));
    vacc32[0][1] = _mm256_add_epi32(vacc32[0][1], _mm256_cvtepi16_epi32(p1_lo));
    vacc32[1][0] = _mm256_add_epi32(vacc32[1][0], _mm256_cvtepi16_epi32(p0_hi));
    vacc32[1][1] = _mm256_add_epi32(vacc32[1][1], _mm256_cvtepi16_epi32(p1_hi));
    vacc32[2][0] = _mm256_add_epi32(vacc32[2][0], _mm256_cvtepi16_epi32(p2_lo));
    vacc32[2][1] = _mm256_add_epi32(vacc32[2][1], _mm256_cvtepi16_epi32(p3_lo));
    vacc32[3][0] = _mm256_add_epi32(vacc32[3][0], _mm256_cvtepi16_epi32(p2_hi));
    vacc32[3][1] = _mm256_add_epi32(vacc32[3][1], _mm256_cvtepi16_epi32(p3_hi));

    for (std::size_t q = 0u; q < 4u; ++q) {
        acc16[q] = _mm256_setzero_si256();
    }
    pairs_since_flush = 0u;
}

ZVD_ALWAYS_INLINE void eval_col_pair_avx2(const uint8_t* x_t,
                                        std::size_t col0,
                                        std::size_t col1,
                                        uint16_t w_pair_u16,
                                        __m256i (&acc16)[4],
                                        __m256i (&vacc32)[4][2],
                                        std::size_t& pairs_since_flush) noexcept {
    static constexpr std::size_t kMaxSafePairsAvx2 = (kMaxInt16SafePairs >> 1u);

    if (pairs_since_flush + 1u > kMaxSafePairsAvx2) {
        flush_i16_to_i32_avx2(acc16, vacc32, pairs_since_flush);
    }

    const uint8_t* p0 = x_t + col0 * kBatchTile;
    const uint8_t* p1 = x_t + col1 * kBatchTile;

    const __m256i x0_lo = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p0));
    const __m256i x0_hi = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p0 + 32u));
    const __m256i x1_lo = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p1));
    const __m256i x1_hi = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p1 + 32u));

    const __m256i i0 = _mm256_unpacklo_epi8(x0_lo, x1_lo);
    const __m256i i1 = _mm256_unpackhi_epi8(x0_lo, x1_lo);
    const __m256i i2 = _mm256_unpacklo_epi8(x0_hi, x1_hi);
    const __m256i i3 = _mm256_unpackhi_epi8(x0_hi, x1_hi);

    const __m256i vw_pair = _mm256_set1_epi16(static_cast<int16_t>(w_pair_u16));

    acc16[0] = _mm256_add_epi16(acc16[0], _mm256_maddubs_epi16(i0, vw_pair));
    acc16[1] = _mm256_add_epi16(acc16[1], _mm256_maddubs_epi16(i1, vw_pair));
    acc16[2] = _mm256_add_epi16(acc16[2], _mm256_maddubs_epi16(i2, vw_pair));
    acc16[3] = _mm256_add_epi16(acc16[3], _mm256_maddubs_epi16(i3, vw_pair));
    ++pairs_since_flush;
}

ZVD_ALWAYS_INLINE void eval_row_avx2_64(const ZvdLgz4Matrix& mat,
                                        const ZvdLgz4Tile& tile,
                                        std::size_t lr,
                                        std::size_t words_per_row,
                                        const uint8_t* x_t,
                                        int32_t* dst_row64) noexcept {
    const std::size_t cols = mat.cols;
    const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
    const std::size_t q_start = tile.row_quad_offsets[lr];
    const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
    const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
    const std::size_t q_avail = q_end - q_start;

    std::size_t nz_idx = 0u;
    std::size_t pairs_since_flush = 0u;

    __m256i vacc32[4][2]{
        {_mm256_setzero_si256(), _mm256_setzero_si256()},
        {_mm256_setzero_si256(), _mm256_setzero_si256()},
        {_mm256_setzero_si256(), _mm256_setzero_si256()},
        {_mm256_setzero_si256(), _mm256_setzero_si256()},
    };
    __m256i acc16[4]{
        _mm256_setzero_si256(), _mm256_setzero_si256(),
        _mm256_setzero_si256(), _mm256_setzero_si256(),
    };

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        const std::size_t col_base = w_idx << 6u;
        if (col_base >= cols) {
            break;
        }
        uint64_t mask = mask_row[w_idx];
        const std::size_t rem_cols = cols - col_base;
        if (rem_cols < kQuantum64) {
            mask &= ((1ULL << rem_cols) - 1ULL);
        }

        while (mask != 0ULL) {
            const int pop = std::popcount(mask);
            if ((nz_idx & 3u) == 0u && (nz_idx >> 2u) < q_avail && pop >= 4) {
                const uint8_t qb = q_ptr[nz_idx >> 2u];
                nz_idx += 4u;
                int16_t w_grp[4]{0, 0, 0, 0};
                canon::unpack_quad4_weights(qb, w_grp);

                std::size_t cols_grp[4]{0u, 0u, 0u, 0u};
                for (std::size_t m = 0u; m < 4u; ++m) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    mask &= (mask - 1ULL);
                    cols_grp[m] = col_base + static_cast<std::size_t>(bit_pos);
                }

                eval_col_pair_avx2(x_t, cols_grp[0], cols_grp[1],
                                   make_weight_pair_u16(w_grp[0], w_grp[1]),
                                   acc16, vacc32, pairs_since_flush);
                eval_col_pair_avx2(x_t, cols_grp[2], cols_grp[3],
                                   make_weight_pair_u16(w_grp[2], w_grp[3]),
                                   acc16, vacc32, pairs_since_flush);
            } else if (pop >= 2) {
                const unsigned b0 = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const unsigned b1 = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);

                const std::size_t col0 = col_base + static_cast<std::size_t>(b0);
                const std::size_t col1 = col_base + static_cast<std::size_t>(b1);
                const int16_t w0 = canon::quad_to_weight(canon::unpack_quad_at(q_ptr, q_avail, nz_idx++));
                const int16_t w1 = canon::quad_to_weight(canon::unpack_quad_at(q_ptr, q_avail, nz_idx++));

                eval_col_pair_avx2(x_t, col0, col1,
                                   make_weight_pair_u16(w0, w1),
                                   acc16, vacc32, pairs_since_flush);
            } else {
                const unsigned b_last = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const std::size_t col_last = col_base + static_cast<std::size_t>(b_last);
                const int16_t w_last = canon::quad_to_weight(canon::unpack_quad_at(q_ptr, q_avail, nz_idx++));

                eval_col_pair_avx2(x_t, col_last, col_last,
                                   make_weight_pair_u16(w_last, 0),
                                   acc16, vacc32, pairs_since_flush);
            }
        }
    }

    if (pairs_since_flush > 0u) {
        flush_i16_to_i32_avx2(acc16, vacc32, pairs_since_flush);
    }

    const int32_t k_sum = (lr < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr]
        : 0;
    const __m256i v_corr = _mm256_set1_epi32(canon::kirchhoff_bias_corr(k_sum));
    for (std::size_t q = 0u; q < 4u; ++q) {
        vacc32[q][0] = _mm256_sub_epi32(vacc32[q][0], v_corr);
        vacc32[q][1] = _mm256_sub_epi32(vacc32[q][1], v_corr);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_row64 + q * 16u + 0u), vacc32[q][0]);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_row64 + q * 16u + 8u), vacc32[q][1]);
    }
}
#endif

} // namespace zvd::accel120::detail

// === END OF SECTION 3.2.A.1 ===
// ============================================================================
// SECTION 3.2.A.2 (PART ONE): AVX-512 2-ROW EVALUATOR
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd::accel120::detail {

#if defined(__AVX512BW__) && defined(__AVX512F__)
ZVD_ALWAYS_INLINE void eval_2rows_avx512_4x(const ZvdLgz4Matrix& mat,
                                            const ZvdLgz4Tile& tile,
                                            std::size_t lr0,
                                            std::size_t words_per_row,
                                            const uint8_t* x_t,
                                            int32_t* dst_row0_64,
                                            int32_t* dst_row1_64) noexcept {
    const std::size_t lr1 = lr0 + 1u;
    const std::size_t cols = mat.cols;
    const std::size_t q_offsets_sz = tile.row_quad_offsets.size();

    const uint64_t* mask_row0 = tile.nz_masks.data() + lr0 * words_per_row;
    const uint64_t* mask_row1 = tile.nz_masks.data() + lr1 * words_per_row;

    const std::size_t q_start0 = (lr0 < q_offsets_sz) ? tile.row_quad_offsets[lr0] : 0u;
    const std::size_t q_end0 = ((lr0 + 1u) < q_offsets_sz) ? tile.row_quad_offsets[lr0 + 1u] : q_start0;
    const uint8_t* q_ptr0 = tile.quad_bytes.data() + ((q_start0 <= tile.quad_bytes.size()) ? q_start0 : tile.quad_bytes.size());
    const std::size_t q_avail0 = (q_end0 >= q_start0 && q_start0 <= tile.quad_bytes.size())
        ? std::min(q_end0 - q_start0, tile.quad_bytes.size() - q_start0)
        : 0u;

    const std::size_t q_start1 = (lr1 < q_offsets_sz) ? tile.row_quad_offsets[lr1] : 0u;
    const std::size_t q_end1 = ((lr1 + 1u) < q_offsets_sz) ? tile.row_quad_offsets[lr1 + 1u] : q_start1;
    const uint8_t* q_ptr1 = tile.quad_bytes.data() + ((q_start1 <= tile.quad_bytes.size()) ? q_start1 : tile.quad_bytes.size());
    const std::size_t q_avail1 = (q_end1 >= q_start1 && q_start1 <= tile.quad_bytes.size())
        ? std::min(q_end1 - q_start1, tile.quad_bytes.size() - q_start1)
        : 0u;

    std::size_t nz_idx0 = 0u;
    std::size_t nz_idx1 = 0u;

    __m512i vacc32_0[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };
    __m512i vacc32_1[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };

    const __m512i v_two = _mm512_set1_epi8(2);
    const __m512i v_one = _mm512_set1_epi8(1);
    const __m512i v_qmask = _mm512_set1_epi8(0x03);
#if defined(__AVX512VBMI2__)
    const __m512i perm_idx = _mm512_setr_epi8(
        0, 0, 0, 0,  1, 1, 1, 1,  2, 2, 2, 2,  3, 3, 3, 3,
        4, 4, 4, 4,  5, 5, 5, 5,  6, 6, 6, 6,  7, 7, 7, 7,
        8, 8, 8, 8,  9, 9, 9, 9, 10,10,10,10, 11,11,11,11,
        12,12,12,12, 13,13,13,13, 14,14,14,14, 15,15,15,15);
    const __m512i shifts = _mm512_setr_epi8(
        0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6,
        0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6,
        0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6,
        0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6, 0, 2, 4, 6);
#endif

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        const std::size_t col_base = w_idx << 6u;
        if (col_base >= cols) {
            break;
        }
        uint64_t mask0 = mask_row0[w_idx];
        uint64_t mask1 = mask_row1[w_idx];
        const std::size_t rem_cols = cols - col_base;
        if (rem_cols < kQuantum64) {
            const uint64_t clip = (1ULL << rem_cols) - 1ULL;
            mask0 &= clip;
            mask1 &= clip;
        }

        uint64_t union_mask = mask0 | mask1;
        if (union_mask == 0ULL) {
            continue;
        }

        alignas(64) int8_t w_word0[64]{};
        alignas(64) int8_t w_word1[64]{};

        const int pop0 = std::popcount(mask0);
        if (pop0 > 0) {
#if defined(__AVX512VBMI2__)
            const std::size_t q_byte_off0 = nz_idx0 >> 2u;
            if ((nz_idx0 & 3u) == 0u && (q_byte_off0 + 16u) <= q_avail0) {
                const __m128i raw16 = _mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(q_ptr0 + q_byte_off0));
                const __m512i bcast = _mm512_permutexvar_epi8(
                    perm_idx, _mm512_castsi128_si512(raw16));
                const __m512i q_lanes = _mm512_and_si512(
                    _mm512_srlv_epi8(bcast, shifts), v_qmask);
                const __m512i vw = _mm512_add_epi8(
                    _mm512_sub_epi8(q_lanes, v_two),
                    _mm512_and_si512(_mm512_srli_epi16(q_lanes, 1), v_one));
                const __m512i expanded = _mm512_maskz_expand_epi8(mask0, vw);
                _mm512_store_si512(reinterpret_cast<__m512i*>(w_word0), expanded);
                nz_idx0 += static_cast<std::size_t>(pop0);
            } else
#endif
            {
                uint64_t m_work0 = mask0;
                while (m_work0 != 0ULL) {
                    const int p = std::popcount(m_work0);
                    if ((nz_idx0 & 3u) == 0u && (nz_idx0 >> 2u) < q_avail0 && p >= 4) {
                        const uint8_t qb = q_ptr0[nz_idx0 >> 2u];
                        nz_idx0 += 4u;
                        int16_t w_grp[4]{0, 0, 0, 0};
                        canon::unpack_quad4_weights(qb, w_grp);
                        for (std::size_t k = 0u; k < 4u; ++k) {
                            const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work0));
                            m_work0 &= (m_work0 - 1ULL);
                            w_word0[bit_pos] = static_cast<int8_t>(w_grp[k]);
                        }
                    } else {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work0));
                        m_work0 &= (m_work0 - 1ULL);
                        w_word0[bit_pos] = static_cast<int8_t>(canon::quad_to_weight(
                            canon::unpack_quad_at(q_ptr0, q_avail0, nz_idx0++)));
                    }
                }
            }
        }

        const int pop1 = std::popcount(mask1);
        if (pop1 > 0) {
#if defined(__AVX512VBMI2__)
            const std::size_t q_byte_off1 = nz_idx1 >> 2u;
            if ((nz_idx1 & 3u) == 0u && (q_byte_off1 + 16u) <= q_avail1) {
                const __m128i raw16 = _mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(q_ptr1 + q_byte_off1));
                const __m512i bcast = _mm512_permutexvar_epi8(
                    perm_idx, _mm512_castsi128_si512(raw16));
                const __m512i q_lanes = _mm512_and_si512(
                    _mm512_srlv_epi8(bcast, shifts), v_qmask);
                const __m512i vw = _mm512_add_epi8(
                    _mm512_sub_epi8(q_lanes, v_two),
                    _mm512_and_si512(_mm512_srli_epi16(q_lanes, 1), v_one));
                const __m512i expanded = _mm512_maskz_expand_epi8(mask1, vw);
                _mm512_store_si512(reinterpret_cast<__m512i*>(w_word1), expanded);
                nz_idx1 += static_cast<std::size_t>(pop1);
            } else
#endif
            {
                uint64_t m_work1 = mask1;
                while (m_work1 != 0ULL) {
                    const int p = std::popcount(m_work1);
                    if ((nz_idx1 & 3u) == 0u && (nz_idx1 >> 2u) < q_avail1 && p >= 4) {
                        const uint8_t qb = q_ptr1[nz_idx1 >> 2u];
                        nz_idx1 += 4u;
                        int16_t w_grp[4]{0, 0, 0, 0};
                        canon::unpack_quad4_weights(qb, w_grp);
                        for (std::size_t k = 0u; k < 4u; ++k) {
                            const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work1));
                            m_work1 &= (m_work1 - 1ULL);
                            w_word1[bit_pos] = static_cast<int8_t>(w_grp[k]);
                        }
                    } else {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work1));
                        m_work1 &= (m_work1 - 1ULL);
                        w_word1[bit_pos] = static_cast<int8_t>(canon::quad_to_weight(
                            canon::unpack_quad_at(q_ptr1, q_avail1, nz_idx1++)));
                    }
                }
            }
        }

        while (union_mask != 0ULL) {
            const int n_valid = std::min(std::popcount(union_mask), 4);
            std::size_t cols_grp[4]{0u, 0u, 0u, 0u};
            int16_t w0_grp[4]{0, 0, 0, 0};
            int16_t w1_grp[4]{0, 0, 0, 0};

            for (int m = 0; m < n_valid; ++m) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(union_mask));
                union_mask &= (union_mask - 1ULL);
                cols_grp[m] = col_base + static_cast<std::size_t>(bit_pos);
                w0_grp[m] = static_cast<int16_t>(w_word0[bit_pos]);
                w1_grp[m] = static_cast<int16_t>(w_word1[bit_pos]);
            }
            for (int m = n_valid; m < 4; ++m) {
                cols_grp[m] = cols_grp[0];
                w0_grp[m] = 0;
                w1_grp[m] = 0;
            }

            eval_col_quad_avx512(
                x_t, cols_grp,
                make_weight_quad_u32(w0_grp[0], w0_grp[1], w0_grp[2], w0_grp[3]),
                vacc32_0);
            eval_col_quad_avx512(
                x_t, cols_grp,
                make_weight_quad_u32(w1_grp[0], w1_grp[1], w1_grp[2], w1_grp[3]),
                vacc32_1);
        }
    }

    const int32_t k_sum0 = (lr0 < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr0]
        : 0;
    const int32_t k_sum1 = (lr1 < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr1]
        : 0;
    const __m512i v_corr0 = _mm512_set1_epi32(canon::kirchhoff_bias_corr(k_sum0));
    const __m512i v_corr1 = _mm512_set1_epi32(canon::kirchhoff_bias_corr(k_sum1));

    for (std::size_t m = 0u; m < 4u; ++m) {
        vacc32_0[m] = _mm512_sub_epi32(vacc32_0[m], v_corr0);
        vacc32_1[m] = _mm512_sub_epi32(vacc32_1[m], v_corr1);
    }

    for (int lane = 0; lane < 4; ++lane) {
        const __m128i g0_0 = _mm512_extracti32x4_epi32(vacc32_0[0], lane);
        const __m128i g0_1 = _mm512_extracti32x4_epi32(vacc32_0[1], lane);
        const __m128i g0_2 = _mm512_extracti32x4_epi32(vacc32_0[2], lane);
        const __m128i g0_3 = _mm512_extracti32x4_epi32(vacc32_0[3], lane);

        int32_t* dst0 = dst_row0_64 + static_cast<std::size_t>(lane) * 16u;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 0u), g0_0);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 4u), g0_1);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 8u), g0_2);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 12u), g0_3);

        const __m128i g1_0 = _mm512_extracti32x4_epi32(vacc32_1[0], lane);
        const __m128i g1_1 = _mm512_extracti32x4_epi32(vacc32_1[1], lane);
        const __m128i g1_2 = _mm512_extracti32x4_epi32(vacc32_1[2], lane);
        const __m128i g1_3 = _mm512_extracti32x4_epi32(vacc32_1[3], lane);

        int32_t* dst1 = dst_row1_64 + static_cast<std::size_t>(lane) * 16u;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 0u), g1_0);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 4u), g1_1);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 8u), g1_2);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 12u), g1_3);
    }
}
// ============================================================================
// SECTION 3.2.A.2 (PART ONE): AVX-512 2-ROW EVALUATOR
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd::accel120::detail {

#if defined(__AVX512BW__) && defined(__AVX512F__)
ZVD_ALWAYS_INLINE void eval_2rows_avx512_4x(const ZvdLgz4Matrix& mat,
                                            const ZvdLgz4Tile& tile,
                                            std::size_t lr0,
                                            std::size_t words_per_row,
                                            const uint8_t* x_t,
                                            int32_t* dst_row0_64,
                                            int32_t* dst_row1_64) noexcept {
    const std::size_t lr1 = lr0 + 1u;
    const std::size_t cols = mat.cols;
    const std::size_t q_offsets_sz = tile.row_quad_offsets.size();

    const uint64_t* mask_row0 = tile.nz_masks.data() + lr0 * words_per_row;
    const uint64_t* mask_row1 = tile.nz_masks.data() + lr1 * words_per_row;

    const std::size_t q_start0 = (lr0 < q_offsets_sz) ? tile.row_quad_offsets[lr0] : 0u;
    const std::size_t q_end0 = ((lr0 + 1u) < q_offsets_sz) ? tile.row_quad_offsets[lr0 + 1u] : q_start0;
    const uint8_t* q_ptr0 = tile.quad_bytes.data() + ((q_start0 <= tile.quad_bytes.size()) ? q_start0 : tile.quad_bytes.size());
    const std::size_t q_avail0 = (q_end0 >= q_start0 && q_start0 <= tile.quad_bytes.size())
        ? std::min(q_end0 - q_start0, tile.quad_bytes.size() - q_start0)
        : 0u;

    const std::size_t q_start1 = (lr1 < q_offsets_sz) ? tile.row_quad_offsets[lr1] : 0u;
    const std::size_t q_end1 = ((lr1 + 1u) < q_offsets_sz) ? tile.row_quad_offsets[lr1 + 1u] : q_start1;
    const uint8_t* q_ptr1 = tile.quad_bytes.data() + ((q_start1 <= tile.quad_bytes.size()) ? q_start1 : tile.quad_bytes.size());
    const std::size_t q_avail1 = (q_end1 >= q_start1 && q_start1 <= tile.quad_bytes.size())
        ? std::min(q_end1 - q_start1, tile.quad_bytes.size() - q_start1)
        : 0u;

    std::size_t nz_idx0 = 0u;
    std::size_t nz_idx1 = 0u;

    __m512i vacc32_0[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };
    __m512i vacc32_1[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };

    const __m512i v_two = _mm512_set1_epi8(2);
    const __m512i v_one = _mm512_set1_epi8(1);
    const __m512i v_qmask = _mm512_set1_epi8(0x03);
    const __m512i v_lo16_mask = _mm512_set1_epi16(0x00FF);
#if defined(__AVX512VBMI2__)
    const __m512i perm_idx = _mm512_setr_epi32(
        0x00000000, 0x01010101, 0x02020202, 0x03030303,
        0x04040404, 0x05050505, 0x06060606, 0x07070707,
        0x08080808, 0x09090909, 0x0A0A0A0A, 0x0B0B0B0B,
        0x0C0C0C0C, 0x0D0D0D0D, 0x0E0E0E0E, 0x0F0F0F0F);
    const __m512i mul_shifts = _mm512_set1_epi32(0x01041040);
    const __m512i mul_lo16 = _mm512_and_si512(mul_shifts, v_lo16_mask);
    const __m512i mul_hi16 = _mm512_srli_epi16(mul_shifts, 8);
#endif

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        const std::size_t col_base = w_idx << 6u;
        if (col_base >= cols) {
            break;
        }
        uint64_t mask0 = mask_row0[w_idx];
        uint64_t mask1 = mask_row1[w_idx];
        const std::size_t rem_cols = cols - col_base;
        if (rem_cols < kQuantum64) {
            const uint64_t clip = (1ULL << rem_cols) - 1ULL;
            mask0 &= clip;
            mask1 &= clip;
        }

        uint64_t union_mask = mask0 | mask1;
        if (union_mask == 0ULL) {
            continue;
        }

        alignas(64) int8_t w_word0[64]{};
        alignas(64) int8_t w_word1[64]{};

        const int pop0 = std::popcount(mask0);
        if (pop0 > 0) {
#if defined(__AVX512VBMI2__)
            const std::size_t q_byte_off0 = nz_idx0 >> 2u;
            if ((nz_idx0 & 3u) == 0u && (q_byte_off0 + 16u) <= q_avail0) {
                const __m128i raw16 = _mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(q_ptr0 + q_byte_off0));
                const __m512i bcast = _mm512_permutexvar_epi8(
                    perm_idx, _mm512_castsi128_si512(raw16));
                const __m512i lo16 = _mm512_mullo_epi16(
                    _mm512_and_si512(bcast, v_lo16_mask), mul_lo16);
                const __m512i hi16 = _mm512_mullo_epi16(
                    _mm512_srli_epi16(bcast, 8), mul_hi16);
                const __m512i shifted = _mm512_or_si512(
                    _mm512_srli_epi16(lo16, 6),
                    _mm512_slli_epi16(_mm512_srli_epi16(hi16, 6), 8));
                const __m512i q_lanes = _mm512_and_si512(shifted, v_qmask);
                const __m512i vw = _mm512_add_epi8(
                    _mm512_sub_epi8(q_lanes, v_two),
                    _mm512_and_si512(_mm512_srli_epi16(q_lanes, 1), v_one));
                const __m512i expanded = _mm512_maskz_expand_epi8(mask0, vw);
                _mm512_store_si512(reinterpret_cast<__m512i*>(w_word0), expanded);
                nz_idx0 += static_cast<std::size_t>(pop0);
            } else
#endif
            {
                uint64_t m_work0 = mask0;
                while (m_work0 != 0ULL) {
                    const int p = std::popcount(m_work0);
                    if ((nz_idx0 & 3u) == 0u && (nz_idx0 >> 2u) < q_avail0 && p >= 4) {
                        const uint8_t qb = q_ptr0[nz_idx0 >> 2u];
                        nz_idx0 += 4u;
                        int16_t w_grp[4]{0, 0, 0, 0};
                        canon::unpack_quad4_weights(qb, w_grp);
                        for (std::size_t k = 0u; k < 4u; ++k) {
                            const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work0));
                            m_work0 &= (m_work0 - 1ULL);
                            w_word0[bit_pos] = static_cast<int8_t>(w_grp[k]);
                        }
                    } else {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work0));
                        m_work0 &= (m_work0 - 1ULL);
                        w_word0[bit_pos] = static_cast<int8_t>(canon::quad_to_weight(
                            canon::unpack_quad_at(q_ptr0, q_avail0, nz_idx0++)));
                    }
                }
            }
        }

        const int pop1 = std::popcount(mask1);
        if (pop1 > 0) {
#if defined(__AVX512VBMI2__)
            const std::size_t q_byte_off1 = nz_idx1 >> 2u;
            if ((nz_idx1 & 3u) == 0u && (q_byte_off1 + 16u) <= q_avail1) {
                const __m128i raw16 = _mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(q_ptr1 + q_byte_off1));
                const __m512i bcast = _mm512_permutexvar_epi8(
                    perm_idx, _mm512_castsi128_si512(raw16));
                const __m512i lo16 = _mm512_mullo_epi16(
                    _mm512_and_si512(bcast, v_lo16_mask), mul_lo16);
                const __m512i hi16 = _mm512_mullo_epi16(
                    _mm512_srli_epi16(bcast, 8), mul_hi16);
                const __m512i shifted = _mm512_or_si512(
                    _mm512_srli_epi16(lo16, 6),
                    _mm512_slli_epi16(_mm512_srli_epi16(hi16, 6), 8));
                const __m512i q_lanes = _mm512_and_si512(shifted, v_qmask);
                const __m512i vw = _mm512_add_epi8(
                    _mm512_sub_epi8(q_lanes, v_two),
                    _mm512_and_si512(_mm512_srli_epi16(q_lanes, 1), v_one));
                const __m512i expanded = _mm512_maskz_expand_epi8(mask1, vw);
                _mm512_store_si512(reinterpret_cast<__m512i*>(w_word1), expanded);
                nz_idx1 += static_cast<std::size_t>(pop1);
            } else
#endif
            {
                uint64_t m_work1 = mask1;
                while (m_work1 != 0ULL) {
                    const int p = std::popcount(m_work1);
                    if ((nz_idx1 & 3u) == 0u && (nz_idx1 >> 2u) < q_avail1 && p >= 4) {
                        const uint8_t qb = q_ptr1[nz_idx1 >> 2u];
                        nz_idx1 += 4u;
                        int16_t w_grp[4]{0, 0, 0, 0};
                        canon::unpack_quad4_weights(qb, w_grp);
                        for (std::size_t k = 0u; k < 4u; ++k) {
                            const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work1));
                            m_work1 &= (m_work1 - 1ULL);
                            w_word1[bit_pos] = static_cast<int8_t>(w_grp[k]);
                        }
                    } else {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work1));
                        m_work1 &= (m_work1 - 1ULL);
                        w_word1[bit_pos] = static_cast<int8_t>(canon::quad_to_weight(
                            canon::unpack_quad_at(q_ptr1, q_avail1, nz_idx1++)));
                    }
                }
            }
        }

        while (union_mask != 0ULL) {
            const int n_valid = std::min(std::popcount(union_mask), 4);
            std::size_t cols_grp[4]{0u, 0u, 0u, 0u};
            int16_t w0_grp[4]{0, 0, 0, 0};
            int16_t w1_grp[4]{0, 0, 0, 0};

            for (int m = 0; m < n_valid; ++m) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(union_mask));
                union_mask &= (union_mask - 1ULL);
                cols_grp[m] = col_base + static_cast<std::size_t>(bit_pos);
                w0_grp[m] = static_cast<int16_t>(w_word0[bit_pos]);
                w1_grp[m] = static_cast<int16_t>(w_word1[bit_pos]);
            }
            for (int m = n_valid; m < 4; ++m) {
                cols_grp[m] = cols_grp[0];
                w0_grp[m] = 0;
                w1_grp[m] = 0;
            }

            eval_col_quad_avx512(
                x_t, cols_grp,
                make_weight_quad_u32(w0_grp[0], w0_grp[1], w0_grp[2], w0_grp[3]),
                vacc32_0);
            eval_col_quad_avx512(
                x_t, cols_grp,
                make_weight_quad_u32(w1_grp[0], w1_grp[1], w1_grp[2], w1_grp[3]),
                vacc32_1);
        }
    }

    const int32_t k_sum0 = (lr0 < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr0]
        : 0;
    const int32_t k_sum1 = (lr1 < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr1]
        : 0;
    const __m512i v_corr0 = _mm512_set1_epi32(canon::kirchhoff_bias_corr(k_sum0));
    const __m512i v_corr1 = _mm512_set1_epi32(canon::kirchhoff_bias_corr(k_sum1));

    for (std::size_t m = 0u; m < 4u; ++m) {
        vacc32_0[m] = _mm512_sub_epi32(vacc32_0[m], v_corr0);
        vacc32_1[m] = _mm512_sub_epi32(vacc32_1[m], v_corr1);
    }

    for (int lane = 0; lane < 4; ++lane) {
        const __m128i g0_0 = _mm512_extracti32x4_epi32(vacc32_0[0], lane);
        const __m128i g0_1 = _mm512_extracti32x4_epi32(vacc32_0[1], lane);
        const __m128i g0_2 = _mm512_extracti32x4_epi32(vacc32_0[2], lane);
        const __m128i g0_3 = _mm512_extracti32x4_epi32(vacc32_0[3], lane);

        int32_t* dst0 = dst_row0_64 + static_cast<std::size_t>(lane) * 16u;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 0u), g0_0);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 4u), g0_1);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 8u), g0_2);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst0 + 12u), g0_3);

        const __m128i g1_0 = _mm512_extracti32x4_epi32(vacc32_1[0], lane);
        const __m128i g1_1 = _mm512_extracti32x4_epi32(vacc32_1[1], lane);
        const __m128i g1_2 = _mm512_extracti32x4_epi32(vacc32_1[2], lane);
        const __m128i g1_3 = _mm512_extracti32x4_epi32(vacc32_1[3], lane);

        int32_t* dst1 = dst_row1_64 + static_cast<std::size_t>(lane) * 16u;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 0u), g1_0);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 4u), g1_1);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 8u), g1_2);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst1 + 12u), g1_3);
    }
}
// ============================================================================
// ============================================================================
// SECTION 3.2b: BRANCHLESS ZERO-BIAS SIMD KERNEL - TILE DISPATCH & 16X16 L1D FLUSH
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - L1d-resident tile dispatch (kBatchTile = 64) delegating full 64-lane
//     rows to AVX-512 / AVX2 row evaluators and partial slices to scalar paths.
//   - 16x16 register-blocked transpose flush into y_batch with full 64-byte
//     cache-line writes and zero-LUT canon:: delegation.
// ============================================================================

namespace zvd::accel120::detail {

inline void eval_tile_transposed_slice(const ZvdLgz4Matrix& mat,
                                       const ZvdLgz4Tile& tile,
                                       const uint8_t* x_t,
                                       std::size_t b_begin,
                                       std::size_t lane_count,
                                       int32_t* y_batch) noexcept {
    static_assert(kBatchTile == kQuantum64, "kBatchTile must equal kQuantum64");

    const std::size_t cols = mat.cols;
    const std::size_t rows = mat.rows;
    const std::size_t words_per_row = (cols + kResonanceMask63) >> 6u;

    if (tile.row_count > kBatchTile) {
        for (std::size_t lr = 0u; lr < tile.row_count; ++lr) {
            const std::size_t global_r = tile.row_begin + lr;
            const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
            const std::size_t q_start = tile.row_quad_offsets[lr];
            const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
            if (q_start == q_end) continue;
            const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
            const std::size_t q_avail = q_end - q_start;

            std::size_t nz_idx = 0u;
            for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                uint64_t mask = mask_row[w_idx];
                const std::size_t col_base = w_idx << 6u;
                while (mask != 0ULL) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    mask &= (mask - 1ULL);
                    const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                    const uint8_t q_code = canon::unpack_quad_at(q_ptr, q_avail, nz_idx++);
                    if (col >= cols) continue;
                    const int32_t w32 = static_cast<int32_t>(canon::quad_to_weight(q_code));
                    const uint8_t* x_col = x_t + col * kBatchTile;
                    for (std::size_t k = 0u; k < lane_count; ++k) {
                        y_batch[(b_begin + k) * rows + global_r] +=
                            w32 * (static_cast<int32_t>(x_col[k]) - 128);
                    }
                }
            }
        }
        return;
    }

    alignas(64) int32_t y_tile[kBatchTile][kBatchTile]{};

    std::size_t lr = 0u;
#if defined(__AVX512BW__) && defined(__AVX512F__)
    if (lane_count == kBatchTile) {
        for (; lr + 1u < tile.row_count; lr += 2u) {
            const bool z0 = (tile.row_quad_offsets[lr] == tile.row_quad_offsets[lr + 1u]);
            const bool z1 = (tile.row_quad_offsets[lr + 1u] == tile.row_quad_offsets[lr + 2u]);
            if (z0 && z1) continue;
            if (z0) eval_row_avx512_4x(mat, tile, lr + 1u, words_per_row, x_t, y_tile[lr + 1u]);
            else if (z1) eval_row_avx512_4x(mat, tile, lr, words_per_row, x_t, y_tile[lr]);
            else eval_2rows_avx512_4x(mat, tile, lr, words_per_row, x_t, y_tile[lr], y_tile[lr + 1u]);
        }
        if (lr < tile.row_count && tile.row_quad_offsets[lr] != tile.row_quad_offsets[lr + 1u]) {
            eval_row_avx512_4x(mat, tile, lr, words_per_row, x_t, y_tile[lr]);
        }
        lr = tile.row_count;
    }
#elif defined(__AVX2__)
    if (lane_count == kBatchTile && tile.row_quad_offsets.size() > tile.row_count) {
        for (; lr < tile.row_count; ++lr) {
            if (tile.row_quad_offsets[lr] == tile.row_quad_offsets[lr + 1u]) {
                continue;
            }
            eval_row_avx2_64(mat, tile, lr, words_per_row, x_t, y_tile[lr]);
        }
    }
#endif

    for (; lr < tile.row_count; ++lr) {
        const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
        const std::size_t q_start = tile.row_quad_offsets[lr];
        const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
        if (q_start == q_end) continue;

        const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
        const std::size_t q_avail = q_end - q_start;
        std::size_t nz_idx = 0u;

        alignas(64) int32_t row_acc32[kBatchTile]{};
        for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
            uint64_t mask = mask_row[w_idx];
            const std::size_t col_base = w_idx << 6u;
            while (mask != 0ULL) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                const uint8_t q_code = canon::unpack_quad_at(q_ptr, q_avail, nz_idx++);
                if (col >= cols) continue;

                const int32_t w32 = static_cast<int32_t>(canon::quad_to_weight(q_code));
                const uint8_t* x_col = x_t + col * kBatchTile;
                for (std::size_t k = 0u; k < lane_count; ++k) {
                    row_acc32[k] += w32 * (static_cast<int32_t>(x_col[k]) - 128);
                }
            }
        }
        for (std::size_t k = 0u; k < lane_count; ++k) {
            y_tile[lr][k] = row_acc32[k];
        }
    }

#if defined(__AVX512BW__) && defined(__AVX512F__)
    if (lane_count == kBatchTile && tile.row_count == kBatchTile) {
        const __m512i idx_01 = _mm512_setr_epi32(
            0,  1,  2,  3,  16, 17, 18, 19,  4,  5,  6,  7,  20, 21, 22, 23);
        const __m512i idx_23 = _mm512_setr_epi32(
            8,  9, 10, 11,  24, 25, 26, 27, 12, 13, 14, 15,  28, 29, 30, 31);
        const __m512i idx_lo8 = _mm512_setr_epi32(
            0,  1,  2,  3,  4,  5,  6,  7,  16, 17, 18, 19, 20, 21, 22, 23);
        const __m512i idx_hi8 = _mm512_setr_epi32(
            8,  9, 10, 11, 12, 13, 14, 15, 24, 25, 26, 27, 28, 29, 30, 31);

        for (std::size_t rb = 0u; rb < kBatchTile; rb += kBatchQuarter) {
            for (std::size_t cb = 0u; cb < kBatchTile; cb += kBatchQuarter) {
                __m512i u[16];
                for (std::size_t p = 0u; p < 8u; ++p) {
                    const __m512i r0 = _mm512_load_si512(
                        reinterpret_cast<const void*>(y_tile[rb + 2u * p + 0u] + cb));
                    const __m512i r1 = _mm512_load_si512(
                        reinterpret_cast<const void*>(y_tile[rb + 2u * p + 1u] + cb));
                    u[2u * p + 0u] = _mm512_unpacklo_epi32(r0, r1);
                    u[2u * p + 1u] = _mm512_unpackhi_epi32(r0, r1);
                }

                __m512i u64[16];
                for (std::size_t q = 0u; q < 4u; ++q) {
                    const __m512i a0 = u[4u * q + 0u];
                    const __m512i a1 = u[4u * q + 1u];
                    const __m512i a2 = u[4u * q + 2u];
                    const __m512i a3 = u[4u * q + 3u];

                    u64[4u * q + 0u] = _mm512_unpacklo_epi64(a0, a2);
                    u64[4u * q + 1u] = _mm512_unpackhi_epi64(a0, a2);
                    u64[4u * q + 2u] = _mm512_unpacklo_epi64(a1, a3);
                    u64[4u * q + 3u] = _mm512_unpackhi_epi64(a1, a3);
                }

                for (std::size_t g = 0u; g < 4u; ++g) {
                    const __m512i p_01 = _mm512_permutex2var_epi32(u64[g], idx_01, u64[g + 4u]);
                    const __m512i q_01 = _mm512_permutex2var_epi32(u64[g + 8u], idx_01, u64[g + 12u]);
                    const __m512i p_23 = _mm512_permutex2var_epi32(u64[g], idx_23, u64[g + 4u]);
                    const __m512i q_23 = _mm512_permutex2var_epi32(u64[g + 8u], idx_23, u64[g + 12u]);

                    const __m512i cols_out[4]{
                        _mm512_permutex2var_epi32(p_01, idx_lo8, q_01),
                        _mm512_permutex2var_epi32(p_01, idx_hi8, q_01),
                        _mm512_permutex2var_epi32(p_23, idx_lo8, q_23),
                        _mm512_permutex2var_epi32(p_23, idx_hi8, q_23),
                    };

                    const std::size_t col_bases[4]{g, g + 4u, g + 8u, g + 12u};
                    for (std::size_t c_i = 0u; c_i < 4u; ++c_i) {
                        int32_t* dst = y_batch + (b_begin + cb + col_bases[c_i]) * rows + tile.row_begin + rb;
                        const __m512i cur = _mm512_loadu_si512(reinterpret_cast<const void*>(dst));
                        _mm512_storeu_si512(reinterpret_cast<void*>(dst), _mm512_add_epi32(cur, cols_out[c_i]));
                    }
                }
            }
        }
        return;
    }
#endif

    for (std::size_t r = 0u; r < tile.row_count; ++r) {
        const std::size_t global_r = tile.row_begin + r;
        for (std::size_t k = 0u; k < lane_count; ++k) {
            y_batch[(b_begin + k) * rows + global_r] += y_tile[r][k];
        }
    }
}

} // namespace zvd::accel120::detail

// === END OF SECTION 3.2b ===
// ============================================================================
// SECTION 4.1a.1x: B=1 GEMV KERNEL - LGZ-4 ZERO-MUL BUCKET EVALUATOR
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd::accel120::detail {

#if defined(__AVX2__)
ZVD_ALWAYS_INLINE int32_t hsum_epi32_b1_avx2(__m256i v) noexcept {
    const __m128i lo = _mm256_castsi256_si128(v);
    const __m128i hi = _mm256_extracti128_si256(v, 1);
    const __m128i sum128 = _mm_add_epi32(lo, hi);
    const __m128i shuf1 = _mm_shuffle_epi32(sum128, _MM_SHUFFLE(1, 0, 3, 2));
    const __m128i sum64 = _mm_add_epi32(sum128, shuf1);
    const __m128i shuf2 = _mm_shuffle_epi32(sum64, _MM_SHUFFLE(2, 3, 0, 1));
    const __m128i sum32 = _mm_add_epi32(sum64, shuf2);
    return _mm_cvtsi128_si32(sum32);
}
#endif

ZVD_ALWAYS_INLINE int32_t eval_row_b1_lgz4_buckets_zero_mul(const ZvdLgz4Matrix& mat,
                                                            const ZvdLgz4Tile& tile,
                                                            std::size_t lr,
                                                            std::size_t words_per_row,
                                                            const int8_t* x_batch) noexcept {
    const std::size_t q_start = tile.row_quad_offsets[lr];
    const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
    if (q_start == q_end) {
        return 0;
    }

    const std::size_t cols = mat.cols;
    const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
    const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
    const std::size_t q_avail = q_end - q_start;

    std::size_t nz_idx = 0u;
    int32_t s_a[4]{0, 0, 0, 0};
    int32_t s_b[4]{0, 0, 0, 0};
    int32_t vec_acc32 = 0;

#if defined(__AVX2__)
    const __m256i bias128 = _mm256_set1_epi8(static_cast<char>(0x80u));
    const __m256i ones16 = _mm256_set1_epi16(1);
#endif

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        const std::size_t col_base = w_idx << 6u;
        if (col_base >= cols) {
            break;
        }
        uint64_t mask = mask_row[w_idx];
        const std::size_t rem_cols = cols - col_base;
        const bool is_full_quantum = (rem_cols >= kQuantum64);
        if (!is_full_quantum) {
            mask &= ((1ULL << rem_cols) - 1ULL);
        }

        if (mask == 0ULL) {
            continue;
        }

#if defined(__AVX2__)
        if (is_full_quantum && std::popcount(mask) >= 16) {
            alignas(32) int8_t w64[64]{};
            int32_t sum_w_quantum = 0;
            uint64_t m_work = mask;

            while (m_work != 0ULL) {
                const int pop = std::popcount(m_work);
                if ((nz_idx & 3u) == 0u && (nz_idx >> 2u) < q_avail && pop >= 4) {
                    const uint8_t qb = q_ptr[nz_idx >> 2u];
                    nz_idx += 4u;
                    int16_t w_grp[4]{0, 0, 0, 0};
                    canon::unpack_quad4_weights(qb, w_grp);

                    for (std::size_t k = 0u; k < 4u; ++k) {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work));
                        m_work &= (m_work - 1ULL);
                        w64[bit_pos] = static_cast<int8_t>(w_grp[k]);
                        sum_w_quantum += static_cast<int32_t>(w_grp[k]);
                    }
                } else {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_work));
                    m_work &= (m_work - 1ULL);
                    const uint8_t q_code = canon::unpack_quad_at(q_ptr, q_avail, nz_idx++);
                    const int16_t w_val = canon::quad_to_weight(q_code);
                    w64[bit_pos] = static_cast<int8_t>(w_val);
                    sum_w_quantum += static_cast<int32_t>(w_val);
                }
            }

            const __m256i x_lo = _mm256_xor_si256(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_batch + col_base)),
                bias128);
            const __m256i x_hi = _mm256_xor_si256(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_batch + col_base + 32u)),
                bias128);
            const __m256i w_lo = _mm256_load_si256(reinterpret_cast<const __m256i*>(w64));
            const __m256i w_hi = _mm256_load_si256(reinterpret_cast<const __m256i*>(w64 + 32u));

            const __m256i prod_lo = _mm256_maddubs_epi16(x_lo, w_lo);
            const __m256i prod_hi = _mm256_maddubs_epi16(x_hi, w_hi);
            const __m256i acc_lo = _mm256_madd_epi16(prod_lo, ones16);
            const __m256i acc_hi = _mm256_madd_epi16(prod_hi, ones16);

            const int32_t q_sum = hsum_epi32_b1_avx2(_mm256_add_epi32(acc_lo, acc_hi));
            vec_acc32 += q_sum - (128 * sum_w_quantum);
            continue;
        }
#endif

        while (mask != 0ULL) {
            if ((nz_idx & 3u) == 0u && (nz_idx >> 2u) < q_avail &&
                std::popcount(mask) >= 4) {
                const uint8_t qb = q_ptr[nz_idx >> 2u];
                nz_idx += 4u;

                const unsigned b0 = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const unsigned b1 = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const unsigned b2 = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const unsigned b3 = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);

                s_a[static_cast<std::size_t>((qb >> 0u) & 0x03u)] +=
                    static_cast<int32_t>(x_batch[col_base + b0]);
                s_a[static_cast<std::size_t>((qb >> 2u) & 0x03u)] +=
                    static_cast<int32_t>(x_batch[col_base + b1]);
                s_b[static_cast<std::size_t>((qb >> 4u) & 0x03u)] +=
                    static_cast<int32_t>(x_batch[col_base + b2]);
                s_b[static_cast<std::size_t>((qb >> 6u) & 0x03u)] +=
                    static_cast<int32_t>(x_batch[col_base + b3]);
            } else {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const uint8_t q_code = canon::unpack_quad_at(q_ptr, q_avail, nz_idx++);
                s_a[static_cast<std::size_t>(q_code & 0x03u)] +=
                    static_cast<int32_t>(x_batch[col_base + bit_pos]);
            }
        }
    }

    const int32_t s0 = s_a[0] + s_b[0];
    const int32_t s1 = s_a[1] + s_b[1];
    const int32_t s2 = s_a[2] + s_b[2];
    const int32_t s3 = s_a[3] + s_b[3];
    const int32_t bucket_sum = (s2 - s1) + ((s3 - s0) * 2);
    return vec_acc32 + bucket_sum;
}

} // namespace zvd::accel120::detail

// === END OF SECTION 4.1a.1x ===
// ============================================================================
// SECTION 4.1a.1y: B=1 GEMV KERNEL - 4-ROW PARALLEL LGZ-4 EVALUATOR
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd::accel120::detail {

ZVD_ALWAYS_INLINE void eval_4rows_b1_lgz4(const ZvdLgz4Matrix& mat,
                                          const ZvdLgz4Tile& tile,
                                          std::size_t lr,
                                          std::size_t words_per_row,
                                          const int8_t* x_batch,
                                          int32_t* y_batch) noexcept {
    const std::size_t cols = mat.cols;

    // Warm L1d cache for x_batch across the row span before evaluating 4 rows.
    for (std::size_t col = 0u; col < cols; col += 64u) {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_prefetch(x_batch + col, 0, 3);
#endif
    }

    for (std::size_t k = 0u; k < 4u; ++k) {
        const std::size_t r = lr + k;
        const std::size_t global_r = tile.row_begin + r;
        y_batch[global_r] = eval_row_b1_lgz4_buckets_zero_mul(
            mat, tile, r, words_per_row, x_batch);
    }
}

} // namespace zvd::accel120::detail

// === END OF SECTION 4.1a.1y ===
// ============================================================================
// SECTION 4.1a.1z: B=1 GEMV DRIVER - OPENMP TILE DISPATCH
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd::accel120::detail {

inline bool eval_lgz4_batch_one_gemv(const ZvdLgz4Matrix& mat,
                                     const int8_t* x_batch,
                                     int32_t* y_batch) noexcept {
    const std::size_t cols = mat.cols;
    const std::size_t rows = mat.rows;
    const std::size_t words_per_row = (cols + kResonanceMask63) >> 6u;
    const std::size_t num_row_tiles = mat.tiles.size();
    const bool use_omp = (num_row_tiles >= 2u) && ((rows * cols) >= 262144u);

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) if(use_omp)
#endif
    for (std::ptrdiff_t t_i = 0; t_i < static_cast<std::ptrdiff_t>(num_row_tiles); ++t_i) {
        const ZvdLgz4Tile& tile = mat.tiles[static_cast<std::size_t>(t_i)];
        std::size_t lr = 0u;
        for (; lr + 4u <= tile.row_count; lr += 4u) {
            eval_4rows_b1_lgz4(mat, tile, lr, words_per_row, x_batch, y_batch);
        }
        for (; lr < tile.row_count; ++lr) {
            y_batch[tile.row_begin + lr] = eval_row_b1_lgz4_buckets_zero_mul(
                mat, tile, lr, words_per_row, x_batch);
        }
    }

    return true;
}

} // namespace zvd::accel120::detail

// === END OF SECTION 4.1a.1z ===
// ============================================================================
// SECTION 4.1a.2: BATCH DRIVER - GUARD CHECKS, DISPATCH & SMALL BATCH GEMV
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd::accel120::detail {

inline bool eval_lgz4_batch_small_or_gemv(const ZvdLgz4Matrix& mat,
                                          const int8_t* x_batch,
                                          std::size_t batch_size,
                                          int32_t* y_batch,
                                          bool& handled) noexcept {
    handled = false;

    const std::size_t cols = mat.cols;
    const std::size_t rows = mat.rows;
    const std::size_t words_per_row = (cols + kResonanceMask63) >> 6u;
    const std::size_t num_row_tiles = mat.tiles.size();

    if (batch_size == 1u) {
        eval_lgz4_batch_one_gemv(mat, x_batch, y_batch);
        handled = true;
        return true;
    }

    // Small-batch GEMV without transpose or OpenMP barrier overhead (2 <= batch_size < 16).
    if (batch_size < kBatchQuarter) {
        std::memset(y_batch, 0, batch_size * rows * sizeof(int32_t));
        for (std::size_t t_idx = 0u; t_idx < num_row_tiles; ++t_idx) {
            const ZvdLgz4Tile& tile = mat.tiles[t_idx];
            for (std::size_t lr = 0u; lr < tile.row_count; ++lr) {
                const std::size_t global_r = tile.row_begin + lr;
                const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
                const std::size_t q_start = tile.row_quad_offsets[lr];
                const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
                if (q_start == q_end) continue;

                const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
                const std::size_t q_avail = q_end - q_start;

                int32_t acc[kBatchQuarter]{};
                std::size_t nz_idx = 0u;

                for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                    const std::size_t col_base = w_idx << 6u;
                    if (col_base >= cols) {
                        break;
                    }
                    uint64_t mask = mask_row[w_idx];
                    const std::size_t rem_cols = cols - col_base;
                    if (rem_cols < kQuantum64) {
                        mask &= ((1ULL << rem_cols) - 1ULL);
                    }

                    while (mask != 0ULL) {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                        mask &= (mask - 1ULL);
                        const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                        const uint8_t q_code = canon::unpack_quad_at(q_ptr, q_avail, nz_idx++);
                        const int32_t w32 = static_cast<int32_t>(canon::quad_to_weight(q_code));

                        for (std::size_t b = 0u; b < batch_size; ++b) {
                            acc[b] += w32 * static_cast<int32_t>(x_batch[b * cols + col]);
                        }
                    }
                }

                for (std::size_t b = 0u; b < batch_size; ++b) {
                    y_batch[b * rows + global_r] = acc[b];
                }
            }
        }
        handled = true;
        return true;
    }

    return true;
}

} // namespace zvd::accel120::detail

// === END OF SECTION 4.1a.2 ===
// ============================================================================
// SECTION 4.1b: BATCH DRIVER - ZERO-MALLOC TLS, PARALLEL TRANSPOSE & OPENMP
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - Zero-malloc 64-byte aligned TLS buffer (with 512 KiB stack fast-path).
//   - Smart OpenMP threshold (rows * cols * batch_size >= 131072u) with unified
//     ptrdiff_t collapse(2) dispatch over transposed LGZ-4 tiles.
// ============================================================================

namespace zvd::accel120 {

inline bool eval_lgz4_batch(const ZvdLgz4Matrix& mat,
                            const int8_t* x_batch,
                            std::size_t batch_size,
                            int32_t* y_batch) noexcept {
    try {
        if (batch_size == 0u || mat.rows == 0u || mat.cols == 0u) {
            return true;
        }
        if (!x_batch || !y_batch || mat.tiles.empty()) {
            return false;
        }

        bool handled = false;
        if (!detail::eval_lgz4_batch_small_or_gemv(
                mat, x_batch, batch_size, y_batch, handled)) {
            return false;
        }
        if (handled) {
            return true;
        }

        const std::size_t cols = mat.cols;
        const std::size_t rows = mat.rows;
        const std::size_t num_row_tiles = mat.tiles.size();

        // Kept for safety with `+=` accumulation inside eval_tile_transposed_slice.
        std::memset(y_batch, 0, batch_size * rows * sizeof(int32_t));

        const std::size_t num_batch_tiles = (batch_size + kBatchTile - 1u) / kBatchTile;
        const std::size_t total_xt_bytes = num_batch_tiles * cols * kBatchTile;

        constexpr std::size_t kStackCapBytes = 524288u; // 512 KiB = 8192 * 64B
        alignas(64) uint8_t x_t_stack[kStackCapBytes];
        static thread_local std::vector<uint8_t> x_t_tls_raw;
        uint8_t* x_t_all = x_t_stack;
        if (total_xt_bytes > kStackCapBytes) {
            const std::size_t needed = total_xt_bytes + 64u;
            if (x_t_tls_raw.size() < needed) {
                x_t_tls_raw.resize(needed);
            }
            const std::uintptr_t raw_addr = reinterpret_cast<std::uintptr_t>(x_t_tls_raw.data());
            const std::uintptr_t aligned_addr = (raw_addr + 63u) & ~static_cast<std::uintptr_t>(63u);
            x_t_all = reinterpret_cast<uint8_t*>(aligned_addr);
        }

        const bool use_omp = (rows * cols * batch_size) >= 131072u;

        if (num_batch_tiles == 1u) {
            const std::size_t lane_count = std::min<std::size_t>(batch_size, kBatchTile);
            detail::transpose_batch_slice_u8_vnni(x_batch, 0u, lane_count, cols, x_t_all);

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) if(use_omp)
#endif
            for (std::ptrdiff_t t_i = 0;
                 t_i < static_cast<std::ptrdiff_t>(num_row_tiles);
                 ++t_i) {
                const std::size_t t_idx = static_cast<std::size_t>(t_i);
                detail::eval_tile_transposed_slice(
                    mat,
                    mat.tiles[t_idx],
                    x_t_all,
                    0u,
                    lane_count,
                    y_batch);
            }
            return true;
        }

#if defined(_OPENMP)
#pragma omp parallel if(use_omp)
#endif
        {
#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t b_tile_idx = 0;
                 b_tile_idx < static_cast<std::ptrdiff_t>(num_batch_tiles);
                 ++b_tile_idx) {
                const std::size_t bt = static_cast<std::size_t>(b_tile_idx);
                const std::size_t b_begin = bt * kBatchTile;
                const std::size_t b_end = std::min<std::size_t>(batch_size, b_begin + kBatchTile);
                const std::size_t lane_count = b_end - b_begin;
                uint8_t* x_t_slice = x_t_all + bt * cols * kBatchTile;

                detail::transpose_batch_slice_u8_vnni(
                    x_batch, b_begin, lane_count, cols, x_t_slice);
            }

#if defined(_OPENMP)
#pragma omp for collapse(2) schedule(static)
#endif
            for (std::ptrdiff_t b_tile_idx = 0;
                 b_tile_idx < static_cast<std::ptrdiff_t>(num_batch_tiles);
                 ++b_tile_idx) {
                for (std::ptrdiff_t t_i = 0;
                     t_i < static_cast<std::ptrdiff_t>(num_row_tiles);
                     ++t_i) {
                    const std::size_t bt = static_cast<std::size_t>(b_tile_idx);
                    const std::size_t t_idx = static_cast<std::size_t>(t_i);
                    const std::size_t b_begin = bt * kBatchTile;
                    const std::size_t b_end = std::min<std::size_t>(batch_size, b_begin + kBatchTile);
                    const std::size_t lane_count = b_end - b_begin;
                    const uint8_t* x_t_slice = x_t_all + bt * cols * kBatchTile;

                    detail::eval_tile_transposed_slice(
                        mat,
                        mat.tiles[t_idx],
                        x_t_slice,
                        b_begin,
                        lane_count,
                        y_batch);
                }
            }
        }

        return true;
    } catch (...) {
        return false;
    }
}

} // namespace zvd::accel120

// === END OF SECTION 4.1b ===
// ============================================================================
// SECTION 4.2: BENCHMARK ENTRYPOINT, GOLDEN REFERENCE VERIFIER & NAMESPACE ALIASES
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodyuk. All rights reserved.
//
// Methodology (Vladimir Zavodiuk):
//   - Thread-safe cached LGZ-4 matrix snapshot (std::shared_ptr<const ZvdLgz4Matrix>)
//     preventing use-after-rebuild races during concurrent benchmark calls.
//   - Independent int64_t scalar golden reference verifier for bit-exact
//     audit of AVX-512 / AVX2 / scalar batch outputs.
//   - Compatibility aliases in zvd::short_bench and global namespace.
// ============================================================================

namespace zvd::accel120 {

// Independent golden reference verifier (Vladimir Zavodiuk):
// Checks Y[b, r] == sum_c(W[r, c] * X[b, c]) in int64_t for every element.
inline bool verify_lgz4_batch_exact(const int8_t* weights,
                                    const int8_t* x_batch,
                                    const int32_t* y_batch,
                                    std::size_t batch_size,
                                    std::size_t cols,
                                    std::size_t rows) noexcept {
    if (batch_size == 0u || rows == 0u || cols == 0u) {
        return true;
    }
    if (!weights || !x_batch || !y_batch) {
        return false;
    }

    for (std::size_t b = 0u; b < batch_size; ++b) {
        const int8_t* x_row = x_batch + b * cols;
        const int32_t* y_row = y_batch + b * rows;
        for (std::size_t r = 0u; r < rows; ++r) {
            const int8_t* w_row = weights + r * cols;
            int64_t ref_acc = 0;
            for (std::size_t c = 0u; c < cols; ++c) {
                ref_acc += static_cast<int64_t>(w_row[c]) *
                           static_cast<int64_t>(x_row[c]);
            }
            if (static_cast<int64_t>(y_row[r]) != ref_acc) {
                return false;
            }
        }
    }
    return true;
}

namespace detail {

struct Lgz4CacheEntry {
    std::shared_ptr<const ZvdLgz4Matrix> mat;
    std::vector<int8_t> weights;
};

inline std::mutex& accel_cache_mutex() noexcept {
    static std::mutex mtx;
    return mtx;
}

inline Lgz4CacheEntry& accel_cache_entry() noexcept {
    static Lgz4CacheEntry entry;
    return entry;
}

inline bool ensure_cached_lgz4(std::size_t rows,
                               std::size_t cols,
                               Lgz4CacheEntry& out_snapshot) noexcept {
    try {
        std::lock_guard<std::mutex> lock(accel_cache_mutex());
        Lgz4CacheEntry& entry = accel_cache_entry();

        if (!entry.mat || entry.mat->rows != rows || entry.mat->cols != cols) {
            if (cols != 0u && rows > (static_cast<std::size_t>(-1) / cols)) {
                return false;
            }

            std::vector<int8_t> weights(rows * cols, int8_t{0});
            static constexpr int8_t kNonZero[4]{
                static_cast<int8_t>(-2),
                static_cast<int8_t>(-1),
                static_cast<int8_t>(1),
                static_cast<int8_t>(2)};
            uint64_t rng = 0x4F6D656761313230ULL;
            for (std::size_t i = 0u; i < weights.size(); ++i) {
                rng ^= rng << 13;
                rng ^= rng >> 7;
                rng ^= rng << 17;
                const unsigned bucket = static_cast<unsigned>(rng % 10u);
                weights[i] = (bucket < 6u)
                    ? int8_t{0}
                    : kNonZero[static_cast<std::size_t>((rng >> 8) & 3u)];
            }

            auto built = std::make_shared<ZvdLgz4Matrix>();
            if (!pack_matrix_lgz4(weights.data(), rows, cols, *built)) {
                return false;
            }

            entry.mat = std::move(built);
            entry.weights = std::move(weights);
        }

        out_snapshot = entry;
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace detail

inline bool zvd_accel_120d_eval_batch(
    const int8_t* x_batch,
    std::size_t batch_size,
    std::size_t cols,
    std::size_t rows,
    int32_t* y_batch,
    double* out_ratio_vs_int8 = nullptr) noexcept {
    try {
        if (!x_batch || !y_batch || batch_size == 0u || cols == 0u || rows == 0u) {
            return false;
        }

        detail::Lgz4CacheEntry snap;
        if (!detail::ensure_cached_lgz4(rows, cols, snap) || !snap.mat) {
            return false;
        }

        if (out_ratio_vs_int8 != nullptr) {
            *out_ratio_vs_int8 = snap.mat->ratio_vs_int8;
        }

        return eval_lgz4_batch(*snap.mat, x_batch, batch_size, y_batch);
    } catch (...) {
        return false;
    }
}

inline bool zvd_accel_120d_verify_batch_exact(
    const int8_t* x_batch,
    const int32_t* y_batch,
    std::size_t batch_size,
    std::size_t cols,
    std::size_t rows) noexcept {
    try {
        if (!x_batch || !y_batch || batch_size == 0u || cols == 0u || rows == 0u) {
            return false;
        }

        detail::Lgz4CacheEntry snap;
        if (!detail::ensure_cached_lgz4(rows, cols, snap)) {
            return false;
        }

        return verify_lgz4_batch_exact(
            snap.weights.data(), x_batch, y_batch, batch_size, cols, rows);
    } catch (...) {
        return false;
    }
}

} // namespace zvd::accel120

namespace zvd::short_bench {
using zvd::accel120::zvd_accel_120d_eval_batch;
using zvd::accel120::zvd_accel_120d_verify_batch_exact;
} // namespace zvd::short_bench

inline bool zvd_accel_120d_eval_batch(
    const int8_t* x_batch,
    std::size_t batch_size,
    std::size_t cols,
    std::size_t rows,
    int32_t* y_batch,
    double* out_ratio_vs_int8 = nullptr) noexcept {
    return zvd::accel120::zvd_accel_120d_eval_batch(
        x_batch, batch_size, cols, rows, y_batch, out_ratio_vs_int8);
}

// === END OF SECTION 4.2 ===
