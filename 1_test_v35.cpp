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
#include <vector>

#define alignas(x)
#define ZVD_ICOSA_NODES ZvdQrVisualDetail::ZVD_ICOSA_NODES
#include "13.11_visual_messenger_v35.hpp"
#undef alignas

void run_test_case(
    const char* name,
    uint8_t quant_mode,
    bool fec3x,
    ZvdQrImageFormat fmt,
    const std::string& payload
) {
    ZvdMessengerSession alice{};
    alice.key = ZvdVisualKey{"ZVD2026VarnaCoreSuperSecretKey!", 72u};
    alice.sender_id = 1001ULL;
    alice.peer_id = 2002ULL;
    alice.session_id = 0x20261129ULL;
    alice.default_quant_mode = quant_mode;
    alice.default_fec3x = fec3x;
    alice.default_format = fmt;

    ZvdMessengerSession bob = alice;
    bob.sender_id = 2002ULL;
    bob.peer_id = 1001ULL;

    static std::vector<uint8_t> img_buf(4 * 1024 * 1024);
    static std::vector<uint8_t> out_buf(65536);
    size_t img_len = 0;
    size_t out_len = 0;
    uint64_t seq = 0;

    auto t0 = std::chrono::high_resolution_clock::now();
    bool enc_ok = zvd_messenger_send_frame(
        alice,
        reinterpret_cast<const uint8_t*>(payload.data()),
        payload.size(),
        img_buf.data(), img_buf.size(), &img_len, &seq
    );
    auto t1 = std::chrono::high_resolution_clock::now();

    uint64_t rx_seq = 0;
    uint8_t rx_mode = 0;
    bool dec_ok = false;
    if (enc_ok) {
        dec_ok = zvd_messenger_recv_frame(
            bob,
            img_buf.data(), img_len,
            out_buf.data(), out_buf.size(), &out_len, &rx_seq, &rx_mode
        );
    }
    auto t2 = std::chrono::high_resolution_clock::now();

    bool match = dec_ok && (out_len == payload.size()) &&
                 (std::memcmp(payload.data(), out_buf.data(), out_len) == 0);

    double enc_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double dec_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();

    std::cout << "[" << name << "]\n"
              << "  Encode: " << (enc_ok ? "OK" : "FAIL")
              << " | Decode: " << (dec_ok ? "OK" : "FAIL")
              << " | Exact Match: " << (match ? "PASS" : "FAIL") << "\n"
              << "  Payload: " << payload.size() << " B -> Image: " << img_len << " B"
              << " | Time: enc=" << enc_ms << " ms, dec=" << dec_ms << " ms\n\n";
}

int main() {
    std::string msg = "ZVD-VISUAL-MESSENGER: Проверка троично-пентарных матриц и двойного икосаэдрического муара в реальном времени! ";
    std::string big_msg;
    for (int i = 0; i < 6; ++i) big_msg += msg;

    run_test_case("1. STANDARD_P5 | FEC=OFF | PGM", ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5, false, ZvdQrImageFormat::PGM_P5, big_msg);
    run_test_case("2. STANDARD_P5 | FEC=ON  | BMP", ZvdMessengerDetail::ZVD_QUANT_MODE_STANDARD_P5, true,  ZvdQrImageFormat::BMP_24, big_msg);
    run_test_case("3. FLOATING_COMMA | FEC=OFF | PGM", ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA, false, ZvdQrImageFormat::PGM_P5, big_msg);
    run_test_case("4. FLOATING_COMMA | FEC=ON  | PGM", ZvdMessengerDetail::ZVD_QUANT_MODE_FLOATING_COMMA, true,  ZvdQrImageFormat::PGM_P5, big_msg);

    return 0;
}
