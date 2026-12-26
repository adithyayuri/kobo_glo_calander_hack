#include "display_host.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

DisplayHost::DisplayHost(int w, int h, const std::string &font,
                         const std::string &fontBold)
    : fb_(w, h) {
    if (!font.empty()) fb_.loadFonts(font, fontBold);
}

void DisplayHost::fillRect(int x, int y, int w, int h, int gray) {
    fb_.fillRect(x, y, w, h, static_cast<uint8_t>(gray));
}

void DisplayHost::text(int x, int y, const std::string &s, int px, int gray,
                       bool bold) {
    fb_.drawText(x, y, s, px, static_cast<uint8_t>(gray), bold);
}

int DisplayHost::measure(const std::string &s, int px, bool bold) {
    return fb_.measure(s, px, bold);
}

void DisplayHost::flush(int, int, int, int, bool) {
    // Nothing to do: the surface is already in memory.
}

bool DisplayHost::savePng(const std::string &path) {
    return stbi_write_png(path.c_str(), fb_.width(), fb_.height(), 1,
                          fb_.data(), fb_.width()) != 0;
}
