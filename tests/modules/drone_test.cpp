#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main
#undef ZVD_REGISTER_CARTRIDGE_CTX
#undef ZVD_REGISTER_CARTRIDGE
#include "drone_clean.hpp"
#include <unistd.h>

int main() {
    int r1 = zvd_tactical_drone_evaluate("ZVD_DRONE_OTH", 0, 1.0);
    int r2 = zvd_tactical_drone_evaluate("ZVD_DRONE_SATCOM", 0, 1.0);
    g_radio_rx_running.store(false);
    _exit((r1 == 1 && r2 == 1 && g_drone_control_tx.load() >= 2) ? 0 : 1);
}
