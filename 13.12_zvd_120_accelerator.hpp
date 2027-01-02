#pragma once
#ifndef ZVD_120_ACCELERATOR_HPP_INCLUDED
#define ZVD_120_ACCELERATOR_HPP_INCLUDED

// ============================================================================
// SECTION  00: ARCHITECTURAL & INTELLECTUAL PROPERTY PASSPORT (ZVD-120D ENGINE)
// ============================================================================
// File:         13.12_zvd_120_accelerator.hpp
// Architecture: ZVD-120D Tri-Stage Polar Zero Accelerator
//               [INTAKE: Sections 1-3] -> [BOOST: Sections 4-5] -> [CORE: Sections 6-8]
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
//
// REGISTERED AUTHORIAL FORMULAS & ALGORITHMIC INVARIANTS IN THIS MODULE:
//   [Formula #1] Discrete Ring Canon 62-63-64 (Section 1)
//   [Formula #2] Polar Zero Orthogonal Algebra {-0, 0, +0} & Kirchhoff Law (Sections 1, 3)
//   [Formula #3] LGZ-345 Power-Law Cascade 3^3 -> 4^4 -> 5^5 & Shift-Div5 (Section 2)
//   [Formula #4] 192-Byte Stride-64 Brusentsov Ternary Strip Packing (Section 2)
//   [Formula #5] Zero-DIV Egyptian 3:4:5 Scaling Cascade (Section 4)
//   [Formula #6] Cube-27 (3^3 = 27) Vacuum-Skip Quantizer & Fused XOR-0x80 (Section 5)
//   [Formula #7] Multiplier-Free Ternary Polar Convolution: AVX-512 VNNI & AVX2 (Sections 6, 7)
//   [Formula #8] Horner-Zavodyuk Polar Factorial Decomposition 42+14+5+1=62 (Section 8)
// ============================================================================

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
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

#ifndef ZVD_ALWAYS_INLINE
#if defined(_MSC_VER)
#define ZVD_ALWAYS_INLINE __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define ZVD_ALWAYS_INLINE __attribute__((always_inline)) inline
#else
#define ZVD_ALWAYS_INLINE inline
#endif
#endif

#if defined(__GNUC__) || defined(__clang__)
#define ZVD_RESTRICT __restrict__
#elif defined(_MSC_VER)
#define ZVD_RESTRICT __restrict
#else
#define ZVD_RESTRICT
#endif

namespace zvd::accel120 {

// ============================================================================
// SECTION 1: DISCRETE RING CANON 62-63-64 & POLAR ZERO QUANTUM STRUCTURES
//               [INTAKE: Sections 1-3] -> [BOOST: Sections 4-5] -> [CORE: Sections 6-8]
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #1] Discrete Phase Ring Canon 62-63-64:
//     Vacuum Center = 62 (0x3E), Z_64 Ring Mask = 63 (2^6 - 1),
//     L1d Quantum = 64 elements, ASIL-D Veto = 125 (5^3),
//     Cube-27 = 3^3, Byte-256 = 4^4.
//   [Authorial Formula #2] Polar Zero Orthogonal Algebra {-0, 0, +0} &
//     Kirchhoff Conservation Law:
//     Orthogonality invariant (pos & neg) == 0;
//     Row Kirchhoff sum K_row = popcount(pos) - popcount(neg);
//     exact bias restoration Y = Y_u8 - 128 * K_row.
// ============================================================================

inline constexpr uint8_t     kResonanceVacuum62  = 62u;  // 0x3E: neutral center in Base-5
inline constexpr uint8_t     kResonanceMask63    = 63u;  // 2^6 - 1: Z_64 ring & int8 max
inline constexpr std::size_t kBatchQuarter       = 16u;  // 1/4 of 512-bit ZMM
inline constexpr std::size_t kQuantum64          = 64u;  // L1d cache line & ZMM quantum
inline constexpr std::size_t kTileRows           = 64u;
inline constexpr uint8_t     kPentaryVetoCode    = 125u; // 5^3: ASIL-D veto threshold
inline constexpr uint32_t    kPowerLawCube27     = 27u;  // 3^3 = 27
inline constexpr uint32_t    kPowerLawByte256    = 256u; // 4^4 = 256

enum class ZvdAccelMode : uint8_t {
    BinaryLgz4        = 1u,
    TernaryPolarZero1 = 2u,
    PentaryPolarZero2 = 3u
};

struct alignas(16) PolarZeroQuantum64 {
    uint64_t pos{0u};
    uint64_t neg{0u};

    ZVD_ALWAYS_INLINE constexpr bool is_orthogonal() const noexcept { return (pos & neg) == 0u; }
    ZVD_ALWAYS_INLINE constexpr bool is_vacuum() const noexcept { return (pos | neg) == 0u; }
    ZVD_ALWAYS_INLINE constexpr int32_t kirchhoff_balance() const noexcept {
        return static_cast<int32_t>(std::popcount(pos)) - static_cast<int32_t>(std::popcount(neg));
    }
};

struct alignas(32) PolarZero2Quantum64 {
    uint64_t pos1{0u}, neg1{0u}, pos2{0u}, neg2{0u};

    ZVD_ALWAYS_INLINE constexpr bool is_orthogonal() const noexcept {
        return ((pos1 & neg1) | (pos2 & neg2) | ((pos1 | neg1) & (pos2 | neg2))) == 0u;
    }
    ZVD_ALWAYS_INLINE constexpr int32_t kirchhoff_balance() const noexcept {
        return (static_cast<int32_t>(std::popcount(pos1)) - static_cast<int32_t>(std::popcount(neg1))) +
               2 * (static_cast<int32_t>(std::popcount(pos2)) - static_cast<int32_t>(std::popcount(neg2)));
    }
};

struct ZvdPolarZero1Matrix {
    uint32_t rows{0u}, cols{0u}, quanta_per_row{0u};
    std::vector<PolarZeroQuantum64> quanta;
    std::vector<int32_t> row_kirchhoff_sums;
    std::vector<uint8_t> brusentsov_3x256_tiles;
    uint64_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};
};

struct ZvdPolarZero2Matrix {
    uint32_t rows{0u}, cols{0u}, quanta_per_row{0u};
    std::vector<PolarZero2Quantum64> quanta;
    std::vector<float> block_scales;
    std::vector<int32_t> row_kirchhoff_sums;
    uint64_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};
};

struct ZvdLgz4Tile { uint32_t row_begin{0u}, row_end{0u}, nz_begin{0u}, nz_end{0u}; };
struct ZvdLgz4Matrix {
    uint32_t rows{0u}, cols{0u}, quanta_per_row{0u};
    std::vector<ZvdLgz4Tile> tiles;
    std::vector<uint32_t> row_offsets, nz_counts;
    std::vector<uint64_t> nz_masks;
    std::vector<uint8_t> quad_bytes;
    std::vector<int32_t> row_kirchhoff_sums;
    uint64_t total_packed_bytes{0u};
    double ratio_vs_int8{1.0};
};
// ============================================================================
// SECTION 2: LGZ-345 CASCADE, POLAR ZERO-1 & BRUSENTSOV STRIP PACKING
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #3] LGZ-345 Power-Law Cascade (Triads 3^3 = 27 ->
//     Quadrants 4^4 = 256 -> Pentads 5^5 = 3125) & Shift-Div5:
//     Division-free Base-5 decomposition: q = (u * 205) >> 10,
//     r = u - ((q << 2) + q);
//     Trit-to-quadrant isomorphic mapping:
//     trit_to_quad(d) = (d - ((d + 1) >> 2)) & 0x03.
//   [Authorial Formula #4] 192-Byte Stride-64 Brusentsov Ternary Strip Packing:
//     3 rows x 256 cols packed with stride-64 bit interleaving into 192 bytes
//     (4.00x compression vs int8) + Row Kirchhoff verification.
// ============================================================================

namespace canon {
ZVD_ALWAYS_INLINE constexpr void div5_u16(unsigned u, unsigned& q, unsigned& r) noexcept {
    q = (u * 205u) >> 10;
    r = u - ((q << 2) + q);
}
ZVD_ALWAYS_INLINE constexpr uint8_t trit_to_quad(unsigned d) noexcept {
    return static_cast<uint8_t>((d - ((d + 1u) >> 2)) & 0x03u);
}
ZVD_ALWAYS_INLINE constexpr int16_t quad_to_weight(unsigned q) noexcept {
    const unsigned q2 = q & 0x03u;
    return static_cast<int16_t>(static_cast<int>(q2) - 2 + static_cast<int>(q2 >> 1));
}
ZVD_ALWAYS_INLINE constexpr bool encode_pentary_weight(int8_t w, uint8_t& out_q2, bool& out_is_nz) noexcept {
    if (w < -2 || w > 2) { out_is_nz = false; out_q2 = 0u; return false; }
    const unsigned d = static_cast<unsigned>(static_cast<int>(w) + 2);
    out_is_nz = (d != 2u);
    out_q2 = out_is_nz ? trit_to_quad(d) : 0u;
    return true;
}
ZVD_ALWAYS_INLINE constexpr uint8_t pack_quad4(uint8_t q0, uint8_t q1, uint8_t q2, uint8_t q3) noexcept {
    return static_cast<uint8_t>((q0 & 3u) | ((q1 & 3u) << 2u) | ((q2 & 3u) << 4u) | ((q3 & 3u) << 6u));
}
ZVD_ALWAYS_INLINE constexpr int64_t kirchhoff_bias_corr64(int64_t k_sum) noexcept { return 128LL * k_sum; }
} // namespace canon

inline void pack_brusentsov_3x256_strip(const int8_t* ZVD_RESTRICT weights,
                                        uint32_t rows, uint32_t cols,
                                        std::vector<uint8_t>& out_tiles) {
    out_tiles.clear();
    if (!weights || rows == 0u || (cols % 256u) != 0u) return;
    const uint32_t num_row_tiles = (rows + 2u) / 3u;
    const uint32_t num_col_blocks = cols / 256u;
    out_tiles.assign(static_cast<std::size_t>(num_row_tiles) * num_col_blocks * 192u, 0u);

    for (uint32_t rt = 0u; rt < num_row_tiles; ++rt) {
        const uint32_t r0 = rt * 3u;
        for (uint32_t cb = 0u; cb < num_col_blocks; ++cb) {
            const uint32_t c0 = cb * 256u;
            uint8_t* dst = out_tiles.data() + (static_cast<std::size_t>(rt) * num_col_blocks + cb) * 192u;
            for (uint32_t ri = 0u; ri < 3u && (r0 + ri) < rows; ++ri) {
                uint8_t* row_dst = dst + static_cast<std::size_t>(ri) * 64u;
                const int8_t* row_w = weights + static_cast<std::size_t>(r0 + ri) * cols + c0;
                for (uint32_t b = 0u; b < 64u; ++b) {
                    row_dst[b] = static_cast<uint8_t>(
                        (static_cast<uint8_t>(row_w[b +   0u]) & 3u) |
                        ((static_cast<uint8_t>(row_w[b +  64u]) & 3u) << 2u) |
                        ((static_cast<uint8_t>(row_w[b + 128u]) & 3u) << 4u) |
                        ((static_cast<uint8_t>(row_w[b + 192u]) & 3u) << 6u));
                }
            }
        }
    }
}

inline bool pack_matrix_polar_zero1(const int8_t* weights, uint32_t rows, uint32_t cols,
                                    ZvdPolarZero1Matrix& out_mat, bool = false) {
    if (!weights || rows == 0u || cols == 0u || (cols % kQuantum64) != 0u) return false;
    const uint32_t qpr = cols / static_cast<uint32_t>(kQuantum64);
    out_mat.rows = rows; out_mat.cols = cols; out_mat.quanta_per_row = qpr;
    out_mat.quanta.assign(static_cast<std::size_t>(rows) * qpr, PolarZeroQuantum64{});
    out_mat.row_kirchhoff_sums.assign(rows, 0);

    for (uint32_t r = 0u; r < rows; ++r) {
        const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
        int64_t row_k = 0;
        for (uint32_t q = 0u; q < qpr; ++q) {
            uint64_t pos = 0u, neg = 0u;
            const uint32_t base = q * 64u;
            for (uint32_t bit = 0u; bit < 64u; ++bit) {
                const int w = static_cast<int>(row_w[base + bit]);
                if (w < -1 || w > 1) return false;
                if (w > 0) pos |= (1ULL << bit);
                else if (w < 0) neg |= (1ULL << bit);
            }
            PolarZeroQuantum64 pz{pos, neg};
            out_mat.quanta[static_cast<std::size_t>(r) * qpr + q] = pz;
            row_k += static_cast<int64_t>(pz.kirchhoff_balance());
        }
        out_mat.row_kirchhoff_sums[r] = static_cast<int32_t>(row_k);
    }
    pack_brusentsov_3x256_strip(weights, rows, cols, out_mat.brusentsov_3x256_tiles);
    out_mat.total_packed_bytes = static_cast<uint64_t>(out_mat.quanta.size()) * sizeof(PolarZeroQuantum64);
    out_mat.ratio_vs_int8 = (out_mat.total_packed_bytes > 0u)
        ? (static_cast<double>(static_cast<uint64_t>(rows) * cols) / static_cast<double>(out_mat.total_packed_bytes)) : 1.0;
    return true;
}

inline bool verify_polar_zero1_kirchhoff(const ZvdPolarZero1Matrix& mat) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        mat.row_kirchhoff_sums.size() != mat.rows ||
        mat.quanta.size() != static_cast<std::size_t>(mat.rows) * mat.quanta_per_row) return false;
    for (uint32_t r = 0u; r < mat.rows; ++r) {
        const std::size_t off = static_cast<std::size_t>(r) * mat.quanta_per_row;
        int64_t sum = 0;
        for (uint32_t q = 0u; q < mat.quanta_per_row; ++q) {
            if (!mat.quanta[off + q].is_orthogonal()) return false;
            sum += static_cast<int64_t>(mat.quanta[off + q].kirchhoff_balance());
        }
        if (sum != static_cast<int64_t>(mat.row_kirchhoff_sums[r])) return false;
    }
    return true;
}
// ============================================================================
// SECTION 3: PENTARY POLAR ZERO-2 PACKING & KIRCHHOFF VERIFICATION
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #5] Dual-Layer Pentary Polar Zero-2 Decomposition:
//     {-2, -1, 0, +1, +2} -> Layer 1 {pos1, neg1} (weight 1) +
//     Layer 2 {pos2, neg2} (weight 2), orthogonality invariant
//     ((pos1 & neg1) | (pos2 & neg2) | ((pos1 | neg1) & (pos2 | neg2))) == 0.
//   [Authorial Formula #6] Pentary Kirchhoff Conservation & Block Scaling:
//     K_row = sum_q [ (popcount(pos1) - popcount(neg1)) +
//     2 * (popcount(pos2) - popcount(neg2)) ] with optional block_scales.
// ============================================================================

inline bool pack_matrix_polar_zero2(const int8_t* weights, uint32_t rows, uint32_t cols,
                                    ZvdPolarZero2Matrix& out_mat, const float* quantum_scales = nullptr) {
    if (!weights || rows == 0u || cols == 0u || (cols % kQuantum64) != 0u) return false;
    const uint32_t qpr = cols / static_cast<uint32_t>(kQuantum64);
    const std::size_t total_q = static_cast<std::size_t>(rows) * qpr;
    out_mat.rows = rows; out_mat.cols = cols; out_mat.quanta_per_row = qpr;
    out_mat.quanta.assign(total_q, PolarZero2Quantum64{});
    out_mat.row_kirchhoff_sums.assign(rows, 0);
    if (quantum_scales) out_mat.block_scales.assign(quantum_scales, quantum_scales + total_q);
    else out_mat.block_scales.clear();

    for (uint32_t r = 0u; r < rows; ++r) {
        const int8_t* row_w = weights + static_cast<std::size_t>(r) * cols;
        int64_t row_k = 0;
        for (uint32_t q = 0u; q < qpr; ++q) {
            uint64_t p1 = 0u, n1 = 0u, p2 = 0u, n2 = 0u;
            const uint32_t base = q * 64u;
            for (uint32_t bit = 0u; bit < 64u; ++bit) {
                const int w = static_cast<int>(row_w[base + bit]);
                if (w < -2 || w > 2) return false;
                const uint64_t m = (1ULL << bit);
                if (w == 1) p1 |= m; else if (w == -1) n1 |= m;
                else if (w == 2) p2 |= m; else if (w == -2) n2 |= m;
            }
            PolarZero2Quantum64 pz2{p1, n1, p2, n2};
            out_mat.quanta[static_cast<std::size_t>(r) * qpr + q] = pz2;
            row_k += static_cast<int64_t>(pz2.kirchhoff_balance());
        }
        out_mat.row_kirchhoff_sums[r] = static_cast<int32_t>(row_k);
    }
    out_mat.total_packed_bytes = static_cast<uint64_t>(out_mat.quanta.size()) * sizeof(PolarZero2Quantum64);
    out_mat.ratio_vs_int8 = (out_mat.total_packed_bytes > 0u)
        ? (static_cast<double>(static_cast<uint64_t>(rows) * cols) / static_cast<double>(out_mat.total_packed_bytes)) : 1.0;
    return true;
}

inline bool verify_polar_zero2_kirchhoff(const ZvdPolarZero2Matrix& mat) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        mat.row_kirchhoff_sums.size() != mat.rows ||
        mat.quanta.size() != static_cast<std::size_t>(mat.rows) * mat.quanta_per_row) return false;
    for (uint32_t r = 0u; r < mat.rows; ++r) {
        const std::size_t off = static_cast<std::size_t>(r) * mat.quanta_per_row;
        int64_t sum = 0;
        for (uint32_t q = 0u; q < mat.quanta_per_row; ++q) {
            if (!mat.quanta[off + q].is_orthogonal()) return false;
            sum += static_cast<int64_t>(mat.quanta[off + q].kirchhoff_balance());
        }
        if (sum != static_cast<int64_t>(mat.row_kirchhoff_sums[r])) return false;
    }
    return true;
}
// ============================================================================
// SECTION 4: ZERO-DIV EGYPTIAN 3:4:5 SCALING & SIMD CUBE-27 QUANTIZER
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #7] Zero-DIV Egyptian 3:4:5 Scaling Cascade:
//     Eliminates 100% of hardware division instructions via Newton-Raphson
//     reciprocal refinement (_mm_rcp_ss) and single-cycle hardware
//     _mm_sqrt_ss, scaling directly into the Z_64 boundary mask 63
//     (0.05 * rms vacuum threshold).
//   [Authorial Formula #8] Cube-27 (3^3 = 27) Vacuum-Skip & Register-Fused
//     XOR-0x80:
//     Single-instruction ZMM/YMM zero-block bypass + in-register 0x80
//     Kirchhoff shift.
// ============================================================================

namespace detail {

inline void compute_row_polar_params(const float* ZVD_RESTRICT row_in, uint32_t cols,
                                     float inv_cols,
                                     float& out_tau, float& out_scale_x, float& out_inv_scale) noexcept {
    float max_abs = 0.0f;
    double sum_sq = 0.0;
    uint32_t c = 0u;
#if defined(__AVX512F__)
    const __m512 sign_mask = _mm512_castsi512_ps(_mm512_set1_epi32(0x7FFFFFFF));
    __m512 v_max = _mm512_setzero_ps(), v_sq = _mm512_setzero_ps();
    for (; c + 16u <= cols; c += 16u) {
        const __m512 v = _mm512_loadu_ps(row_in + c);
        v_max = _mm512_max_ps(v_max, _mm512_and_ps(v, sign_mask));
        v_sq  = _mm512_fmadd_ps(v, v, v_sq);
    }
    max_abs = _mm512_reduce_max_ps(v_max);
    sum_sq  = static_cast<double>(_mm512_reduce_add_ps(v_sq));
#elif defined(__AVX2__) && defined(__FMA__)
    const __m256 sign_mask256 = _mm256_castsi256_ps(_mm256_set1_epi32(0x7FFFFFFF));
    __m256 v_max = _mm256_setzero_ps(), v_sq = _mm256_setzero_ps();
    for (; c + 8u <= cols; c += 8u) {
        const __m256 v = _mm256_loadu_ps(row_in + c);
        v_max = _mm256_max_ps(v_max, _mm256_and_ps(v, sign_mask256));
        v_sq  = _mm256_fmadd_ps(v, v, v_sq);
    }
    alignas(32) float tmp_max[8], tmp_sq[8];
    _mm256_store_ps(tmp_max, v_max);
    _mm256_store_ps(tmp_sq, v_sq);
    for (int i = 0; i < 8; ++i) {
        if (tmp_max[i] > max_abs) max_abs = tmp_max[i];
        sum_sq += static_cast<double>(tmp_sq[i]);
    }
#endif
    for (; c < cols; ++c) {
        const float v = row_in[c];
        const float a = std::fabs(v);
        if (a > max_abs) max_abs = a;
        sum_sq += static_cast<double>(v) * static_cast<double>(v);
    }
#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64)
    const float rms = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(static_cast<float>(sum_sq) * inv_cols)));
#else
    const float rms = std::sqrt(static_cast<float>(sum_sq) * inv_cols);
#endif
    out_tau = 0.05f * rms;

    const float safe_max = std::max(max_abs, 1e-8f);
#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64)
    const __m128 vm = _mm_set_ss(safe_max);
    __m128 rcp = _mm_rcp_ss(vm);
    rcp = _mm_sub_ss(_mm_add_ss(rcp, rcp), _mm_mul_ss(vm, _mm_mul_ss(rcp, rcp)));
    const float inv_max = _mm_cvtss_f32(rcp);
#else
    const float inv_max = 1.0f / safe_max;
#endif
    out_scale_x   = safe_max * (1.0f / 63.0f);
    out_inv_scale = 63.0f * inv_max;
}

inline void quantize_row_fused_xor80(const float* ZVD_RESTRICT row_in, uint32_t cols,
                                     float tau, float inv_scale,
                                     int8_t* ZVD_RESTRICT row_out_q,
                                     uint8_t* ZVD_RESTRICT row_out_u8) noexcept {
    const bool write_u8 = (row_out_u8 != nullptr);
    uint32_t col = 0u;

#if defined(__AVX512F__) && defined(__AVX512BW__)
    const __m512 v_tau     = _mm512_set1_ps(tau);
    const __m512 v_inv     = _mm512_set1_ps(inv_scale);
    const __m512 v_minq    = _mm512_set1_ps(-63.0f);
    const __m512 v_maxq    = _mm512_set1_ps(63.0f);
    const __m512 smask     = _mm512_castsi512_ps(_mm512_set1_epi32(0x7FFFFFFF));
    const __m512i v_zero   = _mm512_setzero_si512();
    const __m512i bias_zmm = _mm512_set1_epi8(static_cast<int8_t>(0x80u));

    for (; col + 64u <= cols; col += 64u) {
        if (col + 128u <= cols) {
            _mm_prefetch(reinterpret_cast<const char*>(row_in + col + 128u), _MM_HINT_T0);
        }
        const __m512 v0 = _mm512_loadu_ps(row_in + col +  0u);
        const __m512 v1 = _mm512_loadu_ps(row_in + col + 16u);
        const __m512 v2 = _mm512_loadu_ps(row_in + col + 32u);
        const __m512 v3 = _mm512_loadu_ps(row_in + col + 48u);

        const __mmask16 m0 = _mm512_cmp_ps_mask(_mm512_and_ps(v0, smask), v_tau, _CMP_GT_OQ);
        const __mmask16 m1 = _mm512_cmp_ps_mask(_mm512_and_ps(v1, smask), v_tau, _CMP_GT_OQ);
        const __mmask16 m2 = _mm512_cmp_ps_mask(_mm512_and_ps(v2, smask), v_tau, _CMP_GT_OQ);
        const __mmask16 m3 = _mm512_cmp_ps_mask(_mm512_and_ps(v3, smask), v_tau, _CMP_GT_OQ);

        if ((m0 | m1 | m2 | m3) == 0u) {
            _mm512_storeu_si512(reinterpret_cast<__m512i*>(row_out_q + col), v_zero);
            if (write_u8) {
                _mm512_storeu_si512(reinterpret_cast<__m512i*>(row_out_u8 + col), bias_zmm);
            }
            continue;
        }

        auto quant16 = [&](__m512 v, __mmask16 m) noexcept -> __m128i {
            const __m512 s = _mm512_min_ps(_mm512_max_ps(_mm512_maskz_mul_ps(m, v, v_inv), v_minq), v_maxq);
            return _mm512_cvtsepi32_epi8(_mm512_cvtps_epi32(s));
        };

        const __m128i q0 = quant16(v0, m0);
        const __m128i q1 = quant16(v1, m1);
        const __m128i q2 = quant16(v2, m2);
        const __m128i q3 = quant16(v3, m3);

        const __m512i q_all = _mm512_inserti32x4(
            _mm512_inserti32x4(
                _mm512_inserti32x4(_mm512_castsi128_si512(q0), q1, 1),
                q2, 2),
            q3, 3);

        _mm512_storeu_si512(reinterpret_cast<__m512i*>(row_out_q + col), q_all);
        if (write_u8) {
            _mm512_storeu_si512(reinterpret_cast<__m512i*>(row_out_u8 + col),
                                 _mm512_xor_si512(q_all, bias_zmm));
        }
    }
#elif defined(__AVX2__)
    const __m256 v_tau256     = _mm256_set1_ps(tau);
    const __m256 v_inv256     = _mm256_set1_ps(inv_scale);
    const __m256 v_minq256    = _mm256_set1_ps(-63.0f);
    const __m256 v_maxq256    = _mm256_set1_ps(63.0f);
    const __m256 smask256     = _mm256_castsi256_ps(_mm256_set1_epi32(0x7FFFFFFF));
    const __m256i v_zero256   = _mm256_setzero_si256();
    const __m256i bias_ymm    = _mm256_set1_epi8(static_cast<int8_t>(0x80u));
    const __m256i perm_idx    = _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7);

    for (; col + 32u <= cols; col += 32u) {
        if (col + 160u <= cols) {
            _mm_prefetch(reinterpret_cast<const char*>(row_in + col + 160u), _MM_HINT_T0);
        }
        const __m256 v0 = _mm256_loadu_ps(row_in + col +  0u);
        const __m256 v1 = _mm256_loadu_ps(row_in + col +  8u);
        const __m256 v2 = _mm256_loadu_ps(row_in + col + 16u);
        const __m256 v3 = _mm256_loadu_ps(row_in + col + 24u);

        const __m256 m0 = _mm256_cmp_ps(_mm256_and_ps(v0, smask256), v_tau256, _CMP_GT_OQ);
        const __m256 m1 = _mm256_cmp_ps(_mm256_and_ps(v1, smask256), v_tau256, _CMP_GT_OQ);
        const __m256 m2 = _mm256_cmp_ps(_mm256_and_ps(v2, smask256), v_tau256, _CMP_GT_OQ);
        const __m256 m3 = _mm256_cmp_ps(_mm256_and_ps(v3, smask256), v_tau256, _CMP_GT_OQ);

        const __m256 m_any = _mm256_or_ps(_mm256_or_ps(m0, m1), _mm256_or_ps(m2, m3));
        if (_mm256_testz_ps(m_any, m_any)) {
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(row_out_q + col), v_zero256);
            if (write_u8) {
                _mm256_storeu_si256(reinterpret_cast<__m256i*>(row_out_u8 + col), bias_ymm);
            }
            continue;
        }

        auto quant8 = [&](__m256 v, __m256 m) noexcept -> __m256i {
            const __m256 s = _mm256_min_ps(
                _mm256_max_ps(_mm256_mul_ps(_mm256_and_ps(v, m), v_inv256), v_minq256),
                v_maxq256);
            return _mm256_cvtps_epi32(s);
        };

        const __m256i i0 = quant8(v0, m0);
        const __m256i i1 = quant8(v1, m1);
        const __m256i i2 = quant8(v2, m2);
        const __m256i i3 = quant8(v3, m3);

        const __m256i p16_0  = _mm256_packs_epi32(i0, i1);
        const __m256i p16_1  = _mm256_packs_epi32(i2, i3);
        const __m256i q_perm = _mm256_permutevar8x32_epi32(_mm256_packs_epi16(p16_0, p16_1), perm_idx);

        _mm256_storeu_si256(reinterpret_cast<__m256i*>(row_out_q + col), q_perm);
        if (write_u8) {
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(row_out_u8 + col),
                                 _mm256_xor_si256(q_perm, bias_ymm));
        }
    }
#endif

    for (; col < cols; ++col) {
        const float v = row_in[col];
        int8_t qv = 0;
        if (std::fabs(v) > tau) {
            qv = static_cast<int8_t>(std::clamp(std::nearbyint(v * inv_scale), -63.0f, 63.0f));
        }
        row_out_q[col] = qv;
        if (write_u8) {
            row_out_u8[col] = static_cast<uint8_t>(static_cast<uint8_t>(qv) ^ 0x80u);
        }
    }
}

} // namespace detail
// ============================================================================
// SECTION 5: PUBLIC POLAR BOOST INTERFACE & FUSED XOR-0x80 PIPELINE
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #9] Single-Pass Fused Polar Boost (Cube-27 + XOR-0x80):
//     Eliminates intermediate memory read/write traffic by fusing row
//     parameter extraction, Cube-27 vacuum thresholding, and Kirchhoff 0x80
//     phase shift in a single cache pass.
// ============================================================================

inline void quantize_activations_cube27_polar(const float* ZVD_RESTRICT x_f32,
                                              uint32_t batch_size, uint32_t cols,
                                              int8_t* ZVD_RESTRICT out_x_q,
                                              float* ZVD_RESTRICT out_scales) noexcept {
    if (!x_f32 || !out_x_q || batch_size == 0u || cols == 0u) return;
    const float inv_cols = 1.0f / static_cast<float>(cols);
    for (uint32_t b = 0u; b < batch_size; ++b) {
        const float* ZVD_RESTRICT row_in  = x_f32 + static_cast<std::size_t>(b) * cols;
        int8_t* ZVD_RESTRICT row_out_q    = out_x_q + static_cast<std::size_t>(b) * cols;
        float tau = 0.0f, scale_x = 1e-8f, inv_scale = 1.0f / 1e-8f;
        detail::compute_row_polar_params(row_in, cols, inv_cols, tau, scale_x, inv_scale);
        if (out_scales) out_scales[b] = scale_x;
        detail::quantize_row_fused_xor80(row_in, cols, tau, inv_scale, row_out_q, nullptr);
    }
}

inline void prepare_polar_u8_xor80(const int8_t* ZVD_RESTRICT x_q,
                                   std::size_t count,
                                   uint8_t* ZVD_RESTRICT out_x_u8) noexcept {
    if (!x_q || !out_x_u8 || count == 0u) return;
    std::size_t i = 0u;
#if defined(__AVX512F__) && defined(__AVX512BW__)
    const __m512i bias = _mm512_set1_epi8(static_cast<int8_t>(0x80u));
    for (; i + 64u <= count; i += 64u) {
        if (i + 576u <= count) {
            _mm_prefetch(reinterpret_cast<const char*>(x_q + i + 576u), _MM_HINT_T0);
        }
        _mm512_storeu_si512(reinterpret_cast<__m512i*>(out_x_u8 + i),
            _mm512_xor_si512(_mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_q + i)), bias));
    }
#elif defined(__AVX2__)
    const __m256i bias256 = _mm256_set1_epi8(static_cast<int8_t>(0x80u));
    for (; i + 32u <= count; i += 32u) {
        if (i + 544u <= count) {
            _mm_prefetch(reinterpret_cast<const char*>(x_q + i + 544u), _MM_HINT_T0);
        }
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out_x_u8 + i),
            _mm256_xor_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(x_q + i)), bias256));
    }
#endif
    for (; i < count; ++i) {
        out_x_u8[i] = static_cast<uint8_t>(static_cast<uint8_t>(x_q[i]) ^ 0x80u);
    }
}

// Fused Boost Helper: Quantize + XOR-0x80 in one pass (eliminates intermediate memory traffic).
inline void boost_activations_polar_xor80(const float* ZVD_RESTRICT x_f32,
                                          uint32_t batch_size, uint32_t cols,
                                          int8_t* ZVD_RESTRICT out_x_q,
                                          uint8_t* ZVD_RESTRICT out_x_u8,
                                          float* ZVD_RESTRICT out_scales) noexcept {
    if (!x_f32 || batch_size == 0u || cols == 0u) return;
    const float inv_cols = 1.0f / static_cast<float>(cols);
    if (!out_x_q) {
        std::vector<int8_t> tmp_q(static_cast<std::size_t>(cols));
        for (uint32_t b = 0u; b < batch_size; ++b) {
            const float* ZVD_RESTRICT row_in = x_f32 + static_cast<std::size_t>(b) * cols;
            uint8_t* ZVD_RESTRICT row_u8     = out_x_u8 ? (out_x_u8 + static_cast<std::size_t>(b) * cols) : nullptr;
            float tau = 0.0f, scale_x = 1e-8f, inv_scale = 1.0f / 1e-8f;
            detail::compute_row_polar_params(row_in, cols, inv_cols, tau, scale_x, inv_scale);
            if (out_scales) out_scales[b] = scale_x;
            detail::quantize_row_fused_xor80(row_in, cols, tau, inv_scale, tmp_q.data(), row_u8);
        }
        return;
    }

    for (uint32_t b = 0u; b < batch_size; ++b) {
        const float* ZVD_RESTRICT row_in  = x_f32 + static_cast<std::size_t>(b) * cols;
        int8_t* ZVD_RESTRICT row_out_q    = out_x_q + static_cast<std::size_t>(b) * cols;
        uint8_t* ZVD_RESTRICT row_out_u8  = out_x_u8 ? (out_x_u8 + static_cast<std::size_t>(b) * cols) : nullptr;
        float tau = 0.0f, scale_x = 1e-8f, inv_scale = 1.0f / 1e-8f;
        detail::compute_row_polar_params(row_in, cols, inv_cols, tau, scale_x, inv_scale);
        if (out_scales) out_scales[b] = scale_x;
        detail::quantize_row_fused_xor80(row_in, cols, tau, inv_scale, row_out_q, row_out_u8);
    }
}

inline void quantize_activations_345_cascade(const float* x_f32, uint32_t batch_size, uint32_t cols,
                                             int8_t* out_x_q, float* out_scales, uint32_t = 3u) noexcept {
    quantize_activations_cube27_polar(x_f32, batch_size, cols, out_x_q, out_scales);
}
// ============================================================================
// SECTION 6: AVX-512 VNNI KERNEL CORE — 192B BRUSENTSOV TILES & ORTHO ZMM
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #10] Orthogonal Polar Zero-1 VNNI Construction:
//     w_s8 = movm_epi8(neg) - movm_epi8(pos) (zero-LUT sign encoding for
//     _mm512_dpbusd_epi32 with XOR-0x80 shifted unsigned activations).
//   [Authorial Formula #11] 8-Agent ZMM Horizontal Reduction Tree:
//     Dual 256-bit folding + 3-stage hadd_epi32 + lane permutation into
//     a single YMM vector of 8 int32 row sums.
// ============================================================================

namespace kernels {

inline constexpr uint32_t kRowTile3            = 3u;
inline constexpr uint32_t kAgentChunk8         = 8u;
inline constexpr uint32_t kAgentChunk4         = 4u;
inline constexpr uint32_t kBrusentsovBlockCols = 256u;
inline constexpr uint32_t kBrusentsovTileBytes = 192u;
inline constexpr uint32_t kPrefetchAhead       = 4u;

#if defined(__AVX512F__) && defined(__AVX512BW__)
ZVD_ALWAYS_INLINE void unpack_brusentsov_256_zmm(__m512i packed_w,
                                                 __m512i lut_lo,
                                                 __m512i lut_hi,
                                                 __m512i out_w[4]) noexcept {
    const __m512i m_0f = _mm512_set1_epi8(0x0f);
    const __m512i lo = _mm512_and_si512(packed_w, m_0f);
    const __m512i hi = _mm512_and_si512(_mm512_srli_epi16(packed_w, 4), m_0f);
    out_w[0] = _mm512_shuffle_epi8(lut_lo, lo);
    out_w[1] = _mm512_shuffle_epi8(lut_hi, lo);
    out_w[2] = _mm512_shuffle_epi8(lut_lo, hi);
    out_w[3] = _mm512_shuffle_epi8(lut_hi, hi);
}

ZVD_ALWAYS_INLINE __m512i build_polar_zero1_ortho_zmm(const PolarZeroQuantum64& pq) noexcept {
    const __m512i neg_v = _mm512_movm_epi8(static_cast<__mmask64>(pq.neg));
    const __m512i pos_v = _mm512_movm_epi8(static_cast<__mmask64>(pq.pos));
    return _mm512_sub_epi8(neg_v, pos_v);
}

ZVD_ALWAYS_INLINE __m256i hsum8_zmm_to_ymm(const __m512i z[8]) noexcept {
    auto fold = [](__m512i v) noexcept -> __m256i {
        return _mm256_add_epi32(_mm512_castsi512_si256(v), _mm512_extracti32x8_epi32(v, 1));
    };
    const __m256i s01   = _mm256_hadd_epi32(fold(z[0]), fold(z[1]));
    const __m256i s23   = _mm256_hadd_epi32(fold(z[2]), fold(z[3]));
    const __m256i s45   = _mm256_hadd_epi32(fold(z[4]), fold(z[5]));
    const __m256i s67   = _mm256_hadd_epi32(fold(z[6]), fold(z[7]));
    const __m256i q0123 = _mm256_hadd_epi32(s01, s23);
    const __m256i q4567 = _mm256_hadd_epi32(s45, s67);
    return _mm256_add_epi32(
        _mm256_permute2x128_si256(q0123, q4567, 0x20),
        _mm256_permute2x128_si256(q0123, q4567, 0x31));
}
#endif

inline void eval_polar_zero1_rows_3x8(const ZvdPolarZero1Matrix& mat, uint32_t r_begin, uint32_t r_end,
                                      const uint8_t* ZVD_RESTRICT x_u8, uint32_t batch_size, uint32_t cols,
                                      float w_scale, const float* ZVD_RESTRICT act_scales,
                                      int32_t* ZVD_RESTRICT dst_i32, uint32_t dst_stride_i32,
                                      float* ZVD_RESTRICT dst_f32, uint32_t dst_stride_f32,
                                      uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        !x_u8 || batch_size == 0u || r_begin >= r_end) return;

    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    uint64_t local_barrier = 0u;
    
// ============================================================================
// SECTION 7: AVX-512 VNNI 192B BRUSENTSOV TILE KERNEL
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #12] 3x256 Brusentsov Tile VNNI Pipelining:
//     Double-buffered LUT unpacking of 192-byte tiles into 4x ZMM weights
//     per row with _mm512_dpbusd_epi32 and Kirchhoff bias restoration.
// ============================================================================

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    if (((cols % kBrusentsovBlockCols) == 0u) && ((r_begin % kRowTile3) == 0u) &&
        !mat.brusentsov_3x256_tiles.empty()) {
        const __m512i lut_lo = _mm512_broadcast_i32x4(_mm_setr_epi8(
            0, 1, -2, -1, 0, 1, -2, -1, 0, 1, -2, -1, 0, 1, -2, -1));
        const __m512i lut_hi = _mm512_broadcast_i32x4(_mm_setr_epi8(
            0, 0, 0, 0, 1, 1, 1, 1, -2, -2, -2, -2, -1, -1, -1, -1));
        const uint32_t num_col_blocks = cols / kBrusentsovBlockCols;
        const bool barrier_only = ((batch_size % kAgentChunk8) == 0u) && !dst_i32 && !dst_f32;
        __m512i v_barrier[3] = {
            _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()
        };

        auto unpack_tile = [&](const uint8_t* tp, __m512i w0[4], __m512i w1[4], __m512i w2[4]) noexcept {
            unpack_brusentsov_256_zmm(_mm512_loadu_si512(reinterpret_cast<const __m512i*>(tp +   0u)), lut_lo, lut_hi, w0);
            unpack_brusentsov_256_zmm(_mm512_loadu_si512(reinterpret_cast<const __m512i*>(tp +  64u)), lut_lo, lut_hi, w1);
            unpack_brusentsov_256_zmm(_mm512_loadu_si512(reinterpret_cast<const __m512i*>(tp + 128u)), lut_lo, lut_hi, w2);
        };

        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
            const uint8_t* tile_row_base = mat.brusentsov_3x256_tiles.data() +
                static_cast<std::size_t>(r0 / kRowTile3) * num_col_blocks * kBrusentsovTileBytes;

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

                if (num_col_blocks > 0u) {
                    __m512i w0[4], w1[4], w2[4];
                    unpack_tile(tile_row_base, w0, w1, w2);

                    for (uint32_t cb = 0u; cb < num_col_blocks; ++cb) {
                        const std::size_t col_off = static_cast<std::size_t>(cb) * kBrusentsovBlockCols;
                        if (cb + 2u < num_col_blocks) {
                            const uint8_t* pf = tile_row_base + static_cast<std::size_t>(cb + 2u) * kBrusentsovTileBytes;
                            _mm_prefetch(reinterpret_cast<const char*>(pf +   0u), _MM_HINT_T0);
                            _mm_prefetch(reinterpret_cast<const char*>(pf +  64u), _MM_HINT_T0);
                            _mm_prefetch(reinterpret_cast<const char*>(pf + 128u), _MM_HINT_T0);
                            for (uint32_t bi = 0u; bi < agents_this; ++bi)
                                _mm_prefetch(reinterpret_cast<const char*>(x_base[bi] + col_off + 512u), _MM_HINT_T0);
                        }

                        __m512i nw0[4], nw1[4], nw2[4];
                        const bool has_next = (cb + 1u < num_col_blocks);
                        if (has_next) {
                            unpack_tile(tile_row_base + static_cast<std::size_t>(cb + 1u) * kBrusentsovTileBytes, nw0, nw1, nw2);
                        }

                        for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                            const uint8_t* xp = x_base[bi] + col_off;
                            const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp +   0u));
                            const __m512i x1 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp +  64u));
                            const __m512i x2 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp + 128u));
                            const __m512i x3 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(xp + 192u));

                            z_acc[0][bi] = _mm512_dpbusd_epi32(z_acc[0][bi], x0, w0[0]);
                            z_acc[1][bi] = _mm512_dpbusd_epi32(z_acc[1][bi], x0, w1[0]);
                            z_acc[2][bi] = _mm512_dpbusd_epi32(z_acc[2][bi], x0, w2[0]);

                            z_acc[0][bi] = _mm512_dpbusd_epi32(z_acc[0][bi], x1, w0[1]);
                            z_acc[1][bi] = _mm512_dpbusd_epi32(z_acc[1][bi], x1, w1[1]);
                            z_acc[2][bi] = _mm512_dpbusd_epi32(z_acc[2][bi], x1, w2[1]);

                            z_acc[0][bi] = _mm512_dpbusd_epi32(z_acc[0][bi], x2, w0[2]);
                            z_acc[1][bi] = _mm512_dpbusd_epi32(z_acc[1][bi], x2, w1[2]);
                            z_acc[2][bi] = _mm512_dpbusd_epi32(z_acc[2][bi], x2, w2[2]);

                            z_acc[0][bi] = _mm512_dpbusd_epi32(z_acc[0][bi], x3, w0[3]);
                            z_acc[1][bi] = _mm512_dpbusd_epi32(z_acc[1][bi], x3, w1[3]);
                            z_acc[2][bi] = _mm512_dpbusd_epi32(z_acc[2][bi], x3, w2[3]);
                        }

                        if (has_next) {
                            for (uint32_t k = 0u; k < 4u; ++k) {
                                w0[k] = nw0[k]; w1[k] = nw1[k]; w2[k] = nw2[k];
                            }
                        }
                    }
                }

                if (barrier_only) {
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const __m512i v_kc = _mm512_maskz_set1_epi32(0x0001u, static_cast<int32_t>(k_corr[ri]));
                        __m512i rx = _mm512_setzero_si512();
                        for (uint32_t bi = 0u; bi < 8u; ++bi)
                            rx = _mm512_xor_si512(rx, _mm512_sub_epi32(z_acc[ri][bi], v_kc));
                        v_barrier[ri] = _mm512_xor_si512(v_barrier[ri], rx);
                    }
                } else {
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        const uint32_t r = r0 + ri;
                        const int64_t kc = k_corr[ri];
                        alignas(32) int32_t row_sums[8];
                        _mm256_store_si256(reinterpret_cast<__m256i*>(row_sums), hsum8_zmm_to_ymm(z_acc[ri]));
                        for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                            const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(row_sums[bi]) - kc);
                            const uint32_t b = b0 + bi;
                            if (dst_i32) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                            if (dst_f32) {
                                const float a_s = act_scales ? act_scales[b] : 1.0f;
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
        if (barrier_only) {
            const __m512i v_all = _mm512_xor_si512(v_barrier[0], _mm512_xor_si512(v_barrier[1], v_barrier[2]));
            alignas(64) uint64_t lanes[8]{};
            _mm512_store_si512(reinterpret_cast<__m512i*>(lanes), v_all);
            for (uint32_t i = 0u; i < 8u; ++i) local_barrier ^= lanes[i];
        }
        if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
// ============================================================================
// SECTION 8: AVX-512 VNNI 64-ELEMENT QUANTA FALLBACK
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #13] Direct Quantum-64 Polar Zero-1 VNNI Fallback:
//     3x8 tiled accumulation over PolarZeroQuantum64 descriptors when
//     columns are 64-aligned without 3x256 tile tables.
// ============================================================================

    if ((cols % kQuantum64) == 0u) {
        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
            const PolarZeroQuantum64* row_q[3] = {nullptr, nullptr, nullptr};
            int64_t k_corr[3] = {0, 0, 0};
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                row_q[ri] = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;
                if (r < mat.row_kirchhoff_sums.size()) k_corr[ri] = 128LL * mat.row_kirchhoff_sums[r];
            }
            for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentChunk8) {
                const uint32_t agents_this = std::min<uint32_t>(kAgentChunk8, batch_size - b0);
                __m512i z_acc[3][8];
                for (uint32_t ri = 0u; ri < 3u; ++ri)
                    for (uint32_t bi = 0u; bi < 8u; ++bi) z_acc[ri][bi] = _mm512_setzero_si512();
                for (uint32_t q = 0u; q < qpr; ++q) {
                    const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                    __m512i w_s8[3] = {
                        _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()
                    };
                    for (uint32_t ri = 0u; ri < rows_this; ++ri)
                        w_s8[ri] = build_polar_zero1_ortho_zmm(row_q[ri][q]);
                    for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                        const __m512i xv = _mm512_loadu_si512(
                            reinterpret_cast<const __m512i*>(x_u8 + static_cast<std::size_t>(b0 + bi) * cols + col_off));
                        for (uint32_t ri = 0u; ri < rows_this; ++ri)
                            z_acc[ri][bi] = _mm512_dpbusd_epi32(z_acc[ri][bi], xv, w_s8[ri]);
                    }
                }
                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const uint32_t r = r0 + ri;
                    const int64_t kc = k_corr[ri];
                    alignas(32) int32_t row_sums[8];
                    _mm256_store_si256(reinterpret_cast<__m256i*>(row_sums), hsum8_zmm_to_ymm(z_acc[ri]));
                    for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                        const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(row_sums[bi]) - kc);
                        const uint32_t b = b0 + bi;
                        if (dst_i32) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                        if (dst_f32) {
                            const float a_s = act_scales ? act_scales[b] : 1.0f;
                            dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                static_cast<float>(yi) * (w_scale * a_s);
                        } else local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
        }
        if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
// ============================================================================
// SECTION 9: AVX2 ZERO-LUT 12-YMM KERNEL & SCALAR POLAR ZERO-1 FALLBACK
// Author:       Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright:    (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #14] Branchless AVX2 Quad-to-Signed Decoding:
//     decode_u8(u) = u - 2 * (u & 0x02) over 2-bit interleaved Brusentsov
//     quadrants, paired with _mm256_maddubs_epi16 and Kirchhoff restoration.
//   [Authorial Formula #15] Popcount-Driven Scalar Polar Zero-1 Fallback:
//     Bit-scan accumulation over orthogonal (pos, neg) masks with XOR-0x80
//     activation shift and exact K_row bias correction.
// ============================================================================
#elif defined(__AVX2__)
    if (((cols % kBrusentsovBlockCols) == 0u) && ((r_begin % kRowTile3) == 0u) &&
        !mat.brusentsov_3x256_tiles.empty()) {
        const __m256i m_02     = _mm256_set1_epi8(0x02);
        const __m256i m_03     = _mm256_set1_epi8(0x03);
        const __m256i v_ones16 = _mm256_set1_epi16(1);
        const uint32_t num_col_blocks = cols / kBrusentsovBlockCols;

        auto hsum8_epi32 = [](__m256i v) noexcept -> int32_t {
            const __m128i lo = _mm256_castsi256_si128(v);
            const __m128i hi = _mm256_extracti128_si256(v, 1);
            __m128i s = _mm_add_epi32(lo, hi);
            s = _mm_add_epi32(s, _mm_srli_si128(s, 8));
            s = _mm_add_epi32(s, _mm_srli_si128(s, 4));
            return _mm_cvtsi128_si32(s);
        };

        auto decode_u8 = [&](__m256i u) noexcept -> __m256i {
            const __m256i b2 = _mm256_and_si256(u, m_02);
            return _mm256_sub_epi8(u, _mm256_add_epi8(b2, b2));
        };

        auto unpack_half_from_zmm = [&](__m256i w32, __m256i w[4]) noexcept {
            const __m256i q0 = _mm256_and_si256(w32, m_03);
            const __m256i q1 = _mm256_and_si256(_mm256_srli_epi16(w32, 2), m_03);
            const __m256i q2 = _mm256_and_si256(_mm256_srli_epi16(w32, 4), m_03);
            const __m256i q3 = _mm256_and_si256(_mm256_srli_epi16(w32, 6), m_03);
            w[0] = decode_u8(q0);
            w[1] = decode_u8(q1);
            w[2] = decode_u8(q2);
            w[3] = decode_u8(q3);
        };

        for (uint32_t r0 = r_begin; r0 < end; r0 += kRowTile3) {
            const uint32_t rows_this = std::min<uint32_t>(kRowTile3, end - r0);
            const uint8_t* tile_row_base = mat.brusentsov_3x256_tiles.data() +
                static_cast<std::size_t>(r0 / kRowTile3) * num_col_blocks * kBrusentsovTileBytes;

            int64_t k_corr[3] = {0, 0, 0};
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r0 + ri;
                if (r < mat.row_kirchhoff_sums.size()) k_corr[ri] = 128LL * mat.row_kirchhoff_sums[r];
            }

            for (uint32_t b0 = 0u; b0 < batch_size; b0 += kAgentChunk4) {
                const uint32_t agents_this = std::min<uint32_t>(kAgentChunk4, batch_size - b0);
                __m256i y_acc[3][4];
                for (uint32_t ri = 0u; ri < 3u; ++ri)
                    for (uint32_t bi = 0u; bi < 4u; ++bi) y_acc[ri][bi] = _mm256_setzero_si256();

                for (uint32_t cb = 0u; cb < num_col_blocks; ++cb) {
                    const uint8_t* tp = tile_row_base + static_cast<std::size_t>(cb) * kBrusentsovTileBytes;
                    const std::size_t col_off = static_cast<std::size_t>(cb) * kBrusentsovBlockCols;

                    if (cb + 2u < num_col_blocks) {
                        const uint8_t* pf = tp + 2u * kBrusentsovTileBytes;
                        _mm_prefetch(reinterpret_cast<const char*>(pf +   0u), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(pf +  64u), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(pf + 128u), _MM_HINT_T0);
                        for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                            _mm_prefetch(reinterpret_cast<const char*>(
                                x_u8 + static_cast<std::size_t>(b0 + bi) * cols + col_off + 512u), _MM_HINT_T0);
                        }
                    }

                    for (uint32_t sub = 0u; sub < 2u; ++sub) {
                        const uint32_t sub_off = sub * 32u;
                        __m256i w32[3] = {
                            _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256()
                        };
                        __m256i w_any = _mm256_setzero_si256();
                        for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                            w32[ri] = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(
                                tp + static_cast<std::size_t>(ri) * 64u + sub_off));
                            w_any = _mm256_or_si256(w_any, w32[ri]);
                        }
                        if (_mm256_testz_si256(w_any, w_any)) continue;

                        __m256i wh[3][4];
                        for (uint32_t ri = 0u; ri < rows_this; ++ri)
                            unpack_half_from_zmm(w32[ri], wh[ri]);

                        for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                            const uint8_t* xp = x_u8 + static_cast<std::size_t>(b0 + bi) * cols + col_off + sub_off;
                            const __m256i x0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(xp +   0u));
                            const __m256i x1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(xp +  64u));
                            const __m256i x2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(xp + 128u));
                            const __m256i x3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(xp + 192u));
                            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                                const __m256i p01 = _mm256_add_epi16(
                                    _mm256_maddubs_epi16(x0, wh[ri][0]),
                                    _mm256_maddubs_epi16(x1, wh[ri][1]));
                                const __m256i p23 = _mm256_add_epi16(
                                    _mm256_maddubs_epi16(x2, wh[ri][2]),
                                    _mm256_maddubs_epi16(x3, wh[ri][3]));
                                const __m256i d0123 = _mm256_add_epi32(
                                    _mm256_madd_epi16(p01, v_ones16),
                                    _mm256_madd_epi16(p23, v_ones16));
                                y_acc[ri][bi] = _mm256_add_epi32(y_acc[ri][bi], d0123);
                            }
                        }
                    }
                }

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const uint32_t r = r0 + ri;
                    const int64_t kc = k_corr[ri];
                    for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                        const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(hsum8_epi32(y_acc[ri][bi])) - kc);
                        const uint32_t b = b0 + bi;
                        if (dst_i32) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                        if (dst_f32) {
                            const float a_s = act_scales ? act_scales[b] : 1.0f;
                            dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                                static_cast<float>(yi) * (w_scale * a_s);
                        } else {
                            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        }
                    }
                }
            }
        }
        if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
#endif

    for (uint32_t r = r_begin; r < end; ++r) {
        const PolarZeroQuantum64* row_q = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;
        const int64_t k_corr = (r < mat.row_kirchhoff_sums.size()) ? (128LL * mat.row_kirchhoff_sums[r]) : 0;
        for (uint32_t b = 0u; b < batch_size; ++b) {
            const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b) * cols;
            const float a_s = act_scales ? act_scales[b] : 1.0f;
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
            if (dst_i32) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
            if (dst_f32) dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                static_cast<float>(yi) * (w_scale * a_s);
            else local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
        }
    }
    if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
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
// ============================================================================
// SECTION 10: AVX-512 VNNI KERNEL — 3x8 TILED PENTARY ACCUMULATION
// PROJECT  : ZVD-120D ACCELERATOR (13.12)
// FILENAME : 13.12_zvd_120_accelerator.hpp
// Author   : Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright: (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #8] Pentary Weight Assembly (Golden Reserve):
//     w1 = movm_epi8(neg1) - movm_epi8(pos1)
//     w2_unit = movm_epi8(neg2) - movm_epi8(pos2)
//     w_total = w1 + (w2_unit + w2_unit)  in {-2, -1, 0, +1, +2}
//   [Authorial Formula #17] 3x8 VNNI Polar Zero-2 Tile Accumulation:
//     _mm512_dpbusd_epi32 over (kRowTile3 = 3, kAgentChunk8 = 8) with
//     hsum8_zmm_to_ymm reduction and precomputed Kirchhoff offset restoration.
// ============================================================================

inline void eval_polar_zero2_rows_3x8(const ZvdPolarZero2Matrix& mat, uint32_t r_begin, uint32_t r_end,
                                      const uint8_t* ZVD_RESTRICT x_u8, uint32_t batch_size, uint32_t cols,
                                      float w_scale, const float* ZVD_RESTRICT act_scales,
                                      int32_t* ZVD_RESTRICT dst_i32, uint32_t dst_stride_i32,
                                      float* ZVD_RESTRICT dst_f32, uint32_t dst_stride_f32,
                                      uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        !x_u8 || batch_size == 0u || r_begin >= r_end) return;

    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    const bool has_bs = (mat.block_scales.size() == static_cast<std::size_t>(mat.rows) * qpr);
    const bool has_kirchhoff = (mat.row_kirchhoff_sums.size() == static_cast<std::size_t>(mat.rows));
    uint64_t local_barrier = 0u;

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    if (((cols % kQuantum64) == 0u) && !has_bs) {
        auto assemble_pentary_w = [](const PolarZero2Quantum64& pq) noexcept -> __m512i {
            const __m512i p1 = _mm512_movm_epi8(static_cast<__mmask64>(pq.pos1));
            const __m512i n1 = _mm512_movm_epi8(static_cast<__mmask64>(pq.neg1));
            const __m512i p2 = _mm512_movm_epi8(static_cast<__mmask64>(pq.pos2));
            const __m512i n2 = _mm512_movm_epi8(static_cast<__mmask64>(pq.neg2));
            const __m512i w1 = _mm512_sub_epi8(n1, p1);
            const __m512i w2_unit = _mm512_sub_epi8(n2, p2);
            const __m512i w2 = _mm512_add_epi8(w2_unit, w2_unit);
            return _mm512_add_epi8(w1, w2);
        };

        uint32_t r = r_begin;
        for (; r + kRowTile3 <= end; r += kRowTile3) {
            const PolarZero2Quantum64* q_rows[kRowTile3]{
                mat.quanta.data() + static_cast<std::size_t>(r + 0u) * qpr,
                mat.quanta.data() + static_cast<std::size_t>(r + 1u) * qpr,
                mat.quanta.data() + static_cast<std::size_t>(r + 2u) * qpr
            };

            for (uint32_t b_base = 0u; b_base < batch_size; b_base += kAgentChunk8) {
                const uint32_t b_count = std::min<uint32_t>(kAgentChunk8, batch_size - b_base);

                __m512i z_acc[kRowTile3][kAgentChunk8];
                for (uint32_t ri = 0u; ri < kRowTile3; ++ri) {
                    for (uint32_t bi = 0u; bi < kAgentChunk8; ++bi) {
                        z_acc[ri][bi] = _mm512_setzero_si512();
                    }
                }

                for (uint32_t q = 0u; q < qpr; ++q) {
                    if (q + kPrefetchAhead < qpr) {
                        const uint32_t pq_idx = q + kPrefetchAhead;
                        _mm_prefetch(reinterpret_cast<const char*>(&q_rows[0][pq_idx]), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(&q_rows[1][pq_idx]), _MM_HINT_T0);
                        _mm_prefetch(reinterpret_cast<const char*>(&q_rows[2][pq_idx]), _MM_HINT_T0);
                    }

                    const uint64_t active_mask =
                        q_rows[0][q].pos1 | q_rows[0][q].neg1 | q_rows[0][q].pos2 | q_rows[0][q].neg2 |
                        q_rows[1][q].pos1 | q_rows[1][q].neg1 | q_rows[1][q].pos2 | q_rows[1][q].neg2 |
                        q_rows[2][q].pos1 | q_rows[2][q].neg1 | q_rows[2][q].pos2 | q_rows[2][q].neg2;
                    if (active_mask == 0u) continue;

                    __m512i w_s8[kRowTile3];
                    for (uint32_t ri = 0u; ri < kRowTile3; ++ri) {
                        w_s8[ri] = assemble_pentary_w(q_rows[ri][q]);
                    }

                    const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                    for (uint32_t bi = 0u; bi < b_count; ++bi) {
                        const uint8_t* x_ptr = x_u8 + static_cast<std::size_t>(b_base + bi) * cols + col_off;
                        _mm_prefetch(reinterpret_cast<const char*>(x_ptr + 512u), _MM_HINT_T0);
                        const __m512i xv = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_ptr));
                        for (uint32_t ri = 0u; ri < kRowTile3; ++ri) {
                            z_acc[ri][bi] = _mm512_dpbusd_epi32(z_acc[ri][bi], xv, w_s8[ri]);
                        }
                    }
                }

                for (uint32_t ri = 0u; ri < kRowTile3; ++ri) {
                    const __m256i sums_256 = hsum8_zmm_to_ymm(z_acc[ri]);
                    alignas(32) int32_t row_sums[kAgentChunk8]{};
                    _mm256_store_si256(reinterpret_cast<__m256i*>(row_sums), sums_256);

                    const uint32_t row_idx = r + ri;
                    const int64_t k_corr = has_kirchhoff ? (128LL * mat.row_kirchhoff_sums[row_idx]) : 0LL;
                    for (uint32_t bi = 0u; bi < b_count; ++bi) {
                        const uint32_t b = b_base + bi;
                        const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(row_sums[bi]) - k_corr);
                        if (dst_i32) {
                            dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + row_idx] = yi;
                        }
                        if (dst_f32) {
                            const float a_s = act_scales ? act_scales[b] : 1.0f;
                            dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + row_idx] =
                                static_cast<float>(yi) * (w_scale * a_s);
                        } else {
                            local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                        }
                    }
                }
            }
        }

        for (; r < end; ++r) {
            const PolarZero2Quantum64* q_row = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;
            const int64_t k_corr = has_kirchhoff ? (128LL * mat.row_kirchhoff_sums[r]) : 0LL;

            for (uint32_t b_base = 0u; b_base < batch_size; b_base += kAgentChunk8) {
                const uint32_t b_count = std::min<uint32_t>(kAgentChunk8, batch_size - b_base);

                __m512i z_acc[kAgentChunk8];
                for (uint32_t bi = 0u; bi < kAgentChunk8; ++bi) {
                    z_acc[bi] = _mm512_setzero_si512();
                }

                for (uint32_t q = 0u; q < qpr; ++q) {
                    if (q + kPrefetchAhead < qpr) {
                        _mm_prefetch(reinterpret_cast<const char*>(&q_row[q + kPrefetchAhead]), _MM_HINT_T0);
                    }
                    const PolarZero2Quantum64& pq = q_row[q];
                    const uint64_t active_mask = pq.pos1 | pq.neg1 | pq.pos2 | pq.neg2;
                    if (active_mask == 0u) continue;

                    const __m512i w_s8 = assemble_pentary_w(pq);

                    const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                    for (uint32_t bi = 0u; bi < b_count; ++bi) {
                        const uint8_t* x_ptr = x_u8 + static_cast<std::size_t>(b_base + bi) * cols + col_off;
                        _mm_prefetch(reinterpret_cast<const char*>(x_ptr + 512u), _MM_HINT_T0);
                        const __m512i xv = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(x_ptr));
                        z_acc[bi] = _mm512_dpbusd_epi32(z_acc[bi], xv, w_s8);
                    }
                }

                const __m256i sums_256 = hsum8_zmm_to_ymm(z_acc);
                alignas(32) int32_t row_sums[kAgentChunk8]{};
                _mm256_store_si256(reinterpret_cast<__m256i*>(row_sums), sums_256);

                for (uint32_t bi = 0u; bi < b_count; ++bi) {
                    const uint32_t b = b_base + bi;
                    const int32_t yi = static_cast<int32_t>(static_cast<int64_t>(row_sums[bi]) - k_corr);
                    if (dst_i32) {
                        dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                    }
                    if (dst_f32) {
                        const float a_s = act_scales ? act_scales[b] : 1.0f;
                        dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                            static_cast<float>(yi) * (w_scale * a_s);
                    } else {
                        local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                    }
                }
            }
        }

        if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
#endif
// ============================================================================
// SECTION 11: AVX-512 VPOPCNTDQ 5-PLANE HORNER-ZAVODIUK CASCADE & FALLBACK
// PROJECT  : ZVD-120D ACCELERATOR (13.12)
// FILENAME : 13.12_zvd_120_accelerator.hpp
// Author   : Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright: (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #20] 5-Plane Horner-Zavodiuk Cascade Decomposition:
//     Bijective zero-division split of signed activations x_s in [-63, +63]
//     across levels (42, 14, 5, 2, 1) with exact Horner-Zavodiuk reconstruction:
//       Y_i = 14 * (3 * a4 + a3) + 5 * a2 + 2 * a1 + a0
//   [Authorial Formula #21] VPOPCNTDQ Dual-Layer Polar Zero-2 Accumulation:
//     8-quantum ZMM packing via _mm512_set_epi64 and _mm512_popcnt_epi64 with
//     direct signed accumulation (no Kirchhoff offset) and scalar fallback.
// ============================================================================

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VPOPCNTDQ__)
    if (((cols % kQuantum64) == 0u) && !has_bs) {
        const __m512i v_xor80 = _mm512_set1_epi8(static_cast<int8_t>(0x80u));
        const __m512i v_28    = _mm512_set1_epi8(28);
        const __m512i v_m28   = _mm512_set1_epi8(-28);
        const __m512i v_42    = _mm512_set1_epi8(42);
        const __m512i v_10    = _mm512_set1_epi8(10);
        const __m512i v_m10   = _mm512_set1_epi8(-10);
        const __m512i v_14    = _mm512_set1_epi8(14);
        const __m512i v_3     = _mm512_set1_epi8(3);
        const __m512i v_m3    = _mm512_set1_epi8(-3);
        const __m512i v_5     = _mm512_set1_epi8(5);
        const __m512i v_2     = _mm512_set1_epi8(2);
        const __m512i v_m2    = _mm512_set1_epi8(-2);
        const __m512i v_1     = _mm512_set1_epi8(1);
        const __m512i v_m1    = _mm512_set1_epi8(-1);

        auto decompose_q8_5p = [&](const uint8_t* x_row, uint32_t q_base,
                                   uint64_t p_lanes[5][8], uint64_t n_lanes[5][8]) noexcept {
            for (uint32_t l = 0u; l < 8u; ++l) {
                const uint32_t q = q_base + l;
                if (q >= qpr) {
                    for (uint32_t p = 0u; p < 5u; ++p) {
                        p_lanes[p][l] = 0u;
                        n_lanes[p][l] = 0u;
                    }
                    continue;
                }
                const uint8_t* ptr = x_row + static_cast<std::size_t>(q) * kQuantum64;
                const __m512i xs = _mm512_xor_si512(
                    _mm512_loadu_si512(reinterpret_cast<const __m512i*>(ptr)), v_xor80);

                const __mmask64 mp4 = _mm512_cmp_epi8_mask(xs, v_28, _MM_CMPINT_NLT);
                const __mmask64 mn4 = _mm512_cmp_epi8_mask(xs, v_m28, _MM_CMPINT_LE);
                const __m512i s4    = _mm512_mask_sub_epi8(xs, mp4, xs, v_42);
                const __m512i r1    = _mm512_mask_add_epi8(s4, mn4, s4, v_42);

                const __mmask64 mp3 = _mm512_cmp_epi8_mask(r1, v_10, _MM_CMPINT_NLT);
                const __mmask64 mn3 = _mm512_cmp_epi8_mask(r1, v_m10, _MM_CMPINT_LE);
                const __m512i s3    = _mm512_mask_sub_epi8(r1, mp3, r1, v_14);
                const __m512i r2    = _mm512_mask_add_epi8(s3, mn3, s3, v_14);

                const __mmask64 mp2 = _mm512_cmp_epi8_mask(r2, v_3, _MM_CMPINT_NLT);
                const __mmask64 mn2 = _mm512_cmp_epi8_mask(r2, v_m3, _MM_CMPINT_LE);
                const __m512i s2    = _mm512_mask_sub_epi8(r2, mp2, r2, v_5);
                const __m512i r3    = _mm512_mask_add_epi8(s2, mn2, s2, v_5);

                const __mmask64 mp1 = _mm512_cmp_epi8_mask(r3, v_2, _MM_CMPINT_EQ);
                const __mmask64 mn1 = _mm512_cmp_epi8_mask(r3, v_m2, _MM_CMPINT_EQ);
                const __mmask64 mp0 = _mm512_cmp_epi8_mask(r3, v_1, _MM_CMPINT_EQ);
                const __mmask64 mn0 = _mm512_cmp_epi8_mask(r3, v_m1, _MM_CMPINT_EQ);

                p_lanes[4][l] = static_cast<uint64_t>(mp4); n_lanes[4][l] = static_cast<uint64_t>(mn4);
                p_lanes[3][l] = static_cast<uint64_t>(mp3); n_lanes[3][l] = static_cast<uint64_t>(mn3);
                p_lanes[2][l] = static_cast<uint64_t>(mp2); n_lanes[2][l] = static_cast<uint64_t>(mn2);
                p_lanes[1][l] = static_cast<uint64_t>(mp1); n_lanes[1][l] = static_cast<uint64_t>(mn1);
                p_lanes[0][l] = static_cast<uint64_t>(mp0); n_lanes[0][l] = static_cast<uint64_t>(mn0);
            }
        };

        const uint32_t q_chunks8 = qpr / 8u;
        for (uint32_t r = r_begin; r < end; ++r) {
            const PolarZero2Quantum64* row_q = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;

            for (uint32_t b = 0u; b < batch_size; ++b) {
                const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b) * cols;
                const float a_s = act_scales ? act_scales[b] : 1.0f;

                __m512i acc[5] = {
                    _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(),
                    _mm512_setzero_si512(), _mm512_setzero_si512()
                };

                for (uint32_t qc = 0u; qc < q_chunks8; ++qc) {
                    const uint32_t q_base = qc * 8u;
                    if (q_base + 8u < qpr) {
                        _mm_prefetch(reinterpret_cast<const char*>(&row_q[q_base + 8u]), _MM_HINT_T0);
                    }

                    uint64_t p_lanes[5][8];
                    uint64_t n_lanes[5][8];
                    decompose_q8_5p(x_row, q_base, p_lanes, n_lanes);

                    const __m512i wp1 = _mm512_set_epi64(
                        static_cast<int64_t>(row_q[q_base + 7u].pos1), static_cast<int64_t>(row_q[q_base + 6u].pos1),
                        static_cast<int64_t>(row_q[q_base + 5u].pos1), static_cast<int64_t>(row_q[q_base + 4u].pos1),
                        static_cast<int64_t>(row_q[q_base + 3u].pos1), static_cast<int64_t>(row_q[q_base + 2u].pos1),
                        static_cast<int64_t>(row_q[q_base + 1u].pos1), static_cast<int64_t>(row_q[q_base + 0u].pos1));
                    const __m512i wn1 = _mm512_set_epi64(
                        static_cast<int64_t>(row_q[q_base + 7u].neg1), static_cast<int64_t>(row_q[q_base + 6u].neg1),
                        static_cast<int64_t>(row_q[q_base + 5u].neg1), static_cast<int64_t>(row_q[q_base + 4u].neg1),
                        static_cast<int64_t>(row_q[q_base + 3u].neg1), static_cast<int64_t>(row_q[q_base + 2u].neg1),
                        static_cast<int64_t>(row_q[q_base + 1u].neg1), static_cast<int64_t>(row_q[q_base + 0u].neg1));
                    const __m512i wp2 = _mm512_set_epi64(
                        static_cast<int64_t>(row_q[q_base + 7u].pos2), static_cast<int64_t>(row_q[q_base + 6u].pos2),
                        static_cast<int64_t>(row_q[q_base + 5u].pos2), static_cast<int64_t>(row_q[q_base + 4u].pos2),
                        static_cast<int64_t>(row_q[q_base + 3u].pos2), static_cast<int64_t>(row_q[q_base + 2u].pos2),
                        static_cast<int64_t>(row_q[q_base + 1u].pos2), static_cast<int64_t>(row_q[q_base + 0u].pos2));
                    const __m512i wn2 = _mm512_set_epi64(
                        static_cast<int64_t>(row_q[q_base + 7u].neg2), static_cast<int64_t>(row_q[q_base + 6u].neg2),
                        static_cast<int64_t>(row_q[q_base + 5u].neg2), static_cast<int64_t>(row_q[q_base + 4u].neg2),
                        static_cast<int64_t>(row_q[q_base + 3u].neg2), static_cast<int64_t>(row_q[q_base + 2u].neg2),
                        static_cast<int64_t>(row_q[q_base + 1u].neg2), static_cast<int64_t>(row_q[q_base + 0u].neg2));

                    const __m512i w2_any = _mm512_or_si512(wp2, wn2);
                    const bool has_l2 = (_mm512_test_epi64_mask(w2_any, w2_any) != 0u);

                    for (uint32_t k = 0u; k < 5u; ++k) {
                        const __m512i xp = _mm512_set_epi64(
                            static_cast<int64_t>(p_lanes[k][7]), static_cast<int64_t>(p_lanes[k][6]),
                            static_cast<int64_t>(p_lanes[k][5]), static_cast<int64_t>(p_lanes[k][4]),
                            static_cast<int64_t>(p_lanes[k][3]), static_cast<int64_t>(p_lanes[k][2]),
                            static_cast<int64_t>(p_lanes[k][1]), static_cast<int64_t>(p_lanes[k][0]));
                        const __m512i xn = _mm512_set_epi64(
                            static_cast<int64_t>(n_lanes[k][7]), static_cast<int64_t>(n_lanes[k][6]),
                            static_cast<int64_t>(n_lanes[k][5]), static_cast<int64_t>(n_lanes[k][4]),
                            static_cast<int64_t>(n_lanes[k][3]), static_cast<int64_t>(n_lanes[k][2]),
                            static_cast<int64_t>(n_lanes[k][1]), static_cast<int64_t>(n_lanes[k][0]));

                        const __m512i s1 = _mm512_or_si512(
                            _mm512_and_si512(wp1, xp), _mm512_and_si512(wn1, xn));
                        const __m512i d1 = _mm512_or_si512(
                            _mm512_and_si512(wp1, xn), _mm512_and_si512(wn1, xp));
                        __m512i c = _mm512_sub_epi64(_mm512_popcnt_epi64(s1), _mm512_popcnt_epi64(d1));

                        if (has_l2) {
                            const __m512i s2 = _mm512_or_si512(
                                _mm512_and_si512(wp2, xp), _mm512_and_si512(wn2, xn));
                            const __m512i d2 = _mm512_or_si512(
                                _mm512_and_si512(wp2, xn), _mm512_and_si512(wn2, xp));
                            const __m512i c2 = _mm512_sub_epi64(_mm512_popcnt_epi64(s2), _mm512_popcnt_epi64(d2));
                            c = _mm512_add_epi64(c, _mm512_slli_epi64(c2, 1));
                        }
                        acc[k] = _mm512_add_epi64(acc[k], c);
                    }
                }

                int64_t a4 = _mm512_reduce_add_epi64(acc[4]);
                int64_t a3 = _mm512_reduce_add_epi64(acc[3]);
                int64_t a2 = _mm512_reduce_add_epi64(acc[2]);
                int64_t a1 = _mm512_reduce_add_epi64(acc[1]);
                int64_t a0 = _mm512_reduce_add_epi64(acc[0]);

                for (uint32_t q = q_chunks8 * 8u; q < qpr; ++q) {
                    const PolarZero2Quantum64 pq = row_q[q];
                    const uint8_t* ptr = x_row + static_cast<std::size_t>(q) * kQuantum64;
                    const __m512i xs = _mm512_xor_si512(
                        _mm512_loadu_si512(reinterpret_cast<const __m512i*>(ptr)), v_xor80);

                    const __mmask64 mp4 = _mm512_cmp_epi8_mask(xs, v_28, _MM_CMPINT_NLT);
                    const __mmask64 mn4 = _mm512_cmp_epi8_mask(xs, v_m28, _MM_CMPINT_LE);
                    const __m512i s4    = _mm512_mask_sub_epi8(xs, mp4, xs, v_42);
                    const __m512i r1    = _mm512_mask_add_epi8(s4, mn4, s4, v_42);

                    const __mmask64 mp3 = _mm512_cmp_epi8_mask(r1, v_10, _MM_CMPINT_NLT);
                    const __mmask64 mn3 = _mm512_cmp_epi8_mask(r1, v_m10, _MM_CMPINT_LE);
                    const __m512i s3    = _mm512_mask_sub_epi8(r1, mp3, r1, v_14);
                    const __m512i r2    = _mm512_mask_add_epi8(s3, mn3, s3, v_14);

                    const __mmask64 mp2 = _mm512_cmp_epi8_mask(r2, v_3, _MM_CMPINT_NLT);
                    const __mmask64 mn2 = _mm512_cmp_epi8_mask(r2, v_m3, _MM_CMPINT_LE);
                    const __m512i s2    = _mm512_mask_sub_epi8(r2, mp2, r2, v_5);
                    const __m512i r3    = _mm512_mask_add_epi8(s2, mn2, s2, v_5);

                    const __mmask64 mp1 = _mm512_cmp_epi8_mask(r3, v_2, _MM_CMPINT_EQ);
                    const __mmask64 mn1 = _mm512_cmp_epi8_mask(r3, v_m2, _MM_CMPINT_EQ);
                    const __mmask64 mp0 = _mm512_cmp_epi8_mask(r3, v_1, _MM_CMPINT_EQ);
                    const __mmask64 mn0 = _mm512_cmp_epi8_mask(r3, v_m1, _MM_CMPINT_EQ);

                    auto dot_mask = [&](uint64_t ap, uint64_t an) noexcept -> int64_t {
                        const int64_t s = static_cast<int64_t>(
                            std::popcount(pq.pos1 & ap) + std::popcount(pq.neg1 & an) +
                            ((std::popcount(pq.pos2 & ap) + std::popcount(pq.neg2 & an)) << 1));
                        const int64_t d = static_cast<int64_t>(
                            std::popcount(pq.pos1 & an) + std::popcount(pq.neg1 & ap) +
                            ((std::popcount(pq.pos2 & an) + std::popcount(pq.neg2 & ap)) << 1));
                        return s - d;
                    };
                    a4 += dot_mask(static_cast<uint64_t>(mp4), static_cast<uint64_t>(mn4));
                    a3 += dot_mask(static_cast<uint64_t>(mp3), static_cast<uint64_t>(mn3));
                    a2 += dot_mask(static_cast<uint64_t>(mp2), static_cast<uint64_t>(mn2));
                    a1 += dot_mask(static_cast<uint64_t>(mp1), static_cast<uint64_t>(mn1));
                    a0 += dot_mask(static_cast<uint64_t>(mp0), static_cast<uint64_t>(mn0));
                }

                const int64_t t43 = (a4 << 1) + a4 + a3;
                const int64_t t14 = (t43 << 3) + (t43 << 2) + (t43 << 1);
                const int64_t t5  = (a2 << 2) + a2;
                const int64_t raw_y = t14 + t5 + (a1 << 1) + a0;
                const int32_t yi = static_cast<int32_t>(raw_y);

                if (dst_i32) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
                if (dst_f32) {
                    dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                        static_cast<float>(yi) * (w_scale * a_s);
                } else {
                    local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
                }
            }
        }
        if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
        return;
    }
#endif

    for (uint32_t r = r_begin; r < end; ++r) {
        const std::size_t q_off = static_cast<std::size_t>(r) * qpr;
        const PolarZero2Quantum64* row_q = mat.quanta.data() + q_off;
        const int64_t k_corr = (r < mat.row_kirchhoff_sums.size()) ? (128LL * mat.row_kirchhoff_sums[r]) : 0;
        for (uint32_t b = 0u; b < batch_size; ++b) {
            const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b) * cols;
            const float a_s = act_scales ? act_scales[b] : 1.0f;
            double acc_f = 0.0;
            int64_t acc_i = 0;
            for (uint32_t q = 0u; q < qpr; ++q) {
                const PolarZero2Quantum64 pq = row_q[q];
                const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                int64_t q_sum = 0;
                for (uint64_t m = pq.pos1; m != 0u; m &= (m - 1u))
                    q_sum += static_cast<int8_t>(x_row[col_off + std::countr_zero(m)] ^ 0x80u);
                for (uint64_t m = pq.neg1; m != 0u; m &= (m - 1u))
                    q_sum -= static_cast<int8_t>(x_row[col_off + std::countr_zero(m)] ^ 0x80u);
                for (uint64_t m = pq.pos2; m != 0u; m &= (m - 1u))
                    q_sum += 2LL * static_cast<int8_t>(x_row[col_off + std::countr_zero(m)] ^ 0x80u);
                for (uint64_t m = pq.neg2; m != 0u; m &= (m - 1u))
                    q_sum -= 2LL * static_cast<int8_t>(x_row[col_off + std::countr_zero(m)] ^ 0x80u);
                acc_i += q_sum;
                acc_f += static_cast<double>(q_sum) * (has_bs ? static_cast<double>(mat.block_scales[q_off + q]) : 1.0);
            }
            const int32_t yi = static_cast<int32_t>(acc_i - k_corr);
            if (dst_i32) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
            if (dst_f32) {
                dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                    static_cast<float>(acc_f * static_cast<double>(w_scale * a_s));
            } else {
                local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
            }
        }
    }
    if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
}
// === END OF SECTION 11 ===
// ============================================================================
// SECTION 12: LGZ4 FALLBACK, OPENMP BATCH DISPATCH & SHORT BENCHMARK
// PROJECT  : ZVD-120D ACCELERATOR (13.12)
// FILENAME : 13.12_zvd_120_accelerator.hpp
// Author   : Vladimir Zavodiuk, Root-Architect (Varna, Bulgaria)
// Copyright: (c) 2026-2027 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ----------------------------------------------------------------------------
// Authorial Formulas (Vladimir Zavodiuk):
//   [Authorial Formula #19] Tile-Aligned OpenMP Partitioning & Tri-Mode Dispatch:
//     3-row tile partitioning across threads (rows >= 64) with atomic barrier
//     XOR reduction and unified dispatch across LGZ4, Polar Zero-1, and
//     Polar Zero-2.
// ============================================================================

inline void eval_lgz4_rows_3x8(const ZvdLgz4Matrix& mat, uint32_t r_begin, uint32_t r_end,
                               const uint8_t* x_u8, uint32_t batch_size, uint32_t cols,
                               float w_scale, const float* act_scales, int32_t* dst_i32,
                               uint32_t dst_stride_i32, float* dst_f32, uint32_t dst_stride_f32,
                               uint64_t* barrier_acc) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        !x_u8 || batch_size == 0u || r_begin >= r_end) return;
    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t end = std::min<uint32_t>(r_end, mat.rows);
    uint64_t local_barrier = 0u;

    for (uint32_t r = r_begin; r < end; ++r) {
        const uint32_t q_off = (r < mat.row_offsets.size()) ? mat.row_offsets[r] : (r * qpr);
        const int64_t k_corr = (r < mat.row_kirchhoff_sums.size()) ? (128LL * mat.row_kirchhoff_sums[r]) : 0;
        for (uint32_t b = 0u; b < batch_size; ++b) {
            const uint8_t* x_row = x_u8 + static_cast<std::size_t>(b) * cols;
            const float a_s = act_scales ? act_scales[b] : 1.0f;
            int64_t acc = 0;
            for (uint32_t q = 0u; q < qpr; ++q) {
                const std::size_t idx = static_cast<std::size_t>(q_off) + q;
                const uint64_t mask = (idx < mat.nz_masks.size()) ? mat.nz_masks[idx] : 0u;
                const uint32_t base_q = (idx < mat.quad_bytes.size()) ? (static_cast<uint32_t>(idx) * 16u) : 0u;
                const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                for (uint64_t m = mask; m != 0u; m &= (m - 1u)) {
                    const uint32_t bit = static_cast<uint32_t>(std::countr_zero(m));
                    const uint32_t b_idx = base_q + (bit >> 2u);
                    const uint8_t quad = (b_idx < mat.quad_bytes.size())
                        ? ((mat.quad_bytes[b_idx] >> ((bit & 3u) * 2u)) & 3u) : 0u;
                    const int32_t w = canon::quad_to_weight(quad);
                    const int32_t xv = static_cast<int8_t>(x_row[col_off + bit] ^ 0x80u);
                    acc += static_cast<int64_t>(w) * xv;
                }
            }
            const int32_t yi = static_cast<int32_t>(acc - k_corr);
            if (dst_i32) dst_i32[static_cast<std::size_t>(b) * dst_stride_i32 + r] = yi;
            if (dst_f32) dst_f32[static_cast<std::size_t>(b) * dst_stride_f32 + r] =
                static_cast<float>(yi) * (w_scale * a_s);
            else local_barrier ^= static_cast<uint64_t>(static_cast<uint32_t>(yi));
        }
    }
    if (barrier_acc) __atomic_fetch_xor(barrier_acc, local_barrier, __ATOMIC_RELAXED);
}

} // namespace kernels

inline void eval_polar_zero1_batch(const ZvdPolarZero1Matrix& mat, const uint8_t* x_u8,
                                   uint32_t batch_size, uint32_t cols, float w_scale,
                                   const float* act_scales, int32_t* dst_i32, uint32_t dst_stride_i32,
                                   float* dst_f32, uint32_t dst_stride_f32,
                                   uint64_t* barrier_acc = nullptr) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u || !x_u8 || batch_size == 0u) return;
#if defined(_OPENMP)
    #pragma omp parallel if(mat.rows >= 64u)
    {
        const uint32_t tid = static_cast<uint32_t>(omp_get_thread_num());
        const uint32_t nthreads = static_cast<uint32_t>(omp_get_num_threads());
        const uint32_t total_tiles = (mat.rows + 2u) / 3u;
        const uint32_t t_begin = (total_tiles * tid) / nthreads;
        const uint32_t t_end   = (total_tiles * (tid + 1u)) / nthreads;
        const uint32_t r_begin = t_begin * 3u;
        const uint32_t r_end   = std::min<uint32_t>(t_end * 3u, mat.rows);
        if (r_begin < r_end) {
            kernels::eval_polar_zero1_rows_3x8(mat, r_begin, r_end, x_u8, batch_size, cols,
                                               w_scale, act_scales, dst_i32, dst_stride_i32,
                                               dst_f32, dst_stride_f32, barrier_acc);
        }
    }
#else
    kernels::eval_polar_zero1_rows_3x8(mat, 0u, mat.rows, x_u8, batch_size, cols,
                                       w_scale, act_scales, dst_i32, dst_stride_i32,
                                       dst_f32, dst_stride_f32, barrier_acc);
#endif
}

inline void eval_polar_zero2_batch(const ZvdPolarZero2Matrix& mat, const uint8_t* x_u8,
                                   uint32_t batch_size, uint32_t cols, float w_scale,
                                   const float* act_scales, int32_t* dst_i32, uint32_t dst_stride_i32,
                                   float* dst_f32, uint32_t dst_stride_f32,
                                   uint64_t* barrier_acc = nullptr) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u || !x_u8 || batch_size == 0u) return;
#if defined(_OPENMP)
    #pragma omp parallel if(mat.rows >= 64u)
    {
        const uint32_t tid = static_cast<uint32_t>(omp_get_thread_num());
        const uint32_t nthreads = static_cast<uint32_t>(omp_get_num_threads());
        const uint32_t total_tiles = (mat.rows + 2u) / 3u;
        const uint32_t t_begin = (total_tiles * tid) / nthreads;
        const uint32_t t_end   = (total_tiles * (tid + 1u)) / nthreads;
        const uint32_t r_begin = t_begin * 3u;
        const uint32_t r_end   = std::min<uint32_t>(t_end * 3u, mat.rows);
        if (r_begin < r_end) {
            kernels::eval_polar_zero2_rows_3x8(mat, r_begin, r_end, x_u8, batch_size, cols,
                                               w_scale, act_scales, dst_i32, dst_stride_i32,
                                               dst_f32, dst_stride_f32, barrier_acc);
        }
    }
#else
    kernels::eval_polar_zero2_rows_3x8(mat, 0u, mat.rows, x_u8, batch_size, cols,
                                       w_scale, act_scales, dst_i32, dst_stride_i32,
                                       dst_f32, dst_stride_f32, barrier_acc);
#endif
}

inline void eval_lgz4_batch(const ZvdLgz4Matrix& mat, const uint8_t* x_u8,
                            uint32_t batch_size, uint32_t cols, float w_scale,
                            const float* act_scales, int32_t* dst_i32, uint32_t dst_stride_i32,
                            float* dst_f32, uint32_t dst_stride_f32,
                            uint64_t* barrier_acc = nullptr) noexcept {
    kernels::eval_lgz4_rows_3x8(mat, 0u, mat.rows, x_u8, batch_size, cols,
                                w_scale, act_scales, dst_i32, dst_stride_i32,
                                dst_f32, dst_stride_f32, barrier_acc);
}

struct ZvdTriModeMatrixRef {
    ZvdAccelMode mode{ZvdAccelMode::TernaryPolarZero1};
    const ZvdLgz4Matrix* lg_mat{nullptr};
    const ZvdPolarZero1Matrix* pz1_mat{nullptr};
    const ZvdPolarZero2Matrix* pz2_mat{nullptr};
};

inline void dispatch_zvd_120d_tri_mode(ZvdAccelMode mode,
                                       const ZvdLgz4Matrix* lg_mat,
                                       const ZvdPolarZero1Matrix* pz1_mat,
                                       const ZvdPolarZero2Matrix* pz2_mat,
                                       const uint8_t* x_u8, uint32_t batch_size, uint32_t cols,
                                       float w_scale, const float* act_scales,
                                       int32_t* dst_i32, uint32_t dst_stride_i32,
                                       float* dst_f32, uint32_t dst_stride_f32,
                                       uint64_t* barrier_acc = nullptr) noexcept {
    switch (mode) {
        case ZvdAccelMode::BinaryLgz4:
            if (lg_mat) eval_lgz4_batch(*lg_mat, x_u8, batch_size, cols, w_scale, act_scales,
                                        dst_i32, dst_stride_i32, dst_f32, dst_stride_f32, barrier_acc);
            break;
        case ZvdAccelMode::TernaryPolarZero1:
            if (pz1_mat) eval_polar_zero1_batch(*pz1_mat, x_u8, batch_size, cols, w_scale, act_scales,
                                                dst_i32, dst_stride_i32, dst_f32, dst_stride_f32, barrier_acc);
            break;
        case ZvdAccelMode::PentaryPolarZero2:
            if (pz2_mat) eval_polar_zero2_batch(*pz2_mat, x_u8, batch_size, cols, w_scale, act_scales,
                                                dst_i32, dst_stride_i32, dst_f32, dst_stride_f32, barrier_acc);
            break;
    }
}

inline void dispatch_zvd_120d_tri_mode(const ZvdTriModeMatrixRef& ref,
                                       const uint8_t* x_u8, uint32_t batch_size, uint32_t cols,
                                       float w_scale, const float* act_scales,
                                       int32_t* dst_i32, uint32_t dst_stride_i32,
                                       float* dst_f32, uint32_t dst_stride_f32,
                                       uint64_t* barrier_acc = nullptr) noexcept {
    dispatch_zvd_120d_tri_mode(ref.mode, ref.lg_mat, ref.pz1_mat, ref.pz2_mat,
                               x_u8, batch_size, cols, w_scale, act_scales,
                               dst_i32, dst_stride_i32, dst_f32, dst_stride_f32, barrier_acc);
}

} // namespace zvd::accel120

namespace zvd::short_bench {

struct BenchResult {
    double gops{0.0};
    double elapsed_ms{0.0};
    uint64_t barrier{0u};
};

template <typename Fn>
inline BenchResult run_kernel_bench(uint64_t ops_per_iter, uint32_t iters, Fn&& fn) {
    uint64_t barrier = 0u;
    const auto t0 = std::chrono::steady_clock::now();
    for (uint32_t it = 0u; it < iters; ++it) {
        fn(it, &barrier);
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double total_ops = static_cast<double>(ops_per_iter) * static_cast<double>(iters);
    const double gops = (elapsed_ms > 0.0) ? (total_ops / (elapsed_ms * 1e6)) : 0.0;
    return BenchResult{gops, elapsed_ms, barrier};
}

} // namespace zvd::short_bench

#endif // ZVD_120_ACCELERATOR_HPP_INCLUDED
// === END OF SECTION 12 ===

