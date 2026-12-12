#include "watch_keyboard.h"

#if defined(HAS_WATCH_KEYBOARD)
#include "display.h"
#include "hal/inputs/gesture.h"
#include "utils.h"
#include <globals.h>

namespace {

// What a key does. Characters are typed as they are; the rest are commands.
enum KeyKind : uint8_t {
    K_CHAR,    // types label[0]
    K_GROUP,   // opens the letters of group `arg`
    K_SPACE,
    K_DEL,
    K_BACK,    // from a group back to the groups
    K_DIGITS,  // "123"
    K_SYMBOLS, // "#+="
    K_ABC,     // back to the letter groups
};

struct Key {
    char label[6];
    KeyKind kind;
    uint8_t arg;    // K_GROUP: the group
    uint8_t weight; // relative width within its row
    int x, y, w, h; // set by layout()
};

enum View : uint8_t { V_GROUPS, V_LETTERS, V_DIGITS, V_SYMBOLS, V_NUMPAD, V_HEX };

const char *const GROUPS[] = {".,?!", "abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"};
const char GROUP_DIGIT[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
const char *const PUNCT_ROWS[2] = {".,?!", "'-@:"};

const int MAX_KEYS = 28;
const int MAX_ROWS = 5;
Key keys[MAX_KEYS];
int keyCount = 0;
int rowStart[MAX_ROWS + 1]; // first key of each row; rowStart[rows] = keyCount
int rows = 0;

// The glass: panel rows, not tftHeight (the keyboard uses the strip the menus leave free)
inline int screenH() { return tftHeight + TOUCH_FOOTER_HEIGHT; }

// Layout, in panel pixels. The corners are rounded, so the top row holds only
// the centred title and the bottom row of keys stops short of the glass edge.
const int SIDE = 14;
const int FIELD_Y = 50;
const int FIELD_H = 60;
const int OK_W = 76;
const int KEYS_Y = FIELD_Y + FIELD_H + 12;
const int KEY_GAP = 8;
inline int keysBottom() { return screenH() - 34; }

void newRow() {
    rowStart[rows++] = keyCount;
    rowStart[rows] = keyCount;
}

void addKey(const char *label, KeyKind kind, uint8_t arg = 0, uint8_t weight = 1) {
    if (keyCount >= MAX_KEYS) return;
    Key &k = keys[keyCount++];
    strlcpy(k.label, label, sizeof(k.label));
    k.kind = kind;
    k.arg = arg;
    k.weight = weight;
    rowStart[rows] = keyCount;
}

void addChar(char c) {
    const char label[2] = {c, 0};
    addKey(label, K_CHAR);
}

void layout() {
    const int totalH = keysBottom() - KEYS_Y;
    const int keyH = (totalH - (rows - 1) * KEY_GAP) / rows;
    const int totalW = tftWidth - 2 * SIDE;
    for (int r = 0; r < rows; r++) {
        const int n = rowStart[r + 1] - rowStart[r];
        int weights = 0;
        for (int i = rowStart[r]; i < rowStart[r + 1]; i++) weights += keys[i].weight;
        const int unitW = (totalW - (n - 1) * KEY_GAP) / max(1, weights);
        int x = SIDE;
        for (int i = rowStart[r]; i < rowStart[r + 1]; i++) {
            Key &k = keys[i];
            k.w = unitW * k.weight + KEY_GAP * (k.weight - 1);
            k.h = keyH;
            k.x = x;
            k.y = KEYS_Y + r * (keyH + KEY_GAP);
            x += k.w + KEY_GAP;
        }
    }
}

void build(View view, int group) {
    keyCount = 0;
    rows = 0;
    switch (view) {
    case V_GROUPS:
        for (int g = 0; g < 9; g++) {
            if (g % 3 == 0) newRow();
            addKey(GROUPS[g], K_GROUP, g);
        }
        newRow();
        addKey("123", K_DIGITS);
        addKey("space", K_SPACE);
        addKey("del", K_DEL);
        break;
    case V_LETTERS: {
        const char *lower = group == 0 ? PUNCT_ROWS[0] : GROUPS[group];
        newRow();
        for (const char *p = lower; *p; p++) addChar(*p);
        newRow();
        if (group == 0) {
            for (const char *p = PUNCT_ROWS[1]; *p; p++) addChar(*p);
        } else {
            for (const char *p = lower; *p; p++) addChar(toupper(*p));
        }
        newRow();
        addKey("<", K_BACK, 0, 2); // wide: it is what a wrong group needs
        addChar(GROUP_DIGIT[group]);
        break;
    }
    case V_DIGITS:
        for (int d = 1; d <= 9; d++) {
            if ((d - 1) % 3 == 0) newRow();
            addChar('0' + d);
        }
        newRow();
        addKey("abc", K_ABC);
        addChar('0');
        addKey("#+=", K_SYMBOLS);
        break;
    case V_SYMBOLS: {
        const char *const symbolRows[] = {".,?!:", "@-_/;", "#&%$*", "+=()'"};
        for (const char *row : symbolRows) {
            newRow();
            for (const char *p = row; *p; p++) addChar(*p);
        }
        newRow();
        addKey("abc", K_ABC);
        addKey("123", K_DIGITS);
        addKey("del", K_DEL);
        break;
    }
    case V_NUMPAD:
        for (int d = 1; d <= 9; d++) {
            if ((d - 1) % 3 == 0) newRow();
            addChar('0' + d);
        }
        newRow();
        addChar('.');
        addChar('0');
        addKey("del", K_DEL);
        break;
    case V_HEX: {
        const char *const hexRows[] = {"0123", "4567", "89AB", "CDEF"};
        for (const char *row : hexRows) {
            newRow();
            for (const char *p = row; *p; p++) addChar(*p);
        }
        newRow();
        addKey("space", K_SPACE);
        addKey("del", K_DEL);
        break;
    }
    }
    layout();
}

void drawKey(const Key &k, bool pressed) {
    const bool command = k.kind != K_CHAR && k.kind != K_GROUP;
    const uint16_t fill =
        blendColors(bruceConfig.bgColor, bruceConfig.priColor, pressed ? 220 : command ? 30 : 70);
    tft.fillRoundRect(k.x, k.y, k.w, k.h, 14, fill);
    // One character: as large as the key allows. Words: the menu size.
    const int len = strlen(k.label);
    int size = len == 1 ? min(k.h / LH - 1, FG) : FM;
    while (size > FP && len * LW * size > k.w - 8) size--;
    tft.setTextSize(size);
    tft.setTextColor(pressed ? bruceConfig.bgColor : bruceConfig.priColor, fill);
    tft.drawCentreString(k.label, k.x + k.w / 2, k.y + (k.h - LH * size) / 2 + size / 2, 1);
}

void drawKeys() {
    tft.fillRect(0, KEYS_Y, tftWidth, screenH() - KEYS_Y, bruceConfig.bgColor);
    for (int i = 0; i < keyCount; i++) drawKey(keys[i], false);
}

// A masked field gets a show / hide button between the text and OK
bool masked = false;
const int EYE_W = 64;
inline int fieldX() { return SIDE + 16; }
inline int fieldW() {
    return tftWidth - 2 * (SIDE + 16) - OK_W - KEY_GAP - (masked ? EYE_W + KEY_GAP : 0);
}
inline int eyeX() { return fieldX() + fieldW() + KEY_GAP; }
inline int okX() { return eyeX() + (masked ? EYE_W + KEY_GAP : 0); }

void drawEye(bool reveal) {
    if (!masked) return;
    const uint16_t fill = blendColors(bruceConfig.bgColor, bruceConfig.priColor, reveal ? 200 : 60);
    tft.fillRoundRect(eyeX(), FIELD_Y, EYE_W, FIELD_H, 16, fill);
    // What a tap gives: the letters while hidden, the stars while shown
    tft.setTextSize(FP);
    tft.setTextColor(reveal ? bruceConfig.bgColor : bruceConfig.priColor, fill);
    tft.drawCentreString(reveal ? "***" : "abc", eyeX() + EYE_W / 2, FIELD_Y + (FIELD_H - LH * FP) / 2 + 1, 1);
}

void drawField(const String &text, bool mask, bool reveal) {
    const uint16_t fill = blendColors(bruceConfig.bgColor, bruceConfig.priColor, 25);
    tft.fillRoundRect(fieldX(), FIELD_Y, fieldW(), FIELD_H, 16, fill);
    // The end of the text is what is being typed: show the tail that fits, then a steady cursor
    const int maxChars = max(1, (fieldW() - 28) / (LW * FM));
    String shown = text;
    if (mask && !reveal) {
        shown = "";
        for (size_t i = 0; i < text.length(); i++) shown += '*';
    }
    if ((int)shown.length() > maxChars) shown = shown.substring(shown.length() - maxChars);
    tft.setTextSize(FM);
    tft.setTextColor(bruceConfig.priColor, fill);
    tft.setTextDatum(TL_DATUM);
    const int tx = fieldX() + 12, ty = FIELD_Y + (FIELD_H - LH * FM) / 2 + 1;
    tft.drawString(shown, tx, ty, 1);
    tft.fillRect(tx + shown.length() * LW * FM + 2, ty - 2, 3, LH * FM + 2, bruceConfig.secColor);
}

void drawOk(bool pressed) {
    const uint16_t fill = pressed ? bruceConfig.secColor : bruceConfig.priColor;
    tft.fillRoundRect(okX(), FIELD_Y, OK_W, FIELD_H, 16, fill);
    tft.setTextSize(FM);
    tft.setTextColor(bruceConfig.bgColor, fill);
    tft.drawCentreString("OK", okX() + OK_W / 2, FIELD_Y + (FIELD_H - LH * FM) / 2 + 1, 1);
}

void drawTitle(const String &title) {
    // Only the middle of the top row is clear of the corners
    const int maxChars = (tftWidth - 2 * 70) / (LW * FP);
    String t = title;
    if ((int)t.length() > maxChars) t = t.substring(0, maxChars - 2) + "..";
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.secColor, bruceConfig.bgColor);
    tft.drawCentreString(t, tftWidth / 2, 22, 1);
}

} // namespace

String watchKeyboard(const String &initial, int maxSize, const String &title, bool mask, WatchKeyboardMode mode) {
    const View home = mode == WATCH_KB_NUMBER ? V_NUMPAD : mode == WATCH_KB_HEX ? V_HEX : V_GROUPS;
    String text = initial;
    View view = home;
    bool reveal = false;

    const bool zonesBefore = touchZoneOutsideFooterEnabled;
    touchZoneOutsideFooterEnabled = false; // taps are hit-tested here, not turned into keys

    masked = mask;
    tft.fillScreen(bruceConfig.bgColor);
    drawTitle(title);
    drawField(text, mask, reveal);
    drawEye(reveal);
    drawOk(false);
    build(view, 0);
    drawKeys();
    hal_touch_gesture_cancel();

    int lastKey = -1;
    unsigned long lastTapMs = 0;
    bool done = false, cancelled = false;

    auto show = [&](View v, int group) {
        view = v;
        build(v, group);
        drawKeys();
        lastKey = -1;
    };

    while (!done) {
        const uint8_t swipe = checkSwipe();
        const bool esc = check(EscPress); // a back swipe raises it as well: take both at once
        if (swipe == SWIPE_BACK || esc) {
            // Back out of a group first; from the first page it cancels
            if (view == V_LETTERS) show(home, 0);
            else {
                cancelled = true;
                break;
            }
            continue;
        }
        if (check(SelPress)) break; // the button confirms
        check(NextPress);
        check(PrevPress);

        if (touchPoint.pressed) {
            const int tx = touchPoint.x, ty = touchPoint.y;
            touchPoint.pressed = false;
            const unsigned long nowMs = millis();

            if (ty >= FIELD_Y && ty < FIELD_Y + FIELD_H) {
                if (tx >= okX()) {
                    drawOk(true);
                    delay(90);
                    break;
                }
                if (mask && nowMs - lastTapMs > 300) { // the button, or the field itself: show / hide
                    reveal = !reveal;
                    drawField(text, mask, reveal);
                    drawEye(reveal);
                }
                lastTapMs = nowMs;
                continue;
            }

            int hit = -1;
            for (int i = 0; i < keyCount; i++) {
                const Key &k = keys[i];
                // The gaps belong to the keys: a tap between two keys still lands on one
                if (tx >= k.x - KEY_GAP / 2 && tx < k.x + k.w + KEY_GAP / 2 && ty >= k.y - KEY_GAP / 2 &&
                    ty < k.y + k.h + KEY_GAP / 2) {
                    hit = i;
                    break;
                }
            }
            if (hit < 0) continue;
            // A finger held down sends its tap again and again. Only delete repeats.
            const bool repeat = hit == lastKey && nowMs - lastTapMs < 260;
            lastKey = hit;
            lastTapMs = nowMs;
            const Key k = keys[hit]; // a copy: show() rebuilds the keys
            if (repeat && k.kind != K_DEL) continue;

            drawKey(k, true);
            delay(repeat ? 20 : 70);

            switch (k.kind) {
            case K_GROUP: show(V_LETTERS, k.arg); break;
            case K_BACK: show(home, 0); break;
            case K_DIGITS: show(V_DIGITS, 0); break;
            case K_SYMBOLS: show(V_SYMBOLS, 0); break;
            case K_ABC: show(V_GROUPS, 0); break;
            case K_DEL:
                if (text.length()) text.remove(text.length() - 1);
                drawField(text, mask, reveal);
                drawKey(k, false);
                break;
            case K_SPACE:
            case K_CHAR:
                if ((int)text.length() < maxSize) text += k.kind == K_SPACE ? ' ' : k.label[0];
                drawField(text, mask, reveal);
                if (view == V_LETTERS) show(home, 0); // a letter was picked: back to the groups
                else drawKey(k, false);
                break;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }

    touchZoneOutsideFooterEnabled = zonesBefore;
    hal_touch_gesture_cancel();
    tft.fillScreen(bruceConfig.bgColor);
    return cancelled ? String("\x1B") : text;
}

#endif
