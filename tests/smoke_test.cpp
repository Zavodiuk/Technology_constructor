// Minimal, dependency-light smoke test for the ZVD-120D core.
// It is intentionally small: this test should catch broken includes, ABI drift,
// and a non-bit-perfect nested codec before any benchmark is trusted.

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main

#include "13.11_zvd_spherical_router_v32.hpp"

namespace {
void require(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << std::endl;
        std::exit(1);
    }
}
} // namespace

int main() {
    static_assert(sizeof(ZVD_Monolith334) == 334, "monolith must stay 334 bytes");

    zvd_ensure_luts();
    ZvdNestedCodecDetail::ensure_pyth_345_lut();

    std::vector<uint8_t> data(4096);
    for (size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<uint8_t>((i * 37u + 11u) & 0xFFu);
    }

    alignas(64) static MacroCellWorkspace ws;
    const bool enc = zvd_nested_encode_macro_cell(
        data.data(), data.size(), ZVD_DEFAULT_MASTER_KEY,
        ZvdCodecTopologyMode::STELLA_8_VERT, ws);
    require(enc, "nested encode failed");

    std::vector<uint8_t> dec(data.size());
    size_t dec_len = 0;
    bool bit_perfect = false;
    const bool dec_ok = zvd_nested_decode_macro_cell(
        ws, ZVD_DEFAULT_MASTER_KEY, dec.data(), dec.size(), &dec_len, &bit_perfect);
    require(dec_ok && bit_perfect && dec_len == data.size(), "nested decode failed");
    require(std::memcmp(dec.data(), data.data(), data.size()) == 0, "nested round-trip mismatch");

    ZVD_Monolith334 mono{};
    for (size_t i = 0; i < sizeof(mono.face_packed); ++i) {
        mono.face_packed[i] = static_cast<uint8_t>((i * 19u + 7u) % 125u);
        mono.vertex_packed[i] = static_cast<uint8_t>((i * 23u + 3u) % 125u);
    }
    const ZvdSphericalCoord coord =
        zvd_spherical_route_monolith(mono, 0x9E3779B97F4A7C15ULL, ZvdSphereDomain::AUTO);
    require(coord.sector_id < ZVD_SPHERE_SECTORS, "router sector out of range");
    require(coord.shell_id < ZVD_SPHERE_SHELLS, "router shell out of range");
    require(coord.domain == static_cast<uint8_t>(ZvdSphereDomain::CODE) ||
            coord.domain == static_cast<uint8_t>(ZvdSphereDomain::DATA), "router domain invalid");

#ifndef _WIN32
    const std::filesystem::path vault = "/tmp/zvd_smoke_vault";
    std::filesystem::remove_all(vault);
    std::filesystem::create_directories(vault);

    char cell_path[512]{};
    const bool put = zvd_storage_put_nested_cell(
        vault.string().c_str(), data.data(), data.size(), ZVD_DEFAULT_MASTER_KEY,
        ZvdCodecTopologyMode::STELLA_8_VERT, cell_path);
    require(put && cell_path[0] != '\0', "storage put failed");

    std::vector<uint8_t> full(data.size());
    size_t full_len = 0;
    bool veto = false;
    const bool got = zvd_storage_get_full_cell(
        cell_path, ZVD_DEFAULT_MASTER_KEY, full.data(), full.size(), &full_len, &veto);
    require(got && full_len == data.size(), "storage get failed");
    require(std::memcmp(full.data(), data.data(), data.size()) == 0, "storage round-trip mismatch");

    std::filesystem::remove_all(vault);
#endif

    std::cout << "smoke: PASS\n";
    return 0;
}
