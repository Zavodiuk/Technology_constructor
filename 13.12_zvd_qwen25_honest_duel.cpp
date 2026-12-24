/* =============================================================================
 *  PROJECT:    ZVD-62 QWEN2.5-1.5B HONEST DUEL OVER OFFICIAL LLAMA.CPP (GGML)
 *  FILENAME:   zvd_qwen25_honest_duel.cpp
 *  VERSION:    2026.12-V2.0-HONEST-DUEL
 *
 *  AUTHOR & INVENTOR:
 *              Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
 *              ALL RIGHTS RESERVED.
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * ============================================================================= */

// ============================================================================
// SECTION 0: HEADERS, GEOMETRY CONSTANTS, ENERGY MODEL & BARRIERS
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

#include <algorithm>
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
#include <array>

#if defined(__AVX2__)
#include <immintrin.h>
#endif

#include <omp.h>

#include "ggml.h"
#include "ggml-cpu.h"

namespace zvd_qwen25_duel {

using Clock = std::chrono::steady_clock;

// Geometry & canonical triad 62-63-64 constants
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline constexpr uint32_t kNumLayers = 28u;
inline constexpr uint32_t kRows = 1536u;
inline constexpr uint32_t kCols = 8960u;
inline constexpr uint32_t kExpectedMagic = 0x5A564431u; // "ZVD1"

inline constexpr uint8_t kVacuumCenter = 62u;          // 0x3E: ((0+2)*5 + (0+2))*5 + (0+2)
inline constexpr uint32_t kRingZ63 = 63u;              // 7 * 9 = 63
inline constexpr uint32_t kZvdQuantumCols = 64u;       // 63 + 1 Kirchhoff pilot (140 quants/row)

static_assert(kCols % kZvdQuantumCols == 0u, "kCols must be an exact multiple of kZvdQuantumCols");

// Deterministic analytical energy model (RAPL-independent)
inline constexpr double kWattsPerPhysicalCore = 15.0;
inline constexpr double kDramPjPerByte = 64.0;

inline double compute_energy_mj_per_token(int threads,
                                          double dt_sec,
                                          uint64_t dram_bytes,
                                          uint64_t tokens) noexcept {
    if (tokens == 0u) {
        return 0.0;
    }
    const double t_clamped = (threads < 1) ? 1.0 : ((threads > 2) ? 2.0 : static_cast<double>(threads));
    const double dt_clamped = (dt_sec < 0.0) ? 0.0 : dt_sec;
    const double core_mj = kWattsPerPhysicalCore * t_clamped * dt_clamped * 1000.0;
    const double dram_mj = static_cast<double>(dram_bytes) * kDramPjPerByte * 1e-9;
    return (core_mj + dram_mj) / static_cast<double>(tokens);
}

inline uint64_t compiler_barrier_u64(uint64_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ volatile("" : "+r"(v) : : "memory");
#endif
    return v;
}

inline int get_bench_threads() noexcept {
    const char* env = std::getenv("ZVD_BENCH_THREADS");
    if (env == nullptr || *env == '\0') {
        return 2;
    }
    char* end = nullptr;
    const long val = std::strtol(env, &end, 10);
    if (end == env || val < 1L) {
        return 1;
    }
    if (val > 2L) {
        return 2;
    }
    return static_cast<int>(val);
}

} // namespace zvd_qwen25_duel

// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1A: FP16 BANK LOADER & TWO-STAGE PENTARY 62-63-64 HORNER-LGZ PACKER
//             ([A] GGML Q8_0 BASELINE / [B] ZVD-62 DUAL-STAGE CASCADE)
//             PART 1A: CONSTANTS, STRUCTURES & DETAIL PRIMITIVES
// Project:   ZVD-120D / Technology Constructor
// Author & Inventor:
//            Vladimir Zavodiuk
//            Root-Architect / Varna, Bulgaria
// Copyright: Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// License:   Proprietary. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

// Canonical Triad 62-63-64 & Cascade Constants:
//   - 62 (0x3E): vacuum center of the pentary triplet (0, 0, 0) in base-5 Horner encoding.
//   - Z_63 = 7 * 9: phase-shift ring partitioned into 7 fans of 9 cells each.
//   - Z_64 = 63 + 1: vector quantum comprising 63 ring cells plus 1 Kirchhoff pilot anchor.
//   - kPentaryVetoCode = 125 (5^3): ASIL-D veto boundary above valid codes [0..124].
//   - kCascadeActBlock = 27 (3^3): ternary activation cascade block (27 -> 9 -> 3 -> 1).
//   - kResonanceStage2Alpha = 0.34f: coupled Stage-2 pentary resonance ratio from SIM 2.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline constexpr uint64_t kExpectedFp16FileBytes =
    16ULL + static_cast<uint64_t>(kNumLayers) * kRows * kCols * sizeof(uint16_t);
inline constexpr uint32_t kHeadRowsAudit = 64u;
inline constexpr uint32_t kPentaryVetoCode = 125u;      // 5^3 ASIL-D veto threshold
inline constexpr uint32_t kFansPerQuantum = 7u;         // 7 fans on Z_63 ring
inline constexpr uint32_t kCellsPerFan = 9u;            // 9 cells per fan (9 -> 3 -> 1)
inline constexpr uint32_t kTripletsPerFan = 3u;         // 3 Horner bytes per active fan
inline constexpr uint32_t kCascadeActBlock = 27u;       // 3^3 activation cascade block
inline constexpr float kResonanceStage2Alpha = 0.34f;   // Stage-2 resonance factor (SIM 2)

// Dual-Stage Pentary ZVD-62 Layer Bank (62-63-64 & Double Fan Cascade 9 -> 3 -> 1):
//   - Stores a single quantum scale s1 in block_scales; Stage-2 applies alpha * s1.
//   - Stage 1 (horner_stream_s1 / fan_masks_s1 / pilots_s1) captures primary ~51-60% vacuum
//     pentary structure; Stage 2 (horner_stream_s2 / fan_masks_s2 / pilots_s2) packs only
//     energy-bearing residual quanta E = W - s1 * w1.
//   - Kirchhoff-I & II invariants (quant_kirchhoff_s1/s2, row_kirchhoff_sums) enforce
//     exact +128 bias compensation and row-level balance verification.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
struct ZvdLayerBank {
    uint32_t rows{kRows};
    uint32_t cols{kCols};
    uint32_t quants_per_row{kCols / kZvdQuantumCols}; // 140

    // Unified quantum scale s1 (Stage-2 uses kResonanceStage2Alpha * block_scales[q_idx])
    std::vector<float> block_scales;                  // [rows * quants_per_row]

    // Stage 1: primary pentary layer (~51-60% vacuum around 62)
    std::vector<uint8_t> fan_masks_s1;                // [rows * quants_per_row * 7]
    std::vector<int8_t> pilots_s1;                    // [rows * quants_per_row]
    std::vector<uint8_t> horner_stream_s1;            // active triplet bytes (b != 62)
    std::vector<uint32_t> row_stream_offsets_s1;      // [rows + 1]

    // Stage 2: resonant pentary residual corrector E = W - s1 * w1
    std::vector<uint8_t> fan_masks_s2;                // [rows * quants_per_row * 7]
    std::vector<int8_t> pilots_s2;                    // [rows * quants_per_row]
    std::vector<uint8_t> horner_stream_s2;            // active triplet bytes (b != 62)
    std::vector<uint32_t> row_stream_offsets_s2;      // [rows + 1]

    // Kirchhoff-I & Kirchhoff-II invariants
    std::vector<int16_t> quant_kirchhoff_s1;          // [rows * quants_per_row] sum(w1)
    std::vector<int16_t> quant_kirchhoff_s2;          // [rows * quants_per_row] sum(w2)
    std::vector<int32_t> row_kirchhoff_sums;          // [rows] sum(w1 + w2)

    uint64_t packed_bytes{0u};
    uint64_t total_triplets{0u};
    uint64_t skipped_vacuum_fans{0u};
    uint64_t skipped_kirchhoff_fans{0u};
};

// Weight Bank Container for Honest Duel ([A] GGML Q8_0 vs [B] ZVD-62 Dual-Stage Cascade).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
struct DuelWeightBanks {
    bool loaded_ok{false};
    uint64_t q8_row_bytes{0u};
    uint64_t q8_layer_bytes{0u};
    uint64_t total_q8_bytes{0u};
    uint64_t total_zvd_bytes{0u};
    uint64_t total_triplets{0u};
    uint64_t skipped_vacuum_fans{0u};
    uint64_t skipped_kirchhoff_fans{0u};

    std::vector<uint8_t> q8_data;                     // [A] GGML_TYPE_Q8_0 (QK8_0 = 32)
    std::vector<ZvdLayerBank> zvd_layers;             // [B] ZVD-62 two-stage cascade
    std::vector<float> ref_fp32_head;                 // num_layers * 64 * cols
};

namespace detail {

// Horner-Zavodiuk direct base-5 triplet packing law:
//   b = ((w0 + 2) * 5 + (w1 + 2)) * 5 + (w2 + 2) in [0..124], with (0, 0, 0) -> 62 (0x3E).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline uint8_t encode_horner_b5_62(int w0, int w1, int w2) noexcept {
    const uint32_t u0 = static_cast<uint32_t>(std::clamp(w0, -2, 2) + 2);
    const uint32_t u1 = static_cast<uint32_t>(std::clamp(w1, -2, 2) + 2);
    const uint32_t u2 = static_cast<uint32_t>(std::clamp(w2, -2, 2) + 2);
    const uint32_t code = (u0 * 5u + u1) * 5u + u2;
    return static_cast<uint8_t>(code < kPentaryVetoCode ? code : kVacuumCenter);
}

// Lukasiewicz-Godel-Zavodiuk branchless inverse recurrence (no DIV, MOD, or LUT):
//   q0 = (b * 41) >> 10,  r0 = b - 25 * q0,
//   q1 = (r0 * 52) >> 8,  r1 = r0 - 5 * q1,
//   w0 = q0 - 2,  w1 = q1 - 2,  w2 = r1 - 2.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void unpack_horner_b5_branchless(uint8_t b,
                                         int8_t& w0,
                                         int8_t& w1,
                                         int8_t& w2) noexcept {
    const uint32_t x = static_cast<uint32_t>(b);
    const uint32_t q0 = (x * 41u) >> 10;
    const uint32_t r0 = x - 25u * q0;
    const uint32_t q1 = (r0 * 52u) >> 8;
    const uint32_t r1 = r0 - 5u * q1;
    w0 = static_cast<int8_t>(static_cast<int>(q0) - 2);
    w1 = static_cast<int8_t>(static_cast<int>(q1) - 2);
    w2 = static_cast<int8_t>(static_cast<int>(r1) - 2);
}

// Sqrt-free Egyptian 3:4:5 norm proxy (0.6^2 + 0.8^2 = 1.0):
//   max(hi + (lo >> 1), ((hi * 7) + (lo * 5)) >> 3).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline uint64_t hypot2d_egypt345_u64(uint64_t a, uint64_t b) noexcept {
    const uint64_t hi = (a >= b) ? a : b;
    const uint64_t lo = (a >= b) ? b : a;
    const uint64_t approx_a = hi + (lo >> 1);
    const uint64_t approx_b = ((hi * 7ULL) + (lo * 5ULL)) >> 3;
    return (approx_a >= approx_b) ? approx_a : approx_b;
}

// Absolute-value quantile selector for vacuum gating on Z_64 quanta.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline float quantile_abs_ratio(const float* src,
                              std::size_t count,
                              double ratio,
                              std::array<float, kZvdQuantumCols>& scratch) noexcept {
    if (src == nullptr || count == 0u) {
        return 0.0f;
    }
    const std::size_t n = std::min<std::size_t>(count, kZvdQuantumCols);
    for (std::size_t i = 0u; i < n; ++i) {
        scratch[i] = std::fabs(src[i]);
    }
    const std::size_t k = std::min<std::size_t>(
        n - 1u, static_cast<std::size_t>(static_cast<double>(n) * ratio));
    std::nth_element(scratch.begin(),
                     scratch.begin() + static_cast<std::ptrdiff_t>(k),
                     scratch.begin() + static_cast<std::ptrdiff_t>(n));
    return scratch[k];
}

// Per-quantum stage packer for the 9 -> 3 -> 1 fan cascade and Kirchhoff-I sum.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
struct StagePackResult {
    std::array<uint8_t, kFansPerQuantum> fan_masks{};
    int8_t pilot{0};
    int16_t kirchhoff_sum{0};
    std::vector<uint8_t> stream;
    uint64_t vacuum_triplet_skips{0u};
};

inline StagePackResult pack_pentary_stage_z64(
    const std::array<int8_t, kZvdQuantumCols>& levels) noexcept {
    StagePackResult res{};
    int32_t q_sum = 0;

    for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
        const std::size_t fan_base = static_cast<std::size_t>(f) * kCellsPerFan;
        uint8_t f_mask = 0u;

        for (uint32_t t = 0u; t < kTripletsPerFan; ++t) {
            const std::size_t off = fan_base + static_cast<std::size_t>(t) * 3u;
            const int w0_in = static_cast<int>(levels[off + 0u]);
            const int w1_in = static_cast<int>(levels[off + 1u]);
            const int w2_in = static_cast<int>(levels[off + 2u]);

            const uint8_t code = encode_horner_b5_62(w0_in, w1_in, w2_in);
            int8_t d0 = 0, d1 = 0, d2 = 0;
            unpack_horner_b5_branchless(code, d0, d1, d2);

            q_sum += static_cast<int32_t>(d0) +
                     static_cast<int32_t>(d1) +
                     static_cast<int32_t>(d2);

            if (code != kVacuumCenter) {
                f_mask |= static_cast<uint8_t>(1u << t);
                res.stream.push_back(code);
            } else {
                ++res.vacuum_triplet_skips;
            }
        }
        res.fan_masks[f] = f_mask;
    }

    const int8_t pilot_clamped = static_cast<int8_t>(
        std::clamp<int>(static_cast<int>(levels[kZvdQuantumCols - 1u]), -2, 2));
    res.pilot = pilot_clamped;
    q_sum += static_cast<int32_t>(pilot_clamped);
    res.kirchhoff_sum = static_cast<int16_t>(
        std::clamp<int32_t>(q_sum, -32768, 32767));
    return res;
}

} // namespace detail
// Loads FP16 Qwen2.5 down_proj weights, builds GGML Q8_0 baseline [A], and packs
// the two-stage pentary ZVD-62 cascade [B] with Lloyd-Max MMSE calibration.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline DuelWeightBanks load_and_pack_banks(const char* fp16_path, int n_threads) {
    DuelWeightBanks banks{};
    if (fp16_path == nullptr) {
        return banks;
    }

    std::FILE* fp = std::fopen(fp16_path, "rb");
    if (fp == nullptr) {
        std::fprintf(stderr, "ERROR: cannot open FP16 bank: %s\n", fp16_path);
        return banks;
    }

    uint32_t hdr[4]{0u, 0u, 0u, 0u};
    if (std::fread(hdr, sizeof(uint32_t), 4u, fp) != 4u) {
        std::fclose(fp);
        std::fprintf(stderr, "ERROR: failed to read 16-byte header from %s\n", fp16_path);
        return banks;
    }

    if (hdr[0] != kExpectedMagic || hdr[1] != kNumLayers ||
        hdr[2] != kRows || hdr[3] != kCols) {
        std::fclose(fp);
        std::fprintf(stderr, "ERROR: invalid header in %s\n", fp16_path);
        return banks;
    }

    if (std::fseek(fp, 0, SEEK_END) != 0) {
        std::fclose(fp);
        return banks;
    }
    const long file_sz = std::ftell(fp);
    if (file_sz < 0 || static_cast<uint64_t>(file_sz) != kExpectedFp16FileBytes) {
        std::fclose(fp);
        std::fprintf(stderr, "ERROR: unexpected file size %ld for %s\n", file_sz, fp16_path);
        return banks;
    }
    std::rewind(fp);
    if (std::fread(hdr, sizeof(uint32_t), 4u, fp) != 4u) {
        std::fclose(fp);
        std::fprintf(stderr, "ERROR: failed to re-read 16-byte header from %s\n", fp16_path);
        return banks;
    }

    const std::size_t layer_elems = static_cast<std::size_t>(kRows) * kCols;
    const std::size_t head_elems = static_cast<std::size_t>(kNumLayers) * kHeadRowsAudit * kCols;

    banks.q8_row_bytes = ggml_row_size(GGML_TYPE_Q8_0, static_cast<int64_t>(kCols));
    banks.q8_layer_bytes = static_cast<std::size_t>(kRows) * banks.q8_row_bytes;
    banks.total_q8_bytes = static_cast<std::size_t>(kNumLayers) * banks.q8_layer_bytes;
    banks.q8_data.resize(banks.total_q8_bytes, 0u);
    banks.zvd_layers.resize(kNumLayers);
    banks.ref_fp32_head.resize(head_elems, 0.0f);

    std::vector<uint16_t> layer_f16(layer_elems);
    std::vector<float> layer_f32(layer_elems);
    bool all_q8_ok = true;

    for (uint32_t l = 0u; l < kNumLayers; ++l) {
        if (std::fread(layer_f16.data(), sizeof(uint16_t), layer_elems, fp) != layer_elems) {
            std::fclose(fp);
            std::fprintf(stderr, "ERROR: truncated FP16 payload at layer %u\n", l);
            return DuelWeightBanks{};
        }

        for (std::size_t i = 0u; i < layer_elems; ++i) {
            layer_f32[i] = ggml_fp16_to_fp32(layer_f16[i]);
        }

        std::memcpy(banks.ref_fp32_head.data() + static_cast<std::size_t>(l) * kHeadRowsAudit * kCols,
                    layer_f32.data(),
                    static_cast<std::size_t>(kHeadRowsAudit) * kCols * sizeof(float));

        const int64_t q_ret = ggml_quantize_chunk(
            GGML_TYPE_Q8_0,
            layer_f32.data(),
            banks.q8_data.data() + static_cast<std::size_t>(l) * banks.q8_layer_bytes,
            0,
            static_cast<int64_t>(kRows),
            static_cast<int64_t>(kCols),
            nullptr);
        if (q_ret <= 0) {
            all_q8_ok = false;
        }

        ZvdLayerBank& zlayer = banks.zvd_layers[l];
        const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);
        const std::size_t total_quants = static_cast<std::size_t>(kRows) * quants_per_row;

        zlayer.block_scales.assign(total_quants, 1e-8f);
        zlayer.fan_masks_s1.assign(total_quants * kFansPerQuantum, 0u);
        zlayer.pilots_s1.assign(total_quants, 0);
        zlayer.row_stream_offsets_s1.assign(static_cast<std::size_t>(kRows) + 1u, 0u);

        zlayer.fan_masks_s2.assign(total_quants * kFansPerQuantum, 0u);
        zlayer.pilots_s2.assign(total_quants, 0);
        zlayer.row_stream_offsets_s2.assign(static_cast<std::size_t>(kRows) + 1u, 0u);

        zlayer.quant_kirchhoff_s1.assign(total_quants, 0);
        zlayer.quant_kirchhoff_s2.assign(total_quants, 0);
        zlayer.row_kirchhoff_sums.assign(kRows, 0);

        std::vector<std::vector<uint8_t>> row_streams_s1(kRows);
        std::vector<std::vector<uint8_t>> row_streams_s2(kRows);
        std::vector<uint64_t> row_vac_skips(kRows, 0u);
        std::vector<uint64_t> row_s2_skips(kRows, 0u);

#pragma omp parallel for schedule(static) num_threads(n_threads)
        for (uint32_t r = 0u; r < kRows; ++r) {
            const float* w_row = layer_f32.data() + static_cast<std::size_t>(r) * kCols;
            std::array<float, kZvdQuantumCols> scratch{};
            int32_t row_sum_total = 0;
            uint64_t vac_skips = 0u;
            uint64_t s2_skips = 0u;

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_base = q * kZvdQuantumCols;
                const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;

                // Stage 1: vacuum gate (~52-55%) + 3-pass Lloyd-Max MMSE on {-2,-1,0,+1,+2}
                double sum_sq = 0.0;
                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const double v = static_cast<double>(w_row[q_base + i]);
                    sum_sq += v * v;
                }
                const double rms_q = std::sqrt(sum_sq / static_cast<double>(kZvdQuantumCols));
                const float q_tau = detail::quantile_abs_ratio(
                    w_row + q_base, kZvdQuantumCols, 0.52, scratch);
                const float tau1 = std::max(q_tau, static_cast<float>(0.69 * rms_q));

                double s1 = (rms_q > 0.0) ? (rms_q / 1.15) : 1e-8;
                std::array<int8_t, kZvdQuantumCols> w1_levels{};

                for (int iter = 0; iter < 3; ++iter) {
                    const double inv_s1 = 1.0 / std::max(s1, 1e-12);
                    double num = 0.0;
                    double den = 0.0;
                    for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                        const float v = w_row[q_base + i];
                        const float av = std::fabs(v);
                        if (av <= tau1) {
                            w1_levels[i] = 0;
                            continue;
                        }
                        const int mag = static_cast<int>(std::clamp(
                            std::lround(static_cast<double>(av) * inv_s1), 1L, 2L));
                        const int8_t lvl = static_cast<int8_t>((v < 0.0f) ? -mag : mag);
                        w1_levels[i] = lvl;
                        num += static_cast<double>(av) * static_cast<double>(mag);
                        den += static_cast<double>(mag) * static_cast<double>(mag);
                    }
                    if (den > 0.0) {
                        s1 = std::max(num / den, 1e-12);
                    }
                }

                const float scale_s1 = static_cast<float>(std::max(s1, 1e-8));
                zlayer.block_scales[q_idx] = scale_s1;

                const detail::StagePackResult pack1 = detail::pack_pentary_stage_z64(w1_levels);
                zlayer.pilots_s1[q_idx] = pack1.pilot;
                zlayer.quant_kirchhoff_s1[q_idx] = pack1.kirchhoff_sum;
                vac_skips += pack1.vacuum_triplet_skips;

                for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
                    zlayer.fan_masks_s1[q_idx * kFansPerQuantum + f] = pack1.fan_masks[f];
                }
                row_streams_s1[r].insert(
                    row_streams_s1[r].end(), pack1.stream.begin(), pack1.stream.end());

                // Stage 2: resonant residual E = W - s1 * w1 with s2 = alpha * s1
                const float s2_step = std::max(scale_s1 * kResonanceStage2Alpha, 1e-8f);
                const float s2_thresh = 0.5f * s2_step;

                std::array<int8_t, kZvdQuantumCols> w2_levels{};
                uint64_t res_energy_acc = 0u;
                uint32_t active_s2_cells = 0u;

                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const float res = w_row[q_base + i] -
                        scale_s1 * static_cast<float>(w1_levels[i]);
                    const float ares = std::fabs(res);
                    if (ares <= s2_thresh) {
                        w2_levels[i] = 0;
                        continue;
                    }
                    const int mag = static_cast<int>(std::clamp(
                        std::lround(static_cast<double>(ares) / static_cast<double>(s2_step)),
                        1L, 2L));
                    w2_levels[i] = static_cast<int8_t>((res < 0.0f) ? -mag : mag);
                    ++active_s2_cells;
                    const uint64_t q_unit = static_cast<uint64_t>(
                        std::min<long>(std::lround(static_cast<double>(ares) / s2_step), 1024L));
                    res_energy_acc += q_unit;
                }

                const uint64_t egypt_energy = detail::hypot2d_egypt345_u64(
                    res_energy_acc, static_cast<uint64_t>(active_s2_cells) * 4ULL);

                    if (active_s2_cells < 8u || egypt_energy < 64ULL) {
                    zlayer.pilots_s2[q_idx] = 0;
                    zlayer.quant_kirchhoff_s2[q_idx] = 0;
                    for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
                        zlayer.fan_masks_s2[q_idx * kFansPerQuantum + f] = 0u;
                    }
                    ++s2_skips;
                    row_sum_total += static_cast<int32_t>(pack1.kirchhoff_sum);
                } else {
                    const detail::StagePackResult pack2 = detail::pack_pentary_stage_z64(w2_levels);
                    zlayer.pilots_s2[q_idx] = pack2.pilot;
                    zlayer.quant_kirchhoff_s2[q_idx] = pack2.kirchhoff_sum;
                    for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
                        zlayer.fan_masks_s2[q_idx * kFansPerQuantum + f] = pack2.fan_masks[f];
                    }
                    row_streams_s2[r].insert(
                        row_streams_s2[r].end(), pack2.stream.begin(), pack2.stream.end());
                    row_sum_total += static_cast<int32_t>(pack1.kirchhoff_sum) +
                                     static_cast<int32_t>(pack2.kirchhoff_sum);
                }
            }

            zlayer.row_kirchhoff_sums[r] = row_sum_total;
            row_vac_skips[r] = vac_skips;
            row_s2_skips[r] = s2_skips;
        }

        uint32_t cursor_s1 = 0u;
        uint32_t cursor_s2 = 0u;
        for (uint32_t r = 0u; r < kRows; ++r) {
            zlayer.row_stream_offsets_s1[r] = cursor_s1;
            zlayer.row_stream_offsets_s2[r] = cursor_s2;
            cursor_s1 += static_cast<uint32_t>(row_streams_s1[r].size());
            cursor_s2 += static_cast<uint32_t>(row_streams_s2[r].size());
            zlayer.skipped_vacuum_fans += row_vac_skips[r];
            zlayer.skipped_kirchhoff_fans += row_s2_skips[r];
        }
        zlayer.row_stream_offsets_s1[kRows] = cursor_s1;
        zlayer.row_stream_offsets_s2[kRows] = cursor_s2;

        zlayer.horner_stream_s1.reserve(cursor_s1);
        zlayer.horner_stream_s2.reserve(cursor_s2);
        for (uint32_t r = 0u; r < kRows; ++r) {
            zlayer.horner_stream_s1.insert(
                zlayer.horner_stream_s1.end(), row_streams_s1[r].begin(), row_streams_s1[r].end());
            zlayer.horner_stream_s2.insert(
                zlayer.horner_stream_s2.end(), row_streams_s2[r].begin(), row_streams_s2[r].end());
        }

        // Total base-layer triplet slots (total_triplets / 3.0 == total fans for SECTION 3)
        zlayer.total_triplets = static_cast<uint64_t>(kRows) * quants_per_row *
                                kFansPerQuantum * kTripletsPerFan;

        zlayer.packed_bytes =
            zlayer.block_scales.size() * sizeof(float) +
            zlayer.fan_masks_s1.size() * sizeof(uint8_t) +
            zlayer.pilots_s1.size() * sizeof(int8_t) +
            zlayer.horner_stream_s1.size() * sizeof(uint8_t) +
            zlayer.row_stream_offsets_s1.size() * sizeof(uint32_t) +
            zlayer.fan_masks_s2.size() * sizeof(uint8_t) +
            zlayer.pilots_s2.size() * sizeof(int8_t) +
            zlayer.horner_stream_s2.size() * sizeof(uint8_t) +
            zlayer.row_stream_offsets_s2.size() * sizeof(uint32_t) +
            zlayer.quant_kirchhoff_s1.size() * sizeof(int16_t) +
            zlayer.quant_kirchhoff_s2.size() * sizeof(int16_t) +
            zlayer.row_kirchhoff_sums.size() * sizeof(int32_t);

        banks.total_zvd_bytes += zlayer.packed_bytes;
        banks.total_triplets += zlayer.total_triplets;
        banks.skipped_vacuum_fans += zlayer.skipped_vacuum_fans;
        banks.skipped_kirchhoff_fans += zlayer.skipped_kirchhoff_fans;
    }

    std::fclose(fp);
    banks.loaded_ok = all_q8_ok;
    return banks;
}

} // namespace zvd_qwen25_duel

// === END OF SECTION 1 ===
// ============================================================================
// SECTION 2A: ACTIVATION WORKSPACE, 27->9->3->1 CASCADE & 16x16 SIMD TRANSPOSE
// Project:   ZVD-120D / Technology Constructor
// Author & Inventor:
//            Vladimir Zavodiuk
//            Root-Architect / Varna, Bulgaria
// Copyright: Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// License:   Proprietary. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

// Batch tile width (64 tokens = 1 L1d cache line per column in transposed layout).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline constexpr uint32_t kBatchTile = 64u;

// Reusable zero-allocation activation workspace for the timed duel loop.
// Holds transposed [num_tiles * cols * kBatchTile] u8 buffers (XOR 0x80u),
// per-token scales, and padded int8 staging storage for 16x16 SIMD transpose.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
struct ActivationWorkspace {
    uint32_t capacity_tokens{0u};
    uint32_t capacity_cols{0u};
    uint32_t num_tiles{0u};

    std::vector<uint8_t> tile_u_x;   // [num_tiles * cols * kBatchTile], ^ 0x80u
    std::vector<float> act_scales;   // [tokens]
    std::vector<int8_t> scratch_q;   // [num_tiles * kBatchTile * cols], zero-padded tail

    void prepare_workspace(uint32_t tokens, uint32_t cols) {
        if (tokens == 0u || cols == 0u) {
            return;
        }
        const uint32_t tiles = (tokens + kBatchTile - 1u) / kBatchTile;
        const std::size_t need_tile_u =
            static_cast<std::size_t>(tiles) * cols * kBatchTile;
        const std::size_t need_scratch =
            static_cast<std::size_t>(tiles) * kBatchTile * cols;

        if (tile_u_x.size() < need_tile_u) {
            tile_u_x.resize(need_tile_u, 0x80u);
        }
        if (act_scales.size() < static_cast<std::size_t>(tokens)) {
            act_scales.resize(static_cast<std::size_t>(tokens), 1.0f);
        }
        if (scratch_q.size() < need_scratch) {
            scratch_q.resize(need_scratch, 0);
        }

        capacity_tokens = tokens;
        capacity_cols = cols;
        num_tiles = tiles;
    }
};

// Lightweight non-owning view returned into the timed duel loop.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
struct QuantizedActivations {
    uint32_t tokens{0u};
    uint32_t cols{kCols};
    uint32_t batch_tile{kBatchTile};
    uint32_t num_tiles{0u};
    const uint8_t* tile_u_x{nullptr};
    const float* act_scales{nullptr};
};

namespace detail {

// 16x16 u8 matrix transpose with +128 sign-flip (^ 0x80u) for unsigned/signed
// dot-product kernels (maddubs / dpbusd). Zero-padded tail rows become 0x80u.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void transpose_16x16_u8_xor80_scalar(const int8_t* src_rows,
                                            std::size_t src_stride_cols,
                                            uint8_t* dst_cols,
                                            std::size_t dst_stride_tile,
                                            uint32_t valid_rows,
                                            uint32_t valid_cols) noexcept {
    for (uint32_t c = 0u; c < 16u; ++c) {
        uint8_t* dst_col = dst_cols + static_cast<std::size_t>(c) * dst_stride_tile;
        if (c >= valid_cols) {
            std::memset(dst_col, 0x80u, 16u);
            continue;
        }
        for (uint32_t r = 0u; r < 16u; ++r) {
            const uint8_t u = (r < valid_rows)
                ? (static_cast<uint8_t>(src_rows[static_cast<std::size_t>(r) * src_stride_cols + c]) ^ 0x80u)
                : 0x80u;
            dst_col[r] = u;
        }
    }
}

#if defined(__AVX2__)
inline void transpose_16x16_u8_xor80_xmm(const int8_t* src_rows,
                                         std::size_t src_stride_cols,
                                         uint8_t* dst_cols,
                                         std::size_t dst_stride_tile,
                                         uint32_t valid_rows,
                                         uint32_t valid_cols) noexcept {
    if (valid_rows < 16u || valid_cols < 16u) {
        transpose_16x16_u8_xor80_scalar(
            src_rows, src_stride_cols, dst_cols, dst_stride_tile, valid_rows, valid_cols);
        return;
    }

    const __m128i v_xor80 = _mm_set1_epi8(static_cast<char>(0x80));
    __m128i rows[16];
    for (uint32_t r = 0u; r < 16u; ++r) {
        const __m128i raw = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(src_rows + static_cast<std::size_t>(r) * src_stride_cols));
        rows[r] = _mm_xor_si128(raw, v_xor80);
    }

    // Stage 1: 8-bit interleaving -> 16-bit pairs
    __m128i t1[16];
    for (int i = 0; i < 8; ++i) {
        t1[2 * i + 0] = _mm_unpacklo_epi8(rows[2 * i], rows[2 * i + 1]);
        t1[2 * i + 1] = _mm_unpackhi_epi8(rows[2 * i], rows[2 * i + 1]);
    }

    // Stage 2: 16-bit interleaving -> 32-bit quads
    __m128i t2[16];
    for (int i = 0; i < 4; ++i) {
        const int base = i * 4;
        t2[base + 0] = _mm_unpacklo_epi16(t1[base + 0], t1[base + 2]);
        t2[base + 1] = _mm_unpackhi_epi16(t1[base + 0], t1[base + 2]);
        t2[base + 2] = _mm_unpacklo_epi16(t1[base + 1], t1[base + 3]);
        t2[base + 3] = _mm_unpackhi_epi16(t1[base + 1], t1[base + 3]);
    }

    // Stage 3: 32-bit interleaving -> 64-bit halves
    __m128i t3[16];
    for (int i = 0; i < 2; ++i) {
        const int base = i * 8;
        for (int j = 0; j < 4; ++j) {
            t3[base + j]     = _mm_unpacklo_epi32(t2[base + j], t2[base + j + 4]);
            t3[base + j + 4] = _mm_unpackhi_epi32(t2[base + j], t2[base + j + 4]);
        }
    }

    // Stage 4: 64-bit interleaving -> transposed columns [0..15]
    for (int j = 0; j < 8; ++j) {
        const __m128i c0 = _mm_unpacklo_epi64(t3[j], t3[j + 8]);
        const __m128i c1 = _mm_unpackhi_epi64(t3[j], t3[j + 8]);
        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(dst_cols + static_cast<std::size_t>(2 * j + 0) * dst_stride_tile),
            c0);
        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(dst_cols + static_cast<std::size_t>(2 * j + 1) * dst_stride_tile),
            c1);
    }
}
#endif

} // namespace detail

// Egyptian 3:4:5 sqrt-free norm + triple-cascade (27 -> 9 -> 3 -> 1) activation
// quantizer with 16x16 SIMD transpose into L1d-resident [tile][col][token_in_tile].
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline QuantizedActivations quantize_and_transpose_activations_345(
    const float* x_row_major,
    uint32_t tokens,
    uint32_t cols,
    ActivationWorkspace& ws,
    int n_threads = 2) {
    ws.prepare_workspace(tokens, cols);

    QuantizedActivations view{};
    view.tokens = tokens;
    view.cols = cols;
    view.batch_tile = kBatchTile;
    view.num_tiles = ws.num_tiles;
    view.tile_u_x = ws.tile_u_x.data();
    view.act_scales = ws.act_scales.data();

    if (x_row_major == nullptr || tokens == 0u || cols == 0u) {
        return view;
    }

    const int threads_clamped = (n_threads < 1) ? 1 : ((n_threads > 2) ? 2 : n_threads);
    const std::size_t n_cols = static_cast<std::size_t>(cols);
    const uint32_t num_tiles = ws.num_tiles;

    // Zero-pad tail rows in scratch_q so ^ 0x80u yields neutral 0x80u automatically
    const std::size_t valid_elems = static_cast<std::size_t>(tokens) * n_cols;
    const std::size_t padded_elems = static_cast<std::size_t>(num_tiles) * kBatchTile * n_cols;
    if (padded_elems > valid_elems) {
        std::memset(ws.scratch_q.data() + valid_elems, 0, padded_elems - valid_elems);
    }

#pragma omp parallel for schedule(static) num_threads(threads_clamped)
    for (uint32_t t = 0u; t < tokens; ++t) {
        const float* row = x_row_major + static_cast<std::size_t>(t) * n_cols;
        int8_t* dst_row = ws.scratch_q.data() + static_cast<std::size_t>(t) * n_cols;

        // Egyptian 3:4:5 legs (0.6^2 + 0.8^2 = 1.0) without sqrt + AVX2 max_abs
        double leg3_sq = 0.0;
        double leg4_sq = 0.0;
        float max_abs = 1e-8f;

#if defined(__AVX2__)
        __m256 v_max = _mm256_setzero_ps();
        const __m256 v_abs_mask = _mm256_castsi256_ps(_mm256_set1_epi32(0x7FFFFFFF));
        std::size_t c_vec = 0u;
        for (; c_vec + 8u <= n_cols; c_vec += 8u) {
            const __m256 xv = _mm256_loadu_ps(row + c_vec);
            v_max = _mm256_max_ps(v_max, _mm256_and_ps(xv, v_abs_mask));
        }
        alignas(32) float lanes[8];
        _mm256_store_ps(lanes, v_max);
        for (int i = 0; i < 8; ++i) {
            if (lanes[i] > max_abs) {
                max_abs = lanes[i];
            }
        }
#endif
        for (std::size_t i = 0u; i < n_cols; ++i) {
            const float av = std::fabs(row[i]);
            if (av > max_abs) {
                max_abs = av;
            }
            const double d = static_cast<double>(av);
            if ((i & 1u) == 0u) {
                leg3_sq += 0.36 * d * d;
            } else {
                leg4_sq += 0.64 * d * d;
            }
        }

        const double rms_proxy = std::sqrt((leg3_sq + leg4_sq) / static_cast<double>(n_cols));
        const float tau_x = static_cast<float>(rms_proxy * 0.06);
        const float scale = std::max(max_abs / 127.0f, 1e-8f);
        const float inv_scale = 1.0f / scale;
        ws.act_scales[t] = scale;

        // Triple cascade: 27 -> 9 -> 3 -> 1
        std::size_t idx = 0u;
        for (; idx + kCascadeActBlock <= n_cols; idx += kCascadeActBlock) {
            float b27_max = 0.0f;
            for (std::size_t k = 0u; k < kCascadeActBlock; ++k) {
                const float av = std::fabs(row[idx + k]);
                if (av > b27_max) {
                    b27_max = av;
                }
            }
            if (b27_max <= tau_x) {
                std::memset(dst_row + idx, 0, kCascadeActBlock);
                continue;
            }

            for (std::size_t fan = 0u; fan < 3u; ++fan) {
                const std::size_t f_off = idx + fan * kCellsPerFan;
                float f9_max = 0.0f;
                for (std::size_t k = 0u; k < kCellsPerFan; ++k) {
                    const float av = std::fabs(row[f_off + k]);
                    if (av > f9_max) {
                        f9_max = av;
                    }
                }
                if (f9_max <= tau_x) {
                    std::memset(dst_row + f_off, 0, kCellsPerFan);
                    continue;
                }

                for (std::size_t tr = 0u; tr < 3u; ++tr) {
                    const std::size_t t_off = f_off + tr * 3u;
                    for (std::size_t k = 0u; k < 3u; ++k) {
                        const float v = row[t_off + k];
                        if (std::fabs(v) <= tau_x) {
                            dst_row[t_off + k] = 0;
                        } else {
                            const long qv = std::clamp(std::lround(v * inv_scale), -127L, 127L);
                            dst_row[t_off + k] = static_cast<int8_t>(qv);
                        }
                    }
                }
            }
        }

        for (; idx < n_cols; ++idx) {
            const float v = row[idx];
            if (std::fabs(v) <= tau_x) {
                dst_row[idx] = 0;
            } else {
                const long qv = std::clamp(std::lround(v * inv_scale), -127L, 127L);
                dst_row[idx] = static_cast<int8_t>(qv);
            }
        }
    }

    // 16x16 SIMD transpose into L1d tile layout [tile][col][token_in_tile]
#pragma omp parallel for schedule(static) num_threads(threads_clamped)
    for (uint32_t bt = 0u; bt < num_tiles; ++bt) {
        const uint32_t t_start = bt * kBatchTile;
        const uint32_t t_count = std::min<uint32_t>(tokens - t_start, kBatchTile);
        uint8_t* tile_dst = ws.tile_u_x.data() +
            static_cast<std::size_t>(bt) * n_cols * kBatchTile;

        for (uint32_t sub_t = 0u; sub_t < kBatchTile; sub_t += 16u) {
            const uint32_t valid_r = (sub_t < t_count) ? std::min<uint32_t>(t_count - sub_t, 16u) : 0u;
            const int8_t* src_rows = ws.scratch_q.data() +
                static_cast<std::size_t>(t_start + sub_t) * n_cols;

            for (uint32_t c = 0u; c < cols; c += 16u) {
                const uint32_t valid_c = std::min<uint32_t>(cols - c, 16u);
                uint8_t* dst_cols = tile_dst + static_cast<std::size_t>(c) * kBatchTile + sub_t;
#if defined(__AVX2__)
                detail::transpose_16x16_u8_xor80_xmm(
                    src_rows + c, n_cols, dst_cols, kBatchTile, valid_r, valid_c);
#else
                detail::transpose_16x16_u8_xor80_scalar(
                    src_rows + c, n_cols, dst_cols, kBatchTile, valid_r, valid_c);
#endif
            }
        }
    }

    return view;
}

} // namespace zvd_qwen25_duel

// === END OF SECTION 2A ===
// ============================================================================
// SECTION 2B1: KIRCHHOFF-II AUDIT, UNPACKER & QUANTUM SIMD ACCUMULATORS
// Project:   ZVD-120D / Technology Constructor
// Author & Inventor:
//            Vladimir Zavodiuk
//            Root-Architect / Varna, Bulgaria
// Copyright: Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// License:   Proprietary. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

// Kirchhoff-II layer audit verifying Stage-1 & Stage-2 Horner streams,
// 9->3->1 fan masks, pilots, and total row invariants.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline bool verify_kirchhoff_ii_layer_audit(const ZvdLayerBank& zlayer) noexcept {
    const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);
    const std::size_t expected_quants = static_cast<std::size_t>(zlayer.rows) * quants_per_row;

    if (zlayer.block_scales.size() != expected_quants ||
        zlayer.fan_masks_s1.size() != expected_quants * kFansPerQuantum ||
        zlayer.fan_masks_s2.size() != expected_quants * kFansPerQuantum ||
        zlayer.pilots_s1.size() != expected_quants ||
        zlayer.pilots_s2.size() != expected_quants ||
        zlayer.quant_kirchhoff_s1.size() != expected_quants ||
        zlayer.quant_kirchhoff_s2.size() != expected_quants ||
        zlayer.row_kirchhoff_sums.size() != zlayer.rows ||
        zlayer.row_stream_offsets_s1.size() != static_cast<std::size_t>(zlayer.rows) + 1u ||
        zlayer.row_stream_offsets_s2.size() != static_cast<std::size_t>(zlayer.rows) + 1u) {
        return false;
    }

    const uint32_t audit_rows = std::min<uint32_t>(zlayer.rows, kHeadRowsAudit);

    for (uint32_t r = 0u; r < audit_rows; ++r) {
        const std::size_t s1_beg = zlayer.row_stream_offsets_s1[r];
        const std::size_t s1_end = zlayer.row_stream_offsets_s1[r + 1u];
        const std::size_t s2_beg = zlayer.row_stream_offsets_s2[r];
        const std::size_t s2_end = zlayer.row_stream_offsets_s2[r + 1u];

        if (s1_end > zlayer.horner_stream_s1.size() || s1_beg > s1_end ||
            s2_end > zlayer.horner_stream_s2.size() || s2_beg > s2_end) {
            return false;
        }

        std::size_t cur1 = s1_beg;
        std::size_t cur2 = s2_beg;
        int32_t row_sum = 0;

        for (std::size_t q = 0u; q < quants_per_row; ++q) {
            const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
            int32_t q_sum1 = static_cast<int32_t>(zlayer.pilots_s1[q_idx]);
            int32_t q_sum2 = static_cast<int32_t>(zlayer.pilots_s2[q_idx]);

            for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
                const uint8_t m1 = zlayer.fan_masks_s1[q_idx * kFansPerQuantum + f];
                for (uint32_t tr = 0u; tr < kTripletsPerFan; ++tr) {
                    if ((m1 & static_cast<uint8_t>(1u << tr)) != 0u) {
                        if (cur1 >= s1_end) {
                            return false;
                        }
                        int8_t w0 = 0, w1 = 0, w2 = 0;
                        detail::unpack_horner_b5_branchless(zlayer.horner_stream_s1[cur1++], w0, w1, w2);
                        q_sum1 += static_cast<int32_t>(w0) + w1 + w2;
                    }
                }

                const uint8_t m2 = zlayer.fan_masks_s2[q_idx * kFansPerQuantum + f];
                for (uint32_t tr = 0u; tr < kTripletsPerFan; ++tr) {
                    if ((m2 & static_cast<uint8_t>(1u << tr)) != 0u) {
                        if (cur2 >= s2_end) {
                            return false;
                        }
                        int8_t w0 = 0, w1 = 0, w2 = 0;
                        detail::unpack_horner_b5_branchless(zlayer.horner_stream_s2[cur2++], w0, w1, w2);
                        q_sum2 += static_cast<int32_t>(w0) + w1 + w2;
                    }
                }
            }

            if (q_sum1 != static_cast<int32_t>(zlayer.quant_kirchhoff_s1[q_idx]) ||
                q_sum2 != static_cast<int32_t>(zlayer.quant_kirchhoff_s2[q_idx])) {
                return false;
            }
            row_sum += q_sum1 + q_sum2;
        }

        if (cur1 != s1_end || cur2 != s2_end) {
            return false;
        }
        if (row_sum != zlayer.row_kirchhoff_sums[r]) {
            return false;
        }
    }

    return true;
}

namespace detail {

// Unpacks one ZVD-62 layer row (Stage 1 + optional Stage 2) using 9->3->1 fan masks
// with strict stream bounds checking.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void unpack_zvd_row_dual_stage(
    const ZvdLayerBank& zlayer,
    uint32_t r,
    std::array<int8_t, kCols>& w1_out,
    std::array<int8_t, kCols>& w2_out,
    std::array<uint8_t, kCols / kZvdQuantumCols>& s2_active_out) noexcept {
    const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);
    const std::size_t s1_end = zlayer.row_stream_offsets_s1[r + 1u];
    const std::size_t s2_end = zlayer.row_stream_offsets_s2[r + 1u];
    std::size_t cur1 = zlayer.row_stream_offsets_s1[r];
    std::size_t cur2 = zlayer.row_stream_offsets_s2[r];

    std::memset(w1_out.data(), 0, kCols);

    for (std::size_t q = 0u; q < quants_per_row; ++q) {
        const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
        const std::size_t q_col = q * kZvdQuantumCols;

        for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
            const uint8_t f_mask = zlayer.fan_masks_s1[q_idx * kFansPerQuantum + f];
            if (f_mask == 0u) {
                continue;
            }
            const std::size_t f_col = q_col + static_cast<std::size_t>(f) * kCellsPerFan;
            for (uint32_t tr = 0u; tr < kTripletsPerFan; ++tr) {
                if ((f_mask & static_cast<uint8_t>(1u << tr)) != 0u && cur1 < s1_end) {
                    int8_t d0 = 0, d1 = 0, d2 = 0;
                    unpack_horner_b5_branchless(zlayer.horner_stream_s1[cur1++], d0, d1, d2);
                    const std::size_t off = f_col + static_cast<std::size_t>(tr) * 3u;
                    w1_out[off + 0u] = d0;
                    w1_out[off + 1u] = d1;
                    w1_out[off + 2u] = d2;
                }
            }
        }
        w1_out[q_col + (kZvdQuantumCols - 1u)] = zlayer.pilots_s1[q_idx];

        uint8_t s2_has = (zlayer.pilots_s2[q_idx] != 0) ? 1u : 0u;
        for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
            if (zlayer.fan_masks_s2[q_idx * kFansPerQuantum + f] != 0u) {
                s2_has = 1u;
            }
        }
        s2_active_out[q] = s2_has;
        if (s2_has == 0u) {
            continue;
        }

        std::memset(w2_out.data() + q_col, 0, kZvdQuantumCols);
        for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
            const uint8_t f_mask = zlayer.fan_masks_s2[q_idx * kFansPerQuantum + f];
            if (f_mask == 0u) {
                continue;
            }
            const std::size_t f_col = q_col + static_cast<std::size_t>(f) * kCellsPerFan;
            for (uint32_t tr = 0u; tr < kTripletsPerFan; ++tr) {
                if ((f_mask & static_cast<uint8_t>(1u << tr)) != 0u && cur2 < s2_end) {
                    int8_t d0 = 0, d1 = 0, d2 = 0;
                    unpack_horner_b5_branchless(zlayer.horner_stream_s2[cur2++], d0, d1, d2);
                    const std::size_t off = f_col + static_cast<std::size_t>(tr) * 3u;
                    w2_out[off + 0u] = d0;
                    w2_out[off + 1u] = d1;
                    w2_out[off + 2u] = d2;
                }
            }
        }
        w2_out[q_col + (kZvdQuantumCols - 1u)] = zlayer.pilots_s2[q_idx];
    }
}

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
// Packs 4 column vectors of 64 u8 tokens into 4 zmm registers of [tok][c0..c3]
// layout for _mm512_dpbusd_epi32 (eval_col_quad_avx512 style).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void pack_4cols_64tok_zmm(const uint8_t* tile_base,
                                 std::size_t c0,
                                 __m512i out_quad[4]) noexcept {
    const __m512i x0 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(tile_base + (c0 + 0u) * kBatchTile));
    const __m512i x1 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(tile_base + (c0 + 1u) * kBatchTile));
    const __m512i x2 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(tile_base + (c0 + 2u) * kBatchTile));
    const __m512i x3 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(tile_base + (c0 + 3u) * kBatchTile));

    const __m512i lo01 = _mm512_unpacklo_epi8(x0, x1);
    const __m512i hi01 = _mm512_unpackhi_epi8(x0, x1);
    const __m512i lo23 = _mm512_unpacklo_epi8(x2, x3);
    const __m512i hi23 = _mm512_unpackhi_epi8(x2, x3);

    const __m512i q0 = _mm512_unpacklo_epi16(lo01, lo23);
    const __m512i q1 = _mm512_unpackhi_epi16(lo01, lo23);
    const __m512i q2 = _mm512_unpacklo_epi16(hi01, hi23);
    const __m512i q3 = _mm512_unpackhi_epi16(hi01, hi23);

    // Reorder 128-bit lanes so indices 0..63 match token_in_tile strictly
    const __m512i idx_even = _mm512_set_epi32(
        14, 12, 10, 8, 6, 4, 2, 0,
        14, 12, 10, 8, 6, 4, 2, 0);
    const __m512i idx_odd = _mm512_set_epi32(
        15, 13, 11, 9, 7, 5, 3, 1,
        15, 13, 11, 9, 7, 5, 3, 1);

    const __m512i q0_e = _mm512_permutexvar_epi32(idx_even, q0);
    const __m512i q1_e = _mm512_permutexvar_epi32(idx_even, q1);
    const __m512i q2_e = _mm512_permutexvar_epi32(idx_even, q2);
    const __m512i q3_e = _mm512_permutexvar_epi32(idx_even, q3);

    const __m512i q0_o = _mm512_permutexvar_epi32(idx_odd, q0);
    const __m512i q1_o = _mm512_permutexvar_epi32(idx_odd, q1);
    const __m512i q2_o = _mm512_permutexvar_epi32(idx_odd, q2);
    const __m512i q3_o = _mm512_permutexvar_epi32(idx_odd, q3);

    out_quad[0] = _mm512_mask_blend_epi32(0xFF00u, q0_e, q2_e); // tokens 0..15
    out_quad[1] = _mm512_mask_blend_epi32(0xFF00u, q0_o, q2_o); // tokens 16..31
    out_quad[2] = _mm512_mask_blend_epi32(0xFF00u, q1_e, q3_e); // tokens 32..47
    out_quad[3] = _mm512_mask_blend_epi32(0xFF00u, q1_o, q3_o); // tokens 48..63
}

// AVX-512 VNNI quantum accumulator across 64 tokens (acc_i32[4], 16 tokens each).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void accum_quantum_stage_vnni512(const uint8_t* tile_base,
                                        std::size_t q_col,
                                        const int8_t* w_q,
                                        __m512i acc_i32[4]) noexcept {
    for (uint32_t i = 0u; i < kZvdQuantumCols; i += 4u) {
        const int32_t w_pack =
            (static_cast<int32_t>(static_cast<uint8_t>(w_q[i + 0u]))      ) |
            (static_cast<int32_t>(static_cast<uint8_t>(w_q[i + 1u])) <<  8) |
            (static_cast<int32_t>(static_cast<uint8_t>(w_q[i + 2u])) << 16) |
            (static_cast<int32_t>(static_cast<uint8_t>(w_q[i + 3u])) << 24);
        if (w_pack == 0) {
            continue;
        }
        __m512i quad[4];
        pack_4cols_64tok_zmm(tile_base, q_col + i, quad);
        const __m512i v_w = _mm512_set1_epi32(w_pack);
        for (uint32_t seg = 0u; seg < 4u; ++seg) {
            acc_i32[seg] = _mm512_dpbusd_epi32(acc_i32[seg], quad[seg], v_w);
        }
    }
}
#elif defined(__AVX2__)
// Flushes int16 pair accumulators into 8 int32 vectors (8 tokens per register = 64 tokens)
// preserving exact token order after _mm256_unpacklo/hi_epi8 (flush_i16_to_i32_avx2).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void flush_pair_i16_to_i32_avx2(const __m256i pair_acc_i16[4],
                                       __m256i acc_i32[8]) noexcept {
    // pair_acc_i16[0]: p0 -> lo128 = tok 0..7,  hi128 = tok 16..23
    // pair_acc_i16[1]: p1 -> lo128 = tok 8..15, hi128 = tok 24..31
    // pair_acc_i16[2]: p2 -> lo128 = tok 32..39, hi128 = tok 48..55
    // pair_acc_i16[3]: p3 -> lo128 = tok 40..47, hi128 = tok 56..63
    const __m128i p0_lo = _mm256_castsi256_si128(pair_acc_i16[0]);
    const __m128i p0_hi = _mm256_extracti128_si256(pair_acc_i16[0], 1);
    const __m128i p1_lo = _mm256_castsi256_si128(pair_acc_i16[1]);
    const __m128i p1_hi = _mm256_extracti128_si256(pair_acc_i16[1], 1);
    const __m128i p2_lo = _mm256_castsi256_si128(pair_acc_i16[2]);
    const __m128i p2_hi = _mm256_extracti128_si256(pair_acc_i16[2], 1);
    const __m128i p3_lo = _mm256_castsi256_si128(pair_acc_i16[3]);
    const __m128i p3_hi = _mm256_extracti128_si256(pair_acc_i16[3], 1);

    acc_i32[0] = _mm256_add_epi32(acc_i32[0], _mm256_cvtepi16_epi32(p0_lo));
    acc_i32[1] = _mm256_add_epi32(acc_i32[1], _mm256_cvtepi16_epi32(p1_lo));
    acc_i32[2] = _mm256_add_epi32(acc_i32[2], _mm256_cvtepi16_epi32(p0_hi));
    acc_i32[3] = _mm256_add_epi32(acc_i32[3], _mm256_cvtepi16_epi32(p1_hi));
    acc_i32[4] = _mm256_add_epi32(acc_i32[4], _mm256_cvtepi16_epi32(p2_lo));
    acc_i32[5] = _mm256_add_epi32(acc_i32[5], _mm256_cvtepi16_epi32(p3_lo));
    acc_i32[6] = _mm256_add_epi32(acc_i32[6], _mm256_cvtepi16_epi32(p2_hi));
    acc_i32[7] = _mm256_add_epi32(acc_i32[7], _mm256_cvtepi16_epi32(p3_hi));
}

// AVX2 quantum accumulator across 64 tokens (acc_i32[8], 8 tokens per register).
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void accum_quantum_stage_avx2(const uint8_t* tile_base,
                                     std::size_t q_col,
                                     const int8_t* w_q,
                                     __m256i acc_i32[8]) noexcept {
    __m256i pair_acc_i16[4]{
        _mm256_setzero_si256(), _mm256_setzero_si256(),
        _mm256_setzero_si256(), _mm256_setzero_si256()
    };
    uint32_t active_pairs = 0u;

    for (uint32_t p = 0u; p < 32u; ++p) {
        const int8_t w0 = w_q[p * 2u + 0u];
        const int8_t w1 = w_q[p * 2u + 1u];
        if ((static_cast<uint8_t>(w0) | static_cast<uint8_t>(w1)) == 0u) {
            continue;
        }

        const uint16_t w_pair =
            static_cast<uint16_t>(static_cast<uint8_t>(w0)) |
            static_cast<uint16_t>(static_cast<uint8_t>(w1) << 8);
        const __m256i v_w = _mm256_set1_epi16(static_cast<int16_t>(w_pair));

        const std::size_t c0 = q_col + static_cast<std::size_t>(p) * 2u;
        const uint8_t* col0 = tile_base + c0 * kBatchTile;
        const uint8_t* col1 = tile_base + (c0 + 1u) * kBatchTile;

        const __m256i a0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col0 + 0u));
        const __m256i b0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col1 + 0u));
        const __m256i p0 = _mm256_maddubs_epi16(_mm256_unpacklo_epi8(a0, b0), v_w);
        const __m256i p1 = _mm256_maddubs_epi16(_mm256_unpackhi_epi8(a0, b0), v_w);

        const __m256i a1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col0 + 32u));
        const __m256i b1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col1 + 32u));
        const __m256i p2 = _mm256_maddubs_epi16(_mm256_unpacklo_epi8(a1, b1), v_w);
        const __m256i p3 = _mm256_maddubs_epi16(_mm256_unpackhi_epi8(a1, b1), v_w);

        pair_acc_i16[0] = _mm256_adds_epi16(pair_acc_i16[0], p0);
        pair_acc_i16[1] = _mm256_adds_epi16(pair_acc_i16[1], p1);
        pair_acc_i16[2] = _mm256_adds_epi16(pair_acc_i16[2], p2);
        pair_acc_i16[3] = _mm256_adds_epi16(pair_acc_i16[3], p3);
        ++active_pairs;

        if (active_pairs == 16u) {
            flush_pair_i16_to_i32_avx2(pair_acc_i16, acc_i32);
            for (uint32_t k = 0u; k < 4u; ++k) {
                pair_acc_i16[k] = _mm256_setzero_si256();
            }
            active_pairs = 0u;
        }
    }

    if (active_pairs > 0u) {
        flush_pair_i16_to_i32_avx2(pair_acc_i16, acc_i32);
    }
}
#endif

} // namespace detail
} // namespace zvd_qwen25_duel
// ============================================================================
// SECTION 2B2: DUAL-ROW ZVD-62 BATCH KERNEL (AVX-512 VNNI / AVX2 / SCALAR)
// Project:   ZVD-120D / Technology Constructor
// Author & Inventor:
//            Vladimir Zavodiuk
//            Root-Architect / Varna, Bulgaria
// Copyright: Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// License:   Proprietary. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

// Dual-row SIMD ZVD-62 batch kernel with separate Stage-1 & Stage-2 int32
// accumulators and Kirchhoff-I (+128 shift) compensation.
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria). All rights reserved.
inline void compute_zvd_layer_batch(const ZvdLayerBank& zlayer,
                                    const QuantizedActivations& qact,
                                    uint32_t tokens,
                                    float* out_y_row_major,
                                    int n_threads) {
    if (out_y_row_major == nullptr || qact.tile_u_x == nullptr || qact.act_scales == nullptr ||
        tokens == 0u || qact.tokens != tokens || qact.cols != zlayer.cols) {
        return;
    }

    const int threads_clamped = (n_threads < 1) ? 1 : ((n_threads > 2) ? 2 : n_threads);
    const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);
    const std::size_t n_cols = static_cast<std::size_t>(zlayer.cols);
    const uint32_t tile_size = (qact.batch_tile != 0u) ? qact.batch_tile : kBatchTile;
    const uint32_t num_tiles = (tokens + tile_size - 1u) / tile_size;
    const uint32_t row_pairs = zlayer.rows / 2u;
    const bool has_odd_row = ((zlayer.rows & 1u) != 0u);

#pragma omp parallel for schedule(static) num_threads(threads_clamped)
    for (uint32_t rp = 0u; rp < row_pairs; ++rp) {
        const uint32_t r0 = rp * 2u;
        const uint32_t r1 = r0 + 1u;

        thread_local std::array<int8_t, kCols> w1_r0{}, w2_r0{}, w1_r1{}, w2_r1{};
        thread_local std::array<uint8_t, kCols / kZvdQuantumCols> s2_act_r0{}, s2_act_r1{};

        detail::unpack_zvd_row_dual_stage(zlayer, r0, w1_r0, w2_r0, s2_act_r0);
        detail::unpack_zvd_row_dual_stage(zlayer, r1, w1_r1, w2_r1, s2_act_r1);

        for (uint32_t bt = 0u; bt < num_tiles; ++bt) {
            const uint32_t t_start = bt * tile_size;
            const uint32_t t_count = std::min<uint32_t>(tokens - t_start, tile_size);
            const uint8_t* tile_base = qact.tile_u_x +
                static_cast<std::size_t>(bt) * n_cols * tile_size;

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VNNI__)
            __m512 f_r0[4]{_mm512_setzero_ps(), _mm512_setzero_ps(), _mm512_setzero_ps(), _mm512_setzero_ps()};
            __m512 f_r1[4]{_mm512_setzero_ps(), _mm512_setzero_ps(), _mm512_setzero_ps(), _mm512_setzero_ps()};
            const __m512 v_alpha = _mm512_set1_ps(kResonanceStage2Alpha);

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx0 = static_cast<std::size_t>(r0) * quants_per_row + q;
                const std::size_t q_idx1 = static_cast<std::size_t>(r1) * quants_per_row + q;
                const std::size_t q_col = q * kZvdQuantumCols;

                __m512i s1_0[4]{_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};
                __m512i s1_1[4]{_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};
                detail::accum_quantum_stage_vnni512(tile_base, q_col, w1_r0.data() + q_col, s1_0);
                detail::accum_quantum_stage_vnni512(tile_base, q_col, w1_r1.data() + q_col, s1_1);

                const __m512i v_k1_0 = _mm512_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s1[q_idx0]));
                const __m512i v_k1_1 = _mm512_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s1[q_idx1]));

                __m512i s2_0[4]{_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};
                __m512i s2_1[4]{_mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512(), _mm512_setzero_si512()};
                if (s2_act_r0[q] != 0u) {
                    detail::accum_quantum_stage_vnni512(tile_base, q_col, w2_r0.data() + q_col, s2_0);
                }
                if (s2_act_r1[q] != 0u) {
                    detail::accum_quantum_stage_vnni512(tile_base, q_col, w2_r1.data() + q_col, s2_1);
                }
                const __m512i v_k2_0 = _mm512_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s2[q_idx0]));
                const __m512i v_k2_1 = _mm512_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s2[q_idx1]));

                const __m512 v_sc0 = _mm512_set1_ps(zlayer.block_scales[q_idx0]);
                const __m512 v_sc1 = _mm512_set1_ps(zlayer.block_scales[q_idx1]);

                for (uint32_t seg = 0u; seg < 4u; ++seg) {
                    __m512 comb0 = _mm512_cvtepi32_ps(_mm512_sub_epi32(s1_0[seg], v_k1_0));
                    __m512 comb1 = _mm512_cvtepi32_ps(_mm512_sub_epi32(s1_1[seg], v_k1_1));
                    if (s2_act_r0[q] != 0u) {
                        const __m512 c2_0 = _mm512_cvtepi32_ps(_mm512_sub_epi32(s2_0[seg], v_k2_0));
                        comb0 = _mm512_fmadd_ps(c2_0, v_alpha, comb0);
                    }
                    if (s2_act_r1[q] != 0u) {
                        const __m512 c2_1 = _mm512_cvtepi32_ps(_mm512_sub_epi32(s2_1[seg], v_k2_1));
                        comb1 = _mm512_fmadd_ps(c2_1, v_alpha, comb1);
                    }
                    f_r0[seg] = _mm512_fmadd_ps(comb0, v_sc0, f_r0[seg]);
                    f_r1[seg] = _mm512_fmadd_ps(comb1, v_sc1, f_r1[seg]);
                }
            }

            alignas(64) float out0[64], out1[64];
            for (uint32_t seg = 0u; seg < 4u; ++seg) {
                _mm512_store_ps(out0 + seg * 16u, f_r0[seg]);
                _mm512_store_ps(out1 + seg * 16u, f_r1[seg]);
            }
            for (uint32_t ti = 0u; ti < t_count; ++ti) {
                const std::size_t t = static_cast<std::size_t>(t_start + ti);
                const float sc = qact.act_scales[t];
                out_y_row_major[t * zlayer.rows + r0] = out0[ti] * sc;
                out_y_row_major[t * zlayer.rows + r1] = out1[ti] * sc;
            }
#elif defined(__AVX2__)
            __m256 f_r0[8];
            __m256 f_r1[8];
            for (uint32_t k = 0u; k < 8u; ++k) {
                f_r0[k] = _mm256_setzero_ps();
                f_r1[k] = _mm256_setzero_ps();
            }
            const __m256 v_alpha = _mm256_set1_ps(kResonanceStage2Alpha);

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx0 = static_cast<std::size_t>(r0) * quants_per_row + q;
                const std::size_t q_idx1 = static_cast<std::size_t>(r1) * quants_per_row + q;
                const std::size_t q_col = q * kZvdQuantumCols;

                __m256i s1_0[8]{
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(),
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256()
                };
                __m256i s1_1[8]{
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(),
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256()
                };
                detail::accum_quantum_stage_avx2(tile_base, q_col, w1_r0.data() + q_col, s1_0);
                detail::accum_quantum_stage_avx2(tile_base, q_col, w1_r1.data() + q_col, s1_1);

                const __m256i v_k1_0 = _mm256_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s1[q_idx0]));
                const __m256i v_k1_1 = _mm256_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s1[q_idx1]));

                __m256i s2_0[8]{
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(),
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256()
                };
                __m256i s2_1[8]{
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(),
                    _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256(), _mm256_setzero_si256()
                };
                if (s2_act_r0[q] != 0u) {
                    detail::accum_quantum_stage_avx2(tile_base, q_col, w2_r0.data() + q_col, s2_0);
                }
                if (s2_act_r1[q] != 0u) {
                    detail::accum_quantum_stage_avx2(tile_base, q_col, w2_r1.data() + q_col, s2_1);
                }
                const __m256i v_k2_0 = _mm256_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s2[q_idx0]));
                const __m256i v_k2_1 = _mm256_set1_epi32(128 * static_cast<int32_t>(zlayer.quant_kirchhoff_s2[q_idx1]));

                const __m256 v_sc0 = _mm256_set1_ps(zlayer.block_scales[q_idx0]);
                const __m256 v_sc1 = _mm256_set1_ps(zlayer.block_scales[q_idx1]);

                for (uint32_t k = 0u; k < 8u; ++k) {
                    __m256 comb0 = _mm256_cvtepi32_ps(_mm256_sub_epi32(s1_0[k], v_k1_0));
                    __m256 comb1 = _mm256_cvtepi32_ps(_mm256_sub_epi32(s1_1[k], v_k1_1));
                    if (s2_act_r0[q] != 0u) {
                        const __m256 c2_0 = _mm256_cvtepi32_ps(_mm256_sub_epi32(s2_0[k], v_k2_0));
#if defined(__FMA__)
                        comb0 = _mm256_fmadd_ps(c2_0, v_alpha, comb0);
#else
                        comb0 = _mm256_add_ps(comb0, _mm256_mul_ps(c2_0, v_alpha));
#endif
                    }
                    if (s2_act_r1[q] != 0u) {
                        const __m256 c2_1 = _mm256_cvtepi32_ps(_mm256_sub_epi32(s2_1[k], v_k2_1));
#if defined(__FMA__)
                        comb1 = _mm256_fmadd_ps(c2_1, v_alpha, comb1);
#else
                        comb1 = _mm256_add_ps(comb1, _mm256_mul_ps(c2_1, v_alpha));
#endif
                    }
#if defined(__FMA__)
                    f_r0[k] = _mm256_fmadd_ps(comb0, v_sc0, f_r0[k]);
                    f_r1[k] = _mm256_fmadd_ps(comb1, v_sc1, f_r1[k]);
#else
                    f_r0[k] = _mm256_add_ps(f_r0[k], _mm256_mul_ps(comb0, v_sc0));
                    f_r1[k] = _mm256_add_ps(f_r1[k], _mm256_mul_ps(comb1, v_sc1));
#endif
                }
            }

            alignas(32) float out0[64], out1[64];
            for (uint32_t k = 0u; k < 8u; ++k) {
                _mm256_store_ps(out0 + k * 8u, f_r0[k]);
                _mm256_store_ps(out1 + k * 8u, f_r1[k]);
            }
            for (uint32_t ti = 0u; ti < t_count; ++ti) {
                const std::size_t t = static_cast<std::size_t>(t_start + ti);
                const float sc = qact.act_scales[t];
                out_y_row_major[t * zlayer.rows + r0] = out0[ti] * sc;
                out_y_row_major[t * zlayer.rows + r1] = out1[ti] * sc;
            }
#else
            for (uint32_t ti = 0u; ti < t_count; ++ti) {
                const std::size_t t = static_cast<std::size_t>(t_start + ti);
                double acc0 = 0.0;
                double acc1 = 0.0;
                for (std::size_t q = 0u; q < quants_per_row; ++q) {
                    const std::size_t q_idx0 = static_cast<std::size_t>(r0) * quants_per_row + q;
                    const std::size_t q_idx1 = static_cast<std::size_t>(r1) * quants_per_row + q;
                    const std::size_t q_col = q * kZvdQuantumCols;
                    int32_t s10 = 0, s20 = 0, s11 = 0, s21 = 0;
                    for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                        const uint8_t u = tile_base[(q_col + i) * tile_size + ti];
                        const int32_t x_q = static_cast<int32_t>(u) - 128;
                        s10 += x_q * static_cast<int32_t>(w1_r0[q_col + i]);
                        s11 += x_q * static_cast<int32_t>(w1_r1[q_col + i]);
                        if (s2_act_r0[q] != 0u) {
                            s20 += x_q * static_cast<int32_t>(w2_r0[q_col + i]);
                        }
                        if (s2_act_r1[q] != 0u) {
                            s21 += x_q * static_cast<int32_t>(w2_r1[q_col + i]);
                        }
                    }
                    acc0 += (static_cast<double>(s10) + static_cast<double>(kResonanceStage2Alpha) * s20) *
                            static_cast<double>(zlayer.block_scales[q_idx0]);
                    acc1 += (static_cast<double>(s11) + static_cast<double>(kResonanceStage2Alpha) * s21) *
                            static_cast<double>(zlayer.block_scales[q_idx1]);
                }
                const float sc = qact.act_scales[t];
                out_y_row_major[t * zlayer.rows + r0] = static_cast<float>(acc0) * sc;
                out_y_row_major[t * zlayer.rows + r1] = static_cast<float>(acc1) * sc;
            }
#endif
        }
    }

    if (has_odd_row) {
        const uint32_t r = zlayer.rows - 1u;
        thread_local std::array<int8_t, kCols> w1_r{}, w2_r{};
        thread_local std::array<uint8_t, kCols / kZvdQuantumCols> s2_act_r{};
        detail::unpack_zvd_row_dual_stage(zlayer, r, w1_r, w2_r, s2_act_r);

        for (uint32_t bt = 0u; bt < num_tiles; ++bt) {
            const uint32_t t_start = bt * tile_size;
            const uint32_t t_count = std::min<uint32_t>(tokens - t_start, tile_size);
            const uint8_t* tile_base = qact.tile_u_x +
                static_cast<std::size_t>(bt) * n_cols * tile_size;

            for (uint32_t ti = 0u; ti < t_count; ++ti) {
                const std::size_t t = static_cast<std::size_t>(t_start + ti);
                double acc = 0.0;
                for (std::size_t q = 0u; q < quants_per_row; ++q) {
                    const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
                    const std::size_t q_col = q * kZvdQuantumCols;
                    int32_t s1 = 0, s2 = 0;
                    for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                        const int32_t x_q = static_cast<int32_t>(tile_base[(q_col + i) * tile_size + ti]) - 128;
                        s1 += x_q * static_cast<int32_t>(w1_r[q_col + i]);
                        if (s2_act_r[q] != 0u) {
                            s2 += x_q * static_cast<int32_t>(w2_r[q_col + i]);
                        }
                    }
                    acc += (static_cast<double>(s1) + static_cast<double>(kResonanceStage2Alpha) * s2) *
                           static_cast<double>(zlayer.block_scales[q_idx]);
                }
                out_y_row_major[t * zlayer.rows + r] = static_cast<float>(acc) * qact.act_scales[t];
            }
        }
    }
}

} // namespace zvd_qwen25_duel

// === END OF SECTION 2 ===
// ============================================================================
// SECTION 3: HONEST DUEL HARNESS, GGML Q8_0 BASELINE, COSINE & CI GATES
// Project:   ZVD-120D / Technology Constructor
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright: Copyright (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//            ALL RIGHTS RESERVED.
// License:   Proprietary. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

namespace detail {

inline double compute_cosine_similarity(const float* a,
                                        const float* b,
                                        std::size_t n) noexcept {
    double dot = 0.0;
    double norm_a = 0.0;
    double norm_b = 0.0;
    for (std::size_t i = 0u; i < n; ++i) {
        const double va = static_cast<double>(a[i]);
        const double vb = static_cast<double>(b[i]);
        dot += va * vb;
        norm_a += va * va;
        norm_b += vb * vb;
    }
    const double denom = std::sqrt(norm_a) * std::sqrt(norm_b);
    if (denom <= 0.0) {
        return 0.0;
    }
    return dot / denom;
}

inline double compute_head_weight_cosine(const DuelWeightBanks& banks) noexcept {
    if (!banks.loaded_ok || banks.zvd_layers.size() != kNumLayers) {
        return 0.0;
    }

    const std::size_t head_rows = kHeadRowsAudit;
    const std::size_t layer_stride = head_rows * kCols;
    const std::size_t quants_per_row = kCols / kZvdQuantumCols;

    double dot = 0.0;
    double norm_ref = 0.0;
    double norm_rec = 0.0;

    for (uint32_t l = 0u; l < kNumLayers; ++l) {
        const ZvdLayerBank& zlayer = banks.zvd_layers[l];
        const std::size_t expected_quants = static_cast<std::size_t>(zlayer.rows) * quants_per_row;
        if (zlayer.block_scales.size() != expected_quants ||
            zlayer.fan_masks_s1.size() != expected_quants * kFansPerQuantum ||
            zlayer.fan_masks_s2.size() != expected_quants * kFansPerQuantum ||
            zlayer.pilots_s1.size() != expected_quants ||
            zlayer.pilots_s2.size() != expected_quants ||
            zlayer.row_stream_offsets_s1.size() != static_cast<std::size_t>(zlayer.rows) + 1u ||
            zlayer.row_stream_offsets_s2.size() != static_cast<std::size_t>(zlayer.rows) + 1u) {
            continue;
        }

        const float* ref_base = banks.ref_fp32_head.data() + static_cast<std::size_t>(l) * layer_stride;

        for (std::size_t r = 0u; r < static_cast<std::size_t>(zlayer.rows); ++r) {
            const bool audit_row = (r < head_rows);
            const std::size_t s1_beg = zlayer.row_stream_offsets_s1[r];
            const std::size_t s1_end = zlayer.row_stream_offsets_s1[r + 1u];
            const std::size_t s2_beg = zlayer.row_stream_offsets_s2[r];
            const std::size_t s2_end = zlayer.row_stream_offsets_s2[r + 1u];
            std::size_t cur1 = s1_beg;
            std::size_t cur2 = s2_beg;

            std::array<int8_t, kCols> w1{};
            std::array<int8_t, kCols> w2{};
            w1.fill(0);
            w2.fill(0);

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx = r * quants_per_row + q;
                const std::size_t q_col = q * kZvdQuantumCols;

                for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
                    const std::size_t f_col = q_col + static_cast<std::size_t>(f) * kCellsPerFan;

                    const uint8_t m1 = zlayer.fan_masks_s1[q_idx * kFansPerQuantum + f];
                    for (uint32_t tr = 0u; tr < kTripletsPerFan; ++tr) {
                        if ((m1 & static_cast<uint8_t>(1u << tr)) != 0u && cur1 < s1_end) {
                            int8_t d0 = 0, d1 = 0, d2 = 0;
                            unpack_horner_b5_branchless(zlayer.horner_stream_s1[cur1++], d0, d1, d2);
                            const std::size_t off = f_col + static_cast<std::size_t>(tr) * 3u;
                            w1[off + 0u] = d0;
                            w1[off + 1u] = d1;
                            w1[off + 2u] = d2;
                        }
                    }

                    const uint8_t m2 = zlayer.fan_masks_s2[q_idx * kFansPerQuantum + f];
                    for (uint32_t tr = 0u; tr < kTripletsPerFan; ++tr) {
                        if ((m2 & static_cast<uint8_t>(1u << tr)) != 0u && cur2 < s2_end) {
                            int8_t d0 = 0, d1 = 0, d2 = 0;
                            unpack_horner_b5_branchless(zlayer.horner_stream_s2[cur2++], d0, d1, d2);
                            const std::size_t off = f_col + static_cast<std::size_t>(tr) * 3u;
                            w2[off + 0u] = d0;
                            w2[off + 1u] = d1;
                            w2[off + 2u] = d2;
                        }
                    }
                }
                w1[q_col + (kZvdQuantumCols - 1u)] = zlayer.pilots_s1[q_idx];
                w2[q_col + (kZvdQuantumCols - 1u)] = zlayer.pilots_s2[q_idx];

                if (audit_row) {
                    const float* ref_q = ref_base + r * kCols + q_col;
                    const double s1 = static_cast<double>(zlayer.block_scales[q_idx]);
                    for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                        const double vr = static_cast<double>(ref_q[i]);
                        const double vc = s1 * (static_cast<double>(w1[q_col + i]) +
                                                static_cast<double>(kResonanceStage2Alpha) * w2[q_col + i]);
                        dot += vr * vc;
                        norm_ref += vr * vr;
                        norm_rec += vc * vc;
                    }
                }
            }
        }
    }

    const double denom = std::sqrt(norm_ref) * std::sqrt(norm_rec);
    return (denom > 0.0) ? (dot / denom) : 0.0;
}

inline void fill_deterministic_activations(std::vector<float>& x,
                                           uint32_t tokens,
                                           uint32_t seed_salt) {
    const std::size_t total = static_cast<std::size_t>(tokens) * kCols;
    x.resize(total);
    for (std::size_t i = 0u; i < total; ++i) {
        const uint64_t h = (static_cast<uint64_t>(i) * 11400714819323198485ULL) ^
                           (static_cast<uint64_t>(seed_salt) * 2654435761ULL);
        const double u = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
        const double centered = (u * 2.0) - 1.0;
        const double envelope = (i % 17u == 0u) ? 2.5 : 0.45;
        x[i] = static_cast<float>(centered * envelope);
    }
}

struct GgmlQ8Runner {
    ggml_context* ctx{nullptr};
    std::vector<uint8_t> ctx_buf;
    std::vector<ggml_tensor*> weights;
    ggml_tensor* x_tensor{nullptr};
    std::vector<ggml_tensor*> outputs;
    ggml_cgraph* gf{nullptr};
    bool ok{false};

    GgmlQ8Runner(const DuelWeightBanks& banks, uint32_t tokens) {
        const std::size_t x_bytes = static_cast<std::size_t>(tokens) * kCols * sizeof(float);
        const std::size_t y_bytes = static_cast<std::size_t>(tokens) * kRows * sizeof(float);
        const std::size_t tensor_meta_bytes =
            (static_cast<std::size_t>(kNumLayers) * 2u + 4u) * ggml_tensor_overhead() +
            ggml_graph_overhead();
        const std::size_t slack_bytes = 64u * 1024u * 1024u;
        const std::size_t total_ctx_bytes =
            tensor_meta_bytes + banks.total_q8_bytes + x_bytes +
            static_cast<std::size_t>(kNumLayers) * y_bytes + slack_bytes;

        ctx_buf.resize(total_ctx_bytes);

        ggml_init_params params{};
        params.mem_size = ctx_buf.size();
        params.mem_buffer = ctx_buf.data();
        params.no_alloc = false;

        ctx = ggml_init(params);
        if (ctx == nullptr) {
            return;
        }

        // ggml_mul_mat(ctx, src0=weight[ne0=cols, ne1=rows], src1=x[ne0=cols, ne1=tokens])
        x_tensor = ggml_new_tensor_2d(ctx, GGML_TYPE_F32, kCols, tokens);
        if (x_tensor == nullptr || x_tensor->data == nullptr) {
            return;
        }

        weights.resize(kNumLayers, nullptr);
        outputs.resize(kNumLayers, nullptr);
        gf = ggml_new_graph_custom(ctx, kNumLayers * 4u + 16u, false);
        if (gf == nullptr) {
            return;
        }

        for (uint32_t l = 0u; l < kNumLayers; ++l) {
            ggml_tensor* w = ggml_new_tensor_2d(ctx, GGML_TYPE_Q8_0, kCols, kRows);
            if (w == nullptr || w->data == nullptr) {
                return;
            }
            std::memcpy(w->data,
                        banks.q8_data.data() + static_cast<std::size_t>(l) * banks.q8_layer_bytes,
                        banks.q8_layer_bytes);
            weights[l] = w;

            ggml_tensor* y = ggml_mul_mat(ctx, w, x_tensor);
            if (y == nullptr) {
                return;
            }
            outputs[l] = y;
            ggml_build_forward_expand(gf, y);
        }
        ok = true;
    }

    ~GgmlQ8Runner() {
        if (ctx != nullptr) {
            ggml_free(ctx);
        }
    }

    bool run_once(const float* x_f32,
                  uint32_t tokens,
                  int n_threads,
                  std::vector<float>& out_all_layers) const {
        if (!ok || ctx == nullptr || x_tensor == nullptr || x_tensor->data == nullptr || gf == nullptr) {
            return false;
        }

        const std::size_t x_bytes = static_cast<std::size_t>(tokens) * kCols * sizeof(float);
        std::memcpy(x_tensor->data, x_f32, x_bytes);

        const ggml_status st = ggml_graph_compute_with_ctx(ctx, gf, n_threads);
        if (st != GGML_STATUS_SUCCESS) {
            return false;
        }

        const std::size_t layer_out_elems = static_cast<std::size_t>(tokens) * kRows;
        out_all_layers.resize(static_cast<std::size_t>(kNumLayers) * layer_out_elems);

        for (uint32_t l = 0u; l < kNumLayers; ++l) {
            const ggml_tensor* y = outputs[l];
            if (y == nullptr || y->data == nullptr) {
                return false;
            }
            std::memcpy(out_all_layers.data() + static_cast<std::size_t>(l) * layer_out_elems,
                        y->data,
                        layer_out_elems * sizeof(float));
        }
        return true;
    }
};

struct BatchDuelReport {
    uint32_t tokens{0u};
    uint32_t reps{0u};
    double dt_a_sec{0.0};
    double dt_b_sec{0.0};
    double gops_a{0.0};
    double gops_b{0.0};
    double speedup{0.0};
    double energy_a_mj_tok{0.0};
    double energy_b_mj_tok{0.0};
    double energy_savings_pct{0.0};
    double min_layer_cosine{0.0};
    double final_layer_cosine{0.0};
    uint64_t checksum_guard{0u};
    bool ok{false};
};

inline BatchDuelReport run_batch_duel(const DuelWeightBanks& banks,
                                      uint32_t tokens,
                                      uint32_t reps,
                                      uint32_t seed_salt,
                                      int n_threads) {
    BatchDuelReport rep{};
    rep.tokens = tokens;
    rep.reps = reps;

    std::vector<float> x_f32;
    fill_deterministic_activations(x_f32, tokens, seed_salt);

    GgmlQ8Runner runner_a(banks, tokens);
    if (!runner_a.ok) {
        std::fprintf(stderr, "ERROR: failed to initialize ggml Q8_0 graph for tokens=%u\n", tokens);
        return rep;
    }

    const std::size_t layer_out_elems = static_cast<std::size_t>(tokens) * kRows;
    const std::size_t total_out_elems = static_cast<std::size_t>(kNumLayers) * layer_out_elems;
    std::vector<float> out_a(total_out_elems, 0.0f);
    std::vector<float> out_b(total_out_elems, 0.0f);

    // [A] Warmup (outside timer)
    if (!runner_a.run_once(x_f32.data(), tokens, n_threads, out_a)) {
        std::fprintf(stderr, "ERROR: ggml Q8_0 warmup failed for tokens=%u\n", tokens);
        return rep;
    }

    // [A] Timed loop (28/0 layers executed)
    const auto t0_a = Clock::now();
    for (uint32_t r = 0u; r < reps; ++r) {
        if (!runner_a.run_once(x_f32.data(), tokens, n_threads, out_a)) {
            return rep;
        }
    }
    const auto t1_a = Clock::now();
    rep.dt_a_sec = std::chrono::duration<double>(t1_a - t0_a).count() / static_cast<double>(reps);

    // Reusable zero-allocation workspace for [B] ZVD-62 across warmup and timed reps
    ActivationWorkspace ws{};
    ws.prepare_workspace(tokens, kCols);

    // [B] Warmup (outside timer)
    {
        const QuantizedActivations qact_warm =
            quantize_and_transpose_activations_345(x_f32.data(), tokens, kCols, ws, n_threads);
        for (uint32_t l = 0u; l < kNumLayers; ++l) {
            compute_zvd_layer_batch(
                banks.zvd_layers[l],
                qact_warm,
                tokens,
                out_b.data() + static_cast<std::size_t>(l) * layer_out_elems,
                n_threads);
        }
    }

    // [B] Timed loop (strictly includes quantize_and_transpose_activations_345 per rep, 0 heap allocs)
    const auto t0_b = Clock::now();
    for (uint32_t r = 0u; r < reps; ++r) {
        const QuantizedActivations qact =
            quantize_and_transpose_activations_345(x_f32.data(), tokens, kCols, ws, n_threads);
        for (uint32_t l = 0u; l < kNumLayers; ++l) {
            compute_zvd_layer_batch(
                banks.zvd_layers[l],
                qact,
                tokens,
                out_b.data() + static_cast<std::size_t>(l) * layer_out_elems,
                n_threads);
        }
    }
    const auto t1_b = Clock::now();
    rep.dt_b_sec = std::chrono::duration<double>(t1_b - t0_b).count() / static_cast<double>(reps);

    // Cosine similarity across all 28 layers
    double min_cos = 1.0;
    for (uint32_t l = 0u; l < kNumLayers; ++l) {
        const std::size_t off = static_cast<std::size_t>(l) * layer_out_elems;
        const double c = compute_cosine_similarity(out_a.data() + off, out_b.data() + off, layer_out_elems);
        if (c < min_cos) {
            min_cos = c;
        }
    }
    const std::size_t last_off = static_cast<std::size_t>(kNumLayers - 1u) * layer_out_elems;
    rep.min_layer_cosine = min_cos;
    rep.final_layer_cosine =
        compute_cosine_similarity(out_a.data() + last_off, out_b.data() + last_off, layer_out_elems);

    // Unified Effective GOPS (dense nominal 28-layer down_proj FLOPs)
    const double total_ops =
        static_cast<double>(kNumLayers) * 2.0 *
        static_cast<double>(tokens) *
        static_cast<double>(kRows) *
        static_cast<double>(kCols);
    rep.gops_a = (rep.dt_a_sec > 0.0) ? (total_ops / (rep.dt_a_sec * 1e9)) : 0.0;
    rep.gops_b = (rep.dt_b_sec > 0.0) ? (total_ops / (rep.dt_b_sec * 1e9)) : 0.0;
    rep.speedup = (rep.dt_b_sec > 0.0) ? (rep.dt_a_sec / rep.dt_b_sec) : 0.0;

    // Deterministic analytical energy model (RAPL-independent)
    const uint64_t act_bytes = static_cast<uint64_t>(tokens) * kCols * sizeof(float);
    const uint64_t dram_a = banks.total_q8_bytes + act_bytes;
    const uint64_t dram_b = banks.total_zvd_bytes + act_bytes;
    rep.energy_a_mj_tok = compute_energy_mj_per_token(n_threads, rep.dt_a_sec, dram_a, tokens);
    rep.energy_b_mj_tok = compute_energy_mj_per_token(n_threads, rep.dt_b_sec, dram_b, tokens);
    rep.energy_savings_pct =
        (rep.energy_a_mj_tok > 0.0)
            ? ((rep.energy_a_mj_tok - rep.energy_b_mj_tok) / rep.energy_a_mj_tok) * 100.0
            : 0.0;

    uint64_t sum_bits = 0u;
    for (std::size_t i = 0u; i < total_out_elems; i += 4096u) {
        uint32_t ba = 0u, bb = 0u;
        std::memcpy(&ba, out_a.data() + i, sizeof(uint32_t));
        std::memcpy(&bb, out_b.data() + i, sizeof(uint32_t));
        sum_bits ^= (static_cast<uint64_t>(ba) << 32) ^ static_cast<uint64_t>(bb);
    }
    rep.checksum_guard = compiler_barrier_u64(sum_bits);
    rep.ok = true;
    return rep;
}

} // namespace detail

} // namespace zvd_qwen25_duel

int main() {
    using namespace zvd_qwen25_duel;

    ggml_cpu_init();

    const int n_threads = get_bench_threads();
    std::printf("[INIT] Threads (clamped 1..2): %d | Layers: %u (%ux%u)\n",
                n_threads, kNumLayers, kRows, kCols);

    DuelWeightBanks banks = load_and_pack_banks("qwen25_downproj_28L_fp16.bin", n_threads);
    if (!banks.loaded_ok || banks.zvd_layers.size() != kNumLayers) {
        std::printf("ALL_ZVD_QWEN25_HONEST_DUEL_PASSED=0\n");
        return 1;
    }

    uint32_t kirchhoff_pass = 0u;
    for (uint32_t l = 0u; l < kNumLayers; ++l) {
        if (verify_kirchhoff_ii_layer_audit(banks.zvd_layers[l])) {
            ++kirchhoff_pass;
        }
    }

    const double head_cos = detail::compute_head_weight_cosine(banks);
    const double q8_mib = static_cast<double>(banks.total_q8_bytes) / (1024.0 * 1024.0);
    const double zvd_mib = static_cast<double>(banks.total_zvd_bytes) / (1024.0 * 1024.0);
    const double ratio = (zvd_mib > 0.0) ? (q8_mib / zvd_mib) : 0.0;
    const double total_fans = static_cast<double>(banks.total_triplets) / 3.0;
    const double skipped_pct =
        (total_fans > 0.0)
            ? (static_cast<double>(banks.skipped_vacuum_fans + banks.skipped_kirchhoff_fans) /
               total_fans) * 100.0
            : 0.0;

    std::printf("[AUDIT] Kirchhoff-II: %u/%u PASS | Head Weight Cosine: %.6f\n",
                kirchhoff_pass, kNumLayers, head_cos);
    std::printf("[MEMORY] Q8_0: %.2f MiB | \033[1;31mZVD-62\033[0m: %.2f MiB | Ratio: %.2fx | Skipped Fans: %.2f%%\n",
                q8_mib, zvd_mib, ratio, skipped_pct);

    const detail::BatchDuelReport rep_256 = detail::run_batch_duel(banks, 256u, 6u, 101u, n_threads);
    const detail::BatchDuelReport rep_512 = detail::run_batch_duel(banks, 512u, 4u, 202u, n_threads);

    auto print_rep = [](const detail::BatchDuelReport& r) {
        std::printf(
            "[DUEL T=%u reps=%u Exec/Skip: 28/0] A=%.4fs (%.2f GOPS, %.3f mJ/tok) | "
            "\033[1;31mZVD=%.4fs (%.2f GOPS, %.3f mJ/tok)\033[0m | Speedup=%.2fx | EnergySave=%.2f%% | "
            "MinCos=%.6f FinalCos=%.6f Guard=0x%llx\n",
            r.tokens, r.reps, r.dt_a_sec, r.gops_a, r.energy_a_mj_tok,
            r.dt_b_sec, r.gops_b, r.energy_b_mj_tok, r.speedup, r.energy_savings_pct,
            r.min_layer_cosine, r.final_layer_cosine,
            static_cast<unsigned long long>(r.checksum_guard));
    };

    print_rep(rep_256);
    print_rep(rep_512);

    const bool gates_ok =
        banks.loaded_ok &&
        (kirchhoff_pass == kNumLayers) &&
        rep_256.ok && rep_512.ok &&
        (rep_256.min_layer_cosine >= 0.990) &&
        (rep_512.min_layer_cosine >= 0.990) &&
        (rep_256.speedup >= 2.0) &&
        (rep_512.speedup >= 2.0) &&
        (rep_256.energy_savings_pct > 50.0) &&
        (rep_512.energy_savings_pct > 50.0);

    const uint64_t final_guard = compiler_barrier_u64(
        rep_256.checksum_guard ^ rep_512.checksum_guard ^ static_cast<uint64_t>(kirchhoff_pass));
    std::printf("[GUARD] Final Barrier: 0x%llx\n", static_cast<unsigned long long>(final_guard));
    std::printf("ALL_ZVD_QWEN25_HONEST_DUEL_PASSED=%d\n", gates_ok ? 1 : 0);

    return gates_ok ? 0 : 1;
}

// === END OF SECTION 3 ===
