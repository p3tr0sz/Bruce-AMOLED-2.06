// Arduino core + ESP-IDF calls backed by the host.
#include "sim.h"
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_rom_crc.h>

#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <random>
#include <thread>
#include <unistd.h>

namespace sim {

Options opt;
Pmu pmu;
std::atomic<bool> exiting{false};

// The firmware calls millis() from static initialisers (previousMillis in
// main.cpp), so the boot timestamp must not depend on initialisation order.
uint64_t nowMicros() {
    static const auto bootTime = std::chrono::steady_clock::now();
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now() - bootTime
    )
        .count();
}

std::string dataPath(const char *sub) { return opt.dataDir + "/" + sub; }

// ---- GPIO ----
static std::atomic<int> pinLevel[64];
static struct PinInit {
    PinInit() {
        for (auto &p : pinLevel) p = HIGH;
    }
} pinInit;
void gpioDrive(int pin, int level) {
    if (pin >= 0 && pin < 64) pinLevel[pin] = level;
}

// ---- I2C ----
static std::map<uint8_t, I2CDevice *> &i2cBus() {
    static std::map<uint8_t, I2CDevice *> bus;
    return bus;
}
void i2cAttach(uint8_t address, I2CDevice *device) { i2cBus()[address] = device; }
I2CDevice *i2cFind(uint8_t address) {
    auto it = i2cBus().find(address);
    return it == i2cBus().end() ? nullptr : it->second;
}

// ---- lifecycle ----
static thread_local bool firmwareThread = false;
void markFirmwareThread() { firmwareThread = true; }
bool onFirmwareThread() { return firmwareThread; }

static char **savedArgv = nullptr;
void setArgv(char **argv) { savedArgv = argv; }
void restart() {
    fprintf(stderr, "[sim] ESP.restart()\n");
    fflush(nullptr);
    // A scripted headless run must not replay itself forever: a restart ends it, with its own code
    if (opt.headless) {
        fprintf(stderr, "[sim] restart in a headless run: stopping (exit 3)\n");
        _exit(3);
    }
    if (savedArgv) execv(savedArgv[0], savedArgv);
    _exit(0);
}

} // namespace sim

// ---- time -----------------------------------------------------------------
extern "C" {

unsigned long millis(void) { return (unsigned long)(sim::nowMicros() / 1000); }
unsigned long micros(void) { return (unsigned long)sim::nowMicros(); }
int64_t esp_timer_get_time(void) { return (int64_t)sim::nowMicros(); }
void delay(uint32_t ms) { vTaskDelay(ms); }
void delayMicroseconds(uint32_t us) {
    if (us >= 1000) std::this_thread::sleep_for(std::chrono::microseconds(us));
}
void yield(void) { vTaskDelay(0); }

// ---- GPIO -----------------------------------------------------------------
void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t, uint8_t) {} // outputs are not looped back to inputs
int digitalRead(uint8_t pin) { return pin < 64 ? sim::pinLevel[pin].load() : HIGH; }
esp_err_t gpio_set_level(gpio_num_t, uint32_t) { return ESP_OK; }
int gpio_get_level(gpio_num_t pin) { return digitalRead((uint8_t)pin); }
uint16_t analogRead(uint8_t) { return 0; }
uint32_t analogReadMilliVolts(uint8_t) { return 0; }
void analogWrite(uint8_t, int) {}
void analogReadResolution(uint8_t) {}
void analogSetAttenuation(int) {}
void analogSetPinAttenuation(uint8_t, int) {}
void attachInterrupt(uint8_t, void (*)(void), int) {}
void attachInterruptArg(uint8_t, void (*)(void *), void *, int) {}
void detachInterrupt(uint8_t) {}
unsigned long pulseIn(uint8_t, uint8_t, unsigned long) { return 0; }
uint8_t shiftIn(uint8_t, uint8_t, uint8_t) { return 0; }
void shiftOut(uint8_t, uint8_t, uint8_t, uint8_t) {}

bool ledcAttach(uint8_t, uint32_t, uint8_t) { return true; }
bool ledcAttachChannel(uint8_t, uint32_t, uint8_t, uint8_t) { return true; }
bool ledcDetach(uint8_t) { return true; }
bool ledcWrite(uint8_t, uint32_t) { return true; }
uint32_t ledcWriteTone(uint8_t, uint32_t freq) { return freq; }
uint32_t ledcSetup(uint8_t, uint32_t freq, uint8_t) { return freq; }
void ledcAttachPin(uint8_t, uint8_t) {}

// ---- system ---------------------------------------------------------------
float temperatureRead(void) { return 42.0f; }
uint32_t getCpuFrequencyMhz(void) { return 240; }
bool setCpuFrequencyMhz(uint32_t) { return true; }
bool btStop(void) { return true; }
bool btStarted(void) { return false; }

void esp_restart(void) { sim::restart(); }
esp_reset_reason_t esp_reset_reason(void) { return ESP_RST_POWERON; }
uint32_t esp_random(void) {
    static std::mt19937 rng{std::random_device{}()};
    static std::mutex m;
    std::lock_guard<std::mutex> lk(m);
    return rng();
}
void esp_fill_random(void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    for (size_t i = 0; i < len; i++) p[i] = (uint8_t)esp_random();
}
uint32_t esp_get_free_heap_size(void) { return 300 * 1024; }
uint32_t esp_get_minimum_free_heap_size(void) { return 280 * 1024; }

esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type) {
    static const uint8_t base[6] = {0xDE, 0xC0, 0xDE, 0xB2, 0x06, 0x00};
    memcpy(mac, base, 6);
    mac[5] = (uint8_t)type;
    return ESP_OK;
}
esp_err_t esp_efuse_mac_get_default(uint8_t *mac) { return esp_read_mac(mac, ESP_MAC_WIFI_STA); }
esp_err_t esp_base_mac_addr_set(const uint8_t *) { return ESP_OK; }

esp_err_t esp_sleep_enable_ext0_wakeup(gpio_num_t, int) { return ESP_OK; }
esp_err_t esp_sleep_enable_ext1_wakeup(uint64_t, esp_sleep_ext1_wakeup_mode_t) { return ESP_OK; }
esp_err_t esp_sleep_enable_timer_wakeup(uint64_t) { return ESP_OK; }
esp_err_t esp_sleep_enable_gpio_wakeup(void) { return ESP_OK; }
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause(void) { return ESP_SLEEP_WAKEUP_UNDEFINED; }
void esp_deep_sleep_start(void) {
    fprintf(stderr, "[sim] deep sleep requested - exiting\n");
    fflush(nullptr);
    _exit(sim::opt.headless ? 4 : 0);
}
esp_err_t esp_light_sleep_start(void) { return ESP_OK; }

// ---- heap -----------------------------------------------------------------
bool psramInit(void) { return true; }
bool psramFound(void) { return true; }
void *ps_malloc(size_t size) { return malloc(size); }
void *ps_calloc(size_t n, size_t size) { return calloc(n, size); }
void *ps_realloc(void *ptr, size_t size) { return realloc(ptr, size); }
void *heap_caps_malloc(size_t size, uint32_t) { return malloc(size); }
void *heap_caps_calloc(size_t n, size_t size, uint32_t) { return calloc(n, size); }
void *heap_caps_realloc(void *ptr, size_t size, uint32_t) { return realloc(ptr, size); }
void *heap_caps_aligned_alloc(size_t alignment, size_t size, uint32_t) {
    void *p = nullptr;
    return posix_memalign(&p, alignment < sizeof(void *) ? sizeof(void *) : alignment, size) == 0 ? p : nullptr;
}
void heap_caps_free(void *ptr) { free(ptr); }
size_t heap_caps_get_free_size(uint32_t caps) { return caps & MALLOC_CAP_SPIRAM ? 7u << 20 : 300u << 10; }
size_t heap_caps_get_total_size(uint32_t caps) { return caps & MALLOC_CAP_SPIRAM ? 8u << 20 : 400u << 10; }
size_t heap_caps_get_minimum_free_size(uint32_t caps) { return heap_caps_get_free_size(caps); }
size_t heap_caps_get_largest_free_block(uint32_t caps) { return caps & MALLOC_CAP_SPIRAM ? 6u << 20 : 200u << 10; }

uint32_t esp_rom_crc32_le(uint32_t crc, uint8_t const *buf, uint32_t len) {
    crc = ~crc;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

} // extern "C"

// newlib has these; the host libc does not (C linkage comes from stdlib_noniso.h)
char *itoa(int val, char *s, int radix) { return ltoa(val, s, radix); }
char *utoa(unsigned int val, char *s, int radix) { return ultoa(val, s, radix); }

// ---- C++ core -------------------------------------------------------------
void attachInterrupt(uint8_t, std::function<void(void)>, int) {}
uint16_t makeWord(uint16_t w) { return w; }
uint16_t makeWord(uint8_t h, uint8_t l) { return (uint16_t)((h << 8) | l); }

long random(long howbig) { return howbig <= 0 ? 0 : (long)(esp_random() % (uint32_t)howbig); }
long random(long howsmall, long howbig) { return howsmall >= howbig ? howsmall : random(howbig - howsmall) + howsmall; }
void randomSeed(unsigned long) {}
long map(long x, long in_min, long in_max, long out_min, long out_max) {
    const long run = in_max - in_min;
    if (run == 0) return -1;
    return (x - in_min) * (out_max - out_min) / run + out_min;
}
void tone(uint8_t, unsigned int, unsigned long) {}
void noTone(uint8_t) {}
void configTime(long, int, const char *, const char *, const char *) {}
void configTzTime(const char *, const char *, const char *, const char *) {}
bool getLocalTime(struct tm *info, uint32_t) {
    time_t now = time(nullptr);
    localtime_r(&now, info);
    return true;
}

EspClass ESP;
void EspClass::restart() { sim::restart(); }
void EspClass::deepSleep(uint64_t) { esp_deep_sleep_start(); }

const IPAddress INADDR_NONE(0, 0, 0, 0);
size_t IPAddress::printTo(Print &p) const { return p.print(toString()); }

// ---- Serial ---------------------------------------------------------------
HardwareSerial Serial(0);
HardwareSerial Serial0(0);
HardwareSerial Serial1(1);
HardwareSerial Serial2(2);

int HardwareSerial::available() { return 0; }
int HardwareSerial::peek() { return -1; }
int HardwareSerial::read() { return -1; }
size_t HardwareSerial::read(uint8_t *, size_t) { return 0; }
void HardwareSerial::flush() {
    if (_uart == 0) fflush(stdout);
}
size_t HardwareSerial::write(uint8_t c) { return write(&c, 1); }
size_t HardwareSerial::write(const uint8_t *buffer, size_t size) {
    if (_uart == 0) {
        static std::mutex m;
        std::lock_guard<std::mutex> lk(m);
        fwrite(buffer, 1, size, stdout);
        if (memchr(buffer, '\n', size)) fflush(stdout);
    }
    return size;
}

// ---- SPI / Wire -----------------------------------------------------------
SPIClass SPI(FSPI);
TwoWire Wire(0);
TwoWire Wire1(1);

bool TwoWire::begin(int sda, int scl, uint32_t) {
    if (sda >= 0) _sda = sda;
    if (scl >= 0) _scl = scl;
    _started = true;
    return true;
}
bool TwoWire::end() {
    _started = false;
    return true;
}
void TwoWire::beginTransmission(uint8_t address) {
    _addr = address;
    _txLen = 0;
}
size_t TwoWire::write(uint8_t b) {
    if (_txLen >= sizeof(_tx)) return 0;
    _tx[_txLen++] = b;
    return 1;
}
size_t TwoWire::write(const uint8_t *data, size_t len) {
    size_t n = 0;
    while (n < len && write(data[n])) n++;
    return n;
}
uint8_t TwoWire::endTransmission(bool) {
    sim::I2CDevice *dev = _bus == 0 ? sim::i2cFind(_addr) : nullptr;
    if (!dev) return 2; // address NACK
    dev->write(_tx, _txLen);
    _txLen = 0;
    return 0;
}
size_t TwoWire::requestFrom(uint8_t address, size_t size, bool) {
    _rxLen = _rxPos = 0;
    sim::I2CDevice *dev = _bus == 0 ? sim::i2cFind(address) : nullptr;
    if (!dev) return 0;
    if (size > sizeof(_rx)) size = sizeof(_rx);
    _rxLen = dev->read(_rx, size);
    return _rxLen;
}
int TwoWire::available() { return (int)(_rxLen - _rxPos); }
int TwoWire::read() { return _rxPos < _rxLen ? _rx[_rxPos++] : -1; }
int TwoWire::peek() { return _rxPos < _rxLen ? _rx[_rxPos] : -1; }
size_t TwoWire::readBytes(uint8_t *buffer, size_t len) {
    size_t n = 0;
    while (n < len && _rxPos < _rxLen) buffer[n++] = _rx[_rxPos++];
    return n;
}
