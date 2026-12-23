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

    std::vector<uint64_t> row_stream_offsets;         // size: rows + 1
    std::vector<uint8_t> horner_stream;               // 3 bytes per set bit in fan_masks
    std::vector<uint8_t> fan_masks;                   // 7-bit mask per quantum (1 bit/fan)
    std::vector<int8_t> kirchhoff_pilots;             // 64th pilot cell per quantum
    std::vector<int32_t> row_kirchhoff_sums;          // Kirchhoff-II active-row balance audit
    std::vector<float> block_scales;                  // rows * quants_per_row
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

inline float quantile_abs_060(const float* src,
                              std::size_t n,
                              std::array<float, kZvdQuantumCols>& scratch) noexcept {
    if (n == 0u) {
        return 0.0f;
    }
    const std::size_t count = std::min<std::size_t>(n, kZvdQuantumCols);
    for (std::size_t i = 0u; i < count; ++i) {
        scratch[i] = std::fabs(src[i]);
    }
    const std::size_t k = (count * 60u) / 100u;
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

        // Canonical triad 62-63-64 & Kirchhoff-I/II packing
        // Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
        // Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
        ZvdLayerBank& zlayer = banks.zvd_layers[l];
        const std::size_t quants_per_row = static_cast<std::size_t>(zlayer.quants_per_row);
        zlayer.row_stream_offsets.assign(static_cast<std::size_t>(kRows) + 1u, 0u);
        zlayer.fan_masks.assign(static_cast<std::size_t>(kRows) * quants_per_row, 0u);
        zlayer.kirchhoff_pilots.assign(static_cast<std::size_t>(kRows) * quants_per_row, 0);
        zlayer.row_kirchhoff_sums.assign(kRows, 0);
        zlayer.block_scales.assign(static_cast<std::size_t>(kRows) * quants_per_row, 1.0f);

        std::vector<std::vector<uint8_t>> row_streams(kRows);
        std::vector<uint64_t> row_triplets(kRows, 0u);
        std::vector<uint64_t> row_vac_skip(kRows, 0u);
        std::vector<uint64_t> row_k_skip(kRows, 0u);

#pragma omp parallel for schedule(static) num_threads(n_threads)
        for (uint32_t r = 0u; r < kRows; ++r) {
            const float* w_row = layer_f32.data() + static_cast<std::size_t>(r) * kCols;
            std::array<float, kZvdQuantumCols> q_scratch{};
            int32_t row_sum = 0;

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_base = q * kZvdQuantumCols;
                const float tau = detail::quantile_abs_060(w_row + q_base, kZvdQuantumCols, q_scratch);

                float max_abs = 1e-8f;
                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    max_abs = std::max(max_abs, std::fabs(w_row[q_base + i]));
                }

                // MMSE-aligned scale & mid-band threshold for 5-level ZVD-62 quantization
                // Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
                // Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
                const float scale = std::max((max_abs + tau) / 3.0f, 1e-8f);
                const float mid_thresh = 0.5f * (tau + max_abs);
                zlayer.block_scales[static_cast<std::size_t>(r) * quants_per_row + q] = scale;

                std::array<int8_t, kZvdQuantumCols> q_weights{};
                for (std::size_t i = 0u; i < kZvdQuantumCols; ++i) {
                    const float v = w_row[q_base + i];
                    const float av = std::fabs(v);
                    if (av <= tau) {
                        q_weights[i] = 0;
                    } else {
                        const int mag = (av >= mid_thresh) ? 2 : 1;
                        q_weights[i] = static_cast<int8_t>((v < 0.0f) ? -mag : mag);
                    }
                }

                // 64th pilot element (Kirchhoff audit anchor)
                const int8_t pilot = q_weights[kZvdQuantumCols - 1u];
                zlayer.kirchhoff_pilots[static_cast<std::size_t>(r) * quants_per_row + q] = pilot;
                row_sum += static_cast<int32_t>(pilot);

                uint8_t fan_mask = 0u;
                for (uint32_t f = 0u; f < kFansPerQuantum; ++f) {
                    const int8_t* fan_ptr = q_weights.data() + static_cast<std::size_t>(f) * kCellsPerFan;

                    // Step 1: Kirchhoff-II balanced fan check before accumulating active row sum
                    if (detail::is_kirchhoff_ii_balanced_fan(fan_ptr)) {
                        ++row_k_skip[r];
                        continue;
                    }

                    // Step 2: Encode all 3 triplets of the fan; write all 3 bytes only if active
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

                    // Step 3: Accumulate active fan weights into row_sum & emit 3-byte aligned record
                    for (uint32_t i = 0u; i < kCellsPerFan; ++i) {
                        row_sum += static_cast<int32_t>(fan_ptr[i]);
                    }
                    fan_mask |= static_cast<uint8_t>(1u << f);
                    row_streams[r].insert(row_streams[r].end(), fan_codes.begin(), fan_codes.end());
                }
                zlayer.fan_masks[static_cast<std::size_t>(r) * quants_per_row + q] = fan_mask;
            }
            zlayer.row_kirchhoff_sums[r] = row_sum;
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

        zlayer.packed_bytes =
            zlayer.row_stream_offsets.size() * sizeof(uint64_t) +
            zlayer.horner_stream.size() * sizeof(uint8_t) +
            zlayer.fan_masks.size() * sizeof(uint8_t) +
            zlayer.kirchhoff_pilots.size() * sizeof(int8_t) +
            zlayer.row_kirchhoff_sums.size() * sizeof(int32_t) +
            zlayer.block_scales.size() * sizeof(float);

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
// SECTION 2A: ACTIVATION QUANTIZER & ZMM/YMM PRIMITIVES (ZVD-62)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

struct QuantizedActivations {
    uint32_t tokens{0u};
    uint32_t cols{kCols};
    std::vector<int8_t> col_major_q8;     // [cols * tokens]
    std::vector<float> act_scales;        // [tokens]
    std::vector<uint8_t> col_has_nonzero; // [cols], 1 if column is non-zero across batch
};

// Egyptian triangle 3:4:5 sqrt-free norm, 51% vacuum quantile & MMSE 5-level quantization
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
    if (x_row_major == nullptr || tokens == 0u || cols == 0u) {
        return out;
    }

    const std::size_t n_tokens = static_cast<std::size_t>(tokens);
    const std::size_t n_cols = static_cast<std::size_t>(cols);
    out.col_major_q8.assign(n_cols * n_tokens, 0);
    out.act_scales.assign(n_tokens, 1.0f);
    out.col_has_nonzero.assign(n_cols, 0u);

    std::vector<int8_t> token_q(n_tokens * n_cols, 0);

    const int threads_clamped = (n_threads < 1) ? 1 : ((n_threads > 2) ? 2 : n_threads);

#pragma omp parallel for schedule(static) num_threads(threads_clamped)
    for (uint32_t t = 0u; t < tokens; ++t) {
        thread_local std::vector<float> abs_buf;
        if (abs_buf.size() < n_cols) {
            abs_buf.resize(n_cols);
        }

        const float* row = x_row_major + static_cast<std::size_t>(t) * n_cols;

        double leg_3 = 0.0;
        double leg_4 = 0.0;
        for (std::size_t c = 0u; c < n_cols; ++c) {
            const float av = std::fabs(row[c]);
            abs_buf[c] = av;
            if ((c & 1u) == 0u) {
                leg_3 += 0.6 * static_cast<double>(av);
            } else {
                leg_4 += 0.8 * static_cast<double>(av);
            }
        }
        (void)(leg_3 + leg_4);

        const std::size_t vac_idx = (n_cols * 51u) / 100u;
        const std::size_t clip_idx = std::min(n_cols - 1u, (n_cols * 985u) / 1000u);

        std::nth_element(abs_buf.begin(),
                         abs_buf.begin() + static_cast<std::ptrdiff_t>(vac_idx),
                         abs_buf.begin() + static_cast<std::ptrdiff_t>(n_cols));
        const float tau_x = abs_buf[vac_idx];

        std::nth_element(abs_buf.begin() + static_cast<std::ptrdiff_t>(vac_idx),
                         abs_buf.begin() + static_cast<std::ptrdiff_t>(clip_idx),
                         abs_buf.begin() + static_cast<std::ptrdiff_t>(n_cols));
        const float clip_max = std::max(abs_buf[clip_idx], tau_x + 1e-8f);

        const float scale = std::max(clip_max / 2.25f, 1e-8f);
        const float mid_thresh = 0.5f * (tau_x + clip_max);
        out.act_scales[t] = scale;

        int8_t* dst_row = token_q.data() + static_cast<std::size_t>(t) * n_cols;
        for (std::size_t c = 0u; c < n_cols; ++c) {
            const float v = row[c];
            const float av = std::fabs(v);
            if (av <= tau_x) {
                dst_row[c] = 0;
            } else {
                const int mag = (av >= mid_thresh) ? 2 : 1;
                dst_row[c] = static_cast<int8_t>((v < 0.0f) ? -mag : mag);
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

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VL__)
// Canonical triad 62-63-64 & Kirchhoff-II ZMM-resident 512-token accumulator
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void zmm_add_signed_col_block(const int8_t* col_q,
                                     uint32_t n_zmm,
                                     int weight_val,
                                     __m512i z_acc[16]) noexcept {
    if (weight_val == 0) {
        return;
    }
    for (uint32_t z = 0u; z < n_zmm; ++z) {
        const __m256i q8 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(col_q + z * 32u));
        __m512i v16 = _mm512_cvtepi8_epi16(q8);
        if (weight_val == 2 || weight_val == -2) {
            v16 = _mm512_slli_epi16(v16, 1);
        }
        z_acc[z] = (weight_val > 0)
            ? _mm512_add_epi16(z_acc[z], v16)
            : _mm512_sub_epi16(z_acc[z], v16);
    }
}
#elif defined(__AVX2__)
// Canonical triad 62-63-64 & Kirchhoff-II YMM-resident 32-token accumulator
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
inline void ymm_add_signed_col32(const int8_t* col_q32,
                                 int weight_val,
                                 const __m256i& v_zero,
                                 __m256i& v_acc0,
                                 __m256i& v_acc1,
                                 __m256i& v_acc2,
                                 __m256i& v_acc3) noexcept {
    const __m256i q8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col_q32));
    const __m128i lo8 = _mm256_castsi256_si128(q8);
    const __m128i hi8 = _mm256_extracti128_si256(q8, 1);

    __m256i lo16 = _mm256_cvtepi8_epi16(lo8);
    __m256i hi16 = _mm256_cvtepi8_epi16(hi8);

    if (weight_val == 2 || weight_val == -2) {
        lo16 = _mm256_slli_epi16(lo16, 1);
        hi16 = _mm256_slli_epi16(hi16, 1);
    }

    const __m256i term_lo = (weight_val > 0) ? lo16 : _mm256_sub_epi16(v_zero, lo16);
    const __m256i term_hi = (weight_val > 0) ? hi16 : _mm256_sub_epi16(v_zero, hi16);

    v_acc0 = _mm256_add_epi32(v_acc0, _mm256_cvtepi16_epi32(_mm256_castsi256_si128(term_lo)));
    v_acc1 = _mm256_add_epi32(v_acc1, _mm256_cvtepi16_epi32(_mm256_extracti128_si256(term_lo, 1)));
    v_acc2 = _mm256_add_epi32(v_acc2, _mm256_cvtepi16_epi32(_mm256_castsi256_si128(term_hi)));
    v_acc3 = _mm256_add_epi32(v_acc3, _mm256_cvtepi16_epi32(_mm256_extracti128_si256(term_hi, 1)));
}
#endif

} // namespace detail

} // namespace zvd_qwen25_duel

// === END OF SECTION 2A ===
// ============================================================================
// SECTION 2B: KIRCHHOFF-II AUDIT & AVX-512 ZMM BATCH KERNEL (ZVD-62)
// Author & Inventor: Vladimir Zavodiuk (Varna, Bulgaria).
// Copyright (c) 2026 Vladimir Zavodiuk. All rights reserved.
// ============================================================================

namespace zvd_qwen25_duel {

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

    for (uint32_t r = 0u; r < audit_rows; ++r) {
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
    }

    return true;
}

// ZVD-62 batch layer kernel (single weight pass, 16 ZMM registers for Z_64)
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

#pragma omp parallel for schedule(static) num_threads(n_threads)
    for (uint32_t r = 0u; r < zlayer.rows; ++r) {
        thread_local std::vector<float> row_acc_f32;
        if (row_acc_f32.size() < tokens) {
            row_acc_f32.resize(tokens, 0.0f);
        }
        std::fill_n(row_acc_f32.begin(), tokens, 0.0f);

        const uint8_t* row_stream_base = zlayer.horner_stream.data() + zlayer.row_stream_offsets[r];
        const uint8_t* row_stream_end = zlayer.horner_stream.data() + zlayer.row_stream_offsets[r + 1u];

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VL__)
        for (uint32_t t0 = 0u; t0 < tokens; t0 += 512u) {
            const uint32_t chunk_tokens = std::min<uint32_t>(tokens - t0, 512u);
            const uint32_t aligned_tokens = chunk_tokens & ~31u;
            const uint32_t n_zmm = std::min<uint32_t>(aligned_tokens / 32u, 16u);

            __m512 r_acc_lo[16];
            __m512 r_acc_hi[16];
            for (uint32_t z = 0u; z < n_zmm; ++z) {
                r_acc_lo[z] = _mm512_setzero_ps();
                r_acc_hi[z] = _mm512_setzero_ps();
            }

            const uint8_t* stream_ptr = row_stream_base;

            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
                const uint8_t mask = zlayer.fan_masks[q_idx];
                const float block_scale = zlayer.block_scales[q_idx];

                __m512i z_acc[16];
                for (uint32_t z = 0u; z < n_zmm; ++z) {
                    z_acc[z] = _mm512_setzero_si512();
                }

                uint32_t rem_mask = static_cast<uint32_t>(mask) & 0x7Fu;
                while (rem_mask != 0u) {
                    const uint32_t f = static_cast<uint32_t>(std::countr_zero(rem_mask));
                    rem_mask &= (rem_mask - 1u);
                    if (stream_ptr + kTripletsPerFan > row_stream_end) {
                        rem_mask = 0u;
                        break;
                    }
                    const uint8_t fan_bytes[kTripletsPerFan]{
                        stream_ptr[0], stream_ptr[1], stream_ptr[2]};
                    stream_ptr += kTripletsPerFan;

                    const std::size_t fan_col_base =
                        q * kZvdQuantumCols + static_cast<std::size_t>(f) * kCellsPerFan;

                    for (uint32_t sub = 0u; sub < kTripletsPerFan; ++sub) {
                        const uint8_t code = fan_bytes[sub];
                        if (code == kVacuumCenter) {
                            continue;
                        }
                        uint8_t u0 = 0u, u1 = 0u, u2 = 0u;
                        detail::unpack_horner_b5_branchless(code, u0, u1, u2);
                        const uint8_t u_vals[3]{u0, u1, u2};

                        for (uint32_t k = 0u; k < 3u; ++k) {
                            const int w_val = static_cast<int>(u_vals[k]) - 2;
                            if (w_val == 0) {
                                continue;
                            }
                            const std::size_t col = fan_col_base + sub * 3u + k;
                            if (col < zlayer.cols && qact.col_has_nonzero[col] != 0u) {
                                detail::zmm_add_signed_col_block(
                                    qact.col_major_q8.data() + col * tokens + t0,
                                    n_zmm,
                                    w_val,
                                    z_acc);
                            }
                        }
                    }
                }

                const int pilot = static_cast<int>(zlayer.kirchhoff_pilots[q_idx]);
                const std::size_t pilot_col = q * kZvdQuantumCols + (kZvdQuantumCols - 1u);
                if (pilot != 0 && pilot_col < zlayer.cols && qact.col_has_nonzero[pilot_col] != 0u) {
                    detail::zmm_add_signed_col_block(
                        qact.col_major_q8.data() + pilot_col * tokens + t0,
                        n_zmm,
                        pilot,
                        z_acc);
                }

                const __m512 v_scale = _mm512_set1_ps(block_scale);
                for (uint32_t z = 0u; z < n_zmm; ++z) {
                    const __m256i lo16 = _mm512_castsi512_si256(z_acc[z]);
                    const __m256i hi16 = _mm512_extracti64x4_epi64(z_acc[z], 1);
                    const __m512 lo_f = _mm512_cvtepi32_ps(_mm512_cvtepi16_epi32(lo16));
                    const __m512 hi_f = _mm512_cvtepi32_ps(_mm512_cvtepi16_epi32(hi16));
#if defined(__FMA__)
                    r_acc_lo[z] = _mm512_fmadd_ps(lo_f, v_scale, r_acc_lo[z]);
                    r_acc_hi[z] = _mm512_fmadd_ps(hi_f, v_scale, r_acc_hi[z]);
#else
                    r_acc_lo[z] = _mm512_add_ps(r_acc_lo[z], _mm512_mul_ps(lo_f, v_scale));
                    r_acc_hi[z] = _mm512_add_ps(r_acc_hi[z], _mm512_mul_ps(hi_f, v_scale));
#endif
                }
            }

            for (uint32_t z = 0u; z < n_zmm; ++z) {
                _mm512_storeu_ps(row_acc_f32.data() + t0 + z * 32u + 0u, r_acc_lo[z]);
                _mm512_storeu_ps(row_acc_f32.data() + t0 + z * 32u + 16u, r_acc_hi[z]);
            }

            for (uint32_t t = t0 + aligned_tokens; t < t0 + chunk_tokens; ++t) {
                const uint8_t* s_ptr = row_stream_base;
                double acc_t = 0.0;
                for (std::size_t q = 0u; q < quants_per_row; ++q) {
                    const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
                    const float block_scale = zlayer.block_scales[q_idx];
                    int32_t q_sum = 0;
                    uint32_t rem_mask = static_cast<uint32_t>(zlayer.fan_masks[q_idx]) & 0x7Fu;
                    while (rem_mask != 0u) {
                        const uint32_t f = static_cast<uint32_t>(std::countr_zero(rem_mask));
                        rem_mask &= (rem_mask - 1u);
                        if (s_ptr + kTripletsPerFan > row_stream_end) {
                            rem_mask = 0u;
                            break;
                        }
                        const std::size_t fan_col_base =
                            q * kZvdQuantumCols + static_cast<std::size_t>(f) * kCellsPerFan;
                        for (uint32_t sub = 0u; sub < kTripletsPerFan; ++sub) {
                            const uint8_t code = s_ptr[sub];
                            if (code == kVacuumCenter) {
                                continue;
                            }
                            uint8_t u0 = 0u, u1 = 0u, u2 = 0u;
                            detail::unpack_horner_b5_branchless(code, u0, u1, u2);
                            const uint8_t u_vals[3]{u0, u1, u2};
                            for (uint32_t k = 0u; k < 3u; ++k) {
                                const int w_val = static_cast<int>(u_vals[k]) - 2;
                                const std::size_t col = fan_col_base + sub * 3u + k;
                                if (w_val != 0 && col < zlayer.cols) {
                                    q_sum += static_cast<int32_t>(qact.col_major_q8[col * tokens + t]) * w_val;
                                }
                            }
                        }
                        s_ptr += kTripletsPerFan;
                    }
                    const int pilot = static_cast<int>(zlayer.kirchhoff_pilots[q_idx]);
                    const std::size_t pilot_col = q * kZvdQuantumCols + (kZvdQuantumCols - 1u);
                    if (pilot != 0 && pilot_col < zlayer.cols) {
                        q_sum += static_cast<int32_t>(qact.col_major_q8[pilot_col * tokens + t]) * pilot;
                    }
                    acc_t += static_cast<double>(q_sum) * static_cast<double>(block_scale);
                }
                row_acc_f32[t] = static_cast<float>(acc_t);
            }
        }
#elif defined(__AVX2__)
        const __m256i v_zero = _mm256_setzero_si256();
        for (uint32_t t0 = 0u; t0 + 32u <= tokens; t0 += 32u) {
            __m256 r_acc0 = _mm256_setzero_ps();
            __m256 r_acc1 = _mm256_setzero_ps();
            __m256 r_acc2 = _mm256_setzero_ps();
            __m256 r_acc3 = _mm256_setzero_ps();

            const uint8_t* stream_ptr = row_stream_base;
            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
                const float block_scale = zlayer.block_scales[q_idx];
                __m256i v_acc0 = _mm256_setzero_si256();
                __m256i v_acc1 = _mm256_setzero_si256();
                __m256i v_acc2 = _mm256_setzero_si256();
                __m256i v_acc3 = _mm256_setzero_si256();

                uint32_t rem_mask = static_cast<uint32_t>(zlayer.fan_masks[q_idx]) & 0x7Fu;
                while (rem_mask != 0u) {
                    const uint32_t f = static_cast<uint32_t>(std::countr_zero(rem_mask));
                    rem_mask &= (rem_mask - 1u);
                    if (stream_ptr + kTripletsPerFan > row_stream_end) {
                        rem_mask = 0u;
                        break;
                    }
                    const uint8_t fan_bytes[kTripletsPerFan]{
                        stream_ptr[0], stream_ptr[1], stream_ptr[2]};
                    stream_ptr += kTripletsPerFan;
                    const std::size_t fan_col_base =
                        q * kZvdQuantumCols + static_cast<std::size_t>(f) * kCellsPerFan;
                    for (uint32_t sub = 0u; sub < kTripletsPerFan; ++sub) {
                        const uint8_t code = fan_bytes[sub];
                        if (code == kVacuumCenter) {
                            continue;
                        }
                        uint8_t u0 = 0u, u1 = 0u, u2 = 0u;
                        detail::unpack_horner_b5_branchless(code, u0, u1, u2);
                        const uint8_t u_vals[3]{u0, u1, u2};
                        for (uint32_t k = 0u; k < 3u; ++k) {
                            const int w_val = static_cast<int>(u_vals[k]) - 2;
                            const std::size_t col = fan_col_base + sub * 3u + k;
                            if (w_val != 0 && col < zlayer.cols && qact.col_has_nonzero[col] != 0u) {
                                detail::ymm_add_signed_col32(
                                    qact.col_major_q8.data() + col * tokens + t0,
                                    w_val, v_zero, v_acc0, v_acc1, v_acc2, v_acc3);
                            }
                        }
                    }
                }
                const int pilot = static_cast<int>(zlayer.kirchhoff_pilots[q_idx]);
                const std::size_t pilot_col = q * kZvdQuantumCols + (kZvdQuantumCols - 1u);
                if (pilot != 0 && pilot_col < zlayer.cols && qact.col_has_nonzero[pilot_col] != 0u) {
                    detail::ymm_add_signed_col32(
                        qact.col_major_q8.data() + pilot_col * tokens + t0,
                        pilot, v_zero, v_acc0, v_acc1, v_acc2, v_acc3);
                }
                const __m256 v_scale = _mm256_set1_ps(block_scale);
                r_acc0 = _mm256_fmadd_ps(_mm256_cvtepi32_ps(v_acc0), v_scale, r_acc0);
                r_acc1 = _mm256_fmadd_ps(_mm256_cvtepi32_ps(v_acc1), v_scale, r_acc1);
                r_acc2 = _mm256_fmadd_ps(_mm256_cvtepi32_ps(v_acc2), v_scale, r_acc2);
                r_acc3 = _mm256_fmadd_ps(_mm256_cvtepi32_ps(v_acc3), v_scale, r_acc3);
            }
            _mm256_storeu_ps(row_acc_f32.data() + t0 + 0u, r_acc0);
            _mm256_storeu_ps(row_acc_f32.data() + t0 + 8u, r_acc1);
            _mm256_storeu_ps(row_acc_f32.data() + t0 + 16u, r_acc2);
            _mm256_storeu_ps(row_acc_f32.data() + t0 + 24u, r_acc3);
        }
#else
        for (uint32_t t = 0u; t < tokens; ++t) {
            const uint8_t* s_ptr = row_stream_base;
            double acc_t = 0.0;
            for (std::size_t q = 0u; q < quants_per_row; ++q) {
                const std::size_t q_idx = static_cast<std::size_t>(r) * quants_per_row + q;
                const float block_scale = zlayer.block_scales[q_idx];
                int32_t q_sum = 0;
                uint32_t rem_mask = static_cast<uint32_t>(zlayer.fan_masks[q_idx]) & 0x7Fu;
                while (rem_mask != 0u) {
                    const uint32_t f = static_cast<uint32_t>(std::countr_zero(rem_mask));
                    rem_mask &= (rem_mask - 1u);
                    if (s_ptr + kTripletsPerFan > row_stream_end) {
                        rem_mask = 0u;
                        break;
                    }
                    const std::size_t fan_col_base =
                        q * kZvdQuantumCols + static_cast<std::size_t>(f) * kCellsPerFan;
                    for (uint32_t sub = 0u; sub < kTripletsPerFan; ++sub) {
                        const uint8_t code = s_ptr[sub];
                        if (code == kVacuumCenter) {
                            continue;
                        }
                        uint8_t u0 = 0u, u1 = 0u, u2 = 0u;
                        detail::unpack_horner_b5_branchless(code, u0, u1, u2);
                        const uint8_t u_vals[3]{u0, u1, u2};
                        for (uint32_t k = 0u; k < 3u; ++k) {
                            const int w_val = static_cast<int>(u_vals[k]) - 2;
                            const std::size_t col = fan_col_base + sub * 3u + k;
                            if (w_val != 0 && col < zlayer.cols) {
                                q_sum += static_cast<int32_t>(qact.col_major_q8[col * tokens + t]) * w_val;
                            }
                        }
                    }
                    s_ptr += kTripletsPerFan;
                }
                const int pilot = static_cast<int>(zlayer.kirchhoff_pilots[q_idx]);
                const std::size_t pilot_col = q * kZvdQuantumCols + (kZvdQuantumCols - 1u);
                if (pilot != 0 && pilot_col < zlayer.cols) {
                    q_sum += static_cast<int32_t>(qact.col_major_q8[pilot_col * tokens + t]) * pilot;
                }
                acc_t += static_cast<double>(q_sum) * static_cast<double>(block_scale);
            }
            row_acc_f32[t] = static_cast<float>(acc_t);
        }
#endif

        for (uint32_t t = 0u; t < tokens; ++t) {
            out_y_row_major[static_cast<std::size_t>(t) * zlayer.rows + r] =
                row_acc_f32[t] * qact.act_scales[t];
        }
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
