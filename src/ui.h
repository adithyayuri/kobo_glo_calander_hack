#ifndef UI_H
#define UI_H

#include "app_state.h"
#include "display.h"
#include "event_editor.h"
#include "input.h"
#include "layout.h"
#include "model.h"
#include "wifi_panel.h"

#include <cstdint>
#include <string>

class UI {
public:
    UI(Display &display, AppState &state);
    ~UI();

    // Renders one frame into the display surface (does not flush).
    void render();
    // Renders and pushes the whole screen to the panel.
    void renderAndFlush(bool flash);

    // Device main loop: blocks on input until Exit is confirmed.
    void run(Input &input);

    void handleTap(int x, int y);
    void handleKey(int key);

    // Host renderer: open the expanded view for a given local day.
    void expandDay(int64_t days) { expandedDay_ = days; }

private:
    void drawStandard();
    void drawExpanded();
    void drawDayCell(const DayCell &cell, const Rect &r);
    void drawBottom(const DataSnapshot &snap);
    void drawButtons(const DataSnapshot &snap);
    void drawDateCell(const DataSnapshot &snap);
    void drawWeatherCell(const DataSnapshot &snap);
    void drawProblems();

    void buildModel();
    void redraw(bool flash);
    void checkTimers();
    std::string statusLine(const DataSnapshot &snap) const;

    Display &display_;
    AppState &state_;
    DataSnapshot snap_; // kept alive: model_ cells point into snap_.weather
    ViewModel model_;

    int weekOffset_ = 0;
    int64_t expandedDay_ = -1;
    time_t exitArmedAt_ = 0;
    time_t lastInteraction_ = 0;
    int64_t lastTodayDays_ = -1;
    int lastMinute_ = -1;
    bool showProblems_ = false;
    bool quit_ = false;
    int lightLevel_ = -1;
    int lightPresses_ = 0;
    time_t lastLightKey_ = 0;

    // Full-screen modes. While one is active it gets every tap.
    bool modal() const { return editor_.active() || wifi_.active(); }
    void applyEditor(EventEditor::Redraw r);
    void applyWifi(WifiPanel::Redraw r);
    void flushField();

    EventEditor editor_;
    WifiPanel wifi_;
};

#endif // UI_H
