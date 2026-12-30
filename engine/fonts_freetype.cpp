// Fonts (fonts.h) through FreeType, for systems without Core Text. The game
// asks for Windows fonts; the Liberation fonts have the same widths. They're
// looked for next to the program (fonts/), then in the system's folders.
#include "engine/fonts.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <strings.h>
#include <vector>

namespace shogo {

struct Font::Impl {
    FT_Face face = nullptr;
    int ascent = 0, descent = 0, lineHeight = 0;
    bool underline = false;
};

namespace {

FT_Library library()
{
    static FT_Library lib = [] {
        FT_Library l = nullptr;
        if (FT_Init_FreeType(&l) != 0) fprintf(stderr, "[fonts] FreeType doesn't start\n");
        return l;
    }();
    return lib;
}

// Every font file by lower-case name, the first folder's winning.
const std::map<std::string, std::string> &fontFiles()
{
    static const std::map<std::string, std::string> files = [] {
        namespace fs = std::filesystem;
        std::map<std::string, std::string> found;
        std::vector<fs::path> dirs;
        if (const char *d = getenv("SHOGO_FONT_DIR")) dirs.push_back(d);
        std::error_code ec;
        fs::path exe = fs::read_symlink("/proc/self/exe", ec);
        if (!ec) dirs.push_back(exe.parent_path() / "fonts");
        dirs.push_back("/usr/share/fonts");
        dirs.push_back("/usr/local/share/fonts");
        for (const fs::path &dir : dirs) {
            ec.clear();
            for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
                 !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                std::string name = it->path().filename().string();
                for (char &c : name) c = char(tolower((unsigned char)c));
                if (name.size() > 4 && (!name.compare(name.size() - 4, 4, ".ttf") || !name.compare(name.size() - 4, 4, ".otf")))
                    found.emplace(name, it->path().string());
            }
        }
        return found;
    }();
    return files;
}

std::string fontFile(const std::string &name, bool italic, bool bold)
{
    const char *family = "liberationsans", *fallback = "dejavusans";
    if (strncasecmp(name.c_str(), "Times", 5) == 0) family = "liberationserif", fallback = "dejavuserif";
    if (strncasecmp(name.c_str(), "Courier", 7) == 0) family = "liberationmono", fallback = "dejavusansmono";
    const char *style = bold ? (italic ? "-bolditalic" : "-bold") : (italic ? "-italic" : "-regular");
    const auto &files = fontFiles();
    for (const std::string &file : {std::string(family) + style + ".ttf", std::string(family) + "-regular.ttf",
                                    std::string(fallback) + ".ttf"})
        if (auto it = files.find(file); it != files.end()) return it->second;
    static bool told = false;
    if (!told) fprintf(stderr, "[fonts] no Liberation or DejaVu fonts found: text won't look right\n");
    told = true;
    return files.empty() ? std::string() : files.begin()->second;
}

// Windows' Latin-1 (code page 1252) to Unicode.
uint32_t unicode(unsigned char c)
{
    static const uint16_t high[32] = {0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                      0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,   0x017D, 0x8F,
                                      0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                      0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
    return c >= 0x80 && c < 0xA0 ? high[c - 0x80] : c;
}

// Hinted for black and white pixels, as GDI drew them. Glyphs advance by their
// unhinted width, which keeps lines as long as the other platforms'.
constexpr FT_Int32 kLoad = FT_LOAD_TARGET_MONO;

double advance(FT_Face face, unsigned char c)
{
    if (FT_Load_Char(face, unicode(c), kLoad) != 0) return 0;
    return double(face->glyph->linearHoriAdvance) / 65536.0;
}

double lineWidth(FT_Face face, const std::string &s)
{
    double w = 0;
    for (char c : s) w += advance(face, (unsigned char)c);
    return w;
}

// Runs fn(line, lineIndex) for each '\n'-separated line.
template <class Fn> void forEachLine(const char *text, Fn fn)
{
    int index = 0;
    const char *start = text;
    for (const char *p = text;; ++p) {
        if (*p == '\n' || *p == '\0') {
            std::string line(start, p);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            fn(line, index++);
            if (*p == '\0') break;
            start = p + 1;
        }
    }
}

FT_F26Dot6 fixed26(double v) { return FT_F26Dot6(std::lround(std::max(v, 1.0) * 64)); }

}  // namespace

std::unique_ptr<Font> Font::create(const std::string &name, int width, int height, bool italic, bool underline,
                                   bool bold)
{
    std::unique_ptr<Font> f(new Font);
    f->m = new Impl;
    f->m->underline = underline;
    // GDI: positive height is the cell height (ascent + descent); negative is the em height.
    const int cell = std::abs(height ? height : 16);
    f->m->lineHeight = cell;
    const std::string file = fontFile(name, italic, bold);
    FT_Face face = nullptr;
    if (file.empty() || !library() || FT_New_Face(library(), file.c_str(), 0, &face) != 0) return f;  // draws nothing
    f->m->face = face;
    const double em = face->units_per_EM, up = face->ascender / em, down = -face->descender / em;
    const double size = height < 0 || up + down <= 0 ? cell : cell / (up + down);
    FT_Set_Char_Size(face, fixed26(size), fixed26(size), 72, 72);
    f->m->ascent = int(std::lround(size * up));
    f->m->descent = int(std::lround(size * down));
    f->m->lineHeight = std::max(cell, f->m->ascent + f->m->descent);
    if (width > 0) {
        // GDI's average character width is roughly the mean lowercase advance.
        const double avg = lineWidth(face, "abcdefghijklmnopqrstuvwxyz") / 26.0;
        if (avg > 0) FT_Set_Char_Size(face, fixed26(size * width / avg), fixed26(size), 72, 72);
    }
    return f;
}

Font::~Font()
{
    magic = 0;
    if (m && m->face) FT_Done_Face(m->face);
    delete m;
}

void Font::measure(const char *text, int *w, int *h) const
{
    int maxW = 0, lines = 0;
    forEachLine(text ? text : "", [&](const std::string &s, int) {
        if (m->face) maxW = std::max(maxW, int(std::ceil(lineWidth(m->face, s))));
        ++lines;
    });
    if (w) *w = maxW;
    if (h) *h = lines * m->lineHeight;
}

void Font::draw(Surface &dst, const char *text, int x, int y, uint32_t color, const DRect *clip) const
{
    dst.touch();
    int tw = 0, th = 0;
    measure(text, &tw, &th);
    if (tw <= 0 || th <= 0) return;

    DRect c = clip ? *clip : DRect{0, 0, dst.width, dst.height};
    // Nothing outside the text's own box either.
    c.left = std::max({c.left, 0, x});
    c.top = std::max({c.top, 0, y});
    c.right = std::min({c.right, dst.width, x + tw});
    c.bottom = std::min({c.bottom, dst.height, y + th});
    auto plot = [&](int px, int py) {
        if (px >= c.left && px < c.right && py >= c.top && py < c.bottom) dst.row(py)[px] = color;
    };
    forEachLine(text, [&](const std::string &s, int index) {
        const int baseline = y + index * m->lineHeight + m->ascent;
        double pen = 0;
        for (char ch : s) {
            if (FT_Load_Char(m->face, unicode((unsigned char)ch), kLoad | FT_LOAD_RENDER) != 0) continue;
            const FT_GlyphSlot g = m->face->glyph;
            const FT_Bitmap &bm = g->bitmap;
            const int left = x + int(std::lround(pen)) + g->bitmap_left, top = baseline - g->bitmap_top;
            for (int gy = 0; gy < int(bm.rows); ++gy)
                for (int gx = 0; gx < int(bm.width); ++gx) {
                    const uint8_t *row = bm.buffer + gy * bm.pitch;
                    const bool on = bm.pixel_mode == FT_PIXEL_MODE_MONO ? (row[gx >> 3] >> (7 - (gx & 7))) & 1 : row[gx] >= 128;
                    if (on) plot(left + gx, top + gy);
                }
            pen += double(g->linearHoriAdvance) / 65536.0;
        }
        if (m->underline)
            for (int ux = 0; ux < int(std::ceil(pen)); ++ux) plot(x + ux, baseline + 1);
    });
}

}  // namespace shogo
