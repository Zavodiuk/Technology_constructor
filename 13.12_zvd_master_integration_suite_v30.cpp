/* =============================================================================
 *  PROJECT:    ZVD-120D MASTER INTEGRATION SUITE (PRODUCTION READY)
 *              (13.12_zvd_master_integration_suite_v30.cpp - V30.6-13.12-BOXED-C20)
 *  FILENAME:   13.12_zvd_master_integration_suite_v30.cpp
 *  VERSION:    2026.12-V30.6-13.12-BOXED-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * ============================================================================= */

/* ---------------------------------------------------------------------
 * SECTION 0: AUTHOR HEADER, C++20 HEADERS, SHUTDOWN STATE & PORTABILITY
 * --------------------------------------------------------------------- */

#include <atomic>
#include <chrono>
#include <cinttypes>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#endif

#ifndef ZVD_DATACENTER_CORE_IMPL_INCLUDED
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#ifndef restrict
#define restrict __restrict
#endif
#elif !defined(restrict) && !defined(__cplusplus)
#define restrict restrict
#elif defined(__cplusplus) && !defined(restrict)
#if defined(__GNUC__) || defined(__clang__)
#define restrict __restrict__
#else
#define restrict
#endif
#endif

extern "C" {
std::atomic<bool> g_zvd_global_shutdown{false};
}

namespace zvd::suite30 {

inline void zvd_signal_handler(int /*signum*/) noexcept {
    g_zvd_global_shutdown.store(true, std::memory_order_release);
}

inline bool zvd_is_shutdown_requested() noexcept {
    return g_zvd_global_shutdown.load(std::memory_order_acquire);
}

} // namespace zvd::suite30
/* ---------------------------------------------------------------------
 * SECTION 1: CORE TRIAD 13.12 & PLUGIN BUS (13.11 / 13.12)
 * --------------------------------------------------------------------- */

#if defined(__has_include)
#if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
#define ZVD_HAS_DATACENTER_CORE 1
#include "13.12_zvd_datacenter_node_v28_lite.c"
#else
#define ZVD_HAS_DATACENTER_CORE 0
#endif

#if __has_include("13.12_zvd_spherical_router_v32.hpp")
#include "13.12_zvd_spherical_router_v32.hpp"
#define ZVD_HAS_SPHERICAL_ROUTER 1
#define ZVD_HAS_SPHERICAL_ROUTER_V32 1
#else
#define ZVD_HAS_SPHERICAL_ROUTER 0
#define ZVD_HAS_SPHERICAL_ROUTER_V32 0
#endif

#if __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
#include "13.12_zvd_nested_storage_codec_v32.hpp"
#define ZVD_HAS_NESTED_STORAGE_CODEC 1
#define ZVD_HAS_NESTED_CODEC_V32 1
#define ZVD_HAS_NESTED_CODEC_MODULE 1
#else
#define ZVD_HAS_NESTED_STORAGE_CODEC 0
#define ZVD_HAS_NESTED_CODEC_V32 0
#define ZVD_HAS_NESTED_CODEC_MODULE 0
#endif
#else
#define ZVD_HAS_DATACENTER_CORE 0
#define ZVD_HAS_SPHERICAL_ROUTER 0
#define ZVD_HAS_SPHERICAL_ROUTER_V32 0
#define ZVD_HAS_NESTED_STORAGE_CODEC 0
#define ZVD_HAS_NESTED_CODEC_V32 0
#define ZVD_HAS_NESTED_CODEC_MODULE 0
#endif

#if ZVD_HAS_DATACENTER_CORE
static_assert(sizeof(ZVD_Monolith334) == 334u, "ZVD_Monolith334 must be exactly 334 bytes");
static_assert(ZVD_DIM_120 == 120, "ZVD_DIM_120 must equal 120");
#endif

#if defined(__has_include) && __has_include("13.11_zvd_ddos_aegis_v30.hpp")
#define ZVD_PLUGIN_DETECTED_DDOS_AEGIS_V30 true
#else
#define ZVD_PLUGIN_DETECTED_DDOS_AEGIS_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_cognitive_theatre.hpp")
#define ZVD_PLUGIN_DETECTED_COGNITIVE_THEATRE true
#else
#define ZVD_PLUGIN_DETECTED_COGNITIVE_THEATRE false
#endif

#if defined(__has_include) && __has_include("13.11_ZVD_QR_Messenger_v34.hpp")
#define ZVD_PLUGIN_DETECTED_QR_MESSENGER_V34 true
#else
#define ZVD_PLUGIN_DETECTED_QR_MESSENGER_V34 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_moire_radio_modem_v10.hpp")
#define ZVD_PLUGIN_DETECTED_MOIRE_RADIO_MODEM_V10 true
#else
#define ZVD_PLUGIN_DETECTED_MOIRE_RADIO_MODEM_V10 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_turbo_optic_v30.hpp")
#define ZVD_PLUGIN_DETECTED_TURBO_OPTIC_V30 true
#else
#define ZVD_PLUGIN_DETECTED_TURBO_OPTIC_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_android_mobile_accel_v30.hpp")
#define ZVD_PLUGIN_DETECTED_ANDROID_MOBILE_ACCEL_V30 true
#else
#define ZVD_PLUGIN_DETECTED_ANDROID_MOBILE_ACCEL_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_apple_silicon_accel_v30.hpp")
#define ZVD_PLUGIN_DETECTED_APPLE_SILICON_ACCEL_V30 true
#else
#define ZVD_PLUGIN_DETECTED_APPLE_SILICON_ACCEL_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_chromeos_web_accel_v30.hpp")
#define ZVD_PLUGIN_DETECTED_CHROMEOS_WEB_ACCEL_V30 true
#else
#define ZVD_PLUGIN_DETECTED_CHROMEOS_WEB_ACCEL_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_windows_desktop_accel_v30.hpp")
#define ZVD_PLUGIN_DETECTED_WINDOWS_DESKTOP_ACCEL_V30 true
#else
#define ZVD_PLUGIN_DETECTED_WINDOWS_DESKTOP_ACCEL_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_aero_jet_fadec_v30.hpp")
#define ZVD_PLUGIN_DETECTED_AERO_JET_FADEC_V30 true
#else
#define ZVD_PLUGIN_DETECTED_AERO_JET_FADEC_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_ev_inverter_v30.hpp")
#define ZVD_PLUGIN_DETECTED_EV_INVERTER_V30 true
#else
#define ZVD_PLUGIN_DETECTED_EV_INVERTER_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_quant_financial_arbiter_v30.hpp")
#define ZVD_PLUGIN_DETECTED_QUANT_FINANCIAL_ARBITER_V30 true
#else
#define ZVD_PLUGIN_DETECTED_QUANT_FINANCIAL_ARBITER_V30 false
#endif

#if defined(__has_include) && __has_include("13.11_zvd_industry_bridge_v33.hpp")
#define ZVD_PLUGIN_DETECTED_INDUSTRY_BRIDGE_V33 true
#else
#define ZVD_PLUGIN_DETECTED_INDUSTRY_BRIDGE_V33 false
#endif

namespace zvd::suite30 {

struct PluginDescriptor {
    const char *header_name;
    const char *module_id;
    bool detected;
};

inline PluginDescriptor ZVD_PLUGIN_REGISTRY[] = {
    PluginDescriptor{ "13.11_zvd_ddos_aegis_v30.hpp", "DDOS_AEGIS_V30", ZVD_PLUGIN_DETECTED_DDOS_AEGIS_V30 },
    PluginDescriptor{ "13.11_zvd_cognitive_theatre.hpp", "COGNITIVE_THEATRE", ZVD_PLUGIN_DETECTED_COGNITIVE_THEATRE },
    PluginDescriptor{ "13.11_ZVD_QR_Messenger_v34.hpp", "QR_MESSENGER_V34", ZVD_PLUGIN_DETECTED_QR_MESSENGER_V34 },
    PluginDescriptor{ "13.11_zvd_moire_radio_modem_v10.hpp", "MOIRE_RADIO_MODEM_V10", ZVD_PLUGIN_DETECTED_MOIRE_RADIO_MODEM_V10 },
    PluginDescriptor{ "13.11_zvd_turbo_optic_v30.hpp", "TURBO_OPTIC_V30", ZVD_PLUGIN_DETECTED_TURBO_OPTIC_V30 },
    PluginDescriptor{ "13.11_zvd_android_mobile_accel_v30.hpp", "ANDROID_MOBILE_ACCEL_V30", ZVD_PLUGIN_DETECTED_ANDROID_MOBILE_ACCEL_V30 },
    PluginDescriptor{ "13.11_zvd_apple_silicon_accel_v30.hpp", "APPLE_SILICON_ACCEL_V30", ZVD_PLUGIN_DETECTED_APPLE_SILICON_ACCEL_V30 },
    PluginDescriptor{ "13.11_zvd_chromeos_web_accel_v30.hpp", "CHROMEOS_WEB_ACCEL_V30", ZVD_PLUGIN_DETECTED_CHROMEOS_WEB_ACCEL_V30 },
    PluginDescriptor{ "13.11_zvd_windows_desktop_accel_v30.hpp", "WINDOWS_DESKTOP_ACCEL_V30", ZVD_PLUGIN_DETECTED_WINDOWS_DESKTOP_ACCEL_V30 },
    PluginDescriptor{ "13.11_zvd_aero_jet_fadec_v30.hpp", "AERO_JET_FADEC_V30", ZVD_PLUGIN_DETECTED_AERO_JET_FADEC_V30 },
    PluginDescriptor{ "13.11_zvd_ev_inverter_v30.hpp", "EV_INVERTER_V30", ZVD_PLUGIN_DETECTED_EV_INVERTER_V30 },
    PluginDescriptor{ "13.11_zvd_quant_financial_arbiter_v30.hpp", "QUANT_FINANCIAL_ARBITER_V30", ZVD_PLUGIN_DETECTED_QUANT_FINANCIAL_ARBITER_V30 },
    PluginDescriptor{ "13.11_zvd_industry_bridge_v33.hpp", "INDUSTRY_BRIDGE_V33", ZVD_PLUGIN_DETECTED_INDUSTRY_BRIDGE_V33 },
};

constexpr std::size_t ZVD_PLUGIN_REGISTRY_COUNT =
    sizeof(ZVD_PLUGIN_REGISTRY) / sizeof(ZVD_PLUGIN_REGISTRY[0]);

inline std::size_t zvd_count_detected_plugins() noexcept {
    std::size_t found = 0u;
    for (std::size_t i = 0u; i < ZVD_PLUGIN_REGISTRY_COUNT; ++i) {
        if (ZVD_PLUGIN_REGISTRY[i].detected) {
            ++found;
        }
    }
    return found;
}

} // namespace zvd::suite30
/* ---------------------------------------------------------------------
 * SECTION 2: 4-MODULE MANIFEST, HOST DETECTION & CLI PARSER
 * --------------------------------------------------------------------- */

namespace zvd::suite30 {

enum class CliMode {
    SelfTest,
    Seal,
    Unseal,
    Plugins,
    Help,
    Invalid
};

struct ModuleManifestEntry {
    const char *role_name;
    const char *file_name;
    bool present;
};

struct HostEnvironmentInfo {
    const char *os_name;
    unsigned int hw_threads;
    int omp_max_threads;
};

struct CliOptions {
    CliMode mode{CliMode::SelfTest};
    std::string input_path;
    std::string output_path;
    std::string passphrase;
    bool has_passphrase{false};
    std::string error_message;
};

inline constexpr ModuleManifestEntry ZVD_CORE_MANIFEST[] = {
    { "DATACENTER_CORE_NODE", "13.12_zvd_datacenter_node_v28_lite.c", (ZVD_HAS_DATACENTER_CORE != 0) },
    { "SPHERICAL_ROUTER_120D", "13.12_zvd_spherical_router_v32.hpp", (ZVD_HAS_SPHERICAL_ROUTER != 0) },
    { "NESTED_STORAGE_CODEC", "13.12_zvd_nested_storage_codec_v32.hpp", (ZVD_HAS_NESTED_STORAGE_CODEC != 0) },
    { "MASTER_ORCHESTRATOR_V30", "13.12_zvd_master_integration_suite_v30.cpp", true },
};

inline constexpr std::size_t ZVD_CORE_MANIFEST_COUNT =
    sizeof(ZVD_CORE_MANIFEST) / sizeof(ZVD_CORE_MANIFEST[0]);

inline const char *zvd_detect_os_name() noexcept {
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS/iOS";
#elif defined(__ANDROID__)
    return "Android";
#elif defined(__linux__)
    return "Linux";
#else
    return "Unknown";
#endif
}

inline HostEnvironmentInfo zvd_detect_host_environment() noexcept {
    HostEnvironmentInfo info{};
    info.os_name = zvd_detect_os_name();
    info.hw_threads = std::thread::hardware_concurrency();
#ifdef _OPENMP
    info.omp_max_threads = omp_get_max_threads();
#else
    info.omp_max_threads = 1;
#endif
    return info;
}

inline void zvd_print_cli_help(std::ostream &os) {
    os << "Usage:\n"
       << "  zvd_master_integration_suite_v30 [--selftest]\n"
       << "  zvd_master_integration_suite_v30 --seal <in_file> <out_zvdm> [passphrase]\n"
       << "  zvd_master_integration_suite_v30 --unseal <in_zvdm> <out_file> [passphrase]\n"
       << "  zvd_master_integration_suite_v30 --plugins\n"
       << "  zvd_master_integration_suite_v30 --help | -h\n";
}

inline void zvd_print_plugins_registry(std::ostream &os) {
    os << "=== ZVD 13.11 / 13.12 PLUGIN BUS REGISTRY ===\n";
    for (std::size_t i = 0u; i < ZVD_PLUGIN_REGISTRY_COUNT; ++i) {
        const auto &p = ZVD_PLUGIN_REGISTRY[i];
        os << "  [" << (p.detected ? "DETECTED" : "NOT_PRESENT") << "] "
           << p.module_id << " (" << p.header_name << ")\n";
    }
    os << "Detected plugins: " << zvd_count_detected_plugins()
       << " / " << ZVD_PLUGIN_REGISTRY_COUNT << "\n";
}

inline CliOptions zvd_parse_cli(int argc, char **argv) {
    CliOptions opts{};
    if (argc <= 1 || argv == nullptr) {
        opts.mode = CliMode::SelfTest;
        return opts;
    }

    std::string arg1 = argv[1] ? argv[1] : "";
    if (arg1 == "--selftest") {
        if (argc != 2) {
            opts.mode = CliMode::Invalid;
            opts.error_message = "--selftest does not accept positional arguments";
        } else {
            opts.mode = CliMode::SelfTest;
        }
        return opts;
    }

    if (arg1 == "--plugins") {
        if (argc != 2) {
            opts.mode = CliMode::Invalid;
            opts.error_message = "--plugins does not accept positional arguments";
        } else {
            opts.mode = CliMode::Plugins;
        }
        return opts;
    }

    if (arg1 == "--help" || arg1 == "-h") {
        opts.mode = CliMode::Help;
        return opts;
    }

    if (arg1 == "--seal" || arg1 == "--unseal") {
        if (argc < 4 || argc > 5) {
            opts.mode = CliMode::Invalid;
            opts.error_message = arg1 + " requires <in_file> <out_file> [passphrase]";
            return opts;
        }
        if (!argv[2] || !argv[3] || argv[2][0] == '\0' || argv[3][0] == '\0') {
            opts.mode = CliMode::Invalid;
            opts.error_message = "Input and output file paths must be non-empty";
            return opts;
        }
        opts.mode = (arg1 == "--seal") ? CliMode::Seal : CliMode::Unseal;
        opts.input_path = argv[2];
        opts.output_path = argv[3];
        if (argc == 5 && argv[4] != nullptr) {
            opts.passphrase = argv[4];
            opts.has_passphrase = true;
        }
        return opts;
    }

    opts.mode = CliMode::Invalid;
    opts.error_message = "Unknown option: " + arg1;
    return opts;
}

} // namespace zvd::suite30
/* ---------------------------------------------------------------------
 * SECTION 3: ASIL-D SAFETY VETO & 4-LOOP END-TO-END SELF-TEST
 * --------------------------------------------------------------------- */
/* ---------------------------------------------------------------------
 * SECTION 3: ASIL-D SAFETY VETO & 4-LOOP END-TO-END SELF-TEST
 * --------------------------------------------------------------------- */

namespace zvd::suite30 {

enum class AsilDState {
    Standby,
    Anomaly
};

struct AsilDInterlockResult {
    bool passed{false};
    const char *status_label{"VETO ENGAGED"};
    double anomaly_score{0.0};
};

inline AsilDInterlockResult zvd_evaluate_asil_d_interlock(AsilDState state, double observed_drift) noexcept {
    AsilDInterlockResult res{};
    double clamped_drift = observed_drift;
    if (clamped_drift < 0.0) clamped_drift = -clamped_drift;
    res.anomaly_score = clamped_drift;

    if (state == AsilDState::Standby && clamped_drift < 0.25 && !zvd_is_shutdown_requested()) {
        res.passed = true;
        res.status_label = "OK";
        return res;
    }

    res.passed = false;
    res.status_label = "VETO ENGAGED";
    return res;
}

inline bool zvd_verify_asil_d_interlock(std::ostream &os) {
    AsilDInterlockResult standby_res = zvd_evaluate_asil_d_interlock(AsilDState::Standby, 0.01);
    AsilDInterlockResult anomaly_res = zvd_evaluate_asil_d_interlock(AsilDState::Anomaly, 0.95);

    bool standby_ok = standby_res.passed && (std::strcmp(standby_res.status_label, "OK") == 0);
    bool anomaly_vetoed = (!anomaly_res.passed) && (std::strcmp(anomaly_res.status_label, "VETO ENGAGED") == 0);

    os << "[ASIL-D] STANDBY -> " << standby_res.status_label
       << " | ANOMALY -> " << anomaly_res.status_label << "\n";

    return standby_ok && anomaly_vetoed;
}

inline bool zvd_run_4loop_selftest(std::ostream &os) {
    if (!zvd_verify_asil_d_interlock(os)) {
        os << "[SELFTEST] FAIL: ASIL-D interlock check failed\n";
        return false;
    }

#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_SPHERICAL_ROUTER || !ZVD_HAS_NESTED_STORAGE_CODEC
    os << "[SELFTEST] FAIL: One or more core triad headers are missing\n";
    return false;
#else
    const char *passphrase = "ZVD-120D-SUITE-V30-BOXED-KEY";
    const uint16_t src_rack = 101u;
    const uint16_t dst_rack = 202u;

    std::vector<uint8_t> payload(180000u);
    for (std::size_t i = 0u; i < payload.size(); ++i) {
        payload[i] = static_cast<uint8_t>(((i * 37u) + ((i >> 3) * 13u) + 7u) & 0xFFu);
    }

    /* Loop 1: Node ingestion -> 334B ZVD_Monolith334 */
    ZVD_BiCore120D core{};
    zvd_bicore_init_from_key(&core, 0, passphrase);
    ZVD_DatacenterPacket pkt{};
    std::memset(&pkt, 0, sizeof(pkt));
    if (!zvd_node_ingest_monolith_only(payload.data(), payload.size(), &core, &pkt)) {
        os << "[LOOP-1 NODE] FAIL: zvd_node_ingest_monolith_only returned false\n";
        return false;
    }
    os << "[LOOP-1 NODE] OK: monolith334 size=" << sizeof(pkt.monolith)
       << "B lock=" << static_cast<unsigned>(pkt.resonance_lock) << "\n";

    /* Loop 2: Spherical router -> sector_id < 120 */
    const uint64_t mono_hash = zvd_fast_hash64(payload.data(), payload.size());
    ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(pkt.monolith, mono_hash);
    if (coord.sector_id >= 120u) {
        os << "[LOOP-2 ROUTER] FAIL: sector_id out of range (" << coord.sector_id << ")\n";
        return false;
    }
    os << "[LOOP-2 ROUTER] OK: sector_id=" << coord.sector_id << " (< 120)\n";

    /* Loop 3: Huygens ZVDM stream + LGZ 3-4-5 + 1-byte tamper detection */
    std::size_t stream_cap = sizeof(ZVD_OpticStreamHeader) +
                             (((payload.size() + 65535u) >> 16) *
                              (sizeof(ZVD_OpticDatacenterHeader) + (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES)) +
                             4096u;
    std::vector<uint8_t> stream_buf(stream_cap, 0u);
    std::size_t stream_sz = 0u;
    ZVD_Monolith334 root_mono{};
    if (!zvd_optic_stream_pack(src_rack, dst_rack, payload.data(), payload.size(),
                               passphrase, stream_buf.data(), stream_buf.size(),
                               &stream_sz, &root_mono)) {
        os << "[LOOP-3 STREAM] FAIL: zvd_optic_stream_pack failed\n";
        return false;
    }

    std::vector<uint8_t> restored(payload.size(), 0u);
    std::size_t restored_len = 0u;
    bool bit_perfect = false;
    if (!zvd_optic_stream_unpack(stream_buf.data(), stream_sz, src_rack, dst_rack,
                                 passphrase, restored.data(), restored.size(),
                                 &restored_len, &bit_perfect)) {
        os << "[LOOP-3 STREAM] FAIL: zvd_optic_stream_unpack failed\n";
        return false;
    }
    if (!bit_perfect || restored_len != payload.size() ||
        std::memcmp(payload.data(), restored.data(), payload.size()) != 0) {
        os << "[LOOP-3 STREAM] FAIL: stream roundtrip not BIT-PERFECT\n";
        return false;
    }

    std::vector<uint8_t> tampered = stream_buf;
    std::size_t flip_pos = (stream_sz > sizeof(ZVD_OpticStreamHeader) + 8u)
        ? (stream_sz - 4u)
        : (stream_sz - 1u);
    tampered[flip_pos] ^= 0x01u;

    std::vector<uint8_t> tampered_out(payload.size(), 0u);
    std::size_t tampered_len = 0u;
    bool tampered_perfect = true;
    bool tamper_unpack_ok = zvd_optic_stream_unpack(
        tampered.data(), stream_sz, src_rack, dst_rack,
        passphrase, tampered_out.data(), tampered_out.size(),
        &tampered_len, &tampered_perfect
    );
    bool tamper_detected = (!tamper_unpack_ok) || (!tampered_perfect) ||
                           (std::memcmp(payload.data(), tampered_out.data(), payload.size()) != 0);
    if (!tamper_detected) {
        os << "[LOOP-3 STREAM] FAIL: 1-byte tamper was not detected\n";
        return false;
    }
    os << "[LOOP-3 STREAM] OK: BIT-PERFECT (" << stream_sz << "B) | tamper=DETECTED\n";

    /* Loop 4: Nested .zvd3 codec (STELLA_8_VERT and EDGE12_TETRA) */
    std::vector<uint8_t> macro_payload(512u);
    for (std::size_t i = 0u; i < macro_payload.size(); ++i) {
        macro_payload[i] = static_cast<uint8_t>(((i * 19u) + 5u) & 0xFFu);
    }

    static MacroCellWorkspace ws_stella{};
    if (!zvd_nested_encode_macro_cell(macro_payload.data(), macro_payload.size(),
                                      passphrase, ZvdCodecTopologyMode::STELLA_8_VERT, ws_stella)) {
        os << "[LOOP-4 NESTED] FAIL: STELLA_8_VERT encode failed\n";
        return false;
    }
    std::vector<uint8_t> stella_dec(macro_payload.size(), 0u);
    std::size_t stella_dec_sz = 0u;
    bool stella_perfect = false;
    if (!zvd_nested_decode_macro_cell(ws_stella, passphrase,
                                      stella_dec.data(), stella_dec.size(),
                                      &stella_dec_sz, &stella_perfect) ||
        !stella_perfect || stella_dec_sz != macro_payload.size() ||
        std::memcmp(macro_payload.data(), stella_dec.data(), macro_payload.size()) != 0) {
        os << "[LOOP-4 NESTED] FAIL: STELLA_8_VERT decode mismatch\n";
        return false;
    }

    static MacroCellWorkspace ws_edge12{};
    if (!zvd_nested_encode_macro_cell(macro_payload.data(), macro_payload.size(),
                                      passphrase, ZvdCodecTopologyMode::EDGE12_TETRA, ws_edge12)) {
        os << "[LOOP-4 NESTED] FAIL: EDGE12_TETRA encode failed\n";
        return false;
    }
    std::vector<uint8_t> edge12_dec(macro_payload.size(), 0u);
    std::size_t edge12_dec_sz = 0u;
    bool edge12_perfect = false;
    if (!zvd_nested_decode_macro_cell(ws_edge12, passphrase,
                                      edge12_dec.data(), edge12_dec.size(),
                                      &edge12_dec_sz, &edge12_perfect) ||
        !edge12_perfect || edge12_dec_sz != macro_payload.size() ||
        std::memcmp(macro_payload.data(), edge12_dec.data(), macro_payload.size()) != 0) {
        os << "[LOOP-4 NESTED] FAIL: EDGE12_TETRA decode mismatch\n";
        return false;
    }

    os << "[LOOP-4 NESTED] OK: STELLA_8_VERT & EDGE12_TETRA bit-perfect verified\n";
    return true;
#endif
}

} // namespace zvd::suite30
/* ---------------------------------------------------------------------
 * SECTION 4: BOXED FILE ENGINE (--seal / --unseal)
 * --------------------------------------------------------------------- */

namespace zvd::suite30 {

inline bool zvd_read_binary_file(const std::filesystem::path &path,
                                 std::vector<uint8_t> &out_data,
                                 std::ostream &err_os) {
    out_data.clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        err_os << "[FILE] Input file does not exist: " << path.string() << "\n";
        return false;
    }
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        err_os << "[FILE] Input path is not a regular file: " << path.string() << "\n";
        return false;
    }

    const auto file_sz = std::filesystem::file_size(path, ec);
    if (ec) {
        err_os << "[FILE] Failed to query size of: " << path.string() << "\n";
        return false;
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        err_os << "[FILE] Failed to open for reading: " << path.string() << "\n";
        return false;
    }

    if (file_sz > 0u) {
        out_data.resize(static_cast<std::size_t>(file_sz));
        ifs.read(reinterpret_cast<char *>(out_data.data()),
                 static_cast<std::streamsize>(file_sz));
        if (!ifs) {
            err_os << "[FILE] Short or failed read on: " << path.string() << "\n";
            return false;
        }
    }
    return true;
}

inline bool zvd_write_binary_file(const std::filesystem::path &path,
                                  const uint8_t *data,
                                  std::size_t size,
                                  std::ostream &err_os) {
    std::error_code ec;
    const auto parent = path.parent_path();
    if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
        std::filesystem::create_directories(parent, ec);
    }

    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        err_os << "[FILE] Failed to open for writing: " << path.string() << "\n";
        return false;
    }

    if (size > 0u && data != nullptr) {
        ofs.write(reinterpret_cast<const char *>(data),
                  static_cast<std::streamsize>(size));
        if (!ofs) {
            err_os << "[FILE] Failed while writing to: " << path.string() << "\n";
            return false;
        }
    }
    ofs.flush();
    if (!ofs) {
        err_os << "[FILE] Failed to flush output: " << path.string() << "\n";
        return false;
    }
    return true;
}

inline bool zvd_run_seal_file(const CliOptions &opts, std::ostream &os, std::ostream &err_os) {
#if !ZVD_HAS_DATACENTER_CORE
    (void)opts;
    (void)os;
    err_os << "[SEAL] FAIL: 13.12_zvd_datacenter_node_v28_lite.c is not available\n";
    return false;
#else
    if (zvd_is_shutdown_requested()) {
        err_os << "[SEAL] Aborted by shutdown signal\n";
        return false;
    }

    std::vector<uint8_t> raw_data;
    if (!zvd_read_binary_file(opts.input_path, raw_data, err_os)) {
        return false;
    }

    const char *passphrase = (opts.has_passphrase && !opts.passphrase.empty())
        ? opts.passphrase.c_str()
        : nullptr;
    const uint16_t src_rack = 101u;
    const uint16_t dst_rack = 202u;

    const std::size_t frames_est = raw_data.empty() ? 0u : (((raw_data.size() + 65535u) >> 16) + 4u);
    const std::size_t per_frame_cap = sizeof(ZVD_OpticDatacenterHeader) + (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES;
    const std::size_t out_cap = sizeof(ZVD_OpticStreamHeader) + (frames_est * per_frame_cap) + 65536u;
    std::vector<uint8_t> sealed_buf(out_cap, 0u);
    std::size_t sealed_sz = 0u;
    ZVD_Monolith334 root_mono{};

    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = zvd_optic_stream_pack(
        src_rack,
        dst_rack,
        raw_data.empty() ? nullptr : raw_data.data(),
        raw_data.size(),
        passphrase,
        sealed_buf.data(),
        sealed_buf.size(),
        &sealed_sz,
        &root_mono
    );
    const auto t1 = std::chrono::steady_clock::now();

    if (!ok) {
        err_os << "[SEAL] FAIL: zvd_optic_stream_pack returned false\n";
        return false;
    }

    if (!zvd_write_binary_file(opts.output_path, sealed_buf.data(), sealed_sz, err_os)) {
        return false;
    }

    const double elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    const double mib = static_cast<double>(raw_data.size()) / (1024.0 * 1024.0);
    const double speed_mbs = (elapsed_sec > 1e-12) ? (mib / elapsed_sec) : 0.0;
    const double ratio = (sealed_sz > 0u)
        ? (static_cast<double>(raw_data.size()) / static_cast<double>(sealed_sz))
        : 0.0;

    os << "[SEAL] OK: in=" << raw_data.size() << "B -> out=" << sealed_sz << "B"
       << " | ratio=" << std::fixed << std::setprecision(2) << ratio << "x"
       << " | speed=" << speed_mbs << " MB/s"
       << " | time=" << std::setprecision(4) << elapsed_sec << "s\n";
    return true;
#endif
}

inline bool zvd_run_unseal_file(const CliOptions &opts, std::ostream &os, std::ostream &err_os) {
#if !ZVD_HAS_DATACENTER_CORE
    (void)opts;
    (void)os;
    err_os << "[UNSEAL] FAIL: 13.12_zvd_datacenter_node_v28_lite.c is not available\n";
    return false;
#else
    if (zvd_is_shutdown_requested()) {
        err_os << "[UNSEAL] Aborted by shutdown signal\n";
        return false;
    }

    std::vector<uint8_t> stream_data;
    if (!zvd_read_binary_file(opts.input_path, stream_data, err_os)) {
        return false;
    }

    if (stream_data.size() < sizeof(ZVD_OpticStreamHeader)) {
        err_os << "[UNSEAL] FAIL: stream smaller than ZVD_OpticStreamHeader\n";
        return false;
    }

    ZVD_OpticStreamHeader shdr{};
    std::memcpy(&shdr, stream_data.data(), sizeof(ZVD_OpticStreamHeader));
    if (static_cast<uint64_t>(shdr.total_raw_bytes) > static_cast<uint64_t>(SIZE_MAX)) {
        err_os << "[UNSEAL] FAIL: total_raw_bytes exceeds address space\n";
        return false;
    }

    const std::size_t expected_raw = static_cast<std::size_t>(shdr.total_raw_bytes);
    std::vector<uint8_t> out_raw(expected_raw > 0u ? expected_raw : 1u, 0u);
    std::size_t actual_raw = 0u;
    bool bit_perfect = false;

    const char *passphrase = (opts.has_passphrase && !opts.passphrase.empty())
        ? opts.passphrase.c_str()
        : nullptr;
    const uint16_t src_rack = 101u;
    const uint16_t dst_rack = 202u;

    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = zvd_optic_stream_unpack(
        stream_data.data(),
        stream_data.size(),
        src_rack,
        dst_rack,
        passphrase,
        expected_raw > 0u ? out_raw.data() : nullptr,
        expected_raw > 0u ? out_raw.size() : 0u,
        &actual_raw,
        &bit_perfect
    );
    const auto t1 = std::chrono::steady_clock::now();

    if (!ok) {
        err_os << "[UNSEAL] FAIL: zvd_optic_stream_unpack returned false\n";
        return false;
    }

    if (!zvd_write_binary_file(opts.output_path,
                               actual_raw > 0u ? out_raw.data() : nullptr,
                               actual_raw,
                               err_os)) {
        return false;
    }

    const double elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    const double mib = static_cast<double>(actual_raw) / (1024.0 * 1024.0);
    const double speed_mbs = (elapsed_sec > 1e-12) ? (mib / elapsed_sec) : 0.0;
    const double ratio = (stream_data.size() > 0u)
        ? (static_cast<double>(actual_raw) / static_cast<double>(stream_data.size()))
        : 0.0;

    os << "[UNSEAL] OK: in=" << stream_data.size() << "B -> out=" << actual_raw << "B"
       << " | ratio=" << std::fixed << std::setprecision(2) << ratio << "x"
       << " | speed=" << speed_mbs << " MB/s"
       << " | BIT-PERFECT=" << (bit_perfect ? "YES" : "NO") << "\n";
    return true;
#endif
}

} // namespace zvd::suite30
/* ---------------------------------------------------------------------
 * SECTION 5: MAIN ENTRYPOINT
 * --------------------------------------------------------------------- */

namespace zvd::suite30 {

inline void zvd_print_node_passport(std::ostream &os) {
    const HostEnvironmentInfo host = zvd_detect_host_environment();
    os << "=== ZVD-120D MASTER INTEGRATION SUITE (V30.6-13.12-BOXED-C20) ===\n"
       << "Platform : " << host.os_name << "\n"
       << "Cores    : hw_threads=" << host.hw_threads
       << ", omp_max_threads=" << host.omp_max_threads << "\n"
       << "Triad    :\n";

    for (std::size_t i = 0u; i < ZVD_CORE_MANIFEST_COUNT; ++i) {
        const auto &entry = ZVD_CORE_MANIFEST[i];
        os << "  [" << (entry.present ? "READY" : "MISSING") << "] "
           << entry.role_name << " (" << entry.file_name << ")\n";
    }

    os << "Plugins  : " << zvd_count_detected_plugins()
       << " / " << ZVD_PLUGIN_REGISTRY_COUNT << " detected (13.11 / 13.12)\n";
}

inline int zvd_suite_main(int argc, char **argv) {
    std::signal(SIGINT, zvd_signal_handler);
#ifdef SIGTERM
    std::signal(SIGTERM, zvd_signal_handler);
#endif

    const CliOptions opts = zvd_parse_cli(argc, argv);
    if (opts.mode == CliMode::Invalid) {
        std::cerr << "[CLI] Error: " << opts.error_message << "\n";
        zvd_print_cli_help(std::cerr);
        return 2;
    }

    if (opts.mode == CliMode::Help) {
        zvd_print_cli_help(std::cout);
        return 0;
    }

    zvd_print_node_passport(std::cout);

    switch (opts.mode) {
        case CliMode::Plugins:
            zvd_print_plugins_registry(std::cout);
            return 0;

        case CliMode::SelfTest:
            return zvd_run_4loop_selftest(std::cout) ? 0 : 1;

        case CliMode::Seal:
            return zvd_run_seal_file(opts, std::cout, std::cerr) ? 0 : 1;

        case CliMode::Unseal:
            return zvd_run_unseal_file(opts, std::cout, std::cerr) ? 0 : 1;

        case CliMode::Help:
        case CliMode::Invalid:
        default:
            return 2;
    }
}

} // namespace zvd::suite30

#ifndef ZVD_SUITE_NO_MAIN
int main(int argc, char **argv) {
    return zvd::suite30::zvd_suite_main(argc, argv);
}
#endif
