#include "panel.h"
#include "sim.h"
#include <cmath>
#include <cstdio>

namespace sim {

namespace {
enum : uint8_t {
    SWRESET = 0x01, SLPIN = 0x10, SLPOUT = 0x11, INVOFF = 0x20, INVON = 0x21, DISPOFF = 0x28, DISPON = 0x29,
    CASET = 0x2A, PASET = 0x2B, RAMWR = 0x2C, MADCTL = 0x36, RAMWRC = 0x3C, WRDISBV = 0x51
};
const uint8_t MADCTL_X_FLIP = 0x02;
const uint8_t MADCTL_Y_FLIP = 0x05;
} // namespace

Panel::Panel(int w, int h, int colOffset, int rowOffset, int cornerRadius)
    : _w(w), _h(h), _colOfs(colOffset), _rowOfs(rowOffset), _radius(cornerRadius), _gram(w * h, 0),
      _glass(w * h, 1) {
    // Rounded aperture: a pixel is hidden when it lies in a corner square but
    // outside the quarter circle.
    const float r = (float)cornerRadius;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float cx = x < r ? r : (x >= w - r ? w - r - 1 : -1);
            float cy = y < r ? r : (y >= h - r ? h - r - 1 : -1);
            if (cx < 0 || cy < 0) continue;
            float dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy > r * r) _glass[y * w + x] = 0;
        }
    }
}

bool Panel::insideGlass(int x, int y) const {
    if (x < 0 || y < 0 || x >= _w || y >= _h) return false;
    return _glass[y * _w + x] != 0;
}

void Panel::command(uint8_t c) {
    std::lock_guard<std::mutex> lk(_m);
    if (c == RAMWRC && _writing) { // "write continue": the same window keeps filling
        _cmd = c;
        _params.clear();
        return;
    }
    finishWrite();
    _cmd = c;
    _params.clear();
    if (opt.tracePanel && c != RAMWR && c != CASET && c != PASET)
        fprintf(stderr, "[panel %6llu ms] cmd 0x%02X\n", (unsigned long long)(nowMicros() / 1000), c);
    switch (c) {
        case SWRESET:
            _displayOn = false;
            _sleeping = true;
            _inverted = false;
            _madctl = 0;
            _dirty = true;
            break;
        case SLPIN: _sleeping = true; _dirty = true; break;
        case SLPOUT: _sleeping = false; _dirty = true; break;
        case DISPOFF: _displayOn = false; _dirty = true; break;
        case DISPON: _displayOn = true; _dirty = true; break;
        case INVOFF: _inverted = false; _dirty = true; break;
        case INVON: _inverted = true; _dirty = true; break;
        case RAMWR: {
            int w = _x1 - _x0 + 1, h = _y1 - _y0 + 1;
            _writing = w > 0 && h > 0;
            _need = _writing ? (size_t)w * h : 0;
            _pending.clear();
            _havePartialByte = false;
            break;
        }
        default: break;
    }
}

void Panel::data(const uint8_t *bytes, size_t len) {
    std::lock_guard<std::mutex> lk(_m);
    if (_cmd == RAMWR || _cmd == RAMWRC) {
        // RGB565, big endian on the wire
        for (size_t i = 0; i < len; i++) {
            if (!_havePartialByte) {
                _partialByte = bytes[i];
                _havePartialByte = true;
            } else {
                pushPixel((uint16_t)((_partialByte << 8) | bytes[i]));
                _havePartialByte = false;
            }
        }
        return;
    }
    for (size_t i = 0; i < len; i++) _params.push_back(bytes[i]);
    if (opt.tracePanel && _cmd != CASET && _cmd != PASET && len)
        fprintf(stderr, "[panel %6llu ms]   0x%02X <- 0x%02X\n", (unsigned long long)(nowMicros() / 1000), _cmd, bytes[0]);
    switch (_cmd) {
        case CASET:
            if (_params.size() == 4) {
                _x0 = (_params[0] << 8) | _params[1];
                _x1 = (_params[2] << 8) | _params[3];
            }
            break;
        case PASET:
            if (_params.size() == 4) {
                _y0 = (_params[0] << 8) | _params[1];
                _y1 = (_params[2] << 8) | _params[3];
            }
            break;
        case MADCTL:
            if (_params.size() == 1) _madctl = _params[0];
            break;
        case WRDISBV:
            if (_params.size() == 1) {
                _brightness = _params[0];
                _dirty = true;
            }
            break;
        default: break;
    }
}

void Panel::pixels(const uint16_t *px, size_t count) {
    std::lock_guard<std::mutex> lk(_m);
    if (_cmd != RAMWR && _cmd != RAMWRC) return;
    for (size_t i = 0; i < count; i++) pushPixel(px[i]);
}

void Panel::pixelRepeat(uint16_t px, size_t count) {
    std::lock_guard<std::mutex> lk(_m);
    if (_cmd != RAMWR && _cmd != RAMWRC) return;
    for (size_t i = 0; i < count; i++) pushPixel(px);
}

void Panel::pushPixel(uint16_t px) {
    if (!_writing) return;
    _pending.push_back(px);
    if (_pending.size() == _need) {
        commit();
        _pending.clear(); // further data wraps around to the window start
    }
}

// Called when the pixel stream is interrupted by the next command.
void Panel::finishWrite() {
    if (!_writing) return;
    _writing = false;
    if (_pending.empty()) return;
    if (strict) {
        // The controller only latches a window that was written completely.
        _stats.droppedPartial++;
        _pending.clear();
        return;
    }
    commit();
    _pending.clear();
}

void Panel::commit() {
    _stats.writes++;
    int w = _x1 - _x0 + 1, h = _y1 - _y0 + 1;
    if (strict && h == 1) {
        // A one-row-high address window never shows up on this panel (see
        // USE_CANVAS in the board's .ini).
        _stats.droppedOneRow++;
        return;
    }
    size_t n = _pending.size();
    for (size_t i = 0; i < n; i++) {
        int gx = _x0 + (int)(i % w) - _colOfs;
        int gy = _y0 + (int)(i / w) - _rowOfs;
        if (_madctl & MADCTL_X_FLIP) gx = _w - 1 - gx;
        if ((_madctl & MADCTL_Y_FLIP) == MADCTL_Y_FLIP) gy = _h - 1 - gy;
        if (gx < 0 || gy < 0 || gx >= _w || gy >= _h) continue;
        _gram[gy * _w + gx] = _pending[i];
    }
    _dirty = true;
}

Panel::Stats Panel::stats() {
    std::lock_guard<std::mutex> lk(_m);
    return _stats;
}

bool Panel::render(uint32_t *argb, int cornerMode, bool force) {
    std::lock_guard<std::mutex> lk(_m);
    if (!_dirty && !force && cornerMode == _lastCornerMode) return false;
    if (!force) _dirty = false; // a screenshot must not hide the change from the window
    _lastCornerMode = cornerMode;
    const bool lit = _displayOn && !_sleeping;
    // AMOLED: brightness scales emitted light, black stays black.
    const uint32_t gain = lit ? (uint32_t)_brightness + 1 : 0;
    for (int i = 0; i < _w * _h; i++) {
        uint16_t c = _gram[i];
        if (_inverted) c = ~c;
        uint32_t r = ((c >> 11) & 0x1F) * 255 / 31;
        uint32_t g = ((c >> 5) & 0x3F) * 255 / 63;
        uint32_t b = (c & 0x1F) * 255 / 31;
        r = r * gain >> 8;
        g = g * gain >> 8;
        b = b * gain >> 8;
        if (!_glass[i]) {
            if (cornerMode == 1) {
                r = g = b = 0x16; // bezel
            } else if (cornerMode == 2) {
                // x-ray: keep the hidden pixels visible, tinted red
                r = 0x50 + (r * 3 >> 2 > 0xAF ? 0xAF : r * 3 >> 2);
                g = g >> 1;
                b = b >> 1;
            }
        }
        argb[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    return true;
}

} // namespace sim
