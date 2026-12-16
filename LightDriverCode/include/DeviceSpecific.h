/*
  LightDriverCode - standalone light driver, no WiFi/MQTT
  By: Brian Smith
  License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

  DeviceSpecific.h - light hardware, display and the hard-coded pattern
*/
#include <SparkFunSX1509.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>

// firmware version shown on the display at startup - bump when releasing
#define FW_VERSION "1.1.0"
#define DEVICE_NAME "LightDriverCode"

// ----- clock and display schedule -----
// The setup page (http://192.168.42.99/) sends the phone/laptop's time, which sets the ESP32's
// clock. The pattern only plays between displayStartMin and displayEndMin (minutes after local
// midnight); outside that window every light is off. Start == end means all day, start > end runs
// overnight (e.g. 17:00 - 01:00). Until the clock has been set the pattern plays all the time.
// The ESP32 keeps its clock through a restart (OTA) but not through a power cycle - open the setup
// page again after power is restored. Start/end/time zone are saved in flash (Preferences).
Preferences prefs;
#define PREFS_NAMESPACE "lightdrv"
#define CLOCK_VALID_EPOCH 1700000000L   // anything before Nov 2023 means the clock was never set
volatile int displayStartMin = 0;       // 0 / 0 = all day until set on the setup page
volatile int displayEndMin = 0;
volatile int tzOffsetMin = 0;           // browser's getTimezoneOffset(): minutes UTC is ahead of local
volatile bool statusDirty = true;       // web handler changed clock/schedule - loop() redraws the OLED
bool lightsActive = true;               // inside the display window (or clock not set)
bool otaRunning = false;                // don't overwrite the OTA message on the OLED

// ----- OTA access point -----
// WiFi never joins a network - the controller runs its own access point, named DEVICE_NAME plus
// the last 4 hex digits of its MAC so several controllers don't clash. Join it from a phone or
// laptop and go to http://192.168.42.99/ for the setup page (clock and display times) or
// http://192.168.42.99/update for firmware (any other page redirects to setup)
String WIFI_HOSTNAME = DEVICE_NAME;   // suffix added in setup()
IPAddress apIP(192, 168, 42, 99);
IPAddress apGateway(192, 168, 42, 99);
IPAddress apSubnet(255, 255, 255, 0);
#define DNS_PORT 53
DNSServer dnsServer;          // captive portal - every DNS name resolves here so the page opens automatically
AsyncWebServer server(80);    // Server on port 80 (HTTP)
unsigned long ota_progress_millis = 0;

// ----- pattern -----
// one step of the pattern:
//   bits        - the 16 lights, written the way LightDriverMQTT shows them: the leftmost bit
//                 (bit 15) is port 1 (SX1509_LED_PIN[0]), the rightmost (bit 0) is port 16.
//                 1 = light on, 0 = off
//   durationMs  - how long this step stays on before the next one, in milliseconds
// loop() plays the steps in order and starts over after the last one. Add, remove or edit
// rows freely - the step count comes from the array size.
struct PatternStep
{
  uint16_t bits;
  uint32_t durationMs;
};

// seeded from LightDriverMQTT's pattern1, 500 ms is its default frame delay
const PatternStep pattern1[] =
{
//  port 1 ... port 16    ms
  { 0b0000000000000001, 500 },   // 0
  { 0b0000000000000010, 500 },   // 1
  { 0b0000000000000100, 500 },   // 2
  { 0b0000000000001000, 500 },   // 3
  { 0b0000000000010000, 500 },   // 4
  { 0b0000000000100000, 500 },   // 5
  { 0b0000000001000000, 500 },   // 6
  { 0b0000000010000000, 500 },   // 7
  { 0b0000000100000000, 500 },   // 8
  { 0b0000001000000000, 500 },   // 9
  { 0b0000010000000000, 500 },   // 10
  { 0b0000100000000000, 500 },   // 11
  { 0b0001000000000000, 500 },   // 12
  { 0b0010000000000000, 500 },   // 13
  { 0b0100000000000000, 500 },   // 14
  { 0b1000000000000000, 500 },   // 15
  { 0b1010101010101010, 500 },   // 16
  { 0b1010101010101010, 500 },   // 17
  { 0b1010101010101010, 500 },   // 18
  { 0b1010101010101010, 500 },   // 19
  { 0b0101010101010101, 500 },   // 20
  { 0b0101010101010101, 500 },   // 21
  { 0b0101010101010101, 500 },   // 22
  { 0b0101010101010101, 500 },   // 23
  { 0b1111111100000000, 500 },   // 24
  { 0b1111111100000000, 500 },   // 25
  { 0b1111111100000000, 500 },   // 26
  { 0b1111111100000000, 500 },   // 27
  { 0b0000000011111111, 500 },   // 28
  { 0b0000000011111111, 500 },   // 29
  { 0b0000000011111111, 500 },   // 30
  { 0b0000000011111111, 500 },   // 31
  { 0b0000000000000001, 500 },   // 32
  { 0b0000000000000011, 500 },   // 33
  { 0b0000000000000111, 500 },   // 34
  { 0b0000000000001111, 500 },   // 35
  { 0b0000000000011111, 500 },   // 36
  { 0b0000000000111111, 500 },   // 37
  { 0b0000000001111111, 500 },   // 38
  { 0b0000000011111111, 500 },   // 39
  { 0b0000000111111111, 500 },   // 40
  { 0b0000001111111111, 500 },   // 41
  { 0b0000011111111111, 500 },   // 42
  { 0b0000111111111111, 500 },   // 43
  { 0b0001111111111111, 500 },   // 44
  { 0b0011111111111111, 500 },   // 45
  { 0b0111111111111111, 500 },   // 46
  { 0b1111111111111111, 500 },   // 47
  { 0b1111111111111110, 500 },   // 48
  { 0b1111111111111100, 500 },   // 49
  { 0b1111111111111000, 500 },   // 50
  { 0b1111111111110000, 500 },   // 51
  { 0b1111111111100000, 500 },   // 52
  { 0b1111111111000000, 500 },   // 53
  { 0b1111111110000000, 500 },   // 54
  { 0b1111111100000000, 500 },   // 55
  { 0b1111111000000000, 500 },   // 56
  { 0b1111110000000000, 500 },   // 57
  { 0b1111100000000000, 500 },   // 58
  { 0b1111000000000000, 500 },   // 59
  { 0b1110000000000000, 500 },   // 60
  { 0b1100000000000000, 500 },   // 61
  { 0b1000000000000000, 500 },   // 62
  { 0b0000000000000000, 500 },   // 63
};
#define PATTERN1_STEPS (sizeof(pattern1) / sizeof(pattern1[0]))

// ----- SX1509 I/O expander - one board, its address is found at startup (FindSX1509()) -----
#define DEFINED_OUTPUTS 16
SX1509 io;
byte sx1509Address = 0;    // address the board answered at, 0 = not found
bool sx1509Ok = false;     // board found and initialized in SetupSensors()
#define SX1509_REG_DATA_B 0x10   // RegDataB (pins 15-8), RegDataA (pins 7-0) follows at 0x11 - UpdateLights() writes both at once
#define SX1509_VALID_COUNT 4
const byte SX1509_VALID_ADDRESS[SX1509_VALID_COUNT] = {0x3E, 0x3F, 0x70, 0x71}; // set by the ADDR jumpers
const byte SX1509_LED_PIN[DEFINED_OUTPUTS] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}; // output index -> SX1509 pin
#define PIN_CHECK_SETTLE_MS 20   // wait after an update before reading the pins back
void UpdateLights(String command);

// ----- OLED display -----
String oledString[4] = {"Line 1", "Line 2", "Line 3", "Line 4"};
#define OLED_RESET     -1 // Reset pin # (or -1 if sharing Arduino reset pin)
#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 64 // OLED display height, in pixels
#define SCREEN_ADDRESS 0x3C ///< See datasheet for Address; 0x3D for 128x64, 0x3C for 128x32
Adafruit_SSD1306 oledDisplay(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// temporary string
char tmpStr[256];
