# 🗑️ ESP32-S3 Smart Bin Reminder

This project uses an **ESP32-S3 microcontroller** and a single **addressable LED** (WS2812B/NeoPixel) to alert residents when the next refuse bin collection is due. It fetches the latest collection schedule from a public API, determines the soonest collection day, and activates the LED during the evening before and the morning of the collection day.

## ✨ Features

* **API Integration:** Fetches collection dates from the North Ayrshire Council ArcGIS service via secure HTTPS/HTTP2.

* **Intelligent Scheduling:** Parses the four specific bin dates (`PURPLE_DATE`, `BROWN_DATE`, `GREY_DATE`, `BLUE_DATE`) from the JSON response and calculates the single next upcoming collection date.

* **Time-Based Alert:** The LED turns on at **7:00 PM (19:00)** the day *before* collection and turns off at **7:00 AM (07:00)** on the day of collection.

* **Colour Coding:** The LED colour corresponds to the specific bin type being collected.

* **ESP32 Optimisation:** Uses `WiFiClientSecure` for reliable HTTPS connection handling.

## 🎨 Colour Scheme

The LED colour indicates which bin type must be put out:

| **Bin Type** | **LED Colour** | **Description** | 
| :--- | :--- | :--- | 
| **Purple** | `CRGB::Purple` | Recycling / Purple Bin | 
| **Blue** | `CRGB::Blue` | Paper / Blue Bin | 
| **Brown** | `CRGB::Orange` | Garden / Brown Bin (using Orange for visibility) | 
| **Grey/Black** | `CRGB::White` | General Waste / Grey Bin (using White for visibility) | 
| **Error/Status** | `CRGB::Red` | Connection Error or Initialisation Failure | 

## 🛠️ Prerequisites and Setup

### Hardware

* **Microcontroller:** ESP32-S3 Development Board

* **LED:** Single Addressable LED (e.g., WS2812B / NeoPixel)

* **Wiring:** Connect the LED Data Pin to **GPIO 12** (as defined by `LED_PIN`).

### Software and Libraries

This project requires the following libraries, which must be installed via the **Arduino Library Manager**:

1. **FastLED:** (For controlling the LED)

2. **ArduinoJson:** (Version 6, for parsing the API response)

3. **Built-in Libraries:** `WiFi`, `HTTPClient`, `WiFiClientSecure` (included with the ESP32 core)

### Configuration

Before uploading the code, you **MUST** update the following values in the `bin_reminder.ino` file under the `// --- CONFIGURATION ---` section:

1. **Wi-Fi Credentials:**

   ```
   const char* WIFI_SSID = "YOUR_WI-FI_NETWORK_NAME";
   const char* WIFI_PASSWORD = "YOUR_WI-FI_PASSWORD";
   
   ```

2. **Timezone Offsets:** Adjust the GMT and Daylight Saving offsets for your location. The current settings assume GMT (0) with 1 hour DST (3600), corresponding to **BST (British Summer Time)** during the summer:

   ```
   const long GMT_OFFSET_SEC = 0; 
   const int DAYLIGHT_OFFSET_SEC = 3600; 
   
   ```

   *(Note: If your location does not observe Daylight Saving Time, set `DAYLIGHT_OFFSET_SEC` to `0`.)*

## 💡 How It Works

1. **Initialisation:** Connects to Wi-Fi and synchronises the time using NTP.

2. **`fetchBinSchedule()`:**

   * Uses `WiFiClientSecure` for the HTTPS connection.

   * **NOTE ON HTTP/2:** The code uses `client->setInsecure()` to bypass certificate validation, which is often necessary to connect to complex modern servers (like those using HTTP/2) on microcontrollers.

   * Parses the JSON response, specifically extracting `PURPLE_DATE`, `BROWN_DATE`, `GREY_DATE`, and `BLUE_DATE`.

   * Calculates which of these dates is the **next soonest** date relative to the current time.

3. **`checkBinTime()`:**

   * Checks the current time against the `nextBinCollectionTime`.

   * If the current time falls between **7:00 PM the day before** and **7:00 AM on the collection day**, it calls `setBinColor()` with the `currentBinType`.

4. **Loop:** The code checks the time every **5 minutes** and fetches the updated schedule from the API every **6 hours** (`CHECK_INTERVAL_MS`).

## 🐞 Serial Debugging

This application outputs detailed status messages to the Serial Monitor, which is essential for troubleshooting Wi-Fi connectivity, API fetching, time synchronisation, and bin calculation logic.

To view these messages, ensure the following steps are completed:

1. **Board Setting:** In your Arduino IDE, set the **'USB CDC On Boot'** option to **'Enabled'** when configuring your ESP32-S3 board. This ensures the USB port is active for serial communication from the moment the board boots.
2. **Serial Monitor:** Open the Serial Monitor and set the baud rate to:

```
115200 Baud
```

This baud rate is configured in the `setup()` function of the `bin_reminder.ino` file via `Serial.begin(115200);`.