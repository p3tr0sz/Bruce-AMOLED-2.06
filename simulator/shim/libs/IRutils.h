#pragma once
#include "IRrecv.h"
static inline String typeToString(decode_type_t, bool isRepeat = false) { return String("UNKNOWN"); }
static inline String resultToHumanReadableBasic(const decode_results *) { return String(); }
static inline String resultToSourceCode(const decode_results *) { return String(); }
static inline uint16_t *resultToRawArray(const decode_results *) { return nullptr; }
static inline uint16_t getCorrectedRawLength(const decode_results *) { return 0; }
static inline String uint64ToString(uint64_t v, uint8_t base = 10) { return String((unsigned long)v, base); }
static inline bool hasACState(decode_type_t) { return false; }
