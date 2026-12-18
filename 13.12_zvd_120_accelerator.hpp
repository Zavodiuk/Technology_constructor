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
// SECTION 3: BRANCHLESS ZERO-BIAS SIMD KERNEL (kBatchTile = 64)
// ============================================================================
#include <bit>
#include <mutex>

namespace zvd::accel120 {

inline constexpr std::size_t kBatchTile = 64u;
// Safe upper bound for arbitrary int8_t inputs: 64 * max(|d|=4) * 127 = 32512 < 32767.
inline constexpr std::size_t kMaxInt16SafeNz = 64u;

namespace detail {

// Unsigned shifted weight d = w + 2 for quadrant codes q in {0, 1, 2, 3}:
//   q=0 (w=-2) -> d=0
//   q=1 (w=-1) -> d=1
//   q=2 (w=+1) -> d=3
//   q=3 (w=+2) -> d=4
inline constexpr int16_t kQuadToUnsignedD[4]{0, 1, 3, 4};

// Transposes [lane_count x cols] -> [cols x kBatchTile] in int16_t once per batch slice.
inline void transpose_batch_slice_i16(const int8_t* x_batch,
                                      std::size_t b_begin,
                                      std::size_t lane_count,
                                      std::size_t cols,
                                      int16_t* x_t) noexcept {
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

#if defined(__AVX512BW__) && defined(__AVX2__)
inline void flush_i16_x32_branchless_avx512(__m512i& vacc512,
                                            __m512i& vsum_x512,
                                            int32_t* dst_i32_32) noexcept {
    const __m512i vtrue = _mm512_sub_epi16(vacc512, _mm512_slli_epi16(vsum_x512, 1));
    const __m256i lo16 = _mm512_castsi512_si256(vtrue);
    const __m256i hi16 = _mm512_extracti64x4_epi64(vtrue, 1);

    const __m512i lo32 = _mm512_cvtepi16_epi32(lo16);
    const __m512i hi32 = _mm512_cvtepi16_epi32(hi16);

    const __m512i cur_lo = _mm512_load_si512(reinterpret_cast<const void*>(dst_i32_32));
    const __m512i cur_hi = _mm512_load_si512(reinterpret_cast<const void*>(dst_i32_32 + 16u));

    _mm512_store_si512(reinterpret_cast<void*>(dst_i32_32), _mm512_add_epi32(cur_lo, lo32));
    _mm512_store_si512(reinterpret_cast<void*>(dst_i32_32 + 16u), _mm512_add_epi32(cur_hi, hi32));

    vacc512 = _mm512_setzero_si512();
    vsum_x512 = _mm512_setzero_si512();
}
#elif defined(__AVX2__)
inline void flush_i16_x16_branchless_avx2(__m256i& vacc256,
                                          __m256i& vsum_x256,
                                          int32_t* dst_i32_16) noexcept {
    const __m256i vtrue = _mm256_sub_epi16(vacc256, _mm256_slli_epi16(vsum_x256, 1));
    const __m128i lo16 = _mm256_castsi256_si128(vtrue);
    const __m128i hi16 = _mm256_extracti128_si256(vtrue, 1);

    const __m256i lo32 = _mm256_cvtepi16_epi32(lo16);
    const __m256i hi32 = _mm256_cvtepi16_epi32(hi16);

    const __m256i cur_lo = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst_i32_16));
    const __m256i cur_hi = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst_i32_16 + 8u));

    _mm256_store_si256(reinterpret_cast<__m256i*>(dst_i32_16), _mm256_add_epi32(cur_lo, lo32));
    _mm256_store_si256(reinterpret_cast<__m256i*>(dst_i32_16 + 8u), _mm256_add_epi32(cur_hi, hi32));

    vacc256 = _mm256_setzero_si256();
    vsum_x256 = _mm256_setzero_si256();
}
#endif

// Evaluates a single L1d tile over a pre-transposed batch slice [b_begin, b_end)
// using branchless zero-bias arithmetic over 64-wide batch slices.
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
        __m512i vacc0 = _mm512_setzero_si512();
        __m512i vacc1 = _mm512_setzero_si512();
        __m512i vsum0 = _mm512_setzero_si512();
        __m512i vsum1 = _mm512_setzero_si512();
#elif defined(__AVX2__)
        __m256i vacc0 = _mm256_setzero_si256();
        __m256i vacc1 = _mm256_setzero_si256();
        __m256i vacc2 = _mm256_setzero_si256();
        __m256i vacc3 = _mm256_setzero_si256();
        __m256i vsum0 = _mm256_setzero_si256();
        __m256i vsum1 = _mm256_setzero_si256();
        __m256i vsum2 = _mm256_setzero_si256();
        __m256i vsum3 = _mm256_setzero_si256();
#endif

        for (std::size_t w_idx = 0u; w_idx < words_per_row; ++w_idx) {
            uint64_t mask = mask_row[w_idx];
            const std::size_t col_base = w_idx * 64u;

            while (mask != 0ULL) {
                const unsigned bit_pos = static_cast<unsigned>(std::countr_zero(mask));
                const std::size_t col = col_base + static_cast<std::size_t>(bit_pos);
                mask &= (mask - 1ULL);

                if (col >= cols) {
                    continue;
                }

                uint8_t q_code = 0u;
                const std::size_t byte_pos = nz_idx >> 2u;
                if (byte_pos < q_avail) {
                    const uint8_t qb = q_ptr[byte_pos];
                    q_code = static_cast<uint8_t>((qb >> ((nz_idx & 3u) << 1u)) & 0x03u);
                }
                ++nz_idx;
                ++nz_since_flush;

                const int16_t d_val = kQuadToUnsignedD[q_code];
                const int16_t* x_col = x_t + col * kBatchTile;

#if defined(__AVX512BW__) && defined(__AVX2__)
                if (lane_count == kBatchTile) {
                    const __m512i vd = _mm512_set1_epi16(d_val);
                    const __m512i vx0 = _mm512_loadu_si512(reinterpret_cast<const void*>(x_col));
                    const __m512i vx1 = _mm512_loadu_si512(reinterpret_cast<const void*>(x_col + 32u));
                    vsum0 = _mm512_add_epi16(vsum0, vx0);
                    vsum1 = _mm512_add_epi16(vsum1, vx1);
                    vacc0 = _mm512_add_epi16(vacc0, _mm512_mullo_epi16(vx0, vd));
                    vacc1 = _mm512_add_epi16(vacc1, _mm512_mullo_epi16(vx1, vd));

                    if (nz_since_flush >= kMaxInt16SafeNz) {
                        flush_i16_x32_branchless_avx512(vacc0, vsum0, row_acc32);
                        flush_i16_x32_branchless_avx512(vacc1, vsum1, row_acc32 + 32u);
                        nz_since_flush = 0u;
                    }
                    continue;
                }
#elif defined(__AVX2__)
                if (lane_count == kBatchTile) {
                    const __m256i vd = _mm256_set1_epi16(d_val);
                    const __m256i vx0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col));
                    const __m256i vx1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col + 16u));
                    const __m256i vx2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col + 32u));
                    const __m256i vx3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_col + 48u));
                    vsum0 = _mm256_add_epi16(vsum0, vx0);
                    vsum1 = _mm256_add_epi16(vsum1, vx1);
                    vsum2 = _mm256_add_epi16(vsum2, vx2);
                    vsum3 = _mm256_add_epi16(vsum3, vx3);
                    vacc0 = _mm256_add_epi16(vacc0, _mm256_mullo_epi16(vx0, vd));
                    vacc1 = _mm256_add_epi16(vacc1, _mm256_mullo_epi16(vx1, vd));
                    vacc2 = _mm256_add_epi16(vacc2, _mm256_mullo_epi16(vx2, vd));
                    vacc3 = _mm256_add_epi16(vacc3, _mm256_mullo_epi16(vx3, vd));

                    if (nz_since_flush >= kMaxInt16SafeNz) {
                        flush_i16_x16_branchless_avx2(vacc0, vsum0, row_acc32);
                        flush_i16_x16_branchless_avx2(vacc1, vsum1, row_acc32 + 16u);
                        flush_i16_x16_branchless_avx2(vacc2, vsum2, row_acc32 + 32u);
                        flush_i16_x16_branchless_avx2(vacc3, vsum3, row_acc32 + 48u);
                        nz_since_flush = 0u;
                    }
                    continue;
                }
#endif
                const int32_t w32 = static_cast<int32_t>(d_val) - 2;
                for (std::size_t k = 0u; k < lane_count; ++k) {
                    row_acc32[k] += w32 * static_cast<int32_t>(x_col[k]);
                }
            }
        }

#if defined(__AVX512BW__) && defined(__AVX2__)
        if (lane_count == kBatchTile && nz_since_flush > 0u) {
            flush_i16_x32_branchless_avx512(vacc0, vsum0, row_acc32);
            flush_i16_x32_branchless_avx512(vacc1, vsum1, row_acc32 + 32u);
        }
#elif defined(__AVX2__)
        if (lane_count == kBatchTile && nz_since_flush > 0u) {
            flush_i16_x16_branchless_avx2(vacc0, vsum0, row_acc32);
            flush_i16_x16_branchless_avx2(vacc1, vsum1, row_acc32 + 16u);
            flush_i16_x16_branchless_avx2(vacc2, vsum2, row_acc32 + 32u);
            flush_i16_x16_branchless_avx2(vacc3, vsum3, row_acc32 + 48u);
        }
#endif

        for (std::size_t k = 0u; k < lane_count; ++k) {
            y_batch[(b_begin + k) * rows + global_r] += row_acc32[k];
        }
    }
}

} // namespace detail
} // namespace zvd::accel120

// === END OF SECTION 3 ===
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
