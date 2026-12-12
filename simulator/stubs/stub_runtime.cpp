// What happens when the UI reaches a firmware feature the simulator does not
// build (radio, BLE, RFID, network...): tell the user and go back to the menu.
#include "../host/sim.h"
#include "core/display.h"
#include <cstdio>

namespace sim {

void unavailable(const char *what) {
    static thread_local bool reporting = false;
    if (!opt.quietStubs) fprintf(stderr, "[sim] not available in the simulator: %s\n", what);
    if (!onFirmwareThread() || reporting) throw Unavailable{what};
    reporting = true;
    try {
        displayWarning("Not in simulator", true);
    } catch (...) {
        reporting = false;
        throw;
    }
    reporting = false;
    throw Unavailable{what};
}

} // namespace sim

// Target of every stub in generated_stubs.cpp.
//
// On the UI thread the call never returns: the exception unwinds the menu
// stack up to loop() (host/main.cpp). On any other task there is nothing to
// unwind to, so the call is logged and reports "0 / false / nullptr".
extern "C" uintptr_t sim_stub_hit(const char *name) {
    if (sim::onFirmwareThread()) sim::unavailable(name);
    if (!sim::opt.quietStubs) fprintf(stderr, "[sim] not available in the simulator: %s (background task)\n", name);
    return 0;
}
