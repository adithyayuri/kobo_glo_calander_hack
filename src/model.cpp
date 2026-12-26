#include "model.h"

#include "timeutil.h"

#include <algorithm>

int64_t startOfWeekDays(int64_t day, bool mondayStart) {
    int wd = weekdayFromDays(day); // 0 = Sunday
    int offset;
    if (mondayStart) {
        offset = (wd == 0) ? 6 : wd - 1;
    } else {
        offset = wd;
    }
    return day - offset;
}

void buildViewModel(const Config &config, const std::vector<Event> &events,
                    const WeatherReport &weather, int weekOffset,
                    ViewModel &out) {
    out.weekOffset = weekOffset;
    out.mondayStart = (config.display.week_start == "monday");
    out.todayDays = localTodayDays();

    int64_t start = startOfWeekDays(out.todayDays, out.mondayStart) +
                    static_cast<int64_t>(weekOffset) * 7;

    out.cells.clear();
    out.cells.reserve(14);

    for (int i = 0; i < 14; ++i) {
        int64_t days = start + i;
        DayCell cell;
        cell.days = days;
        unsigned m = 1, d = 1;
        civilFromDays(days, cell.year, m, d);
        cell.month = static_cast<int>(m);
        cell.dayOfMonth = static_cast<int>(d);
        cell.weekday = weekdayFromDays(days);
        cell.today = (days == out.todayDays);
        cell.past = (days < out.todayDays);

        time_t dayStart = localMidnightUtc(days);
        time_t dayEnd = localMidnightUtc(days + 1);
        for (const auto &e : events) {
            if (e.overlaps(dayStart, dayEnd)) cell.events.push_back(e);
        }

        cell.forecast = weather.valid ? weather.forecastFor(dayStart) : nullptr;
        out.cells.push_back(cell);
    }
}

std::vector<std::string> eventLines(const DayCell &cell, bool use12h,
                                    size_t maxLines) {
    std::vector<std::string> lines;
    size_t shown = 0;
    for (const auto &e : cell.events) {
        if (shown >= maxLines) break;
        std::string line;
        if (!e.allDay) line = fmtTime(e.start, use12h) + " ";
        line += e.summary;
        lines.push_back(line);
        ++shown;
    }
    if (cell.events.size() > shown) {
        lines.push_back("+" + std::to_string(cell.events.size() - shown) +
                        " more");
    }
    return lines;
}
