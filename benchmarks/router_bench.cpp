// Spherical router A/B benchmark.
// Compares a flat .zvd3 vault with the 120-sector/petal-5 router on the same
// 600 cells and the same query. Prints stored bytes, ratio, p50/p95 search time.
//
// Build:
//   g++ -std=c++20 -O3 -Wall -Wextra -Wno-unused-function -fopenmp -I. \
//     benchmarks/router_bench.cpp -o zvd_router_bench \
//     -lm -lpthread -lssl -lcrypto

#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

double pctl(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const double k = (v.size() - 1) * q;
    const size_t f = static_cast<size_t>(std::floor(k));
    const size_t c = static_cast<size_t>(std::ceil(k));
    if (f == c) return v[f];
    return v[f] * (c - k) + v[c] * (k - f);
}

uint64_t dir_bytes(const std::filesystem::path& p) {
    uint64_t total = 0;
    std::error_code ec;
    for (const auto& e : std::filesystem::recursive_directory_iterator(p, ec)) {
        if (e.is_regular_file(ec)) total += e.file_size(ec);
    }
    return total;
}

} // namespace

int main() {
    zvd_ensure_luts();
    if (!zvd_spherical_router_selftest()) return 1;

    namespace fs = std::filesystem;
    const fs::path flat_dir = "/tmp/zvd_bench_flat";
    const fs::path sph_dir = "/tmp/zvd_bench_sphere";
    fs::remove_all(flat_dir);
    fs::remove_all(sph_dir);
    fs::create_directories(flat_dir);
    fs::create_directories(sph_dir);

    constexpr size_t N_CELLS = 600u;
    constexpr size_t CELL_SZ = 4096u;
    std::vector<uint8_t> buf(CELL_SZ, 0u);
    ZVD_Monolith334 target_mono{};
    int8_t target_inv = 0;

    for (size_t i = 0; i < N_CELLS; ++i) {
        for (size_t b = 0; b < CELL_SZ; ++b) {
            buf[b] = static_cast<uint8_t>((i * 73u + b * 19u) & 0xFFu);
        }
        char p1[512]{}, p2[512]{};
        if (!zvd_storage_put_nested_cell(
                flat_dir.string().c_str(), buf.data(), CELL_SZ, ZVD_DEFAULT_MASTER_KEY,
                ZvdCodecTopologyMode::STELLA_8_VERT, p1)) {
            std::printf("flat put failed at %zu\n", i);
            return 2;
        }
        if (!zvd_spherical_put_cell(
                sph_dir.string().c_str(), buf.data(), CELL_SZ, ZVD_DEFAULT_MASTER_KEY,
                ZvdCodecTopologyMode::STELLA_8_VERT, p2)) {
            std::printf("spherical put failed at %zu\n", i);
            return 3;
        }
        if (i == N_CELLS / 2u) {
            ZvdNestedCodecDetail::ensure_pyth_345_lut();
            alignas(64) static MacroCellWorkspace ws;
            if (!zvd_nested_encode_macro_cell(
                    buf.data(), CELL_SZ, ZVD_DEFAULT_MASTER_KEY,
                    ZvdCodecTopologyMode::STELLA_8_VERT, ws)) {
                std::printf("target encode failed\n");
                return 4;
            }
            target_mono = ws.root_monolith;
            target_inv = ws.root_gl_invariant;
        }
    }

    char best1[512]{}, best2[512]{};
    double sc1 = 0.0, sc2 = 0.0;
    std::vector<double> flat_us, sph_us;
    constexpr int Q_ITERS = 50;

    for (int q = 0; q < Q_ITERS; ++q) {
        const auto t0 = Clock::now();
        if (!zvd_storage_search_by_vector(
                flat_dir.string().c_str(), target_mono, target_inv, best1, &sc1)) {
            std::printf("flat search failed at %d\n", q);
            return 5;
        }
        const auto t1 = Clock::now();
        if (!zvd_spherical_search_by_vector(
                sph_dir.string().c_str(), target_mono, target_inv, best2, &sc2)) {
            std::printf("spherical search failed at %d\n", q);
            return 6;
        }
        const auto t2 = Clock::now();
        flat_us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        sph_us.push_back(std::chrono::duration<double, std::micro>(t2 - t1).count());
    }

    const double flat_p50 = pctl(flat_us, 0.50);
    const double sph_p50 = pctl(sph_us, 0.50);
    const double flat_p95 = pctl(flat_us, 0.95);
    const double sph_p95 = pctl(sph_us, 0.95);
    const double speedup = sph_p50 > 0.0 ? flat_p50 / sph_p50 : 0.0;
    const uint64_t raw_bytes = static_cast<uint64_t>(N_CELLS) * CELL_SZ;
    const uint64_t flat_bytes = dir_bytes(flat_dir);
    const uint64_t sph_bytes = dir_bytes(sph_dir);
    const double flat_ratio = flat_bytes ? static_cast<double>(raw_bytes) / flat_bytes : 0.0;
    const double sph_ratio = sph_bytes ? static_cast<double>(raw_bytes) / sph_bytes : 0.0;
    const bool exact = (sc1 == sc2) && best1[0] != '\0' && best2[0] != '\0';

    std::printf("=== ZVD-120D SPHERICAL C120x16 ROUTER BENCHMARK (%zu .zvd3 cells) ===\n", N_CELLS);
    std::printf("raw payload              : %llu B\n", static_cast<unsigned long long>(raw_bytes));
    std::printf("flat vault               : %llu B  ratio %.2fx\n",
                static_cast<unsigned long long>(flat_bytes), flat_ratio);
    std::printf("spherical vault          : %llu B  ratio %.2fx\n",
                static_cast<unsigned long long>(sph_bytes), sph_ratio);
    std::printf("flat search              : %.2f us p50 / %.2f us p95 (score=%.6f)\n",
                flat_p50, flat_p95, sc1);
    std::printf("spherical petal-5 search : %.2f us p50 / %.2f us p95 (score=%.6f)\n",
                sph_p50, sph_p95, sc2);
    std::printf("measured speedup         : %.2fx p50\n", speedup);
    std::printf("exact match              : %s\n", exact ? "YES" : "NO");

    fs::remove_all(flat_dir);
    fs::remove_all(sph_dir);
    return exact ? 0 : 7;
}
