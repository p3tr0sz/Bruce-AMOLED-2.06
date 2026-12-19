#ifndef __CLOCK_APPS_H__
#define __CLOCK_APPS_H__

// Stopwatch, Timer and Alarm as apps of their own. Their state is kept while the app is closed:
// a running timer or an enabled alarm keeps counting, and rings (full screen, Stop / Snooze),
// over whatever app is open: check() polls the engine (clockServiceFromCheck in globals.h).

void stopwatchApp();
void timerApp();
void alarmApp();

// Checks the running timer, snooze and alarms; shows the ring screen when one is due.
// Cheap (rate limited); called from runMainThreadActions() and the clock app loops.
// Returns true when it took over the screen, so the caller should redraw.
bool clockEngineTick();

#endif
