// LittleFS, mapped onto the host directory <data>/littlefs.
#pragma once
#include "FS.h"
namespace fs {
class LittleFSFS : public FS {
public:
    LittleFSFS();
    bool begin(bool formatOnFail = false, const char *basePath = "/littlefs", uint8_t maxOpenFiles = 10,
               const char *partitionLabel = "spiffs");
    bool format();
    size_t totalBytes();
    size_t usedBytes();
    void end();
private:
    bool _mounted = false;
};
} // namespace fs
extern fs::LittleFSFS LittleFS;
