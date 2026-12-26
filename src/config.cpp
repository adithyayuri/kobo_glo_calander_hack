#include "config.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {

std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Remove a trailing comment, honouring simple quoting.
std::string stripComment(const std::string &s) {
    bool inq = false;
    char q = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (inq) {
            if (c == q) inq = false;
        } else if (c == '"' || c == '\'') {
            inq = true;
            q = c;
        } else if (c == '#') {
            return s.substr(0, i);
        }
    }
    return s;
}

std::string unquote(const std::string &s) {
    if (s.size() >= 2) {
        char a = s.front();
        char b = s.back();
        if ((a == '"' && b == '"') || (a == '\'' && b == '\''))
            return s.substr(1, s.size() - 2);
    }
    return s;
}

bool parseInt(const std::string &v, int &out) {
    if (v.empty()) return false;
    char *end = nullptr;
    errno = 0;
    long n = std::strtol(v.c_str(), &end, 10);
    if (errno != 0 || end == v.c_str() || *end != '\0') return false;
    out = static_cast<int>(n);
    return true;
}

bool parseDouble(const std::string &v, double &out) {
    if (v.empty()) return false;
    char *end = nullptr;
    errno = 0;
    double d = std::strtod(v.c_str(), &end);
    if (errno != 0 || end == v.c_str() || *end != '\0') return false;
    if (!std::isfinite(d)) return false;
    out = d;
    return true;
}

bool parseBool(const std::string &v, bool &out) {
    if (v == "true" || v == "True" || v == "yes" || v == "on") {
        out = true;
        return true;
    }
    if (v == "false" || v == "False" || v == "no" || v == "off") {
        out = false;
        return true;
    }
    return false;
}

// Split an inline list "[a, b, c]" into items. Returns false if not a list.
bool parseInlineList(const std::string &v, std::vector<std::string> &out) {
    std::string s = trim(v);
    if (s.size() < 2 || s.front() != '[' || s.back() != ']') return false;
    std::string inner = s.substr(1, s.size() - 2);
    std::string item;
    bool inq = false;
    char q = 0;
    for (size_t i = 0; i < inner.size(); ++i) {
        char c = inner[i];
        if (inq) {
            if (c == q) inq = false;
            item += c;
        } else if (c == '"' || c == '\'') {
            inq = true;
            q = c;
            item += c;
        } else if (c == ',') {
            std::string t = unquote(trim(item));
            if (!t.empty()) out.push_back(t);
            item.clear();
        } else {
            item += c;
        }
    }
    std::string t = unquote(trim(item));
    if (!t.empty()) out.push_back(t);
    return true;
}

std::string lineTag(int lineno) {
    return "line " + std::to_string(lineno) + ": ";
}

} // namespace

Config Config::defaults() {
    return Config();
}

bool Config::load(const std::string &path) {
    *this = Config(); // defaults
    problems.clear();
    warnings.clear();
    loaded = false;

    std::ifstream f(path.c_str());
    if (!f.is_open()) {
        problems.push_back("config.yaml not found (" + path + "), using defaults");
        return false;
    }
    loaded = true;

    std::string line;
    std::string section;
    bool listOpen = false;
    int lineno = 0;
    bool haveLat = false, haveLon = false;

    while (std::getline(f, line)) {
        ++lineno;

        // Strip CR (files may come from Windows/FAT).
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
            line.pop_back();

        std::string noComment = stripComment(line);
        std::string t = trim(noComment);
        if (t.empty()) continue;

        int indent = 0;
        for (char c : noComment) {
            if (c == ' ') {
                ++indent;
            } else if (c == '\t') {
                indent += 2;
            } else {
                break;
            }
        }

        // Block list item: "  - value"
        if (t[0] == '-' && listOpen) {
            std::string item = unquote(trim(t.substr(1)));
            if (!item.empty()) icloud.calendars.push_back(item);
            continue;
        }
        listOpen = false;

        // Split "key: value" on the first unquoted colon.
        size_t colon = std::string::npos;
        bool inq = false;
        char q = 0;
        for (size_t i = 0; i < t.size(); ++i) {
            char c = t[i];
            if (inq) {
                if (c == q) inq = false;
            } else if (c == '"' || c == '\'') {
                inq = true;
                q = c;
            } else if (c == ':') {
                colon = i;
                break;
            }
        }
        if (colon == std::string::npos) {
            warnings.push_back(lineTag(lineno) + "cannot parse, ignoring");
            continue;
        }

        std::string key = trim(t.substr(0, colon));
        std::string val = trim(t.substr(colon + 1));

        if (indent == 0) {
            section = key;
            if (key == "timezone") {
                std::string z = unquote(val);
                if (z.empty() || z.find("..") != std::string::npos ||
                    z.front() == '/') {
                    problems.push_back(lineTag(lineno) +
                                       "invalid timezone, using UTC");
                    timezone = "UTC";
                } else {
                    timezone = z;
                }
            } else if (key == "location" || key == "icloud" ||
                       key == "update" || key == "display" || key == "wifi") {
                if (!val.empty())
                    warnings.push_back(lineTag(lineno) + "'" + key +
                                       "' is a section, value ignored");
            } else {
                warnings.push_back(lineTag(lineno) + "unknown key '" + key +
                                   "', ignoring");
            }
            continue;
        }

        if (section == "location") {
            if (key == "name") {
                location.name = unquote(val);
            } else if (key == "latitude") {
                double d;
                if (!parseDouble(val, d)) {
                    problems.push_back(lineTag(lineno) +
                                       "latitude is not a number, using 0");
                } else if (d < -90.0 || d > 90.0) {
                    problems.push_back(lineTag(lineno) +
                                       "latitude out of range, using 0");
                } else {
                    location.latitude = d;
                    haveLat = true;
                }
            } else if (key == "longitude") {
                double d;
                if (!parseDouble(val, d)) {
                    problems.push_back(lineTag(lineno) +
                                       "longitude is not a number, using 0");
                } else if (d < -180.0 || d > 180.0) {
                    problems.push_back(lineTag(lineno) +
                                       "longitude out of range, using 0");
                } else {
                    location.longitude = d;
                    haveLon = true;
                }
            } else {
                warnings.push_back(lineTag(lineno) + "unknown key 'location." +
                                   key + "', ignoring");
            }
        } else if (section == "icloud") {
            if (key == "username") {
                icloud.username = unquote(val);
            } else if (key == "app_password") {
                icloud.app_password = unquote(val);
            } else if (key == "calendars") {
                icloud.calendars.clear();
                if (val.empty()) {
                    listOpen = true;
                } else if (!parseInlineList(val, icloud.calendars)) {
                    problems.push_back(lineTag(lineno) +
                                       "calendars is not a list, using all");
                }
            } else {
                warnings.push_back(lineTag(lineno) + "unknown key 'icloud." +
                                   key + "', ignoring");
            }
        } else if (section == "update") {
            if (key == "calendar_minutes") {
                int n;
                if (!parseInt(val, n)) {
                    problems.push_back(lineTag(lineno) +
                                       "calendar_minutes is not an integer");
                } else if (n < 5 || n > 1440) {
                    problems.push_back(lineTag(lineno) +
                                       "calendar_minutes out of range (5..1440)");
                } else {
                    update.calendar_minutes = n;
                }
            } else if (key == "weather_minutes") {
                int n;
                if (!parseInt(val, n)) {
                    problems.push_back(lineTag(lineno) +
                                       "weather_minutes is not an integer");
                } else if (n < 15 || n > 1440) {
                    problems.push_back(lineTag(lineno) +
                                       "weather_minutes out of range (15..1440)");
                } else {
                    update.weather_minutes = n;
                }
            } else {
                warnings.push_back(lineTag(lineno) + "unknown key 'update." +
                                   key + "', ignoring");
            }
        } else if (section == "wifi") {
            if (key == "ssid") {
                wifi.ssid = unquote(val);
            } else if (key == "password") {
                wifi.password = unquote(val);
            } else {
                warnings.push_back(lineTag(lineno) + "unknown key 'wifi." +
                                   key + "', ignoring");
            }
        } else if (section == "display") {
            if (key == "rotation") {
                std::string v = unquote(val);
                if (v == "cw" || v == "ccw") {
                    display.rotation = v;
                } else {
                    problems.push_back(lineTag(lineno) +
                                       "rotation must be cw or ccw");
                }
            } else if (key == "week_start") {
                std::string v = unquote(val);
                if (v == "sunday" || v == "monday") {
                    display.week_start = v;
                } else {
                    problems.push_back(lineTag(lineno) +
                                       "week_start must be sunday or monday");
                }
            } else if (key == "temperature_unit") {
                std::string v = unquote(val);
                if (v == "celsius" || v == "fahrenheit") {
                    display.temperature_unit = v;
                } else {
                    problems.push_back(lineTag(lineno) +
                                       "temperature_unit must be celsius or "
                                       "fahrenheit");
                }
            } else if (key == "time_format") {
                std::string v = unquote(val);
                if (v == "24h" || v == "12h") {
                    display.time_format = v;
                } else {
                    problems.push_back(lineTag(lineno) +
                                       "time_format must be 24h or 12h");
                }
            } else if (key == "events_in_cell") {
                bool b;
                if (parseBool(val, b)) {
                    display.events_in_cell = b;
                } else {
                    problems.push_back(lineTag(lineno) +
                                       "events_in_cell must be true or false");
                }
            } else if (key == "return_to_today_minutes") {
                int n;
                if (!parseInt(val, n)) {
                    problems.push_back(lineTag(lineno) +
                                       "return_to_today_minutes is not an "
                                       "integer");
                } else if (n < 0 || n > 240) {
                    problems.push_back(lineTag(lineno) +
                                       "return_to_today_minutes out of range "
                                       "(0..240)");
                } else {
                    display.return_to_today_minutes = n;
                }
            } else if (key == "full_refresh_hour") {
                int n;
                if (!parseInt(val, n)) {
                    problems.push_back(lineTag(lineno) +
                                       "full_refresh_hour is not an integer");
                } else if (n < 0 || n > 23) {
                    problems.push_back(lineTag(lineno) +
                                       "full_refresh_hour out of range (0..23)");
                } else {
                    display.full_refresh_hour = n;
                }
            } else if (key == "frontlight") {
                int n;
                if (!parseInt(val, n)) {
                    problems.push_back(lineTag(lineno) +
                                       "frontlight is not an integer");
                } else if (n < -1 || n > 100) {
                    problems.push_back(lineTag(lineno) +
                                       "frontlight out of range (-1..100)");
                } else {
                    display.frontlight = n;
                }
            } else {
                warnings.push_back(lineTag(lineno) + "unknown key 'display." +
                                   key + "', ignoring");
            }
        } else {
            warnings.push_back(lineTag(lineno) + "unknown section '" + section +
                               "', ignoring");
        }
    }

    location.set = haveLat && haveLon;
    if (!location.set)
        problems.push_back("Set location in config.yaml (weather off)");
    if (!calendarSet())
        problems.push_back("Set iCloud login in config.yaml (calendar off)");

    return true;
}
