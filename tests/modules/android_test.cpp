#include <cstdint>
#include "13.11_zvd_android_mobile_accel_v30.hpp"

int main() {
    ZvdAndroidDoubleFoldEngine eng;
    eng.set_profile(ZvdAndroidProfile::TURBO_BOOST);
    auto r = eng.execute_double_fold({0.04f, 0.55f, 0.50f, 85.0f, 4096});
    return (r.purged_bytes == 4096u) ? 0 : 1;
}
