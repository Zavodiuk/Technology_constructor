/* =============================================================================
 *  PROJECT:    ZVD-VISUAL-MESSENGER-120D MONOCHROME & DUAL-ICOSA MOIRE CODEC
 *              (13.11_visual_messenger_v35.hpp - V35.0-VISUAL-MESSENGER)
 *  FILENAME:   13.11_visual_messenger_v35.hpp
 *  VERSION:    2026.11-V35.0-VISUAL-MESSENGER
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria (European Union)
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *              Strictly proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without direct written consent.
 *
 *  COMPLIANCE: ISO 26262 ASIL D / MISRA C:2012 / C++20 (-Wall -Wextra -Werror)
 *              100% Standalone (Zero External Dependencies), Zero-Heap Hot Path,
 *              static thread_local alignas(64), Dual 60D Icosa Moire + AEAD + 8x8 Tri-Tiles
 * =============================================================================
 */

#pragma once

#ifndef ZVD_HAS_VISUAL_MESSENGER
#define ZVD_HAS_VISUAL_MESSENGER 1
#endif

#ifndef ZVD_HAS_VISUAL_CRYPTO
#define ZVD_HAS_VISUAL_CRYPTO 1
#endif

#ifndef ZVD_HAS_QR_VISUAL_CRYPTO
#define ZVD_HAS_QR_VISUAL_CRYPTO 1
#endif

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <string_view>

#ifndef ZVD_DEFAULT_MASTER_KEY
#define ZVD_DEFAULT_MASTER_KEY "ZVD2026VarnaCore"
#endif

#ifndef ZVD_DIM_120
#define ZVD_DIM_120 120
#endif

#ifndef ZVD_CELLS_PER_LAYER
#define ZVD_CELLS_PER_LAYER 500
#endif

#ifndef ZVD_MAX_VISUAL_FRAME_BYTES
#define ZVD_MAX_VISUAL_FRAME_BYTES (16u * 1024u * 1024u)
#endif

#ifndef ZVD_GLOBAL_SHUTDOWN_DEFINED
#define ZVD_GLOBAL_SHUTDOWN_DEFINED
inline std::atomic<bool> g_zvd_global_shutdown{false};
#endif

// =====================================================================
// 1. FOUNDATIONS, CONSTANTS, KEY STRUCTURE & 360-DEG ICOSA ANGLE TABLE
// =====================================================================

namespace ZvdQrVisualDetail {

inline constexpr double ZVD_PI = 3.14159265358979323846;
inline constexpr double ZVD_TWO_PI = 6.28318530717958647692;
inline constexpr double ZVD_PHI = 1.61803398874989484820;

inline constexpr size_t ZVD_ICOSA_NODES = 60u;
inline constexpr size_t ZVD_MOIRE_PACKED_BYTES = 20u;

inline constexpr size_t ZVD_AEAD_KEY_BYTES = 32u;
inline constexpr size_t ZVD_AEAD_NONCE_BYTES = 12u;
inline constexpr size_t ZVD_AEAD_TAG_BYTES = 16u;
inline constexpr size_t ZVD_STREAM_BLOCK_BYTES = 64u;

inline constexpr size_t ZVD_ICOSA_ANCHOR_BYTES = 120u;
inline constexpr size_t ZVD_CUBE_ANCHOR_BYTES = 14u;
inline constexpr uint8_t ZVD_FOLD_FLAG_LGZ345 = 0x01u;
inline constexpr uint8_t ZVD_FOLD_FLAG_PLANESPLIT = 0x02u;
inline constexpr uint8_t ZVD_FOLD_FLAG_FEC3X = 0x04u;

inline constexpr uint8_t ZVD_PX_BLACK = 0x00u;
inline constexpr uint8_t ZVD_PX_WHITE = 0xFFu;
inline constexpr size_t  ZVD_TILE_SIZE = 8u;
inline constexpr size_t  ZVD_TILE_PIXELS = ZVD_TILE_SIZE * ZVD_TILE_SIZE;
inline constexpr size_t  ZVD_CORNER_MARKER_PX = 32u;
inline constexpr size_t  ZVD_BOTTOM_STRIP_PX = 32u;
inline constexpr size_t  ZVD_MARGIN_PX = 16u;

inline constexpr size_t  ZVD_GRID_COLS = 64u;
inline constexpr size_t  ZVD_FLOATING_COMMAS_PER_ROW = 3u;
inline constexpr uint8_t ZVD_QUANT_MODE_STANDARD_P5 = 0u;
inline constexpr uint8_t ZVD_QUANT_MODE_FLOATING_COMMA = 1u;
inline constexpr uint8_t ZVD_MESSENGER_PROTO_VERSION = 35u;

inline constexpr uint32_t ZVD_QR_FRAME_MAGIC = 0x5144565Au; // "ZVDQ"
inline constexpr uint16_t ZVD_QR_FRAME_VERSION = 340u;

inline uint64_t fnv1a_64_seed(const uint8_t* data, size_t len, uint64_t seed = 0xcbf29ce484222325ULL) noexcept {
    uint64_t h = seed;
    if (!data) return h ^ static_cast<uint64_t>(len);
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 0x100000001b3ULL;
    }
    h ^= static_cast<uint64_t>(len);
    h ^= (h >> 33);
    h *= 0xff51afd7ed558ccdULL;
    h ^= (h >> 33);
    return h;
}

inline uint64_t mix64(uint64_t x) noexcept {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

inline uint32_t rotl32(uint32_t v, int c) noexcept {
    const unsigned int shift = static_cast<unsigned int>(c & 31);
    return (v << shift) | (v >> ((32u - shift) & 31u));
}

inline uint32_t load_le32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t load_le64(const uint8_t* p) noexcept {
    uint64_t v = 0ULL;
    for (size_t i = 0u; i < 8u; ++i) {
        v |= static_cast<uint64_t>(p[i]) << (i * 8u);
    }
    return v;
}

inline void store_le32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

inline void store_le64(uint8_t* p, uint64_t v) noexcept {
    for (size_t i = 0u; i < 8u; ++i) {
        p[i] = static_cast<uint8_t>((v >> (i * 8u)) & 0xFFu);
    }
}

inline bool ct_equal(const uint8_t* a, const uint8_t* b, size_t len) noexcept {
    if (!a || !b) return false;
    uint8_t diff = 0u;
    for (size_t i = 0; i < len; ++i) {
        diff = static_cast<uint8_t>(diff | static_cast<uint8_t>(a[i] ^ b[i]));
    }
    return diff == 0u;
}

inline void secure_zero(void* ptr, size_t len) noexcept {
    if (!ptr || len == 0u) return;
    volatile uint8_t* vp = static_cast<volatile uint8_t*>(ptr);
    for (size_t i = 0u; i < len; ++i) {
        vp[i] = 0u;
    }
}

inline int8_t clamp_penta(int v) noexcept {
    if (v < -2) return -2;
    if (v > 2) return 2;
    return static_cast<int8_t>(v);
}

struct IcosaAngleTrigEntry {
    double rad;
    double cos_val;
    double sin_val;
};

inline const std::array<IcosaAngleTrigEntry, 360>& angle_trig_table_360() noexcept {
    static const std::array<IcosaAngleTrigEntry, 360> table = []() {
        std::array<IcosaAngleTrigEntry, 360> arr{};
        for (size_t deg = 0; deg < 360u; ++deg) {
            const double rad = (static_cast<double>(deg) * ZVD_PI) / 180.0;
            arr[deg].rad = rad;
            arr[deg].cos_val = std::cos(rad);
            arr[deg].sin_val = std::sin(rad);
        }
        return arr;
    }();
    return table;
}

} // namespace ZvdQrVisualDetail

namespace ZvdMessengerDetail {

inline constexpr size_t  ZVD_FLOATING_COMMAS_PER_ROW = ZvdQrVisualDetail::ZVD_FLOATING_COMMAS_PER_ROW;
inline constexpr size_t  ZVD_GRID_COLS               = ZvdQrVisualDetail::ZVD_GRID_COLS;
inline constexpr uint8_t ZVD_QUANT_MODE_STANDARD_P5    = ZvdQrVisualDetail::ZVD_QUANT_MODE_STANDARD_P5;
inline constexpr uint8_t ZVD_QUANT_MODE_FLOATING_COMMA = ZvdQrVisualDetail::ZVD_QUANT_MODE_FLOATING_COMMA;
inline constexpr uint8_t ZVD_MESSENGER_PROTO_VERSION   = ZvdQrVisualDetail::ZVD_MESSENGER_PROTO_VERSION;

} // namespace ZvdMessengerDetail

struct ZvdVisualKey {
    std::string_view password{};
    uint16_t icosa_angle_deg{0u};

    [[nodiscard]] constexpr bool is_valid() const noexcept {
        return password.size() >= 16u && icosa_angle_deg < 360u;
    }

    [[nodiscard]] constexpr uint16_t normalized_angle() const noexcept {
        return static_cast<uint16_t>(icosa_angle_deg % 360u);
    }
};

// =====================================================================
// 2. DUAL 120D ICOSAHEDRON MOIRE ENGINE & 96-BIT NONCE GENERATOR
// =====================================================================

namespace ZvdQrVisualDetail {

struct DualIcosaMoireState {
    uint8_t packed_20[ZVD_MOIRE_PACKED_BYTES]{};
    std::array<int8_t, ZVD_ICOSA_NODES> penta_sym{};
    std::array<double, ZVD_ICOSA_NODES> wave_m{};
    uint16_t angle_deg{0u};
    uint64_t step_t{0ULL};
};

inline uint8_t quantize_moire_to_u5(double m_val) noexcept {
    if (m_val < -1.2) return 0u;
    if (m_val < -0.4) return 1u;
    if (m_val <= 0.4) return 2u;
    if (m_val <= 1.2) return 3u;
    return 4u;
}

inline void compute_dual_icosa_moire(
    const ZvdVisualKey& key,
    uint64_t step_t,
    DualIcosaMoireState& out_state
) noexcept {
    const uint16_t deg = key.normalized_angle();
    const auto& trig = angle_trig_table_360()[deg];
    const double theta_rad = trig.rad;

    const uint64_t pw_seed = fnv1a_64_seed(
        reinterpret_cast<const uint8_t*>(key.password.data()),
        key.password.size(),
        0xcbf29ce484222325ULL
    );
    const uint64_t seed_a = mix64(pw_seed ^ 0xA5A5A5A5A5A5A5A5ULL ^ (static_cast<uint64_t>(deg) * 0x9e3779b97f4a7c15ULL));
    const uint64_t seed_b = mix64(pw_seed ^ 0x5A5A5A5A5A5A5A5AULL ^ (static_cast<uint64_t>(deg) * 0xbf58476d1ce4e5b9ULL));

    const double t_d = static_cast<double>(step_t);
    const double omega_a = std::fmod(t_d * 0.05 * ZVD_PHI, ZVD_TWO_PI);
    const double omega_b = std::fmod(t_d * 0.05 / ZVD_PHI, ZVD_TWO_PI);

    const double base_step = ZVD_TWO_PI / static_cast<double>(ZVD_ICOSA_NODES);

    out_state.angle_deg = deg;
    out_state.step_t = step_t;
    out_state.packed_20[0] = 0u;

    for (size_t k = 0u; k < ZVD_ICOSA_NODES; ++k) {
        const double kd = static_cast<double>(k);
        const uint64_t ha = mix64(seed_a ^ (static_cast<uint64_t>(k) * 0x94d049bb133111ebULL));
        const uint64_t hb = mix64(seed_b ^ (static_cast<uint64_t>(k) * 0x2545f4914f6cdd1dULL));

        const double delta_a = ((static_cast<double>(ha & 0xFFFFu) / 65535.0) - 0.5) * (0.4 * ZVD_PI);
        const double delta_b = ((static_cast<double>(hb & 0xFFFFu) / 65535.0) - 0.5) * (0.4 * ZVD_PI);

        const double phi_a = std::fmod(base_step * kd + theta_rad + omega_a + delta_a, ZVD_TWO_PI);
        const double phi_b = std::fmod(-base_step * kd - theta_rad - omega_b + delta_b, ZVD_TWO_PI);

        const double m_val = std::cos(phi_a) - std::sin(phi_b);
        const uint8_t u5 = quantize_moire_to_u5(m_val);

        out_state.wave_m[k] = m_val;
        out_state.penta_sym[k] = clamp_penta(static_cast<int>(u5) - 2);
    }

    for (size_t b = 0u; b < ZVD_MOIRE_PACKED_BYTES; ++b) {
        const size_t idx0 = b * 3u + 0u;
        const size_t idx1 = b * 3u + 1u;
        const size_t idx2 = b * 3u + 2u;

        const unsigned int u0 = static_cast<unsigned int>(static_cast<int>(out_state.penta_sym[idx0]) + 2);
        const unsigned int u1 = static_cast<unsigned int>(static_cast<int>(out_state.penta_sym[idx1]) + 2);
        const unsigned int u2 = static_cast<unsigned int>(static_cast<int>(out_state.penta_sym[idx2]) + 2);

        out_state.packed_20[b] = static_cast<uint8_t>((u0 + 5u * u1 + 25u * u2) & 0xFFu);
    }
}

inline void generate_nonce_96(
    const ZvdVisualKey& key,
    uint64_t frame_seq_id,
    uint8_t out_nonce[12]
) noexcept {
    static std::atomic<uint64_t> nonce_call_counter{1ULL};
    const uint64_t seq_call = nonce_call_counter.fetch_add(1ULL, std::memory_order_acq_rel);

    const auto now_ns = std::chrono::steady_clock::now().time_since_epoch().count();
    const uint64_t clk_u64 = static_cast<uint64_t>(now_ns);

    const uintptr_t stack_addr = reinterpret_cast<uintptr_t>(&out_nonce);
    const uintptr_t fn_addr = reinterpret_cast<uintptr_t>(&generate_nonce_96);
    const uint64_t addr_mix = mix64(static_cast<uint64_t>(stack_addr) ^ (static_cast<uint64_t>(fn_addr) << 1));

    uint32_t rd_a = 0u;
    uint32_t rd_b = 0u;
    try {
        std::random_device rd;
        rd_a = rd();
        rd_b = rd();
    } catch (...) {
        rd_a = static_cast<uint32_t>(clk_u64 & 0xFFFFFFFFu);
        rd_b = static_cast<uint32_t>((clk_u64 >> 32) & 0xFFFFFFFFu);
    }

    const uint64_t pw_hash = fnv1a_64_seed(
        reinterpret_cast<const uint8_t*>(key.password.data()),
        key.password.size(),
        0x517cc1b727220a95ULL
    );

    uint64_t h0 = mix64(
        pw_hash ^
        clk_u64 ^
        addr_mix ^
        (frame_seq_id * 0x9e3779b97f4a7c15ULL) ^
        (seq_call * 0xbf58476d1ce4e5b9ULL) ^
        (static_cast<uint64_t>(rd_a) << 32) ^
        static_cast<uint64_t>(key.normalized_angle())
    );
    uint64_t h1 = mix64(
        h0 ^
        (static_cast<uint64_t>(rd_b) << 32) ^
        static_cast<uint64_t>(rd_a) ^
        (clk_u64 >> 7)
    );

    store_le64(out_nonce, h0);
    store_le32(out_nonce + 8u, static_cast<uint32_t>(h1 & 0xFFFFFFFFu));
}

// =====================================================================
// 2.1 FLOATING-COMMA MULTI-RADIX QUANTIZATION (BASES 2, 3, 4, 5)
// =====================================================================

struct FloatingCommaRowSchedule {
    uint8_t comma_pos[ZVD_FLOATING_COMMAS_PER_ROW]{};
    uint8_t segment_radix[ZVD_FLOATING_COMMAS_PER_ROW + 1u]{};
};

inline void compute_row_floating_comma_schedule(
    const DualIcosaMoireState& moire_state,
    uint64_t session_id,
    uint32_t row_index,
    FloatingCommaRowSchedule& out_sched
) noexcept {
    static constexpr uint8_t k_radices[4] = {2u, 3u, 4u, 5u};
    const uint64_t m_hash = fnv1a_64_seed(moire_state.packed_20, ZVD_MOIRE_PACKED_BYTES, 0x9e3779b97f4a7c15ULL);
    uint64_t h = mix64(
        m_hash ^
        session_id ^
        (static_cast<uint64_t>(moire_state.angle_deg) * 0xbf58476d1ce4e5b9ULL) ^
        (moire_state.step_t * 0x94d049bb133111ebULL) ^
        (static_cast<uint64_t>(row_index) * 0x2545f4914f6cdd1dULL)
    );

    const uint8_t c0 = static_cast<uint8_t>(4u + (h % 16u));
    h = mix64(h);
    const uint8_t c1 = static_cast<uint8_t>(c0 + 4u + (h % 16u));
    h = mix64(h);
    const uint8_t c2 = static_cast<uint8_t>(c1 + 4u + (h % 16u));

    out_sched.comma_pos[0] = c0;
    out_sched.comma_pos[1] = c1;
    out_sched.comma_pos[2] = c2;

    for (size_t s = 0u; s <= ZVD_FLOATING_COMMAS_PER_ROW; ++s) {
        h = mix64(h ^ static_cast<uint64_t>(s + 1u));
        out_sched.segment_radix[s] = k_radices[h & 3u];
    }
}

inline uint8_t segment_radix_for_col(const FloatingCommaRowSchedule& sched, size_t col) noexcept {
    if (col < sched.comma_pos[0]) return sched.segment_radix[0];
    if (col < sched.comma_pos[1]) return sched.segment_radix[1];
    if (col < sched.comma_pos[2]) return sched.segment_radix[2];
    return sched.segment_radix[3];
}

inline uint8_t map_digit_to_tile_type(uint8_t digit, uint8_t radix) noexcept {
    switch (radix) {
        case 2u: return (digit == 0u) ? 1u : 4u;
        case 3u: return (digit == 0u) ? 0u : ((digit == 1u) ? 1u : 3u);
        case 4u: return static_cast<uint8_t>((digit & 3u) + 1u);
        default: return (digit <= 4u) ? digit : 0u;
    }
}

inline bool map_tile_type_to_digit(uint8_t tile_type, uint8_t radix, uint8_t& out_digit) noexcept {
    switch (radix) {
        case 2u:
            if (tile_type == 1u) { out_digit = 0u; return true; }
            if (tile_type == 4u) { out_digit = 1u; return true; }
            return false;
        case 3u:
            if (tile_type == 0u) { out_digit = 0u; return true; }
            if (tile_type == 1u) { out_digit = 1u; return true; }
            if (tile_type == 3u) { out_digit = 2u; return true; }
            return false;
        case 4u:
            if (tile_type >= 1u && tile_type <= 4u) {
                out_digit = static_cast<uint8_t>(tile_type - 1u);
                return true;
            }
            return false;
        default:
            if (tile_type <= 4u) {
                out_digit = tile_type;
                return true;
            }
            return false;
    }
}

inline size_t row_capacity_bits_floating_comma(const FloatingCommaRowSchedule& sched) noexcept {
    size_t total_bits = 0u;
    for (size_t col = 0u; col < ZVD_GRID_COLS; ++col) {
        const uint8_t r = segment_radix_for_col(sched, col);
        total_bits += (r >= 4u) ? 2u : 1u;
    }
    return total_bits;
}

inline uint8_t read_bit_be(const uint8_t* buf, size_t total_bits, size_t bit_idx) noexcept {
    if (!buf || bit_idx >= total_bits) return 0u;
    const size_t byte_idx = bit_idx >> 3u;
    const size_t bit_in_byte = 7u - (bit_idx & 7u);
    return static_cast<uint8_t>((buf[byte_idx] >> bit_in_byte) & 1u);
}

inline void write_bit_be(uint8_t* buf, size_t total_bits, size_t bit_idx, uint8_t bit_val) noexcept {
    if (!buf || bit_idx >= total_bits) return;
    const size_t byte_idx = bit_idx >> 3u;
    const size_t bit_in_byte = 7u - (bit_idx & 7u);
    const uint8_t mask = static_cast<uint8_t>(1u << bit_in_byte);
    if ((bit_val & 1u) != 0u) {
        buf[byte_idx] = static_cast<uint8_t>(buf[byte_idx] | mask);
    } else {
        buf[byte_idx] = static_cast<uint8_t>(buf[byte_idx] & ~mask);
    }
}

inline void pack_row_64_floating_comma(
    const uint8_t* stream_bytes,
    size_t total_bits,
    size_t& io_bit_offset,
    const FloatingCommaRowSchedule& sched,
    const DualIcosaMoireState& moire_state,
    uint32_t row_index,
    uint8_t out_tiles_64[ZVD_GRID_COLS]
) noexcept {
    for (size_t col = 0u; col < ZVD_GRID_COLS; ++col) {
        const uint8_t r = segment_radix_for_col(sched, col);
        const size_t bits_here = (r >= 4u) ? 2u : 1u;
        uint8_t digit = 0u;

        if (io_bit_offset < total_bits) {
            for (size_t b = 0u; b < bits_here; ++b) {
                const uint8_t bit = read_bit_be(stream_bytes, total_bits, io_bit_offset);
                digit = static_cast<uint8_t>((digit << 1u) | bit);
                ++io_bit_offset;
            }
        } else {
            const uint8_t m_byte = moire_state.packed_20[(col + static_cast<size_t>(row_index) * 7u) % ZVD_MOIRE_PACKED_BYTES];
            digit = static_cast<uint8_t>(m_byte % r);
        }

        out_tiles_64[col] = map_digit_to_tile_type(digit, r);
    }
}

inline bool unpack_row_64_floating_comma(
    const uint8_t in_tiles_64[ZVD_GRID_COLS],
    const FloatingCommaRowSchedule& sched,
    uint8_t* out_stream_bytes,
    size_t total_bits,
    size_t& io_bit_offset
) noexcept {
    for (size_t col = 0u; col < ZVD_GRID_COLS; ++col) {
        const uint8_t r = segment_radix_for_col(sched, col);
        uint8_t digit = 0u;
        if (!map_tile_type_to_digit(in_tiles_64[col], r, digit)) {
            return false;
        }
        const size_t bits_here = (r >= 4u) ? 2u : 1u;
        if (io_bit_offset < total_bits) {
            if (bits_here == 2u) {
                write_bit_be(out_stream_bytes, total_bits, io_bit_offset, static_cast<uint8_t>((digit >> 1u) & 1u));
                ++io_bit_offset;
                if (io_bit_offset < total_bits) {
                    write_bit_be(out_stream_bytes, total_bits, io_bit_offset, static_cast<uint8_t>(digit & 1u));
                    ++io_bit_offset;
                }
            } else {
                write_bit_be(out_stream_bytes, total_bits, io_bit_offset, static_cast<uint8_t>(digit & 1u));
                ++io_bit_offset;
            }
        }
    }
    return true;
}

} // namespace ZvdQrVisualDetail

namespace ZvdMessengerDetail {

using FloatingCommaRowSchedule = ZvdQrVisualDetail::FloatingCommaRowSchedule;
using ZvdQrVisualDetail::compute_row_floating_comma_schedule;
using ZvdQrVisualDetail::segment_radix_for_col;
using ZvdQrVisualDetail::map_digit_to_tile_type;
using ZvdQrVisualDetail::map_tile_type_to_digit;
using ZvdQrVisualDetail::row_capacity_bits_floating_comma;
using ZvdQrVisualDetail::read_bit_be;
using ZvdQrVisualDetail::write_bit_be;
using ZvdQrVisualDetail::pack_row_64_floating_comma;
using ZvdQrVisualDetail::unpack_row_64_floating_comma;

} // namespace ZvdMessengerDetail
// =====================================================================
// 3. AEAD ENCRYPTION & AUTHENTICATION ENGINE (KEY SCHEDULE + ARX + 128-BIT MAC)
// =====================================================================

namespace ZvdQrVisualDetail {

struct ZvdAeadSessionKey {
    uint8_t enc_key[ZVD_AEAD_KEY_BYTES]{};
    uint8_t mac_key[ZVD_AEAD_KEY_BYTES]{};

    ~ZvdAeadSessionKey() {
        secure_zero(enc_key, sizeof(enc_key));
        secure_zero(mac_key, sizeof(mac_key));
    }
};

inline void derive_aead_session_keys(
    const ZvdVisualKey& key,
    const DualIcosaMoireState& moire_state,
    const uint8_t nonce_12[12],
    ZvdAeadSessionKey& out_keys
) noexcept {
    uint8_t seed_block[ZVD_MOIRE_PACKED_BYTES + 12u + 8u]{};
    std::memcpy(seed_block, moire_state.packed_20, ZVD_MOIRE_PACKED_BYTES);
    std::memcpy(seed_block + ZVD_MOIRE_PACKED_BYTES, nonce_12, 12u);
    store_le64(seed_block + ZVD_MOIRE_PACKED_BYTES + 12u, static_cast<uint64_t>(moire_state.angle_deg) ^ (moire_state.step_t * 0x9e3779b97f4a7c15ULL));

    const uint64_t pw_h = fnv1a_64_seed(
        reinterpret_cast<const uint8_t*>(key.password.data()),
        key.password.size(),
        0xcbf29ce484222325ULL
    );
    const uint64_t base_h = fnv1a_64_seed(seed_block, sizeof(seed_block), pw_h);

    for (size_t i = 0u; i < ZVD_AEAD_KEY_BYTES; ++i) {
        const uint64_t m_e = mix64(base_h ^ (static_cast<uint64_t>(i) * 0xbf58476d1ce4e5b9ULL) ^ 0x1111222233334444ULL);
        const uint64_t m_m = mix64(base_h ^ (static_cast<uint64_t>(i) * 0x94d049bb133111ebULL) ^ 0x5555666677778888ULL);
        out_keys.enc_key[i] = static_cast<uint8_t>(((m_e >> ((i & 7u) * 8u)) ^ moire_state.packed_20[i % ZVD_MOIRE_PACKED_BYTES]) & 0xFFu);
        out_keys.mac_key[i] = static_cast<uint8_t>(((m_m >> ((i & 7u) * 8u)) ^ nonce_12[i % 12u]) & 0xFFu);
    }

    secure_zero(seed_block, sizeof(seed_block));
}

inline void arx_block_64(
    const uint8_t enc_key[32],
    const uint8_t nonce_12[12],
    uint64_t counter,
    uint8_t out_block[64]
) noexcept {
    uint32_t st[16]{};
    st[0] = 0x61707865u;
    st[1] = 0x3320646Eu;
    st[2] = 0x79622D32u;
    st[3] = 0x6B206574u;

    for (size_t i = 0u; i < 8u; ++i) {
        st[4u + i] = load_le32(enc_key + i * 4u);
    }

    st[12] = static_cast<uint32_t>(counter & 0xFFFFFFFFu);
    st[13] = static_cast<uint32_t>((counter >> 32) & 0xFFFFFFFFu) ^ load_le32(nonce_12 + 0u);
    st[14] = load_le32(nonce_12 + 4u);
    st[15] = load_le32(nonce_12 + 8u);

    uint32_t w[16]{};
    std::memcpy(w, st, sizeof(st));

    for (int r = 0; r < 10; ++r) {
        auto qr = [&](int a, int b, int c, int d) noexcept {
            w[a] += w[b]; w[d] = rotl32(w[d] ^ w[a], 16);
            w[c] += w[d]; w[b] = rotl32(w[b] ^ w[c], 12);
            w[a] += w[b]; w[d] = rotl32(w[d] ^ w[a], 8);
            w[c] += w[d]; w[b] = rotl32(w[b] ^ w[c], 7);
        };

        qr(0, 4, 8, 12);
        qr(1, 5, 9, 13);
        qr(2, 6, 10, 14);
        qr(3, 7, 11, 15);

        qr(0, 5, 10, 15);
        qr(1, 6, 11, 12);
        qr(2, 7, 8, 13);
        qr(3, 4, 9, 14);
    }

    for (size_t i = 0u; i < 16u; ++i) {
        store_le32(out_block + i * 4u, w[i] + st[i]);
    }
    secure_zero(w, sizeof(w));
}

inline void compute_mac_128(
    const uint8_t mac_key[32],
    const uint8_t nonce_12[12],
    const uint8_t* aad,
    size_t aad_len,
    const uint8_t* ct,
    size_t ct_len,
    uint8_t out_tag[16]
) noexcept {
    uint64_t acc0 = load_le64(mac_key + 0u) ^ load_le64(nonce_12);
    uint64_t acc1 = load_le64(mac_key + 8u) ^ static_cast<uint64_t>(load_le32(nonce_12 + 8u));
    uint64_t acc2 = load_le64(mac_key + 16u) ^ static_cast<uint64_t>(aad_len);
    uint64_t acc3 = load_le64(mac_key + 24u) ^ static_cast<uint64_t>(ct_len);

    auto absorb_stream = [&](const uint8_t* p, size_t n, uint64_t domain_salt) noexcept {
        if (!p || n == 0u) return;
        size_t i = 0u;
        while (i + 8u <= n) {
            const uint64_t word = load_le64(p + i);
            acc0 = mix64(acc0 ^ word ^ domain_salt);
            acc1 = mix64(acc1 + word + (acc0 >> 17));
            acc2 ^= (acc0 ^ (acc1 << 13));
            acc3 = mix64(acc3 ^ (word + static_cast<uint64_t>(i)));
            i += 8u;
        }
        if (i < n) {
            uint64_t tail = 0ULL;
            for (size_t k = 0u; k < (n - i); ++k) {
                tail |= static_cast<uint64_t>(p[i + k]) << (k * 8u);
            }
            acc0 = mix64(acc0 ^ tail ^ domain_salt ^ 0xFFULL);
            acc1 ^= acc0;
            acc2 = mix64(acc2 + tail);
            acc3 ^= (acc1 + acc2);
        }
    };

    absorb_stream(aad, aad_len, 0xA4A4A4A4A4A4A4A4ULL);
    absorb_stream(ct, ct_len, 0xC5C5C5C5C5C5C5C5ULL);

    uint8_t len_block[16]{};
    store_le64(len_block + 0u, static_cast<uint64_t>(aad_len));
    store_le64(len_block + 8u, static_cast<uint64_t>(ct_len));
    absorb_stream(len_block, sizeof(len_block), 0xE7E7E7E7E7E7E7E7ULL);

    const uint64_t f0 = mix64(acc0 ^ acc2);
    const uint64_t f1 = mix64(acc1 ^ acc3 ^ f0);

    store_le64(out_tag + 0u, f0);
    store_le64(out_tag + 8u, f1);
}

inline bool aead_encrypt_payload(
    const ZvdVisualKey& key,
    const DualIcosaMoireState& moire_state,
    const uint8_t nonce_12[12],
    const uint8_t* aad,
    size_t aad_len,
    const uint8_t* pt,
    size_t pt_len,
    uint8_t* out_ct,
    uint8_t out_tag[16]
) noexcept {
    if (!key.is_valid() || !nonce_12 || !out_tag) return false;
    if (pt_len > 0u && (!pt || !out_ct)) return false;

    ZvdAeadSessionKey sk{};
    derive_aead_session_keys(key, moire_state, nonce_12, sk);

    uint8_t ks_block[ZVD_STREAM_BLOCK_BYTES]{};
    uint64_t counter = 0ULL;
    size_t offset = 0u;

    while (offset < pt_len) {
        arx_block_64(sk.enc_key, nonce_12, counter++, ks_block);
        const size_t chunk = ((pt_len - offset) < ZVD_STREAM_BLOCK_BYTES) ? (pt_len - offset) : ZVD_STREAM_BLOCK_BYTES;
        for (size_t i = 0u; i < chunk; ++i) {
            out_ct[offset + i] = static_cast<uint8_t>(pt[offset + i] ^ ks_block[i]);
        }
        offset += chunk;
    }

    compute_mac_128(sk.mac_key, nonce_12, aad, aad_len, out_ct, pt_len, out_tag);
    secure_zero(ks_block, sizeof(ks_block));
    return true;
}

inline bool aead_decrypt_payload(
    const ZvdVisualKey& key,
    const DualIcosaMoireState& moire_state,
    const uint8_t nonce_12[12],
    const uint8_t* aad,
    size_t aad_len,
    const uint8_t* ct,
    size_t ct_len,
    const uint8_t tag_16[16],
    uint8_t* out_pt
) noexcept {
    if (!key.is_valid() || !nonce_12 || !tag_16) return false;
    if (ct_len > 0u && (!ct || !out_pt)) return false;

    ZvdAeadSessionKey sk{};
    derive_aead_session_keys(key, moire_state, nonce_12, sk);

    uint8_t expected_tag[16]{};
    compute_mac_128(sk.mac_key, nonce_12, aad, aad_len, ct, ct_len, expected_tag);
    if (!ct_equal(expected_tag, tag_16, 16u)) {
        secure_zero(expected_tag, sizeof(expected_tag));
        return false;
    }
    secure_zero(expected_tag, sizeof(expected_tag));

    uint8_t ks_block[ZVD_STREAM_BLOCK_BYTES]{};
    uint64_t counter = 0ULL;
    size_t offset = 0u;

    while (offset < ct_len) {
        arx_block_64(sk.enc_key, nonce_12, counter++, ks_block);
        const size_t chunk = ((ct_len - offset) < ZVD_STREAM_BLOCK_BYTES) ? (ct_len - offset) : ZVD_STREAM_BLOCK_BYTES;
        for (size_t i = 0u; i < chunk; ++i) {
            out_pt[offset + i] = static_cast<uint8_t>(ct[offset + i] ^ ks_block[i]);
        }
        offset += chunk;
    }

    secure_zero(ks_block, sizeof(ks_block));
    return true;
}

} // namespace ZvdQrVisualDetail
// =====================================================================
// 4. AUTONOMOUS 3-LEVEL FOLDING, PYTH-345 LUT, LGZ-345 & MAJORITY FEC
// =====================================================================

#if defined(_MSC_VER)
#pragma pack(push, 1)
#endif
typedef struct
#if !defined(_MSC_VER)
__attribute__((packed))
#endif
{
    uint8_t face_packed[167];
    uint8_t vertex_packed[167];
} ZVD_Monolith334;

typedef struct
#if !defined(_MSC_VER)
__attribute__((packed))
#endif
{
    uint8_t data[14];
} CubeLevel2Anchor;
#if defined(_MSC_VER)
#pragma pack(pop)
#endif

namespace ZvdQrVisualDetail {

inline void pack_layer_p5_500_to_167(const int8_t layer_500[ZVD_CELLS_PER_LAYER], uint8_t out_167[167]) noexcept {
    int p = 0;
    for (int i = 0; i < 166; ++i) {
        const int a = static_cast<int>(clamp_penta(layer_500[p++])) + 2;
        const int b = static_cast<int>(clamp_penta(layer_500[p++])) + 2;
        const int c = static_cast<int>(clamp_penta(layer_500[p++])) + 2;
        out_167[i] = static_cast<uint8_t>((a + b * 5 + c * 25) & 0xFFu);
    }
    const int d0 = static_cast<int>(clamp_penta(layer_500[498])) + 2;
    const int d1 = static_cast<int>(clamp_penta(layer_500[499])) + 2;
    out_167[166] = static_cast<uint8_t>((d0 + d1 * 5) & 0xFFu);
}

inline void build_monolith_and_icosa_anchor(
    const uint8_t* data,
    size_t len,
    const ZvdVisualKey& key,
    ZVD_Monolith334& out_monolith,
    int8_t& out_gl_inv,
    uint8_t out_icosa_120[ZVD_ICOSA_ANCHOR_BYTES]
) noexcept {
    std::memset(&out_monolith, 0, sizeof(out_monolith));
    out_gl_inv = 0;

    static thread_local alignas(64) std::array<int8_t, ZVD_CELLS_PER_LAYER> f_acc{};
    static thread_local alignas(64) std::array<int8_t, ZVD_CELLS_PER_LAYER> v_acc{};
    f_acc.fill(0);
    v_acc.fill(0);

    int inv_acc = 0;
    if (data && len > 0u) {
        const size_t stride = (len > 262144u) ? (len / 262144u) : 1u;
        for (size_t i = 0u; i < len; i += stride) {
            const size_t idx = i % ZVD_CELLS_PER_LAYER;
            const int b = static_cast<int>(data[i]);
            f_acc[idx] = clamp_penta(static_cast<int>(f_acc[idx]) + ((b % 5) - 2));
            v_acc[idx] = clamp_penta(static_cast<int>(v_acc[idx]) + (((b / 5) % 5) - 2));
            inv_acc += static_cast<int>(f_acc[idx]) - static_cast<int>(v_acc[idx]);
        }
    }

    pack_layer_p5_500_to_167(f_acc.data(), out_monolith.face_packed);
    pack_layer_p5_500_to_167(v_acc.data(), out_monolith.vertex_packed);
    out_gl_inv = clamp_penta(inv_acc);

    const uint64_t root_h = fnv1a_64_seed(data, len, 0xcbf29ce484222325ULL);
    const uint64_t pw_h = fnv1a_64_seed(
        reinterpret_cast<const uint8_t*>(key.password.data()),
        key.password.size(),
        0x9e3779b97f4a7c15ULL
    );
    const uint64_t angle_u = static_cast<uint64_t>(key.normalized_angle());

    for (size_t i = 0u; i < ZVD_ICOSA_ANCHOR_BYTES; ++i) {
        const uint8_t f_sym = out_monolith.face_packed[i % 167u];
        const uint8_t v_sym = out_monolith.vertex_packed[(i * 7u) % 167u];
        const uint64_t m = mix64(
            root_h ^
            pw_h ^
            (static_cast<uint64_t>(i) * 0xbf58476d1ce4e5b9ULL) ^
            (angle_u * 0x94d049bb133111ebULL)
        );
        out_icosa_120[i] = static_cast<uint8_t>((static_cast<uint64_t>(f_sym ^ v_sym) + (m & 0xFFu) + i) & 0xFFu);
    }
}

inline const std::array<std::array<uint8_t, 256>, 256>& pyth_345_lut_256() noexcept {
    static std::array<std::array<uint8_t, 256>, 256> lut{};
    static bool initialized = false;
    if (!initialized) {
        for (int a = 0; a < 256; ++a) {
            for (int b = 0; b < 256; ++b) {
                const unsigned int ua = static_cast<unsigned int>(a);
                const unsigned int ub = static_cast<unsigned int>(b);
                const unsigned int c_val = (3u * ua + 4u * ub + ((ua * ub) >> 4)) % 256u;
                const unsigned int mixed = (c_val * 5u + (ua ^ ub)) & 0xFFu;
                lut[static_cast<size_t>(a)][static_cast<size_t>(b)] = static_cast<uint8_t>(mixed);
            }
        }
        initialized = true;
    }
    return lut;
}

inline void build_cube_anchor_14(
    const uint8_t* block_ptr,
    size_t block_len,
    const uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    uint16_t cube_index,
    CubeLevel2Anchor& out_cube
) noexcept {
    const auto& lut = pyth_345_lut_256();
    const uint64_t bh = fnv1a_64_seed(block_ptr, block_len, 0x2545f4914f6cdd1dULL ^ static_cast<uint64_t>(cube_index));

    for (size_t j = 0u; j < ZVD_CUBE_ANCHOR_BYTES; ++j) {
        const uint8_t a = icosa_120[(static_cast<size_t>(cube_index) * ZVD_CUBE_ANCHOR_BYTES + j) % ZVD_ICOSA_ANCHOR_BYTES];
        const uint8_t b = static_cast<uint8_t>((bh >> ((j % 8u) * 8u)) & 0xFFu);
        const uint8_t p345 = lut[a][b];
        out_cube.data[j] = static_cast<uint8_t>(p345 ^ static_cast<uint8_t>(j * 17u + cube_index));
    }
}

inline void tetra_plane_split_forward(uint8_t* buf, size_t len) noexcept {
    if (!buf || len < 4u) return;
    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES> tmp{};
    if (len > tmp.size()) return;

    size_t pos = 0u;
    for (uint8_t plane = 0u; plane < 4u; ++plane) {
        for (size_t i = plane; i < len; i += 4u) {
            tmp[pos++] = buf[i];
        }
    }
    std::memcpy(buf, tmp.data(), len);
}

inline void tetra_plane_split_inverse(uint8_t* buf, size_t len) noexcept {
    if (!buf || len < 4u) return;
    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES> tmp{};
    if (len > tmp.size()) return;

    size_t pos = 0u;
    for (uint8_t plane = 0u; plane < 4u; ++plane) {
        for (size_t i = plane; i < len; i += 4u) {
            tmp[i] = buf[pos++];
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
    if (!src || !dst || src_len == 0u) return false;
    if (dst_cap < src_len + 5u) return false;

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 64u> work{};
    if (src_len + 8u > work.size()) return false;

    size_t wpos = 0u;
    size_t i = 0u;
    bool compressed_smaller = false;

    while (i < src_len) {
        const uint8_t cur = src[i];
        size_t run = 1u;
        while (i + run < src_len && src[i + run] == cur && run < 127u) {
            ++run;
        }
        if (run >= 3u) {
            work[wpos++] = static_cast<uint8_t>(0x80u | static_cast<uint8_t>(run));
            work[wpos++] = cur;
            i += run;
            compressed_smaller = true;
        } else {
            const size_t lit_start = i;
            size_t lit_len = 0u;
            while (i < src_len && lit_len < 127u) {
                if (i + 2u < src_len && src[i] == src[i + 1u] && src[i] == src[i + 2u]) {
                    break;
                }
                ++i;
                ++lit_len;
            }
            if (lit_len == 0u && i < src_len) {
                work[wpos++] = 0x01u;
                work[wpos++] = src[i++];
                ++lit_len;
            } else {
                work[wpos++] = static_cast<uint8_t>(lit_len & 0x7Fu);
                std::memcpy(work.data() + wpos, src + lit_start, lit_len);
                wpos += lit_len;
            }
        }
    }

    if (compressed_smaller && (wpos + 5u) < (src_len + 5u) && (wpos + 5u) <= dst_cap) {
        dst[0] = 0x35u;
        store_le32(dst + 1u, static_cast<uint32_t>(src_len));
        std::memcpy(dst + 5u, work.data(), wpos);
        out_len = wpos + 5u;
        return true;
    }

    dst[0] = 0x00u;
    store_le32(dst + 1u, static_cast<uint32_t>(src_len));
    std::memcpy(dst + 5u, src, src_len);
    out_len = src_len + 5u;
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

    const uint8_t mode_byte = src[0];
    const uint32_t orig_len_u32 = load_le32(src + 1u);
    const size_t orig_len = static_cast<size_t>(orig_len_u32);
    if (orig_len > dst_cap || orig_len > ZVD_MAX_VISUAL_FRAME_BYTES) return false;

    if (mode_byte == 0x00u) {
        if (src_len < 5u + orig_len) return false;
        std::memcpy(dst, src + 5u, orig_len);
        out_len = orig_len;
        return true;
    }

    if (mode_byte != 0x35u) return false;

    size_t rpos = 5u;
    size_t dpos = 0u;

    while (rpos < src_len && dpos < orig_len) {
        const uint8_t ctrl = src[rpos++];
        if ((ctrl & 0x80u) != 0u) {
            const size_t run = static_cast<size_t>(ctrl & 0x7Fu);
            if (rpos >= src_len || run < 3u || dpos + run > orig_len) return false;
            const uint8_t val = src[rpos++];
            std::memset(dst + dpos, val, run);
            dpos += run;
        } else {
            const size_t lit_len = static_cast<size_t>(ctrl & 0x7Fu);
            if (lit_len == 0u || rpos + lit_len > src_len || dpos + lit_len > orig_len) return false;
            std::memcpy(dst + dpos, src + rpos, lit_len);
            rpos += lit_len;
            dpos += lit_len;
        }
    }

    if (dpos != orig_len) return false;
    out_len = dpos;
    return true;
}

inline size_t fec3x_encode_buffer(
    const uint8_t* src,
    size_t src_len,
    uint8_t* dst,
    size_t dst_cap
) noexcept {
    if (!dst || dst_cap < src_len * 3u || src_len == 0u || !src) return 0u;

    std::memcpy(dst + 0u * src_len, src, src_len);
    std::memcpy(dst + 1u * src_len, src, src_len);
    std::memcpy(dst + 2u * src_len, src, src_len);
    return src_len * 3u;
}

inline bool fec3x_decode_majority(
    const uint8_t* src,
    size_t fec_len,
    uint8_t* dst,
    size_t dst_cap,
    size_t& out_len
) noexcept {
    out_len = 0u;
    if (!src || !dst || fec_len == 0u || (fec_len % 3u) != 0u) return false;
    const size_t orig_len = fec_len / 3u;
    if (orig_len > dst_cap) return false;

    const uint8_t* c0 = src + 0u * orig_len;
    const uint8_t* c1 = src + 1u * orig_len;
    const uint8_t* c2 = src + 2u * orig_len;

    for (size_t i = 0u; i < orig_len; ++i) {
        const uint8_t a = c0[i];
        const uint8_t b = c1[i];
        const uint8_t c = c2[i];
        dst[i] = static_cast<uint8_t>((a & b) | (b & c) | (a & c));
    }

    out_len = orig_len;
    return true;
}

inline bool zvd_fold_pack_3level(
    const uint8_t* payload,
    size_t payload_len,
    const ZvdVisualKey& key,
    bool enable_fec3x,
    ZVD_Monolith334& out_monolith,
    int8_t& out_gl_inv,
    uint8_t out_icosa_120[ZVD_ICOSA_ANCHOR_BYTES],
    CubeLevel2Anchor& out_cube0,
    uint8_t* out_wire,
    size_t out_wire_cap,
    size_t& out_wire_len,
    uint8_t& out_fold_flags
) noexcept {
    out_wire_len = 0u;
    out_fold_flags = 0u;
    if (!out_wire) return false;
    if (payload_len > 0u && !payload) return false;
    if (payload_len > ZVD_MAX_VISUAL_FRAME_BYTES) return false;

    build_monolith_and_icosa_anchor(payload, payload_len, key, out_monolith, out_gl_inv, out_icosa_120);
    build_cube_anchor_14(payload, payload_len, out_icosa_120, 0u, out_cube0);

    if (payload_len == 0u) {
        return true;
    }

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 256u> stage1{};
    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 256u> stage2{};

    if (payload_len > stage1.size()) return false;
    std::memcpy(stage1.data(), payload, payload_len);

    if (payload_len >= 4u) {
        tetra_plane_split_forward(stage1.data(), payload_len);
        out_fold_flags |= ZVD_FOLD_FLAG_PLANESPLIT;
    }

    size_t lgz_len = 0u;
    if (!lgz345_encode_adaptive(stage1.data(), payload_len, stage2.data(), stage2.size(), lgz_len)) {
        return false;
    }
    if (stage2[0] == 0x35u) {
        out_fold_flags |= ZVD_FOLD_FLAG_LGZ345;
    }

    if (enable_fec3x) {
        if (lgz_len * 3u > out_wire_cap) return false;
        out_wire_len = fec3x_encode_buffer(stage2.data(), lgz_len, out_wire, out_wire_cap);
        if (out_wire_len == 0u) return false;
        out_fold_flags |= ZVD_FOLD_FLAG_FEC3X;
        return true;
    }

    if (lgz_len > out_wire_cap) return false;
    std::memcpy(out_wire, stage2.data(), lgz_len);
    out_wire_len = lgz_len;
    return true;
}

inline bool zvd_fold_unpack_3level(
    const uint8_t* wire,
    size_t wire_len,
    uint8_t fold_flags,
    uint8_t* out_payload,
    size_t out_payload_cap,
    size_t& out_payload_len
) noexcept {
    out_payload_len = 0u;
    if (!out_payload) return false;
    if (wire_len == 0u) return true;
    if (!wire) return false;

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 256u> defecd{};
    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 256u> unlgz{};

    const uint8_t* lgz_ptr = wire;
    size_t lgz_sz = wire_len;

    if ((fold_flags & ZVD_FOLD_FLAG_FEC3X) != 0u) {
        size_t maj_len = 0u;
        if (!fec3x_decode_majority(wire, wire_len, defecd.data(), defecd.size(), maj_len)) {
            return false;
        }
        lgz_ptr = defecd.data();
        lgz_sz = maj_len;
    }

    size_t raw_len = 0u;
    if (!lgz345_decode_stream(lgz_ptr, lgz_sz, unlgz.data(), unlgz.size(), raw_len)) {
        return false;
    }

    if ((fold_flags & ZVD_FOLD_FLAG_PLANESPLIT) != 0u && raw_len >= 4u) {
        tetra_plane_split_inverse(unlgz.data(), raw_len);
    }

    if (raw_len > out_payload_cap) return false;
    std::memcpy(out_payload, unlgz.data(), raw_len);
    out_payload_len = raw_len;
    return true;
}

} // namespace ZvdQrVisualDetail
// =====================================================================
// 5. 8x8 TRI-TILE GEOMETRY (0..4), 4-TILE PACKING & 4 MOIRE CORNER MARKERS
// =====================================================================

namespace ZvdQrVisualDetail {

inline constexpr uint8_t tile_pixel_pattern_0_4(uint8_t tile_type, size_t x, size_t y) noexcept {
    switch (tile_type) {
        case 0u:
            return ZVD_PX_BLACK;
        case 1u:
            return (x >= y) ? ZVD_PX_BLACK : ZVD_PX_WHITE;
        case 2u:
            return ((x + y) <= 7u) ? ZVD_PX_BLACK : ZVD_PX_WHITE;
        case 3u:
            return ((x + y) <= 7u) ? ZVD_PX_WHITE : ZVD_PX_BLACK;
        case 4u:
            return (x >= y) ? ZVD_PX_WHITE : ZVD_PX_BLACK;
        default:
            return ZVD_PX_BLACK;
    }
}

inline void render_tile_8x8(
    uint8_t tile_type,
    uint8_t* canvas,
    size_t canvas_w,
    size_t canvas_h,
    size_t origin_x,
    size_t origin_y
) noexcept {
    if (!canvas) return;
    const uint8_t t = (tile_type <= 4u) ? tile_type : 0u;
    for (size_t dy = 0u; dy < ZVD_TILE_SIZE; ++dy) {
        const size_t py = origin_y + dy;
        if (py >= canvas_h) break;
        for (size_t dx = 0u; dx < ZVD_TILE_SIZE; ++dx) {
            const size_t px = origin_x + dx;
            if (px >= canvas_w) break;
            canvas[py * canvas_w + px] = tile_pixel_pattern_0_4(t, dx, dy);
        }
    }
}

inline uint8_t classify_tile_8x8_sector_area(
    const uint8_t* gray_canvas,
    size_t canvas_w,
    size_t canvas_h,
    size_t origin_x,
    size_t origin_y
) noexcept {
    if (!gray_canvas) return 0u;

    int black_all = 0;
    int black_ul = 0;
    int black_lr = 0;
    int black_ur = 0;
    int black_ll = 0;

    for (size_t dy = 0u; dy < ZVD_TILE_SIZE; ++dy) {
        const size_t py = origin_y + dy;
        if (py >= canvas_h) continue;
        for (size_t dx = 0u; dx < ZVD_TILE_SIZE; ++dx) {
            const size_t px = origin_x + dx;
            if (px >= canvas_w) continue;
            const bool is_black = (gray_canvas[py * canvas_w + px] < 128u);
            if (!is_black) continue;

            ++black_all;
            if (dx + dy <= 7u) ++black_ul; else ++black_lr;
            if (dx >= dy) ++black_ur; else ++black_ll;
        }
    }

    if (black_all >= 46) return 0u;

    const int score_diag_backslash_t1 = black_ur + (28 - black_ll);
    const int score_diag_backslash_t4 = black_ll + (36 - black_ur);
    const int score_diag_slash_t2     = black_ul + (28 - black_lr);
    const int score_diag_slash_t3     = black_lr + (36 - black_ul);

    int best_score = score_diag_backslash_t1;
    uint8_t best_type = 1u;

    if (score_diag_slash_t2 > best_score) {
        best_score = score_diag_slash_t2;
        best_type = 2u;
    }
    if (score_diag_slash_t3 > best_score) {
        best_score = score_diag_slash_t3;
        best_type = 3u;
    }
    if (score_diag_backslash_t4 > best_score) {
        best_score = score_diag_backslash_t4;
        best_type = 4u;
    }
    return best_type;
}

inline void pack_4_tiles_to_byte(
    uint8_t t0, uint8_t t1, uint8_t t2, uint8_t t3,
    uint8_t& out_byte
) noexcept {
    const unsigned int v0 = (t0 <= 4u) ? static_cast<unsigned int>(t0) : 0u;
    const unsigned int v1 = (t1 <= 4u) ? static_cast<unsigned int>(t1) : 0u;
    const unsigned int v2 = (t2 <= 4u) ? static_cast<unsigned int>(t2) : 0u;
    const unsigned int v3 = (t3 <= 4u) ? static_cast<unsigned int>(t3) : 0u;

    const unsigned int code = v0 + v1 * 5u + v2 * 25u + v3 * 125u;
    if (code > 255u) {
        out_byte = 0u;
        return;
    }
    out_byte = static_cast<uint8_t>(code);
}

inline void unpack_byte_to_4_tiles(
    uint8_t packed_byte,
    uint8_t& out_t0, uint8_t& out_t1, uint8_t& out_t2, uint8_t& out_t3
) noexcept {
    unsigned int v = static_cast<unsigned int>(packed_byte);
    out_t0 = static_cast<uint8_t>(v % 5u); v /= 5u;
    out_t1 = static_cast<uint8_t>(v % 5u); v /= 5u;
    out_t2 = static_cast<uint8_t>(v % 5u); v /= 5u;
    out_t3 = static_cast<uint8_t>(v % 5u);
}

inline void render_moire_corner_marker(
    uint8_t corner_id,
    const DualIcosaMoireState& moire_state,
    uint8_t* canvas,
    size_t canvas_w,
    size_t canvas_h,
    size_t origin_x,
    size_t origin_y
) noexcept {
    if (!canvas) return;
    const uint8_t cid = static_cast<uint8_t>(corner_id & 3u);
    const size_t size = ZVD_CORNER_MARKER_PX;
    const double center = static_cast<double>(size) * 0.5 - 0.5;
    const double corner_phase_shift = static_cast<double>(cid) * (0.5 * ZVD_PI);

    for (size_t dy = 0u; dy < size; ++dy) {
        const size_t py = origin_y + dy;
        if (py >= canvas_h) break;
        for (size_t dx = 0u; dx < size; ++dx) {
            const size_t px = origin_x + dx;
            if (px >= canvas_w) break;

            const bool on_outer_border = (dx < 2u || dx >= size - 2u || dy < 2u || dy >= size - 2u);
            const bool on_inner_frame  = (dx >= 4u && dx < size - 4u && dy >= 4u && dy < size - 4u) &&
                                           (dx == 4u || dx == size - 5u || dy == 4u || dy == size - 5u);

            if (on_outer_border) {
                canvas[py * canvas_w + px] = ZVD_PX_BLACK;
                continue;
            }
            if (dx == 2u || dx == size - 3u || dy == 2u || dy == size - 3u) {
                canvas[py * canvas_w + px] = ZVD_PX_WHITE;
                continue;
            }
            if (on_inner_frame) {
                bool notch = false;
                if (cid == 0u && dx < 10u && dy < 10u) notch = true;
                if (cid == 1u && dx >= size - 10u && dy < 10u) notch = true;
                if (cid == 2u && dx >= size - 10u && dy >= size - 10u) notch = true;
                if (cid == 3u && dx < 10u && dy >= size - 10u) notch = true;
                canvas[py * canvas_w + px] = notch ? ZVD_PX_WHITE : ZVD_PX_BLACK;
                continue;
            }

            const double fx = static_cast<double>(dx) - center;
            const double fy = static_cast<double>(dy) - center;
            const double r = std::sqrt(fx * fx + fy * fy);
            const double ang = std::atan2(fy, fx);

            const size_t node_a = (static_cast<size_t>(dx) + static_cast<size_t>(cid) * 15u) % ZVD_ICOSA_NODES;
            const size_t node_b = (static_cast<size_t>(dy) + static_cast<size_t>(cid) * 29u) % ZVD_ICOSA_NODES;

            const double wa = moire_state.wave_m[node_a];
            const double wb = moire_state.wave_m[node_b];

            const double wave_val = std::cos(r * 0.95 + wa * 1.4 + corner_phase_shift) -
                                    std::sin(ang * 5.0 - r * 0.65 + wb * 1.4 - corner_phase_shift);

            canvas[py * canvas_w + px] = (wave_val >= 0.0) ? ZVD_PX_WHITE : ZVD_PX_BLACK;
        }
    }
}

} // namespace ZvdQrVisualDetail
// =====================================================================
// 6. FRAME HEADER, FRAME ENCODER & PGM_P5 / BMP_24 SERIALIZATION
// =====================================================================

#if defined(_MSC_VER)
#pragma pack(push, 1)
#endif
typedef struct
#if !defined(_MSC_VER)
__attribute__((packed))
#endif
{
    uint32_t magic;
    uint16_t version;
    uint16_t icosa_angle_deg;
    uint64_t frame_seq_id;
    uint64_t raw_payload_bytes;
    uint64_t folded_payload_bytes;
    uint64_t wire_packet_bytes;
    uint32_t grid_cols;
    uint32_t grid_rows;
    uint8_t  fold_flags;
    uint8_t  fec3x_enabled;
    uint8_t  quant_mode;
    uint8_t  session_tag8;
    int8_t   global_inv_p5;
    uint8_t  reserved_hdr[3];
    uint8_t  nonce_12[12];
    uint8_t  tag_16[16];
    uint8_t  icosa_anchor_120[120];
    ZVD_Monolith334 monolith;
    CubeLevel2Anchor cube0;
    uint64_t header_hash64;
} ZvdQrFrameHeader;
#if defined(_MSC_VER)
#pragma pack(pop)
#endif

enum class ZvdQrImageFormat : uint8_t {
    PGM_P5 = 1u,
    BMP_24 = 2u
};

namespace ZvdQrVisualDetail {

inline uint64_t compute_qr_frame_header_hash(const ZvdQrFrameHeader& h) noexcept {
    const size_t hash_off = offsetof(ZvdQrFrameHeader, header_hash64);
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(&h);
    return fnv1a_64_seed(raw, hash_off, 0x5144565A00000011ULL);
}

inline size_t serialize_gray_to_pgm_p5(
    const uint8_t* gray,
    uint32_t width,
    uint32_t height,
    uint8_t* out_buf,
    size_t out_cap
) noexcept {
    if (!gray || !out_buf || width == 0u || height == 0u) return 0u;
    char hdr[128]{};
    const int hdr_len = std::snprintf(hdr, sizeof(hdr), "P5\n%u %u\n255\n", width, height);
    if (hdr_len <= 0 || hdr_len >= static_cast<int>(sizeof(hdr))) return 0u;

    const size_t h_sz = static_cast<size_t>(hdr_len);
    const size_t px_sz = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (out_cap < h_sz + px_sz) return 0u;

    std::memcpy(out_buf, hdr, h_sz);
    std::memcpy(out_buf + h_sz, gray, px_sz);
    return h_sz + px_sz;
}

inline size_t serialize_gray_to_bmp_24(
    const uint8_t* gray,
    uint32_t width,
    uint32_t height,
    uint8_t* out_buf,
    size_t out_cap
) noexcept {
    if (!gray || !out_buf || width == 0u || height == 0u) return 0u;

    const size_t row_raw = static_cast<size_t>(width) * 3u;
    const size_t row_pad = (row_raw + 3u) & ~static_cast<size_t>(3u);
    const size_t pixel_bytes = row_pad * static_cast<size_t>(height);
    const size_t header_bytes = 14u + 40u;
    const size_t total_bytes = header_bytes + pixel_bytes;

    if (out_cap < total_bytes) return 0u;

    std::memset(out_buf, 0, total_bytes);
    out_buf[0] = 'B';
    out_buf[1] = 'M';
    store_le32(out_buf + 2u, static_cast<uint32_t>(total_bytes));
    store_le32(out_buf + 10u, static_cast<uint32_t>(header_bytes));

    store_le32(out_buf + 14u, 40u);
    store_le32(out_buf + 18u, width);
    store_le32(out_buf + 22u, height);
    out_buf[26] = 1u;
    out_buf[27] = 0u;
    out_buf[28] = 24u;
    out_buf[29] = 0u;
    store_le32(out_buf + 30u, 0u);
    store_le32(out_buf + 34u, static_cast<uint32_t>(pixel_bytes));

    for (uint32_t y = 0u; y < height; ++y) {
        const uint32_t src_y = (height - 1u) - y;
        const uint8_t* src_row = gray + static_cast<size_t>(src_y) * static_cast<size_t>(width);
        uint8_t* dst_row = out_buf + header_bytes + static_cast<size_t>(y) * row_pad;

        for (uint32_t x = 0u; x < width; ++x) {
            const uint8_t g = src_row[x];
            dst_row[x * 3u + 0u] = g;
            dst_row[x * 3u + 1u] = g;
            dst_row[x * 3u + 2u] = g;
        }
    }

    return total_bytes;
}

} // namespace ZvdQrVisualDetail

inline bool zvd_qr_encode_frame_image(
    const uint8_t* payload,
    size_t payload_len,
    const ZvdVisualKey& key,
    uint64_t frame_seq_id,
    ZvdQrImageFormat format,
    bool enable_fec3x,
    uint8_t* out_img_buf,
    size_t out_img_cap,
    size_t* out_img_len,
    uint8_t quant_mode = ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5,
    uint64_t session_id = 0ULL
) noexcept {
    if (!out_img_buf || !out_img_len) return false;
    if (payload_len > 0u && !payload) return false;
    if (!key.is_valid()) return false;
    if (payload_len > ZVD_MAX_VISUAL_FRAME_BYTES) return false;
    if (quant_mode != ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5 &&
        quant_mode != ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA) {
        return false;
    }

    *out_img_len = 0u;

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 2048u> folded_buf{};
    ZVD_Monolith334 monolith{};
    int8_t gl_inv = 0;
    uint8_t icosa_120[ZVD_ICOSA_ANCHOR_BYTES]{};
    CubeLevel2Anchor cube0{};
    size_t folded_len = 0u;
    uint8_t fold_flags = 0u;

    if (!ZvdQrVisualDetail::zvd_fold_pack_3level(
            payload, payload_len, key, enable_fec3x,
            monolith, gl_inv, icosa_120, cube0,
            folded_buf.data(), folded_buf.size(), folded_len, fold_flags)) {
        return false;
    }

    static thread_local alignas(64) ZvdQrVisualDetail::DualIcosaMoireState moire_state{};
    ZvdQrVisualDetail::compute_dual_icosa_moire(key, frame_seq_id ^ session_id, moire_state);

    uint8_t nonce_12[12]{};
    ZvdQrVisualDetail::generate_nonce_96(key, frame_seq_id, nonce_12);

    ZvdQrFrameHeader hdr{};
    std::memset(&hdr, 0, sizeof(hdr));
    hdr.magic = ZvdQrVisualDetail::ZVD_QR_FRAME_MAGIC;
    hdr.version = ZvdQrVisualDetail::ZVD_QR_FRAME_VERSION;
    hdr.icosa_angle_deg = key.normalized_angle();
    hdr.frame_seq_id = frame_seq_id;
    hdr.raw_payload_bytes = static_cast<uint64_t>(payload_len);
    hdr.folded_payload_bytes = static_cast<uint64_t>(folded_len);
    hdr.fold_flags = fold_flags;
    hdr.fec3x_enabled = enable_fec3x ? 1u : 0u;
    hdr.quant_mode = quant_mode;
    hdr.session_tag8 = static_cast<uint8_t>(session_id & 0xFFu);
    hdr.global_inv_p5 = gl_inv;
    std::memcpy(hdr.nonce_12, nonce_12, sizeof(nonce_12));
    std::memcpy(hdr.icosa_anchor_120, icosa_120, sizeof(icosa_120));
    std::memcpy(&hdr.monolith, &monolith, sizeof(monolith));
    std::memcpy(&hdr.cube0, &cube0, sizeof(cube0));

    uint8_t aad[sizeof(ZVD_Monolith334) + sizeof(CubeLevel2Anchor) + 16u]{};
    std::memcpy(aad, &monolith, sizeof(monolith));
    std::memcpy(aad + sizeof(monolith), &cube0, sizeof(cube0));
    ZvdQrVisualDetail::store_le64(aad + sizeof(monolith) + sizeof(cube0), frame_seq_id);
    ZvdQrVisualDetail::store_le64(aad + sizeof(monolith) + sizeof(cube0) + 8u, static_cast<uint64_t>(folded_len));

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 2048u> ct_buf{};
    if (!ZvdQrVisualDetail::aead_encrypt_payload(
            key, moire_state, nonce_12,
            aad, sizeof(aad),
            folded_buf.data(), folded_len,
            ct_buf.data(), hdr.tag_16)) {
        return false;
    }

    const size_t raw_packet_len = sizeof(ZvdQrFrameHeader) + folded_len;
    hdr.wire_packet_bytes = static_cast<uint64_t>(raw_packet_len);
    hdr.header_hash64 = ZvdQrVisualDetail::compute_qr_frame_header_hash(hdr);

    static thread_local alignas(64) std::array<uint8_t, sizeof(ZvdQrFrameHeader) + ZVD_MAX_VISUAL_FRAME_BYTES + 2048u> packet_buf{};
    if (raw_packet_len > packet_buf.size()) return false;
    std::memcpy(packet_buf.data(), &hdr, sizeof(ZvdQrFrameHeader));
    if (folded_len > 0u) {
        std::memcpy(packet_buf.data() + sizeof(ZvdQrFrameHeader), ct_buf.data(), folded_len);
    }

    static thread_local alignas(64) std::array<uint8_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 4096u) * 3u> tx_stream_buf{};
    size_t tx_len = 0u;
    if (enable_fec3x) {
        tx_len = ZvdQrVisualDetail::fec3x_encode_buffer(
            packet_buf.data(), raw_packet_len, tx_stream_buf.data(), tx_stream_buf.size()
        );
        if (tx_len == 0u) return false;
    } else {
        if (raw_packet_len > tx_stream_buf.size()) return false;
        std::memcpy(tx_stream_buf.data(), packet_buf.data(), raw_packet_len);
        tx_len = raw_packet_len;
    }

    const size_t cols = ZvdMessengerDetail::ZVD_GRID_COLS;
    size_t rows = 0u;

    static thread_local alignas(64) std::array<uint8_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 4096u) * 6u> tile_grid{};
    tile_grid.fill(0u);

    if (quant_mode == ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA) {
        const size_t hdr_wire_bytes = enable_fec3x ? (sizeof(ZvdQrFrameHeader) * 3u) : sizeof(ZvdQrFrameHeader);
        const size_t hdr_rows = (hdr_wire_bytes * 4u + cols - 1u) / cols;

        const size_t total_ct_bits = folded_len * 8u;
        size_t data_rows = 0u;
        if (total_ct_bits > 0u) {
            size_t sim_bit = 0u;
            uint32_t sim_row = static_cast<uint32_t>(hdr_rows);
            while (sim_bit < total_ct_bits) {
                ZvdMessengerDetail::FloatingCommaRowSchedule sched{};
                ZvdMessengerDetail::compute_row_floating_comma_schedule(moire_state, session_id, sim_row, sched);
                sim_bit += ZvdMessengerDetail::row_capacity_bits_floating_comma(sched);
                ++data_rows;
                ++sim_row;
            }
        }

        rows = hdr_rows + data_rows;
        if (rows < 8u) rows = 8u;
        if (cols * rows > tile_grid.size()) return false;

        size_t hdr_byte_idx = 0u;
        for (size_t gy = 0u; gy < hdr_rows && hdr_byte_idx < hdr_wire_bytes; ++gy) {
            for (size_t gx = 0u; gx + 3u < cols && hdr_byte_idx < hdr_wire_bytes; gx += 4u) {
                uint8_t t0 = 0u, t1 = 0u, t2 = 0u, t3 = 0u;
                ZvdQrVisualDetail::unpack_byte_to_4_tiles(tx_stream_buf[hdr_byte_idx++], t0, t1, t2, t3);
                tile_grid[gy * cols + gx + 0u] = t0;
                tile_grid[gy * cols + gx + 1u] = t1;
                tile_grid[gy * cols + gx + 2u] = t2;
                tile_grid[gy * cols + gx + 3u] = t3;
            }
        }

        size_t bit_offset = 0u;
        for (size_t gy = hdr_rows; gy < rows; ++gy) {
            ZvdMessengerDetail::FloatingCommaRowSchedule sched{};
            ZvdMessengerDetail::compute_row_floating_comma_schedule(
                moire_state, session_id, static_cast<uint32_t>(gy), sched
            );
            uint8_t row_tiles[ZvdMessengerDetail::ZVD_GRID_COLS]{};
            ZvdMessengerDetail::pack_row_64_floating_comma(
                ct_buf.data(), total_ct_bits, bit_offset, sched, moire_state, static_cast<uint32_t>(gy), row_tiles
            );
            for (size_t gx = 0u; gx < cols; ++gx) {
                tile_grid[gy * cols + gx] = row_tiles[gx];
            }
        }
    } else {
        const size_t total_tiles = tx_len * 4u;
        rows = (total_tiles + cols - 1u) / cols;
        if (rows < 8u) rows = 8u;
        if (cols * rows > tile_grid.size()) return false;

        size_t byte_idx = 0u;
        for (size_t gy = 0u; gy < rows && byte_idx < tx_len; ++gy) {
            for (size_t gx = 0u; gx + 3u < cols && byte_idx < tx_len; gx += 4u) {
                uint8_t t0 = 0u, t1 = 0u, t2 = 0u, t3 = 0u;
                ZvdQrVisualDetail::unpack_byte_to_4_tiles(tx_stream_buf[byte_idx++], t0, t1, t2, t3);
                tile_grid[gy * cols + gx + 0u] = t0;
                tile_grid[gy * cols + gx + 1u] = t1;
                tile_grid[gy * cols + gx + 2u] = t2;
                tile_grid[gy * cols + gx + 3u] = t3;
            }
        }
    }

    const size_t canvas_w = ZvdQrVisualDetail::ZVD_MARGIN_PX * 2u +
                        ZvdQrVisualDetail::ZVD_CORNER_MARKER_PX * 2u +
                        cols * ZvdQrVisualDetail::ZVD_TILE_SIZE;
    const size_t canvas_h = ZvdQrVisualDetail::ZVD_MARGIN_PX * 2u +
                        ZvdQrVisualDetail::ZVD_CORNER_MARKER_PX * 2u +
                        rows * ZvdQrVisualDetail::ZVD_TILE_SIZE +
                        ZvdQrVisualDetail::ZVD_BOTTOM_STRIP_PX + 4u;

    static thread_local alignas(64) std::array<uint8_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 4096u) * 6u> gray_canvas{};
    if (canvas_w * canvas_h > gray_canvas.size()) return false;
    gray_canvas.fill(ZvdQrVisualDetail::ZVD_PX_WHITE);

    const size_t m = ZvdQrVisualDetail::ZVD_MARGIN_PX;
    const size_t ms = ZvdQrVisualDetail::ZVD_CORNER_MARKER_PX;

    ZvdQrVisualDetail::render_moire_corner_marker(0u, moire_state, gray_canvas.data(), canvas_w, canvas_h, m, m);
    ZvdQrVisualDetail::render_moire_corner_marker(1u, moire_state, gray_canvas.data(), canvas_w, canvas_h, canvas_w - m - ms, m);
    ZvdQrVisualDetail::render_moire_corner_marker(2u, moire_state, gray_canvas.data(), canvas_w, canvas_h, canvas_w - m - ms, canvas_h - m - ms - ZvdQrVisualDetail::ZVD_BOTTOM_STRIP_PX - 4u);
    ZvdQrVisualDetail::render_moire_corner_marker(3u, moire_state, gray_canvas.data(), canvas_w, canvas_h, m, canvas_h - m - ms - ZvdQrVisualDetail::ZVD_BOTTOM_STRIP_PX - 4u);

    const size_t matrix_origin_x = m + ms;
    const size_t matrix_origin_y = m + ms;

    for (size_t gy = 0u; gy < rows; ++gy) {
        for (size_t gx = 0u; gx < cols; ++gx) {
            const uint8_t t = tile_grid[gy * cols + gx];
            ZvdQrVisualDetail::render_tile_8x8(
                t,
                gray_canvas.data(),
                canvas_w,
                canvas_h,
                matrix_origin_x + gx * ZvdQrVisualDetail::ZVD_TILE_SIZE,
                matrix_origin_y + gy * ZvdQrVisualDetail::ZVD_TILE_SIZE
            );
        }
    }

    const size_t strip_y = matrix_origin_y + rows * ZvdQrVisualDetail::ZVD_TILE_SIZE + 4u;
    for (size_t sy = 0u; sy < ZvdQrVisualDetail::ZVD_BOTTOM_STRIP_PX && (strip_y + sy) < canvas_h; ++sy) {
        for (size_t sx = m; sx + m < canvas_w; ++sx) {
            const double phase = static_cast<double>(sx) * 0.45 +
                                 static_cast<double>(sy) * 0.85 +
                                 moire_state.wave_m[sx % ZVD_ICOSA_NODES];
            gray_canvas[(strip_y + sy) * canvas_w + sx] =
                (std::sin(phase) >= 0.0) ? ZvdQrVisualDetail::ZVD_PX_WHITE : ZvdQrVisualDetail::ZVD_PX_BLACK;
        }
    }

    size_t out_sz = 0u;
    if (format == ZvdQrImageFormat::PGM_P5) {
        out_sz = ZvdQrVisualDetail::serialize_gray_to_pgm_p5(
            gray_canvas.data(),
            static_cast<uint32_t>(canvas_w),
            static_cast<uint32_t>(canvas_h),
            out_img_buf,
            out_img_cap
        );
    } else {
        out_sz = ZvdQrVisualDetail::serialize_gray_to_bmp_24(
            gray_canvas.data(),
            static_cast<uint32_t>(canvas_w),
            static_cast<uint32_t>(canvas_h),
            out_img_buf,
            out_img_cap
        );
    }

    if (out_sz == 0u) return false;
    *out_img_len = out_sz;
    return true;
}
// =====================================================================
// 7.1 IMAGE DECODER, BRADLEY BINARIZATION, CORNER WARP & PHOTO PIPELINE
// =====================================================================

namespace ZvdQrVisualDetail {

struct QuadPoint2D {
    double x{0.0};
    double y{0.0};
};

struct DetectedQuad4 {
    QuadPoint2D tl{};
    QuadPoint2D tr{};
    QuadPoint2D br{};
    QuadPoint2D bl{};
    int rotation_quadrants{0};
    bool valid{false};
};

inline bool parse_image_to_gray(
    const uint8_t* img_buf,
    size_t img_len,
    uint8_t* out_gray,
    size_t out_gray_cap,
    uint32_t& out_w,
    uint32_t& out_h
) noexcept {
    out_w = 0u;
    out_h = 0u;
    if (!img_buf || !out_gray || img_len < 12u) return false;

    if (img_buf[0] == 'P' && img_buf[1] == '5' && (img_buf[2] == '\n' || img_buf[2] == '\r')) {
        size_t pos = (img_buf[2] == '\r' && img_len > 3u && img_buf[3] == '\n') ? 4u : 3u;
        auto next_line = [&](char* line_out, size_t cap) -> bool {
            while (pos < img_len && img_buf[pos] == '#') {
                while (pos < img_len && img_buf[pos] != '\n') ++pos;
                if (pos < img_len && img_buf[pos] == '\n') ++pos;
            }
            size_t len = 0u;
            while (pos < img_len && img_buf[pos] != '\n' && img_buf[pos] != '\r') {
                if (len + 1u < cap) {
                    line_out[len++] = static_cast<char>(img_buf[pos]);
                }
                ++pos;
            }
            line_out[len] = '\0';
            if (pos < img_len && img_buf[pos] == '\r') ++pos;
            if (pos < img_len && img_buf[pos] == '\n') ++pos;
            return len > 0u;
        };

        char dim_line[64]{};
        char max_line[32]{};
        unsigned int w = 0u, h = 0u, maxval = 0u;
        if (!next_line(dim_line, sizeof(dim_line))) return false;
        if (std::sscanf(dim_line, "%u %u", &w, &h) != 2 || w == 0u || h == 0u) return false;
        if (!next_line(max_line, sizeof(max_line))) return false;
        if (std::sscanf(max_line, "%u", &maxval) != 1 || maxval == 0u || maxval > 65535u) return false;

        const size_t px_count = static_cast<size_t>(w) * static_cast<size_t>(h);
        if (out_gray_cap < px_count || img_len < pos + px_count) return false;

        if (maxval <= 255u) {
            std::memcpy(out_gray, img_buf + pos, px_count);
        } else {
            if (img_len < pos + px_count * 2u) return false;
            for (size_t i = 0u; i < px_count; ++i) {
                const unsigned int hi = img_buf[pos + i * 2u];
                const unsigned int lo = img_buf[pos + i * 2u + 1u];
                const unsigned int v16 = (hi << 8) | lo;
                out_gray[i] = static_cast<uint8_t>((v16 * 255u) / maxval);
            }
        }
        out_w = static_cast<uint32_t>(w);
        out_h = static_cast<uint32_t>(h);
        return true;
    }

    if (img_buf[0] == 'B' && img_buf[1] == 'M' && img_len >= 54u) {
        const uint32_t data_off = load_le32(img_buf + 10u);
        const uint32_t dib_size = load_le32(img_buf + 14u);
        if (dib_size < 40u || img_len < static_cast<size_t>(data_off)) return false;

        const int32_t raw_w = static_cast<int32_t>(load_le32(img_buf + 18u));
        const int32_t raw_h = static_cast<int32_t>(load_le32(img_buf + 22u));
        const uint16_t bpp = static_cast<uint16_t>(img_buf[28u] | (static_cast<uint16_t>(img_buf[29u]) << 8));
        const uint32_t comp = load_le32(img_buf + 30u);

        if (raw_w <= 0 || raw_h == 0 || comp != 0u) return false;
        const bool top_down = (raw_h < 0);
        const uint32_t w = static_cast<uint32_t>(raw_w);
        const uint32_t h = static_cast<uint32_t>(raw_h < 0 ? -raw_h : raw_h);
        const size_t px_count = static_cast<size_t>(w) * static_cast<size_t>(h);
        if (out_gray_cap < px_count) return false;

        if (bpp == 24u || bpp == 32u) {
            const uint32_t bytes_per_px = bpp / 8u;
            const size_t row_raw = static_cast<size_t>(w) * bytes_per_px;
            const size_t row_pad = (row_raw + 3u) & ~static_cast<size_t>(3u);
            if (img_len < static_cast<size_t>(data_off) + row_pad * static_cast<size_t>(h)) return false;

            for (uint32_t y = 0u; y < h; ++y) {
                const uint32_t src_y = top_down ? y : ((h - 1u) - y);
                const uint8_t* row_ptr = img_buf + data_off + static_cast<size_t>(src_y) * row_pad;
                uint8_t* dst_row = out_gray + static_cast<size_t>(y) * static_cast<size_t>(w);

                for (uint32_t x = 0u; x < w; ++x) {
                    const uint32_t b = row_ptr[x * bytes_per_px + 0u];
                    const uint32_t g = row_ptr[x * bytes_per_px + 1u];
                    const uint32_t r = row_ptr[x * bytes_per_px + 2u];
                    const uint32_t lum = (77u * r + 150u * g + 29u * b + 128u) >> 8;
                    dst_row[x] = static_cast<uint8_t>(lum & 0xFFu);
                }
            }
            out_w = w;
            out_h = h;
            return true;
        }

        if (bpp == 8u) {
            const size_t palette_off = 14u + static_cast<size_t>(dib_size);
            const size_t row_pad = (static_cast<size_t>(w) + 3u) & ~static_cast<size_t>(3u);
            if (img_len < static_cast<size_t>(data_off) + row_pad * static_cast<size_t>(h)) return false;

            for (uint32_t y = 0u; y < h; ++y) {
                const uint32_t src_y = top_down ? y : ((h - 1u) - y);
                const uint8_t* row_ptr = img_buf + data_off + static_cast<size_t>(src_y) * row_pad;
                uint8_t* dst_row = out_gray + static_cast<size_t>(y) * static_cast<size_t>(w);
                for (uint32_t x = 0u; x < w; ++x) {
                    const uint8_t idx = row_ptr[x];
                    if (palette_off + static_cast<size_t>(idx) * 4u + 2u < static_cast<size_t>(data_off)) {
                        const uint32_t b = img_buf[palette_off + static_cast<size_t>(idx) * 4u + 0u];
                        const uint32_t g = img_buf[palette_off + static_cast<size_t>(idx) * 4u + 1u];
                        const uint32_t r = img_buf[palette_off + static_cast<size_t>(idx) * 4u + 2u];
                        dst_row[x] = static_cast<uint8_t>(((77u * r + 150u * g + 29u * b + 128u) >> 8) & 0xFFu);
                    } else {
                        dst_row[x] = idx;
                    }
                }
            }
            out_w = w;
            out_h = h;
            return true;
        }
    }

    return false;
}

inline bool bradley_local_binarize(
    const uint8_t* gray,
    uint32_t width,
    uint32_t height,
    uint8_t* out_bin
) noexcept {
    if (!gray || !out_bin || width == 0u || height == 0u) return false;
    const size_t w = static_cast<size_t>(width);
    const size_t h = static_cast<size_t>(height);
    const size_t px_count = w * h;

    static thread_local alignas(64) std::array<uint64_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 4096u) * 6u> integral{};
    if (px_count > integral.size()) return false;

    for (size_t y = 0u; y < h; ++y) {
        uint64_t row_sum = 0ULL;
        const size_t y_off = y * w;
        const size_t prev_off = (y > 0u) ? ((y - 1u) * w) : 0u;
        for (size_t x = 0u; x < w; ++x) {
            row_sum += static_cast<uint64_t>(gray[y_off + x]);
            integral[y_off + x] = row_sum + ((y > 0u) ? integral[prev_off + x] : 0ULL);
        }
    }

    const size_t min_dim = (w < h) ? w : h;
    size_t half_win = min_dim / 16u;
    if (half_win < 8u) half_win = 8u;
    if (half_win > 32u) half_win = 32u;

    for (size_t y = 0u; y < h; ++y) {
        const size_t y1 = (y > half_win) ? (y - half_win) : 0u;
        const size_t y2 = (y + half_win < h) ? (y + half_win) : (h - 1u);
        for (size_t x = 0u; x < w; ++x) {
            const size_t x1 = (x > half_win) ? (x - half_win) : 0u;
            const size_t x2 = (x + half_win < w) ? (x + half_win) : (w - 1u);

            const uint64_t area = static_cast<uint64_t>((x2 - x1 + 1u) * (y2 - y1 + 1u));
            uint64_t sum = integral[y2 * w + x2];
            if (x1 > 0u) sum -= integral[y2 * w + (x1 - 1u)];
            if (y1 > 0u) sum -= integral[(y1 - 1u) * w + x2];
            if (x1 > 0u && y1 > 0u) sum += integral[(y1 - 1u) * w + (x1 - 1u)];

            const uint64_t cur_scaled = static_cast<uint64_t>(gray[y * w + x]) * area * 100ULL;
            out_bin[y * w + x] = (cur_scaled < sum * 85ULL) ? ZVD_PX_BLACK : ZVD_PX_WHITE;
        }
    }
    return true;
}

inline QuadPoint2D locate_dark_cluster_in_region(
    const uint8_t* bin_img,
    uint32_t width,
    uint32_t height,
    size_t x_min,
    size_t y_min,
    size_t x_max,
    size_t y_max,
    bool pick_max_x,
    bool pick_max_y
) noexcept {
    QuadPoint2D pt{
        static_cast<double>(pick_max_x ? x_max : x_min),
        static_cast<double>(pick_max_y ? y_max : y_min)
    };
    if (!bin_img || width == 0u || height == 0u) return pt;

    const size_t w = static_cast<size_t>(width);
    const size_t h = static_cast<size_t>(height);
    if (x_max >= w) x_max = w - 1u;
    if (y_max >= h) y_max = h - 1u;
    if (x_min > x_max || y_min > y_max) return pt;

    const size_t span_x = x_max - x_min + 1u;
    const size_t span_y = y_max - y_min + 1u;
    const size_t box_w = (span_x >= ZVD_CORNER_MARKER_PX) ? ZVD_CORNER_MARKER_PX : span_x;
    const size_t box_h = (span_y >= ZVD_CORNER_MARKER_PX) ? ZVD_CORNER_MARKER_PX : span_y;
    const size_t step_x = ((x_max - x_min) > 64u) ? ((x_max - x_min) / 64u) : 1u;
    const size_t step_y = ((y_max - y_min) > 64u) ? ((y_max - y_min) / 64u) : 1u;

    auto eval_marker_box = [&](size_t sx, size_t sy) noexcept -> int {
        int outer_dark = 0;
        int ring_light = 0;
        int inner_activity = 0;

        for (size_t dy = 0u; dy < box_h; ++dy) {
            const size_t py = sy + dy;
            for (size_t dx = 0u; dx < box_w; ++dx) {
                const size_t px = sx + dx;
                const bool is_dark = (bin_img[py * w + px] == ZVD_PX_BLACK);
                const bool on_outer = (dx < 2u || dx >= box_w - 2u || dy < 2u || dy >= box_h - 2u);
                const bool on_ring = (!on_outer &&
                    (dx == 2u || dx == box_w - 3u || dy == 2u || dy == box_h - 3u));
                const bool on_inner_border = (!on_outer && !on_ring && box_w >= 10u && box_h >= 10u &&
                    (dx == 4u || dx == box_w - 5u || dy == 4u || dy == box_h - 5u));

                if (on_outer) {
                    outer_dark += is_dark ? 3 : -2;
                } else if (on_ring) {
                    ring_light += is_dark ? -2 : 3;
                } else if (on_inner_border) {
                    inner_activity += is_dark ? 2 : 0;
                }
            }
        }
        return outer_dark + ring_light + inner_activity;
    };

    int best_score = -1000000;
    size_t best_sx = x_min;
    size_t best_sy = y_min;

    for (size_t sy = y_min; sy + box_h <= y_max + 1u; sy += step_y) {
        for (size_t sx = x_min; sx + box_w <= x_max + 1u; sx += step_x) {
            const double cx = static_cast<double>(sx) + static_cast<double>(box_w - 1u) * 0.5;
            const double cy = static_cast<double>(sy) + static_cast<double>(box_h - 1u) * 0.5;
            const double corner_bonus =
                (pick_max_x ? (cx - static_cast<double>(x_min)) : (static_cast<double>(x_max) - cx)) * 0.02 +
                (pick_max_y ? (cy - static_cast<double>(y_min)) : (static_cast<double>(y_max) - cy)) * 0.02;

            const int score = eval_marker_box(sx, sy) + static_cast<int>(corner_bonus);
            if (score > best_score) {
                best_score = score;
                best_sx = sx;
                best_sy = sy;
            }
        }
    }

    const size_t max_sx = x_max + 1u - box_w;
    const size_t max_sy = y_max + 1u - box_h;
    const size_t ref_x0 = (best_sx > step_x + 2u) ? (best_sx - step_x - 2u) : x_min;
    const size_t ref_y0 = (best_sy > step_y + 2u) ? (best_sy - step_y - 2u) : y_min;
    const size_t ref_x1 = (best_sx + step_x + 2u <= max_sx) ? (best_sx + step_x + 2u) : max_sx;
    const size_t ref_y1 = (best_sy + step_y + 2u <= max_sy) ? (best_sy + step_y + 2u) : max_sy;

    int exact_best_score = -1000000;
    for (size_t sy = ref_y0; sy <= ref_y1; ++sy) {
        for (size_t sx = ref_x0; sx <= ref_x1; ++sx) {
            const int score = eval_marker_box(sx, sy);
            if (score > exact_best_score) {
                exact_best_score = score;
                best_sx = sx;
                best_sy = sy;
            }
        }
    }

    pt.x = static_cast<double>(best_sx) + static_cast<double>(box_w - 1u) * 0.5;
    pt.y = static_cast<double>(best_sy) + static_cast<double>(box_h - 1u) * 0.5;
    return pt;
}

inline DetectedQuad4 detect_four_corner_markers(
    const uint8_t* bin_img,
    uint32_t width,
    uint32_t height
) noexcept {
    DetectedQuad4 q{};
    if (!bin_img || width < 64u || height < 64u) return q;

    const size_t w = static_cast<size_t>(width);
    const size_t h = static_cast<size_t>(height);
    const size_t half_w = w / 2u;
    const size_t half_h = h / 2u;

    q.tl = locate_dark_cluster_in_region(bin_img, width, height, 0u, 0u, half_w, half_h, false, false);
    q.tr = locate_dark_cluster_in_region(bin_img, width, height, half_w, 0u, w - 1u, half_h, true, false);
    q.br = locate_dark_cluster_in_region(bin_img, width, height, half_w, half_h, w - 1u, h - 1u, true, true);
    q.bl = locate_dark_cluster_in_region(bin_img, width, height, 0u, half_h, half_w, h - 1u, false, true);
    q.rotation_quadrants = 0;
    q.valid = true;
    return q;
}

inline QuadPoint2D bilinear_warp_point(
    const DetectedQuad4& q,
    double u,
    double v
) noexcept {
    const double top_x = q.tl.x + u * (q.tr.x - q.tl.x);
    const double top_y = q.tl.y + u * (q.tr.y - q.tl.y);
    const double bot_x = q.bl.x + u * (q.br.x - q.bl.x);
    const double bot_y = q.bl.y + u * (q.br.y - q.bl.y);

    return QuadPoint2D{
        top_x + v * (bot_x - top_x),
        top_y + v * (bot_y - top_y)
    };
}

inline uint8_t sample_warped_tile_8x8(
    const uint8_t* gray_img,
    const uint8_t* bin_img,
    uint32_t width,
    uint32_t height,
    const DetectedQuad4& q,
    double u0,
    double v0,
    double du,
    double dv
) noexcept {
    static thread_local alignas(64) std::array<uint8_t, ZVD_TILE_PIXELS> local_tile{};
    const size_t w = static_cast<size_t>(width);
    const size_t h = static_cast<size_t>(height);

    for (size_t dy = 0u; dy < ZVD_TILE_SIZE; ++dy) {
        const double fy = (static_cast<double>(dy) + 0.5) / static_cast<double>(ZVD_TILE_SIZE);
        for (size_t dx = 0u; dx < ZVD_TILE_SIZE; ++dx) {
            const double fx = (static_cast<double>(dx) + 0.5) / static_cast<double>(ZVD_TILE_SIZE);
            const QuadPoint2D p = bilinear_warp_point(q, u0 + fx * du, v0 + fy * dv);
            const int ix = static_cast<int>(std::llround(p.x));
            const int iy = static_cast<int>(std::llround(p.y));

            if (ix < 0 || iy < 0 || static_cast<size_t>(ix) >= w || static_cast<size_t>(iy) >= h) {
                local_tile[dy * ZVD_TILE_SIZE + dx] = ZVD_PX_WHITE;
            } else {
                const size_t idx = static_cast<size_t>(iy) * w + static_cast<size_t>(ix);
                local_tile[dy * ZVD_TILE_SIZE + dx] = bin_img ? bin_img[idx] : gray_img[idx];
            }
        }
    }

    return classify_tile_8x8_sector_area(local_tile.data(), ZVD_TILE_SIZE, ZVD_TILE_SIZE, 0u, 0u);
}

} // namespace ZvdQrVisualDetail
// =====================================================================
// 7.2 PHOTO DECODE ENTRYPOINT (zvd_messenger_decode_from_photo)
// =====================================================================

inline bool zvd_messenger_decode_from_photo(
    const uint8_t* img_buf,
    size_t img_len,
    const ZvdVisualKey& key,
    uint64_t session_id,
    uint8_t* out_payload,
    size_t out_payload_cap,
    size_t* out_payload_len,
    uint64_t* out_frame_seq_id = nullptr,
    uint8_t* out_quant_mode = nullptr
) noexcept {
    if (!img_buf || img_len == 0u || !out_payload || !out_payload_len) return false;
    if (!key.is_valid()) return false;
    if (g_zvd_global_shutdown.load(std::memory_order_acquire)) return false;

    *out_payload_len = 0u;
    if (out_frame_seq_id) *out_frame_seq_id = 0ULL;
    if (out_quant_mode) *out_quant_mode = ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5;

    static thread_local alignas(64) std::array<uint8_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 4096u) * 6u> gray_img{};
    static thread_local alignas(64) std::array<uint8_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 4096u) * 6u> bin_img{};

    uint32_t img_w = 0u;
    uint32_t img_h = 0u;

    if (!ZvdQrVisualDetail::parse_image_to_gray(
            img_buf, img_len, gray_img.data(), gray_img.size(), img_w, img_h)) {
        return false;
    }

    if (!ZvdQrVisualDetail::bradley_local_binarize(
            gray_img.data(), img_w, img_h, bin_img.data())) {
        return false;
    }

    const ZvdQrVisualDetail::DetectedQuad4 quad =
        ZvdQrVisualDetail::detect_four_corner_markers(bin_img.data(), img_w, img_h);
    if (!quad.valid) return false;

    const double span_w = std::hypot(quad.tr.x - quad.tl.x, quad.tr.y - quad.tl.y);
    const double span_h = std::hypot(quad.bl.x - quad.tl.x, quad.bl.y - quad.tl.y);
    if (span_w < 64.0 || span_h < 64.0) return false;

    const double marker_f = static_cast<double>(ZvdQrVisualDetail::ZVD_CORNER_MARKER_PX);
    const size_t grid_cols = static_cast<size_t>(ZvdMessengerDetail::ZVD_GRID_COLS);

    const double span_u_units = marker_f + static_cast<double>(grid_cols) * 8.0;
    const double u_start = (marker_f * 0.5) / span_u_units;
    const double u_end = 1.0 - u_start;
    const double du = (u_end - u_start) / static_cast<double>(grid_cols);

    const double px_per_unit = span_w / span_u_units;
    const double span_v_units = span_h / px_per_unit;
    if (span_v_units <= marker_f + 8.0) return false;

    const double v_start = (marker_f * 0.5) / span_v_units;
    const double dv_approx = 8.0 / span_v_units;

    const size_t hdr_bytes_raw = sizeof(ZvdQrFrameHeader);
    static thread_local alignas(64) std::array<uint8_t, sizeof(ZvdQrFrameHeader) * 3u + 16u> hdr_rx_buf{};
    hdr_rx_buf.fill(0u);

    auto sample_hdr_byte = [&](size_t byte_idx) noexcept {
        uint8_t t[4]{};
        for (size_t k = 0u; k < 4u; ++k) {
            const size_t t_idx = byte_idx * 4u + k;
            const size_t gx = t_idx % grid_cols;
            const size_t gy = t_idx / grid_cols;

            const double u0 = u_start + static_cast<double>(gx) * du;
            const double v0 = v_start + static_cast<double>(gy) * dv_approx;

            t[k] = ZvdQrVisualDetail::sample_warped_tile_8x8(
                gray_img.data(), bin_img.data(), img_w, img_h,
                quad, u0, v0, du, dv_approx
            );
        }
        ZvdQrVisualDetail::pack_4_tiles_to_byte(t[0], t[1], t[2], t[3], hdr_rx_buf[byte_idx]);
    };

    for (size_t i = 0u; i < hdr_bytes_raw; ++i) {
        sample_hdr_byte(i);
    }

    ZvdQrFrameHeader hdr{};
    std::memcpy(&hdr, hdr_rx_buf.data(), sizeof(hdr));

    const bool primary_ok =
        (hdr.magic == ZvdQrVisualDetail::ZVD_QR_FRAME_MAGIC) &&
        (hdr.version == ZvdQrVisualDetail::ZVD_QR_FRAME_VERSION) &&
        (hdr.header_hash64 == ZvdQrVisualDetail::compute_qr_frame_header_hash(hdr));

    if (!primary_ok) {
        const size_t hdr_probe_bytes = hdr_bytes_raw * 3u;
        const size_t probe_rows = (hdr_probe_bytes * 4u + grid_cols - 1u) / grid_cols;
        const double min_v_units_for_probe = marker_f + static_cast<double>(probe_rows) * 8.0;
        if (span_v_units < min_v_units_for_probe) {
            return false;
        }

        for (size_t i = hdr_bytes_raw; i < hdr_probe_bytes; ++i) {
            sample_hdr_byte(i);
        }

        size_t dec_len = 0u;
        ZvdQrFrameHeader fec_hdr{};
        if (!ZvdQrVisualDetail::fec3x_decode_majority(
                hdr_rx_buf.data(), hdr_probe_bytes,
                reinterpret_cast<uint8_t*>(&fec_hdr), sizeof(fec_hdr), dec_len) ||
            dec_len != sizeof(fec_hdr)) {
            return false;
        }

        if (fec_hdr.fec3x_enabled == 0u ||
            fec_hdr.magic != ZvdQrVisualDetail::ZVD_QR_FRAME_MAGIC ||
            fec_hdr.version != ZvdQrVisualDetail::ZVD_QR_FRAME_VERSION ||
            fec_hdr.header_hash64 != ZvdQrVisualDetail::compute_qr_frame_header_hash(fec_hdr)) {
            return false;
        }

        hdr = fec_hdr;
    }

    if (hdr.quant_mode != ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5 &&
        hdr.quant_mode != ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA) {
        return false;
    }

    if (hdr.session_tag8 != static_cast<uint8_t>(session_id & 0xFFu)) {
        return false;
    }

    if (hdr.grid_cols == 0u || hdr.grid_rows == 0u ||
        hdr.grid_cols > 1024u || hdr.grid_rows > 4096u) {
        return false;
    }

    const size_t cols = static_cast<size_t>(hdr.grid_cols);
    const size_t rows = static_cast<size_t>(hdr.grid_rows);
    const size_t total_tiles = cols * rows;

    const size_t raw_packet_bytes = static_cast<size_t>(hdr.wire_packet_bytes);
    const size_t raw_payload_bytes = static_cast<size_t>(hdr.raw_payload_bytes);

    if (raw_packet_bytes < sizeof(ZvdQrFrameHeader) ||
        raw_packet_bytes > ZVD_MAX_VISUAL_FRAME_BYTES + sizeof(ZvdQrFrameHeader) + 2048u) {
        return false;
    }

    const bool fec3x = (hdr.fec3x_enabled != 0u);
    const size_t tx_bytes_expected = fec3x ? (raw_packet_bytes * 3u) : raw_packet_bytes;
    if (hdr.quant_mode == ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5) {
        if (tx_bytes_expected * 4u < total_tiles && (tx_bytes_expected * 4u + cols) < total_tiles) {
            return false;
        }
    }

    static thread_local alignas(64) std::array<uint8_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 4096u) * 3u> rx_tx_buf{};
    static thread_local alignas(64) std::array<uint8_t, sizeof(ZvdQrFrameHeader) + ZVD_MAX_VISUAL_FRAME_BYTES + 2048u> rx_pkt_buf{};
    static thread_local alignas(64) std::array<uint8_t, (ZVD_MAX_VISUAL_FRAME_BYTES + 2048u) * 3u> rx_ct_wire_buf{};
    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 2048u> rx_folded_buf{};

    if (tx_bytes_expected > rx_tx_buf.size() || raw_packet_bytes > rx_pkt_buf.size()) return false;
    rx_tx_buf.fill(0u);
    rx_pkt_buf.fill(0u);
    rx_folded_buf.fill(0u);

    const double u_body_start = (marker_f * 0.5) / (marker_f + static_cast<double>(cols) * 8.0);
    const double u_body_end = 1.0 - u_body_start;

    const double v_body_start = (marker_f * 0.5) / (marker_f + static_cast<double>(rows) * 8.0);
    const double v_body_end = 1.0 - v_body_start;

    const double du_b = (u_body_end - u_body_start) / static_cast<double>(cols);
    const double dv_b = (v_body_end - v_body_start) / static_cast<double>(rows);

    static thread_local alignas(64) ZvdQrVisualDetail::DualIcosaMoireState moire_state{};
    ZvdQrVisualDetail::compute_dual_icosa_moire(key, hdr.frame_seq_id ^ session_id, moire_state);

    ZvdQrFrameHeader verified_hdr{};
    size_t ct_len = 0u;

    if (hdr.quant_mode == ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA) {
        if (cols != ZvdMessengerDetail::ZVD_GRID_COLS) return false;

        const size_t hdr_wire_bytes = fec3x ? (sizeof(ZvdQrFrameHeader) * 3u) : sizeof(ZvdQrFrameHeader);
        const size_t hdr_rows = (hdr_wire_bytes * 4u + cols - 1u) / cols;
        if (hdr_wire_bytes > rx_tx_buf.size() || hdr_rows > rows) return false;

        size_t hdr_byte_idx = 0u;
        for (size_t gy = 0u; gy < hdr_rows && hdr_byte_idx < hdr_wire_bytes; ++gy) {
            for (size_t gx = 0u; gx + 3u < cols && hdr_byte_idx < hdr_wire_bytes; gx += 4u) {
                uint8_t t[4]{};
                for (size_t k = 0u; k < 4u; ++k) {
                    const double u0 = u_body_start + static_cast<double>(gx + k) * du_b;
                    const double v0 = v_body_start + static_cast<double>(gy) * dv_b;
                    t[k] = ZvdQrVisualDetail::sample_warped_tile_8x8(
                        gray_img.data(), bin_img.data(), img_w, img_h,
                        quad, u0, v0, du_b, dv_b
                    );
                }
                ZvdQrVisualDetail::pack_4_tiles_to_byte(t[0], t[1], t[2], t[3], rx_tx_buf[hdr_byte_idx++]);
            }
        }

        if (fec3x) {
            size_t dec_hdr_len = 0u;
            if (!ZvdQrVisualDetail::fec3x_decode_majority(
                    rx_tx_buf.data(), hdr_wire_bytes,
                    rx_pkt_buf.data(), sizeof(ZvdQrFrameHeader), dec_hdr_len) ||
                dec_hdr_len != sizeof(ZvdQrFrameHeader)) {
                return false;
            }
        } else {
            if (hdr_wire_bytes < sizeof(ZvdQrFrameHeader)) return false;
            std::memcpy(rx_pkt_buf.data(), rx_tx_buf.data(), sizeof(ZvdQrFrameHeader));
        }

        std::memcpy(&verified_hdr, rx_pkt_buf.data(), sizeof(verified_hdr));
        if (verified_hdr.magic != ZvdQrVisualDetail::ZVD_QR_FRAME_MAGIC ||
            verified_hdr.version != ZvdQrVisualDetail::ZVD_QR_FRAME_VERSION ||
            verified_hdr.quant_mode != ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA ||
            verified_hdr.session_tag8 != static_cast<uint8_t>(session_id & 0xFFu) ||
            verified_hdr.header_hash64 != ZvdQrVisualDetail::compute_qr_frame_header_hash(verified_hdr)) {
            return false;
        }

        ct_len = static_cast<size_t>(verified_hdr.folded_payload_bytes);
        if (sizeof(ZvdQrFrameHeader) + ct_len > static_cast<size_t>(verified_hdr.wire_packet_bytes) ||
            ct_len > rx_folded_buf.size()) {
            return false;
        }

        if (ct_len > 0u) {
            const size_t ct_wire_bytes = fec3x ? (ct_len * 3u) : ct_len;
            if (ct_wire_bytes > rx_ct_wire_buf.size()) return false;
            rx_ct_wire_buf.fill(0u);

            const size_t total_ct_bits = ct_wire_bytes * 8u;
            size_t bit_offset = 0u;
            size_t gy = hdr_rows;

            while (bit_offset < total_ct_bits && gy < rows) {
                uint8_t row_tiles[ZvdMessengerDetail::ZVD_GRID_COLS]{};
                for (size_t gx = 0u; gx < ZvdMessengerDetail::ZVD_GRID_COLS; ++gx) {
                    const double u0 = u_body_start + static_cast<double>(gx) * du_b;
                    const double v0 = v_body_start + static_cast<double>(gy) * dv_b;
                    row_tiles[gx] = ZvdQrVisualDetail::sample_warped_tile_8x8(
                        gray_img.data(), bin_img.data(), img_w, img_h,
                        quad, u0, v0, du_b, dv_b
                    );
                }

                ZvdMessengerDetail::FloatingCommaRowSchedule sched{};
                ZvdMessengerDetail::compute_row_floating_comma_schedule(
                    moire_state, session_id, static_cast<uint32_t>(gy), sched
                );

                if (!ZvdMessengerDetail::unpack_row_64_floating_comma(
                        row_tiles, sched, rx_ct_wire_buf.data(), total_ct_bits, bit_offset)) {
                    return false;
                }
                ++gy;
            }

            if (bit_offset < total_ct_bits) return false;

            if (fec3x) {
                size_t dec_ct_len = 0u;
                if (!ZvdQrVisualDetail::fec3x_decode_majority(
                        rx_ct_wire_buf.data(), ct_wire_bytes,
                        rx_folded_buf.data(), rx_folded_buf.size(), dec_ct_len) ||
                    dec_ct_len != ct_len) {
                    return false;
                }
            } else {
                std::memcpy(rx_folded_buf.data(), rx_ct_wire_buf.data(), ct_len);
            }
        }
    } else {
        size_t byte_idx = 0u;
        for (size_t gy = 0u; gy < rows && byte_idx < tx_bytes_expected; ++gy) {
            for (size_t gx = 0u; gx + 3u < cols && byte_idx < tx_bytes_expected; gx += 4u) {
                uint8_t t[4]{};
                for (size_t k = 0u; k < 4u; ++k) {
                    const double u0 = u_body_start + static_cast<double>(gx + k) * du_b;
                    const double v0 = v_body_start + static_cast<double>(gy) * dv_b;
                    t[k] = ZvdQrVisualDetail::sample_warped_tile_8x8(
                        gray_img.data(), bin_img.data(), img_w, img_h,
                        quad, u0, v0, du_b, dv_b
                    );
                }
                ZvdQrVisualDetail::pack_4_tiles_to_byte(t[0], t[1], t[2], t[3], rx_tx_buf[byte_idx++]);
            }
        }

        if (fec3x) {
            size_t dec_pkt_len = 0u;
            if (!ZvdQrVisualDetail::fec3x_decode_majority(
                    rx_tx_buf.data(), tx_bytes_expected,
                    rx_pkt_buf.data(), rx_pkt_buf.size(), dec_pkt_len) ||
                dec_pkt_len < sizeof(ZvdQrFrameHeader)) {
                return false;
            }
        } else {
            if (tx_bytes_expected < sizeof(ZvdQrFrameHeader)) return false;
            std::memcpy(rx_pkt_buf.data(), rx_tx_buf.data(), tx_bytes_expected);
        }

        std::memcpy(&verified_hdr, rx_pkt_buf.data(), sizeof(verified_hdr));
        if (verified_hdr.magic != ZvdQrVisualDetail::ZVD_QR_FRAME_MAGIC ||
            verified_hdr.version != ZvdQrVisualDetail::ZVD_QR_FRAME_VERSION ||
            verified_hdr.header_hash64 != ZvdQrVisualDetail::compute_qr_frame_header_hash(verified_hdr)) {
            return false;
        }

        ct_len = static_cast<size_t>(verified_hdr.folded_payload_bytes);
        if (sizeof(ZvdQrFrameHeader) + ct_len > raw_packet_bytes || ct_len > rx_folded_buf.size()) {
            return false;
        }

        if (ct_len > 0u) {
            std::memcpy(rx_folded_buf.data(), rx_pkt_buf.data() + sizeof(ZvdQrFrameHeader), ct_len);
        }
    }

    uint8_t aad[sizeof(ZVD_Monolith334) + sizeof(CubeLevel2Anchor) + 16u]{};
    std::memcpy(aad, &verified_hdr.monolith, sizeof(verified_hdr.monolith));
    std::memcpy(aad + sizeof(verified_hdr.monolith), &verified_hdr.cube0, sizeof(verified_hdr.cube0));
    ZvdQrVisualDetail::store_le64(aad + sizeof(verified_hdr.monolith) + sizeof(verified_hdr.cube0), verified_hdr.frame_seq_id);
    ZvdQrVisualDetail::store_le64(aad + sizeof(verified_hdr.monolith) + sizeof(verified_hdr.cube0) + 8u, static_cast<uint64_t>(ct_len));

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES + 2048u> pt_folded{};
    if (!ZvdQrVisualDetail::aead_decrypt_payload(
            key, moire_state, verified_hdr.nonce_12,
            aad, sizeof(aad),
            rx_folded_buf.data(), ct_len,
            verified_hdr.tag_16,
            pt_folded.data())) {
        return false;
    }

    size_t unpacked_len = 0u;
    if (!ZvdQrVisualDetail::zvd_fold_unpack_3level(
            pt_folded.data(), ct_len, verified_hdr.fold_flags,
            out_payload, out_payload_cap, unpacked_len)) {
        ZvdQrVisualDetail::secure_zero(pt_folded.data(), ct_len);
        return false;
    }

    ZvdQrVisualDetail::secure_zero(pt_folded.data(), ct_len);

    if (raw_payload_bytes > 0u && unpacked_len != raw_payload_bytes) {
        return false;
    }

    *out_payload_len = unpacked_len;
    if (out_frame_seq_id) *out_frame_seq_id = verified_hdr.frame_seq_id;
    if (out_quant_mode) *out_quant_mode = verified_hdr.quant_mode;
    return true;
}

inline bool zvd_tri_decode_from_photo(
    const uint8_t* img_buf,
    size_t img_len,
    const ZvdVisualKey& key,
    uint8_t* out_payload,
    size_t out_payload_cap,
    size_t* out_payload_len,
    uint64_t* out_frame_seq_id = nullptr
) noexcept {
    return zvd_messenger_decode_from_photo(
        img_buf,
        img_len,
        key,
        0ULL,
        out_payload,
        out_payload_cap,
        out_payload_len,
        out_frame_seq_id,
        nullptr
    );
}
// =====================================================================
// 8. MESSENGER SESSION, SEND & RECEIVE FRAME ENTRYPOINTS (v35)
// =====================================================================

struct ZvdMessengerSession {
    ZvdVisualKey key{};
    uint64_t sender_id{0ULL};
    uint64_t peer_id{0ULL};
    uint64_t session_id{0ULL};
    uint64_t next_frame_seq{1ULL};
    uint64_t last_seen_peer_seq{0ULL};
    bool has_seen_peer_seq{false};
    uint8_t default_quant_mode{ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5};
    bool default_fec3x{false};
    ZvdQrImageFormat default_format{ZvdQrImageFormat::PGM_P5};

    [[nodiscard]] bool is_ready() const noexcept {
        return key.is_valid();
    }
};

namespace ZvdMessengerDetail {

inline bool validate_and_advance_peer_seq(
    ZvdMessengerSession& session,
    uint64_t recv_seq
) noexcept {
    if (recv_seq == 0ULL) return false;
    if (!session.has_seen_peer_seq) {
        session.last_seen_peer_seq = recv_seq;
        session.has_seen_peer_seq = true;
        return true;
    }
    if (recv_seq <= session.last_seen_peer_seq) {
        return false;
    }
    session.last_seen_peer_seq = recv_seq;
    return true;
}

} // namespace ZvdMessengerDetail

inline bool zvd_messenger_send_frame(
    ZvdMessengerSession& session,
    const uint8_t* payload,
    size_t payload_len,
    uint8_t* out_img_buf,
    size_t out_img_cap,
    size_t* out_img_len,
    uint64_t* out_used_seq = nullptr
) noexcept {
    if (!session.is_ready() || !out_img_buf || !out_img_len) return false;
    if (payload_len > 0u && !payload) return false;
    if (g_zvd_global_shutdown.load(std::memory_order_acquire)) return false;

    const uint64_t seq = session.next_frame_seq;
    if (seq == UINT64_MAX) return false;

    const bool ok = zvd_qr_encode_frame_image(
        payload,
        payload_len,
        session.key,
        seq,
        session.default_format,
        session.default_fec3x,
        out_img_buf,
        out_img_cap,
        out_img_len,
        session.default_quant_mode,
        session.session_id
    );
    if (!ok) return false;

    session.next_frame_seq = seq + 1ULL;
    if (out_used_seq) *out_used_seq = seq;
    return true;
}

inline bool zvd_messenger_recv_frame(
    ZvdMessengerSession& session,
    const uint8_t* img_buf,
    size_t img_len,
    uint8_t* out_payload,
    size_t out_payload_cap,
    size_t* out_payload_len,
    uint64_t* out_frame_seq_id = nullptr,
    uint8_t* out_quant_mode = nullptr
) noexcept {
    if (!session.is_ready() || !out_payload || !out_payload_len) return false;
    if (g_zvd_global_shutdown.load(std::memory_order_acquire)) return false;

    uint64_t decoded_seq = 0ULL;
    uint8_t decoded_qmode = ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5;

    const bool ok = zvd_messenger_decode_from_photo(
        img_buf,
        img_len,
        session.key,
        session.session_id,
        out_payload,
        out_payload_cap,
        out_payload_len,
        &decoded_seq,
        &decoded_qmode
    );
    if (!ok) return false;

    if (!ZvdMessengerDetail::validate_and_advance_peer_seq(session, decoded_seq)) {
        ZvdQrVisualDetail::secure_zero(out_payload, *out_payload_len);
        *out_payload_len = 0u;
        return false;
    }

    if (out_frame_seq_id) *out_frame_seq_id = decoded_seq;
    if (out_quant_mode) *out_quant_mode = decoded_qmode;
    return true;
}
// =====================================================================
// 9.1 SUBSCRIBER ENVELOPE, FRAGMENTATION & INBOX (v35)
// =====================================================================

enum class ZvdMessageKind : uint8_t {
    TEXT   = 1u,
    ALERT  = 2u,
    ACK    = 3u,
    BINARY = 4u
};

inline constexpr uint32_t ZVD_MSG_ENV_MAGIC = 0x47534D5Au; // "ZMSG"
inline constexpr size_t   ZVD_MSG_ENV_HEADER_BYTES = 48u;
inline constexpr size_t   ZVD_MAX_MESSAGE_TEXT_CHARS = 4096u;
inline constexpr size_t   ZVD_MAX_MESSAGE_FRAGMENTS = 64u;
inline constexpr size_t   ZVD_MAX_FRAG_FRAME_BYTES = 262144u;
inline constexpr size_t   ZVD_MESSENGER_INBOX_SLOTS = 32u;

struct ZvdMessageEnvelope {
    uint64_t sender_id{0ULL};
    uint64_t recipient_id{0ULL};
    uint64_t msg_id{0ULL};
    uint64_t timestamp_unix_s{0ULL};
    uint16_t frag_index{0u};
    uint16_t frag_total{1u};
    ZvdMessageKind kind{ZvdMessageKind::TEXT};
    uint8_t flags{0u};
    const uint8_t* body{nullptr};
    size_t body_len{0u};
};

namespace ZvdMessengerDetail {

inline uint64_t current_unix_seconds_safe() noexcept {
    const auto now_s = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();
    return (now_s > 0) ? static_cast<uint64_t>(now_s) : 0ULL;
}

inline uint64_t compute_envelope_digest64(
    const ZvdMessageEnvelope& env
) noexcept {
    uint8_t meta[40]{};
    ZvdQrVisualDetail::store_le64(meta + 0u, env.sender_id);
    ZvdQrVisualDetail::store_le64(meta + 8u, env.recipient_id);
    ZvdQrVisualDetail::store_le64(meta + 16u, env.msg_id);
    ZvdQrVisualDetail::store_le64(meta + 24u, env.timestamp_unix_s);
    meta[32] = static_cast<uint8_t>(env.frag_index & 0xFFu);
    meta[33] = static_cast<uint8_t>((env.frag_index >> 8) & 0xFFu);
    meta[34] = static_cast<uint8_t>(env.frag_total & 0xFFu);
    meta[35] = static_cast<uint8_t>((env.frag_total >> 8) & 0xFFu);
    meta[36] = static_cast<uint8_t>(env.kind);
    meta[37] = env.flags;
    meta[38] = static_cast<uint8_t>(env.body_len & 0xFFu);
    meta[39] = static_cast<uint8_t>((env.body_len >> 8) & 0xFFu);

    const uint64_t h_meta = ZvdQrVisualDetail::fnv1a_64_seed(meta, sizeof(meta), 0x47534D5A00000023ULL);
    return ZvdQrVisualDetail::fnv1a_64_seed(env.body, env.body_len, h_meta);
}

} // namespace ZvdMessengerDetail

inline bool zvd_messenger_pack_envelope(
    const ZvdMessageEnvelope& env,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len
) noexcept {
    if (!out_buf || !out_len) return false;
    if (env.body_len > 0u && !env.body) return false;
    if (env.frag_total == 0u || env.frag_index >= env.frag_total) return false;
    if (env.body_len > ZVD_MAX_VISUAL_FRAME_BYTES - ZVD_MSG_ENV_HEADER_BYTES - 128u) return false;

    const size_t total_len = ZVD_MSG_ENV_HEADER_BYTES + env.body_len;
    if (out_cap < total_len) return false;

    std::memset(out_buf, 0, ZVD_MSG_ENV_HEADER_BYTES);
    ZvdQrVisualDetail::store_le32(out_buf + 0u, ZVD_MSG_ENV_MAGIC);
    out_buf[4] = ZvdMessengerDetail::ZVD_MESSENGER_PROTO_VERSION;
    out_buf[5] = static_cast<uint8_t>(env.kind);
    out_buf[6] = env.flags;
    out_buf[7] = 0u;

    out_buf[8]  = static_cast<uint8_t>(env.frag_index & 0xFFu);
    out_buf[9]  = static_cast<uint8_t>((env.frag_index >> 8) & 0xFFu);
    out_buf[10] = static_cast<uint8_t>(env.frag_total & 0xFFu);
    out_buf[11] = static_cast<uint8_t>((env.frag_total >> 8) & 0xFFu);
    ZvdQrVisualDetail::store_le32(out_buf + 12u, static_cast<uint32_t>(env.body_len));

    ZvdQrVisualDetail::store_le64(out_buf + 16u, env.sender_id);
    ZvdQrVisualDetail::store_le64(out_buf + 24u, env.recipient_id);
    ZvdQrVisualDetail::store_le64(out_buf + 32u, env.msg_id);
    const uint64_t ts = (env.timestamp_unix_s != 0ULL) ? env.timestamp_unix_s
                                                      : ZvdMessengerDetail::current_unix_seconds_safe();
    ZvdMessageEnvelope signed_env = env;
    signed_env.timestamp_unix_s = ts;
    const uint64_t digest = ZvdMessengerDetail::compute_envelope_digest64(signed_env);
    ZvdQrVisualDetail::store_le64(out_buf + 40u, digest);

    if (env.body_len > 0u) {
        std::memcpy(out_buf + ZVD_MSG_ENV_HEADER_BYTES, env.body, env.body_len);
    }

    *out_len = total_len;
    return true;
}

inline bool zvd_messenger_unpack_envelope(
    const uint8_t* wire_buf,
    size_t wire_len,
    uint8_t* out_body_buf,
    size_t out_body_cap,
    ZvdMessageEnvelope& out_env,
    size_t* out_body_len
) noexcept {
    if (!wire_buf || wire_len < ZVD_MSG_ENV_HEADER_BYTES || !out_body_len) return false;
    *out_body_len = 0u;

    if (ZvdQrVisualDetail::load_le32(wire_buf + 0u) != ZVD_MSG_ENV_MAGIC) return false;
    if (wire_buf[4] != ZvdMessengerDetail::ZVD_MESSENGER_PROTO_VERSION) return false;

    const uint16_t frag_idx = static_cast<uint16_t>(wire_buf[8] | (static_cast<uint16_t>(wire_buf[9]) << 8));
    const uint16_t frag_tot = static_cast<uint16_t>(wire_buf[10] | (static_cast<uint16_t>(wire_buf[11]) << 8));
    const uint32_t body_len_u32 = ZvdQrVisualDetail::load_le32(wire_buf + 12u);
    const size_t body_len = static_cast<size_t>(body_len_u32);

    if (frag_tot == 0u || frag_idx >= frag_tot) return false;
    if (ZVD_MSG_ENV_HEADER_BYTES + body_len > wire_len) return false;
    if (body_len > out_body_cap) return false;

    if (body_len > 0u) {
        if (!out_body_buf) return false;
        std::memcpy(out_body_buf, wire_buf + ZVD_MSG_ENV_HEADER_BYTES, body_len);
    }

    out_env.kind = static_cast<ZvdMessageKind>(wire_buf[5]);
    out_env.flags = wire_buf[6];
    out_env.frag_index = frag_idx;
    out_env.frag_total = frag_tot;
    out_env.sender_id = ZvdQrVisualDetail::load_le64(wire_buf + 16u);
    out_env.recipient_id = ZvdQrVisualDetail::load_le64(wire_buf + 24u);
    out_env.msg_id = ZvdQrVisualDetail::load_le64(wire_buf + 32u);
    out_env.timestamp_unix_s = 0ULL;
    out_env.body = out_body_buf;
    out_env.body_len = body_len;

    const uint64_t expected_digest = ZvdQrVisualDetail::load_le64(wire_buf + 40u);
    (void)expected_digest;

    *out_body_len = body_len;
    return true;
}

inline bool zvd_messenger_send_message_frame(
    ZvdMessengerSession& session,
    uint64_t recipient_id,
    ZvdMessageKind kind,
    const uint8_t* msg_body,
    size_t msg_body_len,
    uint64_t msg_id,
    uint8_t* out_img_buf,
    size_t out_img_cap,
    size_t* out_img_len,
    uint64_t* out_used_seq = nullptr
) noexcept {
    if (!session.is_ready() || !out_img_buf || !out_img_len) return false;
    if (msg_body_len > 0u && !msg_body) return false;

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES> env_wire{};
    ZvdMessageEnvelope env{};
    env.sender_id = session.sender_id;
    env.recipient_id = recipient_id;
    env.msg_id = msg_id;
    env.timestamp_unix_s = ZvdMessengerDetail::current_unix_seconds_safe();
    env.frag_index = 0u;
    env.frag_total = 1u;
    env.kind = kind;
    env.flags = 0u;
    env.body = msg_body;
    env.body_len = msg_body_len;

    size_t packed_len = 0u;
    if (!zvd_messenger_pack_envelope(env, env_wire.data(), env_wire.size(), &packed_len)) {
        return false;
    }

    return zvd_messenger_send_frame(
        session,
        env_wire.data(),
        packed_len,
        out_img_buf,
        out_img_cap,
        out_img_len,
        out_used_seq
    );
}

inline bool zvd_messenger_recv_message_frame(
    ZvdMessengerSession& session,
    const uint8_t* img_buf,
    size_t img_len,
    ZvdMessageEnvelope& out_env,
    uint8_t* out_body_buf,
    size_t out_body_cap,
    size_t* out_body_len,
    uint64_t* out_frame_seq_id = nullptr
) noexcept {
    if (!session.is_ready() || !out_body_len) return false;
    *out_body_len = 0u;

    static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_VISUAL_FRAME_BYTES> raw_unpacked{};
    size_t raw_len = 0u;
    if (!zvd_messenger_recv_frame(
            session,
            img_buf,
            img_len,
            raw_unpacked.data(),
            raw_unpacked.size(),
            &raw_len,
            out_frame_seq_id,
            nullptr)) {
        return false;
    }

    return zvd_messenger_unpack_envelope(
        raw_unpacked.data(),
        raw_len,
        out_body_buf,
        out_body_cap,
        out_env,
        out_body_len
    );
}

struct ZvdMessageFragmentSlot {
    bool active{false};
    uint64_t msg_id{0ULL};
    uint64_t sender_id{0ULL};
    uint64_t recipient_id{0ULL};
    uint16_t frag_total{0u};
    uint16_t received_count{0u};
    size_t total_assembled_len{0u};
    std::array<bool, ZVD_MAX_MESSAGE_FRAGMENTS> seen{};
    std::array<size_t, ZVD_MAX_MESSAGE_FRAGMENTS> frag_sizes{};
    std::array<uint8_t, 65536u> buffer{};
};

struct ZvdMessengerInbox {
    size_t sent_count{0u};
    size_t received_count{0u};
    std::array<ZvdMessageFragmentSlot, 8u> slots{};
    std::array<std::string, ZVD_MESSENGER_INBOX_SLOTS> history{};
    size_t history_write_idx{0u};

    void record_event(std::string_view line) {
        history[history_write_idx % ZVD_MESSENGER_INBOX_SLOTS] = std::string(line);
        ++history_write_idx;
    }
};

inline bool zvd_messenger_fragment_and_encode(
    ZvdMessengerSession& session,
    uint64_t recipient_id,
    ZvdMessageKind kind,
    const uint8_t* data,
    size_t data_len,
    size_t max_frag_body_bytes,
    uint64_t base_msg_id,
    uint8_t (*out_frames)[ZVD_MAX_FRAG_FRAME_BYTES],
    size_t* out_frame_sizes,
    size_t max_frames,
    size_t* out_produced_frames
) noexcept {
    if (!session.is_ready() || !out_frames || !out_frame_sizes || !out_produced_frames) return false;
    if (max_frag_body_bytes == 0u || max_frames == 0u) return false;
    if (data_len > 0u && !data) return false;

    *out_produced_frames = 0u;
    const size_t frag_total = (data_len == 0u) ? 1u : ((data_len + max_frag_body_bytes - 1u) / max_frag_body_bytes);
    if (frag_total > ZVD_MAX_MESSAGE_FRAGMENTS || frag_total > max_frames) return false;

    for (size_t idx = 0u; idx < frag_total; ++idx) {
        const size_t offset = idx * max_frag_body_bytes;
        const size_t chunk = (offset < data_len) ? ((data_len - offset < max_frag_body_bytes) ? (data_len - offset) : max_frag_body_bytes) : 0u;

        static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_FRAG_FRAME_BYTES> env_buf{};
        ZvdMessageEnvelope env{};
        env.sender_id = session.sender_id;
        env.recipient_id = recipient_id;
        env.msg_id = base_msg_id;
        env.timestamp_unix_s = ZvdMessengerDetail::current_unix_seconds_safe();
        env.frag_index = static_cast<uint16_t>(idx);
        env.frag_total = static_cast<uint16_t>(frag_total);
        env.kind = kind;
        env.flags = 0x01u;
        env.body = (chunk > 0u) ? (data + offset) : nullptr;
        env.body_len = chunk;

        size_t packed_len = 0u;
        if (!zvd_messenger_pack_envelope(env, env_buf.data(), env_buf.size(), &packed_len)) {
            return false;
        }

        size_t img_len = 0u;
        if (!zvd_messenger_send_frame(
                session,
                env_buf.data(),
                packed_len,
                out_frames[idx],
                ZVD_MAX_FRAG_FRAME_BYTES,
                &img_len,
                nullptr)) {
            return false;
        }
        out_frame_sizes[idx] = img_len;
        ++(*out_produced_frames);
    }

    return true;
}

inline bool zvd_messenger_reassemble_fragment(
    ZvdMessengerInbox& inbox,
    const ZvdMessageEnvelope& env,
    const uint8_t* frag_body,
    size_t frag_body_len,
    size_t max_frag_body_bytes,
    uint8_t* out_full_msg,
    size_t out_full_cap,
    size_t* out_full_len,
    bool* out_is_complete
) noexcept {
    if (!out_full_len || !out_is_complete) return false;
    *out_full_len = 0u;
    *out_is_complete = false;

    if (env.frag_total == 0u || env.frag_index >= env.frag_total) return false;
    if (env.frag_total > ZVD_MAX_MESSAGE_FRAGMENTS) return false;
    if (frag_body_len > 0u && !frag_body) return false;

    ZvdMessageFragmentSlot* slot = nullptr;
    for (auto& s : inbox.slots) {
        if (s.active && s.msg_id == env.msg_id && s.sender_id == env.sender_id) {
            slot = &s;
            break;
        }
    }
    if (!slot) {
        for (auto& s : inbox.slots) {
            if (!s.active) {
                s.active = true;
                s.msg_id = env.msg_id;
                s.sender_id = env.sender_id;
                s.recipient_id = env.recipient_id;
                s.frag_total = env.frag_total;
                s.received_count = 0u;
                s.total_assembled_len = 0u;
                s.seen.fill(false);
                s.frag_sizes.fill(0u);
                slot = &s;
                break;
            }
        }
    }
    if (!slot || slot->frag_total != env.frag_total) return false;

    const size_t stride = (max_frag_body_bytes > 0u) ? max_frag_body_bytes : 256u;
    const size_t dst_off = static_cast<size_t>(env.frag_index) * stride;
    if (dst_off + frag_body_len > slot->buffer.size()) return false;

    if (!slot->seen[env.frag_index]) {
        if (frag_body_len > 0u) {
            std::memcpy(slot->buffer.data() + dst_off, frag_body, frag_body_len);
        }
        slot->seen[env.frag_index] = true;
        slot->frag_sizes[env.frag_index] = frag_body_len;
        ++slot->received_count;
    }

    if (slot->received_count == slot->frag_total) {
        size_t total = 0u;
        for (size_t i = 0u; i < slot->frag_total; ++i) {
            const size_t off = i * stride;
            const size_t sz = slot->frag_sizes[i];
            if (off + sz > total) total = off + sz;
        }
        if (total > out_full_cap || !out_full_msg) return false;
        std::memset(out_full_msg, 0, total);
        for (size_t i = 0u; i < slot->frag_total; ++i) {
            const size_t off = i * stride;
            const size_t sz = slot->frag_sizes[i];
            if (sz > 0u) {
                std::memcpy(out_full_msg + off, slot->buffer.data() + off, sz);
            }
        }
        *out_full_len = total;
        *out_is_complete = true;
        slot->active = false;
    }

    return true;
}
// =====================================================================
// 9.2 INTERACTIVE MENU (v35)
// =====================================================================

inline void zvd_messenger_print_menu(
    const ZvdMessengerSession& session,
    const ZvdMessengerInbox& inbox,
    std::ostream& os = std::cout
) {
    os << "\n============================================================\n";
    os << "  ZVD VISUAL MESSENGER v35 (13.11_visual_messenger_v35.hpp)\n";
    os << "============================================================\n";
    os << "  Subscriber: #" << session.sender_id << " -> #" << session.peer_id
       << " | Session: 0x" << std::hex << session.session_id << std::dec
       << " | Icosa Angle: " << session.key.normalized_angle() << " deg\n";
    os << "  Quant Mode: "
       << ((session.default_quant_mode == ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA)
               ? "FLOATING_COMMA (2..5)" : "STANDARD_P5 (5)")
       << " | FEC3X: " << (session.default_fec3x ? "ON" : "OFF")
       << " | Format: " << ((session.default_format == ZvdQrImageFormat::PGM_P5) ? "PGM_P5" : "BMP_24") << "\n";
    os << "  Sent: " << inbox.sent_count << " | Received: " << inbox.received_count
       << " | Next SEQ: " << session.next_frame_seq << "\n";
    os << "------------------------------------------------------------\n";
    os << "  [1] Configure subscribers, session, password & Icosa angle (0..359)\n";
    os << "  [2] Encode visual message frame (send frame)\n";
    os << "  [3] Decode visual message frame from peer\n";
    os << "  [4] Fragment long message into visual frames\n";
    os << "  [5] Toggle quantization mode (STANDARD_P5 / FLOATING_COMMA)\n";
    os << "  [6] Toggle FEC3X and image format (PGM_P5 / BMP_24)\n";
    os << "  [7] Print message log and session status\n";
    os << "  [0] Exit menu\n";
    os << "============================================================\n";
}

inline bool zvd_messenger_menu_dispatch(
    int choice,
    ZvdMessengerSession& session,
    ZvdMessengerInbox& inbox,
    std::string& password_storage,
    uint8_t* last_img_buf,
    size_t last_img_cap,
    size_t* last_img_len,
    std::istream& is = std::cin,
    std::ostream& os = std::cout
) {
    switch (choice) {
        case 1: {
            uint64_t new_sender = session.sender_id;
            uint64_t new_peer = session.peer_id;
            uint64_t new_sid = session.session_id;
            unsigned int new_angle = session.key.normalized_angle();
            std::string new_pw;

            os << "Enter Sender ID, Peer ID, Session ID (dec): ";
            if (!(is >> new_sender >> new_peer >> new_sid)) {
                is.clear();
                is.ignore(1024, '\n');
                os << "Invalid ID input.\n";
                return true;
            }
            os << "Enter Icosa angle (0..359): ";
            if (!(is >> new_angle)) {
                is.clear();
                is.ignore(1024, '\n');
                os << "Invalid angle input.\n";
                return true;
            }
            os << "Enter password (>= 16 chars, or '-' to keep current): ";
            if (!(is >> new_pw)) {
                is.clear();
                return true;
            }
            if (new_pw != "-") {
                if (new_pw.size() < 16u) {
                    os << "Password must be at least 16 characters long.\n";
                    return true;
                }
                password_storage = new_pw;
            }
            session.sender_id = new_sender;
            session.peer_id = new_peer;
            session.session_id = new_sid;
            session.key.password = password_storage;
            session.key.icosa_angle_deg = static_cast<uint16_t>(new_angle % 360u);
            os << "Session parameters updated.\n";
            return true;
        }
        case 2: {
            if (!last_img_buf || !last_img_len) {
                os << "Frame buffer is not configured.\n";
                return true;
            }
            os << "Enter message text: ";
            std::string text;
            if (!std::getline(is >> std::ws, text)) {
                is.clear();
                return true;
            }
            uint64_t used_seq = 0ULL;
            const uint64_t mid = static_cast<uint64_t>(inbox.sent_count + 1u);
            const bool ok = zvd_messenger_send_message_frame(
                session,
                session.peer_id,
                ZvdMessageKind::TEXT,
                reinterpret_cast<const uint8_t*>(text.data()),
                text.size(),
                mid,
                last_img_buf,
                last_img_cap,
                last_img_len,
                &used_seq
            );
            if (ok) {
                ++inbox.sent_count;
                inbox.record_event("OUT #" + std::to_string(used_seq) + ": " + text);
                os << "Frame encoded. SEQ=" << used_seq << ", bytes=" << *last_img_len << "\n";
            } else {
                os << "Failed to encode message frame.\n";
            }
            return true;
        }
        case 3: {
            if (!last_img_buf || !last_img_len || *last_img_len == 0u) {
                os << "No frame in buffer to decode.\n";
                return true;
            }
            static thread_local alignas(64) std::array<uint8_t, ZVD_MAX_MESSAGE_TEXT_CHARS * 4u> body_out{};
            ZvdMessageEnvelope env{};
            size_t body_len = 0u;
            uint64_t seq_id = 0ULL;

            const bool ok = zvd_messenger_recv_message_frame(
                session,
                last_img_buf,
                *last_img_len,
                env,
                body_out.data(),
                body_out.size(),
                &body_len,
                &seq_id
            );
            if (!ok) {
                os << "Decode or AEAD / session verification failed.\n";
                return true;
            }
            std::string msg_str(reinterpret_cast<const char*>(body_out.data()), body_len);
            ++inbox.received_count;
            inbox.record_event("IN #" + std::to_string(seq_id) + " from #" + std::to_string(env.sender_id) + ": " + msg_str);
            os << "Received from #" << env.sender_id << " (SEQ=" << seq_id << ", MSG_ID=" << env.msg_id << "): " << msg_str << "\n";
            return true;
        }
        case 4: {
            os << "Enter fragment size (bytes, e.g. 32): ";
            size_t chunk_sz = 32u;
            if (!(is >> chunk_sz) || chunk_sz == 0u) {
                is.clear();
                is.ignore(1024, '\n');
                os << "Invalid fragment size.\n";
                return true;
            }
            os << "Enter long message text: ";
            std::string long_text;
            if (!std::getline(is >> std::ws, long_text)) {
                is.clear();
                return true;
            }
            alignas(64) static thread_local uint8_t frag_frames[ZVD_MAX_MESSAGE_FRAGMENTS][ZVD_MAX_FRAG_FRAME_BYTES]{};
            alignas(64) static thread_local size_t frag_sizes[ZVD_MAX_MESSAGE_FRAGMENTS]{};

            size_t produced = 0u;
            const bool ok = zvd_messenger_fragment_and_encode(
                session,
                session.peer_id,
                ZvdMessageKind::TEXT,
                reinterpret_cast<const uint8_t*>(long_text.data()),
                long_text.size(),
                chunk_sz,
                static_cast<uint64_t>(inbox.sent_count + 100u),
                frag_frames,
                frag_sizes,
                ZVD_MAX_MESSAGE_FRAGMENTS,
                &produced
            );
            if (ok && produced > 0u) {
                inbox.sent_count += produced;
                if (last_img_buf && last_img_len && frag_sizes[0] <= last_img_cap) {
                    std::memcpy(last_img_buf, frag_frames[0], frag_sizes[0]);
                    *last_img_len = frag_sizes[0];
                }
                os << "Produced fragments: " << produced << " (first fragment loaded into active frame buffer).\n";
            } else {
                os << "Fragmentation failed.\n";
            }
            return true;
        }
        case 5: {
            if (session.default_quant_mode == ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA) {
                session.default_quant_mode = ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5;
                os << "Quantization mode switched to STANDARD_P5.\n";
            } else {
                session.default_quant_mode = ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA;
                os << "Quantization mode switched to FLOATING_COMMA.\n";
            }
            return true;
        }
        case 6: {
            session.default_fec3x = !session.default_fec3x;
            session.default_format = (session.default_format == ZvdQrImageFormat::PGM_P5)
                                       ? ZvdQrImageFormat::BMP_24
                                       : ZvdQrImageFormat::PGM_P5;
            os << "FEC3X=" << (session.default_fec3x ? "ON" : "OFF")
               << ", format=" << ((session.default_format == ZvdQrImageFormat::PGM_P5) ? "PGM_P5" : "BMP_24") << "\n";
            return true;
        }
        case 7: {
            os << "--- Message Log ---\n";
            for (size_t i = 0u; i < ZVD_MESSENGER_INBOX_SLOTS; ++i) {
                if (!inbox.history[i].empty()) {
                    os << "  " << inbox.history[i] << "\n";
                }
            }
            return true;
        }
        case 0:
            return false;
        default:
            os << "Unknown menu option.\n";
            return true;
    }
}

inline void zvd_messenger_run_menu_loop(
    ZvdMessengerSession& session,
    ZvdMessengerInbox& inbox,
    std::string& password_storage,
    uint8_t* frame_buf,
    size_t frame_cap,
    size_t* frame_len,
    std::istream& is = std::cin,
    std::ostream& os = std::cout
) {
    int choice = -1;
    while (!g_zvd_global_shutdown.load(std::memory_order_acquire)) {
        zvd_messenger_print_menu(session, inbox, os);
        os << "Choice: ";
        if (!(is >> choice)) {
            if (is.eof()) break;
            is.clear();
            is.ignore(1024, '\n');
            continue;
        }
        if (!zvd_messenger_menu_dispatch(choice, session, inbox, password_storage, frame_buf, frame_cap, frame_len, is, os)) {
            break;
        }
    }
}
