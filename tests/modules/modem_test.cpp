#define ZVD_HAS_DATACENTER_CORE 1
#include "13.11_ZVD_QR_Messenger_v34.hpp"
#include "moire_modem_clean.hpp"
#include <unistd.h>

int main() {
    int r = zvd_moire_modem_evaluate("ZVD_MOIRE_MODEM_TEST", 0, 1.0);
    g_radio_rx_running.store(false);
    _exit(r == 1 ? 0 : 1);
}
