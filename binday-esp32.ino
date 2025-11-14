

// This code is designed for ESP32-S3 and requires the following libraries:
// 1. FastLED (for the addressable LED)
// 2. ArduinoJson (version 6 recommended, for JSON parsing)
// 3. Built-in: WiFi, HTTPClient, WiFiClientSecure
// NOTE: Ensure your Arduino IDE Board Manager is set to ESP32 boards.

#include <WiFi.h>  
#include <HTTPClient.h> // Using the standard HTTPClient on ESP32
#include <WiFiClientSecure.h> // For HTTPS/SSL connection
#include <ArduinoJson.h>
#include <FastLED.h>
#include <time.h>

// --- CONFIGURATION ---

// WiFi Credentials (UPDATE THESE!)
const char* WIFI_SSID = "SSID";
const char* WIFI_PASSWORD = "PASSWORD";

// API Configuration (NORTH AYRSHIRE COUNCIL API - HTTPS/HTTP2)
const char* API_ENDPOINT = "https://www.maps.north-ayrshire.gov.uk/arcgis/rest/services/AGOL/YourLocationLive/MapServer/8/query?f=json&outFields=*&returnDistinctValues=true&returnGeometry=false&spatialRel=esriSpatialRelIntersects&where=UPRN%20%3D%20%27126007595%27";

// LED Configuration
#define LED_PIN 12             // GPIO pin for the addressable LED data line
#define NUM_LEDS 1             // Only one LED is used
CRGB leds[NUM_LEDS];
const int LED_BRIGHTNESS = 100; // Max brightness is 255

// Time and Scheduling Configuration
// NTP Servers
const char* NTP_SERVER = "pool.ntp.org";
const long GMT_OFFSET_SEC = 0; // Adjust for your timezone (e.g., GMT is 0, BST is 3600)
const int DAYLIGHT_OFFSET_SEC = 3600; // Set to 3600 if your location observes DST (1 hour)
const long CHECK_INTERVAL_MS = 6 * 60 * 60 * 1000; // Check API every 6 hours (in milliseconds)

// Time thresholds for LED activation
const int LIGHT_ON_HOUR_PM = 19; 
const int LIGHT_OFF_HOUR_AM = 7;  

// --- GLOBAL VARIABLES ---
time_t nextBinCollectionTime = 0;
String currentBinType = "";
unsigned long lastCheckTime = 0;

// --- UTILITY FUNCTIONS ---

// Sets the LED color based on the bin type, using the user-specified scheme:
// Purple = Recycling, Brown = Garden, Black = General, Blue = Paper
void setBinColor(const String& binType) {
  CRGB color = CRGB::Black; // Default to off
  String type = binType;
  type.toUpperCase(); // Convert to uppercase for robust, case-insensitive matching

  // Purple = Recycling
  if (type.indexOf("PURPLE") >= 0 || type.indexOf("RECYCLING") >= 0) {
    color = CRGB::Purple;
  // Blue = Paper
  } else if (type.indexOf("BLUE") >= 0 || type.indexOf("PAPER") >= 0) {
    color = CRGB::Blue;
  // Brown = Garden (Using Orange as a visual proxy for an earthy brown)
  } else if (type.indexOf("BROWN") >= 0 || type.indexOf("GARDEN") >= 0) {
    color = CRGB::Orange;
  // Black = General (Mapped from GREY_DATE, Using White for high visibility)
  } else if (type.indexOf("BLACK") >= 0 || type.indexOf("GENERAL") >= 0 || type.indexOf("GREY") >= 0) {
    color = CRGB::White; 
  } else if (type.indexOf("OFF") >= 0) {
    color = CRGB::Black; 
  } else {
    // Unknown bin type, set to Red as an alert
    Serial.printf("Unknown bin type received: %s. Setting color to Red.\n", binType.c_str());
    color = CRGB::Red;
  }

  leds[0] = color;
  FastLED.show();
}

// Helper structure to manage bin data
struct BinData {
    long long timestampMs; // Date in milliseconds from API
    const char* typeName;   // Bin type name (e.g., "PURPLE", "BROWN")
};

// --- CORE LOGIC FUNCTIONS ---

void initWiFi() {
  Serial.print("Connecting to WiFi: ");
  Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    setBinColor("Red"); // Flash red while connecting
  }
  Serial.println("\nWiFi connected.");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  setBinColor("Off"); // Turn off LED once connected
}

void initTime() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  
  struct tm timeinfo;
  Serial.print("Waiting for NTP time sync...");
  int attempts = 0;
  // Wait up to 10 seconds for time sync
  while (!getLocalTime(&timeinfo) && attempts < 10) { 
    delay(1000);
    Serial.print(".");
    attempts++;
  }

  if (attempts < 10) {
    Serial.println("\nTime synchronized.");
  } else {
    Serial.println("\nFailed to obtain time from NTP server. Continuing with unsynced time.");
    setBinColor("Red");
    delay(2000);
    setBinColor("Off");
    return;
  }
}

void fetchBinSchedule() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected. Skipping API call.");
    return;
  }

  WiFiClientSecure *client = new WiFiClientSecure;
  
  // Explicitly check for HTTPS and disable certificate validation (common workaround for ESPs)
  if (API_ENDPOINT[4] == 's') { 
    client->setInsecure(); 
  }

  HTTPClient http;
  
  Serial.print("Fetching schedule from: ");
  Serial.println(API_ENDPOINT);

  if (http.begin(*client, API_ENDPOINT)) { 
    http.addHeader("Connection", "close"); 

    int httpCode = http.GET();

    if (httpCode == HTTP_CODE_OK) {
      String payload = http.getString();
      Serial.println("Received payload. Parsing...");

      // Parse JSON
      StaticJsonDocument<2048> doc; 
      DeserializationError error = deserializeJson(doc, payload);

      if (error) {
        Serial.print("deserializeJson() failed: ");
        Serial.println(error.c_str());
        setBinColor("Red"); 
      } else {
        JsonObject attributes = doc["features"][0]["attributes"];

        if (!attributes.isNull()) {
          // --- 1. Extract all four collection dates ---
          BinData bins[] = {
            { attributes["PURPLE_DATE"].as<long long>(), "PURPLE" }, // Recycling
            { attributes["BROWN_DATE"].as<long long>(), "BROWN" },   // Garden
            { attributes["GREY_DATE"].as<long long>(), "BLACK" },    // General (Grey is Black/General)
            { attributes["BLUE_DATE"].as<long long>(), "BLUE" }      // Paper
          };
          
          // Get current time in seconds for comparison
          struct tm now_tm;
          getLocalTime(&now_tm);
          time_t nowTimeT = mktime(&now_tm);

          // --- 2. Find the next soonest collection day ---
          time_t soonestCollectionTime = 0; // Initialize to 0 (Unix Epoch)
          String soonestBinType = "";

          for (int i = 0; i < 4; i++) {
            long long dateMs = bins[i].timestampMs;

            // Check if the timestamp is valid (not 0)
            if (dateMs > 0) {
                // Convert milliseconds to seconds (collection date is at midnight 00:00)
                time_t dateSec = dateMs / 1000;

                // Check if this date is in the future relative to the current time (nowTimeT)
                if (dateSec >= nowTimeT) {
                    // Check if it's sooner than the current soonest time
                    if (soonestCollectionTime == 0 || dateSec < soonestCollectionTime) {
                        soonestCollectionTime = dateSec;
                        soonestBinType = bins[i].typeName;
                    }
                }
            }
          } // end for loop

          // --- 3. Update global variables ---
          if (soonestCollectionTime > 0) {
            nextBinCollectionTime = soonestCollectionTime;
            currentBinType = soonestBinType;
            
            struct tm tm_bin;
            localtime_r(&nextBinCollectionTime, &tm_bin);
            char binDateBuffer[20];
            strftime(binDateBuffer, sizeof(binDateBuffer), "%Y-%m-%d", &tm_bin);

            Serial.printf("Next Collection Found: %s (Type: %s)\n", binDateBuffer, currentBinType.c_str());
            lastCheckTime = millis();
          } else {
            Serial.println("No future collection dates found in the JSON data.");
            // Keep previous data if any, or leave at 0
          }
        } else {
           Serial.println("JSON is missing the 'features' array or 'attributes' object. Check UPRN.");
        }
      }
    } else {
      Serial.printf("[HTTP] GET failed, code: %d, error: %s\n", httpCode, http.errorToString(httpCode).c_str());
      setBinColor("Red"); 
    }
    
    http.end(); 
  } else {
    Serial.println("HTTP begin failed.");
  }
  
  delete client;
}

void checkBinTime() {
  if (nextBinCollectionTime == 0) {
    Serial.println("No bin collection schedule loaded. Cannot check time.");
    setBinColor("Red"); // Red blink for no schedule
    delay(500);
    setBinColor("Black");
    return;
  }

  // 1. Get current time
  struct tm now_tm;
  if (!getLocalTime(&now_tm)) {
    Serial.println("Failed to get local time for check.");
    return;
  }

  time_t nowTimeT = mktime(&now_tm);

  // 2. Define the start and end of the alert window
  // NOTE: nextBinCollectionTime is the Unix timestamp for midnight (00:00) of bin day.
  
  // To get 7 AM on bin day, we add 7 hours (7 * 3600 seconds)
  time_t alertEndTime = nextBinCollectionTime + (7 * 3600); 

  // To get 7 PM (19:00) the day before, we subtract 5 hours (24 - 19 = 5 hours)
  time_t alertStartTime = nextBinCollectionTime - (5 * 3600); 

  
  // 3. Check if the current time is within the alert window
  if (nowTimeT >= alertStartTime && nowTimeT < alertEndTime) {
    Serial.println(">>> Bin is OUT! Setting LED to required color.");
    setBinColor(currentBinType);
  } else {
    // Time is outside the window, turn the LED off.
    Serial.println("Alert window closed. LED is OFF.");
    setBinColor("Off");
  }
  
  // Optional detailed logging
  char buffer_now[64], buffer_start[64], buffer_end[64];
  strftime(buffer_now, sizeof(buffer_now), "%Y-%m-%d %H:%M:%S", &now_tm);
  
  struct tm tm_start, tm_end;
  localtime_r(&alertStartTime, &tm_start);
  localtime_r(&alertEndTime, &tm_end);

  strftime(buffer_start, sizeof(buffer_start), "%Y-%m-%d %H:%M:%S", &tm_start);
  strftime(buffer_end, sizeof(buffer_end), "%Y-%m-%d %H:%M:%S", &tm_end);

  Serial.printf("Current Time: %s\n", buffer_now);
  Serial.printf("Alert Start:  %s (7PM the day before)\n", buffer_start);
  Serial.printf("Alert End:    %s (7AM on bin day)\n", buffer_end);
}


// --- ARDUINO SETUP AND LOOP ---

void setup() {
  Serial.begin(115200);
  delay(100);

  // Setup FastLED
  FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(LED_BRIGHTNESS);
  setBinColor("Off"); // Start with LED off

  initWiFi();
  initTime();
  
  // Perform initial API fetch on startup
  fetchBinSchedule(); 
}

void loop() {
  // 1. Check if it's time to fetch a new schedule
  if (millis() - lastCheckTime > CHECK_INTERVAL_MS || lastCheckTime == 0) {
    fetchBinSchedule();
  }

  // 2. Check current time against bin schedule
  checkBinTime();

  // 3. Wait for 5 minutes before checking time again
  delay(5 * 60 * 1000); 
}
