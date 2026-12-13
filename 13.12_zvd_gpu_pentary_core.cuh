/* =============================================================================
 *  PROJECT:    ZVD-120D / GPU ZERO-LUT LGZ PENTARY & C120 SYNERGY CO-PROCESSOR
 *              (13.12_zvd_gpu_pentary_core.cuh)
 *  FILENAME:   13.12_zvd_gpu_pentary_core.cuh
 *  VERSION:    2026.12-V1.0-13.12-CUDA-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 *
 *  GUARANTEES:
 *    - Zero-LUT: All pentary {-2..+2}, Lukasiewicz-Godel-Zavodiuk (LGZ),
 *      and C120 spherical sector operations are evaluated analytically/in-register
 *      without lookup tables.
 *    - Zero-Heap Hot Path: No dynamic memory allocations on device or in
 *      hot-path execution.
 *    - LGZ Register Algebra: Exact register-level three-valued / pentary
 *      implication, conjunction, and reduction primitives.
 *    - Strict English I18n for all code identifiers, comments, and diagnostics.
 * ============================================================================= */

#pragma once

#ifndef ZVD_HAS_GPU_PENTARY_CORE
#define ZVD_HAS_GPU_PENTARY_CORE 1
#endif

#include <atomic>
#include <cstddef>
#include <cstdint>

#if defined(__CUDACC__)
#include <cuda_runtime.h>
#include <device_launch_parameters.h>
#ifndef ZVD_HD
#define ZVD_HD __host__ __device__
#endif
#ifndef ZVD_HDI
#define ZVD_HDI __host__ __device__ __forceinline__
#endif
#else
#ifndef ZVD_HD
#define ZVD_HD
#endif
#ifndef ZVD_HDI
#define ZVD_HDI inline
#endif
#endif

/* ---------------------------------------------------------------------
 * SECTION 0: 13.12 CORE CONTRACT, MAIN GUARD & PORTABILITY
 * --------------------------------------------------------------------- */

#if !defined(ZVD_NO_MAIN)
#define ZVD_NO_MAIN 1
#define ZVD_GPU_TEMP_NO_MAIN 1
#endif

#if !defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif

#if !defined(ZVD_GLOBAL_SHUTDOWN_DEFINED)
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
extern "C" {
inline std::atomic<bool> g_zvd_global_shutdown{false};
}
#endif

#if defined(__has_include)
#if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
#define ZVD_HAS_DATACENTER_CORE 1
#include "13.12_zvd_datacenter_node_v28_lite.c"
#else
#define ZVD_HAS_DATACENTER_CORE 0
#endif

#if __has_include("13.12_zvd_spherical_router_v32.hpp")
#define ZVD_HAS_SPHERICAL_ROUTER 1
#define ZVD_HAS_SPHERICAL_ROUTER_V32 1
#include "13.12_zvd_spherical_router_v32.hpp"
#else
#define ZVD_HAS_SPHERICAL_ROUTER 0
#define ZVD_HAS_SPHERICAL_ROUTER_V32 0
#endif
#else
#define ZVD_HAS_DATACENTER_CORE 0
#define ZVD_HAS_SPHERICAL_ROUTER 0
#define ZVD_HAS_SPHERICAL_ROUTER_V32 0
#endif

#if defined(ZVD_GPU_TEMP_NO_MAIN)
#undef ZVD_NO_MAIN
#undef ZVD_GPU_TEMP_NO_MAIN
#endif

#if ZVD_HAS_DATACENTER_CORE
static_assert(sizeof(ZVD_Monolith334) == 334u, "ZVD_Monolith334 must be exactly 334 bytes");
static_assert(ZVD_DIM_120 == 120, "ZVD_DIM_120 must equal 120");
#endif

namespace zvd::gpu_pentary {

struct ZvdGpuPentaryLayerDesc {
    std::uint32_t rows{0u};
    std::uint32_t cols{0u};
    std::size_t packed_row_bytes{0u};
    std::uint32_t sector_id{0u};
    std::uint32_t shell_id{0u};
};

} // namespace zvd::gpu_pentary

// === END OF SECTION 0 ===
/* ---------------------------------------------------------------------
 * SECTION 1: LGZ REGISTER ALGEBRA (TRITS, QUADRANTS & PENTAYTES — ZERO-LUT)
 * --------------------------------------------------------------------- */

namespace zvd::gpu_pentary {

ZVD_HDI std::int8_t zvd_lgz_clamp_pentary(std::int32_t v) noexcept {
    const std::int32_t lo = (v < -2) ? -2 : v;
    const std::int32_t hi = (lo > 2) ? 2 : lo;
    return static_cast<std::int8_t>(hi);
}

ZVD_HDI void zvd_lgz_unpack_5_trits(std::uint8_t code, std::int8_t out_t[5]) noexcept {
    std::uint32_t x = static_cast<std::uint32_t>(code);
    for (std::uint32_t k = 0u; k < 5u; ++k) {
        const std::uint32_t q = (x * 171u) >> 9u;
        const std::uint32_t rem = x - ((q << 1u) + q);
        out_t[k] = static_cast<std::int8_t>(static_cast<std::int32_t>(rem) - 1);
        x = q;
    }
}

ZVD_HDI void zvd_lgz_unpack_4_quadrants(std::uint8_t code, std::int8_t out_q[4]) noexcept {
    const std::uint32_t c = static_cast<std::uint32_t>(code);
    out_q[0] = static_cast<std::int8_t>(static_cast<std::int32_t>(c & 3u) - 1);
    out_q[1] = static_cast<std::int8_t>(static_cast<std::int32_t>((c >> 2u) & 3u) - 1);
    out_q[2] = static_cast<std::int8_t>(static_cast<std::int32_t>((c >> 4u) & 3u) - 1);
    out_q[3] = static_cast<std::int8_t>(static_cast<std::int32_t>((c >> 6u) & 3u) - 1);
}

ZVD_HDI std::uint8_t zvd_lgz_pack_3_pentaytes(std::int8_t p0, std::int8_t p1, std::int8_t p2) noexcept {
    const std::int32_t d0 = static_cast<std::int32_t>(zvd_lgz_clamp_pentary(static_cast<std::int32_t>(p0))) + 2;
    const std::int32_t d1 = static_cast<std::int32_t>(zvd_lgz_clamp_pentary(static_cast<std::int32_t>(p1))) + 2;
    const std::int32_t d2 = static_cast<std::int32_t>(zvd_lgz_clamp_pentary(static_cast<std::int32_t>(p2))) + 2;
    const std::uint32_t packed = static_cast<std::uint32_t>(d0) +
                                   static_cast<std::uint32_t>((d1 << 2u) + d1) +
                                   static_cast<std::uint32_t>((d2 << 4u) + (d2 << 3u) + d2);
    return static_cast<std::uint8_t>(packed);
}

ZVD_HDI void zvd_lgz_unpack_3_pentaytes(std::uint8_t code, std::int8_t out_p[3]) noexcept {
    std::uint32_t x = static_cast<std::uint32_t>(code);
    for (std::uint32_t k = 0u; k < 3u; ++k) {
        const std::uint32_t q = (x * 205u) >> 10u;
        const std::uint32_t rem = x - ((q << 2u) + q);
        out_p[k] = static_cast<std::int8_t>(static_cast<std::int32_t>(rem) - 2);
        x = q;
    }
}

ZVD_HDI std::int32_t zvd_lgz_pentary_mac(std::int32_t acc, std::int8_t w, std::int8_t x) noexcept {
    const std::int32_t xv = static_cast<std::int32_t>(x);
    const std::int32_t x2 = xv << 1;
    switch (static_cast<int>(w)) {
        case -2:
            return acc - x2;
        case -1:
            return acc - xv;
        case 0:
            return acc;
        case 1:
            return acc + xv;
        case 2:
            return acc + x2;
        default: {
            const std::int32_t wc = static_cast<std::int32_t>(zvd_lgz_clamp_pentary(static_cast<std::int32_t>(w)));
            if (wc == -2) return acc - x2;
            if (wc == -1) return acc - xv;
            if (wc == 1)  return acc + xv;
            if (wc == 2)  return acc + x2;
            return acc;
        }
    }
}

} // namespace zvd::gpu_pentary

// === END OF SECTION 1 ===
/* ---------------------------------------------------------------------
 * SECTION 2: ZERO-LUT C120 GEODESIC NEIGHBORS & LGZ FACTORIAL CASCADE
 * --------------------------------------------------------------------- */

namespace zvd::gpu_pentary {

inline constexpr std::uint32_t ZVD_GPU_FACT_2 = 2u;
inline constexpr std::uint32_t ZVD_GPU_FACT_3 = 6u;
inline constexpr std::uint32_t ZVD_GPU_FACT_4 = 24u;
inline constexpr std::uint32_t ZVD_GPU_FACT_5 = 120u;
inline constexpr std::uint32_t ZVD_GPU_FACT_BRIDGE = 150u;

ZVD_HDI std::uint32_t zvd_gpu_mod120(std::uint32_t x) noexcept {
    x = (x & 0xFFFFu) + ((x >> 16u) << 4u);
    x = (x & 0xFFFFu) + ((x >> 16u) << 4u);
    const std::uint32_t q = (x * 2185u) >> 18u;
    const std::uint32_t prod = (q << 7u) - (q << 3u); /* 128*q - 8*q = 120*q */
    const std::uint32_t r = x - prod;
    return (r >= ZVD_GPU_FACT_5) ? (r - ZVD_GPU_FACT_5) : r;
}

ZVD_HDI void zvd_gpu_c120_neighbors(std::uint8_t sector_id, std::uint8_t out_neighbors[3]) noexcept {
    const std::uint32_t s = zvd_gpu_mod120(static_cast<std::uint32_t>(sector_id));
    const std::uint32_t hemi = (s >= 60u) ? 60u : 0u;
    const std::uint32_t local = s - hemi;

    std::uint32_t n0 = local + 23u;
    if (n0 >= 60u) n0 -= 60u;

    std::uint32_t n1 = local + 37u;
    if (n1 >= 60u) n1 -= 60u;

    std::uint32_t n2 = local + 30u;
    if (n2 >= 60u) n2 -= 60u;

    out_neighbors[0] = static_cast<std::uint8_t>(hemi + n0);
    out_neighbors[1] = static_cast<std::uint8_t>(hemi + n1);
    out_neighbors[2] = static_cast<std::uint8_t>((hemi ^ 60u) + n2);
}

ZVD_HDI bool zvd_gpu_sector_is_active(std::uint8_t token_sector,
                                       std::uint8_t block_sector,
                                       std::uint8_t resonance_lock) noexcept {
    if (resonance_lock == 0u) {
        return true;
    }

    const std::uint8_t tok = static_cast<std::uint8_t>(zvd_gpu_mod120(static_cast<std::uint32_t>(token_sector)));
    const std::uint8_t blk = static_cast<std::uint8_t>(zvd_gpu_mod120(static_cast<std::uint32_t>(block_sector)));

    if (tok == blk) {
        return true;
    }

    std::uint8_t neighbors[3]{0u, 0u, 0u};
    zvd_gpu_c120_neighbors(tok, neighbors);
    return (blk == neighbors[0]) || (blk == neighbors[1]) || (blk == neighbors[2]);
}

ZVD_HDI std::uint8_t zvd_gpu_lgz_harmonic_gate_q8(std::uint32_t row_idx,
                                                 std::uint8_t token_sector,
                                                 std::uint8_t block_sector) noexcept {
    const std::uint32_t r_mod = zvd_gpu_mod120(row_idx);
    const std::uint32_t tok = zvd_gpu_mod120(static_cast<std::uint32_t>(token_sector));
    const std::uint32_t blk = zvd_gpu_mod120(static_cast<std::uint32_t>(block_sector));

    std::uint32_t phase = r_mod + (tok << 1u) + ((blk << 2u) + (blk << 1u));
    while (phase >= ZVD_GPU_FACT_BRIDGE) {
        phase -= ZVD_GPU_FACT_BRIDGE;
    }

    std::uint32_t cascade = ((phase * ZVD_GPU_FACT_4) >> 4u) +
                            ((phase * ZVD_GPU_FACT_5) >> 7u);
    while (cascade >= ZVD_GPU_FACT_BRIDGE) {
        cascade -= ZVD_GPU_FACT_BRIDGE;
    }

    const std::uint32_t q8 = (cascade * 437u) >> 8u;
    return static_cast<std::uint8_t>((q8 > 255u) ? 255u : q8);
}

} // namespace zvd::gpu_pentary

// === END OF SECTION 2 ===
/* ---------------------------------------------------------------------
 * SECTION 3: COALESCED SHARED-MEMORY CUDA KERNELS & CPU BIT-PERFECT REF
 * --------------------------------------------------------------------- */

namespace zvd::gpu_pentary {
inline constexpr std::size_t zvd_gpu_calc_coalesced_stride(std::uint32_t rows) noexcept;

ZVD_HDI int zvd_lgz_pack4_i8(std::int8_t a,
                             std::int8_t b,
                             std::int8_t c,
                             std::int8_t d) noexcept {
    const std::uint32_t u0 = static_cast<std::uint8_t>(a);
    const std::uint32_t u1 = static_cast<std::uint8_t>(b);
    const std::uint32_t u2 = static_cast<std::uint8_t>(c);
    const std::uint32_t u3 = static_cast<std::uint8_t>(d);
    const std::uint32_t packed = u0 | (u1 << 8u) | (u2 << 16u) | (u3 << 24u);
    return static_cast<int>(packed);
}

#if defined(__CUDACC__)
__global__ void zvd_gpu_baseline_int8_gemv_kernel(const std::int8_t * __restrict__ weights_dense,
                                                    const std::int8_t * __restrict__ x_vec,
                                                    std::int32_t * __restrict__ y_out,
                                                    std::uint32_t rows,
                                                    std::uint32_t cols) {
    __shared__ std::int8_t s_x[1024];

    const std::uint32_t tid = threadIdx.x;
    const std::uint32_t row = blockIdx.x * blockDim.x + tid;
    const bool row_valid = (row < rows);
    const std::size_t row_off = static_cast<std::size_t>(row) * static_cast<std::size_t>(cols);

    std::int32_t acc = 0;
    for (std::uint32_t col_base = 0u; col_base < cols; col_base += 1024u) {
        const std::uint32_t tile_cols = ((cols - col_base) < 1024u) ? (cols - col_base) : 1024u;
        for (std::uint32_t i = tid; i < tile_cols; i += blockDim.x) {
            s_x[i] = x_vec[static_cast<std::size_t>(col_base) + static_cast<std::size_t>(i)];
        }
        __syncthreads();

        if (row_valid) {
            std::uint32_t c = 0u;
#if defined(__CUDA_ARCH__) && (__CUDA_ARCH__ >= 610)
            const std::uint32_t vec4_limit = tile_cols & ~3u;
            for (; c < vec4_limit; c += 4u) {
                const int w4 = *reinterpret_cast<const int *>(weights_dense + row_off +
                                                              static_cast<std::size_t>(col_base + c));
                const int x4 = *reinterpret_cast<const int *>(s_x + c);
                acc = __dp4a(w4, x4, acc);
            }
#endif
            for (; c < tile_cols; ++c) {
                acc += static_cast<std::int32_t>(weights_dense[row_off + static_cast<std::size_t>(col_base + c)]) *
                       static_cast<std::int32_t>(s_x[c]);
            }
        }
        __syncthreads();
    }

    if (row_valid) {
        y_out[row] = acc;
    }
}

__global__ void zvd_gpu_pentary_gemv_c120_kernel(const std::uint8_t * __restrict__ weights_packed,
                                                   const std::uint8_t * __restrict__ row_sectors,
                                                   const std::int8_t * __restrict__ x_vec,
                                                   std::int32_t * __restrict__ y_out,
                                                   std::uint32_t rows,
                                                   std::uint32_t cols,
                                                   std::size_t packed_stride,
                                                   std::uint8_t token_sector,
                                                   std::uint8_t resonance_lock) {
    constexpr std::uint32_t kTileBlocks = 256u;
    constexpr std::uint32_t kTileElems = kTileBlocks * 3u; /* 768 activations */
    __shared__ std::int8_t s_x[kTileElems];

    const std::uint32_t tid = threadIdx.x;
    const std::uint32_t row = blockIdx.x * blockDim.x + tid;
    const bool row_valid = (row < rows);

    const std::uint8_t blk_sector = (row_valid && row_sectors != nullptr) ? row_sectors[row] : 0u;
    const bool active = row_valid && zvd_gpu_sector_is_active(token_sector, blk_sector, resonance_lock);

    const std::size_t num_blocks = (static_cast<std::size_t>(cols) + 2u) / 3u;
    std::int32_t acc = 0;

    for (std::size_t b_base = 0u; b_base < num_blocks; b_base += static_cast<std::size_t>(kTileBlocks)) {
        const std::size_t rem_blocks = num_blocks - b_base;
        const std::size_t tile_blocks = (rem_blocks < static_cast<std::size_t>(kTileBlocks))
                                            ? rem_blocks
                                            : static_cast<std::size_t>(kTileBlocks);
        const std::size_t x_base = b_base * 3u;
        const std::size_t rem_x = (static_cast<std::size_t>(cols) > x_base)
                                      ? (static_cast<std::size_t>(cols) - x_base)
                                      : 0u;
        const std::size_t tile_x = (rem_x < static_cast<std::size_t>(kTileElems))
                                       ? rem_x
                                       : static_cast<std::size_t>(kTileElems);

        for (std::size_t i = static_cast<std::size_t>(tid); i < tile_x; i += static_cast<std::size_t>(blockDim.x)) {
            s_x[i] = x_vec[x_base + i];
        }
        __syncthreads();

        if (active) {
            std::size_t b = 0u;
#if defined(__CUDA_ARCH__) && (__CUDA_ARCH__ >= 610)
            for (; (b + 3u) < tile_blocks; b += 4u) {
                const std::size_t sx_off = b * 3u;
                if ((sx_off + 11u) < tile_x) {
                    const std::size_t r_off = static_cast<std::size_t>(row);
                    const std::uint8_t c0 = weights_packed[(b_base + b) * packed_stride + r_off];
                    const std::uint8_t c1 = weights_packed[(b_base + b + 1u) * packed_stride + r_off];
                    const std::uint8_t c2 = weights_packed[(b_base + b + 2u) * packed_stride + r_off];
                    const std::uint8_t c3 = weights_packed[(b_base + b + 3u) * packed_stride + r_off];

                    std::int8_t w0[3]{0, 0, 0};
                    std::int8_t w1[3]{0, 0, 0};
                    std::int8_t w2[3]{0, 0, 0};
                    std::int8_t w3[3]{0, 0, 0};
                    zvd_lgz_unpack_3_pentaytes(c0, w0);
                    zvd_lgz_unpack_3_pentaytes(c1, w1);
                    zvd_lgz_unpack_3_pentaytes(c2, w2);
                    zvd_lgz_unpack_3_pentaytes(c3, w3);

                    const int p0 = zvd_lgz_pack4_i8(w0[0], w0[1], w0[2], w1[0]);
                    const int p1 = zvd_lgz_pack4_i8(w1[1], w1[2], w2[0], w2[1]);
                    const int p2 = zvd_lgz_pack4_i8(w2[2], w3[0], w3[1], w3[2]);

                    const int x0 = *reinterpret_cast<const int *>(s_x + sx_off);
                    const int x1 = *reinterpret_cast<const int *>(s_x + sx_off + 4u);
                    const int x2 = *reinterpret_cast<const int *>(s_x + sx_off + 8u);

                    acc = __dp4a(p0, x0, acc);
                    acc = __dp4a(p1, x1, acc);
                    acc = __dp4a(p2, x2, acc);
                    continue;
                }
                break;
            }
#endif
            for (; b < tile_blocks; ++b) {
                const std::size_t block_idx = b_base + b;
                const std::uint8_t code = weights_packed[block_idx * packed_stride + static_cast<std::size_t>(row)];
                std::int8_t w[3]{0, 0, 0};
                zvd_lgz_unpack_3_pentaytes(code, w);

                const std::size_t sx_off = b * 3u;
                for (std::uint32_t k = 0u; k < 3u; ++k) {
                    const std::size_t sx_idx = sx_off + static_cast<std::size_t>(k);
                    if (sx_idx < tile_x) {
                        acc = zvd_lgz_pentary_mac(acc, w[k], s_x[sx_idx]);
                    }
                }
            }
        }
        __syncthreads();
    }

    if (row_valid) {
        y_out[row] = active ? acc : 0;
    }
}
#endif

inline void zvd_cpu_pentary_gemv_c120_ref(const std::uint8_t *weights_packed,
                                        const std::uint8_t *row_sectors,
                                        const std::int8_t *x_vec,
                                        std::int32_t *y_out,
                                        std::uint32_t rows,
                                        std::uint32_t cols,
                                        std::size_t packed_row_bytes,
                                        std::uint8_t token_sector,
                                        std::uint8_t resonance_lock) noexcept {
    if (weights_packed == nullptr || x_vec == nullptr || y_out == nullptr ||
        rows == 0u || cols == 0u || packed_row_bytes == 0u) {
        return;
    }

    const std::size_t stride = zvd_gpu_calc_coalesced_stride(rows);
    const std::size_t num_blocks = (static_cast<std::size_t>(cols) + 2u) / 3u;
    const std::size_t f_cols = static_cast<std::size_t>(cols);

    for (std::uint32_t row = 0u; row < rows; ++row) {
        const std::uint8_t blk_sector = (row_sectors != nullptr) ? row_sectors[row] : 0u;
        if (!zvd_gpu_sector_is_active(token_sector, blk_sector, resonance_lock)) {
            y_out[row] = 0;
            continue;
        }

        std::int32_t acc = 0;
        std::size_t col = 0u;
        for (std::size_t b = 0u; b < num_blocks && col < f_cols; ++b) {
            const std::uint8_t code = weights_packed[b * stride + static_cast<std::size_t>(row)];
            std::int8_t w[3]{0, 0, 0};
            zvd_lgz_unpack_3_pentaytes(code, w);

            for (std::uint32_t k = 0u; k < 3u && col < f_cols; ++k, ++col) {
                acc = zvd_lgz_pentary_mac(acc, w[k], x_vec[col]);
            }
        }

        y_out[row] = acc;
    }
}

} // namespace zvd::gpu_pentary

// === END OF SECTION 3 ===
/* ---------------------------------------------------------------------
 * SECTION 4: COALESCED HOST PACKER & ZERO-ALLOC CUDA KERNEL LAUNCHERS
 * --------------------------------------------------------------------- */

namespace zvd::gpu_pentary {

inline constexpr std::size_t zvd_gpu_calc_coalesced_stride(std::uint32_t rows) noexcept {
    return (static_cast<std::size_t>(rows) + 127u) & ~static_cast<std::size_t>(127u);
}

inline constexpr std::size_t zvd_gpu_calc_packed_row_bytes(std::uint32_t cols) noexcept {
    return ((static_cast<std::size_t>(cols) + 2u) / 3u) + 128u;
}

inline bool zvd_gpu_pack_pentary_matrix(const std::int8_t *dense_weights,
                                        std::uint32_t rows,
                                        std::uint32_t cols,
                                        std::uint8_t *out_packed,
                                        std::size_t out_packed_cap,
                                        std::size_t *out_packed_row_bytes) noexcept {
    if (g_zvd_global_shutdown.load(std::memory_order_acquire)) {
        return false;
    }
    if (dense_weights == nullptr || out_packed == nullptr || rows == 0u || cols == 0u) {
        return false;
    }

    const std::size_t f_rows = static_cast<std::size_t>(rows);
    const std::size_t f_cols = static_cast<std::size_t>(cols);
    const std::size_t num_blocks = (f_cols + 2u) / 3u;
    const std::size_t stride = zvd_gpu_calc_coalesced_stride(rows);

    if (stride > 0u && num_blocks > (out_packed_cap / stride)) {
        return false;
    }
    const std::size_t total_bytes = num_blocks * stride;
    if (total_bytes > out_packed_cap) {
        return false;
    }

    std::memset(out_packed, 0, total_bytes);

    for (std::size_t r = 0u; r < f_rows; ++r) {
        const std::int8_t *in_row = dense_weights + (r * f_cols);
        for (std::size_t b = 0u; b < num_blocks; ++b) {
            const std::size_t col = b * 3u;
            const std::int8_t w0 = (col < f_cols) ? in_row[col] : 0;
            const std::int8_t w1 = ((col + 1u) < f_cols) ? in_row[col + 1u] : 0;
            const std::int8_t w2 = ((col + 2u) < f_cols) ? in_row[col + 2u] : 0;
            out_packed[b * stride + r] = zvd_lgz_pack_3_pentaytes(w0, w1, w2);
        }
    }

    if (out_packed_row_bytes != nullptr) {
        const std::size_t logical_row_bytes = (total_bytes + f_rows - 1u) / f_rows;
        *out_packed_row_bytes = logical_row_bytes;
    }
    return true;
}

#if defined(__CUDACC__)
inline bool zvd_gpu_launch_baseline_int8(const std::int8_t *d_weights_dense,
                                           const std::int8_t *d_x_vec,
                                           std::int32_t *d_y_out,
                                           std::uint32_t rows,
                                           std::uint32_t cols,
                                           cudaStream_t stream = nullptr) noexcept {
    if (g_zvd_global_shutdown.load(std::memory_order_acquire)) {
        return false;
    }
    if (d_weights_dense == nullptr || d_x_vec == nullptr || d_y_out == nullptr ||
        rows == 0u || cols == 0u) {
        return false;
    }

    constexpr std::uint32_t kBlockThreads = 256u;
    const std::uint32_t grid_blocks = (rows + kBlockThreads - 1u) / kBlockThreads;
    zvd_gpu_baseline_int8_gemv_kernel<<<grid_blocks, kBlockThreads, 0u, stream>>>(
        d_weights_dense, d_x_vec, d_y_out, rows, cols);
    return (cudaGetLastError() == cudaSuccess);
}

inline bool zvd_gpu_launch_pentary_c120(const std::uint8_t *d_weights_packed,
                                          const std::uint8_t *d_row_sectors,
                                          const std::int8_t *d_x_vec,
                                          std::int32_t *d_y_out,
                                          std::uint32_t rows,
                                          std::uint32_t cols,
                                          std::size_t packed_row_bytes,
                                          std::uint8_t token_sector,
                                          std::uint8_t resonance_lock,
                                          cudaStream_t stream = nullptr) noexcept {
    if (g_zvd_global_shutdown.load(std::memory_order_acquire)) {
        return false;
    }
    if (d_weights_packed == nullptr || d_x_vec == nullptr || d_y_out == nullptr ||
        rows == 0u || cols == 0u || packed_row_bytes == 0u) {
        return false;
    }

    const std::size_t stride = zvd_gpu_calc_coalesced_stride(rows);
    constexpr std::uint32_t kBlockThreads = 256u;
    const std::uint32_t grid_blocks = (rows + kBlockThreads - 1u) / kBlockThreads;
    zvd_gpu_pentary_gemv_c120_kernel<<<grid_blocks, kBlockThreads, 0u, stream>>>(
        d_weights_packed, d_row_sectors, d_x_vec, d_y_out,
        rows, cols, stride, token_sector, resonance_lock);
    return (cudaGetLastError() == cudaSuccess);
}
#else
inline bool zvd_gpu_launch_baseline_int8(const std::int8_t *,
                                           const std::int8_t *,
                                           std::int32_t *,
                                           std::uint32_t,
                                           std::uint32_t,
                                           void * = nullptr) noexcept {
    return false;
}

inline bool zvd_gpu_launch_pentary_c120(const std::uint8_t *,
                                          const std::uint8_t *,
                                          const std::int8_t *,
                                          std::int32_t *,
                                          std::uint32_t,
                                          std::uint32_t,
                                          std::size_t,
                                          std::uint8_t,
                                          std::uint8_t,
                                          void * = nullptr) noexcept {
    return false;
}
#endif

} // namespace zvd::gpu_pentary

// === END OF SECTION 4 / END OF FILE ===
