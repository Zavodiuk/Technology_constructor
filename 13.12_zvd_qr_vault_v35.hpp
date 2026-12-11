/* =============================================================================
 *  PROJECT:    ZVD-120D / Sovereign Long-Term Optical QR Vault
 *              (13.12_zvd_qr_vault_v35.hpp)
 *  FILENAME:   13.12_zvd_qr_vault_v35.hpp
 *  VERSION:    2026.12-V35.0-13.12-C20
 *
 *  [ARCHITECTURAL GUARANTEES]:
 *    - SOVEREIGN OPTICAL QR VAULT: Long-term cold & hot optical matrix storage
 *      anchored to ZVD-120D spherical sectors (S000..S119), 334B monoliths,
 *      and polyhedral nested storage codec v32.
 *    - DUAL-TIER MATRIX GEOMETRY: ULTRA_4X4 high-density and PHOTO_8X8
 *      resilient optical cells with PGM_P5 and BMP_24 output containers.
 *    - STRICT 13.12 CONTOUR: Zero duplicate core structs, zero-alloc hot
 *      paths, -Wall -Wextra -Werror -pedantic clean under C++20.
 * =============================================================================
 *  BUILD (Linux):
 *    g++ -std=c++20 -O3 -march=native -fopenmp -Wall -Wextra -Werror -pedantic \
 *      -I. your_harness.cpp -o zvd_qr_vault -lm -lpthread
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *  LOCATION:   Varna, Bulgaria
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 * =============================================================================
 */

#pragma once

#ifndef ZVD_HAS_QR_VAULT_V35
#define ZVD_HAS_QR_VAULT_V35 1
#endif

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#define ZVD_QR_VAULT_TEMP_NO_MAIN 1
#endif

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#if defined(__AVX2__)
  #include <immintrin.h>
#endif

#if defined(_OPENMP)
  #include <omp.h>
#endif

#if !defined(ZVD_HAS_DATACENTER_CORE)
  #if defined(__has_include)
    #if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
      #define ZVD_HAS_DATACENTER_CORE 1
      #define ZVD_CORE_FILENAME "13.12_zvd_datacenter_node_v28_lite.c"
      #define alignas(x) __attribute__((aligned(x)))
      extern "C" {
        #include "13.12_zvd_datacenter_node_v28_lite.c"
      }
      #undef alignas
    #else
      #error "13.12 core headers required: missing 13.12_zvd_datacenter_node_v28_lite.c"
    #endif
  #else
    #error "13.12 core headers required: __has_include unavailable"
  #endif
#endif

#if !defined(ZVD_HAS_SPHERICAL_ROUTER) && !defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
  #if defined(__has_include)
    #if __has_include("13.12_zvd_spherical_router_v32.hpp")
      #define ZVD_HAS_SPHERICAL_ROUTER 1
      #define ZVD_SPHERICAL_ROUTER_V32 1
      #include "13.12_zvd_spherical_router_v32.hpp"
    #else
      #error "13.12 core headers required: missing 13.12_zvd_spherical_router_v32.hpp"
    #endif
  #else
    #error "13.12 core headers required: __has_include unavailable"
  #endif
#endif

#if !defined(ZVD_HAS_NESTED_STORAGE_CODEC) && !defined(ZVD_HAS_NESTED_CODEC_V32)
  #if defined(__has_include)
    #if __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
      #define ZVD_HAS_NESTED_STORAGE_CODEC 1
      #define ZVD_HAS_NESTED_CODEC_V32 1
      #include "13.12_zvd_nested_storage_codec_v32.hpp"
    #else
      #error "13.12 core headers required: missing 13.12_zvd_nested_storage_codec_v32.hpp"
    #endif
  #else
    #error "13.12 core headers required: __has_include unavailable"
  #endif
#endif

#ifdef ZVD_QR_VAULT_TEMP_NO_MAIN
  #undef ZVD_NO_MAIN
  #undef ZVD_QR_VAULT_TEMP_NO_MAIN
#endif

#ifndef ZVD_GLOBAL_SHUTDOWN_DEFINED
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
extern "C" {
inline std::atomic<bool> g_zvd_global_shutdown{false};
}
#endif

namespace ZvdQrVaultDetail {

constexpr uint32_t ZVD_QR_VAULT_MAGIC   = 0x5644565Au; // "ZVDV"
constexpr uint32_t ZVD_QR_VAULT_VERSION = 350u;

enum class ZvdQrTileMode : uint8_t {
    ULTRA_4X4 = 4u,
    PHOTO_8X8 = 8u
};

enum class ZvdQrImageFormat : uint8_t {
    PGM_P5 = 0u,
    BMP_24 = 1u
};

constexpr uint32_t ZVD_QR_CORNER_PX = 32u;
constexpr uint32_t ZVD_QR_STRIP_PX  = 32u;
constexpr uint32_t ZVD_QR_MARGIN_PX = 16u;

#if defined(ZVD_MAX_MACRO_CELL_BYTES)
constexpr size_t ZVD_QR_MAX_RAW_BYTES = static_cast<size_t>(ZVD_MAX_MACRO_CELL_BYTES);
#else
constexpr size_t ZVD_QR_MAX_RAW_BYTES = 65536u;
#endif

} // namespace ZvdQrVaultDetail

// === END OF SECTION 0 ===
