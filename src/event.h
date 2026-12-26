#ifndef EVENT_H
#define EVENT_H

#include <ctime>
#include <string>

// A concrete calendar instance after recurrence expansion.
struct Event {
    std::string uid;
    std::string summary;
    std::string location;
    time_t start = 0; // UTC
    time_t end = 0;   // UTC, exclusive for all-day events
    bool allDay = false;

    // Alerts: minutes before event start. -1 = no alert.
    // iCloud supports up to 2 alerts.
    int alert1 = -1; // minutes before (e.g., 15, 30, 1440, 2880)
    int alert2 = -1;

    bool overlaps(time_t from, time_t to) const {
        if (start == end) return start >= from && start < to;
        return end > from && start < to;
    }
};

#endif // EVENT_H
