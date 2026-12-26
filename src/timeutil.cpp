#include "timeutil.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

static const char *kMonthLong[12] = {"January", "February", "March",
                                     "April",   "May",      "June",
                                     "July",    "August",   "September",
                                     "October", "November", "December"};
static const char *kMonthShort[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char *kWeekdayShort[7] = {"Sun", "Mon", "Tue", "Wed",
                                       "Thu", "Fri", "Sat"};
static const char *kWeekdayLong[7] = {"Sunday",   "Monday", "Tuesday",
                                      "Wednesday", "Thursday", "Friday",
                                      "Saturday"};

// --now override for the host renderer; 0 means "use the real clock".
static time_t g_nowOverride = 0;

void setNowOverride(time_t t) { g_nowOverride = t; }

time_t nowUtc() {
    if (g_nowOverride != 0) return g_nowOverride;
    return time(nullptr);
}

void setTimezone(const std::string &tz, const std::string &tzdir) {
    if (!tzdir.empty()) {
        struct stat st;
        if (stat(tzdir.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
            setenv("TZDIR", tzdir.c_str(), 1);
    }
    // A leading ':' tells libc the value is a file name (POSIX TZ string rules).
    std::string value = ":" + tz;
    setenv("TZ", value.c_str(), 1);
    tzset();
}

// Howard Hinnant's civil-from-days / days-from-civil.
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

void civilFromDays(int64_t z, int &y, unsigned &m, unsigned &d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t yy = static_cast<int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp + (mp < 10 ? 3 : -9);
    y = static_cast<int>(yy + (m <= 2));
}

int weekdayFromDays(int64_t days) {
    // 1970-01-01 was a Thursday (4).
    int64_t w = (days + 4) % 7;
    if (w < 0) w += 7;
    return static_cast<int>(w);
}

void localNow(struct tm &out) {
    time_t t = nowUtc();
    localtime_r(&t, &out);
}

int64_t localTodayDays() {
    struct tm tm;
    localNow(tm);
    return daysFromCivil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

time_t localMidnightUtc(int64_t localDay) {
    int y;
    unsigned m, d;
    civilFromDays(localDay, y, m, d);
    struct tm tm;
    std::memset(&tm, 0, sizeof(tm));
    tm.tm_year = y - 1900;
    tm.tm_mon = static_cast<int>(m) - 1;
    tm.tm_mday = static_cast<int>(d);
    tm.tm_hour = 0;
    tm.tm_min = 0;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

std::string monthName(int month) {
    if (month < 1 || month > 12) return "";
    return kMonthLong[month - 1];
}

std::string monthShort(int month) {
    if (month < 1 || month > 12) return "";
    return kMonthShort[month - 1];
}

std::string weekdayShort(int wd) {
    if (wd < 0 || wd > 6) return "";
    return kWeekdayShort[wd];
}

std::string weekdayLong(int wd) {
    if (wd < 0 || wd > 6) return "";
    return kWeekdayLong[wd];
}

std::string fmtTime(time_t utc, bool use12h) {
    struct tm tm;
    localtime_r(&utc, &tm);
    char buf[32];
    if (use12h) {
        int h = tm.tm_hour % 12;
        if (h == 0) h = 12;
        std::snprintf(buf, sizeof(buf), "%d:%02d %s", h, tm.tm_min,
                      tm.tm_hour < 12 ? "AM" : "PM");
    } else {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    }
    return buf;
}

std::string fmtClock(time_t utc, bool use12h) {
    return fmtTime(utc, use12h);
}

std::string formatICalUTC(time_t t) {
    struct tm tm;
    gmtime_r(&t, &tm);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d%02d%02dT%02d%02d%02dZ",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                  tm.tm_min, tm.tm_sec);
    return buf;
}

std::string formatICalDate(time_t t) {
    struct tm tm;
    gmtime_r(&t, &tm);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d%02d%02d",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    return buf;
}

time_t parseICalUTC(const std::string &s) {
    if (s.size() < 15) return static_cast<time_t>(-1);
    struct tm tm;
    std::memset(&tm, 0, sizeof(tm));
    tm.tm_year = std::atoi(s.substr(0, 4).c_str()) - 1900;
    tm.tm_mon = std::atoi(s.substr(4, 2).c_str()) - 1;
    tm.tm_mday = std::atoi(s.substr(6, 2).c_str());
    if (s.size() >= 13 && (s[8] == 'T' || s[8] == 't')) {
        tm.tm_hour = std::atoi(s.substr(9, 2).c_str());
        tm.tm_min = std::atoi(s.substr(11, 2).c_str());
        if (s.size() >= 15)
            tm.tm_sec = std::atoi(s.substr(13, 2).c_str());
    }
    return timegm(&tm);
}

bool isLeapYear(int y) {
    return (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}

int daysInMonth(int y, int m) {
    static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 30;
    if (m == 2 && isLeapYear(y)) return 29;
    return d[m - 1];
}
