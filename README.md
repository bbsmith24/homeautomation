# Home Automation

ESP32 firmware for my MQTT home-automation devices, built with PlatformIO in VS Code.

| Project | Board | What it does |
|---|---|---|
| `GarageDoor_V4` | DFRobot FireBeetle ESP32 (`firebeetle32`) | Garage door opener button and open/closed sensing. See [GarageDoor_V4/README.md](GarageDoor_V4/README.md) |
| `StairLights_V5` | DFRobot FireBeetle ESP32 (`firebeetle32`) | WS2812 stair lighting: a solid colour or stored patterns, picked over MQTT. See [StairLights_V5/README.md](StairLights_V5/README.md) |
| `SumpMonitor_V5` | ESP32 DOIT DevKit V1 | Sump pit float switches, pump cycle times. See [SumpMonitor_V5/README.md](SumpMonitor_V5/README.md) |
| `SlidingDoorLock` | DFRobot FireBeetle ESP32 (`firebeetle32`) | Battery powered (4 AA) servo lock: LOCK/UNLOCK over MQTT, battery voltage. See [SlidingDoorLock/README.md](SlidingDoorLock/README.md) |
| `ChristmasLights` | ESP32 DOIT DevKit V1 | 16 light channels switched through an SX1509 I/O expander (I2C), set over MQTT. See [ChristmasLights/README.md](ChristmasLights/README.md) |
| `MQTT_Minimal` | ESP32 DOIT DevKit V1 | Starting point for new devices: the framework with no sensors. See [MQTT_Minimal/README.md](MQTT_Minimal/README.md) |
| `LightDriverCode` | ESP32 DOIT DevKit V1 | Standalone ChristmasLights (no MQTT): 16 SX1509 light channels play a stored pattern on a schedule, set up on its own access point at `192.168.42.99`. See [LightDriverCode/README.md](LightDriverCode/README.md) |
| `LightDriverSetup` | Windows app (.NET 10) | Timeline editor that makes LightDriverCode's pattern file. See [LightDriverSetup/README.md](LightDriverSetup/README.md) |
| `StairLightsSetup` | Windows app (.NET 10) | Timeline editor that makes StairLights_V5's pattern setup file (colour, brightness and time per light). See [StairLightsSetup/README.md](StairLightsSetup/README.md) |
| `openHAB` | openHABian Raspberry Pi | openHAB things, items, rules and sitemaps for these controllers (so far the stair lights). See [openHAB/README.md](openHAB/README.md) |

`LightDriverMQTT` is not firmware: it's a Windows Forms test app (.NET 10, Visual Studio) that sends ChristmasLights commands. See [ChristmasLights and LightDriverMQTT](#christmaslights-and-lightdrivermqtt) and [LightDriverMQTT/README.md](LightDriverMQTT/README.md).

All the firmware projects except LightDriverCode share the same MQTT_Minimal framework (`include/MQTT_Minimal.h` and the WiFi/MQTT/setup code in `src/main.cpp`):

- Connects to WiFi and an MQTT broker; reports to OpenHAB over MQTT. The openHAB side is in [openHAB/](openHAB/README.md).
- If WiFi fails for 60 s or MQTT for 2 min, starts a setup access point named after the device's hostname at `192.168.42.99` (`192.168.42.1` for StairLights_V5 and SumpMonitor_V5; `apIP` in each project's header). Joining it opens the setup page automatically (captive portal).
- The setup page saves WiFi/MQTT/time-zone settings to LittleFS; passwords are never shown, and leaving one blank keeps it.
- Over-the-air updates at `http://<device-ip>/update` (ElegantOTA).

## Building

1. Copy `include/secrets.example.h` to `include/secrets.h` in the project and fill in your WiFi and MQTT settings. `secrets.h` is git-ignored.
2. Open the project folder in VS Code with the PlatformIO extension, or run `pio run -d <project>`; `pio run -d <project> -t upload` to flash.

### OTA image

Each firmware project's `copy_ota.py` (hooked in by `extra_scripts = post:copy_ota.py` in `platformio.ini`) copies the built firmware to `<project>/ota/firmware.bin` after every build. To update a controller over WiFi, open `http://<device-ip>/update` (LightDriverCode: `http://192.168.42.99/update` on its own access point), pick **Firmware**, and upload that file. `ota/` is git-ignored.

The copy only runs when PlatformIO actually rebuilds the firmware; a build with nothing changed leaves the existing `ota/firmware.bin` as it was.

### Low power (SlidingDoorLock)

`SlidingDoorLock` defines `LOW_POWER`: the CPU light sleeps whenever it is idle and WiFi dozes between beacons while staying connected, so commands still arrive within about a second. The prebuilt Arduino core has power management turned off, so this project builds Arduino as an ESP-IDF component (`framework = arduino, espidf`) with the settings in `sdkconfig.defaults`. `components/esp_littlefs` (a git submodule - clone with `--recursive`, or run `git submodule update --init --recursive`) supplies LittleFS. The first build compiles ESP-IDF and takes a few minutes.

ESP-IDF won't build from a path containing spaces, so keep this repo in a folder without any (e.g. `E:\GitHub\HomeAutomation`).

## ChristmasLights and LightDriverMQTT

`ChristmasLights` subscribes to `MQTTXMAS/Command`. Every controller gets the same message: three 16-character `0`/`1` fields separated by spaces, one field per controller, for example:
```
1010101010101010 0000000011111111 1111111111111111
```
Each controller uses only the field picked by **Message segment** on its setup page (first, second or third) and ignores the other two. The first character drives output 0. All 16 outputs are written to the SX1509 in one I2C transaction, so a pattern changes at once. There is one SX1509, and its I2C address (`0x3E`, `0x3F`, `0x70` or `0x71`, set by the board's ADDR jumpers) is found at startup, so the jumpers need no matching setting. The OLED and setup page show the address found, or "SX1509 not found"; after fixing the wiring, restart the controller.

After each update the controller reads the SX1509 pins back and publishes the result to `MQTTXMAS/PinCheck`, e.g. `ok sent 1010101010101010`, or `BAD ports 12,15 sent ... read ...` for outputs commanded on that the SX1509 couldn't pull low. The OLED's bottom line shows `pins ok` or `BAD 12,15`. Ports are numbered 1-16 in command order.

### Powering the relays

The SX1509 outputs sink the inputs of active-low 5 V relay modules. Each relay coil draws about 70-75 mA from the relay board's 5 V, so all 16 on is about 1.2 A, plus up to about 0.5 A for the ESP32 during WiFi bursts.

**Don't run the relays from the ESP32's 5V pin.** That current comes in through the dev board's USB connector and its protection diode (often rated 1 A, and dropping 0.3-0.5 V) or polyfuse. With several relays on, the 5 V sags, and the relays that need the most voltage to pull in stop switching: one at a time works, but with several on, some outputs stay off even though `PinCheck` can still read `ok`. A bigger USB power supply doesn't fix this, because the bottleneck is the board, not the supply.

**Use one 5 V supply rated 2.5-3 A, wired separately to each board:**
```
5 V supply (+) --+-- relay board VCC (or JD-VCC)
                 +-- ESP32 5V/VIN pin
5 V supply (-) --+-- relay board GND
                 +-- ESP32 GND
```
- The relay current goes straight to the relay board and never passes through the ESP32 board. Use 22 AWG or heavier wire for the relay branch.
- The grounds must be connected, so the SX1509 and the relay inputs share a reference.
- If the relay board has a `JD-VCC` jumper, remove it, feed `JD-VCC`/`GND` from the supply, and connect `VCC` to the ESP32's 3.3 V. The coils then run from the supply, and the inputs run at the SX1509's 3.3 V logic level, so an output that's off (high) fully turns its input off.
- **Don't plug in USB while the board is powered from its 5V pin,** unless you've checked the board has a diode between USB and 5 V. Without one, the supply back-feeds into the PC's USB port. Update over OTA (`http://<device-ip>/update`), or unplug the 5 V supply before connecting USB.

### LightDriverMQTT

`LightDriverMQTT` publishes those commands from a PC. It connects to the broker, reconnects automatically, can run a built-in test pattern on a timer, and can publish a pattern you type in. To build it:
1. Copy `LightDriverMQTT/LightDriverMQTT/Secrets.example.cs` to `Secrets.cs` in the same folder and fill in the broker address, port, user and password. `Secrets.cs` is git-ignored.
2. Open `LightDriverMQTT/LightDriverMQTT.slnx` in Visual Studio and run it.

See [LightDriverMQTT/README.md](LightDriverMQTT/README.md) for its controls and test pattern.

## StairLights_V5: powering the LED strip

The stair lights' openHAB things, items, pattern-list rule and sitemap are in [openHAB/](openHAB/README.md#stair-lights-stairlights_v5).

`StairLights_V5` drives a 14-pixel WS2812 strip (`NUMPIXELS` in `include/StairLights_V5.h`) from GPIO 25 (`NEO_PIN`, D2 on the FireBeetle). Each pixel draws up to about 60 mA at full white and full brightness, so the strip can draw about 0.85 A, plus up to about 0.5 A for the ESP32 during WiFi bursts.

**Don't run the strip from the FireBeetle's 5V/VCC pin.** That current would come in through the board's USB connector and its protection parts, and the 5 V sags. Symptoms are wrong or flickering colours at high brightness, or the ESP32 resetting when the strip goes bright. As with the ChristmasLights relays, a bigger USB power supply doesn't fix this.

**Use one 5 V supply rated about 2 A, wired separately to each board:**
```
5 V supply (+) --+-- strip 5V
                 +-- FireBeetle 5V/VCC pin
5 V supply (-) --+-- strip GND
                 +-- FireBeetle GND

GPIO 25 (D2) ---[ 330 ohm ]--- strip DIN
```
- The grounds must be connected, so the data signal has a reference.
- Put a 300-500 ohm resistor in the data line, close to the strip's DIN. It damps ringing and protects the first pixel.
- Put a capacitor of about 1000 uF (6.3 V or higher) across the strip's 5V and GND, at the strip. It covers the current surge when the strip switches on or goes bright.
- Connect power before data: don't feed the data line while the strip has no power.
- The ESP32's 3.3 V data signal is below the WS2812's guaranteed logic-high level at 5 V. It usually works over a short wire. For a long data wire, or if the first pixel misbehaves, add a 74AHCT125 (or similar) level shifter powered from 5 V.
- **Don't plug in USB while the board is powered from its 5V/VCC pin,** unless you've checked the board has a diode between USB and 5 V. Update over OTA (`http://<device-ip>/update`), or unplug the 5 V supply before connecting USB.

## MQTT broker: Raspberry Pi (openHABian)

The broker is Mosquitto on the openHABian Raspberry Pi, which also runs OpenHAB. The openHAB configuration files for the controllers are in [openHAB/](openHAB/README.md).

| Setting | Value |
|---|---|
| Broker address | `192.168.4.45`, port `1883` |
| Pi network interface | `wlan0` (Wi-Fi), static IP managed by NetworkManager |
| Home network (eero) | `192.168.4.0/22`, i.e. `192.168.4.0` to `192.168.7.255`, mask `255.255.252.0` |
| Gateway / DNS | `192.168.4.1` |

MQTT user and password are in each project's `include/secrets.h` (not committed). They can also be changed on a device's setup page.

### The Pi's static IP must use /22, not /24

eero hands out addresses across the whole `192.168.4.0/22` range, so devices can get `192.168.5.x`, `6.x` or `7.x` addresses. If the Pi is set to `192.168.4.45/24`, it treats only `192.168.4.x` as local. It never replies to anything on 5.x–7.x, so those devices can't reach the broker or the OpenHAB UI.

The symptoms:
- Some devices can reach `192.168.4.45` and others can't. The ones that work all have `192.168.4.x` addresses.
- An ESP32 controller's serial output shows `[MQTT] ... state -2 no TCP conn` even though the server, port, user and password are correct.

**Check the Pi's address and mask:**
```bash
ip -4 addr show wlan0
```
It must show `inet 192.168.4.45/22 brd 192.168.7.255`. `/24` is wrong.

**Fix it (NetworkManager).** Find the connection name for `wlan0`. It's usually the SSID or `preconfigured`:
```bash
nmcli -f NAME,DEVICE con show --active
```
Then set the /22 mask and re-apply it as one command, so it completes even if SSH drops while Wi-Fi reconnects:
```bash
sudo nmcli con mod "<name>" ipv4.addresses 192.168.4.45/22 ipv4.gateway 192.168.4.1 && sudo nmcli con up "<name>"
```
SSH freezes for a few seconds while Wi-Fi reconnects. If it doesn't come back within a minute, power-cycle the Pi; the setting is saved.

On older images that use dhcpcd instead, edit `/etc/dhcpcd.conf`, change `static ip_address=192.168.4.45/24` to `/22`, and reboot.

**It persists across reboots.** `nmcli con mod` writes the connection profile to `/etc/NetworkManager/system-connections/<name>.nmconnection`. To check it:
```bash
sudo grep -A4 "^\[ipv4\]" /etc/NetworkManager/system-connections/*.nmconnection
```
It should show `address1=192.168.4.45/22,192.168.4.1`. Re-running the network setup in `openhabian-config` can rewrite this profile, so check the mask again afterwards.

**An alternative to a static IP:** set the Pi to DHCP and add an IP reservation for `192.168.4.45` in the eero app. The mask then always matches what eero hands out.

### Moving to a different router or Pi address

The values above (`192.168.4.45`, `/22`, gateway `192.168.4.1`) only fit this eero network. On any router, a static IP on the Pi must match three things:

| Setting | Must be |
|---|---|
| IP address | Inside the router's subnet, and outside its DHCP pool (or reserved), so it isn't handed to another device |
| Mask | The same mask the router gives its DHCP clients. Most home routers use `/24` (`255.255.255.0`); eero uses `/22` |
| Gateway and DNS | The router's own IP |

Getting any of these wrong gives either the "some devices can't reach it" problem above, or no connection at all.

**Static IP on a new router:**
1. Find the router's network. On a Windows PC connected to it, run `ipconfig` and note the IPv4 address, subnet mask and default gateway. For example, `192.168.1.23`, `255.255.255.0`, `192.168.1.1` means the network is `192.168.1.0/24`.
2. Pick a free address in that range, outside the router's DHCP pool, e.g. `192.168.1.45`.
3. Set it on the Pi:
   ```bash
   sudo nmcli con mod "<name>" ipv4.method manual ipv4.addresses 192.168.1.45/24 ipv4.gateway 192.168.1.1 ipv4.dns 192.168.1.1 && sudo nmcli con up "<name>"
   ```

**The more portable option is DHCP plus a router reservation.** Put the Pi on DHCP so the router always supplies the right mask, gateway and DNS:
```bash
sudo nmcli con mod "<name>" ipv4.method auto ipv4.addresses "" ipv4.gateway "" ipv4.dns "" && sudo nmcli con up "<name>"
```
Then reserve a fixed address for the Pi's MAC address in the router's settings. Nearly every router supports reservations, so this works anywhere without working out masks by hand.

**If the Pi's address changes,** also update the MQTT server address:
- on each controller's setup page, or in `secrets.h` before reflashing
- anywhere OpenHAB refers to the broker by IP (the MQTT broker Thing; the files in [openHAB/](openHAB/README.md) only refer to it by its UID, so they don't change)

### Testing the broker from a PC
- **TCP reachability (PowerShell):** `Test-NetConnection 192.168.4.45 -Port 1883` should report `TcpTestSucceeded : True`.
- **Broker log on the Pi:** `sudo tail -f /var/log/mosquitto/mosquitto.log` shows connections and refusals. If a device's attempts never appear, it isn't reaching the Pi at all, a network problem rather than an MQTT one.

### Controller diagnostics
When an MQTT connection fails, the controllers print two lines on serial at 115200 baud, and show the reason on the OLED:
```
[MQTT] 192.168.4.45:1883 as MQTTGARAGEDOOR_ABCD, user '...' (password 10 chars): state -2 no TCP conn
[MQTT] WiFi '<ssid>' status 3 (3 = connected), IP 192.168.7.174, mask 255.255.252.0, gateway 192.168.4.1, RSSI -42, MAC ..., DHCP hostname 'GARAGE-DOOR' (setting 'GARAGE-DOOR')
```

| State | Meaning |
|---|---|
| `-2 no TCP conn` | Couldn't reach the broker: network, mask or firewall |
| `-4 timeout` | Reached something but got no MQTT reply (wrong port?) |
| `4 bad user/pass` | The broker rejected the login |
| `5 unauthorized` | Login OK but the broker's access rules refused this client |

Giving each controller an eero IP reservation keeps it at a known address. eero names a device after the first hostname it sees for that MAC and doesn't update it, so rename the device in the eero app if you reuse a controller for another project.
