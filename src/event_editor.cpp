#include "event_editor.h"

#include "layout.h"
#include "timeutil.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace {
const int kLength[] = {15, 30, 45, 60, 90, 120, 180, 240, 480, 0}; // 0 = all day
const char *kLengthText[] = {"15 min", "30 min", "45 min", "1 hour", "1.5 hours",
                             "2 hours", "3 hours", "4 hours", "8 hours", "All day"};
const int kLengths = 10;
const int kAlert[] = {-1, 15, 30, 60, 1440, 2880};
const char *kAlertText[] = {"None", "15 min before", "30 min before",
                            "1 hour before", "1 day before", "2 days before"};
const int kAlerts = 6;

enum Id { kTitle = 1, kWeekBack, kDayBack, kDayFwd, kWeekFwd, kHourBack, kMinBack,
          kMinFwd, kHourFwd, kShorter, kLonger, kCalPrev, kCalNext, kAlertPrev,
          kAlertNext, kCancel, kSave, kRetry, kBack };

const int kRowY[] = {76, 172, 268, 364, 460, 556}; // title,date,start,length,calendar,alert
const int kRowH = 80;

std::string dateText(int64_t days) {
    int y; unsigned m, d;
    civilFromDays(days, y, m, d);
    return weekdayShort(weekdayFromDays(days)) + ", " + monthShort(m) + " " +
           std::to_string(d) + " " + std::to_string(y);
}

void centred(Display &d, const Rect &r, std::string s, int px, int gray) {
    while (s.size() > 1 && d.measure(s, px, false) > r.w - 16) s.pop_back();
    d.text(r.x + (r.w - d.measure(s, px, false)) / 2, r.y + (r.h - px) / 2, s, px, gray);
}
} // namespace

void EventEditor::open(int64_t day) {
    stage_ = Stage::Title;
    fromDetails_ = false;
    title_.clear();
    error_.clear();
    day_ = day;
    struct tm now;
    localNow(now);
    minute_ = (now.tm_hour < 23 ? now.tm_hour + 1 : 23) * 60;
    length_ = 3;
    alert_ = 0;
    // one UID per new event, so "Retry" cannot create a duplicate
    char uid[64];
    std::snprintf(uid, sizeof(uid), "kobocal-%lld-%d",
                  static_cast<long long>(time(nullptr)), std::rand());
    uid_ = uid;
    keyboard = Keyboard();
    keyboard.title = "New event: title";
    calendarCount_ = writable().size();
}

std::vector<CalendarInfo> EventEditor::writable() const {
    std::vector<CalendarInfo> out;
    for (const auto &c : state_.snapshot().calendars)
        if (c.writable) out.push_back(c);
    return out;
}

int EventEditor::calendarIndex(const std::vector<CalendarInfo> &c) const {
    for (size_t i = 0; i < c.size(); ++i)
        if (c[i].url == calendarUrl_) return static_cast<int>(i);
    return 0;
}

std::vector<EventEditor::Button> EventEditor::buttons() const {
    std::vector<Button> b;
    auto add = [&](int x, int row, int w, int id, const std::string &label) {
        b.push_back({{x, kRowY[row], w, kRowH}, id, label, false});
    };
    if (stage_ == Stage::Details) {
        const bool allDay = kLength[length_] == 0;
        add(180, 0, 824, kTitle, title_);
        add(180, 1, 100, kWeekBack, "-7d");
        add(290, 1, 100, kDayBack, "-1d");
        add(794, 1, 100, kDayFwd, "+1d");
        add(904, 1, 100, kWeekFwd, "+7d");
        if (!allDay) {
            add(180, 2, 100, kHourBack, "-1h");
            add(290, 2, 100, kMinBack, "-15");
            add(794, 2, 100, kMinFwd, "+15");
            add(904, 2, 100, kHourFwd, "+1h");
        }
        add(180, 3, 210, kShorter, "<");
        add(794, 3, 210, kLonger, ">");
        add(180, 4, 210, kCalPrev, "<");
        add(794, 4, 210, kCalNext, ">");
        add(180, 5, 210, kAlertPrev, "<");
        add(794, 5, 210, kAlertNext, ">");
        b.push_back({{20, 660, 480, 80}, kCancel, "Cancel", false});
        b.push_back({{524, 660, 480, 80}, kSave, "Save", !writable().empty()});
    } else if (stage_ == Stage::Failed) {
        b.push_back({{20, 660, 320, 80}, kCancel, "Discard", false});
        b.push_back({{352, 660, 320, 80}, kBack, "Edit", false});
        b.push_back({{684, 660, 320, 80}, kRetry, "Try again", true});
    } else if (stage_ == Stage::Saving) {
        b.push_back({{20, 660, 984, 80}, kCancel, "Back to calendar", false});
    }
    return b;
}

void EventEditor::draw(Display &d) const {
    if (stage_ == Stage::Title) {
        keyboard.draw(d);
        return;
    }
    d.fillRect(0, 0, layout::W, layout::H, Display::WHITE);
    if (stage_ == Stage::Details) {
        d.text(20, 20, "New event", 34, Display::BLACK, true);
        const char *names[] = {"Title", "Date", "Start", "Length", "Calendar", "Alert"};
        for (int i = 0; i < 6; ++i)
            d.text(20, kRowY[i] + 26, names[i], 28, Display::BLACK, true);
        const Rect mid{400, 0, 384, kRowH};
        auto value = [&](int row, const std::string &s) {
            centred(d, {mid.x, kRowY[row], mid.w, mid.h}, s, 34, Display::BLACK);
        };
        value(1, dateText(day_));
        if (kLength[length_] == 0) {
            value(2, "-");
        } else {
            char t[32];
            const int h = minute_ / 60, m = minute_ % 60;
            if (state_.config.display.time_format == "12h")
                std::snprintf(t, sizeof(t), "%d:%02d %s", h % 12 ? h % 12 : 12, m,
                              h < 12 ? "AM" : "PM");
            else
                std::snprintf(t, sizeof(t), "%02d:%02d", h, m);
            value(2, t);
        }
        value(3, kLengthText[length_]);
        const auto cals = writable();
        value(4, cals.empty() ? "Loading calendars..."
                              : cals[calendarIndex(cals)].displayName);
        value(5, kAlertText[alert_]);
    } else if (stage_ == Stage::Saving) {
        centred(d, {0, 280, layout::W, 80}, "Saving \"" + title_ + "\"...", 36,
                Display::BLACK);
    } else if (stage_ == Stage::Failed) {
        centred(d, {0, 220, layout::W, 80}, "The event was not saved", 36, Display::BLACK);
        centred(d, {0, 310, layout::W, 60}, error_, 28, Display::BLACK);
    }
    for (const auto &b : buttons()) {
        d.fillRect(b.r.x, b.r.y, b.r.w, b.r.h, b.dark ? Display::BLACK : Display::WHITE);
        Keyboard::frame(d, b.r);
        centred(d, b.r, b.label, 30, b.dark ? Display::WHITE : Display::BLACK);
    }
}

Event EventEditor::buildEvent() const {
    Event e;
    e.uid = uid_;
    e.summary = title_;
    e.allDay = kLength[length_] == 0;
    if (e.allDay) {
        // date-only values are formatted from UTC midnight
        e.start = e.end = static_cast<time_t>(day_) * 86400;
    } else {
        int y; unsigned mo, d;
        civilFromDays(day_, y, mo, d);
        struct tm tm;
        std::memset(&tm, 0, sizeof(tm));
        tm.tm_year = y - 1900;
        tm.tm_mon = static_cast<int>(mo) - 1;
        tm.tm_mday = static_cast<int>(d);
        tm.tm_hour = minute_ / 60;
        tm.tm_min = minute_ % 60;
        tm.tm_isdst = -1;
        e.start = mktime(&tm);
        e.end = e.start + kLength[length_] * 60;
    }
    e.alert1 = kAlert[alert_];
    return e;
}

void EventEditor::save() {
    const auto cals = writable();
    if (cals.empty()) return;
    calendarUrl_ = cals[calendarIndex(cals)].url;
    state_.queueEvent(buildEvent(), calendarUrl_);
    stage_ = Stage::Saving;
}

EventEditor::Redraw EventEditor::tap(int x, int y) {
    if (stage_ == Stage::Title) {
        switch (keyboard.tap(x, y)) {
        case Keyboard::Result::Field: return Redraw::Field;
        case Keyboard::Result::All: return Redraw::All;
        case Keyboard::Result::Submit:
            title_ = keyboard.text;
            stage_ = Stage::Details;
            return Redraw::All;
        case Keyboard::Result::Cancel:
            if (fromDetails_) {
                keyboard.text = titleBefore_;
                stage_ = Stage::Details;
            } else {
                close();
            }
            return Redraw::All;
        case Keyboard::Result::None: return Redraw::None;
        }
    }
    for (const auto &b : buttons()) {
        if (!b.r.contains(x, y)) continue;
        const auto cals = writable();
        const int n = static_cast<int>(cals.size());
        switch (b.id) {
        case kTitle:
            titleBefore_ = title_;
            fromDetails_ = true;
            stage_ = Stage::Title;
            break;
        case kWeekBack: day_ -= 7; break;
        case kDayBack:  day_ -= 1; break;
        case kDayFwd:   day_ += 1; break;
        case kWeekFwd:  day_ += 7; break;
        case kHourBack: minute_ = (minute_ + 1440 - 60) % 1440; break;
        case kMinBack:  minute_ = (minute_ + 1440 - 15) % 1440; break;
        case kMinFwd:   minute_ = (minute_ + 15) % 1440; break;
        case kHourFwd:  minute_ = (minute_ + 60) % 1440; break;
        case kShorter:  length_ = (length_ + kLengths - 1) % kLengths; break;
        case kLonger:   length_ = (length_ + 1) % kLengths; break;
        case kCalPrev:
        case kCalNext:
            if (n == 0) return Redraw::None;
            calendarUrl_ = cals[(calendarIndex(cals) + (b.id == kCalNext ? 1 : n - 1)) % n].url;
            break;
        case kAlertPrev: alert_ = (alert_ + kAlerts - 1) % kAlerts; break;
        case kAlertNext: alert_ = (alert_ + 1) % kAlerts; break;
        case kCancel: close(); break;
        case kSave:
        case kRetry:
            if (n == 0) return Redraw::None;
            save();
            break;
        case kBack: stage_ = Stage::Details; break;
        }
        return Redraw::All;
    }
    return Redraw::None;
}

EventEditor::Redraw EventEditor::tick() {
    if (stage_ == Stage::Saving) {
        std::string err;
        const auto s = state_.saveState(err);
        if (s == AppState::SaveState::Ok) {
            close();
            return Redraw::All;
        }
        if (s == AppState::SaveState::Failed) {
            error_ = err;
            stage_ = Stage::Failed;
            return Redraw::All;
        }
    } else if (stage_ == Stage::Details && writable().size() != calendarCount_) {
        calendarCount_ = writable().size();
        return Redraw::All;
    }
    return Redraw::None;
}
