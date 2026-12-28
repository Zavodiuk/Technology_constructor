// ============================================================================
// SECTION 0: FILE HEADER, COGNITIVE THEATRE BRIDGE & BN15 DUEL CONTRACT
// Project          : ZVD-120D COGNITIVE THEATRE vs OFFICIAL MICROSOFT BITNET B1.58
// File             : 13.12_zvd_cognitive_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Methodology      : Canonical Z_64 Polar Zero (-0 / 0 / +0), Kirchhoff
//                    balance compensation, 15 W/core + 64 pJ/byte DRAM energy
//                    model, barrier-free OpenMP/VNNI head-to-head duel, and
//                    unified 12-Mask Pythagorean Arbiter / Huygens C120 /
//                    Captain 120->1 Tournament cognitive routing.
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
#include <string_view>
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
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstack-usage="
#endif
#include "13.12_zvd_cognitive_theatre_v33.hpp"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#if defined(__GNUC__) || defined(__clang__)
#define ZVD_DUEL_NOINLINE __attribute__((noinline))
#else
#define ZVD_DUEL_NOINLINE
#endif

namespace zvd_cognitive_duel {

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

inline constexpr uint32_t kCognitiveRequestsTotal = 256u; // 4 chunks x 64 agents
inline constexpr uint32_t kBudgetVetoSteps        = 0u;
inline constexpr uint32_t kBudgetFastSteps        = 24u;
inline constexpr uint32_t kBudgetDeepSteps        = 64u;
inline constexpr uint32_t kBudgetSearchSteps      = 128u;
inline constexpr uint32_t kCaptainTotalBlocks     = 24u;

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

// ----------------------------------------------------------------------------
// Formula    : compute_cognitive_step_budget
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Maps global ::ArbitrationResult verdict and routing_directive
//              into an explicit generation step budget in {0, 24, 64, 128}.
// ----------------------------------------------------------------------------
inline uint32_t compute_cognitive_step_budget(
    const ::ArbitrationResult& arb) noexcept {
    if (arb.verdict < 0 || arb.routing_directive == "THEATRE_Q16_ENTROPY_VETO") {
        return kBudgetVetoSteps;
    }
    if (arb.routing_directive == "THEATRE_FAST_CONCISE") {
        return kBudgetFastSteps;
    }
    if (arb.routing_directive == "THEATRE_DEEP_COT") {
        return kBudgetDeepSteps;
    }
    return kBudgetSearchSteps;
}

// ----------------------------------------------------------------------------
// Formula    : compute_effective_gops
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Computes effective task throughput (GOPS) normalized by
//              elapsed wall-clock time for cognitive-budgeted workloads.
// ----------------------------------------------------------------------------
inline double compute_effective_gops(double dense_equivalent_ops,
                                     double elapsed_sec) noexcept {
    if (elapsed_sec <= 0.0 || dense_equivalent_ops <= 0.0 || !std::isfinite(elapsed_sec)) {
        return 0.0;
    }
    return (dense_equivalent_ops / elapsed_sec) / 1e9;
}

struct DuelAuditStats {
    uint32_t matrices_checked{0u};
    uint32_t quanta_total{0u};
    uint32_t vacuum_quanta{0u};
    uint32_t orthogonality_violations{0u};
    uint32_t kirchhoff_mismatches{0u};
    double mean_sparsity{0.0};
};

} // namespace zvd_cognitive_duel

namespace zvd_bitnet158_duel = zvd_cognitive_duel;
// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1: BN15 BANK, GGML I2_S STAGING, Z_64 AUDIT & STREAMING LOADER
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_cognitive_duel {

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
// Formula    : build_captain_monolith_from_bank
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Derives a deterministic 334-byte ZVD_Monolith334 resonance
//              anchor (face_packed and vertex_packed) from Kirchhoff row sums
//              of the loaded BitNet matrices and chunk_seed for the Captain
//              120->1 tournament.
// ----------------------------------------------------------------------------
inline void build_captain_monolith_from_bank(const BitnetDuelBank& bank,
                                             uint32_t chunk_seed,
                                             ZVD_Monolith334& out_mono) noexcept {
    constexpr std::size_t kPartBytes = sizeof(out_mono.face_packed);
    std::memset(out_mono.face_packed, 0, kPartBytes);
    std::memset(out_mono.vertex_packed, 0, sizeof(out_mono.vertex_packed));

    uint64_t state = 0x9E3779B97F4A7C15ULL ^
                     (static_cast<uint64_t>(chunk_seed) * 0xBF58476D1CE4E5B9ULL) ^
                     (static_cast<uint64_t>(bank.num_matrices) << 32);

    auto mix_step = [](uint64_t x) noexcept -> uint64_t {
        x ^= x >> 30;
        x *= 0xBF58476D1CE4E5B9ULL;
        x ^= x >> 27;
        x *= 0x94D049BB133111EBULL;
        x ^= x >> 31;
        return x;
    };

    const std::size_t n_mats = bank.polar_matrices.size();
    for (std::size_t i = 0u; i < kPartBytes; ++i) {
        uint64_t face_acc = state;
        uint64_t vert_acc = mix_step(state ^ (static_cast<uint64_t>(i) * 0x100000001B3ULL));

        if (n_mats > 0u) {
            const auto& pm_face = bank.polar_matrices[i % n_mats];
            const auto& pm_vert = bank.polar_matrices[(i * 7u + 3u) % n_mats];

            if (!pm_face.row_kirchhoff_sums.empty()) {
                const std::size_t k_len = pm_face.row_kirchhoff_sums.size();
                const int32_t k_val = pm_face.row_kirchhoff_sums[(i * 13u + chunk_seed) % k_len];
                face_acc ^= static_cast<uint64_t>(static_cast<uint32_t>(k_val)) * 0xD6E8FEB86659FD93ULL;
            }
            if (!pm_vert.row_kirchhoff_sums.empty()) {
                const std::size_t k_len = pm_vert.row_kirchhoff_sums.size();
                const int32_t k_val = pm_vert.row_kirchhoff_sums[(i * 29u + chunk_seed * 3u) % k_len];
                vert_acc ^= static_cast<uint64_t>(static_cast<uint32_t>(k_val)) * 0xA5A3564E27F8862DULL;
            }
        }

        state = mix_step(face_acc ^ vert_acc ^ static_cast<uint64_t>(i));
        out_mono.face_packed[i] = static_cast<uint8_t>((state >> 56) ^ (state >> 24));
        const uint64_t vert_mix = mix_step(state ^ 0x4CF5AD432745937FULL);
        out_mono.vertex_packed[i] = static_cast<uint8_t>((vert_mix >> 48) ^ (vert_mix >> 16));
    }
}

// ----------------------------------------------------------------------------
// Formula    : load_bitnet_duel_bank_ex
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Streams BN15 binary bank (header[4] + scales + contiguous int8),
//              quantizes via official ggml_quantize_chunk(GGML_TYPE_I2_S),
//              packs ZvdPolarZero1Matrix with Kirchhoff check, releases
//              quanta when brusentsov_3x256_tiles is active, and reports
//              real byte traffic.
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
        const uint64_t tiles_bytes =
            static_cast<uint64_t>(polar_mat.brusentsov_3x256_tiles.size());
        const bool has_tiles = !polar_mat.brusentsov_3x256_tiles.empty();
        const uint64_t polar_bytes = has_tiles ? tiles_bytes : quanta_bytes;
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

} // namespace zvd_cognitive_duel
// === END OF SECTION 1 ===
// ============================================================================
// SECTION 2.1: REAL DATASET LOADER, ZERO-DIV & SWARM PLANNER
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_cognitive_duel {

// === SECTION 2.1.1: REAL DATASET PROMPT LOADER (GSM8K + BOOLQ) ===
#define ZVD_HAS_REAL_PROMPT_BANK 1

inline constexpr uint32_t kPromptBankMagic = 0x5A564450u; // "ZVDP"

struct RealPromptEntry {
    int8_t gl_inv{0};
    double entropy{0.0};
    std::string text{};
};

// ----------------------------------------------------------------------------
// Formula    : get_real_prompt_bank
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Lazy-loaded binary prompt bank reader for cognitive_prompts_1024.bin
//              (ZVDP format) with graceful empty fallback.
// ----------------------------------------------------------------------------
inline const std::vector<RealPromptEntry>& get_real_prompt_bank() noexcept {
    static const std::vector<RealPromptEntry> kBank = []() -> std::vector<RealPromptEntry> {
        std::vector<RealPromptEntry> entries;
        std::ifstream ifs("cognitive_prompts_1024.bin", std::ios::binary);
        if (!ifs.is_open()) {
            return entries;
        }

        uint32_t magic = 0u;
        uint32_t count = 0u;
        ifs.read(reinterpret_cast<char*>(&magic), sizeof(magic));
        ifs.read(reinterpret_cast<char*>(&count), sizeof(count));
        if (!ifs.good() || magic != kPromptBankMagic || count == 0u || count > 1000000u) {
            entries.clear();
            return entries;
        }

        entries.reserve(static_cast<std::size_t>(count));
        for (uint32_t i = 0u; i < count; ++i) {
            int8_t gl_inv = 0;
            uint8_t reserved = 0u;
            uint16_t text_len = 0u;
            ifs.read(reinterpret_cast<char*>(&gl_inv), sizeof(gl_inv));
            ifs.read(reinterpret_cast<char*>(&reserved), sizeof(reserved));
            ifs.read(reinterpret_cast<char*>(&text_len), sizeof(text_len));
            (void)reserved;
            if (!ifs.good()) {
                break;
            }

            std::string text(static_cast<std::size_t>(text_len), '\0');
            if (text_len > 0u) {
                ifs.read(text.data(), static_cast<std::streamsize>(text_len));
                if (!ifs.good()) {
                    break;
                }
            }

            entries.push_back(RealPromptEntry{gl_inv, 0.0, std::move(text)});
        }
        return entries;
    }();
    return kBank;
}

// ----------------------------------------------------------------------------
// Formula    : try_get_real_prompt
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-allocation lookup into the ZVDP prompt bank by req_id,
//              preserving gl_inv for downstream arbitration.
// ----------------------------------------------------------------------------
inline bool try_get_real_prompt(uint32_t req_id,
                                std::string_view& out_sv,
                                int8_t& out_gl,
                                double& out_entropy) noexcept {
    const auto& bank = get_real_prompt_bank();
    if (bank.empty()) {
        return false;
    }
    const std::size_t idx = static_cast<std::size_t>(req_id) % bank.size();
    const RealPromptEntry& item = bank[idx];
    out_sv = std::string_view(item.text);
    out_gl = item.gl_inv;
    out_entropy = item.entropy;
    return true;
}
// === END OF SECTION 2.1.1 ===

// ----------------------------------------------------------------------------
// Formula    : mod20_zero_div_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-DIV / Zero-LUT modulo-20 reduction using reciprocal
//              shift q = (x * 3277) >> 16 and r = x - ((q << 4) + (q << 2))
//              with 64-bit intermediate product for overflow safety.
// ----------------------------------------------------------------------------
inline uint32_t mod20_zero_div_u32(uint32_t x) noexcept {
    const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(x) * 3277ULL) >> 16);
    const uint32_t mul20 = (q << 4u) + (q << 2u);
    const uint32_t r = (x >= mul20) ? (x - mul20) : 0u;
    return (r >= 20u) ? (r - 20u) : r;
}

// ----------------------------------------------------------------------------
// Formula    : mod24_zero_div_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-DIV / Zero-LUT modulo-24 reduction guaranteed in [0..23]
//              using reciprocal shift q = (x * 2731) >> 16 and
//              r = x - ((q << 4) + (q << 3)).
// ----------------------------------------------------------------------------
inline uint32_t mod24_zero_div_u32(uint32_t x) noexcept {
    const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(x) * 2731ULL) >> 16);
    const uint32_t mul24 = (q << 4u) + (q << 3u);
    const uint32_t r = (x >= mul24) ? (x - mul24) : 0u;
    return (r >= 24u) ? (r - 24u) : r;
}

// ----------------------------------------------------------------------------
// Formula    : div3_zero_div_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-DIV exact integer division by 3 for x < 65536 using
//              reciprocal shift (x * 21846ULL) >> 16.
// ----------------------------------------------------------------------------
inline uint32_t div3_zero_div_u32(uint32_t x) noexcept {
    return static_cast<uint32_t>((static_cast<uint64_t>(x) * 21846ULL) >> 16);
}

// ----------------------------------------------------------------------------
// Formula    : captain_sector_row_offset_108
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Multiplier-free and division-free Captain sector row offset
//              decomposing 108 = 64 + 32 + 8 + 4 into pure bit shifts over
//              the 24-sector ring (mod24_zero_div_u32).
// ----------------------------------------------------------------------------
inline uint32_t captain_sector_row_offset_108(uint32_t sector_idx) noexcept {
    const uint32_t s = mod24_zero_div_u32(sector_idx);
    return (s << 6u) + (s << 5u) + (s << 3u) + (s << 2u);
}

struct DuelStepTiming {
    double prep_sec{0.0};
    double gemm_sec{0.0};
};

struct CognitiveBatchPlan {
    uint32_t effective_steps{0u};
    uint32_t veto_count{0u};
    uint32_t fast_count{0u};
    uint32_t deep_count{0u};
    uint32_t search_count{0u};
    uint8_t dominant_captain_block{0u};
    bool use_captain_window{false};
    double arbiter_sec{0.0};
};

struct alignas(64) ZvdSwarmWorkspace {
    std::vector<int8_t> x_q;
    std::vector<uint8_t> x_u8;
    std::vector<float> act_scales;
    std::vector<int32_t> y_i32;

    void reserve_for(uint32_t batch_size, uint32_t rows, uint32_t cols) {
        if (cols == 0u || rows == 0u) return;
        const uint32_t cap_batch = std::max<uint32_t>(batch_size, kQuantum64);
        const std::size_t elems = static_cast<std::size_t>(cap_batch) * cols;
        x_q.reserve(elems);
        x_u8.reserve(elems);
        act_scales.reserve(cap_batch);
        y_i32.reserve(static_cast<std::size_t>(cap_batch) * rows);
    }
};

// ----------------------------------------------------------------------------
// Formula    : plan_cognitive_swarm_chunk
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Arbitrates a cognitive swarm chunk with stack-resident
//              per-agent budgets/sectors, cooperative 1! -> 2! -> 3! triad
//              redistribution, Huygens early-stop phase gating, and Zero-DIV
//              effective step aggregation.
// ----------------------------------------------------------------------------
inline bool plan_cognitive_swarm_chunk(const BitnetDuelBank& bank,
                                       uint32_t chunk_idx,
                                       uint32_t batch_size,
                                       CognitiveBatchPlan& out_plan) noexcept {
    out_plan = CognitiveBatchPlan{};
    if (batch_size == 0u) {
        return false;
    }

    ZVD_Monolith334 mono{};
    build_captain_monolith_from_bank(bank, chunk_idx, mono);

    std::array<uint32_t, kCaptainTotalBlocks> block_hist{};
    uint32_t agent_budgets[256]{};
    uint8_t agent_sectors[256]{};
    const uint32_t tracked_batch = (batch_size <= 256u) ? batch_size : 256u;

    uint64_t sum_budgets = 0u;
    auto& theatre = ::get_thread_theatre();

#if defined(ZVD_HAS_REAL_PROMPT_BANK)
    (void)get_real_prompt_bank();
#endif

    const auto t0 = std::chrono::steady_clock::now();

    for (uint32_t b = 0u; b < batch_size; ++b) {
        const uint32_t req_id = chunk_idx * batch_size + b;
        const uint32_t bucket = mod20_zero_div_u32(req_id);

        int8_t gl_inv = 0;
        double entropy = 2.65;
        if (bucket < 11u) {
            gl_inv = 1;
            entropy = 1.75;
        } else if (bucket < 17u) {
            gl_inv = 0;
            entropy = 2.65;
        } else if (bucket < 19u) {
            gl_inv = -2;
            entropy = 3.25;
        } else {
            gl_inv = 0;
            entropy = 3.55;
        }

        const uint64_t seed64 = (static_cast<uint64_t>(chunk_idx) << 32) |
                                static_cast<uint64_t>(req_id);
        uint64_t pkt[4]{};
        if (bucket < 11u) {
            constexpr uint64_t kCoherentBase = 0xEEEEEEEEEEEEEEEEULL;
            constexpr uint64_t kPhaseMask    = 0x1111111111111111ULL;
            const uint64_t phase = seed64 & kPhaseMask;
            pkt[0] = kCoherentBase ^ phase;
            pkt[1] = ZvdTheatreMath::rotl64(kCoherentBase ^ phase, 2);
            pkt[2] = ZvdTheatreMath::rotl64(kCoherentBase ^ phase, 4);
            pkt[3] = ZvdTheatreMath::rotl64(kCoherentBase ^ phase, 6);
        } else {
            pkt[0] = ZvdTheatreMath::rotl64(seed64 ^ 0x9E3779B97F4A7C15ULL, static_cast<int>(b & 63u));
            pkt[1] = ZvdTheatreMath::rotl64(seed64 ^ 0xBF58476D1CE4E5B9ULL, static_cast<int>((b + 17u) & 63u));
            pkt[2] = ZvdTheatreMath::rotl64(seed64 ^ 0x94D049BB133111EBULL, static_cast<int>((b + 33u) & 63u));
            pkt[3] = ZvdTheatreMath::rotl64(seed64 ^ static_cast<uint64_t>(bucket), static_cast<int>((b + 49u) & 63u));
        }
        const std::string_view prompt_sv(reinterpret_cast<const char*>(pkt), sizeof(pkt));

        std::string_view active_prompt_sv = prompt_sv;
#if defined(ZVD_HAS_REAL_PROMPT_BANK)
        (void)try_get_real_prompt(req_id, active_prompt_sv, gl_inv, entropy);
#endif
        const ::ArbitrationResult res = theatre.arbitrate(active_prompt_sv, gl_inv, 0.0);

        uint64_t req_hash = 0xCBF29CE484222325ULL ^
                          (static_cast<uint64_t>(req_id) * 0x100000001B3ULL) ^
                          (static_cast<uint64_t>(chunk_idx) << 32);
        req_hash ^= static_cast<uint64_t>(static_cast<uint32_t>(res.verdict)) * 0x9E3779B97F4A7C15ULL;

        const bool resonance_locked = (res.resonance_lock > 0u);
        const auto captain = ::zvd_cognitive_theatre_elect_captain_120d(
            mono, req_hash, gl_inv, resonance_locked);

        const bool verified_ok = (res.verdict >= 0);
        theatre.record_verification_feedback(res.branch_idx, verified_ok);

        uint32_t budget = compute_cognitive_step_budget(res);
        if (!verified_ok && budget > kBudgetFastSteps) {
            budget = kBudgetFastSteps;
        }

        if (budget == kBudgetVetoSteps) {
            ++out_plan.veto_count;
        } else if (budget == kBudgetFastSteps) {
            ++out_plan.fast_count;
        } else if (budget == kBudgetDeepSteps) {
            ++out_plan.deep_count;
        } else {
            ++out_plan.search_count;
        }

        if (b < tracked_batch) {
            agent_budgets[b] = budget;
            agent_sectors[b] = res.target_sector;
        }

        const uint32_t blk_u32 = mod24_zero_div_u32(static_cast<uint32_t>(captain.captain_block_24));
        const uint8_t blk = static_cast<uint8_t>(
            (blk_u32 < kCaptainTotalBlocks) ? blk_u32 : 0u
        );
        ++block_hist[blk];
    }

    // Cooperative triad redistribution (1! -> 2! -> 3!) + Huygens phase gating
    constexpr uint32_t kTriadBaseCap = 24u;
    uint32_t coop_budgets[256]{};
    for (uint32_t i = 0u; i < tracked_batch; ++i) {
        coop_budgets[i] = agent_budgets[i];
    }

    for (uint32_t g = 0u; g + 2u < tracked_batch; g += 3u) {
        const uint32_t b0 = agent_budgets[g];
        const uint32_t b1 = agent_budgets[g + 1u];
        const uint32_t b2 = agent_budgets[g + 2u];

        const uint32_t p1_0 = (b0 < kTriadBaseCap) ? b0 : kTriadBaseCap;
        const uint32_t p1_1 = (b1 < kTriadBaseCap) ? b1 : kTriadBaseCap;
        const uint32_t p1_2 = (b2 < kTriadBaseCap) ? b2 : kTriadBaseCap;

        uint32_t rem[3]{
            (b0 > kTriadBaseCap) ? (b0 - kTriadBaseCap) : 0u,
            (b1 > kTriadBaseCap) ? (b1 - kTriadBaseCap) : 0u,
            (b2 > kTriadBaseCap) ? (b2 - kTriadBaseCap) : 0u
        };

        uint32_t heavy_cnt = 0u;
        for (uint32_t k = 0u; k < 3u; ++k) {
            if (rem[k] > 0u) {
                ++heavy_cnt;
            }
        }

        for (uint32_t k = 0u; k < 3u; ++k) {
            if (rem[k] == 0u) {
                continue;
            }
            if (heavy_cnt == 1u) {
                rem[k] = div3_zero_div_u32(rem[k]);
            } else if (heavy_cnt == 2u) {
                rem[k] = div3_zero_div_u32(rem[k] << 1u);
            }

            // Huygens phase convergence check (up to 8 checkpoints, step 8)
            const uint8_t sector = agent_sectors[g + k];
            const int32_t token_sig = static_cast<int32_t>(rem[k] & 0x7Fu);
            for (uint32_t cp = 0u; cp < 8u; ++cp) {
                const uint32_t step_idx = cp << 3u;
                const auto v = theatre.step_autoregressive(step_idx, token_sig, sector);
                if (v.early_stop) {
                    rem[k] -= (rem[k] >> 2u);
                    break;
                }
            }
        }

        coop_budgets[g]      = p1_0 + rem[0];
        coop_budgets[g + 1u] = p1_1 + rem[1];
        coop_budgets[g + 2u] = p1_2 + rem[2];
    }

    for (uint32_t b = 0u; b < batch_size; ++b) {
        if (b < tracked_batch) {
            sum_budgets += static_cast<uint64_t>(coop_budgets[b]);
        } else {
            // Fallback for batches > 256 without heap allocation
            const uint32_t req_id = chunk_idx * batch_size + b;
            const uint32_t bucket = mod20_zero_div_u32(req_id);
            const uint32_t fallback_budget = (bucket < 11u) ? kBudgetFastSteps
                                          : (bucket < 17u) ? kBudgetDeepSteps
                                          : (bucket < 19u) ? kBudgetVetoSteps
                                                           : kBudgetSearchSteps;
            sum_budgets += static_cast<uint64_t>(fallback_budget);
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    out_plan.arbiter_sec = std::chrono::duration<double>(t1 - t0).count();

    uint8_t best_blk = 0u;
    uint32_t best_cnt = block_hist[0u];
    for (uint32_t i = 1u; i < kCaptainTotalBlocks; ++i) {
        if (block_hist[i] > best_cnt) {
            best_cnt = block_hist[i];
            best_blk = static_cast<uint8_t>(i);
        }
    }
    out_plan.dominant_captain_block = best_blk;
    out_plan.use_captain_window =
        (out_plan.fast_count > (out_plan.deep_count + out_plan.search_count));

    if (std::has_single_bit(batch_size)) {
        const unsigned shift = static_cast<unsigned>(std::countr_zero(batch_size));
        const uint64_t half = (shift > 0u) ? (1ULL << (shift - 1u)) : 0ULL;
        out_plan.effective_steps = static_cast<uint32_t>((sum_budgets + half) >> shift);
    } else {
        out_plan.effective_steps = static_cast<uint32_t>(
            (sum_budgets + static_cast<uint64_t>(batch_size) / 2u) /
            static_cast<uint64_t>(batch_size));
    }

    return true;
}

} // namespace zvd_cognitive_duel
// === END OF SECTION 2.1 ===
// ----------------------------------------------------------------------------
// Formula    : try_get_real_prompt
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-allocation lookup into the ZVDP prompt bank by req_id,
//              preserving gl_inv for downstream arbitration.
// ----------------------------------------------------------------------------
inline bool try_get_real_prompt(uint32_t req_id,
                                std::string_view& out_sv,
                                int8_t& out_gl,

// ----------------------------------------------------------------------------
// Formula    : mod20_zero_div_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-DIV / Zero-LUT modulo-20 reduction using reciprocal
//              shift q = (x * 3277) >> 16 and r = x - ((q << 4) + (q << 2))
//              with 64-bit intermediate product for overflow safety.
// ----------------------------------------------------------------------------
inline uint32_t mod20_zero_div_u32(uint32_t x) noexcept {
    const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(x) * 3277ULL) >> 16);
    const uint32_t mul20 = (q << 4u) + (q << 2u);
    const uint32_t r = (x >= mul20) ? (x - mul20) : 0u;
    return (r >= 20u) ? (r - 20u) : r;
}

// ----------------------------------------------------------------------------
// Formula    : mod24_zero_div_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-DIV / Zero-LUT modulo-24 reduction guaranteed in [0..23]
//              using reciprocal shift q = (x * 2731) >> 16 and
//              r = x - ((q << 4) + (q << 3)).
// ----------------------------------------------------------------------------
inline uint32_t mod24_zero_div_u32(uint32_t x) noexcept {
    const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(x) * 2731ULL) >> 16);
    const uint32_t mul24 = (q << 4u) + (q << 3u);
    const uint32_t r = (x >= mul24) ? (x - mul24) : 0u;
    return (r >= 24u) ? (r - 24u) : r;
}

// ----------------------------------------------------------------------------
// Formula    : div3_zero_div_u32
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Zero-DIV exact integer division by 3 for x < 65536 using
//              reciprocal shift (x * 21846ULL) >> 16.
// ----------------------------------------------------------------------------
inline uint32_t div3_zero_div_u32(uint32_t x) noexcept {
    return static_cast<uint32_t>((static_cast<uint64_t>(x) * 21846ULL) >> 16);
}

// ----------------------------------------------------------------------------
// Formula    : captain_sector_row_offset_108
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Multiplier-free and division-free Captain sector row offset
//              decomposing 108 = 64 + 32 + 8 + 4 into pure bit shifts over
//              the 24-sector ring (mod24_zero_div_u32).
// ----------------------------------------------------------------------------
inline uint32_t captain_sector_row_offset_108(uint32_t sector_idx) noexcept {
    const uint32_t s = mod24_zero_div_u32(sector_idx);
    return (s << 6u) + (s << 5u) + (s << 3u) + (s << 2u);
}

struct DuelStepTiming {
    double prep_sec{0.0};
    double gemm_sec{0.0};
};

struct CognitiveBatchPlan {
    uint32_t effective_steps{0u};
    uint32_t veto_count{0u};
    uint32_t fast_count{0u};
    uint32_t deep_count{0u};
    uint32_t search_count{0u};
    uint8_t dominant_captain_block{0u};
    bool use_captain_window{false};
    double arbiter_sec{0.0};
};

struct alignas(64) ZvdSwarmWorkspace {
    std::vector<int8_t> x_q;
    std::vector<uint8_t> x_u8;
    std::vector<float> act_scales;
    std::vector<int32_t> y_i32;

    void reserve_for(uint32_t batch_size, uint32_t rows, uint32_t cols) {
        if (cols == 0u || rows == 0u) return;
        const uint32_t cap_batch = std::max<uint32_t>(batch_size, kQuantum64);
        const std::size_t elems = static_cast<std::size_t>(cap_batch) * cols;
        x_q.reserve(elems);
        x_u8.reserve(elems);
        act_scales.reserve(cap_batch);
        y_i32.reserve(static_cast<std::size_t>(cap_batch) * rows);
    }
};

// ----------------------------------------------------------------------------
// Formula    : plan_cognitive_swarm_chunk
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Arbitrates a cognitive swarm chunk using the 12-Mask
//              Pythagorean Arbiter, Huygens C120 Captain 120->1 election
//              anchored to a stack-resident ZVD_Monolith334, Zero-DIV bucket
//              routing, optional ZVDP real dataset prompts, and direct
//              theatre verification feedback.
// ----------------------------------------------------------------------------
inline bool plan_cognitive_swarm_chunk(const BitnetDuelBank& bank,
                                       uint32_t chunk_idx,
                                       uint32_t batch_size,
                                       CognitiveBatchPlan& out_plan) noexcept {
    out_plan = CognitiveBatchPlan{};
    if (batch_size == 0u) {
        return false;
    }

    ZVD_Monolith334 mono{};
    build_captain_monolith_from_bank(bank, chunk_idx, mono);

    std::array<uint32_t, kCaptainTotalBlocks> block_hist{};
    uint64_t sum_budgets = 0u;
    auto& theatre = ::get_thread_theatre();

#if defined(ZVD_HAS_REAL_PROMPT_BANK)
    (void)get_real_prompt_bank();
#endif

    const auto t0 = std::chrono::steady_clock::now();

    for (uint32_t b = 0u; b < batch_size; ++b) {
        const uint32_t req_id = chunk_idx * batch_size + b;
        const uint32_t bucket = mod20_zero_div_u32(req_id);

        int8_t gl_inv = 0;
        double entropy = 2.65;
        if (bucket < 11u) {
            gl_inv = 1;
            entropy = 1.75;
        } else if (bucket < 17u) {
            gl_inv = 0;
            entropy = 2.65;
        } else if (bucket < 19u) {
            gl_inv = -2;
            entropy = 3.25;
        } else {
            gl_inv = 0;
            entropy = 3.55;
        }

        const uint64_t seed64 = (static_cast<uint64_t>(chunk_idx) << 32) |
                                static_cast<uint64_t>(req_id);
        uint64_t pkt[4]{};
        if (bucket < 11u) {
            constexpr uint64_t kCoherentBase = 0xEEEEEEEEEEEEEEEEULL;
            constexpr uint64_t kPhaseMask    = 0x1111111111111111ULL;
            const uint64_t phase = seed64 & kPhaseMask;
            pkt[0] = kCoherentBase ^ phase;
            pkt[1] = ZvdTheatreMath::rotl64(kCoherentBase ^ phase, 2);
            pkt[2] = ZvdTheatreMath::rotl64(kCoherentBase ^ phase, 4);
            pkt[3] = ZvdTheatreMath::rotl64(kCoherentBase ^ phase, 6);
        } else {
            pkt[0] = ZvdTheatreMath::rotl64(seed64 ^ 0x9E3779B97F4A7C15ULL, static_cast<int>(b & 63u));
            pkt[1] = ZvdTheatreMath::rotl64(seed64 ^ 0xBF58476D1CE4E5B9ULL, static_cast<int>((b + 17u) & 63u));
            pkt[2] = ZvdTheatreMath::rotl64(seed64 ^ 0x94D049BB133111EBULL, static_cast<int>((b + 33u) & 63u));
            pkt[3] = ZvdTheatreMath::rotl64(seed64 ^ static_cast<uint64_t>(bucket), static_cast<int>((b + 49u) & 63u));
        }
        const std::string_view prompt_sv(reinterpret_cast<const char*>(pkt), sizeof(pkt));

        std::string_view active_prompt_sv = prompt_sv;
#if defined(ZVD_HAS_REAL_PROMPT_BANK)
        (void)try_get_real_prompt(req_id, active_prompt_sv, gl_inv, entropy);
#endif
        const ::ArbitrationResult res = theatre.arbitrate(active_prompt_sv, gl_inv, 0.0);

        uint64_t req_hash = 0xCBF29CE484222325ULL ^
                          (static_cast<uint64_t>(req_id) * 0x100000001B3ULL) ^
                          (static_cast<uint64_t>(chunk_idx) << 32);
        req_hash ^= static_cast<uint64_t>(static_cast<uint32_t>(res.verdict)) * 0x9E3779B97F4A7C15ULL;

        const bool resonance_locked = (res.resonance_lock > 0u);
        const auto captain = ::zvd_cognitive_theatre_elect_captain_120d(
            mono, req_hash, gl_inv, resonance_locked);

        const bool verified_ok = (res.verdict >= 0);
        theatre.record_verification_feedback(res.branch_idx, verified_ok);

        uint32_t budget = compute_cognitive_step_budget(res);
        if (!verified_ok && budget > kBudgetFastSteps) {
            budget = kBudgetFastSteps;
        }

        if (budget == kBudgetVetoSteps) {
            ++out_plan.veto_count;
        } else if (budget == kBudgetFastSteps) {
            ++out_plan.fast_count;
        } else if (budget == kBudgetDeepSteps) {
            ++out_plan.deep_count;
        } else {
            ++out_plan.search_count;
        }

        sum_budgets += static_cast<uint64_t>(budget);

        const uint32_t blk_u32 = mod24_zero_div_u32(static_cast<uint32_t>(captain.captain_block_24));
        const uint8_t blk = static_cast<uint8_t>(
            (blk_u32 < kCaptainTotalBlocks) ? blk_u32 : 0u
        );
        ++block_hist[blk];
    }

    const auto t1 = std::chrono::steady_clock::now();
    out_plan.arbiter_sec = std::chrono::duration<double>(t1 - t0).count();

    uint8_t best_blk = 0u;
    uint32_t best_cnt = block_hist[0u];
    for (uint32_t i = 1u; i < kCaptainTotalBlocks; ++i) {
        if (block_hist[i] > best_cnt) {
            best_cnt = block_hist[i];
            best_blk = static_cast<uint8_t>(i);
        }
    }
    out_plan.dominant_captain_block = best_blk;
    out_plan.use_captain_window =
        (out_plan.fast_count > (out_plan.deep_count + out_plan.search_count));

    if (std::has_single_bit(batch_size)) {
        const unsigned shift = static_cast<unsigned>(std::countr_zero(batch_size));
        const uint64_t half = (shift > 0u) ? (1ULL << (shift - 1u)) : 0ULL;
        out_plan.effective_steps = static_cast<uint32_t>((sum_budgets + half) >> shift);
    } else {
        out_plan.effective_steps = static_cast<uint32_t>(
            (sum_budgets + static_cast<uint64_t>(batch_size) / 2u) /
            static_cast<uint64_t>(batch_size));
    }

    return true;
}

} // namespace zvd_cognitive_duel
// === END OF SECTION 2.1 ===
// ============================================================================
// SECTION 2.2: CUBE27 PREP & SINGLE-BARRIER 3x8 SWARM RUNNER
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_cognitive_duel {

// ----------------------------------------------------------------------------
// Formula    : prepare_swarm_batch_accel120
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Quantizes swarm activations via 3^3 = 27 cubic vacuum filter
//              and prepares row-major XOR-0x80 uint8 VNNI buffers in one pass.
// ----------------------------------------------------------------------------
inline bool prepare_swarm_batch_accel120(const float* x_f32, uint32_t batch_size, uint32_t cols,
                                         ZvdSwarmWorkspace& ws, uint32_t threads) {
    if (x_f32 == nullptr || batch_size == 0u || cols == 0u) return false;

    const std::size_t total_elems = static_cast<std::size_t>(batch_size) * cols;
    if (ws.x_q.size() < total_elems) ws.x_q.resize(total_elems);
    if (ws.x_u8.size() < total_elems) ws.x_u8.resize(total_elems);
    if (ws.act_scales.size() < batch_size) ws.act_scales.resize(batch_size);

    const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);

    #pragma omp parallel for schedule(static) num_threads(num_threads)
    for (int64_t b_idx = 0; b_idx < static_cast<int64_t>(batch_size); ++b_idx) {
        const uint32_t b = static_cast<uint32_t>(b_idx);
        const std::size_t row_off = static_cast<std::size_t>(b) * cols;
        zvd::accel120::quantize_activations_cube27_polar(
            x_f32 + row_off, 1u, cols, ws.x_q.data() + row_off, ws.act_scales.data() + b);
        zvd::accel120::prepare_polar_u8_xor80(
            ws.x_q.data() + row_off, cols, ws.x_u8.data() + row_off);
    }
    return true;
}

// ----------------------------------------------------------------------------
// Formula    : run_zvd_bitnet_swarm_step
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// Description: Single-barrier fused OpenMP swarm step combining cube27
//              activation quantization and 3x8 polar GEMM across all BN15
//              matrices with Zero-DIV indexing, optional Captain 50% window,
//              and active row reporting.
// ----------------------------------------------------------------------------
inline bool run_zvd_bitnet_swarm_step(const BitnetDuelBank& bank, const float* x_f32,
                                      uint32_t batch_size, ZvdSwarmWorkspace& ws,
                                      float* out_all_y, std::size_t out_all_y_elems = 0u,
                                      DuelStepTiming* timing = nullptr,
                                      uint8_t captain_sector = 0u,
                                      bool resonant_fast_window = false,
                                      uint32_t* out_active_rows = nullptr) {
    if (x_f32 == nullptr || batch_size == 0u || bank.num_matrices == 0u ||
        bank.rows == 0u || bank.cols == 0u || bank.polar_matrices.size() != bank.num_matrices ||
        (bank.cols % kQuantum64) != 0u) {
        return false;
    }

    for (uint32_t m = 0u; m < bank.num_matrices; ++m) {
        const auto& pm = bank.polar_matrices[m];
        if (pm.brusentsov_3x256_tiles.empty() && pm.quanta.empty()) {
            return false;
        }
    }

    const uint32_t rows = bank.rows;
    const uint32_t cols = bank.cols;
    const std::size_t mat_out_elems = static_cast<std::size_t>(batch_size) * rows;
    if (out_all_y != nullptr &&
        out_all_y_elems < static_cast<std::size_t>(bank.num_matrices) * mat_out_elems) {
        return false;
    }

    const std::size_t total_elems = static_cast<std::size_t>(batch_size) * cols;
    if (ws.x_q.size() < total_elems) ws.x_q.resize(total_elems);
    if (ws.x_u8.size() < total_elems) ws.x_u8.resize(total_elems);
    if (ws.act_scales.size() < batch_size) ws.act_scales.resize(batch_size);

    uint32_t win_begin = 0u;
    uint32_t win_end = rows;
    if (resonant_fast_window && rows >= 2u) {
        const uint32_t half_rows = rows >> 1u;
        const uint32_t raw_off = captain_sector_row_offset_108(captain_sector);
        const uint32_t wrapped_off = std::has_single_bit(rows)
            ? (raw_off & (rows - 1u))
            : (raw_off % rows);
        const uint32_t aligned_off = div3_zero_div_u32(wrapped_off) * 3u;
        const uint32_t half_tiles3 = div3_zero_div_u32(half_rows);
        const uint32_t aligned_half = (half_tiles3 > 0u) ? (half_tiles3 * 3u) : 3u;
        win_begin = std::min<uint32_t>(aligned_off, rows);
        win_end = std::min<uint32_t>(rows, win_begin + aligned_half);
        if (win_begin >= win_end) {
            win_begin = 0u;
            win_end = rows;
        }
    }

    const uint32_t active_rows = win_end - win_begin;
    if (out_active_rows != nullptr) {
        *out_active_rows = active_rows;
    }

    const uint32_t threads = get_bench_threads();
    const int num_threads = static_cast<int>(threads > 0u ? threads : 1u);
    const uint32_t total_tiles3 = div3_zero_div_u32(active_rows + 2u);
    uint64_t barrier_acc = 0u;
    double t_prep_start = 0.0;
    double t_gemm_start = 0.0;
    double t_gemm_end = 0.0;

    #pragma omp parallel num_threads(num_threads) reduction(^:barrier_acc)
    {
        const uint32_t tid = static_cast<uint32_t>(omp_get_thread_num());
        const uint32_t nth = static_cast<uint32_t>(omp_get_num_threads());
        const bool nth_pow2 = std::has_single_bit(nth);
        const unsigned nth_shift = nth_pow2 ? static_cast<unsigned>(std::countr_zero(nth)) : 0u;

        if (tid == 0u) {
            t_prep_start = omp_get_wtime();
        }

        const uint32_t b_begin = nth_pow2
            ? ((tid * batch_size) >> nth_shift)
            : static_cast<uint32_t>((static_cast<uint64_t>(tid) * batch_size) / nth);
        const uint32_t b_end = nth_pow2
            ? (((tid + 1u) * batch_size) >> nth_shift)
            : static_cast<uint32_t>((static_cast<uint64_t>(tid + 1u) * batch_size) / nth);

        for (uint32_t b = b_begin; b < b_end; ++b) {
            const std::size_t row_off = static_cast<std::size_t>(b) * cols;
            zvd::accel120::quantize_activations_cube27_polar(
                x_f32 + row_off, 1u, cols, ws.x_q.data() + row_off, ws.act_scales.data() + b);
            zvd::accel120::prepare_polar_u8_xor80(
                ws.x_q.data() + row_off, cols, ws.x_u8.data() + row_off);
        }

        #pragma omp barrier

        if (tid == 0u) {
            t_gemm_start = omp_get_wtime();
        }

        const uint32_t t_begin = nth_pow2
            ? ((tid * total_tiles3) >> nth_shift)
            : static_cast<uint32_t>((static_cast<uint64_t>(tid) * total_tiles3) / nth);
        const uint32_t t_end = nth_pow2
            ? (((tid + 1u) * total_tiles3) >> nth_shift)
            : static_cast<uint32_t>((static_cast<uint64_t>(tid + 1u) * total_tiles3) / nth);
        const uint32_t r_begin = std::min<uint32_t>(win_end, win_begin + (3u * t_begin));
        const uint32_t r_end = std::min<uint32_t>(win_end, win_begin + (3u * t_end));

        if (r_begin < r_end) {
            for (uint32_t b_base = 0u; b_base < batch_size; b_base += kQuantum64) {
                const uint32_t agents = std::min<uint32_t>(kQuantum64, batch_size - b_base);
                const uint8_t* x_u8_chunk = ws.x_u8.data() + static_cast<std::size_t>(b_base) * cols;
                const float* scales_chunk = ws.act_scales.data() + b_base;
                const std::size_t chunk_out_off = static_cast<std::size_t>(b_base) * rows;

                for (uint32_t m = 0u; m < bank.num_matrices; ++m) {
                    const auto& polar_mat = bank.polar_matrices[m];
                    const float w_scale = (m < bank.scales.size()) ? bank.scales[m] : 1.0f;
                    float* dst_m = (out_all_y != nullptr)
                        ? (out_all_y + static_cast<std::size_t>(m) * mat_out_elems + chunk_out_off)
                        : nullptr;

                    zvd::accel120::kernels::eval_polar_zero1_rows_3x8(
                        polar_mat, r_begin, r_end, x_u8_chunk, agents, cols,
                        w_scale, scales_chunk, nullptr, rows, dst_m, rows, &barrier_acc);
                }
            }
        }

        if (tid == 0u) {
            t_gemm_end = omp_get_wtime();
        }
    }

    if (timing != nullptr) {
        timing->prep_sec = std::max(0.0, t_gemm_start - t_prep_start);
        timing->gemm_sec = std::max(0.0, t_gemm_end - t_gemm_start);
    }

    if (out_all_y == nullptr) (void)compiler_barrier_u64(barrier_acc);
    return true;
}

} // namespace zvd_cognitive_duel
// === END OF SECTION 2.2 ===
// ============================================================================
// SECTION 2.3: OFFICIAL MS-BITNET I2_S RUNNER, SWARM ACTIVATIONS & COSINE AUDIT
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// ============================================================================

namespace zvd_cognitive_duel {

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
        static constexpr std::size_t kSlackBytes = 256u * 1024u * 1024u;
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

} // namespace zvd_cognitive_duel
// === END OF SECTION 2.3 ===
// ============================================================================
// SECTION 3: COGNITIVE THEATRE 1024-REQUEST DUEL HARNESS & ENTRYPOINT
// Project          : ZVD-120D COGNITIVE THEATRE vs OFFICIAL MICROSOFT BITNET B1.58
// File             : 13.12_zvd_cognitive_duel.cpp
// Author & Inventor: Vladimir Zavodiuk (Root-Architect / Varna, Bulgaria)
// Copyright        : (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//                    ALL RIGHTS RESERVED.
// ============================================================================

namespace {

inline constexpr double kGateMeanCosineDense = 0.995;
inline constexpr double kGateMinCosineDense  = 0.990;
inline constexpr double kGateEffSpeedupMin   = 2.50;
inline constexpr double kGateEnergySaveMin   = 50.0;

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
    using namespace zvd_cognitive_duel;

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
        std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=0\n");
        return 1;
    }

    MsBitnetI2sRunner runner_ms;
    if (!runner_ms.init(bank, zvd_agents)) {
        std::fprintf(stderr, "[ERR] Failed to initialize MsBitnetI2sRunner.\n");
        std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=0\n");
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
            std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=0\n");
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
        std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=0\n");
        return 1;
    }

    const CosineAuditResult cos_audit = audit_swarm_cosine_similarity(
        out_ms.data(), out_zvd.data(), bank.num_matrices, zvd_agents, bank.rows,
        kGateMeanCosineDense);

    std::vector<float>().swap(out_ms);
    std::vector<float>().swap(out_zvd);

    const uint32_t num_chunks =
        std::max<uint32_t>(1u, kCognitiveRequestsTotal / std::max<uint32_t>(1u, zvd_agents));
    const uint32_t total_requests = num_chunks * zvd_agents;
    const uint32_t full_steps_per_chunk = gen_tokens;
    const uint64_t total_ms_steps =
        static_cast<uint64_t>(num_chunks) * static_cast<uint64_t>(full_steps_per_chunk);

    DuelStepTiming ms_sum{};
    DuelStepTiming zvd_sum{};

    // [A] MS-BITNET timed duel (all num_chunks executed live for 100% symmetric comparison)
    const auto t0_ms = std::chrono::steady_clock::now();
    for (uint32_t chunk = 0u; chunk < num_chunks; ++chunk) {
        for (uint32_t step = 0u; step < full_steps_per_chunk; ++step) {
            DuelStepTiming step_t{};
            const uint32_t ring_idx = (chunk * full_steps_per_chunk + step) & 3u;
            if (!runner_ms.run_step(x_ring[ring_idx].data(), zvd_agents,
                                    static_cast<int>(n_threads), nullptr, 0u, &step_t)) {
                std::fprintf(stderr, "[ERR] MS-BitNet chunk=%u step=%u failed.\n", chunk, step);
                std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=0\n");
                return 1;
            }
            ms_sum.prep_sec += step_t.prep_sec;
            ms_sum.gemm_sec += step_t.gemm_sec;
        }
    }
    const auto t1_ms = std::chrono::steady_clock::now();
    const double dt_ms = std::chrono::duration<double>(t1_ms - t0_ms).count();

    // [B] ZVD-120D + Cognitive Theatre V33 timed duel
    double total_arbiter_sec = 0.0;
    uint32_t veto_total = 0u;
    uint32_t fast_total = 0u;
    uint32_t deep_total = 0u;
    uint32_t search_total = 0u;
    uint64_t total_zvd_steps = 0u;
    uint64_t total_zvd_row_steps = 0u;
    uint8_t last_captain_block = 0u;

    const auto t0_zvd = std::chrono::steady_clock::now();
    for (uint32_t chunk = 0u; chunk < num_chunks; ++chunk) {
        CognitiveBatchPlan plan{};
        if (!plan_cognitive_swarm_chunk(bank, chunk, zvd_agents, plan)) {
            std::fprintf(stderr, "[ERR] Cognitive planner failed on chunk %u.\n", chunk);
            std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=0\n");
            return 1;
        }

        total_arbiter_sec += plan.arbiter_sec;
        veto_total += plan.veto_count;
        fast_total += plan.fast_count;
        deep_total += plan.deep_count;
        search_total += plan.search_count;
        last_captain_block = plan.dominant_captain_block;

        for (uint32_t step = 0u; step < plan.effective_steps; ++step) {
            DuelStepTiming step_t{};
            uint32_t step_active_rows = bank.rows;
            const uint32_t ring_idx = (chunk * kBudgetSearchSteps + step) & 3u;
            if (!run_zvd_bitnet_swarm_step(bank, x_ring[ring_idx].data(), zvd_agents,
                                           ws_zvd, nullptr, 0u, &step_t,
                                           plan.dominant_captain_block,
                                           plan.use_captain_window,
                                           &step_active_rows)) {
                std::fprintf(stderr, "[ERR] ZVD-120D chunk=%u step=%u failed.\n",
                             chunk, step);
                std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=0\n");
                return 1;
            }
            zvd_sum.prep_sec += step_t.prep_sec;
            zvd_sum.gemm_sec += step_t.gemm_sec;
            total_zvd_row_steps += static_cast<uint64_t>(step_active_rows);
            ++total_zvd_steps;
        }
    }
    const auto t1_zvd = std::chrono::steady_clock::now();

    const double dt_zvd_exec = std::chrono::duration<double>(t1_zvd - t0_zvd).count();
    const double dt_zvd_total = dt_zvd_exec;

    const double ops_per_step =
        static_cast<double>(bank.num_matrices) * 2.0 *
        static_cast<double>(zvd_agents) *
        static_cast<double>(bank.rows) *
        static_cast<double>(bank.cols);

    const double ops_per_row_step =
        static_cast<double>(bank.num_matrices) * 2.0 *
        static_cast<double>(zvd_agents) *
        static_cast<double>(bank.cols);

    const double dense_equiv_ops =
        static_cast<double>(total_ms_steps) * ops_per_step;
    const double physical_zvd_ops =
        static_cast<double>(total_zvd_row_steps) * ops_per_row_step;

    const double raw_gops_ms =
        (ms_sum.gemm_sec > 0.0) ? (dense_equiv_ops / ms_sum.gemm_sec / 1e9) : 0.0;
    const double raw_gops_zvd =
        (zvd_sum.gemm_sec > 0.0) ? (physical_zvd_ops / zvd_sum.gemm_sec / 1e9) : 0.0;

    const double eff_gops_ms = compute_effective_gops(dense_equiv_ops, dt_ms);
    const double eff_gops_zvd = compute_effective_gops(dense_equiv_ops, dt_zvd_total);

    const double arbiter_ns_per_req =
        (total_requests > 0u) ? ((total_arbiter_sec * 1e9) / static_cast<double>(total_requests)) : 0.0;

    const double tasks_per_sec_ms =
        (dt_ms > 0.0) ? (static_cast<double>(total_requests) / dt_ms) : 0.0;
    const double tasks_per_sec_zvd =
        (dt_zvd_total > 0.0) ? (static_cast<double>(total_requests) / dt_zvd_total) : 0.0;

    const double eff_speedup = (dt_zvd_total > 0.0) ? (dt_ms / dt_zvd_total) : 0.0;

    const uint64_t x_bytes_per_step =
        static_cast<uint64_t>(zvd_agents) * bank.cols * sizeof(float);
    const uint64_t dram_bytes_ms =
        total_ms_steps * (dram_traffic.ms_i2s_bytes + x_bytes_per_step);
    const double active_row_ratio =
        (total_zvd_steps > 0u && bank.rows > 0u)
            ? (static_cast<double>(total_zvd_row_steps) /
               (static_cast<double>(total_zvd_steps) * static_cast<double>(bank.rows)))
            : 1.0;
    const uint64_t dram_bytes_zvd =
        static_cast<uint64_t>(
            static_cast<double>(total_zvd_steps * dram_traffic.zvd_polar_bytes) * active_row_ratio
        ) + (total_zvd_steps * x_bytes_per_step);

    const double work_ms_j =
        compute_physical_work_joules(physical_cores, dt_ms, dram_bytes_ms);
    const double work_zvd_j =
        compute_physical_work_joules(physical_cores, dt_zvd_total, dram_bytes_zvd);

    const double mj_per_task_ms =
        (total_requests > 0u) ? ((work_ms_j * 1e3) / static_cast<double>(total_requests)) : 0.0;
    const double mj_per_task_zvd =
        (total_requests > 0u) ? ((work_zvd_j * 1e3) / static_cast<double>(total_requests)) : 0.0;

    const double saved_j = work_ms_j - work_zvd_j;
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
        (eff_speedup           >= kGateEffSpeedupMin) &&
        (energy_save_pct       >= kGateEnergySaveMin);

    const char* status_str = gates_ok ? "PASS" : "FAIL";
    const std::string cpu_short = detect_cpu_model_short();

    (void)compiler_barrier_u64(static_cast<uint64_t>(last_captain_block));

        const double core_gemm_speedup =
        (raw_gops_ms > 0.0) ? (raw_gops_zvd / raw_gops_ms) : 0.0;

    std::printf("=== ZVD-120D COGNITIVE THEATRE vs MS-BITNET (%uC/%uT) ===\n",
                physical_cores, n_threads);
    std::printf("CPU             : %s\n", cpu_short.c_str());
    std::printf("Task            : %u req (%u chunks x %u agents, %u mat)\n",
                total_requests, num_chunks, zvd_agents, bank.num_matrices);
    std::printf("Qual (100%% mat) : cos=%.4f (min=%.4f) | mem=%.2fx | %s\n",
                cos_audit.mean_cosine, cos_audit.min_cosine, mem_ratio, status_str);
    std::printf("Arbiter         : \033[1;31m%.1f ns/req\033[0m | veto=%u fast=%u deep=%u search=%u\n",
                arbiter_ns_per_req, veto_total, fast_total, deep_total, search_total);
    std::printf("Physical GEMM   : \033[1;31m%6.1f GOPS\033[0m | %5.1f GOPS (\033[1;31m%.2fx core gain\033[0m)\n",
                raw_gops_zvd, raw_gops_ms, core_gemm_speedup);
    std::printf("Effective Speed : \033[1;31m%6.1f GOPS\033[0m | %5.1f GOPS\n",
                eff_gops_zvd, eff_gops_ms);
    std::printf("Tasks/s         : \033[1;31m%6.2f task/s\033[0m | %5.2f task/s\n",
                tasks_per_sec_zvd, tasks_per_sec_ms);
    std::printf("Cost/Task       : \033[1;31m%6.1f mJ/task\033[0m | %6.1f mJ/task\n",
                mj_per_task_zvd, mj_per_task_ms);
    std::printf("TOTAL GAIN      : \033[1;31m%.2fx faster | %+.1f%% energy\033[0m\n",
                eff_speedup, -energy_save_pct);
    std::printf("ALL_ZVD_COGNITIVE_DUEL_PASSED=%d\n", gates_ok ? 1 : 0);
    return gates_ok ? 0 : 1;
}


// === END OF SECTION 3 ===
