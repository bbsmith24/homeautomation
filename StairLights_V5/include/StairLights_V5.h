/*
  MQTT device starter framework
  By: Brian Smith
  Date: April 2025
  License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

  DeviceSpecific.h - add device specific defines, members, library includes, etc here
*/
// WiFi/MQTT credentials live in secrets.h, which is not committed to git
#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #error "include/secrets.h is missing - copy include/secrets.example.h to include/secrets.h and fill in your WiFi/MQTT settings"
#endif
// firmware version shown on the setup page - bump when releasing
#define FW_VERSION "5.6.0"
// WiFi
String WIFI_HOSTNAME = "STAIR-LIGHTS";
String WIFI_SSID     = SECRET_WIFI_SSID;
String WIFI_PASSWORD = SECRET_WIFI_PASSWORD;
IPAddress wifiIP(0, 0, 0, 0);
// soft AP (setup/OTA access point) address - any private subnet that differs from the home LAN
IPAddress apIP(192, 168, 42, 1);
IPAddress apGateway(192, 168, 42, 1);
IPAddress apSubnet(255, 255, 255, 0);

// MQTT
String mqttClientID = "MQTTSTAIRLIGHTS_";   // local name, must be unique on MQTT server so append a random string at the end
String mqttDeviceName = "STAIRLIGHTS";
#define MQTT_CONNECT_DELAY 30000
#define MQTT_REPORT_INTERVAL_MS 2000       // minimum time between checking WiFi/MQTT connections
#define MQTT_TIMEREPORT_INTERVAL_MS 60000  // minimum time between publishing time-only updates to MQTT server
String mqtt_server = SECRET_MQTT_SERVER;
String mqtt_user = SECRET_MQTT_USER;
String mqtt_password = SECRET_MQTT_PASSWORD;

// ----- device specific pubsub topics
// subscribed (listening) topic(s)
#define MAX_SUBSCRIBE 1
// defines for subscribed topics - more descriptive than array indices
#define SUBSCRIBE_PATTERN 0
String subscribed_topic[MAX_SUBSCRIBE] =  { "Stair_Lights/Pattern" };
// published topics to send to server
#define MAX_PUBLISH 4
// add defines here to avoid remembering what the index means - optional
#define PUBLISH_TIME 0
#define PUBLISH_PATTERN_LIST 1
#define PUBLISH_REQUEST_SETTINGS 2
#define BOOT_TIME 3

// PatternList: the whole selection list in one message, in openHAB's command description
// format - "0=Off,1=Steady white,2=Chase up". Retained, so openHAB gets it again
// after a restart; sent on each MQTT connect and after a setup file upload.
String published_topic[MAX_PUBLISH] = { "Stair_Lights/LastUpdate",
                                        "Stair_Lights/PatternList",
                                        "Stair_Lights/RequestSettings",
                                        "Stair_Lights/BootTime" };
bool published_retained[MAX_PUBLISH] = { false, true, false, false };
String published_payload[MAX_PUBLISH];
// PubSubClient's default 256 byte packet is too small for 32 names of 32 characters
// (about 1200 bytes); this covers the list plus topic and header
#define MQTT_BUFFER_BYTES 1536

// device specific
// works with the Freenove library, may work with adafruit too
//#include <Adafruit_NeoPixel.h>  // https://github.com/adafruit/Adafruit_NeoPixel
#include "Freenove_WS2812_Lib_for_ESP32.h"  // https://github.com/Freenove/Freenove_WS2812_Lib_for_ESP32
// neopixel settings

#define NUMPIXELS    14  // NeoPixels in strip
// FireBeetle pins: 25/26/27 (D2/D3/D4) are safe. Never use 6-11 (flash), avoid 0/2/5/12/15
// (strapping - e.g. GPIO 12 held high by the strip data line at reset powers the flash at 1.8 V
// and the board won't boot), and 34-39 are input only. The OLED uses 21 (SDA) and 22 (SCL)
#define NEO_PIN      25  // NeoPixel control pin - D2 (was 12 on the DOIT DevKit)
#define MAX_BRIGHT  255  // max brightness of 0-255 range
#define NEO_CHANNEL		1

//Adafruit_NeoPixel neoPixelStrip;// = Adafruit_NeoPixel(NUMPIXELS, NEO_PIN, NEO_GRB + NEO_KHZ400);
Freenove_ESP32_WS2812 neoPixelStrip = Freenove_ESP32_WS2812(NUMPIXELS, NEO_PIN, NEO_CHANNEL, TYPE_GRB);

// ----- stored patterns -----
// The setup file (made by StairLightsSetup, uploaded on the /lights page) holds any number of
// patterns. "[pattern] name" starts each one, then one step per line: 14 colours, light 1 first,
// each RRGGBBLL (hex red, green, blue, brightness - RRGGBB alone = full brightness, - = off),
// then the step's time in ms. Steps play in order and start over after the last one. A static
// pattern has time 0 on every step: its first step stays on until MQTT (or /lights) picks
// something else. Blank lines and anything after # or // are ignored.
// Stair_Lights/Pattern picks what shows: 0 = off, 1.. = that pattern from the file (a pattern's
// name works too). The choice is kept in flash. The first pattern in the file is the default: it
// shows when there is no saved choice, or the saved one isn't in the file any more. With no file
// at all, startup makes one: every light white at 10 %.
#include <vector>
#define PATTERN_FILE "/patterns.txt"
#define PATTERN_UPLOAD_FILE "/patterns.new"   // upload lands here, replaces PATTERN_FILE once checked
#define SELECTED_FILE "/selected.txt"
// the pattern in the file made when there is none: one step, sent again every second so that a
// strip that lost power comes back on
#define DEFAULT_PATTERN_NAME "White 10%"
#define DEFAULT_PATTERN_COLOUR "FFFFFF1A"     // RRGGBBLL - 1A hex = 26 of 255 = 10 %
#define DEFAULT_PATTERN_MS 1000
#define MAX_PATTERNS 32
#define MAX_PATTERN_STEPS 1000                // per pattern - 46 KB of steps in RAM
#define MAX_STEP_MS 3600000UL
#define MAX_PATTERN_NAME 32
#define MAX_PATTERN_LINE 300
#define MAX_PATTERN_FILE_BYTES 524288UL
// one step: each light's colour (already scaled by its brightness) for ms milliseconds
struct StairStep
{
  uint32_t ms;
  uint8_t rgb[NUMPIXELS][3];
};
std::vector<StairStep> patternSteps;          // the playing pattern - ColorChangeTask only
std::vector<String> patternNames;             // names in file order - under fileMutex
SemaphoreHandle_t fileMutex = NULL;           // pattern file and patternNames
volatile int requestedPattern = 0;            // 0 = off, 1.. = pattern
volatile bool patternReload = false;          // the file changed - ColorChangeTask reloads
volatile bool saveSelection = false;          // loop() writes requestedPattern to flash
volatile bool publishNames = false;           // loop() sends the pattern list over MQTT
// OLED burn-in: lit pixels fade with use, so run it dimmer than the library's 207 (0-255) and
// move the text one pixel a minute. The lines are 16 px apart and 8 px high, so there is room for
// 7 px down; 21 characters are 126 px wide, so 2 px to the right
#define OLED_CONTRAST 64
#define OLED_SHIFT_MS 60000
#define OLED_SHIFT_X_MAX 2
#define OLED_SHIFT_Y_MAX 7
int oledShiftX = 0;
int oledShiftY = 0;
// what the lights show, for OLED line 3 and the /lights page - ColorChangeTask writes it
portMUX_TYPE lightStatusMux = portMUX_INITIALIZER_UNLOCKED;
char lightStatus[48] = "";
volatile bool lightStatusChanged = false;
// each light's colour as last sent to the strip (brightness included) - under lightStatusMux.
// loop() pushes it to open /lights pages, at most every LIGHT_EVENT_MS
#define LIGHT_EVENT_MS 50
uint8_t shownColors[NUMPIXELS][3] = {};
volatile bool shownColorsChanged = false;
File patternUploadFile;                       // web server's task only
bool patternUploadTooBig = false;



