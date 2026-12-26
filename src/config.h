#ifndef CONFIG_H
#define CONFIG_H

#include <string>
#include <vector>

// config.yaml (spec section 4). Every field has a default; a bad field falls
// back to its default and records a problem, good fields are kept.

struct Config {
    struct Location {
        std::string name;
        double latitude = 0.0;
        double longitude = 0.0;
        bool set = false; // both latitude and longitude were supplied
    } location;

    std::string timezone = "UTC";

    struct ICloud {
        std::string username;
        std::string app_password;
        std::vector<std::string> calendars;
    } icloud;

    struct Update {
        int calendar_minutes = 15;
        int weather_minutes = 60;
    } update;

    struct Display {
        std::string rotation = "cw";            // cw | ccw
        std::string week_start = "sunday";      // sunday | monday
        std::string temperature_unit = "celsius";
        std::string time_format = "24h";
        bool events_in_cell = true;
        int return_to_today_minutes = 5;
        int full_refresh_hour = 3;
        int frontlight = -1;
    } display;

    struct Wifi {
        std::string ssid;
        std::string password;
    } wifi;

    std::vector<std::string> problems; // errors, with line numbers
    std::vector<std::string> warnings; // unknown keys, typos
    bool loaded = false;

    static Config defaults();

    // Parses the file. Always leaves a usable config (defaults for bad fields).
    // Returns false only when the file could not be read at all.
    bool load(const std::string &path);

    bool locationSet() const { return location.set; }
    bool calendarSet() const {
        return !icloud.username.empty() && !icloud.app_password.empty();
    }
    bool wifiSet() const {
        return !wifi.ssid.empty() && !wifi.password.empty();
    }
};

#endif // CONFIG_H
