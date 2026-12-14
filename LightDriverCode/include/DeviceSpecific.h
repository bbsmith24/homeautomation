/*
  LightDriverCode - standalone light driver, no WiFi/MQTT
  By: Brian Smith
  License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

  DeviceSpecific.h - light hardware, display and the hard-coded pattern
*/
#include <SparkFunSX1509.h>

// firmware version shown on the display at startup - bump when releasing
#define FW_VERSION "1.0.0"
#define DEVICE_NAME "LightDriverCode"

// ----- OTA access point -----
// WiFi never joins a network - the controller runs its own access point, named DEVICE_NAME plus
// the last 4 hex digits of its MAC so several controllers don't clash. Join it from a phone or
// laptop and go to http://192.168.42.99/update (any other page redirects there)
String WIFI_HOSTNAME = DEVICE_NAME;   // suffix added in setup()
IPAddress apIP(192, 168, 42, 99);
IPAddress apGateway(192, 168, 42, 99);
IPAddress apSubnet(255, 255, 255, 0);
#define DNS_PORT 53
DNSServer dnsServer;          // captive portal - every DNS name resolves here so the page opens automatically
AsyncWebServer server(80);    // Server on port 80 (HTTP)
unsigned long ota_progress_millis = 0;

// ----- pattern -----
// The MQTT version took a 3 x 16 bit command for all controllers ("MQTTXMAS/Command") and each
// controller drove its 16 lights from one of the three words, picked on its setup page.
// Here the same 3 words come from pattern1, and MESSAGE_SEGMENT picks the word this controller uses.
#define MESSAGE_SEGMENTS 3
#define MESSAGE_SEGMENT 0   // 0 = first 16 bits, 1 = second 16 bits, 2 = third 16 bits

// one step of the pattern:
//   bits[0..2]  - the 3 x 16 bit words, written the way LightDriverMQTT shows them: the leftmost
//                 bit (bit 15) is port 1 (SX1509_LED_PIN[0]), the rightmost (bit 0) is port 16.
//                 1 = light on, 0 = off
//   durationMs  - how long this step stays on before the next one, in milliseconds
// loop() plays the steps in order and starts over after the last one. Add, remove or edit
// rows freely - the step count comes from the array size.
struct PatternStep
{
  uint16_t bits[MESSAGE_SEGMENTS];
  uint32_t durationMs;
};

// seeded from LightDriverMQTT's timer: word 0 is its pattern1, words 1 and 2 are the single
// bit it walks across them (16 steps then all off), 250 ms is its default frame delay
const PatternStep pattern1[] =
{
//    word 0 (segment 0)  word 1 (segment 1)  word 2 (segment 2)   ms
  { { 0b0000000000000001, 0b0000000000000001, 0b1000000000000000 }, 250 },   // 0
  { { 0b0000000000000010, 0b0000000000000010, 0b0100000000000000 }, 250 },   // 1
  { { 0b0000000000000100, 0b0000000000000100, 0b0010000000000000 }, 250 },   // 2
  { { 0b0000000000001000, 0b0000000000001000, 0b0001000000000000 }, 250 },   // 3
  { { 0b0000000000010000, 0b0000000000010000, 0b0000100000000000 }, 250 },   // 4
  { { 0b0000000000100000, 0b0000000000100000, 0b0000010000000000 }, 250 },   // 5
  { { 0b0000000001000000, 0b0000000001000000, 0b0000001000000000 }, 250 },   // 6
  { { 0b0000000010000000, 0b0000000010000000, 0b0000000100000000 }, 250 },   // 7
  { { 0b0000000100000000, 0b0000000100000000, 0b0000000010000000 }, 250 },   // 8
  { { 0b0000001000000000, 0b0000001000000000, 0b0000000001000000 }, 250 },   // 9
  { { 0b0000010000000000, 0b0000010000000000, 0b0000000000100000 }, 250 },   // 10
  { { 0b0000100000000000, 0b0000100000000000, 0b0000000000010000 }, 250 },   // 11
  { { 0b0001000000000000, 0b0001000000000000, 0b0000000000001000 }, 250 },   // 12
  { { 0b0010000000000000, 0b0010000000000000, 0b0000000000000100 }, 250 },   // 13
  { { 0b0100000000000000, 0b0100000000000000, 0b0000000000000010 }, 250 },   // 14
  { { 0b1000000000000000, 0b1000000000000000, 0b0000000000000001 }, 250 },   // 15
  { { 0b1010101010101010, 0b0000000000000000, 0b0000000000000000 }, 250 },   // 16
  { { 0b1010101010101010, 0b0000000000000001, 0b1000000000000000 }, 250 },   // 17
  { { 0b1010101010101010, 0b0000000000000010, 0b0100000000000000 }, 250 },   // 18
  { { 0b1010101010101010, 0b0000000000000100, 0b0010000000000000 }, 250 },   // 19
  { { 0b0101010101010101, 0b0000000000001000, 0b0001000000000000 }, 250 },   // 20
  { { 0b0101010101010101, 0b0000000000010000, 0b0000100000000000 }, 250 },   // 21
  { { 0b0101010101010101, 0b0000000000100000, 0b0000010000000000 }, 250 },   // 22
  { { 0b0101010101010101, 0b0000000001000000, 0b0000001000000000 }, 250 },   // 23
  { { 0b1111111100000000, 0b0000000010000000, 0b0000000100000000 }, 250 },   // 24
  { { 0b1111111100000000, 0b0000000100000000, 0b0000000010000000 }, 250 },   // 25
  { { 0b1111111100000000, 0b0000001000000000, 0b0000000001000000 }, 250 },   // 26
  { { 0b1111111100000000, 0b0000010000000000, 0b0000000000100000 }, 250 },   // 27
  { { 0b0000000011111111, 0b0000100000000000, 0b0000000000010000 }, 250 },   // 28
  { { 0b0000000011111111, 0b0001000000000000, 0b0000000000001000 }, 250 },   // 29
  { { 0b0000000011111111, 0b0010000000000000, 0b0000000000000100 }, 250 },   // 30
  { { 0b0000000011111111, 0b0100000000000000, 0b0000000000000010 }, 250 },   // 31
  { { 0b0000000000000001, 0b1000000000000000, 0b0000000000000001 }, 250 },   // 32
  { { 0b0000000000000011, 0b0000000000000000, 0b0000000000000000 }, 250 },   // 33
  { { 0b0000000000000111, 0b0000000000000001, 0b1000000000000000 }, 250 },   // 34
  { { 0b0000000000001111, 0b0000000000000010, 0b0100000000000000 }, 250 },   // 35
  { { 0b0000000000011111, 0b0000000000000100, 0b0010000000000000 }, 250 },   // 36
  { { 0b0000000000111111, 0b0000000000001000, 0b0001000000000000 }, 250 },   // 37
  { { 0b0000000001111111, 0b0000000000010000, 0b0000100000000000 }, 250 },   // 38
  { { 0b0000000011111111, 0b0000000000100000, 0b0000010000000000 }, 250 },   // 39
  { { 0b0000000111111111, 0b0000000001000000, 0b0000001000000000 }, 250 },   // 40
  { { 0b0000001111111111, 0b0000000010000000, 0b0000000100000000 }, 250 },   // 41
  { { 0b0000011111111111, 0b0000000100000000, 0b0000000010000000 }, 250 },   // 42
  { { 0b0000111111111111, 0b0000001000000000, 0b0000000001000000 }, 250 },   // 43
  { { 0b0001111111111111, 0b0000010000000000, 0b0000000000100000 }, 250 },   // 44
  { { 0b0011111111111111, 0b0000100000000000, 0b0000000000010000 }, 250 },   // 45
  { { 0b0111111111111111, 0b0001000000000000, 0b0000000000001000 }, 250 },   // 46
  { { 0b1111111111111111, 0b0010000000000000, 0b0000000000000100 }, 250 },   // 47
  { { 0b1111111111111110, 0b0100000000000000, 0b0000000000000010 }, 250 },   // 48
  { { 0b1111111111111100, 0b1000000000000000, 0b0000000000000001 }, 250 },   // 49
  { { 0b1111111111111000, 0b0000000000000000, 0b0000000000000000 }, 250 },   // 50
  { { 0b1111111111110000, 0b0000000000000001, 0b1000000000000000 }, 250 },   // 51
  { { 0b1111111111100000, 0b0000000000000010, 0b0100000000000000 }, 250 },   // 52
  { { 0b1111111111000000, 0b0000000000000100, 0b0010000000000000 }, 250 },   // 53
  { { 0b1111111110000000, 0b0000000000001000, 0b0001000000000000 }, 250 },   // 54
  { { 0b1111111100000000, 0b0000000000010000, 0b0000100000000000 }, 250 },   // 55
  { { 0b1111111000000000, 0b0000000000100000, 0b0000010000000000 }, 250 },   // 56
  { { 0b1111110000000000, 0b0000000001000000, 0b0000001000000000 }, 250 },   // 57
  { { 0b1111100000000000, 0b0000000010000000, 0b0000000100000000 }, 250 },   // 58
  { { 0b1111000000000000, 0b0000000100000000, 0b0000000010000000 }, 250 },   // 59
  { { 0b1110000000000000, 0b0000001000000000, 0b0000000001000000 }, 250 },   // 60
  { { 0b1100000000000000, 0b0000010000000000, 0b0000000000100000 }, 250 },   // 61
  { { 0b1000000000000000, 0b0000100000000000, 0b0000000000010000 }, 250 },   // 62
  { { 0b0000000000000000, 0b0001000000000000, 0b0000000000001000 }, 250 },   // 63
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
