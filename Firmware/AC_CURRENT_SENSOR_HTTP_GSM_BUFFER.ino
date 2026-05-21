/**
 * AC Monitor Edge Node - ESP32-S3 HTTP + GSM HTTP Fallback Quad CT
 * =================================================================
 * Hardware:
 * - ESP32-S3 WROOM-1
 * - ADS1115 @ 0x48 AIN1 — CT1 → cnc-001
 * - ADS1115 @ 0x48 AIN3 — CT2 → cnc-002
 * - ADS1115 @ 0x49 AIN1 — CT3 → cnc-003
 * - ADS1115 @ 0x49 AIN3 — CT4 → cnc-004
 * - GSM Module (A7672G) on UART1 TX=17 RX=18
 *
 * Logic:
 * - WiFi available + internet reachable → send via WiFi HTTP POST
 * - WiFi down OR internet unreachable   → send via GSM HTTP POST
 * - Both down                           → save to SPIFFS offline buffer
 * - Connection restored                 → sync offline buffer via HTTP
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <HardwareSerial.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <ArduinoJson.h>
#include <SPIFFS.h>
#include <time.h>

// ============== OTA ==============
const char* OTA_URL        = "https://your-server.example.com/api/firmware/";
#define FIRMWARE_VERSION     "1.0.2"
#define OTA_CHECK_INTERVAL   3600000UL

// ============== WIFI CONFIG ==============
const char* WIFI_SSID      = "YOUR_WIFI_SSID";
const char* WIFI_PASS      = "YOUR_WIFI_PASSWORD";

// ============== GSM CONFIG ==============
#define GSM_TX_PIN           18
#define GSM_RX_PIN           17
#define GSM_BAUD             115200
#define GSM_HIGH             5
#define APN                  "www"

// ============== MACHINE CONFIG ==============
#define MACHINE_ID_1    "cnc-001"
#define MACHINE_NAME_1  "CNC Machine 1"
#define MACHINE_ID_2    "cnc-002"
#define MACHINE_NAME_2  "CNC Machine 2"
#define MACHINE_ID_3    "cnc-003"
#define MACHINE_NAME_3  "CNC Machine 3"
#define MACHINE_ID_4    "cnc-004"
#define MACHINE_NAME_4  "CNC Machine 4"

const char* API_URL        = "https://your-server.example.com/api/readings";
const char* API_STATUS_URL = "https://your-server.example.com/api/status";
// API host and port for GSM HTTP (without https://)
#define API_HOST             "your-server.example.com"
#define API_PORT             443

// ============== HARDWARE ==============
#define I2C_SDA              8
#define I2C_SCL              9
#define LED_PIN              2

#define CT_TURNS_RATIO       2000.0f
#define BURDEN_RESISTOR      33.0f
#define ON_THRESHOLD_AMPS    0.30f
#define HEAVY_THRESHOLD      5.0f
#define IDLE_THRESHOLD       0.10f
#define SAMPLE_COUNT         430

#define OFFLINE_BUFFER_FILE  "/offline.dat"
#define MAX_OFFLINE_RECORDS  60000

#define WATCHDOG_TIMEOUT_MS  600000UL
#define WATCHDOG_CHECK_MS    60000UL

// ============== GLOBALS ==============
Adafruit_ADS1115 ads48;
Adafruit_ADS1115 ads49;

float buf1[SAMPLE_COUNT];
float buf2[SAMPLE_COUNT];
float buf3[SAMPLE_COUNT];
float buf4[SAMPLE_COUNT];

HardwareSerial gsmSerial(1);

bool          wifiConnected      = false;
bool          gsmReady           = false;
bool          gprsConnected      = false;
bool          usingGSM           = false;

unsigned long lastReconnect      = 0;
unsigned long lastGSMRetry       = 0;
unsigned long lastOTACheck       = 0;
unsigned long lastSuccessfulPost = 0;
unsigned long lastWatchdogCheck  = 0;
int           offlineCount       = 0;

// ============== SENSOR ==============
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

float measure(Adafruit_ADS1115& ads, int channel, float* buf, float* rmsOut) {
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        int16_t raw = ads.readADC_SingleEnded(channel);
        buf[i]      = ads.computeVolts(raw);
    }
    float rms = calculateRMS(buf, SAMPLE_COUNT);
    *rmsOut   = rms;
    return voltageToCurrent(rms);
}

String getState(float current) {
    if      (current >= HEAVY_THRESHOLD)   return "HEAVY_LOAD";
    else if (current >= ON_THRESHOLD_AMPS) return "RUNNING";
    else if (current >= IDLE_THRESHOLD)    return "IDLE";
    else                                   return "OFF";
}

// ============== BUILD JSON ==============
String buildPayload(const char* machineId, const char* machineName,
                    float rms, float current) {
    time_t now; time(&now);

    StaticJsonDocument<300> doc;
    doc["machine_id"]    = machineId;
    doc["machine_name"]  = machineName;
    doc["timestamp"]     = now;
    doc["rms"]           = rms;
    doc["current_amps"]  = current;
    doc["machine_state"] = (current >= ON_THRESHOLD_AMPS) ? "ON" : "OFF";
    doc["state"]         = getState(current);
    doc["firmware"]      = FIRMWARE_VERSION;
    doc["via"]           = usingGSM ? "GSM" : "WiFi";

    String json;
    serializeJson(doc, json);
    return json;
}

// ============== WIFI ==============
void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) { wifiConnected = true; return; }

    Serial.print("[WiFi] Connecting");
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
        delay(500); Serial.print("."); attempts++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        wifiConnected = true;
        WiFi.config(
            WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(),
            IPAddress(8,8,8,8), IPAddress(8,8,4,4)
        );
        Serial.println("\n[WiFi] Connected! IP: " + WiFi.localIP().toString());
        configTime(19800, 0, "pool.ntp.org");
    } else {
        wifiConnected = false;
        Serial.println("\n[WiFi] Failed!");
    }
}

bool internetReachable() {
    WiFiClient client;
    bool ok = client.connect("8.8.8.8", 53);
    client.stop();
    return ok;
}

// ============== GSM AT COMMANDS ==============
String sendAT(const char* cmd, uint32_t timeout = 3000,
              const char* waitFor = "OK") {
    while (gsmSerial.available()) gsmSerial.read();
    Serial.printf("[GSM] >>> %s\n", cmd);
    gsmSerial.println(cmd);

    String response = "";
    uint32_t start = millis();
    while (millis() - start < timeout) {
        while (gsmSerial.available()) response += (char)gsmSerial.read();
        if (response.indexOf(waitFor) != -1) break;
        if (response.indexOf("ERROR") != -1) break;
    }
    Serial.printf("[GSM] <<< %s\n", response.c_str());
    return response;
}

bool gsmInit() {
    Serial.println("[GSM] Initializing...");
    gsmSerial.begin(GSM_BAUD, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);
    delay(3000);

    for (int i = 0; i < 5; i++) {
        String r = sendAT("AT", 1000);
        if (r.indexOf("OK") != -1) break;
        delay(500);
    }
    sendAT("ATE0");
    sendAT("AT+CMEE=2");

    String cpin = sendAT("AT+CPIN?", 5000);
    if (cpin.indexOf("READY") == -1) {
        Serial.println("[GSM] SIM not ready");
        return false;
    }

    for (int i = 0; i < 20; i++) {
        String creg = sendAT("AT+CREG?", 2000);
        if (creg.indexOf(",1") != -1 || creg.indexOf(",5") != -1) {
            Serial.println("[GSM] Network registered ✓");
            return true;
        }
        delay(2000);
    }
    Serial.println("[GSM] Network registration failed");
    return false;
}

bool gprsConnect() {
    Serial.println("[GPRS] Connecting...");

    String cgact = sendAT("AT+CGACT?", 3000);
    if (cgact.indexOf(",1") != -1) {
        Serial.println("[GPRS] Already active ✓");
        return true;
    }

    String apnCmd = String("AT+CGDCONT=1,\"IP\",\"") + APN + "\"";
    sendAT(apnCmd.c_str());
    sendAT("AT+CGACT=1,1", 15000, "OK");
    delay(2000);

    cgact = sendAT("AT+CGACT?", 3000);
    if (cgact.indexOf(",1") == -1) {
        Serial.println("[GPRS] Failed");
        return false;
    }
    Serial.println("[GPRS] Connected ✓");
    return true;
}
// Uses AT+HTTPACTION to POST JSON to the API over GSM cellular
// ============== GSM HTTP POST (A7672G corrected) ==============
bool gsmHTTPPost(const char* path, const char* json) {
    int jsonLen = strlen(json);

    // Step 1: Terminate any previous session cleanly
    sendAT("AT+HTTPTERM", 2000);
    delay(1000);

    // Step 2: Init HTTP
    String r = sendAT("AT+HTTPINIT", 5000);
    if (r.indexOf("OK") == -1) {
        Serial.println("[GSM HTTP] HTTPINIT failed");
        return false;
    }

    // Step 3: Set URL (A7672G — URL param sets both host and path)
    String urlCmd = String("AT+HTTPPARA=\"URL\",\"https://")
                    + API_HOST + path + "\"";
    r = sendAT(urlCmd.c_str(), 3000);
    if (r.indexOf("OK") == -1) {
        Serial.println("[GSM HTTP] URL set failed");
        sendAT("AT+HTTPTERM", 2000);
        return false;
    }

    // Step 4: Set content type
    sendAT("AT+HTTPPARA=\"CONTENT\",\"application/json\"", 2000);

    // Step 5: A7672G SSL config — use SSLCFG context 0
    // Must set before HTTPINIT in some firmware versions
    // Use AT+HTTPPARA="SSLCFG" to bind SSL context
    sendAT("AT+HTTPPARA=\"SSLCFG\",0", 2000);

    // Step 6: Configure SSL context 0 to skip certificate verification
    // AT+CSSLCFG="sslversion",0,4   → TLS 1.2
    // AT+CSSLCFG="ignorertctime",0,1 → ignore certificate time
    // AT+CSSLCFG="ctxindex",0       → use context 0
    sendAT("AT+CSSLCFG=\"sslversion\",0,4", 3000);
    //sendAT("AT+CSSLCFG=\"ignorertctime\",0,1", 3000);
    //sendAT("AT+CSSLCFG=\"ctxindex\",0", 3000);

    // Step 7: Send data
    String dataCmd = String("AT+HTTPDATA=") + jsonLen + ",10000";
    r = sendAT(dataCmd.c_str(), 5000, "DOWNLOAD");
    if (r.indexOf("DOWNLOAD") == -1) {
        Serial.println("[GSM HTTP] DOWNLOAD prompt failed");
        sendAT("AT+HTTPTERM", 2000);
        return false;
    }

    // Write JSON body directly to serial
    gsmSerial.print(json);
    delay(500);

    // Step 8: Execute POST — wait up to 20s for response
    r = sendAT("AT+HTTPACTION=1", 20000, "+HTTPACTION:");

    sendAT("AT+HTTPTERM", 2000);

    Serial.printf("[GSM HTTP] Response: %s\n", r.c_str());

    // HTTP 200 = ",200," or HTTP 201 = ",201,"
    if (r.indexOf(",200,") != -1 || r.indexOf(",201,") != -1) {
        return true;
    }

    // Print the actual error code for debugging
    int idx = r.indexOf("+HTTPACTION: 1,");
    if (idx != -1) {
        String code = r.substring(idx + 15, idx + 18);
        Serial.printf("[GSM HTTP] HTTP error code: %s\n", code.c_str());
    }
    return false;
}

// ============== SEND VIA WIFI HTTP ==============
bool sendHTTPWiFi(const char* machineId, const char* machineName,
                  float rms, float current) {
    if (!wifiConnected || !internetReachable()) return false;

    String json = buildPayload(machineId, machineName, rms, current);

    // Add RSSI for WiFi path
    StaticJsonDocument<300> doc;
    deserializeJson(doc, json);
    doc["rssi"] = WiFi.RSSI();
    serializeJson(doc, json);

    HTTPClient http;
    http.begin(API_URL);
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(8000);
    int code = http.POST(json);
    http.end();

    if (code == 200 || code == 201) {
        lastSuccessfulPost = millis();
        digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        Serial.printf("    → WiFi HTTP 200 ✓ [%s]\n", machineId);
        return true;
    }
    Serial.printf("    → WiFi HTTP error %d [%s]\n", code, machineId);
    return false;
}

// ============== SEND VIA GSM HTTP ==============
bool sendHTTPGSM(const char* machineId, const char* machineName,
                 float rms, float current) {
    if (!gprsConnected) return false;

    String json = buildPayload(machineId, machineName, rms, current);

    Serial.printf("  [GSM HTTP] POST [%s]: %.3fA %s\n",
        machineId, current, getState(current).c_str());

    bool ok = gsmHTTPPost("/edge-api/readings", json.c_str());

    if (ok) {
        lastSuccessfulPost = millis();
        digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        Serial.printf("    → GSM HTTP 200 ✓ [%s]\n", machineId);
    } else {
        Serial.printf("    → GSM HTTP ✗ [%s]\n", machineId);
    }
    return ok;
}

// ============== OFFLINE BUFFER ==============
struct OfflineRecord {
    uint32_t timestamp;
    float    rms;
    float    current;
    char     machineId[12];
};

void saveOffline(uint32_t timestamp, float rms, float current,
                 const char* machineId) {
    if (offlineCount >= MAX_OFFLINE_RECORDS) return;
    File f = SPIFFS.open(OFFLINE_BUFFER_FILE, FILE_APPEND);
    if (f) {
        OfflineRecord rec;
        rec.timestamp = timestamp;
        rec.rms       = rms;
        rec.current   = current;
        strncpy(rec.machineId, machineId, sizeof(rec.machineId) - 1);
        rec.machineId[sizeof(rec.machineId) - 1] = '\0';
        f.write((uint8_t*)&rec, sizeof(rec));
        f.close();
        offlineCount++;
        Serial.printf("    Saved offline [%s]: %d records\n",
            machineId, offlineCount);
    }
}

void syncOfflineData() {
    if (offlineCount == 0) return;
    // Sync via WiFi only — faster and more reliable than GSM for bulk
    if (!wifiConnected || !internetReachable()) return;

    Serial.printf("[Sync] Uploading %d offline records via WiFi...\n",
        offlineCount);
    File f = SPIFFS.open(OFFLINE_BUFFER_FILE, FILE_READ);
    if (!f) return;

    int synced = 0;
    OfflineRecord rec;
    HTTPClient http;

    while (f.read((uint8_t*)&rec, sizeof(rec)) == sizeof(rec)) {
        StaticJsonDocument<300> doc;
        doc["machine_id"]    = rec.machineId;
        doc["timestamp"]     = rec.timestamp;
        doc["rms"]           = rec.rms;
        doc["current_amps"]  = rec.current;
        doc["machine_state"] = (rec.current >= ON_THRESHOLD_AMPS) ? "ON" : "OFF";
        doc["state"]         = (rec.current >= ON_THRESHOLD_AMPS) ?
                               "RUNNING" : "OFF";
        doc["offline_sync"]  = true;
        doc["firmware"]      = FIRMWARE_VERSION;

        String json; serializeJson(doc, json);

        http.begin(API_URL);
        http.addHeader("Content-Type", "application/json");
        http.setTimeout(8000);
        int code = http.POST(json);
        http.end();

        if (code == 200 || code == 201) {
            synced++;
            lastSuccessfulPost = millis();
        }
        delay(50);
    }
    f.close();
    SPIFFS.remove(OFFLINE_BUFFER_FILE);
    offlineCount = 0;
    Serial.printf("[Sync] Done: %d records uploaded\n", synced);
}

// ============== STATUS ==============
void sendStatusHTTP(const char* machineId, const char* machineName) {
    if (!wifiConnected || !internetReachable()) return;

    StaticJsonDocument<256> doc;
    doc["machine_id"]   = machineId;
    doc["machine_name"] = machineName;
    doc["status"]       = "online";
    doc["ip"]           = WiFi.localIP().toString();
    doc["rssi"]         = WiFi.RSSI();
    doc["firmware"]     = FIRMWARE_VERSION;
    doc["uptime"]       = millis() / 1000;

    String json; serializeJson(doc, json);
    HTTPClient http;
    http.begin(API_STATUS_URL);
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(8000);
    http.POST(json);
    http.end();
}

// ============== WATCHDOG ==============
void checkWatchdog() {
    if (millis() < 120000UL) return;
    if (lastSuccessfulPost == 0) { lastSuccessfulPost = millis(); return; }

    unsigned long offlineMin = (millis() - lastSuccessfulPost) / 60000UL;
    Serial.printf("[Watchdog] Last success %lu min ago\n", offlineMin);

    if (millis() - lastSuccessfulPost > WATCHDOG_TIMEOUT_MS) {
        Serial.println("[Watchdog] 10 min no data — rebooting...");
        delay(500);
        ESP.restart();
    }
}

// ============== OTA ==============
void checkForOTAUpdate() {
    if (!wifiConnected || !internetReachable()) return;
    Serial.println("[OTA] Checking...");
    String url = String(OTA_URL) + MACHINE_ID_1 + ".bin";
    WiFiClientSecure client;
    client.setInsecure();
    httpUpdate.rebootOnUpdate(true);
    t_httpUpdate_return ret = httpUpdate.update(client, url, FIRMWARE_VERSION);
    switch (ret) {
        case HTTP_UPDATE_FAILED:
            Serial.printf("[OTA] Failed: %s\n",
                httpUpdate.getLastErrorString().c_str()); break;
        case HTTP_UPDATE_NO_UPDATES:
            Serial.println("[OTA] No update"); break;
        case HTTP_UPDATE_OK:
            Serial.println("[OTA] Updated! Rebooting..."); break;
    }
}

// ============== SETUP ==============
void setup() {
    Serial.begin(115200);
    Serial.println("\n=== AC Monitor Edge Node — Quad CT ===");
    Serial.println("Firmware: " FIRMWARE_VERSION);
    Serial.println("Mode:     WiFi HTTP + GSM HTTP Fallback");

    pinMode(LED_PIN, OUTPUT);
    pinMode(GSM_HIGH, OUTPUT);
    digitalWrite(GSM_HIGH, HIGH);

    if (!SPIFFS.begin(true)) Serial.println("SPIFFS mount failed");
    if (SPIFFS.exists(OFFLINE_BUFFER_FILE)) {
        File f = SPIFFS.open(OFFLINE_BUFFER_FILE, FILE_READ);
        offlineCount = f.size() / sizeof(OfflineRecord);
        f.close();
        Serial.printf("Found %d offline records\n", offlineCount);
    }

    Wire.begin(I2C_SDA, I2C_SCL);

    if (!ads48.begin(0x48)) {
        Serial.println("❌ ADS @ 0x48 not found!");
        while (1) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    ads48.setGain(GAIN_ONE);
    ads48.setDataRate(RATE_ADS1115_860SPS);
    Serial.println("✅ ADS @ 0x48: CT1(AIN1)=" MACHINE_ID_1
                   "  CT2(AIN3)=" MACHINE_ID_2);

    if (!ads49.begin(0x49)) {
        Serial.println("❌ ADS @ 0x49 not found!");
        while (1) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    ads49.setGain(GAIN_ONE);
    ads49.setDataRate(RATE_ADS1115_860SPS);
    Serial.println("✅ ADS @ 0x49: CT3(AIN1)=" MACHINE_ID_3
                   "  CT4(AIN3)=" MACHINE_ID_4);

    // Try WiFi first
    connectWiFi();
    if (wifiConnected) {
        usingGSM = false;
        sendStatusHTTP(MACHINE_ID_1, MACHINE_NAME_1);
        sendStatusHTTP(MACHINE_ID_2, MACHINE_NAME_2);
        sendStatusHTTP(MACHINE_ID_3, MACHINE_NAME_3);
        sendStatusHTTP(MACHINE_ID_4, MACHINE_NAME_4);
        syncOfflineData();
        Serial.println("[Mode] WiFi HTTP active");
    } else {
        // WiFi failed — start GSM
        Serial.println("[Mode] WiFi unavailable — starting GSM HTTP fallback");
        usingGSM  = true;
        gsmReady  = gsmInit();
        if (gsmReady) gprsConnected = gprsConnect();
    }

    lastSuccessfulPost = millis();
    lastWatchdogCheck  = millis();
    Serial.println("\nSetup complete, starting quad monitoring...\n");
}

// ============== LOOP ==============
void loop() {
    // ── Step 1: decide transport ─────────────────────────────────
    bool wifiOK = (WiFi.status() == WL_CONNECTED) && internetReachable();

    if (wifiOK && usingGSM) {
        Serial.println("[Mode] WiFi restored — switching from GSM to WiFi HTTP");
        usingGSM      = false;
        wifiConnected = true;
        WiFi.config(
            WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(),
            IPAddress(8,8,8,8), IPAddress(8,8,4,4)
        );
        configTime(19800, 0, "pool.ntp.org");
        syncOfflineData();
    }

    if (!wifiOK && !usingGSM) {
        Serial.println("[Mode] WiFi lost — switching to GSM HTTP fallback");
        usingGSM      = true;
        wifiConnected = false;
        if (!gsmReady)      gsmReady      = gsmInit();
        if (gsmReady && !gprsConnected) gprsConnected = gprsConnect();
    }

    // ── Step 2: measure all 4 CTs ────────────────────────────────
    float rms1 = 0, cur1 = 0;
    float rms2 = 0, cur2 = 0;
    float rms3 = 0, cur3 = 0;
    float rms4 = 0, cur4 = 0;

    cur1 = measure(ads48, 1, buf1, &rms1);
    cur2 = measure(ads48, 3, buf2, &rms2);
    cur3 = measure(ads49, 1, buf3, &rms3);
    cur4 = measure(ads49, 3, buf4, &rms4);

    // ── Step 3: serial summary ───────────────────────────────────
    Serial.println("─────────────────────────────────────────────────────");
    Serial.printf("[%s] CT1[%-8s]: %6.4fV %6.3fA %s\n",
        usingGSM ? "GSM " : "WiFi", MACHINE_ID_1,
        rms1, cur1, getState(cur1).c_str());
    Serial.printf("[%s] CT2[%-8s]: %6.4fV %6.3fA %s\n",
        usingGSM ? "GSM " : "WiFi", MACHINE_ID_2,
        rms2, cur2, getState(cur2).c_str());
    Serial.printf("[%s] CT3[%-8s]: %6.4fV %6.3fA %s\n",
        usingGSM ? "GSM " : "WiFi", MACHINE_ID_3,
        rms3, cur3, getState(cur3).c_str());
    Serial.printf("[%s] CT4[%-8s]: %6.4fV %6.3fA %s\n",
        usingGSM ? "GSM " : "WiFi", MACHINE_ID_4,
        rms4, cur4, getState(cur4).c_str());

    // ── Step 4: send via active transport ────────────────────────
    time_t t; time(&t);

    if (!usingGSM) {
        // WiFi HTTP path
        if (!sendHTTPWiFi(MACHINE_ID_1, MACHINE_NAME_1, rms1, cur1))
            saveOffline((uint32_t)t, rms1, cur1, MACHINE_ID_1);
        if (!sendHTTPWiFi(MACHINE_ID_2, MACHINE_NAME_2, rms2, cur2))
            saveOffline((uint32_t)t, rms2, cur2, MACHINE_ID_2);
        if (!sendHTTPWiFi(MACHINE_ID_3, MACHINE_NAME_3, rms3, cur3))
            saveOffline((uint32_t)t, rms3, cur3, MACHINE_ID_3);
        if (!sendHTTPWiFi(MACHINE_ID_4, MACHINE_NAME_4, rms4, cur4))
            saveOffline((uint32_t)t, rms4, cur4, MACHINE_ID_4);

    } else {
        // GSM HTTP path — but first check if WiFi recovered
        if (WiFi.status() == WL_CONNECTED && internetReachable()) {
            Serial.println("[Mode] WiFi recovered — switching back from GSM");
            usingGSM      = false;
            wifiConnected = true;
            WiFi.config(
                WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(),
                IPAddress(8,8,8,8), IPAddress(8,8,4,4)
            );
            configTime(19800, 0, "pool.ntp.org");

            // Send current readings via WiFi immediately
            if (!sendHTTPWiFi(MACHINE_ID_1, MACHINE_NAME_1, rms1, cur1))
                saveOffline((uint32_t)t, rms1, cur1, MACHINE_ID_1);
            if (!sendHTTPWiFi(MACHINE_ID_2, MACHINE_NAME_2, rms2, cur2))
                saveOffline((uint32_t)t, rms2, cur2, MACHINE_ID_2);
            if (!sendHTTPWiFi(MACHINE_ID_3, MACHINE_NAME_3, rms3, cur3))
                saveOffline((uint32_t)t, rms3, cur3, MACHINE_ID_3);
            if (!sendHTTPWiFi(MACHINE_ID_4, MACHINE_NAME_4, rms4, cur4))
                saveOffline((uint32_t)t, rms4, cur4, MACHINE_ID_4);

            // Sync all offline records now that WiFi is back
            syncOfflineData();

        } else if (gprsConnected) {
            // WiFi not available — use GSM
            bool ok1 = sendHTTPGSM(MACHINE_ID_1, MACHINE_NAME_1, rms1, cur1);
            bool ok2 = sendHTTPGSM(MACHINE_ID_2, MACHINE_NAME_2, rms2, cur2);
            bool ok3 = sendHTTPGSM(MACHINE_ID_3, MACHINE_NAME_3, rms3, cur3);
            bool ok4 = sendHTTPGSM(MACHINE_ID_4, MACHINE_NAME_4, rms4, cur4);

            if (!ok1) saveOffline((uint32_t)t, rms1, cur1, MACHINE_ID_1);
            if (!ok2) saveOffline((uint32_t)t, rms2, cur2, MACHINE_ID_2);
            if (!ok3) saveOffline((uint32_t)t, rms3, cur3, MACHINE_ID_3);
            if (!ok4) saveOffline((uint32_t)t, rms4, cur4, MACHINE_ID_4);

        } else {
            // Both WiFi and GSM unavailable — save offline
            saveOffline((uint32_t)t, rms1, cur1, MACHINE_ID_1);
            saveOffline((uint32_t)t, rms2, cur2, MACHINE_ID_2);
            saveOffline((uint32_t)t, rms3, cur3, MACHINE_ID_3);
            saveOffline((uint32_t)t, rms4, cur4, MACHINE_ID_4);

            // Retry GSM every 30s
            unsigned long nowMs = millis();
            if (nowMs - lastGSMRetry > 30000UL) {
                lastGSMRetry = nowMs;
                if (!gsmReady)  gsmReady      = gsmInit();
                if (gsmReady)   gprsConnected = gprsConnect();
            }
        }
    }
    // ── Step 5: WiFi reconnect every 30s ─────────────────────────
    unsigned long nowMs = millis();
    if (!usingGSM && !wifiOK && nowMs - lastReconnect > 30000UL) {
        lastReconnect = nowMs;
        connectWiFi();
    }

    // ── Step 6: watchdog every minute ────────────────────────────
    if (nowMs - lastWatchdogCheck > WATCHDOG_CHECK_MS) {
        lastWatchdogCheck = nowMs;
        checkWatchdog();
    }

    // ── Step 7: OTA + commands hourly (WiFi only) ─────────────────
    if (!usingGSM && wifiOK && nowMs - lastOTACheck > OTA_CHECK_INTERVAL) {
        lastOTACheck = nowMs;
        checkForOTAUpdate();
    }
}