#include "watch_home.h"
#include <Arduino.h>

volatile bool watchHomeRequested = true; // the watch starts on its home screen

static volatile unsigned long powerMenuRequestMs = 0; // 0: none

void requestPowerMenu() { powerMenuRequestMs = millis() | 1; }

bool takePowerMenuRequest() {
    const unsigned long at = powerMenuRequestMs;
    if (!at) return false;
    powerMenuRequestMs = 0;
    return millis() - at < 1500;
}

#if defined(HAS_WATCH_HOME)
#include "display.h"
#include "hal/inputs/gesture.h"
#include "main_menu.h"
#include "mykeyboard.h"
#include "sd_functions.h"
#include "settings.h"
#include "wifi/wifi_common.h"
#include <WiFi.h>
#include "utils.h"
#include "modules/others/clock_apps.h"
#include <globals.h>
#include <interface.h>

namespace {

// The home screen is drawn on the whole glass, including the strip the menus keep free at
// the bottom, so it works in panel rows rather than tftHeight.
inline int screenH() { return tftHeight + TOUCH_FOOTER_HEIGHT; }

struct Tile {
    MenuItemInterface *item;
    int x, y, w, h;
};
const int TILE_COUNT = 4;
Tile tiles[TILE_COUNT];
int tileCount = 0;

struct tm now() {
#if defined(HAS_RTC)
    return _rtc.getTimeStruct();
#else
    return rtc.getTimeStruct();
#endif
}

// Shortcuts: the first enabled entries of this list, in this order.
void pickTiles() {
    MenuItemInterface *wanted[] = {
        &mainMenu.wifiMenu, &mainMenu.bleMenu,  &mainMenu.fileMenu, &mainMenu.configMenu,
        &mainMenu.rfMenu,   &mainMenu.rfidMenu, &mainMenu.irMenu,   &mainMenu.othersMenu,
    };
    const std::vector<String> &hidden = bruceConfig.disabledMenus;
    tileCount = 0;
    for (MenuItemInterface *item : wanted) {
        if (tileCount == TILE_COUNT) break;
        if (find(hidden.begin(), hidden.end(), item->getName()) != hidden.end()) continue;
        tiles[tileCount++].item = item;
    }

    // Two rows of two, in the lower half, clear of the bottom corners.
    const int gap = 12;
    const int w = (tftWidth - 2 * 34 - gap) / 2;
    const int h = 88;
    const int top = screenH() - 60 - 2 * h - gap;
    for (int i = 0; i < tileCount; i++) {
        tiles[i].x = 34 + (i % 2) * (w + gap);
        tiles[i].y = top + (i / 2) * (h + gap);
        tiles[i].w = w;
        tiles[i].h = h;
    }
}

void drawTile(const Tile &t, bool pressed = false) {
    const uint16_t fill = blendColors(bruceConfig.bgColor, bruceConfig.priColor, pressed ? 140 : 40);
    tft.fillRoundRect(t.x, t.y, t.w, t.h, 18, fill);
    const int box = t.h - 28;
    t.item->drawIconInBox(t.x + 12 + box / 2, t.y + t.h / 2, box, bruceConfig.priColor, fill);
    // One size below the body text: the tile is narrow and "Config" has to fit beside the icon
    const int labelSize = FP > 2 ? FP - 1 : FP;
    tft.setTextSize(labelSize);
    tft.setTextColor(bruceConfig.priColor, fill);
    tft.setTextDatum(TL_DATUM);
    const int textX = t.x + 12 + box + 10;
    const int maxChars = max(1, (t.x + t.w - 8 - textX) / (LW * labelSize));
    tft.drawString(t.item->getName().substring(0, maxChars), textX, t.y + (t.h - LH * labelSize) / 2, 1);
}

void drawBattery() {
    const int bat = getBattery();
    String text = isCharging() ? "CHG " : "";
    text += String(bat) + "%";
    tft.setTextSize(FP);
    tft.setTextColor(bat < 16 ? TFT_RED : bruceConfig.priColor, bruceConfig.bgColor);
    tft.fillRect(tftWidth / 2 - 60, 22, 120, LH * FP, bruceConfig.bgColor);
    tft.drawCentreString(text, tftWidth / 2, 22, 1);
}

// The time as large as fits between the corners, the date under it.
void drawTime(const struct tm &t) {
    char buf[24];
    int hour = t.tm_hour;
    if (!bruceConfig.clock24hr) hour = hour % 12 == 0 ? 12 : hour % 12;
    snprintf(buf, sizeof(buf), "%02d:%02d", hour, t.tm_min);

    const int size = max(FG, (tftWidth - 2 * 34) / (5 * LW));
    const int timeY = 64;
    tft.fillRect(0, timeY, tftWidth, LH * size, bruceConfig.bgColor);
    tft.setTextSize(size);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawCentreString(buf, tftWidth / 2, timeY, 1);

    const int dateY = timeY + LH * size + 12;
    tft.fillRect(0, dateY, tftWidth, LH * FM, bruceConfig.bgColor);
    tft.setTextSize(FM);
    tft.setTextColor(bruceConfig.secColor, bruceConfig.bgColor);
    if (clock_set) {
        static const char *days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        snprintf(buf, sizeof(buf), "%s %d %s", days[t.tm_wday % 7], t.tm_mday, months[t.tm_mon % 12]);
        tft.drawCentreString(buf, tftWidth / 2, dateY, 1);
    } else {
        tft.drawCentreString("Clock not set", tftWidth / 2, dateY, 1);
    }
}

// ---- Status panel: pulled down from the home screen ----
// What other devices keep in the status bar. This glass has no room for it up there (the
// corners of the top row are behind the bezel), so it gets a screen of its own.

const int BRIGHT_STEPS[] = {10, 40, 70, 100};
const int BRIGHT_COUNT = 4;
const int PANEL_X = 40;
inline int panelW() { return tftWidth - 2 * PANEL_X; }
inline int brightY() { return screenH() - 150; }
const int BRIGHT_H = 70;

void panelRow(int y, const char *label, const String &value, uint16_t valueColor) {
    tft.setTextSize(FP);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(bruceConfig.secColor, bruceConfig.bgColor);
    tft.drawString(label, PANEL_X, y + 6, 1);
    tft.setTextSize(FM);
    tft.setTextColor(valueColor, bruceConfig.bgColor);
    tft.drawRightString(value, PANEL_X + panelW(), y, 1);
    tft.drawFastHLine(PANEL_X, y + LH * FM + 10, panelW(), blendColors(bruceConfig.bgColor, bruceConfig.priColor, 60));
}

void drawBrightButtons() {
    const int gap = 8;
    const int w = (panelW() - (BRIGHT_COUNT - 1) * gap) / BRIGHT_COUNT;
    // The step in use is the one closest to the current setting
    int current = 0;
    for (int i = 1; i < BRIGHT_COUNT; i++)
        if (abs(BRIGHT_STEPS[i] - bruceConfig.bright) < abs(BRIGHT_STEPS[current] - bruceConfig.bright)) current = i;
    for (int i = 0; i < BRIGHT_COUNT; i++) {
        const int x = PANEL_X + i * (w + gap);
        const bool on = i == current;
        const uint16_t fill = blendColors(bruceConfig.bgColor, bruceConfig.priColor, on ? 200 : 40);
        tft.fillRoundRect(x, brightY(), w, BRIGHT_H, 14, fill);
        tft.setTextSize(FP);
        tft.setTextColor(on ? bruceConfig.bgColor : bruceConfig.priColor, fill);
        tft.drawCentreString(String(BRIGHT_STEPS[i]), x + w / 2, brightY() + (BRIGHT_H - LH * FP) / 2, 1);
    }
}

int hapticRowY = -1; // where the tappable "Vibration" row is; -1 without a haptic motor

void drawPanel() {
    tft.fillScreen(bruceConfig.bgColor);
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawCentreString("Status", tftWidth / 2, 24, 1);

    const int rowH = LH * FM + 26;
    int y = 64;
    const int bat = getBattery();
    panelRow(y, "Battery", String(bat) + "%" + (isCharging() ? " +" : ""), bat < 16 ? TFT_RED : bruceConfig.priColor);
    y += rowH;
    panelRow(y, "SD card", sdcardMounted ? "Ready" : "None", bruceConfig.priColor);
    y += rowH;
    panelRow(y, "WiFi", WiFi.getMode() == 0 ? "Off" : WiFi.isConnected() ? "Connected" : "On", bruceConfig.priColor);
    y += rowH;
    panelRow(y, "Bluetooth", BLEConnected ? "Connected" : "Idle", bruceConfig.priColor);
#if defined(HAS_HAPTIC)
    y += rowH;
    hapticRowY = y;
    static const char *const modes[] = {"Off", "Swipes", "All"};
    panelRow(y, "Vibration", modes[constrain(bruceConfig.hapticMode, 0, 2)], bruceConfig.secColor);
#endif

    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.secColor, bruceConfig.bgColor);
    tft.setTextDatum(TL_DATUM);
    tft.drawString("Brightness", PANEL_X, brightY() - LH * FP - 8, 1);
    drawBrightButtons();

    // Chevron: swipe up to close
    const int cx = tftWidth / 2, cy = screenH() - 40;
    for (int i = 0; i < 3; i++) {
        tft.drawLine(cx - 22, cy + 10 + i, cx, cy + i, bruceConfig.priColor);
        tft.drawLine(cx, cy + i, cx + 22, cy + 10 + i, bruceConfig.priColor);
    }
}

void statusPanel() {
    drawPanel();
    hal_touch_gesture_cancel();
    unsigned long drawnMs = millis();
    for (;;) {
        const uint8_t swipe = checkSwipe();
        if (swipe == SWIPE_UP || swipe == SWIPE_BACK) break;
        if (check(EscPress) || check(SelPress) || check(NextPress) || check(PrevPress)) break;
        int tx = 0, ty = 0;
        if (takeTouch(tx, ty)) {
            if (hapticRowY >= 0 && ty >= hapticRowY - 8 && ty < hapticRowY + LH * FM + 14) {
                bruceConfig.setHapticMode((bruceConfig.hapticMode + 1) % 3); // Off -> Swipes -> All
                drawPanel();
            } else if (ty >= brightY() && ty < brightY() + BRIGHT_H && tx >= PANEL_X && tx < PANEL_X + panelW()) {
                const int i = min(BRIGHT_COUNT - 1, (tx - PANEL_X) * BRIGHT_COUNT / panelW());
                setBrightness(BRIGHT_STEPS[i]);
                drawBrightButtons();
            }
        }
        if (millis() - drawnMs > 5000) { // battery and radios change while it is open
            drawnMs = millis();
            drawPanel();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    hal_touch_gesture_cancel();
}

// Chevron at the bottom: the apps are a swipe up away.
void drawAppsHint() {
    const int cx = tftWidth / 2;
    const int y = screenH() - 34;
    for (int i = 0; i < 3; i++) {
        tft.drawLine(cx - 22, y + 10 + i, cx, y + i, bruceConfig.priColor);
        tft.drawLine(cx, y + i, cx + 22, y + 10 + i, bruceConfig.priColor);
    }
}

void drawAll(const struct tm &t) {
    tft.fillScreen(bruceConfig.bgColor);
    drawBattery();
    drawTime(t);
    for (int i = 0; i < tileCount; i++) drawTile(tiles[i]);
    drawAppsHint();
}

} // namespace

void watchHome() {
    watchHomeRequested = false;
    const bool zonesBefore = touchZoneOutsideFooterEnabled;
    touchZoneOutsideFooterEnabled = false; // taps are hit-tested here, not turned into keys

    pickTiles();
    struct tm shown = now();
    drawAll(shown);
    unsigned long batteryMs = millis();
    hal_touch_gesture_cancel();

    unsigned long clockMs = millis();
    for (;;) {
        // The RTC is an I2C chip on the bus the touch panel is on: twice a second is plenty
        if (millis() - clockMs >= 500) {
            clockMs = millis();
            const struct tm t = now();
            if (t.tm_min != shown.tm_min || t.tm_hour != shown.tm_hour || t.tm_mday != shown.tm_mday) {
                shown = t;
                drawTime(shown);
            }
        }
        if (millis() - batteryMs > 30000) {
            batteryMs = millis();
            drawBattery();
        }

        if (clockEngineTick()) { // a timer or alarm rang over the home screen
            shown = now();
            drawAll(shown);
            hal_touch_gesture_cancel();
            continue;
        }
        if (takePowerMenuRequest()) {
            touchZoneOutsideFooterEnabled = zonesBefore;
            watchPowerMenu();
            touchZoneOutsideFooterEnabled = false;
            shown = now();
            drawAll(shown);
            hal_touch_gesture_cancel();
            continue;
        }
        const uint8_t swipe = checkSwipe();
        if (swipe == SWIPE_UP) break;
        if (swipe == SWIPE_DOWN) { // pulled down: battery, SD card, radios, brightness
            statusPanel();
            shown = now();
            drawAll(shown);
            batteryMs = millis();
            continue;
        }
        // Any button opens the apps as well, for when the glass is wet or gloved.
        if (check(SelPress) || check(NextPress) || check(PrevPress)) break;
        check(EscPress); // already home

        int tx = 0, ty = 0;
        if (takeTouch(tx, ty)) {
            for (int i = 0; i < tileCount; i++) {
                const Tile &tile = tiles[i];
                if (tx < tile.x || tx >= tile.x + tile.w || ty < tile.y || ty >= tile.y + tile.h) continue;
                drawTile(tile, true); // pressed, until the menu it opens has drawn itself
                delay(90);
                touchZoneOutsideFooterEnabled = zonesBefore;
                returnToMenu = false;
                tft.fillScreen(bruceConfig.bgColor);
                tile.item->optionsMenu();
                returnToMenu = false;
                touchZoneOutsideFooterEnabled = false;
                pickTiles(); // the menu may have hidden one of them
                shown = now();
                drawAll(shown);
                hal_touch_gesture_cancel();
                break;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    touchZoneOutsideFooterEnabled = zonesBefore;
}

void watchPowerMenu() {
    static bool open = false;
    if (open) return; // pressed again while the menu is up
    open = true;
    tft.fillScreen(bruceConfig.bgColor);
    std::vector<Option> items = {
        {"Power Off",  []() { powerOff(); }    },
        {"Restart",    []() { ESP.restart(); } },
        {"Deep Sleep", []() { goToDeepSleep(); }},
        {"Cancel",     []() {}                 },
    };
    loopOptions(items, MENU_TYPE_SUBMENU, "Power", 3); // opens on Cancel
    tft.fillScreen(bruceConfig.bgColor);
    open = false;
}

#else
void watchHome() {}
void requestPowerMenu() {}
bool takePowerMenuRequest() { return false; }
void watchPowerMenu() {}
#endif
