#ifndef APP_STATE_H
#define APP_STATE_H

#include "config.h"
#include "event.h"
#include "http.h"
#include "weather.h"
#include "caldav.h"

#include <atomic>
#include <cstdint>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct DataSnapshot {
    std::vector<Event> events;
    WeatherReport weather;
    time_t calendarFetched = 0;
    time_t weatherFetched = 0;
    bool calendarOk = false;
    bool weatherOk = false;
    std::string calendarStatus;
    std::string weatherStatus;
    // Discovered calendars (for event creation)
    std::vector<CalendarInfo> calendars;
};

// Owns the configuration and the background fetch worker (spec section 6:
// one worker thread, immutable snapshot under a mutex, UI never blocks).
class AppState {
public:
    AppState();
    ~AppState();

    bool loadConfig(const std::string &path);
    void start();
    void stop();

    // Loads cached data without starting the network worker (used by --render).
    void primeCache();

    DataSnapshot snapshot() const;

    // Increments whenever cached or fetched data/status changes, so the UI
    // can redraw without polling every field.
    uint32_t version() const { return version_.load(); }

    // Diagnostics: run one fetch synchronously and describe the result.
    bool fetchOnce(std::string &summary);

    // Host renderer / tests: install fixture data without the network worker.
    void setOfflineData(const std::vector<Event> &events,
                        const WeatherReport &weather, bool calendarOk,
                        bool weatherOk, const std::string &calendarStatus,
                        const std::string &weatherStatus);

    // Fetch again as soon as possible (after Wi-Fi setup or a new event).
    void requestRefresh() { refresh_ = true; }

    Config config;
    std::string root = "/mnt/onboard/.adds/kobocal";

    int frontlight = -1;

    // WiFi management (calls wifi.sh via safe fork/exec per kobo_wifi_guide.md)
    int runWifi(const char* action, int timeoutSec);
    bool wifiUp(int timeoutSec = 180);
    bool wifiDown(int timeoutSec = 60);
    bool wifiStatus(std::string &ipOut);
    bool wifiRenew(int timeoutSec = 90);
    bool wifiSaveConfig(const std::string &ssid, const std::string &password);

    // Event creation. The worker thread uploads it; the UI polls saveState().
    enum class SaveState { Idle, Pending, Ok, Failed };
    void queueEvent(const Event &event, const std::string &calendarUrl);
    SaveState saveState(std::string &err) const;

private:
    void workerLoop();
    void uploadPending(HttpClient &http, bool up);
    void fetchCalendar(HttpClient &http);
    void fetchWeather(HttpClient &http);
    void publishCalendar(const std::vector<Event> &events, bool ok,
                         const std::string &status);
    void publishCalendarWithCalendars(const std::vector<Event> &events, bool ok,
                                      const std::string &status,
                                      const std::vector<CalendarInfo> &calendars);
    void publishWeather(const WeatherReport &weather, bool ok,
                        const std::string &status);

    void loadCache();
    void saveCalendarCache();
    void saveWeatherCache();

    mutable std::mutex mtx_;
    DataSnapshot data_;
    std::string weatherRaw_;
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> refresh_{false};
    std::atomic<bool> savePending_{false};
    SaveState saveState_ = SaveState::Idle; // guarded by mtx_
    std::string saveError_, saveUrl_;
    Event saveEvent_;
    std::atomic<uint32_t> version_{1};
};

#endif // APP_STATE_H
