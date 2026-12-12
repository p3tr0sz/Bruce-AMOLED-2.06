// SD card, mapped onto the host directory <data>/sd. Mirrors lib/HAL/SD.h.
#pragma once
#include "FS.h"
#include "SPI.h"
typedef enum { CARD_NONE, CARD_MMC, CARD_SD, CARD_SDHC, CARD_UNKNOWN } sdcard_type_t;
namespace fs {
class SDFS : public FS {
public:
    SDFS();
    bool begin(uint8_t ssPin = SS, SPIClass &spi = SPI, uint32_t frequency = 4000000,
               const char *mountpoint = "/sd", uint8_t max_files = 5, bool format_if_empty = false);
    void end();
    sdcard_type_t cardType();
    uint64_t cardSize();
    size_t numSectors();
    size_t sectorSize();
    uint64_t totalBytes();
    uint64_t usedBytes();
    bool readRAW(uint8_t *buffer, uint32_t sector) { return false; }
    bool writeRAW(uint8_t *buffer, uint32_t sector) { return false; }
private:
    bool _mounted = false;
};
} // namespace fs
extern fs::SDFS SD;
using namespace fs;
typedef fs::File SDFile;
typedef fs::SDFS SDFileSystemClass;
#define SDFileSystem SD
