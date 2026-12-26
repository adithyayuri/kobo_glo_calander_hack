#ifndef WEATHER_H
#define WEATHER_H

#include "config.h"
#include "http.h"

#include <ctime>
#include <string>
#include <vector>

struct DayForecast {
    time_t date = 0; // local midnight of the day (UTC timestamp)
    bool hasCode = false;
    int code = 0;
    bool hasTmin = false, hasTmax = false;
    double tmin = 0, tmax = 0;
    bool hasFeelsMin = false, hasFeelsMax = false;
    double feelsMin = 0, feelsMax = 0;
    bool hasPrecipProb = false;
    double precipProb = 0;
    bool hasPrecipSum = false, hasSnow = false;
    double precipSum = 0, snowSum = 0;
    bool hasWind = false, hasGust = false;
    double windMax = 0, gustMax = 0;
    bool hasUv = false;
    double uv = 0;
    std::string sunrise; // "07:30"
    std::string sunset;
};

struct WeatherReport {
    bool valid = false;
    time_t fetched = 0;
    bool hasTemp = false, hasFeels = false, hasHumidity = false;
    double temperature = 0, feelsLike = 0, humidity = 0;
    bool hasCode = false;
    int code = 0;
    bool hasWind = false, hasWindDir = false;
    double windSpeed = 0, windDir = 0;
    std::vector<DayForecast> days;
    std::string error;

    const DayForecast *forecastFor(time_t localDayStart) const;
};

class WeatherClient {
public:
    // Fetches Open-Meteo data for the configured location. Returns false and
    // sets out.error on failure; out is only replaced on success.
    bool fetch(const Config &config, HttpClient &http, WeatherReport &out);

    // Split form, used by the cache: raw body in, parsed report out.
    bool fetchRaw(const Config &config, HttpClient &http, std::string &body,
                  std::string &err);
    bool parseJson(const std::string &body, WeatherReport &out);

    static const char *codeToText(int code);
    // "Rain"/"Snow"/"Ice", or nullptr when there is no precipitation signal.
    static const char *precipLabel(int code, double snowSum);
};

#endif // WEATHER_H
