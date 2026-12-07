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
// SECTION 4: GEOMETRY DIMS, BASE-5 PACKING, LGZ345 & PYTH-3-4-5 TURBO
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
    uint16_t q = static_cast<uint16_t>(code % 625u);
    out_v[0] = static_cast<int8_t>(static_cast<int>(q % 5u) - 2);
    q = static_cast<uint16_t>(q / 5u);
    out_v[1] = static_cast<int8_t>(static_cast<int>(q % 5u) - 2);
    q = static_cast<uint16_t>(q / 5u);
    out_v[2] = static_cast<int8_t>(static_cast<int>(q % 5u) - 2);
    q = static_cast<uint16_t>(q / 5u);
    out_v[3] = static_cast<int8_t>(static_cast<int>(q % 5u) - 2);
}

inline int8_t derive_vertex_p5_from_monolith(
    const ZVD_Monolith334& monolith,
    uint16_t geo_id,
    uint16_t vertex_slot
) noexcept {
    const size_t idx = (static_cast<size_t>(geo_id) * 7u + static_cast<size_t>(vertex_slot) * 19u) % 166u;
    uint8_t code = ((vertex_slot & 1u) == 0u) ? monolith.vertex_packed[idx] : monolith.face_packed[idx];
    if (code >= 125u) code = static_cast<uint8_t>(code - 125u);
    int8_t tri[3]{0, 0, 0};
    ::zvd_unpack_base5_triplet(code, tri);
    const size_t lane = (static_cast<size_t>(geo_id) + static_cast<size_t>(vertex_slot)) % 3u;
    return zvd_lukasiewicz_clamp(tri[lane]);
}

inline void tetra_plane_split_forward(uint8_t* buf, size_t len) noexcept {
    if (!buf || len < 40u || len > ZVD_MAX_MICRO_RAW_BYTES + 2048u) return;

    alignas(64) uint8_t tmp[ZVD_MAX_MICRO_RAW_BYTES + 2048u];
    const size_t quads = len >> 2u;
    const size_t rem = len & 3u;

    uint8_t* p0 = tmp;
    uint8_t* p1 = tmp + quads;
    uint8_t* p2 = tmp + (quads * 2u);
    uint8_t* p3 = tmp + (quads * 3u);

    const uint8_t* src = buf;
    for (size_t q = 0u; q < quads; ++q) {
        const size_t off = q << 2u;
        p0[q] = src[off + 0u];
        p1[q] = src[off + 1u];
        p2[q] = src[off + 2u];
        p3[q] = src[off + 3u];
    }
    if (rem != 0u) {
        const size_t tail_off = quads << 2u;
        for (size_t r = 0u; r < rem; ++r) {
            tmp[tail_off + r] = src[tail_off + r];
        }
    }
    std::memcpy(buf, tmp, len);
}

inline void tetra_plane_split_inverse(uint8_t* buf, size_t len) noexcept {
    if (!buf || len < 40u || len > ZVD_MAX_MICRO_RAW_BYTES + 2048u) return;

    alignas(64) uint8_t tmp[ZVD_MAX_MICRO_RAW_BYTES + 2048u];
    std::memcpy(tmp, buf, len);

    const size_t quads = len >> 2u;
    const size_t rem = len & 3u;

    const uint8_t* p0 = tmp;
    const uint8_t* p1 = tmp + quads;
    const uint8_t* p2 = tmp + (quads * 2u);
    const uint8_t* p3 = tmp + (quads * 3u);

    uint8_t* dst = buf;
    for (size_t q = 0u; q < quads; ++q) {
        const size_t off = q << 2u;
        dst[off + 0u] = p0[q];
        dst[off + 1u] = p1[q];
        dst[off + 2u] = p2[q];
        dst[off + 3u] = p3[q];
    }
    if (rem != 0u) {
        const size_t tail_off = quads << 2u;
        for (size_t r = 0u; r < rem; ++r) {
            dst[tail_off + r] = tmp[tail_off + r];
        }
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
    if (!src || !dst || src_len < 24u || dst_cap < 16u) return false;

    const size_t pent_triplets = src_len / 3u;
    const size_t pent_rem = src_len % 3u;
    const size_t total_sz = 4u + pent_triplets + pent_rem;
    if (total_sz >= src_len || total_sz > dst_cap) {
        return false;
    }

    // Fast single-pass Lukasiewicz-5 range check: [-2..+2] <=> uint8_t(b + 2) <= 4
    const size_t scan_limit = pent_triplets * 3u;
    for (size_t i = 0u; i < scan_limit; ++i) {
        if (static_cast<uint8_t>(src[i] + 2u) > 4u) {
            return false;
        }
    }

    dst[0] = 0x4Cu; // 'L'
    dst[1] = 0x47u; // 'G'
    dst[2] = 0x5Au; // 'Z'
    dst[3] = static_cast<uint8_t>(0x05u | (static_cast<uint8_t>(pent_rem) << 4u));

    uint8_t* out_p = dst + 4u;
    for (size_t t = 0u; t < pent_triplets; ++t) {
        const size_t off = t * 3u;
        const uint16_t u0 = static_cast<uint16_t>(static_cast<uint8_t>(src[off + 0u] + 2u));
        const uint16_t u1 = static_cast<uint16_t>(static_cast<uint8_t>(src[off + 1u] + 2u));
        const uint16_t u2 = static_cast<uint16_t>(static_cast<uint8_t>(src[off + 2u] + 2u));
        out_p[t] = static_cast<uint8_t>(u0 + 5u * (u1 + 5u * u2));
    }

    for (size_t r = 0u; r < pent_rem; ++r) {
        out_p[pent_triplets + r] = src[scan_limit + r];
    }

    out_len = total_sz;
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
    if (!src || !dst || src_len < 5u) return false;
    if (src[0] != 0x4Cu || src[1] != 0x47u || src[2] != 0x5Au) {
        return false;
    }

    const uint8_t ver_byte = src[3];
    if ((ver_byte & 0x0Fu) != 0x05u) {
        return false;
    }
    const size_t pent_rem = static_cast<size_t>((ver_byte >> 4u) & 0x03u);
    const size_t body_len = src_len - 4u;
    if (body_len < pent_rem) {
        return false;
    }

    const size_t pent_triplets = body_len - pent_rem;
    const uint8_t* in_p = src + 4u;
    size_t pos = 0u;

    for (size_t i = 0u; i < pent_triplets; ++i) {
        const uint8_t code = in_p[i];
        if (code >= 125u) {
            return false;
        }
        if (pos + 3u > dst_cap) return false;
        const uint8_t d0 = static_cast<uint8_t>(code % 5u);
        const uint8_t q1 = static_cast<uint8_t>(code / 5u);
        const uint8_t d1 = static_cast<uint8_t>(q1 % 5u);
        const uint8_t d2 = static_cast<uint8_t>(q1 / 5u);
        dst[pos + 0u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(d0) - 2));
        dst[pos + 1u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(d1) - 2));
        dst[pos + 2u] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int>(d2) - 2));
        pos += 3u;
    }

    for (size_t r = 0u; r < pent_rem; ++r) {
        if (pos + 1u > dst_cap) return false;
        dst[pos++] = in_p[pent_triplets + r];
    }

    out_len = pos;
    return (out_len > 0u);
}

inline void pyth_345_transform_buffer(
    uint8_t* buf,
    size_t len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    const CubeLevel2Anchor& cube_anchor,
    bool forward
) noexcept {
    (void)forward; // Self-inverse involutory XOR stream
    if (!buf || len == 0u || !icosa_120) return;

    // Factorial-Horner state seeded from 2! - 3! - 4! - 5! + 150 and geometric anchors
    uint64_t h_state =
        (static_cast<uint64_t>(ZVD_CODEC_FACT_2) << 0u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_3) << 8u)  ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_4) << 16u) ^
        (static_cast<uint64_t>(ZVD_CODEC_FACT_5) << 24u) ^
        (static_cast<uint64_t>(ZVD_CODEC_S5_BASE) << 32u) ^
        0x9E3779B97F4A7C15ULL;

    uint64_t anchor_lo = 0ULL;
    uint64_t anchor_hi = 0ULL;
    std::memcpy(&anchor_lo, cube_anchor.data, 8u);
    std::memcpy(&anchor_hi, cube_anchor.data + 6u, 8u);
    h_state ^= anchor_lo ^ ((anchor_hi << 13u) | (anchor_hi >> 51u));

    for (size_t j = 0u; j < 15u; ++j) {
        uint64_t w = 0ULL;
        std::memcpy(&w, icosa_120 + (j * 8u), 8u);
        h_state = (h_state * 150ULL) + w + static_cast<uint64_t>(ZVD_CODEC_FACT_5);
        h_state ^= (h_state >> 29u);
    }

    // Pythagorean 3-4-5 shift schedule packed into 64-bit word mask
    static constexpr uint32_t kPyth345[3] = {3u, 4u, 5u};
    size_t idx = 0u;
    size_t step_base = 0u;

    while (idx + 8u <= len) {
        const uint8_t c0 = cube_anchor.data[(step_base + 0u) % ZVD_CUBE_ANCHOR_BYTES];
        const uint8_t c1 = cube_anchor.data[(step_base + 1u) % ZVD_CUBE_ANCHOR_BYTES];
        const uint8_t i0 = icosa_120[(step_base * 3u) % ZVD_ICOSA_ANCHOR_BYTES];
        const uint8_t i1 = icosa_120[(step_base * 5u + 1u) % ZVD_ICOSA_ANCHOR_BYTES];

        const uint32_t rot = ((kPyth345[step_base % 3u] * static_cast<uint32_t>(ZVD_CODEC_FACT_3)) +
                              static_cast<uint32_t>((c0 ^ i0) & 0x1Fu)) & 63u;
        const uint32_t r_hi = (64u - rot) & 63u;

        // Horner step: h * 150 + 120 + 24 + 6 + 2
        h_state = h_state * static_cast<uint64_t>(ZVD_CODEC_S5_BASE) +
                  static_cast<uint64_t>(ZVD_CODEC_FACT_5 + ZVD_CODEC_FACT_4 + ZVD_CODEC_FACT_3 + ZVD_CODEC_FACT_2);
        h_state ^= ((h_state << rot) | (h_state >> r_hi));

        const uint64_t sec_mix =
            (static_cast<uint64_t>(c0) << 0u)  |
            (static_cast<uint64_t>(i0) << 8u)  |
            (static_cast<uint64_t>(c1) << 16u) |
            (static_cast<uint64_t>(i1) << 24u) |
            (static_cast<uint64_t>(static_cast<uint8_t>((step_base * ZVD_CODEC_FACT_4) % ZVD_CODEC_S5_BASE)) << 32u) |
            (static_cast<uint64_t>(static_cast<uint8_t>((step_base * ZVD_CODEC_FACT_5) % ZVD_CODEC_S5_BASE)) << 40u) |
            (static_cast<uint64_t>(static_cast<uint8_t>((step_base * ZVD_CODEC_FACT_3) % ZVD_CODEC_S5_BASE)) << 48u) |
            (static_cast<uint64_t>(static_cast<uint8_t>((step_base * ZVD_CODEC_FACT_2) % ZVD_CODEC_S5_BASE)) << 56u);

        const uint64_t mask64 = h_state ^ sec_mix;
        uint64_t data64 = 0ULL;
        std::memcpy(&data64, buf + idx, 8u);
        data64 ^= mask64;
        std::memcpy(buf + idx, &data64, 8u);

        idx += 8u;
        step_base += 8u;
    }

    if (idx < len) {
        h_state = h_state * static_cast<uint64_t>(ZVD_CODEC_S5_BASE) +
                  static_cast<uint64_t>(ZVD_CODEC_FACT_5 + ZVD_CODEC_FACT_4 + ZVD_CODEC_FACT_3 + ZVD_CODEC_FACT_2);
        h_state ^= (h_state >> 27u);

        alignas(8) uint8_t tail_mask[8]{};
        std::memcpy(tail_mask, &h_state, 8u);

        const size_t rem = len - idx;
        for (size_t r = 0u; r < rem; ++r) {
            const size_t k = idx + r;
            const uint8_t c_byte = cube_anchor.data[k % ZVD_CUBE_ANCHOR_BYTES];
            const uint8_t i_byte = icosa_120[(k * 5u) % ZVD_ICOSA_ANCHOR_BYTES];
            const uint8_t f_mix = static_cast<uint8_t>(
                ((k * static_cast<size_t>(ZVD_CODEC_FACT_4) + static_cast<size_t>(ZVD_CODEC_FACT_3)) %
                 static_cast<size_t>(ZVD_CODEC_S5_BASE)) ^ c_byte ^ i_byte
            );
            buf[k] ^= static_cast<uint8_t>(tail_mask[r] ^ f_mix);
        }
    }
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 4 ===
// =====================================================================
// SECTION 5: COUPLED SLOT KEY, ICOSA-120 / CUBE-14 ANCHORS & MICRO TAG32
// =====================================================================

namespace ZvdNestedCodecDetail {

namespace {

inline void write_hex_u64(char* dst, uint64_t val) noexcept {
    static constexpr char kHex[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
    };
    for (size_t i = 0u; i < 16u; ++i) {
        const size_t shift = (15u - i) * 4u;
        dst[i] = kHex[static_cast<size_t>((val >> shift) & 0x0FULL)];
    }
}

inline uint64_t horner_step_s5(uint64_t state, uint64_t mix) noexcept {
    static constexpr uint64_t kHornerAdd =
        static_cast<uint64_t>(ZVD_CODEC_FACT_5) +
        static_cast<uint64_t>(ZVD_CODEC_FACT_4) +
        static_cast<uint64_t>(ZVD_CODEC_FACT_3) +
        static_cast<uint64_t>(ZVD_CODEC_FACT_2);
    uint64_t s = state * static_cast<uint64_t>(ZVD_CODEC_S5_BASE) + kHornerAdd + mix;
    s ^= (s >> 27u);
    return s;
}

} // namespace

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

inline uint32_t compute_coupled_micro_tag32(
    uint16_t geo_id,
    uint16_t vertex_base5_code,
    uint16_t slot_mask,
    uint16_t raw_micro_bytes,
    uint32_t stored_len_and_flags,
    const CubeLevel2Anchor& cube_anchor,
    const uint8_t* wire_data,
    size_t wire_len
) noexcept {
    uint64_t h =
        (static_cast<uint64_t>(geo_id) << 0u) |
        (static_cast<uint64_t>(vertex_base5_code) << 16u) |
        (static_cast<uint64_t>(slot_mask) << 32u) |
        (static_cast<uint64_t>(raw_micro_bytes) << 48u);
    h = horner_step_s5(h, static_cast<uint64_t>(stored_len_and_flags));

    uint64_t c_word = 0ULL;
    std::memcpy(&c_word, cube_anchor.data, (ZVD_CUBE_ANCHOR_BYTES < 8u) ? ZVD_CUBE_ANCHOR_BYTES : 8u);
    h = horner_step_s5(h, c_word);

    if (wire_data && wire_len > 0u) {
        const uint64_t body_h = zvd_fast_hash64(wire_data, wire_len);
        h = horner_step_s5(h, body_h);
    }

    return static_cast<uint32_t>(h ^ (h >> 32u));
}
inline uint64_t compute_header_integrity_hash(const MacroCellDiskHeader& hdr) noexcept {
    MacroCellDiskHeader copy = hdr;
    copy.header_hash64 = 0ULL;
    return zvd_fast_hash64(reinterpret_cast<const uint8_t*>(&copy), sizeof(copy));
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 5 ===
// =====================================================================
// SECTION 6: HOT-PATH MICRO-TETRA 14-SLOT PACK & UNPACK (SINGLE-PASS / ZERO-HEAP)
// =====================================================================

namespace ZvdNestedCodecDetail {

inline bool should_attempt_lz4_compress(const uint8_t* data, size_t len) noexcept {
    if (!data || len < 32u) return false;
    const size_t step = (len > 2048u) ? 4u : 2u;
    size_t matches = 0u;
    size_t checked = 0u;
    for (size_t i = 4u; i < len; i += step) {
        ++checked;
        if (data[i] == data[i - 1u] || data[i] == data[i - 2u] || data[i] == data[i - 4u]) {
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
    alignas(64) uint8_t buf_a[kWorkCap];
    alignas(64) uint8_t buf_b[kWorkCap];
    alignas(64) uint8_t len_table[ZVD_MICRO_LEN_TABLE_BYTES];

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

    char slot_key[128];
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
    alignas(64) uint8_t buf_a[kWorkCap];
    alignas(64) uint8_t buf_b[kWorkCap];

    int8_t verts_p5[4]{0, 0, 0, 0};
    unpack_vertices_base5(vertex_base5_code, verts_p5);

    char slot_key[128];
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
                kw |= (static_cast<uint64_t>(static_cast<uint8_t>(master_key[k_idx + c])) << (c * 8u));
                ++c;
            }
            key_seed = ZvdNestedCodecDetail::horner_step_s5(key_seed, kw ^ static_cast<uint64_t>(k_idx));
            k_idx += c;
        }
    }

    uint64_t h_acc = ZvdNestedCodecDetail::horner_step_s5(key_seed, static_cast<uint64_t>(len));
    const size_t total_words = len / 8u;
    static constexpr size_t kSampleWords = 64u;

    for (size_t s = 0u; s < kSampleWords; ++s) {
        uint64_t w = root_hash64 ^ (static_cast<uint64_t>(s + 1u) * 0x9E3779B97F4A7C15ULL);
        if (total_words > 0u) {
            const size_t w_idx = (s * total_words) / kSampleWords;
            std::memcpy(&w, data + (w_idx * 8u), 8u);
        } else {
            const size_t b_idx = s % len;
            w ^= static_cast<uint64_t>(data[b_idx]) << ((s & 7u) * 8u);
        }
        h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, w ^ static_cast<uint64_t>(s));
    }

    ZVD_Monolith334 mono{};
    for (size_t i = 0u; i < 166u; ++i) {
        h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, root_hash64 ^ static_cast<uint64_t>(i));
        mono.face_packed[i] = static_cast<uint8_t>(h_acc % 125ULL);

        h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, h_acc ^ static_cast<uint64_t>(i * 131u + 7u));
        mono.vertex_packed[i] = static_cast<uint8_t>(h_acc % 125ULL);
    }

    h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, static_cast<uint64_t>(len) ^ 0xA5A5A5A5A5A5A5A5ULL);
    mono.face_packed[166] = static_cast<uint8_t>(h_acc % 25ULL);

    h_acc = ZvdNestedCodecDetail::horner_step_s5(h_acc, key_seed ^ 0x5A5A5A5A5A5A5A5AULL);
    mono.vertex_packed[166] = static_cast<uint8_t>(h_acc % 25ULL);

    out_cell.root_monolith = mono;
    out_cell.root_gl_invariant = zvd_lukasiewicz_clamp(
        static_cast<int8_t>(static_cast<int>((h_acc >> 8u) % 5ULL) - 2)
    );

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
    alignas(64) static std::array<uint8_t, ZVD_EDGE12_L2_CUBES * kCubeScratchStride> cube_scratch{};
    alignas(64) static std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_wire_lens{};
    alignas(64) static std::array<uint8_t, ZVD_EDGE12_L2_CUBES> cube_ok{};
    alignas(64) static std::array<CubeLevel2Anchor, ZVD_EDGE12_L2_CUBES> staged_cubes{};
    alignas(64) static std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> staged_dir{};

    for (size_t c = 0u; c < active_cubes; ++c) {
        cube_wire_lens[c] = 0u;
        cube_ok[c] = 1u;
    }

    const int active_cubes_i = static_cast<int>(active_cubes);

#ifdef _OPENMP
#pragma omp parallel for schedule(static) if(active_cubes >= 4)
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

            alignas(64) uint8_t slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES];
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

    alignas(64) static std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_dst_offset{};
    alignas(64) static std::array<size_t, ZVD_EDGE12_L2_CUBES> cube_dst_bytes{};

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
#pragma omp parallel for schedule(static) if(active_cubes >= 4)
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

inline bool zvd_storage_pread_slot(
    const char* file_path,
    const char* master_key,
    uint16_t geo_id,
    uint16_t slot_idx,
    uint8_t* out_slot_buf,
    size_t out_slot_cap,
    size_t& out_slot_len,
    bool* out_asil_d_veto = nullptr,
    bool* out_tag_valid = nullptr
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
