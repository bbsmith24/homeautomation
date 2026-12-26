# SumpMonitor_V5

Sump pit monitor for an ESP32 DOIT DevKit V1. Three float switches at the sump, backup and flood
levels tell it how high the water is; it tracks the main pump, backup pump and flood cycles, times
them, and reports everything to openHAB over MQTT.

It uses the shared MQTT_Minimal framework (WiFi, MQTT, setup access point, OTA): see the
[top-level README](../README.md).

## Building

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your WiFi and MQTT settings.
   `secrets.h` is git-ignored.
2. Open this folder in VS Code with PlatformIO, or run `pio run -d SumpMonitor_V5`; add `-t upload` to flash.
   Each build also copies the firmware to `ota/firmware.bin`: upload it at `http://<controller>/update`
   (pick **Firmware**).

If WiFi doesn't connect within 60 s, or MQTT within 2 min, the controller starts its `SUMP-MONITOR`
access point: join it and the setup page opens at `http://192.168.42.1/`.

## Float switches

| Float | GPIO | Closed means the water is above |
|---|---|---|
| Low | 12 | the sump (main pump) level |
| Mid | 14 | the backup pump level |
| High | 27 | the flood level |

Each switch connects its GPIO to GND when closed; the inputs use the ESP32's internal pull-ups, so an
open switch reads high. The floats are checked every 2 s.

## States

| State | Number | Switches |
|---|---|---|
| Below sump | 1 | all open |
| Above sump | 2 | low closed |
| Above backup | 3 | low and mid closed |
| Above flood | 4 | all closed |
| Error | 5 | any other combination (a stuck switch), or a jump that skips a level |

0 is the start-up state until the first reading. The water can only move one level at a time; any
other change goes to the error state, and the next valid reading recovers from it.

## Cycle times

Each time is in minutes, published when its cycle ends:

- **Main cycle**: from one main pump drain (water falls below the sump float) to the next.
- **Backup cycle**: from the water rising above the sump float to falling back to it from the backup level.
- **Flood cycle**: from the water rising above the backup float to falling back to it from the flood level.

When one of them is published, the other two are reported as `0.00`.

## MQTT

Everything is published from the controller; it subscribes to nothing.

| Topic | Payload |
|---|---|
| `Sump_Pump/LowSwitch`, `MidSwitch`, `HighSwitch` | `Below Sump` / `Above Sump`, `Below Backup` / `Above Backup`, `Below Flood` / `Above Flood`, with ` - ERROR STATE` added in the error state |
| `Sump_Pump/LowContact`, `MidContact`, `HighContact` | `OPEN` or `CLOSED` |
| `Sump_Pump/State` | the state number, 0-5 |
| `Sump_Pump/MainCycleTime`, `BackupCycleTime`, `FloodCycleTime` | minutes, e.g. `12.47` |
| `Sump_Pump/LastUpdate` | its local time |
| `Sump_Pump/BootTime` | when it started |

All the topics are published on every state change, and each time MQTT connects or reconnects.
Otherwise only `LastUpdate` goes out, at most once a minute.

The floats are read every 2 s whether or not WiFi and MQTT are up, including while it waits for WiFi
and in setup mode, so the OLED stays current and pump cycles keep being timed. A change while MQTT is
down is published when it's back. Only the latest values go out: if two main cycles finish during an
outage, openHAB gets the time of the second one.

After 2 min without MQTT the controller switches to its setup access point, and from there it
restarts every 5 min to try WiFi again. A restart loses any cycle in progress, so a cycle that spans a
restart isn't timed.

## OLED

| Line | Shows |
|---|---|
| 1 | `STATION <ip>` when on WiFi, `AP 192.168.42.1` in setup mode, or the WiFi attempt |
| 2 | The MQTT client name when connected, `MQTT failed`, or `No MQTT in AP mode` |
| 3 | The water level: `SUMP -` (below sump), `SUMP +`, `BACKUP +`, `FLOOD +`, or `ERROR` |
| 4 | `SUMP-MONITOR` |
