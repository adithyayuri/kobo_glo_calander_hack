#include "ui.h"

#include "device.h"
#include "layout.h"
#include "log.h"
#include "timeutil.h"
#include "weather.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <csignal>
#include <cstdio>
#include <ctime>
#include <unistd.h>

extern volatile sig_atomic_t g_quitFlag;

using namespace layout;

namespace {

// Cut a string to fit maxW pixels, appending a single ellipsis.
std::string fit(Display &d, const std::string &s, int maxW, int px,
                bool bold = false) {
    if (maxW <= 0 || s.empty()) return std::string();
    if (d.measure(s, px, bold) <= maxW) return s;

    const std::string ell = "\xE2\x80\xA6"; // U+2026
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t len = 1;
        if (c >= 0xF0)
            len = 4;
        else if (c >= 0xE0)
            len = 3;
        else if (c >= 0xC0)
            len = 2;
        if (i + len > s.size()) break;
        std::string next = out + s.substr(i, len);
        if (d.measure(next + ell, px, bold) > maxW) break;
        out = next;
        i += len;
    }
    return out + ell;
}

std::string fmtTemp(double v) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", static_cast<int>(std::lround(v)));
    return buf;
}

std::string compass(double deg) {
    static const char *dirs[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    int idx = static_cast<int>(std::lround(deg / 45.0)) & 7;
    return dirs[(idx + 8) % 8];
}

} // namespace

UI::UI(Display &display, AppState &state)
    : display_(display), state_(state), editor_(state), wifi_(state) {}

UI::~UI() {}

void UI::buildModel() {
    snap_ = state_.snapshot();
    buildViewModel(state_.config, snap_.events, snap_.weather, weekOffset_,
                   model_);
}

void UI::render() {
    if (wifi_.active()) {
        wifi_.draw(display_);
        return;
    }
    if (editor_.active()) {
        editor_.draw(display_);
        return;
    }
    buildModel();
    if (expandedDay_ >= 0)
        drawExpanded();
    else
        drawStandard();
    if (showProblems_) drawProblems();
}

// Typing only changes the text box, so refresh just that (fast on e-ink).
void UI::flushField() {
    render();
    const Rect r = Keyboard::fieldRect();
    display_.flush(r.x, r.y, r.w, r.h, false);
}

void UI::applyEditor(EventEditor::Redraw r) {
    if (r == EventEditor::Redraw::Field) flushField();
    else if (r == EventEditor::Redraw::All) redraw(!editor_.active());
}

void UI::applyWifi(WifiPanel::Redraw r) {
    if (r == WifiPanel::Redraw::Field) flushField();
    else if (r == WifiPanel::Redraw::All) redraw(!wifi_.active());
}

void UI::redraw(bool flash) {
    render();
    display_.flushAll(flash);
}

void UI::renderAndFlush(bool flash) { redraw(flash); }

// ---------------------------------------------------------------------------
// Standard two-week view

void UI::drawStandard() {
    display_.fillRect(0, 0, W, H, Display::WHITE);

    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < COLS; ++col) {
            int idx = row * COLS + col;
            if (idx >= static_cast<int>(model_.cells.size())) continue;
            drawDayCell(model_.cells[idx], cellRect(row, col));
        }
    }

    // Internal borders (2 px), plus the line at y=560.
    for (int c = 1; c < COLS; ++c) {
        display_.fillRect(COL_X[c], 0, 2, GRID_BOTTOM, Display::BLACK);
    }
    display_.fillRect(0, ROW_Y[1], W, 2, Display::BLACK);
    display_.fillRect(0, GRID_BOTTOM, W, 2, Display::BLACK);

    drawBottom(snap_);
}

void UI::drawDayCell(const DayCell &cell, const Rect &r) {
    bool use12h = state_.config.display.time_format == "12h";
    int color = cell.past ? Display::GRAY : Display::BLACK;

    // Date header.
    std::string date;
    bool firstCell =
        !model_.cells.empty() && cell.days == model_.cells.front().days;
    if (firstCell || cell.dayOfMonth == 1) {
        date = monthShort(cell.month) + " " + std::to_string(cell.dayOfMonth);
    } else {
        date = weekdayShort(cell.weekday) + " " +
               std::to_string(cell.dayOfMonth);
    }

    if (cell.today) {
        display_.fillRect(r.x, r.y, r.w, 42, Display::BLACK);
        display_.text(r.x + 6, r.y + 6, fit(display_, date, r.w - 12, 28, true),
                      28, Display::WHITE, true);
    } else {
        display_.text(r.x + 6, r.y + 8, fit(display_, date, r.w - 12, 28, true),
                      28, color, true);
    }

    // Min / max.
    std::string mm = "--";
    if (cell.forecast && cell.forecast->hasTmin && cell.forecast->hasTmax) {
        mm = fmtTemp(cell.forecast->tmin) + " / " + fmtTemp(cell.forecast->tmax);
    }
    display_.text(r.x + 6, r.y + 44, fit(display_, mm, r.w - 12, 28), 28,
                  color);

    // Precipitation label.
    std::string precip = "--";
    if (cell.forecast && cell.forecast->hasCode) {
        const char *label = WeatherClient::precipLabel(
            cell.forecast->code,
            cell.forecast->hasSnow ? cell.forecast->snowSum : 0.0);
        if (label) {
            precip = label;
            if (cell.forecast->hasPrecipProb) {
                precip += " " + std::to_string(static_cast<int>(
                                    std::lround(cell.forecast->precipProb))) +
                          "%";
            }
        }
    }
    display_.text(r.x + 6, r.y + 80, fit(display_, precip, r.w - 12, 22), 22,
                  color);

    display_.fillRect(r.x + 6, r.y + 108, r.w - 12, 1, Display::BLACK);

    if (state_.config.display.events_in_cell) {
        std::vector<std::string> lines = eventLines(cell, use12h, 4);
        int y = r.y + 114;
        for (const auto &line : lines) {
            display_.text(r.x + 6, y, fit(display_, line, r.w - 12, 20), 20,
                          color);
            y += 32;
            if (y > r.y + r.h - 20) break;
        }
    }
}

// ---------------------------------------------------------------------------
// Expanded day view

void UI::drawExpanded() {
    display_.fillRect(0, 0, W, H, Display::WHITE);

    const DayCell *cell = nullptr;
    for (const auto &c : model_.cells) {
        if (c.days == expandedDay_) {
            cell = &c;
            break;
        }
    }
    if (!cell) {
        drawStandard();
        return;
    }

    bool use12h = state_.config.display.time_format == "12h";

    // Title.
    std::string title = weekdayLong(cell->weekday) + ", " +
                        monthName(cell->month) + " " +
                        std::to_string(cell->dayOfMonth);
    display_.text(12, 12, fit(display_, title, 600, 28, true), 28,
                  Display::BLACK, true);

    // Close box (64x64, top right of the grid area).
    Rect close{W - 72, 8, 64, 64};
    display_.fillRect(close.x, close.y, close.w, close.h, Display::WHITE);
    display_.fillRect(close.x, close.y, close.w, 2, Display::BLACK);
    display_.fillRect(close.x, close.y + close.h - 2, close.w, 2,
                      Display::BLACK);
    display_.fillRect(close.x, close.y, 2, close.h, Display::BLACK);
    display_.fillRect(close.x + close.w - 2, close.y, 2, close.h,
                      Display::BLACK);
    display_.text(close.x + 22, close.y + 14, "X", 32, Display::BLACK, true);

    // Add event button (plus button, left of close button).
    Rect addBtn{W - 140, 8, 64, 64};
    display_.fillRect(addBtn.x, addBtn.y, addBtn.w, addBtn.h, Display::WHITE);
    display_.fillRect(addBtn.x, addBtn.y, addBtn.w, 2, Display::BLACK);
    display_.fillRect(addBtn.x, addBtn.y + addBtn.h - 2, addBtn.w, 2,
                      Display::BLACK);
    display_.fillRect(addBtn.x, addBtn.y, 2, addBtn.h, Display::BLACK);
    display_.fillRect(addBtn.x + addBtn.w - 2, addBtn.y, 2, addBtn.h,
                      Display::BLACK);
    display_.text(addBtn.x + 20, addBtn.y + 14, "+", 36, Display::BLACK, true);

    // Event list (left, x 0..640).
    int y = 56;
    if (cell->events.empty()) {
        display_.text(12, y, "No events", 22, Display::GRAY);
    }
    size_t shown = 0;
    for (const auto &e : cell->events) {
        if (y > GRID_BOTTOM - 48) {
            int more = static_cast<int>(cell->events.size() - shown);
            display_.text(12, y, "+" + std::to_string(more) + " more", 20,
                          Display::GRAY);
            break;
        }

        std::string when;
        if (e.allDay) {
            when = "All day";
        } else {
            when = fmtTime(e.start, use12h);
        }
        display_.text(12, y, when, 20, Display::GRAY);

        std::string t = fit(display_, e.summary, 460, 24, true);
        display_.text(150, y - 2, t, 24, Display::BLACK, true);

        if (!e.location.empty()) {
            display_.text(150, y + 24, fit(display_, e.location, 460, 16), 16,
                          Display::GRAY);
        }
        y += 44;
        ++shown;
    }

    // Weather detail (right, x 640..1024).
    int wx = 656;
    int wy = 56;
    const int lineH = 28;
    const DayForecast *f = cell->forecast;

    if (!f) {
        display_.text(wx, wy, "No forecast", 22, Display::GRAY);
    } else {
        if (f->hasCode) {
            display_.text(wx, wy, WeatherClient::codeToText(f->code), 26,
                          Display::BLACK, true);
        }
        wy += 34;

        auto line = [&](const std::string &s, int px = 22,
                        int gray = Display::BLACK) {
            display_.text(wx, wy, fit(display_, s, W - wx - 12, px), px, gray);
            wy += lineH;
        };

        if (f->hasTmin && f->hasTmax)
            line("Temp " + fmtTemp(f->tmin) + " / " + fmtTemp(f->tmax));
        else
            line("Temp --");
        if (f->hasFeelsMin && f->hasFeelsMax)
            line("Feels " + fmtTemp(f->feelsMin) + " / " +
                 fmtTemp(f->feelsMax));
        if (f->hasPrecipProb)
            line("Precip chance " +
                 std::to_string(static_cast<int>(std::lround(f->precipProb))) +
                 "%");
        if (f->hasPrecipSum) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "Precip %.1f mm", f->precipSum);
            line(buf);
        }
        if (f->hasSnow && f->snowSum > 0) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "Snow %.1f cm", f->snowSum);
            line(buf);
        }
        if (f->hasWind) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Wind %.0f km/h", f->windMax);
            line(buf);
        }
        if (f->hasGust) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Gusts %.0f km/h", f->gustMax);
            line(buf);
        }
        if (f->hasUv) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "UV %.1f", f->uv);
            line(buf);
        }
        if (!f->sunrise.empty()) line("Sunrise " + f->sunrise);
        if (!f->sunset.empty()) line("Sunset " + f->sunset);
    }

    // Keep the divider and bottom cells.
    display_.fillRect(0, GRID_BOTTOM, W, 2, Display::BLACK);
    drawBottom(snap_);
}

// ---------------------------------------------------------------------------
// Bottom row

void UI::drawBottom(const DataSnapshot &snap) {
    // Backgrounds.
    display_.fillRect(0, BOTTOM_Y, BOTTOM_X[1] - BOTTOM_X[0], BOTTOM_H,
                      Display::WHITE);
    display_.fillRect(BOTTOM_X[1], BOTTOM_Y, BOTTOM_X[2] - BOTTOM_X[1],
                      BOTTOM_H, Display::WHITE);
    display_.fillRect(BOTTOM_X[2], BOTTOM_Y, BOTTOM_X[3] - BOTTOM_X[2],
                      BOTTOM_H, 0xEE);

    // Separators.
    display_.fillRect(BOTTOM_X[1], BOTTOM_Y, 2, BOTTOM_H, Display::BLACK);
    display_.fillRect(BOTTOM_X[2], BOTTOM_Y, 2, BOTTOM_H, Display::BLACK);

    drawDateCell(snap);
    drawWeatherCell(snap);
    drawButtons(snap);
}

void UI::drawDateCell(const DataSnapshot &snap) {
    Rect r = dateCellRect();
    struct tm tm;
    localNow(tm);

    display_.text(r.x + 12, r.y + 6, weekdayLong(tm.tm_wday), 30,
                  Display::BLACK);

    std::string md =
        monthName(tm.tm_mon + 1) + " " + std::to_string(tm.tm_mday);
    display_.text(r.x + 12, r.y + 40, fit(display_, md, r.w - 24, 44, true),
                  44, Display::BLACK, true);

    display_.text(r.x + 12, r.y + 90, std::to_string(tm.tm_year + 1900), 26,
                  Display::BLACK);

    display_.text(r.x + 12, r.y + 152,
                  fit(display_, statusLine(snap), r.w - 24, 20), 20,
                  Display::BLACK);
}

std::string UI::statusLine(const DataSnapshot &snap) const {
    if (!state_.config.problems.empty()) {
        return "Config: " + std::to_string(state_.config.problems.size()) +
               " problems (tap)";
    }
    bool use12h = state_.config.display.time_format == "12h";

    if (!snap.calendarOk && !snap.calendarStatus.empty() &&
        snap.calendarStatus != "cached") {
        return snap.calendarStatus;
    }

    time_t newest = std::max(snap.calendarFetched, snap.weatherFetched);
    if (newest == 0) return "Offline";

    bool failed = (!snap.calendarStatus.empty() && snap.calendarStatus != "cached" &&
                   snap.calendarStatus != "ok") ||
                  (!snap.weatherStatus.empty() && snap.weatherStatus != "cached" &&
                   snap.weatherStatus != "ok");
    std::string s = (failed ? "Offline, last " : "Updated ") +
                    fmtClock(newest, use12h);
    if (nowUtc() - newest > 24 * 3600) s += " STALE";
    return s;
}

void UI::drawWeatherCell(const DataSnapshot &snap) {
    Rect r = weatherCellRect();
    const WeatherReport &w = snap.weather;

    bool showWifiBtn = !w.valid;
    if (w.valid && !snap.weatherOk) {
        // Has wifi config but last fetch failed
        showWifiBtn = true;
    }

    if (!w.valid) {
        display_.text(r.x + 12, r.y + 12, "No weather data", 26,
                      Display::GRAY);
        display_.text(r.x + 12, r.y + 50, "Weather: Open-Meteo", 14,
                      Display::GRAY);
    }

    if (showWifiBtn) {
        Rect btn = r;
        btn.x += 12;
        btn.y += 90;
        btn.w -= 24;
        btn.h = 60;
        display_.fillRect(btn.x, btn.y, btn.w, btn.h, 0xEE);
        display_.fillRect(btn.x, btn.y, btn.w, 2, Display::BLACK);
        display_.fillRect(btn.x, btn.y + btn.h - 2, btn.w, 2, Display::BLACK);
        display_.fillRect(btn.x, btn.y, 2, btn.h, Display::BLACK);
        display_.fillRect(btn.x + btn.w - 2, btn.y, 2, btn.h, Display::BLACK);
        display_.text(btn.x + (btn.w - 200) / 2, btn.y + (btn.h - 28) / 2,
                      "Setup WiFi", 28, Display::BLACK, true);
        return;
    }
    // ... rest of function

    std::string head;
    if (w.hasTemp) head = fmtTemp(w.temperature);
    if (w.hasCode) {
        if (!head.empty()) head += " ";
        head += WeatherClient::codeToText(w.code);
    }
    display_.text(r.x + 12, r.y + 10, fit(display_, head, r.w - 24, 34, true),
                  34, Display::BLACK, true);

    int y = r.y + 56;
    auto line = [&](const std::string &s) {
        display_.text(r.x + 12, y, fit(display_, s, r.w - 24, 22), 22,
                      Display::BLACK);
        y += 26;
    };

    if (w.hasFeels) line("Feels like " + fmtTemp(w.feelsLike));
    if (w.hasWind) {
        char buf[80];
        if (w.hasWindDir)
            std::snprintf(buf, sizeof(buf), "Wind %.0f km/h %s", w.windSpeed,
                          compass(w.windDir).c_str());
        else
            std::snprintf(buf, sizeof(buf), "Wind %.0f km/h", w.windSpeed);
        line(buf);
    }
    if (w.hasHumidity) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "Humidity %.0f%%", w.humidity);
        line(buf);
    }

    // Sunrise / sunset from today's forecast.
    time_t todayStart = localMidnightUtc(localTodayDays());
    const DayForecast *f = w.forecastFor(todayStart);
    if (f && (!f->sunrise.empty() || !f->sunset.empty())) {
        std::string s = "Sun ";
        s += f->sunrise.empty() ? "--" : f->sunrise;
        s += "  Set ";
        s += f->sunset.empty() ? "--" : f->sunset;
        line(s);
    }

    display_.text(r.x + 12, r.y + 172, "Weather: Open-Meteo", 14,
                  Display::GRAY);
}

void UI::drawButtons(const DataSnapshot &snap) {
    (void)snap;
    time_t now = nowUtc();
    bool armed = exitArmedAt_ != 0 && now - exitArmedAt_ <= 3;

    const char *labels[4] = {"\xE2\x96\xB2 Prev", "\xE2\x96\xBC Next", "Today",
                             armed ? "Tap again" : "Exit"};

    for (int b = 0; b < 4; ++b) {
        Rect r = buttonRect(static_cast<Button>(b));
        std::string label = labels[b];
        int px = 26;
        std::string shown = fit(display_, label, r.w - 16, px, true);
        int tw = display_.measure(shown, px, true);
        display_.text(r.x + (r.w - tw) / 2, r.y + (r.h - px) / 2, shown, px,
                      Display::BLACK, true);
    }

    // Button separators (2 px).
    display_.fillRect(BTN_X[1], BOTTOM_Y, 2, BOTTOM_H, Display::BLACK);
    display_.fillRect(BOTTOM_X[2], BTN_Y[1], BOTTOM_X[3] - BOTTOM_X[2], 2,
                      Display::BLACK);
}

void UI::drawProblems() {
    display_.fillRect(0, 0, W, GRID_BOTTOM, Display::WHITE);
    display_.text(16, 16, "Config problems", 28, Display::BLACK, true);

    int y = 60;
    for (const auto &p : state_.config.problems) {
        if (y > GRID_BOTTOM - 40) break;
        display_.text(16, y, fit(display_, p, W - 32, 20), 20, Display::BLACK);
        y += 24;
    }
    for (const auto &p : state_.config.warnings) {
        if (y > GRID_BOTTOM - 40) break;
        display_.text(16, y, fit(display_, p, W - 32, 18), 18, Display::GRAY);
        y += 22;
    }

    display_.text(16, GRID_BOTTOM - 32, "Tap to close", 20, Display::GRAY);
}

void UI::handleTap(int x, int y) {
    lastInteraction_ = nowUtc();
    logMsg("tap at %d,%d", x, y);

    // Modal screens first: nothing hidden underneath may react.
    if (wifi_.active()) {
        applyWifi(wifi_.tap(x, y));
        return;
    }
    if (editor_.active()) {
        applyEditor(editor_.tap(x, y));
        return;
    }

    buildModel();

    if (showProblems_) {
        showProblems_ = false;
        redraw(false);
        return;
    }

    Button b = hitButton(x, y);
    if (b != BTN_NONE) {
        if (b == BTN_PREV) {
            if (weekOffset_ > -52) --weekOffset_;
            expandedDay_ = -1;
            redraw(true);
        } else if (b == BTN_NEXT) {
            if (weekOffset_ < 52) ++weekOffset_;
            expandedDay_ = -1;
            redraw(true);
        } else if (b == BTN_TODAY) {
            weekOffset_ = 0;
            expandedDay_ = -1;
            redraw(true);
        } else if (b == BTN_EXIT) {
            time_t now = nowUtc();
            if (exitArmedAt_ != 0 && now - exitArmedAt_ <= 3) {
                quit_ = true;
                logMsg("exit confirmed");
            } else {
                exitArmedAt_ = now;
                // Only the buttons cell changes: refresh just that region.
                render();
                Rect r = buttonsCellRect();
                display_.flush(r.x, r.y, r.w, r.h, false);
            }
        }
        return;
    }

    if (expandedDay_ >= 0) {
        // Check "+" button (add event) - at W-140, 8, size 64x64
        if (x >= W - 140 && x < W - 76 && y <= 72) {
            editor_.open(expandedDay_);
            redraw(false);
            return;
        }
        // Close button
        if (x >= W - 72 && y <= 72) {
            expandedDay_ = -1;
            redraw(true);
        }
        return;
    }

    if (!state_.config.problems.empty() && dateCellRect().contains(x, y)) {
        showProblems_ = true;
        redraw(false);
        return;
    }

    // Same condition as drawWeatherCell: only when the button is on screen.
    if (!snap_.weather.valid || !snap_.weatherOk) {
        Rect btn = weatherCellRect();
        btn.x += 12;
        btn.y += 90;
        btn.w -= 24;
        btn.h = 60;
        if (btn.contains(x, y)) {
            wifi_.open();
            redraw(true);
            return;
        }
    }

    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < COLS; ++col) {
            if (!cellRect(row, col).contains(x, y)) continue;
            int idx = row * COLS + col;
            if (idx < static_cast<int>(model_.cells.size())) {
                expandedDay_ = model_.cells[idx].days;
                redraw(true);
            }
            return;
        }
    }
}

void UI::handleKey(int key) {
    lastInteraction_ = nowUtc();
    logMsg("key %d", key);
    if (key == 90) { // light button
        // Emergency hardware exit: three presses within 3 seconds. The
        // on-screen Exit button remains the primary way out.
        time_t now = nowUtc();
        if (lastLightKey_ != 0 && now - lastLightKey_ <= 3 && now >= lastLightKey_)
            ++lightPresses_;
        else
            lightPresses_ = 1;
        lastLightKey_ = now;
        if (lightPresses_ >= 3) {
            logMsg("exit confirmed by light button x3");
            quit_ = true;
            return;
        }
        if (lightLevel_ > 0) {
            lightLevel_ = 0;
        } else {
            lightLevel_ = 50;
        }
        setFrontlight(lightLevel_);
    }
    // Power button (116) is deliberately ignored (spec section 8).
}

// ---------------------------------------------------------------------------
// Timers and main loop

void UI::checkTimers() {
    // Background results (scan, join, upload) are picked up here.
    applyWifi(wifi_.tick());
    applyEditor(editor_.tick());
    if (modal()) return;

    time_t now = nowUtc();
    struct tm tm;
    localNow(tm);
    int minute = tm.tm_hour * 60 + tm.tm_min;
    int64_t today = localTodayDays();

    if (lastTodayDays_ >= 0 && today != lastTodayDays_) {
        weekOffset_ = 0;
        expandedDay_ = -1;
        showProblems_ = false;
        lastTodayDays_ = today;
        lastMinute_ = minute;
        redraw(true);
        return;
    }
    lastTodayDays_ = today;

    if (minute != lastMinute_) {
        lastMinute_ = minute;
        render();
        Rect d = dateCellRect();
        display_.flush(d.x, d.y, d.w, d.h, false);
    }

    if (expandedDay_ >= 0 &&
        state_.config.display.return_to_today_minutes > 0 &&
        now - lastInteraction_ >=
            state_.config.display.return_to_today_minutes * 60) {
        expandedDay_ = -1;
        weekOffset_ = 0;
        redraw(true);
    }

    if (exitArmedAt_ != 0 && now - exitArmedAt_ > 3) {
        exitArmedAt_ = 0;
        render();
        Rect r = buttonsCellRect();
        display_.flush(r.x, r.y, r.w, r.h, false);
    }

    static int lastFullDay = -1;
    if (tm.tm_hour == state_.config.display.full_refresh_hour &&
        lastFullDay != static_cast<int>(today)) {
        lastFullDay = static_cast<int>(today);
        redraw(true);
    }
}

void UI::run(Input &input) {
    lastInteraction_ = nowUtc();
    lastTodayDays_ = localTodayDays();
    struct tm tm;
    localNow(tm);
    lastMinute_ = tm.tm_hour * 60 + tm.tm_min;

    uint32_t seenVersion = state_.version();
    redraw(true);

    while (!quit_ && !g_quitFlag) {
        InputEvent ev = input.poll(1000);
        if (ev.kind == IE_TAP) {
            handleTap(ev.x, ev.y);
        } else if (ev.kind == IE_KEY) {
            handleKey(ev.key);
        }
        // New data/status from the worker thread: repaint once.
        if (state_.version() != seenVersion) {
            seenVersion = state_.version();
            if (!quit_ && !modal()) redraw(false);
        }
        checkTimers();
    }

    // Immediate visible feedback before the (possibly slow) sync + reboot.
    display_.fillRect(0, 0, W, H, Display::WHITE);
    display_.text(48, 300, "Closing calendar...", 36, Display::BLACK, true);
    display_.text(48, 356, "Rebooting into the home screen", 24, Display::GRAY);
    display_.flushAll(false);
}
