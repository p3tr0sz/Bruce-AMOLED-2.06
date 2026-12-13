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
    void *state = nullptr; // SpinState of this indicator's spinner task (watch UI only)
};

// Shown the instant an app is launched from a menu, before its own first frame. Names the app
// over a dot ring so a slow start shows what is opening instead of a frozen-looking menu. A
// single static frame (the launcher is on the main task, so it cannot animate while the app
// blocks): the app's first draw replaces it. No-op off the watch UI.
void showAppLaunch(const String &label);
