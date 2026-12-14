/*
  LightDriverCode - standalone light driver
    By: Brian Smith
    License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

    Copy of ChristmasLights with MQTT and the setup page removed. Instead of taking
    "MQTTXMAS/Command" messages, loop() plays pattern1 (DeviceSpecific.h) over and over.
    MESSAGE_SEGMENT (DeviceSpecific.h) picks which of each step's 3 words this controller shows.
    WiFi only runs the access point for ElegantOTA updates (StartAP()) - it never joins a network.

*/
//#define DEBUG_VERBOSE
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

// pattern playback state
size_t patternStep = 0;               // step currently shown
unsigned long stepStartMillis = 0;    // when it was shown
//
// show one pattern1 step - this controller's word as the same 16 character '0'/'1' string
// the MQTT command carried (first character = bit 15 = port 1), then UpdateLights() as before
//
void ShowStep(size_t stepIdx)
{
  uint16_t bits = pattern1[stepIdx].bits[MESSAGE_SEGMENT];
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
    Serial.printf("[Pattern] pattern1: %u steps, showing segment %d\n", (unsigned)PATTERN1_STEPS, MESSAGE_SEGMENT);
  #endif

  // OTA access point - no network connection is attempted
  StartAP();
  OTA_Setup();

  // first step now, PlayPattern() takes it from here
  patternStep = 0;
  stepStartMillis = millis();
  ShowStep(patternStep);
}
//
// main loop
//
void loop()
{
  PlayPattern();
  dnsServer.processNextRequest();
  ElegantOTA.loop();
}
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
  sprintf(tmpStr, "%s/update", WiFi.softAPIP().toString().c_str());
  oledString[1] = tmpStr;
  RefreshOLED(1);
}
// ElegantOTA serves /update - everything else redirects there
void OTA_Setup()
{
  server.onNotFound([](AsyncWebServerRequest *request)
  {
    request->redirect("http://" + apIP.toString() + "/update");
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
