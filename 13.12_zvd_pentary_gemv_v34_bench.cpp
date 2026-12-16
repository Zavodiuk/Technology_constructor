/* =============================================================================
 *  MODULE:     ZVD PENTARY GEMV CI TEST & BENCHMARK DRIVER
 *  FILE:       13.12_zvd_pentary_gemv_v34_bench.cpp
 *  VERSION:    V34.0-13.12-SUPREME-C20
 *  STANDARD:   C++20 | -Wall -Wextra -Werror -pedantic
 *
 *  Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
 *  Location:   Varna, Bulgaria
 *
 *  Proprietary and confidential architecture of the ZVD-120D computing stack.
 *  Unauthorized copying, modification, distribution, or reverse engineering
 *  of this file or any portion thereof is strictly prohibited without prior
 *  written permission of the copyright holder.
 * ============================================================================= */

// ============================================================================
// SECTION 0: HEADER, INCLUDES, THEATRE BRIDGE & TEST HELPERS
// ============================================================================
#include "13.12_zvd_pentary_gemv_v34.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#if defined(__has_include) && __has_include("13.12_zvd_cognitive_theatre_v33.hpp")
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
#include "13.12_zvd_cognitive_theatre_v33.hpp"
#define ZVD_BENCH_HAS_THEATRE 1
#else
#define ZVD_BENCH_HAS_THEATRE 0
#endif

namespace {

void p52(const char* s) {
    char b[53];
    std::snprintf(b, sizeof(b), "%.52s", s ? s : "");
    std::puts(b);
}

uint64_t rng_next(uint64_t& st) {
    st ^= st << 13;
    st ^= st >> 7;
    st ^= st << 17;
    return st;
}

} // namespace
// ============================================================================
// END OF SECTION 0
// ============================================================================
// ============================================================================
// SECTION 1: ZEROLUT BASE-5 / ASIL-D VETO & 256x1020 BITWISE EXACT MATCH
// ============================================================================
namespace {

bool check_zerolut_and_veto() {
    using namespace zvd::gemv34;
    if (pack_triplet_base5(0, 0, 0) != kZeroTripletByte) {
        return false;
    }
    for (unsigned c = 0u; c < kPentaryCodeSpace; ++c) {
        int8_t w[3]{0, 0, 0};
        if (!unpack_triplet_zerolut(static_cast<uint8_t>(c), w)) {
            return false;
        }
        if (pack_triplet_base5(w[0], w[1], w[2]) != static_cast<uint8_t>(c)) {
            return false;
        }
    }
    int8_t veto_w[3]{0, 0, 0};
    if (unpack_triplet_zerolut(125u, veto_w)) {
        return false;
    }
    p52("[T1] ZeroLUT 0..124 & Veto(125): PASS");
    return true;
}

bool check_256x1020_exact() {
    using namespace zvd::gemv34;
    constexpr std::size_t kR = 256u;
    constexpr std::size_t kC = 1020u; // 960 + 40 + 20
    const std::size_t stride = calc_dense_row_stride_bytes(kC);
    const std::size_t sb_row = calc_superblocks_per_row(kC);

    std::vector<int8_t> w(kR * kC, 0);
    std::vector<int8_t> x(kC, 0);
    static constexpr int8_t kW[5] = {-2, -1, 0, 1, 2};
    uint64_t st = 0x517CC1B727220A95ULL;

    for (std::size_t i = 0u; i < w.size(); ++i) {
        w[i] = kW[static_cast<std::size_t>(rng_next(st) % 5u)];
    }
    for (std::size_t i = 0u; i < kC; ++i) {
        x[i] = static_cast<int8_t>(static_cast<int>(rng_next(st) % 15u) - 7);
    }

    std::vector<uint8_t> packed(kR * stride, kZeroTripletByte);
    std::vector<uint64_t> masks(kR * sb_row, 0ULL);
    std::vector<std::size_t> nz_off(kR + 1u, 0u);
    std::vector<uint8_t> nz_buf(kR * kSuperblockPackedBytes40 * sb_row, 0u);
    std::size_t total_nz = 0u;

    for (std::size_t r = 0u; r < kR; ++r) {
        if (!pack_row_planar_dense(w.data() + r * kC, kC, packed.data() + r * stride, stride)) {
            return false;
        }
        std::size_t r_nz = 0u;
        if (!pack_row_sparse120(
                w.data() + r * kC, kC,
                masks.data() + r * sb_row, sb_row,
                nz_buf.data() + total_nz, nz_buf.size() - total_nz, &r_nz)) {
            return false;
        }
        total_nz += r_nz;
        nz_off[r + 1u] = total_nz;
    }

    ZvdPentaryDenseMatrix dmat{packed.data(), kR, kC, stride};
    ZvdPentarySparse120Matrix smat{
        nz_buf.data(), masks.data(), nz_off.data(), kR, kC, sb_row};

    std::vector<int32_t> y_sc(kR, 0);
    std::vector<int32_t> y_sp(kR, 0);
    if (!gemv_dense_matrix_scalar(dmat, x.data(), y_sc.data())) {
        return false;
    }
    if (!gemv_sparse120_matrix(smat, x.data(), y_sp.data())) {
        return false;
    }
    if (std::memcmp(y_sc.data(), y_sp.data(), kR * sizeof(int32_t)) != 0) {
        return false;
    }

#if ZVD_GEMV_HAS_AVX2
    std::vector<int32_t> y_256(kR, 0);
    if (!gemv_dense_matrix_avx2(dmat, x.data(), y_256.data())) {
        return false;
    }
    if (std::memcmp(y_sc.data(), y_256.data(), kR * sizeof(int32_t)) != 0) {
        return false;
    }
#endif

#if ZVD_GEMV_HAS_AVX512BW
    std::vector<int32_t> y_512(kR, 0);
    if (!gemv_dense_matrix_avx512bw(dmat, x.data(), y_512.data())) {
        return false;
    }
    if (std::memcmp(y_sc.data(), y_512.data(), kR * sizeof(int32_t)) != 0) {
        return false;
    }
#endif

    p52("[T2] 256x1020 ExactMatch=YES (All)");
    return true;
}

// ============================================================================
// END OF SECTION 1
// ============================================================================
// ============================================================================
// SECTION 2: [T2] 256x1020 EXACT PARITY CHECK
// ============================================================================
namespace {

bool check_256x1020_exact() {
    using namespace zvd::gemv34;
    constexpr std::size_t kR = 256u;
    constexpr std::size_t kC = 1020u; // 960 + 40 + 20
    const std::size_t stride = calc_dense_row_stride_bytes(kC);
    const std::size_t sb_row = calc_superblocks_per_row(kC);

    std::vector<int8_t> w(kR * kC, 0);
    std::vector<int8_t> x(kC, 0);
    static constexpr int8_t kW[5] = {-2, -1, 0, 1, 2};
    uint64_t st = 0x517CC1B727220A95ULL;

    for (std::size_t i = 0u; i < w.size(); ++i) {
        w[i] = kW[static_cast<std::size_t>(rng_next(st) % 5u)];
    }
    for (std::size_t i = 0u; i < kC; ++i) {
        x[i] = static_cast<int8_t>(static_cast<int>(rng_next(st) % 15u) - 7);
    }

    std::vector<uint8_t> packed(kR * stride, kZeroTripletByte);
    std::vector<uint64_t> masks(kR * sb_row, 0ULL);
    std::vector<std::size_t> nz_off(kR + 1u, 0u);
    std::vector<uint8_t> nz_buf(kR * kSuperblockPackedBytes40 * sb_row, 0u);
    std::size_t total_nz = 0u;

    for (std::size_t r = 0u; r < kR; ++r) {
        if (!pack_row_planar_dense(w.data() + r * kC, kC, packed.data() + r * stride, stride)) {
            return false;
        }
        std::size_t r_nz = 0u;
        if (!pack_row_sparse120(
                w.data() + r * kC, kC,
                masks.data() + r * sb_row, sb_row,
                nz_buf.data() + total_nz, nz_buf.size() - total_nz, &r_nz)) {
            return false;
        }
        total_nz += r_nz;
        nz_off[r + 1u] = total_nz;
    }

    ZvdPentaryDenseMatrix dmat{packed.data(), kR, kC, stride};
    ZvdPentarySparse120Matrix smat{
        nz_buf.data(), masks.data(), nz_off.data(), kR, kC, sb_row};

    std::vector<int32_t> y_sc(kR, 0);
    std::vector<int32_t> y_sp(kR, 0);
    if (!gemv_dense_matrix_scalar(dmat, x.data(), y_sc.data())) {
        p52("[T2-SP] FAIL");
        return false;
    }
    if (!gemv_sparse120_matrix(smat, x.data(), y_sp.data())) {
        p52("[T2-SP] FAIL");
        return false;
    }
    if (std::memcmp(y_sc.data(), y_sp.data(), kR * sizeof(int32_t)) != 0) {
        p52("[T2-SP] FAIL");
        return false;
    }

#if ZVD_GEMV_HAS_AVX2
    std::vector<int32_t> y_256(kR, 0);
    if (!gemv_dense_matrix_avx2(dmat, x.data(), y_256.data())) {
        p52("[T2-256] FAIL");
        return false;
    }
    if (std::memcmp(y_sc.data(), y_256.data(), kR * sizeof(int32_t)) != 0) {
        p52("[T2-256] FAIL");
        return false;
    }
#endif

#if ZVD_GEMV_HAS_AVX512BW
    std::vector<int32_t> y_512(kR, 0);
    if (!gemv_dense_matrix_avx512bw(dmat, x.data(), y_512.data())) {
        p52("[T2-512] FAIL");
        return false;
    }
    if (std::memcmp(y_sc.data(), y_512.data(), kR * sizeof(int32_t)) != 0) {
        p52("[T2-512] FAIL");
        return false;
    }
#endif

    p52("[T2] 256x1020 ExactMatch=YES (All)");
    return true;
}

} // namespace
// ============================================================================
// END OF SECTION 2
// ============================================================================

