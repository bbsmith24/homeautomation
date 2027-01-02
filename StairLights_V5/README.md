# StairLights_V5

WS2812 stair lighting on a DFRobot FireBeetle ESP32 (`firebeetle32`): 14 pixels, one per stair, on
GPIO 25 (D2). openHAB picks what it shows over MQTT: off, or one of the stored patterns
from a setup file made with [StairLightsSetup](../StairLightsSetup/README.md), where each light has its
own colour, brightness and timing.

It uses the shared MQTT_Minimal framework (WiFi, MQTT, setup access point, OTA): see the
[top-level README](../README.md). The openHAB things, items, rule and sitemap are in
[openHAB/](../openHAB/README.md#stair-lights-stairlights_v5), and powering the strip is covered in
[StairLights_V5: powering the LED strip](../README.md#stairlights_v5-powering-the-led-strip).

## Building

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your WiFi and MQTT settings.
   `secrets.h` is git-ignored.
2. Open this folder in VS Code with PlatformIO, or run `pio run -d StairLights_V5`; add `-t upload` to flash.
   Each build also copies the firmware to `ota/firmware.bin`: upload it at `http://<controller>/update`
   (pick **Firmware**).

If WiFi doesn't connect within 60 s, or MQTT within 2 min, the controller starts its `STAIR-LIGHTS`
access point: join it and the setup page opens at `http://192.168.42.1/`.

## MQTT

| Topic | Direction | Payload |
|---|---|---|
| `Stair_Lights/Pattern` | to the controller | `0` = off, `1`.. = a pattern from the setup file (`off` or a pattern's name works too, any case) |
| `Stair_Lights/PatternList` | from the controller, retained | the selection list, e.g. `0=Off,1=Steady white,2=Chase up` |
| `Stair_Lights/LastUpdate` | from the controller | its local time, at startup and then at most once a minute |
| `Stair_Lights/BootTime` | from the controller | when it started |

- There are no colour or brightness topics (removed in 5.5.0): each pattern carries its own. For a steady
  colour, make a pattern of it.
- The first pattern in the setup file is the default. It shows when nothing was picked before, and when the
  saved choice isn't in the file any more. With no setup file, the controller makes one
  at startup with a single pattern, `White 10%`: every light white at 10 % brightness.
- The choice of pattern is saved in flash, so it comes back after a restart. A number or name with no
  matching pattern is ignored.
- `PatternList` is sent on each MQTT connect and after a setup file upload. Commas and `=` in pattern
  names become spaces in it, because they'd break openHAB's option list.

## Lights and patterns page

`http://<controller>/lights` (also the **Lights and patterns** button on the setup page):

- each light's colour, number and brightness, live: the controller sends them as they change, up to 20 times
  a second. Brightness is the light's output (its brightest colour, 0-100 %), so dim colours read lower than
  the pattern's own brightness setting
- what is showing now, and a button for each pattern (and off) to show it
- **Upload setup file**: the file goes straight to flash, then is checked. A file with an error is
  rejected with the line number, and the old file stays in use
- a link to download the current setup file

## Setup file

Up to 32 patterns, each starting with a `[pattern] name` line. Each step line has 14 colours, light 1
first, and then the step's time in ms. A colour is `RRGGBBLL` (hex red, green, blue and brightness),
`RRGGBB` for full brightness, or `-` for off. Steps play in order and start over after the last one.

```
[pattern] Steady white
FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 FFFFFF20 1000

[pattern] Chase up
FF500080 FF500080 - - - - - - - - - - - - 100
- FF500080 FF500080 - - - - - - - - - - - 100

[pattern] Hold amber
- - FFA0004D - - - - - - - - - - - 0
```

- **Static pattern**: time `0` on every step. The first step stays on until another pattern is picked.
  Time 0 has to be on every step of a pattern or on none.
- A static pattern is sent to the strip once. If the strip alone loses power (the controller on its battery),
  it stays dark afterwards. One step with a time, like `Steady white` above, looks the same but is sent again
  each time round, so it comes back.
- Limits: 32 patterns, 1000 steps per pattern, 1 ms to one hour per step, 512 KB per file, 32
  characters per name.
- Blank lines and anything after `#` or `//` are ignored.

## OLED

| Line | Shows |
|---|---|
| 1 | `STATION <ip>` when on WiFi, `AP 192.168.42.1` in setup mode, or the WiFi attempt |
| 2 | The MQTT client name when connected, `MQTT failed`, or `No MQTT in AP mode` |
| 3 | What is showing: `P2 Chase up` for a pattern, or `Off` |
| 4 | `STAIRLIGHTS` |

To limit burn-in the display runs dimmer than the library default (`OLED_CONTRAST`, 0-255) and the text
moves by one pixel a minute, up to 7 down and 2 to the right (`OLED_SHIFT_MS`).
