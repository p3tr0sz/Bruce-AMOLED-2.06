#ifndef __WATCH_HOME_H__
#define __WATCH_HOME_H__

// Home screen for watches (-DHAS_WATCH_HOME, needs HAS_TOUCH_GESTURES): the time, the date,
// the battery and a few shortcuts. Swiping up (or any button) opens the app grid, which is
// the regular main menu; swiping down from its first page, or Esc there, comes back here.

// Set by the main menu to ask loop() for the home screen instead of another menu pass.
extern volatile bool watchHomeRequested;

// Shows the home screen. Returns when the user wants the app grid.
void watchHome();

// Power button. The board's InputHandler() calls requestPowerMenu() on a short press; the
// menu loop and the home screen pick the request up with takePowerMenuRequest() and show
// watchPowerMenu() (Power off / Restart / Deep sleep / Cancel). A request nobody took within
// a moment (an app was in front) is dropped, so the menu does not pop up later out of nowhere.
void requestPowerMenu();
bool takePowerMenuRequest();
void watchPowerMenu();

#endif
