// QR visual frame: clean BMP/PGM round-trip and simulated-photo decode.
// This locks the geometry fix: the frame is axis-aligned, the payload origin
// is margin+marker, and tiles are sampled directly from the grayscale image.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define main zvd_qr_cli_unused_main
#define ZVD_VISUAL_CRYPTO_MAIN 1
#include "13.11_ZVD_QR_Messenger_v34.hpp"
#undef main

namespace {

void require(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
}

bool decode(const uint8_t* img, size_t img_len, const ZvdVisualKey& key,
            const std::string& expected, const char* tag) {
    std::vector<uint8_t> rx(16384);
    size_t out_len = 0;
    uint64_t seq = 0;
    const bool ok = zvd_tri_decode_from_photo(
        img, img_len, key, rx.data(), rx.size(), &out_len, &seq);
    const bool match = ok && out_len == expected.size() &&
                       std::memcmp(expected.data(), rx.data(), out_len) == 0;
    std::printf("%s: decode=%d len=%zu seq=%llu match=%d\n",
                tag, ok ? 1 : 0, out_len,
                static_cast<unsigned long long>(seq), match ? 1 : 0);
    return match;
}

} // namespace

int main() {
    const std::string msg =
        "[PEER_A -> PEER_B] Ping from the QR photo round-trip test.";
    const ZvdVisualKey key{"ZVD2026VarnaCore", 137u};

    std::vector<uint8_t> bmp(ZVD_MAX_VISUAL_FRAME_BYTES);
    std::vector<uint8_t> pgm(ZVD_MAX_VISUAL_FRAME_BYTES);
    size_t bmp_len = 0;
    size_t pgm_len = 0;
    require(zvd_qr_encode_frame_image(
                reinterpret_cast<const uint8_t*>(msg.data()), msg.size(),
                key, 101ULL, true, ZvdQrImageFormat::BMP_24,
                bmp.data(), bmp.size(), &bmp_len),
            "BMP encode failed");
    require(zvd_qr_encode_frame_image(
                reinterpret_cast<const uint8_t*>(msg.data()), msg.size(),
                key, 101ULL, true, ZvdQrImageFormat::PGM_P5,
                pgm.data(), pgm.size(), &pgm_len),
            "PGM encode failed");

    require(decode(bmp.data(), bmp_len, key, msg, "clean bmp"), "clean BMP decode mismatch");
    require(decode(pgm.data(), pgm_len, key, msg, "clean pgm"), "clean PGM decode mismatch");

    std::vector<uint8_t> gray(ZVD_MAX_VISUAL_FRAME_BYTES);
    std::vector<uint8_t> photo(ZVD_MAX_VISUAL_FRAME_BYTES);
    uint32_t w = 0;
    uint32_t h = 0;
    require(ZvdQrVisualDetail::parse_image_to_gray(
                bmp.data(), bmp_len, gray.data(), gray.size(), w, h),
            "BMP to gray failed");
    ZvdQrCliDetail::simulate_photo_contrast_and_noise(gray.data(), w, h, 0x13112026ULL);
    const size_t photo_len = ZvdQrVisualDetail::encode_bmp_24bit_mono_buffer(
        gray.data(), w, h, photo.data(), photo.size());
    require(photo_len > 0, "photo encode failed");
    require(decode(photo.data(), photo_len, key, msg, "noisy photo"),
            "noisy photo decode mismatch");

    std::printf("qr_roundtrip: PASS  bmp=%zu pgm=%zu photo=%zu\n",
                bmp_len, pgm_len, photo_len);
    return 0;
}
