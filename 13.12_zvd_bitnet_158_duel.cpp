// ============================================================================
// SECTION 0: FILE HEADER, GGML/BITNET HEADERS & BN15 DUEL CONTRACT
// Project          : ZVD-120D vs OFFICIAL MICROSOFT BITNET B1.58
// File             : 13.12_zvd_bitnet_158_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Methodology      : Canonical Z_64 Polar Zero (-0 / 0 / +0), Kirchhoff
//                    balance compensation, 15 W/core + 64 pJ/byte DRAM energy
//                    model, and barrier-free OpenMP/VNNI head-to-head duel.
// ============================================================================

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

extern "C" {
#include "ggml.h"
#include "ggml-cpu.h"
}

// Kept strictly outside extern "C" to preserve C++ linkage in ggml-bitnet.h
#include "ggml-bitnet.h"
#include "13.12_zvd_120_accelerator.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define ZVD_DUEL_NOINLINE __attribute__((noinline))
#else
#define ZVD_DUEL_NOINLINE
#endif

namespace zvd_bitnet158_duel {

using ZvdPolarZeroMatrix = zvd::accel120::ZvdPolarZero1Matrix;
using zvd::accel120::PolarZeroQuantum64;
using zvd::accel120::ZvdAccelMode;
using zvd::accel120::ZvdTriModeMatrixRef;
using zvd::accel120::kQuantum64;
using zvd::accel120::kResonanceMask63;
using zvd::accel120::kResonanceVacuum62;
using zvd::accel120::pack_matrix_polar_zero1;
using zvd::accel120::verify_polar_zero1_kirchhoff;

inline constexpr uint32_t kBankMagic          = 0x424E3135u; // "BN15"
inline constexpr uint32_t kExpectedMatrices   = 90u;
inline constexpr uint32_t kRows               = 2560u;
inline constexpr uint32_t kCols               = 6912u; // 108 * 64 = 6912 (Z_64 quanta)
inline constexpr uint32_t kDefaultSwarmAgents = 64u;
inline constexpr uint32_t kDefaultGenTokens   = 128u;
inline constexpr uint32_t kAuditRows          = 64u;

inline constexpr double kWattsPerCore          = 15.0;
inline constexpr double kDramPicoJoulesPerByte = 64.0;

// ----------------------------------------------------------------------------
// Formula    : read_env_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Parses an unsigned 32-bit environment variable with fallback
//              and optional clamping for duel/CI configuration knobs.
// ----------------------------------------------------------------------------
inline uint32_t read_env_u32(const char* name,
                             uint32_t fallback,
                             uint32_t min_val = 1u,
                             uint32_t max_val = 1u << 20) noexcept {
    if (name == nullptr) {
        return fallback;
    }
    const char* raw = std::getenv(name);
    if (raw == nullptr || *raw == '\0') {
        return fallback;
    }
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(raw, &end, 10);
    if (end == raw || parsed == 0ul) {
        return fallback;
    }
    const uint32_t clamped = static_cast<uint32_t>(
        std::min<unsigned long>(parsed, static_cast<unsigned long>(max_val)));
    return std::max<uint32_t>(min_val, clamped);
}

// ----------------------------------------------------------------------------
// Formula    : get_bench_threads
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Resolves CI-bounded worker count from ZVD_BENCH_THREADS
//              clamped to [1, 2] for deterministic duel measurements.
// ----------------------------------------------------------------------------
inline int get_bench_threads() noexcept {
    return static_cast<int>(read_env_u32("ZVD_BENCH_THREADS", 2u, 1u, 2u));
}

// ----------------------------------------------------------------------------
// Formula    : compiler_barrier_u64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Prevents dead-store elimination of reduction accumulators.
// ----------------------------------------------------------------------------
ZVD_DUEL_NOINLINE inline uint64_t compiler_barrier_u64(uint64_t value) noexcept {
    volatile uint64_t sink = value;
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r"(sink) : : "memory");
#endif
    return sink;
}

// ----------------------------------------------------------------------------
// Formula    : compute_energy_mj_per_token
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Deterministic energy model (15.0 W/core + 64.0 pJ/byte DRAM)
//              returning millijoules per generated token.
// ----------------------------------------------------------------------------
inline double compute_energy_mj_per_token(uint32_t physical_cores,
                                          double elapsed_sec,
                                          uint64_t dram_bytes_read,
                                          uint64_t total_tokens) noexcept {
    if (elapsed_sec <= 0.0 || total_tokens == 0u) {
        return 0.0;
    }
    const double core_energy_j =
        static_cast<double>(std::max<uint32_t>(1u, physical_cores)) * kWattsPerCore * elapsed_sec;
    const double dram_energy_j =
        static_cast<double>(dram_bytes_read) * (kDramPicoJoulesPerByte * 1e-12);
    const double total_mj = (core_energy_j + dram_energy_j) * 1000.0;
    return total_mj / static_cast<double>(total_tokens);
}

struct DuelAuditStats {
    uint32_t matrices_checked{0u};
    uint32_t quanta_total{0u};
    uint32_t vacuum_quanta{0u};
    uint32_t orthogonality_violations{0u};
    uint32_t kirchhoff_mismatches{0u};
    double mean_sparsity{0.0};
};

} // namespace zvd_bitnet158_duel
// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1: BN15 BANK, GGML I2_S STAGING, Z_64 AUDIT & STREAMING LOADER
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

inline constexpr uint32_t kTernaryVacuumIdx13 = 13u; // Center of 3^3 = 27 cube
inline constexpr uint32_t kCube27Triplets       = 21u; // 21 * 3 = 63 lanes per Z_64

struct DuelDramTraffic {
    uint64_t ms_i2s_bytes{0u};
    uint64_t zvd_polar_bytes{0u};
    uint64_t polar_quanta_bytes_ref{0u};
};

struct BitnetGgmlI2sMatrix {
    uint32_t rows{kRows};
    uint32_t cols{kCols};
    float scale{1.0f};
    std::vector<uint8_t> packed_bytes;
};

struct BitnetDuelBank {
    uint32_t num_matrices{0u};
    uint32_t rows{kRows};
    uint32_t cols{kCols};
    uint32_t magic{kBankMagic};
    std::string source_label;

    std::vector<float> scales;
    std::vector<zvd::accel120::ZvdPolarZero1Matrix> polar_matrices;
    std::vector<BitnetGgmlI2sMatrix> ggml_i2s_matrices;
    std::vector<float> audit_ref_head; // First kAuditRows per matrix for CosineSim
    DuelDramTraffic dram_traffic{};

    void release_ggml_staging() noexcept {
        std::vector<BitnetGgmlI2sMatrix>().swap(ggml_i2s_matrices);
    }
};

struct CubicAuditStats {
    uint64_t checked_triplets{0u};
    uint64_t vacuum_cubes{0u};
    bool range_ok{true};
};

// ----------------------------------------------------------------------------
// Formula    : audit_ternary_cubes_z64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Audits ternary weights {-1, 0, +1} across 3^3 = 27 cubes
//              aligned within Z_64 quanta and checks range validity.
// ----------------------------------------------------------------------------
inline CubicAuditStats audit_ternary_cubes_z64(const int8_t* mat,
                                               uint32_t rows,
                                               uint32_t cols) noexcept {
    CubicAuditStats stats{};
    if (mat == nullptr || rows == 0u || cols < 63u) {
        stats.range_ok = false;
        return stats;
    }

    for (uint32_t r = 0u; r < rows; ++r) {
        const std::size_t row_base = static_cast<std::size_t>(r) * cols;
        for (uint32_t q_base = 0u; q_base + kQuantum64 <= cols; q_base += kQuantum64) {
            for (uint32_t t = 0u; t < kCube27Triplets; ++t) {
                const uint32_t idx = q_base + t * 3u;
                const int w0 = static_cast<int>(mat[row_base + idx + 0u]);
                const int w1 = static_cast<int>(mat[row_base + idx + 1u]);
                const int w2 = static_cast<int>(mat[row_base + idx + 2u]);

                if (w0 < -1 || w0 > 1 || w1 < -1 || w1 > 1 || w2 < -1 || w2 > 1) {
                    stats.range_ok = false;
                    continue;
                }

                const uint32_t code =
                    static_cast<uint32_t>(((w0 + 1) * 3 + (w1 + 1)) * 3 + (w2 + 1));
                ++stats.checked_triplets;
                if (code == kTernaryVacuumIdx13) {
                    ++stats.vacuum_cubes;
                }
            }
        }
    }
    return stats;
}

// ----------------------------------------------------------------------------
// Formula    : load_bitnet_duel_bank_ex
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Streams BN15 binary bank (header[4] + scales + contiguous int8),
//              quantizes via official ggml_quantize_chunk(GGML_TYPE_I2_S),
//              packs ZvdPolarZero1Matrix with Kirchhoff check, retains
//              PolarZeroQuantum64 quanta for boolean 1x5 kernels while
//              releasing brusentsov_3x256_tiles, and reports real byte traffic.
// ----------------------------------------------------------------------------
inline bool load_bitnet_duel_bank_ex(const std::string& bank_path,
                                    BitnetDuelBank& out_bank,
                                    uint64_t& out_dram_bytes_read,
                                    DuelDramTraffic* out_traffic = nullptr) {
    out_dram_bytes_read = 0u;
    out_bank.dram_traffic = DuelDramTraffic{};
    if (out_traffic != nullptr) {
        *out_traffic = DuelDramTraffic{};
    }

    std::ifstream in(bank_path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        std::fprintf(stderr, "[ERR] Failed to open bank file: %s\n", bank_path.c_str());
        return false;
    }

    const std::streamsize file_size_signed = in.tellg();
    if (file_size_signed <= 0) {
        std::fprintf(stderr, "[ERR] Invalid bank file size.\n");
        return false;
    }
    const uint64_t file_size = static_cast<uint64_t>(file_size_signed);
    in.seekg(0, std::ios::beg);

    uint32_t header[4] = {0u, 0u, 0u, 0u};
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!in.good()) {
        std::fprintf(stderr, "[ERR] Failed to read BN15 header.\n");
        return false;
    }

    const uint32_t magic = header[0];
    const uint32_t num_matrices = header[1];
    const uint32_t rows = header[2];
    const uint32_t cols = header[3];

    if (magic != kBankMagic || num_matrices != kExpectedMatrices ||
        rows != kRows || cols != kCols || (cols % kQuantum64) != 0u) {
        std::fprintf(stderr, "[ERR] Header mismatch: magic=0x%08X n=%u %ux%u\n",
                     magic, num_matrices, rows, cols);
        return false;
    }

    const uint64_t matrix_elems = static_cast<uint64_t>(rows) * cols;
    const uint64_t expected_size =
        sizeof(header) +
        static_cast<uint64_t>(num_matrices) * sizeof(float) +
        static_cast<uint64_t>(num_matrices) * matrix_elems * sizeof(int8_t);
    if (file_size != expected_size) {
        std::fprintf(stderr, "[ERR] File size mismatch: got=%llu expected=%llu\n",
                     static_cast<unsigned long long>(file_size),
                     static_cast<unsigned long long>(expected_size));
        return false;
    }

    out_bank.magic = magic;
    out_bank.num_matrices = num_matrices;
    out_bank.rows = rows;
    out_bank.cols = cols;
    out_bank.source_label = "bn15_file:" + bank_path;
    out_bank.scales.resize(num_matrices);
    out_bank.polar_matrices.resize(num_matrices);
    out_bank.ggml_i2s_matrices.resize(num_matrices);
    out_bank.audit_ref_head.resize(
        static_cast<std::size_t>(num_matrices) * kAuditRows * cols);

    in.read(reinterpret_cast<char*>(out_bank.scales.data()),
            static_cast<std::streamsize>(static_cast<std::size_t>(num_matrices) * sizeof(float)));
    if (!in.good()) {
        std::fprintf(stderr, "[ERR] Failed to read scales array.\n");
        return false;
    }

    ggml_bitnet_init();
    const std::size_t i2s_row_bytes = ggml_row_size(GGML_TYPE_I2_S, cols);
    if (i2s_row_bytes == 0u) {
        std::fprintf(stderr, "[ERR] GGML_TYPE_I2_S row size is zero.\n");
        return false;
    }

    std::vector<int8_t> raw_mat(static_cast<std::size_t>(matrix_elems));
    std::vector<float> fp32_mat(static_cast<std::size_t>(matrix_elems));

    uint32_t kirchhoff_pass = 0u;
    CubicAuditStats total_cube_stats{};
    total_cube_stats.range_ok = true;
    const int threads = static_cast<int>(get_bench_threads());

    for (uint32_t m = 0u; m < num_matrices; ++m) {
        in.read(reinterpret_cast<char*>(raw_mat.data()),
                static_cast<std::streamsize>(static_cast<std::size_t>(matrix_elems) * sizeof(int8_t)));
        if (!in.good()) {
            std::fprintf(stderr, "[ERR] Failed reading matrix %u.\n", m);
            return false;
        }

        const float raw_scale = out_bank.scales[m];
        const std::size_t audit_stride = static_cast<std::size_t>(kAuditRows) * cols;
        float* audit_dst =
            out_bank.audit_ref_head.data() + static_cast<std::size_t>(m) * audit_stride;

        #pragma omp parallel for schedule(static) num_threads(threads)
        for (int64_t i = 0; i < static_cast<int64_t>(matrix_elems); ++i) {
            const float val = static_cast<float>(raw_mat[static_cast<std::size_t>(i)]) * raw_scale;
            fp32_mat[static_cast<std::size_t>(i)] = val;
            if (static_cast<uint64_t>(i) < audit_stride) {
                audit_dst[static_cast<std::size_t>(i)] = val;
            }
        }

        auto& i2s_mat = out_bank.ggml_i2s_matrices[m];
        i2s_mat.rows = rows;
        i2s_mat.cols = cols;
        i2s_mat.scale = raw_scale;
        i2s_mat.packed_bytes.resize(static_cast<std::size_t>(rows) * i2s_row_bytes);

        const std::size_t quantized_bytes = ggml_quantize_chunk(
            GGML_TYPE_I2_S, fp32_mat.data(), i2s_mat.packed_bytes.data(),
            0, static_cast<int64_t>(rows), static_cast<int64_t>(cols), nullptr);
        if (quantized_bytes == 0u) {
            std::fprintf(stderr, "[ERR] ggml_quantize_chunk failed on matrix %u.\n", m);
            return false;
        }

        const CubicAuditStats c_stats = audit_ternary_cubes_z64(raw_mat.data(), rows, cols);
        total_cube_stats.checked_triplets += c_stats.checked_triplets;
        total_cube_stats.vacuum_cubes += c_stats.vacuum_cubes;
        total_cube_stats.range_ok = total_cube_stats.range_ok && c_stats.range_ok;

        auto& polar_mat = out_bank.polar_matrices[m];
        if (!zvd::accel120::pack_matrix_polar_zero1(raw_mat.data(), rows, cols, polar_mat) ||
            !zvd::accel120::verify_polar_zero1_kirchhoff(polar_mat)) {
            std::fprintf(stderr, "[ERR] ZVD PolarZero1 pack/Kirchhoff failed on matrix %u.\n", m);
            return false;
        }
        ++kirchhoff_pass;

        const uint64_t quanta_bytes =
            static_cast<uint64_t>(polar_mat.quanta.size()) *
            sizeof(zvd::accel120::PolarZeroQuantum64);
        if (!polar_mat.brusentsov_3x256_tiles.empty()) {
            std::vector<uint8_t>().swap(polar_mat.brusentsov_3x256_tiles);
        }
        const uint64_t polar_bytes = quanta_bytes;

        const uint64_t i2s_bytes = static_cast<uint64_t>(i2s_mat.packed_bytes.size());
        out_bank.dram_traffic.ms_i2s_bytes += i2s_bytes;
        out_bank.dram_traffic.zvd_polar_bytes += polar_bytes;
        out_bank.dram_traffic.polar_quanta_bytes_ref += quanta_bytes;
        if (out_traffic != nullptr) {
            out_traffic->ms_i2s_bytes += i2s_bytes;
            out_traffic->zvd_polar_bytes += polar_bytes;
            out_traffic->polar_quanta_bytes_ref += quanta_bytes;
        }
        out_dram_bytes_read += matrix_elems * sizeof(int8_t);
    }

    const double i2s_mib =
        static_cast<double>(out_bank.dram_traffic.ms_i2s_bytes) / (1024.0 * 1024.0);
    const double polar_mib =
        static_cast<double>(out_bank.dram_traffic.zvd_polar_bytes) / (1024.0 * 1024.0);
    const double ratio = (polar_mib > 0.0) ? (i2s_mib / polar_mib) : 0.0;
    const double vac_pct = (total_cube_stats.checked_triplets > 0u)
        ? (100.0 * static_cast<double>(total_cube_stats.vacuum_cubes) /
           static_cast<double>(total_cube_stats.checked_triplets))
        : 0.0;

    std::printf(
        "[BANK] matrices=%u MS_I2S=%.2f MiB ZVD_PolarZero=%.2f MiB vs_I2S_buf=%.2fx "
        "cubes3x3=%llu vac=%.2f%% range_ok=%d kirchhoff=%u/%u PASS\n",
        num_matrices, i2s_mib, polar_mib, ratio,
        static_cast<unsigned long long>(total_cube_stats.checked_triplets),
        vac_pct, total_cube_stats.range_ok ? 1 : 0, kirchhoff_pass, num_matrices);

    return total_cube_stats.range_ok && (kirchhoff_pass == num_matrices);
}

inline bool load_bitnet_duel_bank(const std::string& bank_path,
                                   BitnetDuelBank& out_bank,
                                   uint64_t& out_dram_bytes_read) {
    return load_bitnet_duel_bank_ex(bank_path, out_bank, out_dram_bytes_read, nullptr);
}

} // namespace zvd_bitnet158_duel
// === END OF SECTION 1 ===
// ============================================================================
// SECTION 2A: SWARM WORKSPACE, ACCEL120 BATCH PREP & BARRIER-FREE 3x8 RUNNER
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

struct DuelStepTiming {
    double prep_sec{0.0};
    double gemm_sec{0.0};
};

struct alignas(64) ZvdSwarmWorkspace {
    std::vector<zvd::accel120::PolarZeroQuantum64> act_polar_hi;
    std::vector<zvd::accel120::PolarZeroQuantum64> act_polar_lo;
    std::vector<float> act_scales_hi;
    std::vector<float> act_scales_lo;
    std::vector<float> residual_f32;
    std::vector<int32_t> y_i32;

    void reserve_for(uint32_t batch_size, uint32_t rows, uint32_t cols) {
        (void)rows;
        if (cols == 0u || (cols % kQuantum64) != 0u) return;
        const uint32_t cap_batch = std::max<uint32_t>(batch_size, kQuantum64);
        const uint32_t qpr = cols / kQuantum64;
        const std::size_t q_elems = static_cast<std::size_t>(cap_batch) * qpr;
        act_polar_hi.reserve(q_elems);
        act_polar_lo.reserve(q_elems);
        act_scales_hi.reserve(cap_batch);
        act_scales_lo.reserve(cap_batch);
        residual_f32.reserve(static_cast<std::size_t>(cap_batch) * cols);
    }
};

// ----------------------------------------------------------------------------
// Formula    : prepare_swarm_batch_accel120
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Quantizes swarm activations into PolarZero1 Z_64 masks (hi +
//              0.25x residual lo) directly via quantize_activations_polar_zero1_z64.
// ----------------------------------------------------------------------------
inline bool prepare_swarm_batch_accel120(const float* x_f32, uint32_t batch_size, uint32_t cols,
                                         ZvdSwarmWorkspace& ws, uint32_t threads) {
    if (x_f32 == nullptr || batch_size == 0u || cols == 0u || (cols % kQuantum64) != 0u) {
        return false;
    }

    const uint32_t qpr = cols / kQuantum64;
    const std::size_t q_elems = static_cast<std::size_t>(batch_size) * qpr;
    const std::size_t total_elems = static_cast<std::size_t>(batch_size) * cols;

    if (ws.act_polar_hi.size() < q_elems) ws.act_polar_hi.resize(q_elems);
    if (ws.act_polar_lo.size() < q_elems) ws.act_polar_lo.resize(q_elems);
    if (ws.act_scales_hi.size() < batch_size) ws.act_scales_hi.resize(batch_size);
    if (ws.act_scales_lo.size() < batch_size) ws.act_scales_lo.resize(batch_size);
    if (ws.residual_f32.size() < total_elems) ws.residual_f32.resize(total_elems);

    const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);

    #pragma omp parallel for schedule(static) num_threads(num_threads)
    for (int64_t b_idx = 0; b_idx < static_cast<int64_t>(batch_size); ++b_idx) {
        const uint32_t b = static_cast<uint32_t>(b_idx);
        const float* x_row = x_f32 + static_cast<std::size_t>(b) * cols;
        float* res_row = ws.residual_f32.data() + static_cast<std::size_t>(b) * cols;
        auto* q_hi_row = ws.act_polar_hi.data() + static_cast<std::size_t>(b) * qpr;
        auto* q_lo_row = ws.act_polar_lo.data() + static_cast<std::size_t>(b) * qpr;

        zvd::accel120::kernels::quantize_activations_polar_zero1_z64(
            x_row, 1u, cols, q_hi_row, ws.act_scales_hi.data() + b);

        const float s_hi = ws.act_scales_hi[b];
        for (uint32_t q = 0u; q < qpr; ++q) {
            const auto& pq = q_hi_row[q];
            const std::size_t base = static_cast<std::size_t>(q) * kQuantum64;
            for (uint32_t i = 0u; i < kQuantum64; ++i) {
                const uint64_t bit = 1ULL << i;
                float rec = 0.0f;
                if ((pq.pos & bit) != 0u) rec = s_hi;
                else if ((pq.neg & bit) != 0u) rec = -s_hi;
                res_row[base + i] = (x_row[base + i] - rec) * 4.0f;
            }
        }

        zvd::accel120::kernels::quantize_activations_polar_zero1_z64(
            res_row, 1u, cols, q_lo_row, ws.act_scales_lo.data() + b);
        ws.act_scales_lo[b] *= 0.25f;
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : run_zvd_bitnet_swarm_step
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Executes a full PolarZero1 boolean swarm step across all
//              matrices using dual-layer Z_64 masks (hi + 0.25x lo) and
//              eval_polar_zero1x1_popcnt_3x8 under a single OpenMP region.
// ----------------------------------------------------------------------------
inline bool run_zvd_bitnet_swarm_step(const BitnetDuelBank& bank, const float* x_f32,
                                      uint32_t batch_size, ZvdSwarmWorkspace& ws,
                                      float* out_all_y, std::size_t out_all_y_elems = 0u,
                                      DuelStepTiming* timing = nullptr) {
    if (x_f32 == nullptr || batch_size == 0u || bank.num_matrices == 0u ||
        bank.rows == 0u || bank.cols == 0u || bank.polar_matrices.size() != bank.num_matrices ||
        (bank.cols % kQuantum64) != 0u) {
        return false;
    }

    for (uint32_t m = 0u; m < bank.num_matrices; ++m) {
        const auto& pm = bank.polar_matrices[m];
        if (pm.quanta.empty() && pm.brusentsov_3x256_tiles.empty()) {
            return false;
        }
    }

    const uint32_t rows = bank.rows;
    const uint32_t cols = bank.cols;
    const uint32_t qpr = cols / kQuantum64;
    const std::size_t mat_out_elems = static_cast<std::size_t>(batch_size) * rows;
    if (out_all_y != nullptr &&
        out_all_y_elems < static_cast<std::size_t>(bank.num_matrices) * mat_out_elems) {
        return false;
    }

    const uint32_t threads = get_bench_threads();
    if (timing != nullptr) {
        timing->prep_sec = 0.0;
        timing->gemm_sec = 0.0;
    }

    const auto t_prep0 = (timing != nullptr) ? std::chrono::steady_clock::now()
                                             : std::chrono::steady_clock::time_point{};
    if (!prepare_swarm_batch_accel120(x_f32, batch_size, cols, ws, threads)) return false;
    if (timing != nullptr) {
        const auto t_prep1 = std::chrono::steady_clock::now();
        timing->prep_sec = std::chrono::duration<double>(t_prep1 - t_prep0).count();
    }

    const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);
    const uint32_t total_tiles3 = (rows + 2u) / 3u;
    uint64_t barrier_acc = 0u;

    const auto t_gemm0 = (timing != nullptr) ? std::chrono::steady_clock::now()
                                             : std::chrono::steady_clock::time_point{};

    #pragma omp parallel num_threads(num_threads) reduction(^:barrier_acc)
    {
        const uint32_t tid = static_cast<uint32_t>(omp_get_thread_num());
        const uint32_t nth = static_cast<uint32_t>(omp_get_num_threads());
        const uint32_t t_begin = (tid * total_tiles3) / nth;
        const uint32_t t_end = ((tid + 1u) * total_tiles3) / nth;
        const uint32_t r_begin = std::min<uint32_t>(rows, 3u * t_begin);
        const uint32_t r_end = std::min<uint32_t>(rows, 3u * t_end);

        if (r_begin < r_end) {
            for (uint32_t b_base = 0u; b_base < batch_size; b_base += kQuantum64) {
                const uint32_t agents = std::min<uint32_t>(kQuantum64, batch_size - b_base);
                const auto* q_hi_chunk =
                    ws.act_polar_hi.data() + static_cast<std::size_t>(b_base) * qpr;
                const auto* q_lo_chunk =
                    ws.act_polar_lo.data() + static_cast<std::size_t>(b_base) * qpr;
                const float* scales_hi_chunk = ws.act_scales_hi.data() + b_base;
                const float* scales_lo_chunk = ws.act_scales_lo.data() + b_base;
                const std::size_t chunk_out_off = static_cast<std::size_t>(b_base) * rows;

                for (uint32_t m = 0u; m < bank.num_matrices; ++m) {
                    const auto& polar_mat = bank.polar_matrices[m];
                    const float w_scale = (m < bank.scales.size()) ? bank.scales[m] : 1.0f;
                    float* dst_m = (out_all_y != nullptr)
                        ? (out_all_y + static_cast<std::size_t>(m) * mat_out_elems + chunk_out_off)
                        : nullptr;

                    zvd::accel120::kernels::eval_polar_zero1x1_popcnt_3x8(
                        polar_mat, r_begin, r_end, q_hi_chunk, agents, cols,
                        w_scale, scales_hi_chunk, nullptr, rows, dst_m, rows, &barrier_acc);

                    if (dst_m != nullptr) {
                        std::vector<float> lo_tmp(static_cast<std::size_t>(agents) * rows, 0.0f);
                        zvd::accel120::kernels::eval_polar_zero1x1_popcnt_3x8(
                            polar_mat, r_begin, r_end, q_lo_chunk, agents, cols,
                            w_scale, scales_lo_chunk, nullptr, rows, lo_tmp.data(), rows, &barrier_acc);
                        for (uint32_t bi = 0u; bi < agents; ++bi) {
                            const std::size_t row_off = static_cast<std::size_t>(bi) * rows;
                            for (uint32_t r = r_begin; r < r_end; ++r) {
                                dst_m[row_off + r] += lo_tmp[row_off + r];
                            }
                        }
                    } else {
                        zvd::accel120::kernels::eval_polar_zero1x1_popcnt_3x8(
                            polar_mat, r_begin, r_end, q_lo_chunk, agents, cols,
                            w_scale, scales_lo_chunk, nullptr, rows, nullptr, rows, &barrier_acc);
                    }
                }
            }
        }
    }

    if (timing != nullptr) {
        const auto t_gemm1 = std::chrono::steady_clock::now();
        timing->gemm_sec = std::chrono::duration<double>(t_gemm1 - t_gemm0).count();
    }

    if (out_all_y == nullptr) (void)compiler_barrier_u64(barrier_acc);
    return true;
}

} // namespace zvd_bitnet158_duel
// === END OF SECTION 2A ===
// ============================================================================
// SECTION 2B: OFFICIAL MS-BITNET I2_S RUNNER, SWARM ACTIVATIONS & COSINE AUDIT
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

// ----------------------------------------------------------------------------
// Formula    : fill_swarm_activations_62_63_64
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Generates deterministic quasi-Gaussian activation tensors with
//              aperiodic 3.2x outlier spikes (probability 1/64 ~ 1.56%) derived
//              from independent upper hash bits, decoupled from c & 63.
// ----------------------------------------------------------------------------
inline void fill_swarm_activations_62_63_64(float* x_f32,
                                            uint32_t batch_size,
                                            uint32_t cols,
                                            uint32_t step_idx) noexcept {
    if (x_f32 == nullptr || batch_size == 0u || cols == 0u) {
        return;
    }

    for (uint32_t b = 0u; b < batch_size; ++b) {
        const std::size_t row_off = static_cast<std::size_t>(b) * cols;
        const float agent_phase =
            static_cast<float>((b * kResonanceVacuum62 + step_idx * 17u) & kResonanceMask63) *
            (1.0f / static_cast<float>(kQuantum64));

        for (uint32_t c = 0u; c < cols; ++c) {
            uint32_t h = (b * 2654435761u) ^ (c * 2246822519u) ^ (step_idx * 3266489917u);
            h ^= (h >> 16);
            h *= 0x7feb352du;
            h ^= (h >> 15);
            h *= 0x846ca68bu;
            h ^= (h >> 16);

            const float u0 = (static_cast<float>(h & 0xFFFFu) / 32768.0f) - 1.0f;
            const float u1 = (static_cast<float>((h >> 8) & 0xFFFFu) / 32768.0f) - 1.0f;
            const float u2 = (static_cast<float>((h >> 16) & 0xFFFFu) / 32768.0f) - 1.0f;
            const float quasi_gauss = (u0 + u1 + u2) * (1.0f / 3.0f);

            const float wave =
                std::sin(0.03125f * static_cast<float>(c) + agent_phase * 6.2831853f);

            const bool is_outlier = (((h >> 22) & 0x3Fu) == 0u);
            const float outlier_boost = is_outlier ? 3.2f : 1.0f;

            x_f32[row_off + c] = (0.75f * quasi_gauss + 0.25f * wave) * outlier_boost;
        }
    }
}

struct CosineAuditResult {
    double min_cosine{1.0};
    double mean_cosine{1.0};
    double max_rel_l2{0.0};
    bool ok{false};
};

// ----------------------------------------------------------------------------
// Formula    : audit_swarm_cosine_similarity
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Computes per-matrix cosine similarity and relative L2 error
//              between MS-BitNet I2_S reference outputs and ZVD-BitNet outputs.
// ----------------------------------------------------------------------------
inline CosineAuditResult audit_swarm_cosine_similarity(const float* out_ms,
                                                       const float* out_zvd,
                                                       uint32_t num_matrices,
                                                       uint32_t batch_size,
                                                       uint32_t rows,
                                                       double min_cosine_threshold = 0.90) noexcept {
    CosineAuditResult res{};
    if (out_ms == nullptr || out_zvd == nullptr ||
        num_matrices == 0u || batch_size == 0u || rows == 0u) {
        res.min_cosine = 0.0;
        res.mean_cosine = 0.0;
        res.ok = false;
        return res;
    }

    const std::size_t mat_elems = static_cast<std::size_t>(batch_size) * rows;
    double sum_cos = 0.0;
    double min_cos = 1.0;
    double max_rel_l2 = 0.0;

    for (uint32_t m = 0u; m < num_matrices; ++m) {
        const std::size_t base = static_cast<std::size_t>(m) * mat_elems;
        double dot = 0.0, norm_a = 0.0, norm_b = 0.0, diff_sq = 0.0;

        for (std::size_t i = 0u; i < mat_elems; ++i) {
            const double a = static_cast<double>(out_ms[base + i]);
            const double b = static_cast<double>(out_zvd[base + i]);
            const double d = a - b;
            dot += a * b;
            norm_a += a * a;
            norm_b += b * b;
            diff_sq += d * d;
        }

        const double denom = std::sqrt(norm_a) * std::sqrt(norm_b);
        const double cos_sim = (denom > 0.0) ? (dot / denom) : 0.0;
        const double rel_l2 = (norm_a > 0.0) ? (std::sqrt(diff_sq) / std::sqrt(norm_a)) : 0.0;

        min_cos = std::min(min_cos, cos_sim);
        max_rel_l2 = std::max(max_rel_l2, rel_l2);
        sum_cos += cos_sim;
    }

    res.min_cosine = min_cos;
    res.mean_cosine = sum_cos / static_cast<double>(num_matrices);
    res.max_rel_l2 = max_rel_l2;
    res.ok = (res.min_cosine >= min_cosine_threshold) &&
             std::isfinite(res.mean_cosine) &&
             std::isfinite(res.max_rel_l2);
    return res;
}

// ----------------------------------------------------------------------------
// Formula    : MsBitnetI2sRunner
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Official Microsoft BitNet GGML_TYPE_I2_S graph runner with
//              separated input upload and compute phases, plus RAII cleanup.
// ----------------------------------------------------------------------------
class MsBitnetI2sRunner {
public:
    MsBitnetI2sRunner() = default;

    ~MsBitnetI2sRunner() { reset(); }

    MsBitnetI2sRunner(const MsBitnetI2sRunner&) = delete;
    MsBitnetI2sRunner& operator=(const MsBitnetI2sRunner&) = delete;

    void reset() noexcept {
        if (ctx_ != nullptr) {
            ggml_free(ctx_);
            ctx_ = nullptr;
        }
        graph_ = nullptr;
        x_tensor_ = nullptr;
        w_tensors_.clear();
        y_tensors_.clear();
        num_matrices_ = rows_ = cols_ = max_batch_size_ = 0u;
    }

    bool init(const BitnetDuelBank& bank, uint32_t max_batch_size) {
        reset();
        if (bank.num_matrices == 0u || bank.rows == 0u || bank.cols == 0u ||
            bank.ggml_i2s_matrices.size() != bank.num_matrices || max_batch_size == 0u) {
            return false;
        }

        num_matrices_ = bank.num_matrices;
        rows_ = bank.rows;
        cols_ = bank.cols;
        max_batch_size_ = max_batch_size;

        std::size_t weights_bytes = 0u;
        for (uint32_t m = 0u; m < num_matrices_; ++m) {
            weights_bytes += bank.ggml_i2s_matrices[m].packed_bytes.size();
        }

        const std::size_t x_bytes = static_cast<std::size_t>(cols_) * max_batch_size_ * sizeof(float);
        const std::size_t y_bytes =
            static_cast<std::size_t>(num_matrices_) * rows_ * max_batch_size_ * sizeof(float);
        static constexpr std::size_t kSlackBytes = 128u * 1024u * 1024u;
        const std::size_t meta_bytes = static_cast<std::size_t>(num_matrices_ * 2u + 4u) * 512u;

        ggml_init_params params{};
        params.mem_size = weights_bytes + x_bytes + y_bytes + kSlackBytes + meta_bytes;
        params.mem_buffer = nullptr;
        params.no_alloc = false;

        ctx_ = ggml_init(params);
        if (ctx_ == nullptr) {
            std::fprintf(stderr, "[ERR] ggml_init failed (size=%zu).\n", params.mem_size);
            return false;
        }

        x_tensor_ = ggml_new_tensor_2d(ctx_, GGML_TYPE_F32, cols_, max_batch_size_);
        if (x_tensor_ == nullptr) {
            return false;
        }

        w_tensors_.resize(num_matrices_);
        y_tensors_.resize(num_matrices_);

        for (uint32_t m = 0u; m < num_matrices_; ++m) {
            const auto& src = bank.ggml_i2s_matrices[m];
            ggml_tensor* w = ggml_new_tensor_2d(ctx_, GGML_TYPE_I2_S, cols_, rows_);
            if (w == nullptr) {
                return false;
            }
            const std::size_t w_bytes = ggml_nbytes(w);
            if (src.packed_bytes.size() < w_bytes) {
                std::fprintf(stderr, "[ERR] I2_S buffer underrun on matrix %u.\n", m);
                return false;
            }
            std::memcpy(w->data, src.packed_bytes.data(), w_bytes);

            ggml_tensor* y = ggml_mul_mat(ctx_, w, x_tensor_);
            if (y == nullptr) {
                return false;
            }
            w_tensors_[m] = w;
            y_tensors_[m] = y;
        }

        graph_ = ggml_new_graph_custom(ctx_, num_matrices_ * 8u + 32u, false);
        if (graph_ == nullptr) {
            return false;
        }
        for (uint32_t m = 0u; m < num_matrices_; ++m) {
            ggml_build_forward_expand(graph_, y_tensors_[m]);
        }
        return true;
    }

    bool load_input(const float* x_f32, uint32_t batch_size) noexcept {
        if (ctx_ == nullptr || x_tensor_ == nullptr || x_f32 == nullptr ||
            batch_size == 0u || batch_size > max_batch_size_) {
            return false;
        }
        const std::size_t x_bytes = static_cast<std::size_t>(cols_) * batch_size * sizeof(float);
        if (ggml_nbytes(x_tensor_) < x_bytes) {
            return false;
        }
        std::memcpy(x_tensor_->data, x_f32, x_bytes);
        return true;
    }

    bool compute_loaded(uint32_t batch_size,
                        int n_threads,
                        float* out_all_y,
                        std::size_t out_all_y_elems = 0u) noexcept {
        if (ctx_ == nullptr || graph_ == nullptr || x_tensor_ == nullptr ||
            batch_size == 0u || batch_size > max_batch_size_) {
            return false;
        }

        const int threads = (n_threads > 0) ? n_threads : 1;
        if (ggml_graph_compute_with_ctx(ctx_, graph_, threads) != GGML_STATUS_SUCCESS) {
            return false;
        }

        const std::size_t mat_elems = static_cast<std::size_t>(batch_size) * rows_;
        if (out_all_y != nullptr) {
            const std::size_t required_elems = static_cast<std::size_t>(num_matrices_) * mat_elems;
            if (out_all_y_elems < required_elems) {
                return false;
            }
            for (uint32_t m = 0u; m < num_matrices_; ++m) {
                const ggml_tensor* yt = y_tensors_[m];
                const std::size_t y_bytes = ggml_nbytes(yt);
                const std::size_t dst_bytes = mat_elems * sizeof(float);
                if (y_bytes < dst_bytes) {
                    return false;
                }
                std::memcpy(out_all_y + static_cast<std::size_t>(m) * mat_elems, yt->data, dst_bytes);
            }
        } else {
            uint64_t acc_bits = 0u;
            for (uint32_t m = 0u; m < num_matrices_; ++m) {
                const auto* yp = static_cast<const float*>(y_tensors_[m]->data);
                uint32_t bits = 0u;
                std::memcpy(&bits, yp, sizeof(bits));
                acc_bits ^= static_cast<uint64_t>(bits);
            }
            (void)compiler_barrier_u64(acc_bits);
        }
        return true;
    }

    bool run_step(const float* x_f32,
                  uint32_t batch_size,
                  int n_threads,
                  float* out_all_y,
                  std::size_t out_all_y_elems = 0u,
                  DuelStepTiming* timing = nullptr) noexcept {
        if (timing != nullptr) {
            timing->prep_sec = 0.0;
            timing->gemm_sec = 0.0;
        }

        const auto t_prep0 = (timing != nullptr) ? std::chrono::steady_clock::now()
                                                 : std::chrono::steady_clock::time_point{};
        if (!load_input(x_f32, batch_size)) {
            return false;
        }
        if (timing != nullptr) {
            const auto t_prep1 = std::chrono::steady_clock::now();
            timing->prep_sec = std::chrono::duration<double>(t_prep1 - t_prep0).count();
        }

        const auto t_gemm0 = (timing != nullptr) ? std::chrono::steady_clock::now()
                                                 : std::chrono::steady_clock::time_point{};
        const bool ok = compute_loaded(batch_size, n_threads, out_all_y, out_all_y_elems);
        if (timing != nullptr) {
            const auto t_gemm1 = std::chrono::steady_clock::now();
            timing->gemm_sec = std::chrono::duration<double>(t_gemm1 - t_gemm0).count();
        }
        return ok;
    }

private:
    ggml_context* ctx_{nullptr};
    ggml_cgraph* graph_{nullptr};
    ggml_tensor* x_tensor_{nullptr};
    std::vector<ggml_tensor*> w_tensors_;
    std::vector<ggml_tensor*> y_tensors_;
    uint32_t num_matrices_{0u};
    uint32_t rows_{0u};
    uint32_t cols_{0u};
    uint32_t max_batch_size_{0u};
};

} // namespace zvd_bitnet158_duel
// === END OF SECTION 2B ===
// ============================================================================
// SECTION 3: 64 ZVD-AGENTS SWARM HONEST DUEL HARNESS & ENTRYPOINT
// Project          : ZVD-120D vs OFFICIAL MICROSOFT BITNET B1.58
// File             : 13.12_zvd_bitnet_158_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace {

inline constexpr double kGateMeanCosineDense = 0.995;
inline constexpr double kGateMinCosineDense  = 0.990;
inline constexpr double kGateSpeedupDense    = 1.10;
inline constexpr double kGateEnergySaveDense = 10.0;

// Physical work model: A = N_cores * P_core * t + E_DRAM * B_read
// Standard reference Intel Xeon core TDP: P_core = 15.0 W/core, E_DRAM = 64 pJ/B.
inline constexpr double kXeonCorePowerWatts = 15.0;
inline constexpr double kDramJoulesPerByte  = 64.0e-12;

inline double compute_physical_work_joules(uint32_t cores,
                                             double elapsed_sec,
                                             uint64_t dram_bytes_read) noexcept {
    const double c = (cores > 0u) ? static_cast<double>(cores) : 1.0;
    const double t = (elapsed_sec > 0.0) ? elapsed_sec : 0.0;
    return c * kXeonCorePowerWatts * t +
           kDramJoulesPerByte * static_cast<double>(dram_bytes_read);
}

inline std::string detect_cpu_model_short() {
    std::ifstream cpuinfo("/proc/cpuinfo");
    if (!cpuinfo.is_open()) {
        return "unknown CPU";
    }

    std::string line;
    std::string raw;
    while (std::getline(cpuinfo, line)) {
        if (line.rfind("model name", 0) == 0) {
            const std::size_t colon = line.find(':');
            if (colon != std::string::npos) {
                raw = line.substr(colon + 1);
                break;
            }
        }
    }

    if (raw.empty()) {
        return "unknown CPU";
    }

    // Strip common vendor prefixes and clock suffixes; collapse whitespace.
    auto strip_token = [](std::string& s, const char* tok) {
        const std::string t(tok);
        std::size_t pos = 0;
        while ((pos = s.find(t, pos)) != std::string::npos) {
            s.erase(pos, t.size());
        }
    };
    strip_token(raw, "(R)");
    strip_token(raw, "(TM)");
    strip_token(raw, "Processor");
    strip_token(raw, "CPU");

    const std::size_t at_pos = raw.find(" @ ");
    if (at_pos != std::string::npos) {
        raw.erase(at_pos);
    }

    std::string compact;
    compact.reserve(raw.size());
    bool prev_space = true;
    for (unsigned char ch : raw) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            if (!prev_space) {
                compact.push_back(' ');
                prev_space = true;
            }
        } else {
            compact.push_back(static_cast<char>(ch));
            prev_space = false;
        }
    }
    while (!compact.empty() && compact.back() == ' ') {
        compact.pop_back();
    }

    static constexpr std::size_t kMaxCpuChars = 36u;
    if (compact.size() > kMaxCpuChars) {
        compact.resize(kMaxCpuChars);
        while (!compact.empty() && compact.back() == ' ') {
            compact.pop_back();
        }
    }
    return compact.empty() ? std::string("unknown CPU") : compact;
}

} // namespace

int main() {
    using namespace zvd_bitnet158_duel;

    ggml_cpu_init();

    const uint32_t n_threads = static_cast<uint32_t>(std::max(1, get_bench_threads()));
    const uint32_t physical_cores = n_threads;
    const uint32_t zvd_agents =
        read_env_u32("DUEL_SWARM_AGENTS", kDefaultSwarmAgents, 1u, 256u);
    const uint32_t gen_tokens =
        read_env_u32("DUEL_GEN_TOKENS", kDefaultGenTokens, 1u, 4096u);

    BitnetDuelBank bank{};
    uint64_t bank_read_bytes = 0u;
    DuelDramTraffic dram_traffic{};

    if (!load_bitnet_duel_bank_ex(
            "bitnet158_bank.bin", bank, bank_read_bytes, &dram_traffic)) {
        std::fprintf(stderr, "[ERR] Failed to load bitnet158_bank.bin (read=%llu B).\n",
                     static_cast<unsigned long long>(bank_read_bytes));
        std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
        return 1;
    }

    MsBitnetI2sRunner runner_ms;
    if (!runner_ms.init(bank, zvd_agents)) {
        std::fprintf(stderr, "[ERR] Failed to initialize MsBitnetI2sRunner.\n");
        std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
        return 1;
    }

    bank.release_ggml_staging();

    ZvdSwarmWorkspace ws_zvd{};
    ws_zvd.reserve_for(zvd_agents, bank.rows, bank.cols);

    std::array<std::vector<float>, 4> x_ring;
    const std::size_t x_elems = static_cast<std::size_t>(zvd_agents) * bank.cols;
    for (uint32_t i = 0u; i < 4u; ++i) {
        x_ring[i].resize(x_elems);
        fill_swarm_activations_62_63_64(x_ring[i].data(), zvd_agents, bank.cols, i);
    }

    // Warmup (2 steps outside timers)
    for (uint32_t w = 0u; w < 2u; ++w) {
        if (!runner_ms.run_step(
                x_ring[w & 3u].data(), zvd_agents, static_cast<int>(n_threads),
                nullptr, 0u, nullptr) ||
            !run_zvd_bitnet_swarm_step(
                bank, x_ring[w & 3u].data(), zvd_agents, ws_zvd,
                nullptr, 0u, nullptr)) {
            std::fprintf(stderr, "[ERR] Warmup step %u failed.\n", w);
            std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
            return 1;
        }
    }

    // Accuracy audit step (Cosine Similarity across all matrices)
    const std::size_t all_y_elems =
        static_cast<std::size_t>(bank.num_matrices) * zvd_agents * bank.rows;
    std::vector<float> out_ms(all_y_elems);
    std::vector<float> out_zvd(all_y_elems);

    if (!runner_ms.run_step(x_ring[0].data(), zvd_agents, static_cast<int>(n_threads),
                            out_ms.data(), out_ms.size(), nullptr) ||
        !run_zvd_bitnet_swarm_step(bank, x_ring[0].data(), zvd_agents, ws_zvd,
                                   out_zvd.data(), out_zvd.size(), nullptr)) {
        std::fprintf(stderr, "[ERR] Cosine audit step failed.\n");
        std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
        return 1;
    }

    const CosineAuditResult cos_audit = audit_swarm_cosine_similarity(
        out_ms.data(), out_zvd.data(), bank.num_matrices, zvd_agents, bank.rows,
        kGateMinCosineDense);

    std::vector<float>().swap(out_ms);
    std::vector<float>().swap(out_zvd);

    DuelStepTiming ms_sum{};
    DuelStepTiming zvd_sum{};

    // [A] MS-BitNet timed duel
    const auto t0_ms = std::chrono::steady_clock::now();
    for (uint32_t step = 0u; step < gen_tokens; ++step) {
        DuelStepTiming step_t{};
        if (!runner_ms.run_step(x_ring[step & 3u].data(), zvd_agents,
                                static_cast<int>(n_threads), nullptr, 0u, &step_t)) {
            std::fprintf(stderr, "[ERR] MS-BitNet step %u failed.\n", step);
            std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
            return 1;
        }
        ms_sum.prep_sec += step_t.prep_sec;
        ms_sum.gemm_sec += step_t.gemm_sec;
    }
    const auto t1_ms = std::chrono::steady_clock::now();

    // [B] ZVD-BitNet timed duel
    const auto t0_zvd = std::chrono::steady_clock::now();
    for (uint32_t step = 0u; step < gen_tokens; ++step) {
        DuelStepTiming step_t{};
        if (!run_zvd_bitnet_swarm_step(bank, x_ring[step & 3u].data(), zvd_agents,
                                       ws_zvd, nullptr, 0u, &step_t)) {
            std::fprintf(stderr, "[ERR] ZVD-BitNet step %u failed.\n", step);
            std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
            return 1;
        }
        zvd_sum.prep_sec += step_t.prep_sec;
        zvd_sum.gemm_sec += step_t.gemm_sec;
    }
    const auto t1_zvd = std::chrono::steady_clock::now();

    const double dt_ms = std::chrono::duration<double>(t1_ms - t0_ms).count();
    const double dt_zvd = std::chrono::duration<double>(t1_zvd - t0_zvd).count();

    const uint64_t total_tokens = static_cast<uint64_t>(zvd_agents) * gen_tokens;
    const double total_ops = static_cast<double>(gen_tokens) *
                             static_cast<double>(bank.num_matrices) * 2.0 *
                             static_cast<double>(zvd_agents) *
                             static_cast<double>(bank.rows) *
                             static_cast<double>(bank.cols);

    const double gops_ms_e2e = (dt_ms > 0.0) ? (total_ops / dt_ms / 1e9) : 0.0;
    const double gops_zvd_e2e = (dt_zvd > 0.0) ? (total_ops / dt_zvd / 1e9) : 0.0;

    const double cores_d = (physical_cores > 0u) ? static_cast<double>(physical_cores) : 1.0;
    const double gops_ms_core = gops_ms_e2e / cores_d;
    const double gops_zvd_core = gops_zvd_e2e / cores_d;

    const double gops_ms_gemm =
        (ms_sum.gemm_sec > 0.0) ? (total_ops / ms_sum.gemm_sec / 1e9) : 0.0;
    const double gops_zvd_gemm =
        (zvd_sum.gemm_sec > 0.0) ? (total_ops / zvd_sum.gemm_sec / 1e9) : 0.0;

    const double tps_ms = (dt_ms > 0.0) ? (static_cast<double>(total_tokens) / dt_ms) : 0.0;
    const double tps_zvd = (dt_zvd > 0.0) ? (static_cast<double>(total_tokens) / dt_zvd) : 0.0;
    const double speedup = (dt_zvd > 0.0) ? (dt_ms / dt_zvd) : 0.0;

    const uint64_t x_bytes_per_step =
        static_cast<uint64_t>(zvd_agents) * bank.cols * sizeof(float);
    const uint64_t dram_bytes_ms =
        static_cast<uint64_t>(gen_tokens) * (dram_traffic.ms_i2s_bytes + x_bytes_per_step);
    const uint64_t dram_bytes_zvd =
        static_cast<uint64_t>(gen_tokens) * (dram_traffic.zvd_polar_bytes + x_bytes_per_step);

    const double work_ms_j =
        compute_physical_work_joules(physical_cores, dt_ms, dram_bytes_ms);
    const double work_zvd_j =
        compute_physical_work_joules(physical_cores, dt_zvd, dram_bytes_zvd);

    const double mj_per_tok_ms =
        (total_tokens > 0u) ? ((work_ms_j * 1e3) / static_cast<double>(total_tokens)) : 0.0;
    const double mj_per_tok_zvd =
        (total_tokens > 0u) ? ((work_zvd_j * 1e3) / static_cast<double>(total_tokens)) : 0.0;

    const double saved_j = work_ms_j - work_zvd_j;
    const double saved_mj_tok = mj_per_tok_ms - mj_per_tok_zvd;
    const double energy_save_pct =
        (work_ms_j > 0.0) ? ((saved_j / work_ms_j) * 100.0) : 0.0;
    const double mem_ratio =
        (dram_traffic.zvd_polar_bytes > 0u)
            ? (static_cast<double>(dram_traffic.ms_i2s_bytes) /
               static_cast<double>(dram_traffic.zvd_polar_bytes))
            : 0.0;

    const bool gates_ok =
        cos_audit.ok &&
        (cos_audit.mean_cosine >= kGateMeanCosineDense) &&
        (cos_audit.min_cosine  >= kGateMinCosineDense) &&
        (dram_traffic.zvd_polar_bytes < dram_traffic.ms_i2s_bytes) &&
        (speedup               >= kGateSpeedupDense) &&
        (energy_save_pct       >= kGateEnergySaveDense);

    const char* status_str = gates_ok ? "PASS" : "FAIL";
    const std::string cpu_short = detect_cpu_model_short();

    std::printf("=== ZVD-120D vs MS-BITNET (%uC/%uT) ===\n",
                physical_cores, n_threads);
    std::printf("CPU  : %s\n", cpu_short.c_str());
    std::printf("Task : %u agents x %u steps (%u mat)\n",
                zvd_agents, gen_tokens, bank.num_matrices);
    std::printf("Qual : cos=%.4f | mem=%.2fx | %s\n",
                cos_audit.mean_cosine, mem_ratio, status_str);
    std::printf("Speed  : \033[1;31m%6.1f GOPS\033[0m | %5.1f GOPS\n",
                gops_zvd_e2e, gops_ms_e2e);
    std::printf("1-Core : \033[1;31m%6.1f GOPS\033[0m | %5.1f GOPS\n",
                gops_zvd_core, gops_ms_core);
    std::printf("Tokens : \033[1;31m%4.0f tok/s\033[0m  | %4.0f tok/s\n",
                tps_zvd, tps_ms);
    std::printf("GEMM   : \033[1;31m%6.1f GOPS\033[0m | %5.1f GOPS\n",
                gops_zvd_gemm, gops_ms_gemm);
    std::printf("Work   : \033[1;31m%6.1f J\033[0m    | %6.1f J\n",
                work_zvd_j, work_ms_j);
    std::printf("Cost   : \033[1;31m%5.1f mJ/t\033[0m  | %5.1f mJ/t\n",
                mj_per_tok_zvd, mj_per_tok_ms);
    std::printf("GAIN   : \033[1;31m%.2fx faster | %+.1f%% energy\033[0m\n",
                speedup, -energy_save_pct);
    std::printf("SAVED  : \033[1;31m%.1f J  ( %.1f mJ/tok )\033[0m\n",
                saved_j, saved_mj_tok);
    std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=%d\n", gates_ok ? 1 : 0);
    return gates_ok ? 0 : 1;
}
// === END OF SECTION 3 ===

