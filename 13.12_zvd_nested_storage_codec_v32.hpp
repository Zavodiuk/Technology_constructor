/* =====================================================================
 * PROJECT: ZVD-120D / Spherical Geodesic Router & Nested Storage Codec
 * FILE:    13.12_zvd_nested_storage_codec_v32.hpp (VERSION 33.0)
 * AUTHOR:  Vladimir Zavodyuk
 * ROLE:    Zero-Heap / Zero-LUT-Allocation 14-Slot Nested Micro-Tetra
 *          Storage Codec, Huygens Double-Icosahedron C120 Cascade,
 *          LGZ-5 Pentary Engine, OpenMP Macro-Cell Parallelism & Atomic
 *          .zvd3 v5 Vault Persistence
 * STANDARD:  C++20 / GCC 15 (-Wall -Wextra -Werror -pedantic)
 * PLATFORM:  POSIX (Linux/macOS) & Windows (_WIN32)
 * COPYRIGHT: (c) 2026 Vladimir Zavodyuk. All rights reserved.
 * ===================================================================== */

#pragma once

// =====================================================================
// SECTION 1: HEADERS, COMPILER PORTABILITY & CORE DEPENDENCY GUARDS
// =====================================================================

#ifndef ZVD_NESTED_STORAGE_CODEC_V33_INCLUDED
  #define ZVD_NESTED_STORAGE_CODEC_V33_INCLUDED 1
#endif

#ifndef ZVD_HAS_NESTED_STORAGE_CODEC
  #define ZVD_HAS_NESTED_STORAGE_CODEC 1
#endif

#ifndef ZVD_HAS_NESTED_CODEC_V32
  #define ZVD_HAS_NESTED_CODEC_V32 1
#endif

#ifndef ZVD_NESTED_CODEC_V33_ENABLED
  #define ZVD_NESTED_CODEC_V33_ENABLED 1
#endif

#ifndef ZVD_NO_MAIN
  #define ZVD_NO_MAIN 1
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string_view>

#if defined(_OPENMP)
#include <omp.h>
#endif

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #include <io.h>
  #include <fcntl.h>
  #include <sys/stat.h>
  #include <direct.h>
  #include <process.h>
#else
  #include <dirent.h>
  #include <errno.h>
  #include <fcntl.h>
  #include <sys/stat.h>
  #include <sys/types.h>
  #include <unistd.h>
#endif

#ifndef ZVD_HAS_DATACENTER_CORE
  #if defined(__has_include)
    #if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
      #include "13.12_zvd_datacenter_node_v28_lite.c"
      #define ZVD_HAS_DATACENTER_CORE 1
    #endif
  #endif
#endif

#ifndef ZVD_CODEC_NOEXCEPT
  #define ZVD_CODEC_NOEXCEPT noexcept
#endif

// === END OF SECTION 1 ===
// =====================================================================
// SECTION 2: POLYHEDRAL CONSTANTS, TOPOLOGY MODES & 14-SLOT GEOMETRY
// =====================================================================

enum class ZvdCodecTopologyMode : uint8_t {
    FLAT_ZVDO = 0,
    STELLA_8_VERT = 1,
    EDGE12_TETRA = 2
};

inline constexpr uint32_t ZVD3_MAGIC = 0x3344565Au; // "ZVD3" little-endian
inline constexpr uint32_t ZVD3_VERSION = 5u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_COMPRESSED = 0x80000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_EGYPT345 = 0x40000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_PLANE_SPLIT = 0x20000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_LGZ345 = 0x10000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_POST_PYTH = 0x08000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_HUYGENS_C120 = 0x04000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAGS_MASK =
    ZVD3_SLOT_FLAG_COMPRESSED |
    ZVD3_SLOT_FLAG_EGYPT345 |
    ZVD3_SLOT_FLAG_PLANE_SPLIT |
    ZVD3_SLOT_FLAG_LGZ345 |
    ZVD3_SLOT_FLAG_POST_PYTH |
    ZVD3_SLOT_FLAG_HUYGENS_C120;
inline constexpr uint32_t ZVD3_SLOT_SIZE_MASK = ~ZVD3_SLOT_FLAGS_MASK;
inline constexpr uint16_t ZVD3_MAX_BASE5_CODE = 624u; // 4 * (0 + 5*4 + 25*4 + 125*4) = 624

inline constexpr uint16_t ZVD_VERTEX_SLOTS_COUNT = 4u;  // slots 0..3: 4 vertices
inline constexpr uint16_t ZVD_EDGE_SLOTS_COUNT = 6u;    // slots 4..9: 6 edges
inline constexpr uint16_t ZVD_FACE_SLOTS_COUNT = 4u;    // slots 10..13: 4 faces opposite vertices 0..3
inline constexpr uint16_t ZVD_MICRO_SLOTS_COUNT =
    ZVD_VERTEX_SLOTS_COUNT + ZVD_EDGE_SLOTS_COUNT + ZVD_FACE_SLOTS_COUNT; // 14

inline constexpr std::array<std::array<uint8_t, 3u>, ZVD_FACE_SLOTS_COUNT> ZVD_TETRA_FACE_TRIPLETS = {{
    {{1u, 2u, 3u}}, // face 10 opposite vertex 0
    {{0u, 2u, 3u}}, // face 11 opposite vertex 1
    {{0u, 1u, 3u}}, // face 12 opposite vertex 2
    {{0u, 1u, 2u}}  // face 13 opposite vertex 3
}};

inline constexpr size_t ZVD_STELLA8_L1_TETRAS = 8u;
inline constexpr size_t ZVD_STELLA8_CUBES_PER_TETRA = 6u;
inline constexpr size_t ZVD_STELLA8_L2_CUBES = ZVD_STELLA8_L1_TETRAS * ZVD_STELLA8_CUBES_PER_TETRA; // 48
inline constexpr size_t ZVD_STELLA8_MICROS_PER_CUBE = 12u;
inline constexpr size_t ZVD_STELLA8_L3_MICROS = ZVD_STELLA8_L2_CUBES * ZVD_STELLA8_MICROS_PER_CUBE; // 576
inline constexpr size_t ZVD_STELLA8_SLOT_BYTES = 512u; // 8 * 64 B -> 576 * 14 * 512 = 4,128,768 B (~3.94 MiB)

inline constexpr size_t ZVD_EDGE12_L1_TETRAS = 12u;
inline constexpr size_t ZVD_EDGE12_CUBES_PER_TETRA = 6u;
inline constexpr size_t ZVD_EDGE12_L2_CUBES = ZVD_EDGE12_L1_TETRAS * ZVD_EDGE12_CUBES_PER_TETRA; // 72
inline constexpr size_t ZVD_EDGE12_MICROS_PER_CUBE = 12u;
inline constexpr size_t ZVD_EDGE12_L3_MICROS = ZVD_EDGE12_L2_CUBES * ZVD_EDGE12_MICROS_PER_CUBE; // 864
inline constexpr size_t ZVD_EDGE12_SLOT_BYTES = 320u; // 5 * 64 B -> 864 * 14 * 320 = 3,870,720 B (~3.69 MiB)

inline constexpr size_t ZVD_ICOSA_FACES = 20u;
inline constexpr size_t ZVD_ICOSA_VERTICES = 12u;
inline constexpr size_t ZVD_ICOSA_TOTAL_ELEMENTS = ZVD_ICOSA_FACES + ZVD_ICOSA_VERTICES; // 32
inline constexpr size_t ZVD_ICOSA_ANCHOR_BYTES = 120u; // 60D face + 60D vertex global profile

inline constexpr size_t ZVD_CUBE_VERTICES = 8u;
inline constexpr size_t ZVD_CUBE_FACES = 6u;
inline constexpr size_t ZVD_CUBE_ANCHOR_BYTES = ZVD_CUBE_VERTICES + ZVD_CUBE_FACES; // 14 (8 vertices + 6 faces)
inline constexpr size_t ZVD_PYTH_LCM_PATTERN_BYTES = 840u; // LCM(14, 120) = 840

inline constexpr size_t ZVD_CODEC_FACT_2 = 2u;      // 2! — binary/antipodal symmetry
inline constexpr size_t ZVD_CODEC_FACT_3 = 6u;      // 3! — 6 edges of a micro-tetrahedron
inline constexpr size_t ZVD_CODEC_FACT_4 = 24u;     // 4! — 24 symmetries of a cube
inline constexpr size_t ZVD_CODEC_FACT_5 = 120u;    // 5! — 120-byte icosahedral anchor and S5 group
inline constexpr size_t ZVD_CODEC_FACT_BRIDGE = 150u; // harmonic bridge 150

inline constexpr size_t ZVD_MAX_MICRO_RAW_BYTES = ZVD_MICRO_SLOTS_COUNT * ZVD_STELLA8_SLOT_BYTES; // 7,168 B
inline constexpr size_t ZVD_MAX_MACRO_CELL_BYTES = ZVD_STELLA8_L3_MICROS * ZVD_MAX_MICRO_RAW_BYTES; // 4,128,768 B
inline constexpr size_t ZVD_MICRO_LEN_TABLE_BYTES = ZVD_MICRO_SLOTS_COUNT * sizeof(uint16_t); // 28 B

static_assert(ZVD_MICRO_SLOTS_COUNT == 14u, "Micro-tetra must expose 14 slots (4v + 6e + 4f)");
static_assert(ZVD_CUBE_ANCHOR_BYTES == 14u, "Cube anchor must expose 14 elements (8v + 6f)");
static_assert(ZVD_ICOSA_TOTAL_ELEMENTS == 32u, "Icosahedron must expose 32 elements (20f + 12v)");
static_assert((ZVD3_SLOT_FLAGS_MASK & ZVD3_SLOT_SIZE_MASK) == 0u, "Slot flags and size masks must be disjoint");
static_assert((ZVD_STELLA8_SLOT_BYTES % 64u) == 0u, "Stella-8 slot size must be 64-byte aligned");
static_assert((ZVD_EDGE12_SLOT_BYTES % 64u) == 0u, "Edge-12 slot size must be 64-byte aligned");
static_assert(ZVD_MAX_MICRO_RAW_BYTES == 7168u, "Max micro-tetra raw bytes must equal 7168");
static_assert(ZVD_MAX_MACRO_CELL_BYTES == 4128768u, "Max macro-cell raw bytes must equal 4128768");
static_assert(ZVD_CODEC_FACT_2 == 2u, "ZVD_CODEC_FACT_2 must equal 2! = 2");
static_assert(ZVD_CODEC_FACT_3 == 6u, "ZVD_CODEC_FACT_3 must equal 3! = 6");
static_assert(ZVD_CODEC_FACT_4 == 24u, "ZVD_CODEC_FACT_4 must equal 4! = 24");
static_assert(ZVD_CODEC_FACT_5 == 120u, "ZVD_CODEC_FACT_5 must equal 5! = 120");
static_assert(ZVD_CODEC_FACT_BRIDGE == 150u, "ZVD_CODEC_FACT_BRIDGE must equal 150");
static_assert(ZVD_ICOSA_ANCHOR_BYTES == ZVD_CODEC_FACT_5, "Icosahedral anchor must align with 5! = 120");

namespace ZvdNestedCodecDetail {

inline std::atomic<uint8_t>& active_mode_atomic() noexcept {
    static std::atomic<uint8_t> mode{static_cast<uint8_t>(ZvdCodecTopologyMode::STELLA_8_VERT)};
    return mode;
}

inline ZvdCodecTopologyMode parse_mode_str(const char* s) noexcept {
    if (!s || s[0] == '\0') {
        return ZvdCodecTopologyMode::STELLA_8_VERT;
    }
    if (std::strcmp(s, "flat") == 0 || std::strcmp(s, "FLAT_ZVDO") == 0 || std::strcmp(s, "0") == 0) {
        return ZvdCodecTopologyMode::FLAT_ZVDO;
    }
    if (std::strcmp(s, "edge12") == 0 || std::strcmp(s, "EDGE12_TETRA") == 0 || std::strcmp(s, "2") == 0) {
        return ZvdCodecTopologyMode::EDGE12_TETRA;
    }
    return ZvdCodecTopologyMode::STELLA_8_VERT;
}

inline void init_mode_from_env_once() noexcept {
    static std::atomic<bool> initialized{false};
    bool expected = false;
    if (initialized.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        const char* env_val = std::getenv("ZVD_CODEC_MODE");
        active_mode_atomic().store(static_cast<uint8_t>(parse_mode_str(env_val)), std::memory_order_release);
    }
}

} // namespace ZvdNestedCodecDetail

inline void zvd_set_codec_mode(ZvdCodecTopologyMode mode) noexcept {
    ZvdNestedCodecDetail::active_mode_atomic().store(static_cast<uint8_t>(mode), std::memory_order_release);
}

inline ZvdCodecTopologyMode zvd_get_codec_mode() noexcept {
    ZvdNestedCodecDetail::init_mode_from_env_once();
    return static_cast<ZvdCodecTopologyMode>(ZvdNestedCodecDetail::active_mode_atomic().load(std::memory_order_acquire));
}

inline const char* zvd_codec_mode_name(ZvdCodecTopologyMode mode) noexcept {
    switch (mode) {
        case ZvdCodecTopologyMode::FLAT_ZVDO: return "FLAT_ZVDO";
        case ZvdCodecTopologyMode::STELLA_8_VERT: return "STELLA_8_VERT";
        case ZvdCodecTopologyMode::EDGE12_TETRA: return "EDGE12_TETRA";
        default: return "STELLA_8_VERT";
    }
}

// === END OF SECTION 2 ===
// =====================================================================
// SECTION 3: PACKED DISK HEADER, LEVEL-2 CUBE, 20-BYTE DIR & WORKSPACE
// =====================================================================

inline constexpr uint16_t ZVD_MICRO_FULL_SLOT_MASK = 0x3FFFu; // bits 0..13 cover all 14 slots

#if defined(_MSC_VER)
#pragma pack(push, 1)
#endif

struct CubeLevel2Anchor {
    uint8_t data[ZVD_CUBE_ANCHOR_BYTES];
}
#if !defined(_MSC_VER)
__attribute__((packed))
#endif
;

struct MacroCellDiskHeader {
    uint32_t magic;
    uint16_t version;
    uint8_t topology_mode;
    uint8_t router_sector_id;
    uint8_t router_shell_id;
    uint8_t router_petal5[5];
    uint8_t reserved_pad[2];
    uint64_t raw_payload_bytes;
    uint64_t packed_payload_bytes;
    uint64_t root_hash64;
    uint64_t cubes_hash64;
    uint64_t directory_hash64;
    uint64_t header_hash64;
    int8_t root_gl_invariant;
    uint8_t reserved_gl_pad[7];
    ZVD_Monolith334 root_monolith;
    uint8_t icosa_anchor_120[ZVD_ICOSA_ANCHOR_BYTES];
    uint32_t active_cube_count;
    uint32_t cubes_offset;
    uint32_t active_micro_count;
    uint32_t directory_offset;
    uint32_t payload_base_offset;
    uint32_t reserved_tail;
}
#if !defined(_MSC_VER)
__attribute__((packed))
#endif
;

struct MicroTetraDirectoryEntry {
    uint16_t geo_id;
    uint16_t vertex_base5_code;
    uint16_t slot_mask;
    uint16_t raw_micro_bytes;
    uint32_t stored_len_and_flags;
    uint32_t coupled_micro_tag32;
    uint32_t file_offset;
}
#if !defined(_MSC_VER)
__attribute__((packed))
#endif
;

#if defined(_MSC_VER)
#pragma pack(pop)
#endif

struct alignas(64) MacroCellWorkspace {
    ZvdCodecTopologyMode mode{ZvdCodecTopologyMode::STELLA_8_VERT};
    size_t l1_tetras{0};
    size_t l2_cubes{0};
    size_t l3_micros{0};
    size_t slot_bytes{0};
    size_t active_cube_count{0};
    size_t active_micro_count{0};
    size_t raw_payload_bytes{0};
    size_t payload_used{0};
    uint64_t root_hash64{0};
    int8_t root_gl_invariant{0};
    uint8_t router_sector_id{0};
    uint8_t router_shell_id{0};
    std::array<int8_t, 5> router_petal5{};
    ZVD_Monolith334 root_monolith{};
    alignas(64) std::array<uint8_t, ZVD_ICOSA_ANCHOR_BYTES> icosa_anchor_120{};
    alignas(64) std::array<CubeLevel2Anchor, ZVD_EDGE12_L2_CUBES> cubes{};
    alignas(64) std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> directory{};
    alignas(64) std::array<uint8_t, ZVD_MAX_MACRO_CELL_BYTES + 262144u> payload_arena{};

    inline void reset_metadata() noexcept {
        mode = ZvdCodecTopologyMode::STELLA_8_VERT;
        l1_tetras = 0;
        l2_cubes = 0;
        l3_micros = 0;
        slot_bytes = 0;
        active_cube_count = 0;
        active_micro_count = 0;
        raw_payload_bytes = 0;
        payload_used = 0;
        root_hash64 = 0;
        root_gl_invariant = 0;
        router_sector_id = 0;
        router_shell_id = 0;
        router_petal5.fill(0);
        std::memset(&root_monolith, 0, sizeof(root_monolith));
        icosa_anchor_120.fill(0);
        cubes.fill(CubeLevel2Anchor{});
        directory.fill(MicroTetraDirectoryEntry{});
    }
};

static_assert(sizeof(CubeLevel2Anchor) == 14u, "CubeLevel2Anchor must be 14 bytes");
static_assert(sizeof(MicroTetraDirectoryEntry) == 20u, "MicroTetraDirectoryEntry must be 20 bytes");
static_assert(sizeof(MacroCellDiskHeader) == 550u, "MacroCellDiskHeader must be 550 bytes");
static_assert(alignof(MacroCellWorkspace) == 64u, "MacroCellWorkspace must be 64-byte aligned");
inline bool zvd_nested_encode_macro_cell(
    const uint8_t* data,
    size_t len,
    const char* master_key,
    ZvdCodecTopologyMode mode,
    MacroCellWorkspace& out_cell
) noexcept;

inline bool zvd_storage_put_encoded_workspace(
    const char* vault_dir,
    const MacroCellWorkspace& cell,
    char out_path[512],
    bool* out_dedup_hit
) noexcept;

inline bool zvd_storage_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    char out_best_path[512],
    double* out_best_score,
    MacroCellDiskHeader* out_best_header
) noexcept;

#if !defined(ZVD_ROUTER_INCLUDING_NESTED_CODEC)
  #if defined(__has_include)
    #if __has_include("13.12_zvd_spherical_router_v32.hpp")
      #if !defined(ZVD_SPHERICAL_ROUTER_V32_INCLUDED)
        #define ZVD_CODEC_INCLUDING_ROUTER 1
        #include "13.12_zvd_spherical_router_v32.hpp"
        #undef ZVD_CODEC_INCLUDING_ROUTER
        #ifndef ZVD_HAS_SPHERICAL_ROUTER_V32
          #define ZVD_HAS_SPHERICAL_ROUTER_V32 1
        #endif
      #endif
    #endif
  #endif
#endif

#if !defined(ZVD_HAS_SPHERICAL_ROUTER) && !defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
struct ZvdSphericalCoord {
    uint8_t sector_id;
    uint8_t shell_id;
    uint8_t flags;
    uint8_t reserved;
    uint32_t aux_u32;
};
static_assert(sizeof(ZvdSphericalCoord) == 8u, "ZvdSphericalCoord fallback must be 8 bytes");
#endif

// === END OF SECTION 3 ===
// =====================================================================
// SECTION 4: DOUBLE-ICOSAHEDRON HUYGENS WAVE, 3-4-5 SHIFT CASCADE & LGZ-5
// =====================================================================

namespace ZvdNestedCodecDetail {

inline constexpr std::array<std::array<uint8_t, 2u>, ZVD_EDGE_SLOTS_COUNT> TETRA_EDGE_PAIRS = {{
    {{0u, 1u}}, // edge slot 4
    {{0u, 2u}}, // edge slot 5
    {{0u, 3u}}, // edge slot 6
    {{1u, 2u}}, // edge slot 7
    {{1u, 3u}}, // edge slot 8
    {{2u, 3u}}  // edge slot 9
}};

inline uint8_t pyth_345_predict_byte(
    uint8_t cube_byte,
    uint8_t icosa_byte,
    size_t step_idx
) noexcept {
    const uint32_t a = static_cast<uint32_t>(cube_byte);
    const uint32_t b = static_cast<uint32_t>(icosa_byte);
    const uint32_t s = static_cast<uint32_t>(step_idx);

    const uint32_t sec_code = static_cast<uint32_t>((step_idx + static_cast<size_t>(a) * ZVD_CODEC_FACT_4 + ZVD_CODEC_FACT_4 - 1u) % 60u);
    const uint32_t sec_data = 60u + static_cast<uint32_t>((step_idx + static_cast<size_t>(b) * 37u + 30u) % 60u);

#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
    const ZvdSphericalDetail::SphereNodeQ15 n_code =
        ZvdSphericalDetail::zvd_c120_node_q15(static_cast<uint8_t>(sec_code));
    const ZvdSphericalDetail::SphereNodeQ15 n_data =
        ZvdSphericalDetail::zvd_c120_node_q15(static_cast<uint8_t>(sec_data));

    const int32_t dx = static_cast<int32_t>(n_code.x) - static_cast<int32_t>(n_data.x);
    const int32_t dy = static_cast<int32_t>(n_code.y) + static_cast<int32_t>(n_data.y);
    const int32_t dz = static_cast<int32_t>(n_code.z) - static_cast<int32_t>(n_data.z);

    // Degree-3 shift-add 3-4-5 convolution: 3*dx = (dx<<1)+dx, 4*dy = dy<<2, 5*dz = (dz<<2)+dz
    const int32_t huygens_345 = ((dx << 1) + dx) + (dy << 2) + ((dz << 2) + dz);
    const uint32_t h_wave = static_cast<uint32_t>(huygens_345 >> 10);
#else
    const uint32_t h_wave = (sec_code * 3u) ^ (sec_data * 5u);
#endif

    const uint32_t deg2 = (a * a) + (b * b);
    const uint32_t deg3 = ((a + 3u) * (b + 4u) * (s + 5u)) >> 4;
    const uint32_t xor_ab = a ^ b;
    const uint32_t deg4 = ((xor_ab * xor_ab) >> 4) & 0x0FFFu;
    const uint32_t deg5_bridge = ((a + b + 1u) * static_cast<uint32_t>(ZVD_CODEC_FACT_BRIDGE)) & 0x0FFFu;

    const int32_t w_q15 = static_cast<int32_t>(ZVD_ICOSA_WAVE_Q15[step_idx % ZVD_DIM_120]) >> 8;
    const uint32_t acc = (deg2 >> 6) + deg3 + deg4 + deg5_bridge + h_wave + static_cast<uint32_t>(w_q15);
    return static_cast<uint8_t>(acc & 0xFFu);
}

inline void pyth_345_transform_buffer(
    uint8_t* buf,
    size_t len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    const CubeLevel2Anchor& cube_anchor,
    bool forward
) noexcept {
    if (!buf || len == 0u || !icosa_120) return;
    zvd_ensure_luts();

    alignas(64) static thread_local std::array<uint8_t, ZVD_PYTH_LCM_PATTERN_BYTES> pattern{};
    const size_t pat_len = (len < ZVD_PYTH_LCM_PATTERN_BYTES) ? len : ZVD_PYTH_LCM_PATTERN_BYTES;

    size_t idx14 = 0u;
    size_t idx120 = 0u;
    for (size_t k = 0u; k < pat_len; ++k) {
        pattern[k] = pyth_345_predict_byte(cube_anchor.data[idx14], icosa_120[idx120], k);
        ++idx14;
        if (idx14 == ZVD_CUBE_ANCHOR_BYTES) idx14 = 0u;
        ++idx120;
        if (idx120 == ZVD_ICOSA_ANCHOR_BYTES) idx120 = 0u;
    }

    size_t pos = 0u;
    if (forward) {
        while (pos < len) {
            size_t chunk = len - pos;
            if (chunk > pat_len) chunk = pat_len;
            uint8_t* dst = buf + pos;
            for (size_t k = 0u; k < chunk; ++k) {
                dst[k] = static_cast<uint8_t>((static_cast<unsigned>(dst[k]) - static_cast<unsigned>(pattern[k])) & 0xFFu);
            }
            pos += chunk;
        }
    } else {
        while (pos < len) {
            size_t chunk = len - pos;
            if (chunk > pat_len) chunk = pat_len;
            uint8_t* dst = buf + pos;
            for (size_t k = 0u; k < chunk; ++k) {
                dst[k] = static_cast<uint8_t>((static_cast<unsigned>(dst[k]) + static_cast<unsigned>(pattern[k])) & 0xFFu);
            }
            pos += chunk;
        }
    }
}

inline void geometry_dims_for_mode(
    ZvdCodecTopologyMode mode,
    size_t& out_l1,
    size_t& out_l2,
    size_t& out_l3,
    size_t& out_slot_bytes
) noexcept {
    if (mode == ZvdCodecTopologyMode::EDGE12_TETRA) {
        out_l1 = ZVD_EDGE12_L1_TETRAS;
        out_l2 = ZVD_EDGE12_L2_CUBES;
        out_l3 = ZVD_EDGE12_L3_MICROS;
        out_slot_bytes = ZVD_EDGE12_SLOT_BYTES;
    } else {
        out_l1 = ZVD_STELLA8_L1_TETRAS;
        out_l2 = ZVD_STELLA8_L2_CUBES;
        out_l3 = ZVD_STELLA8_L3_MICROS;
        out_slot_bytes = ZVD_STELLA8_SLOT_BYTES;
    }
}

inline uint16_t pack_vertices_base5(int8_t v0, int8_t v1, int8_t v2, int8_t v3) noexcept {
    const uint16_t u0 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v0) + 2);
    const uint16_t u1 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v1) + 2);
    const uint16_t u2 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v2) + 2);
    const uint16_t u3 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v3) + 2);
    return static_cast<uint16_t>(u0 + 5u * u1 + 25u * u2 + 125u * u3);
}

inline void unpack_vertices_base5(uint16_t code, int8_t out_v[4]) noexcept {
    const uint16_t clamped_code = (code > ZVD3_MAX_BASE5_CODE) ? ZVD3_MAX_BASE5_CODE : code;
    const uint16_t q3 = static_cast<uint16_t>((static_cast<uint32_t>(clamped_code) * 2098U) >> 18);
    const uint8_t rem125 = static_cast<uint8_t>(clamped_code - static_cast<uint16_t>(q3 * 125u));
    int8_t tri[3]{0, 0, 0};
    ::zvd_unpack_base5_triplet(rem125, tri);
    out_v[0] = tri[0];
    out_v[1] = tri[1];
    out_v[2] = tri[2];
    const unsigned v3_digit = (q3 > 4u) ? 4u : static_cast<unsigned>(q3);
    out_v[3] = static_cast<int8_t>(static_cast<int>(v3_digit) - 2);
}

inline int8_t derive_vertex_p5_from_monolith(
    const ZVD_Monolith334& mono,
    uint16_t geo_id,
    uint16_t v_slot
) noexcept {
    const size_t tri_idx = (static_cast<size_t>(geo_id) * 13u + static_cast<size_t>(v_slot) * 29u) % 166u;
    const uint8_t raw_code = ((v_slot & 1u) == 0u)
        ? mono.face_packed[tri_idx]
        : mono.vertex_packed[tri_idx];
    const uint8_t norm_code = (raw_code >= 125u) ? static_cast<uint8_t>(raw_code - 125u) : raw_code;
    int8_t tri[3]{0, 0, 0};
    ::zvd_unpack_base5_triplet(norm_code, tri);
    const size_t lane = static_cast<size_t>(v_slot % 3u);
    return zvd_lukasiewicz_clamp(tri[lane]);
}

inline void tetra_plane_split_forward(uint8_t* buf, size_t len) noexcept {
    if (!buf || len < 4u) return;
    alignas(64) static thread_local std::array<uint8_t, ZVD_MAX_MICRO_RAW_BYTES + 2048u> tmp{};
    if (len > tmp.size()) return;

    const size_t q_len = len >> 2;
    const size_t rem = len & 3u;
    size_t p0 = 0u;
    size_t p1 = q_len + ((rem > 0u) ? 1u : 0u);
    size_t p2 = p1 + q_len + ((rem > 1u) ? 1u : 0u);
    size_t p3 = p2 + q_len + ((rem > 2u) ? 1u : 0u);

    for (size_t i = 0u; i < len; ++i) {
        switch (i & 3u) {
            case 0u: tmp[p0++] = buf[i]; break;
            case 1u: tmp[p1++] = buf[i]; break;
            case 2u: tmp[p2++] = buf[i]; break;
            default: tmp[p3++] = buf[i]; break;
        }
    }
    std::memcpy(buf, tmp.data(), len);
}

inline void tetra_plane_split_inverse(uint8_t* buf, size_t len) noexcept {
    if (!buf || len < 4u) return;
    alignas(64) static thread_local std::array<uint8_t, ZVD_MAX_MICRO_RAW_BYTES + 2048u> tmp{};
    if (len > tmp.size()) return;

    const size_t q_len = len >> 2;
    const size_t rem = len & 3u;
    size_t p0 = 0u;
    size_t p1 = q_len + ((rem > 0u) ? 1u : 0u);
    size_t p2 = p1 + q_len + ((rem > 1u) ? 1u : 0u);
    size_t p3 = p2 + q_len + ((rem > 2u) ? 1u : 0u);

    for (size_t i = 0u; i < len; ++i) {
        switch (i & 3u) {
            case 0u: tmp[i] = buf[p0++]; break;
            case 1u: tmp[i] = buf[p1++]; break;
            case 2u: tmp[i] = buf[p2++]; break;
            default: tmp[i] = buf[p3++]; break;
        }
    }
    std::memcpy(buf, tmp.data(), len);
}

inline bool lgz345_encode_adaptive(
    const uint8_t* src,
    size_t src_len,
    uint8_t* dst,
    size_t dst_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (!src || !dst || src_len == 0u || src_len > 65535u || dst_cap < 16u) return false;

    static constexpr size_t LGZ_HDR_BYTES = 12u;
    const size_t n = src_len;
    const size_t zero_mask_bytes = (n + 7u) >> 3;
    const size_t max_quad_bytes = (n + 3u) >> 2;

    alignas(64) static thread_local std::array<uint8_t, 8192u> zero_mask{};
    alignas(64) static thread_local std::array<uint8_t, 16384u> quad_stream{};
    alignas(64) static thread_local std::array<uint8_t, 65536u> pent_small_buf{};
    alignas(64) static thread_local std::array<uint8_t, 65536u> med_buf{};
    alignas(64) static thread_local std::array<uint8_t, 65536u> full_buf{};
    alignas(64) static thread_local std::array<int8_t, 65536u> small_vals{};

    if (zero_mask_bytes > zero_mask.size() || max_quad_bytes > quad_stream.size()) return false;

    std::memset(zero_mask.data(), 0, zero_mask_bytes);
    std::memset(quad_stream.data(), 0, max_quad_bytes);

    size_t nz_idx = 0u;
    size_t h_small = 0u;
    size_t h_med = 0u;
    size_t h_full = 0u;

    for (size_t i = 0u; i < n; ++i) {
        const int iv = static_cast<int>(static_cast<int8_t>(src[i]));
        if (iv == 0) {
            continue;
        }
        zero_mask[i >> 3] = static_cast<uint8_t>(zero_mask[i >> 3] | static_cast<uint8_t>(1u << (i & 7u)));

        uint8_t q_code = 0u;
        if (iv >= -2 && iv <= 2) {
            q_code = 0u;
            small_vals[h_small++] = static_cast<int8_t>(iv);
        } else if (iv >= -15 && iv <= 15) {
            q_code = 1u;
            med_buf[h_med++] = static_cast<uint8_t>(iv & 0xFF);
        } else {
            q_code = 2u;
            full_buf[h_full++] = static_cast<uint8_t>(iv & 0xFF);
        }

        const size_t q_byte_idx = nz_idx >> 2;
        const unsigned q_shift = static_cast<unsigned>((nz_idx & 3u) << 1);
        quad_stream[q_byte_idx] = static_cast<uint8_t>(
            quad_stream[q_byte_idx] | static_cast<uint8_t>((q_code & 0x3u) << q_shift)
        );
        ++nz_idx;
    }

    const size_t quad_bytes = (nz_idx + 3u) >> 2;
    const size_t h_pent = (h_small + 2u) / 3u;

    for (size_t w = 0u; w < h_pent; ++w) {
        const size_t base = w * 3u;
        const int8_t v0 = (base < h_small) ? small_vals[base] : static_cast<int8_t>(0);
        const int8_t v1 = ((base + 1u) < h_small) ? small_vals[base + 1u] : static_cast<int8_t>(0);
        const int8_t v2 = ((base + 2u) < h_small) ? small_vals[base + 2u] : static_cast<int8_t>(0);
        const uint16_t u0 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v0) + 2);
        const uint16_t u1 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v1) + 2);
        const uint16_t u2 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v2) + 2);
        pent_small_buf[w] = static_cast<uint8_t>(u0 + 5u * u1 + 25u * u2);
    }

    const size_t h_orig = n;
    const size_t total_sz = LGZ_HDR_BYTES + zero_mask_bytes + quad_bytes + h_pent + h_med + h_full;
    if (total_sz >= src_len || total_sz > dst_cap) {
        return false;
    }

    dst[0] = static_cast<uint8_t>(h_orig & 0xFFu);
    dst[1] = static_cast<uint8_t>((h_orig >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>(h_small & 0xFFu);
    dst[3] = static_cast<uint8_t>((h_small >> 8) & 0xFFu);
    dst[4] = static_cast<uint8_t>(h_med & 0xFFu);
    dst[5] = static_cast<uint8_t>((h_med >> 8) & 0xFFu);
    dst[6] = static_cast<uint8_t>(h_full & 0xFFu);
    dst[7] = static_cast<uint8_t>((h_full >> 8) & 0xFFu);
    dst[8] = static_cast<uint8_t>(h_pent & 0xFFu);
    dst[9] = static_cast<uint8_t>((h_pent >> 8) & 0xFFu);
    dst[10] = static_cast<uint8_t>(quad_bytes & 0xFFu);
    dst[11] = static_cast<uint8_t>((quad_bytes >> 8) & 0xFFu);

    size_t wp = LGZ_HDR_BYTES;
    if (zero_mask_bytes > 0u) {
        std::memcpy(dst + wp, zero_mask.data(), zero_mask_bytes);
        wp += zero_mask_bytes;
    }
    if (quad_bytes > 0u) {
        std::memcpy(dst + wp, quad_stream.data(), quad_bytes);
        wp += quad_bytes;
    }
    if (h_pent > 0u) {
        std::memcpy(dst + wp, pent_small_buf.data(), h_pent);
        wp += h_pent;
    }
    if (h_med > 0u) {
        std::memcpy(dst + wp, med_buf.data(), h_med);
        wp += h_med;
    }
    if (h_full > 0u) {
        std::memcpy(dst + wp, full_buf.data(), h_full);
        wp += h_full;
    }

    out_len = wp;
    return true;
}

inline bool lgz345_decode_stream(
    const uint8_t* src,
    size_t src_len,
    uint8_t* dst,
    size_t dst_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    static constexpr size_t LGZ_HDR_BYTES = 12u;
    if (!src || !dst || src_len < LGZ_HDR_BYTES) return false;

    const size_t h_orig = static_cast<size_t>(src[0]) | (static_cast<size_t>(src[1]) << 8);
    const size_t h_small = static_cast<size_t>(src[2]) | (static_cast<size_t>(src[3]) << 8);
    const size_t h_med = static_cast<size_t>(src[4]) | (static_cast<size_t>(src[5]) << 8);
    const size_t h_full = static_cast<size_t>(src[6]) | (static_cast<size_t>(src[7]) << 8);
    const size_t h_pent = static_cast<size_t>(src[8]) | (static_cast<size_t>(src[9]) << 8);
    const size_t quad_bytes = static_cast<size_t>(src[10]) | (static_cast<size_t>(src[11]) << 8);

    const size_t n = h_orig;
    if (n == 0u || n > dst_cap) return false;

    const size_t zero_mask_bytes = (n + 7u) >> 3;
    const size_t nz_total = h_small + h_med + h_full;
    const size_t expected_quad_bytes = (nz_total + 3u) >> 2;
    const size_t expected_pent = (h_small + 2u) / 3u;
    if (quad_bytes != expected_quad_bytes || h_pent != expected_pent) return false;

    const size_t expected_total =
        LGZ_HDR_BYTES + zero_mask_bytes + quad_bytes + h_pent + h_med + h_full;
    if (src_len < expected_total) return false;

    const uint8_t* zero_mask_p = src + LGZ_HDR_BYTES;
    const uint8_t* quad_p = zero_mask_p + zero_mask_bytes;
    const uint8_t* pent_p = quad_p + quad_bytes;
    const uint8_t* med_p = pent_p + h_pent;
    const uint8_t* full_p = med_p + h_med;

    alignas(64) static thread_local std::array<int8_t, 65536u> unpacked_small{};
    if (h_small > unpacked_small.size()) return false;

    size_t u_pos = 0u;
    int8_t tri[3]{0, 0, 0};
    for (size_t w = 0u; w < h_pent; ++w) {
        const uint8_t b = pent_p[w];
        if (b >= 125u) return false;
        ::zvd_unpack_base5_triplet(b, tri);
        for (size_t j = 0u; j < 3u && u_pos < h_small; ++j) {
            unpacked_small[u_pos++] = tri[j];
        }
    }

    size_t s_idx = 0u;
    size_t m_idx = 0u;
    size_t f_idx = 0u;
    size_t nz_idx = 0u;

    for (size_t i = 0u; i < n; ++i) {
        const bool is_nz = ((zero_mask_p[i >> 3] >> (i & 7u)) & 1u) != 0u;
        if (!is_nz) {
            dst[i] = 0u;
            continue;
        }
        if (nz_idx >= nz_total) return false;

        const unsigned q_shift = static_cast<unsigned>((nz_idx & 3u) << 1);
        const uint8_t q_code = static_cast<uint8_t>((quad_p[nz_idx >> 2] >> q_shift) & 0x3u);
        ++nz_idx;

        if (q_code == 0u) {
            if (s_idx >= h_small) return false;
            dst[i] = static_cast<uint8_t>(unpacked_small[s_idx++]);
        } else if (q_code == 1u) {
            if (m_idx >= h_med) return false;
            dst[i] = med_p[m_idx++];
        } else if (q_code == 2u) {
            if (f_idx >= h_full) return false;
            dst[i] = full_p[f_idx++];
        } else {
            return false;
        }
    }

    if (s_idx != h_small || m_idx != h_med || f_idx != h_full) return false;
    out_len = n;
    return true;
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 4 ===
// =====================================================================
// SECTION 5: COUPLED MICRO TAGS (14-SLOT GEOMETRY), ICOSA 32-ELEMENT ANCHOR & HEADER INTEGRITY
// =====================================================================

namespace ZvdNestedCodecDetail {

inline void build_coupled_slot_key(
    const char* master_key,
    ZvdCodecTopologyMode mode,
    uint16_t geo_id,
    uint16_t slot_idx,
    const int8_t vertices_p5[4],
    char out_key[128]
) noexcept {
    static constexpr char kHex[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'
    };

    if (!out_key) return;
    std::memset(out_key, 0, 128u);

    int8_t v_local[4]{0, 0, 0, 0};
    if (vertices_p5) {
        for (size_t i = 0; i < 4u; ++i) {
            v_local[i] = zvd_lukasiewicz_clamp(vertices_p5[i]);
        }
    }

    uint32_t geo_345 = 0u;
    if (slot_idx < ZVD_VERTEX_SLOTS_COUNT) {
        const uint32_t vv = static_cast<uint32_t>(static_cast<int>(v_local[slot_idx]) + 2);
        geo_345 = (vv << 2) + vv; // weight 5 on vertex slot 0..3
    } else if (slot_idx < (ZVD_VERTEX_SLOTS_COUNT + ZVD_EDGE_SLOTS_COUNT)) {
        const size_t e_idx = static_cast<size_t>(slot_idx - ZVD_VERTEX_SLOTS_COUNT);
        const uint8_t idx_a = TETRA_EDGE_PAIRS[e_idx][0];
        const uint8_t idx_b = TETRA_EDGE_PAIRS[e_idx][1];
        const uint32_t va = static_cast<uint32_t>(static_cast<int>(v_local[idx_a]) + 2);
        const uint32_t vb = static_cast<uint32_t>(static_cast<int>(v_local[idx_b]) + 2);
        geo_345 = ((va << 1) + va) + (vb << 2); // 3*va + 4*vb on edge slot 4..9
    } else if (slot_idx < ZVD_MICRO_SLOTS_COUNT) {
        const size_t f_idx = static_cast<size_t>(slot_idx - (ZVD_VERTEX_SLOTS_COUNT + ZVD_EDGE_SLOTS_COUNT));
        const uint8_t idx_a = ZVD_TETRA_FACE_TRIPLETS[f_idx][0];
        const uint8_t idx_b = ZVD_TETRA_FACE_TRIPLETS[f_idx][1];
        const uint8_t idx_c = ZVD_TETRA_FACE_TRIPLETS[f_idx][2];
        const uint32_t va = static_cast<uint32_t>(static_cast<int>(v_local[idx_a]) + 2);
        const uint32_t vb = static_cast<uint32_t>(static_cast<int>(v_local[idx_b]) + 2);
        const uint32_t vc = static_cast<uint32_t>(static_cast<int>(v_local[idx_c]) + 2);
        geo_345 = ((va << 1) + va) + (vb << 2) + ((vc << 2) + vc); // 3*va + 4*vb + 5*vc on face slot 10..13
    }

    uint8_t key_material[24]{};
    const size_t key_len = (master_key && master_key[0] != '\0') ? std::strlen(master_key) : 0u;
    const uint64_t k_seed = static_cast<uint64_t>(ZVD_CODEC_FACT_5) * static_cast<uint64_t>(ZVD_CODEC_FACT_BRIDGE) + 125ULL;
    const uint64_t k_hash = (key_len > 0u)
        ? zvd_fast_hash64(reinterpret_cast<const uint8_t*>(master_key), key_len)
        : (k_seed | (k_seed << 32));

    const uint64_t meta_word =
        (static_cast<uint64_t>(static_cast<uint8_t>(mode)) << 56) |
        (static_cast<uint64_t>(geo_id) << 40) |
        (static_cast<uint64_t>(slot_idx) << 24) |
        (static_cast<uint64_t>(geo_345 & 0xFFFFu) << 8) |
        static_cast<uint64_t>(static_cast<uint8_t>(v_local[0] + 2));

    std::memcpy(key_material + 0, &k_hash, sizeof(k_hash));
    std::memcpy(key_material + 8, &meta_word, sizeof(meta_word));
    for (size_t i = 0; i < 4u; ++i) {
        key_material[16u + i] = static_cast<uint8_t>(v_local[i] + 2);
    }
    std::memcpy(key_material + 20, &geo_345, sizeof(geo_345));

    const uint64_t h0 = zvd_fast_hash64(key_material, 24u);
    const uint64_t h1 = zvd_fast_hash64(key_material + 8, 16u) ^ (h0 * static_cast<uint64_t>(ZVD_CODEC_FACT_BRIDGE));

    for (size_t i = 0; i < 16u; ++i) {
        const unsigned shift = static_cast<unsigned>((15u - i) * 4u);
        out_key[i] = kHex[(h0 >> shift) & 0xFu];
        out_key[16u + i] = kHex[(h1 >> shift) & 0xFu];
    }
    out_key[32] = '\0';
}

inline uint32_t compute_coupled_micro_tag32(
    uint16_t geo_id,
    uint16_t vertex_base5_code,
    uint16_t slot_mask,
    uint16_t raw_micro_bytes,
    uint32_t stored_len_and_flags,
    const CubeLevel2Anchor& cube_anchor,
    const uint8_t* wire_blob,
    size_t wire_len
) noexcept {
    uint8_t blob[40]{};
    std::memcpy(blob + 0, &geo_id, sizeof(geo_id));
    std::memcpy(blob + 2, &vertex_base5_code, sizeof(vertex_base5_code));
    std::memcpy(blob + 4, &slot_mask, sizeof(slot_mask));
    std::memcpy(blob + 6, &raw_micro_bytes, sizeof(raw_micro_bytes));
    std::memcpy(blob + 8, &stored_len_and_flags, sizeof(stored_len_and_flags));
    std::memcpy(blob + 12, cube_anchor.data, ZVD_CUBE_ANCHOR_BYTES);

    const uint64_t meta_h = zvd_fast_hash64(blob, 26u);
    const uint64_t data_h = (wire_blob && wire_len > 0u)
        ? zvd_fast_hash64(wire_blob, wire_len)
        : (static_cast<uint64_t>(ZVD_CODEC_FACT_3) * static_cast<uint64_t>(ZVD_CODEC_FACT_4) * static_cast<uint64_t>(ZVD_CODEC_FACT_5));
    const uint64_t mix = meta_h ^ (data_h * static_cast<uint64_t>(ZVD_CODEC_FACT_BRIDGE));
    return static_cast<uint32_t>((mix ^ (mix >> 32)) & 0xFFFFFFFFu);
}

inline uint64_t compute_header_integrity_hash(const MacroCellDiskHeader& hdr) noexcept {
    MacroCellDiskHeader tmp = hdr;
    tmp.header_hash64 = 0ULL;
    tmp.cubes_hash64 = 0ULL;
    tmp.directory_hash64 = 0ULL;
    return zvd_fast_hash64(reinterpret_cast<const uint8_t*>(&tmp), sizeof(MacroCellDiskHeader));
}

inline void build_icosa_anchor_120(
    const uint8_t* input_data,
    size_t input_len,
    uint64_t root_hash64,
    uint8_t out_icosa_120[ZVD_ICOSA_ANCHOR_BYTES]
) noexcept {
    if (!out_icosa_120) return;
    zvd_ensure_luts();

    uint64_t acc = root_hash64 ^ (static_cast<uint64_t>(ZVD_CODEC_FACT_5) * 125ULL);
    if (input_data && input_len > 0u) {
        acc ^= zvd_fast_hash64(input_data, input_len);
    }

    size_t data_pos = 0u;
    for (size_t i = 0u; i < ZVD_ICOSA_ANCHOR_BYTES; ++i) {
        const size_t elem_idx = (i * 7u) & 31u; // 32 icosahedral elements (20 faces + 12 vertices)
        const bool is_face_elem = (elem_idx < ZVD_ICOSA_FACES);

        uint8_t d_byte = static_cast<uint8_t>(i & 0xFFu);
        if (input_data && input_len > 0u) {
            d_byte = input_data[data_pos];
            data_pos += 125u;
            if (data_pos >= input_len) {
                data_pos %= input_len;
            }
        }

        int32_t geo_345 = 0;
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        const uint8_t sec = is_face_elem
            ? static_cast<uint8_t>((i * 23u) % 60u)
            : static_cast<uint8_t>(60u + (((i * 37u) + 30u) % 60u));
        const ZvdSphericalDetail::SphereNodeQ15 sn = ZvdSphericalDetail::zvd_c120_node_q15(sec);
        const int32_t x = static_cast<int32_t>(sn.x);
        const int32_t y = static_cast<int32_t>(sn.y);
        const int32_t z = static_cast<int32_t>(sn.z);
        geo_345 = (((x << 1) + x) + (y << 2) + ((z << 2) + z)) >> 8;
#else
        geo_345 = static_cast<int32_t>(elem_idx * (is_face_elem ? 3u : 5u));
#endif

        const int32_t w = static_cast<int32_t>(ZVD_ICOSA_WAVE_Q15[i % ZVD_DIM_120]) >> 8;
        const uint64_t step_term =
            (static_cast<uint64_t>(d_byte) * static_cast<uint64_t>(ZVD_CODEC_FACT_BRIDGE)) ^
            static_cast<uint64_t>(geo_345) ^
            static_cast<uint64_t>(w) ^
            static_cast<uint64_t>(elem_idx);
        acc = (acc * static_cast<uint64_t>(ZVD_CODEC_FACT_4)) ^ step_term;
        out_icosa_120[i] = static_cast<uint8_t>((acc ^ (acc >> 17)) & 0xFFu);
    }
}

inline void build_cube_anchor_14(
    const uint8_t* cube_data,
    size_t cube_len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    uint16_t cube_idx,
    CubeLevel2Anchor& out_cube
) noexcept {
    out_cube = CubeLevel2Anchor{};
    uint64_t h = (static_cast<uint64_t>(cube_idx) * static_cast<uint64_t>(ZVD_CODEC_FACT_BRIDGE)) ^
                 static_cast<uint64_t>(ZVD_CODEC_FACT_4) * 125ULL;
    if (cube_data && cube_len > 0u) {
        h ^= zvd_fast_hash64(cube_data, cube_len);
    }

    size_t p120 = static_cast<size_t>(cube_idx) * ZVD_CUBE_ANCHOR_BYTES;
    while (p120 >= ZVD_ICOSA_ANCHOR_BYTES) {
        p120 -= ZVD_ICOSA_ANCHOR_BYTES;
    }

    size_t c_pos = (cube_len > 0u) ? (static_cast<size_t>(cube_idx) % cube_len) : 0u;

    for (size_t k = 0u; k < ZVD_CUBE_ANCHOR_BYTES; ++k) {
        const uint8_t ib = icosa_120 ? icosa_120[p120] : 0u;
        ++p120;
        if (p120 == ZVD_ICOSA_ANCHOR_BYTES) {
            p120 = 0u;
        }

        uint8_t cb = static_cast<uint8_t>(k);
        if (cube_data && cube_len > 0u) {
            cb = cube_data[c_pos];
            c_pos += 17u;
            if (c_pos >= cube_len) {
                c_pos %= cube_len;
            }
        }

        uint32_t elem_weight = 3u;
        uint8_t sec = static_cast<uint8_t>((static_cast<size_t>(cube_idx) * 23u + k) % 60u);
        if (k >= ZVD_CUBE_VERTICES) {
            const size_t face_k = k - ZVD_CUBE_VERTICES;
            elem_weight = ((face_k & 1u) == 0u) ? 4u : 5u;
            sec = static_cast<uint8_t>(60u + (((static_cast<size_t>(cube_idx) * 37u) + face_k + 30u) % 60u));
        }

        int32_t sphere_term = static_cast<int32_t>(elem_weight) * static_cast<int32_t>(ib);
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        const ZvdSphericalDetail::SphereNodeQ15 sn = ZvdSphericalDetail::zvd_c120_node_q15(sec);
        const int32_t x = static_cast<int32_t>(sn.x);
        const int32_t y = static_cast<int32_t>(sn.y);
        const int32_t z = static_cast<int32_t>(sn.z);
        sphere_term = (((x << 1) + x) + (y << 2) + ((z << 2) + z)) >> 8;
#endif

        const uint32_t weighted_cb = (elem_weight == 3u)
            ? ((static_cast<uint32_t>(cb) << 1) + static_cast<uint32_t>(cb))
            : (elem_weight == 4u)
                ? (static_cast<uint32_t>(cb) << 2)
                : ((static_cast<uint32_t>(cb) << 2) + static_cast<uint32_t>(cb));

        h = (h * static_cast<uint64_t>(ZVD_CODEC_FACT_BRIDGE)) ^
            static_cast<uint64_t>(weighted_cb) ^
            static_cast<uint64_t>(ib) ^
            static_cast<uint64_t>(sphere_term) ^
            static_cast<uint64_t>(k);
        out_cube.data[k] = static_cast<uint8_t>((h ^ (h >> 29)) & 0xFFu);
    }
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 5 ===
// =====================================================================
// SECTION 6: HOT-PATH MICRO-TETRA 14-SLOT PACK & UNPACK (SINGLE-PASS / ZERO-HEAP)
// =====================================================================

namespace ZvdNestedCodecDetail {

inline bool should_attempt_lz4_compress(const uint8_t* data, size_t len) noexcept {
    if (!data || len < 32u) return false;
    const size_t step = (len > 2048u) ? 2u : 1u;
    size_t matches = 0u;
    size_t checked = 0u;
    for (size_t i = 1u; i < len; i += step) {
        ++checked;
        if (data[i] == data[i - 1u] || (i >= 4u && data[i] == data[i - 4u])) {
            ++matches;
        }
    }
    return (checked > 0u) && ((matches * 16u) >= checked);
}

inline bool pack_single_micro_tetra(
    const char* master_key,
    ZvdCodecTopologyMode mode,
    uint16_t geo_id,
    uint16_t vertex_base5_code,
    uint16_t slot_mask,
    const uint8_t slot_raw_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES],
    const uint16_t slot_raw_lens[ZVD_MICRO_SLOTS_COUNT],
    size_t slot_stride_bytes,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    const CubeLevel2Anchor& cube_anchor,
    uint8_t* out_wire,
    size_t out_wire_cap,
    size_t& out_wire_bytes,
    uint16_t& out_raw_micro_bytes,
    uint32_t& out_stored_len_and_flags,
    uint32_t& out_coupled_tag32
) noexcept {
    out_wire_bytes = 0u;
    out_raw_micro_bytes = 0u;
    out_stored_len_and_flags = 0u;
    out_coupled_tag32 = 0u;

    if (!slot_raw_slices || !slot_raw_lens || !icosa_120 || !out_wire) return false;
    if (slot_mask == 0u || (slot_mask & static_cast<uint16_t>(~ZVD_MICRO_FULL_SLOT_MASK)) != 0u) return false;
    if (slot_stride_bytes == 0u || slot_stride_bytes > ZVD_STELLA8_SLOT_BYTES) return false;

    static constexpr size_t kWorkCap = ZVD_MAX_MICRO_RAW_BYTES + 2048u;
    alignas(64) uint8_t buf_a[kWorkCap]{};
    alignas(64) uint8_t buf_b[kWorkCap]{};
    alignas(64) uint8_t len_table[ZVD_MICRO_LEN_TABLE_BYTES]{};

    size_t raw_total = 0u;
    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
        uint16_t slen = 0u;
        if ((slot_mask & static_cast<uint16_t>(1u << s)) != 0u) {
            slen = slot_raw_lens[s];
            if (static_cast<size_t>(slen) > slot_stride_bytes || static_cast<size_t>(slen) > ZVD_STELLA8_SLOT_BYTES) {
                return false;
            }
            if (raw_total + static_cast<size_t>(slen) > ZVD_MAX_MICRO_RAW_BYTES) {
                return false;
            }
            if (slen > 0u) {
                std::memcpy(buf_a + raw_total, slot_raw_slices[s], static_cast<size_t>(slen));
                raw_total += static_cast<size_t>(slen);
            }
        }
        const size_t t_off = static_cast<size_t>(s) * sizeof(uint16_t);
        len_table[t_off + 0u] = static_cast<uint8_t>(slen & 0xFFu);
        len_table[t_off + 1u] = static_cast<uint8_t>((slen >> 8) & 0xFFu);
    }

    if (raw_total == 0u || raw_total > 65535u) return false;

    uint32_t flags = 0u;
    uint8_t* cur_ptr = buf_a;
    uint8_t* next_ptr = buf_b;
    size_t cur_len = raw_total;

    if (mode != ZvdCodecTopologyMode::FLAT_ZVDO && raw_total >= 40u) {
        tetra_plane_split_forward(cur_ptr, cur_len);
        flags |= ZVD3_SLOT_FLAG_PLANE_SPLIT;
    }

    size_t lgz_len = 0u;
    if (lgz345_encode_adaptive(cur_ptr, cur_len, next_ptr, kWorkCap, lgz_len) &&
        lgz_len > 0u && lgz_len < cur_len) {
        uint8_t* tmp_p = cur_ptr;
        cur_ptr = next_ptr;
        next_ptr = tmp_p;
        cur_len = lgz_len;
        flags |= ZVD3_SLOT_FLAG_LGZ345;
    }

    if (cur_len >= 16u && should_attempt_lz4_compress(cur_ptr, cur_len)) {
        const size_t csz = zvd_lz4_compress_block_stack(cur_ptr, cur_len, next_ptr, kWorkCap);
        if (csz > 0u && csz < cur_len) {
            uint8_t* tmp_p = cur_ptr;
            cur_ptr = next_ptr;
            next_ptr = tmp_p;
            cur_len = csz;
            flags |= ZVD3_SLOT_FLAG_COMPRESSED;
        }
    }

    if (mode != ZvdCodecTopologyMode::FLAT_ZVDO && cur_len > 0u) {
        pyth_345_transform_buffer(cur_ptr, cur_len, icosa_120, cube_anchor, true);
        flags |= ZVD3_SLOT_FLAG_HUYGENS_C120;
    }

    if (cur_len > static_cast<size_t>(ZVD3_SLOT_SIZE_MASK)) return false;
    const size_t wire_total = ZVD_MICRO_LEN_TABLE_BYTES + cur_len;
    if (wire_total > out_wire_cap) return false;

    int8_t verts_p5[4]{0, 0, 0, 0};
    unpack_vertices_base5(vertex_base5_code, verts_p5);

    char slot_key[128]{};
    build_coupled_slot_key(master_key, mode, geo_id, static_cast<uint16_t>(slot_mask & 0x0Fu), verts_p5, slot_key);

    std::memcpy(out_wire, len_table, ZVD_MICRO_LEN_TABLE_BYTES);
    uint8_t* body_dst = out_wire + ZVD_MICRO_LEN_TABLE_BYTES;
    std::memcpy(body_dst, cur_ptr, cur_len);
    zvd_120d_moire_crypt_buffer(body_dst, cur_len, slot_key, static_cast<size_t>(geo_id), true);

    const uint32_t stored_len_flags = (static_cast<uint32_t>(cur_len) & ZVD3_SLOT_SIZE_MASK) | (flags & ZVD3_SLOT_FLAGS_MASK);
    const uint16_t raw_micro_u16 = static_cast<uint16_t>(raw_total);
    const uint32_t tag32 = compute_coupled_micro_tag32(
        geo_id,
        vertex_base5_code,
        slot_mask,
        raw_micro_u16,
        stored_len_flags,
        cube_anchor,
        out_wire,
        wire_total
    );

    out_wire_bytes = wire_total;
    out_raw_micro_bytes = raw_micro_u16;
    out_stored_len_and_flags = stored_len_flags;
    out_coupled_tag32 = tag32;
    return true;
}

inline bool unpack_single_micro_tetra(
    const char* master_key,
    ZvdCodecTopologyMode mode,
    uint16_t geo_id,
    uint16_t vertex_base5_code,
    uint16_t slot_mask,
    uint16_t raw_micro_bytes,
    uint32_t stored_len_and_flags,
    uint32_t coupled_micro_tag32,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    const CubeLevel2Anchor& cube_anchor,
    const uint8_t* wire_blob,
    size_t wire_len,
    uint8_t out_slot_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES],
    uint16_t out_slot_lens[ZVD_MICRO_SLOTS_COUNT],
    size_t slot_stride_bytes,
    bool* out_tag_valid
) noexcept {
    if (out_tag_valid) *out_tag_valid = false;
    if (!icosa_120 || !wire_blob || !out_slot_slices || !out_slot_lens) return false;
    if (slot_mask == 0u || (slot_mask & static_cast<uint16_t>(~ZVD_MICRO_FULL_SLOT_MASK)) != 0u) return false;
    if (raw_micro_bytes == 0u || static_cast<size_t>(raw_micro_bytes) > ZVD_MAX_MICRO_RAW_BYTES) return false;
    if (slot_stride_bytes == 0u || slot_stride_bytes > ZVD_STELLA8_SLOT_BYTES) return false;
    if (wire_len < ZVD_MICRO_LEN_TABLE_BYTES) return false;

    const size_t body_len = static_cast<size_t>(stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
    if (body_len == 0u || ZVD_MICRO_LEN_TABLE_BYTES + body_len > wire_len) return false;

    const uint32_t expected_tag32 = compute_coupled_micro_tag32(
        geo_id,
        vertex_base5_code,
        slot_mask,
        raw_micro_bytes,
        stored_len_and_flags,
        cube_anchor,
        wire_blob,
        ZVD_MICRO_LEN_TABLE_BYTES + body_len
    );
    if (expected_tag32 != coupled_micro_tag32) {
        return false;
    }
    if (out_tag_valid) *out_tag_valid = true;

    static constexpr size_t kWorkCap = ZVD_MAX_MICRO_RAW_BYTES + 2048u;
    alignas(64) uint8_t buf_a[kWorkCap]{};
    alignas(64) uint8_t buf_b[kWorkCap]{};

    int8_t verts_p5[4]{0, 0, 0, 0};
    unpack_vertices_base5(vertex_base5_code, verts_p5);

    char slot_key[128]{};
    build_coupled_slot_key(master_key, mode, geo_id, static_cast<uint16_t>(slot_mask & 0x0Fu), verts_p5, slot_key);

    uint8_t* cur_ptr = buf_a;
    uint8_t* next_ptr = buf_b;
    size_t cur_len = body_len;
    std::memcpy(cur_ptr, wire_blob + ZVD_MICRO_LEN_TABLE_BYTES, body_len);
    zvd_120d_moire_crypt_buffer(cur_ptr, cur_len, slot_key, static_cast<size_t>(geo_id), false);

    const uint32_t flags = stored_len_and_flags & ZVD3_SLOT_FLAGS_MASK;

    if ((flags & (ZVD3_SLOT_FLAG_HUYGENS_C120 | ZVD3_SLOT_FLAG_POST_PYTH)) != 0u) {
        pyth_345_transform_buffer(cur_ptr, cur_len, icosa_120, cube_anchor, false);
    }

    if ((flags & ZVD3_SLOT_FLAG_COMPRESSED) != 0u) {
        size_t dec_sz = 0u;
        if (!zvd_lz4_decompress_block_safe(cur_ptr, cur_len, next_ptr, kWorkCap, &dec_sz) ||
            dec_sz == 0u || dec_sz > kWorkCap) {
            return false;
        }
        uint8_t* tmp_p = cur_ptr;
        cur_ptr = next_ptr;
        next_ptr = tmp_p;
        cur_len = dec_sz;
    }

    if ((flags & ZVD3_SLOT_FLAG_LGZ345) != 0u) {
        size_t lgz_out_len = 0u;
        if (!lgz345_decode_stream(cur_ptr, cur_len, next_ptr, kWorkCap, lgz_out_len) ||
            lgz_out_len == 0u || lgz_out_len > kWorkCap) {
            return false;
        }
        uint8_t* tmp_p = cur_ptr;
        cur_ptr = next_ptr;
        next_ptr = tmp_p;
        cur_len = lgz_out_len;
    }

    if ((flags & ZVD3_SLOT_FLAG_PLANE_SPLIT) != 0u) {
        tetra_plane_split_inverse(cur_ptr, cur_len);
    }

    if (cur_len != static_cast<size_t>(raw_micro_bytes)) {
        return false;
    }

    size_t cursor = 0u;
    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
        const size_t t_off = static_cast<size_t>(s) * sizeof(uint16_t);
        const uint16_t slen = static_cast<uint16_t>(
            static_cast<uint16_t>(wire_blob[t_off + 0u]) |
            static_cast<uint16_t>(static_cast<uint16_t>(wire_blob[t_off + 1u]) << 8)
        );
        out_slot_lens[s] = slen;
        std::memset(out_slot_slices[s], 0, ZVD_STELLA8_SLOT_BYTES);

        if ((slot_mask & static_cast<uint16_t>(1u << s)) == 0u) {
            if (slen != 0u) return false;
            continue;
        }
        if (static_cast<size_t>(slen) > slot_stride_bytes || static_cast<size_t>(slen) > ZVD_STELLA8_SLOT_BYTES) {
            return false;
        }
        if (cursor + static_cast<size_t>(slen) > cur_len) {
            return false;
        }
        if (slen > 0u) {
            std::memcpy(out_slot_slices[s], cur_ptr + cursor, static_cast<size_t>(slen));
            cursor += static_cast<size_t>(slen);
        }
    }

    return (cursor == cur_len);
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 6 ===
// =====================================================================
// SECTION 7.1: OPENMP PARALLEL MACRO-CELL ENCODE & C120 SYNERGY
// =====================================================================

inline bool zvd_nested_encode_macro_cell(
    const uint8_t* data,
    size_t len,
    const char* master_key,
    ZvdCodecTopologyMode mode,
    MacroCellWorkspace& out_cell
) noexcept {
    if (!data || len == 0u || len > ZVD_MAX_MACRO_CELL_BYTES) return false;

    zvd_ensure_luts();
    out_cell.reset_metadata();
    out_cell.mode = mode;
    out_cell.raw_payload_bytes = len;

    ZvdNestedCodecDetail::geometry_dims_for_mode(
        mode, out_cell.l1_tetras, out_cell.l2_cubes, out_cell.l3_micros, out_cell.slot_bytes
    );

    alignas(64) static thread_local ZVD_BiCore120D bicore{};
    if (master_key && master_key[0] != '\0') {
        zvd_bicore_init_from_key(&bicore, 1, master_key);
    } else {
        zvd_bicore_init(&bicore, 1, 1);
    }

    alignas(64) static thread_local ZVD_DatacenterPacket pkt{};
    if (!zvd_node_ingest_monolith_only(data, len, &bicore, &pkt)) {
        return false;
    }

    out_cell.root_monolith = pkt.monolith;
    out_cell.root_hash64 = pkt.fast_hash64;
    out_cell.root_gl_invariant = pkt.gl_invariant;

    ZvdNestedCodecDetail::build_icosa_anchor_120(
        data, len, out_cell.root_hash64, out_cell.icosa_anchor_120.data()
    );

#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
    {
        int8_t vec120[120]{0};
        for (size_t i = 0u; i < 120u; ++i) {
            vec120[i] = static_cast<int8_t>(static_cast<int>(out_cell.icosa_anchor_120[i]) - 128);
        }
        const ZvdSphericalCoord rc = zvd_spherical_route_120d_fast(
            vec120,
            out_cell.root_hash64,
            pkt.resonance_lock,
            out_cell.root_gl_invariant,
            ZvdSphereDomain::AUTO
        );
        out_cell.router_sector_id = rc.sector_id;
        out_cell.router_shell_id = rc.shell_id;

        uint8_t nbs[3]{0u, 0u, 0u};
        ZvdSphericalDetail::zvd_c120_neighbors(rc.sector_id, nbs);
        out_cell.router_petal5[0] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(rc.sector_id % 5u) - 2));
        out_cell.router_petal5[1] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(nbs[0] % 5u) - 2));
        out_cell.router_petal5[2] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(nbs[1] % 5u) - 2));
        out_cell.router_petal5[3] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(nbs[2] % 5u) - 2));
        out_cell.router_petal5[4] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(rc.shell_id % 5u) - 2));
    }
#else
    {
        const uint64_t h = out_cell.root_hash64;
        const unsigned sec = static_cast<unsigned>((static_cast<uint32_t>(h ^ (h >> 17)) & 0xFFFFU) * 120U) >> 16;
        const unsigned shl = static_cast<unsigned>((h >> 33) & 0x0Fu);
        out_cell.router_sector_id = static_cast<uint8_t>(sec);
        out_cell.router_shell_id = static_cast<uint8_t>(shl);
        out_cell.router_petal5[0] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(sec % 5u) - 2));
        out_cell.router_petal5[1] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(((sec + 1u) % 120u) % 5u) - 2));
        out_cell.router_petal5[2] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(((sec + 2u) % 120u) % 5u) - 2));
        out_cell.router_petal5[3] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(((sec + 3u) % 120u) % 5u) - 2));
        out_cell.router_petal5[4] = zvd_lukasiewicz_clamp(static_cast<int8_t>(static_cast<int>(shl % 5u) - 2));
    }
#endif

    const size_t max_micro_capacity = out_cell.l3_micros * ZVD_MICRO_SLOTS_COUNT * out_cell.slot_bytes;
    if (len > max_micro_capacity) {
        return false;
    }

    const size_t per_micro_cap = ZVD_MICRO_SLOTS_COUNT * out_cell.slot_bytes;
    const size_t total_micros_needed = (len + per_micro_cap - 1u) / per_micro_cap;
    if (total_micros_needed == 0u || total_micros_needed > out_cell.l3_micros) {
        return false;
    }

    const size_t micros_per_cube = ZVD_STELLA8_MICROS_PER_CUBE; // 12 micro-tetras per cube
    const size_t active_cubes = (total_micros_needed + micros_per_cube - 1u) / micros_per_cube;
    if (active_cubes == 0u || active_cubes > out_cell.l2_cubes || active_cubes > ZVD_EDGE12_L2_CUBES) {
        return false;
    }

    out_cell.active_cube_count = active_cubes;
    out_cell.active_micro_count = total_micros_needed;

    static constexpr size_t kPerMicroMaxWire = ZVD_MICRO_LEN_TABLE_BYTES + ZVD_MAX_MICRO_RAW_BYTES + 512u;
    static constexpr size_t kCubeScratchStride = micros_per_cube * kPerMicroMaxWire;
    alignas(64) static thread_local std::array<uint8_t, ZVD_EDGE12_L2_CUBES * kCubeScratchStride> cube_scratch{};
    alignas(64) static thread_local std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_wire_lens{};
    alignas(64) static thread_local std::array<uint8_t, ZVD_EDGE12_L2_CUBES> cube_ok{};
    alignas(64) static thread_local std::array<CubeLevel2Anchor, ZVD_EDGE12_L2_CUBES> staged_cubes{};
    alignas(64) static thread_local std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> staged_dir{};

    for (size_t c = 0u; c < active_cubes; ++c) {
        cube_wire_lens[c] = 0u;
        cube_ok[c] = 1u;
        staged_cubes[c] = CubeLevel2Anchor{};
    }

    const int active_cubes_i = static_cast<int>(active_cubes);

#ifdef _OPENMP
#pragma omp parallel for schedule(static)
#endif
    for (int ci = 0; ci < active_cubes_i; ++ci) {
        const size_t c = static_cast<size_t>(ci);
        const size_t micro_start = c * micros_per_cube;
        const size_t micro_end_raw = micro_start + micros_per_cube;
        const size_t micro_end = (micro_end_raw < total_micros_needed) ? micro_end_raw : total_micros_needed;

        const size_t cube_data_off = c * micros_per_cube * per_micro_cap;
        const size_t cube_data_len = (cube_data_off < len)
            ? std::min<size_t>(micros_per_cube * per_micro_cap, len - cube_data_off)
            : 0u;

        // Build cube anchor strictly in thread-local stack memory to avoid 64-byte cache-line false sharing
        CubeLevel2Anchor local_cube{};
        ZvdNestedCodecDetail::build_cube_anchor_14(
            (cube_data_len > 0u) ? (data + cube_data_off) : nullptr,
            cube_data_len,
            out_cell.icosa_anchor_120.data(),
            static_cast<uint16_t>(c),
            local_cube
        );

#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        const uint8_t c_sec = static_cast<uint8_t>((static_cast<size_t>(out_cell.router_sector_id) + c * 23u) % 120u);
        const ZvdSphericalDetail::SphereNodeQ15 c_node = ZvdSphericalDetail::zvd_c120_node_q15(c_sec);
        const uint8_t c_mod = static_cast<uint8_t>((((static_cast<int>(c_node.x) + static_cast<int>(c_node.y) + static_cast<int>(c_node.z)) >> 8) & 0xFF));
        for (size_t k = 0u; k < ZVD_CUBE_ANCHOR_BYTES; ++k) {
            local_cube.data[k] ^= static_cast<uint8_t>((c_mod + static_cast<uint8_t>(k)) & 0xFFu);
        }
#endif
        staged_cubes[c] = local_cube;

        std::array<MicroTetraDirectoryEntry, ZVD_STELLA8_MICROS_PER_CUBE> local_dir{};
        uint8_t* cube_buf_base = cube_scratch.data() + (c * kCubeScratchStride);
        size_t cube_cursor = 0u;

        for (size_t m = micro_start; m < micro_end; ++m) {
            const size_t local_m = m - micro_start;
            const uint16_t geo_id = static_cast<uint16_t>(m);
            int8_t vp[4]{0, 0, 0, 0};
            for (uint16_t vs = 0u; vs < 4u; ++vs) {
                vp[vs] = ZvdNestedCodecDetail::derive_vertex_p5_from_monolith(out_cell.root_monolith, geo_id, vs);
            }
            const uint16_t v_code = ZvdNestedCodecDetail::pack_vertices_base5(vp[0], vp[1], vp[2], vp[3]);

            alignas(64) uint8_t slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES]{};
            uint16_t lens[ZVD_MICRO_SLOTS_COUNT]{};
            uint16_t mask = 0u;

            const size_t m_base_off = m * per_micro_cap;
            size_t m_rem = (m_base_off < len) ? (len - m_base_off) : 0u;
            if (m_rem > per_micro_cap) m_rem = per_micro_cap;

            size_t m_pos = 0u;
            for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
                if (m_pos < m_rem) {
                    const size_t chunk = std::min<size_t>(out_cell.slot_bytes, m_rem - m_pos);
                    std::memcpy(slices[s], data + m_base_off + m_pos, chunk);
                    lens[s] = static_cast<uint16_t>(chunk);
                    mask = static_cast<uint16_t>(mask | static_cast<uint16_t>(1u << s));
                    m_pos += chunk;
                } else {
                    lens[s] = 0u;
                }
            }

            if (mask == 0u || cube_cursor + kPerMicroMaxWire > kCubeScratchStride) {
                cube_ok[c] = 0u;
                break;
            }

            size_t wire_bytes = 0u;
            uint16_t raw_micro_u16 = 0u;
            uint32_t stored_len_flags = 0u;
            uint32_t coupled_tag32 = 0u;

            const bool packed = ZvdNestedCodecDetail::pack_single_micro_tetra(
                master_key,
                mode,
                geo_id,
                v_code,
                mask,
                slices,
                lens,
                out_cell.slot_bytes,
                out_cell.icosa_anchor_120.data(),
                local_cube,
                cube_buf_base + cube_cursor,
                kCubeScratchStride - cube_cursor,
                wire_bytes,
                raw_micro_u16,
                stored_len_flags,
                coupled_tag32
            );

            if (!packed || wire_bytes == 0u) {
                cube_ok[c] = 0u;
                break;
            }

            MicroTetraDirectoryEntry& dir_ent = local_dir[local_m];
            dir_ent.geo_id = geo_id;
            dir_ent.vertex_base5_code = v_code;
            dir_ent.slot_mask = mask;
            dir_ent.raw_micro_bytes = raw_micro_u16;
            dir_ent.stored_len_and_flags = stored_len_flags;
            dir_ent.coupled_micro_tag32 = coupled_tag32;
            dir_ent.file_offset = static_cast<uint32_t>(cube_cursor);

            cube_cursor += wire_bytes;
        }

        if (cube_ok[c] != 0u) {
            for (size_t m = micro_start; m < micro_end; ++m) {
                staged_dir[m] = local_dir[m - micro_start];
            }
        }
        cube_wire_lens[c] = cube_cursor;
    }

    // Phase 2 (single-threaded commit): commit staged cubes, directory entries, and wire payloads cleanly
    out_cell.payload_used = 0u;
    for (size_t c = 0u; c < active_cubes; ++c) {
        if (cube_ok[c] == 0u) {
            return false;
        }
        const size_t c_wire_len = cube_wire_lens[c];
        if (out_cell.payload_used + c_wire_len > out_cell.payload_arena.size()) {
            return false;
        }

        out_cell.cubes[c] = staged_cubes[c];

        const size_t cube_arena_base = out_cell.payload_used;
        if (c_wire_len > 0u) {
            std::memcpy(
                out_cell.payload_arena.data() + cube_arena_base,
                cube_scratch.data() + (c * kCubeScratchStride),
                c_wire_len
            );
        }

        const size_t micro_start = c * micros_per_cube;
        const size_t micro_end_raw = micro_start + micros_per_cube;
        const size_t micro_end = (micro_end_raw < total_micros_needed) ? micro_end_raw : total_micros_needed;
        for (size_t m = micro_start; m < micro_end; ++m) {
            MicroTetraDirectoryEntry dir_ent = staged_dir[m];
            dir_ent.file_offset = static_cast<uint32_t>(
                static_cast<size_t>(dir_ent.file_offset) + cube_arena_base
            );
            out_cell.directory[m] = dir_ent;
        }

        out_cell.payload_used += c_wire_len;
    }

    return (out_cell.payload_used > 0u);
}

// === END OF SECTION 7.1 ===
// =====================================================================
// SECTION 7.2: OPENMP PARALLEL MACRO-CELL DECODE & RESONANCE SCORING
// =====================================================================

inline bool zvd_nested_decode_macro_cell(
    const MacroCellWorkspace& cell,
    const char* master_key,
    uint8_t* out_data,
    size_t out_cap,
    size_t* out_len,
    bool* out_bit_perfect = nullptr
) noexcept {
    if (out_bit_perfect) *out_bit_perfect = false;
    if (!out_len) return false;
    *out_len = 0u;

    if (!out_data || cell.active_micro_count == 0u || cell.active_cube_count == 0u) return false;
    if (cell.active_micro_count > cell.l3_micros || cell.active_micro_count > ZVD_EDGE12_L3_MICROS) return false;
    if (cell.active_cube_count > cell.l2_cubes || cell.active_cube_count > ZVD_EDGE12_L2_CUBES) return false;
    if (cell.slot_bytes == 0u || cell.slot_bytes > ZVD_STELLA8_SLOT_BYTES) return false;
    if (cell.raw_payload_bytes > out_cap || cell.raw_payload_bytes > ZVD_MAX_MACRO_CELL_BYTES) return false;
    if (cell.payload_used > cell.payload_arena.size()) return false;

    zvd_ensure_luts();

    const size_t active_cubes = cell.active_cube_count;
    const size_t active_micros = cell.active_micro_count;
    const size_t micros_per_cube = ZVD_STELLA8_MICROS_PER_CUBE;

    alignas(64) static thread_local std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_dst_offset{};
    alignas(64) static thread_local std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_dst_bytes{};

    size_t running_raw = 0u;
    for (size_t c = 0u; c < active_cubes; ++c) {
        cube_dst_offset[c] = running_raw;
        const size_t m_start = c * micros_per_cube;
        const size_t m_end_raw = m_start + micros_per_cube;
        const size_t m_end = (m_end_raw < active_micros) ? m_end_raw : active_micros;

        size_t c_raw = 0u;
        for (size_t m = m_start; m < m_end; ++m) {
            const MicroTetraDirectoryEntry& dir_ent = cell.directory[m];
            const size_t m_raw = static_cast<size_t>(dir_ent.raw_micro_bytes);
            if (m_raw == 0u || m_raw > ZVD_MAX_MICRO_RAW_BYTES) return false;

            const size_t body_len = static_cast<size_t>(dir_ent.stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
            const size_t wire_need = ZVD_MICRO_LEN_TABLE_BYTES + body_len;
            const size_t f_off = static_cast<size_t>(dir_ent.file_offset);
            if (f_off > cell.payload_used || wire_need > cell.payload_used - f_off) {
                return false;
            }
            c_raw += m_raw;
        }

        if (running_raw + c_raw > out_cap || running_raw + c_raw > cell.raw_payload_bytes) {
            return false;
        }
        cube_dst_bytes[c] = c_raw;
        running_raw += c_raw;
    }

    if (running_raw == 0u || running_raw > out_cap) {
        return false;
    }

    std::atomic<bool> all_ok{true};
    const int active_cubes_i = static_cast<int>(active_cubes);

#ifdef _OPENMP
#pragma omp parallel for schedule(static)
#endif
    for (int ci = 0; ci < active_cubes_i; ++ci) {
        if (!all_ok.load(std::memory_order_relaxed)) {
            continue;
        }

        const size_t c = static_cast<size_t>(ci);
        const size_t m_start = c * micros_per_cube;
        const size_t m_end_raw = m_start + micros_per_cube;
        const size_t m_end = (m_end_raw < active_micros) ? m_end_raw : active_micros;

        size_t local_out_pos = cube_dst_offset[c];
        const size_t local_limit = cube_dst_offset[c] + cube_dst_bytes[c];
        const CubeLevel2Anchor local_cube = cell.cubes[c];

        for (size_t m = m_start; m < m_end; ++m) {
            const MicroTetraDirectoryEntry& dir_ent = cell.directory[m];
            const size_t body_len = static_cast<size_t>(dir_ent.stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
            const size_t wire_len = ZVD_MICRO_LEN_TABLE_BYTES + body_len;
            const size_t f_off = static_cast<size_t>(dir_ent.file_offset);

            alignas(64) uint8_t out_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES]{};
            uint16_t out_lens[ZVD_MICRO_SLOTS_COUNT]{};
            bool tag_valid = false;

            const bool ok = ZvdNestedCodecDetail::unpack_single_micro_tetra(
                master_key,
                cell.mode,
                dir_ent.geo_id,
                dir_ent.vertex_base5_code,
                dir_ent.slot_mask,
                dir_ent.raw_micro_bytes,
                dir_ent.stored_len_and_flags,
                dir_ent.coupled_micro_tag32,
                cell.icosa_anchor_120.data(),
                local_cube,
                cell.payload_arena.data() + f_off,
                wire_len,
                out_slices,
                out_lens,
                cell.slot_bytes,
                &tag_valid
            );

            if (!ok || !tag_valid) {
                all_ok.store(false, std::memory_order_relaxed);
                break;
            }

            for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
                if ((dir_ent.slot_mask & static_cast<uint16_t>(1u << s)) != 0u) {
                    const size_t slen = static_cast<size_t>(out_lens[s]);
                    if (local_out_pos + slen > local_limit || local_out_pos + slen > out_cap) {
                        all_ok.store(false, std::memory_order_relaxed);
                        s = ZVD_MICRO_SLOTS_COUNT;
                        break;
                    }
                    if (slen > 0u) {
                        std::memcpy(out_data + local_out_pos, out_slices[s], slen);
                        local_out_pos += slen;
                    }
                }
            }

            if (!all_ok.load(std::memory_order_relaxed)) {
                break;
            }
        }
    }

    if (!all_ok.load(std::memory_order_acquire)) {
        return false;
    }

    *out_len = running_raw;
    const uint64_t decoded_hash = zvd_fast_hash64(out_data, running_raw);
    const bool bp = (running_raw == cell.raw_payload_bytes) && (decoded_hash == cell.root_hash64);
    if (out_bit_perfect) *out_bit_perfect = bp;
    return (running_raw == cell.raw_payload_bytes);
}

inline double zvd_nested_resonance_score(
    const ZVD_Monolith334& cell_monolith,
    int8_t cell_gl_inv,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv
) noexcept {
    if (std::memcmp(&cell_monolith, &query_monolith, sizeof(ZVD_Monolith334)) == 0 &&
        cell_gl_inv == query_gl_inv) {
        return 1.0;
    }

    int64_t dot = 0;
    int64_t norm_a = 0;
    int64_t norm_b = 0;
    int8_t cf_tri[3]{0, 0, 0};
    int8_t df_tri[3]{0, 0, 0};
    int8_t cv_tri[3]{0, 0, 0};
    int8_t dv_tri[3]{0, 0, 0};

    for (size_t i = 0u; i < 166u; ++i) {
        uint8_t cf_code = cell_monolith.face_packed[i];
        uint8_t df_code = query_monolith.face_packed[i];
        if (cf_code >= 125u) cf_code = static_cast<uint8_t>(cf_code - 125u);
        if (df_code >= 125u) df_code = static_cast<uint8_t>(df_code - 125u);
        ::zvd_unpack_base5_triplet(cf_code, cf_tri);
        ::zvd_unpack_base5_triplet(df_code, df_tri);

        uint8_t cv_code = cell_monolith.vertex_packed[i];
        uint8_t dv_code = query_monolith.vertex_packed[i];
        if (cv_code >= 125u) cv_code = static_cast<uint8_t>(cv_code - 125u);
        if (dv_code >= 125u) dv_code = static_cast<uint8_t>(dv_code - 125u);
        ::zvd_unpack_base5_triplet(cv_code, cv_tri);
        ::zvd_unpack_base5_triplet(dv_code, dv_tri);

        for (size_t k = 0u; k < 3u; ++k) {
            const int64_t af = static_cast<int64_t>(cf_tri[k]);
            const int64_t bf = static_cast<int64_t>(df_tri[k]);
            dot += af * bf;
            norm_a += af * af;
            norm_b += bf * bf;

            const int64_t av = static_cast<int64_t>(cv_tri[k]);
            const int64_t bv = static_cast<int64_t>(dv_tri[k]);
            dot += av * bv;
            norm_a += av * av;
            norm_b += bv * bv;
        }
    }

    double base_sim = 0.0;
    if (norm_a > 0 && norm_b > 0) {
        const double denom = std::sqrt(static_cast<double>(norm_a) * static_cast<double>(norm_b));
        if (denom > 0.0) {
            base_sim = static_cast<double>(dot) / denom;
        }
    }

    const int inv_diff = std::abs(static_cast<int>(cell_gl_inv) - static_cast<int>(query_gl_inv));
    const double inv_bonus = (inv_diff <= 16)
        ? (1.0 - (static_cast<double>(inv_diff) / 16.0))
        : 0.0;
    return 0.85 * base_sim + 0.15 * inv_bonus;
}

// === END OF SECTION 7.2 / END OF SECTION 7 ===
// =====================================================================
// SECTION 8: ATOMIC .ZVD3 VAULT PUT & DEDUPLICATION
// =====================================================================

namespace ZvdNestedCodecDetail {

inline bool ensure_dir_recursive(const char* path) noexcept {
    if (!path || path[0] == '\0') return false;

    char tmp[512]{};
    const size_t len = std::strlen(path);
    if (len == 0u || len >= sizeof(tmp)) return false;
    std::memcpy(tmp, path, len + 1u);

    for (size_t i = 1u; i < len; ++i) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            const char saved = tmp[i];
            tmp[i] = '\0';
            if (tmp[0] != '\0') {
#if defined(_WIN32)
                ::_mkdir(tmp);
#else
                ::mkdir(tmp, 0755);
#endif
            }
            tmp[i] = saved;
        }
    }

#if defined(_WIN32)
    if (::_mkdir(tmp) == 0 || errno == EEXIST) return true;
    struct _stat st {};
    return (::_stat(tmp, &st) == 0 && (st.st_mode & _S_IFDIR) != 0);
#else
    if (::mkdir(tmp, 0755) == 0 || errno == EEXIST) return true;
    struct stat st {};
    return (::stat(tmp, &st) == 0 && S_ISDIR(st.st_mode));
#endif
}

inline void fsync_vault_dir(const char* dir_path) noexcept {
#if !defined(_WIN32)
    if (!dir_path || dir_path[0] == '\0') return;
    const int dfd = ::open(dir_path, O_RDONLY | O_DIRECTORY);
    if (dfd >= 0) {
        (void)::fsync(dfd);
        ::close(dfd);
    }
#else
    (void)dir_path;
#endif
}

inline bool write_all_fd(int fd, const uint8_t* buf, size_t len) noexcept {
    size_t done = 0u;
    while (done < len) {
#if defined(_WIN32)
        const unsigned chunk = static_cast<unsigned>(
            std::min<size_t>(len - done, 16u * 1024u * 1024u)
        );
        const int n = ::_write(fd, buf + done, chunk);
#else
        const size_t chunk = std::min<size_t>(len - done, 16u * 1024u * 1024u);
        const ssize_t n = ::write(fd, buf + done, chunk);
#endif
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

inline bool read_exact_at(int fd, uint64_t offset, uint8_t* dst, size_t len) noexcept {
    size_t done = 0u;
    while (done < len) {
#if defined(_WIN32)
        const long pos_long = static_cast<long>(offset + static_cast<uint64_t>(done));
        if (::_lseek(fd, pos_long, SEEK_SET) < 0) return false;
        const unsigned chunk = static_cast<unsigned>(
            std::min<size_t>(len - done, 16u * 1024u * 1024u)
        );
        const int n = ::_read(fd, dst + done, chunk);
#else
        const off_t pos_off = static_cast<off_t>(offset + static_cast<uint64_t>(done));
        const ssize_t n = ::pread(fd, dst + done, std::min<size_t>(len - done, 16u * 1024u * 1024u), pos_off);
#endif
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

inline bool read_and_verify_header(
    int fd,
    uint64_t file_size,
    MacroCellDiskHeader& out_hdr
) noexcept {
    if (fd < 0 || file_size < sizeof(MacroCellDiskHeader)) return false;

    MacroCellDiskHeader hdr{};
    if (!read_exact_at(fd, 0ULL, reinterpret_cast<uint8_t*>(&hdr), sizeof(MacroCellDiskHeader))) {
        return false;
    }

    if (hdr.magic != ZVD3_MAGIC) return false;
    if (hdr.version != ZVD3_VERSION) return false;
    if (hdr.topology_mode > static_cast<uint8_t>(ZvdCodecTopologyMode::EDGE12_TETRA)) return false;
    if (hdr.raw_payload_bytes == 0ULL || hdr.raw_payload_bytes > ZVD_MAX_MACRO_CELL_BYTES) return false;

    const ZvdCodecTopologyMode mode = static_cast<ZvdCodecTopologyMode>(hdr.topology_mode);
    size_t l1 = 0u, l2 = 0u, l3 = 0u, slot_b = 0u;
    geometry_dims_for_mode(mode, l1, l2, l3, slot_b);
    (void)l1;
    (void)slot_b;

    if (static_cast<size_t>(hdr.active_cube_count) > l2 ||
        static_cast<size_t>(hdr.active_cube_count) > ZVD_EDGE12_L2_CUBES) {
        return false;
    }
    if (static_cast<size_t>(hdr.active_micro_count) > l3 ||
        static_cast<size_t>(hdr.active_micro_count) > ZVD_EDGE12_L3_MICROS) {
        return false;
    }
    if (mode != ZvdCodecTopologyMode::FLAT_ZVDO &&
        (hdr.active_cube_count == 0u || hdr.active_micro_count == 0u)) {
        return false;
    }

    const uint64_t expected_cubes_off = static_cast<uint64_t>(sizeof(MacroCellDiskHeader));
    if (static_cast<uint64_t>(hdr.cubes_offset) != expected_cubes_off) return false;

    const uint64_t cubes_bytes =
        static_cast<uint64_t>(hdr.active_cube_count) * static_cast<uint64_t>(sizeof(CubeLevel2Anchor));
    const uint64_t expected_dir_off = expected_cubes_off + cubes_bytes;
    if (static_cast<uint64_t>(hdr.directory_offset) != expected_dir_off) return false;

    const uint64_t dir_bytes =
        static_cast<uint64_t>(hdr.active_micro_count) * static_cast<uint64_t>(sizeof(MicroTetraDirectoryEntry));
    const uint64_t expected_payload_off = expected_dir_off + dir_bytes;
    if (static_cast<uint64_t>(hdr.payload_base_offset) != expected_payload_off) return false;

    if (expected_payload_off + hdr.packed_payload_bytes != file_size) return false;

    const uint64_t expected_hdr_hash = compute_header_integrity_hash(hdr);
    if (hdr.header_hash64 != expected_hdr_hash) return false;

    out_hdr = hdr;
    return true;
}

inline void build_cell_vault_path(
    const char* vault_dir,
    uint64_t root_hash64,
    char out_path[512]
) noexcept {
    if (!out_path) return;
    out_path[0] = '\0';
    if (!vault_dir || vault_dir[0] == '\0') return;
    std::snprintf(out_path, 512u, "%s/cell_%016llx.zvd3", vault_dir, static_cast<unsigned long long>(root_hash64));
}

} // namespace ZvdNestedCodecDetail

inline bool zvd_storage_put_encoded_workspace(
    const char* vault_dir,
    const MacroCellWorkspace& cell,
    char out_path[512],
    bool* out_dedup_hit = nullptr
) noexcept {
    if (out_dedup_hit) *out_dedup_hit = false;
    if (!out_path) return false;
    out_path[0] = '\0';

    if (!vault_dir || vault_dir[0] == '\0') return false;
    if (cell.raw_payload_bytes == 0u || cell.raw_payload_bytes > ZVD_MAX_MACRO_CELL_BYTES) return false;
    if (cell.active_cube_count > ZVD_EDGE12_L2_CUBES || cell.active_micro_count > ZVD_EDGE12_L3_MICROS) return false;
    if (cell.payload_used > cell.payload_arena.size()) return false;

    if (!ZvdNestedCodecDetail::ensure_dir_recursive(vault_dir)) return false;

    char final_path[512]{};
    ZvdNestedCodecDetail::build_cell_vault_path(vault_dir, cell.root_hash64, final_path);
    if (final_path[0] == '\0') return false;

    const uint64_t cubes_bytes =
        static_cast<uint64_t>(cell.active_cube_count) * static_cast<uint64_t>(sizeof(CubeLevel2Anchor));
    const uint64_t dir_bytes =
        static_cast<uint64_t>(cell.active_micro_count) * static_cast<uint64_t>(sizeof(MicroTetraDirectoryEntry));
    const uint64_t total_file_bytes =
        static_cast<uint64_t>(sizeof(MacroCellDiskHeader)) +
        cubes_bytes +
        dir_bytes +
        static_cast<uint64_t>(cell.payload_used);

#if defined(_WIN32)
    struct _stat existing_st {};
    if (::_stat(final_path, &existing_st) == 0 && (existing_st.st_mode & _S_IFREG) != 0) {
        const int efd = ::_open(final_path, _O_RDONLY | _O_BINARY);
        if (efd >= 0) {
            MacroCellDiskHeader existing_hdr{};
            const bool valid_existing = ZvdNestedCodecDetail::read_and_verify_header(
                efd, static_cast<uint64_t>(existing_st.st_size), existing_hdr
            );
            ::_close(efd);
            if (valid_existing && existing_hdr.root_hash64 == cell.root_hash64) {
                std::snprintf(out_path, 512u, "%s", final_path);
                if (out_dedup_hit) *out_dedup_hit = true;
                return true;
            }
        }
    }
#else
    struct stat existing_st {};
    if (::stat(final_path, &existing_st) == 0 && S_ISREG(existing_st.st_mode)) {
        const int efd = ::open(final_path, O_RDONLY);
        if (efd >= 0) {
            MacroCellDiskHeader existing_hdr{};
            const bool valid_existing = ZvdNestedCodecDetail::read_and_verify_header(
                efd, static_cast<uint64_t>(existing_st.st_size), existing_hdr
            );
            ::close(efd);
            if (valid_existing && existing_hdr.root_hash64 == cell.root_hash64) {
                std::snprintf(out_path, 512u, "%s", final_path);
                if (out_dedup_hit) *out_dedup_hit = true;
                return true;
            }
        }
    }
#endif

    alignas(64) std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> disk_dir{};
    const uint32_t payload_base = static_cast<uint32_t>(
        static_cast<uint64_t>(sizeof(MacroCellDiskHeader)) + cubes_bytes + dir_bytes
    );
    for (size_t m = 0u; m < cell.active_micro_count; ++m) {
        disk_dir[m] = cell.directory[m];
        disk_dir[m].file_offset = static_cast<uint32_t>(
            static_cast<uint64_t>(payload_base) + static_cast<uint64_t>(cell.directory[m].file_offset)
        );
    }

    MacroCellDiskHeader hdr{};
    std::memset(&hdr, 0, sizeof(hdr));
    hdr.magic = ZVD3_MAGIC;
    hdr.version = static_cast<uint16_t>(ZVD3_VERSION);
    hdr.topology_mode = static_cast<uint8_t>(cell.mode);
    hdr.router_sector_id = cell.router_sector_id;
    hdr.router_shell_id = cell.router_shell_id;
    for (size_t p = 0u; p < 5u; ++p) {
        hdr.router_petal5[p] = static_cast<uint8_t>(static_cast<int>(cell.router_petal5[p]) + 2);
    }
    hdr.raw_payload_bytes = static_cast<uint64_t>(cell.raw_payload_bytes);
    hdr.packed_payload_bytes = static_cast<uint64_t>(cell.payload_used);
    hdr.root_hash64 = cell.root_hash64;
    hdr.root_gl_invariant = cell.root_gl_invariant;
    hdr.root_monolith = cell.root_monolith;
    std::memcpy(hdr.icosa_anchor_120, cell.icosa_anchor_120.data(), ZVD_ICOSA_ANCHOR_BYTES);

    hdr.active_cube_count = static_cast<uint32_t>(cell.active_cube_count);
    hdr.cubes_offset = static_cast<uint32_t>(sizeof(MacroCellDiskHeader));
    hdr.active_micro_count = static_cast<uint32_t>(cell.active_micro_count);
    hdr.directory_offset = static_cast<uint32_t>(hdr.cubes_offset + cubes_bytes);
    hdr.payload_base_offset = payload_base;

    if (cell.active_cube_count > 0u) {
        hdr.cubes_hash64 = zvd_fast_hash64(
            reinterpret_cast<const uint8_t*>(cell.cubes.data()),
            static_cast<size_t>(cubes_bytes)
        );
    }
    if (cell.active_micro_count > 0u) {
        hdr.directory_hash64 = zvd_fast_hash64(
            reinterpret_cast<const uint8_t*>(disk_dir.data()),
            static_cast<size_t>(dir_bytes)
        );
    }
    hdr.header_hash64 = ZvdNestedCodecDetail::compute_header_integrity_hash(hdr);

    static std::atomic<uint64_t> tmp_seq{1ULL};
    const uint64_t seq = tmp_seq.fetch_add(1ULL, std::memory_order_relaxed);

    char tmp_path[560]{};
#if defined(_WIN32)
    std::snprintf(tmp_path, sizeof(tmp_path), "%s/.tmp_cell_%016llx_%u_%llu.zvd3",
                  vault_dir, static_cast<unsigned long long>(cell.root_hash64),
                  static_cast<unsigned>(::_getpid()), static_cast<unsigned long long>(seq));
    const int fd = ::_open(tmp_path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    std::snprintf(tmp_path, sizeof(tmp_path), "%s/.tmp_cell_%016llx_%u_%llu.zvd3",
                  vault_dir, static_cast<unsigned long long>(cell.root_hash64),
                  static_cast<unsigned>(::getpid()), static_cast<unsigned long long>(seq));
    const int fd = ::open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
#endif
    if (fd < 0) return false;

    bool ok = ZvdNestedCodecDetail::write_all_fd(
        fd, reinterpret_cast<const uint8_t*>(&hdr), sizeof(MacroCellDiskHeader)
    );
    if (ok && cubes_bytes > 0u) {
        ok = ZvdNestedCodecDetail::write_all_fd(
            fd, reinterpret_cast<const uint8_t*>(cell.cubes.data()), static_cast<size_t>(cubes_bytes)
        );
    }
    if (ok && dir_bytes > 0u) {
        ok = ZvdNestedCodecDetail::write_all_fd(
            fd, reinterpret_cast<const uint8_t*>(disk_dir.data()), static_cast<size_t>(dir_bytes)
        );
    }
    if (ok && cell.payload_used > 0u) {
        ok = ZvdNestedCodecDetail::write_all_fd(
            fd, cell.payload_arena.data(), cell.payload_used
        );
    }

#if !defined(_WIN32)
    if (ok && ::fsync(fd) != 0) ok = false;
    ::close(fd);
#else
    ::_close(fd);
#endif

    if (!ok || total_file_bytes == 0ULL) {
#if defined(_WIN32)
        ::_unlink(tmp_path);
#else
        ::unlink(tmp_path);
#endif
        return false;
    }

#if defined(_WIN32)
    ::_unlink(final_path);
    if (::rename(tmp_path, final_path) != 0) {
        ::_unlink(tmp_path);
        return false;
    }
#else
    if (::rename(tmp_path, final_path) != 0) {
        ::unlink(tmp_path);
        return false;
    }
    ZvdNestedCodecDetail::fsync_vault_dir(vault_dir);
#endif

    std::snprintf(out_path, 512u, "%s", final_path);
    return true;
}

inline bool zvd_storage_put_nested_cell(
    const char* vault_dir,
    const uint8_t* data,
    size_t len,
    const char* master_key,
    ZvdCodecTopologyMode mode,
    char out_path[512],
    bool* out_dedup_hit = nullptr
) noexcept {
    alignas(64) static thread_local MacroCellWorkspace ws{};
    if (!zvd_nested_encode_macro_cell(data, len, master_key, mode, ws)) {
        return false;
    }
    return zvd_storage_put_encoded_workspace(vault_dir, ws, out_path, out_dedup_hit);
}

// === END OF SECTION 8 ===
// =====================================================================
// SECTION 9: LOAD NESTED CELL & 14-SLOT PREAD_SLOT
// =====================================================================

struct ZvdNestedSearchHit {
    char path[512];
    uint64_t root_hash64;
    uint64_t raw_payload_bytes;
    uint64_t packed_payload_bytes;
    ZvdCodecTopologyMode mode;
    uint8_t router_sector_id;
    uint8_t router_shell_id;
    int8_t root_gl_invariant;
    double resonance_score;
};

namespace ZvdNestedCodecDetail {

inline bool read_and_verify_full_file_locked(
    int fd,
    uint64_t file_size,
    MacroCellDiskHeader& out_hdr,
    MacroCellWorkspace& out_ws
) noexcept {
    MacroCellDiskHeader hdr{};
    if (!read_and_verify_header(fd, file_size, hdr)) {
        return false;
    }

    const size_t active_cubes = static_cast<size_t>(hdr.active_cube_count);
    const size_t active_micros = static_cast<size_t>(hdr.active_micro_count);
    const size_t packed_bytes = static_cast<size_t>(hdr.packed_payload_bytes);

    if (packed_bytes > out_ws.payload_arena.size()) {
        return false;
    }

    alignas(64) std::array<CubeLevel2Anchor, ZVD_EDGE12_L2_CUBES> disk_cubes{};
    alignas(64) std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> disk_dir{};

    const size_t cubes_bytes = active_cubes * sizeof(CubeLevel2Anchor);
    if (cubes_bytes > 0u) {
        if (!read_exact_at(fd, hdr.cubes_offset, reinterpret_cast<uint8_t*>(disk_cubes.data()), cubes_bytes)) {
            return false;
        }
        if (hdr.cubes_hash64 != zvd_fast_hash64(reinterpret_cast<const uint8_t*>(disk_cubes.data()), cubes_bytes)) {
            return false;
        }
    } else if (hdr.cubes_hash64 != 0ULL) {
        return false;
    }

    const size_t dir_bytes = active_micros * sizeof(MicroTetraDirectoryEntry);
    if (dir_bytes > 0u) {
        if (!read_exact_at(fd, hdr.directory_offset, reinterpret_cast<uint8_t*>(disk_dir.data()), dir_bytes)) {
            return false;
        }
        if (hdr.directory_hash64 != zvd_fast_hash64(reinterpret_cast<const uint8_t*>(disk_dir.data()), dir_bytes)) {
            return false;
        }
    } else if (hdr.directory_hash64 != 0ULL) {
        return false;
    }

    out_ws.reset_metadata();
    const ZvdCodecTopologyMode mode = static_cast<ZvdCodecTopologyMode>(hdr.topology_mode);
    out_ws.mode = mode;
    geometry_dims_for_mode(mode, out_ws.l1_tetras, out_ws.l2_cubes, out_ws.l3_micros, out_ws.slot_bytes);
    out_ws.active_cube_count = active_cubes;
    out_ws.active_micro_count = active_micros;
    out_ws.raw_payload_bytes = static_cast<size_t>(hdr.raw_payload_bytes);
    out_ws.payload_used = packed_bytes;
    out_ws.root_hash64 = hdr.root_hash64;
    out_ws.root_gl_invariant = hdr.root_gl_invariant;
    out_ws.router_sector_id = hdr.router_sector_id;
    out_ws.router_shell_id = hdr.router_shell_id;
    for (size_t p = 0u; p < 5u; ++p) {
        out_ws.router_petal5[p] = zvd_lukasiewicz_clamp(
            static_cast<int8_t>(static_cast<int>(hdr.router_petal5[p]) - 2)
        );
    }
    out_ws.root_monolith = hdr.root_monolith;
    std::memcpy(out_ws.icosa_anchor_120.data(), hdr.icosa_anchor_120, ZVD_ICOSA_ANCHOR_BYTES);

    for (size_t c = 0u; c < active_cubes; ++c) {
        out_ws.cubes[c] = disk_cubes[c];
    }

    const uint64_t payload_base = static_cast<uint64_t>(hdr.payload_base_offset);
    for (size_t m = 0u; m < active_micros; ++m) {
        const MicroTetraDirectoryEntry& d = disk_dir[m];
        if (d.slot_mask == 0u || (d.slot_mask & static_cast<uint16_t>(~ZVD_MICRO_FULL_SLOT_MASK)) != 0u) {
            return false;
        }
        if (d.raw_micro_bytes == 0u || static_cast<size_t>(d.raw_micro_bytes) > ZVD_MAX_MICRO_RAW_BYTES) {
            return false;
        }
        const uint64_t abs_off = static_cast<uint64_t>(d.file_offset);
        const uint64_t body_len = static_cast<uint64_t>(d.stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
        const uint64_t wire_need = static_cast<uint64_t>(ZVD_MICRO_LEN_TABLE_BYTES) + body_len;
        if (abs_off < payload_base || abs_off - payload_base + wire_need > static_cast<uint64_t>(packed_bytes)) {
            return false;
        }
        MicroTetraDirectoryEntry norm = d;
        norm.file_offset = static_cast<uint32_t>(abs_off - payload_base);
        out_ws.directory[m] = norm;
    }

    if (packed_bytes > 0u) {
        if (!read_exact_at(fd, payload_base, out_ws.payload_arena.data(), packed_bytes)) {
            return false;
        }
    }

    out_hdr = hdr;
    return true;
}

inline double compute_radial_search_score(
    const MacroCellDiskHeader& hdr,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv
) noexcept {
    const double base_score = zvd_nested_resonance_score(
        hdr.root_monolith, hdr.root_gl_invariant, query_monolith, query_gl_inv
    );
    const unsigned shell_diff = (static_cast<unsigned>(hdr.router_shell_id) > 0u)
        ? static_cast<unsigned>(hdr.router_shell_id)
        : 0u;
    const double radial_bonus = 1.0 / (1.0 + static_cast<double>(shell_diff) * 0.125);
    return 0.90 * base_score + 0.10 * radial_bonus;
}

inline void register_nested_codec_cartridge_once() noexcept {
    static std::atomic<bool> registered{false};
    bool expected = false;
    if (registered.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        (void)ZvdSphericalDetail::zvd_c120_node_q15(0u);
#endif
        zvd_ensure_luts();
    }
}

} // namespace ZvdNestedCodecDetail

inline bool zvd_storage_load_nested_cell(
    const char* file_path,
    MacroCellWorkspace& out_cell,
    MacroCellDiskHeader* out_header = nullptr
) noexcept {
    if (!file_path || file_path[0] == '\0') return false;

#if defined(_WIN32)
    struct _stat st {};
    if (::_stat(file_path, &st) != 0 || (st.st_mode & _S_IFREG) == 0 || st.st_size < 0) {
        return false;
    }
    const uint64_t fsize = static_cast<uint64_t>(st.st_size);
    const int fd = ::_open(file_path, _O_RDONLY | _O_BINARY);
    if (fd < 0) return false;
#else
    struct stat st {};
    if (::stat(file_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        return false;
    }
    const uint64_t fsize = static_cast<uint64_t>(st.st_size);
    const int fd = ::open(file_path, O_RDONLY);
    if (fd < 0) return false;
#endif

    MacroCellDiskHeader hdr{};
    const bool ok = ZvdNestedCodecDetail::read_and_verify_full_file_locked(fd, fsize, hdr, out_cell);

#if defined(_WIN32)
    ::_close(fd);
#else
    ::close(fd);
#endif

    if (ok && out_header) {
        *out_header = hdr;
    }
    return ok;
}

inline bool zvd_storage_pread_slot(
    const char* file_path,
    uint16_t geo_id,
    uint16_t slot_idx,
    const char* master_key,
    uint8_t* out_slot_buf,
    size_t out_slot_cap,
    size_t* out_slot_len,
    bool* out_asil_d_veto = nullptr,
    bool* out_tag_valid = nullptr
) noexcept {
    if (out_tag_valid) *out_tag_valid = false;
    if (out_asil_d_veto) *out_asil_d_veto = false;
    if (out_slot_len) *out_slot_len = 0u;

    if (!file_path || file_path[0] == '\0' || !out_slot_buf || out_slot_cap == 0u ||
        slot_idx >= ZVD_MICRO_SLOTS_COUNT) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

#if defined(_WIN32)
    struct _stat st {};
    if (::_stat(file_path, &st) != 0 || (st.st_mode & _S_IFREG) == 0 || st.st_size < 0) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
    const uint64_t fsize = static_cast<uint64_t>(st.st_size);
    const int fd = ::_open(file_path, _O_RDONLY | _O_BINARY);
    if (fd < 0) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
#else
    struct stat st {};
    if (::stat(file_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
    const uint64_t fsize = static_cast<uint64_t>(st.st_size);
    const int fd = ::open(file_path, O_RDONLY);
    if (fd < 0) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
#endif

    MacroCellDiskHeader hdr{};
    if (!ZvdNestedCodecDetail::read_and_verify_header(fd, fsize, hdr)) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    if (static_cast<size_t>(geo_id) >= static_cast<size_t>(hdr.active_micro_count)) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const ZvdCodecTopologyMode mode = static_cast<ZvdCodecTopologyMode>(hdr.topology_mode);
    size_t l1 = 0u, l2 = 0u, l3 = 0u, slot_b = 0u;
    ZvdNestedCodecDetail::geometry_dims_for_mode(mode, l1, l2, l3, slot_b);
    (void)l1;
    (void)l3;

    const size_t cube_idx = static_cast<size_t>(geo_id) / ZVD_STELLA8_MICROS_PER_CUBE;
    if (cube_idx >= static_cast<size_t>(hdr.active_cube_count) || cube_idx >= ZVD_EDGE12_L2_CUBES) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    CubeLevel2Anchor cube_anchor{};
    const uint64_t cube_off =
        static_cast<uint64_t>(hdr.cubes_offset) + cube_idx * static_cast<uint64_t>(sizeof(CubeLevel2Anchor));
    if (!ZvdNestedCodecDetail::read_exact_at(fd, cube_off, reinterpret_cast<uint8_t*>(&cube_anchor), sizeof(CubeLevel2Anchor))) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    MicroTetraDirectoryEntry dir_ent{};
    const uint64_t dir_off =
        static_cast<uint64_t>(hdr.directory_offset) + static_cast<uint64_t>(geo_id) * static_cast<uint64_t>(sizeof(MicroTetraDirectoryEntry));
    if (!ZvdNestedCodecDetail::read_exact_at(fd, dir_off, reinterpret_cast<uint8_t*>(&dir_ent), sizeof(MicroTetraDirectoryEntry))) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    if (dir_ent.slot_mask == 0u || (dir_ent.slot_mask & static_cast<uint16_t>(~ZVD_MICRO_FULL_SLOT_MASK)) != 0u) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const size_t body_len = static_cast<size_t>(dir_ent.stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
    const size_t wire_len = ZVD_MICRO_LEN_TABLE_BYTES + body_len;
    if (body_len == 0u || wire_len > ZVD_MICRO_LEN_TABLE_BYTES + ZVD_MAX_MICRO_RAW_BYTES + 2048u) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const uint64_t abs_wire_off = static_cast<uint64_t>(dir_ent.file_offset);
    if (abs_wire_off + static_cast<uint64_t>(wire_len) > fsize) {
#if defined(_WIN32)
        ::_close(fd);
#else
        ::close(fd);
#endif
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    alignas(64) uint8_t wire_buf[ZVD_MICRO_LEN_TABLE_BYTES + ZVD_MAX_MICRO_RAW_BYTES + 2048u]{};
    const bool read_ok = ZvdNestedCodecDetail::read_exact_at(fd, abs_wire_off, wire_buf, wire_len);

#if defined(_WIN32)
    ::_close(fd);
#else
    ::close(fd);
#endif

    if (!read_ok) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    alignas(64) uint8_t out_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES]{};
    uint16_t out_lens[ZVD_MICRO_SLOTS_COUNT]{};
    bool tag_valid = false;

    const bool unpacked = ZvdNestedCodecDetail::unpack_single_micro_tetra(
        master_key,
        mode,
        dir_ent.geo_id,
        dir_ent.vertex_base5_code,
        dir_ent.slot_mask,
        dir_ent.raw_micro_bytes,
        dir_ent.stored_len_and_flags,
        dir_ent.coupled_micro_tag32,
        hdr.icosa_anchor_120,
        cube_anchor,
        wire_buf,
        wire_len,
        out_slices,
        out_lens,
        slot_b,
        &tag_valid
    );

    if (out_tag_valid) *out_tag_valid = tag_valid;
    if (!unpacked || !tag_valid) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const size_t slen = static_cast<size_t>(out_lens[slot_idx]);
    if (slen > out_slot_cap) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    if (slen > 0u) {
        std::memcpy(out_slot_buf, out_slices[slot_idx], slen);
    }
    if (out_slot_len) *out_slot_len = slen;
    return true;
}

// === END OF SECTION 9 ===
// =====================================================================
// SECTION 10: FULL CELL RESTORE, RADIAL SEARCH & CARTRIDGE REGISTRATION
// =====================================================================

inline bool zvd_storage_get_full_cell(
    const char* file_path,
    const char* master_key,
    uint8_t* out_data,
    size_t out_cap,
    size_t* out_len,
    bool* out_bit_perfect = nullptr,
    bool* out_asil_d_veto = nullptr
) noexcept {
    if (out_bit_perfect) *out_bit_perfect = false;
    if (out_asil_d_veto) *out_asil_d_veto = false;
    if (out_len) *out_len = 0u;

    if (!file_path || file_path[0] == '\0' || !out_data || out_cap == 0u || !out_len) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    alignas(64) static thread_local MacroCellWorkspace ws{};
    MacroCellDiskHeader hdr{};
    if (!zvd_storage_load_nested_cell(file_path, ws, &hdr)) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
    (void)hdr;

    bool bp = false;
    const bool dec_ok = zvd_nested_decode_macro_cell(ws, master_key, out_data, out_cap, out_len, &bp);
    if (out_bit_perfect) *out_bit_perfect = bp;
    if (!dec_ok || !bp) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
    return true;
}

inline size_t zvd_storage_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    ZvdNestedSearchHit* out_hits,
    size_t max_hits,
    double min_score = 0.0
) noexcept {
    if (!vault_dir || vault_dir[0] == '\0' || !out_hits || max_hits == 0u) return 0u;

    size_t hit_count = 0u;

#if !defined(_WIN32)
    DIR* dirp = ::opendir(vault_dir);
    if (!dirp) return 0u;

    struct dirent* ent = nullptr;
    while ((ent = ::readdir(dirp)) != nullptr) {
        const char* name = ent->d_name;
        if (!name || name[0] == '.') continue;
        const size_t nlen = std::strlen(name);
        if (nlen < 6u || std::strcmp(name + nlen - 5u, ".zvd3") != 0) continue;

        char full_path[512]{};
        const int written = std::snprintf(full_path, sizeof(full_path), "%s/%s", vault_dir, name);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(full_path)) continue;

        struct stat st {};
        if (::stat(full_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) continue;

        const int fd = ::open(full_path, O_RDONLY);
        if (fd < 0) continue;

        MacroCellDiskHeader hdr{};
        const bool h_ok = ZvdNestedCodecDetail::read_and_verify_header(fd, static_cast<uint64_t>(st.st_size), hdr);
        ::close(fd);
        if (!h_ok) continue;

        const double score = ZvdNestedCodecDetail::compute_radial_search_score(hdr, query_monolith, query_gl_inv);
        if (score < min_score) continue;

        ZvdNestedSearchHit cand{};
        std::snprintf(cand.path, sizeof(cand.path), "%s", full_path);
        cand.root_hash64 = hdr.root_hash64;
        cand.raw_payload_bytes = hdr.raw_payload_bytes;
        cand.packed_payload_bytes = hdr.packed_payload_bytes;
        cand.mode = static_cast<ZvdCodecTopologyMode>(hdr.topology_mode);
        cand.router_sector_id = hdr.router_sector_id;
        cand.router_shell_id = hdr.router_shell_id;
        cand.root_gl_invariant = hdr.root_gl_invariant;
        cand.resonance_score = score;

        if (hit_count < max_hits) {
            out_hits[hit_count++] = cand;
        } else {
            size_t worst_idx = 0u;
            for (size_t i = 1u; i < max_hits; ++i) {
                if (out_hits[i].resonance_score < out_hits[worst_idx].resonance_score) {
                    worst_idx = i;
                }
            }
            if (cand.resonance_score > out_hits[worst_idx].resonance_score) {
                out_hits[worst_idx] = cand;
            }
        }
    }

    ::closedir(dirp);
#else
    char pattern[520]{};
    std::snprintf(pattern, sizeof(pattern), "%s/*.zvd3", vault_dir);
    WIN32_FIND_DATAA ffd {};
    HANDLE hFind = ::FindFirstFileA(pattern, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) return 0u;

    do {
        if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        const char* name = ffd.cFileName;
        if (!name || name[0] == '.') continue;

        char full_path[512]{};
        const int written = std::snprintf(full_path, sizeof(full_path), "%s\\%s", vault_dir, name);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(full_path)) continue;

        struct _stat st {};
        if (::_stat(full_path, &st) != 0 || (st.st_mode & _S_IFREG) == 0 || st.st_size < 0) continue;

        const int fd = ::_open(full_path, _O_RDONLY | _O_BINARY);
        if (fd < 0) continue;

        MacroCellDiskHeader hdr{};
        const bool h_ok = ZvdNestedCodecDetail::read_and_verify_header(fd, static_cast<uint64_t>(st.st_size), hdr);
        ::_close(fd);
        if (!h_ok) continue;

        const double score = ZvdNestedCodecDetail::compute_radial_search_score(hdr, query_monolith, query_gl_inv);
        if (score < min_score) continue;

        ZvdNestedSearchHit cand{};
        std::snprintf(cand.path, sizeof(cand.path), "%s", full_path);
        cand.root_hash64 = hdr.root_hash64;
        cand.raw_payload_bytes = hdr.raw_payload_bytes;
        cand.packed_payload_bytes = hdr.packed_payload_bytes;
        cand.mode = static_cast<ZvdCodecTopologyMode>(hdr.topology_mode);
        cand.router_sector_id = hdr.router_sector_id;
        cand.router_shell_id = hdr.router_shell_id;
        cand.root_gl_invariant = hdr.root_gl_invariant;
        cand.resonance_score = score;

        if (hit_count < max_hits) {
            out_hits[hit_count++] = cand;
        } else {
            size_t worst_idx = 0u;
            for (size_t i = 1u; i < max_hits; ++i) {
                if (out_hits[i].resonance_score < out_hits[worst_idx].resonance_score) {
                    worst_idx = i;
                }
            }
            if (cand.resonance_score > out_hits[worst_idx].resonance_score) {
                out_hits[worst_idx] = cand;
            }
        }
    } while (::FindNextFileA(hFind, &ffd) != 0);

    ::FindClose(hFind);
#endif

    for (size_t i = 0u; i < hit_count; ++i) {
        size_t best_idx = i;
        for (size_t j = i + 1u; j < hit_count; ++j) {
            if (out_hits[j].resonance_score > out_hits[best_idx].resonance_score) {
                best_idx = j;
            }
        }
        if (best_idx != i) {
            const ZvdNestedSearchHit tmp = out_hits[i];
            out_hits[i] = out_hits[best_idx];
            out_hits[best_idx] = tmp;
        }
    }

    return hit_count;
}

inline bool zvd_storage_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    char out_best_path[512],
    double* out_best_score,
    MacroCellDiskHeader* out_best_header = nullptr
) noexcept {
    if (out_best_score) *out_best_score = 0.0;
    if (!out_best_path) return false;
    out_best_path[0] = '\0';

    ZvdNestedSearchHit best_hit{};
    const size_t n = zvd_storage_search_by_vector(
        vault_dir, query_monolith, query_gl_inv, &best_hit, 1u, 0.0
    );
    if (n == 0u) return false;

    std::snprintf(out_best_path, 512u, "%s", best_hit.path);
    if (out_best_score) *out_best_score = best_hit.resonance_score;

    if (out_best_header) {
#if defined(_WIN32)
        struct _stat st {};
        if (::_stat(best_hit.path, &st) == 0 && (st.st_mode & _S_IFREG) != 0 && st.st_size >= 0) {
            const int fd = ::_open(best_hit.path, _O_RDONLY | _O_BINARY);
            if (fd >= 0) {
                (void)ZvdNestedCodecDetail::read_and_verify_header(fd, static_cast<uint64_t>(st.st_size), *out_best_header);
                ::_close(fd);
            }
        }
#else
        struct stat st {};
        if (::stat(best_hit.path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0) {
            const int fd = ::open(best_hit.path, O_RDONLY);
            if (fd >= 0) {
                (void)ZvdNestedCodecDetail::read_and_verify_header(fd, static_cast<uint64_t>(st.st_size), *out_best_header);
                ::close(fd);
            }
        }
#endif
    }

    return true;
}

inline void zvd_register_nested_codec_cartridge() noexcept {
    ZvdNestedCodecDetail::register_nested_codec_cartridge_once();
}

#ifdef ZVD_REGISTER_CARTRIDGE_CTX
inline int zvd_nested_storage_codec_evaluate_ctx(ZvdPipelineContext& ctx) noexcept {
    ZvdNestedCodecDetail::register_nested_codec_cartridge_once();
    if (!ctx.prompt.empty() && ctx.prompt.starts_with("ZVD_NESTED_MODE_EDGE12")) {
        zvd_set_codec_mode(ZvdCodecTopologyMode::EDGE12_TETRA);
        return 1;
    }
    if (!ctx.prompt.empty() && ctx.prompt.starts_with("ZVD_NESTED_MODE_STELLA8")) {
        zvd_set_codec_mode(ZvdCodecTopologyMode::STELLA_8_VERT);
        return 1;
    }
    if (!ctx.prompt.empty() && ctx.prompt.starts_with("ZVD_NESTED_MODE_FLAT")) {
        zvd_set_codec_mode(ZvdCodecTopologyMode::FLAT_ZVDO);
        return 1;
    }
    return 0;
}

inline bool zvd_nested_storage_codec_verify(std::string_view prompt, std::string_view response) noexcept {
    (void)prompt;
    (void)response;
    return true;
}

ZVD_REGISTER_CARTRIDGE_CTX(
    "13.12_zvd_nested_storage_codec_v32",
    ZvdModuleRole::TELEMETRY,
    zvd_nested_storage_codec_evaluate_ctx,
    zvd_nested_storage_codec_verify
);
#endif

// === END OF SECTION 10 / END OF FILE ===
