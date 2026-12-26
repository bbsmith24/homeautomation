# openHAB configuration

Text-file openHAB configuration for the controllers in this repo. Each folder matches one
under `/etc/openhab/` on the openHABian Pi:

| File | Copy to |
|---|---|
| `things/stairlights.things` | `/etc/openhab/things/` |
| `items/stairlights.items` | `/etc/openhab/items/` |
| `automation/js/stairlights.js` | `/etc/openhab/automation/js/` |
| `sitemaps/stairlights.sitemap` | `/etc/openhab/sitemaps/` |

openHAB picks up changed files on its own; no restart is needed.

## Stair lights (StairLights_V5)

Needs the **MQTT binding** and the **JavaScript Scripting** add-on (openHAB 4.x).

1. In `stairlights.things`, change `mqtt:broker:mosquitto` to your MQTT broker Thing's UID
   (Settings > Things > the broker). If the broker is a Thing made in the UI, its UID is shown there.
2. If you already have stair-light Things or items made in the UI, remove or rename them first:
   two items with the same name can't exist.

| Item | Topic | What it does |
|---|---|---|
| `StairLights_Pattern` | `Stair_Lights/Pattern` | 0 = solid colour, 1.. = a pattern from the setup file |
| `StairLights_PatternList` | `Stair_Lights/PatternList` | the controller's list, e.g. `0=Solid colour,1=Chase up` (retained) |
| `StairLights_Red`, `_Green`, `_Blue` | `Stair_Lights/RedVal` ... | solid colour, 0-100 % |
| `StairLights_Brightness` | `Stair_Lights/Brightness` | solid colour brightness, 0-100 % |
| `StairLights_LastUpdate`, `_BootTime` | `Stair_Lights/LastUpdate`, `BootTime` | controller's last report and start time |

**How the pattern list gets to the drop-down:** the controller publishes the whole list,
retained, on each MQTT connect and after a setup file upload. `stairlights.js` copies it into
`StairLights_Pattern`'s `commandDescription` metadata, so the sitemap's Selection and the Main
UI show the pattern names and send the number. The rule also runs at startup, because the
retained message can arrive before the rule has loaded. Don't add a `commandDescription` to
`StairLights_Pattern` in the `.items` file: the rule couldn't replace it.

To check it: Settings > Items > `StairLights_Pattern` > Metadata should show a Command Description
with the pattern options, and the openHAB log (`openhab-cli showlogs`) shows
`Stair light patterns: 0=Solid colour,...` when the list arrives.
