# SlidingDoorLock

Battery powered (4 AA) servo lock for a sliding door, on a DFRobot FireBeetle ESP32 (`firebeetle32`).
openHAB sends LOCK or UNLOCK over MQTT; the controller swings a servo to the locked or unlocked
position and reports the lock state and battery voltage. The servo is only powered while it moves, and
the ESP32 light sleeps between messages, so commands still arrive within about a second.

It uses the shared MQTT_Minimal framework (WiFi, MQTT, setup access point, OTA): see the
[top-level README](../README.md).

## Building

This project builds Arduino as an ESP-IDF component (`framework = arduino, espidf`), because the
prebuilt Arduino core has power management turned off. See
[Low power (SlidingDoorLock)](../README.md#low-power-slidingdoorlock) in the top-level README.

1. Clone the repo with `--recursive`, or run `git submodule update --init --recursive`:
   `components/esp_littlefs` is a git submodule that supplies LittleFS.
2. Keep the repo in a folder with no spaces in its path; ESP-IDF won't build from one.
3. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your WiFi and MQTT settings.
   `secrets.h` is git-ignored.
4. Open this folder in VS Code with PlatformIO, or run `pio run -d SlidingDoorLock`; add `-t upload` to
   flash. The first build compiles ESP-IDF and takes a few minutes.
   Each build also copies the firmware to `ota/firmware.bin`: upload it at `http://<controller>/update`
   (pick **Firmware**).

ESP-IDF settings are in `sdkconfig.defaults`. PlatformIO turns them into `sdkconfig.firebeetle32` on
the first build; delete that file to apply changes made to `sdkconfig.defaults`. `partitions.csv`
keeps the same layout as the Arduino builds: two OTA app slots and LittleFS.

If WiFi doesn't connect within 60 s, or MQTT within 2 min, the controller starts its
`SLIDING-DOOR-LOCK` access point: join it and the setup page opens at `http://192.168.42.99/`.

## Wiring

| Signal | GPIO | |
|---|---|---|
| Servo signal | 25 | 50 Hz PWM while moving, held low otherwise |
| Servo power | 26 | high turns on the servo's power switch (a high-side P-MOSFET and its driver) |
| Battery | 36 (A0) | battery voltage through a divider: 1 M from the battery to the pin, 470 k from the pin to GND |

The divider draws about 4.4 uA from a fresh 6.4 V pack.

## Adjusting the lock

These are in `include/SlidingDoorLock.h`:

| Setting | Default | |
|---|---|---|
| `SERVO_LOCKED_US` | 2000 | servo pulse width for the locked position, in microseconds |
| `SERVO_UNLOCKED_US` | 1000 | servo pulse width for the unlocked position |
| `SERVO_MOVE_MS` | 1500 | how long the servo is powered for each move |
| `AUTO_LOCK_MS` | 0 | relock this long after unlocking (0 = never) |
| `OLED_ON_MS` | 120000 | turn the OLED off this long after startup, to save power (0 = always on) |

Each move sets the signal first and then powers the servo, so it heads straight for the new position,
and cuts the power after `SERVO_MOVE_MS`.

The servo has no position feedback, so the lock state is the last position commanded. It's saved in
flash (`/lock.txt`), so a restart keeps it. A command for the position it's already in moves the servo
again anyway, which pushes it back into place if it was moved by hand.

## MQTT

| Topic | Direction | Payload |
|---|---|---|
| `Sliding_Door_Lock/Command` | to the controller | `LOCK` or `UNLOCK` (`ON` / `OFF` work too; any case) |
| `Sliding_Door_Lock/Status` | from the controller | `Locked`, `Unlocked`, or `Unknown` before the first move |
| `Sliding_Door_Lock/Battery` | from the controller | battery voltage, e.g. `5.92` |
| `Sliding_Door_Lock/LastUpdate` | from the controller | its local time, at most every 15 min |
| `Sliding_Door_Lock/BootTime` | from the controller | when it started |

To save battery the controller checks the battery every 10 s, but only reports it when it has moved
by 0.05 V or more. All the topics are published after each move (right away, not at the next 10 s
check), when the battery report changes, and once after startup. Otherwise only `LastUpdate` goes out,
every 15 min.

## OLED

The OLED is optional on this battery device, and turns off 2 minutes after startup.

| Line | Shows |
|---|---|
| 1 | `STATION <ip>` when on WiFi, `WiFi SLIDING-DOOR-LOCK` in setup mode, or the WiFi attempt |
| 2 | The MQTT client name when connected, `MQTT failed`, or `No MQTT in AP mode` |
| 3 | `Locked`, `Unlocked`, `Unknown`, or `Locking...` / `Unlocking...` during a move (`AP 192.168.42.99` in setup mode) |
| 4 | `Battery 5.92V` |
