#ifndef LAYOUT_H
#define LAYOUT_H

// All screen geometry lives here (spec section 5).
// Origin top-left, 1024x758 landscape.

struct Rect {
    int x, y, w, h;

    bool contains(int px, int py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
    bool empty() const { return w <= 0 || h <= 0; }
    int right() const { return x + w; }
    int bottom() const { return y + h; }
};

namespace layout {

constexpr int W = 1024;
constexpr int H = 758;

// 7 columns: 146,146,146,146,146,147,147
constexpr int COLS = 7;
constexpr int COL_X[8] = {0, 146, 292, 438, 584, 730, 877, 1024};

// Two grid rows, 280 px each. The grid area ends at y=560.
constexpr int ROWS = 2;
constexpr int ROW_Y[2] = {0, 280};
constexpr int ROW_H = 280;
constexpr int GRID_BOTTOM = 560;

// Bottom cells: widths 341,342,341; height 198.
constexpr int BOTTOM_Y = 560;
constexpr int BOTTOM_H = 198;
constexpr int BOTTOM_X[4] = {0, 341, 683, 1024};

// Buttons: 2x2, widths 170/171, heights 99.
constexpr int BTN_X[3] = {683, 853, 1024};
constexpr int BTN_Y[3] = {560, 659, 758};

enum Button { BTN_NONE = -1, BTN_PREV = 0, BTN_NEXT = 1, BTN_TODAY = 2, BTN_EXIT = 3 };

inline Rect cellRect(int week_row, int col) {
    return Rect{COL_X[col], ROW_Y[week_row],
                COL_X[col + 1] - COL_X[col], ROW_H};
}

inline Rect gridRect() { return Rect{0, 0, W, GRID_BOTTOM}; }

inline Rect dateCellRect() {
    return Rect{0, BOTTOM_Y, BOTTOM_X[1] - BOTTOM_X[0], BOTTOM_H};
}
inline Rect weatherCellRect() {
    return Rect{BOTTOM_X[1], BOTTOM_Y, BOTTOM_X[2] - BOTTOM_X[1], BOTTOM_H};
}
inline Rect buttonsCellRect() {
    return Rect{BOTTOM_X[2], BOTTOM_Y, BOTTOM_X[3] - BOTTOM_X[2], BOTTOM_H};
}

inline Rect buttonRect(Button b) {
    if (b == BTN_NONE) return Rect{0, 0, 0, 0};
    int c = b % 2;
    int r = b / 2;
    return Rect{BTN_X[c], BTN_Y[r], BTN_X[c + 1] - BTN_X[c],
                BTN_Y[r + 1] - BTN_Y[r]};
}

inline Button hitButton(int x, int y) {
    for (int b = 0; b < 4; ++b) {
        if (buttonRect((Button)b).contains(x, y)) return (Button)b;
    }
    return BTN_NONE;
}

} // namespace layout

#endif // LAYOUT_H
