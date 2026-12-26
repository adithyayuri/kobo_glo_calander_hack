#ifndef INPUT_H
#define INPUT_H

#include <cstdint>

#ifndef __FBINK_H
struct FBInkState;
#endif

enum InputKind { IE_NONE = 0, IE_TAP, IE_KEY, IE_QUIT };

struct InputEvent {
    InputKind kind = IE_NONE;
    int x = 0;
    int y = 0;
    int rawX = 0;
    int rawY = 0;
    int key = 0; // Linux KEY_* code for IE_KEY
};

// evdev reader for the touch panel and the key buttons. Grabs the devices
// (EVIOCGRAB) and translates raw coordinates with the FBInkState quirks
// exactly as utils/finger_trace.c does.
class Input {
public:
    ~Input();

    // Opens and grabs the devices. Returns false when no input device was
    // found (the UI still runs, it just cannot be driven).
    bool open(const FBInkState &state);
    void close();

    // Waits up to timeout_ms for one event. Returns IE_NONE on timeout.
    InputEvent poll(int timeout_ms);

private:
    void map(int rawX, int rawY, int &x, int &y) const;
    int openTouch();
    int openKeys();

    int touchFd_ = -1;
    int keyFd_ = -1;
    int screenW_ = 1024;
    int screenH_ = 758;
    bool swapAxes_ = false;
    bool mirrorX_ = false;
    bool mirrorY_ = false;
    int rota_ = 0; // canonical rotation (0..3)

    bool contact_ = false;
    bool wasContact_ = false;
    int rawX_ = 0;
    int rawY_ = 0;
    int downX_ = 0;
    int downY_ = 0;
    int64_t lastTapMs_ = 0;
};

#endif // INPUT_H
