#include "core/bus_HAL.h"
#include "core/powerSave.h"
#include "core/utils.h"
#include "core/watch_home.h"
#include "hal/device.h"
#include "hal/display/canvas_flush.h"
#include "hal/inputs/buttons.h"
#include "hal/inputs/gesture.h"
#include "hal/inputs/touch.h"
#include <Wire.h>
#include <XPowersLib.h>
#include <atomic>
#include <canvas/Arduino_Canvas.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <globals.h>
#include <interface.h>

// GPIOs (https://www.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-2.06)
#define BOOT_BTN 0
#define SYS_SDA 15
#define SYS_SCL 14
#define TP_INT 38
#define TP_RST 9
#define SD_SCK 2 // SDMMC CLK
#define SD_MOSI 1 // SDMMC CMD
#define SD_MISO 3 // SDMMC D0
#define SD_CS 17

#define FT3168_ADDR 0x38
#define FT3168_REG_FINGERNUM 0x02
#define FT3168_REG_POWER_MODE 0xA5

static XPowersAXP2101 PMU;
static bool pmuReady = false;

// ---- Shared I2C bus guard ----
// Touch and the PWR key are polled from the InputHandler task while the fuel
// gauge is read from the main task. Arduino's Wire is not re-entrant: two tasks
// on the bus at once make the I2C driver return ESP_ERR_INVALID_STATE and
// corrupt the transfer, which showed up on this board as a frozen touch and a
// battery stuck at 1%. Every transaction in this file goes through this lock.
static SemaphoreHandle_t i2cMutex = nullptr;

static inline void i2cLock() {
    if (i2cMutex == nullptr) i2cMutex = xSemaphoreCreateRecursiveMutex();
    xSemaphoreTakeRecursive(i2cMutex, portMAX_DELAY);
}
static inline void i2cUnlock() { xSemaphoreGiveRecursive(i2cMutex); }

// ---- Panel ----
// The display is built with USE_CANVAS (see the .ini): drawing goes to a
// framebuffer in PSRAM and the shared canvas flush task sends it to the panel
// (hal/display/canvas_flush.h). Brightness is a CO5300 register on the same
// bus, so it goes through that task too.
static void applyBrightness(uint8_t value) {
    auto *panel = static_cast<Arduino_CO5300 *>(tft.outputDriver());
    if (panel) panel->setBrightness(value);
}

// ---- Touch (FT3168) ----
// Read at register level instead of through TOUCH_CTRL_FT6X36: SensorLib's
// TouchDrvFT6X36 only accepts the vendor/chip ids it knows, and the FT3168 is
// not among them. The register map is the family's (0x02 finger count,
// 0x03..0x06 X/Y, 12 bit each). The controller is calibrated to this panel and
// reports display pixels, unrotated, so only the rotation is applied here.
// INT is active-low and is the only reliable "finger down" signal: without it
// stale finger counts turn into phantom presses.
static bool ft3168_read(BruceTouchPoint &out) {
    if (digitalRead(TP_INT) != LOW) return false;

    uint8_t buf[5];
    bool ok = true;
    i2cLock();
    Wire.beginTransmission(FT3168_ADDR);
    Wire.write(FT3168_REG_FINGERNUM);
    if (Wire.endTransmission(false) != 0) ok = false;
    else if (Wire.requestFrom((int)FT3168_ADDR, 5) != 5) ok = false;
    else
        for (uint8_t i = 0; i < 5; i++) buf[i] = Wire.read();
    i2cUnlock();
    if (!ok) return false;

    const uint8_t fingers = buf[0] & 0x0F;
    if (fingers == 0 || fingers > 2) return false;

    const int16_t px = ((buf[1] & 0x0F) << 8) | buf[2];
    const int16_t py = ((buf[3] & 0x0F) << 8) | buf[4];
    if (px < 0 || px >= TFT_WIDTH || py < 0 || py >= TFT_HEIGHT) return false;

    // Same mapping Arduino_Canvas uses to rotate what is drawn.
    switch (bruceConfigPins.rotation & 0x03) {
        case 1:
            out.x = py;
            out.y = TFT_WIDTH - 1 - px;
            break;
        case 2:
            out.x = TFT_WIDTH - 1 - px;
            out.y = TFT_HEIGHT - 1 - py;
            break;
        case 3:
            out.x = TFT_HEIGHT - 1 - py;
            out.y = px;
            break;
        default:
            out.x = px;
            out.y = py;
            break;
    }
    out.pressed = true;
    return true;
}

static DeviceButtons buttonsCfg() { return DeviceButtons{BOOT_BTN}; }

/***************************************************************************************
** Function name: _setup_gpio()
** Description:   initial setup for the device
***************************************************************************************/
void _setup_gpio() {
    bruceConfigPins.i2c_bus = {(gpio_num_t)SYS_SDA, (gpio_num_t)SYS_SCL}; // sda, scl
    bruceConfigPins.sys_i2c = {(gpio_num_t)SYS_SDA, (gpio_num_t)SYS_SCL}; // sda, scl
    // microSD, wired to the SDMMC pins and used in SPI mode: sck, miso, mosi, cs
    bruceConfigPins.SDCARD_bus = {(gpio_num_t)SD_SCK, (gpio_num_t)SD_MISO, (gpio_num_t)SD_MOSI, (gpio_num_t)SD_CS};
    // No IR LED and no one-pin RF header on this board
    bruceConfigPins.rfTx = -1;
    bruceConfigPins.rfRx = -1;
    bruceConfigPins.irTx = -1;
    bruceConfigPins.irRx = -1;

    // Park the chip-selects HIGH so neither device sees stray clocks during bus setup
    const uint8_t csPins[] = {TFT_CS, SD_CS};
    for (auto pin : csPins) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
    }

    // Touch reset pulse
    pinMode(TP_INT, INPUT_PULLUP);
    pinMode(TP_RST, OUTPUT);
    digitalWrite(TP_RST, LOW);
    delay(20);
    digitalWrite(TP_RST, HIGH);
    delay(50);

    setSysI2CBus(&Wire); // PMU, touch, RTC and IMU
    Wire.begin(SYS_SDA, SYS_SCL);

    i2cLock();
    // FT3168 into monitor (interrupt-triggered) power mode
    Wire.beginTransmission(FT3168_ADDR);
    Wire.write(FT3168_REG_POWER_MODE);
    Wire.write(0x01);
    Wire.endTransmission();

    // Power management (AXP2101 at 0x34). The rails are left at their power-on
    // defaults, which already feed the display, touch and SD card.
    pmuReady = PMU.init(Wire, SYS_SDA, SYS_SCL, AXP2101_SLAVE_ADDRESS);
    if (pmuReady) {
        PMU.enableBattDetection();
        PMU.enableSystemVoltageMeasure();
        PMU.enableCellbatteryCharge();
        // The PWR key is not a GPIO: the AXP2101 reports it through the PKEY
        // bits of its interrupt status, read in InputHandler().
        PMU.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
        PMU.enableIRQ(XPOWERS_AXP2101_PKEY_NEGATIVE_IRQ | XPOWERS_AXP2101_PKEY_POSITIVE_IRQ);
        PMU.clearIrqStatus();
    } else {
        Serial.println("AXP2101 not found");
    }
    i2cUnlock();

    hal_buttons_init(buttonsCfg(), 1);
}

/***************************************************************************************
** Function name: _pre_storage_gpio()
** Description:   runs after the first TFT use: the framebuffer exists from here on
***************************************************************************************/
void _pre_storage_gpio() { hal_canvas_flush_start(applyBrightness); }

/***************************************************************************************
** Function name: getBattery()
** Description:   Delivers the battery value from 1-100
***************************************************************************************/
int getBattery() {
    // The status bar asks on every repaint and a gauge read is a full I2C
    // transaction, so the value is cached for a few seconds.
    static uint32_t lastRead = 0;
    static int cached = 100;

    const uint32_t now = millis();
    if (lastRead != 0 && (now - lastRead) < 5000) return cached;
    lastRead = now;
    if (!pmuReady) return cached = 100;

    i2cLock();
    const int percent = PMU.getBatteryPercent();
    const bool batteryConnected = PMU.isBatteryConnect();
    i2cUnlock();

    // -1 means "no reading": the pack is not connected (board fed from USB) or
    // the gauge has not finished its first measurement. Not an empty battery.
    if (!batteryConnected || percent < 0 || percent > 100) cached = 100;
    else cached = percent < 1 ? 1 : percent;
    return cached;
}

/***************************************************************************************
** Function name: isCharging()
** Description:   Determines if the device is charging
***************************************************************************************/
bool isCharging() {
    if (!pmuReady) return false;
    i2cLock();
    const bool charging = PMU.isCharging();
    i2cUnlock();
    return charging;
}

/*********************************************************************
** Function: setBrightness
** The AMOLED has no backlight rail; brightness is a CO5300 register.
**********************************************************************/
void _setBrightness(uint8_t brightval) {
    const uint8_t value = brightval * 255 / 100;
    if (!hal_canvas_flush_brightness(value)) applyBrightness(value);
}

/*********************************************************************
** Function: InputHandler
** Handles the variables PrevPress, NextPress, SelPress, AnyKeyPress and EscPress
**********************************************************************/
void InputHandler(void) {
    // Sampled on every pass: the gesture layer needs to see the finger travel
    // and lift, not one point per press.
    BruceTouchPoint t;
    const bool down = ft3168_read(t);
    if (down) hal_canvas_flush_wake();
    hal_touch_gesture_feed(down, t);

    // PWR key: held for 3 s it opens the power menu; a short press only wakes the screen
    // (back is a swipe to the right)
    static unsigned long pmuTm = 0, keyDownMs = 0;
    if (pmuReady && millis() - pmuTm > 150) {
        pmuTm = millis();
        i2cLock();
        PMU.getIrqStatus();
        const bool pressed = PMU.isPekeyNegativeIrq();
        const bool released = PMU.isPekeyPositiveIrq();
        if (pressed || released) PMU.clearIrqStatus();
        i2cUnlock();
        if (pressed) {
            hal_canvas_flush_wake();
            wakeUpScreen();
            keyDownMs = pmuTm | 1;
        }
        if (released) keyDownMs = 0;
        if (keyDownMs && !pressed && pmuTm - keyDownMs >= 3000) {
            keyDownMs = 0;
            requestPowerMenu();
        }
    }

    if (digitalRead(BOOT_BTN) == LOW) hal_canvas_flush_wake();
    hal_buttons_poll_1(buttonsCfg());
}

/*********************************************************************
** Function: powerOff
** Turns the device off (PMU shutdown; the PWR key turns it back on)
**********************************************************************/
void powerOff() {
    if (!pmuReady) return;
    i2cLock();
    PMU.shutdown();
    i2cUnlock();
}
