#include "png.h"
#include <cstdio>
#include <vector>

namespace {
uint32_t crcTable[256];
void initCrc() {
    for (uint32_t n = 0; n < 256; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crcTable[n] = c;
    }
}
uint32_t crc(const uint8_t *p, size_t n, uint32_t c = 0xFFFFFFFFu) {
    for (size_t i = 0; i < n; i++) c = crcTable[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c;
}
void be32(std::vector<uint8_t> &v, uint32_t x) {
    v.push_back(x >> 24);
    v.push_back(x >> 16);
    v.push_back(x >> 8);
    v.push_back(x);
}
bool chunk(FILE *f, const char *type, const std::vector<uint8_t> &body) {
    std::vector<uint8_t> out;
    be32(out, (uint32_t)body.size());
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), body.begin(), body.end());
    uint32_t c = crc(out.data() + 4, out.size() - 4) ^ 0xFFFFFFFFu;
    be32(out, c);
    return fwrite(out.data(), 1, out.size(), f) == out.size();
}
} // namespace

bool writePng(const std::string &path, const uint32_t *argb, int w, int h) {
    static bool init = (initCrc(), true);
    (void)init;
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return false;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    bool ok = fwrite(sig, 1, 8, f) == 8;

    std::vector<uint8_t> ihdr;
    be32(ihdr, (uint32_t)w);
    be32(ihdr, (uint32_t)h);
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0}); // 8-bit RGB
    ok = chunk(f, "IHDR", ihdr) && ok;

    std::vector<uint8_t> raw;
    raw.reserve((size_t)h * (w * 3 + 1));
    for (int y = 0; y < h; y++) {
        raw.push_back(0); // filter: none
        for (int x = 0; x < w; x++) {
            uint32_t p = argb[y * w + x];
            raw.push_back(p >> 16);
            raw.push_back(p >> 8);
            raw.push_back(p);
        }
    }
    // zlib stream made of stored (uncompressed) deflate blocks
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (size_t pos = 0; pos < raw.size();) {
        size_t n = raw.size() - pos;
        if (n > 65535) n = 65535;
        z.push_back(pos + n == raw.size() ? 1 : 0);
        z.push_back(n & 0xFF);
        z.push_back(n >> 8);
        z.push_back(~n & 0xFF);
        z.push_back((~n >> 8) & 0xFF);
        for (size_t i = 0; i < n; i++) {
            a = (a + raw[pos + i]) % 65521;
            b = (b + a) % 65521;
        }
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    be32(z, (b << 16) | a);
    ok = chunk(f, "IDAT", z) && ok;
    ok = chunk(f, "IEND", {}) && ok;
    bool closed = fclose(f) == 0;
    return ok && closed;
}
