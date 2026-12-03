#include <cstdint>
#include "13.11_zvd_windows_desktop_accel_v30.hpp"

int main() {
    ZvdDesktopConsoleAccel accel;
    ZvdDesktopTelemetryPacket pkt{2048, 0.05, 0.35, 0.40};
    std::array<int, 4> imp{1, -1, 2, 0};
    auto rep = accel.execute_firmware_cycle(std::span(&pkt, 1), std::span(imp));
    return (rep.captured_signals == 1) ? 0 : 1;
}
