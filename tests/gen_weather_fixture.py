#!/usr/bin/env python3
"""Writes tests/fixtures/weather.json in the Open-Meteo response shape."""
import json
import os
from datetime import date, timedelta

here = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(here, "fixtures", "weather.json")

start = date(2026, 12, 7)
days = [start + timedelta(days=i) for i in range(40)]

codes = [0, 1, 2, 3, 45, 51, 61, 63, 66, 71, 73, 77, 80, 85, 95, 99]
precip = ["time", "weather_code", "temperature_2m_max", "temperature_2m_min",
          "apparent_temperature_max", "apparent_temperature_min",
          "precipitation_probability_max", "precipitation_sum",
          "snowfall_sum", "wind_speed_10m_max", "wind_gusts_10m_max",
          "uv_index_max", "sunrise", "sunset"]

daily = {k: [] for k in precip}
for i, d in enumerate(days):
    code = codes[i % len(codes)]
    tmax = -2 + (i % 9)
    tmin = tmax - 6
    snow = 1.5 if code in (71, 73, 77, 85) else 0.0
    daily["time"].append(d.isoformat())
    daily["weather_code"].append(code)
    daily["temperature_2m_max"].append(tmax)
    daily["temperature_2m_min"].append(tmin)
    daily["apparent_temperature_max"].append(tmax - 2)
    daily["apparent_temperature_min"].append(tmin - 2)
    daily["precipitation_probability_max"].append((i * 17) % 101)
    daily["precipitation_sum"].append(0.0 if snow else round((i * 7) % 10 * 0.3, 1))
    daily["snowfall_sum"].append(snow)
    daily["wind_speed_10m_max"].append(8 + i % 20)
    daily["wind_gusts_10m_max"].append(20 + i % 30)
    daily["uv_index_max"].append(round((i % 5) * 0.6, 1))
    daily["sunrise"].append(d.isoformat() + "T08:02")
    daily["sunset"].append(d.isoformat() + "T15:54")

data = {
    "latitude": 51.5,
    "longitude": -0.12,
    "timezone": "Europe/London",
    "current": {
        "time": "2026-12-21T21:00",
        "temperature_2m": -3.4,
        "apparent_temperature": -7.1,
        "relative_humidity_2m": 82,
        "weather_code": 71,
        "wind_speed_10m": 11.2,
        "wind_direction_10m": 245,
    },
    "daily": daily,
}
with open(out, "w", encoding="utf-8") as f:
    json.dump(data, f)
print("wrote", out)
