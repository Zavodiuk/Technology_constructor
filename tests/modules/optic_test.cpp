#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main
#include "turbo_optic_clean.hpp"
#include <unistd.h>

int main() {
    int r = zvd_turbo_optic_evaluate("ZVD_TURBO_OPTIC", 0, 1.0);
    g_rx_listener_running.store(false);
    _exit(r == 1 ? 0 : 1);
}
