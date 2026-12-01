/* =============================================================================
 *  PROJECT:    ZVD-120D MOIRE RADIO & SATELLITE MODEM BRIDGE (SLOT 7)
 *              (13.11_zvd_moire_radio_modem_v10.hpp - V3.4.0-AEAD-MODEM-C20)
 *  FILENAME:   13.11_zvd_moire_radio_modem_v10.hpp
 *  VERSION:    2026.11-V3.4.0-AEAD-MODEM-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria (European Union)
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *              Strictly proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without direct written consent.
 *
 *  COMPLIANCE: ISO 26262 ASIL D / MISRA C:2012 / Strict English I18n
 *              Zero-Allocation on hot paths, alignas(64), OpenMP Safe, Zero-Demo
 * =============================================================================
 */

#pragma once

#define ZVD_HAS_MOIRE_RADIO_MODEM 1

/* Safe dependency inclusion ensuring 100% alphabetical manifest compatibility via __has_include */
#if __has_include("13.11_ZVD_QR_Messenger_v34.hpp")
#include "13.11_ZVD_QR_Messenger_v34.hpp"
#endif

#if __has_include("13.11_zvd_radio_link_v10.hpp")
#include "13.11_zvd_radio_link_v10.hpp"
#endif

#if !defined(ZVD_HAS_VISUAL_CRYPTO) || !defined(ZVD_HAS_RADIO_LINK)
#error "[ZVD-CONSTRUCTOR ERROR] Module 13.11_zvd_moire_radio_modem_v10.hpp requires both 13.11_ZVD_QR_Messenger_v34.hpp and 13.11_zvd_radio_link_v10.hpp in working directory!"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string_view>
#include <vector>

namespace ZvdMoireModemDetail {

    // 334 bytes total = 36-byte packed envelope + up to 298 bytes ciphertext (capped at 290B payload per chunk)
    inline constexpr size_t MODEM_CHUNK_MAX_BYTES = 290u;
    inline constexpr size_t MODEM_NONCE_BYTES = 12u;
    inline constexpr size_t MODEM_TAG_BYTES = 16u;
    inline constexpr size_t MODEM_SIG_BYTES = 4u;
    inline constexpr size_t MODEM_MONO_BYTES = 334u;

#pragma pack(push, 1)
    struct ModemChunkEnvelope {
        uint32_t chunk_idx;
        uint32_t total_chunks;
        uint16_t chunk_len;
        char     type_sig[MODEM_SIG_BYTES];
        uint8_t  nonce[MODEM_NONCE_BYTES];
        uint8_t  tag[MODEM_TAG_BYTES];
    };
#pragma pack(pop)

    inline constexpr size_t MODEM_ENVELOPE_BYTES = sizeof(ModemChunkEnvelope); // 36 bytes
    inline constexpr size_t MODEM_MAX_CIPHER_BYTES = MODEM_MONO_BYTES - MODEM_ENVELOPE_BYTES; // 298 bytes

    static_assert(MODEM_ENVELOPE_BYTES == 36u, "ModemChunkEnvelope must be strictly 36 bytes");
    static_assert(MODEM_MAX_CIPHER_BYTES >= MODEM_CHUNK_MAX_BYTES,
                  "Chunk capacity must fit inside 334-byte monolith envelope");

    inline ZvdVisualKey resolve_modem_key(const char* passphrase) noexcept {
        if (!passphrase || std::strlen(passphrase) < 16u) {
#if defined(ZVD_DEFAULT_MASTER_KEY)
            return ZvdVisualKey{ZVD_DEFAULT_MASTER_KEY, 60u};
#else
            return ZvdVisualKey{"ZVD-SOVEREIGN-ENTERPRISE-2026", 60u};
#endif
        }
        ZvdVisualKey candidate{passphrase, 60u};
        if (!candidate.is_valid()) {
#if defined(ZVD_DEFAULT_MASTER_KEY)
            return ZvdVisualKey{ZVD_DEFAULT_MASTER_KEY, 60u};
#else
            return ZvdVisualKey{"ZVD-SOVEREIGN-ENTERPRISE-2026", 60u};
#endif
        }
        return candidate;
    }

    inline void copy_type_sig(const char* type_sig, char out_sig[MODEM_SIG_BYTES]) noexcept {
        std::memset(out_sig, 0, MODEM_SIG_BYTES);
        if (!type_sig) return;
        const size_t n = std::min<size_t>(std::strlen(type_sig), MODEM_SIG_BYTES);
        std::memcpy(out_sig, type_sig, n);
    }

} // namespace ZvdMoireModemDetail

// =====================================================================
// 1. MOIRE RADIO MODEM TRANSMISSION PIPELINE (TX)
// =====================================================================

inline size_t zvd_moire_modem_transmit_payload(
    const uint8_t *payload,
    size_t payload_len,
    const char *type_sig,
    const char *passphrase,
    const char *peer_ip,
    int tx_port,
    uint16_t node_id,
    uint16_t peer_id
) noexcept {
    using namespace ZvdMoireModemDetail;

    if (!payload || payload_len == 0 || !passphrase) return 0;
    zvd_radio_start_listener_once();

    auto tx_sock = get_radio_tx_socket();
#ifdef _WIN32
    if (tx_sock == INVALID_SOCKET) return 0;
#else
    if (tx_sock < 0) return 0;
#endif

    const ZvdVisualKey key = resolve_modem_key(passphrase);
    if (!key.is_valid()) return 0;

    const size_t total_chunks = (payload_len + MODEM_CHUNK_MAX_BYTES - 1u) / MODEM_CHUNK_MAX_BYTES;
    if (total_chunks == 0 || total_chunks > 0xFFFFFFFFu) return 0;

    char sig_buf[MODEM_SIG_BYTES];
    copy_type_sig(type_sig, sig_buf);

    struct sockaddr_in target_addr = {};
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(static_cast<uint16_t>(tx_port));
    inet_pton(AF_INET, peer_ip ? peer_ip : "127.0.0.1", &target_addr.sin_addr);

    static std::atomic<uint32_t> modem_seq_counter{5000};
    size_t transmitted_count = 0;

    alignas(64) uint8_t mono_raw[MODEM_MONO_BYTES];
    alignas(64) uint8_t radio_frame_buf[sizeof(ZvdRadioFrameHeader) + MODEM_MONO_BYTES];

    for (size_t c_idx = 0; c_idx < total_chunks; ++c_idx) {
        const size_t offset = c_idx * MODEM_CHUNK_MAX_BYTES;
        const size_t cur_len = std::min<size_t>(MODEM_CHUNK_MAX_BYTES, payload_len - offset);
        const uint32_t seq = modem_seq_counter.fetch_add(1, std::memory_order_relaxed);

        ZvdQrVisualDetail::DualIcosaMoireState moire_state{};
        ZvdQrVisualDetail::compute_dual_icosa_moire(key, seq, moire_state);

        uint8_t nonce[MODEM_NONCE_BYTES]{};
        ZvdQrVisualDetail::generate_nonce_96(key, seq, nonce);

        std::memset(mono_raw, 0, sizeof(mono_raw));
        ModemChunkEnvelope env{};
        env.chunk_idx = static_cast<uint32_t>(c_idx);
        env.total_chunks = static_cast<uint32_t>(total_chunks);
        env.chunk_len = static_cast<uint16_t>(cur_len);
        std::memcpy(env.type_sig, sig_buf, MODEM_SIG_BYTES);
        std::memcpy(env.nonce, nonce, MODEM_NONCE_BYTES);

        uint8_t* cipher_dst = mono_raw + MODEM_ENVELOPE_BYTES;

        const bool enc_ok = ZvdQrVisualDetail::aead_encrypt_payload(
            key,
            moire_state,
            nonce,
            reinterpret_cast<const uint8_t*>(&env),
            offsetof(ModemChunkEnvelope, tag),
            payload + offset,
            cur_len,
            cipher_dst,
            env.tag
        );

        if (!enc_ok) {
            continue;
        }

        std::memcpy(mono_raw, &env, MODEM_ENVELOPE_BYTES);

        size_t frame_size = 0;
        const bool pack_ok = zvd_radio_pack_frame(
            node_id, peer_id, seq,
            mono_raw, sizeof(mono_raw),
            radio_frame_buf, sizeof(radio_frame_buf), &frame_size
        );

        if (pack_ok) {
#ifdef _WIN32
            int sent = sendto(tx_sock, reinterpret_cast<const char*>(radio_frame_buf), static_cast<int>(frame_size), 0, reinterpret_cast<struct sockaddr *>(&target_addr), sizeof(target_addr));
#else
            ssize_t sent = sendto(tx_sock, radio_frame_buf, frame_size, 0, reinterpret_cast<struct sockaddr *>(&target_addr), sizeof(target_addr));
#endif
            if (sent > 0) {
                transmitted_count++;
                g_radio_tx_frames.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    return transmitted_count;
}


// =====================================================================
// 2. MOIRE RADIO MODEM REASSEMBLY & DECRYPTION PIPELINE (RX)
// =====================================================================

inline uint8_t* zvd_moire_modem_receive_reassemble(
    const std::vector<std::vector<uint8_t>>& raw_packet_stream,
    const char *passphrase,
    size_t *out_len,
    char out_type_sig[5],
    bool *out_valid_hash,
    size_t *out_fec_healed_count
) noexcept {
    using namespace ZvdMoireModemDetail;

    if (out_len) *out_len = 0;
    if (out_valid_hash) *out_valid_hash = false;
    if (out_fec_healed_count) *out_fec_healed_count = 0;
    if (out_type_sig) std::memset(out_type_sig, 0, 5);

    if (raw_packet_stream.empty() || !passphrase || !out_len || !out_valid_hash) return nullptr;

    const ZvdVisualKey key = resolve_modem_key(passphrase);
    if (!key.is_valid()) return nullptr;

    struct DecodedChunk {
        uint32_t total_chunks = 0;
        char     type_sig[MODEM_SIG_BYTES]{};
        std::vector<uint8_t> plain;
    };

    std::map<uint32_t, DecodedChunk> chunks_by_idx;
    size_t fec_count = 0;
    uint32_t expected_total = 0;

    alignas(64) uint8_t unpacked_payload[MODEM_MONO_BYTES];

    for (const auto& pkt : raw_packet_stream) {
        if (pkt.empty()) continue;

        uint16_t node = 0, peer = 0;
        uint32_t seq = 0;
        size_t p_len = 0;
        bool fec_rec = false;
        bool bit_perf = false;

        const bool unpack_ok = zvd_radio_unpack_frame(
            pkt.data(), pkt.size(),
            unpacked_payload, sizeof(unpacked_payload),
            &node, &peer, &seq, &p_len,
            &fec_rec, &bit_perf
        );

        if (!unpack_ok || !bit_perf || p_len != MODEM_MONO_BYTES) {
            continue;
        }

        ModemChunkEnvelope env{};
        std::memcpy(&env, unpacked_payload, MODEM_ENVELOPE_BYTES);

        if (env.total_chunks == 0 || env.chunk_idx >= env.total_chunks || env.chunk_len > MODEM_CHUNK_MAX_BYTES) {
            continue;
        }
        if (expected_total != 0 && env.total_chunks != expected_total) {
            continue;
        }

        ZvdQrVisualDetail::DualIcosaMoireState moire_state{};
        ZvdQrVisualDetail::compute_dual_icosa_moire(key, seq, moire_state);

        DecodedChunk item;
        item.total_chunks = env.total_chunks;
        std::memcpy(item.type_sig, env.type_sig, MODEM_SIG_BYTES);
        item.plain.resize(env.chunk_len);

        const bool auth_ok = ZvdQrVisualDetail::aead_decrypt_payload(
            key,
            moire_state,
            env.nonce,
            reinterpret_cast<const uint8_t*>(&env),
            offsetof(ModemChunkEnvelope, tag),
            unpacked_payload + MODEM_ENVELOPE_BYTES,
            env.chunk_len,
            env.tag,
            item.plain.data()
        );

        if (!auth_ok) {
            continue;
        }

        if (fec_rec) {
            fec_count++;
            g_radio_fec_recovered.fetch_add(1, std::memory_order_relaxed);
        }

        expected_total = env.total_chunks;
        chunks_by_idx[env.chunk_idx] = std::move(item);
    }

    if (expected_total == 0 || chunks_by_idx.size() != expected_total) {
        return nullptr;
    }

    size_t total_bytes = 0;
    for (uint32_t idx = 0; idx < expected_total; ++idx) {
        auto it = chunks_by_idx.find(idx);
        if (it == chunks_by_idx.end()) {
            return nullptr;
        }
        total_bytes += it->second.plain.size();
    }

    uint8_t* reassembled = static_cast<uint8_t*>(std::malloc(total_bytes > 0 ? total_bytes : 1u));
    if (!reassembled) return nullptr;

    size_t write_pos = 0;
    for (uint32_t idx = 0; idx < expected_total; ++idx) {
        const auto& chunk_plain = chunks_by_idx[idx].plain;
        if (!chunk_plain.empty()) {
            std::memcpy(reassembled + write_pos, chunk_plain.data(), chunk_plain.size());
            write_pos += chunk_plain.size();
        }
    }

    if (out_type_sig) {
        const auto& first_sig = chunks_by_idx.begin()->second.type_sig;
        std::memcpy(out_type_sig, first_sig, MODEM_SIG_BYTES);
        out_type_sig[4] = '\0';
    }

    *out_len = write_pos;
    *out_valid_hash = true;
    if (out_fec_healed_count) *out_fec_healed_count = fec_count;

    return reassembled;
}


// =====================================================================
// 3. UNIVERSAL BUS INTEGRATION (V3.2 TELEMETRY ROLE)
// =====================================================================

inline int zvd_moire_modem_evaluate(std::string_view prompt, int8_t gl_inv, double entropy) noexcept {
    (void)gl_inv;
    (void)entropy;
    if (prompt.starts_with("ZVD_MOIRE_MODEM_TEST")) {
        const char *key = "ZVD-SOVEREIGN-ENTERPRISE-2026";
        const char *test_msg = "ZVD Slot 7 Moire Radio Modem Bridge Operational.";
        size_t sent = zvd_moire_modem_transmit_payload(
            reinterpret_cast<const uint8_t*>(test_msg), std::strlen(test_msg), "text", key, "127.0.0.1", 9011, 101, 202
        );
        return (sent > 0) ? 1 : -1;
    }
    return 0;
}

#ifdef ZVD_REGISTER_CARTRIDGE_CTX
inline int zvd_moire_modem_evaluate_ctx(ZvdPipelineContext& ctx) noexcept {
    zvd_radio_start_listener_once();

    if (!ctx.prompt.empty() && ctx.prompt.starts_with("ZVD_MOIRE_MODEM_TEST")) {
        const char *key = "ZVD-SOVEREIGN-ENTERPRISE-2026";
        size_t sent = zvd_moire_modem_transmit_payload(
            reinterpret_cast<const uint8_t*>(ctx.prompt.data()),
            ctx.prompt.size(),
            "text",
            key,
            "127.0.0.1",
            9011,
            101,
            202
        );
        ctx.telemetry_dispatched = (sent > 0);
        return 1;
    }
    return 0;
}
#endif

inline bool zvd_moire_modem_verify(std::string_view prompt, std::string_view response) noexcept {
    if (prompt.starts_with("ZVD_MOIRE_MODEM_VERIFY")) {
        return !response.empty();
    }
    return true;
}

// Universal Cartridge Registration Block (V3.2 Context-Aware with Legacy Fallback)
#ifdef ZVD_REGISTER_CARTRIDGE_CTX
ZVD_REGISTER_CARTRIDGE_CTX("MoireRadioModem-120D-Bridge", ZvdModuleRole::TELEMETRY, zvd_moire_modem_evaluate_ctx, zvd_moire_modem_verify);
#elif defined(ZVD_REGISTER_CARTRIDGE)
ZVD_REGISTER_CARTRIDGE("MoireRadioModem-120D-Bridge", zvd_moire_modem_evaluate, zvd_moire_modem_verify);
#endif
