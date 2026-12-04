/**
 * AC Monitor Edge Node - ESP32-S3 MQTT Dual CT
 * =============================================
 * Hardware:
 * - ESP32-S3 WROOM-1
 * - ADS1115 @ 0x49 CH1 — CT Sensor 1 (confirmed working)
 * - ADS1115 @ 0x48 CH0 — CT Sensor 2 (second CT)
 * - SCT-013-000 (100A/50mA) on both
 * - 33Ω burden resistors on PCB
 */

#include <WiFi.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>

// ============== CONFIGURATION ==============
const char* WIFI_SSID   = "WIFI_SSID";
const char* WIFI_PASS   = "WIFI_PASS";

// Machine 1 — ADS @ 0x49, CH1 (confirmed working)
#define MACHINE_ID_1    "cnc-001"
#define MACHINE_NAME_1  "CNC Machine 1"

// Machine 2 — ADS @ 0x48, CH0 (second CT on PCB)
// Change these to match your actual second machine
#define MACHINE_ID_2    "cnc-002"
#define MACHINE_NAME_2  "CNC Machine 2"

#define MQTT_BROKER     "broker.mqtt.cool" //used public broker for testing
#define MQTT_PORT       1883

// Topics — each machine gets its own
#define TOPIC_DATA_1    "TOPIC_DATA_1" //(eg:"sct/machines/" MACHINE_ID_1 "/data")
#define TOPIC_STATUS_1  "TOPIC_STATUS_1" //(eg:"sct/machines/" MACHINE_ID_1 "/status")
#define TOPIC_DATA_2    "TOPIC_DATA_2" //(eg:"sct/machines/" MACHINE_ID_2 "/data")
#define TOPIC_STATUS_2  "TOPIC_STATUS_2" //(eg:"sct/machines/" MACHINE_ID_2 "/status")

#define I2C_SDA         8
#define I2C_SCL         9
#define LED_PIN         2

#define CT_TURNS_RATIO  2000.0f
#define BURDEN_RESISTOR 33.0f
#define ON_THRESHOLD    0.30f
#define SAMPLE_COUNT    860

// ============== GLOBALS ==============
Adafruit_ADS1115 ads49;   // CT1 — address 0x49
Adafruit_ADS1115 ads48;   // CT2 — address 0x48

float sampleBuffer1[SAMPLE_COUNT];
float sampleBuffer2[SAMPLE_COUNT];

WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);

bool          wifiConnected = false;
bool          mqttConnected = false;
unsigned long lastReconnect = 0;
unsigned long lastMqttRetry = 0;

bool ads48Found = false;   // set in setup — graceful if CT2 not connected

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

// Measure CT1 — ADS @ 0x49, CH1 (confirmed working channel)
float measureCT1(float* rmsOut) {
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        int16_t raw     = ads49.readADC_SingleEnded(1);   // CH1
        sampleBuffer1[i] = ads49.computeVolts(raw);
    }
    float rms = calculateRMS(sampleBuffer1, SAMPLE_COUNT);
    *rmsOut   = rms;
    return voltageToCurrent(rms);
}

// Measure CT2 — ADS @ 0x48
// Channel is set to CH1 — change to CH0 if your PCB routes CT2 to AIN0
float measureCT2(float* rmsOut) {
    if (!ads48Found) { *rmsOut = 0; return 0; }
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        int16_t raw      = ads48.readADC_SingleEnded(1);  // CH1 — adjust if needed
        sampleBuffer2[i] = ads48.computeVolts(raw);
    }
    float rms = calculateRMS(sampleBuffer2, SAMPLE_COUNT);
    *rmsOut   = rms;
    return voltageToCurrent(rms);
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

bool connectMQTT() {
    if (mqtt.connected()) { mqttConnected = true; return true; }
    if (!wifiConnected)   { mqttConnected = false; return false; }

    Serial.printf("Connecting to MQTT %s:%d ...", MQTT_BROKER, MQTT_PORT);
    String clientId = "acmon-dual-" + String(millis());
    bool ok = mqtt.connect(clientId.c_str());

    if (ok) {
        mqttConnected = true;
        Serial.println(" Connected!");

        // Publish status for both machines
        auto publishStatus = [&](const char* machineId, const char* machineName,
                                  const char* statusTopic) {
            StaticJsonDocument<200> doc;
            doc["machine_id"]   = machineId;
            doc["machine_name"] = machineName;
            doc["status"]       = "online";
            doc["ip"]           = WiFi.localIP().toString();
            String json; serializeJson(doc, json);
            mqtt.publish(statusTopic, json.c_str(), true);
            Serial.println("Status: " + json);
        };

        publishStatus(MACHINE_ID_1, MACHINE_NAME_1, TOPIC_STATUS_1);
        if (ads48Found)
            publishStatus(MACHINE_ID_2, MACHINE_NAME_2, TOPIC_STATUS_2);

    } else {
        mqttConnected = false;
        Serial.printf(" Failed rc=%d\n", mqtt.state());
    }
    return ok;
}

String getState(float current) {
    if      (current >= 5.0f)   return "HEAVY_LOAD";
    else if (current >= ON_THRESHOLD) return "RUNNING";
    else if (current >= 0.10f)  return "IDLE";
    else                        return "OFF";
}

void publishReading(const char* machineId, const char* machineName,
                    const char* dataTopic, float rms, float current, int ctNum) {
    if (!mqttConnected) return;

    time_t now; time(&now);
    String state = getState(current);

    StaticJsonDocument<256> doc;
    doc["machine_id"]    = machineId;
    doc["machine_name"]  = machineName;
    doc["timestamp"]     = now;
    doc["rms"]           = rms;
    doc["current_rms"]   = current;
    doc["current_amps"]  = current;
    doc["state"]         = state;
    doc["machine_state"] = (current >= ON_THRESHOLD) ? "ON" : "OFF";
    doc["ct_sensor"]     = ctNum;     // useful for debugging
    doc["rssi"]          = WiFi.RSSI();

    String json;
    serializeJson(doc, json);

    bool ok = mqtt.publish(dataTopic, json.c_str());
    Serial.printf("  CT%d → [%s] %.3fA %s  %s\n",
        ctNum, dataTopic, current, state.c_str(), ok ? "✓" : "✗");

    if (ok) digitalWrite(LED_PIN, !digitalRead(LED_PIN));
}

// ============== SETUP ==============
void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== AC Monitor Edge Node — Dual CT ===");
    Serial.printf("Broker : %s:%d\n", MQTT_BROKER, MQTT_PORT);

    pinMode(LED_PIN, OUTPUT);
    Wire.begin(I2C_SDA, I2C_SCL);

    // Init CT1 — ADS @ 0x49 (confirmed working)
    if (!ads49.begin(0x49)) {
        Serial.println("❌ ADS1115 @ 0x49 not found!");
        while (1) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    ads49.setGain(GAIN_ONE);
    ads49.setDataRate(RATE_ADS1115_860SPS);
    Serial.println("✅ CT1: ADS1115 @ 0x49 CH1 ready  → " MACHINE_ID_1);

    // Init CT2 — ADS @ 0x48 (graceful if not present)
    if (ads48.begin(0x48)) {
        ads48Found = true;
        ads48.setGain(GAIN_ONE);
        ads48.setDataRate(RATE_ADS1115_860SPS);
        Serial.println("✅ CT2: ADS1115 @ 0x48 CH1 ready  → " MACHINE_ID_2);
    } else {
        Serial.println("⚠️  CT2: ADS1115 @ 0x48 NOT found — single CT mode");
    }

    connectWiFi();
    mqtt.setServer(MQTT_BROKER, MQTT_PORT);
    mqtt.setCallback(mqttCallback);
    mqtt.setBufferSize(512);
    if (wifiConnected) connectMQTT();

    Serial.println("Setup complete, starting dual monitoring...\n");
}

// ============== LOOP ==============
void loop() {
    if (mqttConnected) mqtt.loop();

    // --- Measure CT1 ---
    float rms1 = 0.0f;
    float cur1 = measureCT1(&rms1);

    // --- Measure CT2 ---
    float rms2 = 0.0f;
    float cur2 = measureCT2(&rms2);

    // --- Serial output ---
    Serial.println("─────────────────────────────────────────");
    Serial.printf("CT1 [%s]: %.4f V | %.3f A | %s\n",
        MACHINE_ID_1, rms1, cur1, getState(cur1).c_str());
    if (ads48Found) {
        Serial.printf("CT2 [%s]: %.4f V | %.3f A | %s\n",
            MACHINE_ID_2, rms2, cur2, getState(cur2).c_str());
    } else {
        Serial.println("CT2: not connected");
    }

    // --- Publish both ---
    if (mqttConnected) {
        publishReading(MACHINE_ID_1, MACHINE_NAME_1, TOPIC_DATA_1, rms1, cur1, 1);
        mqtt.loop();
        if (ads48Found) {
            publishReading(MACHINE_ID_2, MACHINE_NAME_2, TOPIC_DATA_2, rms2, cur2, 2);
            mqtt.loop();
        }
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
