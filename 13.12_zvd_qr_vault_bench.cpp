// === BEGIN OF BENCH PART 1 ===

#include "13.12_zvd_qr_vault_v35.hpp"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>

namespace {

constexpr std::string_view kJackHouseText =
    "This is the house that Jack built.\n"
    "This is the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the dog,\n"
    "That worried the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the cow with the crumpled horn,\n"
    "That tossed the dog,\n"
    "That worried the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the maiden all forlorn,\n"
    "That milked the cow with the crumpled horn,\n"
    "That tossed the dog,\n"
    "That worried the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the man all tattered and torn,\n"
    "That kissed the maiden all forlorn,\n"
    "That milked the cow with the crumpled horn,\n"
    "That tossed the dog,\n"
    "That worried the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the priest all shaven and shorn,\n"
    "That married the man all tattered and torn,\n"
    "That kissed the maiden all forlorn,\n"
    "That milked the cow with the crumpled horn,\n"
    "That tossed the dog,\n"
    "That worried the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the rooster that crowed in the morn,\n"
    "That waked the priest all shaven and shorn,\n"
    "That married the man all tattered and torn,\n"
    "That kissed the maiden all forlorn,\n"
    "That milked the cow with the crumpled horn,\n"
    "That tossed the dog,\n"
    "That worried the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n"
    "This is the farmer sowing his corn,\n"
    "That kept the rooster that crowed in the morn,\n"
    "That waked the priest all shaven and shorn,\n"
    "That married the man all tattered and torn,\n"
    "That kissed the maiden all forlorn,\n"
    "That milked the cow with the crumpled horn,\n"
    "That tossed the dog,\n"
    "That worried the cat,\n"
    "That killed the rat,\n"
    "That ate the malt\n"
    "That lay in the house that Jack built.\n";

inline const char* zvd_tile_glyph(uint8_t cls) noexcept {
    switch (cls) {
        case 0u: return "\xE2\x96\x88\xE2\x96\x88"; // "██"
        case 1u: return "\xE2\x97\xA4 ";         // "◥ "
        case 2u: return "\xE2\x97\xA4 ";         // fallback if needed
        default: return "??";
    }
}

inline const char* zvd_tile_glyph_exact(uint8_t cls) noexcept {
    switch (cls) {
        case 0u: return "\xE2\x96\x88\xE2\x96\x88"; // ██
        case 1u: return "\xE2\x97\xA4 ";         // ◥ 
        case 2u: return "\xE2\x97\xA3 ";         // ◤ 
        case 3u: return " \xE2\x97\xA2";         //  ◢
        case 4u: return " \xE2\x97\xA5";         //  ◣
        default: return "??";
    }
}

inline bool zvd_print_tile_matrix_preview(
    const uint8_t* gray,
    size_t w,
    size_t h,
    ZvdQrVaultDetail::ZvdQrTileMode mode
) noexcept {
    constexpr size_t kCols = 16u;
    constexpr size_t kRows = 12u;
    const size_t n = static_cast<size_t>(ZvdQrVaultDetail::zvd_qr_tile_size_px(mode));
    const size_t ox = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_MARGIN_PX + ZvdQrVaultDetail::ZVD_QR_CORNER_PX);
    const size_t oy = ox;

    std::printf("+--------------------------------+\n");
    for (size_t gy = 0u; gy < kRows; ++gy) {
        std::printf("|");
        for (size_t gx = 0u; gx < kCols; ++gx) {
            const uint8_t cls = ZvdQrVaultDetail::zvd_qr_classify_tile(
                gray, w, w, h, ox + (gx * n), oy + (gy * n), mode
            );
            std::printf("%s", zvd_tile_glyph_exact(cls));
        }
        std::printf("|\n");
    }
    std::printf("+--------------------------------+\n");
    (void)zvd_tile_glyph(0u);
    return true;
}

inline void zvd_print_corner_marker_preview(const uint8_t* gray, size_t w, size_t h) noexcept {
    const size_t ox = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_MARGIN_PX);
    const size_t oy = static_cast<size_t>(ZvdQrVaultDetail::ZVD_QR_MARGIN_PX);
    if (!gray || (ox + 32u) > w || (oy + 32u) > h) return;

    std::printf("Top-Left Moire Corner Marker (16x16 sampled from 32x32):\n");
    std::printf("+--------------------------------+\n");
    for (size_t sy = 0u; sy < 16u; ++sy) {
        std::printf("|");
        const size_t py = oy + (sy * 2u);
        for (size_t sx = 0u; sx < 16u; ++sx) {
            const size_t px = ox + (sx * 2u);
            const uint8_t v = gray[(py * w) + px];
            std::printf("%s", (v < 128u) ? "\xE2\x96\x88\xE2\x96\x88" : "  ");
        }
        std::printf("|\n");
    }
    std::printf("+--------------------------------+\n");
}

} // namespace

// === END OF BENCH PART 1 ===
// === BEGIN OF BENCH PART 2 ===

namespace {

inline bool zvd_write_bmp_file(const char* path, const uint8_t* data, size_t len) noexcept {
    if (!path || !data || len == 0u) return false;
    std::FILE* fp = std::fopen(path, "wb");
    if (!fp) return false;
    const size_t written = std::fwrite(data, 1u, len, fp);
    const int rc = std::fclose(fp);
    return (written == len) && (rc == 0);
}

inline bool zvd_bench_vault_mode(
    const char* label,
    const char* bmp_path,
    ZvdQrVaultDetail::ZvdQrTileMode tile_mode,
    bool enable_fec3x,
    bool print_corner,
    size_t iters,
    MacroCellWorkspace& ws,
    uint8_t* scratch_buf,
    size_t scratch_cap,
    uint8_t* img_buf,
    size_t img_cap,
    uint8_t* dec_buf,
    size_t dec_cap,
    size_t& out_img_len
) noexcept {
    out_img_len = 0u;
    ZvdQrVaultDetail::ZvdQrVaultKey key{};
    key.password = "ZVD-SOVEREIGN-OPTICAL-VAULT-2026";
    key.icosa_angle_deg = 137u;
    key.domain = ZvdSphereDomain::AUTO;

    const auto* raw_ptr = reinterpret_cast<const uint8_t*>(kJackHouseText.data());
    const size_t raw_len = kJackHouseText.size();

    for (size_t w = 0u; w < 5u; ++w) {
        size_t tmp_img_len = 0u, tmp_dec_len = 0u;
        bool tmp_bp = false;
        if (!zvd_qr_vault_encode(
                raw_ptr, raw_len, key, 1001ULL + w, ZvdCodecTopologyMode::STELLA_8_VERT,
                tile_mode, enable_fec3x, ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                ws, scratch_buf, scratch_cap, img_buf, img_cap, tmp_img_len)) {
            return false;
        }
        if (!zvd_qr_vault_decode(
                img_buf, tmp_img_len, key, ws, scratch_buf, scratch_cap,
                dec_buf, dec_cap, tmp_dec_len, tmp_bp)) {
            return false;
        }
    }

    size_t dec_len = 0u;
    bool bit_perfect = false;
    if (!zvd_qr_vault_encode(
            raw_ptr, raw_len, key, 2026ULL, ZvdCodecTopologyMode::STELLA_8_VERT,
            tile_mode, enable_fec3x, ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
            ws, scratch_buf, scratch_cap, img_buf, img_cap, out_img_len)) {
        return false;
    }
    if (!zvd_qr_vault_decode(
            img_buf, out_img_len, key, ws, scratch_buf, scratch_cap,
            dec_buf, dec_cap, dec_len, bit_perfect)) {
        return false;
    }
    if (!bit_perfect || dec_len != raw_len || std::memcmp(dec_buf, raw_ptr, raw_len) != 0) {
        return false;
    }
    if (!zvd_write_bmp_file(bmp_path, img_buf, out_img_len)) return false;

    size_t gw = 0u, gh = 0u;
    if (!ZvdQrVaultDetail::zvd_qr_parse_image_to_gray(img_buf, out_img_len, scratch_buf, scratch_cap, gw, gh)) {
        return false;
    }
    if (print_corner) zvd_print_corner_marker_preview(scratch_buf, gw, gh);
    std::printf("Tile Matrix Preview [%s] (first 16x12 tiles):\n", label);
    zvd_print_tile_matrix_preview(scratch_buf, gw, gh, tile_mode);

    using Clock = std::chrono::steady_clock;
    const auto t_enc_start = Clock::now();
    for (size_t i = 0u; i < iters; ++i) {
        size_t l = 0u;
        if (!zvd_qr_vault_encode(
                raw_ptr, raw_len, key, 3000ULL + i, ZvdCodecTopologyMode::STELLA_8_VERT,
                tile_mode, enable_fec3x, ZvdQrVaultDetail::ZvdQrImageFormat::BMP_24,
                ws, scratch_buf, scratch_cap, img_buf, img_cap, l)) {
            return false;
        }
    }
    const auto t_enc_end = Clock::now();

    const auto t_dec_start = Clock::now();
    for (size_t i = 0u; i < iters; ++i) {
        size_t l = 0u;
        bool bp = false;
        if (!zvd_qr_vault_decode(
                img_buf, out_img_len, key, ws, scratch_buf, scratch_cap,
                dec_buf, dec_cap, l, bp) || !bp) {
            return false;
        }
    }
    const auto t_dec_end = Clock::now();

    const double enc_us = std::chrono::duration<double, std::micro>(t_enc_end - t_enc_start).count() /
                          static_cast<double>(iters);
    const double dec_us = std::chrono::duration<double, std::micro>(t_dec_end - t_dec_start).count() /
                          static_cast<double>(iters);
    const size_t zvd3_bytes = ws.payload_used;
    const double ratio = (zvd3_bytes > 0u) ? (static_cast<double>(raw_len) / static_cast<double>(zvd3_bytes)) : 0.0;
    const double raw_enc_mbps = (enc_us > 0.0) ? (static_cast<double>(raw_len) / enc_us) : 0.0;
    const double raw_dec_mbps = (dec_us > 0.0) ? (static_cast<double>(raw_len) / dec_us) : 0.0;
    const double img_enc_mbps = (enc_us > 0.0) ? (static_cast<double>(out_img_len) / enc_us) : 0.0;
    const double img_dec_mbps = (dec_us > 0.0) ? (static_cast<double>(out_img_len) / dec_us) : 0.0;

    std::printf(
        "[%s | FEC3X=%s] frame=%zux%zu bmp=%zuB raw=%zuB zvd3=%zuB ratio=%.2fx "
        "density=2.2857b/tile(98.4%%) enc=%.1fus(raw %.2fMB/s, bmp %.2fMB/s) "
        "dec=%.1fus(raw %.2fMB/s, bmp %.2fMB/s)\n",
        label, enable_fec3x ? "ON" : "OFF", gw, gh, out_img_len, raw_len, zvd3_bytes,
        ratio, enc_us, raw_enc_mbps, img_enc_mbps, dec_us, raw_dec_mbps, img_dec_mbps
    );
    return true;
}

} // namespace

int main() {
    constexpr size_t kScratchCap = 32u * 1024u * 1024u;
    constexpr size_t kImgCap = 32u * 1024u * 1024u;
    constexpr size_t kDecCap = 65536u;

    auto ws = std::make_unique<MacroCellWorkspace>();
    auto scratch = std::make_unique<uint8_t[]>(kScratchCap);
    auto img_ultra = std::make_unique<uint8_t[]>(kImgCap);
    auto img_photo = std::make_unique<uint8_t[]>(kImgCap);
    auto dec_buf = std::make_unique<uint8_t[]>(kDecCap);

    size_t ultra_len = 0u;
    size_t photo_len = 0u;

    if (!zvd_bench_vault_mode(
            "ULTRA_4X4", "zvd_jack_house_ultra4x4.bmp",
            ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4, false, true, 200u,
            *ws, scratch.get(), kScratchCap, img_ultra.get(), kImgCap,
            dec_buf.get(), kDecCap, ultra_len)) {
        std::fprintf(stderr, "FAIL: ULTRA_4X4 benchmark\n");
        return 1;
    }

    if (!zvd_bench_vault_mode(
            "PHOTO_8X8", "zvd_jack_house_photo8x8.bmp",
            ZvdQrVaultDetail::ZvdQrTileMode::PHOTO_8X8, true, false, 50u,
            *ws, scratch.get(), kScratchCap, img_photo.get(), kImgCap,
            dec_buf.get(), kDecCap, photo_len)) {
        std::fprintf(stderr, "FAIL: PHOTO_8X8 benchmark\n");
        return 1;
    }

    size_t bad_len = 0u;
    bool bad_bp = false;

    ZvdQrVaultDetail::ZvdQrVaultKey wrong_angle_key{};
    wrong_angle_key.password = "ZVD-SOVEREIGN-OPTICAL-VAULT-2026";
    wrong_angle_key.icosa_angle_deg = 138u;
    wrong_angle_key.domain = ZvdSphereDomain::AUTO;

    ZvdQrVaultDetail::ZvdQrVaultKey wrong_pass_key{};
    wrong_pass_key.password = "WRONG-PASSWORD-OPTICAL-VAULT-000";
    wrong_pass_key.icosa_angle_deg = 137u;
    wrong_pass_key.domain = ZvdSphereDomain::AUTO;

    const bool veto_angle = !zvd_qr_vault_decode(
        img_ultra.get(), ultra_len, wrong_angle_key, *ws, scratch.get(), kScratchCap,
        dec_buf.get(), kDecCap, bad_len, bad_bp
    );
    const bool veto_pass = !zvd_qr_vault_decode(
        img_ultra.get(), ultra_len, wrong_pass_key, *ws, scratch.get(), kScratchCap,
        dec_buf.get(), kDecCap, bad_len, bad_bp
    );

    if (!veto_angle || !veto_pass) {
        std::fprintf(stderr, "FAIL: security veto check (angle=%d, pass=%d)\n",
                     veto_angle ? 1 : 0, veto_pass ? 1 : 0);
        return 1;
    }

    std::printf("SECURITY_VETO_VERIFIED=1\n");
    std::printf("ALL_13_12_QR_VAULT_V35_GATES_PASSED=1\n");
    return 0;
}

// === END OF BENCH PART 2 ===

