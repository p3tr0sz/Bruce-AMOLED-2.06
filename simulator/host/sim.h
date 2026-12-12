// Virtual Waveshare ESP32-S3-Touch-AMOLED-2.06: the state shared between the
// SDL front end (main thread) and the firmware threads.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace sim {

struct Options {
    std::string dataDir = "data"; // holds sd/, littlefs/ and nvs/
    bool headless = false;        // no window, driven by --script only
    bool strictPanel = true;      // model the CO5300 address-window quirk
    int cornerMode = 1;           // 0 = raw panel, 1 = bezel mask, 2 = x-ray
    float scale = 1.0f;
    bool quietStubs = false;
    bool tracePanel = false;      // log controller commands (not pixel data)
};
extern Options opt;

// ---- Wiring ------------------------------------------------------------
// Same numbers as boards/waveshare-amoled-2-06/interface.cpp, which keeps
// them private.
constexpr int kBootPin = 0;
constexpr int kTouchIntPin = 38;
constexpr uint8_t kTouchAddr = 0x38;

// ---- GPIO ---------------------------------------------------------------
// Level seen by digitalRead(). Inputs idle HIGH (every input the board uses
// has a pull-up); the front end drives them LOW while a button is held.
void gpioDrive(int pin, int level);

// ---- I2C ----------------------------------------------------------------
struct I2CDevice {
    virtual ~I2CDevice() = default;
    virtual void write(const uint8_t *data, size_t len) = 0;
    virtual size_t read(uint8_t *data, size_t len) = 0;
};
void i2cAttach(uint8_t address, I2CDevice *device);
I2CDevice *i2cFind(uint8_t address);

// ---- Touch panel (FT3168 @ 0x38, INT on kTouchIntPin) -----------------------
void touchSet(bool down, int x, int y);

// ---- PMU (AXP2101) ------------------------------------------------------
struct Pmu {
    std::atomic<int> percent{87};
    std::atomic<bool> batteryPresent{true};
    std::atomic<bool> charging{false};
    std::atomic<bool> pkeyShort{false};
    std::atomic<bool> pkeyLong{false};
    std::atomic<bool> shutdown{false};
};
extern Pmu pmu;

// ---- Lifecycle ----------------------------------------------------------
// Thrown by a stubbed firmware entry point (radio, BLE, ...). It unwinds the
// menu stack back to loop(), which redraws the main menu.
struct Unavailable {
    const char *what;
};
[[noreturn]] void unavailable(const char *what);
bool onFirmwareThread();
void markFirmwareThread();
[[noreturn]] void restart();
void setArgv(char **argv);
extern std::atomic<bool> exiting;

std::string dataPath(const char *sub);
uint64_t nowMicros();

} // namespace sim
