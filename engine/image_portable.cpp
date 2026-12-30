// Image files (image_read.h, image_write.h) without ImageIO: PNG through zlib,
// and Windows icons, whose pictures are bitmaps or PNGs.
#include "engine/image_read.h"
#include "engine/image_write.h"

#include <zlib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace shogo {

namespace {

const uint8_t kPngMagic[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};

uint32_t be32(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t le32(const uint8_t *p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
uint32_t le16(const uint8_t *p) { return uint32_t(p[1]) << 8 | p[0]; }

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

constexpr uint32_t kMaxSide = 16384;

// 8-bit gray, RGB, palette, gray + alpha and RGBA, not interlaced: what icons use.
bool decodePNG(const uint8_t *d, size_t n, Image &out)
{
    if (n < 33 || memcmp(d, kPngMagic, 8) != 0) return false;
    uint32_t w = 0, h = 0;
    int type = -1;
    std::vector<uint8_t> packed, palette, alpha;
    for (size_t at = 8; at + 12 <= n;) {
        const uint32_t len = be32(d + at);
        const uint8_t *body = d + at + 8;
        if (len > n - at - 12) return false;
        if (!memcmp(d + at + 4, "IHDR", 4) && len >= 13) {
            w = be32(body), h = be32(body + 4), type = body[9];
            if (body[8] != 8 || body[12] != 0) return false;
        } else if (!memcmp(d + at + 4, "PLTE", 4)) palette.assign(body, body + len);
        else if (!memcmp(d + at + 4, "tRNS", 4)) alpha.assign(body, body + len);
        else if (!memcmp(d + at + 4, "IDAT", 4)) packed.insert(packed.end(), body, body + len);
        else if (!memcmp(d + at + 4, "IEND", 4)) break;
        at += 12 + size_t(len);
    }
    const int channels = type == 0 || type == 3 ? 1 : type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 0;
    if (!channels || !w || !h || w > kMaxSide || h > kMaxSide) return false;
    const size_t stride = size_t(w) * size_t(channels);
    std::vector<uint8_t> raw((stride + 1) * h);
    uLongf size = uLongf(raw.size());
    if (uncompress(raw.data(), &size, packed.data(), uLong(packed.size())) != Z_OK || size != raw.size()) return false;
    out.w = int(w), out.h = int(h);
    out.rgba.assign(size_t(w) * h * 4, 255);
    std::vector<uint8_t> prev(stride, 0);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t filter = raw[y * (stride + 1)];
        uint8_t *row = &raw[y * (stride + 1) + 1];
        for (size_t i = 0; i < stride; ++i) {
            const int a = i >= size_t(channels) ? row[i - size_t(channels)] : 0, b = prev[i];
            const int c = i >= size_t(channels) ? prev[i - size_t(channels)] : 0;
            int add = 0;
            if (filter == 1) add = a;
            else if (filter == 2) add = b;
            else if (filter == 3) add = (a + b) / 2;
            else if (filter == 4) {
                const int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
                add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            } else if (filter != 0) return false;
            row[i] = uint8_t(row[i] + add);
        }
        prev.assign(row, row + stride);
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t *o = &out.rgba[(size_t(y) * w + x) * 4];
            const uint8_t *s = row + size_t(x) * size_t(channels);
            if (type == 3) {
                if (size_t(s[0]) * 3 + 2 >= palette.size()) return false;
                memcpy(o, &palette[size_t(s[0]) * 3], 3);
                if (s[0] < alpha.size()) o[3] = alpha[s[0]];
            } else if (channels <= 2) {
                o[0] = o[1] = o[2] = s[0];
                if (channels == 2) o[3] = s[1];
            } else {
                memcpy(o, s, size_t(channels));
            }
        }
    }
    return true;
}

// An icon's bitmap: its colours bottom-up, then a 1-bit mask (1 = see-through).
bool decodeDIB(const uint8_t *d, size_t n, Image &out)
{
    if (n < 40 || le32(d) < 40) return false;
    const uint32_t header = le32(d), w = le32(d + 4), h = le32(d + 8) / 2, bits = le16(d + 14);
    uint32_t colors = le32(d + 32);
    if (!w || !h || w > kMaxSide || h > kMaxSide || le32(d + 16) != 0) return false;
    if (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32) return false;
    if (bits <= 8 && (!colors || colors > (1u << bits))) colors = 1u << bits;
    if (bits > 8) colors = 0;
    const size_t stride = (size_t(w) * bits + 31) / 32 * 4, maskStride = (size_t(w) + 31) / 32 * 4;
    const size_t palette = header, pixels = palette + size_t(colors) * 4, mask = pixels + stride * h;
    if (header > n || mask > n) return false;
    const bool hasMask = mask + maskStride * h <= n;
    out.w = int(w), out.h = int(h);
    out.rgba.assign(size_t(w) * h * 4, 255);
    bool anyAlpha = false;
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t *row = d + pixels + stride * (h - 1 - y);
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t *o = &out.rgba[(size_t(y) * w + x) * 4];
            const uint8_t *s = nullptr;
            if (bits >= 24) s = row + size_t(x) * (bits / 8);
            else {
                const uint32_t bit = x * bits, index = (row[bit / 8] >> (8 - bits - bit % 8)) & ((1u << bits) - 1);
                if (index >= colors) continue;
                s = d + palette + size_t(index) * 4;
            }
            o[0] = s[2], o[1] = s[1], o[2] = s[0];
            if (bits == 32) o[3] = s[3], anyAlpha |= s[3] != 0;
        }
    }
    if (!anyAlpha)  // no alpha of its own: the mask says
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x) {
                const bool clear = hasMask && (d[mask + maskStride * (h - 1 - y) + x / 8] >> (7 - x % 8) & 1);
                out.rgba[(size_t(y) * w + x) * 4 + 3] = clear ? 0 : 255;
            }
    return true;
}

void put32(std::vector<uint8_t> &v, uint32_t x)
{
    for (int s = 24; s >= 0; s -= 8) v.push_back(uint8_t(x >> s));
}

void chunk(std::vector<uint8_t> &png, const char *type, const std::vector<uint8_t> &body)
{
    put32(png, uint32_t(body.size()));
    const size_t start = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), body.begin(), body.end());
    put32(png, uint32_t(crc32(0, png.data() + start, uInt(png.size() - start))));
}

}  // namespace

bool decodeImageRGBA(const std::vector<uint8_t> &data, int &width, int &height, std::vector<uint8_t> &rgba)
{
    Image best;
    if (!decodePNG(data.data(), data.size(), best)) {
        best = {};
        const size_t n = data.size();
        if (n < 6 || le16(&data[0]) != 0 || le16(&data[2]) != 1) return false;
        const size_t count = le16(&data[4]);
        for (size_t i = 0; i < count && 6 + (i + 1) * 16 <= n; ++i) {
            const size_t size = le32(&data[6 + i * 16 + 8]), at = le32(&data[6 + i * 16 + 12]);
            if (at > n || size > n - at) continue;
            Image img;
            if ((decodePNG(&data[0] + at, size, img) || decodeDIB(&data[0] + at, size, img)) && img.w > best.w)
                best = std::move(img);
        }
    }
    if (!best.w) return false;
    width = best.w;
    height = best.h;
    rgba = std::move(best.rgba);
    return true;
}

bool writePNG(const Surface &s, const std::string &path)
{
    if (s.width <= 0 || s.height <= 0) return false;
    std::vector<uint8_t> raw;
    raw.reserve(size_t(s.height) * (size_t(s.width) * 3 + 1));
    for (int y = 0; y < s.height; ++y) {
        raw.push_back(0);  // no filter
        for (int x = 0; x < s.width; ++x) {
            const uint32_t p = s.pixels[size_t(y) * size_t(s.width) + size_t(x)];
            raw.push_back(uint8_t(p >> 16));
            raw.push_back(uint8_t(p >> 8));
            raw.push_back(uint8_t(p));
        }
    }
    uLongf size = compressBound(uLong(raw.size()));
    std::vector<uint8_t> packed(size), header, png(kPngMagic, kPngMagic + 8);
    if (compress2(packed.data(), &size, raw.data(), uLong(raw.size()), 6) != Z_OK) return false;
    packed.resize(size);
    put32(header, uint32_t(s.width));
    put32(header, uint32_t(s.height));
    for (uint8_t b : {8, 2, 0, 0, 0}) header.push_back(b);  // 8-bit RGB
    chunk(png, "IHDR", header);
    chunk(png, "IDAT", packed);
    chunk(png, "IEND", {});
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = fwrite(png.data(), 1, png.size(), f) == png.size();
    return fclose(f) == 0 && ok;
}

}  // namespace shogo
