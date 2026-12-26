#ifndef TIMEUTIL_H
#define TIMEUTIL_H

#include <ctime>
#include <cstdint>
#include <string>

// Configure the process time zone. TZDIR points at the shipped zoneinfo
// directory; TZ selects the zone. Call tzset() through this helper once.
void setTimezone(const std::string &tz, const std::string &tzdir);

// Calendar-date arithmetic (proleptic Gregorian, no +86400 on local midnight).
int64_t daysFromCivil(int y, unsigned m, unsigned d);
void civilFromDays(int64_t z, int &y, unsigned &m, unsigned &d);
int weekdayFromDays(int64_t days); // 0 = Sunday .. 6 = Saturday

// Local-time helpers; honour the zone configured by setTimezone().
void localNow(struct tm &out);
int64_t localTodayDays();
// UTC time_t of local midnight starting the given local day.
time_t localMidnightUtc(int64_t localDay);

// Test hook for --render --now: pins the wall clock to a fixed instant.
void setNowOverride(time_t t);
// Current UTC time, honouring the override.
time_t nowUtc();

// Formatting.
std::string monthName(int month);     // 1..12 -> "December"
std::string monthShort(int month);    // 1..12 -> "Dec"
std::string weekdayShort(int wd);     // 0..6  -> "Mon"
std::string weekdayLong(int wd);      // 0..6  -> "Monday"

std::string fmtTime(time_t utc, bool use12h);  // "14:00" or "2:00 PM"
std::string fmtClock(time_t utc, bool use12h); // "21:05" or "9:05 PM"

// iCalendar UTC stamp: YYYYMMDDTHHMMSSZ
std::string formatICalUTC(time_t t);
// iCalendar DATE: YYYYMMDD
std::string formatICalDate(time_t t);
time_t parseICalUTC(const std::string &s);

bool isLeapYear(int y);
int daysInMonth(int y, int m);

#endif // TIMEUTIL_H
