# Weather

The **Weather** app shows the current weather and the week's forecast, fetched over Wi-Fi
from a web service. Decided with the user 2026-12-07 (`docs/decisions.md`); built in the
simulator 2026-12-08, untested on hardware.

| Part | File |
|---|---|
| HTTPS GET client (event driven, on `hal_net_*`) | `firmware/os/http.c` |
| Forecast model, the services' addresses and parsers | `firmware/os/wx.c` |
| The built-in cities' coordinates | `firmware/os/wx_city.c` |
| Getting a forecast: service, key, place, caching, the card's copy | `firmware/os/weather.c` |
| The app, its Preferences dialog, the condition pictures | `firmware/apps/weather/` |
| The simulator's fake servers | `sim/weather_fake.c` |
| Tests | `tests/unit/test_{http,wx}.c`, `tests/ui/weather.txt` |

## Services

The user chooses one in **Preferences** (Weather ▸ Options, or Settings ▸ App
Settings ▸ Weather). The first time Weather opens it asks: MET Norway, US NWS, or More...
(Preferences).

| Service | Key | Covers | Requests | Data licence |
|---|---|---|---|---|
| **MET Norway** (`api.met.no`, Locationforecast 2.0 compact) | none | the world | one; ~40 KB, hourly then 6-hourly for ~9 days; in Norway also MetAlerts (`metalerts/2.0/current.json?lat&lon&lang=en`) | NLOD 2.0 and CC BY 4.0: credit "Data from MET Norway" (shown under the forecast) |
| **US National Weather Service** (`api.weather.gov`) | none | the US | `/points/LAT,LON` (the forecast office and the place's name), its `/forecast` (12-hour periods, ~13 KB), its `/forecast/hourly` (156 hours, ~160 KB), `/alerts/active?point=LAT,LON` | public domain |
| **OpenWeatherMap** (`api.openweathermap.org`, `/data/2.5/weather` + `/forecast`) | the user's | the world | two (now; 5 days in 3-hour steps) | ODbL, the user's own agreement with OpenWeather; credit "Weather data provided by OpenWeather" |
| **Pirate Weather** (`api.pirateweather.net`, `/forecast/KEY/LAT,LON`) | the user's | the world | one (`exclude=minutely`: days, 48 hours, alerts) | the user's own agreement |

- **A place outside the US with the NWS chosen:** `/points` answers 404, so the forecast
  is asked of MET Norway instead and the status line says "Outside the US: forecast from
  MET Norway".
- **Keys** are typed in Preferences and kept in the device settings (`wx.key.owm`,
  `wx.key.pirate`) as plain text, like Wi-Fi passwords. Almanac ships no key of its own.
  A key the service refuses (401/403) shows "The service refused the key"; the last
  forecast for that place stays.
- **Who is asking:** every request sends `User-Agent: Almanac/0.1 (CONTACT)`
  (`HTTP_USER_AGENT` in `os/http.h`), as MET Norway's and the NWS's terms ask (a name and
  a way to reach the maker). CONTACT is the CMake option `PDA_HTTP_CONTACT` (the maker's
  site or support address); unset, only `Almanac/0.1` is sent. MET Norway may block a
  client it cannot contact, so a release build must set it.
- **Credits** shown under the forecast: "Data from MET Norway" (MET's suggested wording),
  "Data: US National Weather Service", "Weather data provided by OpenWeather" (their
  FAQ's wording; their link and logo are not shown), "Data: Pirate Weather".
- **Volume:** MET Norway asks for a special agreement above 20 requests/second from all
  installations together, and suggests a caching proxy for apps; Almanac calls it
  directly (low volume). To decide before selling: `docs/licensing.md`.
- **MET Norway's terms on caching:** a forecast is not asked for again before its
  `Expires` time, except by Refresh more than a minute after the last request; every
  request for a place already held sends `If-Modified-Since` (304: the copy is kept with
  the new expiry). Coordinates are sent with 4 decimals at most.
- Opening Weather asks for a new forecast when the one shown is older than 30 minutes (or
  MET Norway's has expired); otherwise only Refresh does.
- **The hourly forecast and the alerts are extras:** asked after the forecast, and if
  asking fails the forecast is shown without them. MetAlerts is asked only for a place in
  Norway (`wx_in_norway`: its eastern border, generously, and Svalbard), as it covers
  nothing else. OpenWeatherMap's 2.5 API has no alerts.

## Location

1. **The GPS module's position**, when it is in, has a fix, and Preferences ▸ "Use the
   GPS module" is on (default on). Weather asks for the GPS while it is open
   (`gps_want`). The popup shows "Here: NAME" with the name the service gives the place
   (NWS: its nearest town; OpenWeatherMap: its city; MET Norway and Pirate Weather give
   none: "Here (GPS)").
2. Otherwise **the default city**: Preferences ▸ City, "Home city" (the device's time
   zone, Settings ▸ Time zone) unless another city is chosen (`wx.city`, a zone id).
3. The popup above the forecast shows **another city for now**; the next time Weather
   opens it is back to 1 or 2.

The cities are the time-zone list's (`os/tz.c`), each with coordinates in
`os/wx_city.c` (to about 0.01°; a zone named after a country uses its capital: Kolkata ▸
New Delhi, Shanghai ▸ Beijing). `tests/unit/test_wx.c` fails if a city is added to the
time zones without coordinates. UTC has no city: with the device on UTC and no city
chosen, Weather asks for a city in Preferences.

## The screen

- The place popup and **Refresh**.
- **Now:** a picture of the weather (moon at night), the temperature, today's high and
  low, the condition, wind (mph with °F, km/h with °C) and humidity when the service
  gives them.
- **Seven days** (six with OpenWeatherMap's 5-day forecast): day, picture, condition,
  chance of rain when 10 % or more, high / low. Rows grow taller on a bigger screen.
- **Status:** "Getting the forecast...", an error, the outside-the-US note, or "Updated
  10:00 am"; and the service's credit line.
- A forecast is shown only under its own place: after a failed request for another
  place the screen says "No forecast for NAME yet." with the error below.
- **Alerts:** when one is in force (not yet ended), the status line shows it in reverse
  ("Alert: Winter Storm Warning", "+1" for more; red for severe and extreme ones, yellow
  for the rest, in color). Tapping it (or Forecast ▸ Weather Alerts) shows each one: its
  name, until when, how severe, where, and its text (the description, then what to do;
  the services' wrapped lines joined, up to 900 characters). The four most severe are
  kept. NWS tests and cancellations are not shown. MET Norway names them "Snow, yellow
  level"; their levels are mapped yellow ▸ moderate, orange ▸ severe, red ▸ extreme.
- **Hours:** tapping a day (or Forecast ▸ Hourly Forecast, for today) shows its hours in
  two columns: time, picture (moon at night), temperature, and the chance of rain (or MET
  Norway's amount, as it gives no chances); `<` `>` go to the other days. The steps are
  what the service gives: hourly (the NWS's 4 days, MET Norway's first ~2 days, Pirate
  Weather's 48 hours), then MET Norway's 6-hour steps; OpenWeatherMap's are 3-hourly. The
  note under them says so ("New York, 3-hour steps"). Up to 96 steps are kept.
- **Indoors:** with the Environment Sensor module in, the status line also shows its
  temperature and humidity ("Indoors 21° 45%"), read when Weather opens and every 30 s.
  Only the temperature/humidity/pressure chips are used (`env_open_basic`): the CO2
  sensor stays powered down (it draws ~15 mA measuring; Air uses it).

The condition pictures (`wx_icons.c`) are drawn from circles and lines at any size: 44 px
for now, 15–20 px in the list. The fonts have no degree sign, so a small ring is drawn
(as Air does). **Units:** °F or °C in Preferences; until chosen, °F with the NWS and °C
otherwise (`wx.f`).

Conditions are reduced to twelve kinds (`wx_cond_t`): clear, partly cloudy, cloudy, fog,
drizzle, rain, heavy rain, showers, sleet, snow, thunderstorms, windy; each service's
codes are mapped in `wx.c` (MET Norway's symbol codes, the NWS icon names, OpenWeatherMap
condition ids, Pirate Weather icons). A day's picture is the one nearest local noon.
Days are counted in the place's own time zone (the city's zone; the device's for a GPS
position).

## The card's copy

The last forecast is kept in **`PDA/.cache/weather.json`** (a cache, like `.index/`:
safe to delete, rebuilt by the next forecast), so Weather shows it at once when opened
offline. It holds the service, the place, when it was fetched, MET Norway's `Expires` and
`Last-Modified`, and the forecast model (days, steps, alerts; `"v":2`, a `"v":1` copy is
still read); its fields are in `weather_cache_text()`. An alert that has ended is not
shown from it.

## Alerts in the background

Weather ▸ Preferences ▸ **Alerts: Check in the background** (`wx.watch`, **off** by
default; Settings ▸ App Settings ▸ Weather is the same dialog). When on, `os/wxwatch.c` asks
for the alerts of the default place (the chosen city, or the home city; not the GPS) every
30 minutes while the device is on and Wi-Fi is connected: the NWS's alerts for the point,
MetAlerts (places in Norway), or Pirate Weather's forecast (it carries the alerts; asked without the minutes, about 45 KB);
OpenWeatherMap gives none here, and the dialog says so. A new alert goes into the
notification list once: the alerts already told of, by the app or the check, are
remembered by `weather_alert_new()` (the last 16, as hashes of the event, area and onset,
in `/flash/wxalerts.json`). It never turns Wi-Fi on, does not ask while Weather is open,
and asks nothing while turned off. Its request and a 128 KB answer buffer are in PSRAM
(`hal_wxwatch_area()`). Test `tests/ui/wxwatch.txt`.

## Memory

The service state (~14 KB: the forecast shown and the one coming in) and the 256 KB
answer buffer (the NWS's hourly forecast is ~160 KB) are on the app heap (PSRAM) while
Weather is open; the card's copy is written from the answer buffer. TLS uses the shared
mbedTLS pool (Mail, SSH). Static SRAM: about 2.7 KB (the place lists, the Preferences,
hours and alert dialogs). The alert parsers use ~3.4 KB of the UI task's stack. The HTTP client is `os/http.c`: GET only,
HTTPS only, `Connection: close`, Content-Length / chunked / until-close bodies, up to
two redirects, a 30 s timeout.

## Simulator

`sim/weather_fake.c` answers all four services in-process (`net_sim.c`), in each one's
format, with weather made up around the simulated clock: today's condition and high from
the script (`weather cond`, `weather temp`), the next days from a fixed sequence so every
picture appears. The place's time zone is guessed from its longitude; the NWS covers a
box around the US (not Canada); OpenWeatherMap and Pirate Weather accept the key
`simkey` (`weather key owm|pirate KEY`). `weather alert on` puts an alert at the place
(the NWS and Pirate Weather in the US, MetAlerts in Norway). Script commands:
`sim/README.md`.

## Not yet

- Checking while the device is off (asleep): the check above runs only while it is on.
  Waking for it needs the RTC wake of Phase 2 (like Mail's checks while off), and an
  alarm when a new alert comes.
- A Norwegian city among the built-in ones: the cities are the time zones', and the list
  has none in Norway (Europe/Oslo), so MetAlerts is reached only by the GPS for now.
- Alerts for places MET Norway's users choose outside Norway (the NWS's would cover the
  US for MET users too; not done, so a place's position goes only to the chosen service).
- Typing any place: only the built-in cities and the GPS (a geocoding service would be
  another network service to decide).
