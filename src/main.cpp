#include "app_state.h"
#include "caldav.h"
#include "device.h"
#include "display.h"
#ifndef HOST_BUILD
#include "display_fbink.h"
#endif
#include "display_host.h"
#include "http.h"
#include "ics.h"
#include "input.h"
#include "layout.h"
#include "log.h"
#include "timeutil.h"
#include "ui.h"
#include "weather.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#ifndef HOST_BUILD
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <time.h>

#include <fbink.h>
#endif

volatile sig_atomic_t g_quitFlag = 0;

namespace {

#ifndef HOST_BUILD
void onSignal(int) { g_quitFlag = 1; }

long long monoMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<long long>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

// Reboot back into Nickel. Never returns: if the reboot syscall is refused or
// fails, fall back to /sbin/reboot and finally _exit(0) so start.sh's EXIT
// trap performs the reboot. Keeping this path unconditional guarantees the
// user can always leave the app.
void rebootToNickel(const char *reason) {
    logMsg("rebooting into Nickel (%s)", reason);
    std::printf("Rebooting...\n");
    std::fflush(stdout);
    sync();
    if (reboot(RB_AUTOBOOT) != 0) {
        int rc = std::system("reboot");
        (void)rc;
    }
    // Give the kernel a moment; if we are still alive something went wrong.
    for (int i = 0; i < 20; ++i) usleep(100 * 1000);
    _exit(0);
}

void showMessage(Display &d, const std::string &line1,
                 const std::string &line2 = std::string()) {
    d.fillRect(0, 0, d.width(), d.height(), Display::WHITE);
    d.text(48, 300, line1, 36, Display::BLACK, true);
    if (!line2.empty()) d.text(48, 356, line2, 24, Display::GRAY);
    d.flushAll(false);
}
#endif

const char *kDefaultRoot = "/mnt/onboard/.adds/kobocal";

void printUsage() {
    std::printf(
        "Usage: kobocal [--root DIR] [--config FILE] [COMMAND]\n"
        "\n"
        "Commands:\n"
        "  (none)                 run the on-device calendar UI\n"
        "  --check-config         validate config and exit (non-zero on problems)\n"
        "  --device-info          print kernel, glibc, time, FBInk state, inputs\n"
        "  --touch-test           draw touch targets and log raw/mapped taps\n"
        "  --list-calendars       list iCloud calendars visible to the account\n"
        "  --fetch-once           fetch weather and calendar, print a summary\n"
        "  --wifi-power 0|1       switch the Wi-Fi module power\n"
        "  --render OUT.png [--fixtures DIR] [--now YYYY-MM-DDTHH:MM]\n"
        "                    [--expanded YYYY-MM-DD]\n"
        "                         render one frame to a PNG (host/diagnostics)\n");
}

bool readable(const std::string &p) {
    return !p.empty() && access(p.c_str(), R_OK) == 0;
}

void findFonts(const std::string &root, std::string &reg, std::string &bold) {
    static const char *regCandidates[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/mnt/onboard/fonts/DejaVuSans.ttf",
    };
    static const char *boldCandidates[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf",
        "/mnt/onboard/fonts/DejaVuSans-Bold.ttf",
    };

    reg = root + "/fonts/DejaVuSans.ttf";
    bold = root + "/fonts/DejaVuSans-Bold.ttf";
    if (readable(reg)) return;

    reg.clear();
    bold.clear();
    for (const char *c : regCandidates) {
        if (readable(c)) {
            reg = c;
            break;
        }
    }
    for (const char *c : boldCandidates) {
        if (readable(c)) {
            bold = c;
            break;
        }
    }
}

bool readTextFile(const std::string &path, std::string &out) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f.is_open()) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

time_t parseLocalDateTime(const std::string &s) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    int n = std::sscanf(s.c_str(), "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi);
    if (n < 3) return static_cast<time_t>(-1);
    struct tm tm;
    std::memset(&tm, 0, sizeof(tm));
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

// The time zone is valid only if <root>/zoneinfo/<name> exists (spec 4).
// On the host the system zoneinfo is accepted when the tree has none.
static void validateTimezone(Config &config, const std::string &root) {
    std::string before = config.timezone;
    if (before.empty() || before.find("..") != std::string::npos ||
        before.front() == '/')
        return; // syntax problems were already reported by Config::load
    struct stat st;
    std::string tzdir = root + "/zoneinfo";
    if (stat(tzdir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
#ifdef HOST_BUILD
        tzdir = "/usr/share/zoneinfo";
#else
        return; // no shipped database: cannot check, keep the name
#endif
    }
    std::string path = tzdir + "/" + before;
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        config.problems.push_back("invalid timezone '" + before +
                                  "', using UTC");
        config.timezone = "UTC";
    }
}

// ---------------------------------------------------------------------------
// --check-config

int cmdCheckConfig(const Config &config, bool fileReadable,
                   const std::string &configPath) {
    std::printf("Config file: %s\n", configPath.c_str());
    if (!fileReadable) {
        std::printf("PROBLEM  config file could not be read; using defaults\n");
    }
    std::printf("  timezone: %s\n", config.timezone.c_str());
    if (config.locationSet()) {
        std::printf("  location: %s (%.4f, %.4f)\n",
                    config.location.name.empty() ? "(unnamed)"
                                                 : config.location.name.c_str(),
                    config.location.latitude, config.location.longitude);
    } else {
        std::printf("  location: not set\n");
    }
    std::printf("  icloud: username %s, app password %s\n",
                config.icloud.username.empty() ? "not set" : "set",
                config.icloud.app_password.empty() ? "not set" : "set");
    std::printf("  calendars: %zu configured%s\n", config.icloud.calendars.size(),
                config.icloud.calendars.empty() ? " (all)" : "");
    for (const auto &c : config.icloud.calendars)
        std::printf("    - %s\n", c.c_str());
    std::printf("  update: calendar %d min, weather %d min\n",
                config.update.calendar_minutes, config.update.weather_minutes);
    std::printf("  display: rotation %s, week_start %s, unit %s, time %s, "
                "events_in_cell %s\n",
                config.display.rotation.c_str(), config.display.week_start.c_str(),
                config.display.temperature_unit.c_str(),
                config.display.time_format.c_str(),
                config.display.events_in_cell ? "true" : "false");
    std::printf("  display: return_to_today %d min, full_refresh_hour %d, "
                "frontlight %d\n",
                config.display.return_to_today_minutes,
                config.display.full_refresh_hour, config.display.frontlight);

    for (const auto &p : config.problems) std::printf("PROBLEM  %s\n", p.c_str());
    for (const auto &w : config.warnings) std::printf("warning  %s\n", w.c_str());

    if (!fileReadable) return 1;
    if (!config.problems.empty()) return 1;
    std::printf("Config OK\n");
    return 0;
}

// ---------------------------------------------------------------------------
// --device-info

int cmdDeviceInfo() {
#ifdef HOST_BUILD
    std::printf("kobocal device info (host build)\n");
    std::printf("glibc: %s\n", glibcVersion().c_str());
    std::printf("kernel: %s\n", kernelVersion().c_str());
    time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    char lbuf[48];
    std::strftime(lbuf, sizeof(lbuf), "%Y-%m-%d %H:%M:%S", &lt);
    std::printf("time: %s local, epoch %lld\n", lbuf,
                static_cast<long long>(now));
    return 0;
#else
    std::printf("kobocal device info\n");
    std::printf("kernel: %s\n", kernelVersion().c_str());
    std::printf("glibc: %s\n", glibcVersion().c_str());

    time_t now = time(nullptr);
    struct tm lt, gt;
    localtime_r(&now, &lt);
    gmtime_r(&now, &gt);
    char lbuf[48], gbuf[48];
    std::strftime(lbuf, sizeof(lbuf), "%Y-%m-%d %H:%M:%S", &lt);
    std::strftime(gbuf, sizeof(gbuf), "%Y-%m-%d %H:%M:%S", &gt);
    std::printf("time: %s local (%s UTC), epoch %lld\n", lbuf, gbuf,
                static_cast<long long>(now));
    std::printf("uptime: %lld s\n", static_cast<long long>(uptimeSeconds()));

    int fl = -1;
    if (getFrontlight(fl)) std::printf("frontlight: %d\n", fl);

    FBInkConfig cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.is_quiet = true;
    int fd = fbink_open();
    if (fd < 0) {
        std::printf("fbink: cannot open framebuffer\n");
    } else {
        if (fbink_init(fd, &cfg) == 0) {
            FBInkState st;
            std::memset(&st, 0, sizeof(st));
            fbink_get_state(&cfg, &st);
            std::printf("fbink: screen %ux%u, view %ux%u, rota %u\n",
                        st.screen_width, st.screen_height, st.view_width,
                        st.view_height, static_cast<unsigned>(st.current_rota));
            std::printf("fbink: touch_swap_axes=%d touch_mirror_x=%d "
                        "touch_mirror_y=%d\n",
                        st.touch_swap_axes ? 1 : 0, st.touch_mirror_x ? 1 : 0,
                        st.touch_mirror_y ? 1 : 0);
        } else {
            std::printf("fbink: init failed\n");
        }
        fbink_close(fd);
    }

    std::printf("input devices:\n");
    for (int i = 0; i < 10; ++i) {
        char path[32];
        std::snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int f = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (f < 0) continue;
        char name[256] = {0};
        if (ioctl(f, EVIOCGNAME(sizeof(name)), name) >= 0)
            std::printf("  %s: %s\n", path, name);
        else
            std::printf("  %s: (unknown)\n", path);
        close(f);
    }
    return 0;
#endif
}

// ---------------------------------------------------------------------------
// --wifi-power

int cmdWifiPower(const std::string &arg) {
    if (arg != "0" && arg != "1") {
        std::fprintf(stderr, "Usage: kobocal --wifi-power 0|1\n");
        return 2;
    }
    int on = arg == "1" ? 1 : 0;
    if (!setWifiPower(on)) {
        std::fprintf(stderr, "kobocal: wifi power ioctl failed\n");
        return 1;
    }
    std::printf("Wi-Fi power %s\n", on ? "on" : "off");
    return 0;
}

// ---------------------------------------------------------------------------
// --list-calendars

int cmdListCalendars(const Config &config, const std::string &root) {
    if (!config.calendarSet()) {
        std::printf("Set iCloud login in config.yaml\n");
        return 1;
    }
    HttpClient http;
    http.setCaBundle(root + "/cacert.pem");
    http.setCredentials(config.icloud.username, config.icloud.app_password);

    CalDAVClient dav(config, http);
    std::vector<CalendarInfo> calendars;
    std::string err;
    if (!dav.discover(calendars, err)) {
        std::printf("Error: %s\n", err.c_str());
        return 1;
    }
    std::printf("Calendars (%zu):\n", calendars.size());
    for (const auto &c : calendars)
        std::printf("  %s\n    %s\n", c.displayName.c_str(), c.url.c_str());
    if (!err.empty()) std::printf("Note: %s\n", err.c_str());
    return 0;
}

// ---------------------------------------------------------------------------
// --touch-test

#ifndef HOST_BUILD
void drawTarget(Display &d, int cx, int cy) {
    d.fillRect(cx - 14, cy - 14, 28, 2, Display::BLACK);
    d.fillRect(cx - 14, cy + 12, 28, 2, Display::BLACK);
    d.fillRect(cx - 14, cy - 14, 2, 28, Display::BLACK);
    d.fillRect(cx + 12, cy - 14, 2, 28, Display::BLACK);
    d.fillRect(cx - 2, cy - 2, 4, 4, Display::BLACK);
}
#endif

int cmdTouchTest(const Config &config, const std::string &root) {
#ifdef HOST_BUILD
    (void)config;
    (void)root;
    std::fprintf(stderr, "kobocal: --touch-test requires the device build\n");
    return 1;
#else
    using namespace layout;
    std::string reg, bold;
    findFonts(root, reg, bold);

    DisplayFBInk disp(W, H);
    if (!disp.init(config.display.rotation, reg, bold)) return 1;

    const int targets[5][2] = {{30, 30},
                               {W - 31, 30},
                               {W - 31, H - 31},
                               {30, H - 31},
                               {W / 2, H / 2}};

    disp.fillRect(0, 0, W, H, Display::WHITE);
    disp.text(60, 60, "Touch test", 34, Display::BLACK, true);
    disp.text(60, 110, "Tap each target marker in turn.", 24, Display::BLACK);
    disp.text(60, 146, "Raw and mapped coordinates print to stdout.", 20,
              Display::GRAY);
    for (int i = 0; i < 5; ++i) drawTarget(disp, targets[i][0], targets[i][1]);
    disp.flushAll(true);

    Input input;
    input.open(disp.state());

    int next = 0;
    int taps = 0;
    time_t start = time(nullptr);
    std::printf("Touch test: tap the 5 markers (power button quits).\n");
    std::fflush(stdout);

    while (next < 5 && !g_quitFlag) {
        InputEvent ev = input.poll(1000);
        if (ev.kind == IE_KEY) {
            std::printf("Key %d\n", ev.key);
            std::fflush(stdout);
            if (ev.key == KEY_POWER) break;
            continue;
        }
        if (ev.kind != IE_TAP) {
            if (time(nullptr) - start > 300) break;
            continue;
        }
        ++taps;
        std::printf("Tap %d: raw=(%d,%d) mapped=(%d,%d)\n", taps, ev.rawX,
                    ev.rawY, ev.x, ev.y);
        std::fflush(stdout);

        // Mark the mapped position with a small black square.
        disp.fillRect(ev.x - 3, ev.y - 3, 6, 6, Display::BLACK);

        int dx = ev.x - targets[next][0];
        int dy = ev.y - targets[next][1];
        if (dx * dx + dy * dy <= 44 * 44) {
            std::printf("  hit target %d\n", next + 1);
            std::fflush(stdout);
            ++next;
        } else {
            std::printf("  expected target %d at (%d,%d)\n", next + 1,
                        targets[next][0], targets[next][1]);
            std::fflush(stdout);
        }
        disp.flushAll(false);
    }

    bool passed = next >= 5;
    disp.fillRect(0, H / 2 - 40, W, 80, Display::WHITE);
    disp.text(W / 2 - 80, H / 2 - 24, passed ? "PASS" : "DONE", 48,
              Display::BLACK, true);
    disp.flushAll(true);
    std::printf("Touch test %s (%d/5 targets)\n", passed ? "passed" : "ended",
                next);
    return passed ? 0 : 1;
#endif
}

// ---------------------------------------------------------------------------
// --render

int cmdRender(const Config &config, const std::string &root,
              const std::string &outPath, const std::string &fixturesDir,
              int64_t expandedDays) {
    AppState state;
    state.root = root;
    state.config = config;

    std::vector<Event> events;
    WeatherReport weather;
    bool calOk = false, weatherOk = false;
    std::string calStatus = "Offline", weatherStatus = "Offline";

    if (!fixturesDir.empty()) {
        std::string ics;
        if (readTextFile(fixturesDir + "/calendar.ics", ics)) {
            int64_t today = localTodayDays();
            time_t from = localMidnightUtc(today - 28);
            time_t to = localMidnightUtc(today + 84);
            events = parseICS(ics, from, to);
            calOk = true;
            calStatus = "ok";
        } else {
            calStatus = "No events";
        }

        std::string raw;
        if (readTextFile(fixturesDir + "/weather.json", raw)) {
            WeatherClient client;
            if (client.parseJson(raw, weather)) {
                weatherOk = true;
                weatherStatus = "ok";
            } else {
                weatherStatus = "bad weather JSON";
            }
        }
    } else {
        state.primeCache();
        DataSnapshot snap = state.snapshot();
        events = snap.events;
        weather = snap.weather;
        calOk = snap.calendarOk;
        weatherOk = snap.weatherOk;
        calStatus = snap.calendarStatus;
        weatherStatus = snap.weatherStatus;
    }

    state.setOfflineData(events, weather, calOk, weatherOk, calStatus,
                         weatherStatus);

    std::string reg, bold;
    findFonts(root, reg, bold);
    if (reg.empty()) {
        std::fprintf(stderr, "kobocal: warning: no font found; text disabled\n");
    }

    DisplayHost disp(layout::W, layout::H, reg, bold);
    UI ui(disp, state);
    if (expandedDays >= 0) ui.expandDay(expandedDays);
    ui.renderAndFlush(false);
    if (!disp.savePng(outPath)) {
        std::fprintf(stderr, "kobocal: cannot write %s\n", outPath.c_str());
        return 1;
    }
    std::printf("Rendered %s (%dx%d)\n", outPath.c_str(), layout::W, layout::H);
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    std::string root = kDefaultRoot;
    std::string configPath;
    std::string command;
    std::string renderPath;
    std::string fixturesDir;
    std::string nowStr;
    std::string wifiArg;
    int64_t expandedDays = -1;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 < argc) return argv[++i];
            return std::string();
        };
        if (a == "--root")
            root = next();
        else if (a == "--config")
            configPath = next();
        else if (a == "--check-config")
            command = "check-config";
        else if (a == "--device-info")
            command = "device-info";
        else if (a == "--touch-test")
            command = "touch-test";
        else if (a == "--list-calendars")
            command = "list-calendars";
        else if (a == "--fetch-once")
            command = "fetch-once";
        else if (a == "--wifi-power") {
            command = "wifi-power";
            wifiArg = next();
        } else if (a == "--render") {
            command = "render";
            renderPath = next();
        } else if (a == "--fixtures")
            fixturesDir = next();
        else if (a == "--now")
            nowStr = next();
        else if (a == "--expanded") {
            std::string d = next();
            int y = 0, mo = 0, dy = 0;
            if (std::sscanf(d.c_str(), "%d-%d-%d", &y, &mo, &dy) == 3)
                expandedDays = daysFromCivil(y, static_cast<unsigned>(mo),
                                             static_cast<unsigned>(dy));
        } else if (a == "--help" || a == "-h") {
            printUsage();
            return 0;
        } else {
            std::fprintf(stderr, "kobocal: unknown argument: %s\n", a.c_str());
            printUsage();
            return 2;
        }
    }

    if (configPath.empty()) configPath = root + "/config.yaml";

    if (command == "wifi-power") return cmdWifiPower(wifiArg);

    Config config;
    bool fileReadable = config.load(configPath);
    validateTimezone(config, root);
    setTimezone(config.timezone, root + "/zoneinfo");

    if (!nowStr.empty()) {
        time_t t = parseLocalDateTime(nowStr);
        if (t != static_cast<time_t>(-1))
            setNowOverride(t);
        else
            std::fprintf(stderr, "kobocal: bad --now value: %s\n",
                         nowStr.c_str());
    }

    if (command == "check-config")
        return cmdCheckConfig(config, fileReadable, configPath);
    if (command == "device-info") return cmdDeviceInfo();
    if (command == "touch-test") return cmdTouchTest(config, root);
    if (command == "list-calendars") return cmdListCalendars(config, root);
    if (command == "render")
        return cmdRender(config, root, renderPath, fixturesDir, expandedDays);

    // Default: run the on-device UI.
#ifdef HOST_BUILD
    if (command == "fetch-once") {
        std::fprintf(stderr,
                     "kobocal: --fetch-once requires the device build\n");
        return 1;
    }
    if (command.empty()) {
        std::fprintf(stderr,
                     "kobocal: the UI requires the device build; use --render\n");
        return 1;
    }
    return 1;
#else
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    // Seed random number generator for UID generation
    std::srand(static_cast<unsigned>(time(nullptr)));

    logInit(root + "/kobocal.log");
    long long tStart = monoMs();
    logMsg("kobocal starting (config problems: %zu, config=%s)", config.problems.size(),
           configPath.c_str());
    for (const auto &p : config.problems) logMsg("config problem: %s", p.c_str());

    AppState state;
    state.root = root;
    state.config = config;

    if (command == "fetch-once") {
        std::string summary;
        bool ok = state.fetchOnce(summary);
        std::fputs(summary.c_str(), stdout);
        return ok ? 0 : 1;
    }

    std::string reg, bold;
    findFonts(root, reg, bold);

    DisplayFBInk disp(layout::W, layout::H);
    if (!disp.init(config.display.rotation, reg, bold)) {
        logMsg("fatal: display init failed; rebooting to Nickel");
        rebootToNickel("display init failed");
    }
    long long tDisplay = monoMs();

    // Immediate visible proof that the app is alive, before any further init.
    showMessage(disp, "Starting calendar...", "Loading data...");
    long long tSplash = monoMs();

    Input input;
    if (!input.open(disp.state())) {
        logMsg("fatal: no input devices; rebooting to Nickel");
        showMessage(disp, "No touch input found", "Restarting...");
        sleep(1);
        rebootToNickel("no input devices");
    }
    long long tInput = monoMs();

    UI ui(disp, state);
    state.start();
    long long tWorker = monoMs();
    logMsg("startup timings: display=%lldms splash=%lldms input=%lldms "
           "worker=%lldms",
           tDisplay - tStart, tSplash - tDisplay, tInput - tSplash,
           tWorker - tInput);

    ui.run(input);
    logMsg("UI loop ended (quitFlag=%d)", g_quitFlag ? 1 : 0);
    state.stop();

    rebootToNickel(g_quitFlag ? "signal" : "exit requested");
    return 0;
#endif
}
