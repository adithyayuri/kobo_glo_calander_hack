#include <fbink.h>

#include "input.h"

#include "log.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#ifndef KEY_LIGHT
#define KEY_LIGHT 0xed
#endif
// Kobo's frontlight button reports 90 on the key device (spec section 1).
static const int kKoboLightKey = 90;

namespace {

int64_t monotonicMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

bool hasAbs(int fd, int code) {
    unsigned long bits[(ABS_MAX / (8 * sizeof(long))) + 1];
    std::memset(bits, 0, sizeof(bits));
    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(bits)), bits) < 0) return false;
    return (bits[code / (8 * sizeof(long))] >> (code % (8 * sizeof(long)))) & 1UL;
}

bool hasKey(int fd, int code) {
    unsigned long bits[(KEY_MAX / (8 * sizeof(long))) + 1];
    std::memset(bits, 0, sizeof(bits));
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0) return false;
    return (bits[code / (8 * sizeof(long))] >> (code % (8 * sizeof(long)))) & 1UL;
}

bool isTouchDevice(int fd) {
    if (!hasAbs(fd, ABS_X) || !hasAbs(fd, ABS_Y)) return false;
    return hasKey(fd, BTN_TOUCH) || hasAbs(fd, ABS_MT_POSITION_X) ||
           hasAbs(fd, ABS_PRESSURE);
}

bool isKeyDevice(int fd) {
    return hasKey(fd, KEY_POWER) || hasKey(fd, KEY_LIGHT) ||
           hasKey(fd, kKoboLightKey);
}

} // namespace

Input::~Input() { close(); }

int Input::openTouch() {
    for (int i = 0; i < 16; ++i) {
        char path[32];
        std::snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = ::open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (isTouchDevice(fd)) {
            ioctl(fd, EVIOCGRAB, 1);
            logMsg("input: touch device %s", path);
            return fd;
        }
        ::close(fd);
    }
    logMsg("input: no touch device found");
    return -1;
}

int Input::openKeys() {
    for (int i = 0; i < 16; ++i) {
        char path[32];
        std::snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = ::open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (isKeyDevice(fd)) {
            ioctl(fd, EVIOCGRAB, 1);
            logMsg("input: key device %s (power=%d light=%d key90=%d)", path,
                   hasKey(fd, KEY_POWER) ? 1 : 0, hasKey(fd, KEY_LIGHT) ? 1 : 0,
                   hasKey(fd, kKoboLightKey) ? 1 : 0);
            return fd;
        }
        ::close(fd);
    }
    logMsg("input: no key device found");
    return -1;
}

bool Input::open(const FBInkState &state) {
    screenW_ = static_cast<int>(state.screen_width);
    screenH_ = static_cast<int>(state.screen_height);
    swapAxes_ = state.touch_swap_axes;
    mirrorX_ = state.touch_mirror_x;
    mirrorY_ = state.touch_mirror_y;
    rota_ = fbink_rota_native_to_canonical(state.current_rota);
    logMsg("input: screen=%dx%d rota=%u swap=%d mirrorX=%d mirrorY=%d",
           screenW_, screenH_, static_cast<unsigned>(rota_), swapAxes_ ? 1 : 0,
           mirrorX_ ? 1 : 0, mirrorY_ ? 1 : 0);
    touchFd_ = openTouch();
    keyFd_ = openKeys();
    if (touchFd_ < 0 && keyFd_ < 0) {
        logMsg("input: no input devices found");
        std::fprintf(stderr, "kobocal: no input devices found\n");
        return false;
    }
    return true;
}

void Input::close() {
    if (touchFd_ >= 0) {
        ioctl(touchFd_, EVIOCGRAB, 0);
        ::close(touchFd_);
        touchFd_ = -1;
    }
    if (keyFd_ >= 0) {
        ioctl(keyFd_, EVIOCGRAB, 0);
        ::close(keyFd_);
        keyFd_ = -1;
    }
}

void Input::map(int rawX, int rawY, int &x, int &y) const {
    bool swap = swapAxes_;
    bool mx = mirrorX_;
    bool my = mirrorY_;

    switch (rota_) {
    case 1: // FB_ROTATE_CW
        swap = !swap;
        my = !my;
        break;
    case 2: // FB_ROTATE_UD
        mx = !mx;
        my = !my;
        break;
    case 3: // FB_ROTATE_CCW
        swap = !swap;
        mx = !mx;
        break;
    default:
        break;
    }

    x = swap ? rawY : rawX;
    y = swap ? rawX : rawY;
    if (mx) x = screenW_ - 1 - x;
    if (my) y = screenH_ - 1 - y;
}

InputEvent Input::poll(int timeout_ms) {
    InputEvent ev;

    struct pollfd fds[2];
    int n = 0;
    if (touchFd_ >= 0) {
        fds[n].fd = touchFd_;
        fds[n].events = POLLIN;
        fds[n].revents = 0;
        ++n;
    }
    if (keyFd_ >= 0) {
        fds[n].fd = keyFd_;
        fds[n].events = POLLIN;
        fds[n].revents = 0;
        ++n;
    }
    if (n == 0) {
        struct timespec ts;
        ts.tv_sec = timeout_ms / 1000;
        ts.tv_nsec = (timeout_ms % 1000) * 1000000L;
        nanosleep(&ts, nullptr);
        return ev;
    }

    int rc = ::poll(fds, n, timeout_ms);
    if (rc <= 0) return ev;

    for (int i = 0; i < n; ++i) {
        if (!(fds[i].revents & POLLIN)) continue;

        struct input_event ie;
        while (read(fds[i].fd, &ie, sizeof(ie)) == sizeof(ie)) {
            if (fds[i].fd == touchFd_) {
                if (ie.type == EV_ABS) {
                    switch (ie.code) {
                    case ABS_X:
                    case ABS_MT_POSITION_X:
                        rawX_ = ie.value;
                        break;
                    case ABS_Y:
                    case ABS_MT_POSITION_Y:
                        rawY_ = ie.value;
                        break;
                    case ABS_PRESSURE:
                    case ABS_MT_PRESSURE:
                        contact_ = ie.value > 0;
                        break;
                    case ABS_MT_TRACKING_ID:
                        contact_ = ie.value >= 0;
                        break;
                    default:
                        break;
                    }
                } else if (ie.type == EV_KEY && ie.code == BTN_TOUCH) {
                    contact_ = ie.value != 0;
                } else if (ie.type == EV_SYN && ie.code == SYN_REPORT) {
                    if (contact_ && !wasContact_) {
                        downX_ = rawX_;
                        downY_ = rawY_;
                    } else if (!contact_ && wasContact_) {
                        int64_t now = monotonicMs();
                        int dx = rawX_ - downX_;
                        int dy = rawY_ - downY_;
                        if (dx * dx + dy * dy <= 40 * 40 &&
                            now - lastTapMs_ >= 250) {
                            lastTapMs_ = now;
                            int x = 0, y = 0;
                            map(rawX_, rawY_, x, y);
                            ev.kind = IE_TAP;
                            ev.x = x;
                            ev.y = y;
                            ev.rawX = rawX_;
                            ev.rawY = rawY_;
                            wasContact_ = contact_;
                            return ev;
                        }
                    }
                    wasContact_ = contact_;
                }
            } else if (fds[i].fd == keyFd_) {
                if (ie.type == EV_KEY && ie.value == 1) {
                    ev.kind = IE_KEY;
                    ev.key = ie.code;
                    return ev;
                }
            }
        }
    }
    return ev;
}
