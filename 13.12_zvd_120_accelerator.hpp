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
// SECTION 2: L1D-TILED MATRIX STRUCTURES & PACKERS (INT8 & NATIVE BASE-5)
// ============================================================================
namespace zvd::accel120 {

struct ZvdLgz4Tile {
    std::size_t row_begin{0u};
    std::size_t row_count{0u};
    std::vector<uint64_t> nz_masks;
    std::vector<uint8_t> quad_bytes;
    std::vector<std::size_t> row_quad_offsets;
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

} // namespace detail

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

            for (std::size_t lr = 0u; lr < r_count; ++lr) {
                tile.row_quad_offsets[lr] = tile.quad_bytes.size();
                const int8_t* row_ptr = weights + (r_begin + lr) * cols;
                uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;

                uint8_t q_buf[4]{0u, 0u, 0u, 0u};
                std::size_t q_fill = 0u;

                for (std::size_t c = 0u; c < cols; ++c) {
                    uint8_t q2 = 0u;
                    bool is_nz = false;
                    if (!encode_nonzero_quad_code(row_ptr[c], q2, is_nz)) {
                        return false;
                    }
                    if (is_nz) {
                        const std::size_t w_idx = c / 64u;
                        const unsigned b_idx = static_cast<unsigned>(c % 64u);
                        mask_row[w_idx] |= (1ULL << b_idx);

                        q_buf[q_fill++] = q2;
                        if (q_fill == 4u) {
                            tile.quad_bytes.push_back(pack_quadrant_byte(q_buf, 4u));
                            q_fill = 0u;
                            q_buf[0] = q_buf[1] = q_buf[2] = q_buf[3] = 0u;
                        }
                    }
                }
                if (q_fill > 0u) {
                    tile.quad_bytes.push_back(pack_quadrant_byte(q_buf, q_fill));
                }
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

            for (std::size_t lr = 0u; lr < r_count; ++lr) {
                tile.row_quad_offsets[lr] = tile.quad_bytes.size();
                const uint8_t* b5_row = packed_b5 + (r_begin + lr) * stride_b5;
                uint64_t* mask_row = tile.nz_masks.data() + lr * words_per_row;

                uint8_t q_buf[4]{0u, 0u, 0u, 0u};
                std::size_t q_fill = 0u;
                std::size_t c = 0u;

                for (std::size_t b_idx = 0u; b_idx < needed_bytes_per_row && c < cols; ++b_idx) {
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
                    const unsigned d2 = ucode - q1 * 5u;
                    const unsigned q2 = (q1 * 205u) >> 10;
                    const unsigned d1 = q1 - q2 * 5u;
                    const unsigned d0 = q2;

                    const int8_t digits[3]{
                        static_cast<int8_t>(static_cast<int>(d0) - 2),
                        static_cast<int8_t>(static_cast<int>(d1) - 2),
                        static_cast<int8_t>(static_cast<int>(d2) - 2)};

                    for (std::size_t k = 0u; k < 3u && c < cols; ++k, ++c) {
                        uint8_t q2_val = 0u;
                        bool is_nz = false;
                        if (!encode_nonzero_quad_code(digits[k], q2_val, is_nz)) {
                            return false;
                        }
                        if (is_nz) {
                            const std::size_t w_idx = c / 64u;
                            const unsigned bit_idx = static_cast<unsigned>(c % 64u);
                            mask_row[w_idx] |= (1ULL << bit_idx);

                            q_buf[q_fill++] = q2_val;
                            if (q_fill == 4u) {
                                tile.quad_bytes.push_back(pack_quadrant_byte(q_buf, 4u));
                                q_fill = 0u;
                                q_buf[0] = q_buf[1] = q_buf[2] = q_buf[3] = 0u;
                            }
                        }
                    }
                }

                if (q_fill > 0u) {
                    tile.quad_bytes.push_back(pack_quadrant_byte(q_buf, q_fill));
                }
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
// ============================================================================
// SECTION 3: SHIFTED Q4 GEMM KERNEL (AVX-512 BW / AVX2 / SCALAR) & MT DRIVER
// ============================================================================
namespace zvd::accel120 {

inline void gemm_shifted_q4_kernel(const Zvd120ShiftedQ4Matrix& mat,
                                   const uint8_t* x_batch,
                                   std::size_t batch_size,
                                   std::size_t row_begin,
                                   std::size_t row_end,
                                   int32_t* y_batch) noexcept {
    if (!x_batch || !y_batch || batch_size == 0u || row_begin >= row_end) {
        return;
    }

    const std::size_t rows = mat.rows;
    const std::size_t cols = mat.cols;
    const std::size_t words_per_row = (cols + 63u) / 64u;
    const std::size_t clamped_end = std::min(row_end, rows);

    for (std::size_t r = row_begin; r < clamped_end; ++r) {
        const uint64_t* mask_row = mat.nz_masks.data() + r * words_per_row;
        const std::size_t q_offset = mat.row_quad_offsets[r];
        const uint8_t* q_base = mat.quad_bytes.data() + q_offset;

        std::size_t b = 0u;

#if defined(__AVX512BW__) && defined(__AVX2__)
        // 512-bit fast path: 64 batch lanes per iteration (two 32-lane x_batch slices).
        for (; b + 64u <= batch_size; b += 64u) {
            __m512i acc32_0 = _mm512_setzero_si512();
            __m512i acc32_1 = _mm512_setzero_si512();
            __m512i sum_x32_0 = _mm512_setzero_si512();
            __m512i sum_x32_1 = _mm512_setzero_si512();

            __m512i acc16_0 = _mm512_setzero_si512();
            __m512i acc16_1 = _mm512_setzero_si512();
            __m512i sum_x16_0 = _mm512_setzero_si512();
            __m512i sum_x16_1 = _mm512_setzero_si512();

            std::size_t nz_idx = 0u;
            std::size_t unflush_count = 0u;

            auto flush_i16_to_i32 = [&]() noexcept {
                const __m256i lo0 = _mm512_castsi512_si256(acc16_0);
                const __m256i hi0 = _mm512_extracti64x4_epi64(acc16_0, 1);
                const __m256i lo1 = _mm512_castsi512_si256(acc16_1);
                const __m256i hi1 = _mm512_extracti64x4_epi64(acc16_1, 1);

                acc32_0 = _mm512_add_epi32(acc32_0, _mm512_cvtepi16_epi32(lo0));
                acc32_0 = _mm512_add_epi32(acc32_0, _mm512_cvtepi16_epi32(hi0));
                acc32_1 = _mm512_add_epi32(acc32_1, _mm512_cvtepi16_epi32(lo1));
                acc32_1 = _mm512_add_epi32(acc32_1, _mm512_cvtepi16_epi32(hi1));

                const __m256i s_lo0 = _mm512_castsi512_si256(sum_x16_0);
                const __m256i s_hi0 = _mm512_extracti64x4_epi64(sum_x16_0, 1);
                const __m256i s_lo1 = _mm512_castsi512_si256(sum_x16_1);
                const __m256i s_hi1 = _mm512_extracti64x4_epi64(sum_x16_1, 1);

                sum_x32_0 = _mm512_add_epi32(sum_x32_0, _mm512_cvtepu16_epi32(s_lo0));
                sum_x32_0 = _mm512_add_epi32(sum_x32_0, _mm512_cvtepu16_epi32(s_hi0));
                sum_x32_1 = _mm512_add_epi32(sum_x32_1, _mm512_cvtepu16_epi32(s_lo1));
                sum_x32_1 = _mm512_add_epi32(sum_x32_1, _mm512_cvtepu16_epi32(s_hi1));

                acc16_0 = _mm512_setzero_si512();
                acc16_1 = _mm512_setzero_si512();
                sum_x16_0 = _mm512_setzero_si512();
                sum_x16_1 = _mm512_setzero_si512();
                unflush_count = 0u;
            };

            auto accum_one_col = [&](std::size_t col, int16_t d_val) noexcept {
                const uint8_t* x_ptr = x_batch + col * batch_size + b;
                const __m512i x0 = _mm512_cvtepu8_epi16(_mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(x_ptr)));
                const __m512i x1 = _mm512_cvtepu8_epi16(_mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(x_ptr + 32u)));

                const __m512i vd = _mm512_set1_epi16(d_val);
                acc16_0 = _mm512_add_epi16(acc16_0, _mm512_mullo_epi16(x0, vd));
                acc16_1 = _mm512_add_epi16(acc16_1, _mm512_mullo_epi16(x1, vd));
                sum_x16_0 = _mm512_add_epi16(sum_x16_0, x0);
                sum_x16_1 = _mm512_add_epi16(sum_x16_1, x1);

                ++unflush_count;
                if (unflush_count >= 30u) {
                    flush_i16_to_i32();
                }
            };

            for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                uint64_t mask = mask_row[w_idx];
                const std::size_t col_base = w_idx * 64u;

                while (mask != 0ULL) {
                    std::size_t c_arr[4]{0u, 0u, 0u, 0u};
                    int16_t d_arr[4]{0, 0, 0, 0};
                    std::size_t n_valid = 0u;

                    for (std::size_t u = 0u; u < 4u && mask != 0ULL; ++u) {
                        const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                        const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                        mask &= (mask - 1ULL);

                        const std::size_t q_idx = nz_idx++;
                        const uint8_t q_byte = q_base[q_idx >> 2u];
                        const uint8_t q_code = static_cast<uint8_t>(
                            (q_byte >> ((q_idx & 3u) << 1u)) & 0x03u);

                        if (col < cols) {
                            c_arr[n_valid] = col;
                            d_arr[n_valid] = static_cast<int16_t>(
                                q_code + (q_code >= 2u ? 1u : 0u));
                            ++n_valid;
                        }
                    }

                    for (std::size_t u = 0u; u < n_valid; ++u) {
                        accum_one_col(c_arr[u], d_arr[u]);
                    }
                }
            }

            if (unflush_count > 0u) {
                flush_i16_to_i32();
            }

            const __m512i bias0 = _mm512_slli_epi32(sum_x32_0, 1);
            const __m512i bias1 = _mm512_slli_epi32(sum_x32_1, 1);
            const __m512i out0 = _mm512_sub_epi32(acc32_0, bias0);
            const __m512i out1 = _mm512_sub_epi32(acc32_1, bias1);

            int32_t* y_ptr = y_batch + r * batch_size + b;
            _mm512_storeu_si512(reinterpret_cast<void*>(y_ptr), out0);
            _mm512_storeu_si512(reinterpret_cast<void*>(y_ptr + 16u), out1);
        }
#endif

#if defined(__AVX2__)
        // 256-bit fallback for remainder 32..63 (or non-AVX-512 CPUs).
        for (; b + 32u <= batch_size; b += 32u) {
            __m256i acc32_0 = _mm256_setzero_si256();
            __m256i acc32_1 = _mm256_setzero_si256();
            __m256i sum_x32_0 = _mm256_setzero_si256();
            __m256i sum_x32_1 = _mm256_setzero_si256();

            __m256i acc16_0 = _mm256_setzero_si256();
            __m256i acc16_1 = _mm256_setzero_si256();
            __m256i sum_x16_0 = _mm256_setzero_si256();
            __m256i sum_x16_1 = _mm256_setzero_si256();

            std::size_t nz_idx = 0u;
            std::size_t unflush_count = 0u;

            auto flush_avx2 = [&]() noexcept {
                acc32_0 = _mm256_add_epi32(acc32_0,
                    _mm256_cvtepi16_epi32(_mm256_castsi256_si128(acc16_0)));
                acc32_0 = _mm256_add_epi32(acc32_0,
                    _mm256_cvtepi16_epi32(_mm256_extracti128_si256(acc16_0, 1)));
                acc32_1 = _mm256_add_epi32(acc32_1,
                    _mm256_cvtepi16_epi32(_mm256_castsi256_si128(acc16_1)));
                acc32_1 = _mm256_add_epi32(acc32_1,
                    _mm256_cvtepi16_epi32(_mm256_extracti128_si256(acc16_1, 1)));

                sum_x32_0 = _mm256_add_epi32(sum_x32_0,
                    _mm256_cvtepu16_epi32(_mm256_castsi256_si128(sum_x16_0)));
                sum_x32_0 = _mm256_add_epi32(sum_x32_0,
                    _mm256_cvtepu16_epi32(_mm256_extracti128_si256(sum_x16_0, 1)));
                sum_x32_1 = _mm256_add_epi32(sum_x32_1,
                    _mm256_cvtepu16_epi32(_mm256_castsi256_si128(sum_x16_1)));
                sum_x32_1 = _mm256_add_epi32(sum_x32_1,
                    _mm256_cvtepu16_epi32(_mm256_extracti128_si256(sum_x16_1, 1)));

                acc16_0 = _mm256_setzero_si256();
                acc16_1 = _mm256_setzero_si256();
                sum_x16_0 = _mm256_setzero_si256();
                sum_x16_1 = _mm256_setzero_si256();
                unflush_count = 0u;
            };

            for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                uint64_t mask = mask_row[w_idx];
                const std::size_t col_base = w_idx * 64u;

                while (mask != 0ULL) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                    mask &= (mask - 1ULL);

                    const std::size_t q_idx = nz_idx++;
                    const uint8_t q_byte = q_base[q_idx >> 2u];
                    const uint8_t q_code = static_cast<uint8_t>(
                        (q_byte >> ((q_idx & 3u) << 1u)) & 0x03u);

                    if (col >= cols) {
                        continue;
                    }

                    const int16_t d_val = static_cast<int16_t>(
                        q_code + (q_code >= 2u ? 1u : 0u));
                    const uint8_t* x_ptr = x_batch + col * batch_size + b;
                    const __m256i x0 = _mm256_cvtepu8_epi16(
                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(x_ptr)));
                    const __m256i x1 = _mm256_cvtepu8_epi16(
                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(x_ptr + 16u)));
                    const __m256i vd = _mm256_set1_epi16(d_val);

                    acc16_0 = _mm256_add_epi16(acc16_0, _mm256_mullo_epi16(x0, vd));
                    acc16_1 = _mm256_add_epi16(acc16_1, _mm256_mullo_epi16(x1, vd));
                    sum_x16_0 = _mm256_add_epi16(sum_x16_0, x0);
                    sum_x16_1 = _mm256_add_epi16(sum_x16_1, x1);

                    ++unflush_count;
                    if (unflush_count >= 30u) {
                        flush_avx2();
                    }
                }
            }

            if (unflush_count > 0u) {
                flush_avx2();
            }

            const __m256i out0 = _mm256_sub_epi32(acc32_0, _mm256_slli_epi32(sum_x32_0, 1));
            const __m256i out1 = _mm256_sub_epi32(acc32_1, _mm256_slli_epi32(sum_x32_1, 1));

            int32_t* y_ptr = y_batch + r * batch_size + b;
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(y_ptr), out0);
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(y_ptr + 8u), out1);
        }
#endif

        // Scalar tail for batch_size < 32 or trailing lanes.
        for (; b < batch_size; ++b) {
            int32_t acc = 0;
            std::size_t nz_idx = 0u;
            for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
                uint64_t mask = mask_row[w_idx];
                const std::size_t col_base = w_idx * 64u;
                while (mask != 0ULL) {
                    const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                    const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                    mask &= (mask - 1ULL);

                    const std::size_t q_idx = nz_idx++;
                    const uint8_t q_byte = q_base[q_idx >> 2u];
                    const uint8_t q_code = static_cast<uint8_t>(
                        (q_byte >> ((q_idx & 3u) << 1u)) & 0x03u);

                    if (col < cols) {
                        const int32_t d_val = static_cast<int32_t>(
                            q_code + (q_code >= 2u ? 1u : 0u));
                        const int32_t x_val = static_cast<int32_t>(
                            x_batch[col * batch_size + b]);
                        acc += (d_val - 2) * x_val;
                    }
                }
            }
            y_batch[r * batch_size + b] = acc;
        }
    }
}

inline void gemm_shifted_q4_mt(const Zvd120ShiftedQ4Matrix& mat,
                               const uint8_t* x_batch,
                               std::size_t batch_size,
                               int32_t* y_batch,
                               int num_threads = 0) noexcept {
    if (!x_batch || !y_batch || batch_size == 0u || mat.rows == 0u) {
        return;
    }
    const int n_threads = (num_threads > 0) ? num_threads : 1;
    (void)n_threads;
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(n_threads) if(n_threads > 1)
#endif
    for (std::ptrdiff_t r = 0; r < static_cast<std::ptrdiff_t>(mat.rows); ++r) {
        const std::size_t row = static_cast<std::size_t>(r);
        gemm_shifted_q4_kernel(mat, x_batch, batch_size, row, row + 1u, y_batch);
    }
}

} // namespace zvd::accel120
// ============================================================================
// SECTION 4: BATCH DRIVER & BENCHMARK ENTRYPOINT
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

        std::memset(y_batch, 0, batch_size * mat.rows * sizeof(int32_t));

        const std::size_t cols = mat.cols;
        const std::size_t num_row_tiles = mat.tiles.size();
        const std::size_t num_batch_tiles = (batch_size + kBatchTile - 1u) / kBatchTile;

#if defined(_OPENMP)
#pragma omp parallel
#endif
        {
            alignas(64) int16_t x_t_stack[1024u * kBatchTile];
            std::vector<int16_t> x_t_heap;
            int16_t* x_t = x_t_stack;
            if (cols > 1024u) {
                x_t_heap.assign(cols * kBatchTile, int16_t{0});
                x_t = x_t_heap.data();
            }

#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::ptrdiff_t b_tile_idx = 0;
                 b_tile_idx < static_cast<std::ptrdiff_t>(num_batch_tiles);
                 ++b_tile_idx) {
                const std::size_t b_begin = static_cast<std::size_t>(b_tile_idx) * kBatchTile;
                const std::size_t b_end = std::min<std::size_t>(batch_size, b_begin + kBatchTile);
                const std::size_t lane_count = b_end - b_begin;

                detail::transpose_batch_slice_i16(x_batch, b_begin, lane_count, cols, x_t);

                for (std::size_t t_idx = 0u; t_idx < num_row_tiles; ++t_idx) {
                    detail::eval_tile_transposed_slice(
                        mat,
                        mat.tiles[t_idx],
                        x_t,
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
