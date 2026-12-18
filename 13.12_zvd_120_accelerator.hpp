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
                const uint8_t* b5_row = packed_b5 + (r_begin + lr) * stride_b5;
                uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;

                uint64_t q_acc = 0ULL;
                unsigned q_bits = 0u;
                int64_t k_sum = 0;
                std::size_t b_idx = 0u;
                std::size_t c = 0u;

#if defined(__AVX512BW__)
                const __m512i v_veto = _mm512_set1_epi8(static_cast<char>(125));
                const __m512i v_zero62 = _mm512_set1_epi8(static_cast<char>(kPentaryZeroTriplet));

                for (; b_idx + 64u <= needed_bytes_per_row && c + 192u <= cols;
                     b_idx += 64u, c += 192u) {
                    const __m512i v64 = _mm512_loadu_si512(
                        reinterpret_cast<const void*>(b5_row + b_idx));
                    if (_mm512_cmpge_epu8_mask(v64, v_veto) != 0ULL) {
                        return false;
                    }

                    uint64_t active_mask = _mm512_cmpneq_epu8_mask(v64, v_zero62);
                    while (active_mask != 0ULL) {
                        const unsigned byte_pos = static_cast<unsigned>(
                            std::countr_zero(active_mask));
                        active_mask &= (active_mask - 1ULL);

                        const unsigned ucode = static_cast<unsigned>(b5_row[b_idx + byte_pos]);
                        const unsigned q1 = (ucode * 205u) >> 10;
                        const unsigned r0 = ucode - ((q1 << 2) + q1);
                        const unsigned q2 = (q1 * 205u) >> 10;
                        const unsigned r1 = q1 - ((q2 << 2) + q2);
                        const unsigned r2 = q2;

                        const unsigned digits[3]{r2, r1, r0};
                        const std::size_t trit_base = c + static_cast<std::size_t>(byte_pos) * 3u;

                        for (std::size_t k = 0u; k < 3u; ++k) {
                            const unsigned d = digits[k];
                            if (d != 2u) {
                                const std::size_t col = trit_base + k;
                                const std::size_t w_idx = col / 64u;
                                const unsigned bit_idx = static_cast<unsigned>(col % 64u);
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
#endif

                for (; b_idx < needed_bytes_per_row && c < cols; ++b_idx) {
                    const uint8_t code = b5_row[b_idx];
                    if (code >= kPentaryVetoCode) {
                        return false;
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
                            const std::size_t w_idx = c / 64u;
                            const unsigned bit_idx = static_cast<unsigned>(c % 64u);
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
        constexpr std::size_t kWordsPerRow = (kCols + 63u) / 64u;

        const std::size_t num_tiles = (num_monoliths + kTileRows - 1u) / kTileRows;
        out_mat.tiles.reserve(num_tiles);

        for (std::size_t t_idx = 0u; t_idx < num_tiles; ++t_idx) {
            const std::size_t r_begin = t_idx * kTileRows;
            const std::size_t r_count = std::min<std::size_t>(kTileRows, num_monoliths - r_begin);

            ZvdLgz4Tile tile;
            tile.row_begin = r_begin;
            tile.row_count = r_count;
            tile.nz_masks.assign(r_count * kWordsPerRow, 0ULL);
            tile.row_quad_offsets.assign(r_count + 1u, 0u);
            tile.row_kirchhoff_sums.assign(r_count, 0);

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

                    for (std::size_t b_idx = 0u; b_idx < kLayerBytes; ++b_idx) {
                        const uint8_t code = layer_ptr[b_idx];
                        if (code >= kPentaryVetoCode) {
                            return false;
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
                            return false; // ASIL-D veto: 167th byte carries only 2 trits
                        }

                        const std::size_t lane_count = is_last_byte ? 2u : 3u;
                        const unsigned digits[3]{r0, r1, r2};
                        const std::size_t trit_base = col_base + b_idx * 3u;

                        for (std::size_t k = 0u; k < lane_count; ++k) {
                            const unsigned d = digits[k];
                            if (d != 2u) {
                                const std::size_t col = trit_base + k;
                                const std::size_t w_idx = col / 64u;
                                const unsigned bit_idx = static_cast<unsigned>(col % 64u);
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

                if (q_bits > 0u) {
                    tile.quad_bytes.push_back(static_cast<uint8_t>(q_acc & 0xFFULL));
                }
                tile.row_kirchhoff_sums[lr] = static_cast<int32_t>(k_sum);
            }
            tile.row_quad_offsets[r_count] = tile.quad_bytes.size();
            out_mat.tiles.push_back(std::move(tile));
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
#include <cstring>
#include <mutex>

namespace zvd::accel120 {

inline constexpr std::size_t kBatchTile = 64u;
// Safe upper bound for direct signed shift-weight int16_t accumulation:
// 63 pairs = 126 non-zero elements -> 126 * 2 * 128 = 32256 <= 32767.
inline constexpr std::size_t kMaxInt16SafePairs = 63u;
inline constexpr std::size_t kMaxInt16SafeSignedNz = 126u;

namespace detail {

inline constexpr int16_t quad_to_signed_weight(uint8_t q_code) noexcept {
    const unsigned q = static_cast<unsigned>(q_code & 0x03u);
    return static_cast<int16_t>(q - 2u + (q >> 1));
}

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

        for (; c + 16u <= cols; c += 16u) {
            for (std::size_t blk = 0u; blk < kBatchTile; blk += 16u) {
                __m128i rows[16];
                for (std::size_t r = 0u; r < 16u; ++r) {
                    const int8_t* src = x_batch + (b_begin + blk + r) * cols + c;
                    rows[r] = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
                }

                // Pack 16 rows (16B each) into 4 ZMM registers (4 rows per ZMM).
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
                        reinterpret_cast<__m128i*>(x_t + (c + col_idx) * kBatchTile + blk),
                        lane);
                };

                // t0: columns {0, 1, 4, 5}
                store_col(0u, _mm512_extracti32x4_epi32(t0, 0));
                store_col(1u, _mm512_extracti32x4_epi32(t0, 1));
                store_col(4u, _mm512_extracti32x4_epi32(t0, 2));
                store_col(5u, _mm512_extracti32x4_epi32(t0, 3));

                // t1: columns {8, 9, 12, 13}
                store_col(8u,  _mm512_extracti32x4_epi32(t1, 0));
                store_col(9u,  _mm512_extracti32x4_epi32(t1, 1));
                store_col(12u, _mm512_extracti32x4_epi32(t1, 2));
                store_col(13u, _mm512_extracti32x4_epi32(t1, 3));

                // t2: columns {2, 3, 6, 7}
                store_col(2u, _mm512_extracti32x4_epi32(t2, 0));
                store_col(3u, _mm512_extracti32x4_epi32(t2, 1));
                store_col(6u, _mm512_extracti32x4_epi32(t2, 2));
                store_col(7u, _mm512_extracti32x4_epi32(t2, 3));

                // t3: columns {10, 11, 14, 15}
                store_col(10u, _mm512_extracti32x4_epi32(t3, 0));
                store_col(11u, _mm512_extracti32x4_epi32(t3, 1));
                store_col(14u, _mm512_extracti32x4_epi32(t3, 2));
                store_col(15u, _mm512_extracti32x4_epi32(t3, 3));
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

// Temporary AVX2 compatibility bridge until Sections 3.2 and 4.1 switch to uint8_t VNNI.
inline void transpose_batch_slice_i16(const int8_t* x_batch,
                                      std::size_t b_begin,
                                      std::size_t lane_count,
                                      std::size_t cols,
                                      int16_t* x_t) noexcept {
    if (lane_count == kBatchTile) {
        std::size_t c = 0u;
#if defined(__AVX2__)
        for (; c + 8u <= cols; c += 8u) {
            for (std::size_t blk = 0u; blk < kBatchTile; blk += 8u) {
                __m128i rows_i16[8];
                for (std::size_t k = 0u; k < 8u; ++k) {
                    const int8_t* src = x_batch + (b_begin + blk + k) * cols + c;
                    const __m128i v8 = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(src));
                    rows_i16[k] = _mm_cvtepi8_epi16(v8);
                }

                const __m128i t0 = _mm_unpacklo_epi16(rows_i16[0], rows_i16[1]);
                const __m128i t1 = _mm_unpackhi_epi16(rows_i16[0], rows_i16[1]);
                const __m128i t2 = _mm_unpacklo_epi16(rows_i16[2], rows_i16[3]);
                const __m128i t3 = _mm_unpackhi_epi16(rows_i16[2], rows_i16[3]);
                const __m128i t4 = _mm_unpacklo_epi16(rows_i16[4], rows_i16[5]);
                const __m128i t5 = _mm_unpackhi_epi16(rows_i16[4], rows_i16[5]);
                const __m128i t6 = _mm_unpacklo_epi16(rows_i16[6], rows_i16[7]);
                const __m128i t7 = _mm_unpackhi_epi16(rows_i16[6], rows_i16[7]);

                const __m128i u0 = _mm_unpacklo_epi32(t0, t2);
                const __m128i u1 = _mm_unpackhi_epi32(t0, t2);
                const __m128i u2 = _mm_unpacklo_epi32(t1, t3);
                const __m128i u3 = _mm_unpackhi_epi32(t1, t3);
                const __m128i u4 = _mm_unpacklo_epi32(t4, t6);
                const __m128i u5 = _mm_unpackhi_epi32(t4, t6);
                const __m128i u6 = _mm_unpacklo_epi32(t5, t7);
                const __m128i u7 = _mm_unpackhi_epi32(t5, t7);

                const __m128i cols_out[8]{
                    _mm_unpacklo_epi64(u0, u4),
                    _mm_unpackhi_epi64(u0, u4),
                    _mm_unpacklo_epi64(u1, u5),
                    _mm_unpackhi_epi64(u1, u5),
                    _mm_unpacklo_epi64(u2, u6),
                    _mm_unpackhi_epi64(u2, u6),
                    _mm_unpacklo_epi64(u3, u7),
                    _mm_unpackhi_epi64(u3, u7),
                };

                for (std::size_t col_off = 0u; col_off < 8u; ++col_off) {
                    int16_t* dst = x_t + (c + col_off) * kBatchTile + blk;
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), cols_out[col_off]);
                }
            }
        }
#endif
        for (; c < cols; ++c) {
            int16_t* dst_col = x_t + c * kBatchTile;
            for (std::size_t k = 0u; k < kBatchTile; ++k) {
                dst_col[k] = static_cast<int16_t>(x_batch[(b_begin + k) * cols + c]);
            }
        }
        return;
    }

    for (std::size_t c = 0u; c < cols; ++c) {
        int16_t* dst_col = x_t + c * kBatchTile;
        for (std::size_t k = 0u; k < lane_count; ++k) {
            dst_col[k] = static_cast<int16_t>(x_batch[(b_begin + k) * cols + c]);
        }
        for (std::size_t k = lane_count; k < kBatchTile; ++k) {
            dst_col[k] = 0;
        }
    }
}

} // namespace detail
} // namespace zvd::accel120

// === END OF SECTION 3.1 ===
// ============================================================================
// SECTION 3.2: BRANCHLESS ZERO-BIAS SIMD KERNEL - VNNI DPBUSD & TILE EVAL
// ============================================================================
namespace zvd::accel120::detail {

#if defined(__AVX512BW__) && defined(__AVX2__)
inline void flush_i16_pair_x32_avx512(__m512i& vacc_a,
                                    __m512i& vacc_b,
                                    int32_t* dst_i32_32) noexcept {
    const __m512i vsum = _mm512_add_epi16(vacc_a, vacc_b);
    const __m256i lo16 = _mm512_castsi512_si256(vsum);
    const __m256i hi16 = _mm512_extracti64x4_epi64(vsum, 1);

    const __m512i lo32 = _mm512_cvtepi16_epi32(lo16);
    const __m512i hi32 = _mm512_cvtepi16_epi32(hi16);

    const __m512i cur_lo = _mm512_load_si512(reinterpret_cast<const void*>(dst_i32_32));
    const __m512i cur_hi = _mm512_load_si512(reinterpret_cast<const void*>(dst_i32_32 + 16u));

    _mm512_store_si512(reinterpret_cast<void*>(dst_i32_32), _mm512_add_epi32(cur_lo, lo32));
    _mm512_store_si512(reinterpret_cast<void*>(dst_i32_32 + 16u), _mm512_add_epi32(cur_hi, hi32));

    vacc_a = _mm512_setzero_si512();
    vacc_b = _mm512_setzero_si512();
}
#elif defined(__AVX2__)
inline void flush_i16_pair_x16_avx2(__m256i& vacc_a,
                                    __m256i& vacc_b,
                                    int32_t* dst_i32_16) noexcept {
    const __m256i vsum = _mm256_add_epi16(vacc_a, vacc_b);
    const __m128i lo16 = _mm256_castsi256_si128(vsum);
    const __m128i hi16 = _mm256_extracti128_si256(vsum, 1);

    const __m256i lo32 = _mm256_cvtepi16_epi32(lo16);
    const __m256i hi32 = _mm256_cvtepi16_epi32(hi16);

    const __m256i cur_lo = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst_i32_16));
    const __m256i cur_hi = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst_i32_16 + 8u));

    _mm256_store_si256(reinterpret_cast<__m256i*>(dst_i32_16), _mm256_add_epi32(cur_lo, lo32));
    _mm256_store_si256(reinterpret_cast<__m256i*>(dst_i32_16 + 8u), _mm256_add_epi32(cur_hi, hi32));

    vacc_a = _mm256_setzero_si256();
    vacc_b = _mm256_setzero_si256();
}
#endif

// Evaluates a single L1d tile over a pre-transposed uint8_t (+128 bias) batch slice
// using AVX-512 VNNI (_mm512_dpbusd_epi32) + Kirchhoff -128 * row_kirchhoff_sum correction.
inline void eval_tile_transposed_slice(const ZvdLgz4Matrix& mat,
                                       const ZvdLgz4Tile& tile,
                                       const uint8_t* x_t,
                                       std::size_t b_begin,
                                       std::size_t lane_count,
                                       int32_t* y_batch) noexcept {
    const std::size_t cols = mat.cols;
    const std::size_t rows = mat.rows;
    const std::size_t words_per_row = (cols + 63u) / 64u;

    for (std::size_t lr = 0u; lr < tile.row_count; ++lr) {
        const std::size_t global_r = tile.row_begin + lr;
        const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
        const std::size_t q_start = tile.row_quad_offsets[lr];
        const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
        const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
        const std::size_t q_avail = q_end - q_start;

        alignas(64) int32_t row_acc32[kBatchTile]{};
        std::size_t nz_idx = 0u;

        auto fetch_q_code = [&](std::size_t idx) noexcept -> uint8_t {
            const std::size_t byte_pos = idx >> 2u;
            if (byte_pos >= q_avail) {
                return 0u;
            }
            return static_cast<uint8_t>((q_ptr[byte_pos] >> ((idx & 3u) << 1u)) & 0x03u);
        };

#if defined(__AVX512VNNI__) && defined(__AVX512BW__) && defined(__AVX512F__)
        if (lane_count == kBatchTile) {
            __m512i vacc[4]{
                _mm512_setzero_si512(),
                _mm512_setzero_si512(),
                _mm512_setzero_si512(),
                _mm512_setzero_si512(),
            };

            for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                uint64_t mask = mask_row[w_idx];
                const std::size_t col_base = w_idx * 64u;

                while (mask != 0ULL) {
                    std::size_t cols_grp[4]{cols, cols, cols, cols};
                    int8_t w_grp[4]{0, 0, 0, 0};
                    std::size_t n_grp = 0u;

                    while (n_grp < 4u && mask != 0ULL) {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                        mask &= (mask - 1ULL);
                        const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                        const uint8_t q_code = fetch_q_code(nz_idx++);
                        if (col < cols) {
                            cols_grp[n_grp] = col;
                            w_grp[n_grp] = static_cast<int8_t>(quad_to_signed_weight(q_code));
                            ++n_grp;
                        }
                    }

                    if (n_grp == 0u) {
                        continue;
                    }

                    const uint32_t w_pack32 =
                        (static_cast<uint32_t>(static_cast<uint8_t>(w_grp[0])) << 0u) |
                        (static_cast<uint32_t>(static_cast<uint8_t>(w_grp[1])) << 8u) |
                        (static_cast<uint32_t>(static_cast<uint8_t>(w_grp[2])) << 16u) |
                        (static_cast<uint32_t>(static_cast<uint8_t>(w_grp[3])) << 24u);
                    const __m512i vw = _mm512_set1_epi32(static_cast<int32_t>(w_pack32));

                    const uint8_t* p0 = x_t + cols_grp[0] * kBatchTile;
                    const uint8_t* p1 = (n_grp > 1u) ? (x_t + cols_grp[1] * kBatchTile) : p0;
                    const uint8_t* p2 = (n_grp > 2u) ? (x_t + cols_grp[2] * kBatchTile) : p0;
                    const uint8_t* p3 = (n_grp > 3u) ? (x_t + cols_grp[3] * kBatchTile) : p0;

                    for (std::size_t chunk = 0u; chunk < 4u; ++chunk) {
                        const std::size_t off = chunk * 16u;
                        const __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p0 + off));
                        const __m128i v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p1 + off));
                        const __m128i v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p2 + off));
                        const __m128i v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p3 + off));

                        const __m128i t01_lo = _mm_unpacklo_epi8(v0, v1);
                        const __m128i t01_hi = _mm_unpackhi_epi8(v0, v1);
                        const __m128i t23_lo = _mm_unpacklo_epi8(v2, v3);
                        const __m128i t23_hi = _mm_unpackhi_epi8(v2, v3);

                        const __m128i q0 = _mm_unpacklo_epi16(t01_lo, t23_lo);
                        const __m128i q1 = _mm_unpackhi_epi16(t01_lo, t23_lo);
                        const __m128i q2 = _mm_unpacklo_epi16(t01_hi, t23_hi);
                        const __m128i q3 = _mm_unpackhi_epi16(t01_hi, t23_hi);

                        const __m256i lo256 = _mm256_set_m128i(q1, q0);
                        const __m256i hi256 = _mm256_set_m128i(q3, q2);
                        const __m512i vx_interleaved =
                            _mm512_inserti64x4(_mm512_castsi256_si512(lo256), hi256, 1);

                        vacc[chunk] = _mm512_dpbusd_epi32(vacc[chunk], vx_interleaved, vw);
                    }
                }
            }

            const int32_t k_sum = (lr < tile.row_kirchhoff_sums.size())
                ? tile.row_kirchhoff_sums[lr]
                : 0;
            const __m512i v_corr = _mm512_set1_epi32(128 * k_sum);
            for (std::size_t chunk = 0u; chunk < 4u; ++chunk) {
                vacc[chunk] = _mm512_sub_epi32(vacc[chunk], v_corr);
                _mm512_store_si512(reinterpret_cast<void*>(row_acc32 + chunk * 16u), vacc[chunk]);
            }

            for (std::size_t k = 0u; k < kBatchTile; ++k) {
                y_batch[(b_begin + k) * rows + global_r] += row_acc32[k];
            }
            continue;
        }
#endif

        // Portable / AVX2 fallback with exact uint8_t (+128 bias) -> int32_t accumulation.
        for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
            uint64_t mask = mask_row[w_idx];
            const std::size_t col_base = w_idx * 64u;

            while (mask != 0ULL) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                mask &= (mask - 1ULL);

                const uint8_t q_code = fetch_q_code(nz_idx++);
                if (col >= cols) {
                    continue;
                }

                const int32_t w32 = static_cast<int32_t>(quad_to_signed_weight(q_code));
                const uint8_t* x_col = x_t + col * kBatchTile;
                for (std::size_t k = 0u; k < lane_count; ++k) {
                    const int32_t x_signed = static_cast<int32_t>(x_col[k]) - 128;
                    row_acc32[k] += w32 * x_signed;
                }
            }
        }

        for (std::size_t k = 0u; k < lane_count; ++k) {
            y_batch[(b_begin + k) * rows + global_r] += row_acc32[k];
        }
    }
}

// Compatibility overload while SECTION 4.1 still passes int16_t transposed slices.
inline void eval_tile_transposed_slice(const ZvdLgz4Matrix& mat,
                                       const ZvdLgz4Tile& tile,
                                       const int16_t* x_t,
                                       std::size_t b_begin,
                                       std::size_t lane_count,
                                       int32_t* y_batch) noexcept {
    const std::size_t cols = mat.cols;
    const std::size_t rows = mat.rows;
    const std::size_t words_per_row = (cols + 63u) / 64u;

    for (std::size_t lr = 0u; lr < tile.row_count; ++lr) {
        const std::size_t global_r = tile.row_begin + lr;
        const uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;
        const std::size_t q_start = tile.row_quad_offsets[lr];
        const std::size_t q_end = tile.row_quad_offsets[lr + 1u];
        const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
        const std::size_t q_avail = q_end - q_start;

        alignas(64) int32_t row_acc32[kBatchTile]{};
        std::size_t nz_idx = 0u;
        std::size_t nz_since_flush = 0u;

#if defined(__AVX512BW__) && defined(__AVX2__)
        __m512i vacc0_a = _mm512_setzero_si512();
        __m512i vacc0_b = _mm512_setzero_si512();
        __m512i vacc1_a = _mm512_setzero_si512();
        __m512i vacc1_b = _mm512_setzero_si512();
#elif defined(__AVX2__)
        __m256i vacc0_a = _mm256_setzero_si256();
        __m256i vacc0_b = _mm256_setzero_si256();
        __m256i vacc1_a = _mm256_setzero_si256();
        __m256i vacc1_b = _mm256_setzero_si256();
        __m256i vacc2_a = _mm256_setzero_si256();
        __m256i vacc2_b = _mm256_setzero_si256();
        __m256i vacc3_a = _mm256_setzero_si256();
        __m256i vacc3_b = _mm256_setzero_si256();
#endif

        auto fetch_q_code = [&](std::size_t idx) noexcept -> uint8_t {
            const std::size_t byte_pos = idx >> 2u;
            if (byte_pos >= q_avail) {
                return 0u;
            }
            return static_cast<uint8_t>((q_ptr[byte_pos] >> ((idx & 3u) << 1u)) & 0x03u);
        };

        for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
            uint64_t mask = mask_row[w_idx];
            const std::size_t col_base = w_idx * 64u;

            while (mask != 0ULL) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                mask &= (mask - 1ULL);

                const uint8_t q_code = fetch_q_code(nz_idx++);
                if (col >= cols) {
                    continue;
                }

                const int16_t w = quad_to_signed_weight(q_code);
                const int16_t* x_col = x_t + col * kBatchTile;

#if defined(__AVX512BW__) && defined(__AVX2__)
                if (lane_count == kBatchTile) {
                    const __m512i vw = _mm512_set1_epi16(w);
                    vacc0_a = _mm512_add_epi16(vacc0_a, _mm512_mullo_epi16(
                        _mm512_loadu_si512(reinterpret_cast<const void*>(x_col)), vw));
                    vacc1_a = _mm512_add_epi16(vacc1_a, _mm512_mullo_epi16(
                        _mm512_loadu_si512(reinterpret_cast<const void*>(x_col + 32u)), vw));
                    ++nz_since_flush;
                    if (nz_since_flush >= kMaxInt16SafeSignedNz) {
                        flush_i16_pair_x32_avx512(vacc0_a, vacc0_b, row_acc32);
                        flush_i16_pair_x32_avx512(vacc1_a, vacc1_b, row_acc32 + 32u);
                        nz_since_flush = 0u;
                    }
                    continue;
                }
#elif defined(__AVX2__)
                if (lane_count == kBatchTile) {
                    const __m256i vw = _mm256_set1_epi16(w);
                    vacc0_a = _mm256_add_epi16(vacc0_a, _mm256_mullo_epi16(
                        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col)), vw));
                    vacc1_a = _mm256_add_epi16(vacc1_a, _mm256_mullo_epi16(
                        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col + 16u)), vw));
                    vacc2_a = _mm256_add_epi16(vacc2_a, _mm256_mullo_epi16(
                        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col + 32u)), vw));
                    vacc3_a = _mm256_add_epi16(vacc3_a, _mm256_mullo_epi16(
                        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col + 48u)), vw));
                    ++nz_since_flush;
                    if (nz_since_flush >= kMaxInt16SafeSignedNz) {
                        flush_i16_pair_x16_avx2(vacc0_a, vacc0_b, row_acc32);
                        flush_i16_pair_x16_avx2(vacc1_a, vacc1_b, row_acc32 + 16u);
                        flush_i16_pair_x16_avx2(vacc2_a, vacc2_b, row_acc32 + 32u);
                        flush_i16_pair_x16_avx2(vacc3_a, vacc3_b, row_acc32 + 48u);
                        nz_since_flush = 0u;
                    }
                    continue;
                }
#endif
                const int32_t w32 = static_cast<int32_t>(w);
                for (std::size_t k = 0u; k < lane_count; ++k) {
                    row_acc32[k] += w32 * static_cast<int32_t>(x_col[k]);
                }
            }
        }

#if defined(__AVX512BW__) && defined(__AVX2__)
        if (lane_count == kBatchTile && nz_since_flush > 0u) {
            flush_i16_pair_x32_avx512(vacc0_a, vacc0_b, row_acc32);
            flush_i16_pair_x32_avx512(vacc1_a, vacc1_b, row_acc32 + 32u);
        }
#elif defined(__AVX2__)
        if (lane_count == kBatchTile && nz_since_flush > 0u) {
            flush_i16_pair_x16_avx2(vacc0_a, vacc0_b, row_acc32);
            flush_i16_pair_x16_avx2(vacc1_a, vacc1_b, row_acc32 + 16u);
            flush_i16_pair_x16_avx2(vacc2_a, vacc2_b, row_acc32 + 32u);
            flush_i16_pair_x16_avx2(vacc3_a, vacc3_b, row_acc32 + 48u);
        }
#endif

        for (std::size_t k = 0u; k < lane_count; ++k) {
            y_batch[(b_begin + k) * rows + global_r] += row_acc32[k];
        }
    }
}

} // namespace zvd::accel120::detail

// === END OF SECTION 3.2 ===
// ============================================================================
// SECTION 4.1: BATCH DRIVER - GEMV FAST-PATH & VNNI COLLAPSE(2) EVALUATOR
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
                    const uint8_t* q_ptr = tile.quad_bytes.data() + q_start;
                    const std::size_t q_avail = q_end - q_start;

                    int32_t acc = 0;
                    std::size_t nz_idx = 0u;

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
                                    const int32_t w32 = static_cast<int32_t>(detail::quad_to_signed_weight(q_code));
                                    acc += w32 * static_cast<int32_t>(x_batch[col]);
                                }
                                ++grp;
                            }
                        }
                    }
                    y_batch[global_r] = acc;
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

                            const int32_t w32 = static_cast<int32_t>(detail::quad_to_signed_weight(q_code));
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

        constexpr std::size_t kStackCapBytes = 131072u;
        alignas(64) uint8_t x_t_stack[kStackCapBytes];
        std::vector<uint8_t> x_t_heap;
        uint8_t* x_t_all = x_t_stack;
        if (total_xt_bytes > kStackCapBytes) {
            x_t_heap.resize(total_xt_bytes);
            x_t_all = x_t_heap.data();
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
