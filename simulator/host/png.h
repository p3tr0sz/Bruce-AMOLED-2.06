#pragma once
#include <cstdint>
#include <string>
// Writes w*h ARGB8888 pixels as an (uncompressed) PNG. Returns false on I/O error.
bool writePng(const std::string &path, const uint32_t *argb, int w, int h);
