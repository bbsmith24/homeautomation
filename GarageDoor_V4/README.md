# GarageDoor_V4

Garage door controller on a DFRobot FireBeetle ESP32 (`firebeetle32`). It "presses" the opener's
wall button through a transistor, and two switches at the ends of the door's travel tell it whether
the door is open, closed or moving. openHAB drives it over MQTT.

It uses the shared MQTT_Minimal framework (WiFi, MQTT, setup access point, OTA): see the
[top-level README](../README.md).

## Building

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your WiFi and MQTT settings.
   `secrets.h` is git-ignored.
2. Open this folder in VS Code with PlatformIO, or run `pio run -d GarageDoor_V4`; add `-t upload` to flash.
   Each build also copies the firmware to `ota/firmware.bin`: upload it at `http://<controller>/update`
   (pick **Firmware**).

If WiFi doesn't connect within 60 s, or MQTT within 2 min, the controller starts its `GARAGE-DOOR`
access point: join it and the setup page opens at `http://192.168.42.99/`.

## Wiring

| Signal | GPIO | |
|---|---|---|
| Opener button | 27 | output, high = button pressed (drives the transistor across the opener's button contacts) |
| Closed switch | 25 | input with pull-up, closed (to GND) when the door is fully closed |
| Open switch | 26 | input with pull-up, closed (to GND) when the door is fully open |

| Closed switch | Open switch | Door |
|---|---|---|
| closed | open | `Closed` |
| open | closed | `Open` |
| open | open | `Transition` (moving, or stopped part way) |
| closed | closed | `Error` (a stuck or miswired switch) |

The switches are checked every 2 s while MQTT is connected.

## MQTT

| Topic | Direction | Payload |
|---|---|---|
| `Garage_Door/GarageDoorButton` | to the controller | `ON` presses the button, `OFF` releases it |
| `Garage_Door/Status` | from the controller | `Closed`, `Open`, `Transition` or `Error` |
| `Garage_Door/ClosedContact`, `OpenContact` | from the controller | each switch, `Closed` or `Open` |
| `Garage_Door/LastUpdate` | from the controller | its local time, at most once a minute |
| `Garage_Door/BootTime` | from the controller | when it started |

**The button stays pressed until `OFF` arrives.** The controller doesn't release it by itself, so
openHAB has to send `OFF` shortly after `ON`, e.g. with the item's `expire` metadata
(`expire="1s,command=OFF"`), or a rule. If the `OFF` is lost (openHAB or the broker restarting at the
wrong moment), the opener sees its button held down.

All the topics are published whenever the door state changes; otherwise only `LastUpdate` goes out.
The controller also subscribes to `MQTT_Sensors/TestMQTTRequest` but ignores it.

## OLED

| Line | Shows |
|---|---|
| 1 | `STATION <ip>` when on WiFi, `WiFi GARAGE-DOOR` in setup mode, or the WiFi attempt |
| 2 | The MQTT client name when connected, `MQTT failed`, or `No MQTT in AP mode` |
| 3 | The door: `Closed`, `Open`, `Transition`, `Error`, or `Opening...` / `Closing...` after a button press (`AP 192.168.42.99` in setup mode) |
| 4 | `GARAGEDOOR` |
