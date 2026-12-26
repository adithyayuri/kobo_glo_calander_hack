# kobocal — Calendar & Weather for Kobo Glo

A full-screen e-ink calendar and weather app for the **Kobo Glo (N613, "kraken")**.
It shows a two-week grid (7 × 2 days) with your events and daily weather, an
expanded day view with full weather details, an event creator, and a Wi-Fi
setup screen. The display is 1024 × 758 landscape, 8-bit grayscale, drawn with
FBInk.

**Only Apple calendars (iCloud CalDAV) are supported.** See
[Apple calendars only](#apple-calendars-only).

> **Use at your own risk.** This app stops Nickel, controls Wi-Fi, changes the
> frontlight, reboots the device, and writes to your iCloud calendar. It may
> cause data loss or device problems. See [License](#license).

## Photos from a Kobo Glo

Actual photos of kobocal running on a Kobo Glo (N613, "kraken"):

### Main two-week view

<img src="docs/images/device-main-view.webp" width="820" alt="Kobo Glo showing the kobocal two-week calendar and weather view">

### Expanded day view

<img src="docs/images/device-day-view.webp" width="820" alt="Kobo Glo showing the expanded day view with an event and detailed weather">

### Adding an event: on-screen keyboard

<img src="docs/images/device-event-keyboard.webp" width="820" alt="Kobo Glo showing the new event title screen with the on-screen keyboard">

### Adding an event: details

<img src="docs/images/device-event-details.webp" width="820" alt="Kobo Glo showing the new event details editor with date, start time, length, calendar and alert controls">

## Software renders

These are software renders produced by the host build (`--render` and the
same UI classes the device uses).

### Main view

<img src="docs/images/main-view.png" width="820" alt="Main two-week calendar view with weather">

- **Two-week grid** (7 columns × 2 rows). Each day shows its date, high/low
  temperature, precipitation summary, and event lines when
  `display.events_in_cell` is enabled. Today's cell is inverted.
- **Bottom left:** today's date and a status line (`Updated HH:MM`,
  `Offline, last HH:MM`, or `Config: N problems (tap)`).
- **Bottom middle:** current weather (temperature, condition, feels like,
  wind, humidity, sunrise/sunset). If weather is unavailable, a **Setup WiFi**
  button appears.
- **Bottom right:** **Prev** / **Next** move by week, **Today** returns to the
  current week, **Exit** closes the app and reboots back to Nickel (tap twice
  within 3 seconds; the button changes to "Tap again"). Three quick presses of
  the frontlight button also exit.

Tapping any day opens the expanded day view.

### Expanded day view

<img src="docs/images/expanded-day.png" width="820" alt="Expanded day view with event list and detailed weather">

- Left side: every event for that day (All day / start time, title, location).
- Right side: full weather detail for the day — condition, temperature and
  feels-like range, precipitation chance/amount, snow, wind, gusts, UV,
  sunrise and sunset.
- **+** opens the new-event editor; **X** closes the expanded view.
- The view returns to the current week automatically after
  `display.return_to_today_minutes` of inactivity.

### Adding an event

Tap **+** in the expanded day view, type a title on the on-screen keyboard,
press **OK**, then adjust the details and press **Save**.

<p>
<img src="docs/images/event-editor-title.png" width="49%" alt="On-screen keyboard for the event title">
<img src="docs/images/event-editor-details.png" width="49%" alt="Event details editor with date, start time, length, calendar and alert">
</p>

- **Title:** on-screen keyboard with Shift, symbols (`#+=`), Delete, Space,
  Cancel and OK. Tap the Title field in the details screen to edit it again.
- **Date:** `-7d`, `-1d`, `+1d`, `+7d` buttons.
- **Start:** `-1h`, `-15`, `+15`, `+1h` buttons (24h or 12h display follows
  `display.time_format`).
- **Length:** 15 min, 30 min, 45 min, 1 hour, 1.5 hours, 2 hours, 3 hours,
  4 hours, 8 hours, or All day.
- **Calendar:** cycles through your **writable** iCloud calendars. View-only
  shared calendars are not offered. The calendar list appears after the first
  calendar download.
- **Alert:** None, 15 min before, 30 min before, 1 hour before, 1 day before,
  or 2 days before.
- The event is uploaded to iCloud CalDAV by the background worker thread. A
  failure screen explains why and offers **Try again**, **Edit** or
  **Discard**. Retrying reuses the same event UID, so it will not create a
  duplicate.

### Wi-Fi setup

<img src="docs/images/wifi-setup.png" width="820" alt="Wi-Fi setup network list">

The **Setup WiFi** button is shown in the weather cell when weather data is
missing or the last fetch failed. The panel:

1. Brings up the Wi-Fi interface and scans for networks.
2. Lists networks (6 per page, with **More**, **Scan again** and **Back**).
3. Asks for the password for secured networks; open networks join directly.
4. Joins, renews DHCP, saves the SSID and password to the `wifi:` section of
   `config.yaml` so the link reconnects after a reboot, and triggers a data
   refresh.

Scanning and joining run in the background so **Back** always works. A Wi-Fi
watchdog in `start.sh` also keeps trying `wifi.sh` while the link is down.

### Offline / configuration problems

<img src="docs/images/offline.png" width="820" alt="Offline view with config problem indicator and Setup WiFi button">

- Weather and calendar data are cached under `.adds/kobocal/cache/`, so the
  app still shows the last good data offline (`Offline, last HH:MM`).
- Missing or invalid `config.yaml` fields never crash or hang the app. Every
  field falls back to its default, the status line shows
  `Config: N problems (tap)`, and tapping the date cell lists the problems.
- If iCloud credentials are not configured, the app still runs and shows
  weather; the calendar status reads `Set iCloud login in config.yaml`.

## Hardware requirements

| Requirement | Details |
| --- | --- |
| E-reader | **Kobo Glo (model N613, codename "kraken")**. 6" 1024 × 758 e-ink touchscreen, 8-bit grayscale. Other Kobo models have different screens, input devices or Wi-Fi hardware and are not supported. |
| Launch mechanism | [NickelMenu](https://github.com/pgaskin/NickelMenu) installed on the Kobo. The package adds a `.adds/nm/kobocal` menu entry ("Calendar"). |
| Wi-Fi | The Glo's built-in Wi-Fi (2.4 GHz; module `dhd`, interface `eth0`) for weather, calendar sync and event upload. Cached data works offline after the first successful fetch. |
| USB | A computer with a USB cable to copy the package to the Kobo's drive. |
| Apple account (calendar) | An Apple ID with two-factor authentication and an **app-specific password**. Required only for calendar sync and event creation; weather works without it. |
| Weather | No account or API key needed; uses [Open-Meteo](https://open-meteo.com/). |

## Installation

### What is in the package

`make package` produces `kobocal-kobo.zip`, which unpacks to the root of the
Kobo drive:

```
.adds/nm/kobocal              NickelMenu entry "Calendar"
.adds/kobocal/kobocal         the app (ARM binary)
.adds/kobocal/start.sh        launcher (stops Nickel, starts Wi-Fi, runs the app)
.adds/kobocal/wifi.sh         Wi-Fi bring-up helper
.adds/kobocal/config.example.yaml
.adds/kobocal/cacert.pem      CA bundle for HTTPS
.adds/kobocal/fonts/          DejaVuSans.ttf, DejaVuSans-Bold.ttf (+ license)
.adds/kobocal/zoneinfo/       IANA time zone database
.adds/kobocal/licenses/       third-party license texts
```

The zip never contains a `config.yaml`, so unpacking over an existing install
does not overwrite your settings or credentials.

### Steps

1. Install NickelMenu on the Kobo if it is not already installed (follow the
   instructions in the NickelMenu project).
2. Obtain `kobocal-kobo.zip` — either a build you made yourself
   (`make package`, see [Building from source](#building-from-source)) or the
   `kobocal-kobo.zip` asset on the repository's Releases page. Do not download
   GitHub's automatic **Source code (zip)** / **Source code (tar.gz)** links:
   those contain the repository source, not the installable Kobo package.
3. Connect the Kobo by USB. Open the exposed drive (the Kobo's
   `/mnt/onboard` partition, usually the only visible drive).
4. Copy `kobocal-kobo.zip` to the root of that drive and extract it **at the
   root**, so that the `.adds` folder in the archive merges with the drive's
   existing `.adds` folder. (On Windows, make sure hidden folders are visible
   so you can confirm `.adds/nm/kobocal` and `.adds/kobocal/kobocal` exist.)
5. Create the configuration file: copy
   `.adds/kobocal/config.example.yaml` to `.adds/kobocal/config.yaml` and edit
   it with your location, timezone and Apple account details (see
   [Configuration](#configuration)).
6. Safely eject the Kobo, unplug it and let Nickel restart. Tap **Calendar**
   in the main menu to launch kobocal.

### Launching, exiting and logs

- While kobocal runs, Nickel is stopped (otherwise it would keep the display
  and Wi-Fi). **Exit** (bottom-right button, tapped twice within 3 seconds) or
  **three quick presses of the frontlight button** close the app and reboot
  back to Nickel.
- `start.sh` reboots the device whenever kobocal exits, restarts it after a
  crash, and after 3 crashes within 10 minutes reboots back to Nickel. If the
  file `.adds/kobocal/dev_mode` exists, the launcher also auto-reboots after
  5 minutes as a development safety net.
- Logs for troubleshooting are in `.adds/kobocal/launch.log`,
  `.adds/kobocal/kobocal.log` and `.adds/kobocal/wifi.log`. Passwords are
  never written to them.

## Configuration (`config.yaml`)

Configuration lives at `.adds/kobocal/config.yaml` (next to the `kobocal`
binary). Copy `assets/config.example.yaml` as a starting point:

```yaml
location:
  name: "London"
  latitude: 51.5074          # decimal degrees, -90..90
  longitude: -0.1278         # decimal degrees, -180..180

timezone: "Europe/London"    # IANA time zone name

icloud:
  username: "you@example.com"
  app_password: "xxxx-xxxx-xxxx-xxxx"   # Apple app-specific password
  calendars: []              # display names; empty = all event calendars
  # calendars: ["Home", "Family"]

update:
  calendar_minutes: 15       # 5..1440
  weather_minutes: 60        # 15..1440

wifi:
  ssid: "MyWiFi"             # optional; can also be set from Setup WiFi
  password: "secret"         # optional

display:
  rotation: "cw"             # cw | ccw
  week_start: "sunday"       # sunday | monday
  temperature_unit: "celsius"  # celsius | fahrenheit
  time_format: "24h"         # 24h | 12h
  events_in_cell: true       # show event lines in the grid cells
  return_to_today_minutes: 5 # 0..240; 0 disables idle return
  full_refresh_hour: 3       # 0..23; daily full e-ink refresh hour
  frontlight: -1             # -1 = leave unchanged, 0..100
```

| Key | Type / values | Default | Notes |
| --- | --- | --- | --- |
| `location.name` | string | `""` | Informational; shown in `--check-config` |
| `location.latitude` | number −90..90 | — | Weather needs both coordinates |
| `location.longitude` | number −180..180 | — | |
| `timezone` | IANA name, e.g. `Europe/London` | `UTC` | `..` and leading `/` rejected |
| `icloud.username` | Apple ID e-mail | `""` | |
| `icloud.app_password` | app-specific password | `""` | Never printed or logged |
| `icloud.calendars` | list of display names | `[]` | Empty = all VEVENT calendars; exact names as shown in Apple Calendar / `--list-calendars` |
| `update.calendar_minutes` | integer 5..1440 | `15` | Calendar refresh interval |
| `update.weather_minutes` | integer 15..1440 | `60` | Weather refresh interval |
| `wifi.ssid` | string | `""` | Optional; used by `wifi.sh` and saved by Setup WiFi |
| `wifi.password` | string | `""` | Optional; never printed or logged |
| `display.rotation` | `cw` or `ccw` | `cw` | Screen rotation |
| `display.week_start` | `sunday` or `monday` | `sunday` | |
| `display.temperature_unit` | `celsius` or `fahrenheit` | `celsius` | |
| `display.time_format` | `24h` or `12h` | `24h` | |
| `display.events_in_cell` | boolean | `true` | Show event lines in the grid |
| `display.return_to_today_minutes` | integer 0..240 | `5` | 0 disables idle return |
| `display.full_refresh_hour` | integer 0..23 | `3` | Daily full refresh hour |
| `display.frontlight` | integer −1..100 | `-1` | −1 leaves it unchanged |

Booleans accept `true`/`false`, `yes`/`no` or `on`/`off`. Every field is
validated independently: a bad value falls back to its default and is reported
by `--check-config` and in the app; good fields are still used.

### Apple calendars only

The calendar backend speaks CalDAV to `https://caldav.icloud.com/` and creates
events with `PUT` requests. **Only Apple iCloud calendars are supported.**
Google Calendar, Outlook/Microsoft 365, Exchange, other CalDAV servers and
local `.ics` files are not supported. Only event calendars (VEVENT) are read;
Reminders (VTODO) are ignored. View-only shared iCloud calendars are detected
and are not offered in the event editor.

### iCloud app password

Two-factor authentication requires an app-specific password:

1. Sign in at <https://account.apple.com>.
2. Go to **Sign-In and Security → App-Specific Passwords**.
3. Create a password (for example named `kobocal`) and paste it into
   `icloud.app_password`.

Your normal Apple ID password will not work. The password is only sent to
`caldav.icloud.com` over verified HTTPS and is never written to logs or shown
in diagnostics.

## Diagnostics

All commands accept `--root DIR` (default `/mnt/onboard/.adds/kobocal`) and
`--config FILE` (default `<root>/config.yaml`).

| Command | What it does |
| --- | --- |
| `--check-config` | Validates and prints the effective config (never the password). Exits non-zero if there are problems. |
| `--device-info` | Kernel, glibc, time, FBInk screen/touch state, input devices. |
| `--touch-test` | Draws four corners and the centre, logs raw and mapped tap coordinates, exits 0 after 5/5 hits. |
| `--list-calendars` | Lists calendars visible to the iCloud account (display name, component support). |
| `--fetch-once` | Fetches weather and calendar once, prints a summary, exits. |
| `--wifi-power 0\|1` | Switches the Wi-Fi module power (used by `wifi.sh`). |
| `--render OUT.png [--fixtures DIR] [--now 2026-12-21T21:05] [--expanded YYYY-MM-DD]` | Renders one frame to a PNG using the host build. |

Logs go to `<root>/kobocal.log` (rotated at 512 KB, one old copy) and
`<root>/launch.log` (launcher steps, config check, start/exit codes); neither
contains passwords or event titles. Wi-Fi is retried by `wifi.sh` whenever the
link has been down for 2 minutes, at most once every 5 minutes; NTP is run
when the link comes up and once a day.

## Building from source

### Device (ARM) build

Requirements:

* The `arm-kobo-linux-gnueabihf` cross toolchain from
  [koxtoolchain](https://github.com/koreader/koxtoolchain) (glibc 2.15, kernel
  ≥ 2.6.33). Either download a prebuilt archive from the
  [koxtoolchain releases](https://github.com/koreader/koxtoolchain/releases)
  (for example `kobo.tar.zst`) and unpack it in `$HOME` so the toolchain ends
  up in `~/x-tools/arm-kobo-linux-gnueabihf`, or build it with
  `./gen-tc.sh kobo`. Add `~/x-tools/arm-kobo-linux-gnueabihf/bin` to `PATH`.
* The dependency sources are git submodules under `third_party/`, pinned to
  the commits listed below. Check them out after cloning:

  ```sh
  git submodule update --init --recursive
  ```
* Run the build from a directory path that contains no spaces. FBInk's
  bundled `i2c-tools` makefile does not quote paths with spaces (the CI
  workspace and the Docker image both satisfy this).

```sh
bash build/deps.sh           # pin-check and build static dependencies from third_party/
make                         # -> kobocal (device binary)
make package                 # -> kobocal-kobo.zip
```

`build/deps.sh` builds every dependency from its pinned submodule checkout
into `deps/` (headers and static libs) and `deps-build/` (build trees and
logs); both directories are ignored by git. The build uses the device flags
`-march=armv7-a -mtune=cortex-a8 -mfpu=neon -mfloat-abi=hard -mthumb`:

| Dependency | Version | Commit |
| --- | --- | --- |
| mbedTLS | 3.6.8 | `82e69999f91126589a28b70dd75b69fbcabe2711` |
| curl | 8.17.0 | `400fffa90f30c7a2dc762fa33009d24851bd2016` |
| libyaml | 0.2.5 | `2c891fc7a770e8ba2fec34fc6b545c672beb37e6` |
| expat | 2.7.3 | `4575e52f83e0d6d7bd24939eab8952bbc7bc358f` |
| libical | 3.0.20 | `57ce34025066935f356fd539e6deb7a7a9952618` |
| nlohmann/json | 3.12.0 | `55f93686c01528224f448c19128836e7df245f72` |
| FBInk | `bab62e9` | `bab62e96716ef978dab52048eb4d1c79a8eecfa7` |

FBInk is built with
`make staticlib CROSS_TC=arm-kobo-linux-gnueabihf KOBO=true MINIMAL=true DRAW=true IMAGE=true`.
`IMAGE=true` is **required**: without it `fbink_print_raw_data()` is a stub
returning `ENOSYS` and the app shows a black screen or stale pixels. Check
with `strings kobocal | grep "Image support"`: that message must not appear.
curl uses mbedTLS and the threaded resolver, HTTP(S) only. libical is built
with `-DSTATIC_ONLY=True`, no GLib bindings, no tests and without ICU.

The `Makefile` defaults assume that `arm-kobo-linux-gnueabihf-g++` and
`arm-kobo-linux-gnueabihf-strip` are on `PATH`, and that `build/deps.sh` put
its output in `deps/` (FBInk headers and library in `deps/fbink`). Override
`CXX`, `STRIP`, `FBINK` or `DEPS` on the command line or through the
environment if your toolchain or dependency tree lives elsewhere.

A self-contained `build/Dockerfile` (Ubuntu + the same pinned toolchain) can
also build the package; check out the submodules first:

```sh
docker build -f build/Dockerfile -t kobocal-build .
docker create --name kobocal-out kobocal-build
docker cp kobocal-out:/src/kobocal-kobo.zip .
docker rm kobocal-out
```

Link line: FBInk, curl, mbedTLS, libyaml, libical and expat are static;
`-static-libstdc++ -static-libgcc`; glibc stays dynamic (static glibc breaks
DNS resolution). Verify with:

```sh
arm-kobo-linux-gnueabihf-readelf -h -A -d -V kobocal
```

Expected: `ARM`, EABI5, hard-float (`Tag_ABI_VFP_args: VFP registers`),
`Tag_CPU_arch: v7`, NEON, `NEEDED` only `libpthread`, `librt`, `libm`,
`libc`, `ld-linux-armhf`, and no `GLIBC_` version above 2.15.

### GitHub Actions

The workflow in `.github/workflows/build.yml` runs automatically on pushes to
`main`, pull requests and manual runs:

* **Kobo Glo ARM package** — checks out the submodules recursively, downloads
  the pinned prebuilt koxtoolchain release `kobo.tar.zst` (SHA-256 verified)
  and caches it under `~/x-tools`, caches the compiled dependencies keyed on
  the submodule commits, builds `kobocal` and `kobocal-kobo.zip`, checks the
  ELF flags and that no `GLIBC_` version above 2.15 is required, and uploads
  `kobocal-kobo.zip` as a downloadable artifact. No Docker image is needed.
* **Host build, tests and renders** — builds `kobocal-host` on Ubuntu from the
  same submodules, runs `make host-tests` and renders the fixture screens.

Pushing a tag (for example `v1.0.0` or `1.0.0`) also creates a GitHub Release
with `kobocal-kobo.zip` attached (or updates the asset if the release already
exists). GitHub additionally shows automatic **Source code (zip)** and
**Source code (tar.gz)** links on every release; those are generated by GitHub
and cannot be removed, so use the `kobocal-kobo.zip` asset instead.

### Host build, tests and fixtures

The host build (`make host`) compiles the same sources with `-DHOST_BUILD` and
`src/host_stubs.cpp` in place of FBInk, curl and input devices. It needs a
C++17 compiler, the system `expat` and `ical` libraries
(`sudo apt install g++ libexpat1-dev libical-dev` on Debian/Ubuntu), the
nlohmann/json header and the stb headers from FBInk. Check out the submodules
and run the dependency script in native mode; it stages the headers in
`deps/` (and builds the native libraries, which the host build does not
link):

```sh
git submodule update --init --recursive
CROSS_TC=native bash build/deps.sh   # pin-check, stage headers, build native libs
make host                            # -> kobocal-host
make host-tests                      # builds and runs tests/test_host.cpp (177 checks)
sh tests/render_fixtures.sh          # writes tests/out*.png
```

Rendering the fixture screens also needs the DejaVu fonts installed (for
example `fonts-dejavu-core` on Debian/Ubuntu); the binary falls back to
`/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf`.

Fixture directory format for `--render`:

* `calendar.ics` — a normal iCalendar file (any VCALENDAR with VEVENTs;
  recurrence rules, EXDATE, RECURRENCE-ID and moved/cancelled instances are
  handled the same way as live data).
* `weather.json` — Open-Meteo `forecast` response shape with `current` and
  `daily` blocks.
* `--config` points at a YAML config; `--now` sets the local wall-clock time
  used for "today" (format `YYYY-MM-DDTHH:MM`, no time zone suffix).

`tests/gen_weather_fixture.py` regenerates `tests/fixtures/weather.json`.
`tests/fixtures/` holds `calendar.ics` (all-day multi-day, timed, weekly
`COUNT`, emoji, long title), `weather.json` (40 days with nulls, snow, rain,
ice and thunderstorm codes) and `config.yaml` (London; safe to commit, not a
real password).

The host tests cover config validation (missing file, broken YAML, every
field out of range, unknown keys, `..` in timezone), date math (Sunday and
Monday week starts, year rollover, leap day, both DST transitions), layout
hit rectangles tiling the screen with no overlap, ICS recurrence/override
cases, weather parsing and labels, and model cell contents for both week
starts and week navigation.

## Repository layout

```
src/         C++17 sources (UI, model, config, CalDAV, iCal, weather, ...)
third_party/ pinned dependency submodules (mbedTLS, curl, expat, libical,
             libyaml, nlohmann/json, FBInk) built by build/deps.sh
scripts/     start.sh (NickelMenu launcher) and wifi.sh (Wi-Fi helper)
assets/      fonts/ and licenses/, cacert.pem, config.example.yaml, nm_kobocal
tests/       test_host.cpp, fixtures/, render_fixtures.sh, gen_weather_fixture.py
build/       deps.sh (pinned dependency build), Dockerfile, package.sh
.github/     workflows/build.yml (CI: ARM package, host tests, tagged releases)
docs/images/ device photos and software renders of the UI used in this README
Makefile     device, host, host-tests and package targets
```

## How it works (short)

* `Display` is the only drawing interface (`fillRect`, `text`, `measure`,
  `flush`); UI code never calls FBInk. `DisplayFbink` renders into an 8-bit
  grayscale `Framebuffer` and blits it with `fbink_print_raw_data` +
  `fbink_refresh_rect`; `DisplayHost` writes the same framebuffer to a PNG
  (stb_truetype + stb_image_write). Fonts are DejaVu Sans regular/bold from
  `<root>/fonts/`.
* `AppState` owns the config, caches and one background worker thread. The
  worker fetches calendar and weather on their intervals, uploads queued
  events, re-runs `wifi.sh` when the link is down, runs NTP, and never blocks
  the UI. Data is cached atomically under `<root>/cache/calendar.json` and
  `<root>/cache/weather.json` (keyed by account / location+unit).
* Calendar: CalDAV discovery starts at `https://caldav.icloud.com/`, walks
  principal → calendar home → collections (depth 1), keeps VEVENT collections
  matching the configured display names, then fetches each with a time-range
  REPORT. Recurrence is expanded with libical into the 2-week window (plus
  the expanded day), with moved, cancelled and `EXDATE`/`RDATE` overrides
  applied, capped at 2000 instances and 200 characters per title. New events
  are uploaded with `PUT` and VALARM alerts (up to 2).
* Weather: Open-Meteo forecast (`current` + daily fields), converted to °C/°F
  at display time; rain/snow/ice labels are derived from weather code and
  snowfall/ice codes.
* Input: evdev devices grabbed via `EVIOCGRAB`, mapped with FBInk's
  rotation/touch quirks. Light button toggles the frontlight (three presses
  within 3 s are an emergency exit); Power is logged and ignored.

## License

kobocal's own source code is released under the terms in [LICENSE](LICENSE): a
permissive MIT-style license that lets you use, copy, modify and redistribute
the code, **with an added clause forbidding use of the code for AI/ML training
or evaluation**, and with **no warranty and no liability** — use at your own
risk.

Bundled third-party components and their licenses are in
`assets/licenses/` and `assets/fonts/LICENSE-DejaVu.txt`:

* FBInk — GPL-3.0 (`assets/licenses/FBInk-LICENSE.txt`)
* curl — curl license (`assets/licenses/curl-COPYING.txt`)
* mbedTLS — Apache-2.0 (`assets/licenses/mbedtls-LICENSE.txt`)
* libyaml — MIT (`assets/licenses/libyaml-License.txt`)
* libical — MPL-2.0 / LGPL-2.1 (`assets/licenses/libical-LICENSE.txt`)
* expat — MIT (`assets/licenses/expat-COPYING.txt`)
* nlohmann/json — MIT (`assets/licenses/nlohmann-json-LICENSE.MIT.txt`)
* stb — MIT / Unlicense (`assets/licenses/stb-LICENSE.txt`)
* DejaVu Sans fonts — Bitstream Vera / DejaVu license
  (`assets/fonts/LICENSE-DejaVu.txt`)

Because FBInk (statically linked into the binary) is GPL-3.0, redistributing
the compiled `kobocal` binary to others must comply with GPL-3.0 for FBInk;
keeping it for your own device is unaffected.
