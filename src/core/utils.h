#ifndef __UTILS_H__
#define __UTILS_H__
#include <Arduino.h>
#include <Wire.h>
#include <globals.h>
#include <functional>
#include <vector>
void backToMenu();
void addOptionToMainMenu();
int getBattery() __attribute__((weak));
void updateClockTimezone();
#if !defined(HAS_RTC)
void restorePersistedClock();
#endif
void updateTimeStr(struct tm timeInfo);
void showDeviceInfo();
String formatTimeDecimal(uint32_t totalMillis);
String getOptionsJSON();

// Run UI work on the main task. Other tasks (serial CLI, web) must not start menus or draw:
// they post an action here and the main loop / menu loop runs it. false when the queue is full.
bool postMainThreadAction(std::function<void()> fn);
// Called by the main task; runs queued actions and returns true if any ran.
bool runMainThreadActions();

// Copy of the menu the main task is showing, for other tasks (serial CLI, web) to read.
// They must not touch the global `options` vector: the main task rewrites it freely.
struct OptionsSnapshot {
    String menuLabel;
    uint8_t menuType = 0;
    int active = 0;
    std::vector<String> labels;
};
void publishOptionsSnapshot(const std::vector<Option> &opts, int active, uint8_t menuType, const char *label);
bool copyOptionsSnapshot(OptionsSnapshot &out);
void touchHeatMap(struct BruceTouchPoint t);
void i2c_bulk_write(TwoWire *wire, uint8_t addr, const uint8_t *bulk_data);
void printMemoryUsage(const char *msg = "");
String repeatString(int length, String character);
String formatBytes(uint64_t bytes);
#endif
