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
#if defined(__AVX2__)
#include <immintrin.h>
#endif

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
// SECTION 3.1: PACKED DISK STRUCTURES (.ZVD3) & BALL B^3 GEOMETRY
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

namespace ZvdNestedCodecDetail {

struct BallCubeCoord {
    uint8_t hemisphere;
    uint8_t radial_shell;
    uint8_t local_cube;
    uint8_t zone_idx;
};

constexpr BallCubeCoord ball_coord_from_cube(size_t cube_idx) noexcept {
    const size_t z = ((cube_idx >> 2u) * 21846u) >> 16u;
    const uint8_t h = (z >= 3u) ? 1u : 0u;
    const uint8_t r_shell = static_cast<uint8_t>(
        z - ((static_cast<size_t>(h) << 1u) + static_cast<size_t>(h))
    );
    const uint8_t c_loc = static_cast<uint8_t>(
        cube_idx - ((z << 3u) + (z << 2u))
    );
    return BallCubeCoord{
        h,
        r_shell,
        c_loc,
        static_cast<uint8_t>(z)
    };
}

constexpr size_t ball_cubes_from_micros(size_t micro_count) noexcept {
    return (micro_count == 0u)
        ? 0u
        : ((((micro_count + 11u) >> 2u) * 21846u) >> 16u);
}

constexpr uint8_t ball_active_shells_from_cubes(size_t cube_count) noexcept {
    if (cube_count == 0u) return 0u;
    if (cube_count <= 24u) return 1u;
    if (cube_count <= 48u) return 2u;
    return 3u;
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 3.1 ===
// =====================================================================
// SECTION 3.2: MACRO-CELL WORKSPACE, TARGETED RESET & DECLARATIONS
// =====================================================================

struct alignas(64) MacroCellWorkspace {
    ZvdCodecTopologyMode mode{ZvdCodecTopologyMode::STELLA_8_VERT};
    size_t l1_tetras{0};
    size_t l2_cubes{0};
    size_t l3_micros{0};
    size_t slot_bytes{0};
    size_t active_cube_count{0};
    size_t active_micro_count{0};
    uint8_t ball_active_shells{0};
    bool metadata_primed{false};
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
        if (!metadata_primed) {
            cubes.fill(CubeLevel2Anchor{});
            directory.fill(MicroTetraDirectoryEntry{});
            metadata_primed = true;
        } else {
            const size_t safe_micros = (active_micro_count > ZVD_EDGE12_L3_MICROS)
                ? ZVD_EDGE12_L3_MICROS
                : active_micro_count;
            const size_t micros_cubes = ZvdNestedCodecDetail::ball_cubes_from_micros(safe_micros);
            const size_t raw_cubes = (active_cube_count > micros_cubes)
                ? active_cube_count
                : micros_cubes;
            const size_t safe_cubes = (raw_cubes > ZVD_EDGE12_L2_CUBES)
                ? ZVD_EDGE12_L2_CUBES
                : raw_cubes;

            const size_t clear_cubes = (safe_cubes <= cubes.size()) ? safe_cubes : cubes.size();
            for (size_t i = 0u; i < clear_cubes; ++i) {
                cubes[i] = CubeLevel2Anchor{};
            }
            const size_t clear_micros = (safe_micros <= directory.size()) ? safe_micros : directory.size();
            for (size_t i = 0u; i < clear_micros; ++i) {
                directory[i] = MicroTetraDirectoryEntry{};
            }
        }

        const size_t clear_arena = (payload_used <= payload_arena.size()) ? payload_used : payload_arena.size();
        if (clear_arena > 0u) {
            std::memset(payload_arena.data(), 0, clear_arena);
        }

        mode = ZvdCodecTopologyMode::STELLA_8_VERT;
        l1_tetras = 0;
        l2_cubes = 0;
        l3_micros = 0;
        slot_bytes = 0;
        active_cube_count = 0;
        active_micro_count = 0;
        ball_active_shells = 0;
        raw_payload_bytes = 0;
        payload_used = 0;
        root_hash64 = 0;
        root_gl_invariant = 0;
        router_sector_id = 0;
        router_shell_id = 0;
        router_petal5.fill(0);
        std::memset(&root_monolith, 0, sizeof(root_monolith));
        icosa_anchor_120.fill(0);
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

// === END OF SECTION 3.2 ===
// =====================================================================
// SECTION 4.1.1: GEOMETRY DIMS & BALL-CUBE BASE-5 VERTEX CODEC
// =====================================================================

namespace ZvdNestedCodecDetail {

static constexpr uint8_t ZVD_CODEC_FACT_2 = 2u;     // 2! = 2
static constexpr uint8_t ZVD_CODEC_FACT_3 = 6u;     // 3! = 6
static constexpr uint8_t ZVD_CODEC_FACT_4 = 24u;    // 4! = 24
static constexpr uint8_t ZVD_CODEC_FACT_5 = 120u;   // 5! = 120
static constexpr uint8_t ZVD_CODEC_S5_BASE = 150u;  // 5! + 30 = 150 (S5 + Z5*Z6 cycle)

static constexpr uint8_t TETRA_EDGE_PAIRS[6][2] = {
    {0u, 1u}, {0u, 2u}, {0u, 3u}, {1u, 2u}, {1u, 3u}, {2u, 3u}
};

inline void geometry_dims_for_mode(
    ZvdCodecTopologyMode mode,
    size_t& out_l1,
    size_t& out_l2,
    size_t& out_l3,
    size_t& out_slot_bytes
) noexcept {
    switch (mode) {
        case ZvdCodecTopologyMode::FLAT_ZVDO:
            out_l1 = 1u;
            out_l2 = 1u;
            out_l3 = ZVD_EDGE12_L3_MICROS;
            out_slot_bytes = ZVD_EDGE12_SLOT_BYTES;
            break;
        case ZvdCodecTopologyMode::STELLA_8_VERT:
            out_l1 = ZVD_STELLA8_L1_TETRAS;
            out_l2 = ZVD_STELLA8_L2_CUBES;
            out_l3 = ZVD_STELLA8_L3_MICROS;
            out_slot_bytes = ZVD_STELLA8_SLOT_BYTES;
            break;
        case ZvdCodecTopologyMode::EDGE12_TETRA:
        default:
            out_l1 = ZVD_EDGE12_L1_TETRAS;
            out_l2 = ZVD_EDGE12_L2_CUBES;
            out_l3 = ZVD_EDGE12_L3_MICROS;
            out_slot_bytes = ZVD_EDGE12_SLOT_BYTES;
            break;
    }
}

inline uint16_t pack_vertices_base5(int8_t v0, int8_t v1, int8_t v2, int8_t v3) noexcept {
    const uint16_t d0 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v0) + 2);
    const uint16_t d1 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v1) + 2);
    const uint16_t d2 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v2) + 2);
    const uint16_t d3 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v3) + 2);
    return static_cast<uint16_t>(d0 + 5u * (d1 + 5u * (d2 + 5u * d3)));
}

inline void unpack_vertices_base5(uint16_t code, int8_t out_v[4]) noexcept {
    const uint32_t q0 = (code >= 625u)
        ? static_cast<uint32_t>(code - 625u)
        : static_cast<uint32_t>(code);
    const uint32_t q1 = (q0 * 205u) >> 10u;
    out_v[0] = static_cast<int8_t>(static_cast<int>(q0 - ((q1 << 2u) + q1)) - 2);

    const uint32_t q2 = (q1 * 205u) >> 10u;
    out_v[1] = static_cast<int8_t>(static_cast<int>(q1 - ((q2 << 2u) + q2)) - 2);

    const uint32_t q3 = (q2 * 205u) >> 10u;
    out_v[2] = static_cast<int8_t>(static_cast<int>(q2 - ((q3 << 2u) + q3)) - 2);

    const uint32_t q4 = (q3 * 205u) >> 10u;
    out_v[3] = static_cast<int8_t>(static_cast<int>(q3 - ((q4 << 2u) + q4)) - 2);
}

inline void derive_4_vertices_ball_cube_p5(
    const ZVD_Monolith334& monolith,
    const CubeLevel2Anchor& cube_anchor,
    uint16_t geo_id,
    int8_t out_vp[4]
) noexcept {
    if (!out_vp) return;

    const size_t gid = static_cast<size_t>(geo_id);
    const size_t c_idx = ((gid >> 2u) * 21846u) >> 16u;
    const size_t m_loc = gid - ((c_idx << 3u) + (c_idx << 2u));
    const BallCubeCoord ball = ball_coord_from_cube(c_idx);

    const size_t cv_idx = m_loc & 7u;
    const size_t cf_idx = 8u + (m_loc & 3u) + (m_loc >> 3u);
    const uint8_t ca_v = cube_anchor.data[cv_idx];
    const uint8_t ca_f = cube_anchor.data[cf_idx];

    const size_t m_idx = (
        (gid * 7u) +
        (static_cast<size_t>(ball.zone_idx) * 19u) +
        (static_cast<size_t>(ca_v) >> 1u)
    ) & 127u;
    const uint8_t mf = monolith.face_packed[m_idx];
    const uint8_t mv = monolith.vertex_packed[m_idx];

    const uint64_t sig_ball =
        (static_cast<uint64_t>(ball.hemisphere) << 40u) |
        (static_cast<uint64_t>(ball.radial_shell) << 32u) |
        (static_cast<uint64_t>(ball.local_cube) << 24u) |
        (static_cast<uint64_t>(m_loc) << 16u) |
        (static_cast<uint64_t>(ca_v) << 8u) |
        static_cast<uint64_t>(ca_f);

    const uint64_t sig_mono =
        (static_cast<uint64_t>(mf) << 8u) |
        static_cast<uint64_t>(mv) |
        (static_cast<uint64_t>(gid) << 16u);

    const uint64_t lgz =
        (3ULL * sig_ball) +
        (4ULL * sig_mono) +
        (5ULL * (sig_ball ^ sig_mono)) +
        150ULL;

    uint32_t acc = static_cast<uint32_t>((lgz ^ (lgz >> 19u) ^ (lgz >> 37u)) & 0xFFFFu);
    for (size_t k = 0u; k < 4u; ++k) {
        const uint32_t q = (acc * 205u) >> 10u;
        const uint32_t d = acc - ((q << 2u) + q);
        out_vp[k] = zvd_lukasiewicz_clamp(static_cast<int>(d) - 2);
        acc = q + static_cast<uint32_t>((lgz >> ((k + 1u) * 8u)) & 0xFFu);
    }
}

inline int8_t derive_vertex_p5_from_monolith(
    const ZVD_Monolith334& monolith,
    uint16_t geo_id,
    uint16_t vertex_slot
) noexcept {
    const size_t gid = static_cast<size_t>(geo_id);
    const size_t vslot = static_cast<size_t>(vertex_slot);
    const size_t idx = ((gid * 7u) + (vslot * 19u)) & 127u;
    uint8_t code = ((vertex_slot & 1u) == 0u)
        ? monolith.vertex_packed[idx]
        : monolith.face_packed[idx];
    if (code >= 125u) code = static_cast<uint8_t>(code - 125u);

    int8_t tri[3]{0, 0, 0};
    ::zvd_unpack_base5_triplet(code, tri);

    const size_t x = gid + vslot;
    const size_t q3 = (x * 21846u) >> 16u;
    const size_t lane = x - ((q3 << 1u) + q3);
    return zvd_lukasiewicz_clamp(tri[lane]);
}

// === END OF SECTION 4.1.1 ===
// =====================================================================
// SECTION 4.1.2: ADAPTIVE LGZ345 WIRE SIZING & ENCODER (ZERO-DIV)
// =====================================================================

constexpr void divmod3_u32(uint32_t x, uint32_t& q3, uint32_t& rem3) noexcept {
    q3 = (x * 43691u) >> 17u;
    rem3 = x - ((q3 << 1u) + q3);
}

constexpr void divmod5_u32(uint32_t x, uint32_t& q5, uint32_t& rem5) noexcept {
    q5 = (x * 52429u) >> 18u;
    rem5 = x - ((q5 << 2u) + q5);
}

inline size_t calc_lgz_wire_size(uint8_t base_id, size_t raw_len) noexcept {
    if (raw_len == 0u || raw_len > 65535u) return 0u;
    const uint32_t len32 = static_cast<uint32_t>(raw_len);
    switch (base_id) {
        case 2u: {
            const size_t blocks = raw_len >> 3u;
            const size_t rem = raw_len & 7u;
            return 4u + 2u + blocks + rem;
        }
        case 3u: {
            uint32_t q5 = 0u, rem5 = 0u;
            divmod5_u32(len32, q5, rem5);
            return 4u + static_cast<size_t>(q5) + static_cast<size_t>(rem5);
        }
        case 4u: {
            const size_t blocks = raw_len >> 2u;
            const size_t rem = raw_len & 3u;
            return 4u + blocks + rem;
        }
        case 5u: {
            uint32_t q3 = 0u, rem3 = 0u;
            divmod3_u32(len32, q3, rem3);
            return 4u + static_cast<size_t>(q3) + static_cast<size_t>(rem3);
        }
        default:
            return 0u;
    }
}

inline bool lgz345_encode_adaptive(
    const uint8_t* src,
    size_t src_len,
    uint8_t* dst,
    size_t dst_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (!src || !dst || src_len < 8u || src_len > 65535u || dst_cap < 8u) return false;

    bool ok2 = true;
    bool ok3 = true;
    bool ok4 = true;
    bool ok5 = true;

    bool seen_v0 = false;
    bool seen_v1 = false;
    uint8_t v0 = 0u;
    uint8_t v1 = 0u;

    for (size_t i = 0u; i < src_len; ++i) {
        const uint8_t u = src[i];
        const int s = static_cast<int>(static_cast<int8_t>(u));

        if (ok2) {
            if (!seen_v0) {
                v0 = u;
                seen_v0 = true;
            } else if (u != v0) {
                if (!seen_v1) {
                    v1 = u;
                    seen_v1 = true;
                } else if (u != v1) {
                    ok2 = false;
                }
            }
        }

        if (ok3) {
            const unsigned d3 = static_cast<unsigned>(s + 1);
            if (d3 > 2u) ok3 = false;
        }

        if (ok4) {
            const unsigned d4 = static_cast<unsigned>(s + 1);
            if (d4 > 3u) ok4 = false;
        }

        if (ok5) {
            const unsigned d5 = static_cast<unsigned>(s + 2);
            if (d5 > 4u) ok5 = false;
        }

        if (!ok2 && !ok3 && !ok4 && !ok5) break;
    }

    uint8_t best_base = 0u;
    size_t best_wire = src_len;

    if (ok2) {
        const size_t w2 = calc_lgz_wire_size(2u, src_len);
        if (w2 > 0u && w2 < best_wire) {
            best_base = 2u;
            best_wire = w2;
        }
    }
    if (ok3) {
        const size_t w3 = calc_lgz_wire_size(3u, src_len);
        if (w3 > 0u && w3 < best_wire) {
            best_base = 3u;
            best_wire = w3;
        }
    }
    if (ok4) {
        const size_t w4 = calc_lgz_wire_size(4u, src_len);
        if (w4 > 0u && w4 < best_wire) {
            best_base = 4u;
            best_wire = w4;
        }
    }
    if (ok5) {
        const size_t w5 = calc_lgz_wire_size(5u, src_len);
        if (w5 > 0u && w5 < best_wire) {
            best_base = 5u;
            best_wire = w5;
        }
    }

    if (best_base == 0u || best_wire >= src_len || best_wire > dst_cap) {
        return false;
    }

    const uint32_t len32 = static_cast<uint32_t>(src_len);
    uint32_t q5 = 0u, rem5 = 0u;
    uint32_t q3 = 0u, rem3 = 0u;
    divmod5_u32(len32, q5, rem5);
    divmod3_u32(len32, q3, rem3);

    size_t rem = 0u;
    if (best_base == 2u) rem = src_len & 7u;
    else if (best_base == 3u) rem = static_cast<size_t>(rem5);
    else if (best_base == 4u) rem = src_len & 3u;
    else rem = static_cast<size_t>(rem3);

    dst[0] = 0x4Cu; // 'L'
    dst[1] = 0x47u; // 'G'
    dst[2] = 0x5Au; // 'Z'
    dst[3] = static_cast<uint8_t>((best_base & 0x0Fu) | (static_cast<uint8_t>(rem) << 4u));

    size_t pos = 4u;

    if (best_base == 2u) {
        const uint8_t b0 = v0;
        const uint8_t b1 = seen_v1 ? v1 : v0;
        dst[pos++] = b0;
        dst[pos++] = b1;

        const size_t blocks = src_len >> 3u;
        size_t idx = 0u;
        for (size_t blk = 0u; blk < blocks; ++blk) {
            uint8_t mask = 0u;
            for (unsigned bit = 0u; bit < 8u; ++bit) {
                if (src[idx + bit] == b1) {
                    mask = static_cast<uint8_t>(mask | static_cast<uint8_t>(1u << bit));
                }
            }
            dst[pos++] = mask;
            idx += 8u;
        }
        if (rem > 0u) {
            std::memcpy(dst + pos, src + idx, rem);
            pos += rem;
        }
    } else if (best_base == 3u) {
        const size_t blocks = static_cast<size_t>(q5);
        size_t idx = 0u;
        for (size_t blk = 0u; blk < blocks; ++blk) {
            const unsigned t0 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 0u])) + 1);
            const unsigned t1 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 1u])) + 1);
            const unsigned t2 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 2u])) + 1);
            const unsigned t3 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 3u])) + 1);
            const unsigned t4 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 4u])) + 1);
            const unsigned code = t0 + 3u * (t1 + 3u * (t2 + 3u * (t3 + 3u * t4)));
            dst[pos++] = static_cast<uint8_t>(code);
            idx += 5u;
        }
        if (rem > 0u) {
            std::memcpy(dst + pos, src + idx, rem);
            pos += rem;
        }
    } else if (best_base == 4u) {
        const size_t blocks = src_len >> 2u;
        size_t idx = 0u;
        for (size_t blk = 0u; blk < blocks; ++blk) {
            const unsigned d0 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 0u])) + 1) & 3u;
            const unsigned d1 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 1u])) + 1) & 3u;
            const unsigned d2 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 2u])) + 1) & 3u;
            const unsigned d3 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 3u])) + 1) & 3u;
            const unsigned code = d0 | (d1 << 2u) | (d2 << 4u) | (d3 << 6u);
            dst[pos++] = static_cast<uint8_t>(code);
            idx += 4u;
        }
        if (rem > 0u) {
            std::memcpy(dst + pos, src + idx, rem);
            pos += rem;
        }
    } else {
        const size_t blocks = static_cast<size_t>(q3);
        size_t idx = 0u;
        for (size_t blk = 0u; blk < blocks; ++blk) {
            const unsigned u0 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 0u])) + 2);
            const unsigned u1 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 1u])) + 2);
            const unsigned u2 = static_cast<unsigned>(static_cast<int>(static_cast<int8_t>(src[idx + 2u])) + 2);
            const unsigned code = u0 + 5u * (u1 + 5u * u2);
            dst[pos++] = static_cast<uint8_t>(code);
            idx += 3u;
        }
        if (rem > 0u) {
            std::memcpy(dst + pos, src + idx, rem);
            pos += rem;
        }
    }

    out_len = pos;
    return (pos == best_wire) && (pos < src_len);
}

// === END OF SECTION 4.1.2 ===
// =====================================================================
// SECTION 4.2: LGZ345 DECODE & HUYGENS DOUBLE-ICOSA TRANSFORM
// =====================================================================

inline bool lgz345_decode_stream(
    const uint8_t* src,
    size_t src_len,
    uint8_t* dst,
    size_t dst_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (!src || !dst || src_len < 5u || dst_cap == 0u) return false;
    if (src[0] != 0x4Cu || src[1] != 0x47u || src[2] != 0x5Au) return false;

    const uint8_t hdr_byte = src[3];
    const uint8_t base_id = static_cast<uint8_t>(hdr_byte & 0x0Fu);
    const size_t rem = static_cast<size_t>((hdr_byte >> 4u) & 0x0Fu);

    size_t in_pos = 4u;
    size_t out_pos = 0u;

    if (base_id == 2u) {
        if (rem >= 8u || in_pos + 2u + rem > src_len) return false;
        const uint8_t b0 = src[in_pos++];
        const uint8_t b1 = src[in_pos++];
        const size_t body_bytes = src_len - in_pos;
        if (body_bytes < rem) return false;
        const size_t blocks = body_bytes - rem;
        const size_t raw_len = (blocks << 3u) + rem;
        if (raw_len == 0u || raw_len > dst_cap) return false;

        for (size_t blk = 0u; blk < blocks; ++blk) {
            const uint8_t mask = src[in_pos++];
            for (unsigned bit = 0u; bit < 8u; ++bit) {
                dst[out_pos++] = ((mask & static_cast<uint8_t>(1u << bit)) != 0u) ? b1 : b0;
            }
        }
        if (rem > 0u) {
            std::memcpy(dst + out_pos, src + in_pos, rem);
            out_pos += rem;
            in_pos += rem;
        }
    } else if (base_id == 3u) {
        if (rem >= 5u) return false;
        const size_t body_bytes = src_len - in_pos;
        if (body_bytes < rem) return false;
        const size_t blocks = body_bytes - rem;
        const size_t raw_len = blocks * 5u + rem;
        if (raw_len == 0u || raw_len > dst_cap) return false;

        for (size_t blk = 0u; blk < blocks; ++blk) {
            const unsigned code = static_cast<unsigned>(src[in_pos++]);
            if (code >= 243u) return false;

            const unsigned q1 = (code * 171u) >> 9u;
            const unsigned t0 = code - ((q1 << 1u) + q1);

            const unsigned q2 = (q1 * 171u) >> 9u;
            const unsigned t1 = q1 - ((q2 << 1u) + q2);

            const unsigned q3 = (q2 * 171u) >> 9u;
            const unsigned t2 = q2 - ((q3 << 1u) + q3);

            const unsigned q4 = (q3 * 171u) >> 9u;
            const unsigned t3 = q3 - ((q4 << 1u) + q4);

            const unsigned q5 = (q4 * 171u) >> 9u;
            const unsigned t4 = q4 - ((q5 << 1u) + q5);

            dst[out_pos + 0u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(t0) - 1));
            dst[out_pos + 1u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(t1) - 1));
            dst[out_pos + 2u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(t2) - 1));
            dst[out_pos + 3u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(t3) - 1));
            dst[out_pos + 4u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(t4) - 1));
            out_pos += 5u;
        }
        if (rem > 0u) {
            std::memcpy(dst + out_pos, src + in_pos, rem);
            out_pos += rem;
            in_pos += rem;
        }
    } else if (base_id == 4u) {
        if (rem >= 4u) return false;
        const size_t body_bytes = src_len - in_pos;
        if (body_bytes < rem) return false;
        const size_t blocks = body_bytes - rem;
        const size_t raw_len = (blocks << 2u) + rem;
        if (raw_len == 0u || raw_len > dst_cap) return false;

        for (size_t blk = 0u; blk < blocks; ++blk) {
            const uint8_t code = src[in_pos++];
            dst[out_pos + 0u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(code & 3u) - 1));
            dst[out_pos + 1u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>((code >> 2u) & 3u) - 1));
            dst[out_pos + 2u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>((code >> 4u) & 3u) - 1));
            dst[out_pos + 3u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>((code >> 6u) & 3u) - 1));
            out_pos += 4u;
        }
        if (rem > 0u) {
            std::memcpy(dst + out_pos, src + in_pos, rem);
            out_pos += rem;
            in_pos += rem;
        }
    } else if (base_id == 5u) {
        if (rem >= 3u) return false;
        const size_t body_bytes = src_len - in_pos;
        if (body_bytes < rem) return false;
        const size_t blocks = body_bytes - rem;
        const size_t raw_len = blocks * 3u + rem;
        if (raw_len == 0u || raw_len > dst_cap) return false;

        for (size_t blk = 0u; blk < blocks; ++blk) {
            const unsigned code = static_cast<unsigned>(src[in_pos++]);
            if (code >= 125u) return false;

            const unsigned q1 = (code * 205u) >> 10u;
            const unsigned u0 = code - ((q1 << 2u) + q1);

            const unsigned q2 = (q1 * 205u) >> 10u;
            const unsigned u1 = q1 - ((q2 << 2u) + q2);

            const unsigned q3 = (q2 * 205u) >> 10u;
            const unsigned u2 = q2 - ((q3 << 2u) + q3);

            dst[out_pos + 0u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(u0) - 2));
            dst[out_pos + 1u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(u1) - 2));
            dst[out_pos + 2u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(u2) - 2));
            out_pos += 3u;
        }
        if (rem > 0u) {
            std::memcpy(dst + out_pos, src + in_pos, rem);
            out_pos += rem;
            in_pos += rem;
        }
    } else {
        return false;
    }

    if (in_pos != src_len) return false;
    out_len = out_pos;
    return true;
}

inline void pyth_345_transform_buffer(
    uint8_t* buf,
    size_t len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    const CubeLevel2Anchor& cube_anchor,
    bool forward
) noexcept {
    static_assert(ZVD_ICOSA_ANCHOR_BYTES == 120u, "ZVD_ICOSA_ANCHOR_BYTES must be 120");
    static_assert(ZVD_CUBE_ANCHOR_BYTES == 14u, "ZVD_CUBE_ANCHOR_BYTES must be 14");
    static_assert(
        ZVD_CODEC_FACT_2 == 2 && ZVD_CODEC_FACT_3 == 6 && ZVD_CODEC_FACT_4 == 24 &&
        ZVD_CODEC_FACT_5 == 120 && ZVD_CODEC_S5_BASE == 150,
        "Factorial constants mismatch"
    );

    (void)forward; // Self-inverse involutory XOR stream
    if (!buf || len == 0u || !icosa_120) return;

    uint64_t anchor_lo = 0ULL;
    uint64_t anchor_hi = 0ULL;
    std::memcpy(&anchor_lo, cube_anchor.data, 8u);
    std::memcpy(&anchor_hi, cube_anchor.data + 6u, 8u);

    uint64_t h_code =
        (static_cast<uint64_t>(ZVD_CODEC_FACT_2) << 0u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_3) << 8u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_4) << 16u) ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_5) << 24u) ^
        (static_cast<uint64_t>(ZVD_CODEC_S5_BASE) << 32u) ^
        anchor_lo ^
        0x9E3779B97F4A7C15ULL;

    uint64_t h_data =
        (static_cast<uint64_t>(ZVD_CODEC_S5_BASE) << 0u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_5) << 8u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_4) << 16u) ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_3) << 24u) ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_2) << 32u) ^
        ((anchor_hi << 13u) | (anchor_hi >> 51u)) ^
        static_cast<uint64_t>(len) ^
        0xBF58476D1CE4E5B9ULL;

    size_t rev_idx = 119u;
    for (size_t j = 0u; j < 15u; ++j) {
        uint64_t w = 0ULL;
        std::memcpy(&w, icosa_120 + (j * 8u), 8u);
        h_code = (h_code * static_cast<uint64_t>(ZVD_CODEC_S5_BASE)) +
                 w + static_cast<uint64_t>(ZVD_CODEC_FACT_5);
        h_code ^= (h_code >> 29u);

        const uint64_t w_rev = icosa_120[rev_idx];
        h_data = (h_data * static_cast<uint64_t>(ZVD_CODEC_S5_BASE)) +
                 (w ^ (w_rev * static_cast<uint64_t>(ZVD_CODEC_FACT_3))) +
                 static_cast<uint64_t>(ZVD_CODEC_FACT_4);
        h_data ^= (h_data >> 23u);

        if (rev_idx < 8u) {
            rev_idx += 120u;
        }
        rev_idx -= 8u;
    }

    static constexpr uint32_t kPyth345[3] = {3u, 4u, 5u};
    size_t idx = 0u;
    size_t pos_code = 0u;
    size_t pos_data = 0u;
    size_t ca0_idx = 0u;
    size_t pyth_idx = 0u;
    size_t f4_mod = 0u;
    size_t f5_mod = 0u;
    size_t f2_mod = 0u;

    auto next_mask64 = [&]() noexcept -> uint64_t {
        size_t chord_idx = pos_data + 30u;
        if (chord_idx >= 120u) chord_idx -= 120u;

        size_t ca1_idx = ca0_idx + 1u;
        if (ca1_idx >= 14u) ca1_idx -= 14u;

        const uint8_t c0 = icosa_120[pos_code];
        const uint8_t d0 = icosa_120[pos_data];
        const uint8_t d_chord = icosa_120[chord_idx];
        const uint8_t ca0 = cube_anchor.data[ca0_idx];
        const uint8_t ca1 = cube_anchor.data[ca1_idx];

        const uint32_t rot_c = ((kPyth345[pyth_idx] * static_cast<uint32_t>(ZVD_CODEC_FACT_3)) +
                                static_cast<uint32_t>(c0 & 0x1Fu)) & 63u;
        size_t next_pyth = pyth_idx + 1u;
        if (next_pyth >= 3u) next_pyth -= 3u;
        const uint32_t rot_d = ((kPyth345[next_pyth] * static_cast<uint32_t>(ZVD_CODEC_FACT_4)) +
                                static_cast<uint32_t>((d0 ^ d_chord) & 0x1Fu)) & 63u;

        h_code = h_code * static_cast<uint64_t>(ZVD_CODEC_S5_BASE) +
                 static_cast<uint64_t>(ZVD_CODEC_FACT_5 + ZVD_CODEC_FACT_3) +
                 static_cast<uint64_t>(c0);
        h_code = ((h_code << rot_c) | (h_code >> ((64u - rot_c) & 63u)));

        h_data = h_data * static_cast<uint64_t>(ZVD_CODEC_S5_BASE) +
                 static_cast<uint64_t>(ZVD_CODEC_FACT_4 + ZVD_CODEC_FACT_2) +
                 (static_cast<uint64_t>(d0) ^ (static_cast<uint64_t>(d_chord) << 8u));
        h_data = ((h_data >> rot_d) | (h_data << ((64u - rot_d) & 63u)));

        const uint64_t sec_mix =
            (static_cast<uint64_t>(c0) << 0u)  |
            (static_cast<uint64_t>(d0) << 8u)  |
            (static_cast<uint64_t>(d_chord) << 16u) |
            (static_cast<uint64_t>(ca0) << 24u) |
            (static_cast<uint64_t>(ca1) << 32u) |
            (static_cast<uint64_t>(static_cast<uint8_t>(f4_mod)) << 40u) |
            (static_cast<uint64_t>(static_cast<uint8_t>(f5_mod)) << 48u) |
            (static_cast<uint64_t>(static_cast<uint8_t>(f2_mod)) << 56u);

        const uint64_t mask64 = (h_code ^ ((h_data << 17u) | (h_data >> 47u))) ^ sec_mix;

        pos_code += 23u;
        if (pos_code >= 120u) pos_code -= 120u;

        pos_data += 37u;
        if (pos_data >= 120u) pos_data -= 120u;

        ca0_idx += 8u;
        if (ca0_idx >= 14u) ca0_idx -= 14u;

        pyth_idx += 2u;
        if (pyth_idx >= 3u) pyth_idx -= 3u;

        f4_mod += 42u;
        if (f4_mod >= 150u) f4_mod -= 150u;

        f5_mod += 60u;
        if (f5_mod >= 150u) f5_mod -= 150u;

        f2_mod += 16u;
        if (f2_mod >= 150u) f2_mod -= 150u;

        return mask64;
    };

#if defined(__AVX2__)
    while (idx + 32u <= len) {
        const uint64_t m0 = next_mask64();
        const uint64_t m1 = next_mask64();
        const uint64_t m2 = next_mask64();
        const uint64_t m3 = next_mask64();

        const __m256i vmask = _mm256_set_epi64x(
            static_cast<long long>(m3),
            static_cast<long long>(m2),
            static_cast<long long>(m1),
            static_cast<long long>(m0)
        );
        const __m256i vdata = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(buf + idx));
        _mm256_storeu_si256(reinterpret_cast<__m256i *>(buf + idx), _mm256_xor_si256(vdata, vmask));
        idx += 32u;
    }
#endif

    while (idx + 8u <= len) {
        const uint64_t mask64 = next_mask64();
        uint64_t data64 = 0ULL;
        std::memcpy(&data64, buf + idx, 8u);
        data64 ^= mask64;
        std::memcpy(buf + idx, &data64, 8u);
        idx += 8u;
    }

    if (idx < len) {
        size_t chord_idx = pos_data + 30u;
        if (chord_idx >= 120u) chord_idx -= 120u;

        const uint8_t c0 = icosa_120[pos_code];
        const uint8_t d0 = icosa_120[pos_data];
        const uint8_t d_chord = icosa_120[chord_idx];

        h_code = h_code * static_cast<uint64_t>(ZVD_CODEC_S5_BASE) +
                 static_cast<uint64_t>(ZVD_CODEC_FACT_5 + ZVD_CODEC_FACT_3) +
                 static_cast<uint64_t>(c0);
        h_code ^= (h_code >> 27u);

        h_data = h_data * static_cast<uint64_t>(ZVD_CODEC_S5_BASE) +
                 static_cast<uint64_t>(ZVD_CODEC_FACT_4 + ZVD_CODEC_FACT_2) +
                 (static_cast<uint64_t>(d0) ^ (static_cast<uint64_t>(d_chord) << 8u));
        h_data ^= (h_data >> 31u);

        const uint64_t tail_word = h_code ^ ((h_data << 19u) | (h_data >> 45u));
        alignas(8) uint8_t tail_mask[8]{};
        std::memcpy(tail_mask, &tail_word, 8u);

        size_t c_idx = idx;
        while (c_idx >= 14u) {
            c_idx -= 14u;
        }
        size_t i_idx = pos_data;
        size_t f_base = f4_mod + 6u;
        if (f_base >= 150u) {
            f_base -= 150u;
        }

        const size_t rem = len - idx;
        for (size_t r = 0u; r < rem; ++r) {
            const uint8_t c_byte = cube_anchor.data[c_idx];
            const uint8_t i_byte = icosa_120[i_idx];
            const uint8_t f_mix = static_cast<uint8_t>(
                static_cast<uint8_t>(f_base) ^ c_byte ^ i_byte
            );
            buf[idx + r] ^= static_cast<uint8_t>(tail_mask[r] ^ f_mix);

            ++c_idx;
            if (c_idx >= 14u) {
                c_idx -= 14u;
            }
            i_idx += 37u;
            if (i_idx >= 120u) {
                i_idx -= 120u;
            }
            f_base += 24u;
            if (f_base >= 150u) {
                f_base -= 150u;
            }
        }
    }
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 4 ===
// =====================================================================
// SECTION 5.1.A: HORNER-ZAVODYUK POLYNOMIAL & COUPLED SLOT KEY DERIVATION
// =====================================================================
     namespace ZvdNestedCodecDetail {

inline uint64_t rotl64_s5(uint64_t x, unsigned r) noexcept {
    const unsigned s = r & 63u;
    return (s == 0u) ? x : ((x << s) | (x >> (64u - s)));
}

inline uint64_t rotr64_s5(uint64_t x, unsigned r) noexcept {
    const unsigned s = r & 63u;
    return (s == 0u) ? x : ((x >> s) | (x << (64u - s)));
}

namespace {

inline void write_hex_u64(char* dst, uint64_t val) noexcept {
    for (size_t i = 0u; i < 16u; ++i) {
        const unsigned shift = static_cast<unsigned>((15u - i) * 4u);
        const uint8_t nib = static_cast<uint8_t>((val >> shift) & 0x0Fu);
        dst[i] = static_cast<char>((nib < 10u) ? ('0' + nib) : ('a' + (nib - 10u)));
    }
}

template <uint64_t Mult, unsigned RotShift, uint64_t ConstAdd>
inline uint64_t hz_single_round(uint64_t s, uint64_t mix) noexcept {
    const uint64_t term =
        (3ULL * s) + (4ULL * mix) + (5ULL * (s ^ mix)) + ConstAdd;
    s = rotl64_s5((s * Mult) + term, RotShift);
    return s ^ (s >> 27u);
}

} // namespace

template <unsigned Deg>
inline uint64_t horner_zavodyuk_step_t(uint64_t s, uint64_t mix) noexcept {
    static_assert(Deg >= 2u && Deg <= 5u, "Deg must be in [2..5]");
    if constexpr (Deg == 2u) {
        s = hz_single_round<5ULL, 3u, 152ULL>(s, mix);
        s = hz_single_round<5ULL, 4u, 152ULL>(s, mix);
    } else if constexpr (Deg == 3u) {
        s = hz_single_round<28ULL, 7u, 152ULL>(s, mix);
        s = hz_single_round<28ULL, 8u, 152ULL>(s, mix);
        s = hz_single_round<28ULL, 9u, 152ULL>(s, mix);
    } else if constexpr (Deg == 4u) {
        s = hz_single_round<257ULL, 25u, 152ULL>(s, mix);
        s = hz_single_round<257ULL, 26u, 152ULL>(s, mix);
        s = hz_single_round<257ULL, 27u, 152ULL>(s, mix);
        s = hz_single_round<257ULL, 28u, 152ULL>(s, mix);
    } else {
        s = hz_single_round<150ULL, 57u, 304ULL>(s, mix);
        s = hz_single_round<150ULL, 58u, 456ULL>(s, mix);
        s = hz_single_round<150ULL, 59u, 608ULL>(s, mix);
        s = hz_single_round<150ULL, 60u, 760ULL>(s, mix);
        s = hz_single_round<150ULL, 61u, 912ULL>(s, mix);
    }
    return s;
}

inline uint64_t horner_zavodyuk_step(uint64_t state, uint64_t mix, unsigned degree) noexcept {
    const unsigned d = (degree < 2u) ? 2u : ((degree > 5u) ? 5u : degree);
    switch (d) {
        case 2u:
            return horner_zavodyuk_step_t<2u>(state, mix);
        case 3u:
            return horner_zavodyuk_step_t<3u>(state, mix);
        case 4u:
            return horner_zavodyuk_step_t<4u>(state, mix);
        default:
            return horner_zavodyuk_step_t<5u>(state, mix);
    }
}

inline uint64_t horner_step_s5(uint64_t state, uint64_t mix) noexcept {
    return horner_zavodyuk_step_t<5u>(state, mix);
}

inline void derive_coupled_slot_state64(
    const char* master_key,
    ZvdCodecTopologyMode mode,
    uint16_t geo_id,
    uint16_t edge_mask,
    const int8_t verts_p5[4],
    uint64_t& out_k0,
    uint64_t& out_k1
) noexcept {
    uint64_t h0 =
        (static_cast<uint64_t>(ZVD_CODEC_FACT_2) << 0u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_3) << 8u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_4) << 16u) ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_5) << 24u) ^
        (static_cast<uint64_t>(ZVD_CODEC_S5_BASE) << 32u) ^
        0xD6E8FEB86659FD93ULL;

    uint64_t h1 =
        (static_cast<uint64_t>(static_cast<uint8_t>(mode)) << 0u) |
        (static_cast<uint64_t>(geo_id) << 8u) |
        (static_cast<uint64_t>(edge_mask) << 24u);

    if (verts_p5) {
        uint64_t v_pack = 0ULL;
        for (size_t i = 0u; i < 4u; ++i) {
            const uint64_t u = static_cast<uint64_t>(
                static_cast<uint8_t>(zvd_lukasiewicz_clamp(verts_p5[i]) + 2));
            v_pack |= (u << (i * 8u));
        }
        for (size_t e = 0u; e < 6u; ++e) {
            const uint8_t a = TETRA_EDGE_PAIRS[e][0];
            const uint8_t b = TETRA_EDGE_PAIRS[e][1];
            const uint64_t edge_mix =
                (static_cast<uint64_t>(
                     static_cast<uint8_t>(zvd_lukasiewicz_clamp(verts_p5[a]) + 2)) << 0u) |
                (static_cast<uint64_t>(
                     static_cast<uint8_t>(zvd_lukasiewicz_clamp(verts_p5[b]) + 2)) << 8u) |
                (static_cast<uint64_t>(e) << 16u);
            h0 = horner_zavodyuk_step_t<4u>(h0, edge_mix);
        }
        h1 ^= (v_pack << 40u);
    }

    if (master_key && master_key[0] != '\0') {
        size_t pos = 0u;
        while (master_key[pos] != '\0') {
            uint64_t word = 0ULL;
            size_t chunk = 0u;
            while (chunk < 8u && master_key[pos + chunk] != '\0') {
                ++chunk;
            }
            std::memcpy(&word, master_key + pos, chunk);
            h0 = horner_zavodyuk_step_t<5u>(h0, word ^ static_cast<uint64_t>(pos));
            h1 = horner_zavodyuk_step_t<5u>(h1, rotl64_s5(word, 11u));
            pos += chunk;
        }
    }

    out_k0 = horner_zavodyuk_step_t<5u>(h0, h1 ^ 0x9E3779B97F4A7C15ULL);
    out_k1 = horner_zavodyuk_step_t<5u>(h1, out_k0 ^ 0xBF58476D1CE4E5B9ULL);
}

// === END OF SECTION 5.1.A ===
// =====================================================================
// SECTION 5.1.B: WAVE64 HUYGENS-LEHMER ARX CRYPT (64-BYTE 8X-UNROLL)
// =====================================================================

template <unsigned Deg, bool Forward, uint32_t PhaseOffset>
inline void wave64_step_word_const(uint8_t* ptr,
                                   uint64_t& wave1,
                                   uint64_t& wave2) noexcept {
    uint64_t w = 0ULL;
    std::memcpy(&w, ptr, sizeof(w));
    const uint64_t lgz =
        (3ULL * wave1) + (4ULL * wave2) + (5ULL * (wave1 ^ wave2)) + 150ULL;
    const uint32_t rot =
        static_cast<uint32_t>((lgz + (wave1 & 31ULL) + PhaseOffset) & 63ULL);

    uint64_t w_plain = w;
    if constexpr (Forward) {
        const uint64_t w_out = rotl64_s5((w + wave1) ^ lgz, rot) ^ wave2;
        std::memcpy(ptr, &w_out, sizeof(w_out));
    } else {
        w_plain = (rotr64_s5(w ^ wave2, rot) ^ lgz) - wave1;
        std::memcpy(ptr, &w_plain, sizeof(w_plain));
    }

    wave1 = horner_zavodyuk_step_t<Deg>(wave1, w_plain ^ lgz);
    wave2 = rotl64_s5(wave2 ^ w_plain, 24u) +
            ((3ULL * w_plain) + (4ULL * wave1) + 150ULL);
}

template <unsigned Deg, bool Forward>
inline void wave64_crypt_blocks_t(uint8_t* buf,
                                  size_t blocks,
                                  uint64_t& wave1,
                                  uint64_t& wave2) noexcept {
    size_t i = 0u;
    for (; i + 8u <= blocks; i += 8u) {
        uint8_t* base = buf + (i << 3u);
        wave64_step_word_const<Deg, Forward, 0u>(base + 0u,  wave1, wave2);
        wave64_step_word_const<Deg, Forward, 6u>(base + 8u,  wave1, wave2);
        wave64_step_word_const<Deg, Forward, 12u>(base + 16u, wave1, wave2);
        wave64_step_word_const<Deg, Forward, 18u>(base + 24u, wave1, wave2);
        wave64_step_word_const<Deg, Forward, 0u>(base + 32u,  wave1, wave2);
        wave64_step_word_const<Deg, Forward, 6u>(base + 40u,  wave1, wave2);
        wave64_step_word_const<Deg, Forward, 12u>(base + 48u, wave1, wave2);
        wave64_step_word_const<Deg, Forward, 18u>(base + 56u, wave1, wave2);
    }

    for (; i < blocks; ++i) {
        uint8_t* ptr = buf + (i << 3u);
        const unsigned phase = static_cast<unsigned>((i & 3u) * 6u);
        switch (phase) {
            case 0u:
                wave64_step_word_const<Deg, Forward, 0u>(ptr, wave1, wave2);
                break;
            case 6u:
                wave64_step_word_const<Deg, Forward, 6u>(ptr, wave1, wave2);
                break;
            case 12u:
                wave64_step_word_const<Deg, Forward, 12u>(ptr, wave1, wave2);
                break;
            default:
                wave64_step_word_const<Deg, Forward, 18u>(ptr, wave1, wave2);
                break;
        }
    }
}

template <unsigned Deg>
inline uint64_t wave64_tail_key_t(uint64_t wave1, uint64_t wave2) noexcept {
    const uint64_t tail_lgz =
        (3ULL * wave1) + (4ULL * wave2) + (5ULL * (wave1 ^ wave2)) + 150ULL;
    return horner_zavodyuk_step_t<Deg>(wave1 ^ tail_lgz, wave2);
}

inline void wave64_huygens_lehmer_crypt_buffer(
    uint8_t* buf,
    size_t len,
    uint64_t k0,
    uint64_t k1,
    uint16_t geo_id,
    bool forward
) noexcept {
    if (!buf || len == 0u) return;

    const unsigned deg =
        2u + (static_cast<unsigned>(k0 ^ static_cast<uint64_t>(geo_id)) & 3u);
    const size_t blocks = len >> 3u;
    const size_t tail = len & 7u;

    uint64_t wave1 = horner_zavodyuk_step(
        k0 ^ static_cast<uint64_t>(geo_id),
        k1 ^ static_cast<uint64_t>(len),
        deg
    );
    uint64_t wave2 = horner_zavodyuk_step(
        k1 ^ static_cast<uint64_t>(geo_id),
        k0 + static_cast<uint64_t>(len),
        deg
    );

    if (forward) {
        switch (deg) {
            case 2u:
                wave64_crypt_blocks_t<2u, true>(buf, blocks, wave1, wave2);
                break;
            case 3u:
                wave64_crypt_blocks_t<3u, true>(buf, blocks, wave1, wave2);
                break;
            case 4u:
                wave64_crypt_blocks_t<4u, true>(buf, blocks, wave1, wave2);
                break;
            default:
                wave64_crypt_blocks_t<5u, true>(buf, blocks, wave1, wave2);
                break;
        }
    } else {
        switch (deg) {
            case 2u:
                wave64_crypt_blocks_t<2u, false>(buf, blocks, wave1, wave2);
                break;
            case 3u:
                wave64_crypt_blocks_t<3u, false>(buf, blocks, wave1, wave2);
                break;
            case 4u:
                wave64_crypt_blocks_t<4u, false>(buf, blocks, wave1, wave2);
                break;
            default:
                wave64_crypt_blocks_t<5u, false>(buf, blocks, wave1, wave2);
                break;
        }
    }

    if (tail > 0u) {
        uint64_t tail_key = 0ULL;
        switch (deg) {
            case 2u:
                tail_key = wave64_tail_key_t<2u>(wave1, wave2);
                break;
            case 3u:
                tail_key = wave64_tail_key_t<3u>(wave1, wave2);
                break;
            case 4u:
                tail_key = wave64_tail_key_t<4u>(wave1, wave2);
                break;
            default:
                tail_key = wave64_tail_key_t<5u>(wave1, wave2);
                break;
        }
        const size_t base = blocks << 3u;
        for (size_t r = 0u; r < tail; ++r) {
            const uint8_t k_byte = static_cast<uint8_t>((tail_key >> (r << 3u)) & 0xFFu);
            buf[base + r] = forward
                ? static_cast<uint8_t>(buf[base + r] + k_byte)
                : static_cast<uint8_t>(buf[base + r] - k_byte);
        }
    }
}

// === END OF SECTION 5.1.B ===
// =====================================================================
// SECTION 5.2: SLOT KEYS, ICOSA/CUBE ANCHORS & INTEGRITY HASH
// =====================================================================

inline void build_coupled_slot_key(
    const char* master_key,
    ZvdCodecTopologyMode mode,
    uint16_t geo_id,
    uint16_t edge_mask,
    const int8_t verts_p5[4],
    char out_key[128]
) noexcept {
    if (!out_key) return;
    std::memset(out_key, 0, 128u);

    uint64_t h0 =
        (static_cast<uint64_t>(ZVD_CODEC_FACT_2) << 0u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_3) << 8u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_4) << 16u) ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_5) << 24u) ^
        (static_cast<uint64_t>(ZVD_CODEC_S5_BASE) << 32u) ^
        0xD6E8FEB86659FD93ULL;

    uint64_t h1 =
        (static_cast<uint64_t>(static_cast<uint8_t>(mode)) << 0u) |
        (static_cast<uint64_t>(geo_id) << 8u) |
        (static_cast<uint64_t>(edge_mask) << 24u);

    if (verts_p5) {
        uint64_t v_pack = 0ULL;
        for (size_t i = 0u; i < 4u; ++i) {
            const uint64_t u = static_cast<uint64_t>(static_cast<uint8_t>(zvd_lukasiewicz_clamp(verts_p5[i]) + 2));
            v_pack |= (u << (i * 8u));
        }
        for (size_t e = 0u; e < 6u; ++e) {
            const uint8_t a = TETRA_EDGE_PAIRS[e][0];
            const uint8_t b = TETRA_EDGE_PAIRS[e][1];
            const uint64_t edge_mix =
                (static_cast<uint64_t>(static_cast<uint8_t>(zvd_lukasiewicz_clamp(verts_p5[a]) + 2)) << 0u) |
                (static_cast<uint64_t>(static_cast<uint8_t>(zvd_lukasiewicz_clamp(verts_p5[b]) + 2)) << 8u) |
                (static_cast<uint64_t>(e) << 16u);
            h0 = horner_step_s5(h0, edge_mix);
        }
        h1 ^= (v_pack << 40u);
    }

    if (master_key) {
        size_t pos = 0u;
        while (master_key[pos] != '\0') {
            uint64_t word = 0ULL;
            size_t chunk = 0u;
            while (chunk < 8u && master_key[pos + chunk] != '\0') {
                word |= (static_cast<uint64_t>(static_cast<uint8_t>(master_key[pos + chunk])) << (chunk * 8u));
                ++chunk;
            }
            h0 = horner_step_s5(h0, word ^ static_cast<uint64_t>(pos));
            h1 = horner_step_s5(h1, (word << 11u) | (word >> 53u));
            pos += chunk;
        }
    }

    h0 = horner_step_s5(h0, h1);
    h1 = horner_step_s5(h1, h0);

    out_key[0] = 'Z';
    out_key[1] = 'V';
    out_key[2] = 'D';
    out_key[3] = 'K';
    write_hex_u64(out_key + 4u, h0);
    write_hex_u64(out_key + 20u, h1);
    out_key[36] = '\0';
}

inline void build_icosa_anchor_120(
    const uint8_t* data,
    size_t len,
    uint64_t root_hash64,
    uint8_t out_icosa[ZVD_ICOSA_ANCHOR_BYTES]
) noexcept {
    if (!out_icosa) return;

    uint64_t state = root_hash64 ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_2) << 0u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_3) << 8u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_4) << 16u) ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_5) << 24u) ^
        (static_cast<uint64_t>(ZVD_CODEC_S5_BASE) << 32u);

    alignas(64) uint64_t words[15]{};
    const size_t full_words = (data && len > 0u) ? (len / 8u) : 0u;

    for (size_t j = 0u; j < 15u; ++j) {
        uint64_t w = state ^ (static_cast<uint64_t>(j + 1u) * 0x9E3779B97F4A7C15ULL);
        if (full_words > 0u) {
            const size_t idx0 = (j * 7u) % full_words;
            const size_t idx1 = (j * 13u + full_words / 2u) % full_words;
            uint64_t d0 = 0ULL;
            uint64_t d1 = 0ULL;
            std::memcpy(&d0, data + idx0 * 8u, 8u);
            std::memcpy(&d1, data + idx1 * 8u, 8u);
            w ^= d0 ^ ((d1 << 17u) | (d1 >> 47u));
        } else if (data && len > 0u) {
            for (size_t b = 0u; b < len; ++b) {
                w ^= (static_cast<uint64_t>(data[b]) << ((b & 7u) * 8u));
            }
        }
        state = horner_step_s5(state, w ^ static_cast<uint64_t>(len));
        words[j] = state ^ w;
    }

    std::memcpy(out_icosa, words, ZVD_ICOSA_ANCHOR_BYTES);
}

inline void build_cube_anchor_14(
    const uint8_t* cube_data,
    size_t cube_len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    uint16_t cube_idx,
    MacroCellDiskHeader& /*unused_tag*/
) = delete;

inline void build_cube_anchor_14(
    const uint8_t* cube_data,
    size_t cube_len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    uint16_t cube_idx,
    CubeLevel2Anchor& out_cube
) noexcept {
    uint64_t acc =
        (static_cast<uint64_t>(cube_idx) << 0u) |
        (static_cast<uint64_t>(cube_len) << 16u) |
        (static_cast<uint64_t>(ZVD_CODEC_FACT_5) << 48u) |
        (static_cast<uint64_t>(ZVD_CODEC_S5_BASE) << 56u);

    if (icosa_120) {
        const size_t base = (static_cast<size_t>(cube_idx) * 8u) % (ZVD_ICOSA_ANCHOR_BYTES - 8u + 1u);
        uint64_t iw = 0ULL;
        std::memcpy(&iw, icosa_120 + base, 8u);
        acc = horner_step_s5(acc, iw);
    }

    if (cube_data && cube_len > 0u) {
        size_t off = 0u;
        while (off + 8u <= cube_len) {
            uint64_t dw = 0ULL;
            std::memcpy(&dw, cube_data + off, 8u);
            acc = horner_step_s5(acc, dw);
            off += 8u;
        }
        if (off < cube_len) {
            uint64_t tail_w = 0ULL;
            std::memcpy(&tail_w, cube_data + off, cube_len - off);
            acc = horner_step_s5(acc, tail_w);
        }
    }

    const uint64_t acc2 = horner_step_s5(acc, acc ^ 0xBF58476D1CE4E5B9ULL);
    alignas(8) uint8_t bytes16[16]{};
    std::memcpy(bytes16 + 0u, &acc, 8u);
    std::memcpy(bytes16 + 8u, &acc2, 8u);
    std::memcpy(out_cube.data, bytes16, ZVD_CUBE_ANCHOR_BYTES);
}

inline uint64_t compute_header_integrity_hash(const MacroCellDiskHeader& hdr) noexcept {
    MacroCellDiskHeader copy = hdr;
    copy.header_hash64 = 0ULL;
    return zvd_fast_hash64(reinterpret_cast<const uint8_t*>(&copy), sizeof(copy));
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 5.2 ===
// =====================================================================
// SECTION 6.1.A: ZAVODYUK 62-63-64 ANALYZER & EGYPT 3-4-5 HYPOT
// Zavodyuk 62-63-64 Resonance Method (c) Vladimir Zavodyuk
// =====================================================================
#include <bit>

namespace ZvdNestedCodecDetail {

struct MicroTetraAnalysis {
    uint8_t min_val;
    uint8_t max_val;
    size_t  zero_count;
    bool    try_lgz;
    bool    try_lz4;
    bool    egypt_resonance;
};

inline uint32_t egypt_345_hypot_u32(uint32_t a, uint32_t b) noexcept {
    const uint32_t hi = (a >= b) ? a : b;
    const uint32_t lo = (a >= b) ? b : a;
    if (hi == 0u) return 0u;
    if (lo == 0u) return hi;

    const uint64_t h64 = static_cast<uint64_t>(hi);
    const uint64_t l64 = static_cast<uint64_t>(lo);
    const uint64_t approx_a = h64 + (l64 >> 1u);
    const uint64_t approx_b = ((h64 * 7u) + (l64 * 5u)) >> 3u;
    const uint64_t res = (approx_a >= approx_b) ? approx_a : approx_b;
    return static_cast<uint32_t>(res);
}

// Single-pass analyzer using Zavodyuk 62-63-64 Resonance Method (c) Vladimir Zavodyuk.
// Preserves exact lgz_acc accumulation with register-resident min/max & vacuum-62 checks.
inline MicroTetraAnalysis analyze_micro_tetra(
    const uint8_t* data,
    size_t len,
    uint16_t geo_id = 0u,
    const CubeLevel2Anchor* cube_anchor = nullptr
) noexcept {
    MicroTetraAnalysis res{255u, 0u, 0u, false, false, false};
    if (!data || len == 0u) {
        res.min_val = 0u;
        return res;
    }

    const size_t gid = static_cast<size_t>(geo_id);
    const size_t c_idx = ((gid >> 2u) * 21846u) >> 16u;
    const size_t m_loc = gid - ((c_idx << 3u) + (c_idx << 2u));
    const BallCubeCoord ball = ball_coord_from_cube(c_idx);
    const uint8_t cube_sig = cube_anchor
        ? cube_anchor->data[m_loc & 7u]
        : static_cast<uint8_t>(ball.zone_idx);
    const uint64_t ball_seed =
        (static_cast<uint64_t>(ball.hemisphere) << 16u) |
        (static_cast<uint64_t>(ball.radial_shell) << 8u) |
        static_cast<uint64_t>(ball.local_cube ^ cube_sig);

    // Fast pre-check on the first 16 bytes to reject non-base2/non-base5 streams early.
    bool ok_base2 = true;
    bool ok_base5 = true;
    bool seen_v0 = false;
    bool seen_v1 = false;
    uint8_t v0 = 0u;
    uint8_t v1 = 0u;

    const size_t pre_len = (len < 16u) ? len : 16u;
    for (size_t i = 0u; i < pre_len; ++i) {
        const uint8_t u = data[i];
        if (ok_base2) {
            if (!seen_v0) {
                v0 = u;
                seen_v0 = true;
            } else if (u != v0) {
                if (!seen_v1) {
                    v1 = u;
                    seen_v1 = true;
                } else if (u != v1) {
                    ok_base2 = false;
                }
            }
        }
        if (ok_base5) {
            const int s = static_cast<int>(static_cast<int8_t>(u));
            if (static_cast<unsigned>(s + 2) > 4u) {
                ok_base5 = false;
            }
        }
        if (!ok_base2 && !ok_base5) break;
    }

    uint8_t mn = 255u;
    uint8_t mx = 0u;
    size_t zeros = 0u;
    size_t vac62 = 0u;
    uint64_t evens_energy = 0ULL;
    uint64_t odds_energy = 0ULL;
    uint64_t lgz_acc = 0x9E3779B97F4A7C15ULL ^ ball_seed ^ static_cast<uint64_t>(len);

    size_t pos = 0u;

#if defined(__AVX512BW__) && defined(__AVX2__)
    const __m512i v_zero = _mm512_setzero_si512();
    const __m512i v_62 = _mm512_set1_epi8(62);
    const __m512i v_plus2 = _mm512_set1_epi8(2);
    const __m512i v_four = _mm512_set1_epi8(4);
    __m512i vmin512 = _mm512_set1_epi8(static_cast<char>(0xFF));
    __m512i vmax512 = _mm512_setzero_si512();

    for (; pos + 64u <= len; pos += 64u) {
        const __m512i v = _mm512_loadu_si512(reinterpret_cast<const void*>(data + pos));

        vmin512 = _mm512_min_epu8(vmin512, v);
        vmax512 = _mm512_max_epu8(vmax512, v);

        const __mmask64 m_zero = _mm512_cmpeq_epi8_mask(v, v_zero);
        const __mmask64 m_62 = _mm512_cmpeq_epi8_mask(v, v_62);
        zeros += static_cast<size_t>(std::popcount(static_cast<uint64_t>(m_zero)));
        vac62 += static_cast<size_t>(std::popcount(static_cast<uint64_t>(m_62)));

        if (ok_base5) {
            const __m512i v_shifted = _mm512_add_epi8(v, v_plus2);
            if (_mm512_cmpgt_epu8_mask(v_shifted, v_four) != 0ULL) {
                ok_base5 = false;
            }
        }

        for (size_t w_idx = 0u; w_idx < 8u; ++w_idx) {
            uint64_t w = 0ULL;
            std::memcpy(&w, data + pos + (w_idx << 3u), sizeof(w));
            lgz_acc = (3ULL * lgz_acc) + (4ULL * w) + (5ULL * (lgz_acc ^ w)) + 150ULL;

            const uint64_t ev = w & 0x00FF00FF00FF00FFULL;
            const uint64_t od = (w >> 8u) & 0x00FF00FF00FF00FFULL;
            evens_energy += ((ev * 0x0001000100010001ULL) >> 48u) & 0xFFFFULL;
            odds_energy  += ((od * 0x0001000100010001ULL) >> 48u) & 0xFFFFULL;
        }
    }

    if (pos > 0u) {
        const __m256i min256 = _mm256_min_epu8(
            _mm512_castsi512_si256(vmin512),
            _mm512_extracti64x4_epi64(vmin512, 1));
        const __m256i max256 = _mm256_max_epu8(
            _mm512_castsi512_si256(vmax512),
            _mm512_extracti64x4_epi64(vmax512, 1));

        const __m128i min128 = _mm_min_epu8(
            _mm256_castsi256_si128(min256),
            _mm256_extracti128_si256(min256, 1));
        const __m128i max128 = _mm_max_epu8(
            _mm256_castsi256_si128(max256),
            _mm256_extracti128_si256(max256, 1));

        __m128i rmin = _mm_min_epu8(min128, _mm_srli_si128(min128, 8));
        rmin = _mm_min_epu8(rmin, _mm_srli_si128(rmin, 4));
        rmin = _mm_min_epu8(rmin, _mm_srli_si128(rmin, 2));
        rmin = _mm_min_epu8(rmin, _mm_srli_si128(rmin, 1));
        mn = static_cast<uint8_t>(_mm_cvtsi128_si32(rmin) & 0xFF);

        __m128i rmax = _mm_max_epu8(max128, _mm_srli_si128(max128, 8));
        rmax = _mm_max_epu8(rmax, _mm_srli_si128(rmax, 4));
        rmax = _mm_max_epu8(rmax, _mm_srli_si128(rmax, 2));
        rmax = _mm_max_epu8(rmax, _mm_srli_si128(rmax, 1));
        mx = static_cast<uint8_t>(_mm_cvtsi128_si32(rmax) & 0xFF);
    }
#elif defined(__AVX2__)
    const __m256i v_zero256 = _mm256_setzero_si256();
    const __m256i v_62_256 = _mm256_set1_epi8(62);
    const __m256i v_plus2_256 = _mm256_set1_epi8(2);
    const __m256i v_four_256 = _mm256_set1_epi8(4);
    __m256i vmin256 = _mm256_set1_epi8(static_cast<char>(0xFF));
    __m256i vmax256 = _mm256_setzero_si256();

    for (; pos + 32u <= len; pos += 32u) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(data + pos));

        vmin256 = _mm256_min_epu8(vmin256, v);
        vmax256 = _mm256_max_epu8(vmax256, v);

        const uint32_t m_zero = static_cast<uint32_t>(
            _mm256_movemask_epi8(_mm256_cmpeq_epi8(v, v_zero256)));
        const uint32_t m_62 = static_cast<uint32_t>(
            _mm256_movemask_epi8(_mm256_cmpeq_epi8(v, v_62_256)));
        zeros += static_cast<size_t>(std::popcount(m_zero));
        vac62 += static_cast<size_t>(std::popcount(m_62));

        if (ok_base5) {
            const __m256i v_shifted = _mm256_add_epi8(v, v_plus2_256);
            const __m256i v_excess = _mm256_subs_epu8(v_shifted, v_four_256);
            const uint32_t ok5_mask = static_cast<uint32_t>(
                _mm256_movemask_epi8(_mm256_cmpeq_epi8(v_excess, v_zero256)));
            if (ok5_mask != 0xFFFFFFFFu) {
                ok_base5 = false;
            }
        }

        for (size_t w_idx = 0u; w_idx < 4u; ++w_idx) {
            uint64_t w = 0ULL;
            std::memcpy(&w, data + pos + (w_idx << 3u), sizeof(w));
            lgz_acc = (3ULL * lgz_acc) + (4ULL * w) + (5ULL * (lgz_acc ^ w)) + 150ULL;

            const uint64_t ev = w & 0x00FF00FF00FF00FFULL;
            const uint64_t od = (w >> 8u) & 0x00FF00FF00FF00FFULL;
            evens_energy += ((ev * 0x0001000100010001ULL) >> 48u) & 0xFFFFULL;
            odds_energy  += ((od * 0x0001000100010001ULL) >> 48u) & 0xFFFFULL;
        }
    }

    if (pos > 0u) {
        const __m128i min128 = _mm_min_epu8(
            _mm256_castsi256_si128(vmin256),
            _mm256_extracti128_si256(vmin256, 1));
        const __m128i max128 = _mm_max_epu8(
            _mm256_castsi256_si128(vmax256),
            _mm256_extracti128_si256(vmax256, 1));

        __m128i rmin = _mm_min_epu8(min128, _mm_srli_si128(min128, 8));
        rmin = _mm_min_epu8(rmin, _mm_srli_si128(rmin, 4));
        rmin = _mm_min_epu8(rmin, _mm_srli_si128(rmin, 2));
        rmin = _mm_min_epu8(rmin, _mm_srli_si128(rmin, 1));
        mn = static_cast<uint8_t>(_mm_cvtsi128_si32(rmin) & 0xFF);

        __m128i rmax = _mm_max_epu8(max128, _mm_srli_si128(max128, 8));
        rmax = _mm_max_epu8(rmax, _mm_srli_si128(rmax, 4));
        rmax = _mm_max_epu8(rmax, _mm_srli_si128(rmax, 2));
        rmax = _mm_max_epu8(rmax, _mm_srli_si128(rmax, 1));
        mx = static_cast<uint8_t>(_mm_cvtsi128_si32(rmax) & 0xFF);
    }
#endif

    // Tail word-aligned exact accumulation for lgz_acc and energies.
    const size_t tail_words = (len - pos) >> 3u;
    for (size_t w_idx = 0u; w_idx < tail_words; ++w_idx) {
        const size_t base = pos + (w_idx << 3u);
        uint64_t w = 0ULL;
        std::memcpy(&w, data + base, sizeof(w));
        lgz_acc = (3ULL * lgz_acc) + (4ULL * w) + (5ULL * (lgz_acc ^ w)) + 150ULL;

        const uint64_t ev = w & 0x00FF00FF00FF00FFULL;
        const uint64_t od = (w >> 8u) & 0x00FF00FF00FF00FFULL;
        evens_energy += ((ev * 0x0001000100010001ULL) >> 48u) & 0xFFFFULL;
        odds_energy  += ((od * 0x0001000100010001ULL) >> 48u) & 0xFFFFULL;
    }

    for (size_t i = pos; i < len; ++i) {
        const uint8_t u = data[i];
        if (u < mn) mn = u;
        if (u > mx) mx = u;
        if (u == 0u) ++zeros;
        if (u == 62u) ++vac62;
        if (ok_base5) {
            const int s = static_cast<int>(static_cast<int8_t>(u));
            if (static_cast<unsigned>(s + 2) > 4u) {
                ok_base5 = false;
            }
        }
    }

    const size_t tail_start = pos + (tail_words << 3u);
    for (size_t r = tail_start; r < len; ++r) {
        const uint8_t v = data[r];
        if (((r - tail_start) & 1u) == 0u) evens_energy += v;
        else odds_energy += v;
    }

    // If the entire buffer fit in the 16-byte pre-check (no SIMD pass ran),
    // verify base2 across all bytes for exactness.
    if (pos == 0u && ok_base2) {
        for (size_t i = pre_len; i < len; ++i) {
            const uint8_t u = data[i];
            if (!seen_v0) {
                v0 = u;
                seen_v0 = true;
            } else if (u != v0) {
                if (!seen_v1) {
                    v1 = u;
                    seen_v1 = true;
                } else if (u != v1) {
                    ok_base2 = false;
                    break;
                }
            }
        }
    }

    res.try_lgz = (ok_base2 || ok_base5);
    res.min_val = mn;
    res.max_val = mx;
    res.zero_count = zeros;

    const uint32_t e3 = static_cast<uint32_t>((evens_energy * 3ULL) & 0xFFFFFFFFULL);
    const uint32_t o4 = static_cast<uint32_t>((odds_energy * 4ULL) & 0xFFFFFFFFULL);
    const uint32_t hyp = egypt_345_hypot_u32(e3, o4);
    const uint32_t max_eo = (e3 >= o4) ? e3 : o4;
    res.egypt_resonance = (max_eo > 0u) && (hyp > max_eo + (max_eo >> 3u));

    if (len >= 32u) {
        const unsigned span = static_cast<unsigned>(mx - mn);
        const size_t lgz_bonus = static_cast<size_t>((lgz_acc ^ (lgz_acc >> 32u)) & 7u);
        const size_t zero_score = (zeros << 3u) + lgz_bonus;
        const size_t vacuum_score = ((zeros + vac62) << 2u) + lgz_bonus;
        res.try_lz4 = res.try_lgz ||
                      (span <= 192u) ||
                      (zero_score >= len) ||
                      (vacuum_score >= len);
    }

    return res;
}

// === END OF SECTION 6.1.A ===
// =================================================================
// =====================================================================
// SECTION 6.1.B: SIMD PLANE-SPLIT & COUPLED MICRO TAG32
// Zavodyuk 62-63-64 Resonance Method (c) Vladimir Zavodyuk
// =====================================================================

inline void tetra_plane_split_forward(uint8_t* buf, size_t len) noexcept {
    static constexpr size_t kMaxSplitBytes = ZVD_MAX_MICRO_RAW_BYTES + 2048u;
    if (!buf || len < 4u || len > kMaxSplitBytes) return;

    const size_t full_quads = len >> 2u;
    const size_t rem = len & 3u;
    const size_t quad_bytes = full_quads << 2u;

    alignas(64) uint8_t tmp[kMaxSplitBytes];
    uint8_t* p0 = tmp;
    uint8_t* p1 = p0 + full_quads;
    uint8_t* p2 = p1 + full_quads;
    uint8_t* p3 = p2 + full_quads;

    size_t q = 0u;

#if defined(__AVX512VBMI__) && defined(__AVX512BW__) && defined(__AVX2__)
    // Analytical 64-byte register index: idx(k) = ((k & 15) * 4) + (k >> 4).
    // Maps 16 interleaved quads into [p0(16B), p1(16B), p2(16B), p3(16B)].
        const __m512i idx64 = _mm512_setr_epi32(
        0x0C080400, 0x1C181410, 0x2C282420, 0x3C383430,
        0x0D090501, 0x1D191511, 0x2D292521, 0x3D393531,
        0x0E0A0602, 0x1E1A1612, 0x2E2A2622, 0x3E3A3632,
        0x0F0B0703, 0x1F1B1713, 0x2F2B2723, 0x3F3B3733);
  
    for (; q + 16u <= full_quads; q += 16u) {
        const __m512i v = _mm512_loadu_si512(
            reinterpret_cast<const void*>(buf + (q << 2u)));
        const __m512i planes = _mm512_permutexvar_epi8(idx64, v);

        const __m128i lane0 = _mm512_extracti32x4_epi32(planes, 0);
        const __m128i lane1 = _mm512_extracti32x4_epi32(planes, 1);
        const __m128i lane2 = _mm512_extracti32x4_epi32(planes, 2);
        const __m128i lane3 = _mm512_extracti32x4_epi32(planes, 3);

        _mm_storeu_si128(reinterpret_cast<__m128i*>(p0 + q), lane0);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(p1 + q), lane1);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(p2 + q), lane2);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(p3 + q), lane3);
    }
#endif

#if defined(__AVX2__)
    const __m256i shuf_mask = _mm256_setr_epi8(
        0, 4, 8, 12,  1, 5, 9, 13,  2, 6, 10, 14,  3, 7, 11, 15,
        0, 4, 8, 12,  1, 5, 9, 13,  2, 6, 10, 14,  3, 7, 11, 15);
    const __m256i perm_all = _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7);

    for (; q + 8u <= full_quads; q += 8u) {
        const __m256i v = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(buf + (q << 2u)));
        const __m256i deint = _mm256_shuffle_epi8(v, shuf_mask);
        const __m256i packed = _mm256_permutevar8x32_epi32(deint, perm_all);

        const __m128i lo128 = _mm256_castsi256_si128(packed);
        const __m128i hi128 = _mm256_extracti128_si256(packed, 1);

        const uint64_t w0 = static_cast<uint64_t>(_mm_cvtsi128_si64(lo128));
        const uint64_t w1 = static_cast<uint64_t>(_mm_extract_epi64(lo128, 1));
        const uint64_t w2 = static_cast<uint64_t>(_mm_cvtsi128_si64(hi128));
        const uint64_t w3 = static_cast<uint64_t>(_mm_extract_epi64(hi128, 1));

        std::memcpy(p0 + q, &w0, sizeof(w0));
        std::memcpy(p1 + q, &w1, sizeof(w1));
        std::memcpy(p2 + q, &w2, sizeof(w2));
        std::memcpy(p3 + q, &w3, sizeof(w3));
    }
#endif

    for (; q < full_quads; ++q) {
        uint32_t qword = 0u;
        std::memcpy(&qword, buf + (q << 2u), 4u);
        p0[q] = static_cast<uint8_t>(qword & 0xFFu);
        p1[q] = static_cast<uint8_t>((qword >> 8u) & 0xFFu);
        p2[q] = static_cast<uint8_t>((qword >> 16u) & 0xFFu);
        p3[q] = static_cast<uint8_t>((qword >> 24u) & 0xFFu);
    }

    std::memcpy(buf, tmp, quad_bytes);

    for (size_t r = 0u; r < rem; ++r) {
        buf[quad_bytes + r] = static_cast<uint8_t>(
            buf[quad_bytes + r] ^ static_cast<uint8_t>(r + 1u));
    }
}

inline void tetra_plane_split_inverse(uint8_t* buf, size_t len) noexcept {
    static constexpr size_t kMaxSplitBytes = ZVD_MAX_MICRO_RAW_BYTES + 2048u;
    if (!buf || len < 4u || len > kMaxSplitBytes) return;

    const size_t full_quads = len >> 2u;
    const size_t rem = len & 3u;
    const size_t quad_bytes = full_quads << 2u;

    alignas(64) uint8_t rebuilt[kMaxSplitBytes];
    const uint8_t* s0 = buf;
    const uint8_t* s1 = s0 + full_quads;
    const uint8_t* s2 = s1 + full_quads;
    const uint8_t* s3 = s2 + full_quads;

    size_t q = 0u;

#if defined(__AVX2__)
    for (; q + 16u <= full_quads; q += 16u) {
        const __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s0 + q));
        const __m128i v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s1 + q));
        const __m128i v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s2 + q));
        const __m128i v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s3 + q));

        const __m128i t01_lo = _mm_unpacklo_epi8(v0, v1);
        const __m128i t01_hi = _mm_unpackhi_epi8(v0, v1);
        const __m128i t23_lo = _mm_unpacklo_epi8(v2, v3);
        const __m128i t23_hi = _mm_unpackhi_epi8(v2, v3);

        const __m128i q0 = _mm_unpacklo_epi16(t01_lo, t23_lo);
        const __m128i q1 = _mm_unpackhi_epi16(t01_lo, t23_lo);
        const __m128i q2 = _mm_unpacklo_epi16(t01_hi, t23_hi);
        const __m128i q3 = _mm_unpackhi_epi16(t01_hi, t23_hi);

        const __m256i out_lo256 = _mm256_set_m128i(q1, q0);
        const __m256i out_hi256 = _mm256_set_m128i(q3, q2);

        _mm256_storeu_si256(reinterpret_cast<__m256i*>(rebuilt + (q << 2u)), out_lo256);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(rebuilt + (q << 2u) + 32u), out_hi256);
    }
#endif

    for (; q < full_quads; ++q) {
        const uint32_t qword =
            static_cast<uint32_t>(s0[q]) |
            (static_cast<uint32_t>(s1[q]) << 8u) |
            (static_cast<uint32_t>(s2[q]) << 16u) |
            (static_cast<uint32_t>(s3[q]) << 24u);
        std::memcpy(rebuilt + (q << 2u), &qword, 4u);
    }

    std::memcpy(buf, rebuilt, quad_bytes);

    for (size_t r = 0u; r < rem; ++r) {
        buf[quad_bytes + r] = static_cast<uint8_t>(
            buf[quad_bytes + r] ^ static_cast<uint8_t>(r + 1u));
    }
}

inline uint32_t compute_coupled_micro_tag32(
    uint16_t geo_id,
    uint16_t vertex_base5_code,
    uint16_t slot_mask,
    uint16_t raw_micro_bytes,
    uint32_t stored_len_and_flags,
    const CubeLevel2Anchor& cube_anchor,
    const uint8_t* payload,
    size_t payload_len
) noexcept {
    const size_t gid = static_cast<size_t>(geo_id);
    const size_t c_idx = ((gid >> 2u) * 21846u) >> 16u;
    const BallCubeCoord ball = ball_coord_from_cube(c_idx);
    const uint64_t ball_tag =
        (static_cast<uint64_t>(ball.hemisphere) << 48u) |
        (static_cast<uint64_t>(ball.radial_shell) << 40u) |
        (static_cast<uint64_t>(ball.local_cube) << 32u) |
        static_cast<uint64_t>(ball.zone_idx);

    uint64_t cube_lo = 0ULL;
    uint64_t cube_hi = 0ULL;
    static_assert(sizeof(CubeLevel2Anchor) <= 16u, "CubeLevel2Anchor size check");
    std::memcpy(&cube_lo, &cube_anchor, sizeof(CubeLevel2Anchor) >= 8u ? 8u : sizeof(CubeLevel2Anchor));
    if (sizeof(CubeLevel2Anchor) > 8u) {
        std::memcpy(&cube_hi,
                    reinterpret_cast<const uint8_t*>(&cube_anchor) + 8u,
                    sizeof(CubeLevel2Anchor) - 8u);
    }

    uint64_t acc =
        (static_cast<uint64_t>(geo_id) * 11400714819323198485ULL) ^
        (static_cast<uint64_t>(vertex_base5_code) * 14029467366897019727ULL) ^
        (static_cast<uint64_t>(slot_mask) * 7046029254386353131ULL) ^
        (static_cast<uint64_t>(raw_micro_bytes) << 32) ^
        static_cast<uint64_t>(stored_len_and_flags) ^
        (cube_lo * 2870177450012600261ULL) ^
        ((cube_hi << 16) | (cube_hi >> 48));

    acc = (3ULL * acc) + (4ULL * ball_tag) + (5ULL * (acc ^ ball_tag)) + 150ULL;

    if (payload && payload_len > 0u) {
        auto mix_word = [&](uint64_t w) noexcept {
            const uint64_t mix = (3ULL * acc) + (4ULL * w) + (5ULL * (acc ^ w)) + 150ULL;
            const uint64_t r6  = (mix << 6) | (mix >> 58);
            const uint64_t r24 = ((w ^ mix) << 24) | ((w ^ mix) >> 40);
            const uint64_t r56 = ((acc ^ mix) << 56) | ((acc ^ mix) >> 8);
            acc = r6 ^ r24 ^ r56;
        };

        const size_t words = payload_len >> 3u;
        size_t i = 0u;
        for (; i + 8u <= words; i += 8u) {
            const uint8_t* base = payload + (i << 3u);
            uint64_t w0 = 0ULL, w1 = 0ULL, w2 = 0ULL, w3 = 0ULL;
            uint64_t w4 = 0ULL, w5 = 0ULL, w6 = 0ULL, w7 = 0ULL;
            std::memcpy(&w0, base +  0u, sizeof(w0));
            std::memcpy(&w1, base +  8u, sizeof(w1));
            std::memcpy(&w2, base + 16u, sizeof(w2));
            std::memcpy(&w3, base + 24u, sizeof(w3));
            std::memcpy(&w4, base + 32u, sizeof(w4));
            std::memcpy(&w5, base + 40u, sizeof(w5));
            std::memcpy(&w6, base + 48u, sizeof(w6));
            std::memcpy(&w7, base + 56u, sizeof(w7));
            mix_word(w0);
            mix_word(w1);
            mix_word(w2);
            mix_word(w3);
            mix_word(w4);
            mix_word(w5);
            mix_word(w6);
            mix_word(w7);
        }
        for (; i < words; ++i) {
            uint64_t w = 0ULL;
            std::memcpy(&w, payload + (i << 3u), sizeof(w));
            mix_word(w);
        }

        const size_t tail_start = words << 3u;
        const size_t rem = payload_len & 7u;
        for (size_t r = 0u; r < rem; ++r) {
            const uint64_t b = static_cast<uint64_t>(payload[tail_start + r]);
            mix_word(b);
        }
    }

    const uint64_t folded = acc ^ (acc >> 32);
    return static_cast<uint32_t>(folded & 0xFFFFFFFFULL);
}

// === END OF SECTION 6.1.B ===
// =====================================================================
// SECTION 6.2.1: BALL B^3 + LGZ 3-4-5 PHASE RESONATOR & MICRO PACK
// =====================================================================

inline uint16_t compute_ball_lgz345_sphere_mask(
    uint16_t geo_id,
    uint16_t slot_mask,
    uint16_t sphere_phase16,
    uint32_t v_sum,
    uint32_t e_sum,
    uint32_t f_sum,
    const CubeLevel2Anchor& cube_anchor
) noexcept {
    const size_t gid = static_cast<size_t>(geo_id);
    const size_t c_idx = ((gid >> 2u) * 21846u) >> 16u;
    const size_t m_loc = gid - ((c_idx << 3u) + (c_idx << 2u));
    const BallCubeCoord ball = ball_coord_from_cube(c_idx);

    const uint32_t tetra_hypot = egypt_345_hypot_u32(v_sum + f_sum, e_sum);
    const uint64_t lgz_tetra =
        (3ULL * static_cast<uint64_t>(v_sum)) +
        (4ULL * static_cast<uint64_t>(e_sum)) +
        (5ULL * static_cast<uint64_t>(f_sum)) +
        150ULL;

    const uint64_t ball_sig =
        (static_cast<uint64_t>(ball.hemisphere) << 12u) |
        (static_cast<uint64_t>(ball.radial_shell) << 8u) |
        (static_cast<uint64_t>(ball.local_cube) << 4u) |
        static_cast<uint64_t>(cube_anchor.data[m_loc & 7u] & 0x0Fu);

    const uint64_t lgz_ball =
        (3ULL * lgz_tetra) +
        (4ULL * ball_sig) +
        (5ULL * (lgz_tetra ^ ball_sig)) +
        150ULL;

    const uint16_t ball_phase = static_cast<uint16_t>((lgz_ball ^ (lgz_ball >> 16u)) & 0xFFFFu);
    return static_cast<uint16_t>(
        (slot_mask & 0x0Fu) ^
        sphere_phase16 ^
        static_cast<uint16_t>(tetra_hypot & 0xFFFFu) ^
        ball_phase
    );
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
    uint32_t& out_coupled_tag32,
    uint16_t sphere_phase16 = 0u
) noexcept {
    out_wire_bytes = 0u;
    out_raw_micro_bytes = 0u;
    out_stored_len_and_flags = 0u;
    out_coupled_tag32 = 0u;

    if (!slot_raw_slices || !slot_raw_lens || !icosa_120 || !out_wire) return false;
    if (slot_mask == 0u || (slot_mask & static_cast<uint16_t>(~ZVD_MICRO_FULL_SLOT_MASK)) != 0u) return false;
    if (slot_stride_bytes == 0u || slot_stride_bytes > ZVD_STELLA8_SLOT_BYTES) return false;

    static constexpr size_t kWorkCap = ZVD_MAX_MICRO_RAW_BYTES + 2048u;
    alignas(64) uint8_t buf_a[kWorkCap];
    alignas(64) uint8_t buf_b[kWorkCap];
    alignas(64) uint8_t len_table[ZVD_MICRO_LEN_TABLE_BYTES];

    size_t raw_total = 0u;
    uint32_t v_sum = 0u;
    uint32_t e_sum = 0u;
    uint32_t f_sum = 0u;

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
        if (s < 4u) {
            v_sum += static_cast<uint32_t>(slen);
        } else if (s < 10u) {
            e_sum += static_cast<uint32_t>(slen);
        } else {
            f_sum += static_cast<uint32_t>(slen);
        }
        const size_t t_off = static_cast<size_t>(s) << 1u;
        std::memcpy(len_table + t_off, &slen, sizeof(slen));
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

    const MicroTetraAnalysis analysis = analyze_micro_tetra(cur_ptr, cur_len, geo_id, &cube_anchor);
    if (analysis.egypt_resonance) {
        flags |= ZVD3_SLOT_FLAG_EGYPT345;
    }

    size_t lgz_len = 0u;
    if (analysis.try_lgz &&
        lgz345_encode_adaptive(cur_ptr, cur_len, next_ptr, kWorkCap, lgz_len) &&
        lgz_len > 0u && lgz_len < cur_len) {
        uint8_t* tmp_p = cur_ptr;
        cur_ptr = next_ptr;
        next_ptr = tmp_p;
        cur_len = lgz_len;
        flags |= ZVD3_SLOT_FLAG_LGZ345;
    }

    if (cur_len >= 16u && analysis.try_lz4) {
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

    const uint16_t coupled_sphere_mask = compute_ball_lgz345_sphere_mask(
        geo_id, slot_mask, sphere_phase16, v_sum, e_sum, f_sum, cube_anchor
    );

    uint64_t slot_k0 = 0ULL;
    uint64_t slot_k1 = 0ULL;
    derive_coupled_slot_state64(
        master_key,
        mode,
        geo_id,
        coupled_sphere_mask,
        verts_p5,
        slot_k0,
        slot_k1
    );

    std::memcpy(out_wire, len_table, ZVD_MICRO_LEN_TABLE_BYTES);
    uint8_t* body_dst = out_wire + ZVD_MICRO_LEN_TABLE_BYTES;
    std::memcpy(body_dst, cur_ptr, cur_len);
    wave64_huygens_lehmer_crypt_buffer(
        body_dst,
        cur_len,
        slot_k0,
        slot_k1,
        static_cast<uint16_t>(geo_id ^ sphere_phase16),
        true
    );

    const uint32_t stored_len_flags =
        (static_cast<uint32_t>(cur_len) & ZVD3_SLOT_SIZE_MASK) | (flags & ZVD3_SLOT_FLAGS_MASK);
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

// === END OF SECTION 6.2.1 ===
} namespace ZvdNestedCodecDetail {
// =====================================================================
// SECTION 6.2.2: BALL B^3 + LGZ 3-4-5 MICRO UNPACK (ZERO-HEAP)
// =====================================================================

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
    bool* out_tag_valid,
    uint16_t sphere_phase16 = 0u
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

    uint16_t parsed_lens[ZVD_MICRO_SLOTS_COUNT]{};
    uint32_t v_sum = 0u;
    uint32_t e_sum = 0u;
    uint32_t f_sum = 0u;

    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
        uint16_t slen = 0u;
        const size_t t_off = static_cast<size_t>(s) << 1u;
        std::memcpy(&slen, wire_blob + t_off, sizeof(slen));
        if ((slot_mask & static_cast<uint16_t>(1u << s)) == 0u && slen != 0u) {
            return false;
        }
        parsed_lens[s] = slen;
        if (s < 4u) {
            v_sum += static_cast<uint32_t>(slen);
        } else if (s < 10u) {
            e_sum += static_cast<uint32_t>(slen);
        } else {
            f_sum += static_cast<uint32_t>(slen);
        }
    }

    static constexpr size_t kWorkCap = ZVD_MAX_MICRO_RAW_BYTES + 2048u;
    alignas(64) uint8_t buf_a[kWorkCap];
    alignas(64) uint8_t buf_b[kWorkCap];

    int8_t verts_p5[4]{0, 0, 0, 0};
    unpack_vertices_base5(vertex_base5_code, verts_p5);

    const uint16_t coupled_sphere_mask = compute_ball_lgz345_sphere_mask(
        geo_id, slot_mask, sphere_phase16, v_sum, e_sum, f_sum, cube_anchor
    );

    uint64_t slot_k0 = 0ULL;
    uint64_t slot_k1 = 0ULL;
    derive_coupled_slot_state64(
        master_key,
        mode,
        geo_id,
        coupled_sphere_mask,
        verts_p5,
        slot_k0,
        slot_k1
    );

    uint8_t* cur_ptr = buf_a;
    uint8_t* next_ptr = buf_b;
    size_t cur_len = body_len;
    std::memcpy(cur_ptr, wire_blob + ZVD_MICRO_LEN_TABLE_BYTES, body_len);
    wave64_huygens_lehmer_crypt_buffer(
        cur_ptr,
        cur_len,
        slot_k0,
        slot_k1,
        static_cast<uint16_t>(geo_id ^ sphere_phase16),
        false
    );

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
        const uint16_t slen = parsed_lens[s];
        out_slot_lens[s] = slen;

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
        if (static_cast<size_t>(slen) < ZVD_STELLA8_SLOT_BYTES) {
            std::memset(
                out_slot_slices[s] + static_cast<size_t>(slen),
                0,
                ZVD_STELLA8_SLOT_BYTES - static_cast<size_t>(slen)
            );
        }
    }

    return (cursor == cur_len);
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 6.2.2 ===
// =====================================================================
// SECTION 7.1: PARALLEL / SERIAL MACRO-CELL ENCODER (.ZVD3, BALL B^3)
// Zavodyuk 62-63-64 Resonance Method (c) Vladimir Zavodyuk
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

    const uint64_t root_hash64 = zvd_fast_hash64(data, len);
    out_cell.root_hash64 = root_hash64;

    uint64_t key_seed = root_hash64 ^
        (static_cast<uint64_t>(ZvdNestedCodecDetail::ZVD_CODEC_FACT_2) << 0u)  ^
        (static_cast<uint64_t>(ZvdNestedCodecDetail::ZVD_CODEC_FACT_3) << 8u)  ^
        (static_cast<uint64_t>(ZvdNestedCodecDetail::ZVD_CODEC_FACT_4) << 16u) ^
        (static_cast<uint64_t>(ZvdNestedCodecDetail::ZVD_CODEC_FACT_5) << 24u) ^
        (static_cast<uint64_t>(ZvdNestedCodecDetail::ZVD_CODEC_S5_BASE) << 32u);

    if (master_key && master_key[0] != '\0') {
        size_t k_idx = 0u;
        while (master_key[k_idx] != '\0') {
            uint64_t kw = 0ULL;
            size_t c = 0u;
            while (c < 8u && master_key[k_idx + c] != '\0') {
                ++c;
            }
            std::memcpy(&kw, master_key + k_idx, c);
            key_seed = ZvdNestedCodecDetail::horner_step_s5(
                key_seed, kw ^ static_cast<uint64_t>(k_idx));
            k_idx += c;
        }
    }

    uint64_t h_acc = ZvdNestedCodecDetail::horner_step_s5(key_seed, static_cast<uint64_t>(len));
    const size_t total_words = len >> 3u;
    static constexpr size_t kSampleWords = 64u;
    size_t b_idx = 0u;

    for (size_t s = 0u; s < kSampleWords; ++s) {
        uint64_t w = root_hash64 ^ (static_cast<uint64_t>(s + 1u) * 0x9E3779B97F4A7C15ULL);
        if (total_words > 0u) {
            const size_t w_idx = (s * total_words) >> 6u;
            std::memcpy(&w, data + (w_idx << 3u), 8u);
        } else {
            w ^= static_cast<uint64_t>(data[b_idx]) << ((s & 7u) * 8u);
            ++b_idx;
            if (b_idx == len) b_idx = 0u;
        }
        h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, w ^ static_cast<uint64_t>(s));
    }

    ZVD_Monolith334 mono{};
    for (size_t i = 0u; i < 166u; ++i) {
        h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, root_hash64 ^ static_cast<uint64_t>(i));
        const uint32_t r1 = static_cast<uint32_t>(h_acc & 0xFFFFu);
        const uint32_t q1 = (r1 * 525u) >> 16u;
        uint32_t m1 = r1 - (q1 * 125u);
        if (m1 >= 125u) m1 -= 125u;
        mono.face_packed[i] = static_cast<uint8_t>(m1);

        h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, h_acc ^ static_cast<uint64_t>(i * 131u + 7u));
        const uint32_t r2 = static_cast<uint32_t>(h_acc & 0xFFFFu);
        const uint32_t q2 = (r2 * 525u) >> 16u;
        uint32_t m2 = r2 - (q2 * 125u);
        if (m2 >= 125u) m2 -= 125u;
        mono.vertex_packed[i] = static_cast<uint8_t>(m2);
    }

    h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, static_cast<uint64_t>(len) ^ 0xA5A5A5A5A5A5A5A5ULL);
    const uint32_t r25_f = static_cast<uint32_t>(h_acc & 0xFFu);
    const uint32_t q25_f = (r25_f * 2622u) >> 16u;
    uint32_t m25_f = r25_f - (q25_f * 25u);
    if (m25_f >= 25u) m25_f -= 25u;
    mono.face_packed[166] = static_cast<uint8_t>(m25_f);

    h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, key_seed ^ 0x5A5A5A5A5A5A5A5AULL);
    const uint32_t r25_v = static_cast<uint32_t>(h_acc & 0xFFu);
    const uint32_t q25_v = (r25_v * 2622u) >> 16u;
    uint32_t m25_v = r25_v - (q25_v * 25u);
    if (m25_v >= 25u) m25_v -= 25u;
    mono.vertex_packed[166] = static_cast<uint8_t>(m25_v);

    out_cell.root_monolith = mono;

    auto mod5_u32 = [](uint32_t x) noexcept -> int {
        const uint32_t q = (x * 205u) >> 10u;
        return static_cast<int>(x - ((q << 2u) + q));
    };

    uint64_t x5 = (h_acc >> 8u);
    x5 = (x5 >> 32u) + (x5 & 0xFFFFFFFFULL);
    x5 = (x5 >> 16u) + (x5 & 0xFFFFULL);
    const uint32_t v5 = static_cast<uint32_t>((x5 >> 8u) + (x5 & 0xFFULL));
    const int rem5 = mod5_u32(v5);
    out_cell.root_gl_invariant = zvd_lukasiewicz_clamp(static_cast<int8_t>(rem5 - 2));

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
            180u,
            out_cell.root_gl_invariant,
            ZvdSphereDomain::AUTO
        );
        out_cell.router_sector_id = rc.sector_id;
        out_cell.router_shell_id = rc.shell_id;

        uint8_t nbs[3]{0u, 0u, 0u};
        ZvdSphericalDetail::zvd_c120_neighbors(rc.sector_id, nbs);
        out_cell.router_petal5[0] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(static_cast<uint32_t>(rc.sector_id)) - 2));
        out_cell.router_petal5[1] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(static_cast<uint32_t>(nbs[0])) - 2));
        out_cell.router_petal5[2] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(static_cast<uint32_t>(nbs[1])) - 2));
        out_cell.router_petal5[3] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(static_cast<uint32_t>(nbs[2])) - 2));
        out_cell.router_petal5[4] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(static_cast<uint32_t>(rc.shell_id)) - 2));
    }
#else
    {
        const uint64_t h = out_cell.root_hash64;
        const unsigned sec = static_cast<unsigned>((static_cast<uint32_t>(h ^ (h >> 17)) & 0xFFFFU) * 120U) >> 16;
        const unsigned shl = static_cast<unsigned>((h >> 33) & 0x0Fu);
        out_cell.router_sector_id = static_cast<uint8_t>(sec);
        out_cell.router_shell_id = static_cast<uint8_t>(shl);

        uint32_t s0 = static_cast<uint32_t>(sec);
        uint32_t s1 = s0 + 1u;
        if (s1 >= 120u) s1 -= 120u;
        uint32_t s2 = s0 + 2u;
        if (s2 >= 120u) s2 -= 120u;
        uint32_t s3 = s0 + 3u;
        if (s3 >= 120u) s3 -= 120u;

        out_cell.router_petal5[0] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(s0) - 2));
        out_cell.router_petal5[1] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(s1) - 2));
        out_cell.router_petal5[2] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(s2) - 2));
        out_cell.router_petal5[3] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(s3) - 2));
        out_cell.router_petal5[4] = zvd_lukasiewicz_clamp(static_cast<int8_t>(mod5_u32(static_cast<uint32_t>(shl)) - 2));
    }
#endif

    const size_t max_micro_capacity = (out_cell.l3_micros * ZVD_MICRO_SLOTS_COUNT) * out_cell.slot_bytes;
    if (len > max_micro_capacity) {
        return false;
    }

    const size_t per_micro_cap = ZVD_MICRO_SLOTS_COUNT * out_cell.slot_bytes;
    if (per_micro_cap == 0u) return false;

    const size_t num_m = len + per_micro_cap - 1u;
    size_t total_micros_needed = 0u;
    if (per_micro_cap == ZVD_MICRO_SLOTS_COUNT * ZVD_STELLA8_SLOT_BYTES) {
        const size_t q = ((num_m >> 10u) * 9363u) >> 16u;
        total_micros_needed = q + ((num_m >= (q + 1u) * per_micro_cap) ? 1u : 0u);
    } else if (per_micro_cap == ZVD_MICRO_SLOTS_COUNT * ZVD_EDGE12_SLOT_BYTES) {
        const size_t q = ((num_m >> 7u) * 1873u) >> 16u;
        total_micros_needed = q + ((num_m >= (q + 1u) * per_micro_cap) ? 1u : 0u);
    } else {
        size_t acc_m = 0u;
        while (acc_m + per_micro_cap <= num_m) {
            ++total_micros_needed;
            acc_m += per_micro_cap;
        }
    }

    if (total_micros_needed == 0u || total_micros_needed > out_cell.l3_micros) {
        return false;
    }

    const size_t micros_per_cube = (mode == ZvdCodecTopologyMode::STELLA_8_VERT)
        ? ZVD_STELLA8_MICROS_PER_CUBE
        : ZVD_EDGE12_MICROS_PER_CUBE;
    const size_t num_c = total_micros_needed + micros_per_cube - 1u;
    size_t active_cubes = 0u;
    if (micros_per_cube == 12u) {
        active_cubes = ((num_c >> 2u) * 21846u) >> 16u;
        if ((active_cubes + 1u) * 12u <= num_c) ++active_cubes;
    } else if (micros_per_cube == 6u) {
        active_cubes = ((num_c >> 1u) * 21846u) >> 16u;
        if ((active_cubes + 1u) * 6u <= num_c) ++active_cubes;
    } else {
        size_t acc_c = 0u;
        while (acc_c + micros_per_cube <= num_c) {
            ++active_cubes;
            acc_c += micros_per_cube;
        }
    }

    if (active_cubes == 0u || active_cubes > out_cell.l2_cubes || active_cubes > ZVD_EDGE12_L2_CUBES) {
        return false;
    }

    const size_t active_slot_bytes = (mode == ZvdCodecTopologyMode::STELLA_8_VERT)
        ? static_cast<size_t>(ZVD_STELLA8_SLOT_BYTES)
        : static_cast<size_t>(ZVD_EDGE12_SLOT_BYTES);
    const size_t kPerMicroMaxWire =
        static_cast<size_t>(ZVD_MICRO_LEN_TABLE_BYTES) +
        (static_cast<size_t>(ZVD_MICRO_SLOTS_COUNT) * active_slot_bytes) +
        256u;
    const size_t raw_cube_stride = micros_per_cube * kPerMicroMaxWire;
    const size_t kCubeScratchStride = (raw_cube_stride + 63u) & ~static_cast<size_t>(63u);

    if (active_cubes * kCubeScratchStride > out_cell.payload_arena.size()) {
        return false;
    }

    out_cell.ball_active_shells = static_cast<uint8_t>(
        ZvdNestedCodecDetail::ball_active_shells_from_cubes(active_cubes));
    out_cell.active_cube_count = active_cubes;
    out_cell.active_micro_count = total_micros_needed;

    alignas(64) std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_wire_lens{};
    alignas(64) std::array<uint8_t, ZVD_EDGE12_L2_CUBES> cube_ok{};
    alignas(64) std::array<CubeLevel2Anchor, ZVD_EDGE12_L2_CUBES> staged_cubes;
    alignas(64) std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> staged_dir;

    for (size_t c = 0u; c < active_cubes; ++c) {
        cube_wire_lens[c] = 0u;
        cube_ok[c] = 1u;
    }

    const int active_cubes_i = static_cast<int>(active_cubes);
    uint8_t* const arena_base_ptr = out_cell.payload_arena.data();

#ifdef _OPENMP
#pragma omp parallel for schedule(static) if(active_cubes >= 2)
#endif
    for (int ci = 0; ci < active_cubes_i; ++ci) {
        const size_t c = static_cast<size_t>(ci);
        const size_t micro_start = (micros_per_cube == 12u)
            ? ((c << 3u) + (c << 2u))
            : ((micros_per_cube == 6u) ? ((c << 2u) + (c << 1u)) : (c * micros_per_cube));
        const size_t micro_end_raw = micro_start + micros_per_cube;
        const size_t micro_end = (micro_end_raw < total_micros_needed) ? micro_end_raw : total_micros_needed;

        const size_t cube_data_off = micro_start * per_micro_cap;
        const size_t cube_span_cap = micros_per_cube * per_micro_cap;
        const size_t cube_data_len = (cube_data_off < len)
            ? std::min<size_t>(cube_span_cap, len - cube_data_off)
            : 0u;

        CubeLevel2Anchor local_cube{};
        ZvdNestedCodecDetail::build_cube_anchor_14(
            (cube_data_len > 0u) ? (data + cube_data_off) : nullptr,
            cube_data_len,
            out_cell.icosa_anchor_120.data(),
            static_cast<uint16_t>(c),
            local_cube
        );

        const size_t raw_sec = static_cast<size_t>(out_cell.router_sector_id) + (c * 23u);
        const size_t q120 = (raw_sec * 2185u) >> 18u;
        const uint8_t c_sec = static_cast<uint8_t>(raw_sec - (q120 * 120u));
        const uint32_t h345_cube = ZvdNestedCodecDetail::egypt_345_hypot_u32(
            static_cast<uint32_t>(c_sec),
            static_cast<uint32_t>(out_cell.router_shell_id)
        );

        uint16_t cube_sphere_phase16 = 0u;
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        const ZvdSphericalDetail::SphereNodeQ15 c_node = ZvdSphericalDetail::zvd_c120_node_q15(c_sec);
        const uint8_t c_mod = static_cast<uint8_t>(
            (((static_cast<int>(c_node.x) + static_cast<int>(c_node.y) + static_cast<int>(c_node.z)) >> 8) & 0xFF));
        const uint8_t cube_mix = static_cast<uint8_t>(c_mod ^ static_cast<uint8_t>(h345_cube & 0xFFu));
        for (size_t k = 0u; k < ZVD_CUBE_ANCHOR_BYTES; ++k) {
            local_cube.data[k] ^= static_cast<uint8_t>((cube_mix + static_cast<uint8_t>(k)) & 0xFFu);
        }
#else
        const uint8_t cube_mix = static_cast<uint8_t>(h345_cube & 0xFFu);
        for (size_t k = 0u; k < ZVD_CUBE_ANCHOR_BYTES; ++k) {
            local_cube.data[k] ^= static_cast<uint8_t>((cube_mix + static_cast<uint8_t>(k)) & 0xFFu);
        }
#endif
        cube_sphere_phase16 = static_cast<uint16_t>(
            (static_cast<uint16_t>(out_cell.router_shell_id & 0x0Fu) << 12u) |
            (static_cast<uint16_t>(c_sec & 0x7Fu) << 5u) |
            (static_cast<uint16_t>(static_cast<uint8_t>(out_cell.root_gl_invariant + 2)) & 0x1Fu)
        );
        staged_cubes[c] = local_cube;

        std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_MICROS_PER_CUBE> local_dir{};
        uint8_t* cube_buf_base = arena_base_ptr + (c * kCubeScratchStride);
        size_t cube_cursor = 0u;
        const size_t slot_b = out_cell.slot_bytes;

        for (size_t m = micro_start; m < micro_end; ++m) {
            const size_t local_m = m - micro_start;
            const uint16_t geo_id = static_cast<uint16_t>(m);

            int8_t vp[4]{0, 0, 0, 0};
            ZvdNestedCodecDetail::derive_4_vertices_ball_cube_p5(
                out_cell.root_monolith,
                staged_cubes[c],
                geo_id,
                vp
            );
            const uint16_t v_code = ZvdNestedCodecDetail::pack_vertices_base5(vp[0], vp[1], vp[2], vp[3]);

            alignas(64) uint8_t slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES];
            uint16_t lens[ZVD_MICRO_SLOTS_COUNT]{};
            uint16_t mask = 0u;

            const size_t m_base_off = m * per_micro_cap;
            size_t m_rem = (m_base_off < len) ? (len - m_base_off) : 0u;
            if (m_rem > per_micro_cap) m_rem = per_micro_cap;

            if (m_rem == per_micro_cap) {
                mask = ZVD_MICRO_FULL_SLOT_MASK;
                if (slot_b == ZVD_STELLA8_SLOT_BYTES) {
                    std::memcpy(slices[0], data + m_base_off, per_micro_cap);
                    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
                        lens[s] = static_cast<uint16_t>(ZVD_STELLA8_SLOT_BYTES);
                    }
                } else {
                    const uint8_t* src_ptr = data + m_base_off;
                    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
                        std::memcpy(slices[s], src_ptr, slot_b);
                        lens[s] = static_cast<uint16_t>(slot_b);
                        src_ptr += slot_b;
                    }
                }
            } else {
                size_t m_pos = 0u;
                for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
                    if (m_pos < m_rem) {
                        const size_t avail = m_rem - m_pos;
                        const size_t copy_len = (avail >= slot_b) ? slot_b : avail;
                        std::memcpy(slices[s], data + m_base_off + m_pos, copy_len);
                        lens[s] = static_cast<uint16_t>(copy_len);
                        mask = static_cast<uint16_t>(mask | static_cast<uint16_t>(1u << s));
                        m_pos += copy_len;
                    } else {
                        lens[s] = 0u;
                    }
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
                slot_b,
                out_cell.icosa_anchor_120.data(),
                local_cube,
                cube_buf_base + cube_cursor,
                kCubeScratchStride - cube_cursor,
                wire_bytes,
                raw_micro_u16,
                stored_len_flags,
                coupled_tag32,
                cube_sphere_phase16
            );

            if (!packed || wire_bytes == 0u) {
                cube_ok[c] = 0u;
                break;
            }

            MicroTetraDirectoryEntry dir_ent{};
            dir_ent.geo_id = geo_id;
            dir_ent.vertex_base5_code = v_code;
            dir_ent.slot_mask = mask;
            dir_ent.raw_micro_bytes = raw_micro_u16;
            dir_ent.stored_len_and_flags = stored_len_flags;
            dir_ent.coupled_micro_tag32 = coupled_tag32;
            dir_ent.file_offset = static_cast<uint32_t>(cube_cursor);
            local_dir[local_m] = dir_ent;

            cube_cursor += wire_bytes;
        }

        if (cube_ok[c] != 0u) {
            for (size_t m = micro_start; m < micro_end; ++m) {
                staged_dir[m] = local_dir[m - micro_start];
            }
        }
        cube_wire_lens[c] = cube_cursor;
    }

    out_cell.payload_used = 0u;
    for (size_t c = 0u; c < active_cubes; ++c) {
        if (cube_ok[c] == 0u) {
            return false;
        }
        const size_t c_wire_len = cube_wire_lens[c];
        const size_t cube_arena_base = out_cell.payload_used;
        const size_t cube_stride_off = c * kCubeScratchStride;

        if (cube_arena_base + c_wire_len > out_cell.payload_arena.size()) {
            return false;
        }

        out_cell.cubes[c] = staged_cubes[c];

        if (c_wire_len > 0u) {
            if (cube_stride_off + c_wire_len > out_cell.payload_arena.size()) {
                return false;
            }
            if (cube_arena_base != cube_stride_off) {
                std::memmove(
                    arena_base_ptr + cube_arena_base,
                    arena_base_ptr + cube_stride_off,
                    c_wire_len
                );
            }
        }

        const size_t micro_start = (micros_per_cube == 12u)
            ? ((c << 3u) + (c << 2u))
            : ((micros_per_cube == 6u) ? ((c << 2u) + (c << 1u)) : (c * micros_per_cube));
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
// SECTION 7.2: MACRO-CELL DECODER & LGZ 3-4-5 RESONANCE SCORING
// =====================================================================

namespace ZvdNestedCodecDetail {

inline uint64_t isqrt64_egypt(uint64_t n) noexcept {
    if (n == 0ULL) return 0ULL;
    if (n <= 3ULL) return 1ULL;
    unsigned msb = 0u;
    uint64_t tmp = n;
    while (tmp > 1ULL) {
        tmp >>= 1u;
        ++msb;
    }
    const uint64_t hi = 1ULL << ((msb >> 1u) + 1u);
    const uint64_t lo = 1ULL << (msb >> 1u);
    const uint64_t approx_a = hi + (lo >> 1u);
    const uint64_t approx_b = ((hi * 7ULL) + (lo * 5ULL)) >> 3u;
    uint64_t x = (approx_a >= approx_b) ? approx_a : approx_b;
    if (x == 0ULL) x = 1ULL;
    for (int iter = 0; iter < 8; ++iter) {
        const uint64_t q = (x > 0ULL) ? (n >> ((x >= 2ULL) ? 0u : 0u)) : 0ULL;
        (void)q;
        uint64_t lo_b = 1ULL;
        uint64_t hi_b = (x < (1ULL << 32u)) ? (x + 1ULL) : (1ULL << 32u);
        while (lo_b < hi_b) {
            const uint64_t mid = (lo_b + hi_b + 1ULL) >> 1u;
            if (mid <= (n >> 1u) && (mid * mid) <= n) {
                lo_b = mid;
            } else {
                hi_b = mid - 1ULL;
            }
        }
        x = lo_b;
        break;
    }
    return x;
}

inline uint64_t lgz345_step64(uint64_t acc, uint64_t w) noexcept {
    const uint64_t mix = (3ULL * acc) + (4ULL * w) + (5ULL * (acc ^ w)) + 150ULL;
    const uint64_t r6  = (mix << 6) | (mix >> 58);
    const uint64_t r24 = ((w ^ mix) << 24) | ((w ^ mix) >> 40);
    const uint64_t r56 = ((acc ^ mix) << 56) | ((acc ^ mix) >> 8);
    return r6 ^ r24 ^ r56;
}

} // namespace ZvdNestedCodecDetail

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

    const size_t active_cubes = cell.active_cube_count;
    const size_t active_micros = cell.active_micro_count;
    const size_t micros_per_cube = (cell.mode == ZvdCodecTopologyMode::STELLA_8_VERT)
        ? ZVD_STELLA8_MICROS_PER_CUBE
        : ZVD_EDGE12_MICROS_PER_CUBE;

    alignas(64) std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_dst_offset;
    alignas(64) std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_dst_bytes;

    size_t running_raw = 0u;
    for (size_t c = 0u; c < active_cubes; ++c) {
        cube_dst_offset[c] = running_raw;
        const size_t m_start = (micros_per_cube == 12u)
            ? ((c << 3u) + (c << 2u))
            : ((micros_per_cube == 6u) ? ((c << 2u) + (c << 1u)) : (c * micros_per_cube));
        const size_t m_end_raw = m_start + micros_per_cube;
        const size_t m_end = (m_end_raw < active_micros) ? m_end_raw : active_micros;

        size_t c_raw = 0u;
        for (size_t m = m_start; m < m_end; ++m) {
            size_t mapped_c = 0u;
            if (micros_per_cube == 12u) {
                mapped_c = ((m >> 2u) * 21846u) >> 16u;
            } else if (micros_per_cube == 6u) {
                mapped_c = ((m >> 1u) * 21846u) >> 16u;
            } else {
                size_t tmp_m = m;
                while (tmp_m >= micros_per_cube) {
                    tmp_m -= micros_per_cube;
                    ++mapped_c;
                }
            }
            (void)mapped_c;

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
#pragma omp parallel for schedule(static) if(active_cubes >= 2)
#endif
    for (int ci = 0; ci < active_cubes_i; ++ci) {
        if (!all_ok.load(std::memory_order_relaxed)) {
            continue;
        }

        const size_t c = static_cast<size_t>(ci);
        const size_t m_start = (micros_per_cube == 12u)
            ? ((c << 3u) + (c << 2u))
            : ((micros_per_cube == 6u) ? ((c << 2u) + (c << 1u)) : (c * micros_per_cube));
        const size_t m_end_raw = m_start + micros_per_cube;
        const size_t m_end = (m_end_raw < active_micros) ? m_end_raw : active_micros;

        size_t local_out_pos = cube_dst_offset[c];
        const size_t local_limit = cube_dst_offset[c] + cube_dst_bytes[c];
        const CubeLevel2Anchor local_cube = cell.cubes[c];

        const size_t raw_sec = static_cast<size_t>(cell.router_sector_id) + (c * 23u);
        const size_t q120 = (raw_sec * 2185u) >> 18u;
        const uint8_t c_sec = static_cast<uint8_t>(raw_sec - (q120 * 120u));

        const uint16_t cube_sphere_phase16 = static_cast<uint16_t>(
            (static_cast<uint16_t>(cell.router_shell_id & 0x0Fu) << 12u) |
            (static_cast<uint16_t>(c_sec & 0x7Fu) << 5u) |
            (static_cast<uint16_t>(static_cast<uint8_t>(cell.root_gl_invariant + 2)) & 0x1Fu)
        );

        for (size_t m = m_start; m < m_end; ++m) {
            const MicroTetraDirectoryEntry& dir_ent = cell.directory[m];
            const size_t body_len = static_cast<size_t>(dir_ent.stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
            const size_t wire_len = ZVD_MICRO_LEN_TABLE_BYTES + body_len;
            const size_t f_off = static_cast<size_t>(dir_ent.file_offset);

            alignas(64) uint8_t out_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES];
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
                &tag_valid,
                cube_sphere_phase16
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

    uint64_t acc_f_a = 0x9E3779B97F4A7C15ULL;
    uint64_t acc_f_b = 0xC2B2AE3D27D4EB4FULL;
    uint64_t acc_v_a = 0x165667B19E3779F9ULL;
    uint64_t acc_v_b = 0x85EBCA77C2B2AE63ULL;

    for (size_t w = 0u; w < 20u; ++w) {
        const size_t off = w << 3u;
        uint64_t fa_w = 0ULL;
        uint64_t fb_w = 0ULL;
        uint64_t va_w = 0ULL;
        uint64_t vb_w = 0ULL;
        std::memcpy(&fa_w, cell_monolith.face_packed + off, sizeof(fa_w));
        std::memcpy(&fb_w, query_monolith.face_packed + off, sizeof(fb_w));
        std::memcpy(&va_w, cell_monolith.vertex_packed + off, sizeof(va_w));
        std::memcpy(&vb_w, query_monolith.vertex_packed + off, sizeof(vb_w));

        acc_f_a = ZvdNestedCodecDetail::lgz345_step64(acc_f_a, fa_w);
        acc_f_b = ZvdNestedCodecDetail::lgz345_step64(acc_f_b, fb_w);
        acc_v_a = ZvdNestedCodecDetail::lgz345_step64(acc_v_a, va_w);
        acc_v_b = ZvdNestedCodecDetail::lgz345_step64(acc_v_b, vb_w);

        const uint64_t cross_f = acc_f_a ^ acc_f_b;
        const uint64_t cross_v = acc_v_a ^ acc_v_b;

        const uint64_t af0 = acc_f_a & 0x00FF00FF00FF00FFULL;
        const uint64_t bf0 = acc_f_b & 0x00FF00FF00FF00FFULL;
        const uint64_t cf0 = cross_f & 0x00FF00FF00FF00FFULL;

        const uint64_t af1 = (acc_f_a >> 8u) & 0x00FF00FF00FF00FFULL;
        const uint64_t bf1 = (acc_f_b >> 8u) & 0x00FF00FF00FF00FFULL;
        const uint64_t cf1 = (cross_f >> 8u) & 0x00FF00FF00FF00FFULL;

        const uint64_t av0 = acc_v_a & 0x00FF00FF00FF00FFULL;
        const uint64_t bv0 = acc_v_b & 0x00FF00FF00FF00FFULL;
        const uint64_t cv0 = cross_v & 0x00FF00FF00FF00FFULL;

        const uint64_t av1 = (acc_v_a >> 8u) & 0x00FF00FF00FF00FFULL;
        const uint64_t bv1 = (acc_v_b >> 8u) & 0x00FF00FF00FF00FFULL;
        const uint64_t cv1 = (cross_v >> 8u) & 0x00FF00FF00FF00FFULL;

        dot += static_cast<int64_t>(
            (((af0 * bf0) + ((cf0 * cf0) >> 4u)) >> 48u) +
            (((af1 * bf1) + ((cf1 * cf1) >> 4u)) >> 48u) +
            (((av0 * bv0) + ((cv0 * cv0) >> 4u)) >> 48u) +
            (((av1 * bv1) + ((cv1 * cv1) >> 4u)) >> 48u)
        );
        norm_a += static_cast<int64_t>(
            (((af0 * af0) + ((cf0 * cf0) >> 5u)) >> 48u) +
            (((af1 * af1) + ((cf1 * cf1) >> 5u)) >> 48u) +
            (((av0 * av0) + ((cv0 * cv0) >> 5u)) >> 48u) +
            (((av1 * av1) + ((cv1 * cv1) >> 5u)) >> 48u)
        );
        norm_b += static_cast<int64_t>(
            (((bf0 * bf0) + ((cf0 * cf0) >> 5u)) >> 48u) +
            (((bf1 * bf1) + ((cf1 * cf1) >> 5u)) >> 48u) +
            (((bv0 * bv0) + ((cv0 * cv0) >> 5u)) >> 48u) +
            (((bv1 * bv1) + ((cv1 * cv1) >> 5u)) >> 48u)
        );
    }

    int8_t cf_tri[3]{0, 0, 0};
    int8_t df_tri[3]{0, 0, 0};
    int8_t cv_tri[3]{0, 0, 0};
    int8_t dv_tri[3]{0, 0, 0};

    for (size_t i = 160u; i < 166u; ++i) {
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
        const uint64_t ua = static_cast<uint64_t>(norm_a);
        const uint64_t ub = static_cast<uint64_t>(norm_b);

        unsigned shift_pairs = 0u;
        uint64_t sa = ua;
        uint64_t sb = ub;
        while ((sa > 0xFFFFFFFFULL || sb > 0xFFFFFFFFULL) && shift_pairs < 32u) {
            sa >>= 1u;
            sb >>= 1u;
            ++shift_pairs;
        }
        const uint64_t denom_scaled = ZvdNestedCodecDetail::isqrt64_egypt(sa * sb);
        const uint64_t denom_u64 = (denom_scaled << shift_pairs);
        if (denom_u64 > 0ULL) {
            base_sim = static_cast<double>(dot) / static_cast<double>(denom_u64);
        }
    }

    const int inv_diff = std::abs(static_cast<int>(cell_gl_inv) - static_cast<int>(query_gl_inv));
    const double inv_bonus = (inv_diff <= 16)
        ? (1.0 - (static_cast<double>(inv_diff) * 0.0625))
        : 0.0;
    return 0.85 * base_sim + 0.15 * inv_bonus;
}

// === END OF SECTION 7.2 ===
// === END OF SECTION 7 ===
// =====================================================================
// SECTION 8: DISK CONTAINER FORMAT (.ZVD3) & PERSISTENCE
// =====================================================================

static constexpr uint32_t ZVD3_DISK_MAGIC = 0x3344565Au; // "ZVD3" little-endian
static constexpr uint16_t ZVD3_DISK_VERSION = 3u;
static constexpr uint64_t ZVD3_MAX_DISK_FILE_BYTES =
    static_cast<uint64_t>(ZVD_MAX_MACRO_CELL_BYTES) + 262144ULL;

namespace ZvdNestedCodecDetail {

inline uint64_t compute_disk_header_hash64(const MacroCellDiskHeader& hdr) noexcept {
    MacroCellDiskHeader copy = hdr;
    copy.header_hash64 = 0ULL;
    return zvd_fast_hash64(reinterpret_cast<const uint8_t*>(&copy), sizeof(MacroCellDiskHeader));
}

inline bool write_exact_at(int fd, uint64_t offset, const uint8_t* src, size_t len) noexcept {
    if (fd < 0 || (!src && len > 0u)) return false;
    size_t done = 0u;
    while (done < len) {
#if defined(_WIN32)
        const _off_t cur_off = static_cast<_off_t>(offset + static_cast<uint64_t>(done));
        if (::_lseek(fd, cur_off, SEEK_SET) < 0) return false;
        const unsigned int chunk = static_cast<unsigned int>(
            std::min<size_t>(len - done, 1u << 20)
        );
        const int n = ::_write(fd, src + done, chunk);
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
#else
        const off_t cur_off = static_cast<off_t>(offset + static_cast<uint64_t>(done));
        const size_t chunk = std::min<size_t>(len - done, 1u << 20);
        const ssize_t n = ::pwrite(fd, src + done, chunk, cur_off);
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
#endif
    }
    return true;
}

inline bool read_exact_at(int fd, uint64_t offset, uint8_t* dst, size_t len) noexcept {
    if (fd < 0 || (!dst && len > 0u)) return false;
    size_t done = 0u;
    while (done < len) {
#if defined(_WIN32)
        const _off_t cur_off = static_cast<_off_t>(offset + static_cast<uint64_t>(done));
        if (::_lseek(fd, cur_off, SEEK_SET) < 0) return false;
        const unsigned int chunk = static_cast<unsigned int>(
            std::min<size_t>(len - done, 1u << 20)
        );
        const int n = ::_read(fd, dst + done, chunk);
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
#else
        const off_t cur_off = static_cast<off_t>(offset + static_cast<uint64_t>(done));
        const size_t chunk = std::min<size_t>(len - done, 1u << 20);
        const ssize_t n = ::pread(fd, dst + done, chunk, cur_off);
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
#endif
    }
    return true;
}

inline bool read_and_verify_header(int fd, uint64_t file_size, MacroCellDiskHeader& out_hdr) noexcept {
    out_hdr = MacroCellDiskHeader{};
    if (file_size < sizeof(MacroCellDiskHeader) || file_size > ZVD3_MAX_DISK_FILE_BYTES) {
        return false;
    }

    MacroCellDiskHeader hdr{};
    if (!read_exact_at(fd, 0ULL, reinterpret_cast<uint8_t*>(&hdr), sizeof(MacroCellDiskHeader))) {
        return false;
    }

    if (hdr.magic != ZVD3_DISK_MAGIC || hdr.version != ZVD3_DISK_VERSION) {
        return false;
    }

    const uint64_t expected_hdr_hash = compute_disk_header_hash64(hdr);
    if (hdr.header_hash64 != expected_hdr_hash) {
        return false;
    }

    if (hdr.raw_payload_bytes == 0ULL ||
        hdr.raw_payload_bytes > ZVD3_MAX_DISK_FILE_BYTES ||
        hdr.packed_payload_bytes > ZVD3_MAX_DISK_FILE_BYTES) {
        return false;
    }

    if (hdr.active_cube_count == 0ULL || hdr.active_cube_count > static_cast<uint64_t>(ZVD_EDGE12_L2_CUBES) ||
        hdr.active_micro_count == 0ULL || hdr.active_micro_count > static_cast<uint64_t>(ZVD_EDGE12_L3_MICROS)) {
        return false;
    }

    const uint64_t cubes_bytes = hdr.active_cube_count * static_cast<uint64_t>(sizeof(CubeLevel2Anchor));
    const uint64_t dir_bytes = hdr.active_micro_count * static_cast<uint64_t>(sizeof(MicroTetraDirectoryEntry));
    if (hdr.cubes_offset < sizeof(MacroCellDiskHeader) ||
        hdr.directory_offset < hdr.cubes_offset + cubes_bytes ||
        hdr.payload_base_offset < hdr.directory_offset + dir_bytes ||
        hdr.payload_base_offset + hdr.packed_payload_bytes > file_size) {
        return false;
    }

    out_hdr = hdr;
    return true;
}

inline void build_content_zvd3_path(
    const char* vault_dir,
    uint64_t root_hash64,
    uint64_t raw_bytes,
    char* out_path,
    size_t out_cap
) noexcept {
    if (!out_path || out_cap == 0u) return;
    out_path[0] = '\0';

    static constexpr char kHex[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
    };

    char name[48]{};
    name[0] = 'z';
    name[1] = 'v';
    name[2] = 'd';
    name[3] = '_';
    for (size_t i = 0u; i < 16u; ++i) {
        const size_t shift = (15u - i) * 4u;
        name[4u + i] = kHex[static_cast<size_t>((root_hash64 >> shift) & 0x0FULL)];
    }
    name[20] = '_';
    for (size_t i = 0u; i < 16u; ++i) {
        const size_t shift = (15u - i) * 4u;
        name[21u + i] = kHex[static_cast<size_t>((raw_bytes >> shift) & 0x0FULL)];
    }
    name[37] = '.';
    name[38] = 'z';
    name[39] = 'v';
    name[40] = 'd';
    name[41] = '3';
    name[42] = '\0';

    if (!vault_dir || vault_dir[0] == '\0') {
        const size_t nlen = 42u;
        if (nlen + 1u <= out_cap) {
            std::memcpy(out_path, name, nlen + 1u);
        }
        return;
    }

    const size_t dlen = std::strlen(vault_dir);
    const bool need_sep = (vault_dir[dlen - 1u] != '/' && vault_dir[dlen - 1u] != '\\');
    const size_t sep_len = need_sep ? 1u : 0u;
    const size_t total = dlen + sep_len + 42u;
    if (total + 1u > out_cap) return;

    std::memcpy(out_path, vault_dir, dlen);
    if (need_sep) {
        out_path[dlen] = '/';
    }
    std::memcpy(out_path + dlen + sep_len, name, 42u + 1u);
}

inline bool regular_file_exists_nonempty(const char* path) noexcept {
    if (!path || path[0] == '\0') return false;
#if defined(_WIN32)
    struct _stat st {};
    return (::_stat(path, &st) == 0 && (st.st_mode & _S_IFREG) != 0 && st.st_size > 0);
#else
    struct stat st {};
    return (::stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0);
#endif
}

} // namespace ZvdNestedCodecDetail

inline bool zvd_storage_save_nested_cell(
    const char* file_path,
    const MacroCellWorkspace& cell
) noexcept {
    if (!file_path || file_path[0] == '\0') return false;
    if (cell.active_cube_count == 0u || cell.active_cube_count > ZVD_EDGE12_L2_CUBES) return false;
    if (cell.active_micro_count == 0u || cell.active_micro_count > ZVD_EDGE12_L3_MICROS) return false;
    if (cell.raw_payload_bytes == 0u ||
        static_cast<uint64_t>(cell.raw_payload_bytes) > ZVD3_MAX_DISK_FILE_BYTES) {
        return false;
    }
    if (cell.payload_used > cell.payload_arena.size() ||
        static_cast<uint64_t>(cell.payload_used) > ZVD3_MAX_DISK_FILE_BYTES) {
        return false;
    }

    const uint64_t cubes_offset = static_cast<uint64_t>(sizeof(MacroCellDiskHeader));
    const size_t cubes_bytes = cell.active_cube_count * sizeof(CubeLevel2Anchor);
    const uint64_t directory_offset = cubes_offset + static_cast<uint64_t>(cubes_bytes);
    const size_t dir_bytes = cell.active_micro_count * sizeof(MicroTetraDirectoryEntry);
    const uint64_t payload_base_offset = directory_offset + static_cast<uint64_t>(dir_bytes);
    const uint64_t total_disk_bytes = payload_base_offset + static_cast<uint64_t>(cell.payload_used);

    if (total_disk_bytes > ZVD3_MAX_DISK_FILE_BYTES) {
        return false;
    }

    const uint64_t cubes_hash = (cubes_bytes > 0u)
        ? zvd_fast_hash64(reinterpret_cast<const uint8_t*>(cell.cubes.data()), cubes_bytes)
        : 0ULL;

    alignas(64) std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> disk_dir{};
    for (size_t m = 0u; m < cell.active_micro_count; ++m) {
        disk_dir[m] = cell.directory[m];
        disk_dir[m].file_offset = static_cast<uint32_t>(
            payload_base_offset + static_cast<uint64_t>(cell.directory[m].file_offset)
        );
    }

    const uint64_t dir_hash = (dir_bytes > 0u)
        ? zvd_fast_hash64(reinterpret_cast<const uint8_t*>(disk_dir.data()), dir_bytes)
        : 0ULL;

    MacroCellDiskHeader hdr{};
    hdr.magic = ZVD3_DISK_MAGIC;
    hdr.version = ZVD3_DISK_VERSION;
    hdr.topology_mode = static_cast<uint16_t>(cell.mode);
    hdr.raw_payload_bytes = static_cast<uint64_t>(cell.raw_payload_bytes);
    hdr.packed_payload_bytes = static_cast<uint64_t>(cell.payload_used);
    hdr.active_cube_count = static_cast<uint64_t>(cell.active_cube_count);
    hdr.active_micro_count = static_cast<uint64_t>(cell.active_micro_count);
    hdr.cubes_offset = cubes_offset;
    hdr.cubes_hash64 = cubes_hash;
    hdr.directory_offset = directory_offset;
    hdr.directory_hash64 = dir_hash;
    hdr.payload_base_offset = payload_base_offset;
    hdr.root_hash64 = cell.root_hash64;
    hdr.root_gl_invariant = cell.root_gl_invariant;
    hdr.router_sector_id = cell.router_sector_id;
    hdr.router_shell_id = cell.router_shell_id;
    for (size_t p = 0u; p < 5u; ++p) {
        hdr.router_petal5[p] = static_cast<uint8_t>(
            static_cast<int>(zvd_lukasiewicz_clamp(cell.router_petal5[p])) + 2
        );
    }
    std::memcpy(hdr.icosa_anchor_120, cell.icosa_anchor_120.data(), ZVD_ICOSA_ANCHOR_BYTES);
    hdr.root_monolith = cell.root_monolith;
    hdr.header_hash64 = ZvdNestedCodecDetail::compute_disk_header_hash64(hdr);

#if defined(_WIN32)
    const int fd = ::_open(file_path, _O_CREAT | _O_RDWR | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    const int fd = ::open(file_path, O_CREAT | O_RDWR | O_TRUNC, 0644);
#endif
    if (fd < 0) return false;

    bool ok = ZvdNestedCodecDetail::write_exact_at(
        fd, 0ULL, reinterpret_cast<const uint8_t*>(&hdr), sizeof(MacroCellDiskHeader)
    );
    if (ok && cubes_bytes > 0u) {
        ok = ZvdNestedCodecDetail::write_exact_at(
            fd, cubes_offset, reinterpret_cast<const uint8_t*>(cell.cubes.data()), cubes_bytes
        );
    }
    if (ok && dir_bytes > 0u) {
        ok = ZvdNestedCodecDetail::write_exact_at(
            fd, directory_offset, reinterpret_cast<const uint8_t*>(disk_dir.data()), dir_bytes
        );
    }
    if (ok && cell.payload_used > 0u) {
        ok = ZvdNestedCodecDetail::write_exact_at(
            fd, payload_base_offset, cell.payload_arena.data(), cell.payload_used
        );
    }

#if defined(_WIN32)
    ::_close(fd);
#else
    ::close(fd);
#endif
    return ok;
}

inline bool zvd_storage_put_encoded_workspace(
    const char* vault_dir,
    const MacroCellWorkspace& cell,
    char out_path[512],
    bool* out_deduplicated = nullptr
) noexcept {
    if (out_deduplicated) *out_deduplicated = false;
    if (!out_path) return false;
    out_path[0] = '\0';

    if (cell.active_cube_count == 0u || cell.active_micro_count == 0u || cell.raw_payload_bytes == 0u) {
        return false;
    }

    if (vault_dir && vault_dir[0] != '\0') {
#if defined(_WIN32)
        (void)::_mkdir(vault_dir);
#else
        (void)::mkdir(vault_dir, 0755);
#endif
    }

    ZvdNestedCodecDetail::build_content_zvd3_path(
        vault_dir,
        cell.root_hash64,
        static_cast<uint64_t>(cell.raw_payload_bytes),
        out_path,
        512u
    );
    if (out_path[0] == '\0') return false;

    if (ZvdNestedCodecDetail::regular_file_exists_nonempty(out_path)) {
        if (out_deduplicated) *out_deduplicated = true;
        return true;
    }

    return zvd_storage_save_nested_cell(out_path, cell);
}

inline bool zvd_storage_put_nested_cell(
    const char* vault_dir,
    const uint8_t* data,
    size_t len,
    const char* master_key,
    ZvdCodecTopologyMode mode,
    char out_path[512],
    bool* out_deduplicated = nullptr
) noexcept {
    if (out_deduplicated) *out_deduplicated = false;
    if (!vault_dir || !data || len == 0u || !out_path) return false;
    static thread_local MacroCellWorkspace tls_ws{};
    if (!zvd_nested_encode_macro_cell(data, len, master_key, mode, tls_ws)) {
        return false;
    }
    return zvd_storage_put_encoded_workspace(vault_dir, tls_ws, out_path, out_deduplicated);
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
    return zvd_nested_resonance_score(
        hdr.root_monolith, hdr.root_gl_invariant, query_monolith, query_gl_inv
    );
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

    const uint8_t c_sec = static_cast<uint8_t>((static_cast<size_t>(hdr.router_sector_id) + cube_idx * 23u) % 120u);
    const uint16_t cube_sphere_phase16 = static_cast<uint16_t>(
        (static_cast<uint16_t>(hdr.router_shell_id & 0x0Fu) << 12u) |
        (static_cast<uint16_t>(c_sec & 0x7Fu) << 5u) |
        (static_cast<uint16_t>(static_cast<uint8_t>(hdr.root_gl_invariant + 2)) & 0x1Fu)
    );

    alignas(64) uint8_t out_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES];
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
        &tag_valid,
        cube_sphere_phase16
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

inline bool zvd_storage_pread_slot(
    const char* file_path,
    const char* master_key,
    uint16_t geo_id,
    uint16_t slot_idx,
    uint8_t* out_slot_buf,
    size_t out_slot_cap,
    size_t& out_slot_len,
    bool* out_tag_valid = nullptr,
    bool* out_asil_d_veto = nullptr
) noexcept {
    return zvd_storage_pread_slot(
        file_path,
        geo_id,
        slot_idx,
        master_key,
        out_slot_buf,
        out_slot_cap,
        &out_slot_len,
        out_asil_d_veto,
        out_tag_valid
    );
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
    bool* out_asil_d_veto = nullptr,
    bool* out_bit_perfect = nullptr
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
