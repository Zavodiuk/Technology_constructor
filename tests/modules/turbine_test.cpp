#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main
#define alignas(x)
#include "13.11_zvd_aero_turbine_v30.hpp"
#undef alignas
#include <cstdio>

int main() {
    int bus_res = zvd_aero_turbine_evaluate("ZVD_TURBINE_PRINT", 0, 1.0);
    std::remove("zvd_turbine_blade_print.nc");
    return (bus_res == 1) ? 0 : 1;
}
