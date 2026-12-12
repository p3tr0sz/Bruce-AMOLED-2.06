#ifndef BRUCE_HAL_INPUTS_GESTURE_H
#define BRUCE_HAL_INPUTS_GESTURE_H

#include <stdint.h>

struct BruceTouchPoint; // include/globals.h

// What a finger did, for boards that report the touch panel continuously
// (finger down / moving / lifted) instead of one sample per press.
//
//   tap           touchPoint + the usual touchHeatMap() zones, sent when the
//                 finger lifts, at the spot where it landed
//   press & hold  the same tap, repeated while the finger rests, at the spot
//                 it is on now (key repeat, dragging a slider)
//   swipe         touchSwipe; vertical ones repeat as the finger keeps
//                 travelling, so a list can follow it row by row
//
// touchSwipe is cleared by the input task like the button flags; read it with
// checkSwipe() (include/globals.h).
enum TouchSwipe : uint8_t {
    SWIPE_NONE = 0,
    SWIPE_UP,    // finger moved towards the top: content scrolls on
    SWIPE_DOWN,  // finger moved towards the bottom
    SWIPE_LEFT,  // finger moved towards the left
    SWIPE_RIGHT, // finger moved towards the right
    SWIPE_BACK,  // SWIPE_RIGHT that started at the left edge: go back
};

// Call on every pass of InputHandler(): `down` says whether a finger is on the
// panel, `t` is where (rotated to screen coordinates; ignored when !down).
// Returns true when this call sent a tap or a swipe (the moment for haptic
// feedback).
bool hal_touch_gesture_feed(bool down, const BruceTouchPoint &t);

// Raw mode, for a screen with something to drag (a slider): no swipes and no waiting for the
// lift, the finger position is sent as taps from the moment it lands, as fast as they are read.
// Turn it off again when leaving the screen.
void hal_touch_gesture_raw(bool on);

// Ignore the rest of the touch in progress, until the finger lifts. For a screen that just
// changed under the finger: what follows was meant for the screen that is gone. Safe to call
// from any task, and when nothing is touching.
void hal_touch_gesture_cancel();

#endif
