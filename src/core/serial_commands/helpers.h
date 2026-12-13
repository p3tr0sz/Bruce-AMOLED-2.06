#ifndef __SERIAL_HELPERS_H__
#define __SERIAL_HELPERS_H__
#include <stdlib.h>

// Non-throwing numeric parse (std::stoul aborts the firmware on bad input when exceptions are off).
// Returns 0 for unparsable input.
inline unsigned long long bruceParseUll(const char *s, int base = 10) {
    if (!s || !*s) return 0;
    char *end = nullptr;
    unsigned long long v = strtoull(s, &end, base);
    if (end == s) return 0;
    return v;
}

#ifndef LITE_VERSION
#include <precompiler_flags.h>

#include <Arduino.h>
#include <PSRamFS.h>

bool _setupPsramFs();
char *_readFileFromSerial(size_t fileSizeChar = SAFE_STACK_BUFFER_SIZE);

#endif
#endif
