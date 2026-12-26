/*
  LightDriverCode - standalone light driver
    By: Brian Smith
    License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

    Copy of ChristmasLights with MQTT and the setup page removed. Instead of taking
    "MQTTXMAS/Command" messages, loop() plays the pattern file uploaded on the setup page.
    WiFi only runs its own access point (StartAP()) - it never joins a network. The access point
    serves a setup page at / (current time - sets the ESP32 clock from the browser - plus display
    start/end times) and ElegantOTA updates at /update. The pattern only plays inside the display window.

*/
#define DEBUG_VERBOSE
#define USE_DISPLAY

#include <Arduino.h>
#include <WiFi.h>               //
#include <DNSServer.h>          // captive portal DNS for the OTA access point
#include <ESPAsyncWebServer.h>  // https://github.com/me-no-dev/ESPAsyncWebServer
// async mode is set by -D ELEGANTOTA_USE_ASYNC_WEBSERVER=1 in platformio.ini
#include <ElegantOTA.h>         // https://github.com/ayushsharma82/ElegantOTA
#include <Wire.h>               //
#include <Adafruit_GFX.h>       // https://github.com/adafruit/Adafruit-GFX-Library
#include <Adafruit_SSD1306.h>   // https://github.com/adafruit/Adafruit_SSD1306
#include "DeviceSpecific.h"
// forward declarations (the Arduino IDE generated these automatically for .ino files)
void PlayPattern();
void ShowStep(size_t stepIdx);
void RefreshOLED(int fontSize);
void SetupSensors();
byte FindSX1509();
byte WriteSX1509Data(uint16_t portData);
void CheckSX1509Pins(uint16_t portData, byte writeErr);
void StartAP();
void OTA_Setup();
void onOTAStart();
void onOTAProgress(size_t current, size_t final);
void onOTAEnd(bool success);
void Setup_WebPages();
bool ParsePattern(const String &text, std::vector<PatternStep> &steps, uint16_t &defaultOut, bool &hasDefault, String &err);
bool ParseBits(const char *token, uint16_t &word);
void UseBuiltInPattern();
void LoadPattern();
void TakePendingPattern();
void PatternUploadChunk(AsyncWebServerRequest *request, const String &filename, size_t index, uint8_t *data, size_t len, bool final);
String PatternInfoString();
String patternUpload;              // pattern file being uploaded (web server's task only)
bool patternUploadTooBig = false;
void LoadSettings();
void ApplyTimeZone(int offsetMin);
bool ApplyTimeZoneRule(const char *rule, long long checkEpoch, int checkOffsetMin);
String TzRuleNow();
bool SetClockFromRequest(AsyncWebServerRequest *request);
bool ClockSet();
String ClockString();
String MinutesToHHMM(int minutes);
int HHMMToMinutes(const String &hhmm);
bool InDisplayWindow();
bool ValidPatternSchedule(int cycle, int run);
int WholeNumber(const String &text);
LightsMode LightsModeNow();
const char *LightsModeName(LightsMode mode);
void EnterLightsMode(LightsMode mode);
void CheckSchedule();
void ShowScheduleStatus();
void StartPlayNow();
void EndPlayNow();
void TakeManualRequests();
String BitsString(uint16_t bits);
void ParsePortNames(const String &text, String *names);
String HtmlEscape(const String &text);
String LightButtonsHtml();

// pattern playback state
size_t patternStep = 0;               // step currently shown
unsigned long stepStartMillis = 0;    // when it was shown
//
// show one pattern step - this controller's word as the same 16 character '0'/'1' string
// the MQTT command carried (first character = bit 15 = port 1), then UpdateLights() as before
//
void ShowStep(size_t stepIdx)
{
  String bitStr = BitsString(pattern[stepIdx].bits);
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Pattern] step %u: %s (%u ms)\n", (unsigned)stepIdx, bitStr.c_str(), (unsigned)pattern[stepIdx].durationMs);
  #endif
  UpdateLights(bitStr);
}
// 16 lights as '0'/'1' characters - first character = bit 15 = port 1
String BitsString(uint16_t bits)
{
  char bitStr[DEFINED_OUTPUTS + 1];
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    bitStr[idx] = (bits & (1u << (15 - idx))) ? '1' : '0';
  }
  bitStr[DEFINED_OUTPUTS] = '\0';
  return String(bitStr);
}
//
// non-blocking pattern player - called every pass of loop(). Moves to the next step once the
// current one has been shown for its durationMs, wrapping to step 0 after the last.
// Timing runs from when each step was due, not when loop() got to it, so a slow pass
// doesn't stretch the whole pattern
//
void PlayPattern()
{
  if(millis() - stepStartMillis < pattern[patternStep].durationMs)
  {
    return;
  }
  stepStartMillis += pattern[patternStep].durationMs;
  patternStep = (patternStep + 1) % pattern.size();
  if((patternStep == 0) && playNowActive)
  {
    EndPlayNow();   // played through once - back to the schedule
    return;
  }
  // way behind (e.g. a long stall) - restart the timing rather than racing through steps to catch up
  if(millis() - stepStartMillis >= pattern[patternStep].durationMs)
  {
    stepStartMillis = millis();
  }
  ShowStep(patternStep);
}
//
// set all 16 outputs from a 16 character '0'/'1' string - first character is SX1509_LED_PIN[0]
// outputs are active low ('1' = on = LOW). Builds the whole port value and writes RegDataB/RegDataA
// in one I2C transaction - io.digitalWrite() costs 3 I2C transactions per pin (read direction,
// read data, write data), 48 per update. All 16 pins are outputs (SetupSensors) so writing the
// data registers directly is safe. Missing characters (short string) are off
//
void UpdateLights(String payloadStr)
{
  uint16_t portData = 0xFFFF;   // all off
  uint16_t bits = 0;
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    if(payloadStr.charAt(idx) == '1')
    {
      portData &= ~(1u << SX1509_LED_PIN[idx]);
      bits |= (1u << (15 - idx));
    }
  }
  outputBits = bits;   // what should be on - the setup page's buttons show it
  if(!sx1509Ok)
  {
    return;   // no SX1509 found at startup - see the display
  }
  byte err = WriteSX1509Data(portData);
  #ifdef DEBUG_VERBOSE
    if(err != 0)
    {
      Serial.printf("[Lights] SX1509 write failed, I2C error %d\n", err);
    }
  #endif
  CheckSX1509Pins(portData, err);
}
//
// write all 16 outputs - RegDataB (pins 15-8) then RegDataA (pins 7-0), the SX1509 auto-increments
// the register address. The same bytes the SparkFun library's digitalWrite() writes, all pins at once
//
byte WriteSX1509Data(uint16_t portData)
{
  Wire.beginTransmission(sx1509Address);
  Wire.write(SX1509_REG_DATA_B);
  Wire.write((uint8_t)(portData >> 8));
  Wire.write((uint8_t)(portData & 0xFF));
  return Wire.endTransmission();
}
//
// read the pins back after an update. Reading RegData returns the level actually on each pin, not
// the value written, so an output commanded on (LOW) that reads HIGH is one the SX1509 can't pull
// down - its load draws more than the pin can sink, or the supply sagged. If every pin reads as
// commanded but a light stays off, the problem is past the SX1509 (driver board, wiring, light,
// or - as with relays run from the ESP32's USB 5V pin - not enough supply current for the coils).
// Result: OLED line 3, and the serial monitor with DEBUG_VERBOSE, e.g.
//   "ok sent 1001000000000001"
//   "BAD ports 12,15 sent 1111111111111111 read 1111111111101101"
// strings use the command's order - first character is port 1 (SX1509_LED_PIN[0]), '1' = on
//
void CheckSX1509Pins(uint16_t portData, byte writeErr)
{
  char sentStr[DEFINED_OUTPUTS + 1];
  char readStr[DEFINED_OUTPUTS + 1];
  char badStr[64] = "";
  uint16_t readData = 0;
  byte err = writeErr;
  if(err == 0)
  {
    delay(PIN_CHECK_SETTLE_MS);
    Wire.beginTransmission(sx1509Address);
    Wire.write(SX1509_REG_DATA_B);
    err = Wire.endTransmission(false);   // repeated start, then read RegDataB and RegDataA
    if((err == 0) && (Wire.requestFrom(sx1509Address, (uint8_t)2) == 2))
    {
      readData = ((uint16_t)Wire.read() << 8);
      readData |= Wire.read();
    }
    else if(err == 0)
    {
      err = 0xFF;   // no data returned
    }
  }
  int badCount = 0;
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    uint16_t bit = 1u << SX1509_LED_PIN[idx];
    sentStr[idx] = (portData & bit) ? '0' : '1';   // active low - LOW = on
    readStr[idx] = (readData & bit) ? '0' : '1';
    if((err == 0) && (sentStr[idx] != readStr[idx]))
    {
      int len = strlen(badStr);
      snprintf(badStr + len, sizeof(badStr) - len, "%s%d", badCount ? "," : "", idx + 1);
      badCount++;
    }
  }
  sentStr[DEFINED_OUTPUTS] = '\0';
  readStr[DEFINED_OUTPUTS] = '\0';
  String oledStatus;
  if(err != 0)
  {
    sprintf(tmpStr, "I2C error %d sent %s", err, sentStr);
    oledStatus = "I2C error";
  }
  else if(badCount)
  {
    sprintf(tmpStr, "BAD ports %s sent %s read %s", badStr, sentStr, readStr);
    oledStatus = String("BAD ") + badStr;
  }
  else
  {
    sprintf(tmpStr, "ok sent %s", sentStr);
    oledStatus = "pins ok";
  }
  // the OLED shares the I2C bus - redraw only when the status changes
  if(oledString[3] != oledStatus)
  {
    oledString[3] = oledStatus;
    RefreshOLED(1);
  }
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Lights] %s\n", tmpStr);
  #endif
}
//
// main setup
//
void setup()
{
  Serial.begin(115200);
  delay(10000);
  #ifdef DEBUG_VERBOSE
    Serial.println(DEVICE_NAME " " FW_VERSION);
    Serial.println("===============");
  #endif

  // OLED display setup
  if(!oledDisplay.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS))
  {
    #ifdef DEBUG_VERBOSE
      Serial.println(F("SSD1306 allocation failed"));
    #endif
    for(;;); // Don't proceed, loop forever
  }
  // pattern file from flash - built-in pattern1 if there isn't a good one
  LoadPattern();

  oledString[0] = DEVICE_NAME " " FW_VERSION;
  sprintf(tmpStr, "%s %u steps", patternFromFile ? "file" : "pattern1", (unsigned)pattern.size());
  oledString[1] = tmpStr;
  oledString[2] = "-----";
  oledString[3] = "-----";
  RefreshOLED(1);

  SetupSensors();

  // saved display window and time zone (the clock itself survives a restart, not a power cycle)
  LoadSettings();

  // access point - no network connection is attempted
  StartAP();
  Setup_WebPages();
  OTA_Setup();

  // lights for the current time - pattern step 0, the default lights or all off. PlayPattern() takes it from here
  lightsMode = LightsModeNow();
  EnterLightsMode(lightsMode);
  ShowScheduleStatus();
}
//
// main loop
//
void loop()
{
  TakePendingPattern();
  if(stopNowRequested)
  {
    stopNowRequested = false;
    playNowRequested = false;
    if(playNowActive)
    {
      #ifdef DEBUG_VERBOSE
        Serial.println("[Schedule] play now stopped");
      #endif
      EndPlayNow();
    }
  }
  if(playNowRequested)
  {
    StartPlayNow();
  }
  TakeManualRequests();
  CheckSchedule();
  if(lightsMode == LIGHTS_PATTERN)
  {
    PlayPattern();
  }
  dnsServer.processNextRequest();
  ElegantOTA.loop();
}
// ================================ begin pattern file functions ================================
// parse a pattern file into steps. One step per line: 16 '0'/'1' characters (first = port 1)
// then the time in ms, separated by spaces/tabs. Blank lines and anything after '#' or '//' are
// ignored; '{', '}', ',' and a "0b" prefix are skipped so lines copied from the old pattern1[]
// array ({ 0b0000000000000001, 500 },) work too. A "[pattern]" line starts the steps (optional),
// a "[default]" line the default section: one line of 16 '0'/'1' characters with no time, returned
// in defaultOut with hasDefault set (no section - all on, hasDefault false).
// On error returns false with the line in err
//
bool ParsePattern(const String &text, std::vector<PatternStep> &steps, uint16_t &defaultOut, bool &hasDefault, String &err)
{
  steps.clear();
  defaultOut = DEFAULT_ALL_ON;
  hasDefault = false;
  bool inDefault = false;
  int lineNo = 0;
  int pos = 0;
  int textLen = text.length();
  while(pos < textLen)
  {
    int eol = text.indexOf('\n', pos);
    if(eol < 0)
    {
      eol = textLen;
    }
    String line = text.substring(pos, eol);
    pos = eol + 1;
    lineNo++;
    int cut = line.indexOf('#');
    if(cut >= 0)
    {
      line.remove(cut);
    }
    cut = line.indexOf("//");
    if(cut >= 0)
    {
      line.remove(cut);
    }
    line.replace('\r', ' ');
    line.trim();
    if(line.startsWith("["))
    {
      String section = line;
      section.toLowerCase();
      if(section == "[pattern]")
      {
        inDefault = false;
      }
      else if(section == "[default]")
      {
        inDefault = true;
      }
      else
      {
        err = "line " + String(lineNo) + ": unknown section \"" + line + "\" - only [pattern] and [default]";
        return false;
      }
      continue;
    }
    line.replace('{', ' ');
    line.replace('}', ' ');
    line.replace(',', ' ');
    line.replace('\t', ' ');
    line.trim();
    if(line.length() == 0)
    {
      continue;
    }
    char bitsTok[40], msTok[16], extraTok[8];
    int count = sscanf(line.c_str(), "%39s %15s %7s", bitsTok, msTok, extraTok);
    uint16_t word = 0;
    if(inDefault)
    {
      if(count != 1)
      {
        err = "line " + String(lineNo) + ": the default is 16 bits with no time, got \"" + line + "\"";
        return false;
      }
      if(hasDefault)
      {
        err = "line " + String(lineNo) + ": the default section can only have one line";
        return false;
      }
      if(!ParseBits(bitsTok, word))
      {
        err = "line " + String(lineNo) + ": need " + String(DEFINED_OUTPUTS) + " characters of 0 or 1 (\"" + bitsTok + "\")";
        return false;
      }
      defaultOut = word;
      hasDefault = true;
      continue;
    }
    if(count != 2)
    {
      err = "line " + String(lineNo) + ": expected 16 bits then a time in ms, got \"" + line + "\"";
      return false;
    }
    if(!ParseBits(bitsTok, word))
    {
      err = "line " + String(lineNo) + ": need " + String(DEFINED_OUTPUTS) + " characters of 0 or 1 (\"" + bitsTok + "\")";
      return false;
    }
    char *msEnd;
    unsigned long ms = strtoul(msTok, &msEnd, 10);
    if((*msEnd != '\0') || (msTok[0] == '-') || (ms < 1) || (ms > MAX_STEP_MS))
    {
      err = "line " + String(lineNo) + ": time must be 1 to " + String(MAX_STEP_MS) + " ms (\"" + msTok + "\")";
      return false;
    }
    if(steps.size() >= MAX_PATTERN_STEPS)
    {
      err = "line " + String(lineNo) + ": more than " + String(MAX_PATTERN_STEPS) + " steps";
      return false;
    }
    steps.push_back({ word, (uint32_t)ms });
  }
  if(steps.empty())
  {
    err = "no steps in the file";
    return false;
  }
  return true;
}
// 16 '0'/'1' characters (optional "0b" prefix), first = bit 15 = port 1. False if not
bool ParseBits(const char *token, uint16_t &word)
{
  const char *bits = token;
  if((bits[0] == '0') && ((bits[1] == 'b') || (bits[1] == 'B')))
  {
    bits += 2;
  }
  if(strlen(bits) != DEFINED_OUTPUTS)
  {
    return false;
  }
  word = 0;
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    if((bits[idx] != '0') && (bits[idx] != '1'))
    {
      return false;
    }
    if(bits[idx] == '1')
    {
      word |= (1u << (15 - idx));
    }
  }
  return true;
}
// light names from a pattern file's "# port N = name" comment lines (as LightDriverSetup writes
// them) - names the file doesn't give are left empty, the buttons then say "Port N"
void ParsePortNames(const String &text, String *names)
{
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    names[idx] = "";
  }
  int pos = 0;
  int textLen = text.length();
  while(pos < textLen)
  {
    int eol = text.indexOf('\n', pos);
    if(eol < 0)
    {
      eol = textLen;
    }
    String line = text.substring(pos, eol);
    pos = eol + 1;
    line.trim();
    if(!line.startsWith("#"))
    {
      continue;
    }
    line.remove(0, 1);
    line.trim();
    String lower = line;
    lower.toLowerCase();
    if(!lower.startsWith("port"))
    {
      continue;
    }
    int eq = line.indexOf('=');
    if(eq < 0)
    {
      continue;
    }
    String numStr = line.substring(4, eq);
    numStr.trim();
    int port = numStr.toInt();
    if((port < 1) || (port > DEFINED_OUTPUTS) || (String(port) != numStr))
    {
      continue;
    }
    String name = line.substring(eq + 1);
    name.trim();
    names[port - 1] = name.substring(0, 40);
  }
}
// the pattern used with no (good) pattern file: the built-in pattern1[] (DeviceSpecific.h)
void UseBuiltInPattern()
{
  pattern.assign(pattern1, pattern1 + PATTERN1_STEPS);
  patternStepCount = pattern.size();
  patternFromFile = false;
  defaultBits = DEFAULT_ALL_ON;
  defaultBitsShown = DEFAULT_ALL_ON;
  patternHasDefault = false;
}
// at startup: mount LittleFS (formats the data partition the first time) and load PATTERN_FILE
void LoadPattern()
{
  UseBuiltInPattern();
  if(!LittleFS.begin(true))
  {
    #ifdef DEBUG_VERBOSE
      Serial.println("[Pattern] LittleFS mount failed - using built-in pattern1");
    #endif
    return;
  }
  if(!LittleFS.exists(PATTERN_FILE))
  {
    #ifdef DEBUG_VERBOSE
      Serial.println("[Pattern] no pattern file - using built-in pattern1");
    #endif
    return;
  }
  File file = LittleFS.open(PATTERN_FILE, "r");
  String text = file.readString();
  file.close();
  String err;
  std::vector<PatternStep> steps;
  uint16_t fileDefault;
  bool hasDefault;
  if(!ParsePattern(text, steps, fileDefault, hasDefault, err))
  {
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Pattern] %s: %s - using built-in pattern1\n", PATTERN_FILE, err.c_str());
    #endif
    return;
  }
  pattern.swap(steps);
  patternStepCount = pattern.size();
  patternFromFile = true;
  defaultBits = fileDefault;
  defaultBitsShown = fileDefault;
  patternHasDefault = hasDefault;
  ParsePortNames(text, portNames);
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Pattern] %u steps from %s\n", (unsigned)pattern.size(), PATTERN_FILE);
  #endif
}
// loop(): swap in steps from an upload (made in the web server's task) and start them at step 0
void TakePendingPattern()
{
  if(pendingPattern == nullptr)
  {
    return;
  }
  portENTER_CRITICAL(&patternMux);
  std::vector<PatternStep> *steps = pendingPattern;
  pendingPattern = nullptr;
  defaultBits = pendingDefaultBits;
  portEXIT_CRITICAL(&patternMux);
  pattern.swap(*steps);
  delete steps;
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Pattern] new pattern, %u steps, default %s\n", (unsigned)pattern.size(), BitsString(defaultBits).c_str());
  #endif
  patternStep = 0;
  // restart the pattern, or show the new default if that's what's on now
  if((lightsMode == LIGHTS_PATTERN) || (lightsMode == LIGHTS_DEFAULT))
  {
    EnterLightsMode(lightsMode);
  }
}
// ================================ end pattern file functions ================================
// ================================ begin clock/schedule functions ================================
// clock counts as set once it's past CLOCK_VALID_EPOCH - it starts at 1970 after power-up
bool ClockSet()
{
  return time(nullptr) > CLOCK_VALID_EPOCH;
}
// local time as "YYYY-MM-DD HH:MM:SS", or "not set"
String ClockString()
{
  if(!ClockSet())
  {
    return "not set";
  }
  time_t now = time(nullptr);
  struct tm tmNow;
  localtime_r(&now, &tmNow);
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmNow);
  return String(buf);
}
String MinutesToHHMM(int minutes)
{
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", minutes / 60, minutes % 60);
  return String(buf);
}
// "HH:MM" (what <input type=time> sends) -> minutes after midnight, -1 if not valid
int HHMMToMinutes(const String &hhmm)
{
  int hh, mm;
  if((sscanf(hhmm.c_str(), "%d:%d", &hh, &mm) != 2) || (hh < 0) || (hh > 23) || (mm < 0) || (mm > 59))
  {
    return -1;
  }
  return hh * 60 + mm;
}
// make rule the time zone in use (tzRule, TZ) - copied under tzMux, the web task reads it
static void SetTz(const char *rule)
{
  portENTER_CRITICAL(&tzMux);
  strlcpy(tzRule, rule, sizeof(tzRule));
  portEXIT_CRITICAL(&tzMux);
  setenv("TZ", rule, 1);
  tzset();
}
String TzRuleNow()
{
  char copy[TZ_RULE_MAX];
  portENTER_CRITICAL(&tzMux);
  strlcpy(copy, tzRule, sizeof(copy));
  portEXIT_CRITICAL(&tzMux);
  return String(copy);
}
// minutes UTC is ahead of local time at t (the getTimezoneOffset() sign) under the current TZ
static int LocalOffsetMin(time_t t)
{
  struct tm local, utc;
  localtime_r(&t, &local);
  gmtime_r(&t, &utc);
  int dayDiff = local.tm_yday - utc.tm_yday;
  if(local.tm_year != utc.tm_year)
  {
    dayDiff = (local.tm_year > utc.tm_year) ? 1 : -1;
  }
  int aheadMin = dayDiff * 1440 + (local.tm_hour * 60 + local.tm_min) - (utc.tm_hour * 60 + utc.tm_min);
  return -aheadMin;
}
// fixed local time = UTC - offsetMin, no daylight saving. getTimezoneOffset() and POSIX share the
// sign convention (both positive west of UTC), e.g. 300 (US Eastern standard) -> "LOC5:00"
void ApplyTimeZone(int offsetMin)
{
  char tz[24];
  int absMin = abs(offsetMin);
  snprintf(tz, sizeof(tz), "LOC%s%d:%02d", (offsetMin < 0) ? "-" : "", absMin / 60, absMin % 60);
  SetTz(tz);
}
// a POSIX TZ rule with daylight saving dates, from the setup page (tzRule() in its script). Only
// letters, digits and + - : , . / < > are allowed. With checkEpoch set, the rule has to give the
// browser's own offset at that time (checkOffsetMin) or it's turned down - a rule the ESP32 reads
// differently from the browser never gets used. false = not used, the time zone is unchanged
bool ApplyTimeZoneRule(const char *rule, long long checkEpoch, int checkOffsetMin)
{
  size_t len = strlen(rule);
  if((len < 4) || (len >= TZ_RULE_MAX))
  {
    return false;
  }
  for(size_t idx = 0; idx < len; idx++)
  {
    char ch = rule[idx];
    if(!isalnum((unsigned char)ch) && !strchr("+-:,./<>", ch))
    {
      return false;
    }
  }
  String before = TzRuleNow();
  SetTz(rule);
  if((checkEpoch > 0) && (LocalOffsetMin((time_t)checkEpoch) != checkOffsetMin))
  {
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Clock] time zone rule %s gives %d min, browser says %d - not used\n",
        rule, LocalOffsetMin((time_t)checkEpoch), checkOffsetMin);
    #endif
    SetTz(before.c_str());
    return false;
  }
  return true;
}
void LoadSettings()
{
  prefs.begin(PREFS_NAMESPACE, true);
  displayStartMin = prefs.getInt("start", 0);
  displayEndMin = prefs.getInt("end", 0);
  tzOffsetMin = prefs.getInt("tzoff", 0);
  String savedRule = prefs.getString("tz", "");
  int cycle = prefs.getInt("cycle", PATTERN_CYCLE_MIN_DEFAULT);
  int run = prefs.getInt("run", PATTERN_RUN_MIN_DEFAULT);
  prefs.end();
  if(!ValidPatternSchedule(cycle, run))
  {
    cycle = PATTERN_CYCLE_MIN_DEFAULT;
    run = PATTERN_RUN_MIN_DEFAULT;
  }
  patternCycleMin = cycle;
  patternRunMin = run;
  // saved rule (with daylight saving), or the fixed offset from older firmware / no rule sent
  if((savedRule.length() == 0) || !ApplyTimeZoneRule(savedRule.c_str(), 0, 0))
  {
    ApplyTimeZone(tzOffsetMin);
  }
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Clock] %s, display %s - %s, time zone %s\n", ClockString().c_str(),
      MinutesToHHMM(displayStartMin).c_str(), MinutesToHHMM(displayEndMin).c_str(), TzRuleNow().c_str());
  #endif
}
// set the ESP32 clock from the browser's "epoch" (UTC seconds), "tzoff" (getTimezoneOffset()) and
// "tz" (POSIX rule with the daylight saving dates; without it, or if it doesn't check out, the
// fixed tzoff is used) POST fields. Runs in the web server's task - only sets values, loop() does
// the I2C/OLED work
bool SetClockFromRequest(AsyncWebServerRequest *request)
{
  if(!request->hasParam("epoch", true) || !request->hasParam("tzoff", true))
  {
    return false;
  }
  long long epoch = atoll(request->getParam("epoch", true)->value().c_str());
  int offsetMin = request->getParam("tzoff", true)->value().toInt();
  if((epoch <= CLOCK_VALID_EPOCH) || (offsetMin < -16 * 60) || (offsetMin > 16 * 60))
  {
    return false;
  }
  struct timeval tv = { (time_t)epoch, 0 };
  settimeofday(&tv, nullptr);
  String savedBefore = TzRuleNow();
  String rule = request->hasParam("tz", true) ? request->getParam("tz", true)->value() : String("");
  bool ruleUsed = (rule.length() > 0) && ApplyTimeZoneRule(rule.c_str(), epoch, offsetMin);
  if(!ruleUsed)
  {
    ApplyTimeZone(offsetMin);
  }
  // flash only when something changed - the page sends this every time it opens
  if((offsetMin != tzOffsetMin) || (TzRuleNow() != savedBefore))
  {
    tzOffsetMin = offsetMin;
    prefs.begin(PREFS_NAMESPACE, false);
    prefs.putInt("tzoff", offsetMin);
    prefs.putString("tz", ruleUsed ? rule : String(""));
    prefs.end();
  }
  statusDirty = true;
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Clock] set to %s (time zone %s)\n", ClockString().c_str(), TzRuleNow().c_str());
  #endif
  return true;
}
// inside the display window? start == end is all day, start > end wraps past midnight.
// Clock not set yet - play anyway, so the lights aren't dark until someone opens the setup page
bool InDisplayWindow()
{
  if(!ClockSet() || (displayStartMin == displayEndMin))
  {
    return true;
  }
  time_t now = time(nullptr);
  struct tm tmNow;
  localtime_r(&now, &tmNow);
  int nowMin = tmNow.tm_hour * 60 + tmNow.tm_min;
  if(displayStartMin < displayEndMin)
  {
    return (nowMin >= displayStartMin) && (nowMin < displayEndMin);
  }
  return (nowMin >= displayStartMin) || (nowMin < displayEndMin);
}
// "0" .. "99999" -> the number, anything else (blank, sign, letters, too long) -> -1
int WholeNumber(const String &text)
{
  String trimmed = text;
  trimmed.trim();
  if((trimmed.length() == 0) || (trimmed.length() > 5))
  {
    return -1;
  }
  for(size_t idx = 0; idx < trimmed.length(); idx++)
  {
    if(!isdigit((unsigned char)trimmed[idx]))
    {
      return -1;
    }
  }
  return trimmed.toInt();
}
// every cycle minutes for run minutes: cycle 1 .. 1440, run 0 .. cycle
bool ValidPatternSchedule(int cycle, int run)
{
  return (cycle >= 1) && (cycle <= PATTERN_CYCLE_MIN_MAX) && (run >= 0) && (run <= cycle);
}
// what the lights should be doing now: off outside the display window; inside it the pattern for
// the first patternRunMin of every patternCycleMin, counted from the display start time (wrapping
// past midnight with the window), and the default lights for the rest. Before the clock is set
// the same cycle runs on time since power-up
LightsMode LightsModeNow()
{
  if(!InDisplayWindow())
  {
    return LIGHTS_OFF;
  }
  int cycle = patternCycleMin, run = patternRunMin;
  if(run <= 0)
  {
    return LIGHTS_DEFAULT;
  }
  if(run >= cycle)
  {
    return LIGHTS_PATTERN;
  }
  time_t now = time(nullptr);
  struct tm tmNow;
  localtime_r(&now, &tmNow);
  long secOfDay = tmNow.tm_hour * 3600L + tmNow.tm_min * 60L + tmNow.tm_sec;
  long sinceStart = (secOfDay - displayStartMin * 60L + 86400L) % 86400L;
  return ((sinceStart % (cycle * 60L)) < (run * 60L)) ? LIGHTS_PATTERN : LIGHTS_DEFAULT;
}
const char *LightsModeName(LightsMode mode)
{
  switch(mode)
  {
    case LIGHTS_OFF:     return "off";
    case LIGHTS_PATTERN: return "pattern";
    case LIGHTS_MANUAL:  return "manual";
    default:             return "default";
  }
}
// switch the outputs to a mode - the pattern always starts again from step 0
void EnterLightsMode(LightsMode mode)
{
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Schedule] lights %s at %s\n", LightsModeName(mode), ClockString().c_str());
  #endif
  if(mode == LIGHTS_PATTERN)
  {
    patternStep = 0;
    stepStartMillis = millis();
    ShowStep(patternStep);
  }
  else if(mode == LIGHTS_MANUAL)
  {
    UpdateLights(BitsString(manualBits));
  }
  else
  {
    // UpdateLights() treats missing characters as off, so "" = all off
    UpdateLights((mode == LIGHTS_DEFAULT) ? BitsString(defaultBits) : String(""));
  }
}
// once a second: change the lights when the mode changes (window opens/closes, pattern period
// starts/ends), and keep OLED line 1 (time, mode and window) current
void CheckSchedule()
{
  static unsigned long lastCheckMillis = 0;
  static int lastShownMin = -1;
  if(!statusDirty && (millis() - lastCheckMillis < 1000))
  {
    return;
  }
  lastCheckMillis = millis();
  LightsMode mode = LightsModeNow();
  // a "play now" run finishes its pass first - EndPlayNow() then switches to the schedule's mode.
  // Manual (light buttons) holds until "Resume schedule" or "Play pattern now"
  if(!playNowActive && (lightsMode != LIGHTS_MANUAL) && (mode != lightsMode))
  {
    lightsMode = mode;
    EnterLightsMode(mode);
    statusDirty = true;
  }
  time_t now = time(nullptr);
  int nowMin = (int)((now / 60) % 1440);
  if(statusDirty || (ClockSet() && (nowMin != lastShownMin)))
  {
    statusDirty = false;
    lastShownMin = nowMin;
    ShowScheduleStatus();
  }
}
// "Play pattern now" (loop(), after the web handler asked): play the pattern once from step 0,
// whatever the schedule says. Pressed again while playing - start over from step 0
void StartPlayNow()
{
  playNowRequested = false;
  playNowActive = true;
  lightsMode = LIGHTS_PATTERN;
  #ifdef DEBUG_VERBOSE
    Serial.println("[Schedule] play pattern now");
  #endif
  EnterLightsMode(LIGHTS_PATTERN);
  statusDirty = true;
}
// the "play now" pass is done - back to what the schedule says for this time
void EndPlayNow()
{
  playNowActive = false;
  LightsMode mode = LightsModeNow();
  lightsMode = mode;
  #ifdef DEBUG_VERBOSE
    Serial.println("[Schedule] play now finished");
  #endif
  EnterLightsMode(mode);
  statusDirty = true;
}
// light buttons (loop(), after the web handler asked): the first press switches to manual,
// starting from the lights that were on; "Resume schedule" goes back to the schedule's mode
void TakeManualRequests()
{
  if((pendingToggles == 0) && !resumeRequested)
  {
    return;
  }
  portENTER_CRITICAL(&toggleMux);
  uint16_t toggles = pendingToggles;
  bool resume = resumeRequested;
  pendingToggles = 0;
  resumeRequested = false;
  portEXIT_CRITICAL(&toggleMux);
  if(resume)
  {
    if(lightsMode == LIGHTS_MANUAL)
    {
      lightsMode = LightsModeNow();
      #ifdef DEBUG_VERBOSE
        Serial.println("[Manual] resume schedule");
      #endif
      EnterLightsMode(lightsMode);
      statusDirty = true;
    }
    return;
  }
  if(lightsMode != LIGHTS_MANUAL)
  {
    manualBits = outputBits;
    playNowActive = false;
    lightsMode = LIGHTS_MANUAL;
    statusDirty = true;
  }
  manualBits ^= toggles;
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Manual] lights %s\n", BitsString(manualBits).c_str());
  #endif
  EnterLightsMode(LIGHTS_MANUAL);
}
// OLED line 1: "HH:MM PAT 17:00-23:00" (PAT / DEF = default / OFF, NOW = play now, MAN = manual) once the clock is set, the setup
// address until then. Line 2, once the clock is set: SX1509 state and the time zone -
// "SX1509 OK DST UTC-4" (daylight saving now), "STD UTC-5" (has DST, standard time now) or just
// "UTC-7" (no daylight saving rule)
void ShowScheduleStatus()
{
  if(otaRunning)
  {
    return;
  }
  bool changed = false;
  if(ClockSet())
  {
    time_t now = time(nullptr);
    struct tm tmNow;
    localtime_r(&now, &tmNow);
    int aheadMin = -LocalOffsetMin(now);
    int absMin = abs(aheadMin);
    char zone[16];
    if(absMin % 60)
    {
      snprintf(zone, sizeof(zone), "UTC%c%d:%02d", (aheadMin < 0) ? '-' : '+', absMin / 60, absMin % 60);
    }
    else
    {
      snprintf(zone, sizeof(zone), "UTC%c%d", (aheadMin < 0) ? '-' : '+', absMin / 60);
    }
    bool hasDst = (TzRuleNow().indexOf(',') >= 0);   // rule with change dates
    const char *dstStr = hasDst ? ((tmNow.tm_isdst > 0) ? "DST " : "STD ") : "";
    sprintf(tmpStr, "%s %s%s", sx1509Ok ? "SX1509 OK" : "NO SX1509", dstStr, zone);
    if(strlen(tmpStr) > 21)   // 21 characters fit across the OLED - e.g. UTC-3:30
    {
      sprintf(tmpStr, "%s %s%s", sx1509Ok ? "SX OK" : "NO SX", dstStr, zone);
    }
    if(oledString[2] != tmpStr)
    {
      oledString[2] = tmpStr;
      changed = true;
    }
    const char *modeStr = playNowActive ? "NOW" : (lightsMode == LIGHTS_MANUAL) ? "MAN" :
      ((lightsMode == LIGHTS_PATTERN) ? "PAT" : ((lightsMode == LIGHTS_DEFAULT) ? "DEF" : "OFF"));
    if(displayStartMin == displayEndMin)
    {
      sprintf(tmpStr, "%02d:%02d %s all day", tmNow.tm_hour, tmNow.tm_min, modeStr);
    }
    else
    {
      sprintf(tmpStr, "%02d:%02d %s %s-%s", tmNow.tm_hour, tmNow.tm_min, modeStr,
        MinutesToHHMM(displayStartMin).c_str(), MinutesToHHMM(displayEndMin).c_str());
    }
  }
  else
  {
    sprintf(tmpStr, "%s no clock", WiFi.softAPIP().toString().c_str());
  }
  if(oledString[1] != tmpStr)
  {
    oledString[1] = tmpStr;
    changed = true;
  }
  // the OLED shares the I2C bus - one redraw for both lines, only when something changed
  if(changed)
  {
    RefreshOLED(1);
  }
}
// ================================ end clock/schedule functions ================================
// ================================ begin WiFi/OTA functions ================================
// start the OTA access point, named after the host plus the end of the MAC address. Same
// access point the MQTT version falls back to, but there's no station mode to try first
void StartAP()
{
  uint8_t mac[6];
  WiFi.macAddress(mac);
  sprintf(tmpStr, "%s-%02X%02X", DEVICE_NAME, mac[4], mac[5]);
  WIFI_HOSTNAME = tmpStr;
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_HOSTNAME.c_str());
  WiFi.softAPConfig(apIP, apGateway, apSubnet);
  // answer every DNS lookup with our address so the OTA page opens automatically
  dnsServer.start(DNS_PORT, "*", apIP);
  #ifdef DEBUG_VERBOSE
    Serial.print("[WiFi] AP mode, connect to ");
    Serial.print(WIFI_HOSTNAME);
    Serial.print(" and go to http://");
    Serial.print(WiFi.softAPIP());
    Serial.println("/update");
  #endif
  // line 0 shows the AP name, line 1 where to go - lines 2 and 3 stay SX1509 and pin status
  oledString[0] = WIFI_HOSTNAME;
  sprintf(tmpStr, "%s setup", WiFi.softAPIP().toString().c_str());
  oledString[1] = tmpStr;
  RefreshOLED(1);
}
// setup page - {{...}} placeholders are filled in by SendSetupPage(). Opening it sets the ESP32
// clock from the browser right away (fetch /settime); Save sends the time again with the window
const char SETUP_PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>{{NAME}} setup</title>
<style>
body{font-family:sans-serif;max-width:30em;margin:1em auto;padding:0 1em}
label{display:block;margin:1em 0 .3em;font-weight:bold}
input,button{font-size:1.2em}
.t{font-size:1.2em;font-weight:bold}
.note{color:#555;font-size:.9em}
.lights{display:grid;grid-template-columns:repeat(auto-fill,minmax(8em,1fr));gap:.4em}
.lights button{font-size:1em;padding:.6em .3em;border:2px solid #888;border-radius:.4em;background:#eee;color:#333}
.lights button.on{background:#fd4;border-color:#a80;color:#000;font-weight:bold}
</style></head><body>
<h2>{{NAME}} {{VERSION}}</h2>
<p>Current time: <span class="t" id="browser"></span></p>
<p>Controller clock: <span class="t" id="esp">{{ESPTIME}}</span></p>
<p>Lights: <b id="state">{{STATE}}</b></p>
<p><button type="button" id="playnow">Play pattern now</button> <button type="button" id="stopnow">Stop</button></p>
<p class="note">Plays the pattern through once from the start, then goes back to what the
schedule says (the default lights, off, or the pattern). Stop ends it early and goes back to the schedule.</p>
<h3>Lights</h3>
<div class="lights" id="lights">{{BUTTONS}}</div>
<p><button type="button" id="resume">Resume schedule</button></p>
<p class="note">Tap a light to turn it on or off. The lights then stay as you set them, and the
schedule waits, until you press Resume schedule or Play pattern now.</p>
<form method="post" action="/save" onsubmit="fillTime()">
<label for="start">Display start time</label>
<input type="time" id="start" name="start" value="{{START}}" required>
<label for="end">Display end time</label>
<input type="time" id="end" name="end" value="{{END}}" required>
<label for="cycle">Pattern schedule</label>
Every <input type="number" id="cycle" name="cycle" value="{{CYCLE}}" min="1" max="1440" step="1" style="width:4.5em" required>
minutes, play the pattern for
<input type="number" id="run" name="run" value="{{RUN}}" min="0" max="{{CYCLE}}" step="1" style="width:4.5em" required> minutes
<input type="hidden" id="epoch" name="epoch"><input type="hidden" id="tzoff" name="tzoff"><input type="hidden" id="tz" name="tz">
<p><button type="submit">Save</button></p>
</form>
<p class="note">Inside the display window the pattern plays for the first {{RUN}} minutes of every
{{CYCLE}}, counted from the start time (start 17:00, every 15 for 10: 17:00-17:10, 17:15-17:25, ...),
and the pattern file's default lights are on the rest of the time (all lights if the file has no
default). Play for 0 minutes = default lights only; play for the whole cycle = pattern all the time.
Outside the window all lights are off. Same start and end time = all day. A start later than the end runs
overnight (e.g. 17:00 to 01:00). The controller clock and time zone are set from this device
when this page opens. Daylight saving changes happen by themselves (time zone rule:
<code>{{TZ}}</code>). The clock is lost when power is removed, so open this page again after a power cut.</p>
<h3>Pattern</h3>
<p>Current pattern: <b id="pattern">{{PATTERN}}</b></p>
<form id="upform">
<input type="file" id="patfile" accept=".txt,text/plain" required>
<p><button type="submit">Upload pattern</button></p>
</form>
<p id="upmsg"></p>
<p class="note">One step per line: 16 characters of 0/1 (first = port 1, 1 = on) then the step's
time in ms, e.g. <code>1000000000000001 500</code>. Blank lines and anything after # are ignored.
After a <code>[default]</code> line, one line of 16 characters with no time sets the default lights.
A file with an error is rejected and the current pattern keeps playing.</p>
<p><a href="/pattern.txt">Download current pattern file</a></p>
<p><a href="/update">Firmware update</a></p>
<script>
function $(id){return document.getElementById(id);}
// this device's time zone as a POSIX TZ rule, e.g. "STD5DST4,M3.2.0/2,M11.1.0/2" for US Eastern:
// finds this year's daylight saving changes and writes each as month.week.weekday/local time
// (week 5 = last), so the controller switches by itself every year. No DST = fixed offset
function tzOff(m){var a=Math.abs(m),s=(m<0?'-':'')+Math.floor(a/60);if(a%60)s+=':'+('0'+a%60).slice(-2);return s;}
function tzRule(){
 var y=new Date().getFullYear(),t0=Date.UTC(y,0,1),t1=Date.UTC(y+1,0,1),H=3600000,ch=[];
 function off(t){return new Date(t).getTimezoneOffset();}
 for(var t=t0+H;t<=t1;t+=H){
  if(off(t)!=off(t-H)){var lo=t-H,hi=t;
   while(hi-lo>1000){var m=Math.floor((lo+hi)/2);if(off(m)==off(lo))lo=m;else hi=m;}
   ch.push(Math.floor(hi/60000)*60000);}
 }
 var std=Math.max(off(t0),off(Date.UTC(y,6,1))),dst=Math.min(off(t0),off(Date.UTC(y,6,1)));
 if(ch.length!=2||std==dst)return 'STD'+tzOff(off(Date.now()));
 function rule(t){
  var o=off(t-1000),w=new Date(t-o*60000),d=w.getUTCDate(),
   dim=new Date(Date.UTC(w.getUTCFullYear(),w.getUTCMonth()+1,0)).getUTCDate(),
   r='M'+(w.getUTCMonth()+1)+'.'+(d+7>dim?5:Math.ceil(d/7))+'.'+w.getUTCDay()+'/'+w.getUTCHours();
  if(w.getUTCMinutes())r+=':'+('0'+w.getUTCMinutes()).slice(-2);
  return r;
 }
 var start=(off(ch[0])==dst)?ch[0]:ch[1],end=(start==ch[0])?ch[1]:ch[0];
 return 'STD'+tzOff(std)+'DST'+tzOff(dst)+','+rule(start)+','+rule(end);
}
function fillTime(){var d=new Date();$('epoch').value=Math.floor(d.getTime()/1000);$('tzoff').value=d.getTimezoneOffset();$('tz').value=tzRule();}
// "play for" can't be longer than "every"
$('cycle').addEventListener('input',function(){$('run').max=$('cycle').value;});
function tick(){$('browser').textContent=new Date().toLocaleString();}
tick();setInterval(tick,1000);
fillTime();
fetch('/settime',{method:'POST',body:new URLSearchParams({epoch:$('epoch').value,tzoff:$('tzoff').value,tz:$('tz').value})})
 .then(function(r){return r.text();}).then(function(t){$('esp').textContent=t;});
// controller clock and lights status, once a second - the next request waits for the last one
function poll(){
 fetch('/status').then(function(r){return r.json();})
  .then(function(s){$('esp').textContent=s.time;$('state').textContent=s.state;showBits(s.bits);})
  .catch(function(){$('state').textContent='controller not responding';})
  .then(function(){setTimeout(poll,1000);});
}
setTimeout(poll,1000);
// light buttons - lit when that light is on ("bits": first character = port 1)
function showBits(bits){
 var b=document.querySelectorAll('#lights button');
 for(var i=0;i<b.length;i++){b[i].classList.toggle('on',bits.charAt(i)=='1');}
}
function lightsPost(url,body){
 fetch(url,{method:'POST',body:body}).then(function(r){return r.json();})
  .then(function(s){$('state').textContent=s.state;showBits(s.bits);})
  .catch(function(){$('state').textContent='controller not responding';});
}
showBits('{{BITS}}');
document.querySelectorAll('#lights button').forEach(function(b){
 b.addEventListener('click',function(){lightsPost('/toggle',new URLSearchParams({port:b.dataset.port}));});
});
$('resume').addEventListener('click',function(){lightsPost('/resume');});
// play the pattern once now - the status line shows it playing
$('playnow').addEventListener('click',function(){
 fetch('/playnow',{method:'POST'}).then(function(r){return r.text();})
  .then(function(t){$('state').textContent=t;})
  .catch(function(){$('state').textContent='controller not responding';});
});
// stop a play now run early
$('stopnow').addEventListener('click',function(){
 fetch('/stopnow',{method:'POST'}).then(function(r){return r.text();})
  .then(function(t){$('state').textContent=t;})
  .catch(function(){$('state').textContent='controller not responding';});
});
// pattern upload - stays on this page and shows the controller's answer
$('upform').addEventListener('submit',function(e){
 e.preventDefault();
 var f=$('patfile').files[0];if(!f)return;
 var fd=new FormData();fd.append('pattern',f,f.name);
 $('upmsg').textContent='Uploading...';
 fetch('/pattern',{method:'POST',body:fd})
  .then(function(r){return r.text().then(function(t){return {ok:r.ok,t:t};});})
  .then(function(x){$('upmsg').textContent=(x.ok?'':'Rejected - ')+x.t;if(x.ok)$('pattern').textContent=x.t;})
  .catch(function(){$('upmsg').textContent='Upload failed - controller not responding';});
});
</script>
</body></html>)rawliteral";

// lights status for the setup page - from lightsMode, what loop() is actually doing
String LightsStateString()
{
  if(playNowActive || playNowRequested)
  {
    return "playing the pattern once now, then back to the schedule";
  }
  if(lightsMode == LIGHTS_MANUAL)
  {
    return "manual (light buttons) - press Resume schedule to go back";
  }
  if(lightsMode == LIGHTS_OFF)
  {
    return "off (outside display window)";
  }
  String state = (lightsMode == LIGHTS_PATTERN) ? "pattern" : "default lights";
  char buf[40];   // not tmpStr - this runs in the web server's task, loop() uses tmpStr
  snprintf(buf, sizeof(buf), " (pattern %d of every %d min", (int)patternRunMin, (int)patternCycleMin);
  state += buf;
  if(!ClockSet())
  {
    state += ", clock not set - window ignored)";
  }
  else if(displayStartMin == displayEndMin)
  {
    state += ", all day)";
  }
  else
  {
    state += ", inside display window)";
  }
  return state;
}
void SendSetupPage(AsyncWebServerRequest *request)
{
  String page = FPSTR(SETUP_PAGE);
  page.replace("{{NAME}}", WIFI_HOSTNAME);
  page.replace("{{VERSION}}", FW_VERSION);
  page.replace("{{ESPTIME}}", ClockString());
  page.replace("{{TZ}}", HtmlEscape(TzRuleNow()));
  page.replace("{{START}}", MinutesToHHMM(displayStartMin));
  page.replace("{{END}}", MinutesToHHMM(displayEndMin));
  page.replace("{{STATE}}", LightsStateString());
  page.replace("{{RUN}}", String((int)patternRunMin));
  page.replace("{{CYCLE}}", String((int)patternCycleMin));
  page.replace("{{PATTERN}}", PatternInfoString());
  page.replace("{{BUTTONS}}", LightButtonsHtml());
  page.replace("{{BITS}}", BitsString(outputBits));
  request->send(200, "text/html", page);
}
// one button per light, labelled from the pattern file's port names
String LightButtonsHtml()
{
  String html;
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    String label = portNames[idx].length() ? HtmlEscape(portNames[idx]) : ("Port " + String(idx + 1));
    html += "<button type=\"button\" data-port=\"" + String(idx + 1) + "\" title=\"Port " + String(idx + 1) + "\">" + label + "</button>";
  }
  return html;
}
String HtmlEscape(const String &text)
{
  String out;
  for(unsigned int idx = 0; idx < text.length(); idx++)
  {
    char ch = text.charAt(idx);
    switch(ch)
    {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default:  out += ch; break;
    }
  }
  return out;
}
// clock, lights status and which lights are on, for the setup page. All fixed text and digits -
// nothing that needs JSON escaping
String StatusJson(uint16_t bits, const String &state)
{
  return "{\"time\":\"" + ClockString() + "\",\"state\":\"" + state + "\",\"bits\":\"" + BitsString(bits) + "\"}";
}
//
// / and /setup - setup page, /status - controller clock and lights status (JSON, polled by the
// page), /settime - set the clock (POST epoch, tzoff, tz), /save - display window plus clock
// (POST start, end, epoch, tzoff, tz)
//
void Setup_WebPages()
{
  server.on("/", HTTP_GET, SendSetupPage);
  server.on("/setup", HTTP_GET, SendSetupPage);
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request)
  {
    request->send(200, "application/json", StatusJson(outputBits, LightsStateString()));
  });
  // light button (POST port=1..16): toggle that light - loop() switches to manual and applies it
  // (TakeManualRequests()). The answer shows the lights as they will be once loop() has
  server.on("/toggle", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    int port = request->hasParam("port", true) ? request->getParam("port", true)->value().toInt() : 0;
    if((port < 1) || (port > DEFINED_OUTPUTS))
    {
      request->send(400, "text/plain", "port must be 1 to 16");
      return;
    }
    portENTER_CRITICAL(&toggleMux);
    pendingToggles ^= (uint16_t)(1u << (16 - port));
    resumeRequested = false;
    uint16_t willBe = outputBits ^ pendingToggles;
    portEXIT_CRITICAL(&toggleMux);
    request->send(200, "application/json", StatusJson(willBe, "manual (light buttons) - press Resume schedule to go back"));
  });
  // "Resume schedule": leave manual, back to what the schedule says
  server.on("/resume", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    portENTER_CRITICAL(&toggleMux);
    pendingToggles = 0;
    resumeRequested = true;
    portEXIT_CRITICAL(&toggleMux);
    request->send(200, "application/json", StatusJson(outputBits, "going back to the schedule"));
  });
  // play the pattern once now, then back to the schedule - loop() does it (StartPlayNow())
  server.on("/playnow", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    playNowRequested = true;
    request->send(200, "text/plain", "playing the pattern once now, then back to the schedule");
  });
  // stop a play now run early - loop() goes back to the schedule (EndPlayNow())
  server.on("/stopnow", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    bool playing = playNowActive || playNowRequested;
    stopNowRequested = true;
    request->send(200, "text/plain", playing ? "stopped - back to the schedule" : "the pattern isn't playing now");
  });
  server.on("/settime", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    if(!SetClockFromRequest(request))
    {
      request->send(400, "text/plain", "bad time");
      return;
    }
    request->send(200, "text/plain", ClockString());
  });
  server.on("/save", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    SetClockFromRequest(request);
    int startMin = request->hasParam("start", true) ? HHMMToMinutes(request->getParam("start", true)->value()) : -1;
    int endMin = request->hasParam("end", true) ? HHMMToMinutes(request->getParam("end", true)->value()) : -1;
    if((startMin < 0) || (endMin < 0))
    {
      request->send(400, "text/plain", "start and end must be HH:MM");
      return;
    }
    // pattern schedule - every cycle minutes for run minutes. Missing (a page from older firmware)
    // keeps what's set now
    int cycle = request->hasParam("cycle", true) ? WholeNumber(request->getParam("cycle", true)->value()) : (int)patternCycleMin;
    int run = request->hasParam("run", true) ? WholeNumber(request->getParam("run", true)->value()) : (int)patternRunMin;
    if(!ValidPatternSchedule(cycle, run))
    {
      request->send(400, "text/plain", "pattern schedule: every 1 to 1440 minutes, play for 0 up to that many minutes");
      return;
    }
    displayStartMin = startMin;
    displayEndMin = endMin;
    patternCycleMin = cycle;
    patternRunMin = run;
    prefs.begin(PREFS_NAMESPACE, false);
    prefs.putInt("start", startMin);
    prefs.putInt("end", endMin);
    prefs.putInt("cycle", cycle);
    prefs.putInt("run", run);
    prefs.end();
    statusDirty = true;   // loop() turns the lights on/off right away if needed
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Schedule] display window %s - %s, pattern %d of every %d min\n", MinutesToHHMM(startMin).c_str(),
        MinutesToHHMM(endMin).c_str(), run, cycle);
    #endif
    request->redirect("/");
  });
  // pattern file upload: the file arrives in chunks (PatternUploadChunk), then this checks it,
  // saves it to flash and hands the steps to loop(). A bad file changes nothing
  server.on("/pattern", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    if(patternUploadTooBig)
    {
      patternUpload = String();
      request->send(400, "text/plain", "file is bigger than " + String(MAX_PATTERN_FILE_BYTES) + " bytes");
      return;
    }
    std::vector<PatternStep> *steps = new std::vector<PatternStep>();
    String err;
    uint16_t fileDefault;
    bool hasDefault;
    if(!ParsePattern(patternUpload, *steps, fileDefault, hasDefault, err))
    {
      delete steps;
      patternUpload = String();
      request->send(400, "text/plain", err);
      return;
    }
    File file = LittleFS.open(PATTERN_FILE, "w");
    size_t written = file ? file.print(patternUpload) : 0;
    if(file)
    {
      file.close();
    }
    bool saved = (written == patternUpload.length());
    ParsePortNames(patternUpload, portNames);
    patternUpload = String();
    // play it either way - if it couldn't be saved it's lost at the next restart
    patternStepCount = steps->size();
    patternFromFile = true;
    patternHasDefault = hasDefault;
    defaultBitsShown = fileDefault;
    portENTER_CRITICAL(&patternMux);
    std::vector<PatternStep> *old = pendingPattern;
    pendingPattern = steps;
    pendingDefaultBits = fileDefault;
    portEXIT_CRITICAL(&patternMux);
    delete old;   // an earlier upload loop() hadn't taken yet
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Pattern] uploaded %u steps%s\n", (unsigned)patternStepCount, saved ? "" : " - SAVE FAILED");
    #endif
    request->send(200, "text/plain", PatternInfoString() + (saved ? "" : " - but saving to flash failed, it will be lost at restart"));
  }, PatternUploadChunk);
  // the saved pattern file, as uploaded
  server.on("/pattern.txt", HTTP_GET, [](AsyncWebServerRequest *request)
  {
    if(!LittleFS.exists(PATTERN_FILE))
    {
      request->send(404, "text/plain", "no pattern file uploaded yet");
      return;
    }
    request->send(LittleFS, PATTERN_FILE, "text/plain", true);   // true = download
  });
}
// collect an uploaded pattern file - called for each chunk, index = offset of this chunk
void PatternUploadChunk(AsyncWebServerRequest *request, const String &filename, size_t index, uint8_t *data, size_t len, bool final)
{
  if(index == 0)
  {
    patternUpload = String();
    patternUploadTooBig = false;
  }
  if(patternUploadTooBig || (index + len > MAX_PATTERN_FILE_BYTES))
  {
    patternUploadTooBig = true;
    return;
  }
  patternUpload.concat((const char *)data, len);
}
// pattern summary for the setup page
String PatternInfoString()
{
  if(!patternFromFile)
  {
    return "built-in pattern1, " + String((unsigned)patternStepCount) + " steps (no file uploaded), default all on";
  }
  String info = String((unsigned)patternStepCount) + " steps from the uploaded file, default ";
  if(!patternHasDefault)
  {
    return info + "all on (no [default] in the file)";
  }
  uint16_t bits = defaultBitsShown;
  int onCount = 0;
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    onCount += (bits >> idx) & 1;
  }
  return info + BitsString(bits) + " (" + String(onCount) + " on)";
}
// ElegantOTA serves /update - everything else redirects to the setup page
void OTA_Setup()
{
  server.onNotFound([](AsyncWebServerRequest *request)
  {
    request->redirect("http://" + apIP.toString() + "/");
  });
  ElegantOTA.begin(&server);    // Start ElegantOTA
  ElegantOTA.onStart(onOTAStart);
  ElegantOTA.onProgress(onOTAProgress);
  ElegantOTA.onEnd(onOTAEnd);
  server.begin();
}
void onOTAStart()
{
  #ifdef DEBUG_VERBOSE
    Serial.println("OTA update started!");
  #endif
  otaRunning = true;
  oledString[1] = "OTA update...";
  RefreshOLED(1);
}
//
// Log OTA progress
//
void onOTAProgress(size_t current, size_t final)
{
  // Log every 1 second
  if (millis() - ota_progress_millis > 1000)
  {
    ota_progress_millis = millis();
    #ifdef DEBUG_VERBOSE
      Serial.printf("OTA Progress Current: %u bytes, Final: %u bytes\n", current, final);
    #endif
  }
}
//
// Log when OTA has finished - ElegantOTA restarts the ESP32 after a good update
//
void onOTAEnd(bool success)
{
  #ifdef DEBUG_VERBOSE
    Serial.println(success ? "OTA update finished successfully!" : "There was an error during OTA update!");
  #endif
  oledString[1] = success ? "OTA done, restart" : "OTA failed";
  otaRunning = success;   // failed - let the clock line come back
  RefreshOLED(1);
}
// ================================ end WiFi/OTA functions ================================
// ================================ begin OLED display functions ================================
// update OLED display
void RefreshOLED(int fontSize)
{
  #ifdef USE_DISPLAY
  oledDisplay.clearDisplay();
  oledDisplay.setTextSize(fontSize);             // Draw 2X-scale text
  oledDisplay.setTextColor(SSD1306_WHITE);
  int y = 0;
  for(int idx = 0; idx < 4; idx++)
  {
    #ifdef DEBUG_VERBOSE
      Serial.printf("OLED line %d at y=%d: %s\n", idx, y, oledString[idx].c_str());
    #endif
    oledDisplay.setCursor(0,y);             // Start at top-left corner
    oledDisplay.print(oledString[idx].c_str());
    oledDisplay.display();
    y+= 16;
  }
  #endif
}
// ================================ end OLED display functions ================================
// ================================ begin device specific functions ================================
void SetupSensors()
{
  #ifdef DEBUG_VERBOSE
    Serial.println("set up sensors here...");
  #endif
  // pinMode() etc for the device's sensors and outputs
   Wire.begin();
  #ifdef DEBUG_VERBOSE
    // list everything on the I2C bus - shows the SX1509 address(es) actually present
    Serial.print("I2C scan:");
    int found = 0;
    for(byte addr = 0x08; addr < 0x78; addr++)
    {
      Wire.beginTransmission(addr);
      byte err = Wire.endTransmission();
      if(err == 0)
      {
        Serial.printf(" 0x%02X", addr);
        found++;
      }
      else if(err != 2)   // 2 = no ACK (nothing there), anything else is a bus problem
      {
        Serial.printf(" [0x%02X err %d]", addr, err);
      }
    }
    Serial.printf("  (%d found)\n", found);
  #endif
  sx1509Address = FindSX1509();
  sx1509Ok = (sx1509Address != 0);
  if (!sx1509Ok)
  {
    // don't hang here - the pattern keeps running, the lights just do nothing
    #ifdef DEBUG_VERBOSE
      Serial.println("No SX1509 found at 0x3E, 0x3F, 0x70 or 0x71.");
    #endif
    oledString[2] = "SX1509 not found";
    RefreshOLED(1);
  }
  else
  {
    #ifdef DEBUG_VERBOSE
      Serial.printf("Initializing output pins for SX1509 at address 0x%X.\n", sx1509Address);
    #endif
    for(int pinIdx = 0; pinIdx < DEFINED_OUTPUTS; pinIdx++)
    {
      #ifdef DEBUG_VERBOSE
        Serial.printf("\tInitializing pin %d\n", pinIdx);
      #endif
      io.pinMode(SX1509_LED_PIN[pinIdx], OUTPUT);
      io.digitalWrite(SX1509_LED_PIN[pinIdx], LOW);
      delay(100);
      io.digitalWrite(SX1509_LED_PIN[pinIdx], HIGH);
    }
    sprintf(tmpStr, "SX1509 0x%X OK", sx1509Address);
    oledString[2] = tmpStr;
    RefreshOLED(1);
  }
}
//
// find the SX1509 at whichever address its ADDR jumpers select. Only an address that ACKs is
// passed to io.begin(), which resets the chip and checks a register's power-on value, so another
// device at 0x70/0x71 (e.g. an I2C mux) isn't mistaken for it. Returns the address, 0 = not found
//
byte FindSX1509()
{
  for(int addrIdx = 0; addrIdx < SX1509_VALID_COUNT; addrIdx++)
  {
    byte addr = SX1509_VALID_ADDRESS[addrIdx];
    Wire.beginTransmission(addr);
    if(Wire.endTransmission() != 0)
    {
      continue;   // nothing at this address
    }
    if(io.begin(addr))
    {
      #ifdef DEBUG_VERBOSE
        Serial.printf("SX1509 found at 0x%02X\n", addr);
      #endif
      return addr;
    }
    #ifdef DEBUG_VERBOSE
      Serial.printf("0x%02X answered but isn't an SX1509\n", addr);
    #endif
  }
  return 0;
}
// ================================ end device specific functions ================================
