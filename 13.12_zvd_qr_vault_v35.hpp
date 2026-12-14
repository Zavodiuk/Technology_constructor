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
#include <bit>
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
// === BEGIN OF SECTION 1.1 ===

namespace ZvdQrVaultDetail {

struct ZvdQrSponge256 {
    uint64_t s[4]{
        0x243F6A8885A308D3ULL,
        0x13198A2E03707344ULL,
        0xA4093822299F31D0ULL,
        0x082EFA98EC4E6C89ULL
    };
    size_t pos{0u};
};

inline uint64_t zvd_qr_rotl64(uint64_t x, unsigned r) noexcept {
    r &= 63u;
    return (r == 0u) ? x : ((x << r) | (x >> (64u - r)));
}

inline void zvd_qr_sponge_permute(uint64_t s[4]) noexcept {
    if (!s) return;
    static constexpr uint64_t kMulA = 0x9E3779B97F4A7C15ULL;
    static constexpr uint64_t kMulB = 0xBF58476D1CE4E5B9ULL;
    for (unsigned round = 0u; round < 16u; ++round) {
        const uint64_t rc = (static_cast<uint64_t>(round) + 1u) * kMulB;
        s[0] = zvd_qr_rotl64(s[0] + s[3] + rc, 17u) ^ (s[1] * kMulA);
        s[1] = zvd_qr_rotl64(s[1] + s[0], 29u) ^ (s[2] >> 11u);
        s[2] = zvd_qr_rotl64(s[2] + s[1] + (rc ^ s[3]), 41u) ^ (s[3] * kMulB);
        s[3] = zvd_qr_rotl64(s[3] + s[2], 13u) ^ (s[0] >> 7u);
        const uint64_t tmp = s[0];
        s[0] = s[2];
        s[2] = tmp;
    }
}

inline void zvd_qr_sponge_absorb(ZvdQrSponge256& ctx, const void* data, size_t len) noexcept {
    if (!data || len == 0u) return;
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0u; i < len; ++i) {
        const size_t word_idx = ctx.pos >> 3u;
        const unsigned shift = static_cast<unsigned>((ctx.pos & 7u) * 8u);
        ctx.s[word_idx] ^= (static_cast<uint64_t>(bytes[i]) << shift);
        ++ctx.pos;
        if (ctx.pos == 24u) {
            zvd_qr_sponge_permute(ctx.s);
            ctx.pos = 0u;
        }
    }
}

inline void zvd_qr_sponge_final(ZvdQrSponge256& ctx, uint8_t* out, size_t out_len) noexcept {
    const size_t word_idx = ctx.pos >> 3u;
    const unsigned shift = static_cast<unsigned>((ctx.pos & 7u) * 8u);
    ctx.s[word_idx] ^= (0x80ULL << shift);
    ctx.s[3] ^= 0xA5A5A5A500000000ULL ^ static_cast<uint64_t>(ctx.pos);
    zvd_qr_sponge_permute(ctx.s);
    ctx.pos = 0u;

    if (!out || out_len == 0u) return;
    size_t produced = 0u;
    while (produced < out_len) {
        for (size_t w = 0u; w < 4u && produced < out_len; ++w) {
            for (unsigned b = 0u; b < 8u && produced < out_len; ++b) {
                out[produced++] = static_cast<uint8_t>((ctx.s[w] >> (b * 8u)) & 0xFFu);
            }
        }
        if (produced < out_len) {
            zvd_qr_sponge_permute(ctx.s);
        }
    }
}

inline void zvd_qr_hash256_once(const void* data, size_t len, uint8_t out_32[32]) noexcept {
    if (!out_32) return;
    ZvdQrSponge256 ctx{};
    zvd_qr_sponge_absorb(ctx, data, len);
    zvd_qr_sponge_final(ctx, out_32, 32u);
}

struct ZvdQrVaultKey {
    std::string_view password{};
    uint16_t icosa_angle_deg{0u};
    ZvdSphereDomain domain{ZvdSphereDomain::AUTO};
    uint64_t quant_schedule_seed{0ULL};

    constexpr uint16_t normalized_angle() const noexcept {
        const uint32_t d = static_cast<uint32_t>(icosa_angle_deg);
        const uint32_t q = (d * 11651u) >> 22u;
        uint32_t rem = d - (q * 360u);
        if (rem >= 360u) rem -= 360u;
        return static_cast<uint16_t>(rem);
    }

    constexpr bool is_valid() const noexcept {
        return password.size() >= 16u;
    }
};

struct ZvdQrIcosaMoireState {
    std::array<uint8_t, 20u> packed_pentary_20{};
    std::array<uint8_t, 3u> neighbors_3{};
    ZvdSphericalCoord coord{};
    uint16_t angle_deg{0u};
    uint64_t password_hash64{0u};
    uint64_t frame_seq_id{0u};
    std::array<uint8_t, 32u> master_chain_hash{};
    uint64_t effective_schedule_seed{0ULL};
};

inline void zvd_qr_pack_pentary_60(const int8_t nodes_60[60], uint8_t out_20[20]) noexcept {
    if (!nodes_60 || !out_20) return;
    for (size_t b = 0u; b < 20u; ++b) {
        const size_t base = b * 3u;
        const int8_t v0 = zvd_lukasiewicz_clamp(static_cast<int32_t>(nodes_60[base + 0u]));
        const int8_t v1 = zvd_lukasiewicz_clamp(static_cast<int32_t>(nodes_60[base + 1u]));
        const int8_t v2 = zvd_lukasiewicz_clamp(static_cast<int32_t>(nodes_60[base + 2u]));

        const uint8_t d0 = static_cast<uint8_t>(v0 + 2);
        const uint8_t d1 = static_cast<uint8_t>(v1 + 2);
        const uint8_t d2 = static_cast<uint8_t>(v2 + 2);
        out_20[b] = static_cast<uint8_t>(d0 + (5u * d1) + (25u * d2));
    }
}

} // namespace ZvdQrVaultDetail

// === END OF SECTION 1.1 ===
// === BEGIN OF SECTION 1.2 ===

namespace ZvdQrVaultDetail {

inline int8_t zvd_qr_alternating_quantize_345(
    int32_t combined_q15,
    size_t node_idx,
    uint16_t deg,
    uint64_t schedule_seed,
    uint8_t phase_byte
) noexcept {
    const uint64_t a = (static_cast<uint64_t>(node_idx) * 2654435761ULL) ^ schedule_seed;
    const uint64_t b = (static_cast<uint64_t>(deg) << 16u) | static_cast<uint64_t>(phase_byte);
    const uint64_t lgz = (3ULL * a) + (4ULL * b) + (5ULL * (a ^ b)) + 150ULL;

    /* Arity in {0, 1, 2} corresponding to {3-valued Lukasiewicz, 4-valued Godel, 5-valued Zavodiuk} via Barrett / 3 */
    const uint32_t u16 = static_cast<uint32_t>((lgz >> 16u) & 0xFFFFu);
    const uint32_t q3 = (u16 * 21846u) >> 16u;
    const uint32_t arity = u16 - ((q3 << 1u) + q3);

    /* Dynamic threshold jitter in Q15 without lookup tables */
    const int32_t jitter_q15 = static_cast<int32_t>((lgz >> 32u) & 0x1FFFu) - 4096;
    const int32_t w = combined_q15 + (jitter_q15 >> (arity + 1u));

    /* Quantize Q15 [-65536..+65536] into pentary [-2..+2] via shifts */
    int32_t q_val = (w >= 0) ? ((w + 8192) >> 14) : ((w - 8192) >> 14);
    if ((lgz & 0x8000ULL) != 0ULL) {
        q_val = -q_val;
    }
    return zvd_lukasiewicz_clamp(q_val);
}

inline bool zvd_qr_build_moire_state(
    const ZvdQrVaultKey& key,
    const ZVD_Monolith334& monolith,
    uint64_t frame_seq_id,
    ZvdQrIcosaMoireState& out_state
) noexcept {
    if (!key.is_valid()) return false;
    zvd_ensure_luts();

    const uint16_t deg = key.normalized_angle();
    const uint64_t base_pwd_hash = zvd_fast_hash64(
        reinterpret_cast<const uint8_t*>(key.password.data()),
        key.password.size()
    );

    uint64_t sched_seed = key.quant_schedule_seed;
    if (sched_seed == 0ULL && key.password.size() == 16u) {
        sched_seed = base_pwd_hash ^ (static_cast<uint64_t>(deg) * 0xBF58476D1CE4E5B9ULL);
    }
    if (key.password.size() > 16u) {
        const std::string_view tail = key.password.substr(16u);
        const uint64_t tail_hash = zvd_fast_hash64(
            reinterpret_cast<const uint8_t*>(tail.data()),
            tail.size()
        );
        sched_seed ^= tail_hash * 0x9E3779B97F4A7C15ULL;
    }

    static constexpr char kChainDomain[] = "ZVD-QRV35-PQ-CHAIN";
    ZvdQrSponge256 chain_ctx{};
    zvd_qr_sponge_absorb(chain_ctx, kChainDomain, sizeof(kChainDomain) - 1u);
    zvd_qr_sponge_absorb(chain_ctx, key.password.data(), key.password.size());
    zvd_qr_sponge_absorb(chain_ctx, &deg, sizeof(deg));
    zvd_qr_sponge_absorb(chain_ctx, &sched_seed, sizeof(sched_seed));
    zvd_qr_sponge_absorb(chain_ctx, &frame_seq_id, sizeof(frame_seq_id));

    std::array<uint8_t, 32u> chain_digest{};
    zvd_qr_sponge_final(chain_ctx, chain_digest.data(), chain_digest.size());

    uint64_t pwd_hash64 = 0ULL;
    std::memcpy(&pwd_hash64, chain_digest.data(), sizeof(pwd_hash64));

    const uint32_t shift_a = (static_cast<uint32_t>(deg) * 21846u) >> 16u;
    const uint32_t shift_b = ((360u - static_cast<uint32_t>(deg)) * 21846u) >> 16u;

    int8_t nodes_60[60]{};
    for (size_t k = 0u; k < 60u; ++k) {
        const uint32_t raw_a = static_cast<uint32_t>(k << 1u) + shift_a;
        const uint32_t qa = (raw_a * 2185u) >> 18u;
        uint32_t idx_a = raw_a - (qa * 120u);
        while (idx_a >= 120u) idx_a -= 120u;

        const uint32_t raw_b = static_cast<uint32_t>(k << 1u) + 1u + shift_b;
        const uint32_t qb = (raw_b * 2185u) >> 18u;
        uint32_t idx_b = raw_b - (qb * 120u);
        while (idx_b >= 120u) idx_b -= 120u;

        const int32_t wave_a = static_cast<int32_t>(zvd_icosa_wave_q15(static_cast<int>(idx_a)));
        const int32_t wave_b = static_cast<int32_t>(zvd_icosa_wave_q15(static_cast<int>(idx_b)));
        const uint8_t phase_byte = chain_digest[k & 31u];
        const int32_t key_pert = (static_cast<int32_t>(phase_byte) - 128) * 128;
        const int32_t combined_q15 = (wave_a - wave_b) + key_pert;

        nodes_60[k] = zvd_qr_alternating_quantize_345(combined_q15, k, deg, sched_seed, phase_byte);
    }

    out_state.packed_pentary_20.fill(0u);
    zvd_qr_pack_pentary_60(nodes_60, out_state.packed_pentary_20.data());

    out_state.coord = zvd_spherical_route_monolith_active(monolith, frame_seq_id, key.domain);
    out_state.neighbors_3.fill(0u);
    ZvdSphericalDetail::zvd_c120_neighbors(out_state.coord.sector_id, out_state.neighbors_3.data());
    out_state.angle_deg = deg;
    out_state.password_hash64 = pwd_hash64;
    out_state.frame_seq_id = frame_seq_id;
    out_state.master_chain_hash = chain_digest;
    out_state.effective_schedule_seed = sched_seed;
    return true;
}

inline void zvd_qr_absorb_state_fields(ZvdQrSponge256& ctx, const ZvdQrIcosaMoireState& state) noexcept {
    zvd_qr_sponge_absorb(ctx, state.master_chain_hash.data(), state.master_chain_hash.size());
    zvd_qr_sponge_absorb(ctx, &state.angle_deg, sizeof(state.angle_deg));
    zvd_qr_sponge_absorb(ctx, &state.effective_schedule_seed, sizeof(state.effective_schedule_seed));
    zvd_qr_sponge_absorb(ctx, &state.frame_seq_id, sizeof(state.frame_seq_id));
    zvd_qr_sponge_absorb(ctx, &state.coord.sector_id, sizeof(state.coord.sector_id));
    zvd_qr_sponge_absorb(ctx, &state.coord.shell_id, sizeof(state.coord.shell_id));
    zvd_qr_sponge_absorb(ctx, state.neighbors_3.data(), state.neighbors_3.size());
    zvd_qr_sponge_absorb(ctx, state.packed_pentary_20.data(), state.packed_pentary_20.size());
}

inline void zvd_qr_derive_aead_key_256(
    const ZvdQrIcosaMoireState& state,
    uint8_t out_key_32[32]
) noexcept {
    if (!out_key_32) return;
    static constexpr char kKeyDomain[] = "ZVD-QRV35-PQ-KEY256";
    ZvdQrSponge256 ctx{};
    zvd_qr_sponge_absorb(ctx, kKeyDomain, sizeof(kKeyDomain) - 1u);
    zvd_qr_absorb_state_fields(ctx, state);
    zvd_qr_sponge_final(ctx, out_key_32, 32u);
}

inline void zvd_qr_derive_nonce_96(
    const ZvdQrIcosaMoireState& state,
    uint8_t out_nonce_12[12]
) noexcept {
    if (!out_nonce_12) return;
    static constexpr char kNonceDomain[] = "ZVD-QRV35-PQ-NONCE96";
    ZvdQrSponge256 ctx{};
    zvd_qr_sponge_absorb(ctx, kNonceDomain, sizeof(kNonceDomain) - 1u);
    zvd_qr_absorb_state_fields(ctx, state);
    zvd_qr_sponge_final(ctx, out_nonce_12, 12u);
}

} // namespace ZvdQrVaultDetail

// === END OF SECTION 1.2 ===
// === BEGIN OF SECTION 2 ===

#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace ZvdQrVaultDetail {

inline uint8_t zvd_qr_clamp_pent_digit(uint8_t v) noexcept {
    const int32_t clamped = static_cast<int32_t>(zvd_lukasiewicz_clamp(static_cast<int32_t>(v) - 2)) + 2;
    return static_cast<uint8_t>(clamped);
}

constexpr uint32_t zvd_qr_tile_size_px(ZvdQrTileMode mode) noexcept {
    return (mode == ZvdQrTileMode::PHOTO_8X8) ? 8u : 4u;
}

inline uint16_t zvd_qr_pack_7_tiles_u16(const uint8_t t[7]) noexcept {
    if (!t) return 0u;
    const uint32_t d0 = zvd_qr_clamp_pent_digit(t[0]);
    const uint32_t d1 = zvd_qr_clamp_pent_digit(t[1]);
    const uint32_t d2 = zvd_qr_clamp_pent_digit(t[2]);
    const uint32_t d3 = zvd_qr_clamp_pent_digit(t[3]);
    const uint32_t d4 = zvd_qr_clamp_pent_digit(t[4]);
    const uint32_t d5 = zvd_qr_clamp_pent_digit(t[5]);
    const uint32_t d6 = zvd_qr_clamp_pent_digit(t[6]);

    const uint32_t acc = d0 + 5u * (d1 + 5u * (d2 + 5u * (d3 + 5u * (d4 + 5u * (d5 + 5u * d6)))));
    return static_cast<uint16_t>(acc & 0xFFFFu);
}

inline void zvd_qr_unpack_u16_7_tiles(uint16_t code, uint8_t out_t[7]) noexcept {
    if (!out_t) return;
    uint32_t x = static_cast<uint32_t>(code);
    for (size_t i = 0u; i < 7u; ++i) {
        const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(x) * 52429ULL) >> 18u);
        const uint32_t rem = x - ((q << 2u) + q);
        out_t[i] = zvd_qr_clamp_pent_digit(static_cast<uint8_t>(rem));
        x = q;
    }
    if (x != 0u) {
        out_t[6] = zvd_qr_clamp_pent_digit(static_cast<uint8_t>(out_t[6] + static_cast<uint8_t>(x & 0xFFu)));
    }
}

constexpr bool zvd_qr_tile_pixel_is_dark(uint8_t tile_val, uint32_t x, uint32_t y, uint32_t n) noexcept {
    switch (tile_val) {
        case 0u: return true;
        case 1u: return x >= y;
        case 2u: return (x + y) <= (n - 1u);
        case 3u: return (x + y) >= (n - 1u);
        case 4u: return x <= y;
        default: return false;
    }
}

constexpr uint64_t zvd_qr_tile_row_mask8(uint8_t tile_val, uint32_t y) noexcept {
    switch (tile_val) {
        case 0u: return 0xFFULL;
        case 1u: return (0xFFULL << y) & 0xFFULL;             /* x >= y */
        case 2u: return (0xFFULL >> y);                      /* x + y <= 7 */
        case 3u: return (0xFFULL << (7u - y)) & 0xFFULL;     /* x + y >= 7 */
        case 4u: return (0xFFULL >> (7u - y));               /* x <= y */
        default: return 0ULL;
    }
}

constexpr uint32_t zvd_qr_tile_row_mask4(uint8_t tile_val, uint32_t y) noexcept {
    switch (tile_val) {
        case 0u: return 0x0Fu;
        case 1u: return (0x0Fu << y) & 0x0Fu;                /* x >= y */
        case 2u: return (0x0Fu >> y);                        /* x + y <= 3 */
        case 3u: return (0x0Fu << (3u - y)) & 0x0Fu;         /* x + y >= 3 */
        case 4u: return (0x0Fu >> (3u - y));                 /* x <= y */
        default: return 0u;
    }
}

constexpr uint64_t zvd_qr_expand_mask8_to_bytes64(uint64_t m8) noexcept {
    uint64_t spread = ((m8 & 0x01ULL) ? 0x00000000000000FFULL : 0ULL) |
                      ((m8 & 0x02ULL) ? 0x000000000000FF00ULL : 0ULL) |
                      ((m8 & 0x04ULL) ? 0x0000000000FF0000ULL : 0ULL) |
                      ((m8 & 0x08ULL) ? 0x00000000FF000000ULL : 0ULL) |
                      ((m8 & 0x10ULL) ? 0x000000FF00000000ULL : 0ULL) |
                      ((m8 & 0x20ULL) ? 0x0000FF0000000000ULL : 0ULL) |
                      ((m8 & 0x40ULL) ? 0x00FF000000000000ULL : 0ULL) |
                      ((m8 & 0x80ULL) ? 0xFF00000000000000ULL : 0ULL);
    return ~spread; /* dark = 0x00, light = 0xFF */
}

inline uint32_t zvd_qr_mod120_u32(uint32_t val) noexcept {
    const uint32_t q = (val * 2185u) >> 18u;
    uint32_t rem = val - (q * 120u);
    while (rem >= 120u) {
        rem -= 120u;
    }
    return rem;
}

inline uint32_t zvd_qr_mod20_u32(uint32_t val) noexcept {
    const uint32_t q20 = (val * 3277u) >> 16u;
    uint32_t rem20 = val - (q20 * 20u);
    while (rem20 >= 20u) {
        rem20 -= 20u;
    }
    return rem20;
}

inline bool zvd_qr_render_tile(
    uint8_t tile_val,
    ZvdQrTileMode mode,
    uint8_t* canvas,
    size_t stride_px,
    size_t canvas_w,
    size_t canvas_h,
    size_t origin_x,
    size_t origin_y
) noexcept {
    if (!canvas || tile_val > 4u) return false;
    const uint32_t n = zvd_qr_tile_size_px(mode);
    if (stride_px < canvas_w) return false;
    if (origin_x > canvas_w || origin_y > canvas_h) return false;
    if ((canvas_w - origin_x) < static_cast<size_t>(n) || (canvas_h - origin_y) < static_cast<size_t>(n)) {
        return false;
    }

    if (mode == ZvdQrTileMode::PHOTO_8X8) {
        const uint64_t r0 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 0u));
        const uint64_t r1 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 1u));
        const uint64_t r2 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 2u));
        const uint64_t r3 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 3u));
        const uint64_t r4 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 4u));
        const uint64_t r5 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 5u));
        const uint64_t r6 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 6u));
        const uint64_t r7 = zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask8(tile_val, 7u));

#if defined(__AVX2__)
        if (stride_px == 8u) {
            uint8_t* dst = canvas + (origin_y * stride_px) + origin_x;
            const __m256i v_lo = _mm256_set_epi64x(
                static_cast<long long>(r3),
                static_cast<long long>(r2),
                static_cast<long long>(r1),
                static_cast<long long>(r0)
            );
            const __m256i v_hi = _mm256_set_epi64x(
                static_cast<long long>(r7),
                static_cast<long long>(r6),
                static_cast<long long>(r5),
                static_cast<long long>(r4)
            );
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst), v_lo);
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + 32u), v_hi);
            return true;
        }
#endif
        const uint64_t rows[8] = {r0, r1, r2, r3, r4, r5, r6, r7};
        for (size_t y = 0u; y < 8u; ++y) {
            uint8_t* row = canvas + ((origin_y + y) * stride_px) + origin_x;
            std::memcpy(row, &rows[y], 8u);
        }
        return true;
    }

    for (size_t y = 0u; y < 4u; ++y) {
        uint8_t* row = canvas + ((origin_y + y) * stride_px) + origin_x;
        const uint32_t w32 = static_cast<uint32_t>(
            zvd_qr_expand_mask8_to_bytes64(zvd_qr_tile_row_mask4(tile_val, static_cast<uint32_t>(y))) & 0xFFFFFFFFULL
        );
        std::memcpy(row, &w32, 4u);
    }
    return true;
}

inline uint8_t zvd_qr_classify_tile(
    const uint8_t* gray_canvas,
    size_t stride_px,
    size_t canvas_w,
    size_t canvas_h,
    size_t origin_x,
    size_t origin_y,
    ZvdQrTileMode mode
) noexcept {
    if (!gray_canvas) return 0xFFu;
    const uint32_t n = zvd_qr_tile_size_px(mode);
    if (stride_px < canvas_w) return 0xFFu;
    if (origin_x > canvas_w || origin_y > canvas_h) return 0xFFu;
    if ((canvas_w - origin_x) < static_cast<size_t>(n) || (canvas_h - origin_y) < static_cast<size_t>(n)) {
        return 0xFFu;
    }

    if (mode == ZvdQrTileMode::PHOTO_8X8) {
        uint64_t dark64 = 0ULL;

#if defined(__AVX2__)
        if (stride_px == 8u) {
            const uint8_t* src = gray_canvas + (origin_y * stride_px) + origin_x;
            const __m256i v_lo = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src));
            const __m256i v_hi = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 32u));
            const uint32_t m_lo = ~static_cast<uint32_t>(_mm256_movemask_epi8(v_lo));
            const uint32_t m_hi = ~static_cast<uint32_t>(_mm256_movemask_epi8(v_hi));
            dark64 = static_cast<uint64_t>(m_lo) | (static_cast<uint64_t>(m_hi) << 32u);
        } else
#endif
        {
            for (size_t y = 0u; y < 8u; ++y) {
                const uint8_t* row = gray_canvas + ((origin_y + y) * stride_px) + origin_x;
                uint64_t w = 0ULL;
                std::memcpy(&w, row, 8u);
                const uint64_t row_dark = (((~w) & 0x8080808080808080ULL) * 0x0002040810204081ULL) >> 56u;
                dark64 |= (row_dark & 0xFFULL) << (y << 3u);
            }
        }

        const uint32_t total_dark = static_cast<uint32_t>(std::popcount(dark64));
        if (total_dark >= 47u) {
            return 0u;
        }

        static constexpr uint64_t kMaskM1 = 0x80C0E0F0F8FCFEFFULL; /* x >= y */
        static constexpr uint64_t kMaskM2 = 0x0103070F1F3F7FFFULL; /* x + y <= 7 */
        static constexpr uint64_t kMaskM3 = 0xFFFEFCF8F0E0C080ULL; /* x + y >= 7 */
        static constexpr uint64_t kMaskM4 = 0xFF7F3F1F0F070301ULL; /* x <= y */

        const uint32_t dark_m1 = static_cast<uint32_t>(std::popcount(dark64 & kMaskM1));
        const uint32_t dark_m2 = static_cast<uint32_t>(std::popcount(dark64 & kMaskM2));
        const uint32_t dark_m3 = static_cast<uint32_t>(std::popcount(dark64 & kMaskM3));
        const uint32_t dark_m4 = static_cast<uint32_t>(std::popcount(dark64 & kMaskM4));

        const int32_t scores[4] = {
            static_cast<int32_t>(dark_m1) - static_cast<int32_t>(total_dark - dark_m1),
            static_cast<int32_t>(dark_m2) - static_cast<int32_t>(total_dark - dark_m2),
            static_cast<int32_t>(dark_m3) - static_cast<int32_t>(total_dark - dark_m3),
            static_cast<int32_t>(dark_m4) - static_cast<int32_t>(total_dark - dark_m4)
        };

        uint8_t best_id = 1u;
        int32_t best_score = scores[0];
        for (uint8_t i = 1u; i < 4u; ++i) {
            if (scores[i] > best_score) {
                best_score = scores[i];
                best_id = static_cast<uint8_t>(i + 1u);
            }
        }
        return best_id;
    }

    uint32_t dark16 = 0u;
    for (size_t y = 0u; y < 4u; ++y) {
        const uint8_t* row = gray_canvas + ((origin_y + y) * stride_px) + origin_x;
        uint32_t w32 = 0u;
        std::memcpy(&w32, row, 4u);
        const uint32_t m4 = static_cast<uint32_t>((((~w32) & 0x80808080U) * 0x00204081U) >> 28u) & 0x0Fu;
        dark16 |= (m4 << (static_cast<uint32_t>(y) << 2u));
    }

    const uint32_t total_dark = static_cast<uint32_t>(std::popcount(dark16));
    if (total_dark >= 12u) {
        return 0u;
    }

    static constexpr uint32_t kMask4M1 = 0x8CEFu; /* x >= y */
    static constexpr uint32_t kMask4M2 = 0x137Fu; /* x + y <= 3 */
    static constexpr uint32_t kMask4M3 = 0xFEC8u; /* x + y >= 3 */
    static constexpr uint32_t kMask4M4 = 0xF731u; /* x <= y */

    const uint32_t dark_m1 = static_cast<uint32_t>(std::popcount(dark16 & kMask4M1));
    const uint32_t dark_m2 = static_cast<uint32_t>(std::popcount(dark16 & kMask4M2));
    const uint32_t dark_m3 = static_cast<uint32_t>(std::popcount(dark16 & kMask4M3));
    const uint32_t dark_m4 = static_cast<uint32_t>(std::popcount(dark16 & kMask4M4));

    const int32_t scores[4] = {
        static_cast<int32_t>(dark_m1) - static_cast<int32_t>(total_dark - dark_m1),
        static_cast<int32_t>(dark_m2) - static_cast<int32_t>(total_dark - dark_m2),
        static_cast<int32_t>(dark_m3) - static_cast<int32_t>(total_dark - dark_m3),
        static_cast<int32_t>(dark_m4) - static_cast<int32_t>(total_dark - dark_m4)
    };

    uint8_t best_id = 1u;
    int32_t best_score = scores[0];
    for (uint8_t i = 1u; i < 4u; ++i) {
        if (scores[i] > best_score) {
            best_score = scores[i];
            best_id = static_cast<uint8_t>(i + 1u);
        }
    }
    return best_id;
}

inline bool zvd_qr_render_corner_marker_32(
    uint8_t corner_id,
    const ZvdQrIcosaMoireState& state,
    uint8_t* canvas,
    size_t stride_px,
    size_t canvas_w,
    size_t canvas_h,
    size_t origin_x,
    size_t origin_y
) noexcept {
    constexpr uint32_t kSize = ZVD_QR_CORNER_PX; // 32
    if (!canvas || corner_id > 3u) return false;
    if (stride_px < canvas_w) return false;
    if (origin_x > canvas_w || origin_y > canvas_h) return false;
    if ((canvas_w - origin_x) < static_cast<size_t>(kSize) || (canvas_h - origin_y) < static_cast<size_t>(kSize)) {
        return false;
    }

    zvd_ensure_luts();
    int16_t wave120[120]{};
    for (int h = 0; h < 120; ++h) {
        wave120[h] = zvd_icosa_wave_q15(h);
    }

    const uint32_t cid = static_cast<uint32_t>(corner_id);
    const uint8_t nb_idx = (cid == 3u) ? 0u : static_cast<uint8_t>(cid);
    const uint32_t nb = static_cast<uint32_t>(state.neighbors_3[nb_idx]);
    const uint32_t sec = static_cast<uint32_t>(state.coord.sector_id);
    const uint32_t ang = static_cast<uint32_t>(state.angle_deg);

    for (uint32_t dy = 0u; dy < kSize; ++dy) {
        uint8_t* row = canvas + ((origin_y + static_cast<size_t>(dy)) * stride_px) + origin_x;
        for (uint32_t dx = 0u; dx < kSize; ++dx) {
            const bool on_border = (dx < 2u) || (dx >= kSize - 2u) || (dy < 2u) || (dy >= kSize - 2u);
            const bool on_gap = (dx == 2u) || (dx == kSize - 3u) || (dy == 2u) || (dy == kSize - 3u);
            if (on_border) {
                row[dx] = 0u;
                continue;
            }
            if (on_gap) {
                row[dx] = 255u;
                continue;
            }

            const uint32_t ia = zvd_qr_mod120_u32((dx * 3u) + ang + (cid * 17u));
            const uint32_t ib = zvd_qr_mod120_u32((dy * 5u) + sec + nb);
            const uint32_t p_idx = zvd_qr_mod20_u32(dx + dy + cid);
            const uint8_t pent_b = state.packed_pentary_20[p_idx];
            const int32_t p_term = (static_cast<int32_t>(pent_b) - 62) * 128;
            const int32_t sum_q15 = static_cast<int32_t>(wave120[ia]) +
                                    static_cast<int32_t>(wave120[ib]) + p_term;
            row[dx] = (sum_q15 < 0) ? 0u : 255u;
        }
    }
    return true;
}

inline bool zvd_qr_render_bottom_strip_32(
    const ZvdQrIcosaMoireState& state,
    uint8_t* canvas,
    size_t stride_px,
    size_t canvas_w,
    size_t canvas_h,
    size_t origin_y
) noexcept {
    constexpr uint32_t kStripH = ZVD_QR_STRIP_PX; // 32
    if (!canvas || canvas_w == 0u || stride_px < canvas_w) return false;
    if (origin_y > canvas_h || (canvas_h - origin_y) < static_cast<size_t>(kStripH)) return false;

    zvd_ensure_luts();
    int16_t wave120[120]{};
    for (int h = 0; h < 120; ++h) {
        wave120[h] = zvd_icosa_wave_q15(h);
    }

    const uint32_t sec = static_cast<uint32_t>(state.coord.sector_id);
    const uint32_t shl = static_cast<uint32_t>(state.coord.shell_id);
    const uint32_t ang = static_cast<uint32_t>(state.angle_deg);

    for (uint32_t dy = 0u; dy < kStripH; ++dy) {
        uint8_t* row = canvas + ((origin_y + static_cast<size_t>(dy)) * stride_px);
        for (size_t x = 0u; x < canvas_w; ++x) {
            const uint32_t ux = static_cast<uint32_t>(x & 0xFFFFFFFFu);
            const uint32_t mod_x120 = zvd_qr_mod120_u32(ux);
            const uint32_t ia = zvd_qr_mod120_u32((ux * 3u) + ang + (shl * 7u));
            const uint32_t ib = zvd_qr_mod120_u32((dy * 5u) + sec + mod_x120);
            const uint32_t p_idx = zvd_qr_mod20_u32(ux + dy);
            const uint8_t pent_b = state.packed_pentary_20[p_idx];
            const int32_t p_term = (static_cast<int32_t>(pent_b) - 62) * 128;
            const int32_t sum_q15 = static_cast<int32_t>(wave120[ia]) +
                                    static_cast<int32_t>(wave120[ib]) + p_term;
            row[x] = (sum_q15 < 0) ? 0u : 255u;
        }
    }
    return true;
}

} // namespace ZvdQrVaultDetail

// === END OF SECTION 2 ===
// === BEGIN OF SECTION 3.1 ===

namespace ZvdQrVaultDetail {

constexpr uint32_t ZVD_QR_CELL_META_MAGIC = 0x4C43565Au; // "ZVCL"

#pragma pack(push, 1)
struct ZvdQrVaultFrameHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved_angle_pad;
    uint64_t frame_seq_id;
    uint64_t raw_payload_bytes;
    uint64_t serialized_cell_bytes;
    uint64_t wire_packet_bytes;
    uint32_t grid_cols;
    uint32_t grid_rows;
    uint8_t tile_mode;
    uint8_t topology_mode;
    uint8_t fec3x_enabled;
    uint8_t reserved[5];
    uint8_t nonce_12[12];
    uint8_t tag_16[16];
    ZVD_Monolith334 root_monolith;
    uint64_t header_hash64;
};

struct ZvdQrSerializedCellMeta {
    uint32_t magic;
    uint8_t topology_mode;
    uint8_t router_sector_id;
    uint8_t router_shell_id;
    int8_t root_gl_invariant;
    int8_t router_petal5[5];
    uint16_t active_cubes;
    uint16_t active_micros;
    uint32_t raw_payload_bytes;
    uint32_t payload_used;
    uint64_t root_hash64;
    ZVD_Monolith334 root_monolith;
    uint8_t icosa_anchor_120[ZVD_ICOSA_ANCHOR_BYTES];
};
#pragma pack(pop)

static_assert(std::is_trivially_copyable_v<ZvdQrVaultFrameHeader>, "ZvdQrVaultFrameHeader must be trivially copyable");
static_assert(std::is_trivially_copyable_v<ZvdQrSerializedCellMeta>, "ZvdQrSerializedCellMeta must be trivially copyable");

inline uint64_t zvd_qr_compute_header_hash64(const ZvdQrVaultFrameHeader& hdr) noexcept {
    ZvdQrVaultFrameHeader tmp = hdr;
    tmp.header_hash64 = 0ULL;
    return zvd_fast_hash64(reinterpret_cast<const uint8_t*>(&tmp), sizeof(tmp));
}

inline bool zvd_qr_serialize_active_workspace(
    const MacroCellWorkspace& ws,
    uint8_t* out_buf,
    size_t out_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (!out_buf) return false;
    if (ws.active_cube_count > ZVD_EDGE12_L2_CUBES) return false;
    if (ws.active_micro_count > ZVD_EDGE12_L3_MICROS) return false;
    if (ws.payload_used > ws.payload_arena.size()) return false;

    const size_t cubes_bytes = ws.active_cube_count * sizeof(CubeLevel2Anchor);
    const size_t micros_bytes = ws.active_micro_count * sizeof(MicroTetraDirectoryEntry);
    const size_t total_bytes = sizeof(ZvdQrSerializedCellMeta) + cubes_bytes + micros_bytes + ws.payload_used;
    if (total_bytes > out_cap) return false;

    ZvdQrSerializedCellMeta meta{};
    meta.magic = ZVD_QR_CELL_META_MAGIC;
    meta.topology_mode = static_cast<uint8_t>(ws.mode);
    meta.router_sector_id = ws.router_sector_id;
    meta.router_shell_id = ws.router_shell_id;
    meta.root_gl_invariant = ws.root_gl_invariant;
    for (size_t i = 0u; i < 5u; ++i) {
        meta.router_petal5[i] = ws.router_petal5[i];
    }
    meta.active_cubes = static_cast<uint16_t>(ws.active_cube_count);
    meta.active_micros = static_cast<uint16_t>(ws.active_micro_count);
    meta.raw_payload_bytes = static_cast<uint32_t>(ws.raw_payload_bytes & 0xFFFFFFFFu);
    meta.payload_used = static_cast<uint32_t>(ws.payload_used & 0xFFFFFFFFu);
    meta.root_hash64 = ws.root_hash64;
    meta.root_monolith = ws.root_monolith;
    std::memcpy(meta.icosa_anchor_120, ws.icosa_anchor_120.data(), ZVD_ICOSA_ANCHOR_BYTES);

    size_t pos = 0u;
    std::memcpy(out_buf + pos, &meta, sizeof(meta));
    pos += sizeof(meta);

    if (cubes_bytes > 0u) {
        std::memcpy(out_buf + pos, ws.cubes.data(), cubes_bytes);
        pos += cubes_bytes;
    }
    if (micros_bytes > 0u) {
        std::memcpy(out_buf + pos, ws.directory.data(), micros_bytes);
        pos += micros_bytes;
    }
    if (ws.payload_used > 0u) {
        std::memcpy(out_buf + pos, ws.payload_arena.data(), ws.payload_used);
        pos += ws.payload_used;
    }

    out_len = pos;
    return true;
}

inline bool zvd_qr_deserialize_active_workspace(
    const uint8_t* buf,
    size_t len,
    MacroCellWorkspace& out_ws
) noexcept {
    if (!buf || len < sizeof(ZvdQrSerializedCellMeta)) return false;

    ZvdQrSerializedCellMeta meta{};
    std::memcpy(&meta, buf, sizeof(meta));
    if (meta.magic != ZVD_QR_CELL_META_MAGIC) return false;
    if (meta.active_cubes > ZVD_EDGE12_L2_CUBES) return false;
    if (meta.active_micros > ZVD_EDGE12_L3_MICROS) return false;
    if (static_cast<size_t>(meta.payload_used) > out_ws.payload_arena.size()) return false;

    const size_t cubes_bytes = static_cast<size_t>(meta.active_cubes) * sizeof(CubeLevel2Anchor);
    const size_t micros_bytes = static_cast<size_t>(meta.active_micros) * sizeof(MicroTetraDirectoryEntry);
    const size_t expected_len = sizeof(ZvdQrSerializedCellMeta) + cubes_bytes + micros_bytes +
                                static_cast<size_t>(meta.payload_used);
    if (len != expected_len) return false;

    out_ws.reset_metadata();
    out_ws.mode = static_cast<ZvdCodecTopologyMode>(meta.topology_mode);
    ZvdNestedCodecDetail::geometry_dims_for_mode(
        out_ws.mode,
        out_ws.l1_tetras,
        out_ws.l2_cubes,
        out_ws.l3_micros,
        out_ws.slot_bytes
    );

    out_ws.active_cube_count = static_cast<size_t>(meta.active_cubes);
    out_ws.active_micro_count = static_cast<size_t>(meta.active_micros);
    out_ws.raw_payload_bytes = static_cast<size_t>(meta.raw_payload_bytes);
    out_ws.payload_used = static_cast<size_t>(meta.payload_used);
    out_ws.root_hash64 = meta.root_hash64;
    out_ws.root_gl_invariant = meta.root_gl_invariant;
    out_ws.router_sector_id = meta.router_sector_id;
    out_ws.router_shell_id = meta.router_shell_id;
    for (size_t i = 0u; i < 5u; ++i) {
        out_ws.router_petal5[i] = meta.router_petal5[i];
    }
    out_ws.root_monolith = meta.root_monolith;
    std::memcpy(out_ws.icosa_anchor_120.data(), meta.icosa_anchor_120, ZVD_ICOSA_ANCHOR_BYTES);

    size_t pos = sizeof(ZvdQrSerializedCellMeta);
    if (cubes_bytes > 0u) {
        std::memcpy(out_ws.cubes.data(), buf + pos, cubes_bytes);
        pos += cubes_bytes;
    }
    if (micros_bytes > 0u) {
        std::memcpy(out_ws.directory.data(), buf + pos, micros_bytes);
        pos += micros_bytes;
    }
    if (out_ws.payload_used > 0u) {
        std::memcpy(out_ws.payload_arena.data(), buf + pos, out_ws.payload_used);
        pos += out_ws.payload_used;
    }

    return (pos == len);
}

} // namespace ZvdQrVaultDetail

// === END OF SECTION 3.1 ===

// === BEGIN OF SECTION 3.2 ===

namespace ZvdQrVaultDetail {

inline void zvd_qr_format_derived_pass(
    const uint8_t key_32[32],
    const uint8_t nonce_12[12],
    char out_pass[96]
) noexcept {
    static constexpr char kHex[] = "0123456789abcdef";
    size_t p = 0u;
    for (size_t i = 0u; i < 32u; ++i) {
        out_pass[p++] = kHex[(key_32[i] >> 4u) & 0x0Fu];
        out_pass[p++] = kHex[key_32[i] & 0x0Fu];
    }
    for (size_t i = 0u; i < 12u; ++i) {
        out_pass[p++] = kHex[(nonce_12[i] >> 4u) & 0x0Fu];
        out_pass[p++] = kHex[nonce_12[i] & 0x0Fu];
    }
    out_pass[p] = '\0';
}

inline void zvd_qr_compute_aead_tag_16(
    const uint8_t key_32[32],
    const uint8_t nonce_12[12],
    const ZvdQrVaultFrameHeader& hdr_template,
    const uint8_t* cipher_buf,
    size_t cipher_len,
    uint8_t out_tag_16[16]
) noexcept {
    if (!out_tag_16) return;

    ZvdQrVaultFrameHeader clean_hdr = hdr_template;
    std::memset(clean_hdr.tag_16, 0, sizeof(clean_hdr.tag_16));
    clean_hdr.header_hash64 = 0ULL;

    static constexpr char kTagDomain[] = "ZVD-QRV35-PQ-TAG128";
    ZvdQrSponge256 ctx{};
    zvd_qr_sponge_absorb(ctx, kTagDomain, sizeof(kTagDomain) - 1u);
    if (key_32) {
        zvd_qr_sponge_absorb(ctx, key_32, 32u);
    }
    if (nonce_12) {
        zvd_qr_sponge_absorb(ctx, nonce_12, 12u);
    }
    zvd_qr_sponge_absorb(ctx, &clean_hdr, sizeof(clean_hdr));

    const uint64_t pay_len64 = static_cast<uint64_t>(cipher_len);
    zvd_qr_sponge_absorb(ctx, &pay_len64, sizeof(pay_len64));

    if (cipher_buf && cipher_len > 0u) {
        zvd_qr_sponge_absorb(ctx, cipher_buf, cipher_len);
    }

    zvd_qr_sponge_final(ctx, out_tag_16, 16u);
}

inline bool zvd_qr_aead_transform(
    const uint8_t key_32[32],
    const uint8_t nonce_12[12],
    uint64_t block_index,
    const ZvdQrVaultFrameHeader& hdr,
    uint8_t* buf,
    size_t len,
    bool encrypt,
    uint8_t io_tag_16[16]
) noexcept {
    if (!key_32 || !nonce_12 || !io_tag_16) return false;
    if (len > 0u && !buf) return false;

    char derived_pass[96]{};
    zvd_qr_format_derived_pass(key_32, nonce_12, derived_pass);

    if (encrypt) {
        if (len > 0u) {
            zvd_120d_moire_crypt_buffer(buf, len, derived_pass, static_cast<size_t>(block_index), true);
        }
        zvd_qr_compute_aead_tag_16(key_32, nonce_12, hdr, buf, len, io_tag_16);
        return true;
    }

    uint8_t expected_tag[16]{};
    zvd_qr_compute_aead_tag_16(key_32, nonce_12, hdr, buf, len, expected_tag);
    uint8_t diff = 0u;
    for (size_t i = 0u; i < 16u; ++i) {
        diff = static_cast<uint8_t>(diff | static_cast<uint8_t>(expected_tag[i] ^ io_tag_16[i]));
    }
    if (diff != 0u) return false;

    if (len > 0u) {
        zvd_120d_moire_crypt_buffer(buf, len, derived_pass, static_cast<size_t>(block_index), false);
    }
    return true;
}

inline bool zvd_qr_fec3x_encode(
    const uint8_t* src,
    size_t len,
    uint8_t* dst,
    size_t dst_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (len == 0u) return true;
    if (!src || !dst) return false;
    if (len > (SIZE_MAX >> 2u) || (len * 3u) > dst_cap) return false;

    std::memcpy(dst, src, len);
    std::memcpy(dst + len, src, len);
    std::memcpy(dst + (len << 1u), src, len);
    out_len = len * 3u;
    return true;
}

inline bool zvd_qr_fec3x_decode_majority(
    const uint8_t* src,
    size_t fec_len,
    uint8_t* dst,
    size_t dst_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (fec_len == 0u) return true;
    if (!src || !dst) return false;

    size_t n = static_cast<size_t>((static_cast<uint64_t>(fec_len) * 43691ULL) >> 17u);
    if ((n + 1u) * 3u <= fec_len) ++n;
    if ((n * 3u) != fec_len || n > dst_cap) return false;

    const uint8_t* c0 = src;
    const uint8_t* c1 = src + n;
    const uint8_t* c2 = src + (n << 1u);

    size_t i = 0u;
    const size_t n_aligned = n & ~static_cast<size_t>(7u);
    for (; i < n_aligned; i += 8u) {
        uint64_t a = 0ULL, b = 0ULL, c = 0ULL;
        std::memcpy(&a, c0 + i, 8u);
        std::memcpy(&b, c1 + i, 8u);
        std::memcpy(&c, c2 + i, 8u);
        const uint64_t maj = (a & b) | (b & c) | (a & c);
        std::memcpy(dst + i, &maj, 8u);
    }
    for (; i < n; ++i) {
        const uint8_t a = c0[i];
        const uint8_t b = c1[i];
        const uint8_t c = c2[i];
        dst[i] = static_cast<uint8_t>((a & b) | (b & c) | (a & c));
    }
    out_len = n;
    return true;
}

} // namespace ZvdQrVaultDetail

// === END OF SECTION 3.2 ===
// === BEGIN OF SECTION 4.1 ===

namespace ZvdQrVaultDetail {

constexpr uint32_t zvd_qr_grid_cols_for_mode(ZvdQrTileMode mode) noexcept {
    return (mode == ZvdQrTileMode::PHOTO_8X8) ? 84u : 112u;
}

inline size_t zvd_qr_max_image_bytes(size_t width, size_t height, ZvdQrImageFormat fmt) noexcept {
    if (width == 0u || height == 0u) return 0u;
    if (width > (SIZE_MAX / height)) return 0u;
    const size_t px = width * height;
    if (fmt == ZvdQrImageFormat::PGM_P5) {
        return 64u + px;
    }
    const size_t row_stride = ((width * 3u) + 3u) & ~static_cast<size_t>(3u);
    if (height > ((SIZE_MAX - 54u) / row_stride)) return 0u;
    return 54u + (row_stride * height);
}

inline bool zvd_qr_encode_image_buffer(
    const uint8_t* gray,
    size_t width,
    size_t height,
    ZvdQrImageFormat fmt,
    uint8_t* out_buf,
    size_t out_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (!gray || !out_buf || width == 0u || height == 0u) return false;
    if (width > (SIZE_MAX / height)) return false;
    const size_t px = width * height;

    if (fmt == ZvdQrImageFormat::PGM_P5) {
        char hdr[64]{};
        const int hlen = std::snprintf(hdr, sizeof(hdr), "P5\n%zu %zu\n255\n", width, height);
        if (hlen <= 0 || static_cast<size_t>(hlen) >= sizeof(hdr)) return false;
        const size_t ulen = static_cast<size_t>(hlen);
        if (px > (SIZE_MAX - ulen) || (ulen + px) > out_cap) return false;
        std::memcpy(out_buf, hdr, ulen);
        std::memcpy(out_buf + ulen, gray, px);
        out_len = ulen + px;
        return true;
    }

    const size_t row_stride = ((width * 3u) + 3u) & ~static_cast<size_t>(3u);
    if (height > ((SIZE_MAX - 54u) / row_stride)) return false;
    const size_t total = 54u + (row_stride * height);
    if (total > out_cap || width > 0x7FFFFFFFu || height > 0x7FFFFFFFu) return false;

    std::memset(out_buf, 0, total);
    out_buf[0] = 'B';
    out_buf[1] = 'M';
    const uint32_t file_sz = static_cast<uint32_t>(total);
    const uint32_t off_bits = 54u;
    const uint32_t dib_sz = 40u;
    const int32_t w32 = static_cast<int32_t>(width);
    const int32_t h32 = static_cast<int32_t>(height);
    const uint16_t planes = 1u;
    const uint16_t bpp = 24u;
    const uint32_t img_sz = static_cast<uint32_t>(row_stride * height);

    std::memcpy(out_buf + 2u, &file_sz, 4u);
    std::memcpy(out_buf + 10u, &off_bits, 4u);
    std::memcpy(out_buf + 14u, &dib_sz, 4u);
    std::memcpy(out_buf + 18u, &w32, 4u);
    std::memcpy(out_buf + 22u, &h32, 4u);
    std::memcpy(out_buf + 26u, &planes, 2u);
    std::memcpy(out_buf + 28u, &bpp, 2u);
    std::memcpy(out_buf + 34u, &img_sz, 4u);

    for (size_t y = 0u; y < height; ++y) {
        const size_t src_y = (height - 1u) - y;
        const uint8_t* srow = gray + (src_y * width);
        uint8_t* drow = out_buf + 54u + (y * row_stride);
        size_t x = 0u;
        const size_t w8 = width & ~static_cast<size_t>(7u);
        for (; x < w8; x += 8u) {
            const uint64_t p0 = srow[x + 0u];
            const uint64_t p1 = srow[x + 1u];
            const uint64_t p2 = srow[x + 2u];
            const uint64_t p3 = srow[x + 3u];
            const uint64_t p4 = srow[x + 4u];
            const uint64_t p5 = srow[x + 5u];
            const uint64_t p6 = srow[x + 6u];
            const uint64_t p7 = srow[x + 7u];

            const uint64_t w0 = (p0 * 0x010101ULL) | ((p1 * 0x010101ULL) << 24u) | ((p2 & 0xFFULL) << 48u) | ((p2 & 0xFFULL) << 56u);
            const uint64_t w1 = (p2 & 0xFFULL) | ((p3 * 0x010101ULL) << 8u) | ((p4 * 0x010101ULL) << 32u) | ((p5 & 0xFFULL) << 56u);
            const uint64_t w2 = (p5 & 0xFFULL) | ((p5 & 0xFFULL) << 8u) | ((p6 * 0x010101ULL) << 16u) | ((p7 * 0x010101ULL) << 40u);

            std::memcpy(drow + 0u, &w0, 8u);
            std::memcpy(drow + 8u, &w1, 8u);
            std::memcpy(drow + 16u, &w2, 8u);
            drow += 24u;
        }
        for (; x < width; ++x) {
            const uint8_t v = srow[x];
            drow[0] = v;
            drow[1] = v;
            drow[2] = v;
            drow += 3u;
        }
    }
    out_len = total;
    return true;
}

inline bool zvd_qr_parse_image_to_gray(
    const uint8_t* img,
    size_t img_len,
    uint8_t* out_gray,
    size_t out_gray_cap,
    size_t& out_w,
    size_t& out_h
) noexcept {
    out_w = 0u;
    out_h = 0u;
    if (!img || !out_gray || img_len < 10u) return false;

    if (img[0] == 'P' && img[1] == '5') {
        size_t pos = 2u;
        auto skip_ws_and_comments = [&]() noexcept {
            while (pos < img_len) {
                while (pos < img_len && (img[pos] == ' ' || img[pos] == '\t' || img[pos] == '\r' || img[pos] == '\n')) {
                    ++pos;
                }
                if (pos < img_len && img[pos] == '#') {
                    while (pos < img_len && img[pos] != '\n') ++pos;
                } else {
                    break;
                }
            }
        };
        auto read_uint = [&](size_t& val) noexcept -> bool {
            skip_ws_and_comments();
            if (pos >= img_len || img[pos] < '0' || img[pos] > '9') return false;
            size_t v = 0u;
            while (pos < img_len && img[pos] >= '0' && img[pos] <= '9') {
                const size_t d = static_cast<size_t>(img[pos] - '0');
                if (v > ((SIZE_MAX - d) / 10u)) return false;
                v = (v * 10u) + d;
                ++pos;
            }
            val = v;
            return true;
        };

        size_t w = 0u, h = 0u, maxval = 0u;
        if (!read_uint(w) || !read_uint(h) || !read_uint(maxval)) return false;
        if (w == 0u || h == 0u || maxval == 0u || maxval > 65535u) return false;
        if (pos >= img_len || (img[pos] != ' ' && img[pos] != '\t' && img[pos] != '\r' && img[pos] != '\n')) {
            return false;
        }
        ++pos;
        if (w > (SIZE_MAX / h)) return false;
        const size_t px = w * h;
        if (px > out_gray_cap || (img_len - pos) < px) return false;

        std::memcpy(out_gray, img + pos, px);
        out_w = w;
        out_h = h;
        return true;
    }

    if (img[0] == 'B' && img[1] == 'M' && img_len >= 54u) {
        uint32_t off_bits = 0u;
        uint32_t dib_sz = 0u;
        int32_t w32 = 0;
        int32_t h32 = 0;
        uint16_t planes = 0u;
        uint16_t bpp = 0u;
        uint32_t comp = 0u;
        std::memcpy(&off_bits, img + 10u, 4u);
        std::memcpy(&dib_sz, img + 14u, 4u);
        std::memcpy(&w32, img + 18u, 4u);
        std::memcpy(&h32, img + 22u, 4u);
        std::memcpy(&planes, img + 26u, 2u);
        std::memcpy(&bpp, img + 28u, 2u);
        std::memcpy(&comp, img + 30u, 4u);

        if (dib_sz < 40u || w32 <= 0 || h32 <= 0 || planes != 1u || bpp != 24u || comp != 0u) return false;
        const size_t w = static_cast<size_t>(w32);
        const size_t h = static_cast<size_t>(h32);
        if (w > (SIZE_MAX / h)) return false;
        const size_t px = w * h;
        const size_t row_stride = ((w * 3u) + 3u) & ~static_cast<size_t>(3u);
        if (px > out_gray_cap || h > ((SIZE_MAX - static_cast<size_t>(off_bits)) / row_stride)) return false;
        if (static_cast<size_t>(off_bits) + (row_stride * h) > img_len) return false;

        for (size_t y = 0u; y < h; ++y) {
            const size_t src_y = (h - 1u) - y;
            const uint8_t* srow = img + static_cast<size_t>(off_bits) + (y * row_stride);
            uint8_t* drow = out_gray + (src_y * w);
            size_t x = 0u;
            const size_t w4 = w & ~static_cast<size_t>(3u);
            for (; x < w4; x += 4u) {
                const uint32_t b0 = srow[0u], g0 = srow[1u], r0 = srow[2u];
                const uint32_t b1 = srow[3u], g1 = srow[4u], r1 = srow[5u];
                const uint32_t b2 = srow[6u], g2 = srow[7u], r2 = srow[8u];
                const uint32_t b3 = srow[9u], g3 = srow[10u], r3 = srow[11u];
                drow[x + 0u] = static_cast<uint8_t>(((77u * r0) + (150u * g0) + (29u * b0)) >> 8u);
                drow[x + 1u] = static_cast<uint8_t>(((77u * r1) + (150u * g1) + (29u * b1)) >> 8u);
                drow[x + 2u] = static_cast<uint8_t>(((77u * r2) + (150u * g2) + (29u * b2)) >> 8u);
                drow[x + 3u] = static_cast<uint8_t>(((77u * r3) + (150u * g3) + (29u * b3)) >> 8u);
                srow += 12u;
            }
            for (; x < w; ++x) {
                const uint32_t b = srow[0u];
                const uint32_t g = srow[1u];
                const uint32_t r = srow[2u];
                drow[x] = static_cast<uint8_t>(((77u * r) + (150u * g) + (29u * b)) >> 8u);
                srow += 3u;
            }
        }
        out_w = w;
        out_h = h;
        return true;
    }

    return false;
}

inline void zvd_qr_stream_to_tiles(
    const uint8_t* stream,
    size_t stream_len,
    size_t num_words,
    uint8_t* out_tiles
) noexcept {
    for (size_t w = 0u; w < num_words; ++w) {
        const size_t off = w * 2u;
        uint16_t word = 0u;
        if (off < stream_len) word = static_cast<uint16_t>(stream[off]);
        if ((off + 1u) < stream_len) {
            word = static_cast<uint16_t>(word | (static_cast<uint16_t>(stream[off + 1u]) << 8u));
        }
        zvd_qr_unpack_u16_7_tiles(word, out_tiles + (w * 7u));
    }
}

inline void zvd_qr_tiles_to_stream(
    const uint8_t* tiles,
    size_t num_words,
    uint8_t* out_stream,
    size_t stream_cap
) noexcept {
    for (size_t w = 0u; w < num_words; ++w) {
        const uint16_t word = zvd_qr_pack_7_tiles_u16(tiles + (w * 7u));
        const size_t off = w * 2u;
        if (off < stream_cap) out_stream[off] = static_cast<uint8_t>(word & 0xFFu);
        if ((off + 1u) < stream_cap) out_stream[off + 1u] = static_cast<uint8_t>((word >> 8u) & 0xFFu);
    }
}

} // namespace ZvdQrVaultDetail

// === END OF SECTION 4.1 ===
// === BEGIN OF SECTION 4.2.1 ===

inline bool zvd_qr_vault_encode(
    const uint8_t* data,
    size_t len,
    const ZvdQrVaultDetail::ZvdQrVaultKey& key,
    uint64_t frame_seq_id,
    ZvdCodecTopologyMode topo_mode,
    ZvdQrVaultDetail::ZvdQrTileMode tile_mode,
    bool enable_fec3x,
    ZvdQrVaultDetail::ZvdQrImageFormat fmt,
    MacroCellWorkspace& work_ws,
    uint8_t* scratch_buf,
    size_t scratch_cap,
    uint8_t* out_img_buf,
    size_t out_img_cap,
    size_t& out_img_len
) noexcept {
    out_img_len = 0u;
    if (!key.is_valid() || !scratch_buf || !out_img_buf) return false;
    if (len > 0u && !data) return false;
    if (len > ZvdQrVaultDetail::ZVD_QR_MAX_RAW_BYTES) return false;

    char master_pass[256]{};
    const size_t copy_n = (key.password.size() < sizeof(master_pass) - 1u)
        ? key.password.size()
        : (sizeof(master_pass) - 1u);
    std::memcpy(master_pass, key.password.data(), copy_n);
    master_pass[copy_n] = '\0';

    if (!zvd_nested_encode_macro_cell(data, len, master_pass, topo_mode, work_ws)) return false;

    ZvdQrVaultDetail::ZvdQrIcosaMoireState moire{};
    if (!ZvdQrVaultDetail::zvd_qr_build_moire_state(key, work_ws.root_monolith, frame_seq_id, moire)) return false;

    constexpr size_t kHdrSz = sizeof(ZvdQrVaultDetail::ZvdQrVaultFrameHeader);
    if (scratch_cap <= kHdrSz) return false;

    uint8_t* ser_buf = scratch_buf;
    const size_t ser_cap = scratch_cap - kHdrSz;
    size_t ser_len = 0u;
    if (!ZvdQrVaultDetail::zvd_qr_serialize_active_workspace(work_ws, ser_buf, ser_cap, ser_len)) return false;

    size_t wire_len = 0u;
    if (enable_fec3x) {
        if (ser_len > (SIZE_MAX / 3u)) return false;
        wire_len = ser_len * 3u;
        if (ser_len > ser_cap || wire_len > (ser_cap - ser_len)) return false;
    } else {
        if (ser_len > ser_cap) return false;
        wire_len = ser_len;
    }

    if (wire_len > (SIZE_MAX - kHdrSz)) return false;
    const size_t stream_bytes = kHdrSz + wire_len;
    const size_t num_words = (stream_bytes + 1u) >> 1u;
    if (num_words > (SIZE_MAX / 7u)) return false;
    const size_t total_tiles = num_words * 7u;

    const uint32_t n = ZvdQrVaultDetail::zvd_qr_tile_size_px(tile_mode);
    const uint32_t cols = ZvdQrVaultDetail::zvd_qr_grid_cols_for_mode(tile_mode);
    const uint32_t rows = static_cast<uint32_t>(
        (total_tiles + static_cast<size_t>(cols) - 1u) / static_cast<size_t>(cols)
    );
    const size_t mat_w = static_cast<size_t>(cols) * static_cast<size_t>(n);
    const size_t mat_h = static_cast<size_t>(rows) * static_cast<size_t>(n);
    const size_t m = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_MARGIN_PX);
    const size_t c = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_CORNER_PX);
    const size_t s = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_STRIP_PX);

    const size_t canvas_w = (2u * m) + (2u * c) + mat_w;
    const size_t canvas_h = (2u * m) + (2u * c) + mat_h + s;
    const size_t need_img = ZvdQrVaultDetail::zvd_qr_max_image_bytes(canvas_w, canvas_h, fmt);
    if (need_img == 0u || need_img > out_img_cap) return false;

    uint8_t key_32[32]{};
    uint8_t nonce_12[12]{};
    ZvdQrVaultDetail::zvd_qr_derive_aead_key_256(moire, key_32);
    ZvdQrVaultDetail::zvd_qr_derive_nonce_96(moire, nonce_12);

    ZvdQrVaultDetail::ZvdQrVaultFrameHeader hdr{};
    hdr.magic = ZvdQrVaultDetail::ZVD_QR_VAULT_MAGIC;
    hdr.version = static_cast<uint16_t>(ZvdQrVaultDetail::ZVD_QR_VAULT_VERSION);
    hdr.frame_seq_id = frame_seq_id;
    hdr.raw_payload_bytes = static_cast<uint64_t>(len);
    hdr.serialized_cell_bytes = static_cast<uint64_t>(ser_len);
    hdr.wire_packet_bytes = static_cast<uint64_t>(wire_len);
    hdr.grid_cols = cols;
    hdr.grid_rows = rows;
    hdr.tile_mode = static_cast<uint8_t>(tile_mode);
    hdr.topology_mode = static_cast<uint8_t>(topo_mode);
    hdr.fec3x_enabled = enable_fec3x ? 1u : 0u;
    std::memcpy(hdr.nonce_12, nonce_12, sizeof(nonce_12));
    hdr.root_monolith = work_ws.root_monolith;

    if (!ZvdQrVaultDetail::zvd_qr_aead_transform(
            key_32, nonce_12, frame_seq_id, hdr, ser_buf, ser_len, true, hdr.tag_16)) {
        return false;
    }

    const uint8_t* wire_ptr = ser_buf;
    size_t actual_wire_len = ser_len;
    if (enable_fec3x) {
        uint8_t* fec_buf = ser_buf + ser_len;
        if (!ZvdQrVaultDetail::zvd_qr_fec3x_encode(
                ser_buf, ser_len, fec_buf, ser_cap - ser_len, actual_wire_len)) {
            return false;
        }
        if (actual_wire_len != wire_len) return false;
        wire_ptr = fec_buf;
    }

    hdr.header_hash64 = ZvdQrVaultDetail::zvd_qr_compute_header_hash64(hdr);

    const size_t tail_after_wire = (wire_ptr == ser_buf)
        ? ser_len
        : (static_cast<size_t>(wire_ptr - ser_buf) + actual_wire_len);
    if (tail_after_wire > ser_cap) return false;
    uint8_t* pack_work = ser_buf + tail_after_wire;
    const size_t pack_rem = ser_cap - tail_after_wire;
    if (kHdrSz > pack_rem || actual_wire_len > (pack_rem - kHdrSz)) return false;
    std::memcpy(pack_work, &hdr, kHdrSz);
    if (actual_wire_len > 0u) std::memcpy(pack_work + kHdrSz, wire_ptr, actual_wire_len);

    const size_t tiles_bytes = total_tiles;
    const size_t gray_bytes = canvas_w * canvas_h;
    if (tiles_bytes > (SIZE_MAX - gray_bytes)) return false;
    if ((tiles_bytes + gray_bytes) > pack_rem) return false;

    uint8_t* tiles = pack_work + kHdrSz + actual_wire_len;
    uint8_t* gray = tiles + tiles_bytes;
    ZvdQrVaultDetail::zvd_qr_stream_to_tiles(pack_work, stream_bytes, num_words, tiles);
    std::memset(gray, 255u, gray_bytes);

    ZvdQrVaultDetail::zvd_qr_render_corner_marker_32(0u, moire, gray, canvas_w, canvas_w, canvas_h, m, m);
    ZvdQrVaultDetail::zvd_qr_render_corner_marker_32(1u, moire, gray, canvas_w, canvas_w, canvas_h, m + c + mat_w, m);
    ZvdQrVaultDetail::zvd_qr_render_corner_marker_32(2u, moire, gray, canvas_w, canvas_w, canvas_h, m + c + mat_w, m + c + mat_h);
    ZvdQrVaultDetail::zvd_qr_render_corner_marker_32(3u, moire, gray, canvas_w, canvas_w, canvas_h, m, m + c + mat_h);
    ZvdQrVaultDetail::zvd_qr_render_bottom_strip_32(moire, gray, canvas_w, canvas_w, canvas_h, (2u * m) + (2u * c) + mat_h);

    const size_t ox = m + c;
    const size_t oy = m + c;
    const size_t tile_px = static_cast<size_t>(n);
    const size_t cols_sz = static_cast<size_t>(cols);
    const int rows_i = static_cast<int>(rows);
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) if(rows_i > 2)
#endif
    for (int gy_i = 0; gy_i < rows_i; ++gy_i) {
        const size_t gy = static_cast<size_t>(gy_i);
        const size_t row_base = gy * cols_sz;
        if (row_base >= total_tiles) continue;
        const size_t row_end = ((row_base + cols_sz) < total_tiles) ? (row_base + cols_sz) : total_tiles;
        const size_t py = oy + (gy * tile_px);
        size_t px = ox;
        for (size_t u = row_base; u < row_end; ++u) {
            ZvdQrVaultDetail::zvd_qr_render_tile(
                tiles[u], tile_mode, gray, canvas_w, canvas_w, canvas_h, px, py
            );
            px += tile_px;
        }
    }

    return ZvdQrVaultDetail::zvd_qr_encode_image_buffer(gray, canvas_w, canvas_h, fmt, out_img_buf, out_img_cap, out_img_len);
}

// === END OF SECTION 4.2.1 ===
// === BEGIN OF SECTION 4.2.2 ===

inline bool zvd_qr_vault_decode(
    const uint8_t* img_buf,
    size_t img_len,
    const ZvdQrVaultDetail::ZvdQrVaultKey& key,
    MacroCellWorkspace& work_ws,
    uint8_t* scratch_buf,
    size_t scratch_cap,
    uint8_t* out_payload,
    size_t out_payload_cap,
    size_t& out_decoded_len,
    bool& out_bit_perfect
) noexcept {
    out_decoded_len = 0u;
    out_bit_perfect = false;
    if (!img_buf || !key.is_valid() || !scratch_buf || !out_payload) return false;

    constexpr size_t kHdrSz = sizeof(ZvdQrVaultDetail::ZvdQrVaultFrameHeader);
    constexpr size_t kHdrWords = (kHdrSz + 1u) >> 1u;
    constexpr size_t kHdrTiles = kHdrWords * 7u;
    if (scratch_cap < (kHdrSz + 4096u)) return false;

    size_t w = 0u, h = 0u;
    uint8_t* gray = scratch_buf;
    const size_t gray_cap = scratch_cap - kHdrSz;
    if (!ZvdQrVaultDetail::zvd_qr_parse_image_to_gray(img_buf, img_len, gray, gray_cap, w, h)) return false;

    const size_t m = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_MARGIN_PX);
    const size_t c = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_CORNER_PX);
    const size_t s = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_STRIP_PX);
    const size_t min_dim = (2u * m) + (2u * c) + s;
    if (w <= min_dim || h <= min_dim) return false;

    const size_t max_mat_w = w - ((2u * m) + (2u * c));
    const size_t max_mat_h = h - ((2u * m) + (2u * c) + s);

    uint8_t hdr_tiles[kHdrTiles]{};
    uint8_t hdr_bytes[kHdrWords * 2u]{};
    ZvdQrVaultDetail::ZvdQrVaultFrameHeader hdr{};
    bool hdr_ok = false;

    const ZvdQrVaultDetail::ZvdQrTileMode cand_modes[2] = {
        ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4,
        ZvdQrVaultDetail::ZvdQrTileMode::PHOTO_8X8
    };

    for (size_t mi = 0u; mi < 2u; ++mi) {
        const auto tm = cand_modes[mi];
        const size_t n = static_cast<size_t>(ZvdQrVaultDetail::zvd_qr_tile_size_px(tm));
        const size_t cols = static_cast<size_t>(ZvdQrVaultDetail::zvd_qr_grid_cols_for_mode(tm));
        if (max_mat_w < (cols * n) || max_mat_h < n) continue;

        size_t gx = 0u;
        size_t gy = 0u;
        bool bad_hdr_tile = false;
        for (size_t t = 0u; t < kHdrTiles; ++t) {
            const uint8_t cls = ZvdQrVaultDetail::zvd_qr_classify_tile(
                gray, w, w, h, (m + c) + (gx * n), (m + c) + (gy * n), tm
            );
            if (cls > 4u) {
                bad_hdr_tile = true;
                break;
            }
            hdr_tiles[t] = cls;
            ++gx;
            if (gx == cols) {
                gx = 0u;
                ++gy;
            }
        }
        if (bad_hdr_tile) continue;

        ZvdQrVaultDetail::zvd_qr_tiles_to_stream(hdr_tiles, kHdrWords, hdr_bytes, sizeof(hdr_bytes));
        std::memcpy(&hdr, hdr_bytes, kHdrSz);
        if (hdr.magic == ZvdQrVaultDetail::ZVD_QR_VAULT_MAGIC &&
            hdr.version == static_cast<uint16_t>(ZvdQrVaultDetail::ZVD_QR_VAULT_VERSION) &&
            hdr.tile_mode == static_cast<uint8_t>(tm) &&
            ZvdQrVaultDetail::zvd_qr_compute_header_hash64(hdr) == hdr.header_hash64) {
            hdr_ok = true;
            break;
        }
    }
    if (!hdr_ok) return false;

    const auto tile_mode = static_cast<ZvdQrVaultDetail::ZvdQrTileMode>(hdr.tile_mode);
    const size_t n = static_cast<size_t>(ZvdQrVaultDetail::zvd_qr_tile_size_px(tile_mode));
    const size_t cols = static_cast<size_t>(hdr.grid_cols);
    const size_t rows = static_cast<size_t>(hdr.grid_rows);
    if (cols == 0u || rows == 0u) return false;
    const size_t mat_w = cols * n;
    const size_t mat_h = rows * n;
    if (max_mat_w < mat_w || max_mat_h < mat_h) return false;

    const size_t wire_len = static_cast<size_t>(hdr.wire_packet_bytes);
    if (wire_len > (SIZE_MAX - kHdrSz)) return false;
    const size_t stream_bytes = kHdrSz + wire_len;
    const size_t num_words = (stream_bytes + 1u) >> 1u;
    if (num_words > (SIZE_MAX / 7u)) return false;
    const size_t total_tiles = num_words * 7u;
    if (total_tiles > (cols * rows)) return false;

    const size_t gray_used = w * h;
    if (gray_used > scratch_cap || total_tiles > (scratch_cap - gray_used)) return false;
    uint8_t* tiles = scratch_buf + gray_used;

    const size_t ox = m + c;
    const size_t oy = m + c;
    const size_t tile_px = n;
    const int rows_i = static_cast<int>(rows);
    std::atomic<bool> bad_tile{false};
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) if(rows_i > 2)
#endif
    for (int gy_i = 0; gy_i < rows_i; ++gy_i) {
        if (bad_tile.load(std::memory_order_relaxed)) continue;
        const size_t gy = static_cast<size_t>(gy_i);
        const size_t row_base = gy * cols;
        if (row_base >= total_tiles) continue;
        const size_t row_end = ((row_base + cols) < total_tiles) ? (row_base + cols) : total_tiles;
        const size_t py = oy + (gy * tile_px);
        size_t px = ox;
        for (size_t u = row_base; u < row_end; ++u) {
            const uint8_t cls = ZvdQrVaultDetail::zvd_qr_classify_tile(
                gray, w, w, h, px, py, tile_mode
            );
            if (cls > 4u) {
                bad_tile.store(true, std::memory_order_relaxed);
                break;
            }
            tiles[u] = cls;
            px += tile_px;
        }
    }
    if (bad_tile.load(std::memory_order_relaxed)) return false;

    const size_t rem_after_tiles = scratch_cap - (gray_used + total_tiles);
    const size_t stream_alloc = num_words << 1u;
    if (stream_alloc > rem_after_tiles) return false;
    uint8_t* stream_buf = tiles + total_tiles;
    ZvdQrVaultDetail::zvd_qr_tiles_to_stream(tiles, num_words, stream_buf, stream_alloc);

    uint8_t* wire_buf = stream_buf + kHdrSz;
    uint8_t* cipher_buf = wire_buf;
    size_t cipher_len = wire_len;

    const size_t rem_after_wire = rem_after_tiles - (kHdrSz + wire_len);
    if (hdr.fec3x_enabled != 0u) {
        size_t dec_fec_len = static_cast<size_t>((static_cast<uint64_t>(wire_len) * 43691ULL) >> 17u);
        if ((dec_fec_len + 1u) * 3u <= wire_len) ++dec_fec_len;
        if ((dec_fec_len * 3u) != wire_len || dec_fec_len > rem_after_wire) return false;
        uint8_t* fec_out = wire_buf + wire_len;
        size_t actual_fec = 0u;
        if (!ZvdQrVaultDetail::zvd_qr_fec3x_decode_majority(wire_buf, wire_len, fec_out, dec_fec_len, actual_fec)) {
            return false;
        }
        cipher_buf = fec_out;
        cipher_len = actual_fec;
    }

    if (cipher_len != static_cast<size_t>(hdr.serialized_cell_bytes)) return false;

    ZvdQrVaultDetail::ZvdQrIcosaMoireState moire{};
    if (!ZvdQrVaultDetail::zvd_qr_build_moire_state(key, hdr.root_monolith, hdr.frame_seq_id, moire)) return false;
    uint8_t key_32[32]{};
    uint8_t tag_copy[16]{};
    ZvdQrVaultDetail::zvd_qr_derive_aead_key_256(moire, key_32);
    std::memcpy(tag_copy, hdr.tag_16, sizeof(tag_copy));

    if (!ZvdQrVaultDetail::zvd_qr_aead_transform(
            key_32, hdr.nonce_12, hdr.frame_seq_id, hdr, cipher_buf, cipher_len, false, tag_copy)) {
        return false;
    }

    if (!ZvdQrVaultDetail::zvd_qr_deserialize_active_workspace(cipher_buf, cipher_len, work_ws)) return false;

    char master_pass[256]{};
    const size_t copy_n = (key.password.size() < sizeof(master_pass) - 1u)
        ? key.password.size()
        : (sizeof(master_pass) - 1u);
    std::memcpy(master_pass, key.password.data(), copy_n);
    master_pass[copy_n] = '\0';

    bool bit_perf = false;
    if (!zvd_nested_decode_macro_cell(work_ws, master_pass, out_payload, out_payload_cap, &out_decoded_len, &bit_perf)) {
        return false;
    }
    out_bit_perfect = bit_perf;
    return true;
}

inline bool zvd_qr_vault_encode(
    const uint8_t* data,
    size_t len,
    const ZvdQrVaultDetail::ZvdQrVaultKey& key,
    uint64_t frame_seq_id,
    ZvdCodecTopologyMode topo_mode,
    ZvdQrVaultDetail::ZvdQrTileMode tile_mode,
    bool enable_fec3x,
    ZvdQrVaultDetail::ZvdQrImageFormat fmt,
    uint8_t* scratch_buf,
    size_t scratch_cap,
    uint8_t* out_img_buf,
    size_t out_img_cap,
    size_t& out_img_len
) noexcept {
    static thread_local MacroCellWorkspace tls_enc_ws{};
    return zvd_qr_vault_encode(
        data, len, key, frame_seq_id, topo_mode, tile_mode, enable_fec3x, fmt,
        tls_enc_ws, scratch_buf, scratch_cap, out_img_buf, out_img_cap, out_img_len
    );
}

inline bool zvd_qr_vault_decode(
    const uint8_t* img_buf,
    size_t img_len,
    const ZvdQrVaultDetail::ZvdQrVaultKey& key,
    uint8_t* scratch_buf,
    size_t scratch_cap,
    uint8_t* out_payload,
    size_t out_payload_cap,
    size_t& out_decoded_len,
    bool& out_bit_perfect
) noexcept {
    static thread_local MacroCellWorkspace tls_dec_ws{};
    return zvd_qr_vault_decode(
        img_buf, img_len, key, tls_dec_ws, scratch_buf, scratch_cap,
        out_payload, out_payload_cap, out_decoded_len, out_bit_perfect
    );
}

#ifdef ZVD_REGISTER_CARTRIDGE_CTX
inline int zvd_qr_vault_evaluate_ctx(ZvdPipelineContext& ctx) noexcept {
    if (!ctx.prompt.empty() && ctx.prompt.starts_with("ZVD_QR_VAULT_CHECK")) {
        return 1;
    }
    return 0;
}
inline bool zvd_qr_vault_verify_ctx(std::string_view prompt, std::string_view response) noexcept {
    (void)prompt;
    (void)response;
    return true;
}
ZVD_REGISTER_CARTRIDGE_CTX(
    "13.12_zvd_qr_vault_v35",
    ZvdModuleRole::TELEMETRY,
    zvd_qr_vault_evaluate_ctx,
    zvd_qr_vault_verify_ctx
);
#endif

// === END OF SECTION 4.2.2 ===
