#define ZVD_HAS_DATACENTER_CORE 1
#define ZVD_NO_MAIN 1
#include "13.11_zvd_aero_jet_fadec_v30.hpp"

int main() {
    int r1 = zvd_aero_jet_fadec_evaluate("ZVD_JET_FADEC", 0, 1.0);
    int r2 = zvd_aero_jet_fadec_evaluate("ZVD_JET_AFTERBURNER", 0, 1.5);
    return (r1 == 1 && r2 == 1) ? 0 : 1;
}
