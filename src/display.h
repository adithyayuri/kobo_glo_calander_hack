#ifndef DISPLAY_H
#define DISPLAY_H

#include <string>

// The only drawing interface UI code may use (spec section 10).
// Two back ends: FBInk (device) and host (PNG).
struct Display {
    virtual ~Display() {}

    virtual int width() const = 0;
    virtual int height() const = 0;

    // gray: 0 = black, 255 = white.
    virtual void fillRect(int x, int y, int w, int h, int gray) = 0;
    virtual void text(int x, int y, const std::string &s, int px, int gray,
                      bool bold = false) = 0;
    virtual int measure(const std::string &s, int px, bool bold = false) = 0;

    // Push a region to the panel. `flash` asks for a full GC16 refresh.
    virtual void flush(int x, int y, int w, int h, bool flash = false) = 0;

    void flushAll(bool flash = false) { flush(0, 0, width(), height(), flash); }

    static constexpr int BLACK = 0;
    static constexpr int WHITE = 255;
    static constexpr int GRAY = 0x88;
    static constexpr int LIGHT = 0xDD;
};

#endif // DISPLAY_H
