#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <cstdint>
#include <string>
#include <vector>

// A plain 8-bit grayscale surface. Both display back ends draw into one of
// these; the FBInk back end blits it to the panel, the host back end writes
// it to a PNG. UI code never touches this directly (it uses Display).
class Framebuffer {
public:
    Framebuffer(int w, int h);

    int width() const { return w_; }
    int height() const { return h_; }
    uint8_t *data() { return px_.data(); }
    const uint8_t *data() const { return px_.data(); }
    size_t size() const { return px_.size(); }

    void clear(uint8_t v);
    void fillRect(int x, int y, int w, int h, uint8_t v);
    void hline(int x, int y, int w, uint8_t v) { fillRect(x, y, w, 1, v); }
    void vline(int x, int y, int h, uint8_t v) { fillRect(x, y, 1, h, v); }

    // Draws UTF-8 text with its top-left at (x, y). Unsupported code points
    // are skipped (no tofu). Returns the advance width in pixels.
    int drawText(int x, int y, const std::string &s, int px, uint8_t v,
                 bool bold = false);

    // Width of the string at the given pixel size, without drawing.
    int measure(const std::string &s, int px, bool bold = false);

    // Loads TrueType fonts. Either path may be empty; if the regular font
    // cannot be loaded, text drawing becomes a no-op (rects still work).
    bool loadFonts(const std::string &regularPath, const std::string &boldPath);
    bool hasFont() const { return regInfo_ != nullptr; }

private:
    void blend(int x, int y, uint8_t alpha, uint8_t v);

    int w_;
    int h_;
    std::vector<uint8_t> px_;

    std::vector<unsigned char> regData_;
    std::vector<unsigned char> boldData_;
    void *regInfo_ = nullptr;
    void *boldInfo_ = nullptr;
};

#endif // FRAMEBUFFER_H
