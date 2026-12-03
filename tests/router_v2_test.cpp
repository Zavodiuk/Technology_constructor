// A/B test for the spherical router projection.
// V1 keeps the original three parity signs; V2 uses linearly independent
// integer patterns. The test checks that V2 actually spreads random monoliths
// over the sphere instead of collapsing to a few sectors.

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main

#include "13.11_zvd_spherical_router_v32.hpp"

namespace {

using Clock = std::chrono::steady_clock;

void require(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << std::endl;
        std::exit(1);
    }
}

ZVD_Monolith334 make_mono(uint64_t& state) {
    ZVD_Monolith334 m{};
    for (size_t i = 0; i < sizeof(m.face_packed); ++i) {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        m.face_packed[i] = static_cast<uint8_t>((state * 0x2545F4914F6CDD1DULL) >> 56);
    }
    for (size_t i = 0; i < sizeof(m.vertex_packed); ++i) {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        m.vertex_packed[i] = static_cast<uint8_t>((state * 0x2545F4914F6CDD1DULL) >> 56);
    }
    return m;
}

size_t unique_sectors(const std::vector<ZVD_Monolith334>& monos, bool v2) {
    std::array<bool, ZVD_SPHERE_SECTORS> seen{};
    for (const auto& m : monos) {
        const ZvdSphericalCoord c = v2
            ? zvd_spherical_route_monolith_v2(m, 0x9E3779B97F4A7C15ULL)
            : zvd_spherical_route_monolith(m, 0x9E3779B97F4A7C15ULL);
        if (c.sector_id < ZVD_SPHERE_SECTORS) seen[c.sector_id] = true;
    }
    size_t n = 0;
    for (bool b : seen) n += b ? 1u : 0u;
    return n;
}

double time_routes(const std::vector<ZVD_Monolith334>& monos, bool v2, int iters) {
    const auto t0 = Clock::now();
    uint64_t sink = 0;
    for (int it = 0; it < iters; ++it) {
        const auto& m = monos[static_cast<size_t>(it) % monos.size()];
        const ZvdSphericalCoord c = v2
            ? zvd_spherical_route_monolith_v2(m, 0x9E3779B97F4A7C15ULL)
            : zvd_spherical_route_monolith(m, 0x9E3779B97F4A7C15ULL);
        sink += c.sector_id;
    }
    const auto t1 = Clock::now();
    if (sink == 0xFFFFFFFFu) std::cerr << "";
    return std::chrono::duration<double, std::nano>(t1 - t0).count() / iters;
}

} // namespace

int main() {
    zvd_ensure_luts();

    uint64_t state = 0x9E3779B97F4A7C15ULL;
    std::vector<ZVD_Monolith334> monos;
    monos.reserve(1000);
    for (int i = 0; i < 1000; ++i) monos.push_back(make_mono(state));

    const size_t u1 = unique_sectors(monos, false);
    const size_t u2 = unique_sectors(monos, true);
    const double t1 = time_routes(monos, false, 20000);
    const double t2 = time_routes(monos, true, 20000);

    std::cout << "=== router projection A/B ===\n";
    std::cout << "v1 unique sectors: " << u1 << " / " << ZVD_SPHERE_SECTORS << "\n";
    std::cout << "v2 unique sectors: " << u2 << " / " << ZVD_SPHERE_SECTORS << "\n";
    std::cout << "v1 route: " << t1 << " ns/op\n";
    std::cout << "v2 route: " << t2 << " ns/op\n";
    std::cout << "v2/v1 time ratio: " << (t1 > 0.0 ? t2 / t1 : 0.0) << "x\n";

    require(u1 < 20, "v1 should be degenerate");
    require(u2 >= 100, "v2 should use most of the sphere");
    require(t2 < t1 * 3.0, "v2 should not be more than 3x slower");
    std::cout << "router_v2: PASS\n";
    return 0;
}
