#ifndef MODEL_H
#define MODEL_H

#include "config.h"
#include "event.h"
#include "weather.h"

#include <cstdint>
#include <string>
#include <vector>

struct DayCell {
    int64_t days = 0; // days since epoch (local)
    int year = 1970;
    int month = 1;
    int dayOfMonth = 1;
    int weekday = 0; // 0 = Sunday
    bool today = false;
    bool past = false;
    std::vector<Event> events;
    const DayForecast *forecast = nullptr;
};

struct ViewModel {
    int weekOffset = 0;
    bool mondayStart = false;
    int64_t todayDays = 0;
    std::vector<DayCell> cells; // 14 cells, row-major (2 weeks x 7)
};

int64_t startOfWeekDays(int64_t day, bool mondayStart);

void buildViewModel(const Config &config, const std::vector<Event> &events,
                    const WeatherReport &weather, int weekOffset,
                    ViewModel &out);

// One line per event for a day cell: "14:00 Dentist", or the summary for
// all-day events. Adds "+N more" when the list is longer than maxLines.
std::vector<std::string> eventLines(const DayCell &cell, bool use12h,
                                    size_t maxLines);

#endif // MODEL_H
