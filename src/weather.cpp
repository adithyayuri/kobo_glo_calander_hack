#include "weather.h"

#include "timeutil.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <nlohmann/json.hpp>

using nlohmann::json;

namespace {

void getDouble(const json &obj, const char *key, bool &has, double &value) {
    if (!obj.is_object()) return;
    auto it = obj.find(key);
    if (it == obj.end() || it->is_null() || !it->is_number()) return;
    value = it->get<double>();
    has = true;
}

double asNum(const json &v, bool &has) {
    if (v.is_number()) {
        has = true;
        return v.get<double>();
    }
    has = false;
    return 0;
}

// "2026-12-21" -> local midnight (UTC timestamp)
time_t parseDate(const std::string &s) {
    if (s.size() < 10) return 0;
    int y = std::atoi(s.substr(0, 4).c_str());
    unsigned m = static_cast<unsigned>(std::atoi(s.substr(5, 2).c_str()));
    unsigned d = static_cast<unsigned>(std::atoi(s.substr(8, 2).c_str()));
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
    return localMidnightUtc(daysFromCivil(y, m, d));
}

// "2026-12-21T07:30" -> "07:30"
std::string parseClock(const std::string &s) {
    size_t t = s.find('T');
    if (t == std::string::npos || t + 6 > s.size()) return std::string();
    return s.substr(t + 1, 5);
}

template <typename Fn>
void eachDaily(const json &daily, const char *key,
               std::vector<DayForecast> &days, Fn fn) {
    auto it = daily.find(key);
    if (it == daily.end() || !it->is_array()) return;
    const json &arr = *it;
    size_t n = arr.size() < days.size() ? arr.size() : days.size();
    for (size_t i = 0; i < n; ++i) fn(days[i], arr[i]);
}

} // namespace

const DayForecast *WeatherReport::forecastFor(time_t localDayStart) const {
    for (const auto &d : days) {
        if (d.date == localDayStart) return &d;
    }
    return nullptr;
}

const char *WeatherClient::codeToText(int code) {
    switch (code) {
    case 0:
        return "Clear";
    case 1:
        return "Mainly clear";
    case 2:
        return "Partly cloudy";
    case 3:
        return "Overcast";
    case 45:
    case 48:
        return "Fog";
    case 51:
    case 53:
    case 55:
        return "Drizzle";
    case 56:
    case 57:
        return "Freezing drizzle";
    case 61:
    case 63:
    case 65:
        return "Rain";
    case 66:
    case 67:
        return "Freezing rain";
    case 71:
    case 73:
    case 75:
        return "Snow";
    case 77:
        return "Snow grains";
    case 80:
    case 81:
    case 82:
        return "Showers";
    case 85:
    case 86:
        return "Snow showers";
    case 95:
        return "Thunderstorm";
    case 96:
    case 99:
        return "Thunderstorm, hail";
    default:
        return "Unknown";
    }
}

const char *WeatherClient::precipLabel(int code, double snowSum) {
    if (code == 56 || code == 57 || code == 66 || code == 67) return "Ice";
    if (code == 71 || code == 73 || code == 75 || code == 77 || code == 85 ||
        code == 86 || snowSum > 0)
        return "Snow";
    if (code >= 51 && code <= 99) return "Rain";
    return nullptr;
}

bool WeatherClient::fetchRaw(const Config &config, HttpClient &http,
                             std::string &body, std::string &err) {
    if (!config.locationSet()) {
        err = "Set location in config.yaml";
        return false;
    }

    char url[768];
    std::snprintf(
        url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast?"
        "latitude=%.4f&longitude=%.4f&timezone=%s&temperature_unit=%s&"
        "forecast_days=16&past_days=14"
        "&daily=weather_code,temperature_2m_max,temperature_2m_min,"
        "apparent_temperature_max,apparent_temperature_min,"
        "precipitation_probability_max,precipitation_sum,snowfall_sum,"
        "wind_speed_10m_max,wind_gusts_10m_max,uv_index_max,sunrise,sunset"
        "&current=temperature_2m,apparent_temperature,relative_humidity_2m,"
        "weather_code,wind_speed_10m,wind_direction_10m",
        config.location.latitude, config.location.longitude,
        config.timezone.c_str(), config.display.temperature_unit.c_str());

    HttpResponse resp = http.request("GET", url);
    if (!resp.error.empty()) {
        err = resp.error;
        return false;
    }
    if (!resp.ok()) {
        err = "HTTP " + std::to_string(resp.status);
        return false;
    }
    body = resp.body;
    return true;
}

bool WeatherClient::parseJson(const std::string &body, WeatherReport &out) {
    json j = json::parse(body, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;

    WeatherReport report;
    report.valid = true;
    report.fetched = nowUtc();

    if (j.contains("current") && j["current"].is_object()) {
        const json &cur = j["current"];
        getDouble(cur, "temperature_2m", report.hasTemp, report.temperature);
        getDouble(cur, "apparent_temperature", report.hasFeels,
                  report.feelsLike);
        getDouble(cur, "relative_humidity_2m", report.hasHumidity,
                  report.humidity);
        getDouble(cur, "wind_speed_10m", report.hasWind, report.windSpeed);
        getDouble(cur, "wind_direction_10m", report.hasWindDir,
                  report.windDir);
        if (cur.contains("weather_code") && cur["weather_code"].is_number()) {
            report.code = cur["weather_code"].get<int>();
            report.hasCode = true;
        }
    }

    if (j.contains("daily") && j["daily"].is_object()) {
        const json &daily = j["daily"];
        auto timeIt = daily.find("time");
        if (timeIt != daily.end() && timeIt->is_array()) {
            for (const auto &v : *timeIt) {
                DayForecast d;
                if (v.is_string()) d.date = parseDate(v.get<std::string>());
                report.days.push_back(d);
            }
        }

        eachDaily(daily, "weather_code", report.days,
                  [](DayForecast &d, const json &v) {
                      if (v.is_number()) {
                          d.code = v.get<int>();
                          d.hasCode = true;
                      }
                  });
        eachDaily(daily, "temperature_2m_max", report.days,
                  [](DayForecast &d, const json &v) { d.tmax = asNum(v, d.hasTmax); });
        eachDaily(daily, "temperature_2m_min", report.days,
                  [](DayForecast &d, const json &v) { d.tmin = asNum(v, d.hasTmin); });
        eachDaily(daily, "apparent_temperature_max", report.days,
                  [](DayForecast &d, const json &v) {
                      d.feelsMax = asNum(v, d.hasFeelsMax);
                  });
        eachDaily(daily, "apparent_temperature_min", report.days,
                  [](DayForecast &d, const json &v) {
                      d.feelsMin = asNum(v, d.hasFeelsMin);
                  });
        eachDaily(daily, "precipitation_probability_max", report.days,
                  [](DayForecast &d, const json &v) {
                      d.precipProb = asNum(v, d.hasPrecipProb);
                  });
        eachDaily(daily, "precipitation_sum", report.days,
                  [](DayForecast &d, const json &v) {
                      d.precipSum = asNum(v, d.hasPrecipSum);
                  });
        eachDaily(daily, "snowfall_sum", report.days,
                  [](DayForecast &d, const json &v) {
                      d.snowSum = asNum(v, d.hasSnow);
                  });
        eachDaily(daily, "wind_speed_10m_max", report.days,
                  [](DayForecast &d, const json &v) {
                      d.windMax = asNum(v, d.hasWind);
                  });
        eachDaily(daily, "wind_gusts_10m_max", report.days,
                  [](DayForecast &d, const json &v) {
                      d.gustMax = asNum(v, d.hasGust);
                  });
        eachDaily(daily, "uv_index_max", report.days,
                  [](DayForecast &d, const json &v) { d.uv = asNum(v, d.hasUv); });
        eachDaily(daily, "sunrise", report.days,
                  [](DayForecast &d, const json &v) {
                      if (v.is_string())
                          d.sunrise = parseClock(v.get<std::string>());
                  });
        eachDaily(daily, "sunset", report.days,
                  [](DayForecast &d, const json &v) {
                      if (v.is_string())
                          d.sunset = parseClock(v.get<std::string>());
                  });
    }

    out = report;
    return true;
}

bool WeatherClient::fetch(const Config &config, HttpClient &http,
                          WeatherReport &out) {
    std::string body, err;
    if (!fetchRaw(config, http, body, err)) {
        out.error = err;
        return false;
    }
    if (!parseJson(body, out)) {
        out.error = "bad weather JSON";
        return false;
    }
    return true;
}
