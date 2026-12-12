// LittleFS, the SD card and NVS, all stored as plain files under the data
// directory so they can be inspected and edited from the host.
#include "sim.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <SD.h>
#include <vfs_api.h>

#include <filesystem>
#include <fstream>
#include <system_error>

namespace stdfs = std::filesystem;

namespace {
// VFSImpl keeps the pointer it is given, so the strings must outlive it.
std::string &keep(const std::string &s) {
    static std::vector<std::string *> all;
    all.push_back(new std::string(s));
    return *all.back();
}

uint64_t dirSize(const std::string &dir) {
    uint64_t total = 0;
    std::error_code ec;
    for (auto it = stdfs::recursive_directory_iterator(dir, ec); !ec && it != stdfs::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    }
    return total;
}

bool mount(fs::FSImplPtr impl, const char *sub) {
    std::string dir = sim::dataPath(sub);
    std::error_code ec;
    stdfs::create_directories(dir, ec);
    if (!stdfs::is_directory(dir, ec)) return false;
    impl->mountpoint(keep(dir).c_str());
    return true;
}
} // namespace

// ---- LittleFS ----
fs::LittleFSFS LittleFS;
fs::LittleFSFS::LittleFSFS() : FS(FSImplPtr(new VFSImpl())) {}
bool fs::LittleFSFS::begin(bool, const char *, uint8_t, const char *) {
    _mounted = mount(_impl, "littlefs");
    return _mounted;
}
bool fs::LittleFSFS::format() {
    std::error_code ec;
    stdfs::remove_all(sim::dataPath("littlefs"), ec);
    return true;
}
size_t fs::LittleFSFS::totalBytes() { return 8u << 20; }
size_t fs::LittleFSFS::usedBytes() { return (size_t)dirSize(sim::dataPath("littlefs")); }
void fs::LittleFSFS::end() { _mounted = false; }

// ---- SD ----
fs::SDFS SD;
fs::SDFS::SDFS() : FS(FSImplPtr(new VFSImpl())) {}
bool fs::SDFS::begin(uint8_t, SPIClass &, uint32_t, const char *, uint8_t, bool) {
    // No <data>/sd directory means "no card inserted".
    std::error_code ec;
    if (!stdfs::is_directory(sim::dataPath("sd"), ec)) {
        _mounted = false;
        return false;
    }
    _mounted = mount(_impl, "sd");
    return _mounted;
}
void fs::SDFS::end() { _mounted = false; }
sdcard_type_t fs::SDFS::cardType() { return _mounted ? CARD_SDHC : CARD_NONE; }
uint64_t fs::SDFS::cardSize() { return _mounted ? 32ull << 30 : 0; }
size_t fs::SDFS::numSectors() { return _mounted ? (size_t)((32ull << 30) / 512) : 0; }
size_t fs::SDFS::sectorSize() { return 512; }
uint64_t fs::SDFS::totalBytes() { return cardSize(); }
uint64_t fs::SDFS::usedBytes() { return _mounted ? dirSize(sim::dataPath("sd")) : 0; }

// ---- Preferences (NVS): one file per key ----
bool Preferences::begin(const char *name, bool, const char *) {
    std::string dir = sim::dataPath("nvs") + "/" + name;
    std::error_code ec;
    stdfs::create_directories(dir, ec);
    _dir = dir.c_str();
    _open = true;
    return true;
}
void Preferences::end() { _open = false; }
bool Preferences::clear() {
    if (!_open) return false;
    std::error_code ec;
    for (auto &e : stdfs::directory_iterator(_dir.c_str(), ec)) stdfs::remove(e.path(), ec);
    return true;
}
bool Preferences::remove(const char *key) {
    std::error_code ec;
    return _open && stdfs::remove(std::string(_dir.c_str()) + "/" + key, ec);
}
bool Preferences::isKey(const char *key) {
    std::error_code ec;
    return _open && stdfs::exists(std::string(_dir.c_str()) + "/" + key, ec);
}
size_t Preferences::putBytes(const char *key, const void *value, size_t len) {
    if (!_open) return 0;
    std::ofstream f(std::string(_dir.c_str()) + "/" + key, std::ios::binary | std::ios::trunc);
    f.write((const char *)value, (std::streamsize)len);
    return f ? len : 0;
}
size_t Preferences::getBytesLength(const char *key) {
    std::error_code ec;
    if (!_open) return 0;
    auto n = stdfs::file_size(std::string(_dir.c_str()) + "/" + key, ec);
    return ec ? 0 : (size_t)n;
}
size_t Preferences::getBytes(const char *key, void *buf, size_t maxLen) {
    if (!_open) return 0;
    std::ifstream f(std::string(_dir.c_str()) + "/" + key, std::ios::binary);
    if (!f) return 0;
    f.read((char *)buf, (std::streamsize)maxLen);
    return (size_t)f.gcount();
}
size_t Preferences::putString(const char *key, const char *value) { return putBytes(key, value, strlen(value)); }
String Preferences::getString(const char *key, const String &def) {
    size_t n = getBytesLength(key);
    if (!isKey(key)) return def;
    std::string s(n, '\0');
    getBytes(key, s.data(), n);
    return String(s.c_str());
}
size_t Preferences::getString(const char *key, char *value, size_t maxLen) {
    if (!isKey(key) || maxLen == 0) return 0;
    size_t n = getBytes(key, value, maxLen - 1);
    value[n] = 0;
    return n;
}
