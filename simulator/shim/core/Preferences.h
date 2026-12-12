// NVS key/value store, persisted as files under <data>/nvs.
#pragma once
#include "Arduino.h"
class Preferences {
public:
    bool begin(const char *name, bool readOnly = false, const char *partition = nullptr);
    void end();
    bool clear();
    bool remove(const char *key);
    bool isKey(const char *key);
    size_t putBytes(const char *key, const void *value, size_t len);
    size_t getBytes(const char *key, void *buf, size_t maxLen);
    size_t getBytesLength(const char *key);
    size_t putString(const char *key, const char *value);
    size_t putString(const char *key, const String &value) { return putString(key, value.c_str()); }
    String getString(const char *key, const String &def = String());
    size_t getString(const char *key, char *value, size_t maxLen);
#define SIM_PREF_(T, N)                                                                                     \
    size_t put##N(const char *key, T v) { return putBytes(key, &v, sizeof(v)); }                            \
    T get##N(const char *key, T def = 0) { T v; return getBytes(key, &v, sizeof(v)) == sizeof(v) ? v : def; }
    SIM_PREF_(int8_t, Char) SIM_PREF_(uint8_t, UChar) SIM_PREF_(int16_t, Short) SIM_PREF_(uint16_t, UShort)
    SIM_PREF_(int32_t, Int) SIM_PREF_(uint32_t, UInt) SIM_PREF_(int32_t, Long) SIM_PREF_(uint32_t, ULong)
    SIM_PREF_(int64_t, Long64) SIM_PREF_(uint64_t, ULong64) SIM_PREF_(float, Float) SIM_PREF_(double, Double)
    SIM_PREF_(bool, Bool)
#undef SIM_PREF_
private:
    String _dir;
    bool _open = false;
};
