# ChristmasLights

16 light channels for an ESP32 DOIT DevKit V1, switched over MQTT through one SX1509 I/O expander
(I2C) driving active-low 5 V relay modules. Up to three controllers share one command message, each
using its own part of it. `LightDriverMQTT` sends the commands from a PC; `LightDriverCode` is the
standalone version that plays a stored pattern without MQTT.

It uses the shared MQTT_Minimal framework (WiFi, MQTT, setup access point, OTA): see the
[top-level README](../README.md). Relay wiring and power are in
[Powering the relays](../README.md#powering-the-relays).

## Building

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your WiFi and MQTT settings.
   `secrets.h` is git-ignored.
2. Open this folder in VS Code with PlatformIO, or run `pio run -d ChristmasLights`; add `-t upload` to
   flash. `platformio.ini` uses `COM20`; change `upload_port` / `monitor_port` for your PC.
   Each build also copies the firmware to `ota/firmware.bin`: upload it at `http://<controller>/update`
   (pick **Firmware**).

If WiFi doesn't connect within 60 s, or MQTT within 2 min, the controller starts its `MQTT-LIGHTS`
access point: join it and the setup page opens at `http://192.168.42.99/`.

The SX1509's I2C address (`0x3E`, `0x3F`, `0x70` or `0x71`, set by its ADDR jumpers) is found at
startup, so the jumpers need no matching setting. At startup each output is switched on for 0.1 s in
turn, so you can hear every relay click. If no SX1509 answers, WiFi, MQTT and the setup page keep
running and the lights do nothing; fix the wiring and restart.

## Setup page

Besides the framework's WiFi, MQTT and time zone settings, the setup page has **Message segment**:
first, second or third. It picks which part of the command message this controller uses, so up to
three controllers can share `MQTTXMAS/Command`. The page also shows the SX1509 address found, or
"SX1509 not found".

## MQTT

| Topic | Direction | Payload |
|---|---|---|
| `MQTTXMAS/Command` | to the controller | up to three fields of 16 `0`/`1` characters, separated by spaces |
| `MQTTXMAS/PinCheck` | from the controller | the readback after each update: `ok sent ...`, `BAD ports 12,15 sent ... read ...`, or `I2C error N sent ...` |
| `MQTTXMAS/LastUpdate` | from the controller | its local time, at most once a minute |
| `MQTTXMAS/BootTime` | from the controller | when it started |

A command for three controllers:

```
1010101010101010 0000000011111111 1111111111111111
```

Each controller uses only the field its **Message segment** picks and ignores the others. In a field
the first character is output 1 (SX1509 pin 0) and the last is output 16; `1` = on. A short field
leaves the missing outputs off. All 16 outputs are written in one I2C transaction, so a pattern changes
at once.

After each update the controller reads the pins back. `BAD` lists outputs (numbered 1-16) whose pin
didn't read back as commanded, usually wiring or a relay input the SX1509 can't pull low.

## OLED

| Line | Shows |
|---|---|
| 1 | `ST <ip>` when on WiFi, `WiFi MQTT-LIGHTS` in setup mode, or the WiFi attempt |
| 2 | The MQTT client name when connected, `MQTT failed`, or `No MQTT in AP mode` |
| 3 | `SX1509 0x3E OK` or `SX1509 not found` (`AP 192.168.42.99` in setup mode) |
| 4 | `pins ok`, `BAD 12,15`, or `I2C error` after each update |
