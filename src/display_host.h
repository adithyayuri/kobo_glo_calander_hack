#ifndef DISPLAY_HOST_H
#define DISPLAY_HOST_H

#include "display.h"
#include "framebuffer.h"

#include <string>

// Host back end: draws into memory and can save the surface as a PNG.
// Used by --render and by the tests, so no device is required.
class DisplayHost : public Display {
public:
    DisplayHost(int w, int h, const std::string &font,
                const std::string &fontBold);

    int width() const override { return fb_.width(); }
    int height() const override { return fb_.height(); }

    void fillRect(int x, int y, int w, int h, int gray) override;
    void text(int x, int y, const std::string &s, int px, int gray,
              bool bold = false) override;
    int measure(const std::string &s, int px, bool bold) override;
    void flush(int x, int y, int w, int h, bool flash) override;

    bool savePng(const std::string &path);

private:
    Framebuffer fb_;
};

#endif // DISPLAY_HOST_H
