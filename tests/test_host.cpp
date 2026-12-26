// Host tests for kobocal: config, dates, layout, model, ICS, weather.
// Built by `make host-tests` (uses src/host_stubs.cpp for network/hardware).

#include "config.h"
#include "event.h"
#include "ics.h"
#include "layout.h"
#include "model.h"
#include "timeutil.h"
#include "weather.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            ++g_failures;                                                    \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        ++g_checks;                                                          \
        auto va = (a);                                                       \
        auto vb = (b);                                                       \
        if (!(va == vb)) {                                                   \
            ++g_failures;                                                    \
            std::printf("FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a,    \
                        #b);                                                 \
        }                                                                    \
    } while (0)

static std::string readFile(const std::string &path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static void writeFile(const std::string &path, const std::string &text) {
    std::ofstream f(path.c_str(), std::ios::binary);
    f << text;
}

static void testConfig(const std::string &fixtures) {
    Config c;
    CHECK(c.load(fixtures + "/config.yaml"));
    CHECK(c.problems.empty());
    CHECK(c.timezone == "Europe/London");
    CHECK(c.locationSet());
    CHECK(std::fabs(c.location.latitude - 51.5074) < 0.0001);
    CHECK(c.calendarSet());
    CHECK(c.display.events_in_cell);
    CHECK_EQ(c.update.calendar_minutes, 15);
    CHECK_EQ(c.update.weather_minutes, 60);

    // Missing file: defaults, not readable.
    Config missing;
    CHECK(!missing.load("/nonexistent/kobocal/config.yaml"));
    CHECK_EQ(missing.update.calendar_minutes, 15);
    CHECK_EQ(missing.timezone, std::string("UTC"));
    CHECK(!missing.locationSet());
    CHECK(!missing.calendarSet());

    // Broken fields each fall back to their default and record a problem.
    const std::string badPath = "/tmp/kobocal-bad-config.yaml";
    writeFile(badPath,
              "location:\n"
              "  latitude: 999\n"
              "  longitude: 5\n"
              "timezone: \"../etc/passwd\"\n"
              "update:\n"
              "  calendar_minutes: -5\n"
              "  weather_minutes: nope\n"
              "display:\n"
              "  rotation: sideways\n"
              "  week_start: monday\n"
              "  temperature_unit: kelvin\n"
              "  time_format: 24h\n"
              "  events_in_cell: false\n"
              "  return_to_today_minutes: 99999\n"
              "  full_refresh_hour: 25\n"
              "  frontlight: 200\n"
              "bogus_key: 1\n");
    Config bad;
    CHECK(bad.load(badPath));
    CHECK(!bad.problems.empty());
    CHECK(bad.problems.size() >= 8);
    CHECK(!bad.locationSet());          // latitude rejected
    CHECK_EQ(bad.timezone, std::string("UTC")); // '..' rejected
    CHECK_EQ(bad.update.calendar_minutes, 15);
    CHECK_EQ(bad.update.weather_minutes, 60);
    CHECK_EQ(bad.display.rotation, std::string("cw"));
    CHECK_EQ(bad.display.week_start, std::string("monday")); // good field kept
    CHECK_EQ(bad.display.temperature_unit, std::string("celsius"));
    CHECK(!bad.display.events_in_cell);
    CHECK_EQ(bad.display.return_to_today_minutes, 5);
    CHECK_EQ(bad.display.full_refresh_hour, 3);
    CHECK_EQ(bad.display.frontlight, -1);
    CHECK(!bad.warnings.empty());

    // Truncated / garbage YAML must not crash and must keep defaults.
    const std::string brokenPath = "/tmp/kobocal-broken-config.yaml";
    writeFile(brokenPath, "location:\n  latitude: 51.5\n  longitude: [1, 2\nicloud:\n  username: \"unterminated\n");
    Config broken;
    broken.load(brokenPath);
    CHECK_EQ(broken.update.calendar_minutes, 15);

    std::remove(badPath.c_str());
    std::remove(brokenPath.c_str());
}

static void testDates() {
    setTimezone("Europe/London", "");
    setNowOverride(0);

    // 2026-12-21 is a Monday.
    int64_t d = daysFromCivil(2026, 12, 21);
    CHECK_EQ(weekdayFromDays(d), 1);

    struct tm tm;
    std::memset(&tm, 0, sizeof(tm));
    tm.tm_year = 2026 - 1900;
    tm.tm_mon = 11;
    tm.tm_mday = 21;
    tm.tm_hour = 21;
    tm.tm_min = 5;
    tm.tm_isdst = -1;
    time_t local = mktime(&tm);
    setNowOverride(local);
    CHECK_EQ(localTodayDays(), d);
    localNow(tm);
    CHECK_EQ(tm.tm_hour, 21);
    CHECK_EQ(tm.tm_min, 5);

    // Week starts.
    CHECK_EQ(startOfWeekDays(d, false), daysFromCivil(2026, 12, 20));
    CHECK_EQ(startOfWeekDays(d, true), daysFromCivil(2026, 12, 21));
    CHECK_EQ(startOfWeekDays(d, false) + 13, daysFromCivil(2027, 1, 2));
    CHECK_EQ(startOfWeekDays(d, true) + 13, daysFromCivil(2027, 1, 3));

    // DST transitions in Europe/London: 2026-03-29 (23 h) and 2026-10-25 (25 h).
    int64_t before = daysFromCivil(2026, 3, 29);
    time_t t0 = localMidnightUtc(before);
    time_t t1 = localMidnightUtc(before + 1);
    CHECK_EQ(t1 - t0, 23 * 3600);
    int64_t oct = daysFromCivil(2026, 10, 25);
    t0 = localMidnightUtc(oct);
    t1 = localMidnightUtc(oct + 1);
    CHECK_EQ(t1 - t0, 25 * 3600);

    // Leap day and year rollover.
    CHECK(isLeapYear(2028));
    CHECK(!isLeapYear(2100));
    CHECK(isLeapYear(2024));
    CHECK_EQ(daysFromCivil(2028, 3, 1) - daysFromCivil(2028, 2, 28), 2);
    CHECK_EQ(daysFromCivil(2027, 1, 1) - daysFromCivil(2026, 12, 31), 1);
    int y;
    unsigned m, dd;
    civilFromDays(daysFromCivil(2028, 2, 29), y, m, dd);
    CHECK_EQ(y, 2028);
    CHECK_EQ(m, 2U);
    CHECK_EQ(dd, 29U);

    // UTC iCal stamps round-trip. (21:05 local/UTC on Dec 21 -> 14:00Z is 7h05m earlier.)
    CHECK_EQ(parseICalUTC("20261221T140000Z"), local - 7 * 3600 - 5 * 60);
    CHECK_EQ(formatICalUTC(parseICalUTC("20261221T140000Z")),
             std::string("20261221T140000Z"));
}

static void testLayout() {
    using namespace layout;
    // Exact geometry from the spec.
    for (int c = 0; c < COLS; ++c) {
        int w = COL_X[c + 1] - COL_X[c];
        int expected = (c < 5) ? 146 : 147;
        CHECK_EQ(w, expected);
    }
    CHECK_EQ(COL_X[7], W);
    CHECK_EQ(BOTTOM_X[1] - BOTTOM_X[0], 341);
    CHECK_EQ(BOTTOM_X[2] - BOTTOM_X[1], 342);
    CHECK_EQ(BOTTOM_X[3] - BOTTOM_X[2], 341);
    CHECK_EQ(BOTTOM_Y + BOTTOM_H, H);
    CHECK_EQ(buttonRect(BTN_PREV).w, 170);
    CHECK_EQ(buttonRect(BTN_NEXT).w, 171);
    CHECK_EQ(buttonRect(BTN_PREV).h, 99);

    // Every pixel belongs to exactly one interactive region.
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int hits = 0;
            if (gridRect().contains(x, y)) ++hits;
            if (dateCellRect().contains(x, y)) ++hits;
            if (weatherCellRect().contains(x, y)) ++hits;
            if (hitButton(x, y) != BTN_NONE) ++hits;
            for (int b = 0; b < 4; ++b) {
                if (hitButton(x, y) == static_cast<Button>(b) &&
                    buttonRect(static_cast<Button>(b)).contains(x, y)) {
                    // counted once via hitButton
                }
            }
            if (hits != 1) {
                ++g_failures;
                std::printf("FAIL layout: (%d,%d) hits=%d\n", x, y, hits);
                return;
            }
        }
    }
    ++g_checks;

    // Cell rects tile the grid with no overlap.
    int64_t area = 0;
    for (int r = 0; r < ROWS; ++r) {
        for (int c = 0; c < COLS; ++c) {
            Rect rect = cellRect(r, c);
            CHECK_EQ(rect.h, 280);
            area += int64_t(rect.w) * rect.h;
        }
    }
    CHECK_EQ(area, int64_t(W) * GRID_BOTTOM);

    // hitButton corners.
    CHECK_EQ(hitButton(683, 560), BTN_PREV);
    CHECK_EQ(hitButton(852, 560), BTN_PREV);
    CHECK_EQ(hitButton(853, 560), BTN_NEXT);
    CHECK_EQ(hitButton(1023, 658), BTN_NEXT);
    CHECK_EQ(hitButton(683, 659), BTN_TODAY);
    CHECK_EQ(hitButton(853, 659), BTN_EXIT);
    CHECK_EQ(hitButton(1023, 757), BTN_EXIT);
    CHECK_EQ(hitButton(682, 560), BTN_NONE);
}

static Event findEvent(const std::vector<Event> &events,
                       const std::string &uid, time_t start) {
    for (const auto &e : events) {
        if (e.uid == uid && e.start == start) return e;
    }
    Event none;
    none.summary = "<missing>";
    return none;
}

static void testICS(const std::string &fixtures) {
    setTimezone("Europe/London", "");
    time_t from = localMidnightUtc(daysFromCivil(2026, 12, 20));
    time_t to = localMidnightUtc(daysFromCivil(2027, 1, 3));

    std::string ics = readFile(fixtures + "/calendar.ics");
    std::vector<Event> events = parseICS(ics, from, to);
    CHECK_EQ(events.size(), 6U);

    // All-day events sort first.
    CHECK(!events.empty() && events[0].allDay);
    CHECK(events[0].summary == "Winter break");
    CHECK_EQ(events[0].start, localMidnightUtc(daysFromCivil(2026, 12, 21)));
    CHECK_EQ(events[0].end, localMidnightUtc(daysFromCivil(2026, 12, 23)));
    CHECK(events[0].overlaps(from, to));

    Event dentist = findEvent(events, "dentist-1@example.test",
                              parseICalUTC("20261221T140000Z"));
    CHECK(dentist.summary == "Dentist");
    CHECK(dentist.location == "High Street Clinic");
    CHECK_EQ(dentist.end - dentist.start, 3600);

    // Weekly COUNT=4 -> two instances inside the window (Dec 22, Dec 29).
    Event s1 = findEvent(events, "standup-1@example.test",
                         parseICalUTC("20261222T090000Z"));
    Event s2 = findEvent(events, "standup-1@example.test",
                         parseICalUTC("20261229T090000Z"));
    CHECK(s1.summary == "Standup");
    CHECK(s2.summary == "Standup");
    Event s3 = findEvent(events, "standup-1@example.test",
                         parseICalUTC("20270105T090000Z"));
    CHECK(s3.summary == "<missing>");

    Event party = findEvent(events, "party-1@example.test",
                            parseICalUTC("20261225T190000Z"));
    CHECK(party.summary.find("Party") == 0);

    // EXDATE, RDATE and a moved/cancelled override, inline.
    const std::string recur =
        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\n"
        "UID:r1\r\nDTSTART:20261221T100000Z\r\nDTEND:20261221T110000Z\r\n"
        "RRULE:FREQ=DAILY;COUNT=5\r\nEXDATE:20261222T100000Z\r\n"
        "RDATE:20261228T100000Z\r\nSUMMARY:Daily\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:r1\r\nRECURRENCE-ID:20261223T100000Z\r\n"
        "DTSTART:20261223T120000Z\r\nDTEND:20261223T130000Z\r\n"
        "SUMMARY:Moved\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:r1\r\nRECURRENCE-ID:20261224T100000Z\r\n"
        "DTSTART:20261224T100000Z\r\nDTEND:20261224T110000Z\r\n"
        "STATUS:CANCELLED\r\nSUMMARY:Gone\r\nEND:VEVENT\r\n"
        "END:VCALENDAR\r\n";
    std::vector<Event> r = parseICS(recur, from, to);
    // Dec 21, (22 excluded), 23 moved, (24 cancelled), 25, 28 RDATE.
    CHECK_EQ(r.size(), 4U);
    Event moved = findEvent(r, "r1", parseICalUTC("20261223T120000Z"));
    CHECK(moved.summary == "Moved");
    Event gone = findEvent(r, "r1", parseICalUTC("20261224T100000Z"));
    CHECK(gone.summary == "<missing>");
    Event ex = findEvent(r, "r1", parseICalUTC("20261222T100000Z"));
    CHECK(ex.summary == "<missing>");
    Event rdate = findEvent(r, "r1", parseICalUTC("20261228T100000Z"));
    CHECK(rdate.summary == "Daily");

    // Missing summary shows "(busy)"; truncated input does not crash.
    std::vector<Event> nosum = parseICS(
        "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:n1\r\n"
        "DTSTART:20261221T080000Z\r\nDTEND:20261221T090000Z\r\n"
        "END:VEVENT\r\nEND:VCALENDAR\r\n", from, to);
    CHECK_EQ(nosum.size(), 1U);
    if (!nosum.empty()) CHECK(nosum[0].summary == "(busy)");

    std::vector<Event> trunc = parseICS(ics.substr(0, 200), from, to);
    (void)trunc;
    std::vector<Event> junk = parseICS("not an ics at all", from, to);
    CHECK(junk.empty());
}

static void testWeather(const std::string &fixtures) {
    setTimezone("Europe/London", "");
    std::string raw = readFile(fixtures + "/weather.json");
    CHECK(!raw.empty());

    WeatherClient client;
    WeatherReport w;
    CHECK(client.parseJson(raw, w));
    CHECK(w.valid);
    CHECK(w.hasTemp);
    CHECK(std::fabs(w.temperature - (-3.4)) < 0.01);
    CHECK(w.hasFeels);
    CHECK(std::fabs(w.feelsLike - (-7.1)) < 0.01);
    CHECK(w.hasCode);
    CHECK_EQ(w.code, 71);
    CHECK_EQ(w.days.size(), 40U);

    time_t dec21 = localMidnightUtc(daysFromCivil(2026, 12, 21));
    const DayForecast *f = w.forecastFor(dec21);
    CHECK(f != nullptr);
    if (f) {
        std::printf("  Dec 21 forecast: code=%d min=%.1f max=%.1f pp=%.0f\n",
                    f->code, f->tmin, f->tmax, f->precipProb);
        CHECK_EQ(f->code, 95);
        CHECK(f->hasTmin && f->hasTmax);
        CHECK(std::fabs(f->tmin - (-3.0)) < 0.01);
        CHECK(std::fabs(f->tmax - 3.0) < 0.01);
        CHECK(std::fabs(f->precipProb - 36.0) < 0.01);
    }
    time_t dec22 = localMidnightUtc(daysFromCivil(2026, 12, 22));
    f = w.forecastFor(dec22);
    CHECK(f != nullptr);
    if (f) {
        std::printf("  Dec 22 forecast: code=%d min=%.1f max=%.1f pp=%.0f\n",
                    f->code, f->tmin, f->tmax, f->precipProb);
        CHECK_EQ(f->code, 99);
        CHECK(std::fabs(f->tmin - (-2.0)) < 0.01);
        CHECK(std::fabs(f->tmax - 4.0) < 0.01);
        CHECK(std::fabs(f->precipProb - 53.0) < 0.01);
    }
    time_t dec25 = localMidnightUtc(daysFromCivil(2026, 12, 25));
    f = w.forecastFor(dec25);
    CHECK(f != nullptr);
    if (f) {
        std::printf("  Dec 25 forecast: code=%d min=%.1f max=%.1f pp=%.0f\n",
                    f->code, f->tmin, f->tmax, f->precipProb);
        CHECK_EQ(f->code, 2);
        CHECK(std::fabs(f->tmin - (-8.0)) < 0.01);
        CHECK(std::fabs(f->tmax - (-2.0)) < 0.01);
    }
    f = w.forecastFor(localMidnightUtc(daysFromCivil(2027, 6, 1)));
    CHECK(f == nullptr);

    // Labels.
    CHECK(std::string(WeatherClient::precipLabel(56, 0)) == "Ice");
    CHECK(std::string(WeatherClient::precipLabel(67, 0)) == "Ice");
    CHECK(std::string(WeatherClient::precipLabel(71, 0)) == "Snow");
    CHECK(std::string(WeatherClient::precipLabel(85, 0)) == "Snow");
    CHECK(std::string(WeatherClient::precipLabel(3, 0.5)) == "Snow");
    CHECK(std::string(WeatherClient::precipLabel(61, 0)) == "Rain");
    CHECK(std::string(WeatherClient::precipLabel(95, 0)) == "Rain");
    CHECK(WeatherClient::precipLabel(0, 0) == nullptr);
    CHECK(WeatherClient::precipLabel(3, 0) == nullptr);

    // Nulls and missing values.
    WeatherReport n;
    CHECK(client.parseJson(
        "{\"current\":{\"temperature_2m\":null},\"daily\":{"
        "\"time\":[\"2026-12-21\",\"2026-12-22\"],"
        "\"temperature_2m_max\":[null,5],"
        "\"temperature_2m_min\":[1.5,null]}}", n));
    CHECK(n.valid);
    CHECK(!n.hasTemp);
    CHECK_EQ(n.days.size(), 2U);
    if (n.days.size() == 2) {
        CHECK(!n.days[0].hasTmax);
        CHECK(n.days[0].hasTmin);
        CHECK(!n.days[1].hasTmin);
        CHECK(n.days[1].hasTmax);
    }

    // Malformed JSON is rejected.
    WeatherReport bad;
    CHECK(!client.parseJson("{not json", bad));
    CHECK(!client.parseJson("", bad));
}

static void testModel(const std::string &fixtures) {
    setTimezone("Europe/London", "");
    setNowOverride(0);
    struct tm tm;
    std::memset(&tm, 0, sizeof(tm));
    tm.tm_year = 2026 - 1900;
    tm.tm_mon = 11;
    tm.tm_mday = 21;
    tm.tm_hour = 21;
    tm.tm_min = 5;
    tm.tm_isdst = -1;
    setNowOverride(mktime(&tm));

    std::string ics = readFile(fixtures + "/calendar.ics");
    time_t from = localMidnightUtc(daysFromCivil(2026, 12, 20));
    time_t to = localMidnightUtc(daysFromCivil(2027, 1, 3));
    std::vector<Event> events = parseICS(ics, from, to);

    std::string raw = readFile(fixtures + "/weather.json");
    WeatherClient wc;
    WeatherReport w;
    wc.parseJson(raw, w);

    Config sunday;
    ViewModel vm;
    buildViewModel(sunday, events, w, 0, vm);
    CHECK_EQ(vm.cells.size(), 14U);
    CHECK_EQ(vm.cells.front().dayOfMonth, 20);
    CHECK_EQ(vm.cells.front().month, 12);
    CHECK_EQ(vm.cells.back().dayOfMonth, 2);
    CHECK(vm.cells[1].today);
    CHECK(vm.cells[0].past);
    CHECK(!vm.cells[2].past);

    // Dec 21 has Winter break + Dentist; Dec 22 has Winter break + Standup.
    CHECK_EQ(vm.cells[1].events.size(), 2U);
    CHECK_EQ(vm.cells[2].events.size(), 2U);
    CHECK(vm.cells[1].forecast != nullptr);
    CHECK(vm.cells[1].forecast && vm.cells[1].forecast->code == 95);

    auto lines = eventLines(vm.cells[1], false, 4);
    CHECK_EQ(lines.size(), 2U);
    if (lines.size() == 2) {
        CHECK(lines[0] == "Winter break");
        CHECK(lines[1].find("14:00 Dentist") != std::string::npos);
    }

    // "+N more" when the list is longer than maxLines.
    auto shortLines = eventLines(vm.cells[1], false, 1);
    CHECK_EQ(shortLines.size(), 2U);
    if (shortLines.size() == 2) CHECK(shortLines[1] == "+1 more");

    Config monday;
    monday.display.week_start = "monday";
    ViewModel vm2;
    buildViewModel(monday, events, w, 0, vm2);
    CHECK_EQ(vm2.cells.front().dayOfMonth, 21);
    CHECK_EQ(vm2.cells.back().dayOfMonth, 3);
    CHECK_EQ(vm2.cells.back().month, 1);
    CHECK(vm2.cells[0].today);

    // Navigation.
    ViewModel vmNext;
    buildViewModel(sunday, events, w, 1, vmNext);
    CHECK_EQ(vmNext.cells.front().dayOfMonth, 27);
    ViewModel vmPrev;
    buildViewModel(sunday, events, w, -1, vmPrev);
    CHECK_EQ(vmPrev.cells.front().dayOfMonth, 13);
}

int main(int argc, char **argv) {
    std::string fixtures = (argc > 1) ? argv[1] : "tests/fixtures";
    std::printf("kobocal host tests (fixtures: %s)\n", fixtures.c_str());
    testConfig(fixtures);
    testDates();
    testLayout();
    testICS(fixtures);
    testWeather(fixtures);
    testModel(fixtures);
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
