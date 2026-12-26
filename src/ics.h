#ifndef ICS_H
#define ICS_H

#include "event.h"

#include <ctime>
#include <string>
#include <vector>

// Parses one VCALENDAR blob (as returned by a CalDAV REPORT) and expands
// recurrences into concrete instances overlapping [windowStart, windowEnd).
// Returns an empty vector on unparseable input.
std::vector<Event> parseICS(const std::string &ics, time_t windowStart,
                            time_t windowEnd);

#endif // ICS_H
