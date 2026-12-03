#include "radio_link_clean.hpp"
#include <unistd.h>

int main() {
    int r = zvd_radio_link_evaluate("ZVD_RADIO_TEST", 0, 1.0);
    g_radio_rx_running.store(false);
    _exit(r == 1 ? 0 : 1);
}
