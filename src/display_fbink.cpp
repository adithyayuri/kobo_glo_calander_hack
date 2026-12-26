#include "display_fbink.h"

#include "log.h"

#include <cstdio>
#include <cstring>
#include <ctime>

// <linux/fb.h> rotation constants (not exported by fbink.h).
#ifndef FB_ROTATE_UR
#define FB_ROTATE_UR 0
#define FB_ROTATE_CW 1
#define FB_ROTATE_UD 2
#define FB_ROTATE_CCW 3
#endif

// mxcfb / linux fb grayscale value.
#ifndef GRAYSCALE_8BIT
#define GRAYSCALE_8BIT 1
#endif

namespace {

long long monoMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<long long>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

} // namespace

DisplayFBInk::DisplayFBInk(int w, int h) : fb_(w, h) {
    std::memset(&state_, 0, sizeof(state_));
    std::memset(&cfg_, 0, sizeof(cfg_));
}

DisplayFBInk::~DisplayFBInk() {
    if (fd_ >= 0) {
        fbink_close(fd_);
        fd_ = -1;
    }
}

bool DisplayFBInk::init(const std::string &rotation, const std::string &font,
                        const std::string &fontBold) {
    if (!font.empty()) fb_.loadFonts(font, fontBold);
    logMsg("display: fonts regular=%s bold=%s loaded=%d", font.c_str(),
           fontBold.c_str(), fb_.hasFont() ? 1 : 0);

    fd_ = fbink_open();
    if (fd_ < 0) {
        logMsg("display: fbink_open failed");
        std::fprintf(stderr, "kobocal: cannot open the framebuffer\n");
        return false;
    }

    std::memset(&cfg_, 0, sizeof(cfg_));
    cfg_.is_quiet = true;
    // Our surface is single-channel 8-bit gray. Without ignore_alpha, FBInk
    // expands every frame to gray+alpha and blends pixel by pixel, which is
    // both slow and (in MINIMAL builds without IMAGE) a silent no-op.
    cfg_.ignore_alpha = true;
    if (fbink_init(fd_, &cfg_) < 0) {
        logMsg("display: fbink_init failed");
        std::fprintf(stderr, "kobocal: fbink_init failed\n");
        fbink_close(fd_);
        fd_ = -1;
        return false;
    }

    fbink_get_state(&cfg_, &state_);
    logMsg("display: fbink init device='%s' codename='%s' platform='%s' "
           "bpp=%u rota=%u screen=%ux%u view=%ux%u pxfmt=%u",
           state_.device_name, state_.device_codename, state_.device_platform,
           state_.bpp, state_.current_rota, state_.screen_width,
           state_.screen_height, state_.view_width, state_.view_height,
           static_cast<unsigned>(state_.pixel_format));

    // Requested landscape orientation (canonical CW = one short edge up,
    // CCW = the other; the user can flip the setting if it is upside down).
    uint8_t rota = (rotation == "ccw") ? FB_ROTATE_CCW : FB_ROTATE_CW;
    int rc = fbink_set_fb_info(fd_, fbink_rota_canonical_to_native(rota), 8,
                               GRAYSCALE_8BIT, &cfg_);
    if (rc < 0) {
        logMsg("display: warning: set 8bpp landscape mode failed rc=%d", rc);
        std::fprintf(stderr,
                     "kobocal: warning: could not set 8bpp landscape mode (%d)\n",
                     rc);
    }

    fbink_get_state(&cfg_, &state_);
    logMsg("display: state after rotate bpp=%u rota=%u screen=%ux%u "
           "view=%ux%u origin=%u,%u stride=%u inverted=%d touch_flags=%d%d%d",
           state_.bpp, state_.current_rota, state_.screen_width,
           state_.screen_height, state_.view_width, state_.view_height,
           state_.view_hori_origin, state_.view_vert_origin,
           state_.scanline_stride, state_.inverted_grayscale ? 1 : 0,
           state_.touch_swap_axes ? 1 : 0, state_.touch_mirror_x ? 1 : 0,
           state_.touch_mirror_y ? 1 : 0);

    // If the requested orientation did not yield the 1024x758 view, try the
    // other landscape rotation once before giving up.
    auto dimsOk = [this]() {
        return state_.view_width == static_cast<uint32_t>(fb_.width()) &&
               state_.view_height == static_cast<uint32_t>(fb_.height());
    };
    if (!dimsOk()) {
        logMsg("display: view is %ux%u, expected %dx%d; trying other rotation",
               state_.view_width, state_.view_height, fb_.width(), fb_.height());
        rota = (rota == FB_ROTATE_CW) ? FB_ROTATE_CCW : FB_ROTATE_CW;
        fbink_set_fb_info(fd_, fbink_rota_canonical_to_native(rota), 8,
                          GRAYSCALE_8BIT, &cfg_);
        fbink_get_state(&cfg_, &state_);
        logMsg("display: state after retry bpp=%u rota=%u screen=%ux%u view=%ux%u",
               state_.bpp, state_.current_rota, state_.screen_width,
               state_.screen_height, state_.view_width, state_.view_height);
    }

    if (!dimsOk()) {
        logMsg("display: fatal: view is %ux%u, expected %dx%d",
               state_.view_width, state_.view_height, fb_.width(), fb_.height());
        std::fprintf(stderr,
                     "kobocal: fatal: view is %ux%u, expected %dx%d\n",
                     state_.view_width, state_.view_height, fb_.width(),
                     fb_.height());
        fbink_close(fd_);
        fd_ = -1;
        return false;
    }
    return true;
}

void DisplayFBInk::fillRect(int x, int y, int w, int h, int gray) {
    fb_.fillRect(x, y, w, h, static_cast<uint8_t>(gray));
}

void DisplayFBInk::text(int x, int y, const std::string &s, int px, int gray,
                        bool bold) {
    fb_.drawText(x, y, s, px, static_cast<uint8_t>(gray), bold);
}

int DisplayFBInk::measure(const std::string &s, int px, bool bold) {
    return fb_.measure(s, px, bold);
}

void DisplayFBInk::flush(int x, int y, int w, int h, bool flash) {
    if (fd_ < 0) return;
    long long t0 = monoMs();

    // Clamp the refresh rectangle to the surface.
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w;
    int y1 = y + h;
    if (x1 > fb_.width()) x1 = fb_.width();
    if (y1 > fb_.height()) y1 = fb_.height();
    if (x1 <= x0 || y1 <= y0) return;

    // Blit the whole surface (fast 8bpp memcpy path in FBInk), then refresh
    // the requested rectangle once.
    FBInkConfig blit = cfg_;
    blit.no_refresh = true;
    blit.ignore_alpha = true;
    blit.is_cleared = false;
    blit.is_flashing = false;
    blit.wfm_mode = WFM_AUTO;

    int brc = fbink_print_raw_data(fd_, fb_.data(), fb_.width(), fb_.height(),
                                   fb_.size(), 0, 0, &blit);

    FBInkConfig ref = cfg_;
    ref.no_refresh = false;
    ref.ignore_alpha = true;
    ref.wfm_mode = flash ? WFM_GC16 : WFM_AUTO;
    ref.is_flashing = flash;

    FBInkRect rect;
    rect.left = static_cast<unsigned short>(x0);
    rect.top = static_cast<unsigned short>(y0);
    rect.width = static_cast<unsigned short>(x1 - x0);
    rect.height = static_cast<unsigned short>(y1 - y0);
    int rrc = fbink_refresh_rect(fd_, &rect, &ref);

    long long ms = monoMs() - t0;
    if (brc < 0 || rrc < 0) {
        logMsg("display: flush %d,%d %dx%d flash=%d blit_rc=%d refresh_rc=%d "
               "took=%lldms",
               x0, y0, x1 - x0, y1 - y0, flash ? 1 : 0, brc, rrc, ms);
    } else {
        logMsg("display: flush %d,%d %dx%d flash=%d took=%lldms", x0, y0,
               x1 - x0, y1 - y0, flash ? 1 : 0, ms);
    }
}
