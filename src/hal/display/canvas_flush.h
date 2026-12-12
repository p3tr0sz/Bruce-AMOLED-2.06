#pragma once
#include <stdint.h>

// Pushes a USE_CANVAS framebuffer (Arduino_GFX backend) to the panel.
//
// With USE_CANVAS, drawing only changes a framebuffer in PSRAM and somebody
// has to send it to the glass. The core does that for e-paper boards only, so
// a board with a canvas in front of a normal panel starts this task (build
// flag CANVAS_FLUSH_TASK, call from _pre_storage_gpio(): the framebuffer
// exists from there on). Without it the screen stays black.
//
// The task compares the framebuffer with what the panel shows, in horizontal
// bands, and sends only the bands that changed.

#if defined(CANVAS_FLUSH_TASK)

// Starts the task (once). setPanelBrightness, if given, is how the task writes
// a brightness value to the panel; see hal_canvas_flush_brightness().
void hal_canvas_flush_start(void (*setPanelBrightness)(uint8_t value) = nullptr);

// Hands a brightness value to the task, which writes it between two frames:
// on a QSPI AMOLED it is a register write on the bus the frames go over, and
// from another task it could land in the middle of one. Returns false when
// the task is not running; the caller then writes the value itself.
bool hal_canvas_flush_brightness(uint8_t value);

// Input is coming in: look at the framebuffer at the fast rate for a while.
void hal_canvas_flush_wake();

// The panel's bus has one writer at a time. Core code that sends the panel a
// command itself (rotation, inversion) holds one of these meanwhile, so the
// command cannot land in the middle of a frame the task is sending; a command
// mangled that way can leave the panel white and deaf. When it goes out of
// scope the whole frame is sent again.
struct CanvasFlushPause {
    CanvasFlushPause();
    ~CanvasFlushPause();
};

#else

struct CanvasFlushPause {};

#endif
