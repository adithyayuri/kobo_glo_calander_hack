#include "framebuffer.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace {

// Decode one UTF-8 code point, advancing p. Invalid bytes yield U+FFFD.
int decodeUtf8(const unsigned char *&p) {
    unsigned char c = *p++;
    if (c < 0x80) return c;
    int need = 0;
    int cp = 0;
    if ((c & 0xE0) == 0xC0) {
        need = 1;
        cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        need = 2;
        cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        need = 3;
        cp = c & 0x07;
    } else {
        return 0xFFFD;
    }
    for (int i = 0; i < need; ++i) {
        if ((*p & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (*p++ & 0x3F);
    }
    return cp;
}

} // namespace

Framebuffer::Framebuffer(int w, int h) : w_(w), h_(h), px_(size_t(w) * h, 0xFF) {}

void Framebuffer::clear(uint8_t v) {
    std::memset(px_.data(), v, px_.size());
}

void Framebuffer::fillRect(int x, int y, int w, int h, uint8_t v) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w;
    int y1 = y + h;
    if (x1 > w_) x1 = w_;
    if (y1 > h_) y1 = h_;
    if (x1 <= x0 || y1 <= y0) return;
    for (int yy = y0; yy < y1; ++yy) {
        std::memset(px_.data() + size_t(yy) * w_ + x0, v, size_t(x1 - x0));
    }
}

void Framebuffer::blend(int x, int y, uint8_t alpha, uint8_t v) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
    uint8_t &dst = px_[size_t(y) * w_ + x];
    unsigned a = alpha;
    dst = static_cast<uint8_t>((unsigned(dst) * (255 - a) + unsigned(v) * a) / 255);
}

bool Framebuffer::loadFonts(const std::string &regularPath,
                            const std::string &boldPath) {
    auto readFile = [](const std::string &path, std::vector<unsigned char> &out) {
        if (path.empty()) return false;
        FILE *f = std::fopen(path.c_str(), "rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n <= 0) {
            std::fclose(f);
            return false;
        }
        out.resize(static_cast<size_t>(n));
        size_t got = std::fread(out.data(), 1, out.size(), f);
        std::fclose(f);
        return got == out.size();
    };

    if (!readFile(regularPath, regData_)) return false;

    stbtt_fontinfo *info = new stbtt_fontinfo();
    if (!stbtt_InitFont(info, regData_.data(),
                        stbtt_GetFontOffsetForIndex(regData_.data(), 0))) {
        delete info;
        regData_.clear();
        return false;
    }
    regInfo_ = info;

    if (readFile(boldPath, boldData_)) {
        stbtt_fontinfo *bi = new stbtt_fontinfo();
        if (stbtt_InitFont(bi, boldData_.data(),
                           stbtt_GetFontOffsetForIndex(boldData_.data(), 0))) {
            boldInfo_ = bi;
        } else {
            delete bi;
            boldData_.clear();
        }
    }
    return true;
}

int Framebuffer::measure(const std::string &s, int px, bool bold) {
    if (!regInfo_ || s.empty() || px <= 0) return 0;
    stbtt_fontinfo *info = static_cast<stbtt_fontinfo *>(
        bold && boldInfo_ ? boldInfo_ : regInfo_);
    float scale = stbtt_ScaleForPixelHeight(info, static_cast<float>(px));
    int width = 0;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(s.c_str());
    int prev = 0;
    while (*p) {
        int cp = decodeUtf8(p);
        if (stbtt_FindGlyphIndex(info, cp) == 0) continue; // strip tofu
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(info, cp, &adv, &lsb);
        if (prev) {
            width += static_cast<int>(
                std::lround(stbtt_GetCodepointKernAdvance(info, prev, cp) * scale));
        }
        width += static_cast<int>(std::lround(adv * scale));
        prev = cp;
    }
    return width;
}

int Framebuffer::drawText(int x, int y, const std::string &s, int px,
                          uint8_t v, bool bold) {
    if (!regInfo_ || s.empty() || px <= 0) return 0;
    stbtt_fontinfo *info = static_cast<stbtt_fontinfo *>(
        bold && boldInfo_ ? boldInfo_ : regInfo_);
    float scale = stbtt_ScaleForPixelHeight(info, static_cast<float>(px));

    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(info, &ascent, &descent, &lineGap);
    int baseline = y + static_cast<int>(std::lround(ascent * scale));

    int penX = x;
    int prev = 0;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(s.c_str());
    while (*p) {
        int cp = decodeUtf8(p);
        if (stbtt_FindGlyphIndex(info, cp) == 0) continue; // strip tofu
        if (prev) {
            penX += static_cast<int>(
                std::lround(stbtt_GetCodepointKernAdvance(info, prev, cp) * scale));
        }
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(info, cp, &adv, &lsb);

        if (cp != ' ') {
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            stbtt_GetCodepointBitmapBox(info, cp, scale, scale, &x0, &y0, &x1, &y1);
            int gw = x1 - x0;
            int gh = y1 - y0;
            if (gw > 0 && gh > 0) {
                // Only rasterise if it can land on-screen.
                int dx = penX + x0;
                int dy = baseline + y0;
                if (dx < w_ && dy < h_ && dx + gw > 0 && dy + gh > 0) {
                    static std::vector<unsigned char> bmp;
                    bmp.resize(static_cast<size_t>(gw) * gh);
                    stbtt_MakeCodepointBitmap(info, bmp.data(), gw, gh, gw,
                                              scale, scale, cp);
                    for (int yy = 0; yy < gh; ++yy) {
                        for (int xx = 0; xx < gw; ++xx) {
                            unsigned char a = bmp[size_t(yy) * gw + xx];
                            if (a) blend(dx + xx, dy + yy, a, v);
                        }
                    }
                }
            }
        }

        penX += static_cast<int>(std::lround(adv * scale));
        prev = cp;
    }
    return penX - x;
}
