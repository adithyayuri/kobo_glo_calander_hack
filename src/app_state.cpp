#include "app_state.h"

#include "caldav.h"
#include "device.h"
#include "log.h"
#include "model.h"
#include "timeutil.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unistd.h>

#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>

#include <nlohmann/json.hpp>

using nlohmann::json;

namespace {

bool ensureDir(const std::string &path) {
    if (path.empty()) return false;
    if (mkdir(path.c_str(), 0777) == 0) return true;
    return errno == EEXIST;
}

bool readFile(const std::string &path, std::string &out) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f.is_open()) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

// Write temp, fsync, rename (spec section 6).
bool writeFileAtomic(const std::string &path, const std::string &data) {
    std::string tmp = path + ".tmp";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    size_t wrote = std::fwrite(data.data(), 1, data.size(), f);
    std::fflush(f);
    fsync(fileno(f));
    std::fclose(f);
    if (wrote != data.size()) {
        std::remove(tmp.c_str());
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

std::string weatherKey(const Config &c) {
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%.4f,%.4f,%s", c.location.latitude,
                  c.location.longitude, c.display.temperature_unit.c_str());
    return buf;
}

// Link state from sysfs. Use INTERFACE env (default eth0 for Glo).
// Missing interface = offline (not online).
bool networkLikelyUp() {
    const char *iface = std::getenv("INTERFACE");
    if (!iface) iface = "eth0";  // Glo default
    char path[64];
    std::snprintf(path, sizeof(path), "/sys/class/net/%s/carrier", iface);
    FILE *f = std::fopen(path, "r");
    if (!f) {
        logMsg("networkLikelyUp: interface %s not found, offline", iface);
        return false;
    }
    char buf[16] = {0};
    bool ok = std::fgets(buf, sizeof(buf), f) != nullptr && buf[0] == '1';
    std::fclose(f);
    logMsg("networkLikelyUp: %s carrier=%s -> %s", iface, buf[0] ? "1" : "0", ok ? "up" : "down");
    return ok;
}

} // namespace

AppState::AppState() = default;

AppState::~AppState() { stop(); }

bool AppState::loadConfig(const std::string &path) {
    bool ok = config.load(path);
    frontlight = config.display.frontlight;
    if (frontlight >= 0) setFrontlight(frontlight);
    return ok;
}

DataSnapshot AppState::snapshot() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return data_;
}

void AppState::publishCalendar(const std::vector<Event> &events, bool ok,
                               const std::string &status) {
    publishCalendarWithCalendars(events, ok, status, {});
}

void AppState::publishCalendarWithCalendars(const std::vector<Event> &events, bool ok,
                                            const std::string &status,
                                            const std::vector<CalendarInfo> &calendars) {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        if (ok) {
            data_.events = events;
            data_.calendarFetched = nowUtc();
            data_.calendars = calendars;
        }
        data_.calendarOk = ok;
        data_.calendarStatus = status;
    }
    version_.fetch_add(1);
    saveCalendarCache();
}

void AppState::publishWeather(const WeatherReport &weather, bool ok,
                              const std::string &status) {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        if (ok) data_.weather = weather;
        data_.weatherOk = ok;
        data_.weatherFetched = nowUtc();
        data_.weatherStatus = status;
    }
    version_.fetch_add(1);
    saveWeatherCache();
}

void AppState::fetchCalendar(HttpClient &http) {
    std::vector<Event> events;
    std::string status;
    bool ok = false;

    std::vector<CalendarInfo> discoveredCalendars;

    if (!config.calendarSet()) {
        status = "Set iCloud login in config.yaml";
    } else {
        CalDAVClient dav(config, http);
        std::vector<CalendarInfo> calendars;
        std::string err;
        if (!dav.discover(calendars, err)) {
            status = err.empty() ? "calendar discovery failed" : err;
        } else {
            status = err; // may carry a "Calendar not found" warning
            int64_t today = localTodayDays();
            bool monday = config.display.week_start == "monday";
            int64_t week = startOfWeekDays(today, monday);
            time_t from = localMidnightUtc(week - 28);
            time_t to = localMidnightUtc(week + 84);

            bool anyOk = false;
            std::string firstErr;
            for (const auto &cal : calendars) {
                std::string e;
                if (dav.fetchEvents(cal.url, from, to, events, e)) {
                    anyOk = true;
                    discoveredCalendars.push_back(cal);
                } else if (firstErr.empty()) {
                    firstErr = e;
                }
            }
            if (anyOk) {
                ok = true;
            } else {
                status = firstErr.empty() ? "calendar fetch failed" : firstErr;
            }
        }
    } // end else config.calendarSet()

    // discoveredCalendars is in scope here (declared in outer scope)
    publishCalendarWithCalendars(events, ok, status, discoveredCalendars);
}

void AppState::fetchWeather(HttpClient &http) {
    if (!config.locationSet()) {
        publishWeather(WeatherReport(), false, "Set location in config.yaml");
        return;
    }

    WeatherClient client;
    std::string body, err;
    if (!client.fetchRaw(config, http, body, err)) {
        publishWeather(WeatherReport(), false, err);
        return;
    }

    WeatherReport report;
    if (!client.parseJson(body, report)) {
        publishWeather(WeatherReport(), false, "bad weather JSON");
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mtx_);
        weatherRaw_ = body;
    }
    publishWeather(report, true, std::string());
}

void AppState::workerLoop() {
    logMsg("workerLoop: entered");
    HttpClient http;
    logMsg("workerLoop: HttpClient created");
    http.setCaBundle(root + "/cacert.pem");
    logMsg("workerLoop: CaBundle set");
    http.setAbortFlag(&running_);
    logMsg("workerLoop: AbortFlag set");
    if (config.calendarSet()) {
        logMsg("workerLoop: setting calendar credentials");
        http.setCredentials(config.icloud.username, config.icloud.app_password);
        logMsg("workerLoop: calendar credentials set");
    }

    time_t nextCalendar = 0;
    time_t nextWeather = 0;
    time_t downSince = 0;
    time_t lastWifiRun = 0;
    time_t lastNtp = 0;
    bool wasUp = false;
    bool firstIteration = true;

    logMsg("worker: started");
    try {
        while (running_) {
        time_t now = nowUtc();
        if (refresh_.exchange(false)) nextCalendar = nextWeather = 0;
        bool up = networkLikelyUp();
        logMsg("worker: loop up=%d firstIter=%d wasUp=%d downSince=%ld nextCal=%ld nextWea=%ld",
               up, firstIteration ? 1 : 0, wasUp ? 1 : 0,
               downSince, nextCalendar, nextWeather);

        if (up) {
            if (downSince > 0) {
                logMsg("network link up after %ld seconds", now - downSince);
            }
            downSince = 0;
            if (wasUp == false || lastNtp == 0 || now - lastNtp >= 24 * 3600) {
                logMsg("network up: syncing clock with NTP");
                int rc = std::system(
                    "timeout -t 15 ntpd -q -n -p pool.ntp.org >/dev/null 2>&1"
                    " || timeout 15 ntpd -q -n -p pool.ntp.org "
                    ">/dev/null 2>&1");
                logMsg("ntp: rc=%d", rc);
                // failed: try again in 5 minutes, not in 24 hours
                lastNtp = rc == 0 ? now : now - 24 * 3600 + 300;
            }
            if (wasUp == false || firstIteration) {
                nextCalendar = 0; // link just came up: refresh now
                nextWeather = 0;
                firstIteration = false;
            }
        } else {
            if (downSince == 0) downSince = now;
            // Link down: re-run wifi.sh immediately on first iteration,
            // then at most once per 5 minutes after 2 minutes down.
            bool shouldRunWifi = false;
            if (firstIteration) {
                shouldRunWifi = true;
                firstIteration = false;
            } else if (now - downSince >= 120 &&
                       (lastWifiRun == 0 || now - lastWifiRun >= 300)) {
                shouldRunWifi = true;
            }
            if (shouldRunWifi) {
                lastWifiRun = now;
                logMsg("wifi link down (%lds): running wifi.sh", now - downSince);
                int rc = std::system(
                    "(/mnt/onboard/.adds/kobocal/wifi.sh >> /mnt/onboard/.adds/kobocal/kobocal.log 2>&1 &)");
                (void)rc;
            }
        }
        wasUp = up;

        uploadPending(http, up);

        if (up) {
            if (config.calendarSet() && nextCalendar <= now) {
                logMsg("fetching calendar...");
                fetchCalendar(http);
                std::string st;
                {
                    std::lock_guard<std::mutex> lock(mtx_);
                    st = data_.calendarStatus;
                }
                logMsg("calendar fetch done: %s", st.c_str());
                bool calOk = snapshot().calendarOk;
                if (st == "iCloud login failed")
                    nextCalendar = now + 30 * 60; // no retry for 30 minutes
                else
                    nextCalendar =
                        now + (calOk ? config.update.calendar_minutes * 60 : 60);
            }
            if (config.locationSet() && nextWeather <= now) {
                logMsg("fetching weather...");
                fetchWeather(http);
                std::string st;
                {
                    std::lock_guard<std::mutex> lock(mtx_);
                    st = data_.weatherStatus;
                }
                logMsg("weather fetch done: %s", st.c_str());
                nextWeather = now + (snapshot().weatherOk
                                         ? config.update.weather_minutes * 60 : 60);
            }
        }

        // Sleep in slices so stop() stays responsive.
        for (int i = 0; i < 50 && running_ && !savePending_ && !refresh_; ++i)
            usleep(100 * 1000);
    }
    } catch (const std::exception &e) {
        logMsg("workerLoop: EXCEPTION: %s", e.what());
    } catch (...) {
        logMsg("workerLoop: UNKNOWN EXCEPTION");
    }
}

void AppState::start() {
    if (running_) return;
    loadCache();
    running_ = true;
    logMsg("AppState::start: creating worker thread");
    try {
        worker_ = std::thread(&AppState::workerLoop, this);
        logMsg("AppState::start: worker thread created, id=%lu", (unsigned long)worker_.native_handle());
    } catch (const std::exception &e) {
        logMsg("AppState::start: EXCEPTION creating thread: %s", e.what());
    } catch (...) {
        logMsg("AppState::start: UNKNOWN EXCEPTION creating thread");
    }
    // Give the worker thread a moment to start and log
    usleep(100 * 1000);
}

void AppState::primeCache() { loadCache(); }

void AppState::setOfflineData(const std::vector<Event> &events,
                              const WeatherReport &weather, bool calendarOk,
                              bool weatherOk, const std::string &calendarStatus,
                              const std::string &weatherStatus) {
    std::lock_guard<std::mutex> lock(mtx_);
    data_.events = events;
    if (weatherOk) data_.weather = weather;
    data_.calendarOk = calendarOk;
    data_.weatherOk = weatherOk;
    data_.calendarFetched = calendarOk ? nowUtc() : 0;
    data_.weatherFetched = weatherOk ? nowUtc() : 0;
    data_.calendarStatus = calendarStatus;
    data_.weatherStatus = weatherStatus;
    version_.fetch_add(1);
}

void AppState::stop() {
    running_ = false;
    // Never let a slow DNS/HTTP/NTP call hold up Exit or reboot: the worker
    // checks running_ (curl aborts via the progress callback) and the process
    // is about to reboot or exit anyway.
    if (worker_.joinable()) worker_.detach();
}

void AppState::loadCache() {
    std::string cacheDir = root + "/cache";

    // Calendar cache, discarded when the account changed.
    std::string text;
    if (readFile(cacheDir + "/calendar.json", text)) {
        json j = json::parse(text, nullptr, false);
        if (!j.is_discarded() && j.is_object()) {
            std::string account = j.value("account", std::string());
            if (account == config.icloud.username && j.contains("events") &&
                j["events"].is_array()) {
                std::vector<Event> events;
                for (const auto &e : j["events"]) {
                    if (!e.is_object()) continue;
                    Event ev;
                    ev.uid = e.value("uid", std::string());
                    ev.summary = e.value("summary", std::string());
                    ev.location = e.value("location", std::string());
                    ev.start = static_cast<time_t>(e.value("start", (long long)0));
                    ev.end = static_cast<time_t>(e.value("end", (long long)0));
                    ev.allDay = e.value("allDay", false);
                    events.push_back(ev);
                }
                std::lock_guard<std::mutex> lock(mtx_);
                data_.events = events;
                data_.calendarOk = true;
                data_.calendarFetched =
                    static_cast<time_t>(j.value("fetched", (long long)0));
                data_.calendarStatus = "cached";
            }
        }
    }

    // Weather cache, discarded when location or unit changed.
    text.clear();
    if (readFile(cacheDir + "/weather.json", text)) {
        json j = json::parse(text, nullptr, false);
        if (!j.is_discarded() && j.is_object()) {
            if (j.value("key", std::string()) == weatherKey(config)) {
                std::string raw = j.value("raw", std::string());
                WeatherClient client;
                WeatherReport report;
                if (!raw.empty() && client.parseJson(raw, report)) {
                    std::lock_guard<std::mutex> lock(mtx_);
                    data_.weather = report;
                    data_.weatherOk = true;
                    data_.weatherFetched =
                        static_cast<time_t>(j.value("fetched", (long long)0));
                    data_.weatherStatus = "cached";
                    weatherRaw_ = raw;
                }
            }
        }
    }
}

void AppState::saveCalendarCache() {
    std::string cacheDir = root + "/cache";
    if (!ensureDir(cacheDir)) return;

    DataSnapshot snap = snapshot();
    json j;
    j["account"] = config.icloud.username;
    j["fetched"] = static_cast<long long>(snap.calendarFetched);
    json arr = json::array();
    for (const auto &e : snap.events) {
        json o;
        o["uid"] = e.uid;
        o["summary"] = e.summary;
        o["location"] = e.location;
        o["start"] = static_cast<long long>(e.start);
        o["end"] = static_cast<long long>(e.end);
        o["allDay"] = e.allDay;
        arr.push_back(o);
    }
    j["events"] = arr;

    writeFileAtomic(cacheDir + "/calendar.json", j.dump());
}

void AppState::saveWeatherCache() {
    std::string cacheDir = root + "/cache";
    if (!ensureDir(cacheDir)) return;

    std::string raw;
    time_t fetched = 0;
    {
        std::lock_guard<std::mutex> lock(mtx_);
        raw = weatherRaw_;
        fetched = data_.weatherFetched;
    }
    if (raw.empty()) return;

    json j;
    j["key"] = weatherKey(config);
    j["fetched"] = static_cast<long long>(fetched);
    j["raw"] = raw;
    writeFileAtomic(cacheDir + "/weather.json", j.dump());
}

bool AppState::fetchOnce(std::string &summary) {
    HttpClient http;
    http.setCaBundle(root + "/cacert.pem");
    if (config.calendarSet())
        http.setCredentials(config.icloud.username, config.icloud.app_password);

    std::ostringstream out;
    bool allOk = true;

    if (!config.locationSet()) {
        out << "Weather: no location set\n";
        allOk = false;
    } else {
        WeatherClient client;
        WeatherReport report;
        if (client.fetch(config, http, report)) {
            out << "Weather: ";
            if (report.hasTemp)
                out << report.temperature << " "
                    << (config.display.temperature_unit == "fahrenheit" ? "F"
                                                                        : "C");
            else
                out << "?";
            if (report.hasCode) out << ", " << client.codeToText(report.code);
            out << "\n";
            out << "  days: " << report.days.size() << "\n";
        } else {
            out << "Weather failed: " << report.error << "\n";
            allOk = false;
        }
    }

    if (!config.calendarSet()) {
        out << "Calendar: no iCloud login set\n";
        allOk = false;
    } else {
        CalDAVClient dav(config, http);
        std::vector<CalendarInfo> calendars;
        std::string err;
        if (!dav.discover(calendars, err)) {
            out << "Calendar discovery failed: " << err << "\n";
            allOk = false;
        } else {
            out << "Calendars: " << calendars.size() << "\n";
            for (const auto &c : calendars)
                out << "  - " << c.displayName << "\n";

            int64_t today = localTodayDays();
            int64_t week = startOfWeekDays(today, false);
            time_t from = localMidnightUtc(week - 28);
            time_t to = localMidnightUtc(week + 84);
            std::vector<Event> events;
            std::string e;
            bool ok = false;
            for (const auto &c : calendars) {
                if (dav.fetchEvents(c.url, from, to, events, e)) ok = true;
            }
            out << "Events in window: " << events.size() << "\n";
            for (size_t i = 0; i < events.size() && i < 10; ++i) {
                out << "  " << formatICalUTC(events[i].start) << " "
                    << events[i].summary << "\n";
            }
            if (!ok) allOk = false;
        }
    }

    summary = out.str();
    return allOk;
}

// runWifi - safe execution of wifi.sh from a multi-threaded app (per kobo_wifi_guide.md)
// Returns: wifi.sh exit code, -1 on spawn error, -2 on timeout
int AppState::runWifi(const char* action, int timeoutSec) {
    long maxfd = sysconf(_SC_OPEN_MAX);
    if (maxfd < 0 || maxfd > 4096) maxfd = 4096;
    const std::string logPath = root + "/wifi.log";
    const std::string script = root + "/wifi.sh";
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        // Child: only async-signal-safe calls
        setpgid(0, 0);
        sigset_t none; sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        signal(SIGPIPE, SIG_DFL); signal(SIGCHLD, SIG_DFL);
        int in  = open("/dev/null", O_RDONLY);
        int log = open(logPath.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (log < 0) log = open("/dev/null", O_WRONLY);
        dup2(in, 0); dup2(log, 1); dup2(log, 2);
        for (int fd = 3; fd < maxfd; ++fd) close(fd);
        execl("/bin/sh", "sh", script.c_str(), action, (char*)nullptr);
        _exit(127);
    }
    // Parent: wait with timeout
    struct timespec start; clock_gettime(CLOCK_MONOTONIC, &start);
    for (;;) {
        int st = 0;
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        if (r < 0 && errno != EINTR) return -1;
        struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec - start.tv_sec > timeoutSec) {
            kill(-pid, SIGKILL); waitpid(pid, &st, 0);
            return -2;
        }
        usleep(200000);
    }
}

bool AppState::wifiUp(int timeoutSec) {
    logMsg("wifi: bringing up (action=up, timeout=%ds)", timeoutSec);
    int rc = runWifi("up", timeoutSec);
    logMsg("wifi: up exit=%d", rc);
    return rc == 0;
}

bool AppState::wifiDown(int timeoutSec) {
    logMsg("wifi: bringing down (action=down, timeout=%ds)", timeoutSec);
    int rc = runWifi("down", timeoutSec);
    logMsg("wifi: down exit=%d", rc);
    return rc == 0;
}

bool AppState::wifiStatus(std::string &ipOut) {
    logMsg("wifi: checking status");
    int rc = runWifi("status", 30);
    logMsg("wifi: status exit=%d", rc);
    if (rc != 0) return false;
    // Parse IP from wifi.log
    std::string logPath = root + "/wifi.log";
    FILE *fp = fopen(logPath.c_str(), "r");
    if (!fp) return false;
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, "ip=yes")) {
            // Try to get IP from ifconfig
            FILE *ifc = popen("ifconfig eth0 2>/dev/null", "r");
            if (ifc) {
                char buf[256];
                while (fgets(buf, sizeof(buf), ifc)) {
                    char *pos = strstr(buf, "inet addr:");
                    if (pos) {
                        pos += 10;
                        char *end = strchr(pos, ' ');
                        if (end) *end = '\0';
                        ipOut = pos;
                        pclose(ifc);
                        fclose(fp);
                        return true;
                    }
                }
                pclose(ifc);
            }
        }
    }
    fclose(fp);
    return false;
}

bool AppState::wifiRenew(int timeoutSec) {
    logMsg("wifi: renewing DHCP (action=renew, timeout=%ds)", timeoutSec);
    int rc = runWifi("renew", timeoutSec);
    logMsg("wifi: renew exit=%d", rc);
    return rc == 0;
}

bool AppState::wifiSaveConfig(const std::string &ssid, const std::string &password) {
    // Read existing config
    std::string configPath = root + "/config.yaml";
    std::string content;
    if (!readFile(configPath, content)) return false;

    // Replace or add wifi section
    std::string newContent;
    bool inWifi = false;
    bool wifiWritten = false;
    std::istringstream iss(content);
    std::string line;
    while (std::getline(iss, line)) {
        std::string trimmed = line;
        // Trim leading spaces
        size_t first = trimmed.find_first_not_of(" \t");
        if (first != std::string::npos) {
            trimmed = trimmed.substr(first);
        }

        if (trimmed.rfind("wifi:", 0) == 0) {
            inWifi = true;
            if (!wifiWritten) {
                newContent += "wifi:\n";
                newContent += "  ssid: \"" + ssid + "\"\n";
                newContent += "  password: \"" + password + "\"\n";
                wifiWritten = true;
            }
            continue;
        }

        if (inWifi) {
            if (!line.empty() && line[0] != ' ' && line[0] != '\t') {
                inWifi = false;
            } else {
                continue; // Skip old wifi config lines
            }
        }

        if (!inWifi) {
            newContent += line + "\n";
        }
    }

    if (!wifiWritten) {
        // Add wifi section at end
        if (!newContent.empty() && newContent.back() != '\n') newContent += "\n";
        newContent += "wifi:\n";
        newContent += "  ssid: \"" + ssid + "\"\n";
        newContent += "  password: \"" + password + "\"\n";
    }

    return writeFileAtomic(configPath, newContent);
}

void AppState::queueEvent(const Event &event, const std::string &calendarUrl) {
    std::lock_guard<std::mutex> lock(mtx_);
    saveEvent_ = event;
    saveUrl_ = calendarUrl;
    saveError_.clear();
    saveState_ = SaveState::Pending;
    savePending_ = true;
}

AppState::SaveState AppState::saveState(std::string &err) const {
    std::lock_guard<std::mutex> lock(mtx_);
    err = saveError_;
    return saveState_;
}

// Worker thread only, so curl is never used from two threads at once.
void AppState::uploadPending(HttpClient &http, bool up) {
    if (!savePending_.exchange(false)) return;
    Event event;
    std::string url, uid, err;
    {
        std::lock_guard<std::mutex> lock(mtx_);
        event = saveEvent_;
        url = saveUrl_;
    }
    bool ok = false;
    if (!up) {
        err = "No Wi-Fi connection";
    } else {
        CalDAVClient dav(config, http);
        ok = dav.createEvent(url, event, uid, err);
    }
    logMsg("event upload: %s", ok ? "ok" : err.c_str());
    {
        std::lock_guard<std::mutex> lock(mtx_);
        saveState_ = ok ? SaveState::Ok : SaveState::Failed;
        saveError_ = err;
    }
    if (ok) refresh_ = true;
}
