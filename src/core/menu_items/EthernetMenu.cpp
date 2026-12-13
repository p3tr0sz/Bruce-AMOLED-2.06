#include "EthernetMenu.h"
#if !defined(LITE_VERSION)
#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/settings.h"
#include "core/utils.h"
#include "modules/ethernet/ARPScanner.h"
#include "modules/ethernet/DHCPStarvation.h"
#include "modules/ethernet/EthernetHelper.h"
#include "modules/ethernet/MACFlooding.h"

void EthernetMenu::start_ethernet() {
    eth = new EthernetHelper();
    if (!eth->setup()) {
        displayError("W5500 not found");
        delete eth;
        eth = nullptr;
        return;
    }
    // wait for the link, but let the user leave (Esc) and do not hang forever
    const unsigned long start = millis();
    while (!eth->is_connected()) {
        if (check(EscPress) || millis() - start > 20000) {
            eth->stop();
            delete eth;
            eth = nullptr;
            displayError("No Ethernet link");
            return;
        }
        delay(100);
    }
}

void EthernetMenu::stop_ethernet() {
    if (!eth) return;
    eth->stop();
    delete eth;
    eth = nullptr;
}

void EthernetMenu::optionsMenu() {
    options = {
        {"Scan Hosts",
         [this]() {
             start_ethernet();
             if (eth != nullptr) {
                 run_arp_scanner();
                 stop_ethernet();
             } else {
                    displayError("W5500 not found");
             }
         }                        },
        {"DHCP Starvation",
         [this]() {
             start_ethernet();
             if (eth != nullptr) {
                 DHCPStarvation();
                 stop_ethernet();
             } else {
                    displayError("W5500 not found");
             }
         }                        },
        {"MAC Flooding",    [this]() {
             start_ethernet();
             if (eth != nullptr) {
                 MACFlooding();
                 stop_ethernet();
             } else {
                    displayError("W5500 not found");
             }
         }}
    };
    addOptionToMainMenu();

    delay(200);

    loopOptions(options, MENU_TYPE_SUBMENU, "Ethernet");
}

void EthernetMenu::drawIcon(float scale) {
    clearIconArea();

    // Dimensions
    int cx = iconCenterX;
    int cy = iconCenterY + (4 * scale); // Centered and slightly lower
    int w = 48 * scale;
    int h = 40 * scale;
    if (w % 2 != 0) w++;
    if (h % 2 != 0) h++;

    int x1 = cx - w / 2;
    int x2 = cx + w / 2;
    int y1 = cy - h / 2;
    int y2 = cy + h / 2;

    // Thickness, Width & Height
    int t = 3 * scale;
    if (t < 2) t = 2;

    int nw = 20 * scale;
    if (nw % 2 != 0) nw++;
    int nh = 12 * scale;


    // Borders
    tft.fillRect(x1, y1, w, t, bruceConfig.priColor);

    tft.fillRect(x1, y1, t, h, bruceConfig.priColor);
    tft.fillRect(x2 - t, y1, t, h, bruceConfig.priColor);

    // Pieces
    int sideW = (w - nw) / 2 + t;
    tft.fillRect(x1, y2 - t, sideW, t, bruceConfig.priColor);
    tft.fillRect(x2 - sideW, y2 - t, sideW, t, bruceConfig.priColor);
    tft.fillRect(cx - nw / 2, y2 - nh - t, t, nh + t, bruceConfig.priColor);
    tft.fillRect(cx + nw / 2 - t, y2 - nh - t, t, nh + t, bruceConfig.priColor);
    tft.fillRect(cx - nw / 2, y2 - nh - t, nw, t, bruceConfig.priColor);

    // 8 Pins
    int pinW = 2 * scale;
    if (pinW < 1) pinW = 1;
    int pinH = (h / 2) - t;

    int step = (28 * scale) / 7;
    if (step < 2) step = 2;
    int totalSpread = step * 7;
    int firstPinX = cx - (totalSpread / 2);

    for (int i = 0; i < 8; i++) {
        int px = firstPinX + (i * step) - (pinW / 2);
        tft.fillRect(px, y1 + t, pinW, pinH, bruceConfig.priColor);
    }
}
#endif
