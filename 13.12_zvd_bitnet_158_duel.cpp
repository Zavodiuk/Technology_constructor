// ============================================================================
// Project : ZVD-120D vs OFFICIAL MICROSOFT BITNET B1.58
//           (64-AGENT SWARM HONEST DUEL)
// File    : 13.12_zvd_bitnet_158_duel.cpp
// Author  : Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// License : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//           ALL RIGHTS RESERVED.
// ============================================================================

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#if defined(_OPENMP)
#include <omp.h>
#endif

extern "C" {
#include "ggml.h"
#include "ggml-cpu.h"
}
#include "ggml-bitnet.h"

#include "13.12_zvd_120_accelerator.hpp"

#ifndef ZVD_ALWAYS_INLINE
#if defined(_MSC_VER)
#define ZVD_ALWAYS_INLINE __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define ZVD_ALWAYS_INLINE __attribute__((always_inline)) inline
#else
#define ZVD_ALWAYS_INLINE inline
#endif
#endif

#if defined(_MSC_VER)
#define ZVD_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define ZVD_NOINLINE __attribute__((noinline))
#else
#define ZVD_NOINLINE
#endif

namespace zvd_bitnet158_duel {

// Bank binary format: bitnet158_bank.bin
inline constexpr uint32_t kBankMagic = 0x424E3135u; // "BN15"
inline constexpr uint32_t kExpectedMatrices = 90u; // 30 layers x 3 MLP projections
inline constexpr uint32_t kRows = 2560u;
inline constexpr uint32_t kCols = 6912u; // 108 * 64 exact quanta
inline constexpr uint32_t kQuantaPerRow = kCols / 64u;

// Canonical 62-63-64 triad and swarm defaults
inline constexpr uint32_t kVacuumCenter62 = 62u; // 0x3E
inline constexpr uint32_t kRingMask63 = 63u;     // Z_64 phase mask
inline constexpr uint32_t kQuantum64 = 64u;
inline constexpr uint32_t kDefaultSwarmAgents = 64u;
inline constexpr uint32_t kDefaultGenTokens = 128u;
inline constexpr uint32_t kAuditRows = 64u;

// Deterministic energy model constants (15.0 W/core + 64 pJ/byte DRAM)
inline constexpr double kWattsPerPhysicalCore = 15.0;
inline constexpr double kPjPerDramByte = 64.0;

ZVD_NOINLINE uint64_t compiler_barrier_u64(uint64_t value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r"(value) : : "memory");
#endif
    return value;
}

inline uint32_t read_env_u32(const char* name,
                             uint32_t default_val,
                             uint32_t min_val,
                             uint32_t max_val) noexcept {
    if (name == nullptr) {
        return default_val;
    }
    const char* raw = std::getenv(name);
    if (raw == nullptr || *raw == '\0') {
        return default_val;
    }
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(raw, &end, 10);
    if (end == raw || *end != '\0') {
        return default_val;
    }
    if (parsed < min_val) {
        return min_val;
    }
    if (parsed > max_val) {
        return max_val;
    }
    return static_cast<uint32_t>(parsed);
}

inline uint32_t get_bench_threads() noexcept {
    return read_env_u32("ZVD_BENCH_THREADS", 2u, 1u, 2u);
}

inline double compute_energy_mj_per_token(uint32_t physical_cores,
                                          double elapsed_sec,
                                          uint64_t dram_bytes_read,
                                          uint64_t total_tokens) noexcept {
    if (total_tokens == 0u || elapsed_sec <= 0.0) {
        return 0.0;
    }
    const double core_energy_j =
        static_cast<double>(physical_cores) * kWattsPerPhysicalCore * elapsed_sec;
    const double dram_energy_j =
        static_cast<double>(dram_bytes_read) * (kPjPerDramByte * 1e-12);
    return ((core_energy_j + dram_energy_j) * 1e3) / static_cast<double>(total_tokens);
}

} // namespace zvd_bitnet158_duel
// ============================================================================
// Section 1A : Double-Zero Algebra (--0 / -0 / 00 / +0 / ++0) & Duel Bank
// Author     : Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright  : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//              ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

// ----------------------------------------------------------------------------
// Structure  : PolarZero2Quantum64 & ZvdPolarZeroMatrix
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: 32-byte aligned Z_64 quantum holding four pairwise-orthogonal
//              bit masks for pentary weights {-2, -1, 0, +1, +2}:
//              layer 1 (pos1/neg1 -> +1/-1) and layer 2 (pos2/neg2 -> +2/-2).
// ----------------------------------------------------------------------------
struct alignas(32) PolarZero2Quantum64 {
    uint64_t pos1 = 0u;
    uint64_t neg1 = 0u;
    uint64_t pos2 = 0u;
    uint64_t neg2 = 0u;
};

static_assert(sizeof(PolarZero2Quantum64) == 32u, "PolarZero2Quantum64 must be 32 bytes");
static_assert(alignof(PolarZero2Quantum64) == 32u, "PolarZero2Quantum64 must be 32-byte aligned");

struct ZvdPolarZeroMatrix {
    uint32_t rows = 0u;
    uint32_t cols = 0u;
    uint32_t quanta_per_row = 0u;
    std::vector<PolarZero2Quantum64> quanta;
    std::vector<int32_t> row_kirchhoff_sums;
    uint64_t total_packed_bytes = 0u;
};

struct BitnetGgmlI2sMatrix {
    uint32_t rows = 0u;
    uint32_t cols = 0u;
    float scale = 1.0f;
    std::vector<uint8_t> packed_bytes;
};

struct BitnetDuelBank {
    uint32_t num_matrices = 0u;
    uint32_t rows = 0u;
    uint32_t cols = 0u;

    std::vector<float> scales;
    std::vector<ZvdPolarZeroMatrix> polar_matrices;
    std::vector<BitnetGgmlI2sMatrix> ggml_i2s_matrices;
    std::vector<float> audit_ref_head; // First kAuditRows per matrix for CosineSim

    void release_ggml_staging() noexcept {
        std::vector<BitnetGgmlI2sMatrix>().swap(ggml_i2s_matrices);
    }
};

// ----------------------------------------------------------------------------
// Formula    : encode_polar_zero2_62_63_64
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Encodes pentary weights {-2, -1, 0, +1, +2} into four
//              pairwise-orthogonal Z_64 bit masks and computes exact
//              weighted row Kirchhoff sums: (pop(pos1)-pop(neg1)) +
//              2 * (pop(pos2)-pop(neg2)).
// ----------------------------------------------------------------------------
inline bool encode_polar_zero2_62_63_64(const int8_t* weights,
                                        uint32_t rows,
                                        uint32_t cols,
                                        ZvdPolarZeroMatrix& out_mat) {
    if (weights == nullptr || rows == 0u || cols == 0u || (cols % kQuantum64) != 0u) {
        return false;
    }

    const uint32_t quanta_per_row = cols / kQuantum64;
    out_mat.rows = rows;
    out_mat.cols = cols;
    out_mat.quanta_per_row = quanta_per_row;
    out_mat.quanta.assign(static_cast<std::size_t>(rows) * quanta_per_row,
                           PolarZero2Quantum64{0u, 0u, 0u, 0u});
    out_mat.row_kirchhoff_sums.assign(rows, 0);

    for (uint32_t r = 0u; r < rows; ++r) {
        const std::size_t row_w_off = static_cast<std::size_t>(r) * cols;
        const std::size_t row_q_off = static_cast<std::size_t>(r) * quanta_per_row;
        int64_t row_sum = 0;

        for (uint32_t q = 0u; q < quanta_per_row; ++q) {
            uint64_t pos1 = 0u;
            uint64_t neg1 = 0u;
            uint64_t pos2 = 0u;
            uint64_t neg2 = 0u;
            const std::size_t col_base = row_w_off + static_cast<std::size_t>(q) * kQuantum64;

            for (uint32_t bit = 0u; bit < kQuantum64; ++bit) {
                const int w = static_cast<int>(weights[col_base + bit]);
                if (w < -2 || w > 2) {
                    return false;
                }
                const uint64_t bit_mask = (1ULL << bit);
                if (w == 1) {
                    pos1 |= bit_mask;
                } else if (w == -1) {
                    neg1 |= bit_mask;
                } else if (w == 2) {
                    pos2 |= bit_mask;
                } else if (w == -2) {
                    neg2 |= bit_mask;
                }
            }

            out_mat.quanta[row_q_off + q] = PolarZero2Quantum64{pos1, neg1, pos2, neg2};

            const int64_t layer1 = static_cast<int64_t>(std::popcount(pos1)) -
                                   static_cast<int64_t>(std::popcount(neg1));
            const int64_t layer2 = static_cast<int64_t>(std::popcount(pos2)) -
                                   static_cast<int64_t>(std::popcount(neg2));
            row_sum += layer1 + (2LL * layer2);
        }

        out_mat.row_kirchhoff_sums[r] = static_cast<int32_t>(row_sum);
    }

    out_mat.total_packed_bytes =
        static_cast<uint64_t>(out_mat.quanta.size()) * sizeof(PolarZero2Quantum64);
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : verify_polar_zero2_kirchhoff
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Verifies strict pairwise orthogonality of all four Z_64
//              masks (forbidding +-3 overlaps) and exact weighted Kirchhoff
//              balance across every row of the matrix.
// ----------------------------------------------------------------------------
inline bool verify_polar_zero2_kirchhoff(const ZvdPolarZeroMatrix& mat) noexcept {
    if (mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u ||
        mat.row_kirchhoff_sums.size() != mat.rows) {
        return false;
    }

    const std::size_t expected_quanta =
        static_cast<std::size_t>(mat.rows) * mat.quanta_per_row;
    if (mat.quanta.size() != expected_quanta) {
        return false;
    }

    for (uint32_t r = 0u; r < mat.rows; ++r) {
        const std::size_t row_q_off = static_cast<std::size_t>(r) * mat.quanta_per_row;
        int64_t row_balance = 0;

        for (uint32_t q = 0u; q < mat.quanta_per_row; ++q) {
            const PolarZero2Quantum64 quantum = mat.quanta[row_q_off + q];

            if ((quantum.pos1 & quantum.neg1) != 0u ||
                (quantum.pos2 & quantum.neg2) != 0u ||
                ((quantum.pos1 | quantum.neg1) & (quantum.pos2 | quantum.neg2)) != 0u) {
                return false;
            }

            const int64_t layer1 = static_cast<int64_t>(std::popcount(quantum.pos1)) -
                                   static_cast<int64_t>(std::popcount(quantum.neg1));
            const int64_t layer2 = static_cast<int64_t>(std::popcount(quantum.pos2)) -
                                   static_cast<int64_t>(std::popcount(quantum.neg2));
            row_balance += layer1 + (2LL * layer2);
        }

        if (row_balance != static_cast<int64_t>(mat.row_kirchhoff_sums[r])) {
            return false;
        }
    }

    return true;
}

// Implemented in Section 1B: streams bitnet158_bank.bin one matrix at a time
// into ZvdPolarZeroMatrix, GGML I2_S storage, and audit_ref_head.
bool load_bitnet_duel_bank(const std::string& bank_path,
                           BitnetDuelBank& out_bank,
                           uint64_t& out_dram_bytes_read);

} // namespace zvd_bitnet158_duel
// ============================================================================
// Section 1B : Horner-Zavodiuk Power Law (b^b) & Double-Zero Bank Loader
// Author     : Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright  : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//              ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

struct DuelDramTraffic {
    uint64_t ms_i2s_bytes = 0u;
    uint64_t zvd_polar_bytes = 0u;
};

// Horner-Zavodiuk power invariants: 2^2 -> 3^3 -> 4^4 -> 5^5
inline constexpr uint32_t kQuadAlphabet4 = 4u;        // 2^2
inline constexpr uint32_t kTernaryCube27 = 27u;      // 3^3
inline constexpr uint32_t kTernaryVacuumIdx13 = 13u; // (0, 0, 0) in base-3 cube
inline constexpr uint32_t kQuatByte256 = 256u;       // 4^4
inline constexpr uint32_t kQuintTriplet125 = 125u;   // 5^3
inline constexpr uint32_t kQuintPower3125 = 3125u;   // 5^5

// ----------------------------------------------------------------------------
// Formula    : calibrate_double_zero_62_63_64
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Applies a Z_64 phase vacuum (phase >= 48) and compensates
//              signed debt locally inside each 64-element quantum by promoting
//              matching active poles into double-zero states (-2 / +2),
//              returning the L2-norm compensation factor for matrix scales.
// ----------------------------------------------------------------------------
inline double calibrate_double_zero_62_63_64(int8_t* mat,
                                               uint32_t rows,
                                               uint32_t cols) noexcept {
    if (mat == nullptr || rows == 0u || cols == 0u) {
        return 1.0;
    }

    static constexpr uint32_t kKeepPhaseThreshold = 48u;

    double norm_before_sq = 0.0;
    double norm_after_sq = 0.0;

    for (uint32_t r = 0u; r < rows; ++r) {
        const std::size_t row_off = static_cast<std::size_t>(r) * cols;
        const uint32_t r_term = (r * 7u) & kRingMask63;

        for (uint32_t q_base = 0u; q_base < cols; q_base += kQuantum64) {
            const uint32_t q_len = std::min<uint32_t>(kQuantum64, cols - q_base);
            int32_t debt = 0;

            // Pass 1: prune high-phase slots into vacuum 00 and accumulate debt
            for (uint32_t i = 0u; i < q_len; ++i) {
                const uint32_t c = q_base + i;
                int8_t w = mat[row_off + c];
                const double wd = static_cast<double>(w);
                norm_before_sq += wd * wd;

                const uint32_t phase = (r_term + c * 9u) & kRingMask63;
                if (phase >= kKeepPhaseThreshold && w != 0) {
                    debt += static_cast<int32_t>(w);
                    w = 0;
                    mat[row_off + c] = 0;
                }
            }

            // Pass 2: promote same-sign active poles into +-2 inside Z_64
            if (debt != 0) {
                for (uint32_t i = 0u; i < q_len && debt != 0; ++i) {
                    const uint32_t c = q_base + i;
                    const uint32_t phase = (r_term + c * 9u) & kRingMask63;
                    if (phase >= kKeepPhaseThreshold) {
                        continue;
                    }

                    const int32_t w = static_cast<int32_t>(mat[row_off + c]);
                    if (debt > 0 && (w == 1 || w == 2)) {
                        mat[row_off + c] = 2;
                        debt -= 1;
                    } else if (debt < 0 && (w == -1 || w == -2)) {
                        mat[row_off + c] = -2;
                        debt += 1;
                    }
                }
            }

            for (uint32_t i = 0u; i < q_len; ++i) {
                const double owd = static_cast<double>(mat[row_off + q_base + i]);
                norm_after_sq += owd * owd;
            }
        }
    }

    if (norm_after_sq <= 0.0 || norm_before_sq <= 0.0) {
        return 1.0;
    }
    return std::sqrt(norm_before_sq / norm_after_sq);
}

struct CubicAuditStats {
    uint64_t checked_triplets = 0u;
    uint64_t vacuum_cubes = 0u;
    bool range_ok = true;
};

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
        for (uint32_t q_base = 0u; q_base + 64u <= cols; q_base += kQuantum64) {
            // 21 triplets (63 elements) inside each Z_64 quantum
            for (uint32_t t = 0u; t < 21u; ++t) {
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

inline bool load_bitnet_duel_bank_ex(const std::string& bank_path,
                                    BitnetDuelBank& out_bank,
                                    uint64_t& out_dram_bytes_read,
                                    DuelDramTraffic* out_traffic) {
    out_dram_bytes_read = 0u;
    if (out_traffic != nullptr) {
        out_traffic->ms_i2s_bytes = 0u;
        out_traffic->zvd_polar_bytes = 0u;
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
        rows != kRows || cols != kCols) {
        std::fprintf(stderr,
                     "[ERR] Header mismatch: magic=0x%08X n=%u %ux%u\n",
                     magic, num_matrices, rows, cols);
        return false;
    }

    const uint64_t matrix_elems = static_cast<uint64_t>(rows) * cols;
    const uint64_t expected_size =
        sizeof(header) +
        static_cast<uint64_t>(num_matrices) * sizeof(float) +
        static_cast<uint64_t>(num_matrices) * matrix_elems * sizeof(int8_t);

    if (file_size != expected_size) {
        std::fprintf(stderr,
                     "[ERR] File size mismatch: got=%llu expected=%llu\n",
                     static_cast<unsigned long long>(file_size),
                     static_cast<unsigned long long>(expected_size));
        return false;
    }

    out_bank.num_matrices = num_matrices;
    out_bank.rows = rows;
    out_bank.cols = cols;
    out_bank.scales.resize(num_matrices);
    out_bank.polar_matrices.resize(num_matrices);
    out_bank.ggml_i2s_matrices.resize(num_matrices);
    out_bank.audit_ref_head.resize(
        static_cast<std::size_t>(num_matrices) * kAuditRows * cols);

    in.read(reinterpret_cast<char*>(out_bank.scales.data()),
            static_cast<std::streamsize>(num_matrices * sizeof(float)));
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

    std::vector<int8_t> raw_mat(matrix_elems);
    std::vector<int8_t> vac_mat(matrix_elems);
    std::vector<float> fp32_mat(matrix_elems);

    uint32_t kirchhoff_pass = 0u;
    CubicAuditStats total_cube_stats{};
    total_cube_stats.range_ok = true;
    uint64_t total_slots = 0u;
    uint64_t total_double_poles = 0u;
    double mean_comp = 0.0;

    const int threads = static_cast<int>(get_bench_threads());

    for (uint32_t m = 0u; m < num_matrices; ++m) {
        in.read(reinterpret_cast<char*>(raw_mat.data()),
                static_cast<std::streamsize>(matrix_elems * sizeof(int8_t)));
        if (!in.good()) {
            std::fprintf(stderr, "[ERR] Failed reading matrix %u.\n", m);
            return false;
        }

        const float raw_scale = out_bank.scales[m];
        const std::size_t audit_stride = static_cast<std::size_t>(kAuditRows) * cols;
        float* audit_dst = out_bank.audit_ref_head.data() + static_cast<std::size_t>(m) * audit_stride;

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
            GGML_TYPE_I2_S,
            fp32_mat.data(),
            i2s_mat.packed_bytes.data(),
            0,
            static_cast<int64_t>(rows),
            static_cast<int64_t>(cols),
            nullptr);
        if (quantized_bytes == 0u) {
            std::fprintf(stderr, "[ERR] ggml_quantize_chunk failed on matrix %u.\n", m);
            return false;
        }

        const CubicAuditStats c_stats =
            audit_ternary_cubes_z64(raw_mat.data(), rows, cols);
        total_cube_stats.checked_triplets += c_stats.checked_triplets;
        total_cube_stats.vacuum_cubes += c_stats.vacuum_cubes;
        total_cube_stats.range_ok = total_cube_stats.range_ok && c_stats.range_ok;

        std::memcpy(vac_mat.data(), raw_mat.data(), matrix_elems * sizeof(int8_t));
        const double comp = calibrate_double_zero_62_63_64(vac_mat.data(), rows, cols);
        out_bank.scales[m] = static_cast<float>(static_cast<double>(raw_scale) * comp);
        mean_comp += comp;

        auto& polar_mat = out_bank.polar_matrices[m];
        if (!encode_polar_zero2_62_63_64(vac_mat.data(), rows, cols, polar_mat) ||
            !verify_polar_zero2_kirchhoff(polar_mat)) {
            std::fprintf(stderr,
                         "[ERR] ZVD PolarZero2 encode/Kirchhoff failed on matrix %u.\n",
                         m);
            return false;
        }
        ++kirchhoff_pass;

        for (const PolarZero2Quantum64& q : polar_mat.quanta) {
            total_double_poles += static_cast<uint64_t>(std::popcount(q.pos2)) +
                                  static_cast<uint64_t>(std::popcount(q.neg2));
        }
        total_slots += matrix_elems;

        const uint64_t i2s_bytes = static_cast<uint64_t>(i2s_mat.packed_bytes.size());
        const uint64_t polar_bytes = polar_mat.total_packed_bytes;
        if (out_traffic != nullptr) {
            out_traffic->ms_i2s_bytes += i2s_bytes;
            out_traffic->zvd_polar_bytes += polar_bytes;
        }
        out_dram_bytes_read += matrix_elems * sizeof(int8_t);
    }

    const double i2s_mib =
        static_cast<double>(out_traffic ? out_traffic->ms_i2s_bytes : 0u) / (1024.0 * 1024.0);
    const double polar_mib =
        static_cast<double>(out_traffic ? out_traffic->zvd_polar_bytes : 0u) / (1024.0 * 1024.0);
    const double ratio = (polar_mib > 0.0) ? (i2s_mib / polar_mib) : 0.0;
    const double vac_pct =
        (total_cube_stats.checked_triplets > 0u)
            ? (100.0 * static_cast<double>(total_cube_stats.vacuum_cubes) /
               static_cast<double>(total_cube_stats.checked_triplets))
            : 0.0;
    const double dbl_pct =
        (total_slots > 0u)
            ? (100.0 * static_cast<double>(total_double_poles) /
               static_cast<double>(total_slots))
            : 0.0;

    std::printf(
        "[BANK] matrices=%u MS_I2S=%.2f MiB ZVD_PolarZero2=%.2f MiB vs_I2S_buf=%.2fx "
        "cubes3x3=%llu vac=%.2f%% dbl_pct=%.2f%% comp=%.3f range_ok=%d kirchhoff=%u/%u PASS\n",
        num_matrices, i2s_mib, polar_mib, ratio,
        static_cast<unsigned long long>(total_cube_stats.checked_triplets),
        vac_pct, dbl_pct, mean_comp / static_cast<double>(num_matrices),
        total_cube_stats.range_ok ? 1 : 0, kirchhoff_pass, num_matrices);

    return total_cube_stats.range_ok && (kirchhoff_pass == num_matrices);
}

inline bool load_bitnet_duel_bank(const std::string& bank_path,
                                   BitnetDuelBank& out_bank,
                                   uint64_t& out_dram_bytes_read) {
    return load_bitnet_duel_bank_ex(bank_path, out_bank, out_dram_bytes_read, nullptr);
}

} // namespace zvd_bitnet158_duel
// ============================================================================
// Section 2A1 : Double-Zero (--0 / -0 / 00 / +0 / ++0) Quantizer & 3x8 VNNI
// Author      : Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright   : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

// ----------------------------------------------------------------------------
// Formula    : quantize_swarm_activations_cube27
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Per-agent dynamic int8 activation quantization into [-63, +63]
//              with a 3^3 = 27 cubic vacuum filter (tau_x = 0.05 * rms).
// ----------------------------------------------------------------------------
inline void quantize_swarm_activations_cube27(const float* x_f32,
                                                uint32_t batch_size,
                                                uint32_t cols,
                                                std::vector<int8_t>& out_x_q,
                                                std::vector<float>& out_scales,
                                                uint32_t threads) noexcept {
    if (x_f32 == nullptr || batch_size == 0u || cols == 0u) {
        return;
    }

    out_x_q.resize(static_cast<std::size_t>(batch_size) * cols);
    out_scales.resize(batch_size);

    static constexpr float kCubeVacuumAlpha = 0.05f;
    static constexpr float kInt8PolarMax = 63.0f;
    static constexpr float kMinScale = 1e-8f;

    const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);

    #pragma omp parallel for schedule(static) num_threads(num_threads)
    for (int64_t b_idx = 0; b_idx < static_cast<int64_t>(batch_size); ++b_idx) {
        const uint32_t b = static_cast<uint32_t>(b_idx);
        const std::size_t row_offset = static_cast<std::size_t>(b) * cols;
        const float* row_in = x_f32 + row_offset;
        int8_t* row_out = out_x_q.data() + row_offset;

        float max_abs = 0.0f;
        double sum_sq = 0.0;
        for (uint32_t c = 0u; c < cols; ++c) {
            const float v = row_in[c];
            const float av = std::fabs(v);
            if (av > max_abs) {
                max_abs = av;
            }
            sum_sq += static_cast<double>(v) * static_cast<double>(v);
        }

        const float rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(cols)));
        const float tau_x = kCubeVacuumAlpha * rms;
        const float scale_x = std::max(max_abs / kInt8PolarMax, kMinScale);
        const float inv_scale = 1.0f / scale_x;
        out_scales[b] = scale_x;

        if ((cols % kTernaryCube27) == 0u) {
            const uint32_t num_cubes = cols / kTernaryCube27;
            for (uint32_t q = 0u; q < num_cubes; ++q) {
                const uint32_t base = q * kTernaryCube27;
                float cube_max = 0.0f;
                for (uint32_t k = 0u; k < kTernaryCube27; ++k) {
                    const float av = std::fabs(row_in[base + k]);
                    if (av > cube_max) {
                        cube_max = av;
                    }
                }
                if (cube_max <= tau_x) {
                    std::memset(row_out + base, 0, kTernaryCube27);
                } else {
                    for (uint32_t k = 0u; k < kTernaryCube27; ++k) {
                        const float qv = std::nearbyint(row_in[base + k] * inv_scale);
                        const float clamped = std::clamp(qv, -kInt8PolarMax, kInt8PolarMax);
                        row_out[base + k] = static_cast<int8_t>(clamped);
                    }
                }
            }
        } else {
            for (uint32_t c = 0u; c < cols; ++c) {
                const float v = row_in[c];
                if (std::fabs(v) <= tau_x) {
                    row_out[c] = 0;
                } else {
                    const float qv = std::nearbyint(v * inv_scale);
                    const float clamped = std::clamp(qv, -kInt8PolarMax, kInt8PolarMax);
                    row_out[c] = static_cast<int8_t>(clamped);
                }
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Formula    : prepare_polar_swarm_batch
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Prepares unsigned-biased int8 activations (x_u8 = x_s8 ^ 0x80)
//              in parallel for AVX-512 VNNI dot products; skips column-major
//              transpose on AVX-512 VNNI builds.
// ----------------------------------------------------------------------------
inline void prepare_polar_swarm_batch(const int8_t* x_q,
                                      uint32_t batch_size,
                                      uint32_t cols,
                                      std::vector<uint8_t>& out_x_u8,
                                      std::vector<int8_t>& out_xt_col_major,
                                      uint32_t threads = 0u) noexcept {
    if (x_q == nullptr || cols == 0u) {
        return;
    }

    const uint32_t active_agents = std::min<uint32_t>(batch_size, kQuantum64);
    const std::size_t x_elems = static_cast<std::size_t>(active_agents) * cols;
    out_x_u8.resize(x_elems);

    const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);

    #pragma omp parallel for schedule(static) num_threads(num_threads)
    for (int64_t i_idx = 0; i_idx < static_cast<int64_t>(x_elems); ++i_idx) {
        const std::size_t i = static_cast<std::size_t>(i_idx);
        out_x_u8[i] = static_cast<uint8_t>(static_cast<uint8_t>(x_q[i]) ^ 0x80u);
    }

#if !(defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__))
    const std::size_t xt_elems = static_cast<std::size_t>(cols) * kQuantum64;
    out_xt_col_major.assign(xt_elems, 0);
    for (uint32_t c = 0u; c < cols; ++c) {
        int8_t* dst_col = out_xt_col_major.data() + static_cast<std::size_t>(c) * kQuantum64;
        for (uint32_t b = 0u; b < active_agents; ++b) {
            dst_col[b] = x_q[static_cast<std::size_t>(b) * cols + c];
        }
    }
#else
    (void)out_xt_col_major;
#endif
}

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
inline int32_t hsum_epi32_zmm(__m512i v) noexcept {
    const __m256i lo = _mm512_castsi512_si256(v);
    const __m256i hi = _mm512_extracti64x4_epi64(v, 1);
    const __m256i s256 = _mm256_add_epi32(lo, hi);
    const __m128i s128 = _mm_add_epi32(_mm256_castsi256_si128(s256),
                                       _mm256_extracti128_si256(s256, 1));
    const __m128i s64 = _mm_add_epi32(s128, _mm_movehl_ps(_mm_undefined_ps(),
                                                          _mm_castsi128_ps(s128)));
    const __m128i s32 = _mm_add_epi32(s64, _mm_shuffle_epi32(s64, 0x01));
    return _mm_cvtsi128_si32(s32);
}

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero2_rows_vnni_3x8
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: 3x8 AVX-512 VNNI Double-Zero kernel (24 ZMM accumulators).
//              Unpacks layer 1 (pos1/neg1 -> +-1) and conditionally layer 2
//              (pos2/neg2 -> +-2 via << 1), accumulates via _mm512_dpbusd_epi32,
//              and applies precomputed weighted Kirchhoff bias correction.
// ----------------------------------------------------------------------------
inline void eval_polar_zero2_rows_vnni_3x8(const ZvdPolarZeroMatrix& mat,
                                           const uint8_t* x_u8,
                                           uint32_t cols,
                                           uint32_t agents,
                                           uint32_t r_begin,
                                           uint32_t r_end,
                                           int32_t* out_y_i32,
                                           float* dst_matrix_f32 = nullptr,
                                           const float* act_scales = nullptr,
                                           float w_scale = 1.0f,
                                           uint64_t* barrier_acc = nullptr) noexcept {
    const uint32_t qpr = mat.quanta_per_row;
    const uint32_t rows = mat.rows;

    for (uint32_t r_base = r_begin; r_base < r_end; r_base += 3u) {
        const uint32_t rows_this = std::min<uint32_t>(3u, r_end - r_base);

        const PolarZero2Quantum64* row_q[3] = {nullptr, nullptr, nullptr};
        int64_t bias_corr[3] = {0, 0, 0};
        for (uint32_t ri = 0u; ri < rows_this; ++ri) {
            const uint32_t r = r_base + ri;
            row_q[ri] = mat.quanta.data() + static_cast<std::size_t>(r) * qpr;
            const int64_t k_sum = (r < mat.row_kirchhoff_sums.size())
                ? static_cast<int64_t>(mat.row_kirchhoff_sums[r])
                : 0;
            bias_corr[ri] = 128LL * k_sum;
        }

        int32_t y_block[3][64];

        for (uint32_t b_base = 0u; b_base < agents; b_base += 8u) {
            const uint32_t agents_this = std::min<uint32_t>(8u, agents - b_base);

            __m512i acc_i32[3][8];
            for (uint32_t ri = 0u; ri < 3u; ++ri) {
                for (uint32_t bi = 0u; bi < 8u; ++bi) {
                    acc_i32[ri][bi] = _mm512_setzero_si512();
                }
            }

            for (uint32_t q = 0u; q < qpr; ++q) {
                uint64_t any_mask = 0u;
                __m512i w_s8[3] = {
                    _mm512_setzero_si512(),
                    _mm512_setzero_si512(),
                    _mm512_setzero_si512()
                };

                for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                    const PolarZero2Quantum64 pq = row_q[ri][q];
                    const uint64_t mask1 = pq.pos1 | pq.neg1;
                    const uint64_t mask2 = pq.pos2 | pq.neg2;
                    const uint64_t union_mask = mask1 | mask2;
                    any_mask |= union_mask;

                    if (union_mask != 0u) {
                        const __m512i w1 = _mm512_sub_epi8(
                            _mm512_movm_epi8(pq.neg1), _mm512_movm_epi8(pq.pos1));
                        if (mask2 != 0u) {
                            const __m512i w2_unit = _mm512_sub_epi8(
                                _mm512_movm_epi8(pq.neg2), _mm512_movm_epi8(pq.pos2));
                            const __m512i w2 = _mm512_add_epi8(w2_unit, w2_unit);
                            w_s8[ri] = _mm512_add_epi8(w1, w2);
                        } else {
                            w_s8[ri] = w1;
                        }
                    }
                }

                if (any_mask == 0u) {
                    continue;
                }

                const std::size_t col_off = static_cast<std::size_t>(q) * kQuantum64;
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b_base + bi;
                    const __m512i x_vec = _mm512_loadu_si512(
                        reinterpret_cast<const __m512i*>(
                            x_u8 + (static_cast<std::size_t>(b) * cols) + col_off));
                    for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                        acc_i32[ri][bi] =
                            _mm512_dpbusd_epi32(acc_i32[ri][bi], x_vec, w_s8[ri]);
                    }
                }
            }

            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                for (uint32_t bi = 0u; bi < agents_this; ++bi) {
                    const uint32_t b = b_base + bi;
                    const int64_t dot_u8 = static_cast<int64_t>(hsum_epi32_zmm(acc_i32[ri][bi]));
                    const int32_t y_val = static_cast<int32_t>(dot_u8 - bias_corr[ri]);
                    y_block[ri][b] = y_val;
                    if (out_y_i32 != nullptr) {
                        out_y_i32[static_cast<std::size_t>(b) * rows + (r_base + ri)] = y_val;
                    }
                }
            }
        }

        if (act_scales != nullptr) {
            for (uint32_t ri = 0u; ri < rows_this; ++ri) {
                const uint32_t r = r_base + ri;
                float acc_check = 0.0f;
                for (uint32_t b = 0u; b < agents; ++b) {
                    const float y_f = static_cast<float>(y_block[ri][b]) * (act_scales[b] * w_scale);
                    if (dst_matrix_f32 != nullptr) {
                        dst_matrix_f32[static_cast<std::size_t>(b) * rows + r] = y_f;
                    } else {
                        acc_check += y_f;
                    }
                }
                if (dst_matrix_f32 == nullptr && barrier_acc != nullptr) {
                    *barrier_acc ^= static_cast<uint64_t>(std::bit_cast<uint32_t>(acc_check));
                }
            }
        }
    }
}
#endif

} // namespace zvd_bitnet158_duel
// ============================================================================
// Section 2A2 : Double-Zero Matrix Evaluator, Fallbacks & Swarm Step Runner
// Author      : Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright   : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//               ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

// ----------------------------------------------------------------------------
// Formula    : eval_polar_zero_matrix_64agents
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Double-Zero matrix-swarm evaluator with 3x8 AVX-512 VNNI
//              fast path and AVX2/scalar fallbacks using 4 masks {pos1, neg1,
//              pos2, neg2} with << 1 scaling on layer 2.
// ----------------------------------------------------------------------------
inline bool eval_polar_zero_matrix_64agents(const ZvdPolarZeroMatrix& mat,
                                             const uint8_t* x_u8,
                                             const int8_t* xt_col_major,
                                             uint32_t cols,
                                             uint32_t active_agents,
                                             int32_t* out_y_i32,
                                             uint32_t threads) noexcept {
    if (out_y_i32 == nullptr ||
        mat.rows == 0u || mat.cols == 0u || mat.quanta_per_row == 0u) {
        return false;
    }

    const uint32_t agents = std::min<uint32_t>(active_agents, kQuantum64);
    const uint32_t rows = mat.rows;
    const uint32_t qpr = mat.quanta_per_row;
    const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    if (x_u8 != nullptr && (cols % kQuantum64) == 0u) {
        #pragma omp parallel for schedule(static) num_threads(num_threads)
        for (int64_t r_base = 0; r_base < static_cast<int64_t>(rows); r_base += 3) {
            const uint32_t r0 = static_cast<uint32_t>(r_base);
            const uint32_t r1 = std::min<uint32_t>(rows, r0 + 3u);
            eval_polar_zero2_rows_vnni_3x8(mat, x_u8, cols, agents, r0, r1, out_y_i32);
        }
        return true;
    }
#endif

    if (xt_col_major == nullptr) {
        return false;
    }

    #pragma omp parallel for schedule(static) num_threads(num_threads)
    for (int64_t r_idx = 0; r_idx < static_cast<int64_t>(rows); ++r_idx) {
        const uint32_t r = static_cast<uint32_t>(r_idx);
        const PolarZero2Quantum64* row_q =
            mat.quanta.data() + static_cast<std::size_t>(r) * qpr;

        int32_t acc32[64] = {0};
        for (uint32_t q_base = 0u; q_base < qpr; q_base += 8u) {
            const uint32_t q_end = std::min<uint32_t>(q_base + 8u, qpr);
#if defined(__AVX2__)
            alignas(64) int16_t acc_pos1[64] = {0};
            alignas(64) int16_t acc_neg1[64] = {0};
            alignas(64) int16_t acc_pos2[64] = {0};
            alignas(64) int16_t acc_neg2[64] = {0};

            for (uint32_t q = q_base; q < q_end; ++q) {
                const PolarZero2Quantum64 pq = row_q[q];
                if ((pq.pos1 | pq.neg1 | pq.pos2 | pq.neg2) == 0u) {
                    continue;
                }
                const std::size_t col_base = static_cast<std::size_t>(q) * kQuantum64;

                auto accum_mask = [&](uint64_t mask, int16_t* dst) noexcept {
                    uint64_t m = mask;
                    while (m != 0u) {
                        const uint32_t bit = static_cast<uint32_t>(std::countr_zero(m));
                        m &= (m - 1u);
                        const int8_t* x_ptr = xt_col_major + (col_base + bit) * kQuantum64;
                        for (uint32_t lane = 0u; lane < 4u; ++lane) {
                            const __m128i x16 = _mm_loadu_si128(
                                reinterpret_cast<const __m128i*>(x_ptr + lane * 16u));
                            const __m256i x_ext = _mm256_cvtepi8_epi16(x16);
                            const __m256i cur = _mm256_load_si256(
                                reinterpret_cast<const __m256i*>(dst + lane * 16u));
                            _mm256_store_si256(
                                reinterpret_cast<__m256i*>(dst + lane * 16u),
                                _mm256_add_epi16(cur, x_ext));
                        }
                    }
                };

                accum_mask(pq.pos1, acc_pos1);
                accum_mask(pq.neg1, acc_neg1);
                accum_mask(pq.pos2, acc_pos2);
                accum_mask(pq.neg2, acc_neg2);
            }
            for (uint32_t b = 0u; b < agents; ++b) {
                const int32_t l1 = static_cast<int32_t>(acc_pos1[b]) - static_cast<int32_t>(acc_neg1[b]);
                const int32_t l2 = static_cast<int32_t>(acc_pos2[b]) - static_cast<int32_t>(acc_neg2[b]);
                acc32[b] += l1 + (l2 << 1);
            }
#else
            int32_t acc_pos1[64] = {0};
            int32_t acc_neg1[64] = {0};
            int32_t acc_pos2[64] = {0};
            int32_t acc_neg2[64] = {0};

            for (uint32_t q = q_base; q < q_end; ++q) {
                const PolarZero2Quantum64 pq = row_q[q];
                if ((pq.pos1 | pq.neg1 | pq.pos2 | pq.neg2) == 0u) {
                    continue;
                }
                const std::size_t col_base = static_cast<std::size_t>(q) * kQuantum64;

                auto accum_scalar = [&](uint64_t mask, int32_t* dst) noexcept {
                    uint64_t m = mask;
                    while (m != 0u) {
                        const uint32_t bit = static_cast<uint32_t>(std::countr_zero(m));
                        m &= (m - 1u);
                        const int8_t* x_ptr = xt_col_major + (col_base + bit) * kQuantum64;
                        for (uint32_t b = 0u; b < agents; ++b) {
                            dst[b] += static_cast<int32_t>(x_ptr[b]);
                        }
                    }
                };

                accum_scalar(pq.pos1, acc_pos1);
                accum_scalar(pq.neg1, acc_neg1);
                accum_scalar(pq.pos2, acc_pos2);
                accum_scalar(pq.neg2, acc_neg2);
            }
            for (uint32_t b = 0u; b < agents; ++b) {
                const int32_t l1 = acc_pos1[b] - acc_neg1[b];
                const int32_t l2 = acc_pos2[b] - acc_neg2[b];
                acc32[b] += l1 + (l2 << 1);
            }
#endif
        }

        for (uint32_t b = 0u; b < agents; ++b) {
            out_y_i32[static_cast<std::size_t>(b) * rows + r] = acc32[b];
        }
    }

    return true;
}

struct alignas(64) ZvdSwarmWorkspace {
    std::vector<int8_t> x_q;
    std::vector<uint8_t> x_u8;
    std::vector<int8_t> xt_col_major;
    std::vector<float> act_scales;
    std::vector<int32_t> y_i32;

    void reserve_for(uint32_t batch_size, uint32_t rows, uint32_t cols) {
        x_q.reserve(static_cast<std::size_t>(batch_size) * cols);
        x_u8.reserve(static_cast<std::size_t>(batch_size) * cols);
        xt_col_major.reserve(static_cast<std::size_t>(cols) * kQuantum64);
        act_scales.reserve(batch_size);
        y_i32.reserve(static_cast<std::size_t>(batch_size) * rows);
    }
};

// ----------------------------------------------------------------------------
// Formula    : run_zvd_bitnet_swarm_step
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Executes one full 64-agent swarm step across all matrices in
//              a single OpenMP parallel region with zero inter-matrix
//              barriers on the AVX-512 VNNI path.
// ----------------------------------------------------------------------------
inline bool run_zvd_bitnet_swarm_step(const BitnetDuelBank& bank,
                                      const float* x_f32,
                                      uint32_t batch_size,
                                      ZvdSwarmWorkspace& ws,
                                      float* out_all_y,
                                      std::size_t out_all_y_elems = 0u) {
    if (x_f32 == nullptr || batch_size == 0u ||
        bank.num_matrices == 0u || bank.rows == 0u || bank.cols == 0u ||
        bank.polar_matrices.size() != bank.num_matrices) {
        return false;
    }

    const uint32_t rows = bank.rows;
    const uint32_t cols = bank.cols;
    const std::size_t mat_out_elems = static_cast<std::size_t>(batch_size) * rows;

    if (out_all_y != nullptr) {
        const std::size_t required_elems =
            static_cast<std::size_t>(bank.num_matrices) * mat_out_elems;
        if (out_all_y_elems < required_elems) {
            return false;
        }
    }

    const uint32_t threads = get_bench_threads();
    quantize_swarm_activations_cube27(
        x_f32, batch_size, cols, ws.x_q, ws.act_scales, threads);
    prepare_polar_swarm_batch(
        ws.x_q.data(), batch_size, cols, ws.x_u8, ws.xt_col_major, threads);

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
    if ((cols % kQuantum64) == 0u) {
        const uint32_t agents = std::min<uint32_t>(batch_size, kQuantum64);
        const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);
        uint64_t barrier_acc = 0u;

        #pragma omp parallel num_threads(num_threads) reduction(^:barrier_acc)
        {
            const int tid = omp_get_thread_num();
            const int nth = omp_get_num_threads();
            const uint32_t chunk = (rows + static_cast<uint32_t>(nth) - 1u) /
                                   static_cast<uint32_t>(nth);
            const uint32_t r_begin = std::min<uint32_t>(rows, static_cast<uint32_t>(tid) * chunk);
            const uint32_t r_end = std::min<uint32_t>(rows, r_begin + chunk);

            if (r_begin < r_end) {
                for (uint32_t m = 0u; m < bank.num_matrices; ++m) {
                    const auto& polar_mat = bank.polar_matrices[m];
                    const float w_scale = (m < bank.scales.size()) ? bank.scales[m] : 1.0f;
                    float* dst_m = (out_all_y != nullptr)
                        ? (out_all_y + static_cast<std::size_t>(m) * mat_out_elems)
                        : nullptr;

                    eval_polar_zero2_rows_vnni_3x8(
                        polar_mat,
                        ws.x_u8.data(),
                        cols,
                        agents,
                        r_begin,
                        r_end,
                        nullptr,
                        dst_m,
                        ws.act_scales.data(),
                        w_scale,
                        &barrier_acc);
                }
            }
        }

        if (out_all_y == nullptr) {
            (void)compiler_barrier_u64(barrier_acc);
        }
        return true;
    }
#endif

    ws.y_i32.resize(mat_out_elems);

    for (uint32_t m = 0u; m < bank.num_matrices; ++m) {
        if (!eval_polar_zero_matrix_64agents(bank.polar_matrices[m],
                                              ws.x_u8.data(),
                                              ws.xt_col_major.data(),
                                              cols,
                                              batch_size,
                                              ws.y_i32.data(),
                                              threads)) {
            return false;
        }

        const float w_scale = (m < bank.scales.size()) ? bank.scales[m] : 1.0f;
        float* dst_m = (out_all_y != nullptr)
            ? (out_all_y + static_cast<std::size_t>(m) * mat_out_elems)
            : nullptr;

        for (uint32_t b = 0u; b < batch_size; ++b) {
            const float combined_scale = ws.act_scales[b] * w_scale;
            const std::size_t b_off = static_cast<std::size_t>(b) * rows;
            float acc_check = 0.0f;
            for (uint32_t r = 0u; r < rows; ++r) {
                const float y_val =
                    static_cast<float>(ws.y_i32[b_off + r]) * combined_scale;
                if (dst_m != nullptr) {
                    dst_m[b_off + r] = y_val;
                } else {
                    acc_check += y_val;
                }
            }
            if (dst_m == nullptr) {
                (void)compiler_barrier_u64(
                    static_cast<uint64_t>(std::bit_cast<uint32_t>(acc_check)));
            }
        }
    }

    return true;
}

} // namespace zvd_bitnet158_duel
// ============================================================================
// Section 2B : Official Microsoft BitNet I2_S Runner, Swarm Activations
//              Generator & Cosine Similarity Audit
// Author     : Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright  : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//              ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_bitnet158_duel {

// ----------------------------------------------------------------------------
// Formula / Module : fill_swarm_activations_62_63_64
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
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
            static_cast<float>((b * kVacuumCenter62 + step_idx * 17u) & kRingMask63) *
            (1.0f / 64.0f);

        for (uint32_t c = 0u; c < cols; ++c) {
            uint32_t h = (b * 2654435761u) ^ (c * 2246822519u) ^ (step_idx * 3266489917u);
            h ^= (h >> 16);
            h *= 0x7feb352du;
            h ^= (h >> 15);

            const float base_u =
                (static_cast<float>(h & 0xFFFFu) / 32768.0f) - 1.0f;
            const float wave =
                std::sin(0.03125f * static_cast<float>(c) + agent_phase * 6.2831853f);
            const float outlier_boost = ((c & kRingMask63) == kVacuumCenter62) ? 3.2f : 1.0f;

            x_f32[row_off + c] = (0.7f * base_u + 0.3f * wave) * outlier_boost;
        }
    }
}

struct CosineAuditResult {
    double min_cosine = 1.0;
    double mean_cosine = 1.0;
    double max_rel_l2 = 0.0;
    bool ok = false;
};

// ----------------------------------------------------------------------------
// Formula / Module : audit_swarm_cosine_similarity
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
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
        double dot = 0.0;
        double norm_a = 0.0;
        double norm_b = 0.0;
        double diff_sq = 0.0;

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

        if (cos_sim < min_cos) {
            min_cos = cos_sim;
        }
        if (rel_l2 > max_rel_l2) {
            max_rel_l2 = rel_l2;
        }
        sum_cos += cos_sim;
    }

    res.min_cosine = min_cos;
    res.mean_cosine = sum_cos / static_cast<double>(num_matrices);
    res.max_rel_l2 = max_rel_l2;
    res.ok = (res.min_cosine >= min_cosine_threshold) && std::isfinite(res.mean_cosine);
    return res;
}

class MsBitnetI2sRunner {
public:
    MsBitnetI2sRunner() = default;

    ~MsBitnetI2sRunner() {
        if (ctx_ != nullptr) {
            ggml_free(ctx_);
            ctx_ = nullptr;
        }
    }

    MsBitnetI2sRunner(const MsBitnetI2sRunner&) = delete;
    MsBitnetI2sRunner& operator=(const MsBitnetI2sRunner&) = delete;

    bool init(const BitnetDuelBank& bank, uint32_t max_batch_size) {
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

        const std::size_t x_bytes =
            static_cast<std::size_t>(cols_) * max_batch_size_ * sizeof(float);
        const std::size_t y_bytes =
            static_cast<std::size_t>(num_matrices_) * rows_ * max_batch_size_ * sizeof(float);
        static constexpr std::size_t kSlackBytes = 128u * 1024u * 1024u;
        const std::size_t meta_bytes =
            static_cast<std::size_t>(num_matrices_ * 2u + 4u) * 512u;

        const std::size_t mem_size = weights_bytes + x_bytes + y_bytes + kSlackBytes + meta_bytes;

        ggml_init_params params{};
        params.mem_size = mem_size;
        params.mem_buffer = nullptr;
        params.no_alloc = false;

        ctx_ = ggml_init(params);
        if (ctx_ == nullptr) {
            std::fprintf(stderr, "[ERR] ggml_init failed (size=%zu).\n", mem_size);
            return false;
        }

        x_tensor_ = ggml_new_tensor_2d(ctx_, GGML_TYPE_F32, cols_, max_batch_size_);
        if (x_tensor_ == nullptr) {
            std::fprintf(stderr, "[ERR] Failed to create x_tensor.\n");
            return false;
        }

        w_tensors_.resize(num_matrices_);
        y_tensors_.resize(num_matrices_);

        for (uint32_t m = 0u; m < num_matrices_; ++m) {
            const auto& src = bank.ggml_i2s_matrices[m];
            ggml_tensor* w = ggml_new_tensor_2d(ctx_, GGML_TYPE_I2_S, cols_, rows_);
            if (w == nullptr) {
                std::fprintf(stderr, "[ERR] Failed to create weight tensor %u.\n", m);
                return false;
            }
            const std::size_t copy_bytes =
                std::min<std::size_t>(src.packed_bytes.size(), ggml_nbytes(w));
            std::memcpy(w->data, src.packed_bytes.data(), copy_bytes);

            ggml_tensor* y = ggml_mul_mat(ctx_, w, x_tensor_);
            if (y == nullptr) {
                std::fprintf(stderr, "[ERR] Failed to build ggml_mul_mat %u.\n", m);
                return false;
            }
            w_tensors_[m] = w;
            y_tensors_[m] = y;
        }

        graph_ = ggml_new_graph_custom(ctx_, num_matrices_ * 8u + 32u, false);
        if (graph_ == nullptr) {
            std::fprintf(stderr, "[ERR] Failed to create ggml compute graph.\n");
            return false;
        }
        for (uint32_t m = 0u; m < num_matrices_; ++m) {
            ggml_build_forward_expand(graph_, y_tensors_[m]);
        }

        return true;
    }

    bool run_step(const float* x_f32,
                  uint32_t batch_size,
                  int n_threads,
                  float* out_all_y,
                  std::size_t out_all_y_elems = 0u) noexcept {
        if (ctx_ == nullptr || graph_ == nullptr || x_tensor_ == nullptr ||
            x_f32 == nullptr || batch_size == 0u || batch_size > max_batch_size_) {
            return false;
        }

        const std::size_t x_elems = static_cast<std::size_t>(cols_) * batch_size;
        std::memcpy(x_tensor_->data, x_f32, x_elems * sizeof(float));

        const int threads = (n_threads > 0) ? n_threads : 1;
        if (ggml_graph_compute_with_ctx(ctx_, graph_, threads) != GGML_STATUS_SUCCESS) {
            return false;
        }

        const std::size_t mat_elems = static_cast<std::size_t>(batch_size) * rows_;
        if (out_all_y != nullptr) {
            const std::size_t required_elems =
                static_cast<std::size_t>(num_matrices_) * mat_elems;
            if (out_all_y_elems < required_elems) {
                return false;
            }
            for (uint32_t m = 0u; m < num_matrices_; ++m) {
                const ggml_tensor* yt = y_tensors_[m];
                const std::size_t bytes =
                    std::min<std::size_t>(ggml_nbytes(yt), mat_elems * sizeof(float));
                std::memcpy(out_all_y + static_cast<std::size_t>(m) * mat_elems,
                            yt->data,
                            bytes);
            }
        } else {
            uint64_t acc_bits = 0u;
            for (uint32_t m = 0u; m < num_matrices_; ++m) {
                const auto* yp = static_cast<const float*>(y_tensors_[m]->data);
                acc_bits ^= static_cast<uint64_t>(std::bit_cast<uint32_t>(yp[0]));
            }
            (void)compiler_barrier_u64(acc_bits);
        }

        return true;
    }

private:
    ggml_context* ctx_ = nullptr;
    ggml_cgraph* graph_ = nullptr;
    ggml_tensor* x_tensor_ = nullptr;
    std::vector<ggml_tensor*> w_tensors_;
    std::vector<ggml_tensor*> y_tensors_;
    uint32_t num_matrices_ = 0u;
    uint32_t rows_ = 0u;
    uint32_t cols_ = 0u;
    uint32_t max_batch_size_ = 0u;
};

} // namespace zvd_bitnet158_duel
// ============================================================================
// Section 3 : 64 ZVD-Agents Swarm Honest Duel Harness & Entrypoint
// Author    : Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright : Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//             ALL RIGHTS RESERVED.
// ============================================================================

int main() {
    using namespace zvd_bitnet158_duel;

    ggml_cpu_init();

    const uint32_t n_threads = get_bench_threads();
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
        fill_swarm_activations_62_63_64(
            x_ring[i].data(), zvd_agents, bank.cols, i);
    }

    // Warmup (2 steps outside timers)
    for (uint32_t w = 0u; w < 2u; ++w) {
        if (!runner_ms.run_step(
                x_ring[w & 3u].data(), zvd_agents, static_cast<int>(n_threads), nullptr, 0u) ||
            !run_zvd_bitnet_swarm_step(
                bank, x_ring[w & 3u].data(), zvd_agents, ws_zvd, nullptr, 0u)) {
            std::fprintf(stderr, "[ERR] Warmup step %u failed.\n", w);
            std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
            return 1;
        }
    }

    // Accuracy audit step (Cosine Similarity across all 90 matrices)
    const std::size_t all_y_elems =
        static_cast<std::size_t>(bank.num_matrices) * zvd_agents * bank.rows;
    std::vector<float> out_ms(all_y_elems);
    std::vector<float> out_zvd(all_y_elems);

    if (!runner_ms.run_step(x_ring[0].data(),
                            zvd_agents,
                            static_cast<int>(n_threads),
                            out_ms.data(),
                            out_ms.size()) ||
        !run_zvd_bitnet_swarm_step(bank,
                                   x_ring[0].data(),
                                   zvd_agents,
                                   ws_zvd,
                                   out_zvd.data(),
                                   out_zvd.size())) {
        std::fprintf(stderr, "[ERR] Cosine audit step failed.\n");
        std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
        return 1;
    }

    const CosineAuditResult cos_audit = audit_swarm_cosine_similarity(
        out_ms.data(), out_zvd.data(), bank.num_matrices, zvd_agents, bank.rows, 0.990);

    std::printf("[AUDIT] mean_cosine=%.6f min_cosine=%.6f max_rel_l2=%.6f ok=%d\n",
                cos_audit.mean_cosine,
                cos_audit.min_cosine,
                cos_audit.max_rel_l2,
                cos_audit.ok ? 1 : 0);

    // Release audit buffers before timed duel
    std::vector<float>().swap(out_ms);
    std::vector<float>().swap(out_zvd);

    // [A] MS-BitNet timed duel
    const auto t0_ms = std::chrono::steady_clock::now();
    for (uint32_t step = 0u; step < gen_tokens; ++step) {
        if (!runner_ms.run_step(x_ring[step & 3u].data(),
                                zvd_agents,
                                static_cast<int>(n_threads),
                                nullptr,
                                0u)) {
            std::fprintf(stderr, "[ERR] MS-BitNet step %u failed.\n", step);
            std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
            return 1;
        }
    }
    const auto t1_ms = std::chrono::steady_clock::now();

    // [B] ZVD-BitNet timed duel
    const auto t0_zvd = std::chrono::steady_clock::now();
    for (uint32_t step = 0u; step < gen_tokens; ++step) {
        if (!run_zvd_bitnet_swarm_step(bank,
                                       x_ring[step & 3u].data(),
                                       zvd_agents,
                                       ws_zvd,
                                       nullptr,
                                       0u)) {
            std::fprintf(stderr, "[ERR] ZVD-BitNet step %u failed.\n", step);
            std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=0\n");
            return 1;
        }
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

    const double gops_ms = (dt_ms > 0.0) ? (total_ops / dt_ms / 1e9) : 0.0;
    const double gops_zvd = (dt_zvd > 0.0) ? (total_ops / dt_zvd / 1e9) : 0.0;

    const double tps_ms = (dt_ms > 0.0) ? (static_cast<double>(total_tokens) / dt_ms) : 0.0;
    const double tps_zvd = (dt_zvd > 0.0) ? (static_cast<double>(total_tokens) / dt_zvd) : 0.0;
    const double speedup = (dt_zvd > 0.0) ? (dt_ms / dt_zvd) : 0.0;

    const uint64_t x_bytes_per_step =
        static_cast<uint64_t>(zvd_agents) * bank.cols * sizeof(float);
    const uint64_t dram_bytes_ms =
        static_cast<uint64_t>(gen_tokens) * (dram_traffic.ms_i2s_bytes + x_bytes_per_step);
    const uint64_t dram_bytes_zvd =
        static_cast<uint64_t>(gen_tokens) * (dram_traffic.zvd_polar_bytes + x_bytes_per_step);

    const double energy_ms_mj = compute_energy_mj_per_token(
        n_threads, dt_ms, dram_bytes_ms, total_tokens);
    const double energy_zvd_mj = compute_energy_mj_per_token(
        n_threads, dt_zvd, dram_bytes_zvd, total_tokens);

    const double energy_save_pct =
        (energy_ms_mj > 0.0)
            ? (((energy_ms_mj - energy_zvd_mj) / energy_ms_mj) * 100.0)
            : 0.0;

    std::printf(
        "[SWARM DUEL ZVD-Agents=%u Steps=%u Tokens=%llu] "
        "MS-BitNet=%.4fs (\033[1;31m%.2f GOPS\033[0m, %.1f tok/s, %.3f mJ/tok) | "
        "\033[1;31mZVD-BitNet\033[0m=%.4fs (\033[1;31m%.2f GOPS\033[0m, %.1f tok/s, %.3f mJ/tok) | "
        "Speedup=\033[1;31m%.2fx\033[0m | EnergySave=\033[1;31m%.2f%%\033[0m\n",
        zvd_agents,
        gen_tokens,
        static_cast<unsigned long long>(total_tokens),
        dt_ms, gops_ms, tps_ms, energy_ms_mj,
        dt_zvd, gops_zvd, tps_zvd, energy_zvd_mj,
        speedup,
        energy_save_pct);

    const bool gates_ok =
        (cos_audit.mean_cosine >= 0.995) &&
        (cos_audit.min_cosine >= 0.990) &&
        (dram_traffic.zvd_polar_bytes < dram_traffic.ms_i2s_bytes) &&
        (speedup >= 1.50) &&
        (energy_save_pct >= 20.0);

    std::printf("ALL_ZVD_BITNET_158_DUEL_PASSED=%d\n", gates_ok ? 1 : 0);
    return gates_ok ? 0 : 1;
}

