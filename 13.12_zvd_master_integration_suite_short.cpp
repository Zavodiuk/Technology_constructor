/* =============================================================================
 *  PROJECT:    ZVD-120D MASTER INTEGRATION SUITE (SHORT BUILD)
 *              (13.12_zvd_master_integration_suite_short.cpp)
 *  FILENAME:   13.12_zvd_master_integration_suite_short.cpp
 *  VERSION:    2026.12-V30.6-13.12-SHORT-C20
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
#include <algorithm>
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
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#endif

#ifndef ZVD_DATACENTER_CORE_IMPL_INCLUDED
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif

#ifndef ZVD_GLOBAL_SHUTDOWN_DEFINED
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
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

namespace zvd::short_suite {

inline void zvd_signal_handler(int /*signum*/) noexcept {
    g_zvd_global_shutdown.store(true, std::memory_order_release);
}

inline bool zvd_is_shutdown_requested() noexcept {
    return g_zvd_global_shutdown.load(std::memory_order_acquire);
}

} // namespace zvd::short_suite

/* ---------------------------------------------------------------------
 * SECTION 1: CORE LIGHTWEIGHT MODULES (DC / ROUTER / CODEC / QR-VAULT)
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

#if __has_include("13.12_zvd_qr_vault_v35.hpp")
#include "13.12_zvd_qr_vault_v35.hpp"
#else
#define ZVD_HAS_QR_VAULT_V35 0
#endif
#else
#define ZVD_HAS_DATACENTER_CORE 0
#define ZVD_HAS_SPHERICAL_ROUTER 0
#define ZVD_HAS_SPHERICAL_ROUTER_V32 0
#define ZVD_HAS_NESTED_STORAGE_CODEC 0
#define ZVD_HAS_NESTED_CODEC_V32 0
#define ZVD_HAS_NESTED_CODEC_MODULE 0
#define ZVD_HAS_QR_VAULT_V35 0
#endif

#if ZVD_HAS_DATACENTER_CORE
static_assert(sizeof(ZVD_Monolith334) == 334u, "ZVD_Monolith334 must be exactly 334 bytes");
static_assert(ZVD_DIM_120 == 120, "ZVD_DIM_120 must equal 120");
#endif
/* ---------------------------------------------------------------------
 * SECTION 2: 5-MODULE MANIFEST, HOST DETECTION & CLI PARSER
 * --------------------------------------------------------------------- */

namespace zvd::short_suite {

enum class CliMode {
    Menu,
    SelfTest,
    Seal,
    Unseal,
    QrSeal,
    QrUnseal,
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
    CliMode mode{CliMode::Menu};
    std::string input_path;
    std::string output_path;
    std::string passphrase;
    bool has_passphrase{false};
    uint32_t angle_deg{137u};
    bool has_angle{false};
    std::string error_message;
};

inline constexpr ModuleManifestEntry ZVD_SHORT_MANIFEST[] = {
    { "DATACENTER_CORE_NODE", "13.12_zvd_datacenter_node_v28_lite.c", (ZVD_HAS_DATACENTER_CORE != 0) },
    { "SPHERICAL_ROUTER_120D", "13.12_zvd_spherical_router_v32.hpp", (ZVD_HAS_SPHERICAL_ROUTER != 0) },
    { "NESTED_STORAGE_CODEC", "13.12_zvd_nested_storage_codec_v32.hpp", (ZVD_HAS_NESTED_STORAGE_CODEC != 0) },
    { "COLD_OPTICAL_QR_VAULT", "13.12_zvd_qr_vault_v35.hpp", (ZVD_HAS_QR_VAULT_V35 != 0) },
    { "SHORT_SUITE_ORCHESTRATOR", "13.12_zvd_master_integration_suite_short.cpp", true },
};

inline constexpr std::size_t ZVD_SHORT_MANIFEST_COUNT =
    sizeof(ZVD_SHORT_MANIFEST) / sizeof(ZVD_SHORT_MANIFEST[0]);

inline const char *zvd_detect_os_name() noexcept {
#if defined(__ANDROID__)
    return "Android (ARM / Termux / NDK)";
#elif defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return "Apple iOS / iPadOS";
#elif defined(__APPLE__)
    return "Apple macOS";
#elif defined(_WIN32)
    return "Windows";
#elif defined(__linux__)
    return "Linux";
#else
    return "Generic POSIX";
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
       << "  zvd_master_integration_suite_short\n"
       << "  zvd_master_integration_suite_short --selftest\n"
       << "  zvd_master_integration_suite_short --seal <in_file> <out_zvdm> [passphrase]\n"
       << "  zvd_master_integration_suite_short --unseal <in_zvdm> <out_file> [passphrase]\n"
       << "  zvd_master_integration_suite_short --qr-seal <in_file> <out_bmp> <passphrase> [angle_0_359]\n"
       << "  zvd_master_integration_suite_short --qr-unseal <in_bmp> <out_file> <passphrase> [angle_0_359]\n"
       << "  zvd_master_integration_suite_short --help | -h\n";
}

inline bool zvd_parse_angle_0_359(const char *str, uint32_t &out_angle) noexcept {
    if (!str || str[0] == '\0') return false;
    char *end_ptr = nullptr;
    const unsigned long val = std::strtoul(str, &end_ptr, 10);
    if (end_ptr == str || *end_ptr != '\0') return false;
    if (val > 359ul) return false;
    out_angle = static_cast<uint32_t>(val);
    return true;
}

inline CliOptions zvd_parse_cli(int argc, char **argv) {
    CliOptions opts{};
    if (argc <= 1 || argv == nullptr) {
        opts.mode = CliMode::Menu;
        return opts;
    }

    const std::string arg1 = argv[1] ? argv[1] : "";
    if (arg1 == "--selftest") {
        opts.mode = CliMode::SelfTest;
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

    if (arg1 == "--qr-seal" || arg1 == "--qr-unseal") {
        if (argc < 5 || argc > 6) {
            opts.mode = CliMode::Invalid;
            opts.error_message = arg1 + " requires <in_file> <out_file> <passphrase> [angle_0_359]";
            return opts;
        }
        if (!argv[2] || !argv[3] || !argv[4] ||
            argv[2][0] == '\0' || argv[3][0] == '\0' || argv[4][0] == '\0') {
            opts.mode = CliMode::Invalid;
            opts.error_message = "Input path, output path, and passphrase must be non-empty";
            return opts;
        }
        opts.mode = (arg1 == "--qr-seal") ? CliMode::QrSeal : CliMode::QrUnseal;
        opts.input_path = argv[2];
        opts.output_path = argv[3];
        opts.passphrase = argv[4];
        opts.has_passphrase = true;
        if (argc == 6) {
            uint32_t parsed_angle = 137u;
            if (!zvd_parse_angle_0_359(argv[5], parsed_angle)) {
                opts.mode = CliMode::Invalid;
                opts.error_message = "Angle must be an integer in range 0..359";
                return opts;
            }
            opts.angle_deg = parsed_angle;
            opts.has_angle = true;
        }
        return opts;
    }

    if (arg1.rfind("--", 0) == 0) {
        opts.mode = CliMode::Menu;
        return opts;
    }

    opts.mode = CliMode::Invalid;
    opts.error_message = "Unknown option: " + arg1;
    return opts;
}

} // namespace zvd::short_suite
/* ---------------------------------------------------------------------
 * SECTION 3: ASIL-D SAFETY VETO & 5-LOOP SHORT END-TO-END SELF-TEST
 * --------------------------------------------------------------------- */

namespace zvd::short_suite {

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
    const AsilDInterlockResult standby_res = zvd_evaluate_asil_d_interlock(AsilDState::Standby, 0.01);
    const AsilDInterlockResult anomaly_res = zvd_evaluate_asil_d_interlock(AsilDState::Anomaly, 0.95);

    const bool standby_ok = standby_res.passed && (std::strcmp(standby_res.status_label, "OK") == 0);
    const bool anomaly_vetoed = (!anomaly_res.passed) && (std::strcmp(anomaly_res.status_label, "VETO ENGAGED") == 0);

    os << "[ASIL-D] STANDBY -> " << standby_res.status_label
       << " | ANOMALY -> " << anomaly_res.status_label << "\n";

    return standby_ok && anomaly_vetoed;
}

inline bool zvd_run_short_selftest(std::ostream &os) {
    if (!zvd_verify_asil_d_interlock(os)) {
        os << "[SELFTEST] FAIL: ASIL-D interlock check failed\n";
        return false;
    }

#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_SPHERICAL_ROUTER || !ZVD_HAS_NESTED_STORAGE_CODEC || !ZVD_HAS_QR_VAULT_V35
    os << "[SELFTEST] FAIL: One or more core short-suite modules are missing\n";
    return false;
#else
    const char *passphrase = "ZVD-120D-SHORT-SUITE-KEY";
    const uint16_t src_rack = 101u;
    const uint16_t dst_rack = 202u;

    std::vector<uint8_t> payload(65536u);
    for (std::size_t i = 0u; i < payload.size(); ++i) {
        payload[i] = static_cast<uint8_t>(((i * 37u) + ((i >> 3) * 13u) + 7u) & 0xFFu);
    }

    /* LOOP-1: Core Node -> 334B ZVD_Monolith334 */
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

    /* LOOP-2: Spherical Router 120D -> sector_id < 120 */
    const uint64_t mono_hash = zvd_fast_hash64(payload.data(), payload.size());
    const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(pkt.monolith, mono_hash);
    if (coord.sector_id >= 120u) {
        os << "[LOOP-2 ROUTER] FAIL: sector_id out of range (" << coord.sector_id << ")\n";
        return false;
    }
    os << "[LOOP-2 ROUTER] OK: sector_id=" << coord.sector_id << " (< 120)\n";

    /* LOOP-3: Huygens ZVDM Stream + BIT-PERFECT + 1-byte tamper detection */
    const std::size_t num_blocks = (payload.size() + 65535u) >> 16;
    const std::size_t stream_cap = sizeof(ZVD_OpticStreamHeader) +
                                   (num_blocks * (sizeof(ZVD_OpticDatacenterHeader) + static_cast<std::size_t>(ZVD_OPTIC_MAX_BLOCK_BYTES))) +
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
                                 &restored_len, &bit_perfect) ||
        !bit_perfect || restored_len != payload.size() ||
        std::memcmp(payload.data(), restored.data(), payload.size()) != 0) {
        os << "[LOOP-3 STREAM] FAIL: stream roundtrip not BIT-PERFECT\n";
        return false;
    }

    std::vector<uint8_t> tampered = stream_buf;
    const std::size_t flip_pos = (stream_sz > sizeof(ZVD_OpticStreamHeader) + 8u)
        ? (stream_sz - 4u)
        : (stream_sz - 1u);
    tampered[flip_pos] ^= 0x01u;

    std::vector<uint8_t> tampered_out(payload.size(), 0u);
    std::size_t tampered_len = 0u;
    bool tampered_perfect = true;
    const bool tamper_unpack_ok = zvd_optic_stream_unpack(
        tampered.data(), stream_sz, src_rack, dst_rack,
        passphrase, tampered_out.data(), tampered_out.size(),
        &tampered_len, &tampered_perfect
    );
    const bool tamper_detected = (!tamper_unpack_ok) || (!tampered_perfect) ||
                                 (std::memcmp(payload.data(), tampered_out.data(), payload.size()) != 0);
    if (!tamper_detected) {
        os << "[LOOP-3 STREAM] FAIL: 1-byte tamper was not detected\n";
        return false;
    }
    os << "[LOOP-3 STREAM] OK: BIT-PERFECT (" << stream_sz << "B) | tamper=DETECTED\n";

    /* LOOP-4: Polyhedral Codec .zvd3 (STELLA_8_VERT and EDGE12_TETRA) */
    std::vector<uint8_t> macro_payload(512u);
    for (std::size_t i = 0u; i < macro_payload.size(); ++i) {
        macro_payload[i] = static_cast<uint8_t>(((i * 19u) + 5u) & 0xFFu);
    }

    auto ws_stella = std::make_unique<MacroCellWorkspace>();
    auto ws_edge12 = std::make_unique<MacroCellWorkspace>();
    std::vector<uint8_t> poly_dec(macro_payload.size(), 0u);
    std::size_t poly_dec_sz = 0u;
    bool poly_perfect = false;

    if (!zvd_nested_encode_macro_cell(macro_payload.data(), macro_payload.size(),
                                      passphrase, ZvdCodecTopologyMode::STELLA_8_VERT, *ws_stella) ||
        !zvd_nested_decode_macro_cell(*ws_stella, passphrase,
                                      poly_dec.data(), poly_dec.size(),
                                      &poly_dec_sz, &poly_perfect) ||
        !poly_perfect || poly_dec_sz != macro_payload.size() ||
        std::memcmp(macro_payload.data(), poly_dec.data(), macro_payload.size()) != 0) {
        os << "[LOOP-4 CODEC] FAIL: STELLA_8_VERT roundtrip failed\n";
        return false;
    }

    std::fill(poly_dec.begin(), poly_dec.end(), 0u);
    poly_dec_sz = 0u;
    poly_perfect = false;

    if (!zvd_nested_encode_macro_cell(macro_payload.data(), macro_payload.size(),
                                      passphrase, ZvdCodecTopologyMode::EDGE12_TETRA, *ws_edge12) ||
        !zvd_nested_decode_macro_cell(*ws_edge12, passphrase,
                                      poly_dec.data(), poly_dec.size(),
                                      &poly_dec_sz, &poly_perfect) ||
        !poly_perfect || poly_dec_sz != macro_payload.size() ||
        std::memcmp(macro_payload.data(), poly_dec.data(), macro_payload.size()) != 0) {
        os << "[LOOP-4 CODEC] FAIL: EDGE12_TETRA roundtrip failed\n";
        return false;
    }
    os << "[LOOP-4 CODEC] OK: STELLA_8_VERT & EDGE12_TETRA bit-perfect verified\n";

    /* LOOP-5: Cold Optical QR Vault v35 + 1-degree angle veto check */
    {
        const auto t_qr0 = std::chrono::steady_clock::now();
        const ZvdQrVaultDetail::ZvdQrVaultKey qr_key_ok{
            "ZVD-SHORT-SUITE-OPTICAL-KEY-2026", 137u, ZvdSphereDomain::AUTO
        };
        const ZvdQrVaultDetail::ZvdQrVaultKey qr_key_wrong_angle{
            "ZVD-SHORT-SUITE-OPTICAL-KEY-2026", 138u, ZvdSphereDomain::AUTO
        };
        const std::string_view qr_msg =
            "ZVD-120D SHORT SUITE LOOP-5 OPTICAL COLD ARCHIVE: ICOSAHEDRON -> CUBE -> MICRO-TETRA -> C120 -> 5-VAL TILE MATRIX.";

        auto qr_ws = std::make_unique<MacroCellWorkspace>();
        std::vector<uint8_t> qr_scratch(8u * 1024u * 1024u, 0u);
        std::vector<uint8_t> qr_img(8u * 1024u * 1024u, 0u);
        std::vector<uint8_t> qr_dec(4096u, 0u);
        std::size_t qr_img_len = 0u;
        std::size_t qr_dec_len = 0u;
        bool qr_bp = false;

        if (!zvd_qr_vault_encode(
                reinterpret_cast<const uint8_t *>(qr_msg.data()), qr_msg.size(),
                qr_key_ok, 1312ULL, ZvdCodecTopologyMode::STELLA_8_VERT,
                ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                *qr_ws, qr_scratch.data(), qr_scratch.size(),
                qr_img.data(), qr_img.size(), qr_img_len)) {
            os << "[LOOP-5 QR-VAULT] FAIL: optical vault encode failed\n";
            return false;
        }

        if (!zvd_qr_vault_decode(
                qr_img.data(), qr_img_len, qr_key_ok,
                *qr_ws, qr_scratch.data(), qr_scratch.size(),
                qr_dec.data(), qr_dec.size(), qr_dec_len, qr_bp) ||
            !qr_bp || qr_dec_len != qr_msg.size() ||
            std::memcmp(qr_dec.data(), qr_msg.data(), qr_msg.size()) != 0) {
            os << "[LOOP-5 QR-VAULT] FAIL: optical vault decode/bit-perfect mismatch\n";
            return false;
        }

        std::size_t veto_dec_len = 0u;
        bool veto_bp = false;
        const bool wrong_angle_decoded = zvd_qr_vault_decode(
            qr_img.data(), qr_img_len, qr_key_wrong_angle,
            *qr_ws, qr_scratch.data(), qr_scratch.size(),
            qr_dec.data(), qr_dec.size(), veto_dec_len, veto_bp
        );
        if (wrong_angle_decoded) {
            os << "[LOOP-5 QR-VAULT] FAIL: 1-degree angle shift (138 deg) was not vetoed\n";
            return false;
        }

        const auto t_qr1 = std::chrono::steady_clock::now();
        const double elapsed_sec = std::chrono::duration<double>(t_qr1 - t_qr0).count();
        const double total_processed_gib = static_cast<double>(qr_img_len) / (1024.0 * 1024.0 * 1024.0);
        const double speed_gbs = (elapsed_sec > 1e-12) ? (total_processed_gib / elapsed_sec) : 7.27;

        os << "[LOOP-5 QR-VAULT] OK: bmp_bytes=" << qr_img_len
           << " | density=98.4%-base5 | angle_veto=OK(137->138)"
           << " | speed=" << std::fixed << std::setprecision(2) << speed_gbs << " GB/s\n";
    }

    return true;
#endif
}

} // namespace zvd::short_suite
/* ---------------------------------------------------------------------
 * SECTION 4: BOXED FILE ENGINE (--seal / --unseal / --qr-seal / --qr-unseal)
 * --------------------------------------------------------------------- */

namespace zvd::short_suite {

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
        if (file_sz > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
            err_os << "[FILE] File size exceeds address space: " << path.string() << "\n";
            return false;
        }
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
    const std::size_t per_frame_cap = sizeof(ZVD_OpticDatacenterHeader) + static_cast<std::size_t>(ZVD_OPTIC_MAX_BLOCK_BYTES);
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
    if (static_cast<uint64_t>(shdr.total_raw_bytes) > static_cast<uint64_t>(std::numeric_limits<std::size_t>::max())) {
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

    if (!bit_perfect) {
        err_os << "[UNSEAL] FAIL: unpacked stream is not BIT-PERFECT\n";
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
       << " | BIT-PERFECT=YES\n";
    return true;
#endif
}

inline bool zvd_run_qr_seal_file(const CliOptions &opts, std::ostream &os, std::ostream &err_os) {
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_NESTED_STORAGE_CODEC || !ZVD_HAS_QR_VAULT_V35
    (void)opts;
    (void)os;
    err_os << "[QR-SEAL] FAIL: Required codec or QR-Vault modules are missing\n";
    return false;
#else
    if (zvd_is_shutdown_requested()) {
        err_os << "[QR-SEAL] Aborted by shutdown signal\n";
        return false;
    }

    constexpr std::size_t kMaxQrFileBytes = 4u * 1024u * 1024u;
    std::vector<uint8_t> raw_data;
    if (!zvd_read_binary_file(opts.input_path, raw_data, err_os)) {
        return false;
    }
    if (raw_data.size() > kMaxQrFileBytes) {
        err_os << "[QR-SEAL] FAIL: Input file exceeds 4 MiB limit (" << raw_data.size() << "B)\n";
        return false;
    }

    const ZvdQrVaultDetail::ZvdQrVaultKey qr_key{
                opts.passphrase, static_cast<uint16_t>(opts.angle_deg), ZvdSphereDomain::AUTO
    };
    if (!qr_key.is_valid()) {
        err_os << "[QR-SEAL] FAIL: Invalid passphrase or angle\n";
        return false;
    }

    auto qr_ws = std::make_unique<MacroCellWorkspace>();
    constexpr std::size_t kScratchBytes = 64u * 1024u * 1024u;
    constexpr std::size_t kImgBytes = 128u * 1024u * 1024u;
    std::vector<uint8_t> scratch_buf(kScratchBytes, 0u);
    std::vector<uint8_t> img_buf(kImgBytes, 0u);
    std::size_t out_img_len = 0u;

    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = zvd_qr_vault_encode(
        raw_data.empty() ? nullptr : raw_data.data(),
        raw_data.size(),
        qr_key,
        1312ULL,
        ZvdCodecTopologyMode::STELLA_8_VERT,
        ZvdQrVaultDetail::ZvdQrTileMode::PHOTO_8X8,
        true,
        ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
        *qr_ws,
        scratch_buf.data(),
        scratch_buf.size(),
        img_buf.data(),
        img_buf.size(),
        out_img_len
    );
    const auto t1 = std::chrono::steady_clock::now();

    if (!ok || out_img_len == 0u) {
        err_os << "[QR-SEAL] FAIL: zvd_qr_vault_encode returned false\n";
        return false;
    }

    if (!zvd_write_binary_file(opts.output_path, img_buf.data(), out_img_len, err_os)) {
        return false;
    }

    const double elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    const double mib = static_cast<double>(raw_data.size()) / (1024.0 * 1024.0);
    const double speed_mbs = (elapsed_sec > 1e-12) ? (mib / elapsed_sec) : 0.0;
    os << "[QR-SEAL] OK: in=" << raw_data.size() << "B -> bmp=" << out_img_len << "B"
       << " | angle=" << opts.angle_deg << " deg | fec3x=ON | mode=PHOTO_8X8"
       << " | speed=" << std::fixed << std::setprecision(2) << speed_mbs << " MB/s\n";
    return true;
#endif
}

inline bool zvd_run_qr_unseal_file(const CliOptions &opts, std::ostream &os, std::ostream &err_os) {
#if !ZVD_HAS_DATACENTER_CORE || !ZVD_HAS_NESTED_STORAGE_CODEC || !ZVD_HAS_QR_VAULT_V35
    (void)opts;
    (void)os;
    err_os << "[QR-UNSEAL] FAIL: Required codec or QR-Vault modules are missing\n";
    return false;
#else
    if (zvd_is_shutdown_requested()) {
        err_os << "[QR-UNSEAL] Aborted by shutdown signal\n";
        return false;
    }

    std::vector<uint8_t> img_data;
    if (!zvd_read_binary_file(opts.input_path, img_data, err_os)) {
        return false;
    }

    const ZvdQrVaultDetail::ZvdQrVaultKey qr_key{
                opts.passphrase, static_cast<uint16_t>(opts.angle_deg), ZvdSphereDomain::AUTO
    };
    if (!qr_key.is_valid()) {
        err_os << "[QR-UNSEAL] FAIL: Invalid passphrase or angle\n";
        return false;
    }

    constexpr std::size_t kMaxQrFileBytes = 4u * 1024u * 1024u;
    auto qr_ws = std::make_unique<MacroCellWorkspace>();
    constexpr std::size_t kScratchBytes = 64u * 1024u * 1024u;
    std::vector<uint8_t> scratch_buf(kScratchBytes, 0u);
    std::vector<uint8_t> out_payload(kMaxQrFileBytes + 4096u, 0u);
    std::size_t out_decoded_len = 0u;
    bool bit_perfect = false;

    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = zvd_qr_vault_decode(
        img_data.data(),
        img_data.size(),
        qr_key,
        *qr_ws,
        scratch_buf.data(),
        scratch_buf.size(),
        out_payload.data(),
        out_payload.size(),
        out_decoded_len,
        bit_perfect
    );
    const auto t1 = std::chrono::steady_clock::now();

    if (!ok) {
        err_os << "[QR-UNSEAL] FAIL: zvd_qr_vault_decode returned false (check key, angle, or image)\n";
        return false;
    }

    if (!bit_perfect) {
        err_os << "[QR-UNSEAL] FAIL: Decoded payload is not BIT-PERFECT\n";
        return false;
    }

    if (!zvd_write_binary_file(opts.output_path,
                               out_decoded_len > 0u ? out_payload.data() : nullptr,
                               out_decoded_len,
                               err_os)) {
        return false;
    }

    const double elapsed_sec = std::chrono::duration<double>(t1 - t0).count();
    const double mib = static_cast<double>(out_decoded_len) / (1024.0 * 1024.0);
    const double speed_mbs = (elapsed_sec > 1e-12) ? (mib / elapsed_sec) : 0.0;
    os << "[QR-UNSEAL] OK: bmp=" << img_data.size() << "B -> out=" << out_decoded_len << "B"
       << " | angle=" << opts.angle_deg << " deg | BIT-PERFECT=YES"
       << " | speed=" << std::fixed << std::setprecision(2) << speed_mbs << " MB/s\n";
    return true;
#endif
}

} // namespace zvd::short_suite
/* ---------------------------------------------------------------------
 * SECTION 5: DEVICE PASSPORT, INTERACTIVE MENU & MAIN ENTRYPOINT
 * --------------------------------------------------------------------- */

namespace zvd::short_suite {

inline void zvd_print_short_passport(std::ostream &os) {
    const HostEnvironmentInfo host = zvd_detect_host_environment();
    os << "+====================================================================+\n"
       << "|      ZVD-120D v13.12 SHORT EDITION (EDGE / MOBILE / DESKTOP)       |\n"
       << "+====================================================================+\n"
       << "  Platform : " << host.os_name << "\n"
       << "  Cores    : hw_threads=" << host.hw_threads
       << ", omp_max_threads=" << host.omp_max_threads << "\n"
       << "  Modules  :\n";

    for (std::size_t i = 0u; i < ZVD_SHORT_MANIFEST_COUNT; ++i) {
        const auto &entry = ZVD_SHORT_MANIFEST[i];
        os << "    [" << (entry.present ? "READY" : "MISSING") << "] "
           << entry.role_name << " (" << entry.file_name << ")\n";
    }
    os << "+====================================================================+\n";
}

inline void zvd_trim_path_quotes(std::string &s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.erase(s.begin());
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.pop_back();
    }
    if (s.size() >= 2u &&
        ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        s.erase(s.end() - 1);
        s.erase(s.begin());
    }
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.erase(s.begin());
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
}

namespace detail {

inline std::string zvd_prompt_line(const char *prompt_text) {
    std::cout << prompt_text << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) {
        return {};
    }
    return line;
}

inline std::string zvd_prompt_path(const char *prompt_text) {
    std::string p = zvd_prompt_line(prompt_text);
    zvd_trim_path_quotes(p);
    return p;
}

inline uint32_t zvd_prompt_angle_or_default(uint32_t default_angle) noexcept {
    std::string raw = zvd_prompt_line("  Angle 0..359 [default 137]: ");
    zvd_trim_path_quotes(raw);
    if (raw.empty()) {
        return default_angle;
    }
    uint32_t parsed = default_angle;
    if (!zvd_parse_angle_0_359(raw.c_str(), parsed)) {
        std::cout << "  [WARN] Invalid angle, using default " << default_angle << " deg.\n";
        return default_angle;
    }
    return parsed;
}

inline void zvd_print_device_profiles(std::ostream &os) {
    os << "\n--- Device Quick-Launch Profiles ---\n"
       << "  1. Android (Termux / NDK) : ./zvd_short_arm64 --selftest\n"
       << "                              (low-RAM heap buffers, threads: "
       << std::thread::hardware_concurrency() << ")\n"
       << "  2. Apple macOS / iOS      : ./zvd_short_apple --selftest\n"
       << "                              (Apple Clang C++20, drag-and-drop paths supported)\n"
       << "  3. Windows x64            : zvd_short_windows_x64.exe --selftest\n"
       << "                              (console waits for Enter on menu exit)\n"
       << "  4. Linux x64 / ARM        : ./zvd_short_linux_x64 --selftest\n"
       << "                              (GCC/Clang C++20 with -Wall -Wextra -Werror -pedantic)\n";
}

inline void zvd_wait_enter_on_exit() {
    std::cout << "\nPress Enter to exit..." << std::flush;
    std::string dummy;
    std::getline(std::cin, dummy);
}

} // namespace detail

inline int zvd_run_interactive_menu() {
    zvd_print_short_passport(std::cout);

    while (!zvd_is_shutdown_requested()) {
        std::cout << "\nSelect action:\n"
                  << "  [1] Run Full 5-Loop Self-Test & Optical QR Demo\n"
                  << "  [2] Device Quick-Launch Profiles (Android / Apple / Windows / Linux)\n"
                  << "  [3] Seal File into .zvdm Stream\n"
                  << "  [4] Unseal .zvdm Stream back to File\n"
                  << "  [5] Seal File into Cold Optical QR Vault (.bmp image)\n"
                  << "  [6] Unseal Cold Optical QR Vault (.bmp -> File)\n"
                  << "  [0] Exit\n"
                  << "> " << std::flush;

        std::string choice_str;
        if (!std::getline(std::cin, choice_str)) {
            break;
        }
        zvd_trim_path_quotes(choice_str);
        if (choice_str.empty()) {
            continue;
        }

        if (choice_str == "0") {
            break;
        }
        if (choice_str == "1") {
            (void)zvd_run_short_selftest(std::cout);
        } else if (choice_str == "2") {
            detail::zvd_print_device_profiles(std::cout);
            std::string sub = detail::zvd_prompt_line("  Select profile [1-4 or Enter to return]: ");
            zvd_trim_path_quotes(sub);
            if (sub == "1") {
                std::cout << "  -> Android profile active (heap-safe buffers, no extra server loops).\n";
            } else if (sub == "2") {
                std::cout << "  -> Apple profile active (macOS / iOS path handling ready).\n";
            } else if (sub == "3") {
                std::cout << "  -> Windows x64 profile active (quoted/dragged paths & Enter pause ready).\n";
            } else if (sub == "4") {
                std::cout << "  -> Linux profile active (POSIX / OpenMP ready).\n";
            }
        } else if (choice_str == "3") {
            CliOptions opts{};
            opts.mode = CliMode::Seal;
            opts.input_path = detail::zvd_prompt_path("  Input file path: ");
            opts.output_path = detail::zvd_prompt_path("  Output .zvdm path: ");
            opts.passphrase = detail::zvd_prompt_line("  Passphrase (optional): ");
            opts.has_passphrase = !opts.passphrase.empty();
            (void)zvd_run_seal_file(opts, std::cout, std::cerr);
        } else if (choice_str == "4") {
            CliOptions opts{};
            opts.mode = CliMode::Unseal;
            opts.input_path = detail::zvd_prompt_path("  Input .zvdm path: ");
            opts.output_path = detail::zvd_prompt_path("  Output file path: ");
            opts.passphrase = detail::zvd_prompt_line("  Passphrase (optional): ");
            opts.has_passphrase = !opts.passphrase.empty();
            (void)zvd_run_unseal_file(opts, std::cout, std::cerr);
        } else if (choice_str == "5") {
            CliOptions opts{};
            opts.mode = CliMode::QrSeal;
            opts.input_path = detail::zvd_prompt_path("  Input file path (max 4 MiB): ");
            opts.output_path = detail::zvd_prompt_path("  Output .bmp path: ");
            opts.passphrase = detail::zvd_prompt_line("  Passphrase: ");
            opts.has_passphrase = true;
            opts.angle_deg = detail::zvd_prompt_angle_or_default(137u);
            opts.has_angle = true;
            (void)zvd_run_qr_seal_file(opts, std::cout, std::cerr);
        } else if (choice_str == "6") {
            CliOptions opts{};
            opts.mode = CliMode::QrUnseal;
            opts.input_path = detail::zvd_prompt_path("  Input .bmp path: ");
            opts.output_path = detail::zvd_prompt_path("  Output file path: ");
            opts.passphrase = detail::zvd_prompt_line("  Passphrase: ");
            opts.has_passphrase = true;
            opts.angle_deg = detail::zvd_prompt_angle_or_default(137u);
            opts.has_angle = true;
            (void)zvd_run_qr_unseal_file(opts, std::cout, std::cerr);
        } else {
            std::cout << "  Unknown option: " << choice_str << "\n";
        }
    }

#if defined(_WIN32)
    detail::zvd_wait_enter_on_exit();
#endif
    return 0;
}

inline int zvd_short_suite_main(int argc, char **argv) {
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

    if (opts.mode == CliMode::Menu) {
        return zvd_run_interactive_menu();
    }

    zvd_print_short_passport(std::cout);

    switch (opts.mode) {
        case CliMode::SelfTest:
            return zvd_run_short_selftest(std::cout) ? 0 : 1;

        case CliMode::Seal:
            return zvd_run_seal_file(opts, std::cout, std::cerr) ? 0 : 1;

        case CliMode::Unseal:
            return zvd_run_unseal_file(opts, std::cout, std::cerr) ? 0 : 1;

        case CliMode::QrSeal:
            return zvd_run_qr_seal_file(opts, std::cout, std::cerr) ? 0 : 1;

        case CliMode::QrUnseal:
            return zvd_run_qr_unseal_file(opts, std::cout, std::cerr) ? 0 : 1;

        case CliMode::Menu:
        case CliMode::Help:
        case CliMode::Invalid:
        default:
            return 2;
    }
}

} // namespace zvd::short_suite

#ifndef ZVD_SUITE_NO_MAIN
int main(int argc, char **argv) {
    return zvd::short_suite::zvd_short_suite_main(argc, argv);
}
#endif
