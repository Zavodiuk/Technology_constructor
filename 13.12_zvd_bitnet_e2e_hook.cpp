// ============================================================================
// FILE: 13.12_zvd_bitnet_e2e_hook.cpp
// Author & Inventor: Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Purpose: Direct E2E interception hook for Microsoft BitNet.cpp via
//          extern "C" ggml_vec_dot_i2_i8_s delegating to __real_ggml_vec_dot_i2_i8_s,
//          with auto-calibrated scale, thread_local buffers, and cosine audit.
// ============================================================================

// ============================================================================
// SECTION 1: E2E STATE, CACHE, UNPACKERS & AUDIT TELEMETRY
// ============================================================================

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "ggml.h"
#include "13.12_zvd_120_accelerator.hpp"

namespace zvd_e2e_hook_detail {

constexpr int kGgmlTypeI8S = 37;

struct BlockQ8_0 {
    uint16_t d;
    int8_t qs[32];
};

static_assert(sizeof(BlockQ8_0) == 34u, "Unexpected block_q8_0 size");

struct CacheKey {
    const void* vx;
    uint32_t rows;
    uint32_t cols;

    bool operator==(const CacheKey& o) const noexcept {
        return vx == o.vx && rows == o.rows && cols == o.cols;
    }
};

struct CacheKeyHash {
    std::size_t operator()(const CacheKey& k) const noexcept {
        const std::size_t h1 = reinterpret_cast<std::size_t>(k.vx) >> 4;
        const std::size_t h2 = (static_cast<std::size_t>(k.rows) << 32) ^ k.cols;
        return h1 ^ (h2 * 0x9e3779b97f4a7c15ULL);
    }
};

struct CachedMatrix {
    zvd::accel120::ZvdPolarZero1Matrix mat;
    float eff_scale = 1.0f;
    bool calibrated = false;
};

inline std::mutex& cache_mutex() noexcept {
    static std::mutex m;
    return m;
}

inline std::unordered_map<CacheKey, CachedMatrix, CacheKeyHash>& mat_cache() noexcept {
    static std::unordered_map<CacheKey, CachedMatrix, CacheKeyHash> c;
    return c;
}

inline std::atomic<uint64_t>& hook_calls() noexcept {
    static std::atomic<uint64_t> v{0};
    return v;
}

inline std::atomic<uint64_t>& zvd_dispatched() noexcept {
    static std::atomic<uint64_t> v{0};
    return v;
}

inline std::atomic<uint64_t>& audit_count() noexcept {
    static std::atomic<uint64_t> v{0};
    return v;
}

inline std::atomic<double>& cosine_sum() noexcept {
    static std::atomic<double> v{0.0};
    return v;
}

inline std::atomic<bool>& probe_printed() noexcept {
    static std::atomic<bool> v{false};
    return v;
}

inline bool zvd_e2e_enabled() noexcept {
    static const bool enabled = []() noexcept {
        const char* env = std::getenv("ZVD_E2E_ENABLE");
        return (env != nullptr) && (std::strcmp(env, "1") == 0);
    }();
    return enabled;
}

inline int zvd_vec_dot_type() noexcept {
    static const int vtype = []() noexcept {
        const char* env = std::getenv("ZVD_VEC_DOT_TYPE");
        if (env == nullptr || env[0] == '\0') {
            return kGgmlTypeI8S;
        }
        return std::atoi(env);
    }();
    return vtype;
}

inline void zvd_print_audit() {
    const uint64_t aud = audit_count().load(std::memory_order_relaxed);
    const double mean_cos = (aud > 0u)
        ? (cosine_sum().load(std::memory_order_relaxed) / static_cast<double>(aud))
        : 0.0;
    std::fprintf(stderr,
                 "[ZVD-E2E AUDIT] enabled=%d vec_dot_type=%d mean_cosine=%.6f "
                 "audit_samples=%llu hook_calls=%llu zvd_dispatched=%llu\n",
                 zvd_e2e_enabled() ? 1 : 0,
                 zvd_vec_dot_type(),
                 mean_cos,
                 static_cast<unsigned long long>(aud),
                 static_cast<unsigned long long>(hook_calls().load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(zvd_dispatched().load(std::memory_order_relaxed)));
}

inline void ensure_atexit() noexcept {
    static const bool registered = []() noexcept {
        return std::atexit(zvd_print_audit) == 0;
    }();
    (void)registered;
}

inline void unpack_i2_s_row_strided(const uint8_t* src, std::size_t row_stride_bytes,
                                   uint32_t cols, int8_t* dst) noexcept {
    const std::size_t packed_bytes = static_cast<std::size_t>(cols) / 4u;
    const std::size_t copy_bytes = (row_stride_bytes < packed_bytes) ? row_stride_bytes : packed_bytes;
    for (std::size_t i = 0u; i < copy_bytes; ++i) {
        const uint8_t byte = src[i];
        for (uint32_t k = 0u; k < 4u; ++k) {
            const uint8_t code = static_cast<uint8_t>((byte >> (6u - 2u * k)) & 0x03u);
            dst[i * 4u + k] = (code == 0u) ? static_cast<int8_t>(-1)
                           : (code == 2u) ? static_cast<int8_t>(1)
                                          : static_cast<int8_t>(0);
        }
    }
    for (std::size_t i = copy_bytes * 4u; i < static_cast<std::size_t>(cols); ++i) {
        dst[i] = 0;
    }
}

inline bool unpack_i8_s_to_u8(const void* vy, std::size_t by, uint32_t cols,
                             std::vector<uint8_t>& out_u8) {
    if (by != 0u && by < static_cast<std::size_t>(cols) && by != sizeof(int8_t)) {
        return false;
    }
    out_u8.resize(cols);
    const auto* vy_bytes = static_cast<const uint8_t*>(vy);
    for (uint32_t c = 0u; c < cols; ++c) {
        out_u8[c] = static_cast<uint8_t>(vy_bytes[c] ^ 0x80u);
    }
    return true;
}

inline bool unpack_q8_0_to_u8(const void* vy, std::size_t by, uint32_t cols,
                             std::vector<uint8_t>& out_u8) {
    constexpr uint32_t kBlockElem = 32u;
    if ((cols % kBlockElem) != 0u) {
        return false;
    }
    const std::size_t nb = static_cast<std::size_t>(cols) / kBlockElem;
    const std::size_t min_row_bytes = nb * sizeof(BlockQ8_0);
    if (by != 0u && by < min_row_bytes && by != sizeof(BlockQ8_0)) {
        return false;
    }

    out_u8.resize(cols);
    const auto* blocks = static_cast<const BlockQ8_0*>(vy);
    for (std::size_t b = 0u; b < nb; ++b) {
        const BlockQ8_0& blk = blocks[b];
        uint8_t* dst = out_u8.data() + b * kBlockElem;
        for (uint32_t i = 0u; i < kBlockElem; ++i) {
            const uint8_t q_u8 = static_cast<uint8_t>(blk.qs[i]);
            dst[i] = static_cast<uint8_t>(q_u8 ^ 0x80u);
        }
    }
    return true;
}

} // namespace zvd_e2e_hook_detail

// === END OF SECTION 1 ===

// ============================================================================
// SECTION 2: DIRECT GGML_VEC_DOT_I2_I8_S DISPATCH & CALIBRATION
// ============================================================================

extern "C" {

void __real_ggml_vec_dot_i2_i8_s(int n, float* s, std::size_t bs,
                                 const void* vx, std::size_t bx,
                                 const void* vy, std::size_t by, int nrc);

void ggml_vec_dot_i2_i8_s(int n, float* s, std::size_t bs,
                          const void* vx, std::size_t bx,
                          const void* vy, std::size_t by, int nrc) {
    using namespace zvd_e2e_hook_detail;

    ensure_atexit();
    hook_calls().fetch_add(1u, std::memory_order_relaxed);

    const int vec_dot_type = zvd_vec_dot_type();
    if (zvd_e2e_enabled()) {
        bool expected = false;
        if (probe_printed().compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            std::fprintf(stderr,
                         "[ZVD-E2E PROBE] n=%d bs=%zu bx=%zu by=%zu nrc=%d vec_dot_type=%d\n",
                         n, bs, bx, by, nrc, vec_dot_type);
        }
    }

    if (!zvd_e2e_enabled() || s == nullptr || vx == nullptr || vy == nullptr || bs == 0u ||
        n <= 0 || nrc < 3 || (static_cast<uint32_t>(n) % 256u) != 0u || (nrc % 3) != 0) {
        __real_ggml_vec_dot_i2_i8_s(n, s, bs, vx, bx, vy, by, nrc);
        return;
    }

    const uint32_t rows = static_cast<uint32_t>(nrc);
    const uint32_t cols = static_cast<uint32_t>(n);
    const std::size_t min_vx_stride = static_cast<std::size_t>(cols) / 4u;
    if (bx < min_vx_stride) {
        __real_ggml_vec_dot_i2_i8_s(n, s, bs, vx, bx, vy, by, nrc);
        return;
    }

    thread_local std::vector<int8_t> tl_weights;
    thread_local std::vector<uint8_t> tl_x_u8;
    thread_local std::vector<int32_t> tl_out_i32;
    thread_local std::vector<float> tl_real_ref;

    bool unpacked = false;
    if (vec_dot_type == kGgmlTypeI8S) {
        unpacked = unpack_i8_s_to_u8(vy, by, cols, tl_x_u8);
    } else if (vec_dot_type == static_cast<int>(GGML_TYPE_Q8_0)) {
        unpacked = unpack_q8_0_to_u8(vy, by, cols, tl_x_u8);
    }
    if (!unpacked) {
        __real_ggml_vec_dot_i2_i8_s(n, s, bs, vx, bx, vy, by, nrc);
        return;
    }

    CachedMatrix* entry = nullptr;
    {
        std::lock_guard<std::mutex> lock(cache_mutex());
        CacheKey key{vx, rows, cols};
        auto& cache = mat_cache();
        auto it = cache.find(key);
        if (it != cache.end()) {
            entry = &it->second;
        } else {
            tl_weights.assign(static_cast<std::size_t>(rows) * cols, 0);
            const auto* vx_bytes = static_cast<const uint8_t*>(vx);
            for (uint32_t r = 0u; r < rows; ++r) {
                unpack_i2_s_row_strided(vx_bytes + static_cast<std::size_t>(r) * bx,
                                        bx,
                                        cols,
                                        tl_weights.data() + static_cast<std::size_t>(r) * cols);
            }
            CachedMatrix cm;
            if (!zvd::accel120::pack_matrix_polar_zero1(tl_weights.data(), rows, cols, cm.mat, false)) {
                __real_ggml_vec_dot_i2_i8_s(n, s, bs, vx, bx, vy, by, nrc);
                return;
            }
            auto [ins, ok] = cache.emplace(key, std::move(cm));
            (void)ok;
            entry = &ins->second;
        }
    }

    tl_out_i32.assign(rows, 0);
    zvd::accel120::kernels::eval_polar_zero1_rows_3x8(
        entry->mat, 0u, rows, tl_x_u8.data(), 1u, cols,
        1.0f, nullptr, tl_out_i32.data(), rows, nullptr, 0u, nullptr);

    if (!entry->calibrated) {
        tl_real_ref.assign(rows, 0.0f);
        __real_ggml_vec_dot_i2_i8_s(n, tl_real_ref.data(), sizeof(float), vx, bx, vy, by, nrc);
        double num = 0.0;
        double den = 0.0;
        for (uint32_t r = 0u; r < rows; ++r) {
            const double zr = static_cast<double>(tl_out_i32[r]);
            const double rr = static_cast<double>(tl_real_ref[r]);
            num += zr * rr;
            den += zr * zr;
        }
        std::lock_guard<std::mutex> lock(cache_mutex());
        if (!entry->calibrated) {
            entry->eff_scale = (den > 0.0) ? static_cast<float>(num / den) : 1.0f;
            entry->calibrated = true;
        }
    }

    for (uint32_t r = 0u; r < rows; ++r) {
        auto* dst = reinterpret_cast<float*>(
            reinterpret_cast<uint8_t*>(s) + static_cast<std::size_t>(r) * bs);
        *dst = static_cast<float>(tl_out_i32[r]) * entry->eff_scale;
    }

    if (audit_count().load(std::memory_order_relaxed) < 16u) {
        tl_real_ref.assign(rows, 0.0f);
        __real_ggml_vec_dot_i2_i8_s(n, tl_real_ref.data(), sizeof(float), vx, bx, vy, by, nrc);
        double dot = 0.0;
        double n_z = 0.0;
        double n_r = 0.0;
        for (uint32_t r = 0u; r < rows; ++r) {
            const double z = static_cast<double>(tl_out_i32[r]) * static_cast<double>(entry->eff_scale);
            const double ref = static_cast<double>(tl_real_ref[r]);
            dot += z * ref;
            n_z += z * z;
            n_r += ref * ref;
        }
        if (n_z > 0.0 && n_r > 0.0) {
            const double cos_sim = dot / (std::sqrt(n_z) * std::sqrt(n_r));
            cosine_sum().fetch_add(cos_sim, std::memory_order_relaxed);
            audit_count().fetch_add(1u, std::memory_order_relaxed);
        }
    }

    zvd_dispatched().fetch_add(1u, std::memory_order_relaxed);
}

} // extern "C"

// === END OF SECTION 2 ===
