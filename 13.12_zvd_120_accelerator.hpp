#pragma once
// ============================================================================
// ZVD-120D UNIVERSAL QUADRANT ACCELERATOR (LGZ 3-4-5)
// File:      13.12_zvd_120_accelerator.hpp
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology:
//   - L1d-resident horizontal row tiling (64 rows) with exact non-zero bitmasks
//     and 4-to-1 LGZ-4 quadrant byte packing (4^4 = 256 states) over non-zero
//     pentary weights {-2, -1, +1, +2}.
//   - Honest memory accounting (total_packed_bytes includes masks, offsets, and
//     quadrant bytes) and explicit ASIL-D veto handling without std::terminate.
// ============================================================================

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include <immintrin.h>

#if defined(_OPENMP)
#include <omp.h>
#endif
// ============================================================================
// SECTION 1: CANONICAL CONSTANTS & LGZ-4 QUADRANT PACKING (4^4 = 256)
// ============================================================================
namespace zvd::accel120 {

inline constexpr uint8_t kPentaryZeroTriplet = 62u;  // 0x3E: neutral triplet (0, 0, 0)
inline constexpr uint8_t kPentaryVetoCode    = 125u; // >= 125 triggers ASIL-D veto
inline constexpr std::size_t kTileRows       = 64u;  // L1d-friendly horizontal row tile

// Maps non-zero pentary weights {-2, -1, +1, +2} into 2-bit quadrant codes {0, 1, 2, 3}.
// Returns true for valid pentary weights {-2, -1, 0, 1, 2}; false triggers ASIL-D veto.
inline bool encode_nonzero_quad_code(int8_t w, uint8_t& out_q2, bool& out_is_nz) noexcept {
    out_is_nz = false;
    out_q2 = 0u;
    switch (w) {
        case -2:
            out_is_nz = true;
            out_q2 = 0u;
            return true;
        case -1:
            out_is_nz = true;
            out_q2 = 1u;
            return true;
        case 0:
            out_is_nz = false;
            out_q2 = 0u;
            return true;
        case 1:
            out_is_nz = true;
            out_q2 = 2u;
            return true;
        case 2:
            out_is_nz = true;
            out_q2 = 3u;
            return true;
        default:
            return false;
    }
}

// Packs up to 4 non-zero 2-bit codes (q0..q3 in 0..3) into a single byte (4^4 = 256).
inline uint8_t pack_quadrant_byte(const uint8_t q[4], std::size_t count) noexcept {
    uint8_t b = 0u;
    const std::size_t n = (count < 4u) ? count : 4u;
    for (std::size_t k = 0u; k < n; ++k) {
        b = static_cast<uint8_t>(b | static_cast<uint8_t>((q[k] & 0x03u) << (k * 2u)));
    }
    return b;
}

} // namespace zvd::accel120
// ============================================================================
// SECTION 2.1: L1D-TILED MATRIX STRUCTURES & ZERO-LUT PACKERS (INT8 & KIRCHHOFF)
// ============================================================================
#include <bit>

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

inline constexpr unsigned base5_digit_to_quad(unsigned d) noexcept {
    return d - ((d + 1u) >> 2);
}

inline constexpr int32_t quad_to_signed_weight_i32(unsigned q) noexcept {
    const unsigned q2 = q & 0x03u;
    return static_cast<int32_t>(q2) - 2 + static_cast<int32_t>(q2 >> 1);
}

inline bool encode_nonzero_quad_code_zero_lut(int8_t w,
                                              uint8_t& out_q2,
                                              bool& out_is_nz) noexcept {
    if (w < -2 || w > 2) {
        out_q2 = 0u;
        out_is_nz = false;
        return false;
    }
    const unsigned d = static_cast<unsigned>(static_cast<int>(w) + 2);
    out_is_nz = (d != 2u);
    out_q2 = out_is_nz ? static_cast<uint8_t>(base5_digit_to_quad(d) & 0x03u) : 0u;
    return true;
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

// ASIL-D integrity check: verifies nz_masks popcount matches quad_bytes count
// and recomputed Kirchhoff current sum matches row_kirchhoff_sums[lr].
inline bool verify_lgz4_kirchhoff(const ZvdLgz4Matrix& mat) noexcept {
    const std::size_t words_per_row = (mat.cols + 63u) / 64u;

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
            const std::size_t max_possible_nz = q_span * 4u;
            const std::size_t min_possible_nz = (q_span == 0u) ? 0u : ((q_span - 1u) * 4u + 1u);
            if (mask_nz < min_possible_nz || mask_nz > max_possible_nz) {
                return false;
            }

            int64_t sum_w = 0;
            for (std::size_t idx = 0u; idx < mask_nz; ++idx) {
                const uint8_t qb = tile.quad_bytes[q_start + (idx >> 2u)];
                const unsigned q = static_cast<unsigned>((qb >> ((idx & 3u) << 1u)) & 0x03u);
                sum_w += static_cast<int64_t>(detail::quad_to_signed_weight_i32(q));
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

        const std::size_t words_per_row = (cols + 63u) / 64u;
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
                    if (!detail::encode_nonzero_quad_code_zero_lut(row_ptr[c], q2, is_nz)) {
                        return false;
                    }
                    if (is_nz) {
                        const std::size_t w_idx = c / 64u;
                        const unsigned b_idx = static_cast<unsigned>(c % 64u);
                        mask_row[w_idx] |= (1ULL << b_idx);

                        q_acc |= (static_cast<uint64_t>(q2) << q_bits);
                        q_bits += 2u;
                        detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                        k_sum += static_cast<int64_t>(detail::quad_to_signed_weight_i32(q2));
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
// SECTION 2.2: ZERO-LUT BASE-5 & MONOLITH-334 PACKERS (AVX-512 62-FILTER)
// ============================================================================
#include <atomic>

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

        const std::size_t words_per_row = (cols + 63u) >> 6u;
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
                const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kPentaryZeroTriplet));
                const __m512i v_mask_ff = _mm512_set1_epi16(0x00FF);
                const __m512i v_mul_205 = _mm512_set1_epi16(205);
                const __m512i v_mul_5 = _mm512_set1_epi16(5);

                for (; b_idx + 64u <= needed_bytes_per_row && c + 192u <= cols;
                     b_idx += 64u, c += 192u) {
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
                                const unsigned bit_idx = static_cast<unsigned>(col & 63u);
                                mask_row[w_idx] |= (1ULL << bit_idx);

                                const unsigned q_val = detail::base5_digit_to_quad(d) & 0x03u;
                                q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                                q_bits += 2u;
                                detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                                k_sum += static_cast<int64_t>(
                                    detail::quad_to_signed_weight_i32(q_val));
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
                    if (code == kPentaryZeroTriplet) {
                        c += 3u;
                        continue;
                    }

                    const unsigned ucode = static_cast<unsigned>(code);
                    const unsigned q1 = (ucode * 205u) >> 10;
                    const unsigned r0 = ucode - ((q1 << 2) + q1);
                    const unsigned q2 = (q1 * 205u) >> 10;
                    const unsigned r1 = q1 - ((q2 << 2) + q2);
                    const unsigned r2 = q2;

                    const unsigned digits[3]{r2, r1, r0};

                    for (std::size_t k = 0u; k < 3u && c < cols; ++k, ++c) {
                        const unsigned d = digits[k];
                        if (d != 2u) {
                            const std::size_t w_idx = c >> 6u;
                            const unsigned bit_idx = static_cast<unsigned>(c & 63u);
                            mask_row[w_idx] |= (1ULL << bit_idx);

                            const unsigned q_val = detail::base5_digit_to_quad(d) & 0x03u;
                            q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                            q_bits += 2u;
                            detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                            k_sum += static_cast<int64_t>(
                                detail::quad_to_signed_weight_i32(q_val));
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
        constexpr std::size_t kWordsPerRow = (kCols + 63u) >> 6u;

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
                    const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kPentaryZeroTriplet));

                    for (; b_idx + 64u <= 128u; b_idx += 64u) {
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
                            const unsigned q1 = (ucode * 205u) >> 10;
                            const unsigned r0 = ucode - ((q1 << 2) + q1);
                            const unsigned q2 = (q1 * 205u) >> 10;
                            const unsigned r1 = q1 - ((q2 << 2) + q2);
                            const unsigned r2 = q2;

                            const unsigned digits[3]{r0, r1, r2};
                            const std::size_t trit_base = col_base + abs_b * 3u;

                            for (std::size_t k = 0u; k < 3u; ++k) {
                                const unsigned d = digits[k];
                                if (d != 2u) {
                                    const std::size_t col = trit_base + k;
                                    const std::size_t w_idx = col >> 6u;
                                    const unsigned bit_idx = static_cast<unsigned>(col & 63u);
                                    mask_row[w_idx] |= (1ULL << bit_idx);

                                    const unsigned q_val = detail::base5_digit_to_quad(d) & 0x03u;
                                    q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                                    q_bits += 2u;
                                    detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                                    k_sum += static_cast<int64_t>(
                                        detail::quad_to_signed_weight_i32(q_val));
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
                        if (code == kPentaryZeroTriplet) {
                            continue;
                        }

                        const unsigned ucode = static_cast<unsigned>(code);
                        const unsigned q1 = (ucode * 205u) >> 10;
                        const unsigned r0 = ucode - ((q1 << 2) + q1);
                        const unsigned q2 = (q1 * 205u) >> 10;
                        const unsigned r1 = q1 - ((q2 << 2) + q2);
                        const unsigned r2 = q2;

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
                                const unsigned bit_idx = static_cast<unsigned>(col & 63u);
                                mask_row[w_idx] |= (1ULL << bit_idx);

                                const unsigned q_val = detail::base5_digit_to_quad(d) & 0x03u;
                                q_acc |= (static_cast<uint64_t>(q_val) << q_bits);
                                q_bits += 2u;
                                detail::flush_quad_acc_byte(q_acc, q_bits, tile.quad_bytes);
                                k_sum += static_cast<int64_t>(
                                    detail::quad_to_signed_weight_i32(q_val));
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
// SECTION 3.1: BRANCHLESS ZERO-BIAS SIMD KERNEL - CONSTANTS & TRANSPOSE (VNNI)
// ============================================================================
#include <bit>
#include <cstdint>
#include <cstring>

namespace zvd::accel120 {

inline constexpr uint8_t kResonanceVacuum62 = 62u;
inline constexpr uint8_t kResonanceMask63 = 63u;
inline constexpr std::size_t kBatchQuarter = 16u;
inline constexpr std::size_t kBatchTile = 4u * kBatchQuarter; // 64
// Safe upper bound for direct signed shift-weight int16_t accumulation:
// 63 pairs = 126 non-zero elements -> 126 * 2 * 128 = 32256 <= 32767.
inline constexpr std::size_t kMaxInt16SafePairs = 63u;
inline constexpr std::size_t kMaxInt16SafeSignedNz = 126u;

namespace detail {

inline constexpr int16_t quad_to_signed_weight(uint8_t q_code) noexcept {
    const unsigned q = static_cast<unsigned>(q_code & 0x03u);
    return static_cast<int16_t>(q - 2u + (q >> 1));
}

#if defined(__AVX512F__) && defined(__AVX512BW__)
inline void transpose_16x16_u8_xor80_avx512(const __m128i rows[16],
                                          std::size_t col_base,
                                          std::size_t blk,
                                          uint8_t* x_t,
                                          const __m512i v_xor80,
                                          const __m512i idx_01_45,
                                          const __m512i idx_89_cd) noexcept {
    const __m256i p01 = _mm256_set_m128i(rows[1], rows[0]);
    const __m256i p23 = _mm256_set_m128i(rows[3], rows[2]);
    const __m256i p45 = _mm256_set_m128i(rows[5], rows[4]);
    const __m256i p67 = _mm256_set_m128i(rows[7], rows[6]);
    const __m256i p89 = _mm256_set_m128i(rows[9], rows[8]);
    const __m256i pab = _mm256_set_m128i(rows[11], rows[10]);
    const __m256i pcd = _mm256_set_m128i(rows[13], rows[12]);
    const __m256i pef = _mm256_set_m128i(rows[15], rows[14]);

    const __m512i z0 = _mm512_inserti64x4(_mm512_castsi256_si512(p01), p23, 1);
    const __m512i z1 = _mm512_inserti64x4(_mm512_castsi256_si512(p45), p67, 1);
    const __m512i z2 = _mm512_inserti64x4(_mm512_castsi256_si512(p89), pab, 1);
    const __m512i z3 = _mm512_inserti64x4(_mm512_castsi256_si512(pcd), pef, 1);

    // Cascade 1: 8-bit interleave inside 128-bit lanes.
    const __m512i u0_lo = _mm512_unpacklo_epi8(z0, z1);
    const __m512i u0_hi = _mm512_unpackhi_epi8(z0, z1);
    const __m512i u1_lo = _mm512_unpacklo_epi8(z2, z3);
    const __m512i u1_hi = _mm512_unpackhi_epi8(z2, z3);

    // Cascade 2: 16-bit interleave inside 128-bit lanes.
    const __m512i v0 = _mm512_unpacklo_epi16(u0_lo, u1_lo);
    const __m512i v1 = _mm512_unpackhi_epi16(u0_lo, u1_lo);
    const __m512i v2 = _mm512_unpacklo_epi16(u0_hi, u1_hi);
    const __m512i v3 = _mm512_unpackhi_epi16(u0_hi, u1_hi);

    // Cascade 3: ZERO-LUT 16x16 byte column assembly & +128 bias flip.
    const __m512i t0 = _mm512_xor_si512(
        _mm512_permutex2var_epi32(v0, idx_01_45, v2), v_xor80);
    const __m512i t1 = _mm512_xor_si512(
        _mm512_permutex2var_epi32(v0, idx_89_cd, v2), v_xor80);
    const __m512i t2 = _mm512_xor_si512(
        _mm512_permutex2var_epi32(v1, idx_01_45, v3), v_xor80);
    const __m512i t3 = _mm512_xor_si512(
        _mm512_permutex2var_epi32(v1, idx_89_cd, v3), v_xor80);

    auto store_col = [&](std::size_t col_idx, const __m128i lane) noexcept {
        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(x_t + (col_base + col_idx) * kBatchTile + blk),
            lane);
    };

    store_col(0u,  _mm512_extracti32x4_epi32(t0, 0));
    store_col(1u,  _mm512_extracti32x4_epi32(t0, 1));
    store_col(4u,  _mm512_extracti32x4_epi32(t0, 2));
    store_col(5u,  _mm512_extracti32x4_epi32(t0, 3));

    store_col(8u,  _mm512_extracti32x4_epi32(t1, 0));
    store_col(9u,  _mm512_extracti32x4_epi32(t1, 1));
    store_col(12u, _mm512_extracti32x4_epi32(t1, 2));
    store_col(13u, _mm512_extracti32x4_epi32(t1, 3));

    store_col(2u,  _mm512_extracti32x4_epi32(t2, 0));
    store_col(3u,  _mm512_extracti32x4_epi32(t2, 1));
    store_col(6u,  _mm512_extracti32x4_epi32(t2, 2));
    store_col(7u,  _mm512_extracti32x4_epi32(t2, 3));

    store_col(10u, _mm512_extracti32x4_epi32(t3, 0));
    store_col(11u, _mm512_extracti32x4_epi32(t3, 1));
    store_col(14u, _mm512_extracti32x4_epi32(t3, 2));
    store_col(15u, _mm512_extracti32x4_epi32(t3, 3));
}
#endif

// Transposes [lane_count x cols] -> [cols x kBatchTile] in uint8_t with +128 (xor 0x80)
// for direct AVX-512 VNNI (_mm512_dpbusd_epi32) + Kirchhoff -128 * sum(w) correction.
inline void transpose_batch_slice_u8_vnni(const int8_t* x_batch,
                                          std::size_t b_begin,
                                          std::size_t lane_count,
                                          std::size_t cols,
                                          uint8_t* x_t) noexcept {
    static constexpr uint8_t kZeroBiasU8 = 0x80u;

    if (lane_count == kBatchTile) {
        std::size_t c = 0u;
#if defined(__AVX512F__) && defined(__AVX512BW__)
        const __m512i v_xor80 = _mm512_set1_epi8(static_cast<char>(0x80));
        const __m512i idx_01_45 = _mm512_setr_epi32(
            0,  4,  8, 12,   1,  5,  9, 13,
            16, 20, 24, 28,  17, 21, 25, 29);
        const __m512i idx_89_cd = _mm512_setr_epi32(
            2,  6, 10, 14,   3,  7, 11, 15,
            18, 22, 26, 30,  19, 23, 27, 31);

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
                    transpose_16x16_u8_xor80_avx512(
                        q_rows[q], c + q * kBatchQuarter, blk, x_t,
                        v_xor80, idx_01_45, idx_89_cd);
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
                transpose_16x16_u8_xor80_avx512(
                    rows, c, blk, x_t, v_xor80, idx_01_45, idx_89_cd);
            }
        }
#elif defined(__AVX2__)
        const __m128i v_xor80_128 = _mm_set1_epi8(static_cast<char>(0x80));

        for (; c + kBatchQuarter <= cols; c += kBatchQuarter) {
            for (std::size_t blk = 0u; blk < kBatchTile; blk += kBatchQuarter) {
                __m128i r[kBatchQuarter];
                for (std::size_t row = 0u; row < kBatchQuarter; ++row) {
                    const int8_t* src = x_batch + (b_begin + blk + row) * cols + c;
                    r[row] = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
                }

                // Cascade 1: 8-bit interleave.
                __m128i t8[kBatchQuarter];
                for (std::size_t i = 0u; i < 8u; ++i) {
                    t8[2u * i + 0u] = _mm_unpacklo_epi8(r[2u * i], r[2u * i + 1u]);
                    t8[2u * i + 1u] = _mm_unpackhi_epi8(r[2u * i], r[2u * i + 1u]);
                }

                // Cascade 2: 16-bit interleave.
                __m128i t16[kBatchQuarter];
                for (std::size_t q = 0u; q < 4u; ++q) {
                    const std::size_t base = q * 4u;
                    t16[base + 0u] = _mm_unpacklo_epi16(t8[base + 0u], t8[base + 2u]);
                    t16[base + 1u] = _mm_unpackhi_epi16(t8[base + 0u], t8[base + 2u]);
                    t16[base + 2u] = _mm_unpacklo_epi16(t8[base + 1u], t8[base + 3u]);
                    t16[base + 3u] = _mm_unpackhi_epi16(t8[base + 1u], t8[base + 3u]);
                }

                // Cascade 3: 32-bit interleave.
                __m128i t32[kBatchQuarter];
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
                        reinterpret_cast<__m128i*>(x_t + (c + 2u * s + 0u) * kBatchTile + blk),
                        col_even);
                    _mm_storeu_si128(
                        reinterpret_cast<__m128i*>(x_t + (c + 2u * s + 1u) * kBatchTile + blk),
                        col_odd);
                }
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

} // namespace detail
} // namespace zvd::accel120

// === END OF SECTION 3.1 ===
// ============================================================================
// SECTION 3.2a: BRANCHLESS ZERO-BIAS SIMD KERNEL - ROW & PAIR EVALUATORS
// ============================================================================
namespace zvd::accel120::detail {
namespace {

inline uint8_t fetch_quad_at(const uint8_t* q_ptr,
                             std::size_t q_avail,
                             std::size_t idx) noexcept {
    const std::size_t byte_pos = idx >> 2u;
    if (byte_pos >= q_avail) {
        return 0u;
    }
    return static_cast<uint8_t>((q_ptr[byte_pos] >> ((idx & 3u) << 1u)) & 0x03u);
}

#if defined(__AVX512BW__) && defined(__AVX512F__)
inline void eval_row_avx512_4x(const ZvdLgz4Matrix& mat,
                               const ZvdLgz4Tile& tile,
                               std::size_t lr,
                               std::size_t words_per_row,
                               const uint8_t* x_t,
                               int32_t* dst_row64) noexcept {
    static constexpr std::size_t kSafeNzBeforeFlush = kMaxInt16SafePairs;

    const std::size_t cols = mat.cols;
    const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
    const std::size_t q_start = tile.row_quad_offsets[lr];
    const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
    const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
    const std::size_t q_avail = q_end - q_start;

    std::size_t nz_idx = 0u;
    std::size_t nz_since_flush = 0u;

    __m512i vacc32[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };
    __m512i acc_lo[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };
    __m512i acc_hi[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };

    auto flush_i16_to_i32 = [&]() noexcept {
        const __m512i sum_lo = _mm512_add_epi16(
            _mm512_add_epi16(acc_lo[0], acc_lo[1]),
            _mm512_add_epi16(acc_lo[2], acc_lo[3]));
        const __m512i sum_hi = _mm512_add_epi16(
            _mm512_add_epi16(acc_hi[0], acc_hi[1]),
            _mm512_add_epi16(acc_hi[2], acc_hi[3]));

        vacc32[0] = _mm512_add_epi32(
            vacc32[0], _mm512_cvtepi16_epi32(_mm512_castsi512_si256(sum_lo)));
        vacc32[1] = _mm512_add_epi32(
            vacc32[1], _mm512_cvtepi16_epi32(_mm512_extracti64x4_epi64(sum_lo, 1)));
        vacc32[2] = _mm512_add_epi32(
            vacc32[2], _mm512_cvtepi16_epi32(_mm512_castsi512_si256(sum_hi)));
        vacc32[3] = _mm512_add_epi32(
            vacc32[3], _mm512_cvtepi16_epi32(_mm512_extracti64x4_epi64(sum_hi, 1)));

        for (std::size_t i = 0u; i < 4u; ++i) {
            acc_lo[i] = _mm512_setzero_si512();
            acc_hi[i] = _mm512_setzero_si512();
        }
        nz_since_flush = 0u;
    };

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        uint64_t mask = mask_row[w_idx];
        const std::size_t col_base = w_idx * 64u;

        while (mask != 0ULL) {
            std::size_t cols_grp[4]{cols, cols, cols, cols};
            int16_t w_grp[4]{0, 0, 0, 0};
            std::size_t n_grp = 0u;

            if ((nz_idx & 3u) == 0u && (nz_idx >> 2u) < q_avail &&
                std::popcount(mask) >= 4) {
                const uint8_t qb = q_ptr[nz_idx >> 2u];
                const uint8_t q_codes[4]{
                    static_cast<uint8_t>(qb & 0x03u),
                    static_cast<uint8_t>((qb >> 2u) & 0x03u),
                    static_cast<uint8_t>((qb >> 4u) & 0x03u),
                    static_cast<uint8_t>((qb >> 6u) & 0x03u),
                };
                nz_idx += 4u;

                for (std::size_t m = 0u; m < 4u; ++m) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    mask &= (mask - 1ULL);
                    const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                    if (col < cols) {
                        cols_grp[n_grp] = col;
                        w_grp[n_grp] = quad_to_signed_weight(q_codes[m]);
                        ++n_grp;
                    }
                }
            } else {
                while (n_grp < 4u && mask != 0ULL) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    mask &= (mask - 1ULL);
                    const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                    const uint8_t q_code = fetch_quad_at(q_ptr, q_avail, nz_idx++);
                    if (col < cols) {
                        cols_grp[n_grp] = col;
                        w_grp[n_grp] = quad_to_signed_weight(q_code);
                        ++n_grp;
                    }
                }
            }

            if (n_grp == 0u) {
                continue;
            }
            if (nz_since_flush + n_grp > kSafeNzBeforeFlush) {
                flush_i16_to_i32();
            }

            for (std::size_t m = 0u; m < n_grp; ++m) {
                const uint8_t* col_ptr = x_t + cols_grp[m] * kBatchTile;
                const __m512i xu8 = _mm512_loadu_si512(reinterpret_cast<const void*>(col_ptr));
                const __m512i x_lo16 = _mm512_cvtepu8_epi16(_mm512_castsi512_si256(xu8));
                const __m512i x_hi16 = _mm512_cvtepu8_epi16(_mm512_extracti64x4_epi64(xu8, 1));
                const __m512i vw = _mm512_set1_epi16(w_grp[m]);

                acc_lo[m] = _mm512_add_epi16(acc_lo[m], _mm512_mullo_epi16(x_lo16, vw));
                acc_hi[m] = _mm512_add_epi16(acc_hi[m], _mm512_mullo_epi16(x_hi16, vw));
            }
            nz_since_flush += n_grp;
        }
    }

    if (nz_since_flush > 0u) {
        flush_i16_to_i32();
    }

    const int32_t k_sum = (lr < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr]
        : 0;
    const __m512i v_corr = _mm512_set1_epi32(128 * k_sum);
    for (std::size_t i = 0u; i < 4u; ++i) {
        vacc32[i] = _mm512_sub_epi32(vacc32[i], v_corr);
        _mm512_store_si512(reinterpret_cast<void*>(dst_row64 + i * 16u), vacc32[i]);
    }
}

inline void eval_row_pair_avx512_2row(const ZvdLgz4Matrix& mat,
                                      const ZvdLgz4Tile& tile,
                                      std::size_t lr_a,
                                      std::size_t words_per_row,
                                      const uint8_t* x_t,
                                      int32_t* dst_a64,
                                      int32_t* dst_b64) noexcept {
    static constexpr std::size_t kSafeNzBeforeFlush = 2u * kMaxInt16SafePairs; // 126

    const std::size_t lr_b = lr_a + 1u;
    const std::size_t cols = mat.cols;

    const uint64_t* mask_row_a = tile.nz_masks.data() + lr_a * words_per_row;
    const uint64_t* mask_row_b = tile.nz_masks.data() + lr_b * words_per_row;

    const std::size_t q_start_a = tile.row_quad_offsets[lr_a];
    const std::size_t q_end_a = tile.row_quad_offsets[lr_a + 1u];
    const std::size_t q_start_b = tile.row_quad_offsets[lr_b];
    const std::size_t q_end_b = tile.row_quad_offsets[lr_b + 1u];

    const uint8_t* q_ptr_a = tile.quad_bytes.data() + q_start_a;
    const uint8_t* q_ptr_b = tile.quad_bytes.data() + q_start_b;
    const std::size_t q_avail_a = q_end_a - q_start_a;
    const std::size_t q_avail_b = q_end_b - q_start_b;

    std::size_t nz_idx_a = 0u;
    std::size_t nz_idx_b = 0u;
    std::size_t nz_since_flush = 0u;

    __m512i vacc_a[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };
    __m512i vacc_b[4]{
        _mm512_setzero_si512(), _mm512_setzero_si512(),
        _mm512_setzero_si512(), _mm512_setzero_si512(),
    };

    __m512i acc_a_lo[2]{_mm512_setzero_si512(), _mm512_setzero_si512()};
    __m512i acc_a_hi[2]{_mm512_setzero_si512(), _mm512_setzero_si512()};
    __m512i acc_b_lo[2]{_mm512_setzero_si512(), _mm512_setzero_si512()};
    __m512i acc_b_hi[2]{_mm512_setzero_si512(), _mm512_setzero_si512()};

    auto flush_pair = [&]() noexcept {
        for (std::size_t bank = 0u; bank < 2u; ++bank) {
            vacc_a[0] = _mm512_add_epi32(vacc_a[0], _mm512_cvtepi16_epi32(_mm512_castsi512_si256(acc_a_lo[bank])));
            vacc_a[1] = _mm512_add_epi32(vacc_a[1], _mm512_cvtepi16_epi32(_mm512_extracti64x4_epi64(acc_a_lo[bank], 1)));
            vacc_a[2] = _mm512_add_epi32(vacc_a[2], _mm512_cvtepi16_epi32(_mm512_castsi512_si256(acc_a_hi[bank])));
            vacc_a[3] = _mm512_add_epi32(vacc_a[3], _mm512_cvtepi16_epi32(_mm512_extracti64x4_epi64(acc_a_hi[bank], 1)));

            vacc_b[0] = _mm512_add_epi32(vacc_b[0], _mm512_cvtepi16_epi32(_mm512_castsi512_si256(acc_b_lo[bank])));
            vacc_b[1] = _mm512_add_epi32(vacc_b[1], _mm512_cvtepi16_epi32(_mm512_extracti64x4_epi64(acc_b_lo[bank], 1)));
            vacc_b[2] = _mm512_add_epi32(vacc_b[2], _mm512_cvtepi16_epi32(_mm512_castsi512_si256(acc_b_hi[bank])));
            vacc_b[3] = _mm512_add_epi32(vacc_b[3], _mm512_cvtepi16_epi32(_mm512_extracti64x4_epi64(acc_b_hi[bank], 1)));

            acc_a_lo[bank] = _mm512_setzero_si512();
            acc_a_hi[bank] = _mm512_setzero_si512();
            acc_b_lo[bank] = _mm512_setzero_si512();
            acc_b_hi[bank] = _mm512_setzero_si512();
        }
        nz_since_flush = 0u;
    };

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        const uint64_t mask_a = mask_row_a[w_idx];
        const uint64_t mask_b = mask_row_b[w_idx];
        uint64_t union_mask = mask_a | mask_b;
        if (union_mask == 0ULL) {
            continue;
        }

        const std::size_t col_base = w_idx * 64u;
        while (union_mask != 0ULL) {
            std::size_t cols_pair[2]{cols, cols};
            int16_t wa_pair[2]{0, 0};
            int16_t wb_pair[2]{0, 0};
            std::size_t n_pair = 0u;

            while (n_pair < 2u && union_mask != 0ULL) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(union_mask));
                const uint64_t bit_mask = (1ULL << bit_pos);
                union_mask &= (union_mask - 1ULL);

                const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                const bool in_a = (mask_a & bit_mask) != 0ULL;
                const bool in_b = (mask_b & bit_mask) != 0ULL;

                const int16_t w_a = in_a
                    ? quad_to_signed_weight(fetch_quad_at(q_ptr_a, q_avail_a, nz_idx_a++))
                    : 0;
                const int16_t w_b = in_b
                    ? quad_to_signed_weight(fetch_quad_at(q_ptr_b, q_avail_b, nz_idx_b++))
                    : 0;

                if (col < cols) {
                    cols_pair[n_pair] = col;
                    wa_pair[n_pair] = w_a;
                    wb_pair[n_pair] = w_b;
                    ++n_pair;
                }
            }

            if (n_pair == 0u) {
                continue;
            }
            if (nz_since_flush + n_pair > kSafeNzBeforeFlush) {
                flush_pair();
            }

            for (std::size_t bank = 0u; bank < n_pair; ++bank) {
                const uint8_t* col_ptr = x_t + cols_pair[bank] * kBatchTile;
                const __m512i xu8 = _mm512_loadu_si512(reinterpret_cast<const void*>(col_ptr));
                const __m512i x_lo16 = _mm512_cvtepu8_epi16(_mm512_castsi512_si256(xu8));
                const __m512i x_hi16 = _mm512_cvtepu8_epi16(_mm512_extracti64x4_epi64(xu8, 1));

                if (wa_pair[bank] != 0) {
                    const __m512i vw_a = _mm512_set1_epi16(wa_pair[bank]);
                    acc_a_lo[bank] = _mm512_add_epi16(acc_a_lo[bank], _mm512_mullo_epi16(x_lo16, vw_a));
                    acc_a_hi[bank] = _mm512_add_epi16(acc_a_hi[bank], _mm512_mullo_epi16(x_hi16, vw_a));
                }
                if (wb_pair[bank] != 0) {
                    const __m512i vw_b = _mm512_set1_epi16(wb_pair[bank]);
                    acc_b_lo[bank] = _mm512_add_epi16(acc_b_lo[bank], _mm512_mullo_epi16(x_lo16, vw_b));
                    acc_b_hi[bank] = _mm512_add_epi16(acc_b_hi[bank], _mm512_mullo_epi16(x_hi16, vw_b));
                }
            }
            nz_since_flush += n_pair;
        }
    }

    if (nz_since_flush > 0u) {
        flush_pair();
    }

    const int32_t k_sum_a = (lr_a < tile.row_kirchhoff_sums.size()) ? tile.row_kirchhoff_sums[lr_a] : 0;
    const int32_t k_sum_b = (lr_b < tile.row_kirchhoff_sums.size()) ? tile.row_kirchhoff_sums[lr_b] : 0;
    const __m512i v_corr_a = _mm512_set1_epi32(128 * k_sum_a);
    const __m512i v_corr_b = _mm512_set1_epi32(128 * k_sum_b);

    for (std::size_t i = 0u; i < 4u; ++i) {
        vacc_a[i] = _mm512_sub_epi32(vacc_a[i], v_corr_a);
        vacc_b[i] = _mm512_sub_epi32(vacc_b[i], v_corr_b);
        _mm512_store_si512(reinterpret_cast<void*>(dst_a64 + i * 16u), vacc_a[i]);
        _mm512_store_si512(reinterpret_cast<void*>(dst_b64 + i * 16u), vacc_b[i]);
    }
}
#elif defined(__AVX2__)
inline void eval_row_avx2_64(const ZvdLgz4Matrix& mat,
                             const ZvdLgz4Tile& tile,
                             std::size_t lr,
                             std::size_t words_per_row,
                             const uint8_t* x_t,
                             int32_t* dst_row64) noexcept {
    static constexpr std::size_t kSafeNzBeforeFlush = kMaxInt16SafePairs;

    const std::size_t cols = mat.cols;
    const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
    const std::size_t q_start = tile.row_quad_offsets[lr];
    const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
    const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
    const std::size_t q_avail = q_end - q_start;

    std::size_t nz_idx = 0u;
    std::size_t nz_since_flush = 0u;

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

    auto flush_avx2 = [&]() noexcept {
        for (std::size_t q = 0u; q < 4u; ++q) {
            const __m128i lo = _mm256_castsi256_si128(acc16[q]);
            const __m128i hi = _mm256_extracti128_si256(acc16[q], 1);
            vacc32[q][0] = _mm256_add_epi32(vacc32[q][0], _mm256_cvtepi16_epi32(lo));
            vacc32[q][1] = _mm256_add_epi32(vacc32[q][1], _mm256_cvtepi16_epi32(hi));
            acc16[q] = _mm256_setzero_si256();
        }
        nz_since_flush = 0u;
    };

    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
        uint64_t mask = mask_row[w_idx];
        const std::size_t col_base = w_idx * 64u;

        while (mask != 0ULL) {
            const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
            mask &= (mask - 1ULL);
            const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
            const uint8_t q_code = fetch_quad_at(q_ptr, q_avail, nz_idx++);
            if (col >= cols) continue;

            if (nz_since_flush + 1u > kSafeNzBeforeFlush) {
                flush_avx2();
            }

            const __m256i vw = _mm256_set1_epi16(quad_to_signed_weight(q_code));
            const uint8_t* col_ptr = x_t + col * kBatchTile;
            for (std::size_t q = 0u; q < 4u; ++q) {
                const __m128i x16 = _mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(col_ptr + q * 16u));
                const __m256i x_ext = _mm256_cvtepu8_epi16(x16);
                acc16[q] = _mm256_add_epi16(acc16[q], _mm256_mullo_epi16(x_ext, vw));
            }
            ++nz_since_flush;
        }
    }

    if (nz_since_flush > 0u) {
        flush_avx2();
    }

    const int32_t k_sum = (lr < tile.row_kirchhoff_sums.size())
        ? tile.row_kirchhoff_sums[lr]
        : 0;
    const __m256i v_corr = _mm256_set1_epi32(128 * k_sum);
    for (std::size_t q = 0u; q < 4u; ++q) {
        vacc32[q][0] = _mm256_sub_epi32(vacc32[q][0], v_corr);
        vacc32[q][1] = _mm256_sub_epi32(vacc32[q][1], v_corr);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_row64 + q * 16u + 0u), vacc32[q][0]);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_row64 + q * 16u + 8u), vacc32[q][1]);
    }
}
#endif

} // namespace
} // namespace zvd::accel120::detail
// === END OF SECTION 3.2a ===
// ============================================================================
// SECTION 3.2b: BRANCHLESS ZERO-BIAS SIMD KERNEL - TILE DISPATCH & 16X16 FLUSH
// ============================================================================
namespace zvd::accel120::detail {

inline void eval_tile_transposed_slice(const ZvdLgz4Matrix& mat,
                                       const ZvdLgz4Tile& tile,
                                       const uint8_t* x_t,
                                       std::size_t b_begin,
                                       std::size_t lane_count,
                                       int32_t* y_batch) noexcept {
    static_assert(kBatchTile == 64u, "kBatchTile must equal 64");

    const std::size_t cols = mat.cols;
    const std::size_t rows = mat.rows;
    const std::size_t words_per_row = (cols + 63u) >> 6u;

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
                const std::size_t col_base = w_idx * 64u;
                while (mask != 0ULL) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    mask &= (mask - 1ULL);
                    const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                    const uint8_t q_code = fetch_quad_at(q_ptr, q_avail, nz_idx++);
                    if (col >= cols) continue;
                    const int32_t w32 = static_cast<int32_t>(quad_to_signed_weight(q_code));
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
            const std::size_t q_start_a = tile.row_quad_offsets[lr];
            const std::size_t q_end_a = tile.row_quad_offsets[lr + 1u];
            const std::size_t q_start_b = tile.row_quad_offsets[lr + 1u];
            const std::size_t q_end_b = tile.row_quad_offsets[lr + 2u];
            if (q_start_a == q_end_a && q_start_b == q_end_b) {
                continue;
            }
            eval_row_pair_avx512_2row(
                mat, tile, lr, words_per_row, x_t, y_tile[lr], y_tile[lr + 1u]);
        }
        if (lr < tile.row_count) {
            if (tile.row_quad_offsets[lr] != tile.row_quad_offsets[lr + 1u]) {
                eval_row_avx512_4x(mat, tile, lr, words_per_row, x_t, y_tile[lr]);
            }
            ++lr;
        }
    }
#elif defined(__AVX2__)
    if (lane_count == kBatchTile) {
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
            const std::size_t col_base = w_idx * 64u;
            while (mask != 0ULL) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1ULL);
                const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                const uint8_t q_code = fetch_quad_at(q_ptr, q_avail, nz_idx++);
                if (col >= cols) continue;

                const int32_t w32 = static_cast<int32_t>(quad_to_signed_weight(q_code));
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

        for (std::size_t rb = 0u; rb < kBatchTile; rb += 16u) {
            for (std::size_t cb = 0u; cb < kBatchTile; cb += 16u) {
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
// SECTION 4.1: BATCH DRIVER - ZERO-MALLOC TLS, VECTOR GEMV & VNNI EVALUATOR
// Zavodyuk 62-63-64 Resonance Method (c) Vladimir Zavodyuk
// ============================================================================
#include <cstdint>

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

        const std::size_t cols = mat.cols;
        const std::size_t rows = mat.rows;
        const std::size_t words_per_row = (cols + 63u) / 64u;
        const std::size_t num_row_tiles = mat.tiles.size();

        // Dedicated fast-path for single-vector GEMV (no transpose, no OpenMP pool).
        if (batch_size == 1u) {
            for (std::size_t t_idx = 0u; t_idx < num_row_tiles; ++t_idx) {
                const ZvdLgz4Tile& tile = mat.tiles[t_idx];
                for (std::size_t lr = 0u; lr < tile.row_count; ++lr) {
                    const std::size_t global_r = tile.row_begin + lr;
                    const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
                    const std::size_t q_start = tile.row_quad_offsets[lr];
                    const std::size_t q_end = tile.row_quad_offsets[lr + 1u];

                    // Vacuum-62 zero-row skip.
                    if (q_start == q_end) {
                        y_batch[global_r] = 0;
                        continue;
                    }

                    const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
                    const std::size_t q_avail = q_end - q_start;

                    std::size_t nz_idx = 0u;

#if defined(__AVX512VBMI2__) && defined(__AVX512BW__) && defined(__AVX512F__)
                    const __m512i v_xor80 = _mm512_set1_epi8(static_cast<char>(0x80));
                    const __m512i v_ones16 = _mm512_set1_epi16(1);
                    int32_t biased_sum = 0;

                    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                        const uint64_t mask = mask_row[w_idx];
                        if (mask == 0ULL) continue;

                        const std::size_t col_base = w_idx * 64u;
                        const std::size_t nnz = static_cast<std::size_t>(std::popcount(mask));

                        if (col_base + 64u <= cols && (nz_idx + nnz) <= (q_avail << 2u)) {
                            const __m512i x_raw = _mm512_loadu_si512(
                                reinterpret_cast<const void*>(x_batch + col_base));
                            const __m512i x_u8 = _mm512_xor_si512(x_raw, v_xor80);
                            const __m512i x_comp = _mm512_maskz_compress_epi8(
                                static_cast<__mmask64>(mask), x_u8);

                            alignas(64) int8_t w_buf[64]{};
                            for (std::size_t k = 0u; k < nnz; ++k) {
                                const std::size_t idx = nz_idx + k;
                                const uint8_t q_code = static_cast<uint8_t>(
                                    (q_ptr[idx >> 2u] >> ((idx & 3u) << 1u)) & 0x03u);
                                w_buf[k] = static_cast<int8_t>(detail::quad_to_signed_weight(q_code));
                            }
                            const __m512i vw = _mm512_load_si512(
                                reinterpret_cast<const void*>(w_buf));
                            const __m512i prod16 = _mm512_maddubs_epi16(x_comp, vw);
                            const __m512i prod32 = _mm512_madd_epi16(prod16, v_ones16);
                            biased_sum += _mm512_reduce_add_epi32(prod32);
                            nz_idx += nnz;
                            continue;
                        }

                        uint64_t m_cur = mask;
                        while (m_cur != 0ULL) {
                            const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(m_cur));
                            m_cur &= (m_cur - 1ULL);
                            const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                            const std::size_t byte_pos = nz_idx >> 2u;
                            const uint8_t q_code = (byte_pos < q_avail)
                                ? static_cast<uint8_t>((q_ptr[byte_pos] >> ((nz_idx & 3u) << 1u)) & 0x03u)
                                : 0u;
                            ++nz_idx;
                            if (col < cols) {
                                const int32_t w32 = static_cast<int32_t>(
                                    detail::quad_to_signed_weight(q_code));
                                const int32_t u_x = static_cast<int32_t>(
                                    static_cast<uint8_t>(x_batch[col]) ^ 0x80u);
                                biased_sum += w32 * u_x;
                            }
                        }
                    }

                    const int32_t k_sum = (lr < tile.row_kirchhoff_sums.size())
                        ? tile.row_kirchhoff_sums[lr]
                        : 0;
                    y_batch[global_r] = biased_sum - 128 * k_sum;
#else
                    int32_t acc = 0;
                    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                        uint64_t mask = mask_row[w_idx];
                        const std::size_t col_base = w_idx * 64u;

                        while (mask != 0ULL) {
                            std::size_t grp = 0u;
                            while (grp < 4u && mask != 0ULL) {
                                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                                mask &= (mask - 1ULL);
                                const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                                const std::size_t byte_pos = nz_idx >> 2u;
                                const uint8_t q_code = (byte_pos < q_avail)
                                    ? static_cast<uint8_t>((q_ptr[byte_pos] >> ((nz_idx & 3u) << 1u)) & 0x03u)
                                    : 0u;
                                ++nz_idx;
                                if (col < cols) {
                                    const int32_t w32 = static_cast<int32_t>(
                                        detail::quad_to_signed_weight(q_code));
                                    acc += w32 * static_cast<int32_t>(x_batch[col]);
                                }
                                ++grp;
                            }
                        }
                    }
                    y_batch[global_r] = acc;
#endif
                }
            }
            return true;
        }

        // Small-batch GEMV without transpose or OpenMP barrier overhead (2 <= batch_size < 16).
        if (batch_size < 16u) {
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

                    int32_t acc[16]{};
                    std::size_t nz_idx = 0u;

                    for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                        uint64_t mask = mask_row[w_idx];
                        const std::size_t col_base = w_idx * 64u;

                        while (mask != 0ULL) {
                            const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                            mask &= (mask - 1ULL);
                            const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                            const std::size_t byte_pos = nz_idx >> 2u;
                            const uint8_t q_code = (byte_pos < q_avail)
                                ? static_cast<uint8_t>((q_ptr[byte_pos] >> ((nz_idx & 3u) << 1u)) & 0x03u)
                                : 0u;
                            ++nz_idx;
                            if (col >= cols) continue;

                            const int32_t w32 = static_cast<int32_t>(
                                detail::quad_to_signed_weight(q_code));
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
            return true;
        }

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

        if (num_batch_tiles == 1u) {
            const std::size_t lane_count = std::min<std::size_t>(batch_size, kBatchTile);
            detail::transpose_batch_slice_u8_vnni(x_batch, 0u, lane_count, cols, x_t_all);

#if defined(_OPENMP)
#pragma omp parallel for schedule(static)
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
#pragma omp parallel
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
                for (std::size_t t_idx = 0u; t_idx < num_row_tiles; ++t_idx) {
                    const std::size_t bt = static_cast<std::size_t>(b_tile_idx);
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

// === END OF SECTION 4.1 ===
// ============================================================================
// SECTION 4.2: BATCH DRIVER - BENCHMARK ENTRYPOINT & NAMESPACE ALIASES
// ============================================================================
namespace zvd::accel120 {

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

        static std::mutex cache_mtx;
        static ZvdLgz4Matrix cached_mat;

        {
            std::lock_guard<std::mutex> lock(cache_mtx);
            if (cached_mat.rows != rows || cached_mat.cols != cols) {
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
                    weights[i] = (bucket < 8u)
                        ? int8_t{0}
                        : kNonZero[static_cast<std::size_t>((rng >> 8) & 3u)];
                }

                ZvdLgz4Matrix built;
                if (!pack_matrix_lgz4(weights.data(), rows, cols, built)) {
                    return false;
                }
                cached_mat = std::move(built);
            }

            if (out_ratio_vs_int8 != nullptr) {
                *out_ratio_vs_int8 = cached_mat.ratio_vs_int8;
            }
        }

        return eval_lgz4_batch(cached_mat, x_batch, batch_size, y_batch);
    } catch (...) {
        return false;
    }
}

} // namespace zvd::accel120

namespace zvd::short_bench {
using zvd::accel120::zvd_accel_120d_eval_batch;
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
