/* =============================================================================
 *  PROJECT:    ZVD-120D / Optical QR Vault CLI Bridge (Standalone User Tool)
 *              (13.12_zvd_qr_cli_bridge_v35.cpp)
 *  FILENAME:   13.12_zvd_qr_cli_bridge_v35.cpp
 *  VERSION:    2026.12-V35.1-13.12-CLI-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria (European Union)
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *  LICENSE:    Proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without consent.
 * ============================================================================= */

#include "13.12_zvd_qr_vault_v35.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr size_t kScratchCap = 32u * 1024u * 1024u;
constexpr size_t kImgCap = 32u * 1024u * 1024u;
constexpr size_t kOutCap = 16u * 1024u * 1024u;
constexpr std::string_view kSelftestSample =
    "ZVD-120D Optical QR Vault v35 CLI roundtrip payload check.";

inline void print_usage() noexcept {
    std::printf(
        "Usage:\n"
        "  zvd_qr_cli --selftest\n"
        "  zvd_qr_cli --qr-seal <in_file> <out_bmp> <passphrase_16plus> [angle_0_359] [photo]\n"
        "  zvd_qr_cli --qr-unseal <in_bmp> <out_file> <passphrase_16plus> [angle_0_359]\n"
        "  zvd_qr_cli --help | -h\n"
    );
}

inline bool parse_angle_deg(const char* s, uint16_t& out_angle) noexcept {
    if (!s || s[0] == '\0') return false;
    char* end = nullptr;
    const unsigned long v = std::strtoul(s, &end, 10);
    if (end == s || *end != '\0' || v > 359ul) return false;
    out_angle = static_cast<uint16_t>(v);
    return true;
}

inline bool read_file_bytes(const char* path, size_t max_bytes, std::vector<uint8_t>& out) noexcept {
    out.clear();
    if (!path || path[0] == '\0') return false;
    std::FILE* fp = std::fopen(path, "rb");
    if (!fp) return false;
    if (std::fseek(fp, 0, SEEK_END) != 0) { std::fclose(fp); return false; }
    const long sz = std::ftell(fp);
    if (sz < 0 || static_cast<size_t>(sz) > max_bytes) { std::fclose(fp); return false; }
    std::rewind(fp);
    const size_t n = static_cast<size_t>(sz);
    out.resize(n);
    if (n > 0u && std::fread(out.data(), 1u, n, fp) != n) { std::fclose(fp); return false; }
    std::fclose(fp);
    return true;
}

inline bool write_file_bytes(const char* path, const uint8_t* data, size_t len) noexcept {
    if (!path || (!data && len > 0u)) return false;
    std::FILE* fp = std::fopen(path, "wb");
    if (!fp) return false;
    const size_t w = (len > 0u) ? std::fwrite(data, 1u, len, fp) : 0u;
    const int rc = std::fclose(fp);
    return (w == len) && (rc == 0);
}

inline int run_selftest(MacroCellWorkspace& ws, uint8_t* scratch, uint8_t* img, uint8_t* out) noexcept {
    const ZvdQrVaultDetail::ZvdQrVaultKey key{"ZVD-CLI-SELFTEST-KEY-2026", 137u, ZvdSphereDomain::AUTO};
    const auto* src = reinterpret_cast<const uint8_t*>(kSelftestSample.data());
    const size_t src_len = kSelftestSample.size();
    size_t img_len = 0u, dec_len = 0u;
    bool bit_perfect = false;

    if (!zvd_qr_vault_encode(src, src_len, key, 77ULL, ZvdCodecTopologyMode::STELLA_8_VERT,
                             ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false,
                             ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                             ws, scratch, kScratchCap, img, kImgCap, img_len)) {
        std::fprintf(stderr, "SELFTEST FAIL: encode failed\n");
        return 1;
    }
    if (!zvd_qr_vault_decode(img, img_len, key, ws, scratch, kScratchCap, out, kOutCap, dec_len, bit_perfect) ||
        !bit_perfect || dec_len != src_len || std::memcmp(out, src, src_len) != 0) {
        std::fprintf(stderr, "SELFTEST FAIL: decode mismatch\n");
        return 1;
    }
    std::printf("BIT-PERFECT=1\nZVD_QR_CLI_SELFTEST_PASSED=1\n");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    auto ws = std::make_unique<MacroCellWorkspace>();
    auto scratch = std::make_unique<uint8_t[]>(kScratchCap);
    auto img = std::make_unique<uint8_t[]>(kImgCap);
    auto out = std::make_unique<uint8_t[]>(kOutCap);

    if (argc <= 1 || std::strcmp(argv[1], "--selftest") == 0) {
        return run_selftest(*ws, scratch.get(), img.get(), out.get());
    }
    if (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0) {
        print_usage();
        return 0;
    }
    if (std::strcmp(argv[1], "--qr-seal") == 0) {
        if (argc < 5 || argc > 7) { print_usage(); return 1; }
        const std::string_view pass(argv[4]);
        if (pass.size() < 16u) { std::fprintf(stderr, "Error: passphrase must be >= 16 bytes\n"); return 1; }
        uint16_t angle = 137u;
        bool photo = false;
        for (int i = 5; i < argc; ++i) {
            if (std::strcmp(argv[i], "photo") == 0) photo = true;
            else if (!parse_angle_deg(argv[i], angle)) { std::fprintf(stderr, "Error: bad arg '%s'\n", argv[i]); return 1; }
        }
        std::vector<uint8_t> in_data;
        if (!read_file_bytes(argv[2], ZvdQrVaultDetail::ZVD_QR_MAX_RAW_BYTES, in_data)) {
            std::fprintf(stderr, "Error: cannot read input file or size exceeds ZVD_QR_MAX_RAW_BYTES\n");
            return 1;
        }
        const ZvdQrVaultDetail::ZvdQrVaultKey key{pass, angle, ZvdSphereDomain::AUTO};
        const auto tmode = photo ? ZvdQrVaultDetail::ZvdQrTileMode::PHOTO_8X8 : ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4;
        size_t img_len = 0u;
        if (!zvd_qr_vault_encode(in_data.data(), in_data.size(), key, 1ULL, ZvdCodecTopologyMode::STELLA_8_VERT,
                                 tmode, photo, ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                                 *ws, scratch.get(), kScratchCap, img.get(), kImgCap, img_len) ||
            !write_file_bytes(argv[3], img.get(), img_len)) {
            std::fprintf(stderr, "Error: failed to seal or write BMP\n");
            return 1;
        }
        std::printf("[QR-SEAL] OK: in=%zuB -> bmp=%zuB | mode=%s | angle=%udeg\n",
                    in_data.size(), img_len, photo ? "PHOTO_8X8+FEC3X" : "ULTRA_4X4", static_cast<unsigned>(angle));
        return 0;
    }
    if (std::strcmp(argv[1], "--qr-unseal") == 0) {
        if (argc < 5 || argc > 6) { print_usage(); return 1; }
        const std::string_view pass(argv[4]);
        if (pass.size() < 16u) { std::fprintf(stderr, "Error: passphrase must be >= 16 bytes\n"); return 1; }
        uint16_t angle = 137u;
        if (argc == 6 && !parse_angle_deg(argv[5], angle)) { std::fprintf(stderr, "Error: bad angle '%s'\n", argv[5]); return 1; }
        std::vector<uint8_t> bmp_data;
        if (!read_file_bytes(argv[2], kImgCap, bmp_data)) { std::fprintf(stderr, "Error: cannot read BMP '%s'\n", argv[2]); return 1; }
        const ZvdQrVaultDetail::ZvdQrVaultKey key{pass, angle, ZvdSphereDomain::AUTO};
        size_t dec_len = 0u;
        bool bit_perfect = false;
        if (!zvd_qr_vault_decode(bmp_data.data(), bmp_data.size(), key, *ws, scratch.get(), kScratchCap,
                                 out.get(), kOutCap, dec_len, bit_perfect) ||
            !bit_perfect || !write_file_bytes(argv[3], out.get(), dec_len)) {
            std::fprintf(stderr, "Error: unseal failed (key, angle, or frame integrity mismatch)\n");
            return 1;
        }
        std::printf("[QR-UNSEAL] OK: bmp=%zuB -> out=%zuB | BIT-PERFECT=YES\n", bmp_data.size(), dec_len);
        return 0;
    }
    print_usage();
    return 1;
}
