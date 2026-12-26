#ifndef DISPLAY_FBINK_H
#define DISPLAY_FBINK_H

#include "display.h"
#include "framebuffer.h"

#include <fbink.h>
#include <string>

// Device back end: keeps an 8-bit surface and blits it to the panel with
// FBInk, then issues exactly one fbink_refresh_rect per flush().
class DisplayFBInk : public Display {
public:
    DisplayFBInk(int w, int h);
    ~DisplayFBInk() override;

    // Opens /dev/fb0, initialises FBInk, rotates to landscape and switches to
    // 8bpp grayscale. Returns false when the device is not usable.
    bool init(const std::string &rotation, const std::string &font,
              const std::string &fontBold);

    int fd() const { return fd_; }
    const FBInkState &state() const { return state_; }

    int width() const override { return fb_.width(); }
    int height() const override { return fb_.height(); }

    void fillRect(int x, int y, int w, int h, int gray) override;
    void text(int x, int y, const std::string &s, int px, int gray,
              bool bold = false) override;
    int measure(const std::string &s, int px, bool bold) override;
    void flush(int x, int y, int w, int h, bool flash) override;

private:
    int fd_ = -1;
    Framebuffer fb_;
    FBInkState state_;
    FBInkConfig cfg_;
};

#endif // DISPLAY_FBINK_H
