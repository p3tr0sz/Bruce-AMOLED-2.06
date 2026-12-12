#include "watch_home.h"

volatile bool watchHomeRequested = true; // the watch starts on its home screen

#if defined(HAS_WATCH_HOME)
#include "display.h"
#include "hal/inputs/gesture.h"
#include "main_menu.h"
#include "utils.h"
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

void drawTile(const Tile &t) {
    const uint16_t fill = blendColors(bruceConfig.bgColor, bruceConfig.priColor, 40);
    tft.fillRoundRect(t.x, t.y, t.w, t.h, 18, fill);
    const int box = t.h - 28;
    t.item->drawIconInBox(t.x + 12 + box / 2, t.y + t.h / 2, box, bruceConfig.priColor, fill);
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.priColor, fill);
    tft.setTextDatum(TL_DATUM);
    const int textX = t.x + 12 + box + 10;
    const int maxChars = max(1, (t.x + t.w - 8 - textX) / (LW * FP));
    tft.drawString(t.item->getName().substring(0, maxChars), textX, t.y + (t.h - LH * FP) / 2, 1);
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

    for (;;) {
        const struct tm t = now();
        if (t.tm_min != shown.tm_min || t.tm_hour != shown.tm_hour || t.tm_mday != shown.tm_mday) {
            shown = t;
            drawTime(shown);
        }
        if (millis() - batteryMs > 30000) {
            batteryMs = millis();
            drawBattery();
        }

        if (checkSwipe() == SWIPE_UP) break;
        // Any button opens the apps as well, for when the glass is wet or gloved.
        if (check(SelPress) || check(NextPress) || check(PrevPress)) break;
        check(EscPress); // already home

        if (touchPoint.pressed) {
            const int tx = touchPoint.x, ty = touchPoint.y;
            touchPoint.pressed = false;
            for (int i = 0; i < tileCount; i++) {
                const Tile &tile = tiles[i];
                if (tx < tile.x || tx >= tile.x + tile.w || ty < tile.y || ty >= tile.y + tile.h) continue;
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

#else
void watchHome() {}
#endif
