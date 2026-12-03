#include <cstdint>
#include "13.11_zvd_chromeos_web_accel_v30.hpp"

int main() {
    ZvdChromeOsDoubleFoldEngine eng;
    eng.set_profile(ZvdChromeOsProfile::MEET_WEBGPU_BOOST);
    auto r = eng.execute_double_fold({0.03f, 0.70f, 0.40f, 0.55f, 8192});
    return (r.purged_bytes == 8192u) ? 0 : 1;
}
