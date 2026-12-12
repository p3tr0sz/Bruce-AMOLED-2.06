#pragma once
#include <Arduino.h>

// Shown while the main task is inside a call that blocks for seconds (a WiFi or BLE scan).
//
// On the watch UI (-DHAS_WATCH_HOME) it clears the screen and animates a ring of dots above
// the text from a task of its own, so a wait does not look like a freeze. Elsewhere it is
// displayTextLine(text) and nothing more.
//
// The owner must not draw while it is alive: call stop(), or let it go out of scope, first.
class BusyIndicator {
public:
    explicit BusyIndicator(const String &text);
    ~BusyIndicator() { stop(); }
    void stop();

    BusyIndicator(const BusyIndicator &) = delete;
    BusyIndicator &operator=(const BusyIndicator &) = delete;

private:
    bool active = false;
};
