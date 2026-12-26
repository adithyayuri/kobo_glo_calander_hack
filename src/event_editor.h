#pragma once
// New-event screens: title keyboard -> details -> saving. Touch only, no typing
// of dates or times. Dates and times are LOCAL until the moment of saving.
#include "app_state.h"
#include "display.h"
#include "keyboard.h"

#include <cstdint>
#include <string>
#include <vector>

class EventEditor {
public:
    enum class Stage { Closed, Title, Details, Saving, Failed };
    enum class Redraw { None, Field, All };

    explicit EventEditor(AppState &state) : state_(state) {}

    bool active() const { return stage_ != Stage::Closed; }
    Stage stage() const { return stage_; }
    void open(int64_t day);
    void close() { stage_ = Stage::Closed; }
    Redraw tap(int x, int y);
    Redraw tick(); // picks up the upload result and late calendar lists
    void draw(Display &d) const;

    // Exposed for tests
    Event buildEvent() const;
    struct Button { Rect r; int id; std::string label; bool dark; };
    std::vector<Button> buttons() const;
    Keyboard keyboard;

private:
    std::vector<CalendarInfo> writable() const;
    int calendarIndex(const std::vector<CalendarInfo> &c) const;
    void save();

    AppState &state_;
    Stage stage_ = Stage::Closed;
    bool fromDetails_ = false;
    std::string title_, titleBefore_, uid_, error_, calendarUrl_;
    int64_t day_ = 0;
    int minute_ = 9 * 60;
    int length_ = 3; // index into the length table
    int alert_ = 0;  // index into the alert table
    size_t calendarCount_ = 0;
};
