#ifndef __WATCH_HOME_H__
#define __WATCH_HOME_H__

// Home screen for watches (-DHAS_WATCH_HOME, needs HAS_TOUCH_GESTURES): the time, the date,
// the battery and a few shortcuts. Swiping up (or any button) opens the app grid, which is
// the regular main menu; swiping down from its first page, or Esc there, comes back here.

// Set by the main menu to ask loop() for the home screen instead of another menu pass.
extern volatile bool watchHomeRequested;

// Shows the home screen. Returns when the user wants the app grid.
void watchHome();

#endif
