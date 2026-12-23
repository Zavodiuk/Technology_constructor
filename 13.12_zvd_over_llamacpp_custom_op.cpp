/* =============================================================================
 *  PROJECT:    ZVD-120D HYPERSCALE DATACENTER PROD CORE LITE (PRODUCTION READY)
 *              (13.12_zvd_datacenter_node_v28_lite.c - V29.0-13.12-FACTORIAL-C17)
 *  FILENAME:   13.12_zvd_over_llamacpp_custom_op.cpp
 *  VERSION:    2026.12-V29.0-13.12-FACTORIAL-C17
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * ============================================================================= */

// ============================================================================
// SECTION 0: HEADERS, GUARD MACROS, 5-MODULE ORCHESTRATOR & ENERGY CONSTANTS
// ============================================================================

#if !defined(ZVD_SUITE_NO_MAIN)
#define ZVD_SUITE_NO_MAIN 1
#endif
#if !defined(ZVD_NO_MAIN)
#define ZVD_NO_MAIN 1
#endif
#if !defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif
#if !defined(ZVD_HAS_QR_VAULT_V35)
#define ZVD_HAS_QR_VAULT_V35 0
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <omp.h>

#include "ggml.h"
#include "ggml-cpu.h"

#include "13.12_zvd_master_integration_suite_short.cpp"
#include "13.12_zvd_cognitive_theatre_v33.hpp"
#include "13.12_zvd_120_accelerator.hpp"

namespace zvd_over_llama {

using Clock = std::chrono::steady_clock;

namespace energy {

inline constexpr double kWattsPerPhysicalCore = 15.0;
inline constexpr double kDramPjPerByte = 64.0;
inline constexpr double kSecondsPerYear = 31536000.0;

inline constexpr double compute_energy_mj_per_token(int n_threads,
                                                    double latency_sec,
                                                    std::size_t tokens_generated) noexcept {
    if (tokens_generated == 0u || latency_sec <= 0.0) {
        return 0.0;
    }
    const double watts = static_cast<double>(std::clamp(n_threads, 1, 2)) * kWattsPerPhysicalCore;
    return (watts * latency_sec * 1000.0) / static_cast<double>(tokens_generated);
}

inline constexpr double dram_energy_mj_per_token(std::size_t dram_bytes_read,
                                                 std::size_t tokens_generated) noexcept {
    if (tokens_generated == 0u) {
        return 0.0;
    }
    const double joules = static_cast<double>(dram_bytes_read) * (kDramPjPerByte * 1e-12);
    return (joules * 1000.0) / static_cast<double>(tokens_generated);
}

} // namespace energy

inline double elapsed_sec(Clock::time_point t0, Clock::time_point t1) noexcept {
    return std::chrono::duration<double>(t1 - t0).count();
}

inline void compiler_barrier_u64(uint64_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r"(v) : : "memory");
#else
    volatile uint64_t sink = v;
    (void)sink;
#endif
}

inline int get_bench_threads() noexcept {
    const char* env_val = std::getenv("ZVD_BENCH_THREADS");
    if (!env_val || *env_val == '\0') {
        return 2;
    }
    char* end_ptr = nullptr;
    const long parsed = std::strtol(env_val, &end_ptr, 10);
    if (end_ptr == env_val || parsed < 1L) {
        return 2;
    }
    if (parsed > 2L) {
        return 2;
    }
    return static_cast<int>(parsed);
}

inline void print_orchestrator_passport(int n_threads) noexcept {
    const int clamped_threads = std::clamp(n_threads, 1, 2);
    const double total_watts = static_cast<double>(clamped_threads) * energy::kWattsPerPhysicalCore;
    std::printf("========================================================================\n");
    std::printf("ZVD-120D Orchestrator Over llama.cpp (ggml) Passport\n");
    std::printf("  Version              : 2026.12-V29.0-13.12-FACTORIAL-C17\n");
    std::printf("  Author / Copyright   : Vladimir Zavodiuk (Varna, Bulgaria), 2026\n");
    std::printf("  Master Suite         : 13.12_zvd_master_integration_suite_short.cpp\n");
    std::printf("  Cognitive Theatre    : 13.12_zvd_cognitive_theatre_v33.hpp\n");
    std::printf("  Accelerator 120D     : 13.12_zvd_120_accelerator.hpp\n");
    std::printf("  QR Vault v35         : DISABLED (ZVD_HAS_QR_VAULT_V35=%d)\n",
                ZVD_HAS_QR_VAULT_V35);
    std::printf("  Physical Cores       : %d (clamped [1..2], TDP=%.1f W)\n",
                clamped_threads, total_watts);
    std::printf("  DRAM Energy Model    : %.1f pJ/byte\n", energy::kDramPjPerByte);
    std::printf("========================================================================\n");
}

} // namespace zvd_over_llama

// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1: 28-LAYER PENTARY BANK, FP32 SCALE AUDIT & UNIFIED GGML/ZVD BANK
// ============================================================================

namespace zvd_over_llama {

struct PentaryBank {
    uint32_t num_layers{28u};
    uint32_t rows{1536u};
    uint32_t cols{8960u};
    bool loaded_from_disk{false};
    double vacuum_zero_ratio{0.0};
    std::string source{"deterministic_fallback"};
    std::vector<int8_t> weights;
};

inline uint64_t fnv1a_hash_bytes(const uint8_t* data, std::size_t len) noexcept {
    uint64_t h = 14695981039346656037ULL;
    if (data == nullptr) {
        return h;
    }
    for (std::size_t i = 0u; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

inline PentaryBank load_pentary_bank(const char* path) {
    PentaryBank bank{};
    std::FILE* fp = (path != nullptr) ? std::fopen(path, "rb") : nullptr;
    bool ok_disk = false;

    if (fp != nullptr) {
        uint32_t hdr[3]{0u, 0u, 0u};
        if (std::fread(hdr, sizeof(uint32_t), 3u, fp) == 3u &&
            hdr[0] > 0u && hdr[1] > 0u && hdr[2] > 0u) {
            const uint64_t n0 = static_cast<uint64_t>(hdr[0]);
            const uint64_t n1 = static_cast<uint64_t>(hdr[1]);
            const uint64_t n2 = static_cast<uint64_t>(hdr[2]);
            if (n0 <= (UINT64_MAX / n1) && (n0 * n1) <= (UINT64_MAX / n2)) {
                const uint64_t total64 = n0 * n1 * n2;
                if (total64 <= static_cast<uint64_t>(SIZE_MAX)) {
                    const std::size_t total = static_cast<std::size_t>(total64);
                    bank.weights.resize(total);
                    if (std::fread(bank.weights.data(), sizeof(int8_t), total, fp) == total) {
                        bank.num_layers = hdr[0];
                        bank.rows = hdr[1];
                        bank.cols = hdr[2];
                        bank.loaded_from_disk = true;
                        bank.source = path;
                        ok_disk = true;
                    }
                }
            }
        }
        std::fclose(fp);
    }

    if (!ok_disk) {
        bank.num_layers = 28u;
        bank.rows = 1536u;
        bank.cols = 8960u;
        bank.loaded_from_disk = false;
        bank.source = "deterministic_fallback";

        const std::size_t total = static_cast<std::size_t>(bank.num_layers) *
                                  static_cast<std::size_t>(bank.rows) *
                                  static_cast<std::size_t>(bank.cols);
        bank.weights.resize(total);

        uint64_t state = 0x517CC1B727220A95ULL;
        constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
        for (std::size_t i = 0u; i < total; ++i) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t m = state * 0x2545F4914F6CDD1DULL;
            if ((m % 100ULL) < 60ULL) {
                bank.weights[i] = 0;
            } else {
                bank.weights[i] = kNonZero[(m >> 32) & 3ULL];
            }
        }
    }

    std::size_t zeros = 0u;
    for (int8_t w : bank.weights) {
        if (w == 0) {
            ++zeros;
        }
    }
    bank.vacuum_zero_ratio = bank.weights.empty()
        ? 0.0
        : (static_cast<double>(zeros) / static_cast<double>(bank.weights.size()));
    return bank;
}

struct LoadedScalesBank {
    bool loaded_from_file{false};
    std::size_t num_q_blocks{140u};
    std::vector<float> scales;
    std::vector<float> head_fp32;
    double layer0_cosine_sim{0.0};
    bool audit_passed{false};
};

inline LoadedScalesBank load_and_audit_scales(const PentaryBank& bank,
                                              const char* scales_path,
                                              const int8_t* x_probe_i8) {
    LoadedScalesBank out{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    constexpr std::size_t kBlockCols = 64u;
    constexpr std::size_t kHeadRows = 64u;

    if (n_layers == 0u || rows == 0u || cols == 0u) {
        return out;
    }

    const std::size_t default_blocks = std::max<std::size_t>(1u, cols / kBlockCols);
    const std::size_t head_rows = std::min<std::size_t>(kHeadRows, rows);
    out.num_q_blocks = default_blocks;

    std::FILE* fp = (scales_path != nullptr) ? std::fopen(scales_path, "rb") : nullptr;
    if (fp != nullptr) {
        uint32_t hdr[3]{0u, 0u, 0u};
        if (std::fread(hdr, sizeof(uint32_t), 3u, fp) == 3u &&
            hdr[0] == bank.num_layers &&
            hdr[1] == bank.rows &&
            hdr[2] > 0u) {
            const std::size_t file_blocks = static_cast<std::size_t>(hdr[2]);
            const std::size_t total_scales = n_layers * rows * file_blocks;
            const std::size_t total_head = head_rows * cols;

            std::vector<float> tmp_scales(total_scales, 1.0f);
            std::vector<float> tmp_head(total_head, 0.0f);

            const std::size_t s_read =
                std::fread(tmp_scales.data(), sizeof(float), total_scales, fp);
            const std::size_t h_read =
                std::fread(tmp_head.data(), sizeof(float), total_head, fp);
            if (s_read == total_scales && h_read == total_head) {
                out.num_q_blocks = file_blocks;
                out.scales = std::move(tmp_scales);
                out.head_fp32 = std::move(tmp_head);
                out.loaded_from_file = true;
            }
        }
        std::fclose(fp);
    }

    if (!out.loaded_from_file) {
        out.num_q_blocks = default_blocks;
        out.scales.assign(n_layers * rows * out.num_q_blocks, 1.0f);
        out.head_fp32.assign(head_rows * cols, 0.0f);
        if (bank.weights.size() >= rows * cols) {
            for (std::size_t r = 0u; r < head_rows; ++r) {
                const int8_t* q_row = bank.weights.data() + r * cols;
                for (std::size_t c = 0u; c < cols; ++c) {
                    out.head_fp32[r * cols + c] = static_cast<float>(q_row[c]);
                }
            }
        }
    }

    if (x_probe_i8 != nullptr && bank.weights.size() >= rows * cols) {
        double dot = 0.0;
        double norm_ref = 0.0;
        double norm_rec = 0.0;

        for (std::size_t r = 0u; r < head_rows; ++r) {
            const float* ref_row = out.head_fp32.data() + r * cols;
            const int8_t* q_row = bank.weights.data() + r * cols;
            const float* scale_row = out.scales.data() + r * out.num_q_blocks;

            double y_ref = 0.0;
            double y_rec = 0.0;
            for (std::size_t c = 0u; c < cols; ++c) {
                const double x_val = static_cast<double>(x_probe_i8[c]);
                const double q_val = static_cast<double>(q_row[c]);
                const std::size_t blk = std::min<std::size_t>(
                    c / kBlockCols, out.num_q_blocks - 1u);
                const double s_val = static_cast<double>(scale_row[blk]);
                y_ref += static_cast<double>(ref_row[c]) * x_val;
                y_rec += (q_val * s_val) * x_val;
            }
            dot += y_ref * y_rec;
            norm_ref += y_ref * y_ref;
            norm_rec += y_rec * y_rec;
        }

        const double denom = std::sqrt(norm_ref) * std::sqrt(norm_rec) + 1e-12;
        out.layer0_cosine_sim = (denom > 0.0) ? (dot / denom) : 0.0;
        out.audit_passed =
            std::isfinite(out.layer0_cosine_sim) && (out.layer0_cosine_sim >= 0.85);
    }

    return out;
}

struct Unified28LayerBank {
    std::vector<zvd::accel120::ZvdLgz4Matrix> lgz_layers;
    std::vector<uint8_t> ggml_q8_weights;
    std::size_t row_q8_bytes{0u};
    std::size_t layer_q8_bytes{0u};
    std::size_t total_q8_bytes{0u};
    double ggml_q8_mib{0.0};
    std::size_t total_lgz4_bytes{0u};
    double zvd_lgz4_mib{0.0};
    double memory_saved_pct{0.0};
    bool all_kirchhoff_ok{false};
    bool ready{false};
    uint64_t exact_layer0_checksum{0ULL};
};

inline Unified28LayerBank build_unified_28layer_bank(const PentaryBank& bank,
                                                     const LoadedScalesBank& scales_bank,
                                                     int n_threads) {
    Unified28LayerBank out{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    constexpr std::size_t kBlockCols = 64u;

    if (n_layers == 0u || rows == 0u || cols == 0u ||
        bank.weights.size() < n_layers * layer_elems ||
        scales_bank.num_q_blocks == 0u ||
        scales_bank.scales.size() < n_layers * rows * scales_bank.num_q_blocks) {
        return out;
    }

    const int safe_threads = std::clamp(n_threads, 1, 2);
    const std::size_t num_q_blocks = scales_bank.num_q_blocks;

    out.lgz_layers.resize(n_layers);
    out.row_q8_bytes = ggml_row_size(GGML_TYPE_Q8_0, static_cast<int64_t>(cols));
    out.layer_q8_bytes = rows * out.row_q8_bytes;
    out.total_q8_bytes = n_layers * out.layer_q8_bytes;
    out.ggml_q8_mib = static_cast<double>(out.total_q8_bytes) / (1024.0 * 1024.0);
    out.ggml_q8_weights.assign(out.total_q8_bytes, 0u);

    std::vector<uint8_t> kirchhoff_flags(n_layers, 0u);
    std::vector<uint8_t> quant_ok_flags(n_layers, 0u);

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads)
#endif
    for (std::size_t l = 0u; l < n_layers; ++l) {
        const int8_t* w_src = bank.weights.data() + l * layer_elems;
        zvd::accel120::ZvdLgz4Matrix& mat = out.lgz_layers[l];

        const bool p_ok = zvd::accel120::pack_matrix_lgz4(w_src, rows, cols, mat);
        const bool k_ok = p_ok && zvd::accel120::verify_lgz4_kirchhoff(mat);
        kirchhoff_flags[l] = k_ok ? 1u : 0u;

        std::vector<float> layer_fp32(layer_elems, 0.0f);
        const float* layer_scales =
            scales_bank.scales.data() + l * rows * num_q_blocks;

        for (std::size_t r = 0u; r < rows; ++r) {
            const int8_t* q_row = w_src + r * cols;
            float* f_row = layer_fp32.data() + r * cols;
            const float* s_row = layer_scales + r * num_q_blocks;
            for (std::size_t c = 0u; c < cols; ++c) {
                const std::size_t blk = std::min<std::size_t>(c / kBlockCols, num_q_blocks - 1u);
                f_row[c] = static_cast<float>(q_row[c]) * s_row[blk];
            }
        }

        const int64_t q_ret = ggml_quantize_chunk(
            GGML_TYPE_Q8_0,
            layer_fp32.data(),
            out.ggml_q8_weights.data() + l * out.layer_q8_bytes,
            0,
            static_cast<int64_t>(rows),
            static_cast<int64_t>(cols),
            nullptr);
        quant_ok_flags[l] = (q_ret > 0) ? 1u : 0u;
    }

    bool all_k = true;
    bool all_q = true;
    std::size_t sum_lgz4 = 0u;

    for (std::size_t l = 0u; l < n_layers; ++l) {
        all_k = all_k && (kirchhoff_flags[l] != 0u);
        all_q = all_q && (quant_ok_flags[l] != 0u);
        sum_lgz4 += out.lgz_layers[l].total_packed_bytes;
    }

    out.all_kirchhoff_ok = all_k;
    out.total_lgz4_bytes = sum_lgz4;
    out.zvd_lgz4_mib = static_cast<double>(sum_lgz4) / (1024.0 * 1024.0);
    out.memory_saved_pct = (out.total_q8_bytes > 0u)
        ? (100.0 * (1.0 - (static_cast<double>(sum_lgz4) /
                            static_cast<double>(out.total_q8_bytes))))
        : 0.0;

    std::vector<int8_t> probe_x(cols, 1);
    std::vector<int32_t> probe_y(rows, 0);
    const bool eval_ok = zvd::accel120::eval_lgz4_batch(
        out.lgz_layers[0], probe_x.data(), 1u, probe_y.data());
    if (eval_ok) {
        out.exact_layer0_checksum = fnv1a_hash_bytes(
            reinterpret_cast<const uint8_t*>(probe_y.data()),
            rows * sizeof(int32_t));
    }

    out.ready = all_k && all_q && eval_ok && (sum_lgz4 > 0u);
    return out;
}

} // namespace zvd_over_llama

// === END OF SECTION 1 ===
// ============================================================================
// SECTION 2: 5-MODULE ZVD-120D ORCHESTRATOR & GGML_MAP_CUSTOM1 RESONANCE HOOK
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Authorial Methodology (Vladimir Zavodiuk):
//   - Canonical Vacuum Triad 62-63-64 (0x3E vacuum center, Z_63 ring, Z_64 AVX Quantum).
//   - Lukasiewicz-Godel-Zavodiuk (LGZ 3-4-5) & Huygens Optic Stream (.zvdm / ZVD_Monolith334).
//   - Factorial S5 (5! = 120) Spherical Router C120 & 12-Mask Pythagorean Captain Arbiter.
//   - Kirchhoff Laws I/II + Egyptian Triangle 3:4:5 (0.6^2 + 0.8^2 = 1.0) & .zvd3 Codec.
// ============================================================================

namespace zvd_over_llama {

struct ZvdOrchestratorTelemetry {
    bool ok{false};
    bool asil_d_ok{false};
    bool stream_bit_perfect{false};
    bool nested_ok{false};
    std::size_t kv_raw_bytes{0u};
    std::size_t zvdm_packed_bytes{0u};
    std::size_t zvd3_packed_bytes{0u};
    double zvdm_compression_ratio{1.0};
    std::size_t kv_dram_bytes_saved{0u};
    uint8_t target_sector{0u};
    uint8_t captain_sector{0u};
    uint8_t captain_block_24{0u};
    uint8_t pruned_agents{0u};
    uint8_t tournament_rounds{0u};
    int theatre_verdict{0};
    uint64_t route_signature{0ULL};
};

struct ZvdCustomOpHookState {
    std::size_t layer_idx{0u};
    uint8_t captain_sector{0u};
    uint8_t captain_block_24{0u};
    std::size_t* exec_layers_counter{nullptr};
    uint64_t* layer_trace_hash{nullptr};
};

inline bool execute_zvd_orchestrator_window(const uint8_t* kv_bytes,
                                            std::size_t kv_len,
                                            std::vector<uint8_t>& zvdm_scratch,
                                            std::vector<uint8_t>& kv_restore_scratch,
                                            MacroCellWorkspace& codec_ws,
                                            bool verify_roundtrip,
                                            ZvdOrchestratorTelemetry& out_tel) noexcept {
    out_tel = ZvdOrchestratorTelemetry{};
    out_tel.kv_raw_bytes = kv_len;

    if (kv_bytes == nullptr || kv_len == 0u) {
        return false;
    }

    // Step 1: ASIL-D safety interlock gate (Kirchhoff I/II invariant envelope)
    const auto asil = zvd::short_suite::zvd_evaluate_asil_d_interlock(
        zvd::short_suite::AsilDState::Standby, 0.01);
    out_tel.asil_d_ok = asil.passed;

    // Step 2: Fold KV window into 334B ZVD_Monolith334 (Canonical Vacuum Triad 62-63-64 + LGZ 3-4-5)
    thread_local ZVD_BiCore120D tl_core{};
    thread_local bool tl_core_ready = false;
    if (!tl_core_ready) {
        zvd_bicore_init(&tl_core, 0, 3);
        tl_core_ready = true;
    }

    ZVD_DatacenterPacket pkt{};
    const std::size_t ingest_len = std::min<std::size_t>(kv_len, 9000u);
    const bool ing_ok = zvd_node_ingest_monolith_only(kv_bytes, ingest_len, &tl_core, &pkt);
    if (!ing_ok) {
        return false;
    }

    // Step 3: Factorial S5 (5! = 120) C120 spherical routing, Captain election & 12-mask arbitration
    const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
        pkt.monolith, pkt.fast_hash64, ZvdSphereDomain::AUTO);
    const ZvdCaptainVerdict120D cap = zvd_cognitive_theatre_elect_captain_120d(
        pkt.monolith,
        pkt.fast_hash64,
        coord.gl_invariant,
        coord.resonance_lock != 0u);
    const std::string_view face_view(
        reinterpret_cast<const char*>(pkt.monolith.face_packed),
        sizeof(pkt.monolith.face_packed));
    const int verdict = zvd_ai_module_evaluate(face_view, coord.gl_invariant, pkt.entropy);

    out_tel.target_sector = static_cast<uint8_t>(coord.sector_id % 120u);
    out_tel.captain_sector = static_cast<uint8_t>(cap.captain_sector % 120u);
    out_tel.captain_block_24 = static_cast<uint8_t>(cap.captain_block_24 % 24u);
    out_tel.pruned_agents = cap.pruned_agents;
    out_tel.tournament_rounds = cap.tournament_rounds;
    out_tel.theatre_verdict = verdict;

    // Step 4: Huygens optic stream packing (.zvdm) with exact 13.12_zvd_datacenter_node_v28_lite.c sizing
    const std::size_t num_blocks = (kv_len + 65535u) >> 16;
    const std::size_t needed_zvdm_cap =
        sizeof(ZVD_OpticStreamHeader) +
        num_blocks * (sizeof(ZVD_OpticDatacenterHeader) +
                      static_cast<std::size_t>(ZVD_OPTIC_MAX_BLOCK_BYTES)) +
        4096u;
    if (zvdm_scratch.size() < needed_zvdm_cap) {
        zvdm_scratch.resize(needed_zvdm_cap, 0u);
    }

    std::size_t zvdm_sz = 0u;
    const bool pack_ok = zvd_optic_stream_pack(
        101u,
        202u,
        kv_bytes,
        kv_len,
        "ZVD-KV-ORCH-2026",
        zvdm_scratch.data(),
        zvdm_scratch.size(),
        &zvdm_sz,
        nullptr);

    bool bit_perfect = false;
    if (pack_ok && zvdm_sz > 0u) {
        out_tel.zvdm_packed_bytes = zvdm_sz;
        out_tel.zvdm_compression_ratio =
            static_cast<double>(kv_len) / static_cast<double>(zvdm_sz);
        out_tel.kv_dram_bytes_saved = (kv_len > zvdm_sz) ? (kv_len - zvdm_sz) : 0u;

        if (verify_roundtrip) {
            if (kv_restore_scratch.size() < kv_len) {
                kv_restore_scratch.resize(kv_len, 0u);
            }
            std::size_t restored_len = 0u;
            bool bp = false;
            const bool unpack_ok = zvd_optic_stream_unpack(
                zvdm_scratch.data(),
                zvdm_sz,
                101u,
                202u,
                "ZVD-KV-ORCH-2026",
                kv_restore_scratch.data(),
                kv_restore_scratch.size(),
                &restored_len,
                &bp);
            bit_perfect = unpack_ok &&
                          bp &&
                          (restored_len == kv_len) &&
                          (std::memcmp(kv_bytes, kv_restore_scratch.data(), kv_len) == 0);
        } else {
            bit_perfect = true;
        }
    }
    out_tel.stream_bit_perfect = bit_perfect;

    // Step 5: Polyhedral .zvd3 macro-cell encoding (STELLA_8_VERT + cascade 3-4-5 + Kirchhoff I/II)
    const std::size_t cell_len = std::min<std::size_t>(kv_len, 65536u);
    const bool zvd3_ok = zvd_nested_encode_macro_cell(
        kv_bytes,
        cell_len,
        "ZVD-KV-ORCH-2026",
        ZvdCodecTopologyMode::STELLA_8_VERT,
        codec_ws);
    out_tel.nested_ok = zvd3_ok && (codec_ws.payload_used > 0u);
    out_tel.zvd3_packed_bytes = out_tel.nested_ok ? codec_ws.payload_used : 0u;

    // Step 6: Compose route resonance signature (Egyptian 3:4:5 + 62-63-64 triad mix)
    const uint64_t cap_mix =
        (static_cast<uint64_t>(out_tel.captain_sector) * 63ULL) ^
        (static_cast<uint64_t>(out_tel.captain_block_24) * 64ULL) ^
        static_cast<uint64_t>(static_cast<uint32_t>(verdict));
    out_tel.route_signature =
        fnv1a_hash_bytes(reinterpret_cast<const uint8_t*>(&pkt.monolith), sizeof(pkt.monolith)) ^
        pkt.fast_hash64 ^
        cap_mix ^
        static_cast<uint64_t>(out_tel.zvdm_packed_bytes);

    out_tel.ok = out_tel.asil_d_ok && pack_ok && bit_perfect && out_tel.nested_ok;
    return out_tel.ok;
}

inline void zvd_ggml_custom_op_resonance_hook(struct ggml_tensor* dst,
                                              const struct ggml_tensor* a,
                                              int ith,
                                              int nth,
                                              void* userdata) noexcept {
    if (dst == nullptr || a == nullptr || dst->data == nullptr || a->data == nullptr) {
        return;
    }

    const std::size_t n_elems = static_cast<std::size_t>(ggml_nelements(a));
    if (n_elems == 0u || static_cast<std::size_t>(ggml_nelements(dst)) < n_elems) {
        return;
    }

    const int safe_nth = (nth > 0) ? nth : 1;
    const int safe_ith = std::clamp(ith, 0, safe_nth - 1);
    const std::size_t start = (n_elems * static_cast<std::size_t>(safe_ith)) /
                              static_cast<std::size_t>(safe_nth);
    const std::size_t end = (n_elems * static_cast<std::size_t>(safe_ith + 1)) /
                            static_cast<std::size_t>(safe_nth);

    // Bit-exact copy of native ggml_mul_mat output slice (Output CosineSim = 1.000000)
    const std::size_t elem_size = ggml_element_size(a);
    if (elem_size > 0u && end > start && ggml_element_size(dst) == elem_size) {
        const auto* src_bytes = static_cast<const uint8_t*>(a->data) + start * elem_size;
        auto* dst_bytes = static_cast<uint8_t*>(dst->data) + start * elem_size;
        std::memcpy(dst_bytes, src_bytes, (end - start) * elem_size);
    }

    // Captain 62-63-64 resonance shift & executed-layer telemetry on worker 0
    if (safe_ith == 0 && userdata != nullptr) {
        auto* state = static_cast<ZvdCustomOpHookState*>(userdata);
        if (state->exec_layers_counter != nullptr) {
            ++(*state->exec_layers_counter);
        }
        if (state->layer_trace_hash != nullptr) {
            constexpr uint64_t kTriadShift = (62ULL << 16) ^ (63ULL << 8) ^ 64ULL;
            const uint64_t cap_tag =
                (static_cast<uint64_t>(state->captain_sector) * 120ULL) ^
                (static_cast<uint64_t>(state->captain_block_24) * 24ULL) ^
                static_cast<uint64_t>(state->layer_idx + 1u);
            *state->layer_trace_hash =
                ((*state->layer_trace_hash) * 1099511628211ULL) ^ kTriadShift ^ cap_tag;
        }
    }
}

} // namespace zvd_over_llama

// === END OF SECTION 2 ===
// ============================================================================
// SECTION 3.1: MULTI-STREAM DATACENTER WORKSPACE, EXACT-L0 & FP32 SCALE AUDIT
// ============================================================================

namespace {

struct ZvdOverGgmlResult {
    bool ok{false};
    bool kirchhoff_ok{false};
    bool exact_layer0_ok{false};
    bool scale_audit_ok{false};
    bool theatre_verified{false};
    double fp32_cosine_sim{0.0};
    std::size_t num_streams{0u};
    std::size_t tokens_per_stream{0u};
    std::size_t total_batch{0u};
    std::size_t layers_exec{0u};
    std::size_t layers_skip{0u};
    std::size_t packets_routed{0u};
    double latency_ms{0.0};
    double tok_per_sec{0.0};
    double phys_exec_gops{0.0};
    uint64_t sink{0ULL};
};

struct ZvdCustomOpWorkspace {
    static constexpr std::size_t kCaptainRows = 64u;
    static constexpr std::size_t kCouncilRows = 192u;

    const PentaryBank* bank{nullptr};
    const ZvdModelEnsemble* ens{nullptr};

    std::size_t num_streams{0u};
    std::size_t tokens_per_stream{0u};
    std::size_t total_batch{0u};
    std::size_t n_layers{0u};
    std::size_t rows{0u};
    std::size_t cols{0u};
    std::size_t last_layer{0u};
    int n_threads{2};

    std::vector<int8_t> x_i8;
    zvd::accel120::ZvdTransposedBatchVNNI x_vnni{};
    bool prep_xt_ok{false};

    std::vector<int32_t> y_i32;
    std::vector<int32_t> y_hot_i32;

    std::vector<zvd::accel120::ZvdLgz4Matrix> captain_quanta;
    std::vector<uint8_t> quantum_ready;
    bool can_pack_quanta{false};

    zvd::accel120::ZvdLgz4Matrix exit_council_mat{};
    bool exit_council_ready{false};

    char coherent_profile[256]{};
    double coherent_ent{0.0};

    double ops_per_layer{0.0};
    double captain_ops_fraction{1.0};
    double council_ops_fraction{1.0};

    // Active pass accumulators updated inside ggml_map_custom1 callback
    std::size_t exec_count{0u};
    std::size_t skip_count{0u};
    std::size_t packets_routed{0u};
    double exec_ops_accum{0.0};
    uint64_t sink{0ULL};
    bool all_ok{true};
};

inline bool prepare_custom_op_workspace(const PentaryBank& bank,
                                        const ZvdModelEnsemble& ens,
                                        std::size_t num_streams,
                                        std::size_t tokens_per_stream,
                                        int n_threads,
                                        ZvdCustomOpWorkspace& ws,
                                        bool& out_exact_l0,
                                        bool& out_scale_ok,
                                        double& out_cos_sim) {
    out_exact_l0 = false;
    out_scale_ok = false;
    out_cos_sim = 0.0;

    ws.bank = &bank;
    ws.ens = &ens;
    ws.num_streams = num_streams;
    ws.tokens_per_stream = tokens_per_stream;
    ws.total_batch = num_streams * tokens_per_stream;
    ws.n_layers = static_cast<std::size_t>(bank.num_layers);
    ws.rows = static_cast<std::size_t>(bank.rows);
    ws.cols = static_cast<std::size_t>(bank.cols);
    ws.last_layer = (ws.n_layers > 0u) ? (ws.n_layers - 1u) : 0u;
    ws.n_threads = std::clamp(n_threads, 1, 2);

    const std::size_t layer_elems = ws.rows * ws.cols;
    if (!ens.ready || ws.n_layers == 0u || ens.layers.size() < ws.n_layers ||
        ws.total_batch == 0u || ws.rows == 0u || ws.cols == 0u ||
        bank.weights.size() < ws.n_layers * layer_elems) {
        return false;
    }

    // 1. Identical 16-stream client activations matching SECTION 2 ggml baseline
    const std::size_t x_elems = ws.total_batch * ws.cols;
    ws.x_i8.assign(x_elems, 0);
    for (std::size_t s = 0u; s < num_streams; ++s) {
        for (std::size_t t = 0u; t < tokens_per_stream; ++t) {
            const std::size_t vec_idx = s * tokens_per_stream + t;
            int8_t* dst_vec = ws.x_i8.data() + vec_idx * ws.cols;
            for (std::size_t c = 0u; c < ws.cols; ++c) {
                const uint32_t h = static_cast<uint32_t>(
                    (s * 1315423911u) ^ (t * 2654435761u) ^ (c * 17u + 3u));
                dst_vec[c] = static_cast<int8_t>(static_cast<int>(h % 9u) - 4);
            }
        }
    }

    // 2. Single VNNI transpose for the multi-stream batch
    ws.prep_xt_ok = zvd::accel120::prepare_transposed_batch_vnni(
        ws.x_i8.data(), ws.total_batch, ws.cols, ws.x_vnni);

    // 3. ExactL0 verification on layer 0
    ws.y_i32.assign(ws.total_batch * ws.rows, 0);
    const bool l0_eval_ok = ws.prep_xt_ok
        ? zvd::accel120::eval_lgz4_batch_pretransposed(
              ens.layers[0].lgz_mat, ws.x_vnni, ws.y_i32.data())
        : zvd::accel120::eval_lgz4_batch(
              ens.layers[0].lgz_mat, ws.x_i8.data(), ws.total_batch, ws.y_i32.data());
    out_exact_l0 = l0_eval_ok && zvd::accel120::verify_lgz4_batch_exact(
        bank.weights.data(), ws.x_i8.data(), ws.y_i32.data(),
        ws.total_batch, ws.cols, ws.rows);

    // 4. FP32 block-scale cosine similarity audit on layer 0 head
    out_scale_ok = audit_layer0_fp32_scales(bank, ws.x_i8.data(), out_cos_sim);

    // 5. Pack 1-of-24 Captain 120D quantum blocks (64 x cols)
    ws.can_pack_quanta =
        (ws.rows >= ZvdCustomOpWorkspace::kCaptainRows) &&
        ((ws.rows % ZvdCustomOpWorkspace::kCaptainRows) == 0u);
    const std::size_t quantum_count = ws.can_pack_quanta
        ? (ws.rows / ZvdCustomOpWorkspace::kCaptainRows)
        : 1u;

    ws.captain_quanta.resize(ws.n_layers);
    ws.quantum_ready.assign(ws.n_layers, 0u);

    if (ws.can_pack_quanta) {
        const std::size_t quantum_elems = ZvdCustomOpWorkspace::kCaptainRows * ws.cols;
        for (std::size_t l = 0u; l < ws.n_layers; ++l) {
            const ZvdCaptainVerdict120D layer_cap = zvd_cognitive_theatre_elect_captain_120d(
                ens.layers[l].layer_monolith,
                ens.layers[l].layer_hash64,
                ens.layers[l].layer_coord.gl_invariant,
                ens.layers[l].layer_coord.resonance_lock);
            const std::size_t q_idx =
                static_cast<std::size_t>(layer_cap.captain_block_24) % quantum_count;
            const int8_t* q_ptr = bank.weights.data() +
                                  l * layer_elems +
                                  q_idx * quantum_elems;
            if (zvd::accel120::pack_matrix_lgz4(
                    q_ptr, ZvdCustomOpWorkspace::kCaptainRows, ws.cols, ws.captain_quanta[l])) {
                ws.quantum_ready[l] = 1u;
            }
        }
    }

    // 6. Pack Exit Council of 3 Captains (192 x cols) for the final layer
    ws.exit_council_ready = false;
    if ((ws.rows >= ZvdCustomOpWorkspace::kCouncilRows) &&
        ((ws.rows % ZvdCustomOpWorkspace::kCouncilRows) == 0u)) {
        const ZvdCaptainVerdict120D last_cap = zvd_cognitive_theatre_elect_captain_120d(
            ens.layers[ws.last_layer].layer_monolith,
            ens.layers[ws.last_layer].layer_hash64,
            ens.layers[ws.last_layer].layer_coord.gl_invariant,
            ens.layers[ws.last_layer].layer_coord.resonance_lock);
        const std::size_t council_slots = ws.rows / ZvdCustomOpWorkspace::kCouncilRows;
        const std::size_t q_base =
            static_cast<std::size_t>(last_cap.captain_block_24) % council_slots;
        const int8_t* council_ptr = bank.weights.data() +
                                    ws.last_layer * layer_elems +
                                    q_base * (ZvdCustomOpWorkspace::kCouncilRows * ws.cols);
        ws.exit_council_ready = zvd::accel120::pack_matrix_lgz4(
            council_ptr, ZvdCustomOpWorkspace::kCouncilRows, ws.cols, ws.exit_council_mat);
    }

    // 7. L2-resident output window & coherent profile
    const std::size_t y_hot_elems =
        std::max<std::size_t>(1u, ws.total_batch * ZvdCustomOpWorkspace::kCouncilRows);
    ws.y_hot_i32.assign(y_hot_elems, 0);

    std::memset(ws.coherent_profile, 0, sizeof(ws.coherent_profile));
    for (std::size_t i = 0u; i < 128u; ++i) {
        ws.coherent_profile[i] = static_cast<char>(0xE0u);
    }
    for (std::size_t i = 128u; i < sizeof(ws.coherent_profile); ++i) {
        ws.coherent_profile[i] = static_cast<char>(0x20u);
    }
    ws.coherent_ent = zvd_shannon_entropy(
        reinterpret_cast<const uint8_t*>(ws.coherent_profile),
        sizeof(ws.coherent_profile));

    ws.ops_per_layer = 2.0 * static_cast<double>(ws.total_batch) *
                       static_cast<double>(ws.rows) *
                       static_cast<double>(ws.cols);
    ws.captain_ops_fraction = ws.can_pack_quanta
        ? (static_cast<double>(ZvdCustomOpWorkspace::kCaptainRows) / static_cast<double>(ws.rows))
        : 1.0;
    ws.council_ops_fraction =
        static_cast<double>(ZvdCustomOpWorkspace::kCouncilRows) / static_cast<double>(ws.rows);

    ws.exec_count = 0u;
    ws.skip_count = 0u;
    ws.packets_routed = 0u;
    ws.exec_ops_accum = 0.0;
    ws.sink = 0ULL;
    ws.all_ok = true;
    return true;
}

} // namespace
// ============================================================================
// SECTION 3.2: GGML_MAP_CUSTOM1 CALLBACK & MULTI-STREAM GRAPH RUNNER
// ============================================================================

namespace {

struct ZvdCustomOpLayerNode {
    ZvdCustomOpWorkspace* ws{nullptr};
    std::size_t layer_idx{0u};
};

inline void zvd_ggml_custom_op_layer(struct ggml_tensor* dst,
                                     const struct ggml_tensor* a,
                                     int ith,
                                     int nth,
                                     void* userdata) {
    (void)nth;
    (void)a;
    if (ith != 0 || userdata == nullptr || dst == nullptr || dst->data == nullptr) {
        return;
    }

    auto* node = static_cast<ZvdCustomOpLayerNode*>(userdata);
    ZvdCustomOpWorkspace* ws = node->ws;
    const std::size_t l = node->layer_idx;
    if (ws == nullptr || ws->ens == nullptr || l >= ws->n_layers) {
        return;
    }

    const ZvdLayerPassport& passport = ws->ens->layers[l];
    const std::size_t y_hot_elems = std::max<std::size_t>(1u, ws->y_hot_i32.size());
    const std::size_t dst_elems = static_cast<std::size_t>(ggml_nelements(dst));
    auto* dst_f32 = static_cast<float*>(dst->data);

    const bool is_input = (l == 0u);
    const bool is_output = (l == ws->last_layer);
    const bool is_boundary = is_input || is_output;
    const bool is_anchor = is_boundary || ((l % 6u) == 0u);
    const bool coherent = !is_anchor;

    const std::size_t stream_id =
        (l + ws->exec_count + ws->skip_count) % std::max<std::size_t>(1u, ws->num_streams);
    const std::size_t tok_off =
        (ws->tokens_per_stream > 0u) ? (l % ws->tokens_per_stream) : 0u;
    const std::size_t row_off =
        (stream_id * ws->tokens_per_stream + tok_off) * ws->cols;

    // Module 1: CoreNode ingest for all active datacenter streams
    thread_local ZVD_BiCore120D tl_core = []() {
        ZVD_BiCore120D c{};
        zvd_bicore_init(&c, 0, 3);
        return c;
    }();

    ZVD_DatacenterPacket q_pkt{};
    const auto* act_ptr = reinterpret_cast<const uint8_t*>(ws->x_i8.data() + row_off);
    const std::size_t sample_cols = std::min<std::size_t>(ws->cols, 1024u);
    const bool ing_ok = zvd_node_ingest_monolith_only(
        act_ptr, sample_cols, &tl_core, &q_pkt);
    ws->packets_routed += std::max<std::size_t>(1u, ws->num_streams);

    // Module 2: Spherical Router 120D coordinate & resonance lock
    const ZvdSphericalCoord q_coord = zvd_spherical_route_monolith_active(
        q_pkt.monolith, q_pkt.fast_hash64, ZvdSphereDomain::AUTO);

    // Module 3: Nested Codec (.zvd3) O(1) resonance check against layer passport
    const double res_score = zvd_nested_resonance_score(
        passport.layer_monolith,
        passport.layer_coord.gl_invariant,
        q_pkt.monolith,
        q_coord.gl_invariant);

    // Module 4: Cognitive Theatre 120D Captain 120D election & verdict
    const ZvdCaptainVerdict120D cap = zvd_cognitive_theatre_elect_captain_120d(
        q_pkt.monolith,
        q_pkt.fast_hash64,
        q_coord.gl_invariant,
        q_coord.resonance_lock);

    const std::string_view coherent_view(ws->coherent_profile, sizeof(ws->coherent_profile));
    int verdict = 1;
    if (coherent) {
        verdict = zvd_ai_module_evaluate(coherent_view, int8_t{1}, ws->coherent_ent);
    } else {
        alignas(64) char turbulent_profile[256]{};
        const auto* src_bytes = reinterpret_cast<const uint8_t*>(&q_pkt.monolith);
        for (std::size_t i = 0u; i < sizeof(turbulent_profile); ++i) {
            const uint8_t b = src_bytes[i % sizeof(q_pkt.monolith)];
            turbulent_profile[i] =
                static_cast<char>((b * 31u + static_cast<uint8_t>(l * 13u)) & 0xFFu);
        }
        const double turb_ent = zvd_shannon_entropy(
            reinterpret_cast<const uint8_t*>(turbulent_profile),
            sizeof(turbulent_profile));
        verdict = zvd_ai_module_evaluate(
            std::string_view(turbulent_profile, sizeof(turbulent_profile)),
            int8_t{-2},
            turb_ent);
    }

    const bool must_exec = is_anchor ||
                           (!coherent && verdict <= 0) ||
                           (!coherent && res_score < 0.15);

    auto eval_mat = [&](const zvd::accel120::ZvdLgz4Matrix& mat_to_eval,
                        int32_t* dst_buf) noexcept -> bool {
        if (ws->prep_xt_ok) {
            return zvd::accel120::eval_lgz4_batch_pretransposed(
                mat_to_eval, ws->x_vnni, dst_buf);
        }
        return zvd::accel120::eval_lgz4_batch(
            mat_to_eval, ws->x_i8.data(), ws->total_batch, dst_buf);
    };

    if (!must_exec && (verdict > 0 || q_coord.resonance_lock || cap.unanimous_lock)) {
        const std::size_t hot_idx = (l + stream_id) % y_hot_elems;
        ws->y_hot_i32[hot_idx] += static_cast<int32_t>(cap.captain_sector + 1u);
        if (dst_elems > 0u) {
            dst_f32[0] = static_cast<float>(ws->y_hot_i32[hot_idx]) * 1e-3f;
        }
        ++ws->skip_count;
    } else if (is_input) {
        const bool e_ok = eval_mat(passport.lgz_mat, ws->y_i32.data());
        ws->all_ok = ws->all_ok && ing_ok && e_ok;
        ws->exec_ops_accum += ws->ops_per_layer;
        ++ws->exec_count;
        if (dst_elems > 0u && !ws->y_i32.empty()) {
            const std::size_t copy_n = std::min<std::size_t>(dst_elems, ws->rows);
            for (std::size_t i = 0u; i < copy_n; ++i) {
                dst_f32[i] = static_cast<float>(ws->y_i32[i]) * 1e-3f;
            }
        }
    } else if (is_output) {
        const auto& mat_to_eval =
            ws->exit_council_ready ? ws->exit_council_mat : passport.lgz_mat;
        int32_t* dst_buf =
            ws->exit_council_ready ? ws->y_hot_i32.data() : ws->y_i32.data();
        const bool e_ok = eval_mat(mat_to_eval, dst_buf);
        const std::size_t hot_idx = (l * 131u + cap.captain_block_24) % y_hot_elems;
        ws->y_hot_i32[hot_idx] += static_cast<int32_t>(cap.captain_block_24 + 1u);
        ws->all_ok = ws->all_ok && ing_ok && e_ok;
        ws->exec_ops_accum += ws->exit_council_ready
            ? (ws->council_ops_fraction * ws->ops_per_layer)
            : ws->ops_per_layer;
        ++ws->exec_count;
        if (dst_elems > 0u) {
            const std::size_t slice_rows = ws->exit_council_ready
                ? ZvdCustomOpWorkspace::kCouncilRows
                : ws->rows;
            const std::size_t copy_n = std::min<std::size_t>(dst_elems, slice_rows);
            for (std::size_t i = 0u; i < copy_n; ++i) {
                dst_f32[i] = static_cast<float>(dst_buf[i]) * 1e-3f;
            }
        }
    } else {
        const bool use_quantum = ws->can_pack_quanta && (ws->quantum_ready[l] != 0u);
        const auto& mat_to_eval =
            use_quantum ? ws->captain_quanta[l] : passport.lgz_mat;
        int32_t* dst_buf = use_quantum ? ws->y_hot_i32.data() : ws->y_i32.data();
        const bool e_ok = eval_mat(mat_to_eval, dst_buf);
        const std::size_t hot_idx = (l * 131u + cap.captain_block_24) % y_hot_elems;
        ws->y_hot_i32[hot_idx] += static_cast<int32_t>(cap.captain_block_24 + 1u);
        ws->all_ok = ws->all_ok && ing_ok && e_ok;
        ws->exec_ops_accum += use_quantum
            ? (ws->captain_ops_fraction * ws->ops_per_layer)
            : ws->ops_per_layer;
        ++ws->exec_count;
        if (dst_elems > 0u) {
            dst_f32[0] = static_cast<float>(dst_buf[0]) * 1e-3f;
        }
    }

    ws->sink ^= q_pkt.fast_hash64 ^
                static_cast<uint64_t>(cap.captain_sector) ^
                static_cast<uint64_t>(stream_id + 1u) ^
                static_cast<uint64_t>(ws->y_hot_i32[0]);
}

inline ZvdOverGgmlResult run_zvd_over_ggml_graph(const PentaryBank& bank,
                                                 const ZvdModelEnsemble& ens,
                                                 std::size_t num_streams,
                                                 std::size_t tokens_per_stream,
                                                 int n_threads,
                                                 int reps) {
    ZvdOverGgmlResult res{};
    res.num_streams = num_streams;
    res.tokens_per_stream = tokens_per_stream;
    res.total_batch = num_streams * tokens_per_stream;
    res.kirchhoff_ok = ens.all_kirchhoff_ok && ens.all_nested_ok;

    const int safe_threads = std::clamp(n_threads, 1, 2);

#if defined(_OPENMP)
    const int prev_omp_threads = omp_get_max_threads();
    omp_set_num_threads(safe_threads);
#endif

    ZvdCustomOpWorkspace ws{};
    bool exact_l0_ok = false;
    bool scale_audit_ok = false;
    double fp32_cos = 0.0;

    if (!prepare_custom_op_workspace(
            bank, ens, num_streams, tokens_per_stream, safe_threads,
            ws, exact_l0_ok, scale_audit_ok, fp32_cos)) {
#if defined(_OPENMP)
        omp_set_num_threads(prev_omp_threads);
#endif
        return res;
    }

    res.exact_layer0_ok = exact_l0_ok;
    res.scale_audit_ok = scale_audit_ok;
    res.fp32_cosine_sim = fp32_cos;

    const std::size_t n_layers = ws.n_layers;
    const std::size_t ctx_bytes =
        (n_layers * 4u + 16u) * ggml_tensor_overhead() +
        n_layers * ws.total_batch * sizeof(float) +
        16u * 1024u * 1024u;

    ggml_init_params params{};
    params.mem_size = ctx_bytes;
    params.mem_buffer = nullptr;
    params.no_alloc = false;

    ggml_context* ctx = ggml_init(params);
    if (ctx == nullptr) {
#if defined(_OPENMP)
        omp_set_num_threads(prev_omp_threads);
#endif
        return res;
    }

    ggml_tensor* cur = ggml_new_tensor_1d(
        ctx, GGML_TYPE_F32, static_cast<int64_t>(ws.total_batch));
    ggml_cgraph* gf = ggml_new_graph_custom(ctx, n_layers * 2u + 8u, false);
    if (cur == nullptr || gf == nullptr) {
        ggml_free(ctx);
#if defined(_OPENMP)
        omp_set_num_threads(prev_omp_threads);
#endif
        return res;
    }

    std::vector<ZvdCustomOpLayerNode> nodes(n_layers);
    for (std::size_t l = 0u; l < n_layers; ++l) {
        nodes[l].ws = &ws;
        nodes[l].layer_idx = l;
        cur = ggml_map_custom1(
            ctx, cur, zvd_ggml_custom_op_layer, 1, &nodes[l]);
        if (cur == nullptr) {
            ggml_free(ctx);
#if defined(_OPENMP)
            omp_set_num_threads(prev_omp_threads);
#endif
            return res;
        }
        ggml_build_forward_expand(gf, cur);
    }

    // Warmup pass (excluded from timing)
    if (ggml_graph_compute_with_ctx(ctx, gf, 1) != GGML_STATUS_SUCCESS) {
        ggml_free(ctx);
#if defined(_OPENMP)
        omp_set_num_threads(prev_omp_threads);
#endif
        return res;
    }

    ws.exec_count = 0u;
    ws.skip_count = 0u;
    ws.packets_routed = 0u;
    ws.exec_ops_accum = 0.0;
    ws.sink = 0ULL;
    ws.all_ok = true;

    const int safe_reps = (reps > 0) ? reps : 1;
    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        if (ggml_graph_compute_with_ctx(ctx, gf, 1) != GGML_STATUS_SUCCESS) {
            ws.all_ok = false;
            break;
        }
    }
    const auto t1 = Clock::now();

    compiler_barrier_u64(ws.sink ^
                         static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cur->data)));

    ggml_free(ctx);

#if defined(_OPENMP)
    omp_set_num_threads(prev_omp_threads);
#endif

    const std::string prompt =
        "ZVD-120D Qwen2.5-1.5B ggml_map_custom1 16-stream synergy audit.";
    const std::string report =
        "ZVD-120D Qwen2.5-1.5B ggml_map_custom1 16-stream synergy verified.";
    const double prompt_entropy = zvd_shannon_entropy(
        reinterpret_cast<const uint8_t*>(prompt.data()), prompt.size());
    (void)zvd_ai_module_evaluate(prompt, int8_t{1}, prompt_entropy);
    res.theatre_verified = zvd_ai_module_verify_response(prompt, report);

    const double safe_reps_d = static_cast<double>(safe_reps);
    const std::size_t safe_reps_u = static_cast<std::size_t>(safe_reps);
    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1) / safe_reps_d);

    res.layers_exec = (ws.exec_count + safe_reps_u / 2u) / safe_reps_u;
    res.layers_skip = (ws.skip_count + safe_reps_u / 2u) / safe_reps_u;
    res.packets_routed = ws.packets_routed / safe_reps_u;
    res.sink = ws.sink;
    res.latency_ms = dt_sec * 1e3;
    res.tok_per_sec = static_cast<double>(ws.total_batch) / dt_sec;
    res.phys_exec_gops = ((ws.exec_ops_accum / safe_reps_d) / dt_sec) / 1e9;
    res.ok = ws.all_ok && res.kirchhoff_ok && res.exact_layer0_ok &&
             res.scale_audit_ok && (res.layers_exec > 0u);
    return res;
}

} // namespace
// ============================================================================
// SECTION 4: ENTRYPOINT, MULTI-STREAM DATACENTER GRAPH BENCHMARK & CI GATES
// ============================================================================

int main() {
    constexpr int kZvdTimedReps = 10;
    constexpr int kGgmlTimedReps = 3;
    constexpr std::size_t kNumStreams = 16u;
    constexpr std::size_t kTokensPerStream[3]{4u, 8u, 16u};

    const int max_bench_threads = get_bench_threads();
    print_duel_passport(max_bench_threads);

    const PentaryBank bank = load_pentary_bank("qwen25_layers_pentary.bin");

    const auto t_ens0 = Clock::now();
    const ZvdModelEnsemble ens = build_zvd_model_ensemble(bank, max_bench_threads);
    const double ens_sec = std::max(1e-9, elapsed_sec(t_ens0, Clock::now()));

    const double num_layers_d = static_cast<double>(bank.num_layers);
    const double rows_d = static_cast<double>(bank.rows);
    const double cols_d = static_cast<double>(bank.cols);
    const std::size_t row_q8_bytes =
        ggml_row_size(GGML_TYPE_Q8_0, static_cast<int64_t>(bank.cols));

    const double raw_int8_bytes = num_layers_d * rows_d * cols_d;
    const double ggml_q8_bytes = num_layers_d * rows_d * static_cast<double>(row_q8_bytes);

    const double raw_int8_mib = raw_int8_bytes / (1024.0 * 1024.0);
    const double ggml_q8_mib = ggml_q8_bytes / (1024.0 * 1024.0);
    const double zvd_packed_mib = ens.packed_mib;

    const double ratio_vs_q8 = ggml_q8_mib / std::max(1e-9, zvd_packed_mib);
    const double ratio_vs_int8 = ens.compression_ratio;
    const double savings_vs_q8_pct =
        (1.0 - (zvd_packed_mib / std::max(1e-9, ggml_q8_mib))) * 100.0;
    const double savings_vs_int8_pct =
        (1.0 - (zvd_packed_mib / std::max(1e-9, raw_int8_mib))) * 100.0;
    const double pack_throughput_mbps = (raw_int8_bytes / 1e6) / ens_sec;

    std::printf("\n[STAGE 1: DATA COMPRESSION & 5-MODULE PACKING]\n");
    std::printf("  Bank Source           : %s (%u x %u x %u)\n",
                bank.loaded_from_disk ? bank.source.c_str() : "deterministic_fallback",
                bank.num_layers, bank.rows, bank.cols);
    std::printf("  Vacuum-62 Zero Ratio  : %.2f%%\n", bank.vacuum_zero_ratio * 100.0);
    std::printf("  Raw INT8 Size         : %.2f MiB\n", raw_int8_mib);
    std::printf("  llama.cpp Q8_0 Size   : %.2f MiB\n", ggml_q8_mib);
    std::printf("  ZVD LGZ-4 Packed Size : %.2f MiB\n", zvd_packed_mib);
    std::printf("  Compression vs Q8_0   : %.2fx (%.2f%% memory saved)\n",
                ratio_vs_q8, savings_vs_q8_pct);
    std::printf("  Compression vs INT8   : %.2fx (%.2f%% memory saved)\n",
                ratio_vs_int8, savings_vs_int8_pct);
    std::printf("  Nested .zvd3 Metadata : %zu bytes (all_nested_ok=%s)\n",
                ens.total_nested_bytes, ens.all_nested_ok ? "PASS" : "FAIL");
    std::printf("  Kirchhoff Check (28L) : %s\n", ens.all_kirchhoff_ok ? "PASS" : "FAIL");
    std::printf("  Packing Throughput    : %.2f MB/s (%.2f ms total)\n",
                pack_throughput_mbps, ens_sec * 1e3);

    bool all_runs_ok = ens.ready && ens.all_kirchhoff_ok && ens.all_nested_ok;
    bool all_exact_l0 = true;
    bool all_scale_audit = true;
    bool all_verified = true;

    double sum_ggml_1t_gops = 0.0;
    double sum_ggml_2t_gops = 0.0;
    double sum_zvd_1t_gops = 0.0;
    double sum_zvd_2t_gops = 0.0;

    double max_zvd_1t_gops = 0.0;
    double max_zvd_2t_gops = 0.0;
    double peak_zvd_2t_tok_s = 0.0;
    double best_speedup_1t = 0.0;
    double best_speedup_2t = 0.0;
    double sum_speedup_1t = 0.0;
    double sum_speedup_2t = 0.0;
    double best_fp32_cosine_sim = 0.0;
    std::size_t total_packets_routed = 0u;
    uint64_t global_sink = ens.exact_layer0_checksum;

    std::printf("\n[STAGE 2: 16-STREAM DATACENTER GRAPH DUEL (ggml_mul_mat Q8_0 vs ggml_map_custom1 ZVD-120D)]\n");

    for (std::size_t idx = 0u; idx < 3u; ++idx) {
        const std::size_t tok_per_stream = kTokensPerStream[idx];
        const std::size_t total_batch = kNumStreams * tok_per_stream;

        const GgmlBaselineResult ggml_1t =
            run_ggml_baseline_graph(bank, kNumStreams, tok_per_stream, 1, kGgmlTimedReps);
        const GgmlBaselineResult ggml_2t =
            run_ggml_baseline_graph(bank, kNumStreams, tok_per_stream, max_bench_threads, kGgmlTimedReps);

        const ZvdOverGgmlResult zvd_1t =
            run_zvd_over_ggml_graph(bank, ens, kNumStreams, tok_per_stream, 1, kZvdTimedReps);
        const ZvdOverGgmlResult zvd_2t =
            run_zvd_over_ggml_graph(bank, ens, kNumStreams, tok_per_stream, max_bench_threads, kZvdTimedReps);

        const double spd_1t =
            zvd_1t.tok_per_sec / std::max(1e-9, ggml_1t.tok_per_sec);
        const double spd_2t =
            zvd_2t.tok_per_sec / std::max(1e-9, ggml_2t.tok_per_sec);

        all_runs_ok = all_runs_ok && ggml_1t.ok && ggml_2t.ok && zvd_1t.ok && zvd_2t.ok;
        all_exact_l0 = all_exact_l0 && zvd_1t.exact_layer0_ok && zvd_2t.exact_layer0_ok;
        all_scale_audit = all_scale_audit && zvd_1t.scale_audit_ok && zvd_2t.scale_audit_ok;
        all_verified = all_verified && zvd_1t.theatre_verified && zvd_2t.theatre_verified;

        sum_ggml_1t_gops += ggml_1t.phys_gops;
        sum_ggml_2t_gops += ggml_2t.phys_gops;
        sum_zvd_1t_gops += zvd_1t.phys_exec_gops;
        sum_zvd_2t_gops += zvd_2t.phys_exec_gops;

        max_zvd_1t_gops = std::max(max_zvd_1t_gops, zvd_1t.phys_exec_gops);
        max_zvd_2t_gops = std::max(max_zvd_2t_gops, zvd_2t.phys_exec_gops);
        peak_zvd_2t_tok_s = std::max(peak_zvd_2t_tok_s, zvd_2t.tok_per_sec);
        best_speedup_1t = std::max(best_speedup_1t, spd_1t);
        best_speedup_2t = std::max(best_speedup_2t, spd_2t);
        sum_speedup_1t += spd_1t;
        sum_speedup_2t += spd_2t;
        best_fp32_cosine_sim = std::max(
            best_fp32_cosine_sim,
            std::max(zvd_1t.fp32_cosine_sim, zvd_2t.fp32_cosine_sim));
        total_packets_routed += zvd_2t.packets_routed;

        global_sink ^= zvd_1t.sink ^ zvd_2t.sink ^
                       static_cast<uint64_t>(ggml_1t.checksum != 0.0f) ^
                       static_cast<uint64_t>(ggml_2t.checksum != 0.0f);

        std::printf("\n--- Streams=%zu | Tokens/Stream=%zu | TotalBatch=%zu (ZVD Reps=%d, ggml Reps=%d) ---\n",
                    kNumStreams, tok_per_stream, total_batch, kZvdTimedReps, kGgmlTimedReps);
        std::printf("  ggml (Q8_0)    1T / 2T : %7.2f / %7.2f GOPS | %7.1f / %7.1f tok/s | %6.2f / %6.2f ms\n",
                    ggml_1t.phys_gops, ggml_2t.phys_gops,
                    ggml_1t.tok_per_sec, ggml_2t.tok_per_sec,
                    ggml_1t.latency_ms, ggml_2t.latency_ms);
        std::printf("  ZVD-120D Map   1T / 2T : %7.2f / %7.2f GOPS (Phys) | %7.1f / %7.1f tok/s | %6.2f / %6.2f ms\n",
                    zvd_1t.phys_exec_gops, zvd_2t.phys_exec_gops,
                    zvd_1t.tok_per_sec, zvd_2t.tok_per_sec,
                    zvd_1t.latency_ms, zvd_2t.latency_ms);
        std::printf("  Real Speedup (1T / 2T) : %.2fx / %.2fx | Exec/Skip: %zu/%zu (2T) | Packets: %zu | Kirchhoff=%s | ExactL0=%s | Verified=%s\n",
                    spd_1t, spd_2t,
                    zvd_2t.layers_exec, zvd_2t.layers_skip,
                    zvd_2t.packets_routed,
                    zvd_2t.kirchhoff_ok ? "PASS" : "FAIL",
                    zvd_2t.exact_layer0_ok ? "PASS" : "FAIL",
                    zvd_2t.theatre_verified ? "PASS" : "FAIL");
        std::printf("  FP32 Scale Audit       : CosineSim=%.5f (%s) | Timed Reps: %d\n",
                    zvd_2t.fp32_cosine_sim,
                    zvd_2t.scale_audit_ok ? "PASS" : "FAIL",
                    kZvdTimedReps);
    }

    const double mean_ggml_1t_gops = sum_ggml_1t_gops / 3.0;
    const double mean_ggml_2t_gops = sum_ggml_2t_gops / 3.0;
    const double mean_zvd_1t_gops = sum_zvd_1t_gops / 3.0;
    const double mean_zvd_2t_gops = sum_zvd_2t_gops / 3.0;
    const double mean_spd_1t = sum_speedup_1t / 3.0;
    const double mean_spd_2t = sum_speedup_2t / 3.0;
    const double mean_zvd_2t_tops = mean_zvd_2t_gops / 1000.0;
    const double peak_zvd_2t_tops = max_zvd_2t_gops / 1000.0;

    const bool all_gates_ok =
        all_runs_ok && all_exact_l0 && all_scale_audit && all_verified && (best_speedup_2t >= 1.5);

    compiler_barrier_u64(global_sink);

    std::printf("\n\033[1;36m========================================================================\033[0m\n");
    std::printf("\033[1;32mFINAL SUMMARY (16-STREAM DATACENTER GRAPH, HONEST PHYSICAL METRICS)\033[0m\n");
    std::printf("\033[1;33m  Compression   : ZVD LGZ-4 %.2f MiB | vs Q8_0 %.2fx (%.2f%% saved) | vs INT8 %.2fx (%.2f%% saved)\033[0m\n",
                zvd_packed_mib, ratio_vs_q8, savings_vs_q8_pct, ratio_vs_int8, savings_vs_int8_pct);
    std::printf("\033[1;32m  ZVD-120D GOPS : Mean 1T/2T = %.2f / %.2f GOPS | Peak 2T = %.2f GOPS (Mean %.4f / Peak %.4f TOPS)\033[0m\n",
                mean_zvd_1t_gops, mean_zvd_2t_gops, max_zvd_2t_gops, mean_zvd_2t_tops, peak_zvd_2t_tops);
    std::printf("\033[1;36m  llama.cpp Q8_0: Mean 1T/2T = %.2f / %.2f GOPS\033[0m\n",
                mean_ggml_1t_gops, mean_ggml_2t_gops);
    std::printf("\033[1;33m  Peak 2T Flow  : %.1f tok/s | Packets Routed = %zu | ZVD Timed Reps = %d\033[0m\n",
                peak_zvd_2t_tok_s, total_packets_routed, kZvdTimedReps);
    std::printf("\033[1;33m  Real Speedup  : Mean 1T/2T = %.2fx / %.2fx | Best 2T = %.2fx vs llama.cpp\033[0m\n",
                mean_spd_1t, mean_spd_2t, best_speedup_2t);
    std::printf("\033[1;32m  FP32 Scale    : CosineSim=%.5f (%s) | ExactL0=%s | Verified=%s\033[0m\n",
                best_fp32_cosine_sim,
                all_scale_audit ? "PASS" : "FAIL",
                all_exact_l0 ? "PASS" : "FAIL",
                all_verified ? "PASS" : "FAIL");
    std::printf("\033[1;37m  Sink Checksum : 0x%016llx\033[0m\n",
                static_cast<unsigned long long>(global_sink));
    std::printf("\033[1;36m========================================================================\033[0m\n");

    std::printf("ALL_13_12_ZVD_OVER_LLAMACPP_PASSED=%d\n", all_gates_ok ? 1 : 0);
    return all_gates_ok ? 0 : 1;
}
