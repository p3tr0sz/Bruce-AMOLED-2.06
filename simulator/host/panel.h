// Model of the CO5300 AMOLED controller as wired on the Waveshare 2.06" board.
//
// The firmware talks to it exactly like on hardware: the real Arduino_GFX
// CO5300 driver issues MIPI DCS commands (CASET / PASET / RAMWR / ...) on a
// fake QSPI bus (Arduino_ESP32QSPI.h) which forwards them here.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace sim {

class Panel {
public:
    // w/h: visible pixels. colOffset/rowOffset: where the visible area starts
    // in controller GRAM (TFT_COL_OFS1 / TFT_ROW_OFS1 of the board).
    Panel(int w, int h, int colOffset, int rowOffset, int cornerRadius);

    // --- bus side (firmware threads) ---
    void command(uint8_t c);
    void data(const uint8_t *bytes, size_t len);
    void pixels(const uint16_t *px, size_t count);        // host-endian RGB565
    void pixelRepeat(uint16_t px, size_t count);

    // --- front end (main thread) ---
    int width() const { return _w; }
    int height() const { return _h; }
    // Renders what a user would see into ARGB8888. Returns false when nothing
    // changed since the last call with the same settings.
    bool render(uint32_t *argb, int cornerMode, bool force);
    bool insideGlass(int x, int y) const;

    std::atomic<bool> strict{true}; // model the "window must be >1 row and fully written" quirk
    struct Stats {
        uint64_t writes = 0, droppedOneRow = 0, droppedPartial = 0;
    };
    Stats stats();

private:
    void finishWrite();
    void pushPixel(uint16_t px);
    void commit();

    const int _w, _h, _colOfs, _rowOfs, _radius;
    std::mutex _m;
    std::vector<uint16_t> _gram;
    std::vector<uint8_t> _glass; // 1 = inside the rounded aperture

    uint8_t _cmd = 0;
    std::vector<uint8_t> _params;
    int _x0 = 0, _x1 = 0, _y0 = 0, _y1 = 0;
    bool _writing = false;
    std::vector<uint16_t> _pending;
    size_t _need = 0;
    bool _havePartialByte = false;
    uint8_t _partialByte = 0;

    uint8_t _madctl = 0;
    uint8_t _brightness = 0xBF;
    bool _displayOn = false, _sleeping = true, _inverted = false;
    bool _dirty = true;
    int _lastCornerMode = -1;
    Stats _stats;
};

Panel &panel();

} // namespace sim
