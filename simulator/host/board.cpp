// The devices soldered on the virtual board: CO5300 panel on QSPI, FT3168
// touch controller on I2C, and the stub handler for firmware features the
// simulator does not provide.
#include "panel.h"
#include "sim.h"
#include <Arduino.h>
#include <mutex>

namespace sim {

// Geometry of the Waveshare 2.06" module. The firmware gets the same numbers
// through its own build flags (TFT_WIDTH/TFT_HEIGHT/TFT_COL_OFS1); the corner
// radius is the one measured on the glass, about 90 px.
Panel &panel() {
    static Panel p(410, 502, 22, 0, 90);
    return p;
}

// ---- FT3168 ---------------------------------------------------------------
namespace {
class Ft3168 : public I2CDevice {
public:
    void set(bool down, int x, int y) {
        std::lock_guard<std::mutex> lk(_m);
        _down = down;
        _x = x;
        _y = y;
    }
    void write(const uint8_t *data, size_t len) override {
        if (len >= 1) _reg = data[0]; // register pointer; config writes are accepted
    }
    size_t read(uint8_t *data, size_t len) override {
        std::lock_guard<std::mutex> lk(_m);
        // 0x02 finger count, 0x03..0x06 X high/low, Y high/low
        const uint8_t regs[5] = {(uint8_t)(_down ? 1 : 0), (uint8_t)((_x >> 8) & 0x0F), (uint8_t)(_x & 0xFF),
                                 (uint8_t)((_y >> 8) & 0x0F), (uint8_t)(_y & 0xFF)};
        for (size_t i = 0; i < len; i++) {
            int r = _reg + (int)i - 0x02;
            data[i] = (r >= 0 && r < 5) ? regs[r] : 0;
        }
        return len;
    }

private:
    std::mutex _m;
    bool _down = false;
    int _x = 0, _y = 0;
    uint8_t _reg = 0;
};

Ft3168 &touch() {
    static Ft3168 t;
    static bool attached = (i2cAttach(kTouchAddr, &t), true);
    (void)attached;
    return t;
}
static struct TouchInit {
    TouchInit() { touch(); }
} touchInit;
} // namespace

void touchSet(bool down, int x, int y) {
    touch().set(down, x, y);
    gpioDrive(kTouchIntPin, down ? LOW : HIGH); // INT is active low
}

} // namespace sim
