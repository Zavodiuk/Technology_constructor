#include "13.11_zvd_apple_silicon_accel_v30.hpp"

int main() {
    int8_t gl = 0;
    uint32_t purged = 0;
    int8_t v = zvd_apple_swift_bridge_eval(0.08f, 0.70f, 0.35f, 0.25f, 0, 8192u, 1, &gl, &purged);
    return (v >= 0) ? 0 : 1;
}
