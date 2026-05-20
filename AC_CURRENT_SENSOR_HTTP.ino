/**
 * AC Monitor Edge Node - ESP32-S3 Direct HTTP
 * =============================================
 * Industrial machine monitoring via CT sensor
 *
 * Hardware:
 * - ESP32-S3 WROOM-1
 * - ADS1115 16-bit ADC (I2C @ 0x49)
 * - SCT-013-000 CT Sensor (100A/50mA)
 * - 33Ω burden resistor on PCB
 *
 * Features:
 * - Reads current via CT sensor (860 samples/sec)
 * - Calculates RMS every second
 * - Sends to server via HTTP POST
 * - Offline buffering (24h)
 * - OTA updates
 * - Remote commands
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <ArduinoJson.h>
#include <SPIFFS.h>
#include <time.h>

// ============== OTA ==============
const char* OTA_URL           = "https://your-server.example.com/api/firmware/";
#define FIRMWARE_VERSION        "1.0.0"
#define OTA_CHECK_INTERVAL      3600000UL   // Check every hour

// ============== CONFIGURATION ==============
// WiFi credentials
const char* WIFI_SSID         = "YOUR_WIFI_SSID";
const char* WIFI_PASS         = "YOUR_WIFI_PASSWORD";

// Machine identification
#define MACHINE_ID              "cnc-001"
#define MACHINE_NAME            "CNC Machine 1"

// Server API endpoints
const char* API_URL           = "https://your-server.example.com/api/readings";
const char* API_STATUS_URL    = "https://your-server.example.com/api/status";

// Hardware pins — ESP32-S3 PCB (confirmed from schematic)
#define I2C_SDA                 8
#define I2C_SCL                 9
#define LED_PIN                 2

// CT Sensor — SCT-013-000 (current output, confirmed working)
#define CT_TURNS_RATIO          2000.0f
#define BURDEN_RESISTOR         33.0f
#define ON_THRESHOLD_AMPS       0.30f
#define SAMPLE_COUNT            860         // 860 samples = ~1 second

// Offline buffer
#define OFFLINE_BUFFER_FILE     "/offline.dat"
#define MAX_OFFLINE_RECORDS     86400       // 24 hours at 1 rec/sec

// ============== GLOBALS ==============
Adafruit_ADS1115 ads49;
float sampleBuffer[SAMPLE_COUNT];

bool          wifiConnected = false;
unsigned long lastReconnect = 0;
unsigned long lastOTACheck  = 0;
int           offlineCount  = 0;

// ============== SENSOR ==============
float readADC() {
    int16_t raw = ads49.readADC_SingleEnded(1);   // 0x49 CH1, blocks ~1.162ms
    return ads49.computeVolts(raw);
}

float calculateRMS(float* samples, int count) {
    float mean = 0.0f;
    for (int i = 0; i < count; i++) mean += samples[i];
    mean /= count;

    float sum = 0.0f;
    for (int i = 0; i < count; i++) {
        float c = samples[i] - mean;
        sum += c * c;
    }
    return sqrt(sum / count);
}

float voltageToCurrent(float rmsVoltage) {
    return (rmsVoltage / BURDEN_RESISTOR) * CT_TURNS_RATIO;
}

// Collect exactly SAMPLE_COUNT samples — ~1 second blocking, no timer needed
// readADC_SingleEnded() conversion time IS the sample interval
float measureCurrent(float* rmsOut) {
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        sampleBuffer[i] = readADC();
    }
    float rms     = calculateRMS(sampleBuffer, SAMPLE_COUNT);
    *rmsOut       = rms;
    return voltageToCurrent(rms);
}

// ============== WIFI ==============
void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) { wifiConnected = true; return; }

    Serial.print("Connecting to WiFi");
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
        delay(500);
        Serial.print(".");
        attempts++;
    }

    if (WiFi.status() == WL_CONNECTED) {
        wifiConnected = true;
        Serial.println();
        Serial.print("Connected! IP: ");
        Serial.println(WiFi.localIP());
        configTime(19800, 0, "pool.ntp.org");   // IST UTC+5:30
    } else {
        wifiConnected = false;
        Serial.println(" Failed!");
    }
}

// ============== OFFLINE BUFFER ==============
struct OfflineRecord {
    uint32_t timestamp;
    float    rms;
    float    current;
};

void saveOffline(uint32_t timestamp, float rms, float current) {
    if (offlineCount >= MAX_OFFLINE_RECORDS) {
        Serial.println("Offline buffer full!");
        return;
    }
    File f = SPIFFS.open(OFFLINE_BUFFER_FILE, FILE_APPEND);
    if (f) {
        OfflineRecord rec = {timestamp, rms, current};
        f.write((uint8_t*)&rec, sizeof(rec));
        f.close();
        offlineCount++;
        Serial.printf("Saved offline: %d records\n", offlineCount);
    }
}

void syncOfflineData() {
    if (!wifiConnected || offlineCount == 0) return;
    Serial.printf("Syncing %d offline records...\n", offlineCount);

    File f = SPIFFS.open(OFFLINE_BUFFER_FILE, FILE_READ);
    if (!f) return;

    int synced = 0;
    OfflineRecord rec;
    HTTPClient http;

    while (f.read((uint8_t*)&rec, sizeof(rec)) == sizeof(rec)) {
        String state = (rec.current >= ON_THRESHOLD_AMPS) ? "RUNNING" : "OFF";

        StaticJsonDocument<300> doc;
        doc["machine_id"]   = MACHINE_ID;
        doc["machine_name"] = MACHINE_NAME;
        doc["timestamp"]    = rec.timestamp;
        doc["current_rms"]  = rec.current;   // ← correct field name
        doc["rms"]          = rec.rms;
        doc["state"]        = state;          // ← correct state value
        doc["offline_sync"] = true;

        String json;
        serializeJson(doc, json);

        http.begin(API_URL);
        http.addHeader("Content-Type", "application/json");
        int code = http.POST(json);
        http.end();
        if (code == 200 || code == 201) synced++;
        delay(50);
    }
    f.close();
    SPIFFS.remove(OFFLINE_BUFFER_FILE);
    offlineCount = 0;
    Serial.printf("Synced %d records\n", synced);
}

// ============== SEND DATA ==============
// Returns true on success, false on failure (caller saves offline)
bool sendReading(float rms, float current) {
    if (!wifiConnected) return false;

    time_t now;
    time(&now);
    int ntpRetry = 0;
    while (now < 1700000000 && ntpRetry < 10) {
        delay(1000); time(&now); ntpRetry++;
    }

    StaticJsonDocument<300> doc;
    doc["machine_id"]    = MACHINE_ID;
    doc["machine_name"]  = MACHINE_NAME;
    doc["timestamp"]     = now;
    doc["rms"]           = rms;
    doc["current_amps"]  = current;
    doc["machine_state"] = (current >= ON_THRESHOLD_AMPS) ? "ON" : "OFF";
    doc["rssi"]          = WiFi.RSSI();

    String json;
    serializeJson(doc, json);
    Serial.println("POST: " + json);

    HTTPClient http;
    http.begin(API_URL);
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(5000);
    int httpCode = http.POST(json);
    http.end();

    if (httpCode == 200 || httpCode == 201) {
        digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        Serial.printf("  → HTTP %d\n", httpCode);
        return true;
    }
    Serial.printf("  → HTTP error: %d\n", httpCode);
    return false;
}

void sendStatus(const char* status) {
    if (!wifiConnected) return;

    StaticJsonDocument<256> doc;
    doc["machine_id"]   = MACHINE_ID;
    doc["machine_name"] = MACHINE_NAME;
    doc["status"]       = status;
    doc["ip"]           = WiFi.localIP().toString();
    doc["rssi"]         = WiFi.RSSI();
    doc["firmware"]     = FIRMWARE_VERSION;
    doc["uptime"]       = millis() / 1000;

    String json;
    serializeJson(doc, json);

    HTTPClient http;
    http.begin(API_STATUS_URL);
    http.addHeader("Content-Type", "application/json");
    http.POST(json);
    http.end();
}

// ============== OTA UPDATE ==============
void checkForOTAUpdate() {
    if (!wifiConnected) return;

    Serial.println("Checking for firmware update...");
    String url = String(OTA_URL) + MACHINE_ID + ".bin";

    WiFiClientSecure client;
    client.setInsecure();

    httpUpdate.setAuthorization("");
    httpUpdate.rebootOnUpdate(true);

    t_httpUpdate_return ret = httpUpdate.update(client, url, FIRMWARE_VERSION);
    switch (ret) {
        case HTTP_UPDATE_FAILED:
            Serial.printf("OTA failed: %s\n", httpUpdate.getLastErrorString().c_str());
            break;
        case HTTP_UPDATE_NO_UPDATES:
            Serial.println("No update available");
            break;
        case HTTP_UPDATE_OK:
            Serial.println("Update success! Rebooting...");
            break;
    }
}

void checkRemoteCommands() {
    if (!wifiConnected) return;

    HTTPClient http;
    String url = "https://your-server.example.com/api/devices/"
                 + String(MACHINE_ID) + "/command";
    http.begin(url);
    http.setTimeout(3000);

    int code = http.GET();
    if (code == 200) {
        String cmd = http.getString();
        cmd.trim();

        if (cmd == "restart") {
            Serial.println("Remote restart command received");
            http.end();
            ESP.restart();
        }
        else if (cmd == "update") {
            Serial.println("Remote update command received");
            http.end();
            checkForOTAUpdate();
            return;
        }
        else if (cmd == "status") {
            sendStatus("online");
        }
        else if (cmd == "recalibrate") {
            Serial.println("Recalibrate command received");
        }
    }
    http.end();
}

// ============== SETUP ==============
void setup() {
    Serial.begin(115200);
    Serial.println("\n=== AC Monitor Edge Node ===");
    Serial.println("Machine: " MACHINE_ID);
    Serial.println("Mode: Direct HTTP");

    pinMode(LED_PIN, OUTPUT);

    // SPIFFS for offline storage
    if (!SPIFFS.begin(true)) {
        Serial.println("SPIFFS mount failed");
    }
    if (SPIFFS.exists(OFFLINE_BUFFER_FILE)) {
        File f = SPIFFS.open(OFFLINE_BUFFER_FILE, FILE_READ);
        offlineCount = f.size() / sizeof(OfflineRecord);
        f.close();
        Serial.printf("Found %d offline records\n", offlineCount);
    }

    // I2C + ADS1115
    Wire.begin(I2C_SDA, I2C_SCL);
    if (!ads49.begin(0x49)) {
        Serial.println("ADS1115 not found at 0x49!");
        while (1) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    ads49.setGain(GAIN_ONE);
    ads49.setDataRate(RATE_ADS1115_860SPS);
    Serial.println("ADS1115 initialized");

    // WiFi
    connectWiFi();

    // Send online status + sync any buffered data
    if (wifiConnected) {
        sendStatus("online");
        syncOfflineData();
    }

    Serial.println("Setup complete, starting monitoring...");
}

// ============== MAIN LOOP ==============
void loop() {
    // Step 1: measure — blocking ~1 second, no timer needed
    float rms     = 0.0f;
    float current = measureCurrent(&rms);

    // Step 2: debug output — matches client code format
    Serial.printf("RMS: %.3f V, Current: %.2f A, WiFi: %s\n",
        rms, current, wifiConnected ? "OK" : "OFFLINE");

    // Step 3: send or buffer
    if (wifiConnected && WiFi.status() == WL_CONNECTED) {
        if (!sendReading(rms, current)) {
            // Failed to send — save offline
            time_t t; time(&t);
            saveOffline((uint32_t)t, rms, current);
        }
    } else {
        // Offline — save locally
        wifiConnected = false;
        time_t t; time(&t);
        saveOffline((uint32_t)t, rms, current);
    }

    // Step 4: reconnect WiFi if needed (every 30s)
    unsigned long nowMs = millis();
    if (!wifiConnected && nowMs - lastReconnect > 30000UL) {
        lastReconnect = nowMs;
        connectWiFi();
        if (wifiConnected) {
            sendStatus("online");
            syncOfflineData();
        }
    }

    // Step 5: OTA + remote commands (every hour)
    if (wifiConnected && nowMs - lastOTACheck > OTA_CHECK_INTERVAL) {
        lastOTACheck = nowMs;
        checkRemoteCommands();
        checkForOTAUpdate();
    }
}