// ============================================================================
// FILE: 13.12_zvd_bitnet_e2e_hook.cpp
// Purpose: Thin C++ interception adapter for Microsoft BitNet.cpp (llama-bench)
//          connecting 13.12_zvd_120_accelerator.hpp via linker --wrap.
// ============================================================================

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "13.12_zvd_120_accelerator.hpp"

extern "C" {

// Toggle at runtime via ZVD_E2E_ENABLE=0|1 (default: 0 = pass-through baseline)
static bool zvd_e2e_enabled() noexcept {
    static const bool enabled = []() noexcept {
        const char* env = std::getenv("ZVD_E2E_ENABLE");
        return (env != nullptr) && (std::strcmp(env, "1") == 0);
    }();
    return enabled;
}

static std::atomic<uint64_t> g_zvd_hook_calls{0};
static std::atomic<uint64_t> g_zvd_hook_dispatched{0};

// Declared by linker -Wl,--wrap=ggml_bitnet_mul_mat_task_compute
void __real_ggml_bitnet_mul_mat_task_compute(void* params, int ith, int nth);

void __wrap_ggml_bitnet_mul_mat_task_compute(void* params, int ith, int nth) {
    g_zvd_hook_calls.fetch_add(1u, std::memory_order_relaxed);
    if (!zvd_e2e_enabled()) {
        __real_ggml_bitnet_mul_mat_task_compute(params, ith, nth);
        return;
    }

    // Step 2: once exact struct layout of ggml_compute_params / ggml_tensor
    // is confirmed from the build headers, unpack (batch >= 8, cols % 256 == 0)
    // and dispatch to zvd::accel120::kernels::eval_polar_zero1_rows_3x8(...).
    g_zvd_hook_dispatched.fetch_add(1u, std::memory_order_relaxed);
    __real_ggml_bitnet_mul_mat_task_compute(params, ith, nth);
}

} // extern "C"
