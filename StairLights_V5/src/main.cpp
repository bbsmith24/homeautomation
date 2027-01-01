/*
  MQTT Neopixel Stair lighting control
    By: Brian Smith
    Date: April 2025
    License: This code is public domain but you buy me a beer if you use this and we meet someday (Beerware License).
    
    Based on MQTT_Minimal framework also by Brian Smith

*/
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
#include "StairLights_V5.h"     // specific defines for this device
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
void ColorChangeTask(void * parameter);
void SetColors(uint8_t r, uint8_t g, uint8_t b, uint8_t bright);
bool ScanPatternFile(const char *path, std::vector<String> *names, int want, std::vector<StairStep> *steps, String &err);
int PatternCount();
int FindPattern(const String &text);
void SelectPattern(int number);
void SetLightStatus(const String &text);
void LightsWebSetup();
void PatternUploadChunk(AsyncWebServerRequest *request, const String &filename, size_t index, uint8_t *data, size_t len, bool final);
String LightsStateString();
String LightColorsString();
extern AsyncEventSource lightEvents;
String HtmlEscape(const String &text);
// handle subscribed messages
void MQTT_Callback(char* topic, byte* message, unsigned int length) 
{ 
  #ifdef DEBUG_VERBOSE
    Serial.print("Message arrived on topic: ");
    Serial.print(topic);
    Serial.print(" Message: ");
  #endif
  String messageTemp;
  for (int i = 0; i < length; i++) 
  {
    messageTemp += (char)message[i];
  }
  #ifdef DEBUG_VERBOSE
    Serial.print(messageTemp.c_str());
    Serial.println();
  #endif

  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.print("MQTT_Callback ");
    Serial.print(topic);
    Serial.print(" ");
    Serial.print(messageTemp.c_str());
    Serial.print(" (");
    Serial.print(length);
    Serial.println(")");
  #endif

  if(strcmp(topic, subscribed_topic[SUBSCRIBE_RED].c_str()) == 0)
  {
    redVal = atoi(messageTemp.c_str());
    redVal = map(redVal, 0, 100, 0, 255);
    lightingChange = true;
    #ifdef DEBUG_VERBOSE
      Serial.print("Red ");
      Serial.println(redVal);
    #endif  
  }
  else if(strcmp(topic, subscribed_topic[SUBSCRIBE_GREEN].c_str()) == 0)
  {
    greenVal = atoi(messageTemp.c_str());
    greenVal = map(greenVal, 0, 100, 0, 255);
    lightingChange = true;
    #ifdef DEBUG_VERBOSE
      Serial.print("Green ");
      Serial.println(greenVal);
    #endif
  }
  else if(strcmp(topic, subscribed_topic[SUBSCRIBE_BLUE].c_str()) == 0)
  {
    blueVal = atoi(messageTemp.c_str());
    blueVal = map(blueVal, 0, 100, 0, 255);
    lightingChange = true;
    #ifdef DEBUG_VERBOSE
      Serial.print("Blue ");
      Serial.println(blueVal);
    #endif
  }
  else if(strcmp(topic, subscribed_topic[SUBSCRIBE_BRIGHT].c_str()) == 0)
  {
    brightVal =  atoi(messageTemp.c_str());
    brightVal = map(brightVal, 0, 100, 0, MAX_BRIGHT);
    lightingChange = true;
    #ifdef DEBUG_VERBOSE
      Serial.print("Brightness ");
      Serial.println(brightVal);
    #endif
  }
  else if(strcmp(topic, subscribed_topic[SUBSCRIBE_PATTERN].c_str()) == 0)
  {
    // 0 = solid colour, 1.. = pattern from the setup file, or a pattern's name
    int number = FindPattern(messageTemp);
    if(number >= 0)
    {
      patternVal = number;
      SelectPattern(number);
    }
    #ifdef DEBUG_VERBOSE
      Serial.printf("Pattern \"%s\" -> %d%s\n", messageTemp.c_str(), number, (number < 0) ? " (no such pattern, ignored)" : "");
    #endif
  }
  #ifdef DEBUG_EXTRA_VERBOSE
    Serial.print("New pattern: ");
    Serial.println(patternVal);
    Serial.print("New color: 0x");
    Serial.print(redVal, HEX);
    Serial.print(" 0x");
    Serial.print(greenVal, HEX);
    Serial.print(" 0x");
    Serial.print(blueVal, HEX);
    Serial.print(" 0x");
    Serial.println(brightVal, HEX);
  #endif
  // OLED line 3 follows what ColorChangeTask shows (lightStatus)
}
//
// main setup
//
void setup()
{
  Serial.begin(115200);
  delay(5000);
  Serial.println("MQTT minimal framework");
  Serial.println("======================");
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
  oledString[3] = mqttDeviceName;
  RefreshOLED(1);

  // open LittleFS, format 
  if(!LittleFS.begin(FORMAT_LITTLEFS_IF_FAILED))
  {
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.println("LITTLEFS Mount Failed");
    #endif
    oledString[0] = "LITTLEFS Mount Failed";
    RefreshOLED(1);
    return;
  }

  // load login credentials and other wifi/mqtt info
  // creates homepage with credential info
  LoadCredentials();
  // guards the pattern setup file and its names - MQTT, the web pages and ColorChangeTask share them
  fileMutex = xSemaphoreCreateMutex();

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
  MQTT_client.setBufferSize(MQTT_BUFFER_BYTES);
  #ifdef MQTT_KEEPALIVE_S
    MQTT_client.setKeepAlive(MQTT_KEEPALIVE_S);
  #endif

  if(strlen(WIFI_HOSTNAME.c_str()) == 0)
  {
    WIFI_HOSTNAME = "REPLACE_ME";
  }
  if(strlen(WIFI_SSID.c_str()) == 0)
  {
    WIFI_SSID = "REPLACE_ME";
  }
  if(strlen(WIFI_PASSWORD.c_str()) == 0)
  {
    WIFI_PASSWORD = "REPLACE_ME";
  }
  #ifdef DEBUG_VERBOSE
    Serial.printf("WiFi Setup user %s password (%d chars) host %s\n",WIFI_SSID.c_str(), WIFI_PASSWORD.length(), WIFI_HOSTNAME.c_str());
  #endif
  // Initialize WiFi
  connectMode = NOT_CONNECTED;
  WiFi.hostname(WIFI_HOSTNAME);
  #ifdef DEBUG_VERBOSE
    Serial.printf("start WiFi %s\n",WIFI_SSID.c_str());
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
  sprintf(tmpStr, "%s%c%c%c%c", mqttClientID.c_str(), (char)random(65, 90), (char)random(65, 90), (char)random(65, 90), (char)random(65, 90));
  mqttClientID = tmpStr;
  #ifdef DEBUG_VERBOSE
    Serial.printf("Random MQTT client name %s\n", tmpStr);
  #endif

  MQTT_Setup();

  UpdateLocalTime();
  published_payload[PUBLISH_TIME] = localTimeStr;
  published_payload[BOOT_TIME] = localTimeStr;
  MQTT_Publish(PUBLISH_TIME);
  MQTT_Publish(BOOT_TIME);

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

  // stored patterns: the /lights page (upload, try a pattern) and the names from the setup file
  LightsWebSetup();

  // Start web server
  server.begin();
  redVal = 255;
  greenVal = 255;
  blueVal = 255;
  brightVal = 32;
  patternVal = 0;
  lightingChange = true;   // ColorChangeTask shows the solid colour once it starts
  if(LittleFS.exists(PATTERN_FILE))
  {
    String err;
    if(!ScanPatternFile(PATTERN_FILE, &patternNames, 0, nullptr, err))
    {
      patternNames.clear();
      Serial.printf("[Patterns] %s: %s\n", PATTERN_FILE, err.c_str());
    }
  }
  // what was playing before the restart (openHAB may send it again anyway)
  if(LittleFS.exists(SELECTED_FILE))
  {
    String saved = LITTLEFS_ReadFile(LittleFS, SELECTED_FILE);
    saved.trim();
    int number = saved.toInt();
    if((number >= 0) && (number <= (int)patternNames.size()))
    {
      requestedPattern = number;
      patternVal = number;
    }
  }
  #ifdef DEBUG_VERBOSE
    Serial.printf("[Patterns] %u in %s, showing %d\n", (unsigned)patternNames.size(), PATTERN_FILE, (int)requestedPattern);
  #endif
  // create color change task on core 0
  // tried this to fix what ended up to be an incompatiblity between
  // PrettyOTA and the Neopixel libraries. Ultimatly changing back to 
  // ElegantOTA fixed it, so this may not be needed, but it can't hurt wither
  xTaskCreatePinnedToCore(
      ColorChangeTask, /* Function to implement the task */
      "ColorChangeTask", /* Name of the task */
      10000,  /* Stack size in words */
      NULL,  /* Task input parameter */
      0,  /* Priority of the task */
      &Task1,  /* Task handle. */
      0); /* Core where the task should run */
  lastMillis = millis();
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
      // publish time only
      if(millis() - lastTimeMillis > MQTT_TIMEREPORT_INTERVAL_MS)
      {
        lastTimeMillis = millis();
        published_payload[PUBLISH_TIME] = localTimeStr;
        MQTT_Publish(PUBLISH_TIME);
        MQTT_Publish(BOOT_TIME);
      }
    }
  }
  // the lights themselves are ColorChangeTask's - here only the slow work it hands over
  if(lightStatusChanged)
  {
    portENTER_CRITICAL(&lightStatusMux);
    String status = lightStatus;
    lightStatusChanged = false;
    portEXIT_CRITICAL(&lightStatusMux);
    oledString[2] = status;
    RefreshOLED(1);
  }
  // open /lights pages follow the strip. A page that can't keep up skips to the latest colours
  static unsigned long lastLightEvent = 0;
  if(shownColorsChanged && (millis() - lastLightEvent >= LIGHT_EVENT_MS) && (lightEvents.avgPacketsWaiting() < 3))
  {
    lastLightEvent = millis();
    shownColorsChanged = false;   // before the copy: a change during it is sent next time
    if(lightEvents.count() > 0)
    {
      lightEvents.send(LightColorsString().c_str());
    }
  }
  if(saveSelection)
  {
    saveSelection = false;
    xSemaphoreTake(fileMutex, portMAX_DELAY);
    LITTLEFS_WriteFile(LittleFS, SELECTED_FILE, String((int)requestedPattern).c_str());
    xSemaphoreGive(fileMutex);
  }
  if(publishNames && mqtt_connected)
  {
    publishNames = false;
    // the whole list in one retained message, as openHAB command description options
    xSemaphoreTake(fileMutex, portMAX_DELAY);
    std::vector<String> names = patternNames;
    xSemaphoreGive(fileMutex);
    String list = "0=Solid colour";
    for(size_t idx = 0; idx < names.size(); idx++)
    {
      String name = names[idx];
      name.replace(",", " ");   // a comma would split the option list,
      name.replace("=", " ");   // and = splits number from name
      list += "," + String(idx + 1) + "=" + name;
    }
    published_payload[PUBLISH_PATTERN_LIST] = list;
    MQTT_Publish(PUBLISH_PATTERN_LIST);
  }
  ElegantOTA.loop();
  MQTT_client.loop();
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
        Serial.println("[WiFi] AP mode timeout with no clients - restart to retry WiFi");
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
      sprintf(tmpStr, "STATION %s", WiFi.localIP().toString().c_str());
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
      Serial.println("[WiFi] Station mode connection failed - fall back to AP mode...");
      StartAP();
      return;
    }
    #ifdef DEBUG_VERBOSE
      Serial.printf("[WiFi] Attempting to connect to SSID '%s' (password %d chars)\n", WIFI_SSID.c_str(), WIFI_PASSWORD.length());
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
  Serial.print("[WiFi] AP mode, connect to ");
  Serial.print(WIFI_HOSTNAME);
  Serial.print(" and go to http://");
  Serial.println(wifiIP);
  sprintf(tmpStr, "AP %s", wifiIP.toString().c_str());
  oledString[0] = tmpStr;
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
    publishNames = true;   // loop() sends the pattern names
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
    Serial.printf("[MQTT] %s:%d as %s, user '%s' (password %d chars): state %d %s\n",
                  mqtt_server.c_str(), mqtt_port, mqttClientID.c_str(), mqtt_user.c_str(),
                  mqtt_password.length(), mqttState, reason);
    Serial.printf("[MQTT] WiFi '%s' status %d (3 = connected), IP %s, mask %s, gateway %s, RSSI %d, MAC %s, DHCP hostname '%s' (setting '%s')\n",
                  WiFi.SSID().c_str(), WiFi.status(), WiFi.localIP().toString().c_str(), WiFi.subnetMask().toString().c_str(),
                  WiFi.gatewayIP().toString().c_str(), WiFi.RSSI(), WiFi.macAddress().c_str(),
                  WiFi.getHostname(), WIFI_HOSTNAME.c_str());
    mqtt_connected = false;
    // can't reach the broker (wrong server/user/password, or broker down) - fall back to
    // AP mode so the settings can be checked on the setup page. With saved WiFi credentials
    // the AP mode retry (AP_RETRY_MS) reboots later to try again
    if(millis() - mqttFailStartMillis > MQTT_FAIL_TIMEOUT_MS)
    {
      Serial.printf("[MQTT] no connection after %d attempts - fall back to AP mode...\n", mqttConnectAttempts);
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
void MQTT_Subscribe()
{
  #ifdef DEBUG_EXTRA_VERBOSE
  Serial.printf("Subscribing to %d topics\n", MAX_SUBSCRIBE);
  #endif
  for(int idx = 0; idx < MAX_SUBSCRIBE; idx++)
  {
    #ifdef DEBUG_EXTRA_VERBOSE
    Serial.printf("\tSubscribing to %s\n", subscribed_topic[idx]);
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
// publish all topics
void MQTT_Publish()
{
  int pubSubResult = 0;
  for(int idx = 0; idx < MAX_PUBLISH; idx++)
  {
    MQTT_Publish(idx);
  }
  MQTT_client.loop();
}
// publish specific topic
void MQTT_Publish(int topicID)
{
  int pubSubResult = 0;
  #ifdef DEBUG_VERBOSE
    Serial.print("publishing ");
    Serial.println(published_topic[topicID]);
  #endif
  pubSubResult = MQTT_client.publish(published_topic[topicID].c_str(),
                                     (const uint8_t *)published_payload[topicID].c_str(),
                                     published_payload[topicID].length(),
                                     published_retained[topicID]);
  #ifdef DEBUG_VERBOSE
    Serial.print((pubSubResult == 0 ? "FAIL TO PUBLISH Topic: " : "PUBLISHED Topic: "));
    Serial.print(published_topic[topicID]);
    Serial.print(" Payload: ");
    Serial.println(published_payload[topicID]);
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
#define PROJECT_ID   "StairLights_V5"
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
// load wifi credentials from LITTLEFS
void LoadCredentials()
{
  CheckProjectOwner();
  // settings never saved from the setup page keep their StairLights_V5.h defaults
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
  LITTLEFS_ReadFile(LittleFS, "/wifimanager.html");
  #ifdef DEBUG_VERBOSE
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
  strcpy(tmpStr, "          <button type=\"button\" onclick=\"location.href='/lights'\">Lights and patterns</button>");
  LITTLEFS_AppendFile(LittleFS, pagePath, tmpStr);

  LITTLEFS_AppendFile(LittleFS, pagePath, "          </p>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "        </form>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "      </div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "    </div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "  </div>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "</body>");
  LITTLEFS_AppendFile(LittleFS, pagePath, "</html>");
}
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
    #ifdef DEBUG_EXTRA_VERBOSE
      Serial.printf("%s %s\n", name.c_str(), name.indexOf("pass") >= 0 ? "(hidden)" : value.c_str());
    #endif
  }
  SaveCredentials();
}
// save credentials to files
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
  #ifdef DEBUG_VERBOSE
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
    Serial.printf("[Settings] saved - read back SSID '%s' host '%s' MQTT %s:%s user '%s'\n",
                  LITTLEFS_ReadFile(LittleFS, ssidPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, clientPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, mqtt_serverPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, mqtt_portPath).c_str(),
                  LITTLEFS_ReadFile(LittleFS, mqtt_userPath).c_str());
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
// ================================ end NTP/RTC time functions ================================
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
// Read File from LITTLEFS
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
// Write to LITTLEFS file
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
// Append to LITTLEFS file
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
// list LITTLEFS files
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
// delete named file from LITTLEFS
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
  oledDisplay.clearDisplay();
  oledDisplay.setTextSize(fontSize);             // Draw 2X-scale text
  oledDisplay.setTextColor(SSD1306_WHITE);
  int y = 0;
  for(int idx = 0; idx < 4; idx++)
  {
    oledDisplay.setCursor(0,y);             // Start at top-left corner
    oledDisplay.print(oledString[idx].c_str());
    y+= 16;
  }
  oledDisplay.display();
}
// ================================ end OLED display functions ================================
// ================================ begin ElegantOTA support functions ========================================
void onOTAStart() {
  // Log when OTA has started
  Serial.println("OTA update started!");
  // stay awake for the upload
  LowPower_Hold();
  // <Add your own code here>
}

void onOTAProgress(size_t current, size_t final) {
  // Log every 1 second
  if (millis() - ota_progress_millis > 1000) {
    ota_progress_millis = millis();
    Serial.printf("OTA Progress Current: %u bytes, Final: %u bytes\n", current, final);
  }
}

void onOTAEnd(bool success) {
  // Log when OTA has finished
  if (success) {
    Serial.println("OTA update finished successfully!");
  } else {
    Serial.println("There was an error during OTA update!");
  }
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
      Serial.printf("[Power] light sleep not available (%s)\n", esp_err_to_name(err));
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
// ================================ end low power functions ================================// ================================ begin device specific functions ========================================
//
// the strip belongs to this task (core 0): it shows the solid colour (pattern 0) or plays the
// selected pattern from the setup file, looping. Others only set requestedPattern /
// patternReload / lightingChange
static void SetShownColors(const uint8_t rgb[NUMPIXELS][3])
{
  portENTER_CRITICAL(&lightStatusMux);
  memcpy(shownColors, rgb, sizeof(shownColors));
  shownColorsChanged = true;
  portEXIT_CRITICAL(&lightStatusMux);
}
static void ShowStep(const StairStep &step)
{
  for(int pixelIdx = 0; pixelIdx < NUMPIXELS; pixelIdx++)
  {
    neoPixelStrip.setLedColorData(pixelIdx, step.rgb[pixelIdx][0], step.rgb[pixelIdx][1], step.rgb[pixelIdx][2]);
  }
  neoPixelStrip.show();
  SetShownColors(step.rgb);
}
void ColorChangeTask( void * parameter)
{
  Serial.printf("ColorChangeTask on core %d\n", xPortGetCoreID());
  neoPixelStrip.begin();
  neoPixelStrip.setBrightness(MAX_BRIGHT);   // each light's brightness is in its colour
  Serial.printf("neoPixelStrip started on core %d\n", xPortGetCoreID());
  int playing = -1;            // what's showing: 0 = solid colour, 1.. = pattern
  size_t stepIdx = 0;
  unsigned long stepStart = 0;
  while(true)
  {
    int want = requestedPattern;
    if(patternReload || (want != playing))
    {
      patternReload = false;
      patternSteps.clear();
      patternSteps.shrink_to_fit();   // give the last pattern's RAM back before loading the next
      String name;
      if(want > 0)
      {
        String err;
        xSemaphoreTake(fileMutex, portMAX_DELAY);
        bool ok = ScanPatternFile(PATTERN_FILE, nullptr, want, &patternSteps, err) && (patternSteps.size() > 0);
        if(ok && (want <= (int)patternNames.size()))
        {
          name = patternNames[want - 1];
        }
        xSemaphoreGive(fileMutex);
        if(!ok)
        {
          Serial.printf("[Patterns] can't play %d: %s - solid colour instead\n", want, err.c_str());
          patternSteps.clear();
        }
      }
      playing = want;
      stepIdx = 0;
      stepStart = millis();
      if(patternSteps.size() > 0)
      {
        ShowStep(patternSteps[0]);
        SetLightStatus("P" + String(playing) + " " + name);
      }
      else
      {
        lightingChange = true;   // solid colour (pattern 0, or the pattern couldn't be read)
      }
    }
    // a static pattern (every time 0) holds its first step until MQTT or /lights picks another
    if((patternSteps.size() > 0) && (patternSteps[stepIdx].ms > 0))
    {
      unsigned long now = millis();
      if(now - stepStart >= patternSteps[stepIdx].ms)
      {
        stepStart += patternSteps[stepIdx].ms;
        if(now - stepStart > 1000)
        {
          stepStart = now;   // fell well behind (e.g. a long flash write) - don't race to catch up
        }
        stepIdx = (stepIdx + 1) % patternSteps.size();
        ShowStep(patternSteps[stepIdx]);
      }
    }
    else if(lightingChange)
    {
      SetColors(redVal, greenVal, blueVal, brightVal);
    }
    vTaskDelay(1);
  }
}
// the solid colour (pattern 0) - brightness scales the colour, as in a pattern step
void SetColors(uint8_t r, uint8_t g, uint8_t b, uint8_t bright)
{
  #ifdef DEBUG_VERBOSE
    Serial.printf("SetColor(%d, %d, %d, %d) on core %d\n", r, g, b, bright, xPortGetCoreID());
  #endif
  lightingChange = false;
  uint8_t sr = (r * bright + 127) / 255, sg = (g * bright + 127) / 255, sb = (b * bright + 127) / 255;
  uint8_t shown[NUMPIXELS][3];
  for(int pixelIdx = 0; pixelIdx < NUMPIXELS; pixelIdx++)
  {
    neoPixelStrip.setLedColorData(pixelIdx, sr, sg, sb);  // Freenove library
    shown[pixelIdx][0] = sr;
    shown[pixelIdx][1] = sg;
    shown[pixelIdx][2] = sb;
  }
  neoPixelStrip.show();
  SetShownColors(shown);
  char buf[48];
  snprintf(buf, sizeof(buf), "R%d G%d B%d Br%d", r, g, b, bright);
  SetLightStatus(buf);
}
// OLED line 3 / the /lights page - any task; loop() redraws the OLED
void SetLightStatus(const String &text)
{
  portENTER_CRITICAL(&lightStatusMux);
  strlcpy(lightStatus, text.c_str(), sizeof(lightStatus));
  lightStatusChanged = true;
  portEXIT_CRITICAL(&lightStatusMux);
}
String LightsStateString()
{
  char copy[sizeof(lightStatus)];
  portENTER_CRITICAL(&lightStatusMux);
  strlcpy(copy, lightStatus, sizeof(copy));
  portEXIT_CRITICAL(&lightStatusMux);
  return String(copy);
}
// RRGGBB for each light, light 1 first, in one string - for the /lights page
String LightColorsString()
{
  uint8_t copy[NUMPIXELS][3];
  portENTER_CRITICAL(&lightStatusMux);
  memcpy(copy, shownColors, sizeof(copy));
  portEXIT_CRITICAL(&lightStatusMux);
  char hex[NUMPIXELS * 6 + 1];
  for(int pixelIdx = 0; pixelIdx < NUMPIXELS; pixelIdx++)
  {
    snprintf(hex + pixelIdx * 6, 7, "%02X%02X%02X", copy[pixelIdx][0], copy[pixelIdx][1], copy[pixelIdx][2]);
  }
  return String(hex);
}
// show number (0 = solid colour, 1.. = pattern) and keep the choice in flash
void SelectPattern(int number)
{
  requestedPattern = number;
  patternReload = true;   // same number again = start the pattern over
  saveSelection = true;
}
int PatternCount()
{
  xSemaphoreTake(fileMutex, portMAX_DELAY);
  int count = patternNames.size();
  xSemaphoreGive(fileMutex);
  return count;
}
// "0" .. "N" or a pattern's name (any case) -> its number, -1 = no such pattern
int FindPattern(const String &text)
{
  String wanted = text;
  wanted.trim();
  if(wanted.length() == 0)
  {
    return -1;
  }
  bool digits = true;
  for(size_t idx = 0; idx < wanted.length(); idx++)
  {
    digits = digits && isdigit((unsigned char)wanted[idx]);
  }
  int found = -1;
  xSemaphoreTake(fileMutex, portMAX_DELAY);
  if(digits && (wanted.length() <= 3))
  {
    int number = wanted.toInt();
    found = (number <= (int)patternNames.size()) ? number : -1;
  }
  else
  {
    for(size_t idx = 0; idx < patternNames.size(); idx++)
    {
      if(patternNames[idx].equalsIgnoreCase(wanted))
      {
        found = idx + 1;
        break;
      }
    }
  }
  xSemaphoreGive(fileMutex);
  return found;
}
// ---- setup file reader. Same rules as StairLightsSetup's PatternFile.Parse()
// a colour: "-" = off, RRGGBB = full brightness, RRGGBBLL = with brightness LL - scaled into rgb
static bool ParseColour(const char *token, uint8_t rgb[3])
{
  if(strcmp(token, "-") == 0)
  {
    rgb[0] = rgb[1] = rgb[2] = 0;
    return true;
  }
  size_t len = strlen(token);
  if((len != 6) && (len != 8))
  {
    return false;
  }
  uint8_t value[4] = { 0, 0, 0, 255 };
  for(size_t idx = 0; idx < len; idx++)
  {
    char ch = token[idx];
    int nibble = isdigit((unsigned char)ch) ? ch - '0' : ((ch >= 'a') && (ch <= 'f')) ? ch - 'a' + 10 :
                 ((ch >= 'A') && (ch <= 'F')) ? ch - 'A' + 10 : -1;
    if(nibble < 0)
    {
      return false;
    }
    if((idx % 2) == 0)
    {
      value[idx / 2] = nibble << 4;
    }
    else
    {
      value[idx / 2] |= nibble;
    }
  }
  for(int c = 0; c < 3; c++)
  {
    rgb[c] = (value[c] * value[3] + 127) / 255;
  }
  return true;
}
// one line: kind 0 = nothing on it, 1 = "[pattern] name", 2 = a step. false + err if it's bad
static bool ParsePatternLine(String line, int &kind, String &name, StairStep &step, String &err)
{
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
  line.trim();
  kind = 0;
  if(line.length() == 0)
  {
    return true;
  }
  if(line.startsWith("["))
  {
    if((line.length() < 9) || !line.substring(0, 9).equalsIgnoreCase("[pattern]"))
    {
      err = "unknown section \"" + line + "\" - a pattern starts with [pattern] name";
      return false;
    }
    name = line.substring(9);
    name.trim();
    if(name.length() > MAX_PATTERN_NAME)
    {
      name = name.substring(0, MAX_PATTERN_NAME);
    }
    kind = 1;
    return true;
  }
  char buf[MAX_PATTERN_LINE + 1];
  strlcpy(buf, line.c_str(), sizeof(buf));
  for(char *p = buf; *p; p++)
  {
    if((*p == '\t') || (*p == ','))
    {
      *p = ' ';
    }
  }
  char *save = nullptr;
  int count = 0;
  for(char *token = strtok_r(buf, " ", &save); token; token = strtok_r(nullptr, " ", &save))
  {
    if(count < NUMPIXELS)
    {
      if(!ParseColour(token, step.rgb[count]))
      {
        err = "light " + String(count + 1) + ": \"" + String(token) + "\" isn't a colour (RRGGBBLL, RRGGBB or -)";
        return false;
      }
    }
    else if(count == NUMPIXELS)
    {
      bool digits = (strlen(token) <= 7);
      for(char *p = token; *p && digits; p++)
      {
        digits = isdigit((unsigned char)*p);
      }
      unsigned long ms = digits ? strtoul(token, nullptr, 10) : MAX_STEP_MS + 1;
      if(ms > MAX_STEP_MS)
      {
        err = "time must be 0 (static) or 1 to " + String(MAX_STEP_MS) + " ms (\"" + String(token) + "\")";
        return false;
      }
      step.ms = ms;
    }
    count++;
  }
  if(count != NUMPIXELS + 1)
  {
    err = "expected " + String(NUMPIXELS) + " colours then a time in ms, got " + String(count) + " values";
    return false;
  }
  kind = 2;
  return true;
}
// read the setup file at path, checking every line. names (if given) gets every pattern's name;
// steps (if given) gets the steps of pattern number want (1 = first). false + err on any problem.
// Caller holds fileMutex for PATTERN_FILE
bool ScanPatternFile(const char *path, std::vector<String> *names, int want, std::vector<StairStep> *steps, String &err)
{
  File file = LittleFS.open(path, "r");
  if(!file)
  {
    err = "can't open " + String(path);
    return false;
  }
  if(names)
  {
    names->clear();
  }
  if(steps)
  {
    steps->clear();
  }
  int lineNo = 0, patternCount = 0, stepCount = 0, zeroCount = 0;
  StairStep step;
  String name;
  bool ok = true;
  while(ok && file.available())
  {
    String line = file.readStringUntil('\n');
    lineNo++;
    int kind;
    if(line.length() > MAX_PATTERN_LINE)
    {
      err = "longer than " + String(MAX_PATTERN_LINE) + " characters";
      ok = false;
    }
    else if(!ParsePatternLine(line, kind, name, step, err))
    {
      ok = false;
    }
    else if(kind == 1)
    {
      if((patternCount > 0) && (stepCount == 0))
      {
        err = "pattern " + String(patternCount) + " has no steps";
        ok = false;
      }
      else if((zeroCount > 0) && (zeroCount != stepCount))
      {
        err = "pattern " + String(patternCount) + ": time 0 (static) has to be on every step or none";
        ok = false;
      }
      else if(patternCount >= MAX_PATTERNS)
      {
        err = "more than " + String(MAX_PATTERNS) + " patterns";
        ok = false;
      }
      else
      {
        patternCount++;
        stepCount = 0;
        zeroCount = 0;
        if(names)
        {
          names->push_back(name.length() ? name : "Pattern " + String(patternCount));
        }
      }
    }
    else if(kind == 2)
    {
      if(patternCount == 0)
      {
        err = "a step before the first [pattern] line";
        ok = false;
      }
      else if(++stepCount > MAX_PATTERN_STEPS)
      {
        err = "pattern " + String(patternCount) + " has more than " + String(MAX_PATTERN_STEPS) + " steps";
        ok = false;
      }
      else
      {
        if(step.ms == 0)
        {
          zeroCount++;
        }
        if(steps && (patternCount == want))
        {
          steps->push_back(step);
        }
      }
    }
  }
  file.close();
  if(!ok)
  {
    err = "line " + String(lineNo) + ": " + err;
    return false;
  }
  if(patternCount == 0)
  {
    err = "no [pattern] sections in the file";
    return false;
  }
  if(stepCount == 0)
  {
    err = "pattern " + String(patternCount) + " has no steps";
    return false;
  }
  if((zeroCount > 0) && (zeroCount != stepCount))
  {
    err = "pattern " + String(patternCount) + ": time 0 (static) has to be on every step or none";
    return false;
  }
  return true;
}
// ---- /lights page: what's showing, a button per pattern, upload/download the setup file
const char LIGHTS_PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>{{NAME}} lights</title>
<style>
body{font-family:sans-serif;max-width:32em;margin:1em auto;padding:0 1em}
button,input{font-size:1.1em}
.list button{display:block;width:100%;text-align:left;margin:.3em 0;padding:.5em;border:2px solid #888;border-radius:.4em;background:#eee}
.list button.on{background:#fd4;border-color:#a80;font-weight:bold}
.note{color:#555;font-size:.9em}
#lights{display:grid;grid-auto-flow:column;grid-template-rows:repeat({{ROWS}},auto);justify-content:start;gap:.3em 1em}
#lights.old{opacity:.35}
.light{display:flex;gap:.4em;align-items:center}
.light span{width:3em;height:1.7em;border:1px solid #888;border-radius:.3em;background:#000}
.light input{font-size:1em;text-align:right;border:1px solid #bbb;border-radius:.3em;background:#f4f4f4;padding:.2em .3em;box-sizing:border-box}
.light .n{width:2.3em}.light .b{width:3.8em}
</style></head><body>
<h2>{{NAME}} {{VERSION}}</h2>
<p>Showing: <b id="state">{{STATE}}</b></p>
<div id="lights"></div>
<p class="note">Each light's colour, number and brightness, live from the controller. Light 1 is
the first on the strip. Brightness is the light's output: its brightest colour, 0-100 %.</p>
<h3>Patterns</h3>
<div class="list" id="list">{{LIST}}</div>
<p class="note">openHAB picks the same list over MQTT: send the number (or the name) to
<code>Stair_Lights/Pattern</code>. 0 = the solid colour from the colour and brightness topics.
The list goes to openHAB on <code>Stair_Lights/PatternList</code> (retained), e.g.
<code>0=Solid colour,1=Chase up</code>.</p>
<h3>Setup file</h3>
<p>{{INFO}}</p>
<form id="upform"><input type="file" id="patfile" accept=".txt,text/plain" required>
<p><button type="submit">Upload setup file</button></p></form>
<p id="upmsg"></p>
<p class="note">Make the file with StairLightsSetup (File &gt; Export setup file). A file with an
error is turned down and the current one stays.</p>
<p><a href="/patterns.txt">Download current setup file</a> &middot; <a href="/">Settings</a> &middot; <a href="/update">Firmware update</a></p>
<script>
function $(id){return document.getElementById(id);}
var current={{CURRENT}};
function mark(){document.querySelectorAll('#list button').forEach(function(b){b.classList.toggle('on',+b.dataset.n==current);});}
mark();
document.querySelectorAll('#list button').forEach(function(b){
 b.addEventListener('click',function(){
  fetch('/select',{method:'POST',body:new URLSearchParams({n:b.dataset.n})}).then(function(r){return r.text();})
   .then(function(t){current=+b.dataset.n;mark();$('state').textContent=t;});
 });
});
// one RRGGBB per light. LED output is linear, a screen isn't: without the 1/2.2 dim lights look black
function show(hex){
 var box=$('lights');
 for(var i=0;i*6<hex.length;i++){
  var c=[0,2,4].map(function(k){return parseInt(hex.substr(i*6+k,2),16);}),m=Math.max(c[0],c[1],c[2]);
  var r=box.children[i];
  if(!r){
   r=document.createElement('div');r.className='light';
   r.innerHTML='<span></span><input class="n" readonly><input class="b" readonly>';
   r.children[1].value=i+1;
   r.children[1].setAttribute('aria-label','Light number');
   r.children[2].setAttribute('aria-label','Light '+(i+1)+' brightness');
   box.appendChild(r);
  }
  r.children[0].style.background='rgb('+c.map(function(v){return Math.round(255*Math.pow(v/255,1/2.2));}).join(',')+')';
  var p=m*100/255;
  r.children[2].value=(m&&p<1?'<1':Math.round(p))+' %';
 }
}
show('{{COLORS}}');
var live=new EventSource('/lightevents');
live.onmessage=function(e){$('lights').classList.remove('old');show(e.data);};
live.onerror=function(){$('lights').classList.add('old');if(live.readyState==2)setTimeout(function(){location.reload();},5000);};
function poll(){
 fetch('/lightstatus').then(function(r){return r.json();})
  .then(function(s){$('state').textContent=s.state;current=s.current;mark();})
  .catch(function(){$('state').textContent='not responding';})
  .then(function(){setTimeout(poll,2000);});
}
setTimeout(poll,2000);
$('upform').addEventListener('submit',function(e){
 e.preventDefault();
 var f=$('patfile').files[0];if(!f)return;
 var d=new FormData();d.append('file',f,f.name);
 $('upmsg').textContent='Uploading...';
 fetch('/patterns',{method:'POST',body:d}).then(function(r){return r.text().then(function(t){return [r.ok,t];});})
  .then(function(a){$('upmsg').textContent=(a[0]?'':'Not used: ')+a[1];if(a[0])setTimeout(function(){location.reload();},1500);})
  .catch(function(){$('upmsg').textContent='Upload failed';});
});
</script></body></html>)rawliteral";
String HtmlEscape(const String &text)
{
  String out;
  for(size_t idx = 0; idx < text.length(); idx++)
  {
    char ch = text[idx];
    if(ch == '&') out += "&amp;";
    else if(ch == '<') out += "&lt;";
    else if(ch == '>') out += "&gt;";
    else if(ch == '"') out += "&quot;";
    else out += ch;
  }
  return out;
}
// live colours for the /lights page: one message per change, see loop()
AsyncEventSource lightEvents("/lightevents");
void LightsWebSetup()
{
  lightEvents.onConnect([](AsyncEventSourceClient *client)
  {
    client->send(LightColorsString().c_str(), NULL, 0, 2000);   // 2000 = reconnect after 2 s
  });
  server.addHandler(&lightEvents);
  server.on("/lights", HTTP_GET, [](AsyncWebServerRequest *request)
  {
    xSemaphoreTake(fileMutex, portMAX_DELAY);
    std::vector<String> names = patternNames;
    xSemaphoreGive(fileMutex);
    String list = "<button type=\"button\" data-n=\"0\">0. Solid colour (from openHAB)</button>";
    for(size_t idx = 0; idx < names.size(); idx++)
    {
      list += "<button type=\"button\" data-n=\"" + String(idx + 1) + "\">" + String(idx + 1) + ". " + HtmlEscape(names[idx]) + "</button>";
    }
    String info = names.size() ? String(names.size()) + " pattern" + (names.size() == 1 ? "" : "s") + " in the setup file."
                               : String("No setup file uploaded yet - only the solid colour.");
    String page = FPSTR(LIGHTS_PAGE);
    page.replace("{{NAME}}", HtmlEscape(WIFI_HOSTNAME));
    page.replace("{{VERSION}}", FW_VERSION);
    page.replace("{{STATE}}", HtmlEscape(LightsStateString()));
    page.replace("{{LIST}}", list);
    page.replace("{{ROWS}}", String((NUMPIXELS + 1) / 2));   // two columns
    page.replace("{{COLORS}}", LightColorsString());
    page.replace("{{INFO}}", info);
    page.replace("{{CURRENT}}", String((int)requestedPattern));
    request->send(200, "text/html", page);
  });
  server.on("/lightstatus", HTTP_GET, [](AsyncWebServerRequest *request)
  {
    String state = LightsStateString();
    state.replace("\\", "\\\\");
    state.replace("\"", "\\\"");
    request->send(200, "application/json", "{\"state\":\"" + state + "\",\"current\":" + String((int)requestedPattern) + "}");
  });
  server.on("/select", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    int number = request->hasParam("n", true) ? FindPattern(request->getParam("n", true)->value()) : -1;
    if(number < 0)
    {
      request->send(400, "text/plain", "no such pattern");
      return;
    }
    patternVal = number;
    SelectPattern(number);
    request->send(200, "text/plain", (number == 0) ? String("solid colour") : "pattern " + String(number));
  });
  // setup file upload: streamed into PATTERN_UPLOAD_FILE (PatternUploadChunk), checked, then it
  // replaces PATTERN_FILE. A bad file changes nothing
  server.on("/patterns", HTTP_POST, [](AsyncWebServerRequest *request)
  {
    if(patternUploadFile)
    {
      patternUploadFile.close();
    }
    if(patternUploadTooBig)
    {
      LittleFS.remove(PATTERN_UPLOAD_FILE);
      request->send(400, "text/plain", "file is bigger than " + String(MAX_PATTERN_FILE_BYTES) + " bytes");
      return;
    }
    std::vector<String> names;
    String err;
    if(!LittleFS.exists(PATTERN_UPLOAD_FILE) || !ScanPatternFile(PATTERN_UPLOAD_FILE, &names, 0, nullptr, err))
    {
      LittleFS.remove(PATTERN_UPLOAD_FILE);
      request->send(400, "text/plain", err.length() ? err : String("no file received"));
      return;
    }
    xSemaphoreTake(fileMutex, portMAX_DELAY);
    LittleFS.remove(PATTERN_FILE);
    bool saved = LittleFS.rename(PATTERN_UPLOAD_FILE, PATTERN_FILE);
    if(saved)
    {
      patternNames = names;
    }
    xSemaphoreGive(fileMutex);
    if(!saved)
    {
      request->send(500, "text/plain", "couldn't save the file to flash");
      return;
    }
    // a pattern number past the new list's end falls back to the solid colour
    if(requestedPattern > (int)names.size())
    {
      SelectPattern(0);
    }
    patternReload = true;
    publishNames = true;
    #ifdef DEBUG_VERBOSE
      Serial.printf("[Patterns] uploaded, %u patterns\n", (unsigned)names.size());
    #endif
    request->send(200, "text/plain", "Saved - " + String(names.size()) + " pattern" + (names.size() == 1 ? "" : "s") + ".");
  }, PatternUploadChunk);
  server.on("/patterns.txt", HTTP_GET, [](AsyncWebServerRequest *request)
  {
    if(!LittleFS.exists(PATTERN_FILE))
    {
      request->send(404, "text/plain", "no setup file uploaded yet");
      return;
    }
    request->send(LittleFS, PATTERN_FILE, "text/plain", true);   // true = download
  });
}
// write an uploaded setup file straight to flash - called for each chunk, index = its offset
void PatternUploadChunk(AsyncWebServerRequest *request, const String &filename, size_t index, uint8_t *data, size_t len, bool final)
{
  if(index == 0)
  {
    patternUploadTooBig = false;
    if(patternUploadFile)
    {
      patternUploadFile.close();
    }
    patternUploadFile = LittleFS.open(PATTERN_UPLOAD_FILE, "w");
  }
  if(patternUploadTooBig || (index + len > MAX_PATTERN_FILE_BYTES))
  {
    patternUploadTooBig = true;
    return;
  }
  if(patternUploadFile)
  {
    patternUploadFile.write(data, len);
  }
  if(final && patternUploadFile)
  {
    patternUploadFile.close();
  }
}
