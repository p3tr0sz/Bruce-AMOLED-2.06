#pragma once
#include <Arduino.h>

// Full-screen keyboard for watch-sized touch panels (-DHAS_WATCH_KEYBOARD).
//
// A QWERTY row of ten keys is about 3 mm a key on a 2" watch. This one keeps
// every key big by taking two taps per letter, the way a phone keypad groups
// them: first the group (abc, def, ...), then the letter, lower case in the
// top row and upper case under it, so there is no shift key either.
//
//   .,?!  abc   def         a  b  c
//   ghi   jkl   mno   ->    A  B  C
//   pqrs  tuv   wxyz        <-    2
//   123  space  del
//
// "123" opens digits, "#+=" symbols. Number and hex fields get their own pad.
// OK is beside the text field; swiping right from the edge, or the back
// button, cancels. Tapping a masked field shows or hides the password.

#if defined(HAS_WATCH_KEYBOARD)

enum WatchKeyboardMode { WATCH_KB_TEXT, WATCH_KB_NUMBER, WATCH_KB_HEX };

// Returns the text, or the ASCII ESC character ("\x1B") when cancelled: the
// contract of keyboard() in mykeyboard.h.
String watchKeyboard(
    const String &text, int maxSize, const String &title, bool mask, WatchKeyboardMode mode = WATCH_KB_TEXT
);

#endif
