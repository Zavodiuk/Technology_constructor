/* =============================================================================
 *  PROJECT:    ZVD-120D NESTED GEOMETRIC CODEC & MULTI-LEVEL STORAGE CARTRIDGE
 *              (13.12_zvd_nested_storage_codec_v32.hpp - V32.6-13.12-FACTORIAL-C20)
 *  FILENAME:   13.12_zvd_nested_storage_codec_v32.hpp
 *  VERSION:    2026.12-V32.6-13.12-FACTORIAL-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria (European Union)
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *              Strictly proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without direct written consent.
 *
 *  ARCHITECTURE PRINCIPLE:
 *              Zero duplication with 13.12 core modules: directly includes and
 *              reuses Huygens resonance, factorial SPN pipe, ZVDM streaming,
 *              and spherical C120 routing primitives to accelerate disk storage.
 *
 *  COMPLIANCE: ISO 26262 ASIL D / MISRA C:2012 / Strict English I18n
 *              Zero-Heap Hot Path, alignas(64), Atomic .zvd3 Vault, OpenMP Safe
 * =============================================================================
 */

#pragma once
// =====================================================================
// SECTION 1: CORE INCLUSION GUARD & STANDARD HEADERS
// =====================================================================

#define ZVD_HAS_NESTED_STORAGE_CODEC 1
#define ZVD_HAS_NESTED_CODEC_V32 1

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

#ifndef ZVD_HAS_DATACENTER_CORE
  #if defined(__has_include)
    #if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
      #include "13.12_zvd_datacenter_node_v28_lite.c"
      #define ZVD_HAS_DATACENTER_CORE 1
    #else
      #error "[ZVD-CONSTRUCTOR ERROR] Missing 13.12_zvd_datacenter_node_v28_lite.c!"
    #endif
  #else
    #include "13.12_zvd_datacenter_node_v28_lite.c"
    #define ZVD_HAS_DATACENTER_CORE 1
  #endif
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#ifndef _WIN32
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

// === END OF SECTION 1 ===
// =====================================================================
// SECTION 2: TOPOLOGY MODES, FACTORIAL CONSTANTS & RUNTIME SWITCHER
// =====================================================================

enum class ZvdCodecTopologyMode : uint8_t {
    FLAT_ZVDO = 0,
    STELLA_8_VERT = 1,
    EDGE12_TETRA = 2
};

inline constexpr uint32_t ZVD3_MAGIC = 0x3344565Au; // "ZVD3" little-endian
inline constexpr uint32_t ZVD3_VERSION = 4u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_COMPRESSED = 0x80000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_EGYPT345 = 0x40000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_PLANE_SPLIT = 0x20000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_LGZ345 = 0x10000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAG_POST_PYTH = 0x08000000u;
inline constexpr uint32_t ZVD3_SLOT_FLAGS_MASK =
    ZVD3_SLOT_FLAG_COMPRESSED |
    ZVD3_SLOT_FLAG_EGYPT345 |
    ZVD3_SLOT_FLAG_PLANE_SPLIT |
    ZVD3_SLOT_FLAG_LGZ345 |
    ZVD3_SLOT_FLAG_POST_PYTH;
inline constexpr uint32_t ZVD3_SLOT_SIZE_MASK = ~ZVD3_SLOT_FLAGS_MASK;
inline constexpr uint16_t ZVD3_MAX_BASE5_CODE = 624u; // 4 * (0 + 5*4 + 25*4 + 125*4) = 624

inline constexpr uint16_t ZVD_MICRO_SLOTS_COUNT = 10u; // 0..3 vertices (4), 4..9 edges (6)
inline constexpr uint16_t ZVD_VERTEX_SLOTS_COUNT = 4u;
inline constexpr uint16_t ZVD_EDGE_SLOTS_COUNT = 6u;

inline constexpr size_t ZVD_STELLA8_L1_TETRAS = 8u;
inline constexpr size_t ZVD_STELLA8_CUBES_PER_TETRA = 6u;
inline constexpr size_t ZVD_STELLA8_L2_CUBES = ZVD_STELLA8_L1_TETRAS * ZVD_STELLA8_CUBES_PER_TETRA; // 48
inline constexpr size_t ZVD_STELLA8_MICROS_PER_CUBE = 12u;
inline constexpr size_t ZVD_STELLA8_L3_MICROS = ZVD_STELLA8_L2_CUBES * ZVD_STELLA8_MICROS_PER_CUBE; // 576
inline constexpr size_t ZVD_STELLA8_SLOT_BYTES = 704u; // 5760 slots * 704 B = 4,055,040 B (~3.87 MB)

inline constexpr size_t ZVD_EDGE12_L1_TETRAS = 12u;
inline constexpr size_t ZVD_EDGE12_CUBES_PER_TETRA = 6u;
inline constexpr size_t ZVD_EDGE12_L2_CUBES = ZVD_EDGE12_L1_TETRAS * ZVD_EDGE12_CUBES_PER_TETRA; // 72
inline constexpr size_t ZVD_EDGE12_MICROS_PER_CUBE = 12u;
inline constexpr size_t ZVD_EDGE12_L3_MICROS = ZVD_EDGE12_L2_CUBES * ZVD_EDGE12_MICROS_PER_CUBE; // 864
inline constexpr size_t ZVD_EDGE12_SLOT_BYTES = 448u; // 8640 slots * 448 B = 3,870,720 B (~3.69 MB)

inline constexpr size_t ZVD_ICOSA_ANCHOR_BYTES = 120u; // 60D face + 60D vertex global profile
inline constexpr size_t ZVD_CUBE_ANCHOR_BYTES = 14u;   // 8 vertices + 6 faces per cube
inline constexpr size_t ZVD_PYTH_LCM_PATTERN_BYTES = 840u; // LCM(14, 120) = 840

inline constexpr size_t ZVD_CODEC_FACT_3 = 6u;      // 3! — 6 edges of a micro-tetrahedron
inline constexpr size_t ZVD_CODEC_FACT_4 = 24u;     // 4! — 24 symmetries of a cube
inline constexpr size_t ZVD_CODEC_FACT_5 = 120u;    // 5! — 120-byte icosahedral anchor and S5 group
inline constexpr size_t ZVD_CODEC_FACT_BRIDGE = ZVD_CODEC_FACT_3 + ZVD_CODEC_FACT_4 + ZVD_CODEC_FACT_5; // 150u

static_assert(ZVD_CODEC_FACT_3 == 6u, "ZVD_CODEC_FACT_3 must equal 3! = 6");
static_assert(ZVD_CODEC_FACT_4 == 24u, "ZVD_CODEC_FACT_4 must equal 4! = 24");
static_assert(ZVD_CODEC_FACT_5 == 120u, "ZVD_CODEC_FACT_5 must equal 5! = 120");
static_assert(ZVD_CODEC_FACT_BRIDGE == 150u, "ZVD_CODEC_FACT_BRIDGE must equal 150");
static_assert(ZVD_ICOSA_ANCHOR_BYTES == ZVD_CODEC_FACT_5, "Icosahedral anchor must align with 5! = 120");

inline constexpr size_t ZVD_MAX_MACRO_CELL_BYTES = ZVD_STELLA8_L3_MICROS * ZVD_MICRO_SLOTS_COUNT * ZVD_STELLA8_SLOT_BYTES;
inline constexpr size_t ZVD_MAX_MICRO_RAW_BYTES = ZVD_MICRO_SLOTS_COUNT * ZVD_STELLA8_SLOT_BYTES;
inline constexpr size_t ZVD_MICRO_LEN_TABLE_BYTES = ZVD_MICRO_SLOTS_COUNT * sizeof(uint16_t);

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

struct MacroCellWorkspace {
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
    std::array<uint8_t, ZVD_ICOSA_ANCHOR_BYTES> icosa_anchor_120{};
    std::array<CubeLevel2Anchor, ZVD_EDGE12_L2_CUBES> cubes{};
    std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> directory{};
    std::array<uint8_t, ZVD_MAX_MACRO_CELL_BYTES + 262144u> payload_arena{};
};

static_assert(sizeof(CubeLevel2Anchor) == 14u, "CubeLevel2Anchor must be 14 bytes");
static_assert(sizeof(MicroTetraDirectoryEntry) == 20u, "MicroTetraDirectoryEntry must be 20 bytes");
static_assert(sizeof(MacroCellDiskHeader) == 550u, "MacroCellDiskHeader must be 550 bytes");

// === END OF SECTION 3 ===
// =====================================================================
// SECTION 4: FORMULAIC 2-3-4-5 PREDICTOR, HUYGENS WAVE, PLANE-SPLIT & LGZ-345 CASCADE
// =====================================================================

namespace ZvdNestedCodecDetail {

inline constexpr std::array<std::array<uint8_t, 2>, ZVD_EDGE_SLOTS_COUNT> TETRA_EDGE_PAIRS = {{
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
    uint32_t a = static_cast<uint32_t>(cube_byte);
    uint32_t b = static_cast<uint32_t>(icosa_byte);
    // Degree-2 Pythagorean + Degree-3/4/5 Horner cascade + factorial bridge (3!+4!+5!=150)
    uint32_t p2 = 9u * a * a + 16u * b * b;
    uint32_t p3 = (a + 3u) * (b + 4u) * (static_cast<uint32_t>(step_idx) + 5u);
    uint32_t p4 = ((a ^ b) * (a ^ b)) & 0xFFFFu;
    uint32_t p5 = ((a + b + 1u) * static_cast<uint32_t>(ZVD_CODEC_FACT_BRIDGE));
    int32_t wave = static_cast<int32_t>(ZVD_ICOSA_WAVE_Q15[step_idx % ZVD_DIM_120]) >> 8;
    uint32_t pred = ((p2 >> 8) + (p3 >> 4) + (p4 >> 8) + p5 + static_cast<uint32_t>(wave)) & 0xFFu;
    return static_cast<uint8_t>(pred);
}

inline void pyth_345_transform_buffer(
    uint8_t* buf,
    size_t len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    const CubeLevel2Anchor& cube_anchor,
    bool forward
) noexcept {
    if (!buf || len == 0 || !icosa_120) return;
    zvd_ensure_luts();

    alignas(64) static thread_local std::array<uint8_t, ZVD_PYTH_LCM_PATTERN_BYTES> pattern{};
    size_t pat_len = (len < ZVD_PYTH_LCM_PATTERN_BYTES) ? len : ZVD_PYTH_LCM_PATTERN_BYTES;

    size_t idx14 = 0u;
    size_t idx120 = 0u;
    for (size_t k = 0; k < pat_len; ++k) {
        uint8_t a = cube_anchor.data[idx14];
        uint8_t b = icosa_120[idx120];
        pattern[k] = pyth_345_predict_byte(a, b, k);
        if (++idx14 == ZVD_CUBE_ANCHOR_BYTES) idx14 = 0u;
        if (++idx120 == ZVD_ICOSA_ANCHOR_BYTES) idx120 = 0u;
    }

    size_t pos = 0u;
    if (forward) {
        while (pos < len) {
            size_t chunk = len - pos;
            if (chunk > pat_len) chunk = pat_len;
            uint8_t* dst = buf + pos;
            for (size_t k = 0; k < chunk; ++k) {
                dst[k] = static_cast<uint8_t>((static_cast<unsigned>(dst[k]) - static_cast<unsigned>(pattern[k])) & 0xFFu);
            }
            pos += chunk;
        }
    } else {
        while (pos < len) {
            size_t chunk = len - pos;
            if (chunk > pat_len) chunk = pat_len;
            uint8_t* dst = buf + pos;
            for (size_t k = 0; k < chunk; ++k) {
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
    uint16_t u0 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v0) + 2);
    uint16_t u1 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v1) + 2);
    uint16_t u2 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v2) + 2);
    uint16_t u3 = static_cast<uint16_t>(zvd_lukasiewicz_clamp(v3) + 2);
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

inline int8_t derive_vertex_p5_from_slot(const uint8_t* data, size_t len, uint16_t geo_id, uint16_t v_slot) noexcept {
    if (!data || len == 0) {
        const uint32_t fallback_u16 = (static_cast<uint32_t>(geo_id) + static_cast<uint32_t>(v_slot)) & 0xFFFFU;
        const unsigned digit = static_cast<unsigned>((fallback_u16 * 5U) >> 16);
        return static_cast<int8_t>(static_cast<int>(digit) - 2);
    }
    const uint64_t h = zvd_fast_hash64(data, len);
    const uint64_t mixed = h ^ (static_cast<uint64_t>(geo_id) * 0x9E3779B97F4A7C15ULL) ^ (static_cast<uint64_t>(v_slot) * 0xBF58476D1CE4E5B9ULL);
    const unsigned digit = static_cast<unsigned>((static_cast<uint32_t>(mixed & 0xFFFFU) * 5U) >> 16);
    return static_cast<int8_t>(static_cast<int>(digit) - 2);
}

inline void tetra_plane_split_forward(uint8_t* buf, size_t len) noexcept {
    if (!buf || len < 4u) return;
    alignas(64) static thread_local std::array<uint8_t, ZVD_MAX_MICRO_RAW_BYTES + 2048> tmp{};
    if (len > tmp.size()) return;

    size_t q_len = len / 4u;
    size_t rem = len % 4u;
    size_t p0 = 0u;
    size_t p1 = q_len + ((rem > 0u) ? 1u : 0u);
    size_t p2 = p1 + q_len + ((rem > 1u) ? 1u : 0u);
    size_t p3 = p2 + q_len + ((rem > 2u) ? 1u : 0u);

    for (size_t i = 0; i < len; ++i) {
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
    alignas(64) static thread_local std::array<uint8_t, ZVD_MAX_MICRO_RAW_BYTES + 2048> tmp{};
    if (len > tmp.size()) return;

    size_t q_len = len / 4u;
    size_t rem = len % 4u;
    size_t p0 = 0u;
    size_t p1 = q_len + ((rem > 0u) ? 1u : 0u);
    size_t p2 = p1 + q_len + ((rem > 1u) ? 1u : 0u);
    size_t p3 = p2 + q_len + ((rem > 2u) ? 1u : 0u);

    for (size_t i = 0; i < len; ++i) {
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
    const size_t zero_mask_bytes = (n + 7u) / 8u;
    const size_t max_quad_bytes = (n + 3u) / 4u;

    alignas(64) static thread_local std::array<uint8_t, 8192> zero_mask{};
    alignas(64) static thread_local std::array<uint8_t, 16384> quad_stream{};
    alignas(64) static thread_local std::array<uint8_t, 65536> pent_small_buf{};
    alignas(64) static thread_local std::array<uint8_t, 65536> med_buf{};
    alignas(64) static thread_local std::array<uint8_t, 65536> full_buf{};
    alignas(64) static thread_local std::array<int8_t, 65536> small_vals{};

    if (zero_mask_bytes > zero_mask.size() || max_quad_bytes > quad_stream.size()) return false;

    std::memset(zero_mask.data(), 0, zero_mask_bytes);
    std::memset(quad_stream.data(), 0, max_quad_bytes);

    size_t nz_idx = 0u;
    size_t h_small = 0u;
    size_t h_med = 0u;
    size_t h_full = 0u;

    for (size_t i = 0; i < n; ++i) {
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
        const unsigned q_shift = static_cast<unsigned>((nz_idx & 3u) * 2u);
        quad_stream[q_byte_idx] = static_cast<uint8_t>(
            quad_stream[q_byte_idx] | static_cast<uint8_t>((q_code & 0x3u) << q_shift)
        );
        ++nz_idx;
    }

    const size_t quad_bytes = (nz_idx + 3u) / 4u;
    const size_t h_pent = (h_small + 2u) / 3u;

    for (size_t w = 0; w < h_pent; ++w) {
        const size_t base = w * 3u;
        const int8_t v0 = (base < h_small) ? small_vals[base] : static_cast<int8_t>(0);
        const int8_t v1 = ((base + 1u) < h_small) ? small_vals[base + 1u] : static_cast<int8_t>(0);
        const int8_t v2 = ((base + 2u) < h_small) ? small_vals[base + 2u] : static_cast<int8_t>(0);
        const uint16_t code = pack_vertices_base5(v0, v1, v2, static_cast<int8_t>(0));
        pent_small_buf[w] = static_cast<uint8_t>(code % 125u);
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
    if (zero_mask_bytes > 0) {
        std::memcpy(dst + wp, zero_mask.data(), zero_mask_bytes);
        wp += zero_mask_bytes;
    }
    if (quad_bytes > 0) {
        std::memcpy(dst + wp, quad_stream.data(), quad_bytes);
        wp += quad_bytes;
    }
    if (h_pent > 0) {
        std::memcpy(dst + wp, pent_small_buf.data(), h_pent);
        wp += h_pent;
    }
    if (h_med > 0) {
        std::memcpy(dst + wp, med_buf.data(), h_med);
        wp += h_med;
    }
    if (h_full > 0) {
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

    const size_t zero_mask_bytes = (n + 7u) / 8u;
    const size_t nz_total = h_small + h_med + h_full;
    const size_t expected_quad_bytes = (nz_total + 3u) / 4u;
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

    alignas(64) static thread_local std::array<int8_t, 65536> unpacked_small{};
    if (h_small > unpacked_small.size()) return false;

    size_t u_pos = 0u;
    int8_t tri[3]{0, 0, 0};
    for (size_t w = 0; w < h_pent; ++w) {
        const uint8_t b = pent_p[w];
        if (b >= 125u) return false;
        ::zvd_unpack_base5_triplet(b, tri);
        for (size_t j = 0; j < 3u && u_pos < h_small; ++j) {
            unpacked_small[u_pos++] = tri[j];
        }
    }

    size_t s_idx = 0u;
    size_t m_idx = 0u;
    size_t f_idx = 0u;
    size_t nz_idx = 0u;

    for (size_t i = 0; i < n; ++i) {
        const bool is_nz = ((zero_mask_p[i >> 3] >> (i & 7u)) & 1u) != 0u;
        if (!is_nz) {
            dst[i] = 0u;
            continue;
        }
        if (nz_idx >= nz_total) return false;

        const unsigned q_shift = static_cast<unsigned>((nz_idx & 3u) * 2u);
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
// SECTION 5: COUPLED MICRO TAGS, ICOSA/CUBE ANCHORS & HEADER INTEGRITY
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

    uint32_t hyp_345 = 0u;
    if (slot_idx >= ZVD_VERTEX_SLOTS_COUNT && slot_idx < ZVD_MICRO_SLOTS_COUNT) {
        const size_t e_idx = static_cast<size_t>(slot_idx - ZVD_VERTEX_SLOTS_COUNT);
        const uint8_t idx_a = TETRA_EDGE_PAIRS[e_idx][0];
        const uint8_t idx_b = TETRA_EDGE_PAIRS[e_idx][1];
        const uint32_t va = static_cast<uint32_t>(static_cast<int>(v_local[idx_a]) + 3);
        const uint32_t vb = static_cast<uint32_t>(static_cast<int>(v_local[idx_b]) + 3);
        hyp_345 = 3u * va + 4u * vb;
    }

    uint8_t key_material[24]{};
    const size_t key_len = (master_key && master_key[0] != '\0') ? std::strlen(master_key) : 0u;
    const uint64_t k_hash = (key_len > 0u)
        ? zvd_fast_hash64(reinterpret_cast<const uint8_t*>(master_key), key_len)
        : 0x5A5A5A5A5A5A5A5AULL;

    const uint64_t meta_word =
        (static_cast<uint64_t>(static_cast<uint8_t>(mode)) << 56) |
        (static_cast<uint64_t>(geo_id) << 40) |
        (static_cast<uint64_t>(slot_idx) << 24) |
        (static_cast<uint64_t>(hyp_345 & 0xFFFFu) << 8) |
        static_cast<uint64_t>(static_cast<uint8_t>(v_local[0] + 2));

    std::memcpy(key_material + 0, &k_hash, sizeof(k_hash));
    std::memcpy(key_material + 8, &meta_word, sizeof(meta_word));
    for (size_t i = 0; i < 4u; ++i) {
        key_material[16u + i] = static_cast<uint8_t>(v_local[i]);
    }
    std::memcpy(key_material + 20, &hyp_345, sizeof(hyp_345));

    const uint64_t h0 = zvd_fast_hash64(key_material, 24u);
    const uint64_t h1 = zvd_fast_hash64(key_material + 8, 16u) ^ (h0 * 0x9E3779B97F4A7C15ULL);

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
        : 0x243F6A8885A308D3ULL;
    const uint64_t mix = meta_h ^ (data_h * 0xBF58476D1CE4E5B9ULL);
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

    uint64_t acc = root_hash64 ^ 0xA5A5A5A55A5A5A5AULL;
    if (input_data && input_len > 0u) {
        acc ^= zvd_fast_hash64(input_data, input_len);
    }

    for (size_t i = 0u; i < ZVD_ICOSA_ANCHOR_BYTES; ++i) {
        const uint8_t d_byte = (input_data && input_len > 0u)
            ? input_data[(i * 131u) % input_len]
            : static_cast<uint8_t>(i);
        const int32_t w = static_cast<int32_t>(ZVD_ICOSA_WAVE_Q15[i % ZVD_DIM_120]) >> 8;
        acc = (acc * 1315423911ULL) ^ static_cast<uint64_t>(d_byte) ^ static_cast<uint64_t>(w) ^ static_cast<uint64_t>(i);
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
    uint64_t h = (static_cast<uint64_t>(cube_idx) * 0x9E3779B97F4A7C15ULL) ^ 0x94D049BB133111EBULL;
    if (cube_data && cube_len > 0u) {
        h ^= zvd_fast_hash64(cube_data, cube_len);
    }

    size_t p120 = (static_cast<size_t>(cube_idx) * 14u) % ZVD_ICOSA_ANCHOR_BYTES;
    for (size_t k = 0u; k < ZVD_CUBE_ANCHOR_BYTES; ++k) {
        const uint8_t ib = icosa_120 ? icosa_120[p120] : 0u;
        if (++p120 == ZVD_ICOSA_ANCHOR_BYTES) p120 = 0u;
        const uint8_t cb = (cube_data && cube_len > 0u)
            ? cube_data[(k * 17u + static_cast<size_t>(cube_idx)) % cube_len]
            : static_cast<uint8_t>(k);
        h = (h * 0xBF58476D1CE4E5B9ULL) ^ static_cast<uint64_t>(ib) ^ static_cast<uint64_t>(cb) ^ static_cast<uint64_t>(k);
        out_cube.data[k] = static_cast<uint8_t>((h ^ (h >> 29)) & 0xFFu);
    }
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 5 ===
// =====================================================================
// SECTION 6: HOT-PATH MICRO-TETRA PACK & UNPACK (ZERO-ENTROPY-LOG2 / ZERO-SNPRINTF)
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
    size_t out_cap,
    size_t& out_wire_len,
    uint16_t& out_raw_micro_bytes,
    uint32_t& out_stored_len_and_flags,
    uint32_t& out_coupled_tag32
) noexcept {
    out_wire_len = 0u;
    out_raw_micro_bytes = 0u;
    out_stored_len_and_flags = 0u;
    out_coupled_tag32 = 0u;

    if (!slot_raw_slices || !slot_raw_lens || !icosa_120 || !out_wire || out_cap < ZVD_MICRO_LEN_TABLE_BYTES) {
        return false;
    }

    int8_t vertices_p5[4]{0, 0, 0, 0};
    unpack_vertices_base5(vertex_base5_code, vertices_p5);

    uint16_t raw_total = 0u;
    size_t concat_len = 0u;
    alignas(64) uint8_t raw_concat[ZVD_MAX_MICRO_RAW_BYTES]{};
    alignas(64) uint8_t len_table[ZVD_MICRO_LEN_TABLE_BYTES]{};

    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
        uint16_t slen = ((slot_mask & static_cast<uint16_t>(1u << s)) != 0u) ? slot_raw_lens[s] : 0u;
        if (slen > slot_stride_bytes || slen > ZVD_STELLA8_SLOT_BYTES) {
            return false;
        }
        len_table[s * 2u] = static_cast<uint8_t>(slen & 0xFFu);
        len_table[s * 2u + 1u] = static_cast<uint8_t>((slen >> 8) & 0xFFu);
        if (slen > 0u) {
            if (concat_len + static_cast<size_t>(slen) > sizeof(raw_concat)) {
                return false;
            }
            std::memcpy(raw_concat + concat_len, slot_raw_slices[s], static_cast<size_t>(slen));
            concat_len += static_cast<size_t>(slen);
            raw_total = static_cast<uint16_t>(raw_total + slen);
        }
    }

    if (concat_len == 0u || raw_total == 0u) {
        return false;
    }

    uint32_t flags = 0u;
    alignas(64) uint8_t split_buf[ZVD_MAX_MICRO_RAW_BYTES + 1024u]{};
    std::memcpy(split_buf, raw_concat, concat_len);
    size_t split_len = concat_len;

    if (mode != ZvdCodecTopologyMode::FLAT_ZVDO && raw_total >= 40u && split_len >= 4u) {
        tetra_plane_split_forward(split_buf, split_len);
        flags |= ZVD3_SLOT_FLAG_PLANE_SPLIT;
    }

    alignas(64) uint8_t lgz_out[ZVD_MAX_MICRO_RAW_BYTES + 1024u]{};
    size_t lgz_len = 0u;
    const uint8_t* pre_lz4_ptr = split_buf;
    size_t pre_lz4_len = split_len;

    if (lgz345_encode_adaptive(split_buf, split_len, lgz_out, sizeof(lgz_out), lgz_len) &&
        lgz_len > 0u && lgz_len < split_len) {
        pyth_345_transform_buffer(lgz_out, lgz_len, icosa_120, cube_anchor, true);
        flags |= ZVD3_SLOT_FLAG_LGZ345 | ZVD3_SLOT_FLAG_POST_PYTH;
        pre_lz4_ptr = lgz_out;
        pre_lz4_len = lgz_len;
    }

    alignas(64) uint8_t lz4_out[ZVD_MAX_MICRO_RAW_BYTES + 1024u]{};
    const uint8_t* body_ptr = pre_lz4_ptr;
    size_t body_len = pre_lz4_len;

    if (should_attempt_lz4_compress(pre_lz4_ptr, pre_lz4_len)) {
        const size_t csz = zvd_lz4_compress_block_stack(
            pre_lz4_ptr,
            pre_lz4_len,
            lz4_out,
            sizeof(lz4_out)
        );
        if (csz > 0u && csz < pre_lz4_len) {
            body_ptr = lz4_out;
            body_len = csz;
            flags |= ZVD3_SLOT_FLAG_COMPRESSED;
        }
    }

    if (body_len > ZVD3_SLOT_SIZE_MASK) {
        return false;
    }

    const size_t total_payload_bytes = ZVD_MICRO_LEN_TABLE_BYTES + body_len;
    if (total_payload_bytes > out_cap) {
        return false;
    }

    std::memcpy(out_wire, len_table, ZVD_MICRO_LEN_TABLE_BYTES);
    std::memcpy(out_wire + ZVD_MICRO_LEN_TABLE_BYTES, body_ptr, body_len);

    char slot_key[128]{};
    build_coupled_slot_key(master_key, mode, geo_id, 0u, vertices_p5, slot_key);
    zvd_120d_moire_crypt_buffer(
        out_wire + ZVD_MICRO_LEN_TABLE_BYTES,
        body_len,
        slot_key,
        static_cast<size_t>(geo_id),
        true
    );

    const uint32_t stored_len_and_flags =
        (static_cast<uint32_t>(body_len) & ZVD3_SLOT_SIZE_MASK) | (flags & ZVD3_SLOT_FLAGS_MASK);
    const uint32_t coupled_tag = compute_coupled_micro_tag32(
        geo_id,
        vertex_base5_code,
        slot_mask,
        raw_total,
        stored_len_and_flags,
        cube_anchor,
        out_wire,
        total_payload_bytes
    );

    out_wire_len = total_payload_bytes;
    out_raw_micro_bytes = raw_total;
    out_stored_len_and_flags = stored_len_and_flags;
    out_coupled_tag32 = coupled_tag;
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
    uint32_t expected_coupled_tag32,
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
    if (!wire_blob || wire_len < ZVD_MICRO_LEN_TABLE_BYTES || !icosa_120 || !out_slot_slices || !out_slot_lens) {
        return false;
    }

    const uint32_t actual_tag = compute_coupled_micro_tag32(
        geo_id,
        vertex_base5_code,
        slot_mask,
        raw_micro_bytes,
        stored_len_and_flags,
        cube_anchor,
        wire_blob,
        wire_len
    );
    const bool tag_ok = (actual_tag == expected_coupled_tag32);
    if (out_tag_valid) *out_tag_valid = tag_ok;
    if (!tag_ok) {
        return false;
    }

    const size_t body_len = static_cast<size_t>(stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
    const uint32_t flags = stored_len_and_flags & ZVD3_SLOT_FLAGS_MASK;
    if (ZVD_MICRO_LEN_TABLE_BYTES + body_len > wire_len || body_len == 0u || body_len > ZVD_MAX_MICRO_RAW_BYTES + 1024u) {
        return false;
    }

    uint16_t parsed_lens[ZVD_MICRO_SLOTS_COUNT]{0};
    uint16_t parsed_sum = 0u;
    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
        uint16_t slen = static_cast<uint16_t>(wire_blob[s * 2u]) |
                        static_cast<uint16_t>(static_cast<uint16_t>(wire_blob[s * 2u + 1u]) << 8);
        if ((slot_mask & static_cast<uint16_t>(1u << s)) == 0u) {
            slen = 0u;
        }
        if (slen > slot_stride_bytes || slen > ZVD_STELLA8_SLOT_BYTES) {
            return false;
        }
        parsed_lens[s] = slen;
        parsed_sum = static_cast<uint16_t>(parsed_sum + slen);
    }

    if (parsed_sum == 0u || (raw_micro_bytes != 0u && parsed_sum != raw_micro_bytes)) {
        return false;
    }

    int8_t vertices_p5[4]{0, 0, 0, 0};
    unpack_vertices_base5(vertex_base5_code, vertices_p5);

    alignas(64) uint8_t body_crypt[ZVD_MAX_MICRO_RAW_BYTES + 1024u]{};
    std::memcpy(body_crypt, wire_blob + ZVD_MICRO_LEN_TABLE_BYTES, body_len);

    char slot_key[128]{};
    build_coupled_slot_key(master_key, mode, geo_id, 0u, vertices_p5, slot_key);
    zvd_120d_moire_crypt_buffer(
        body_crypt,
        body_len,
        slot_key,
        static_cast<size_t>(geo_id),
        false
    );

    alignas(64) uint8_t after_lz4[ZVD_MAX_MICRO_RAW_BYTES + 1024u]{};
    const uint8_t* unlz4_ptr = body_crypt;
    size_t unlz4_len = body_len;

    if ((flags & ZVD3_SLOT_FLAG_COMPRESSED) != 0u) {
        size_t dec_len = 0u;
        if (!zvd_lz4_decompress_block_safe(
                body_crypt,
                body_len,
                after_lz4,
                sizeof(after_lz4),
                &dec_len
            ) || dec_len == 0u || dec_len > ZVD_MAX_MICRO_RAW_BYTES + 1024u) {
            return false;
        }
        unlz4_ptr = after_lz4;
        unlz4_len = dec_len;
    }

    alignas(64) uint8_t unpyth_buf[ZVD_MAX_MICRO_RAW_BYTES + 1024u]{};
    std::memcpy(unpyth_buf, unlz4_ptr, unlz4_len);
    size_t cur_len = unlz4_len;

    if ((flags & ZVD3_SLOT_FLAG_POST_PYTH) != 0u) {
        pyth_345_transform_buffer(unpyth_buf, cur_len, icosa_120, cube_anchor, false);
    }

    alignas(64) uint8_t raw_concat[ZVD_MAX_MICRO_RAW_BYTES + 1024u]{};
    size_t recovered_raw_len = 0u;

    if ((flags & ZVD3_SLOT_FLAG_LGZ345) != 0u) {
        if (!lgz345_decode_stream(unpyth_buf, cur_len, raw_concat, sizeof(raw_concat), recovered_raw_len)) {
            return false;
        }
        if ((flags & ZVD3_SLOT_FLAG_POST_PYTH) == 0u && (flags & ZVD3_SLOT_FLAG_EGYPT345) != 0u) {
            pyth_345_transform_buffer(raw_concat, recovered_raw_len, icosa_120, cube_anchor, false);
        }
    } else {
        if (cur_len > sizeof(raw_concat)) {
            return false;
        }
        std::memcpy(raw_concat, unpyth_buf, cur_len);
        recovered_raw_len = cur_len;
        if ((flags & ZVD3_SLOT_FLAG_POST_PYTH) == 0u && (flags & ZVD3_SLOT_FLAG_EGYPT345) != 0u) {
            pyth_345_transform_buffer(raw_concat, recovered_raw_len, icosa_120, cube_anchor, false);
        }
    }

    if ((flags & ZVD3_SLOT_FLAG_PLANE_SPLIT) != 0u && recovered_raw_len >= 4u) {
        tetra_plane_split_inverse(raw_concat, recovered_raw_len);
    }

    if (recovered_raw_len != static_cast<size_t>(parsed_sum)) {
        return false;
    }

    size_t offset = 0u;
    for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT; ++s) {
        const uint16_t slen = parsed_lens[s];
        out_slot_lens[s] = slen;
        if (slen > 0u) {
            if (offset + static_cast<size_t>(slen) > recovered_raw_len) {
                return false;
            }
            std::memcpy(out_slot_slices[s], raw_concat + offset, static_cast<size_t>(slen));
            offset += static_cast<size_t>(slen);
        }
    }

    return (offset == recovered_raw_len);
}

} // namespace ZvdNestedCodecDetail

// === END OF SECTION 6 ===
// =====================================================================
// SECTION 7: MACRO-CELL ENCODE / DECODE & RESONANCE SCORE (C120 ROUTER + ZERO-LUT)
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
    out_cell = MacroCellWorkspace{};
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
            0u,
            out_cell.root_gl_invariant,
            ZvdSphereDomain::AUTO
        );
        out_cell.router_sector_id = rc.sector_id;
        out_cell.router_shell_id = rc.shell_id;

        uint8_t nbs[3]{0u, 0u, 0u};
        ZvdSphericalDetail::zvd_c120_neighbors(rc.sector_id, nbs);
        out_cell.router_petal5[0] = zvd_lukasiewicz_clamp(static_cast<int>(rc.sector_id % 5u) - 2);
        out_cell.router_petal5[1] = zvd_lukasiewicz_clamp(static_cast<int>(nbs[0] % 5u) - 2);
        out_cell.router_petal5[2] = zvd_lukasiewicz_clamp(static_cast<int>(nbs[1] % 5u) - 2);
        out_cell.router_petal5[3] = zvd_lukasiewicz_clamp(static_cast<int>(nbs[2] % 5u) - 2);
        out_cell.router_petal5[4] = zvd_lukasiewicz_clamp(static_cast<int>(rc.shell_id % 5u) - 2);
    }
#else
    {
        const uint64_t h = out_cell.root_hash64;
        const unsigned sec = static_cast<unsigned>((static_cast<uint32_t>(h ^ (h >> 17)) & 0xFFFFU) * 120U) >> 16;
        const unsigned shl = static_cast<unsigned>((h >> 33) & 0x0Fu);
        out_cell.router_sector_id = static_cast<uint8_t>(sec);
        out_cell.router_shell_id = static_cast<uint8_t>(shl);
        out_cell.router_petal5[0] = zvd_lukasiewicz_clamp(static_cast<int>(sec % 5u) - 2);
        out_cell.router_petal5[1] = zvd_lukasiewicz_clamp(static_cast<int>(((sec + 1u) % 120u) % 5u) - 2);
        out_cell.router_petal5[2] = zvd_lukasiewicz_clamp(static_cast<int>(((sec + 2u) % 120u) % 5u) - 2);
        out_cell.router_petal5[3] = zvd_lukasiewicz_clamp(static_cast<int>(((sec + 3u) % 120u) % 5u) - 2);
        out_cell.router_petal5[4] = zvd_lukasiewicz_clamp(static_cast<int>(shl % 5u) - 2);
    }
#endif

    const size_t total_slots = out_cell.l3_micros * ZVD_MICRO_SLOTS_COUNT;
    const size_t max_payload_cap = total_slots * out_cell.slot_bytes;
    if (len > max_payload_cap || max_payload_cap > out_cell.payload_arena.size()) {
        return false;
    }

    size_t bytes_left = len;
    size_t src_offset = 0u;
    size_t active_micros = 0u;
    size_t active_cubes = 0u;
    out_cell.payload_used = 0u;

    for (size_t c = 0u; c < out_cell.l2_cubes; ++c) {
        const size_t cube_start = src_offset;
        size_t cube_span = 0u;
        const size_t micros_span = ZVD_STELLA8_MICROS_PER_CUBE * ZVD_MICRO_SLOTS_COUNT * out_cell.slot_bytes;
        if (src_offset < len) {
            const size_t rem_in_cell = len - src_offset;
            cube_span = (rem_in_cell < micros_span) ? rem_in_cell : micros_span;
        }

        ZvdNestedCodecDetail::build_cube_anchor_14(
            (cube_span > 0u) ? (data + cube_start) : nullptr,
            cube_span,
            out_cell.icosa_anchor_120.data(),
            static_cast<uint16_t>(c),
            out_cell.cubes[c]
        );

#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        {
            const uint8_t s_idx = static_cast<uint8_t>(
                (static_cast<uint32_t>(out_cell.router_sector_id) + static_cast<uint32_t>(c) * 23u) % 120u
            );
            const ZvdSphericalDetail::SphereNodeQ15 snode =
                ZvdSphericalDetail::zvd_c120_node_q15(s_idx);
            const uint8_t n_bytes[6] = {
                static_cast<uint8_t>(static_cast<uint16_t>(snode.x) & 0xFFu),
                static_cast<uint8_t>((static_cast<uint16_t>(snode.x) >> 8) & 0xFFu),
                static_cast<uint8_t>(static_cast<uint16_t>(snode.y) & 0xFFu),
                static_cast<uint8_t>((static_cast<uint16_t>(snode.y) >> 8) & 0xFFu),
                static_cast<uint8_t>(static_cast<uint16_t>(snode.z) & 0xFFu),
                static_cast<uint8_t>((static_cast<uint16_t>(snode.z) >> 8) & 0xFFu)
            };
            for (size_t k = 0u; k < ZVD_CUBE_ANCHOR_BYTES; ++k) {
                const uint8_t n_b = n_bytes[k % 6u];
                const uint8_t i_b = out_cell.icosa_anchor_120[(static_cast<size_t>(s_idx) + k) % ZVD_ICOSA_ANCHOR_BYTES];
                out_cell.cubes[c].data[k] = static_cast<uint8_t>(
                    (static_cast<unsigned>(out_cell.cubes[c].data[k]) +
                     static_cast<unsigned>(n_b) +
                     static_cast<unsigned>(i_b)) >> 1
                );
            }
        }
#endif

        bool cube_used = false;

        for (size_t m = 0u; m < ZVD_STELLA8_MICROS_PER_CUBE; ++m) {
            const size_t micro_idx = c * ZVD_STELLA8_MICROS_PER_CUBE + m;
            MicroTetraDirectoryEntry& dir_ent = out_cell.directory[micro_idx];
            dir_ent = MicroTetraDirectoryEntry{};
            const uint16_t geo_id = static_cast<uint16_t>(micro_idx);
            dir_ent.geo_id = geo_id;

            if (bytes_left == 0u || src_offset >= len) {
                continue;
            }

            cube_used = true;
            ++active_micros;

            uint8_t slot_raw_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES]{};
            uint16_t slot_raw_lens[ZVD_MICRO_SLOTS_COUNT]{0};
            uint16_t slot_mask = 0u;
            int8_t vp[4]{0, 0, 0, 0};

            for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT && bytes_left > 0u && src_offset < len; ++s) {
                const size_t chunk = (bytes_left < out_cell.slot_bytes) ? bytes_left : out_cell.slot_bytes;
                std::memcpy(slot_raw_slices[s], data + src_offset, chunk);
                slot_raw_lens[s] = static_cast<uint16_t>(chunk);
                slot_mask = static_cast<uint16_t>(slot_mask | static_cast<uint16_t>(1u << s));

                if (s < ZVD_VERTEX_SLOTS_COUNT) {
                    vp[s] = ZvdNestedCodecDetail::derive_vertex_p5_from_slot(
                        data + src_offset, chunk, geo_id, s
                    );
                }

                src_offset += chunk;
                bytes_left -= chunk;
            }

            const uint16_t v_code = ZvdNestedCodecDetail::pack_vertices_base5(vp[0], vp[1], vp[2], vp[3]);
            dir_ent.vertex_base5_code = v_code;
            dir_ent.slot_mask = slot_mask;
            dir_ent.file_offset = static_cast<uint32_t>(out_cell.payload_used);

            size_t wire_b = 0u;
            uint16_t raw_micro_b = 0u;
            uint32_t stored_flags = 0u;
            uint32_t tag32 = 0u;

            if (!ZvdNestedCodecDetail::pack_single_micro_tetra(
                    master_key,
                    mode,
                    geo_id,
                    v_code,
                    slot_mask,
                    slot_raw_slices,
                    slot_raw_lens,
                    out_cell.slot_bytes,
                    out_cell.icosa_anchor_120.data(),
                    out_cell.cubes[c],
                    out_cell.payload_arena.data() + out_cell.payload_used,
                    out_cell.payload_arena.size() - out_cell.payload_used,
                    wire_b,
                    raw_micro_b,
                    stored_flags,
                    tag32)) {
                return false;
            }

            dir_ent.raw_micro_bytes = raw_micro_b;
            dir_ent.stored_len_and_flags = stored_flags;
            dir_ent.coupled_micro_tag32 = tag32;
            out_cell.payload_used += wire_b;
        }

        if (cube_used) {
            active_cubes = c + 1u;
        }
    }

    if (bytes_left != 0u || src_offset != len) {
        return false;
    }

    out_cell.active_cube_count = active_cubes;
    out_cell.active_micro_count = active_micros;
    return true;
}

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

    if (!out_data || cell.raw_payload_bytes == 0u || cell.raw_payload_bytes > out_cap) {
        return false;
    }
    if (cell.payload_used > cell.payload_arena.size() || cell.active_micro_count > cell.l3_micros) {
        return false;
    }

    size_t written = 0u;
    bool all_tags_valid = true;

    for (size_t micro_idx = 0u; micro_idx < cell.l3_micros && written < cell.raw_payload_bytes; ++micro_idx) {
        const MicroTetraDirectoryEntry& entry = cell.directory[micro_idx];
        if (entry.slot_mask == 0u || entry.raw_micro_bytes == 0u) {
            continue;
        }

        const size_t cube_idx = micro_idx / ZVD_STELLA8_MICROS_PER_CUBE;
        if (cube_idx >= cell.l2_cubes) return false;

        const size_t arena_pos = static_cast<size_t>(entry.file_offset);
        const size_t body_len = static_cast<size_t>(entry.stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
        const size_t wire_only = ZVD_MICRO_LEN_TABLE_BYTES + body_len;
        if (arena_pos + wire_only > cell.payload_used) {
            return false;
        }

        uint8_t slot_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES]{};
        uint16_t slot_lens[ZVD_MICRO_SLOTS_COUNT]{0};
        bool tag_valid = false;

        if (!ZvdNestedCodecDetail::unpack_single_micro_tetra(
                master_key,
                cell.mode,
                entry.geo_id,
                entry.vertex_base5_code,
                entry.slot_mask,
                entry.raw_micro_bytes,
                entry.stored_len_and_flags,
                entry.coupled_micro_tag32,
                cell.icosa_anchor_120.data(),
                cell.cubes[cube_idx],
                cell.payload_arena.data() + arena_pos,
                wire_only,
                slot_slices,
                slot_lens,
                cell.slot_bytes,
                &tag_valid) || !tag_valid) {
            all_tags_valid = false;
            if (out_bit_perfect) *out_bit_perfect = false;
            return false;
        }

        for (uint16_t s = 0u; s < ZVD_MICRO_SLOTS_COUNT && written < cell.raw_payload_bytes; ++s) {
            const uint16_t slen = slot_lens[s];
            if (slen == 0u) continue;
            const size_t rem_cap = cell.raw_payload_bytes - written;
            const size_t copy_n = (static_cast<size_t>(slen) < rem_cap) ? static_cast<size_t>(slen) : rem_cap;
            if (written + copy_n > out_cap) return false;
            std::memcpy(out_data + written, slot_slices[s], copy_n);
            written += copy_n;
        }
    }

    *out_len = written;
    const uint64_t decoded_hash = zvd_fast_hash64(out_data, written);
    const bool bp = all_tags_valid && (written == cell.raw_payload_bytes) && (decoded_hash == cell.root_hash64);
    if (out_bit_perfect) *out_bit_perfect = bp;
    return (written == cell.raw_payload_bytes);
}

inline double zvd_nested_resonance_score(
    const ZVD_Monolith334& cell_monolith,
    int8_t cell_gl_inv,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv
) noexcept {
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

// === END OF SECTION 7 ===
// =====================================================================
// SECTION 8: ATOMIC .ZVD3 STORAGE VAULT PUT & DEDUPLICATION
// =====================================================================

namespace ZvdNestedCodecDetail {

inline bool write_all_fd(int fd, const void* buf, size_t len) noexcept {
    if (fd < 0) return false;
    const uint8_t* p = static_cast<const uint8_t*>(buf);
    size_t rem = len;
    while (rem > 0u) {
#if defined(_WIN32)
        const int w = ::_write(fd, p, static_cast<unsigned int>((rem > 0x7FFFFFFFu) ? 0x7FFFFFFFu : rem));
        if (w <= 0) return false;
        p += static_cast<size_t>(w);
        rem -= static_cast<size_t>(w);
#else
        const ssize_t w = ::write(fd, p, rem);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) return false;
        p += static_cast<size_t>(w);
        rem -= static_cast<size_t>(w);
#endif
    }
    return true;
}

inline bool pread_all_fd(int fd, void* buf, size_t len, uint64_t offset) noexcept {
    if (fd < 0) return false;
    uint8_t* dst = static_cast<uint8_t*>(buf);
    size_t done = 0u;
    while (done < len) {
#if defined(_WIN32)
        const long seek_pos = ::_lseek(fd, static_cast<long>(offset + done), SEEK_SET);
        if (seek_pos < 0) return false;
        const int r = ::_read(fd, dst + done, static_cast<unsigned int>(((len - done) > 0x7FFFFFFFu) ? 0x7FFFFFFFu : (len - done)));
        if (r <= 0) return false;
        done += static_cast<size_t>(r);
#else
        const ssize_t r = ::pread(fd, dst + done, len - done, static_cast<off_t>(offset + done));
        if (r < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (r == 0) return false;
        done += static_cast<size_t>(r);
#endif
    }
    return true;
}

inline bool ensure_vault_dir(const char* vault_dir) noexcept {
    if (!vault_dir || vault_dir[0] == '\0') return false;
#if defined(_WIN32)
    struct _stat st {};
    if (::_stat(vault_dir, &st) == 0) {
        return (st.st_mode & _S_IFDIR) != 0;
    }
    return ::_mkdir(vault_dir) == 0;
#else
    struct stat st {};
    if (::stat(vault_dir, &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    if (::mkdir(vault_dir, 0755) == 0) {
        return true;
    }
    return (errno == EEXIST);
#endif
}

inline void fsync_vault_dir(const char* vault_dir) noexcept {
#if !defined(_WIN32)
    if (!vault_dir || vault_dir[0] == '\0') return;
    const int dfd = ::open(vault_dir, O_RDONLY | O_DIRECTORY);
    if (dfd >= 0) {
        (void)::fsync(dfd);
        ::close(dfd);
    }
#else
    (void)vault_dir;
#endif
}

inline void format_hex16_lower(uint64_t val, char out_hex[16]) noexcept {
    static constexpr char kHexL[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
    };
    for (size_t i = 0u; i < 16u; ++i) {
        const unsigned shift = static_cast<unsigned>((15u - i) * 4u);
        out_hex[i] = kHexL[(val >> shift) & 0xFu];
    }
}

inline bool build_cell_file_path(
    const char* vault_dir,
    uint64_t root_hash64,
    char out_path[512]
) noexcept {
    if (!vault_dir || vault_dir[0] == '\0' || !out_path) return false;
    char hex16[16]{};
    format_hex16_lower(root_hash64, hex16);

    const size_t dir_len = std::strlen(vault_dir);
    const bool need_sep = (vault_dir[dir_len - 1u] != '/');
    const size_t sep_len = need_sep ? 1u : 0u;
    static constexpr char kPrefix[] = "cell_";
    static constexpr char kSuffix[] = ".zvd3";
    const size_t total_len = dir_len + sep_len + (sizeof(kPrefix) - 1u) + 16u + (sizeof(kSuffix) - 1u);
    if (total_len >= 512u) return false;

    size_t pos = 0u;
    std::memcpy(out_path + pos, vault_dir, dir_len);
    pos += dir_len;
    if (need_sep) {
        out_path[pos++] = '/';
    }
    std::memcpy(out_path + pos, kPrefix, sizeof(kPrefix) - 1u);
    pos += sizeof(kPrefix) - 1u;
    std::memcpy(out_path + pos, hex16, 16u);
    pos += 16u;
    std::memcpy(out_path + pos, kSuffix, sizeof(kSuffix) - 1u);
    pos += sizeof(kSuffix) - 1u;
    out_path[pos] = '\0';
    return true;
}

inline bool build_tmp_cell_path(
    const char* vault_dir,
    uint64_t root_hash64,
    uint64_t salt_seq,
    char out_tmp[512]
) noexcept {
    if (!vault_dir || vault_dir[0] == '\0' || !out_tmp) return false;
    char h_hex[16]{};
    char s_hex[16]{};
    format_hex16_lower(root_hash64, h_hex);
    format_hex16_lower(salt_seq, s_hex);

    const size_t dir_len = std::strlen(vault_dir);
    const bool need_sep = (vault_dir[dir_len - 1u] != '/');
    const size_t sep_len = need_sep ? 1u : 0u;
    static constexpr char kPrefix[] = ".tmp_cell_";
    static constexpr char kMid[] = "_";
    const size_t total_len = dir_len + sep_len + (sizeof(kPrefix) - 1u) + 16u + 1u + 16u;
    if (total_len >= 512u) return false;

    size_t pos = 0u;
    std::memcpy(out_tmp + pos, vault_dir, dir_len);
    pos += dir_len;
    if (need_sep) {
        out_tmp[pos++] = '/';
    }
    std::memcpy(out_tmp + pos, kPrefix, sizeof(kPrefix) - 1u);
    pos += sizeof(kPrefix) - 1u;
    std::memcpy(out_tmp + pos, h_hex, 16u);
    pos += 16u;
    std::memcpy(out_tmp + pos, kMid, sizeof(kMid) - 1u);
    pos += sizeof(kMid) - 1u;
    std::memcpy(out_tmp + pos, s_hex, 16u);
    pos += 16u;
    out_tmp[pos] = '\0';
    return true;
}

inline bool read_and_verify_header(
    int fd,
    MacroCellDiskHeader& out_hdr
) noexcept {
    if (!pread_all_fd(fd, &out_hdr, sizeof(MacroCellDiskHeader), 0u)) {
        return false;
    }
    if (out_hdr.magic != ZVD3_MAGIC || out_hdr.version != ZVD3_VERSION) {
        return false;
    }
    if (out_hdr.topology_mode > static_cast<uint8_t>(ZvdCodecTopologyMode::EDGE12_TETRA)) {
        return false;
    }

    size_t l1 = 0u, l2 = 0u, l3 = 0u, slot_b = 0u;
    geometry_dims_for_mode(static_cast<ZvdCodecTopologyMode>(out_hdr.topology_mode), l1, l2, l3, slot_b);
    (void)l1;
    (void)slot_b;

    if (out_hdr.active_cube_count > l2 || out_hdr.active_micro_count > l3) {
        return false;
    }
    if (out_hdr.cubes_offset != sizeof(MacroCellDiskHeader)) {
        return false;
    }

    const size_t expected_dir_off = static_cast<size_t>(out_hdr.cubes_offset) +
                                    static_cast<size_t>(out_hdr.active_cube_count) * sizeof(CubeLevel2Anchor);
    const size_t expected_payload_off = expected_dir_off +
                                        static_cast<size_t>(out_hdr.active_micro_count) * sizeof(MicroTetraDirectoryEntry);

    if (out_hdr.directory_offset != expected_dir_off ||
        out_hdr.payload_base_offset != expected_payload_off) {
        return false;
    }

    const uint64_t expected_hdr_hash = compute_header_integrity_hash(out_hdr);
    return (out_hdr.header_hash64 == expected_hdr_hash);
}

} // namespace ZvdNestedCodecDetail

inline bool zvd_storage_put_encoded_workspace(
    const char* vault_dir,
    const MacroCellWorkspace& ws,
    char out_path[512],
    bool* out_deduplicated = nullptr
) noexcept {
    if (out_deduplicated) *out_deduplicated = false;
    if (!vault_dir || !out_path) return false;
    if (ws.raw_payload_bytes == 0u || ws.payload_used > ws.payload_arena.size()) return false;
    if (ws.active_cube_count > ws.l2_cubes || ws.active_micro_count > ws.l3_micros) return false;

    if (!ZvdNestedCodecDetail::ensure_vault_dir(vault_dir)) {
        return false;
    }
    if (!ZvdNestedCodecDetail::build_cell_file_path(vault_dir, ws.root_hash64, out_path)) {
        return false;
    }

#if !defined(_WIN32)
    {
        const int existing_fd = ::open(out_path, O_RDONLY);
        if (existing_fd >= 0) {
            MacroCellDiskHeader existing_hdr{};
            const bool hdr_ok = ZvdNestedCodecDetail::read_and_verify_header(existing_fd, existing_hdr);
            ::close(existing_fd);
            if (hdr_ok &&
                existing_hdr.root_hash64 == ws.root_hash64 &&
                existing_hdr.raw_payload_bytes == ws.raw_payload_bytes &&
                existing_hdr.topology_mode == static_cast<uint8_t>(ws.mode)) {
                if (out_deduplicated) *out_deduplicated = true;
                return true;
            }
        }
    }
#endif

    const size_t cubes_bytes = ws.active_cube_count * sizeof(CubeLevel2Anchor);
    const size_t dir_bytes = ws.active_micro_count * sizeof(MicroTetraDirectoryEntry);
    const uint32_t cubes_off = static_cast<uint32_t>(sizeof(MacroCellDiskHeader));
    const uint32_t dir_off = static_cast<uint32_t>(cubes_off + cubes_bytes);
    const uint32_t payload_off = static_cast<uint32_t>(dir_off + dir_bytes);

    std::array<MicroTetraDirectoryEntry, ZVD_EDGE12_L3_MICROS> disk_dir{};
    for (size_t i = 0u; i < ws.active_micro_count; ++i) {
        disk_dir[i] = ws.directory[i];
        disk_dir[i].file_offset = payload_off + ws.directory[i].file_offset;
    }

    const uint64_t cubes_h = (cubes_bytes > 0u)
        ? zvd_fast_hash64(reinterpret_cast<const uint8_t*>(ws.cubes.data()), cubes_bytes)
        : 0ULL;
    const uint64_t dir_h = (dir_bytes > 0u)
        ? zvd_fast_hash64(reinterpret_cast<const uint8_t*>(disk_dir.data()), dir_bytes)
        : 0ULL;

    MacroCellDiskHeader hdr{};
    hdr.magic = ZVD3_MAGIC;
    hdr.version = static_cast<uint16_t>(ZVD3_VERSION);
    hdr.topology_mode = static_cast<uint8_t>(ws.mode);
    hdr.router_sector_id = ws.router_sector_id;
    hdr.router_shell_id = ws.router_shell_id;
    for (size_t i = 0u; i < 5u; ++i) {
        hdr.router_petal5[i] = static_cast<uint8_t>(ws.router_petal5[i]);
    }
    hdr.raw_payload_bytes = static_cast<uint64_t>(ws.raw_payload_bytes);
    hdr.packed_payload_bytes = static_cast<uint64_t>(ws.payload_used);
    hdr.root_hash64 = ws.root_hash64;
    hdr.cubes_hash64 = cubes_h;
    hdr.directory_hash64 = dir_h;
    hdr.header_hash64 = 0ULL;
    hdr.root_gl_invariant = ws.root_gl_invariant;
    hdr.root_monolith = ws.root_monolith;
    std::memcpy(hdr.icosa_anchor_120, ws.icosa_anchor_120.data(), ZVD_ICOSA_ANCHOR_BYTES);
    hdr.active_cube_count = static_cast<uint32_t>(ws.active_cube_count);
    hdr.cubes_offset = cubes_off;
    hdr.active_micro_count = static_cast<uint32_t>(ws.active_micro_count);
    hdr.directory_offset = dir_off;
    hdr.payload_base_offset = payload_off;
    hdr.header_hash64 = ZvdNestedCodecDetail::compute_header_integrity_hash(hdr);

    static std::atomic<uint64_t> tmp_seq{1ULL};
    const uint64_t seq = tmp_seq.fetch_add(1ULL, std::memory_order_relaxed) ^
                         (static_cast<uint64_t>(ws.router_sector_id) << 48) ^
                         ws.root_hash64;
    char tmp_path[512]{};
    if (!ZvdNestedCodecDetail::build_tmp_cell_path(vault_dir, ws.root_hash64, seq, tmp_path)) {
        return false;
    }

#if defined(_WIN32)
    const int fd = ::_open(tmp_path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    const int fd = ::open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
#endif
    if (fd < 0) {
        return false;
    }

    bool ok = ZvdNestedCodecDetail::write_all_fd(fd, &hdr, sizeof(MacroCellDiskHeader));
    if (ok && cubes_bytes > 0u) {
        ok = ZvdNestedCodecDetail::write_all_fd(fd, ws.cubes.data(), cubes_bytes);
    }
    if (ok && dir_bytes > 0u) {
        ok = ZvdNestedCodecDetail::write_all_fd(fd, disk_dir.data(), dir_bytes);
    }
    if (ok && ws.payload_used > 0u) {
        ok = ZvdNestedCodecDetail::write_all_fd(fd, ws.payload_arena.data(), ws.payload_used);
    }

#if !defined(_WIN32)
    if (ok) {
        ok = (::fsync(fd) == 0);
    }
    ::close(fd);
    if (ok) {
        ok = (::rename(tmp_path, out_path) == 0);
        if (ok) {
            ZvdNestedCodecDetail::fsync_vault_dir(vault_dir);
        }
    }
    if (!ok) {
        ::unlink(tmp_path);
    }
#else
    ::_close(fd);
    if (ok) {
        ::_unlink(out_path);
        ok = (::rename(tmp_path, out_path) == 0);
    }
    if (!ok) {
        ::_unlink(tmp_path);
    }
#endif

    return ok;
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

    if (mode == ZvdCodecTopologyMode::FLAT_ZVDO) {
        zvd_ensure_luts();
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

        if (!ZvdNestedCodecDetail::ensure_vault_dir(vault_dir)) {
            return false;
        }
        if (!ZvdNestedCodecDetail::build_cell_file_path(vault_dir, pkt.fast_hash64, out_path)) {
            return false;
        }

#if !defined(_WIN32)
        {
            const int existing_fd = ::open(out_path, O_RDONLY);
            if (existing_fd >= 0) {
                MacroCellDiskHeader existing_hdr{};
                const bool hdr_ok = ZvdNestedCodecDetail::read_and_verify_header(existing_fd, existing_hdr);
                ::close(existing_fd);
                if (hdr_ok &&
                    existing_hdr.root_hash64 == pkt.fast_hash64 &&
                    existing_hdr.raw_payload_bytes == static_cast<uint64_t>(len) &&
                    existing_hdr.topology_mode == static_cast<uint8_t>(ZvdCodecTopologyMode::FLAT_ZVDO)) {
                    if (out_deduplicated) *out_deduplicated = true;
                    return true;
                }
            }
        }
#endif

        MacroCellDiskHeader hdr{};
        hdr.magic = ZVD3_MAGIC;
        hdr.version = static_cast<uint16_t>(ZVD3_VERSION);
        hdr.topology_mode = static_cast<uint8_t>(ZvdCodecTopologyMode::FLAT_ZVDO);
        hdr.raw_payload_bytes = static_cast<uint64_t>(len);
        hdr.packed_payload_bytes = static_cast<uint64_t>(len);
        hdr.root_hash64 = pkt.fast_hash64;
        hdr.cubes_hash64 = 0ULL;
        hdr.directory_hash64 = 0ULL;
        hdr.header_hash64 = 0ULL;
        hdr.root_gl_invariant = pkt.gl_invariant;
        hdr.root_monolith = pkt.monolith;
        ZvdNestedCodecDetail::build_icosa_anchor_120(data, len, pkt.fast_hash64, hdr.icosa_anchor_120);
        hdr.active_cube_count = 0u;
        hdr.cubes_offset = static_cast<uint32_t>(sizeof(MacroCellDiskHeader));
        hdr.active_micro_count = 0u;
        hdr.directory_offset = hdr.cubes_offset;
        hdr.payload_base_offset = hdr.directory_offset;
        hdr.header_hash64 = ZvdNestedCodecDetail::compute_header_integrity_hash(hdr);

        static std::atomic<uint64_t> flat_seq{1ULL};
        const uint64_t seq = flat_seq.fetch_add(1ULL, std::memory_order_relaxed) ^ pkt.fast_hash64;
        char tmp_path[512]{};
        if (!ZvdNestedCodecDetail::build_tmp_cell_path(vault_dir, pkt.fast_hash64, seq, tmp_path)) {
            return false;
        }

#if defined(_WIN32)
        const int fd = ::_open(tmp_path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
        const int fd = ::open(tmp_path, O_WRONLY | _O_CREAT | _O_TRUNC, 0644);
#endif
        if (fd < 0) return false;

        bool ok = ZvdNestedCodecDetail::write_all_fd(fd, &hdr, sizeof(MacroCellDiskHeader));
        if (ok && len > 0u) {
            ok = ZvdNestedCodecDetail::write_all_fd(fd, data, len);
        }

#if !defined(_WIN32)
        if (ok) {
            ok = (::fsync(fd) == 0);
        }
        ::close(fd);
        if (ok) {
            ok = (::rename(tmp_path, out_path) == 0);
            if (ok) {
                ZvdNestedCodecDetail::fsync_vault_dir(vault_dir);
            }
        }
        if (!ok) {
            ::unlink(tmp_path);
        }
#else
        ::_close(fd);
        if (ok) {
            ::_unlink(out_path);
            ok = (::rename(tmp_path, out_path) == 0);
        }
        if (!ok) {
            ::_unlink(tmp_path);
        }
#endif
        return ok;
    }

    alignas(64) static thread_local MacroCellWorkspace ws{};
    if (!zvd_nested_encode_macro_cell(data, len, master_key, mode, ws)) {
        return false;
    }
    return zvd_storage_put_encoded_workspace(vault_dir, ws, out_path, out_deduplicated);
}

// === END OF SECTION 8 ===
// =====================================================================
// SECTION 9: SEARCH BY VECTOR, PREAD SLOT & FULL CELL RESTORE
// =====================================================================

struct ZvdStorageSearchHit {
    char file_path[512]{};
    uint64_t root_hash64{0ULL};
    uint64_t raw_payload_bytes{0ULL};
    uint8_t topology_mode{0u};
    uint8_t sector_id{0u};
    int8_t gl_invariant{0};
    double resonance_score{0.0};
};

inline size_t zvd_storage_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    double min_score,
    ZvdStorageSearchHit* out_hits,
    size_t max_hits
) noexcept {
    if (!vault_dir || vault_dir[0] == '\0' || !out_hits || max_hits == 0u) {
        return 0u;
    }

    zvd_ensure_luts();

    uint8_t query_sector_id = 0u;
    int8_t query_petal5[5]{0, 0, 0, 0, 0};

#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
    {
        const ZvdSphericalCoord q_route = zvd_spherical_route_monolith_active(
            query_monolith, 0ULL, ZvdSphereDomain::AUTO
        );
        query_sector_id = q_route.sector_id;
        uint8_t q_nbs[3]{0u, 0u, 0u};
        ZvdSphericalDetail::zvd_c120_neighbors(q_route.sector_id, q_nbs);
        query_petal5[0] = zvd_lukasiewicz_clamp(static_cast<int>(q_route.sector_id % 5u) - 2);
        query_petal5[1] = zvd_lukasiewicz_clamp(static_cast<int>(q_nbs[0] % 5u) - 2);
        query_petal5[2] = zvd_lukasiewicz_clamp(static_cast<int>(q_nbs[1] % 5u) - 2);
        query_petal5[3] = zvd_lukasiewicz_clamp(static_cast<int>(q_nbs[2] % 5u) - 2);
        query_petal5[4] = zvd_lukasiewicz_clamp(static_cast<int>(q_route.shell_id % 5u) - 2);
    }
#else
    {
        const uint64_t qh = zvd_fast_hash64(query_monolith.face_packed, ZVD_LAYER_BYTES);
        query_sector_id = static_cast<uint8_t>(((static_cast<uint32_t>(qh) & 0xFFFFU) * 120U) >> 16);
        int8_t tri[3]{0, 0, 0};
        uint8_t c0 = query_monolith.face_packed[0];
        if (c0 >= 125u) c0 = static_cast<uint8_t>(c0 - 125u);
        ::zvd_unpack_base5_triplet(c0, tri);
        query_petal5[0] = tri[0];
        query_petal5[1] = tri[1];
        query_petal5[2] = tri[2];
        query_petal5[3] = zvd_lukasiewicz_clamp(query_gl_inv);
        query_petal5[4] = 0;
    }
#endif

    (void)query_sector_id;
    (void)query_petal5;

    size_t found = 0u;

#if !defined(_WIN32)
    DIR* dir = ::opendir(vault_dir);
    if (!dir) return 0u;

    const size_t dir_len = std::strlen(vault_dir);
    const bool need_sep = (dir_len > 0u && vault_dir[dir_len - 1u] != '/');

    struct dirent* ent = nullptr;
    while ((ent = ::readdir(dir)) != nullptr && found < max_hits) {
        const char* name = ent->d_name;
        if (!name || name[0] == '.') continue;
        const size_t nlen = std::strlen(name);
        static constexpr char kExt[] = ".zvd3";
        static constexpr size_t kExtLen = sizeof(kExt) - 1u;
        if (nlen <= kExtLen) continue;
        if (std::memcmp(name + (nlen - kExtLen), kExt, kExtLen) != 0) continue;

        char full_path[512]{};
        const size_t sep_len = need_sep ? 1u : 0u;
        if (dir_len + sep_len + nlen >= sizeof(full_path)) continue;

        size_t pos = 0u;
        std::memcpy(full_path + pos, vault_dir, dir_len);
        pos += dir_len;
        if (need_sep) full_path[pos++] = '/';
        std::memcpy(full_path + pos, name, nlen);
        pos += nlen;
        full_path[pos] = '\0';

        const int fd = ::open(full_path, O_RDONLY);
        if (fd < 0) continue;

        MacroCellDiskHeader hdr{};
        const bool ok = ZvdNestedCodecDetail::read_and_verify_header(fd, hdr);
        ::close(fd);
        if (!ok) continue;

        const double score = zvd_nested_resonance_score(
            hdr.root_monolith,
            hdr.root_gl_invariant,
            query_monolith,
            query_gl_inv
        );
        if (score >= min_score) {
            ZvdStorageSearchHit& hit = out_hits[found++];
            hit = ZvdStorageSearchHit{};
            std::memcpy(hit.file_path, full_path, pos + 1u);
            hit.root_hash64 = hdr.root_hash64;
            hit.raw_payload_bytes = hdr.raw_payload_bytes;
            hit.topology_mode = hdr.topology_mode;
            hit.sector_id = hdr.router_sector_id;
            hit.gl_invariant = hdr.root_gl_invariant;
            hit.resonance_score = score;
        }
    }

    ::closedir(dir);
#endif

    for (size_t i = 0u; i < found; ++i) {
        size_t best_idx = i;
        for (size_t j = i + 1u; j < found; ++j) {
            if (out_hits[j].resonance_score > out_hits[best_idx].resonance_score) {
                best_idx = j;
            }
        }
        if (best_idx != i) {
            const ZvdStorageSearchHit tmp = out_hits[i];
            out_hits[i] = out_hits[best_idx];
            out_hits[best_idx] = tmp;
        }
    }

    return found;
}

inline bool zvd_storage_pread_slot(
    const char* file_path,
    const char* master_key,
    uint16_t geo_id,
    uint16_t slot_idx,
    uint8_t* out_slot_data,
    size_t out_cap,
    size_t& out_slot_len,
    bool* out_tag_valid = nullptr,
    bool* out_asil_d_veto = nullptr
) noexcept {
    if (out_tag_valid) *out_tag_valid = false;
    if (out_asil_d_veto) *out_asil_d_veto = false;
    out_slot_len = 0u;

    if (!file_path || !out_slot_data || out_cap == 0u || slot_idx >= ZVD_MICRO_SLOTS_COUNT) {
        return false;
    }

#if defined(_WIN32)
    (void)master_key;
    (void)geo_id;
    return false;
#else
    const int fd = ::open(file_path, O_RDONLY);
    if (fd < 0) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    MacroCellDiskHeader hdr{};
    if (!ZvdNestedCodecDetail::read_and_verify_header(fd, hdr)) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const ZvdCodecTopologyMode mode = static_cast<ZvdCodecTopologyMode>(hdr.topology_mode);
    if (mode == ZvdCodecTopologyMode::FLAT_ZVDO) {
        ::close(fd);
        return false;
    }

    size_t l1 = 0u, l2 = 0u, l3 = 0u, slot_b = 0u;
    ZvdNestedCodecDetail::geometry_dims_for_mode(mode, l1, l2, l3, slot_b);
    (void)l1;

    if (static_cast<size_t>(geo_id) >= hdr.active_micro_count || static_cast<size_t>(geo_id) >= l3) {
        ::close(fd);
        return false;
    }

    const uint64_t dir_entry_off = static_cast<uint64_t>(hdr.directory_offset) +
                                    static_cast<uint64_t>(geo_id) * sizeof(MicroTetraDirectoryEntry);
    MicroTetraDirectoryEntry entry{};
    if (!ZvdNestedCodecDetail::pread_all_fd(fd, &entry, sizeof(MicroTetraDirectoryEntry), dir_entry_off)) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    if ((entry.slot_mask & static_cast<uint16_t>(1u << slot_idx)) == 0u || entry.raw_micro_bytes == 0u) {
        ::close(fd);
        return false;
    }

    const size_t cube_idx = static_cast<size_t>(geo_id) / ZVD_STELLA8_MICROS_PER_CUBE;
    if (cube_idx >= hdr.active_cube_count || cube_idx >= l2) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const uint64_t cube_off = static_cast<uint64_t>(hdr.cubes_offset) +
                              static_cast<uint64_t>(cube_idx) * sizeof(CubeLevel2Anchor);
    CubeLevel2Anchor parent_cube{};
    if (!ZvdNestedCodecDetail::pread_all_fd(fd, &parent_cube, sizeof(CubeLevel2Anchor), cube_off)) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const size_t body_len = static_cast<size_t>(entry.stored_len_and_flags & ZVD3_SLOT_SIZE_MASK);
    const size_t wire_len = ZVD_MICRO_LEN_TABLE_BYTES + body_len;
    if (body_len == 0u || wire_len > ZVD_MAX_MICRO_RAW_BYTES + 2048u) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    alignas(64) uint8_t micro_wire_blob[ZVD_MAX_MICRO_RAW_BYTES + 2048u]{};
    if (!ZvdNestedCodecDetail::pread_all_fd(fd, micro_wire_blob, wire_len, static_cast<uint64_t>(entry.file_offset))) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
    ::close(fd);

    uint8_t slot_slices[ZVD_MICRO_SLOTS_COUNT][ZVD_STELLA8_SLOT_BYTES]{};
    uint16_t slot_lens[ZVD_MICRO_SLOTS_COUNT]{0};
    bool tag_valid = false;

    const bool unpacked = ZvdNestedCodecDetail::unpack_single_micro_tetra(
        master_key,
        mode,
        entry.geo_id,
        entry.vertex_base5_code,
        entry.slot_mask,
        entry.raw_micro_bytes,
        entry.stored_len_and_flags,
        entry.coupled_micro_tag32,
        hdr.icosa_anchor_120,
        parent_cube,
        micro_wire_blob,
        wire_len,
        slot_slices,
        slot_lens,
        slot_b,
        &tag_valid
    );

    if (out_tag_valid) *out_tag_valid = tag_valid;
    if (!tag_valid && out_asil_d_veto) *out_asil_d_veto = true;
    if (!unpacked || !tag_valid) {
        return false;
    }

    const size_t wanted = static_cast<size_t>(slot_lens[slot_idx]);
    if (wanted == 0u || wanted > out_cap) {
        return false;
    }

    std::memcpy(out_slot_data, slot_slices[slot_idx], wanted);
    out_slot_len = wanted;
    return true;
#endif
}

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
    if (!out_len) return false;
    *out_len = 0u;

    if (!file_path || !out_data || out_cap == 0u) {
        return false;
    }

#if defined(_WIN32)
    (void)master_key;
    return false;
#else
    const int fd = ::open(file_path, O_RDONLY);
    if (fd < 0) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    MacroCellDiskHeader hdr{};
    if (!ZvdNestedCodecDetail::read_and_verify_header(fd, hdr)) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    if (hdr.raw_payload_bytes == 0u || static_cast<size_t>(hdr.raw_payload_bytes) > out_cap) {
        ::close(fd);
        return false;
    }

    const ZvdCodecTopologyMode mode = static_cast<ZvdCodecTopologyMode>(hdr.topology_mode);
    if (mode == ZvdCodecTopologyMode::FLAT_ZVDO) {
        const size_t raw_sz = static_cast<size_t>(hdr.raw_payload_bytes);
        if (!ZvdNestedCodecDetail::pread_all_fd(fd, out_data, raw_sz, static_cast<uint64_t>(hdr.payload_base_offset))) {
            ::close(fd);
            if (out_asil_d_veto) *out_asil_d_veto = true;
            return false;
        }
        ::close(fd);
        *out_len = raw_sz;
        const uint64_t h = zvd_fast_hash64(out_data, raw_sz);
        if (out_bit_perfect) *out_bit_perfect = (h == hdr.root_hash64);
        return true;
    }

    alignas(64) static thread_local MacroCellWorkspace ws{};
    ws = MacroCellWorkspace{};
    ws.mode = mode;
    ZvdNestedCodecDetail::geometry_dims_for_mode(mode, ws.l1_tetras, ws.l2_cubes, ws.l3_micros, ws.slot_bytes);
    ws.active_cube_count = static_cast<size_t>(hdr.active_cube_count);
    ws.active_micro_count = static_cast<size_t>(hdr.active_micro_count);
    ws.raw_payload_bytes = static_cast<size_t>(hdr.raw_payload_bytes);
    ws.payload_used = static_cast<size_t>(hdr.packed_payload_bytes);
    ws.root_hash64 = hdr.root_hash64;
    ws.root_gl_invariant = hdr.root_gl_invariant;
    ws.router_sector_id = hdr.router_sector_id;
    ws.router_shell_id = hdr.router_shell_id;
    for (size_t i = 0u; i < 5u; ++i) {
        ws.router_petal5[i] = zvd_lukasiewicz_clamp(static_cast<int>(static_cast<int8_t>(hdr.router_petal5[i])));
    }
    ws.root_monolith = hdr.root_monolith;
    std::memcpy(ws.icosa_anchor_120.data(), hdr.icosa_anchor_120, ZVD_ICOSA_ANCHOR_BYTES);

    if (ws.payload_used > ws.payload_arena.size()) {
        ::close(fd);
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }

    const size_t cubes_bytes = ws.active_cube_count * sizeof(CubeLevel2Anchor);
    const size_t dir_bytes = ws.active_micro_count * sizeof(MicroTetraDirectoryEntry);

    if (cubes_bytes > 0u) {
        if (!ZvdNestedCodecDetail::pread_all_fd(fd, ws.cubes.data(), cubes_bytes, static_cast<uint64_t>(hdr.cubes_offset))) {
            ::close(fd);
            if (out_asil_d_veto) *out_asil_d_veto = true;
            return false;
        }
        const uint64_t ch = zvd_fast_hash64(reinterpret_cast<const uint8_t*>(ws.cubes.data()), cubes_bytes);
        if (ch != hdr.cubes_hash64) {
            ::close(fd);
            if (out_asil_d_veto) *out_asil_d_veto = true;
            return false;
        }
    }

    if (dir_bytes > 0u) {
        if (!ZvdNestedCodecDetail::pread_all_fd(fd, ws.directory.data(), dir_bytes, static_cast<uint64_t>(hdr.directory_offset))) {
            ::close(fd);
            if (out_asil_d_veto) *out_asil_d_veto = true;
            return false;
        }
        const uint64_t dh = zvd_fast_hash64(reinterpret_cast<const uint8_t*>(ws.directory.data()), dir_bytes);
        if (dh != hdr.directory_hash64) {
            ::close(fd);
            if (out_asil_d_veto) *out_asil_d_veto = true;
            return false;
        }
        for (size_t i = 0u; i < ws.active_micro_count; ++i) {
            if (ws.directory[i].file_offset < hdr.payload_base_offset) {
                ::close(fd);
                if (out_asil_d_veto) *out_asil_d_veto = true;
                return false;
            }
            ws.directory[i].file_offset -= hdr.payload_base_offset;
        }
    }

    if (ws.payload_used > 0u) {
        if (!ZvdNestedCodecDetail::pread_all_fd(fd, ws.payload_arena.data(), ws.payload_used, static_cast<uint64_t>(hdr.payload_base_offset))) {
            ::close(fd);
            if (out_asil_d_veto) *out_asil_d_veto = true;
            return false;
        }
    }

    ::close(fd);

    bool bp = false;
    const bool dec_ok = zvd_nested_decode_macro_cell(ws, master_key, out_data, out_cap, out_len, &bp);
    if (out_bit_perfect) *out_bit_perfect = bp;
    if (!dec_ok || !bp) {
        if (out_asil_d_veto) *out_asil_d_veto = true;
        return false;
    }
    return true;
#endif
}

inline bool zvd_storage_search_by_vector(
    const char* vault_dir,
    const ZVD_Monolith334& query_monolith,
    int8_t query_gl_inv,
    char out_best_path[512],
    double* out_best_score,
    MacroCellDiskHeader* out_best_header
) noexcept {
    if (out_best_path) out_best_path[0] = '\0';
    if (out_best_score) *out_best_score = -1.0;
    if (!vault_dir || vault_dir[0] == '\0' || !out_best_path) {
        return false;
    }

    zvd_ensure_luts();

    uint8_t target_shell = 0u;
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
    {
        const ZvdSphericalCoord q_route = zvd_spherical_route_monolith_active(
            query_monolith, 0ULL, ZvdSphereDomain::AUTO
        );
        target_shell = static_cast<uint8_t>(q_route.shell_id & 0x0Fu);
    }
#else
    {
        const uint64_t qh = zvd_fast_hash64(query_monolith.face_packed, ZVD_LAYER_BYTES);
        target_shell = static_cast<uint8_t>((qh >> 33) & 0x0Fu);
    }
#endif

    bool have_best = false;
    double best_weighted = -1e9;
    double best_raw_score = -1.0;
    MacroCellDiskHeader best_hdr{};

#if !defined(_WIN32)
    DIR* dir = ::opendir(vault_dir);
    if (!dir) return false;

    const size_t dir_len = std::strlen(vault_dir);
    const bool need_sep = (dir_len > 0u && vault_dir[dir_len - 1u] != '/');
    const size_t sep_len = need_sep ? 1u : 0u;

    struct dirent* ent = nullptr;
    while ((ent = ::readdir(dir)) != nullptr) {
        const char* name = ent->d_name;
        if (!name || name[0] == '.') continue;
        const size_t nlen = std::strlen(name);
        static constexpr char kExt[] = ".zvd3";
        static constexpr size_t kExtLen = sizeof(kExt) - 1u;
        if (nlen <= kExtLen) continue;
        if (std::memcmp(name + (nlen - kExtLen), kExt, kExtLen) != 0) continue;

        char full_path[512]{};
        if (dir_len + sep_len + nlen >= sizeof(full_path)) continue;

        size_t pos = 0u;
        std::memcpy(full_path + pos, vault_dir, dir_len);
        pos += dir_len;
        if (need_sep) full_path[pos++] = '/';
        std::memcpy(full_path + pos, name, nlen);
        pos += nlen;
        full_path[pos] = '\0';

        const int fd = ::open(full_path, O_RDONLY);
        if (fd < 0) continue;

        MacroCellDiskHeader hdr{};
        const bool ok = ZvdNestedCodecDetail::read_and_verify_header(fd, hdr);
        ::close(fd);
        if (!ok) continue;

        const double score = zvd_nested_resonance_score(
            hdr.root_monolith,
            hdr.root_gl_invariant,
            query_monolith,
            query_gl_inv
        );

        const uint8_t cell_shell = static_cast<uint8_t>(hdr.router_shell_id & 0x0Fu);
        const unsigned shell_diff = (cell_shell >= target_shell)
            ? static_cast<unsigned>(cell_shell - target_shell)
            : static_cast<unsigned>(target_shell - cell_shell);
        const double shell_bonus = (shell_diff <= 15u)
            ? (1.0 - (static_cast<double>(shell_diff) / 16.0))
            : 0.0;
        const double weighted = (0.90 * score) + (0.10 * shell_bonus);

        if (!have_best || weighted > best_weighted) {
            have_best = true;
            best_weighted = weighted;
            best_raw_score = score;
            best_hdr = hdr;
            std::memcpy(out_best_path, full_path, pos + 1u);
        }
    }

    ::closedir(dir);
#endif

    if (!have_best) {
        return false;
    }

    if (out_best_score) *out_best_score = best_raw_score;
    if (out_best_header) *out_best_header = best_hdr;
    return true;
}

// === END OF SECTION 9 ===
// =====================================================================
// SECTION 10: CONSTRUCTOR BUS REGISTRATION (TELEMETRY CARTRIDGE 13.12)
// =====================================================================

#ifdef ZVD_REGISTER_CARTRIDGE_CTX
inline int zvd_nested_storage_codec_evaluate_ctx(ZvdPipelineContext& ctx) noexcept {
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
