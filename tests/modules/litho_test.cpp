#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main
#define alignas(x)
#include "13.11_zvd_litho_fabric_v30.hpp"
#undef alignas
#include <cstdio>

int main() {
    int r1 = zvd_litho_fabric_evaluate("ZVD_LITHO_COMPILE", 0, 1.0);
    int r2 = zvd_litho_fabric_evaluate("ZVD_LITHO_ENGRAVE", 0, 1.0);
    std::remove("zvd_autonomous_litho.nc");
    std::remove("zvd_autonomous_engraving.nc");
    std::remove("zvd_litho_projection.nc");
    std::remove("zvd_litho_engraving.nc");
    return (r1 == 1 && r2 == 1) ? 0 : 1;
}
