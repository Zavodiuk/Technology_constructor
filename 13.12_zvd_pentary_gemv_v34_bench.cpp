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

#include "13.12_zvd_pentary_gemv_v34.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

#if defined(ZVD_HAS_DATACENTER_CORE)
#include <atomic>
#endif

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

bool check_moe120_and_theatre() {
    using namespace zvd::gemv34;
    constexpr std::size_t kR = 64u;
    constexpr std::size_t kC = 240u;
    const std::size_t stride = calc_dense_row_stride_bytes(kC);
    std::vector<uint8_t> pool(kSphereSectors120 * kR * stride, kZeroTripletByte);
    std::vector<ZvdPentaryDenseMatrix> experts(kSphereSectors120);
    std::vector<int8_t> rw(kC, 1);

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        uint8_t* ep = pool.data() + s * kR * stride;
        for (std::size_t r = 0u; r < kR; ++r) {
            rw[0] = static_cast<int8_t>(static_cast<int>((s + r) % 5u) - 2);
            if (!pack_row_planar_dense(rw.data(), kC, ep + r * stride, stride)) return false;
        }
        experts[s] = ZvdPentaryDenseMatrix{ep, kR, kC, stride};
    }

    std::vector<int8_t> x(kC, 0);
    for (std::size_t i = 0u; i < kC; ++i) {
        x[i] = static_cast<int8_t>(static_cast<int>(i % 5u) - 2);
    }

    std::vector<int32_t> y1(kR, 0);
    std::vector<int32_t> y4(kR, 0);
    ZvdPentaryMoeResult r1{};
    ZvdPentaryMoeResult r4{};

    if (!gemv_moe120_dense(experts.data(), x.data(), kC, y1.data(),
                           nullptr, true, 1u, ZvdGemvBackend::Auto, &r1)) {
        return false;
    }
    if (!gemv_moe120_dense(experts.data(), x.data(), kC, y4.data(),
                           nullptr, false, 1u, ZvdGemvBackend::Auto, &r4)) {
        return false;
    }

    int th_verdict = 1;
#if ZVD_BENCH_HAS_THEATRE
    ZvdCognitiveTheatre120D theatre(0);
    const auto arb = theatre.arbitrate("Route 120D invariant", 0, 1.5);
    th_verdict = arb.verdict;
    theatre.record_verification_feedback(arb.branch_idx, true);
#endif

    char line[64];
    std::snprintf(line, sizeof(line), "[T3] MoE120 n=%u/%u sec=%u th=%d",
                  static_cast<unsigned>(r1.active_count),
                  static_cast<unsigned>(r4.active_count),
                  static_cast<unsigned>(r4.coord.sector_id),
                  th_verdict);
    p52(line);
    return r1.ok && r4.ok && (r1.active_count == 1u) && (r4.coord.sector_id < 120u);
}

bool check_lgz345_kirchhoff_cascade() {
    using namespace zvd::gemv34;

    for (unsigned code = 0u; code < 81u; ++code) {
        int8_t q3[4]{0, 0, 0, 0};
        if (!unpack_quartet_base3_zerolut(static_cast<uint8_t>(code), q3)) {
            return false;
        }
        if (pack_quartet_base3(q3[0], q3[1], q3[2], q3[3]) != static_cast<uint8_t>(code)) {
            return false;
        }
    }
    int8_t veto_q3[4]{0, 0, 0, 0};
    if (unpack_quartet_base3_zerolut(81u, veto_q3)) {
        return false;
    }

    for (unsigned code = 0u; code < 256u; ++code) {
        const int8_t d0 = static_cast<int8_t>((code >> 6) & 3u);
        const int8_t d1 = static_cast<int8_t>((code >> 4) & 3u);
        const int8_t d2 = static_cast<int8_t>((code >> 2) & 3u);
        const int8_t d3 = static_cast<int8_t>(code & 3u);
        if (pack_quartet_base4(d0, d1, d2, d3) != static_cast<uint8_t>(code)) {
            return false;
        }
    }

    constexpr std::size_t kLen = 120u;
    int8_t tri_in[kLen]{};
    int8_t tri_out[kLen]{};
    uint32_t q_energy[kLen]{};
    int32_t y_in[kLen]{};
    int8_t x_next_out[kLen]{};

    for (std::size_t i = 0u; i < kLen; ++i) {
        const int mod3 = static_cast<int>(i % 3u) - 1;
        tri_in[i] = static_cast<int8_t>(mod3);
        const int8_t s0 = static_cast<int8_t>(i & 3u);
        const int8_t s1 = static_cast<int8_t>((i + 1u) & 3u);
        const int8_t s2 = static_cast<int8_t>((i + 2u) & 3u);
        const int8_t s3 = static_cast<int8_t>((i + 3u) & 3u);
        const uint8_t q4_code = pack_quartet_base4(s0, s1, s2, s3);
        const uint8_t expected_q4 = static_cast<uint8_t>(
            (static_cast<unsigned>(s0) << 6) |
            (static_cast<unsigned>(s1) << 4) |
            (static_cast<unsigned>(s2) << 2) |
            static_cast<unsigned>(s3));
        if (q4_code != expected_q4) {
            return false;
        }
        q_energy[i] = lgz_quartic_energy_u32(static_cast<int32_t>(i) - 60, 4);
    }

    for (std::size_t i = 0u; i < kLen; ++i) {
        const int32_t z = static_cast<int32_t>(tri_in[i]) *
                          static_cast<int32_t>((q_energy[i] & 0x0Fu) + 1u);
        tri_out[i] = lgz_ternary_arbitrate_i8(z, 1, 4);
    }

    for (std::size_t i = 0u; i < kLen; ++i) {
        y_in[i] = 100;
    }
    if (!kirchhoff_convolve5_120d_to_pentary(y_in, kLen, x_next_out)) {
        return false;
    }
    for (std::size_t i = 0u; i < kLen; ++i) {
        if (x_next_out[i] != 0) {
            return false;
        }
    }

    for (std::size_t i = 0u; i < kLen; ++i) {
        const int32_t wave = static_cast<int32_t>(i % 7u) - 3;
        y_in[i] = wave * 32 + static_cast<int32_t>(tri_out[i]) * 16;
    }
    if (!kirchhoff_convolve5_120d_to_pentary(y_in, kLen, x_next_out)) {
        return false;
    }
    for (std::size_t i = 0u; i < kLen; ++i) {
        if (x_next_out[i] < -2 || x_next_out[i] > 2) {
            return false;
        }
    }

    p52("[T4] LGZ-3/4/5 & Kirchhoff DC-Zero: PASS");
    return true;
}
bool run_bench_triad_120d() {
    using namespace zvd::gemv34;
    constexpr std::size_t kR = 256u;
    constexpr std::size_t kC = 960u;
    constexpr std::size_t kBatch = 256u;
    const std::size_t stride = calc_dense_row_stride_bytes(kC);

    std::vector<uint8_t> pool(kSphereSectors120 * kR * stride, kZeroTripletByte);
    std::vector<ZvdPentaryDenseMatrix> experts(kSphereSectors120);
    std::vector<int8_t> rw(kC, 0);
    static constexpr int8_t kW[5] = {-2, -1, 0, 1, 2};
    uint64_t st = 0x9E3779B97F4A7C15ULL;

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        uint8_t* ep = pool.data() + s * kR * stride;
        for (std::size_t r = 0u; r < kR; ++r) {
            for (std::size_t c = 0u; c < kC; ++c) {
                rw[c] = kW[static_cast<std::size_t>(rng_next(st) % 5u)];
            }
            if (!pack_row_planar_dense(rw.data(), kC, ep + r * stride, stride)) {
                return false;
            }
        }
        experts[s] = ZvdPentaryDenseMatrix{ep, kR, kC, stride};
    }

    std::vector<int8_t> x_batch(kBatch * kC, 0);
    for (std::size_t i = 0u; i < x_batch.size(); ++i) {
        x_batch[i] = kW[static_cast<std::size_t>(rng_next(st) % 5u)];
    }

    std::vector<int32_t> y_ref(kBatch * kR, 0);
    std::vector<int32_t> y_tiled(kBatch * kR, 0);

#if defined(_OPENMP)
    omp_set_num_threads(4);
#endif
    for (std::size_t b = 0u; b < kBatch; ++b) {
        if (!gemv_moe120_dense(
                experts.data(),
                x_batch.data() + b * kC,
                kC,
                y_ref.data() + b * kR,
                nullptr,
                true,
                0u,
                ZvdGemvBackend::Auto,
                nullptr)) {
            return false;
        }
    }

    ZvdTriadBatchStats t_stats{};
    if (!gemv_triad_batch_120d_tiled(
            experts.data(),
            x_batch.data(),
            kBatch,
            y_tiled.data(),
            nullptr,
            true,
            0u,
            ZvdGemvBackend::Auto,
            &t_stats)) {
        return false;
    }

    const bool exact = (std::memcmp(y_ref.data(), y_tiled.data(), y_ref.size() * sizeof(int32_t)) == 0);
    if (!exact) {
        return false;
    }

    constexpr int kWarm = 3;
    constexpr int kReps = 20;
    for (int i = 0; i < kWarm; ++i) {
        if (!gemv_triad_batch_120d_tiled(
                experts.data(), x_batch.data(), kBatch, y_tiled.data(),
                nullptr, true, 0u, ZvdGemvBackend::Auto, nullptr)) {
            return false;
        }
    }

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kReps; ++i) {
        if (!gemv_triad_batch_120d_tiled(
                experts.data(), x_batch.data(), kBatch, y_tiled.data(),
                nullptr, true, 0u, ZvdGemvBackend::Auto, nullptr)) {
            return false;
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double sec_per_rep = std::chrono::duration<double>(t1 - t0).count() / static_cast<double>(kReps);
    const double gops = (sec_per_rep > 0.0)
        ? ((2.0 * static_cast<double>(kBatch) * static_cast<double>(kR) * static_cast<double>(kC)) /
           (sec_per_rep * 1e9))
        : 0.0;

    char line[64];
    std::snprintf(line, sizeof(line), "[T5] Triad120 4x4T (4T): %.1f GOPS | Exact=YES", gops);
    p52(line);
    return true;
}

bool run_bench_4080() {
    using namespace zvd::gemv34;
    constexpr std::size_t kR = 4080u;
    constexpr std::size_t kC = 4080u;
    const std::size_t stride = calc_dense_row_stride_bytes(kC);
    const std::size_t sb_row = calc_superblocks_per_row(kC);

    std::vector<int8_t> rw(kC, 0);
    std::vector<uint8_t> packed(kR * stride, kZeroTripletByte);
    std::vector<uint64_t> masks(kR * sb_row, 0ULL);
    std::vector<std::size_t> nz_off(kR + 1u, 0u);
    std::vector<uint8_t> nz_buf(kR * kSuperblockPackedBytes40 * sb_row, 0u);
    std::size_t total_nz = 0u;
    uint64_t st = 0xA5A5A5A55A5A5A5AULL;

    for (std::size_t r = 0u; r < kR; ++r) {
        for (std::size_t c = 0u; c < kC; ++c) {
            const unsigned u = static_cast<unsigned>(rng_next(st) % 100u);
            if (u < 80u) {
                rw[c] = 0; // p0 = 0.80
            } else {
                static constexpr int8_t kNz[4] = {-2, -1, 1, 2};
                rw[c] = kNz[u & 3u];
            }
        }
        if (!pack_row_planar_dense(rw.data(), kC, packed.data() + r * stride, stride)) {
            return false;
        }
        std::size_t r_nz = 0u;
        if (!pack_row_sparse120(
                rw.data(), kC,
                masks.data() + r * sb_row, sb_row,
                nz_buf.data() + total_nz, nz_buf.size() - total_nz, &r_nz)) {
            return false;
        }
        total_nz += r_nz;
        nz_off[r + 1u] = total_nz;
    }

    std::vector<int8_t> x(kC, 1);
    std::vector<int32_t> y(kR, 0);
    ZvdPentaryDenseMatrix mat{packed.data(), kR, kC, stride};
    ZvdPentarySparse120Matrix smat{
        nz_buf.data(), masks.data(), nz_off.data(), kR, kC, sb_row};

    auto run_dense = [&](int th) -> double {
#if defined(_OPENMP)
        omp_set_num_threads(th);
#else
        (void)th;
#endif
        constexpr int kWarm = 2;
        constexpr int kReps = 8;
        for (int i = 0; i < kWarm; ++i) {
            if (!gemv_dense_matrix(mat, x.data(), y.data())) return -1.0;
        }
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < kReps; ++i) {
            if (!gemv_dense_matrix(mat, x.data(), y.data())) return -1.0;
        }
        const auto t1 = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(t1 - t0).count() / kReps;
    };

    const double sec_1t = run_dense(1);
    const double sec_4t = run_dense(4);
    if (sec_1t <= 0.0 || sec_4t <= 0.0) return false;

#if defined(_OPENMP)
    omp_set_num_threads(4);
#endif
    const auto ts0 = std::chrono::steady_clock::now();
    if (!gemv_sparse120_matrix(smat, x.data(), y.data())) return false;
    const auto ts1 = std::chrono::steady_clock::now();
    const double sec_sp = std::chrono::duration<double>(ts1 - ts0).count();

    const double macs_g = (static_cast<double>(kR) * static_cast<double>(kC)) / 1e9;
    const double gops_1t = (macs_g * 2.0) / sec_1t;
    const double gops_4t = (macs_g * 2.0) / sec_4t;
    const double gops_sp = (sec_sp > 0.0) ? ((macs_g * 2.0) / sec_sp) : 0.0;
    const double int8_bytes = static_cast<double>(kR) * static_cast<double>(kC);
    const double sparse_bytes = static_cast<double>(total_nz + masks.size() * 8u);
    const double comp_vs_int8 = int8_bytes / (sparse_bytes > 0.0 ? sparse_bytes : 1.0);

    char line[64];
    std::snprintf(line, sizeof(line), "[%s] 4080^2 1T/4T: %.1f / %.1f GOPS",
                  active_gemv_backend_name(), gops_1t, gops_4t);
    p52(line);

    std::snprintf(line, sizeof(line), "Sparse p0=0.8: %.2fx INT8 | %.1f GOPS",
                  comp_vs_int8, gops_sp);
    p52(line);
    return y[0] != 0 || y[1] != 0;
}

} // namespace

#if defined(ZVD_HAS_DATACENTER_CORE)
std::atomic<bool> g_zvd_global_shutdown{false};
#endif

int main() {
    p52("=== ZVD-120D PENTARY GEMV V34.0 CI ===");
    const bool ok = check_zerolut_and_veto() &&
                    check_256x1020_exact() &&
                    check_moe120_and_theatre() &&
                    check_lgz345_kirchhoff_cascade() &&
                    run_bench_triad_120d() &&
                    run_bench_4080();
    if (!ok) {
        p52("CI_STATUS: CI_FAIL");
        return 1;
    }
    p52("CI_STATUS: CI_PASS");
    return 0;
}
