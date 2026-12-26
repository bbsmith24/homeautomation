# LightDriverCode

Standalone light controller for an ESP32 DOIT DevKit V1: a copy of `ChristmasLights` with no MQTT.
It switches 16 lights through one SX1509 I/O expander (I2C) and plays a stored pattern on a daily
schedule. WiFi never joins a network: the controller runs its own access point for setup and
firmware updates. Patterns are made with [LightDriverSetup](../LightDriverSetup/README.md).

## Building

No `secrets.h` is needed. Open this folder in VS Code with PlatformIO, or run `pio run -d LightDriverCode`.
`platformio.ini` flashes over `COM4` (`-t upload`); change `upload_port` / `monitor_port` for your PC.
Each build also copies the firmware to `ota/firmware.bin` for updating over WiFi (see below).

The SX1509's I2C address (`0x3E`, `0x3F`, `0x70` or `0x71`, set by its ADDR jumpers) is found at
startup, so the jumpers need no matching setting. Wiring and powering the relays is the same as for
ChristmasLights: see [Powering the relays](../README.md#powering-the-relays).

## Setup page

1. Join the controller's WiFi, `LightDriverCode-XXXX` (the last 4 hex digits of its MAC, so several
   controllers don't clash). The setup page usually opens by itself; otherwise go to `http://192.168.42.99/`.
2. Opening the page sets the controller's clock and time zone from your phone or laptop, including the
   daylight saving rule, so DST changes happen by themselves.

The page has:

- **Play pattern now / Stop**: plays the pattern through once from the start, even outside the display
  hours, then goes back to what the schedule says. Stop ends it early.
- **Light buttons**, one per port, named from the pattern file. Tapping one turns it on or off; the
  lights then hold as you set them until **Resume schedule** or **Play pattern now**.
- **Display start / end time** and the **pattern schedule** ("every X minutes, play the pattern for Y
  minutes"), saved with **Save**.
- **Pattern**: upload a pattern file, or download the current one. A file with an error is rejected and
  the current pattern keeps playing.
- **Firmware update** (`http://192.168.42.99/update`): pick **Firmware** and upload `ota/firmware.bin`.

The clock survives a restart (OTA update) but not a power cut: open the setup page again after power
is restored. Until the clock has been set, the pattern plays all the time. The display hours, schedule,
time zone and pattern file are saved in flash and survive both.

## Schedule

- **Inside the display hours** the pattern plays for the first Y minutes of every X, counted from the
  start time (start 17:00, every 15 for 10: 17:00-17:10, 17:15-17:25, ...). The rest of each cycle the
  pattern file's **default** lights are on (all lights if the file has no `[default]` section).
  Y = 0 gives the default lights only; Y = X plays the pattern all the time.
- **Outside the display hours** every light is off.
- The same start and end time means all day. A start later than the end runs overnight (e.g. 17:00
  to 01:00); an end of 00:00 ends at midnight.

The defaults are every 15 minutes for 10, and all day.

## Pattern file

One step per line: 16 characters of `0`/`1` (first = port 1, `1` = on) and then the step's time in ms.
Steps play in order and start over after the last one. After a `[default]` line, one line of 16
characters with no time sets the default lights. Blank lines and anything after `#` are ignored, and
`# port N = name` comments name the light buttons on the setup page.

```
# port 1 = Porch
[pattern]
1000000000000000 500
0100000000000000 500
[default]
1111000000000000
```

Limits: 2000 steps, 64 KB, up to one hour per step. With no file uploaded, the built-in pattern in
`include/DeviceSpecific.h` plays (the same steps as `patterns/pattern1.txt`: one light at a time up
and back down).

## OLED

| Line | Shows |
|---|---|
| 1 | `LightDriverCode-XXXX` (the access point name) |
| 2 | The time, what the lights are doing and the display hours, e.g. `17:05 PAT 17:00-01:00`: `PAT` pattern, `DEF` default lights, `OFF`, `NOW` play now, `MAN` light buttons. `192.168.42.99 no clock` until the clock is set |
| 3 | `SX1509 OK` or `NO SX1509`, then `DST` / `STD` and the UTC offset, e.g. `SX1509 OK DST UTC-4` |
| 4 | `pins ok`, or `BAD 12,15` for outputs that read back wrong |
