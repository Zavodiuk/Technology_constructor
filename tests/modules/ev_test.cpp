#include <cmath>
#define ZVD_HAS_DATACENTER_CORE 1
#define ZVD_NO_MAIN 1
#define ZVD_DIM_120 120U
static float ZVD_SIN_360[360];
static float ZVD_COS_360[360];
inline void zvd_ensure_luts(void) {
    for (int i = 0; i < 360; ++i) {
        double r = i * (3.14159265358979323846 / 180.0);
        ZVD_SIN_360[i] = static_cast<float>(std::sin(r));
        ZVD_COS_360[i] = static_cast<float>(std::cos(r));
    }
}
#include "13.11_zvd_ev_inverter_v30.hpp"

int main() {
    int r1 = zvd_ev_inverter_evaluate("ZVD_EV_INVERTER", 0, 1.0);
    int r2 = zvd_ev_inverter_evaluate("ZVD_EV_OVERDRIVE", 0, 1.5);
    return (r1 == 1 && r2 == 1) ? 0 : 1;
}
