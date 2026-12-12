// Hand-written replacements for the few module entry points that run during
// boot or on every screen refresh, where the generic "not available" stub
// (generated_stubs.cpp) would be wrong.
#include "core/serial_commands/cli.h"
#include "core/serialcmds.h"
#include "core/wifi/wifi_common.h"
#include "modules/rf/rf_utils.h"
#include <globals.h>

// The serial command line is not part of the simulator: no commands registered.
SerialCli::SerialCli() {}
void startSerialCommandsHandlerTask(bool) {}

// No CC1101 on the board.
void initCC1101once(SPIClass *) {}

// Called when leaving Wi-Fi features; there is no radio to switch off.
void wifiDisconnect() {
    wifiConnected = false;
    wifiIP = "";
}

// ---- globals owned by modules that are not built ----
#include "../host/sim.h"
#include "core/wifi/wg.h"
#include "modules/badusb_ble/ducky_typer.h"
#include "modules/bjs_interpreter/interpreter.h"
#include "modules/wifi/wifi_recover.h"

bool isConnectedWireguard = false;
HIDInterface *hid_usb = nullptr;
HIDInterface *hid_ble = nullptr;
TaskHandle_t interpreterTaskHandler = nullptr;

// Declared with C linkage, so the stub generator (C++ symbols only) skips it.
void wifi_recover_menu() { sim::unavailable("wifi_recover_menu()"); }

// The board has no buzzer: silent, and not a missing feature (setup() beeps).
#include "modules/others/audio.h"
void _tone(unsigned int, unsigned long, PlaybackMode) {}
