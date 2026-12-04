/**
 * AC Monitor Edge Node - ESP32-S3 MQTT Quad CT
 * =============================================
 * Hardware:
 * - ESP32-S3 WROOM-1
 * - ADS1115 @ 0x48 AIN1 — CT1 → cnc-001  ✓ confirmed
 * - ADS1115 @ 0x48 AIN3 — CT2 → cnc-002  ✓ confirmed
 * - ADS1115 @ 0x49 AIN1 — CT3 → cnc-003  ✓ confirmed
 * - ADS1115 @ 0x49 AIN3 — CT4 → cnc-004  ✓ confirmed
 * - SCT-013-000 (100A/50mA), 33Ω burden resistors on PCB
 */

#include <WiFi.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>

// ============== CONFIGURATION ==============
const char* WIFI_SSID   = "WIFI_SSID";
const char* WIFI_PASS   = "WIFI_PASS";

#define MACHINE_ID_1    "cnc-001"
#define MACHINE_NAME_1  "CNC Machine 1"

#define MACHINE_ID_2    "cnc-002"
#define MACHINE_NAME_2  "CNC Machine 2"

#define MACHINE_ID_3    "cnc-003"
#define MACHINE_NAME_3  "CNC Machine 3"

#define MACHINE_ID_4    "cnc-004"
#define MACHINE_NAME_4  "CNC Machine 4"

#define MQTT_BROKER     "broker.mqtt.cool"
#define MQTT_PORT       1883

#define TOPIC_DATA_1    "TOPIC_DATA_1" //(eg:"factory/machines/" MACHINE_ID_1 "/data")
#define TOPIC_STATUS_1  "TOPIC_STATUS_1" //(eg:""factory/machines/" MACHINE_ID_1 "/status")
#define TOPIC_DATA_2    "TOPIC_DATA_2" //(eg:""factory/machines/" MACHINE_ID_2 "/data")
#define TOPIC_STATUS_2  "TOPIC_STATUS_2" //(eg:""factory/machines/" MACHINE_ID_2 "/status")
#define TOPIC_DATA_3    "TOPIC_DATA_3" //(eg:""factory/machines/" MACHINE_ID_3 "/data")
#define TOPIC_STATUS_3  "TOPIC_STATUS_3" //(eg:""factory/machines/" MACHINE_ID_3 "/status")
#define TOPIC_DATA_4    "TOPIC_DATA_4" //(eg:""factory/machines/" MACHINE_ID_4 "/data")
#define TOPIC_STATUS_4  "TOPIC_STATUS_4" //(eg:""factory/machines/" MACHINE_ID_4 "/status")

#define I2C_SDA         8
#define I2C_SCL         9
#define LED_PIN         2

#define CT_TURNS_RATIO  2000.0f
#define BURDEN_RESISTOR 33.0f
#define HEAVY_THRESHOLD 5.0f
#define ON_THRESHOLD    0.30f
#define IDLE_THRESHOLD  0.10f
#define SAMPLE_COUNT    860

// ============== GLOBALS ==============
Adafruit_ADS1115 ads48;   // CT1 @ AIN1, CT2 @ AIN3
Adafruit_ADS1115 ads49;   // CT3 @ AIN1, CT4 @ AIN3

float buf1[SAMPLE_COUNT];
float buf2[SAMPLE_COUNT];
float buf3[SAMPLE_COUNT];
float buf4[SAMPLE_COUNT];

WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);

bool          wifiConnected = false;
bool          mqttConnected = false;
unsigned long lastReconnect = 0;
unsigned long lastMqttRetry = 0;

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

// Measure one CT — pass ADS object, confirmed channel, buffer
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
    if      (current >= HEAVY_THRESHOLD) return "HEAVY_LOAD";
    else if (current >= ON_THRESHOLD)    return "RUNNING";
    else if (current >= IDLE_THRESHOLD)  return "IDLE";
    else                                 return "OFF";
}

// ============== WIFI ==============
void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) { wifiConnected = true; return; }
    Serial.print("Connecting to WiFi");
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
        delay(500); Serial.print("."); attempts++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        wifiConnected = true;
        Serial.println("\nConnected! IP: " + WiFi.localIP().toString());
        configTime(19800, 0, "pool.ntp.org");
    } else {
        wifiConnected = false;
        Serial.println("\nWiFi Failed!");
    }
}

// ============== MQTT ==============
void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String msg = "";
    for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
    msg.trim();
    Serial.printf("MQTT cmd [%s]: %s\n", topic, msg.c_str());
    if (msg == "restart") ESP.restart();
}

void publishStatus(const char* machineId, const char* machineName,
                   const char* statusTopic) {
    StaticJsonDocument<200> doc;
    doc["machine_id"]   = machineId;
    doc["machine_name"] = machineName;
    doc["status"]       = "online";
    doc["ip"]           = WiFi.localIP().toString();
    String json; serializeJson(doc, json);
    mqtt.publish(statusTopic, json.c_str(), true);
    Serial.println("  Status: " + json);
}

bool connectMQTT() {
    if (mqtt.connected()) { mqttConnected = true; return true; }
    if (!wifiConnected)   { mqttConnected = false; return false; }

    Serial.printf("Connecting to MQTT %s:%d ...", MQTT_BROKER, MQTT_PORT);
    String clientId = "acmon-quad-" + String(millis());
    bool ok = mqtt.connect(clientId.c_str());

    if (ok) {
        mqttConnected = true;
        Serial.println(" Connected!");
        publishStatus(MACHINE_ID_1, MACHINE_NAME_1, TOPIC_STATUS_1);
        publishStatus(MACHINE_ID_2, MACHINE_NAME_2, TOPIC_STATUS_2);
        publishStatus(MACHINE_ID_3, MACHINE_NAME_3, TOPIC_STATUS_3);
        publishStatus(MACHINE_ID_4, MACHINE_NAME_4, TOPIC_STATUS_4);
    } else {
        mqttConnected = false;
        Serial.printf(" Failed rc=%d\n", mqtt.state());
    }
    return ok;
}

void publishReading(const char* machineId, const char* machineName,
                    const char* dataTopic, float rms, float current, int ctNum) {
    if (!mqttConnected) return;

    time_t now; time(&now);
    String state = getState(current);

    StaticJsonDocument<300> doc;
    doc["machine_id"]    = machineId;
    doc["machine_name"]  = machineName;
    doc["timestamp"]     = now;
    doc["rms"]           = rms;
    doc["current_rms"]   = current;
    doc["current_amps"]  = current;
    doc["state"]         = state;
    doc["machine_state"] = (current >= ON_THRESHOLD) ? "ON" : "OFF";
    doc["ct_sensor"]     = ctNum;
    doc["rssi"]          = WiFi.RSSI();

    String json;
    serializeJson(doc, json);

    bool ok = mqtt.publish(dataTopic, json.c_str());
    Serial.printf("  CT%d → [%-14s] %6.3fA  %-10s  %s\n",
        ctNum, machineId, current, state.c_str(), ok ? "✓" : "✗ FAIL");

    if (ok) digitalWrite(LED_PIN, !digitalRead(LED_PIN));
}

// ============== SETUP ==============
void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== AC Monitor Edge Node — Quad CT ===");
    Serial.printf("Broker : %s:%d\n\n", MQTT_BROKER, MQTT_PORT);

    pinMode(LED_PIN, OUTPUT);
    Wire.begin(I2C_SDA, I2C_SCL);

    // ADS @ 0x48 — CT1 (AIN1) + CT2 (AIN3)
    if (!ads48.begin(0x48)) {
        Serial.println("❌ ADS @ 0x48 not found — halting");
        while (1) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    ads48.setGain(GAIN_ONE);
    ads48.setDataRate(RATE_ADS1115_860SPS);
    Serial.println("✅ ADS @ 0x48 ready");
    Serial.println("   CT1 → AIN1 → " MACHINE_ID_1);
    Serial.println("   CT2 → AIN3 → " MACHINE_ID_2);

    // ADS @ 0x49 — CT3 (AIN1) + CT4 (AIN3)
    if (!ads49.begin(0x49)) {
        Serial.println("❌ ADS @ 0x49 not found — halting");
        while (1) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    ads49.setGain(GAIN_ONE);
    ads49.setDataRate(RATE_ADS1115_860SPS);
    Serial.println("✅ ADS @ 0x49 ready");
    Serial.println("   CT3 → AIN1 → " MACHINE_ID_3);
    Serial.println("   CT4 → AIN3 → " MACHINE_ID_4);

    Serial.println();
    connectWiFi();

    mqtt.setServer(MQTT_BROKER, MQTT_PORT);
    mqtt.setCallback(mqttCallback);
    mqtt.setBufferSize(512);
    if (wifiConnected) connectMQTT();

    Serial.println("\nSetup complete, starting quad monitoring...\n");
}

// ============== LOOP ==============
void loop() {
    if (mqttConnected) mqtt.loop();

    // Measure all 4 CTs
    // CT1: ADS48 AIN1 — CT2: ADS48 AIN3
    // CT3: ADS49 AIN1 — CT4: ADS49 AIN3
    float rms1 = 0, cur1 = 0;
    float rms2 = 0, cur2 = 0;
    float rms3 = 0, cur3 = 0;
    float rms4 = 0, cur4 = 0;

    cur1 = measure(ads48, 1, buf1, &rms1);   // 0x48 AIN1
    cur2 = measure(ads48, 3, buf2, &rms2);   // 0x48 AIN3
    cur3 = measure(ads49, 1, buf3, &rms3);   // 0x49 AIN1
    cur4 = measure(ads49, 3, buf4, &rms4);   // 0x49 AIN3

    // Serial summary
    Serial.println("─────────────────────────────────────────────────────");
    Serial.printf("CT1 [%-14s]: %7.4fV | %6.3fA | %s\n", MACHINE_ID_1, rms1, cur1, getState(cur1).c_str());
    Serial.printf("CT2 [%-14s]: %7.4fV | %6.3fA | %s\n", MACHINE_ID_2, rms2, cur2, getState(cur2).c_str());
    Serial.printf("CT3 [%-14s]: %7.4fV | %6.3fA | %s\n", MACHINE_ID_3, rms3, cur3, getState(cur3).c_str());
    Serial.printf("CT4 [%-14s]: %7.4fV | %6.3fA | %s\n", MACHINE_ID_4, rms4, cur4, getState(cur4).c_str());

    // Publish all 4
    if (mqttConnected) {
        publishReading(MACHINE_ID_1, MACHINE_NAME_1, TOPIC_DATA_1, rms1, cur1, 1);
        mqtt.loop();
        publishReading(MACHINE_ID_2, MACHINE_NAME_2, TOPIC_DATA_2, rms2, cur2, 2);
        mqtt.loop();
        publishReading(MACHINE_ID_3, MACHINE_NAME_3, TOPIC_DATA_3, rms3, cur3, 3);
        mqtt.loop();
        publishReading(MACHINE_ID_4, MACHINE_NAME_4, TOPIC_DATA_4, rms4, cur4, 4);
        mqtt.loop();
    }

    unsigned long nowMs = millis();

    if (!wifiConnected && nowMs - lastReconnect > 30000UL) {
        lastReconnect = nowMs;
        connectWiFi();
    }
    if (wifiConnected && !mqttConnected && nowMs - lastMqttRetry > 5000UL) {
        lastMqttRetry = nowMs;
        connectMQTT();
    }
}
