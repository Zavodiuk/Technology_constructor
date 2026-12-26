// ============================================================================
// FILE: 13.12_zvd_bitnet_e2e_hook.cpp
// Purpose: Runtime E2E interception hook for Microsoft BitNet.cpp via
//          ggml_get_type_traits_cpu(GGML_TYPE_I2_S)->vec_dot replacement,
//          with auto-calibrated scale, thread_local buffers, and cosine audit.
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

#include "ggml-cpu.h"
#include "ggml.h"

#include "13.12_zvd_120_accelerator.hpp"

namespace {

using ggml_vec_dot_fn = void (*)(int n, float* s, std::size_t bs,
                                 const void* vx, std::size_t bx,
                                 const void* vy, std::size_t by, int nrc);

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

std::mutex g_cache_mutex;
std::unordered_map<CacheKey, CachedMatrix, CacheKeyHash> g_mat_cache;

std::atomic<ggml_vec_dot_fn> g_real_vec_dot{nullptr};
std::atomic<uint64_t> g_hook_calls{0};
std::atomic<uint64_t> g_zvd_dispatched{0};
std::atomic<uint64_t> g_audit_count{0};
std::atomic<double> g_cosine_sum{0.0};
std::atomic<bool> g_atexit_registered{false};
std::atomic<bool> g_hook_installed{false};

bool zvd_e2e_enabled() noexcept {
    static const bool enabled = []() noexcept {
        const char* env = std::getenv("ZVD_E2E_ENABLE");
        return (env != nullptr) && (std::strcmp(env, "1") == 0);
    }();
    return enabled;
}

void zvd_print_audit() {
    const uint64_t aud = g_audit_count.load(std::memory_order_relaxed);
    const double mean_cos = (aud > 0u)
        ? (g_cosine_sum.load(std::memory_order_relaxed) / static_cast<double>(aud))
        : 0.0;
    std::fprintf(stderr,
                 "[ZVD-E2E AUDIT] installed=%d enabled=%d mean_cosine=%.6f "
                 "audit_samples=%llu hook_calls=%llu zvd_dispatched=%llu\n",
                 g_hook_installed.load(std::memory_order_relaxed) ? 1 : 0,
                 zvd_e2e_enabled() ? 1 : 0,
                 mean_cos,
                 static_cast<unsigned long long>(aud),
                 static_cast<unsigned long long>(g_hook_calls.load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(g_zvd_dispatched.load(std::memory_order_relaxed)));
}

void ensure_atexit() noexcept {
    bool expected = false;
    if (g_atexit_registered.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        std::atexit(zvd_print_audit);
    }
}

void call_real_vec_dot(int n, float* s, std::size_t bs,
                       const void* vx, std::size_t bx,
                       const void* vy, std::size_t by, int nrc) noexcept {
    ggml_vec_dot_fn real_fn = g_real_vec_dot.load(std::memory_order_acquire);
    if (real_fn != nullptr) {
        real_fn(n, s, bs, vx, bx, vy, by, nrc);
    }
}

void unpack_i2_s_row_strided(const uint8_t* src, std::size_t row_stride_bytes,
                             uint32_t cols, int8_t* dst) noexcept {
    const uint32_t packed_bytes = cols / 4u;
    const std::size_t copy_bytes = (row_stride_bytes < packed_bytes) ? row_stride_bytes : packed_bytes;
    for (uint32_t i = 0u; i < copy_bytes; ++i) {
        const uint8_t byte = src[i];
        for (uint32_t k = 0u; k < 4u; ++k) {
            const uint8_t code = static_cast<uint8_t>((byte >> (6u - 2u * k)) & 0x03u);
            dst[i * 4u + k] = (code == 0u) ? static_cast<int8_t>(-1)
                           : (code == 2u) ? static_cast<int8_t>(1)
                                          : static_cast<int8_t>(0);
        }
    }
    for (uint32_t i = static_cast<uint32_t>(copy_bytes) * 4u; i < cols; ++i) {
        dst[i] = 0;
    }
}

void zvd_vec_dot_i2_i8_s(int n, float* s, std::size_t bs,
                         const void* vx, std::size_t bx,
                         const void* vy, std::size_t by, int nrc) {
    ensure_atexit();
    g_hook_calls.fetch_add(1u, std::memory_order_relaxed);

    if (!zvd_e2e_enabled() || s == nullptr || vx == nullptr || vy == nullptr ||
        n <= 0 || nrc < 3 || (static_cast<uint32_t>(n) % 256u) != 0u || (nrc % 3) != 0) {
        call_real_vec_dot(n, s, bs, vx, bx, vy, by, nrc);
        return;
    }

    const uint32_t rows = static_cast<uint32_t>(nrc);
    const uint32_t cols = static_cast<uint32_t>(n);
    const std::size_t row_stride = (bx > 0u) ? bx : (static_cast<std::size_t>(cols) / 4u);

    thread_local std::vector<int8_t> tl_weights;
    thread_local std::vector<uint8_t> tl_x_u8;
    thread_local std::vector<int32_t> tl_out_i32;
    thread_local std::vector<float> tl_real_ref;

    CachedMatrix* entry = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_cache_mutex);
        CacheKey key{vx, rows, cols};
        auto it = g_mat_cache.find(key);
        if (it != g_mat_cache.end()) {
            entry = &it->second;
        } else {
            tl_weights.assign(static_cast<std::size_t>(rows) * cols, 0);
            const auto* vx_bytes = static_cast<const uint8_t*>(vx);
            for (uint32_t r = 0u; r < rows; ++r) {
                unpack_i2_s_row_strided(vx_bytes + static_cast<std::size_t>(r) * row_stride,
                                        row_stride,
                                        cols,
                                        tl_weights.data() + static_cast<std::size_t>(r) * cols);
            }
            CachedMatrix cm;
            if (!zvd::accel120::pack_matrix_polar_zero1(tl_weights.data(), rows, cols, cm.mat, false)) {
                call_real_vec_dot(n, s, bs, vx, bx, vy, by, nrc);
                return;
            }
            auto [ins, ok] = g_mat_cache.emplace(key, std::move(cm));
            (void)ok;
            entry = &ins->second;
        }
    }

    tl_x_u8.resize(cols);
    const auto* vy_bytes = static_cast<const uint8_t*>(vy);
    for (uint32_t c = 0u; c < cols; ++c) {
        tl_x_u8[c] = static_cast<uint8_t>(vy_bytes[c] ^ 0x80u);
    }

    tl_out_i32.assign(rows, 0);
    zvd::accel120::kernels::eval_polar_zero1_rows_3x8(
        entry->mat, 0u, rows, tl_x_u8.data(), 1u, cols,
        1.0f, nullptr, tl_out_i32.data(), rows, nullptr, 0u, nullptr);

    if (!entry->calibrated) {
        tl_real_ref.assign(rows, 0.0f);
        call_real_vec_dot(n, tl_real_ref.data(), sizeof(float), vx, bx, vy, by, nrc);
        double num = 0.0, den = 0.0;
        for (uint32_t r = 0u; r < rows; ++r) {
            const double zr = static_cast<double>(tl_out_i32[r]);
            const double rr = static_cast<double>(tl_real_ref[r]);
            num += zr * rr;
            den += zr * zr;
        }
        std::lock_guard<std::mutex> lock(g_cache_mutex);
        if (!entry->calibrated) {
            entry->eff_scale = (den > 0.0) ? static_cast<float>(num / den) : 1.0f;
            entry->calibrated = true;
        }
    }

    for (uint32_t r = 0u; r < rows; ++r) {
        auto* dst = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(s) + static_cast<std::size_t>(r) * bs);
        *dst = static_cast<float>(tl_out_i32[r]) * entry->eff_scale;
    }

    if (g_audit_count.load(std::memory_order_relaxed) < 16u) {
        tl_real_ref.assign(rows, 0.0f);
        call_real_vec_dot(n, tl_real_ref.data(), sizeof(float), vx, bx, vy, by, nrc);
        double dot = 0.0, n_z = 0.0, n_r = 0.0;
        for (uint32_t r = 0u; r < rows; ++r) {
            const double z = static_cast<double>(tl_out_i32[r]) * static_cast<double>(entry->eff_scale);
            const double ref = static_cast<double>(tl_real_ref[r]);
            dot += z * ref;
            n_z += z * z;
            n_r += ref * ref;
        }
        if (n_z > 0.0 && n_r > 0.0) {
            const double cos_sim = dot / (std::sqrt(n_z) * std::sqrt(n_r));
            g_cosine_sum.fetch_add(cos_sim, std::memory_order_relaxed);
            g_audit_count.fetch_add(1u, std::memory_order_relaxed);
        }
    }

    (void)by;
    g_zvd_dispatched.fetch_add(1u, std::memory_order_relaxed);
}

} // namespace

extern "C" {

void zvd_install_e2e_hook(void) {
    ensure_atexit();

    const ggml_type_traits_cpu* traits = ggml_get_type_traits_cpu(GGML_TYPE_I2_S);
    if (traits != nullptr && traits->vec_dot != nullptr) {
        ggml_vec_dot_fn cur_real = g_real_vec_dot.load(std::memory_order_acquire);
        if (cur_real == nullptr && traits->vec_dot != &zvd_vec_dot_i2_i8_s) {
            g_real_vec_dot.store(reinterpret_cast<ggml_vec_dot_fn>(traits->vec_dot),
                                   std::memory_order_release);
        }
        if (zvd_e2e_enabled()) {
            auto* mutable_traits = const_cast<ggml_type_traits_cpu*>(traits);
            mutable_traits->vec_dot = reinterpret_cast<ggml_vec_dot_t>(&zvd_vec_dot_i2_i8_s);
            g_hook_installed.store(true, std::memory_order_release);
        }
    }
}

} // extern "C"
