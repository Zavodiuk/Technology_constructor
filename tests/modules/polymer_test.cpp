#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main
#define alignas(x)
#include "13.11_zvd_polymer_fiber_v30.hpp"
#undef alignas
#include <cstdio>

int main() {
    int r1 = zvd_polymer_fiber_evaluate("ZVD_FIBER_EXTRUSION", 0, 1.0);
    int r2 = zvd_polymer_fiber_evaluate("ZVD_FIBER_HIGH_SPEED", 0, 6.0);
    std::remove("zvd_kevlar_extrusion.nc");
    std::remove("zvd_kevlar_high_speed.nc");
    return (r1 == 1 && r2 == 1 && g_polymer_extrusion_jobs.load() >= 2 && g_polymer_thermal_trips.load() >= 1) ? 0 : 1;
}
