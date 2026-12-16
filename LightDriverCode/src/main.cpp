/*
  LightDriverCode - standalone light driver
    By: Brian Smith
    License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

    Copy of ChristmasLights with MQTT and the setup page removed. Instead of taking
    "MQTTXMAS/Command" messages, loop() plays pattern1 (DeviceSpecific.h) over and over.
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
void LoadSettings();
void ApplyTimeZone(int offsetMin);
bool SetClockFromRequest(AsyncWebServerRequest *request);
bool ClockSet();
String ClockString();
String MinutesToHHMM(int minutes);
int HHMMToMinutes(const String &hhmm);
bool InDisplayWindow();
void CheckSchedule();
void ShowScheduleStatus();

// pattern playback state
size_t patternStep = 0;               // step currently shown
unsigned long stepStartMillis = 0;    // when it was shown
//
// show one pattern1 step - this controller's word as the same 16 character '0'/'1' string
// the MQTT command carried (first character = bit 15 = port 1), then UpdateLights() as before
//
void ShowStep(size_t stepIdx)
{
  uint16_t bits = pattern1[stepIdx].bits;
  char bitStr[DEFINED_OUTPUTS + 1];
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    bitStr[idx] = (bits & (1u << (15 - idx))) ? '1' : '0';
  }
  bitStr[DEFINED_OUTPUTS] = '\0';
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Pattern] step %u: %s (%u ms)\n", (unsigned)stepIdx, bitStr, (unsigned)pattern1[stepIdx].durationMs);
  #endif
  UpdateLights(String(bitStr));
}
//
// non-blocking pattern player - called every pass of loop(). Moves to the next step once the
// current one has been shown for its durationMs, wrapping to step 0 after the last.
// Timing runs from when each step was due, not when loop() got to it, so a slow pass
// doesn't stretch the whole pattern
//
void PlayPattern()
{
  if(millis() - stepStartMillis < pattern1[patternStep].durationMs)
  {
    return;
  }
  stepStartMillis += pattern1[patternStep].durationMs;
  patternStep = (patternStep + 1) % PATTERN1_STEPS;
  // way behind (e.g. a long stall) - restart the timing rather than racing through steps to catch up
  if(millis() - stepStartMillis >= pattern1[patternStep].durationMs)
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
  if(!sx1509Ok)
  {
    return;   // no SX1509 found at startup - see the display
  }
  uint16_t portData = 0xFFFF;   // all off
  for(int idx = 0; idx < DEFINED_OUTPUTS; idx++)
  {
    if(payloadStr.charAt(idx) == '1')
    {
      portData &= ~(1u << SX1509_LED_PIN[idx]);
    }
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
  oledString[0] = DEVICE_NAME " " FW_VERSION;
  sprintf(tmpStr, "pattern1 %u steps", (unsigned)PATTERN1_STEPS);
  oledString[1] = tmpStr;
  oledString[2] = "-----";
  oledString[3] = "-----";
  RefreshOLED(1);

  SetupSensors();
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Pattern] pattern1: %u steps\n", (unsigned)PATTERN1_STEPS);
  #endif

  // saved display window and time zone (the clock itself survives a restart, not a power cycle)
  LoadSettings();

  // access point - no network connection is attempted
  StartAP();
  Setup_WebPages();
  OTA_Setup();

  // first step now if inside the display window, PlayPattern() takes it from here
  lightsActive = InDisplayWindow();
  patternStep = 0;
  stepStartMillis = millis();
  if(lightsActive)
  {
    ShowStep(patternStep);
  }
  else
  {
    UpdateLights("");   // all off
  }
  ShowScheduleStatus();
}
//
// main loop
//
void loop()
{
  CheckSchedule();
  if(lightsActive)
  {
    PlayPattern();
  }
  dnsServer.processNextRequest();
  ElegantOTA.loop();
}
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
// local time = UTC - offsetMin, as a POSIX TZ string. getTimezoneOffset() and POSIX share the sign
// convention (both positive west of UTC), e.g. 300 (US Eastern standard) -> "LOC5:00". No DST rules -
// open the setup page again after a DST change
void ApplyTimeZone(int offsetMin)
{
  char tz[24];
  int absMin = abs(offsetMin);
  snprintf(tz, sizeof(tz), "LOC%s%d:%02d", (offsetMin < 0) ? "-" : "", absMin / 60, absMin % 60);
  setenv("TZ", tz, 1);
  tzset();
}
void LoadSettings()
{
  prefs.begin(PREFS_NAMESPACE, true);
  displayStartMin = prefs.getInt("start", 0);
  displayEndMin = prefs.getInt("end", 0);
  tzOffsetMin = prefs.getInt("tzoff", 0);
  prefs.end();
  ApplyTimeZone(tzOffsetMin);
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Clock] %s, display %s - %s, tz offset %d min\n", ClockString().c_str(),
      MinutesToHHMM(displayStartMin).c_str(), MinutesToHHMM(displayEndMin).c_str(), tzOffsetMin);
  #endif
}
// set the ESP32 clock from the browser's "epoch" (UTC seconds) and "tzoff" (getTimezoneOffset())
// POST fields. Runs in the web server's task - only sets values, loop() does the I2C/OLED work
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
  if(offsetMin != tzOffsetMin)
  {
    tzOffsetMin = offsetMin;
    prefs.begin(PREFS_NAMESPACE, false);
    prefs.putInt("tzoff", offsetMin);
    prefs.end();
  }
  ApplyTimeZone(offsetMin);
  statusDirty = true;
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Clock] set to %s (tz offset %d min)\n", ClockString().c_str(), offsetMin);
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
// once a second: start the pattern from step 0 when the window opens, all lights off when it
// closes, and keep OLED line 1 (time and window) current
void CheckSchedule()
{
  static unsigned long lastCheckMillis = 0;
  static int lastShownMin = -1;
  if(!statusDirty && (millis() - lastCheckMillis < 1000))
  {
    return;
  }
  lastCheckMillis = millis();
  bool active = InDisplayWindow();
  if(active != lightsActive)
  {
    lightsActive = active;
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Schedule] %s at %s\n", active ? "display window open" : "display window closed", ClockString().c_str());
    #endif
    if(active)
    {
      patternStep = 0;
      stepStartMillis = millis();
      ShowStep(patternStep);
    }
    else
    {
      UpdateLights("");   // all off
    }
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
// OLED line 1: "HH:MM ON 17:00-23:00" once the clock is set, the setup address until then
void ShowScheduleStatus()
{
  if(otaRunning)
  {
    return;
  }
  if(ClockSet())
  {
    time_t now = time(nullptr);
    struct tm tmNow;
    localtime_r(&now, &tmNow);
    if(displayStartMin == displayEndMin)
    {
      sprintf(tmpStr, "%02d:%02d %s all day", tmNow.tm_hour, tmNow.tm_min, lightsActive ? "ON" : "OFF");
    }
    else
    {
      sprintf(tmpStr, "%02d:%02d %s %s-%s", tmNow.tm_hour, tmNow.tm_min, lightsActive ? "ON" : "OFF",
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
</style></head><body>
<h2>{{NAME}} {{VERSION}}</h2>
<p>Current time: <span class="t" id="browser"></span></p>
<p>Controller clock: <span class="t" id="esp">{{ESPTIME}}</span></p>
<p>Lights: <b>{{STATE}}</b></p>
<form method="post" action="/save" onsubmit="fillTime()">
<label for="start">Display start time</label>
<input type="time" id="start" name="start" value="{{START}}" required>
<label for="end">Display end time</label>
<input type="time" id="end" name="end" value="{{END}}" required>
<input type="hidden" id="epoch" name="epoch"><input type="hidden" id="tzoff" name="tzoff">
<p><button type="submit">Save</button></p>
</form>
<p class="note">Same start and end time = lights run all day. A start later than the end runs
overnight (e.g. 17:00 to 01:00). The controller clock is set from this device's time when this
page opens; it is lost when power is removed, so open this page again after a power cut or a
daylight saving change.</p>
<p><a href="/update">Firmware update</a></p>
<script>
function $(id){return document.getElementById(id);}
function fillTime(){var d=new Date();$('epoch').value=Math.floor(d.getTime()/1000);$('tzoff').value=d.getTimezoneOffset();}
function tick(){$('browser').textContent=new Date().toLocaleString();}
tick();setInterval(tick,1000);
fillTime();
fetch('/settime',{method:'POST',body:new URLSearchParams({epoch:$('epoch').value,tzoff:$('tzoff').value})})
 .then(function(r){return r.text();}).then(function(t){$('esp').textContent=t;});
</script>
</body></html>)rawliteral";

void SendSetupPage(AsyncWebServerRequest *request)
{
  String page = FPSTR(SETUP_PAGE);
  page.replace("{{NAME}}", WIFI_HOSTNAME);
  page.replace("{{VERSION}}", FW_VERSION);
  page.replace("{{ESPTIME}}", ClockString());
  page.replace("{{START}}", MinutesToHHMM(displayStartMin));
  page.replace("{{END}}", MinutesToHHMM(displayEndMin));
  String state;
  if(!ClockSet())
  {
    state = "on (clock not set - schedule ignored)";
  }
  else if(displayStartMin == displayEndMin)
  {
    state = "on (all day)";
  }
  else
  {
    state = InDisplayWindow() ? "on (inside display window)" : "off (outside display window)";
  }
  page.replace("{{STATE}}", state);
  request->send(200, "text/html", page);
}
//
// / and /setup - setup page, /settime - set the clock (POST epoch, tzoff),
// /save - display window plus clock (POST start, end, epoch, tzoff)
//
void Setup_WebPages()
{
  server.on("/", HTTP_GET, SendSetupPage);
  server.on("/setup", HTTP_GET, SendSetupPage);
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
    displayStartMin = startMin;
    displayEndMin = endMin;
    prefs.begin(PREFS_NAMESPACE, false);
    prefs.putInt("start", startMin);
    prefs.putInt("end", endMin);
    prefs.end();
    statusDirty = true;   // loop() turns the lights on/off right away if needed
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Schedule] display window %s - %s\n", MinutesToHHMM(startMin).c_str(), MinutesToHHMM(endMin).c_str());
    #endif
    request->redirect("/");
  });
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
