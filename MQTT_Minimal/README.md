# MQTT_Minimal

The starting point for new MQTT devices: the shared framework with no sensors, on an ESP32 DOIT DevKit V1.
GarageDoor_V4, StairLights_V5, SumpMonitor_V5, SlidingDoorLock and ChristmasLights are all built on it.

What the framework does:

- Connects to WiFi and an MQTT broker, and publishes `LastUpdate` (at most once a minute) and `BootTime`.
- Gets the time from NTP and keeps it in the ESP32's RTC, offset by the time zone and DST hours from the setup page.
- If WiFi fails for 60 s or MQTT for 2 min, starts a setup access point named after the device's
  hostname. Joining it opens the setup page automatically (captive portal). With saved WiFi settings,
  it restarts every 5 min to try WiFi again, unless someone is on the setup page.
- The setup page (`http://<device-ip>/`, or `http://192.168.42.99/` in setup mode) saves WiFi, host
  name, time zone, DST and MQTT settings to LittleFS. Passwords are never shown, and leaving one blank
  keeps it. Saving restarts the device.
- Over-the-air updates at `http://<device-ip>/update` (ElegantOTA).
- A 128x64 SSD1306 OLED (I2C, address `0x3C`) shows the connection state.

## Building

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your WiFi and MQTT settings.
   `secrets.h` is git-ignored. These are the defaults; the setup page can change them later.
2. Open this folder in VS Code with PlatformIO, or run `pio run -d MQTT_Minimal`; add `-t upload` to flash.
   Each build also copies the firmware to `ota/firmware.bin`: upload it at `http://<device-ip>/update`
   (pick **Firmware**).

**An OLED must be connected.** `setup()` stops for good if no SSD1306 answers at `0x3C`. For a device
without a display, change the `oledDisplay.begin()` check in `setup()` to carry on instead.

## Starting a new device

1. Copy the `MQTT_Minimal` folder and rename it, e.g. `PorchLight`. Add it to the top-level
   `.gitignore`'s list of tracked projects (`!/PorchLight/`), or git won't see it.
2. In `src/main.cpp`, set `PROJECT_ID` to the new folder name. Saved settings belong to the firmware
   that wrote them: if a board last ran a different project, its saved settings are wiped at startup
   so the new firmware starts from its own defaults.
3. In `include/DeviceSpecific.h`:
   - `FW_VERSION`, `WIFI_HOSTNAME` (also the setup access point's name), `mqttClientID` (a random suffix
     is added at startup, so it stays unique on the broker) and `mqttDeviceName`
   - the subscribed topics (`MAX_SUBSCRIBE`, `subscribed_topic[]`) and published topics (`MAX_PUBLISH`,
     `published_topic[]`, with an index define for each), keeping the `LastUpdate` and `BootTime` entries
   - `MQTT_REPORT_INTERVAL_MS` (how often `ReadSensors()` runs, default 2 s) and
     `MQTT_TIMEREPORT_INTERVAL_MS` (how often `LastUpdate` goes out on its own, default 1 min)
   - the device's pins and variables
   - `apIP`, if the setup access point should use a different address
4. In `src/main.cpp`, fill in:
   - `MQTT_Callback()`: act on messages for the subscribed topics. For anything slow (moving a servo,
     writing flash), set a flag here and do the work in `loop()`.
   - `SetupSensors()`: `pinMode()` and other start-up for the device's hardware.
   - `ReadSensors()`: read the hardware, fill in `published_payload[]`, and return `true` if anything
     changed (every topic is published) or `false` (only `LastUpdate`, once its interval is up).
5. Use `oledString[2]` and `oledString[3]` (OLED lines 3 and 4) for the device's own text, then call
   `RefreshOLED(1)`. Lines 1 and 2 belong to the framework, and setup mode writes its address on line 3.

`ReadSensors()` only runs while MQTT is connected. GarageDoor_V4 and SumpMonitor_V5 show how to keep
reading through an outage and publish what changed once MQTT is back.

## Battery devices

Uncomment `LOW_POWER` and its settings at the top of `DeviceSpecific.h`. The CPU then light sleeps
whenever it's idle and WiFi dozes between beacons. This needs the Arduino-as-ESP-IDF-component build:
copy `platformio.ini`, `sdkconfig.defaults`, `partitions.csv` and `components/` from SlidingDoorLock.
See [Low power (SlidingDoorLock)](../README.md#low-power-slidingdoorlock). Wrap anything timing-critical
(PWM, a servo move) in `LowPower_Hold()` / `LowPower_Release()`.

## Debugging

Uncomment `DEBUG_VERBOSE` (or `DEBUG_EXTRA_VERBOSE` for more) at the top of `src/main.cpp` for serial
output at 115200 baud. MQTT connection failures are always printed, with the reason, and shown on the
OLED: see [Controller diagnostics](../README.md#controller-diagnostics).

## OLED

| Line | Shows |
|---|---|
| 1 | `STATION <ip>` when on WiFi, `WiFi <hostname>` in setup mode, or the WiFi attempt |
| 2 | The MQTT client name when connected, `No MQTT (N) <reason>` while retrying, `MQTT failed`, or `No MQTT in AP mode` |
| 3 | The device's own (MQTT_Minimal shows the last `MQTT_Minimal/Command` message); `AP 192.168.42.99` in setup mode |
| 4 | The device's own (MQTT_Minimal shows `MQTTMINIMAL`) |
