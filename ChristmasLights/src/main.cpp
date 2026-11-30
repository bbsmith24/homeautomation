/*
  MQTT_Minimal - starting point for MQTT devices
    By: Brian Smith
    Date: April 2025
    License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).

    Copy this project, rename it, set PROJECT_ID to the new folder name, then fill in
    DeviceSpecific.h, MQTT_Callback() and the device specific functions at the end

*/
//#define DEBUG_VERBOSE
//#define DEBUG_EXTRA_VERBOSE
#define USE_DISPLAY

#include <Arduino.h>
#include <WiFi.h>               //
#include <DNSServer.h>          // captive portal DNS for the setup AP
#include <ESPAsyncWebServer.h>  // https://github.com/me-no-dev/ESPAsyncWebServer
// for async use, edit this file, change #define ELEGANTOTA_USE_ASYNC_WEBSERVER 0 to 
// #define ELEGANTOTA_USE_ASYNC_WEBSERVER 1 (I put it outside the #ifndef typically)
// PrettyOTA looks nice, but it's not compatible with the Neopixel libraries
#include <ElegantOTA.h>         // https://github.com/ayushsharma82/ElegantOTA
#include <ESP32Time.h>          // https://github.com/fbiego/ESP32Time
#include <PubSubClient.h>       // https://github.com/knolleary/pubsubclient/releases/tag/v2.8
#include <Wire.h>               //
#include <Adafruit_GFX.h>       // https://github.com/adafruit/Adafruit-GFX-Library
#include <Adafruit_SSD1306.h>   // https://github.com/adafruit/Adafruit_SSD1306
#include "FS.h"                 // 
#include <LittleFS.h>           // LittleFS_esp32 by loral from Arduino library manager
#include <ESP32Time.h>          // https://github.com/fbiego/ESP32Time
#include "MQTT_Minimal.h"       // common defines for the MQTT_Minial start point
#include "DeviceSpecific.h"
#ifdef LOW_POWER
  #include "esp_pm.h"           // automatic light sleep - needs CONFIG_PM_ENABLE (see sdkconfig.defaults)
  #include "driver/uart.h"      // serial clock source for light sleep
#endif
// forward declarations (the Arduino IDE generated these automatically for .ino files)
void WiFi_Setup();
void StartAP();
bool MQTT_Setup();
void MQTT_Subscribe();
void MQTT_Publish();
void MQTT_Publish(int topicID);
void LoadSetting(const char * path, String &value);
void LoadCredentials();
void WriteHTML();
void SaveCredentials();
void ApplyPendingSettings();
void UpdateLocalTime();
void LITTLEFS_Init();
String LITTLEFS_ReadFile(fs::FS &fs, const char * path);
void LITTLEFS_WriteFile(fs::FS &fs, const char * path, const char * message);
void LITTLEFS_AppendFile(fs::FS &fs, const char * path, const char * message);
void LITTLEFS_ListDir(fs::FS &fs, const char * dirname, uint8_t levels);
void LITTLEFS_DeleteFile(fs::FS &fs, const char * path);
void RefreshOLED(int fontSize);
void onOTAStart();
void onOTAProgress(size_t current, size_t final);
void onOTAEnd(bool success);
void LowPower_Setup();
void LowPower_Hold();
void LowPower_Release();
void LowPower_Idle();
void SetupSensors();
bool ReadSensors();
byte FindSX1509();
byte WriteSX1509Data(uint16_t portData);
void CheckSX1509Pins(uint16_t portData, byte writeErr);
// handle subscribed messages
void MQTT_Callback(char* topic, byte* payload, unsigned int length) 
{ 
  #ifdef DEBUG_VERBOSE
    Serial.print("MQTT_Callback ");
    Serial.println("=============");
  #endif
  String topicStr;
  String payloadStr[3];
  topicStr = topic;
  // payload is 3 16-bit binary strings separated by spaces, e.g. "1010101010101010 0000111100001111 1111000011110000"
  // payload is not null terminated - only read 'length' bytes. Runs of spaces count as one separator,
  // extra fields are ignored, each field is capped at 16 characters
  int fieldIdx = 0;
  bool inField = false;
  for (unsigned int i = 0; i < length; i++)
  {
    char c = (char)payload[i];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
    {
      if (inField)
      {
        fieldIdx++;
        inField = false;
        if (fieldIdx >= 3)
        {
          break;
        }
      }
      continue;
    }
    inField = true;
    if (payloadStr[fieldIdx].length() < 16)
    {
      payloadStr[fieldIdx] += c;
    }
  }
  #ifdef DEBUG_VERBOSE
    for (int i = 0; i < 3; i++)
    {
      Serial.printf("segment %d: '%s'\n", i, payloadStr[i].c_str());
    }
  #endif
  if (messageSegment < 0 || messageSegment >= 3)
  {
    return;
  }
  #ifdef DEBUG_VERBOSE
    Serial.print("MQTT_Callback ");
    Serial.print(topicStr);
    Serial.print(" payload  ");
    Serial.println(payloadStr[messageSegment]);
  #endif
  UpdateLights(payloadStr[messageSegment]);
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
    return;   // no SX1509 found at startup - see the setup page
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
// Result: OLED line 3 and MQTTXMAS/PinCheck, e.g.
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
  published_payload[PIN_CHECK] = tmpStr;
  pinCheckPending = true;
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
    Serial.println("BBS April 2025");
    Serial.println("MQTT MINIMAL");
    Serial.println("============");
  #endif

  char randomStr[20];
  sprintf(randomStr, "%c%c%c%c", (char)random(65, 90), (char)random(65, 90), (char)random(65, 90), (char)random(65, 90)); 
  sprintf(tmpStr, "%s %s", WIFI_HOSTNAME.c_str(), randomStr);
  WIFI_HOSTNAME = tmpStr;

  // OLED display setup
  if(!oledDisplay.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) 
  {
    #ifdef DEBUG_VERBOSE
      Serial.println(F("SSD1306 allocation failed"));
    #endif
    for(;;); // Don't proceed, loop forever
  }
  oledString[0] = "-----";
  oledString[1] = "-----";
  oledString[2] = "-----";
  oledString[3] = "-----";
  RefreshOLED(1);

  // open LittleFS, format 
  if(!LittleFS.begin(FORMAT_LITTLEFS_IF_FAILED))
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("LITTLEFS Mount Failed");
    #endif
    oledString[0] = "LITTLEFS Mount Failed";
    RefreshOLED(1);
    SetupSensors();
    return;
  }

  // load login credentials and other wifi/mqtt info
  // creates homepage with credential info
  LoadCredentials();

  // finds the SX1509, then rewrites the setup page (written by LoadCredentials()) with its address
  SetupSensors();

  if(strlen(mqtt_server.c_str()) == 0)
  {
    mqtt_server = "0.0.0.0";
  }
  #ifdef DEBUG_VERBOSE
    Serial.printf("MQTT Setup %s:%d\n", mqtt_server.c_str(), mqtt_port);
  #endif
  // MQTT client setup
  MQTT_client.setServer(mqtt_server.c_str(), mqtt_port);
  MQTT_client.setCallback(MQTT_Callback);
  #ifdef MQTT_KEEPALIVE_S
    MQTT_client.setKeepAlive(MQTT_KEEPALIVE_S);
  #endif

  if(strlen(WIFI_HOSTNAME.c_str()) == 0)
  {
    #ifdef DEBUG_VERBOSE
      Serial.println("No hostname from credentials");
    #endif
    WIFI_HOSTNAME = "REPLACE_ME";
  }
  if(strlen(WIFI_SSID.c_str()) == 0)
  {
    #ifdef DEBUG_VERBOSE
    Serial.println("No SSID name from credentials");  
    #endif
    WIFI_SSID = "REPLACE_ME";
  }
  if(strlen(WIFI_PASSWORD.c_str()) == 0)
  {
    #ifdef DEBUG_VERBOSE
    Serial.println("No password from credentials");
    #endif
    WIFI_PASSWORD = "REPLACE_ME";
  }
  #ifdef DEBUG_VERBOSE
    Serial.printf("WiFi Setup user %s password (%d chars) host %s\n",WIFI_SSID.c_str(), WIFI_PASSWORD.length(), WIFI_HOSTNAME.c_str());
  #endif
  // Initialize WiFi
  connectMode = NOT_CONNECTED;
  WiFi.hostname(WIFI_HOSTNAME);
  #ifdef DEBUG_VERBOSE
    Serial.printf("start WiFi %s %s\n",WIFI_SSID.c_str(), WIFI_HOSTNAME.c_str());
  #endif
  LowPower_Setup();
  WiFi.begin(WIFI_SSID.c_str(), WIFI_PASSWORD.c_str());
  #ifdef LOW_POWER
    // battery powered: the radio dozes between AP beacons
    WiFi.setSleep(LOW_POWER_WIFI_PS);
  #else
    // mains powered: keep the radio awake so ARP/broadcasts from the mesh aren't missed
    WiFi.setSleep(false);
  #endif
  // set up wifi in either STATION (if WiFi connects) or AP (no wifi connection)
  WiFi_Setup();
  // set up MQTT if in STATION mode
  randomSeed(esp_random());   // hardware RNG; analogRead(0) is ADC2, unusable while WiFi is on
  char tmpStr[20];
  sprintf(tmpStr, "%s%s", mqttClientID.c_str(), randomStr);
  mqttClientID = tmpStr;
  mqttDeviceName = tmpStr;
  #ifdef DEBUG_VERBOSE
    Serial.printf("Random MQTT client name %s\n", mqttClientID.c_str());
  #endif

  MQTT_Setup();
  // main page is credentials update
  // updates page shows Elegant OTA upload page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request)
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.printf("Request from webserver, send page %s\n", "/wifimanager.html");
    #endif
    request->send(LittleFS, "/wifimanager.html", "text/html");
  });
  // only the setup page and the OTA pages are served - none of the saved settings files
  // (/pass.txt, /mqttPas.txt, ...). Anything else: in AP mode, redirect to the setup page so
  // phones/laptops show it as a captive portal sign-in page; otherwise not found
  server.onNotFound([](AsyncWebServerRequest *request)
  {
    if(connectMode == AP)
    {
      request->redirect("http://" + apIP.toString() + "/");
    }
    else
    {
      request->send(404, "text/plain", "Not found");
    }
  });
  //
  // display web page and get credentials from user
  //  
  server.on("/", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    // this runs on the web server's task - only copy the form values here; loop() applies
    // and saves them (flash writes + restart) once this response has reached the browser
    if(!settingsPending)
    {
      pendingParamCount = 0;
      for(size_t i = 0; (i < request->params()) && (pendingParamCount < MAX_PENDING_PARAMS); i++)
      {
        const AsyncWebParameter* p = request->getParam(i);
        if(p->isPost())
        {
          pendingParamName[pendingParamCount] = p->name();
          pendingParamValue[pendingParamCount] = p->value();
          pendingParamCount++;
        }
      }
      settingsPendingMillis = millis();
      settingsPending = true;
    }
    request->send(200, "text/plain", "Settings saved. ESP will restart, connect to your router and go to the device's IP address (shown on its display)");
  });

  // Initialize ElegantOTA
  ElegantOTA.begin(&server);    // Start ElegantOTA
  // ElegantOTA callbacks
  ElegantOTA.onStart(onOTAStart);
  ElegantOTA.onProgress(onOTAProgress);
  ElegantOTA.onEnd(onOTAEnd);

  UpdateLocalTime();
  published_payload[PUBLISH_TIME] = localTimeStr;
  published_payload[BOOT_TIME] = localTimeStr;
  MQTT_Publish(PUBLISH_TIME);
  MQTT_Publish(BOOT_TIME);

  // Start web server
  server.begin();
}
//
// main loop
//
void loop()
{
  // battery devices: let the CPU light sleep for a moment each pass
  LowPower_Idle();
  // settings submitted from the setup page - apply and save them (restarts) once the response has gone out
  if(settingsPending && (millis() - settingsPendingMillis > 1000))
  {
    ApplyPendingSettings();
  }
  // captive portal DNS (AP mode only)
  if(connectMode == AP)
  {
    dnsServer.processNextRequest();
  }
  // check reporting interval
  if(millis() - lastMillis > MQTT_REPORT_INTERVAL_MS)
  {
    lastMillis = millis();
    // check wifi
    WiFi_Setup();
    // nothing happens in AP mode, return
    if(connectMode == AP)
    {
      return;
    }
    // check MQTT
    if(MQTT_Setup())
    {
      // update local time
      UpdateLocalTime();
      // if a sensor changed, publish everything
      if(ReadSensors())
      {
        published_payload[PUBLISH_TIME] = localTimeStr;
        MQTT_Publish();
        lastTimeMillis = millis();
      }
      // publish time only
      else
      {
        // publish time only
        if(millis() - lastTimeMillis > MQTT_TIMEREPORT_INTERVAL_MS)
        {
          lastTimeMillis = millis();
          published_payload[PUBLISH_TIME] = localTimeStr;
          MQTT_Publish(PUBLISH_TIME);
        }
      }
    }
  }
  ElegantOTA.loop();
  MQTT_client.loop();
  // pin check from the last lights update - published here, not from inside the MQTT callback
  if(pinCheckPending && MQTT_client.connected())
  {
    pinCheckPending = false;
    MQTT_client.publish(published_topic[PIN_CHECK].c_str(), published_payload[PIN_CHECK].c_str());
  }
}
// ================================ begin Wifi and config functions ================================
// set up wifi in STATION mode if wifi is available, or AP mode to provide setup access point 
void WiFi_Setup()
{
  // in AP mode (no credentials, or station connection failed) - leave the AP alone, since
  // loop() calls this every report interval and restarting the AP drops connected clients.
  // If there are saved credentials (e.g. the router was down when we tried), reboot every
  // AP_RETRY_MS to try WiFi again - but not while someone is connected to the setup page
  if (connectMode == AP)
  {
    if((WIFI_SSID != "REPLACE_ME") && (AP_RETRY_MS > 0) && (millis() - apStartMillis > AP_RETRY_MS))
    {
      if(WiFi.softAPgetStationNum() == 0)
      {
        #ifdef DEBUG_VERBOSE
          Serial.println("[WiFi] AP mode timeout with no clients - restart to retry WiFi");
        #endif
        oledString[0] = "Retry WiFi...";
        RefreshOLED(1);
        ESP.restart();
      }
      apStartMillis = millis();   // someone is on the setup page, check again later
    }
    return;
  }
  // no ssid name, go straight to AP mode
  if(WIFI_SSID == "REPLACE_ME")
  {
    #ifdef DEBUG_VERBOSE
      Serial.println("[WiFi] No SSID name from credentials");
    #endif
    StartAP();
    return;
  }
  // connected - first time through, switch to STATION mode
  if(WiFi.status() == WL_CONNECTED)
  {
    if(connectMode != STATION)
    {
      #ifdef DEBUG_VERBOSE
      Serial.println("in STATION mode");
      Serial.print("WiFi connected ");
      Serial.println(WiFi.localIP());
      #endif
      wifiIP = WiFi.localIP();
      sprintf(tmpStr, "ST %s", WiFi.localIP().toString().c_str());
      oledString[0] = tmpStr;
      RefreshOLED(1);
      connectMode = STATION;
      #ifdef DEBUG_VERBOSE
      Serial.println("ElegantOTA can be accessed at: http://" + WiFi.localIP().toString() + "/update");
      #endif
    }
    return;
  }
  // not connected (never connected, or connection lost) - keep trying for up to
  // WIFI_CONNECT_TIMEOUT_MS, then fall back to AP mode so the setup page is reachable
  connectMode = NOT_CONNECTED;
  unsigned long startMillis = millis();
  int attemptCount = 0;
  while(WiFi.status() != WL_CONNECTED)
  {
    if(millis() - startMillis > WIFI_CONNECT_TIMEOUT_MS)
    {
      #ifdef DEBUG_VERBOSE
        Serial.println("[WiFi] Station mode connection failed - fall back to AP mode...");
      #endif
      StartAP();
      return;
    }
    #ifdef DEBUG_VERBOSE
      Serial.printf("[WiFi] Station mode connection attempt %d\n", attemptCount);
      Serial.printf("[WiFi] Connection attempt %d\n", attemptCount);
    #endif
    sprintf(tmpStr, "WiFi attempt %d", attemptCount);
    oledString[0] = tmpStr;
    RefreshOLED(1);
    // the first attempt waits on the WiFi.begin() from setup() (or the automatic reconnect)
    if(attemptCount > 0)
    {
      WiFi.reconnect();
    }
    attemptCount++;
    WiFi.waitForConnectResult(WIFI_RETRY);
    // waitForConnectResult() returns early for some failures (e.g. SSID not found) - don't spin
    if(WiFi.status() != WL_CONNECTED)
    {
      delay(500);
    }
  }
  // connected - recursion sets STATION mode and updates the display
  WiFi_Setup();
}
// start the setup/OTA access point, named after the host
void StartAP()
{
  connectMode = AP;
  apStartMillis = millis();
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_HOSTNAME.c_str());
  WiFi.softAPConfig(apIP, apGateway, apSubnet);
  // answer every DNS lookup with our address so the setup page opens automatically
  dnsServer.start(DNS_PORT, "*", apIP);
  wifiIP = WiFi.softAPIP();
  #ifdef DEBUG_VERBOSE
    Serial.print("[WiFi] AP mode, connect to ");
    Serial.print(WIFI_HOSTNAME);
    Serial.print(" and go to http://");
    Serial.println(wifiIP);
  #endif

  sprintf(tmpStr, "WiFi %s", WIFI_HOSTNAME.c_str());
  oledString[0] = tmpStr;
  sprintf(tmpStr, "AP %s", wifiIP.toString().c_str());
  oledString[2] = tmpStr;
  RefreshOLED(1);
}
// ================================ end Wifi and config functions ================================
// ================================ begin MQTT functions ================================
// connect to MQTT server if not connected
bool MQTT_Setup()
{
  if(connectMode != STATION)
  {
    sprintf(tmpStr, "%s", "No MQTT in AP mode");
    oledString[1] = tmpStr;
    RefreshOLED(1);
    mqtt_connected = false;
    mqttConnectAttempts = 0;
    mqttFailStartMillis = 0;
    return false;
  }
  if(MQTT_client.connected())
  {
    mqtt_connected = true;
    mqttConnectAttempts = 0;
    mqttFailStartMillis = 0;
    return true;
  }
  // try to connect to MQTT
  MQTT_client.connect(mqttClientID.c_str(), mqtt_user.c_str(), mqtt_password.c_str());
  if(MQTT_client.connected())
  {
    oledString[1] = mqttClientID;
    RefreshOLED(1);

    #ifdef DEBUG_EXTRA_VERBOSE
    Serial.println();
    Serial.println("MQTT connected");
    Serial.println("==============");
    #endif
    // set up MQTT subscriptions
    // also lists published topics
    MQTT_Subscribe();
    #ifdef DEBUG_EXTRA_VERBOSE
    Serial.println("MQTT ready");
    #endif
    mqtt_connected = true;
    mqttConnectAttempts = 0;
    mqttFailStartMillis = 0;
  }
  else
  {
    // time failures from the first one since the last good connection
    if(mqttConnectAttempts == 0)
    {
      mqttFailStartMillis = millis();
    }
    mqttConnectAttempts++;
    // always report why the broker refused (PubSubClient state codes)
    int mqttState = MQTT_client.state();
    const char *reason = mqttState == MQTT_CONNECTION_TIMEOUT      ? "timeout" :
                         mqttState == MQTT_CONNECTION_LOST         ? "conn lost" :
                         mqttState == MQTT_CONNECT_FAILED          ? "no TCP conn" :
                         mqttState == MQTT_CONNECT_BAD_PROTOCOL    ? "bad protocol" :
                         mqttState == MQTT_CONNECT_BAD_CLIENT_ID   ? "bad client ID" :
                         mqttState == MQTT_CONNECT_UNAVAILABLE     ? "unavailable" :
                         mqttState == MQTT_CONNECT_BAD_CREDENTIALS ? "bad user/pass" :
                         mqttState == MQTT_CONNECT_UNAUTHORIZED    ? "unauthorized" : "unknown";
    sprintf(tmpStr, "No MQTT (%d) %s", mqttConnectAttempts, reason);
    oledString[1] = tmpStr;
    RefreshOLED(1);
    #ifdef DEBUG_VERBOSE
      Serial.printf("[MQTT] %s:%d as %s, user '%s' (password %d chars): state %d %s\n",
                    mqtt_server.c_str(), mqtt_port, mqttClientID.c_str(), mqtt_user.c_str(),
                    mqtt_password.length(), mqttState, reason);
      Serial.printf("[MQTT] WiFi '%s' status %d (3 = connected), IP %s, mask %s, gateway %s, RSSI %d, MAC %s, DHCP hostname '%s' (setting '%s')\n",
                    WiFi.SSID().c_str(), WiFi.status(), WiFi.localIP().toString().c_str(), WiFi.subnetMask().toString().c_str(),
                    WiFi.gatewayIP().toString().c_str(), WiFi.RSSI(), WiFi.macAddress().c_str(),
                    WiFi.getHostname(), WIFI_HOSTNAME.c_str());
    #endif
    mqtt_connected = false;
    // can't reach the broker (wrong server/user/password, or broker down) - fall back to
    // AP mode so the settings can be checked on the setup page. With saved WiFi credentials
    // the AP mode retry (AP_RETRY_MS) reboots later to try again
    if(millis() - mqttFailStartMillis > MQTT_FAIL_TIMEOUT_MS)
    {
      #ifdef DEBUG_VERBOSE
        Serial.printf("[MQTT] no connection after %d attempts - fall back to AP mode...\n", mqttConnectAttempts);
      #endif
      MQTT_client.disconnect();
      mqttConnectAttempts = 0;
      mqttFailStartMillis = 0;
      oledString[1] = "MQTT failed";
      StartAP();
    }
  }
  return mqtt_connected;
}
// set up subscriptions
//
void MQTT_Subscribe()
{
  #ifdef DEBUG_EXTRA_VERBOSE
  Serial.printf("Subscribing to %d topics\n", MAX_SUBSCRIBE);
  #endif
  for(int idx = 0; idx < MAX_SUBSCRIBE; idx++)
  {
    #ifdef DEBUG_EXTRA_VERBOSE
    Serial.printf("\tSubscribing to %s\n", subscribed_topic[idx].c_str());
    #endif
    MQTT_client.subscribe(subscribed_topic[idx].c_str());
  }
  #ifdef DEBUG_EXTRA_VERBOSE
  Serial.printf("Publishing %d topics\n", MAX_PUBLISH);
  for(int idx = 0; idx < MAX_PUBLISH; idx++)
  {
    Serial.printf("\tPublishing to %s\n", published_topic[idx].c_str());
  }
  #endif
}
//
// publish all topics
//
void MQTT_Publish()
{
  int pubSubResult = 0;
  for(int idx = 0; idx < MAX_PUBLISH; idx++)
  {
    MQTT_Publish(idx);
  }
  MQTT_client.loop();
}
//
// publish specific topic
// topicID is the index into the published_topic and published_payload arrays
// returns 0 if publish failed, 1 if publish succeeded
// Note that the PubSubClient library returns 0 for success and 1 for failure, so this function inverts that to return 1 for success and 0 for failure
// This function also calls MQTT_client.loop() to process any incoming messages and maintain the connection
// This function also prints debug information if DEBUG_VERBOSE is defined
//
void MQTT_Publish(int topicID)
{
  int pubSubResult = 0;
  #ifdef DEBUG_VERBOSE
  Serial.print("publishing ");
  Serial.println(published_topic[topicID]);
  #endif
  pubSubResult = MQTT_client.publish(published_topic[topicID].c_str(), published_payload[topicID].c_str(), published_payload[topicID].length());
  #ifdef DEBUG_VERBOSE
  Serial.print((pubSubResult == 0 ? "FAIL TO PUBLISH Topic: " : "PUBLISHED Topic: "));
  Serial.print(published_topic[topicID].c_str());
  Serial.print(" Payload: ");
  Serial.println(published_payload[topicID].c_str());
  #endif
  MQTT_client.loop();
}
// ================================ end MQTT functions ================================
// ================================ begin credentials and LITTLEFS functions ================================
// load one setting from LITTLEFS - leaves the default in place if the file was never written
void LoadSetting(const char * path, String &value)
{
  if(!LittleFS.exists(path))
  {
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Settings] %s not saved, using default\n", path);
    #endif
    return;
  }
  value = LITTLEFS_ReadFile(LittleFS, path);
  value.trim();
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Settings] %s loaded (%d chars)\n", path, value.length());
  #endif
}
// Saved settings belong to the firmware that wrote them. If this controller last ran a
// different project, wipe its files so this firmware starts from its own defaults
// (hostname/AP name, WiFi, MQTT). No marker = settings from older firmware: keep them.
#define PROJECT_ID   "MQTT_Minimal"
#define projectPath  "/project.txt"
void CheckProjectOwner()
{
  String owner = LittleFS.exists(projectPath) ? LITTLEFS_ReadFile(LittleFS, projectPath) : String("");
  owner.trim();
  if((owner.length() > 0) && (owner != PROJECT_ID))
  {
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Settings] saved by %s, wiping for %s\n", owner.c_str(), PROJECT_ID);
    #endif
    String names[32];
    int count = 0;
    File root = LittleFS.open("/");
    for(File f = root.openNextFile(); f && (count < 32); f = root.openNextFile())
    {
      if(!f.isDirectory())
      {
        String n = f.name();
        names[count++] = n.startsWith("/") ? n : "/" + n;
      }
      f.close();
    }
    root.close();
    for(int idx = 0; idx < count; idx++)
    {
      LittleFS.remove(names[idx]);
    }
  }
  if(owner != PROJECT_ID)
  {
    LITTLEFS_WriteFile(LittleFS, projectPath, PROJECT_ID);
  }
}
//
// load wifi credentials from LITTLEFS
//
void LoadCredentials()
{
  CheckProjectOwner();
  // settings never saved from the setup page keep their DeviceSpecific.h defaults
  LoadSetting(ssidPath, WIFI_SSID);
  LoadSetting(passPath, WIFI_PASSWORD);
  LoadSetting(clientPath, WIFI_HOSTNAME);
  LoadSetting(tzPath, tz);
  LoadSetting(dstPath, dst);

  gmtOffset_sec = atoi(tz.c_str()) * 3600; // convert hours to seconds
  daylightOffset_sec = atoi(dst.c_str()) * 3600; // convert hours to seconds

  LoadSetting(mqtt_serverPath, mqtt_server);
  mqttserverIP.fromString(mqtt_server.c_str());
  if(LittleFS.exists(mqtt_portPath))
  {
    String mqtt_portStr = LITTLEFS_ReadFile(LittleFS, mqtt_portPath);
    mqtt_portStr.trim();
    mqtt_port = atoi(mqtt_portStr.c_str());
  }
  if(mqtt_port == 0)
  {
    mqtt_port = 1883;
  }
  LoadSetting(mqtt_userPath, mqtt_user);
  LoadSetting(mqtt_passwordPath, mqtt_password);
  if(LittleFS.exists(messageSegmentPath))
  {
    String segStr = LITTLEFS_ReadFile(LittleFS, messageSegmentPath);
    segStr.trim();
    messageSegment = constrain(segStr.toInt(), 0, MESSAGE_SEGMENTS - 1);
  }
  #ifdef DEBUG_VERBOSE
    Serial.printf("Message segment: %d\n", messageSegment);
  #endif
  // the SX1509 address used to be a setup page setting - it's found at startup now
  if(LittleFS.exists(sx1509OldAddressPath))
  {
    LittleFS.remove(sx1509OldAddressPath);
  }
  LITTLEFS_ReadFile(LittleFS, "/wifimanager.html");
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.print("SSID: ");
    Serial.println(WIFI_SSID);
    Serial.print("PASSWORD: ");
    Serial.printf("(%d chars)\n", WIFI_PASSWORD.length());
    Serial.print("Timezone offset: ");
    Serial.print(tz);
    Serial.print(" ");
    Serial.println(gmtOffset_sec);
    Serial.print("DST offset: ");
    Serial.print(dst);
    Serial.print(" ");
    Serial.println(daylightOffset_sec);

    Serial.println("MQTT credentials");
    Serial.print("Server: ");
    Serial.println(mqtt_server);
    Serial.print("Port: ");
    Serial.println(mqtt_port);
    Serial.print("User: ");
    Serial.println(mqtt_user);
    Serial.print("Password: ");
    Serial.printf("(%d chars)\n", mqtt_password.length());
  #endif
  WriteHTML();
}
//
// write the main page with the current credentials
//
void WriteHTML()
{
  // write main html page
  char tempStr[32];
  LITTLEFS_WriteFile(LittleFS, pagePath, "<!DOCTYPE html>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "<html>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "<head>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  <title>");
  LITTLEFS_AppendFile(LittleFS, pagePath, WIFI_HOSTNAME.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, " Credentials</title>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  <meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  <link rel=\"icon\" href=\"data:,\">");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  <link rel=\"stylesheet\" type=\"text/css\" href=\"style.css\">");
  LITTLEFS_AppendFile(LittleFS, pagePath, "</head>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "<body>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  <div class=\"topnav\">");
  //LITTLEFS_AppendFile(LittleFS, pagePath, "    <h1>Sump Monitor Credentials</h1>");
  sprintf(tmpStr, "    <h1>%s Credentials</h1>", WIFI_HOSTNAME.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
  sprintf(tmpStr, "    <p>Version %s, built %s %s</p>", FW_VERSION, __DATE__, __TIME__);
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
  LITTLEFS_AppendFile(LittleFS, pagePath, "  </div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  <div class=\"content\">");
  LITTLEFS_AppendFile(LittleFS, pagePath, "    <div class=\"card-grid\">");
  LITTLEFS_AppendFile(LittleFS, pagePath, "      <div class=\"card\">");
  LITTLEFS_AppendFile(LittleFS, pagePath, "        <form action=\"/\" method=\"POST\">");
  LITTLEFS_AppendFile(LittleFS, pagePath, "          <p>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<div>WiFi Credentials</div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "            <label for=\"ssid\">SSID</label>");
  sprintf(tmpStr, "            <input type=\"text\" id =\"ssid\" name=\"ssid\" value=\"%s\"><br>",  WIFI_SSID.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "            <label for=\"pass\">Password</label>");
  // passwords are never written into the page - blank keeps the current one
  strcpy(tmpStr, "            <input type=\"text\" id =\"pass\" name=\"pass\" placeholder=\"leave blank to keep current\"><br>");
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "            <label for=\"clientname\">Host Name</label>");
  sprintf(tmpStr, "            <input type=\"text\" id =\"clientname\" name=\"clientname\" value=\"%s\"><br>", WIFI_HOSTNAME.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
  
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<hr/>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<div>MQTT setup</div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<label for=\"mqtt_serverIP\">MQTT server IP</label>");
  sprintf(tmpStr, "            <input type=\"text\" id =\"mqtt_serverIP\" name=\"mqtt_serverIP\" value=\"%s\"><br>", mqtt_server.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "            <label for=\"mqtt_port\">MQTT port</label>");
  sprintf(tmpStr, "            <input type=\"text\" id =\"mqtt_port\" name=\"mqtt_port\" value=\"%d\"><br>", (int)mqtt_port);
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "            <label for=\"mqtt_user\">MQTT user name</label>");
  sprintf(tmpStr, "            <input type=\"text\" id =\"mqtt_user\" name=\"mqtt_user\" value=\"%s\"><br>", mqtt_user.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "            <label for=\"mqtt_password\">MQTT password</label>");
  strcpy(tmpStr, "            <input type=\"text\" id =\"mqtt_password\" name=\"mqtt_password\" placeholder=\"leave blank to keep current\"><br>");
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "			<hr/>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<div>Lights</div>");
  sprintf(tmpStr, "			<label for=\"%s\">Message segment</label>", PARAM_MESSAGE_SEGMENT);
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
  sprintf(tmpStr, "            <select id=\"%s\" name=\"%s\">", PARAM_MESSAGE_SEGMENT, PARAM_MESSAGE_SEGMENT);
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
  {
    const char *segmentNames[MESSAGE_SEGMENTS] = {"first", "second", "third"};
    for(int segIdx = 0; segIdx < MESSAGE_SEGMENTS; segIdx++)
    {
      sprintf(tmpStr, "              <option value=\"%d\"%s>%d - %s 16 bits</option>",
              segIdx, (segIdx == messageSegment) ? " selected" : "", segIdx, segmentNames[segIdx]);
      LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
    }
  }
  LITTLEFS_AppendFile(LittleFS, pagePath, "            </select><br>");
  // read only - the address is found at startup
  if(sx1509Ok)
  {
    sprintf(tmpStr, "			<div>SX1509 found at I2C address 0x%02X</div>", sx1509Address);
  }
  else
  {
    strcpy(tmpStr, "			<div>SX1509 not found at 0x3E, 0x3F, 0x70 or 0x71 - check wiring and power, then restart</div>");
  }
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "			<hr/>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<div>Time zone and DST offsets (hours)</div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<label for=\"tz\">Time Zone offset from GST</label>");
  sprintf(tmpStr, "            <input type=\"text\" id =\"timezone\" name=\"timezone\" value=\"%s\"><br>", tz.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
  
  LITTLEFS_AppendFile(LittleFS, pagePath, "            <label for=\"dst\">DST offset</label>");
  sprintf(tmpStr, "            <input type=\"text\" id =\"dst\" name=\"dst\" value=\"%s\"><br>", dst.c_str());
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);
  LITTLEFS_AppendFile(LittleFS, pagePath, "			<hr/>");

  LITTLEFS_AppendFile(LittleFS, pagePath, "            <input type =\"submit\" value =\"Submit\">");
  // type="button" so it doesn't submit (save + restart) the settings form
  strcpy(tmpStr, "          <button type=\"button\" onclick=\"location.href='/update'\">OTA</button>");
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "          </p>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "        </form>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "      </div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "    </div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  </div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "</body>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "</html>");
}
//
// apply the values submitted from the setup page (collected by the HTTP_POST handler), save and restart
void ApplyPendingSettings()
{
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Settings] applying %d values from the setup page\n", pendingParamCount);
  #endif
  for(int idx = 0; idx < pendingParamCount; idx++)
  {
    const String &name = pendingParamName[idx];
    const String &value = pendingParamValue[idx];
    if (name == PARAM_INPUT_1)
    {
      WIFI_SSID = value;
    }
    else if (name == PARAM_INPUT_2)
    {
      // blank = keep the current password (the setup page never shows it)
      if(value.length())
      {
        WIFI_PASSWORD = value;
      }
    }
    else if (name == PARAM_INPUT_3)
    {
      WIFI_HOSTNAME = value;
    }
    else if (name == PARAM_INPUT_4)
    {
      tz = value;
    }
    else if (name == PARAM_INPUT_5)
    {
      dst = value;
    }
    else if (name == PARAM_INPUT_6)
    {
      mqtt_server = value;
    }
    else if (name == PARAM_INPUT_7)
    {
      mqtt_port = atoi(value.c_str());
      if(mqtt_port == 0)
      {
        mqtt_port = 1883;
      }
    }
    else if (name == PARAM_INPUT_8)
    {
      mqtt_user = value;
    }
    else if (name == PARAM_INPUT_9)
    {
      // blank = keep the current password (the setup page never shows it)
      if(value.length())
      {
        mqtt_password = value;
      }
    }
    else if (name == PARAM_MESSAGE_SEGMENT)
    {
      String segStr = value;
      segStr.trim();
      // blank keeps the current segment, anything else is limited to 0..MESSAGE_SEGMENTS-1
      if(segStr.length())
      {
        messageSegment = constrain(segStr.toInt(), 0, MESSAGE_SEGMENTS - 1);
      }
    }
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.printf("%s %s\n", name.c_str(), name.indexOf("pass") >= 0 ? "(hidden)" : value.c_str());
    #endif
  }
  SaveCredentials();
}
// save credentials to files
//
void SaveCredentials()
{
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.println("SaveCredentials()");
  #endif
  LITTLEFS_WriteFile(LittleFS, ssidPath, WIFI_SSID.c_str());
  LITTLEFS_WriteFile(LittleFS, passPath, WIFI_PASSWORD.c_str());
  LITTLEFS_WriteFile(LittleFS, clientPath, WIFI_HOSTNAME.c_str());
  LITTLEFS_WriteFile(LittleFS, tzPath, tz.c_str());
  LITTLEFS_WriteFile(LittleFS, dstPath, dst.c_str());
  LITTLEFS_WriteFile(LittleFS, mqtt_serverPath, mqtt_server.c_str());
  sprintf(mqtt_portStr, "%d", mqtt_port);
  LITTLEFS_WriteFile(LittleFS, mqtt_portPath, mqtt_portStr);
  LITTLEFS_WriteFile(LittleFS, mqtt_userPath, mqtt_user.c_str());
  LITTLEFS_WriteFile(LittleFS, mqtt_passwordPath, mqtt_password.c_str());
  sprintf(tmpStr, "%d", messageSegment);
  LITTLEFS_WriteFile(LittleFS, messageSegmentPath, tmpStr);
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.print("SSID set to: ");
    Serial.println(WIFI_SSID);
    Serial.print("Password set to: ");
    Serial.printf("(%d chars)\n", WIFI_PASSWORD.length());
    Serial.print("IP Address: ");
    Serial.println(wifiIP.toString());
    Serial.print("Time zone offset set to: ");
    Serial.println(tz);
    Serial.print("DST offset set to: ");
    Serial.println(dst);
    Serial.print("MQTT server IP: ");
    Serial.println(mqtt_server);
    Serial.print("MQTT port: ");
    Serial.println(mqtt_port);
    Serial.print("MQTT username: ");
    Serial.println(mqtt_user);
    Serial.print("MQTT password: ");
    Serial.printf("(%d chars)\n", mqtt_password.length());
  #endif
  #ifdef DEBUG_VERBOSE
    // read back what was written so the serial log shows whether the save worked
    Serial.printf("[Settings] saved - read back SSID '%s' host '%s' MQTT %s:%s user '%s' segment '%s'\n",
                  LITTLEFS_ReadFile(LittleFS, ssidPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, clientPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, mqtt_serverPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, mqtt_portPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, mqtt_userPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, messageSegmentPath).c_str());
  #endif
  LittleFS.end();
  delay(500);
  ESP.restart();
}
// ================================ end WiFi initialize/credentials functions ================================
// ================================ begin NTP/RTC time functions ================================
// get local time (initially set via NTP server, after set get from ESP32 RTC)
void UpdateLocalTime()
{
  if((connectMode != STATION) && (!rtcTimeSet))
  {
    sprintf(localTimeStr, "Time not set, wifi not connected");
    return;
  }
  // if not set from NTP, get time and set RTC
  if(!rtcTimeSet)
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.print("Time from NTP server ");
    #endif
    struct tm timeinfo;
    //configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
    configTime(gmtOffset_sec, daylightOffset_sec, "time.nist.gov", "0.pool.ntp.org", "1.pool.ntp.org");
    // getLocalTime() waits up to WIFI_RETRY ms per attempt; give up after a few so an
    // unreachable NTP server can't hang the device - the next call will retry
    int ntpAttempts = 0;
    while(!getLocalTime(&timeinfo, WIFI_RETRY))
    {
      #ifdef DEBUG_EXTRA_VERBOSE
        Serial.println("failed to get time from NTP");
      #endif
      if(++ntpAttempts >= NTP_RETRY_COUNT)
      {
        sprintf(localTimeStr, "Time not set, no NTP response");
        return;
      }
    }
    //GET DATE
    strftime(dayMonth, sizeof(dayMonth), "%d", &timeinfo);
    strftime(monthName, sizeof(monthName), "%b", &timeinfo);
    strftime(year, sizeof(year), "%Y", &timeinfo);
    dayNum = atoi(dayMonth);
    monthNum = timeinfo.tm_mon+1;
    yearNum = atoi(year);

    //GET TIME
    strftime(hour, sizeof(hour), "%H", &timeinfo);
    strftime(minute, sizeof(minute), "%M", &timeinfo);
    strftime(second, sizeof(second), "%S", &timeinfo);
    hourNum = atoi(hour);
    minNum = atoi(minute);
    secondNum = atoi(second);

    //rtc.setTime(secondNum, minNum, hourNum, dayNum, monthNum, yearNum);
    rtc.setTimeStruct(timeinfo);
    rtcTimeSet = true;

    lastMinNum = minNum;
    lastHourNum = hourNum;
    lastDayNum = dayNum;
  }
  // use RTC for time
  else
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.print("get time from local RTC...");
    #endif
    // read all fields from one snapshot so they can't straddle a second/minute rollover
    struct tm timeinfo = rtc.getTimeStruct();
    dayNum = timeinfo.tm_mday;
    monthNum = timeinfo.tm_mon + 1;
    yearNum = timeinfo.tm_year + 1900;
    hourNum = timeinfo.tm_hour;   // 24-hour (rtc.getHour() defaults to 12-hour)
    minNum = timeinfo.tm_min;
    secondNum = timeinfo.tm_sec;
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.print("...time retrieved from local RTC ");
    #endif
  }
  // set last time values to current
  if(lastMinNum == -1)
  {
    lastMinNum = minNum;
    lastHourNum = hourNum;
    lastDayNum = dayNum;
  }
  sprintf(localTimeStr, "%02d/%02d/%04d %02d:%02d:%02d", monthNum, dayNum, yearNum, hourNum, minNum, secondNum);
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.print("localTimeStr = ");
    Serial.println(localTimeStr);
  #endif
  if(!connectDateTimeSet)
  {
    strcpy(connectTimeStr, localTimeStr);
    connectDateTimeSet = true;
  }
}
//
// ================================ end NTP/RTC time functions ================================
//
// ================================ begin LITTLEFS functions ================================
//
// Initialize LITTLEFS
void LITTLEFS_Init() 
{
  if (!LittleFS.begin(true)) 
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("An error has occurred while mounting LITTLEFS");
    #endif
    return;
  }
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.println("LITTLEFS mounted successfully");
  #endif
}
//
// Read File from LITTLEFS
//
String LITTLEFS_ReadFile(fs::FS &fs, const char * path)
{
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.printf("Reading file: %s\n", path);
  #endif
  File file = fs.open(path);
  if(!file || file.isDirectory())
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("failed to open file for reading");
    #endif
    return String();
  }
  
  String fileContent;
  while(file.available())
  {
    fileContent = file.readStringUntil('\n');
  }
  file.close();
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.println("file read");
    Serial.println("returning file content");
  #endif
  return fileContent;
}
//
// Write to LITTLEFS file
//
void LITTLEFS_WriteFile(fs::FS &fs, const char * path, const char * message)
{
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.printf("Writing >>%s<< to file: %s\n", message, path);
  #endif
  File file = fs.open(path, FILE_WRITE);
  if(!file)
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("failed to open file for writing");
    #endif
    return;
  }
  if(!file.print(message))
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("- file write failed");
    #endif
  }
  file.close();
}
//
// Append to LITTLEFS file
//
void LITTLEFS_AppendFile(fs::FS &fs, const char * path, const char * message)
{
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.println(message);
  #endif
  File file = fs.open(path, FILE_APPEND);
  if(!file)
  {
    #ifdef DEBUG_DEBUG_EXTRA_VERBOSE
      Serial.println("failed to open file for writing");
    #endif
    return;
  }
  if(!file.print(message))
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("- file write failed");
    #endif
  }
  file.close();
}
//
// list LITTLEFS files
//
void LITTLEFS_ListDir(fs::FS &fs, const char * dirname, uint8_t levels)
{
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.printf("Listing directory: %s\r\n", dirname);
  #endif
  File root = fs.open(dirname);
  if(!root)
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("failed to open directory");
    #endif
    return;
  }
  if(!root.isDirectory())
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println(" - not a directory");
    #endif
    return;
  }

  File file = root.openNextFile();
  while(file)
  {
    if(file.isDirectory())
    {
      #ifdef DEBUG_EXTRA_VERBOSE
        Serial.print("  DIR : ");
        Serial.println(file.name());
      #endif
      if(levels)
      {
        LITTLEFS_ListDir(fs, file.name(), levels -1);
      }
    }
    else 
    {
      #ifdef DEBUG_EXTRA_VERBOSE
        Serial.print("  FILE: ");
        Serial.print(file.name());
        Serial.print("\tSIZE: ");
        Serial.println(file.size());
      #endif
    }
    file = root.openNextFile();
  }
}
//
// delete named file from LITTLEFS
//
void LITTLEFS_DeleteFile(fs::FS &fs, const char * path)
{
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.printf("Deleting file: %s\n", path);
  #endif
  if(fs.remove(path))
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("file deleted");
    #endif
  }
  else 
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("delete failed");
    #endif
  }
}
// ================================ end credentials and LITTLEFS functions ================================
// ================================ begin OLED display functions ================================
// update OLED display
void RefreshOLED(int fontSize)
{
  #ifdef USE_DISPLAY
  //if(!oledDisplayActive)
  //{
  //  return;
  //}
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
  //oledDisplay.display();
  #endif
}
// ================================ end OLED display functions ================================
// ================================ begin ElegantOTA support functions ========================================
void onOTAStart() {
  // Log when OTA has started
  #ifdef DEBUG_VERBOSE
    Serial.println("OTA update started!");
  #endif
  // stay awake for the upload
  LowPower_Hold();
  // <Add your own code here>
}
//
// Log OTA progress
//
void onOTAProgress(size_t current, size_t final) {
  // Log every 1 second
  if (millis() - ota_progress_millis > 1000) {
    ota_progress_millis = millis();
    #ifdef DEBUG_VERBOSE
      Serial.printf("OTA Progress Current: %u bytes, Final: %u bytes\n", current, final);
    #endif
  }
}
//
// Log when OTA has finished
//
void onOTAEnd(bool success) {
  // Log when OTA has finished
  #ifdef DEBUG_VERBOSE
    if (success) {
      Serial.println("OTA update finished successfully!");
    } else {
      Serial.println("There was an error during OTA update!");
    }
  #endif
  LowPower_Release();
  // <Add your own code here>
}
// ================================ end ElegantOTA support functions ================================
// ================================ begin low power functions ================================
// Battery devices define LOW_POWER in the device header: the CPU light sleeps whenever every
// task is idle and WiFi dozes between AP beacons, staying associated. This needs Arduino built
// as an ESP-IDF component with power management on (see SlidingDoorLock's platformio.ini and
// sdkconfig.defaults). Mains powered devices leave LOW_POWER undefined and these do nothing.
#ifdef LOW_POWER
esp_pm_lock_handle_t awakeLock = NULL;
#endif
void LowPower_Setup()
{
  #ifdef LOW_POWER
    esp_pm_config_esp32_t pmConfig = {};
    pmConfig.max_freq_mhz = LOW_POWER_MAX_MHZ;
    pmConfig.min_freq_mhz = LOW_POWER_MIN_MHZ;
    pmConfig.light_sleep_enable = true;
    esp_err_t err = esp_pm_configure(&pmConfig);
    if(err != ESP_OK)
    {
      #ifdef DEBUG_VERBOSE
        Serial.printf("[Power] light sleep not available (%s)\n", esp_err_to_name(err));
      #endif
    }
    // holding the APB at full speed also blocks light sleep - PWM and OTA need both
    esp_pm_lock_create(ESP_PM_APB_FREQ_MAX, 0, "awake", &awakeLock);
    // the Arduino core clocks Serial from the APB, which drops to LOW_POWER_MIN_MHZ whenever
    // nothing holds it - bytes sent across a change come out garbled. REF_TICK is a fixed 1 MHz
    Serial.flush();
    uart_config_t uartConfig = {};
    uartConfig.baud_rate = 115200;
    uartConfig.data_bits = UART_DATA_8_BITS;
    uartConfig.parity = UART_PARITY_DISABLE;
    uartConfig.stop_bits = UART_STOP_BITS_1;
    uartConfig.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uartConfig.source_clk = UART_SCLK_REF_TICK;
    uart_param_config(UART_NUM_0, &uartConfig);
  #endif
}
// stay fully awake until LowPower_Release() - calls nest
void LowPower_Hold()
{
  #ifdef LOW_POWER
    if(awakeLock != NULL)
    {
      esp_pm_lock_acquire(awakeLock);
    }
  #endif
}
void LowPower_Release()
{
  #ifdef LOW_POWER
    if(awakeLock != NULL)
    {
      esp_pm_lock_release(awakeLock);
    }
  #endif
}
// called at the top of loop() - blocking here lets the idle task put the CPU to sleep
void LowPower_Idle()
{
  #ifdef LOW_POWER
    delay(LOW_POWER_LOOP_DELAY_MS);
  #endif
}
// ================================ end low power functions ================================// ================================ begin device specific functions ================================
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
    // don't hang here - WiFi, MQTT and the setup page keep running, the lights just do nothing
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
  // page was written by LoadCredentials() before the board was found - rewrite it with its address
  WriteHTML();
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
//
// read sensors - fill in published_payload[] and return true if anything changed
// (everything is published), false to publish only the time
//
bool ReadSensors()
{
  #ifdef DEBUG_VERBOSE
    Serial.println("=====================================================================================================");
    Serial.println("read sensors");
  #endif
  bool changed = false;
  if(changed)
  {
    UpdateLocalTime();
  }
  published_payload[PUBLISH_TIME] = localTimeStr;

  return changed;
}
// ================================ end device specific functions ================================
