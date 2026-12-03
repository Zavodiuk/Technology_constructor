#define ZVD_HAS_DATACENTER_CORE 1
#define ZVD_NO_MAIN 1
#include "13.11_zvd_ice_engine_v30.hpp"

int main() {
    int r1 = zvd_ice_engine_evaluate("ZVD_ICE_ECU", 0, 1.0);
    int r2 = zvd_ice_engine_evaluate("ZVD_ICE_SPORT", 0, 1.5);
    return (r1 == 1 && r2 == 1) ? 0 : 1;
}
