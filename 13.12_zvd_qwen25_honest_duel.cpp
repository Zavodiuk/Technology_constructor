/* =============================================================================
 *  PROJECT:    ZVD-62 QWEN2.5-1.5B HONEST DUEL OVER OFFICIAL LLAMA.CPP (GGML)
 *  FILENAME:   zvd_qwen25_honest_duel.cpp
 *  VERSION:    2026.12-V1.0-HONEST-DUEL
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
// SECTION 1: FP16 BANK LOADER & SYMMETRIC WEIGHT PACKERS ([A] Q8_0 / [B] ZVD-62)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

inline constexpr uint64_t kExpectedFp16FileBytes =
    16ULL + static_cast<uint64_t>(kNumLayers) * kRows * kCols * sizeof(uint16_t);
inline constexpr uint32_t kHeadRowsAudit = 64u;
inline constexpr uint32_t kFansPerQuantum = 7u;     // 7 * 9 = 63 (Z_63)
inline constexpr uint32_t kCellsPerFan = 9u;        // 3 Horner triplets per fan
inline constexpr uint32_t kTripletsPerFan = 3u;     // 9 cells -> 3 bytes per active fan

struct ZvdLayerBank {
    uint32_t rows{kRows};
    uint32_t cols{kCols};
    uint32_t quants_per_row{kCols / kZvdQuantumCols}; // 140

    // Legacy / compatibility ZVD-62 fields for Sections 2A, 2B, and 3
    std::vector<uint64_t> row_stream_offsets;         // size: rows + 1
    std::vector<uint8_t> horner_stream;               // 3 bytes per set bit in fan_masks (Q1 layer)
    std::vector<uint8_t> fan_masks;                   // 7-bit mask per quantum (1 bit/fan)
    std::vector<int8_t> kirchhoff_pilots;             // 64th pilot cell per quantum (Q1)
    std::vector<int32_t> row_kirchhoff_sums;          // Kirchhoff-II active-row balance audit (Q1)
    std::vector<float> block_scales;                  // rows * quants_per_row (3.0f * s_base)

    // Bhaskara 3:1 + ZVD-62 folded 3-bit stream & 64-bit non-zero masks
    // Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
    // Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
    std::vector<uint64_t> nz_masks;                   // [rows * quants_per_row] 64-bit active mask
    std::vector<uint8_t> bhaskara_stream_3b;          // packed 3-bit codes (0..7) for non-zero W_int
    std::vector<int32_t> row_bhaskara_kirchhoff_sums; // [rows] exact sum of folded W_int per row
    uint64_t bhaskara_stream_bits{0u};

    uint64_t packed_bytes{0u};
    uint64_t total_triplets{0u};
    uint64_t skipped_vacuum_fans{0u};
    uint64_t skipped_kirchhoff_fans{0u};
};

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
    std::vector<ZvdLayerBank> zvd_layers;             // [B] ZVD-62 (Z_64 = 63 + 1 pilot)
    std::vector<float> ref_fp32_head;                 // num_layers * 64 * cols
};

namespace detail {

// Horner-Zavodiuk polynomial: ((w0+2)*5 + (w1+2))*5 + (w2+2) in [0..124]
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline uint8_t encode_horner_b5(int w0, int w1, int w2) noexcept {
    const uint32_t u0 = static_cast<uint32_t>(std::clamp(w0, -2, 2) + 2);
    const uint32_t u1 = static_cast<uint32_t>(std::clamp(w1, -2, 2) + 2);
    const uint32_t u2 = static_cast<uint32_t>(std::clamp(w2, -2, 2) + 2);
    return static_cast<uint8_t>((u0 * 5u + u1) * 5u + u2);
}

// Kirchhoff-II balanced low-energy fan check (9 -> 3 -> 1 cascade)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline bool is_kirchhoff_ii_balanced_fan(const int8_t* fan9) noexcept {
    int sum = 0;
    int l1 = 0;
    for (uint32_t i = 0u; i < kCellsPerFan; ++i) {
        const int v = static_cast<int>(fan9[i]);
        sum += v;
        l1 += std::abs(v);
    }
    return (sum == 0) && (l1 <= 2);
}

// Bhaskara-Zavodiuk 3:1 folded integer mapping & deterministic 3-bit code [0..7]
// Levels mapped: {-6, -4, -3, -1, +1, +3, +4, +6}; +/-5 -> +/-6, +/-2 -> +/-3
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline uint8_t encode_bhaskara_3b(int w_folded) noexcept {
    const int clamped = std::clamp(w_folded, -6, 6);
    switch (clamped) {
        case -6:
        case -5: return 0u; // -6
        case -4: return 1u; // -4
        case -3:
        case -2: return 2u; // -3
        case -1: return 3u; // -1
        case  1: return 4u; // +1
        case  2:
        case  3: return 5u; // +3
        case  4: return 6u; // +4
        case  5:
        case  6: return 7u; // +6
        default: return 3u;
    }
}

inline float quantile_abs_035(const float* src,
                              std::size_t n,
                              std::array<float, kZvdQuantumCols>& scratch) noexcept {
    if (n == 0u) {
        return 0.0f;
    }
    const std::size_t count = std::min<std::size_t>(n, kZvdQuantumCols);
    for (std::size_t i = 0u; i < count; ++i) {
        scratch[i] = std::fabs(src[i]);
    }
    const std::size_t k = (count * 35u) / 100u;
    std::nth_element(scratch.begin(),
                     scratch.begin() + static_cast<std::ptrdiff_t>(k),
                     scratch.begin() + static_cast<std::ptrdiff_t>(count));
    return scratch[k];
}

} // namespace detail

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

        // Simulation 5: ZVD-62 pentary Q1 + Bhaskara 3:1 residual folding + nz_masks
        // Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
        // Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
        ZvdLayerBank& zlayer = banks.zvd_layers[l];
        const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);
        zlayer.row_stream_offsets.assign(static_cast<std::size_t>(kRows) + 1u, 0u);
        zlayer.fan_masks.assign(static_cast<std::size_t>(kRows) * quants_per_row, 0u);
        zlayer.kirchhoff_pilots.assign(static_cast<std::size_t>(kRows) * quants_per_row, 0);
        zlayer.row_kirchhoff_sums.assign(kRows, 0);
        zlayer.block_scales.assign(static_cast<std::size_t>(kRows) * quants_per_row, 1.0f);
        zlayer.nz_masks.assign(static_cast<std::size_t>(kRows) * quants_per_row, 0u);
        zlayer.row_bhaskara_kirchhoff_sums.assign(kRows, 0);

        std::vector<std::vector<uint8_t>> row_streams(kRows);
        std::vector<std::vector<uint8_t>> row_bhaskara_codes(kRows);
        std::vector<uint64_t> row_triplets(kRows, 0u);
        std::vector<uint64_t> row_vac_skip(kRows, 0u);
        std::vector<uint64_t> row_k_skip(kRows, 0u);

#pragma omp parallel for schedule(static) num_threads(n_threads)
        for (uint32_t r = 0u; r < kRows; ++r) {
            const float* w_row = layer_f32.data() + static_cast<std::size_t>(r) * kCols;
            std::array<float, kZvdQuantumCols> q_scratch{};
            int32_t row_sum_q1 = 0;
            int32_t row_sum_bhaskara = 0;

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_base = q * kZvdQuantumCols;
                const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
                const float tau1 = detail::quantile_abs_035(w_row + q_base, kZvdQuantumCols, q_scratch);

                double sum_nz_abs = 0.0;
                std::size_t nz_cnt = 0u;
                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const float av = std::fabs(w_row[q_base + i]);
                    if (av > tau1) {
                        sum_nz_abs += static_cast<double>(av);
                        ++nz_cnt;
                    }
                }
                const float mean_nz_abs = (nz_cnt > 0u)
                    ? static_cast<float>(sum_nz_abs / static_cast<double>(nz_cnt))
                    : std::max(tau1, 1e-8f);
                const float s1_init = std::max(mean_nz_abs / 1.45f, 1e-8f);
                const float s2_init = s1_init / 3.0f;
                const float mid_thresh = 0.5f * (tau1 + 2.0f * s1_init);

                std::array<int8_t, kZvdQuantumCols> q1{};
                std::array<int, kZvdQuantumCols> w_folded{};
                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const float v = w_row[q_base + i];
                    const float av = std::fabs(v);

                    int q1_i = 0;
                    if (av > tau1) {
                        const int mag = (av >= mid_thresh) ? 2 : 1;
                        q1_i = (v < 0.0f) ? -mag : mag;
                    }
                    q1[i] = static_cast<int8_t>(q1_i);

                    // Residual after Q1: R_i = W_i - s1 * Q1_i
                    const float r_i = v - s1_init * static_cast<float>(q1_i);
                    int q2_i = 0;
                    if (std::fabs(r_i) > 0.5f * s2_init) {
                        q2_i = (r_i < 0.0f) ? -1 : 1;
                        // Prevent crossing outside [-7, +7] fold bounds
                        if (q1_i == 2 && q2_i > 0) {
                            q2_i = 0;
                        } else if (q1_i == -2 && q2_i < 0) {
                            q2_i = 0;
                        }
                    }

                    const int w_int = 3 * q1_i + q2_i;
                    w_folded[i] = w_int;
                }

                // Analytical MMSE quantum scale for folded W_int = 3*Q1 + Q2
                // Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
                // Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
                double sum_abs_ww = 0.0;
                double sum_w_sq = 0.0;
                uint64_t nz_mask = 0u;
                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const int wi = w_folded[i];
                    if (wi != 0) {
                        nz_mask |= (1ULL << i);
                        const float av = std::fabs(w_row[q_base + i]);
                        sum_abs_ww += static_cast<double>(av) * static_cast<double>(std::abs(wi));
                        sum_w_sq += static_cast<double>(wi) * static_cast<double>(wi);
                        row_bhaskara_codes[r].push_back(detail::encode_bhaskara_3b(wi));
                        row_sum_bhaskara += wi;
                    }
                }
                zlayer.nz_masks[q_idx] = nz_mask;

                const double s_base = (sum_w_sq > 0.0)
                    ? std::max(sum_abs_ww / sum_w_sq, 1e-12)
                    : 1e-12;
                zlayer.block_scales[q_idx] = static_cast<float>(3.0 * s_base);

                // 64th pilot element (Kirchhoff audit anchor) from Q1
                const int8_t pilot = q1[kZvdQuantumCols - 1u];
                zlayer.kirchhoff_pilots[q_idx] = pilot;
                row_sum_q1 += static_cast<int32_t>(pilot);

                uint8_t fan_mask = 0u;
                for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
                    const int8_t* fan_ptr = q1.data() + static_cast<std::size_t>(f) * kCellsPerFan;

                    if (detail::is_kirchhoff_ii_balanced_fan(fan_ptr)) {
                        ++row_k_skip[r];
                        continue;
                    }

                    std::array<uint8_t, kTripletsPerFan> fan_codes{};
                    bool fan_active = false;
                    for (uint32_t t = 0u; t < kTripletsPerFan; ++t) {
                        const std::size_t off = static_cast<std::size_t>(t) * 3u;
                        const uint8_t code = detail::encode_horner_b5(
                            fan_ptr[off + 0u], fan_ptr[off + 1u], fan_ptr[off + 2u]);
                        fan_codes[t] = code;
                        ++row_triplets[r];
                        if (code != kVacuumCenter) {
                            fan_active = true;
                        }
                    }

                    if (!fan_active) {
                        ++row_vac_skip[r];
                        continue;
                    }

                    for (uint32_t i = 0u; i < kCellsPerFan; ++i) {
                        row_sum_q1 += static_cast<int32_t>(fan_ptr[i]);
                    }
                    fan_mask |= static_cast<uint8_t>(1u << f);
                    row_streams[r].insert(row_streams[r].end(), fan_codes.begin(), fan_codes.end());
                }
                zlayer.fan_masks[q_idx] = fan_mask;
            }
            zlayer.row_kirchhoff_sums[r] = row_sum_q1;
            zlayer.row_bhaskara_kirchhoff_sums[r] = row_sum_bhaskara;
        }

        uint64_t stream_cursor = 0u;
        for (uint32_t r = 0u; r < kRows; ++r) {
            zlayer.row_stream_offsets[r] = stream_cursor;
            stream_cursor += static_cast<uint64_t>(row_streams[r].size());
            zlayer.total_triplets += row_triplets[r];
            zlayer.skipped_vacuum_fans += row_vac_skip[r];
            zlayer.skipped_kirchhoff_fans += row_k_skip[r];
        }
        zlayer.row_stream_offsets[kRows] = stream_cursor;
        zlayer.horner_stream.reserve(static_cast<std::size_t>(stream_cursor));
        for (uint32_t r = 0u; r < kRows; ++r) {
            zlayer.horner_stream.insert(zlayer.horner_stream.end(),
                                        row_streams[r].begin(),
                                        row_streams[r].end());
        }

        // Bit-pack 3-bit Bhaskara codes into bhaskara_stream_3b
        uint32_t bit_buf = 0u;
        uint32_t bit_cnt = 0u;
        uint64_t total_bits = 0u;
        zlayer.bhaskara_stream_3b.clear();
        for (uint32_t r = 0u; r < kRows; ++r) {
            for (uint8_t code3 : row_bhaskara_codes[r]) {
                bit_buf |= static_cast<uint32_t>(code3 & 0x7u) << bit_cnt;
                bit_cnt += 3u;
                total_bits += 3u;
                while (bit_cnt >= 8u) {
                    zlayer.bhaskara_stream_3b.push_back(static_cast<uint8_t>(bit_buf & 0xFFu));
                    bit_buf >>= 8u;
                    bit_cnt -= 8u;
                }
            }
        }
        if (bit_cnt > 0u) {
            zlayer.bhaskara_stream_3b.push_back(static_cast<uint8_t>(bit_buf & 0xFFu));
        }
        zlayer.bhaskara_stream_bits = total_bits;

        zlayer.packed_bytes =
            zlayer.row_stream_offsets.size() * sizeof(uint64_t) +
            zlayer.horner_stream.size() * sizeof(uint8_t) +
            zlayer.fan_masks.size() * sizeof(uint8_t) +
            zlayer.kirchhoff_pilots.size() * sizeof(int8_t) +
            zlayer.row_kirchhoff_sums.size() * sizeof(int32_t) +
            zlayer.block_scales.size() * sizeof(float) +
            zlayer.nz_masks.size() * sizeof(uint64_t) +
            zlayer.bhaskara_stream_3b.size() * sizeof(uint8_t) +
            zlayer.row_bhaskara_kirchhoff_sums.size() * sizeof(int32_t);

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
// SECTION 2A: L1D-TILED (64-TOKEN) LGZ 3:4:5 QUANTIZER & BHASKARA-ZVD PRIMITIVES
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

inline constexpr uint32_t kBatchTile = 64u;

struct QuantizedActivations {
    uint32_t tokens{0u};
    uint32_t cols{kCols};
    uint32_t batch_tile{kBatchTile};
    uint32_t num_tiles{0u};

    std::vector<int8_t> col_major_q8;     // [cols * tokens], symmetric [-127..127]
    std::vector<uint8_t> tile_pair_u_x;   // [num_tiles * (cols / 2) * kBatchTile * 2], ^ 0x80u
    std::vector<float> act_scales;        // [tokens]
    std::vector<uint8_t> col_has_nonzero; // [cols], 1 if column is non-zero across batch
};

// Egyptian triangle 3:4:5 sqrt-free norm & LGZ 3:4:5 L1d-tiled quantizer
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline QuantizedActivations quantize_and_transpose_activations_345(
    const float* x_row_major,
    uint32_t tokens,
    uint32_t cols,
    int n_threads = 2) {
    QuantizedActivations out{};
    out.tokens = tokens;
    out.cols = cols;
    out.batch_tile = kBatchTile;
    if (x_row_major == nullptr || tokens == 0u || cols == 0u) {
        return out;
    }

    const std::size_t n_tokens = static_cast<std::size_t>(tokens);
    const std::size_t n_cols = static_cast<std::size_t>(cols);
    const std::size_t col_pairs = n_cols / 2u;
    const uint32_t num_tiles = (tokens + kBatchTile - 1u) / kBatchTile;
    out.num_tiles = num_tiles;

    out.col_major_q8.assign(n_cols * n_tokens, 0);
    out.tile_pair_u_x.assign(
        static_cast<std::size_t>(num_tiles) * col_pairs * kBatchTile * 2u, 0x80u);
    out.act_scales.assign(n_tokens, 1.0f);
    out.col_has_nonzero.assign(n_cols, 0u);

    std::vector<int8_t> token_q(n_tokens * n_cols, 0);
    const int threads_clamped = (n_threads < 1) ? 1 : ((n_threads > 2) ? 2 : n_threads);

#pragma omp parallel for schedule(static) num_threads(threads_clamped)
    for (uint32_t t = 0u; t < tokens; ++t) {
        const float* row = x_row_major + static_cast<std::size_t>(t) * n_cols;

        // Single-pass sqrt-free Egyptian 3:4:5 legs (0.6^2 + 0.8^2 = 1.0)
        double leg3_sq_sum = 0.0;
        double leg4_sq_sum = 0.0;
        float max_abs = 1e-8f;

#if defined(__AVX2__)
        __m256 v_max = _mm256_setzero_ps();
        const __m256 v_sign_mask = _mm256_castsi256_ps(_mm256_set1_epi32(0x7FFFFFFF));
        std::size_t c_vec = 0u;
        for (; c_vec + 8u <= n_cols; c_vec += 8u) {
            const __m256 xv = _mm256_loadu_ps(row + c_vec);
            const __m256 av = _mm256_and_ps(xv, v_sign_mask);
            v_max = _mm256_max_ps(v_max, av);
        }
        alignas(32) float max_lanes[8];
        _mm256_store_ps(max_lanes, v_max);
        for (int i = 0; i < 8; ++i) {
            if (max_lanes[i] > max_abs) {
                max_abs = max_lanes[i];
            }
        }
#endif
        for (std::size_t i = 0u; i < n_cols; ++i) {
            const float av = std::fabs(row[i]);
            if (av > max_abs) {
                max_abs = av;
            }
            if ((i & 1u) == 0u) {
                leg3_sq_sum += 0.36 * static_cast<double>(av) * static_cast<double>(av);
            } else {
                leg4_sq_sum += 0.64 * static_cast<double>(av) * static_cast<double>(av);
            }
        }

        const double hyp_proxy = leg3_sq_sum + leg4_sq_sum;
        const double rms_proxy = std::sqrt(hyp_proxy / static_cast<double>(n_cols));

        // LGZ 3:4:5 near-zero vacuum corridor without stripping signal energy
        const float tau_x = static_cast<float>(rms_proxy * 0.08);
        const float scale = std::max(max_abs / 127.0f, 1e-8f);
        const float inv_scale = 1.0f / scale;
        out.act_scales[t] = scale;

        int8_t* dst_row = token_q.data() + static_cast<std::size_t>(t) * n_cols;

        // Cascade skip: 9-cell fan near-zero vacuum check before per-element quant
        std::size_t idx = 0u;
        for (; idx + 9u <= n_cols; idx += 9u) {
            float fan_max = 0.0f;
            for (std::size_t k = 0u; k < 9u; ++k) {
                const float av = std::fabs(row[idx + k]);
                if (av > fan_max) {
                    fan_max = av;
                }
            }
            if (fan_max <= tau_x) {
                std::memset(dst_row + idx, 0, 9u);
                continue;
            }
            for (std::size_t k = 0u; k < 9u; ++k) {
                const float v = row[idx + k];
                if (std::fabs(v) <= tau_x) {
                    dst_row[idx + k] = 0;
                } else {
                    const long q_val = std::clamp(std::lround(v * inv_scale), -127L, 127L);
                    dst_row[idx + k] = static_cast<int8_t>(q_val);
                }
            }
        }
        for (; idx < n_cols; ++idx) {
            const float v = row[idx];
            if (std::fabs(v) <= tau_x) {
                dst_row[idx] = 0;
            } else {
                const long q_val = std::clamp(std::lround(v * inv_scale), -127L, 127L);
                dst_row[idx] = static_cast<int8_t>(q_val);
            }
        }
    }

#pragma omp parallel for schedule(static) num_threads(threads_clamped)
    for (uint32_t c = 0u; c < cols; ++c) {
        uint8_t nz = 0u;
        int8_t* dst_col = out.col_major_q8.data() + static_cast<std::size_t>(c) * n_tokens;
        for (std::size_t t = 0u; t < n_tokens; ++t) {
            const int8_t qv = token_q[t * n_cols + c];
            dst_col[t] = qv;
            if (qv != 0) {
                nz = 1u;
            }
        }
        out.col_has_nonzero[c] = nz;
    }

#pragma omp parallel for schedule(static) num_threads(threads_clamped)
    for (uint32_t bt = 0u; bt < num_tiles; ++bt) {
        const uint32_t t_start = bt * kBatchTile;
        const uint32_t t_count = std::min<uint32_t>(tokens - t_start, kBatchTile);
        uint8_t* tile_base = out.tile_pair_u_x.data() +
            static_cast<std::size_t>(bt) * col_pairs * kBatchTile * 2u;

        for (std::size_t p = 0u; p < col_pairs; ++p) {
            const std::size_t c0 = p * 2u;
            uint8_t* dst_pair = tile_base + p * kBatchTile * 2u;
            for (uint32_t ti = 0u; ti < t_count; ++ti) {
                const std::size_t src_off = static_cast<std::size_t>(t_start + ti) * n_cols + c0;
                const uint8_t u0 = static_cast<uint8_t>(token_q[src_off + 0u]) ^ 0x80u;
                const uint8_t u1 = static_cast<uint8_t>(token_q[src_off + 1u]) ^ 0x80u;
                dst_pair[ti * 2u + 0u] = u0;
                dst_pair[ti * 2u + 1u] = u1;
            }
            for (uint32_t ti = t_count; ti < kBatchTile; ++ti) {
                dst_pair[ti * 2u + 0u] = 0x80u;
                dst_pair[ti * 2u + 1u] = 0x80u;
            }
        }
    }

    return out;
}

namespace detail {

// Lukasiewicz-Godel-Zavodiuk branchless unpack (no DIV/MOD/LUT)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void unpack_horner_b5_branchless(uint8_t b,
                                         uint8_t& u0,
                                         uint8_t& u1,
                                         uint8_t& u2) noexcept {
    const uint32_t x = static_cast<uint32_t>(b);
    const uint32_t q0 = (x * 41u) >> 10;
    const uint32_t r0 = x - 25u * q0;
    const uint32_t q1 = (r0 * 52u) >> 8;
    const uint32_t r1 = r0 - 5u * q1;
    u0 = static_cast<uint8_t>(q0);
    u1 = static_cast<uint8_t>(q1);
    u2 = static_cast<uint8_t>(r1);
}

// Register-resident Bhaskara-Zavodiuk 3-bit code [0..7] -> {-6,-4,-3,-1,+1,+3,+4,+6}
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline int8_t decode_bhaskara_3b_to_weight(uint8_t code3) noexcept {
    // Packed 8x int8_t LUT in a 64-bit register constant (no global memory load)
    constexpr uint64_t kLut64 =
        (static_cast<uint64_t>(static_cast<uint8_t>(-6))      ) |
        (static_cast<uint64_t>(static_cast<uint8_t>(-4)) <<  8) |
        (static_cast<uint64_t>(static_cast<uint8_t>(-3)) << 16) |
        (static_cast<uint64_t>(static_cast<uint8_t>(-1)) << 24) |
        (static_cast<uint64_t>(static_cast<uint8_t>( 1)) << 32) |
        (static_cast<uint64_t>(static_cast<uint8_t>( 3)) << 40) |
        (static_cast<uint64_t>(static_cast<uint8_t>( 4)) << 48) |
        (static_cast<uint64_t>(static_cast<uint8_t>( 6)) << 56);
    const uint32_t shift = static_cast<uint32_t>(code3 & 0x7u) * 8u;
    return static_cast<int8_t>((kLut64 >> shift) & 0xFFu);
}

#if defined(__AVX2__)
// 64-token L1d-tile resident AVX2 pair-column primitive (_mm256_maddubs_epi16 + adds_epi16)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void ymm_maddubs_tile64_pair(const uint8_t* tile_pair_u_x,
                                    int8_t w0,
                                    int8_t w1,
                                    __m256i acc_i16[4]) noexcept {
    const uint16_t packed_w =
        static_cast<uint16_t>(static_cast<uint8_t>(w0)) |
        static_cast<uint16_t>(static_cast<uint8_t>(w1) << 8);
    const __m256i v_w = _mm256_set1_epi16(static_cast<int16_t>(packed_w));

    for (uint32_t i = 0u; i < 4u; ++i) {
        const __m256i v_u = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(tile_pair_u_x + static_cast<std::size_t>(i) * 32u));
        const __m256i prod_i16 = _mm256_maddubs_epi16(v_u, v_w);
        acc_i16[i] = _mm256_adds_epi16(acc_i16[i], prod_i16);
    }
}
#endif

} // namespace detail

} // namespace zvd_qwen25_duel

// === END OF SECTION 2A ===
// ============================================================================
// SECTION 2B: KIRCHHOFF-II AUDIT & L1D-TILED BHASKARA-ZVD AVX2 KERNEL
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

namespace detail {

// Read a 3-bit code from packed LSB-first bit stream starting at bit_offset
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline uint8_t read_bhaskara_code3(const uint8_t* stream, uint64_t bit_offset) noexcept {
    const std::size_t byte_idx = static_cast<std::size_t>(bit_offset >> 3);
    const uint32_t bit_shift = static_cast<uint32_t>(bit_offset & 7u);
    uint32_t word = static_cast<uint32_t>(stream[byte_idx]);
    if (bit_shift > 5u) {
        word |= static_cast<uint32_t>(stream[byte_idx + 1u]) << 8;
    }
    return static_cast<uint8_t>((word >> bit_shift) & 0x7u);
}

} // namespace detail

inline bool verify_kirchhoff_ii_layer_audit(const ZvdLayerBank& zlayer) noexcept {
    if (zlayer.row_kirchhoff_sums.size() != zlayer.rows) {
        return false;
    }

    const uint32_t audit_rows = std::min<uint32_t>(zlayer.rows, kHeadRowsAudit);
    const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);

    for (uint32_t r = 0u; r < zlayer.rows; ++r) {
        if (zlayer.row_stream_offsets[r + 1u] < zlayer.row_stream_offsets[r]) {
            return false;
        }
    }

    // Compute bit offsets for audited rows in bhaskara_stream_3b
    const bool has_bhaskara =
        (zlayer.nz_masks.size() == static_cast<std::size_t>(zlayer.rows) * quants_per_row) &&
        (zlayer.row_bhaskara_kirchhoff_sums.size() == zlayer.rows) &&
        !zlayer.bhaskara_stream_3b.empty();

    uint64_t bit_cursor = 0u;
    for (uint32_t r = 0u; r < audit_rows; ++r) {
        // 1. Legacy Q1 Kirchhoff-II audit
        const uint8_t* stream_ptr = zlayer.horner_stream.data() + zlayer.row_stream_offsets[r];
        const uint8_t* stream_end = zlayer.horner_stream.data() + zlayer.row_stream_offsets[r + 1u];
        int32_t unpacked_sum = 0;

        for (std::size_t q = 0u; q < quants_per_row; ++q) {
            const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
            unpacked_sum += static_cast<int32_t>(zlayer.kirchhoff_pilots[q_idx]);

            uint32_t rem_mask = static_cast<uint32_t>(zlayer.fan_masks[q_idx]) & 0x7Fu;
            while (rem_mask != 0u) {
                rem_mask &= (rem_mask - 1u);
                if (stream_ptr + kTripletsPerFan > stream_end) {
                    return false;
                }
                for (uint32_t sub = 0u; sub < kTripletsPerFan; ++sub) {
                    const uint8_t code = stream_ptr[sub];
                    if (code == kVacuumCenter) {
                        continue;
                    }
                    uint8_t u0 = 0u, u1 = 0u, u2 = 0u;
                    detail::unpack_horner_b5_branchless(code, u0, u1, u2);
                    unpacked_sum += static_cast<int32_t>(u0) - 2;
                    unpacked_sum += static_cast<int32_t>(u1) - 2;
                    unpacked_sum += static_cast<int32_t>(u2) - 2;
                }
                stream_ptr += kTripletsPerFan;
            }
        }

        if (stream_ptr != stream_end) {
            return false;
        }
        if (unpacked_sum != zlayer.row_kirchhoff_sums[r]) {
            return false;
        }

        // 2. Bhaskara 3:1 folded Kirchhoff-II sum audit via nz_masks + bhaskara_stream_3b
        if (has_bhaskara) {
            int32_t bhaskara_sum = 0;
            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
                uint64_t mask = zlayer.nz_masks[q_idx];
                while (mask != 0u) {
                    mask &= (mask - 1u);
                    const uint64_t max_bits = static_cast<uint64_t>(zlayer.bhaskara_stream_3b.size()) * 8u;
                    if (bit_cursor + 3u > max_bits) {
                        return false;
                    }
                    const uint8_t code3 = detail::read_bhaskara_code3(
                        zlayer.bhaskara_stream_3b.data(), bit_cursor);
                    bhaskara_sum += static_cast<int32_t>(detail::decode_bhaskara_3b_to_weight(code3));
                    bit_cursor += 3u;
                }
            }
            if (bhaskara_sum != zlayer.row_bhaskara_kirchhoff_sums[r]) {
                return false;
            }
        }
    }

    return true;
}

// ZVD-62 + Bhaskara 3:1 L1d-tiled batch kernel (Z_64 = 7*9 + 1 pilot, Kirchhoff-I/II)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void compute_zvd_layer_batch(const ZvdLayerBank& zlayer,
                                    const QuantizedActivations& qact,
                                    uint32_t tokens,
                                    float* out_y_row_major,
                                    int n_threads) {
    if (out_y_row_major == nullptr || tokens == 0u ||
        qact.tokens != tokens || qact.cols != zlayer.cols) {
        return;
    }

    const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);
    const std::size_t n_tokens = static_cast<std::size_t>(tokens);
    (void)n_tokens;
    const std::size_t col_pairs = static_cast<std::size_t>(zlayer.cols) / 2u;
  
    const uint32_t tile_size = (qact.batch_tile != 0u) ? qact.batch_tile : kBatchTile;
    const uint32_t num_tiles = (tokens + tile_size - 1u) / tile_size;

    // Prefix bit offsets into bhaskara_stream_3b per row: O(rows * quants_per_row)
    std::vector<uint64_t> row_bit_offsets(static_cast<std::size_t>(zlayer.rows) + 1u, 0u);
    for (uint32_t r = 0u; r < zlayer.rows; ++r) {
        uint64_t row_bits = 0u;
        const std::size_t row_q_base = static_cast<std::size_t>(r) * quants_per_row;
        for (std::size_t q = 0u; q < quants_per_row; ++q) {
            row_bits += static_cast<uint64_t>(std::popcount(zlayer.nz_masks[row_q_base + q])) * 3u;
        }
        row_bit_offsets[r + 1u] = row_bit_offsets[r] + row_bits;
    }

#pragma omp parallel for schedule(static) num_threads(n_threads)
    for (uint32_t r = 0u; r < zlayer.rows; ++r) {
        const std::size_t row_q_base = static_cast<std::size_t>(r) * quants_per_row;
        uint64_t bit_cursor = row_bit_offsets[r];

        // Unpack folded Bhaskara-ZVD weights once per row: [quants_per_row * 64]
        std::vector<int8_t> row_w(quants_per_row * kZvdQuantumCols, 0);
        std::vector<float> row_s_base(quants_per_row, 0.0f);
        std::vector<int32_t> row_w_sum(quants_per_row, 0);

        for (std::size_t q = 0u; q < quants_per_row; ++q) {
            const std::size_t q_idx = row_q_base + q;
            row_s_base[q] = zlayer.block_scales[q_idx] / 3.0f;

            uint64_t mask = zlayer.nz_masks[q_idx];
            int8_t* q_w = row_w.data() + q * kZvdQuantumCols;
            int32_t w_sum = 0;

            while (mask != 0u) {
                const uint32_t lane = static_cast<uint32_t>(std::countr_zero(mask));
                mask &= (mask - 1u);
                const uint8_t code3 = detail::read_bhaskara_code3(
                    zlayer.bhaskara_stream_3b.data(), bit_cursor);
                bit_cursor += 3u;
                const int8_t w_val = detail::decode_bhaskara_3b_to_weight(code3);
                q_w[lane] = w_val;
                w_sum += static_cast<int32_t>(w_val);
            }
            row_w_sum[q] = w_sum;
        }

#if defined(__AVX2__)
        for (uint32_t bt = 0u; bt < num_tiles; ++bt) {
            const uint32_t t_start = bt * tile_size;
            const uint32_t t_count = std::min<uint32_t>(tokens - t_start, tile_size);

            // 64 tokens = 4 YMM int16 accumulators = 8 YMM float accumulators
            __m256 r_acc_f32[8];
            for (uint32_t i = 0u; i < 8u; ++i) {
                r_acc_f32[i] = _mm256_setzero_ps();
            }

            const uint8_t* tile_base = qact.tile_pair_u_x.data() +
                static_cast<std::size_t>(bt) * col_pairs * tile_size * 2u;

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const int8_t* q_w = row_w.data() + q * kZvdQuantumCols;
                const int32_t quant_w_sum = row_w_sum[q];
                const float s_base = row_s_base[q];

                __m256i acc_i16[4];
                for (uint32_t i = 0u; i < 4u; ++i) {
                    acc_i16[i] = _mm256_setzero_si256();
                }

                for (uint32_t p = 0u; p < 32u; ++p) {
                    const int8_t w0 = q_w[p * 2u + 0u];
                    const int8_t w1 = q_w[p * 2u + 1u];
                    if ((static_cast<uint8_t>(w0) | static_cast<uint8_t>(w1)) == 0u) {
                        continue;
                    }
                    const std::size_t pair_idx = q * 32u + static_cast<std::size_t>(p);
                    const uint8_t* tile_pair_ptr = tile_base + pair_idx * tile_size * 2u;
                    detail::ymm_maddubs_tile64_pair(tile_pair_ptr, w0, w1, acc_i16);
                }

                // Kirchhoff-I bias compensation for ^ 0x80u (+128 shift):
                // sum((q_x + 128) * w) - 128 * sum(w) == sum(q_x * w)
                // Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
                // Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
                const int32_t bias_i32 = 128 * quant_w_sum;
                const int16_t bias_i16 = static_cast<int16_t>(
                    std::clamp<int32_t>(bias_i32, -32768, 32767));
                const __m256i v_bias_corr = _mm256_set1_epi16(bias_i16);
                const __m256 v_scale = _mm256_set1_ps(s_base);

                for (uint32_t i = 0u; i < 4u; ++i) {
                    const __m256i corr_i16 = _mm256_subs_epi16(acc_i16[i], v_bias_corr);
                    const __m256 lo_f = _mm256_cvtepi32_ps(
                        _mm256_cvtepi16_epi32(_mm256_castsi256_si128(corr_i16)));
                    const __m256 hi_f = _mm256_cvtepi32_ps(
                        _mm256_cvtepi16_epi32(_mm256_extracti128_si256(corr_i16, 1)));
#if defined(__FMA__)
                    r_acc_f32[i * 2u + 0u] = _mm256_fmadd_ps(lo_f, v_scale, r_acc_f32[i * 2u + 0u]);
                    r_acc_f32[i * 2u + 1u] = _mm256_fmadd_ps(hi_f, v_scale, r_acc_f32[i * 2u + 1u]);
#else
                    r_acc_f32[i * 2u + 0u] = _mm256_add_ps(
                        r_acc_f32[i * 2u + 0u], _mm256_mul_ps(lo_f, v_scale));
                    r_acc_f32[i * 2u + 1u] = _mm256_add_ps(
                        r_acc_f32[i * 2u + 1u], _mm256_mul_ps(hi_f, v_scale));
#endif
                }
            }

            alignas(32) float tile_out[64];
            for (uint32_t i = 0u; i < 8u; ++i) {
                _mm256_store_ps(tile_out + i * 8u, r_acc_f32[i]);
            }

            for (uint32_t ti = 0u; ti < t_count; ++ti) {
                const std::size_t t = static_cast<std::size_t>(t_start + ti);
                out_y_row_major[t * zlayer.rows + r] = tile_out[ti] * qact.act_scales[t];
            }
        }
#else
        for (uint32_t t = 0u; t < n_tokens; ++t) {
            double acc_t = 0.0;
            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const int8_t* q_w = row_w.data() + q * kZvdQuantumCols;
                const float s_base = row_s_base[q];
                int32_t q_sum = 0;
                const std::size_t q_col_base = q * kZvdQuantumCols;
                for (uint32_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const int w_val = static_cast<int>(q_w[i]);
                    const std::size_t col = q_col_base + i;
                    if (w_val != 0 && col < zlayer.cols) {
                        q_sum += static_cast<int32_t>(qact.col_major_q8[col * n_tokens + t]) * w_val;
                    }
                }
                acc_t += static_cast<double>(q_sum) * static_cast<double>(s_base);
            }
            out_y_row_major[t * zlayer.rows + r] =
                static_cast<float>(acc_t) * qact.act_scales[t];
        }
#endif
    }
}

} // namespace zvd_qwen25_duel

// === END OF SECTION 2B ===
// ============================================================================
// SECTION 3: HONEST DUEL HARNESS, GGML Q8_0 BASELINE, COSINE & CI GATES
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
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
    const std::size_t head_rows = kHeadRowsAudit;
    const std::size_t layer_stride = head_rows * kCols;
    const std::size_t quants_per_row = kCols / kZvdQuantumCols;

    double dot = 0.0;
    double norm_ref = 0.0;
    double norm_rec = 0.0;

    for (uint32_t l = 0u; l < kNumLayers; ++l) {
        const ZvdLayerBank& zlayer = banks.zvd_layers[l];
        const float* ref_base = banks.ref_fp32_head.data() + static_cast<std::size_t>(l) * layer_stride;

        for (std::size_t r = 0u; r < head_rows; ++r) {
            const uint8_t* stream_ptr = zlayer.horner_stream.data() + zlayer.row_stream_offsets[r];
            const uint8_t* stream_end = zlayer.horner_stream.data() + zlayer.row_stream_offsets[r + 1u];

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx = r * quants_per_row + q;
                const float scale = zlayer.block_scales[q_idx];
                std::array<float, kZvdQuantumCols> rec{};

                uint32_t rem_mask = static_cast<uint32_t>(zlayer.fan_masks[q_idx]) & 0x7Fu;
                while (rem_mask != 0u) {
                    const uint32_t f = static_cast<uint32_t>(std::countr_zero(rem_mask));
                    rem_mask &= (rem_mask - 1u);
                    if (stream_ptr + kTripletsPerFan > stream_end) {
                        rem_mask = 0u;
                        break;
                    }
                    const std::size_t fan_base = f * kCellsPerFan;
                    for (uint32_t sub = 0u; sub < kTripletsPerFan; ++sub) {
                        const uint8_t code = stream_ptr[sub];
                        if (code == kVacuumCenter) {
                            continue;
                        }
                        uint8_t u0 = 0u, u1 = 0u, u2 = 0u;
                        unpack_horner_b5_branchless(code, u0, u1, u2);
                        const uint8_t u_vals[3]{u0, u1, u2};
                        for (uint32_t k = 0u; k < 3u; ++k) {
                            const int w = static_cast<int>(u_vals[k]) - 2;
                            rec[fan_base + sub * 3u + k] = static_cast<float>(w) * scale;
                        }
                    }
                    stream_ptr += kTripletsPerFan;
                }
                rec[kZvdQuantumCols - 1u] =
                    static_cast<float>(zlayer.kirchhoff_pilots[q_idx]) * scale;

                const float* ref_q = ref_base + r * kCols + q * kZvdQuantumCols;
                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const double vr = static_cast<double>(ref_q[i]);
                    const double vc = static_cast<double>(rec[i]);
                    dot += vr * vc;
                    norm_ref += vr * vr;
                    norm_rec += vc * vc;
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

    // [B] Warmup (outside timer)
    {
        QuantizedActivations qact_warm =
            quantize_and_transpose_activations_345(x_f32.data(), tokens, kCols);
        for (uint32_t l = 0u; l < kNumLayers; ++l) {
            compute_zvd_layer_batch(
                banks.zvd_layers[l],
                qact_warm,
                tokens,
                out_b.data() + static_cast<std::size_t>(l) * layer_out_elems,
                n_threads);
        }
    }

    // [B] Timed loop (strictly includes quantize_and_transpose_activations_345 per rep)
    const auto t0_b = Clock::now();
    for (uint32_t r = 0u; r < reps; ++r) {
        const QuantizedActivations qact =
            quantize_and_transpose_activations_345(x_f32.data(), tokens, kCols);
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
    std::printf("[MEMORY] Q8_0: %.2f MiB | ZVD-62: %.2f MiB | Ratio: %.2fx | Skipped Fans: %.2f%%\n",
                q8_mib, zvd_mib, ratio, skipped_pct);

    const detail::BatchDuelReport rep_256 = detail::run_batch_duel(banks, 256u, 6u, 101u, n_threads);
    const detail::BatchDuelReport rep_512 = detail::run_batch_duel(banks, 512u, 4u, 202u, n_threads);

    auto print_rep = [](const detail::BatchDuelReport& r) {
        std::printf(
            "[DUEL T=%u reps=%u Exec/Skip: 28/0] A=%.4fs (%.2f GOPS, %.3f mJ/tok) | "
            "B=%.4fs (%.2f GOPS, %.3f mJ/tok) | Speedup=%.2fx | EnergySave=%.2f%% | "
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
