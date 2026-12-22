/* =============================================================================
 *  PROJECT:    ZVD-120D HYPERSCALE DATACENTER PROD CORE LITE (PRODUCTION READY)
 *              (13.12_zvd_datacenter_node_v28_lite.c - V29.0-13.12-FACTORIAL-C17)
 *  FILENAME:   13.12_zvd_llamacpp_overlay_bench.cpp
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
// SECTION 0: HEADERS, GUARD MACROS, 5-MODULE INCLUDES & PASSPORT
// ============================================================================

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

#if !defined(ZVD_NO_MAIN)
#define ZVD_NO_MAIN 1
#endif
#if !defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif
#if !defined(ZVD_HAS_QR_VAULT_V35)
#define ZVD_HAS_QR_VAULT_V35 0
#endif

extern "C" {
    std::atomic<bool> g_zvd_global_shutdown{false};
}

#include "13.12_zvd_datacenter_node_v28_lite.c"
#include "13.12_zvd_spherical_router_v32.hpp"
#include "13.12_zvd_nested_storage_codec_v32.hpp"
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

#include "13.12_zvd_cognitive_theatre_v33.hpp"

namespace {

using Clock = std::chrono::steady_clock;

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

inline void print_duel_passport(int n_threads) noexcept {
    std::printf("========================================================================\n");
    std::printf("ZVD-120D Full 5-Module Overlay Passport (2-Core Profile)\n");
    std::printf("  [1] CoreNode          : 13.12_zvd_datacenter_node_v28_lite.c\n");
    std::printf("  [2] Spherical Router  : 13.12_zvd_spherical_router_v32.hpp\n");
    std::printf("  [3] Nested Codec      : 13.12_zvd_nested_storage_codec_v32.hpp (.zvd3)\n");
    std::printf("  [4] Accelerator 120D  : 13.12_zvd_120_accelerator.hpp (LGZ-4)\n");
    std::printf("  [5] Cognitive Theatre : 13.12_zvd_cognitive_theatre_v33.hpp (Zero-LUT)\n");
    std::printf("  QR Vault v35          : DISABLED (Zero Overhead, ZVD_HAS_QR_VAULT_V35=%d)\n",
                ZVD_HAS_QR_VAULT_V35);
    std::printf("  Active Physical Cores : %d (clamped to [1..2])\n", n_threads);
    std::printf("========================================================================\n");
}

} // namespace
// ============================================================================
// SECTION 1: 28-LAYER PENTARY BANK & 5-MODULE LAYER PASSPORTS
// ============================================================================

namespace {

struct PentaryBank {
    uint32_t num_layers{28u};
    uint32_t rows{1536u};
    uint32_t cols{8960u};
    bool loaded_from_disk{false};
    double vacuum_zero_ratio{0.0};
    std::vector<int8_t> weights;
};

inline PentaryBank load_pentary_bank(const char* path) {
    PentaryBank bank{};
    std::FILE* fp = path ? std::fopen(path, "rb") : nullptr;
    bool ok_disk = false;

    if (fp) {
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

struct ZvdLayerPassport {
    zvd::accel120::ZvdLgz4Matrix lgz_mat{};
    ZVD_Monolith334 layer_monolith{};
    ZvdSphericalCoord layer_coord{};
    uint64_t layer_hash64{0ULL};
    std::size_t nested_cell_wire_bytes{0u};
    bool kirchhoff_ok{false};
    bool nested_ok{false};
};

struct ZvdModelEnsemble {
    std::vector<ZvdLayerPassport> layers;
    bool all_kirchhoff_ok{false};
    bool all_nested_ok{false};
    std::size_t total_lgz4_bytes{0u};
    std::size_t total_nested_bytes{0u};
    double packed_mib{0.0};
    double compression_ratio{1.0};
};

inline ZvdModelEnsemble build_zvd_model_ensemble(const PentaryBank& bank, int n_threads) {
    ZvdModelEnsemble ens{};
    const std::size_t n_layers = static_cast<std::size_t>(bank.num_layers);
    const std::size_t rows = static_cast<std::size_t>(bank.rows);
    const std::size_t cols = static_cast<std::size_t>(bank.cols);
    const std::size_t layer_elems = rows * cols;
    const int safe_threads = (n_threads > 0) ? n_threads : 1;

    ens.layers.resize(n_layers);

#if defined(_OPENMP)
#pragma omp parallel num_threads(safe_threads)
#endif
    {
        int tid = 0;
#if defined(_OPENMP)
        tid = omp_get_thread_num();
#endif
        ZVD_BiCore120D local_core{};
        zvd_bicore_init(&local_core, tid, 3);
        auto ws = std::make_unique<MacroCellWorkspace>();

#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
        for (std::size_t l = 0u; l < n_layers; ++l) {
            ZvdLayerPassport& lp = ens.layers[l];
            const int8_t* w_ptr = bank.weights.data() + l * layer_elems;
            const auto* w_u8 = reinterpret_cast<const uint8_t*>(w_ptr);

            const bool p_ok = zvd::accel120::pack_matrix_lgz4(w_ptr, rows, cols, lp.lgz_mat);
            lp.kirchhoff_ok = p_ok && zvd::accel120::verify_lgz4_kirchhoff(lp.lgz_mat);

            ZVD_DatacenterPacket pkt{};
            const std::size_t sample_len = std::min<std::size_t>(layer_elems, 65536u);
            const bool ing_ok = zvd_node_ingest_monolith_only(w_u8, sample_len, &local_core, &pkt);
            lp.layer_monolith = pkt.monolith;
            lp.layer_hash64 = pkt.fast_hash64;

            lp.layer_coord = zvd_spherical_route_monolith_active(
                lp.layer_monolith, lp.layer_hash64, ZvdSphereDomain::AUTO);

            const bool enc_ok = ing_ok && zvd_nested_encode_macro_cell(
                w_u8, sample_len, "zvd-qwen-layer", ZvdCodecTopologyMode::STELLA_8_VERT, *ws);
            lp.nested_ok = enc_ok && (ws->payload_used > 0u);
            lp.nested_cell_wire_bytes = enc_ok ? ws->payload_used : 0u;
        }
    }

    bool all_k = !ens.layers.empty();
    bool all_n = !ens.layers.empty();
    std::size_t sum_lgz4 = 0u;
    std::size_t sum_nested = 0u;

    for (const ZvdLayerPassport& lp : ens.layers) {
        all_k = all_k && lp.kirchhoff_ok;
        all_n = all_n && lp.nested_ok;
        sum_lgz4 += lp.lgz_mat.total_packed_bytes;
        sum_nested += lp.nested_cell_wire_bytes;
    }

    ens.all_kirchhoff_ok = all_k;
    ens.all_nested_ok = all_n;
    ens.total_lgz4_bytes = sum_lgz4;
    ens.total_nested_bytes = sum_nested;
    ens.packed_mib = static_cast<double>(sum_lgz4) / (1024.0 * 1024.0);

    const std::size_t raw_bytes = n_layers * layer_elems;
    const std::size_t denom_bytes = std::max<std::size_t>(1u, sum_lgz4);
    ens.compression_ratio = static_cast<double>(raw_bytes) / static_cast<double>(denom_bytes);
    return ens;
}

} // namespace
