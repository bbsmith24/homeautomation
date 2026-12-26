/*
  LightDriverCode - standalone light driver, no WiFi/MQTT
  By: Brian Smith
  License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

  DeviceSpecific.h - light hardware, display, schedule and pattern storage
*/
#include <vector>
#include <LittleFS.h>
#include <SparkFunSX1509.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>

// firmware version shown on the display at startup - bump when releasing
#define FW_VERSION "1.7.0"
#define DEVICE_NAME "LightDriverCode"

// ----- clock and display schedule -----
// The setup page (http://192.168.42.99/) sends the phone/laptop's time, which sets the ESP32's
// clock. The pattern only plays between displayStartMin and displayEndMin (minutes after local
// midnight); outside that window every light is off. Start == end means all day, start > end runs
// overnight (e.g. 17:00 - 01:00). Until the clock has been set the pattern plays all the time.
// The ESP32 keeps its clock through a restart (OTA) but not through a power cycle - open the setup
// page again after power is restored. Start/end/time zone are saved in flash (Preferences). The
// time zone includes the daylight saving rule, so DST changes need no visit to the setup page.
Preferences prefs;
#define PREFS_NAMESPACE "lightdrv"
#define CLOCK_VALID_EPOCH 1700000000L   // anything before Nov 2023 means the clock was never set
volatile int displayStartMin = 0;       // 0 / 0 = all day until set on the setup page
volatile int displayEndMin = 0;
volatile int tzOffsetMin = 0;           // browser's getTimezoneOffset(): minutes UTC is ahead of local
// POSIX TZ rule from the setup page, with the daylight saving dates (e.g. "STD5DST4,M3.2.0/2,M11.1.0/2")
// so the clock changes by itself. Saved in flash as "tz"; empty = fixed tzOffsetMin. Under tzMux
#define TZ_RULE_MAX 64
char tzRule[TZ_RULE_MAX] = "";
portMUX_TYPE tzMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool statusDirty = true;       // web handler changed clock/schedule - loop() redraws the OLED
// inside the window the pattern plays for patternRunMin out of every patternCycleMin minutes,
// counted from the display start time (start 17:00, 10 / 15 = 17:00-17:10, 17:15-17:25, ...); the
// default lights the rest of each cycle. Set on the setup page and saved in flash ("run", "cycle").
// Counting from the start time (not midnight) lets any cycle length work across midnight
#define PATTERN_RUN_MIN_DEFAULT 10
#define PATTERN_CYCLE_MIN_DEFAULT 15
#define PATTERN_CYCLE_MIN_MAX 1440   // one day
volatile int patternRunMin = PATTERN_RUN_MIN_DEFAULT;      // 0 .. patternCycleMin (0 = never, = cycle = always)
volatile int patternCycleMin = PATTERN_CYCLE_MIN_DEFAULT;  // 1 .. PATTERN_CYCLE_MIN_MAX
// LIGHTS_MANUAL - a light's button on the setup page was pressed: the lights hold what the buttons
// set (starting from what was on at the time) and the schedule waits until "Resume schedule" or
// "Play pattern now" is pressed
// LIGHTS_DEFAULT - inside the window when the pattern isn't playing: the pattern file's default
// lights (defaultBits, all on if the file has no [default] section)
enum LightsMode { LIGHTS_OFF, LIGHTS_PATTERN, LIGHTS_DEFAULT, LIGHTS_MANUAL };
volatile LightsMode lightsMode = LIGHTS_PATTERN; // what loop() is doing now - set by CheckSchedule()
// "Play pattern now" on the setup page: the web handler sets playNowRequested, loop() plays the
// pattern through once from step 0 (even outside the display window) then goes back to whatever
// the schedule says (default / off / pattern)
volatile bool playNowRequested = false;
volatile bool playNowActive = false;
volatile bool stopNowRequested = false;  // "Stop" - end a play now run early, back to the schedule
// per-light buttons: the web handler XORs the pressed lights into pendingToggles (bit 15 = port 1)
// or sets resumeRequested; loop() applies them (TakeManualRequests())
volatile uint16_t pendingToggles = 0;
volatile bool resumeRequested = false;
portMUX_TYPE toggleMux = portMUX_INITIALIZER_UNLOCKED;
uint16_t manualBits = 0;                // lights held in LIGHTS_MANUAL - only loop() touches it
volatile uint16_t outputBits = 0;       // lights on right now (bit 15 = port 1) - for the setup page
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
//   bits        - the 16 lights: the leftmost bit (bit 15) is port 1 (SX1509_LED_PIN[0]), the
//                 rightmost (bit 0) is port 16. 1 = light on, 0 = off
//   durationMs  - how long this step stays on before the next one, in milliseconds
// loop() plays the steps in order and starts over after the last one.
// The steps come from a pattern file uploaded on the setup page and saved in flash (LittleFS,
// PATTERN_FILE) - see patterns/pattern1.txt for the format. With no file (or a bad one) the
// built-in pattern1[] below plays.
struct PatternStep
{
  uint16_t bits;
  uint32_t durationMs;
};
// built-in default - played until a pattern file is uploaded on the setup page (or if the
// saved file can't be read). An upload replaces it; patterns/pattern1.txt is the same steps
// one light at a time: all off, port 16 up to port 1, then back down - loops to all off.
// The pattern file can also have a default section - see defaultBits below
const PatternStep pattern1[] =
{
//  port 1 ... port 16    ms
  { 0b0000000000000000, 500 },   // 0
  { 0b0000000000000001, 500 },   // 1
  { 0b0000000000000010, 500 },   // 2
  { 0b0000000000000100, 500 },   // 3
  { 0b0000000000001000, 500 },   // 4
  { 0b0000000000010000, 500 },   // 5
  { 0b0000000000100000, 500 },   // 6
  { 0b0000000001000000, 500 },   // 7
  { 0b0000000010000000, 500 },   // 8
  { 0b0000000100000000, 500 },   // 9
  { 0b0000001000000000, 500 },   // 10
  { 0b0000010000000000, 500 },   // 11
  { 0b0000100000000000, 500 },   // 12
  { 0b0001000000000000, 500 },   // 13
  { 0b0010000000000000, 500 },   // 14
  { 0b0100000000000000, 500 },   // 15
  { 0b1000000000000000, 500 },   // 16
  { 0b0100000000000000, 500 },   // 17
  { 0b0010000000000000, 500 },   // 18
  { 0b0001000000000000, 500 },   // 19
  { 0b0000100000000000, 500 },   // 20
  { 0b0000010000000000, 500 },   // 21
  { 0b0000001000000000, 500 },   // 22
  { 0b0000000100000000, 500 },   // 23
  { 0b0000000010000000, 500 },   // 24
  { 0b0000000001000000, 500 },   // 25
  { 0b0000000000100000, 500 },   // 26
  { 0b0000000000010000, 500 },   // 27
  { 0b0000000000001000, 500 },   // 28
  { 0b0000000000000100, 500 },   // 29
  { 0b0000000000000010, 500 },   // 30
  { 0b0000000000000001, 500 },   // 31
};
#define PATTERN1_STEPS (sizeof(pattern1) / sizeof(pattern1[0]))

#define PATTERN_FILE "/pattern.txt"
#define MAX_PATTERN_STEPS 2000           // 16 KB of steps
#define MAX_PATTERN_FILE_BYTES 65536     // upload size limit
#define MAX_STEP_MS 3600000UL            // one hour
std::vector<PatternStep> pattern;        // steps being played - only loop() touches it
std::vector<PatternStep> *pendingPattern = nullptr;   // new steps from an upload, swapped in by loop()
// default lights - shown inside the display window whenever the pattern isn't playing. From the
// pattern file's default section: a "[default]" line, then one line of 16 characters of 0/1 with
// no time ("[pattern]" goes before the steps). No default section (or the built-in pattern1) = all on
#define DEFAULT_ALL_ON 0xFFFF
uint16_t defaultBits = DEFAULT_ALL_ON;            // what loop() shows - only loop() touches it
uint16_t pendingDefaultBits = DEFAULT_ALL_ON;     // with pendingPattern, under patternMux
volatile bool patternHasDefault = false;          // for the setup page: the file had a default section
volatile uint16_t defaultBitsShown = DEFAULT_ALL_ON;   // for the setup page
portMUX_TYPE patternMux = portMUX_INITIALIZER_UNLOCKED;
volatile size_t patternStepCount = 0;    // for the setup page (runs in the web server's task)
volatile bool patternFromFile = false;   // false = built-in pattern1[]
// light names for the setup page's buttons, from the pattern file's "# port N = name" lines
// (LightDriverSetup writes them). Set at startup and by the upload handler, only read by web pages
String portNames[16];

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
