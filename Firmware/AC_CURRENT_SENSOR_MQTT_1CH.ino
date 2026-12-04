/**
 * AC Monitor Edge Node - ESP32-S3 MQTT Only
 * ==========================================
 * Hardware:
 * - ESP32-S3 WROOM-1
 * - ADS1115 @ 0x49, CH1
 * - SCT-013-000 CT Sensor (100A/50mA)
 * - 33Ω burden resistor on PCB
 */

#include <WiFi.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>

// ============== CONFIGURATION ==============
const char* WIFI_SSID      = "WIFI_SSID";
const char* WIFI_PASS      = "WIFI_PASS";

#define MACHINE_ID           "cnc-001"
#define MACHINE_NAME         "CNC Machine 1"

#define MQTT_BROKER          "broker.mqtt.cool" //used public broker for testing
#define MQTT_PORT            1883
#define MQTT_TOPIC_DATA      "MQTT_TOPIC_DATA" //(eg: "sct/machines/" MACHINE_ID "/data")
#define MQTT_TOPIC_STATUS    "MQTT_TOPIC_STATUS" //(eg: "sct/machines/" MACHINE_ID "/status")

#define I2C_SDA              8
#define I2C_SCL              9
#define LED_PIN              2

#define CT_TURNS_RATIO       2000.0f
#define BURDEN_RESISTOR      33.0f
#define ON_THRESHOLD_AMPS    0.30f
#define SAMPLE_COUNT         860

// ============== GLOBALS ==============
Adafruit_ADS1115 ads49;
float sampleBuffer[SAMPLE_COUNT];

WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);

bool          wifiConnected = false;
bool          mqttConnected = false;
unsigned long lastReconnect = 0;
unsigned long lastMqttRetry = 0;

// ============== SENSOR ==============
float readADC() {
    int16_t raw = ads49.readADC_SingleEnded(1);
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

float measureCurrent(float* rmsOut) {
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        sampleBuffer[i] = readADC();
    }
    float rms = calculateRMS(sampleBuffer, SAMPLE_COUNT);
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
        delay(500);
        Serial.print(".");
        attempts++;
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

    if      (msg == "restart") { ESP.restart(); }
    else if (msg == "status")  { /* status published in main loop */ }
}

bool connectMQTT() {
    if (mqtt.connected()) { mqttConnected = true; return true; }
    if (!wifiConnected)   { mqttConnected = false; return false; }

    Serial.printf("Connecting to MQTT %s:%d ...", MQTT_BROKER, MQTT_PORT);

    String clientId = "acmon-" + String(MACHINE_ID) + "-" + String(millis());
    bool ok = mqtt.connect(clientId.c_str());

    if (ok) {
        mqttConnected = true;
        Serial.println(" Connected!");

        // Publish online status — retained so dashboard sees it immediately
        StaticJsonDocument<200> doc;
        doc["machine_id"]   = MACHINE_ID;
        doc["machine_name"] = MACHINE_NAME;
        doc["status"]       = "online";
        doc["ip"]           = WiFi.localIP().toString();
        String json; serializeJson(doc, json);
        mqtt.publish(MQTT_TOPIC_STATUS, json.c_str(), true);
        Serial.println("Status published: " + json);
    } else {
        mqttConnected = false;
        Serial.printf(" Failed rc=%d\n", mqtt.state());
    }
    return ok;
}

void publishData(float rms, float current) {
    if (!mqttConnected) return;

    time_t now; time(&now);

    String state;
    if      (current >= 5.0f)              state = "HEAVY_LOAD";
    else if (current >= ON_THRESHOLD_AMPS) state = "RUNNING";
    else if (current >= 0.10f)             state = "IDLE";
    else                                   state = "OFF";

    StaticJsonDocument<256> doc;
    doc["machine_id"]    = MACHINE_ID;
    doc["machine_name"]  = MACHINE_NAME;
    doc["timestamp"]     = now;
    doc["rms"]           = rms;
    doc["current_rms"]   = current;
    doc["current_amps"]  = current;
    doc["state"]         = state;
    doc["machine_state"] = (current >= ON_THRESHOLD_AMPS) ? "ON" : "OFF";
    doc["rssi"]          = WiFi.RSSI();

    String json;
    serializeJson(doc, json);

    bool ok = mqtt.publish(MQTT_TOPIC_DATA, json.c_str());
    Serial.printf("  → MQTT [%s]: %s  %s\n",
        MQTT_TOPIC_DATA, json.c_str(), ok ? "✓" : "✗ FAIL");

    if (ok) digitalWrite(LED_PIN, !digitalRead(LED_PIN));
}

// ============== SETUP ==============
void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== AC Monitor Edge Node (MQTT) ===");
    Serial.println("Machine: " MACHINE_ID);
    Serial.printf("Broker:  %s:%d\n", MQTT_BROKER, MQTT_PORT);
    Serial.printf("Topic:   %s\n", MQTT_TOPIC_DATA);

    pinMode(LED_PIN, OUTPUT);

    Wire.begin(I2C_SDA, I2C_SCL);
    if (!ads49.begin(0x49)) {
        Serial.println("ADS1115 not found at 0x49!");
        while (1) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    ads49.setGain(GAIN_ONE);
    ads49.setDataRate(RATE_ADS1115_860SPS);
    Serial.println("ADS1115 ready at 0x49 CH1");

    connectWiFi();

    mqtt.setServer(MQTT_BROKER, MQTT_PORT);
    mqtt.setCallback(mqttCallback);
    mqtt.setBufferSize(512);

    if (wifiConnected) connectMQTT();

    Serial.println("Setup complete, starting monitoring...");
}

// ============== LOOP ==============
void loop() {
    // Keep MQTT alive
    if (mqttConnected) mqtt.loop();

    // Measure ~1 second blocking
    float rms     = 0.0f;
    float current = measureCurrent(&rms);

    Serial.printf("RMS: %.4f V | Current: %.3f A | State: %s | MQTT: %s\n",
        rms, current,
        current >= ON_THRESHOLD_AMPS ? "ON" : "OFF",
        mqttConnected ? "OK" : "OFFLINE");

    // Publish
    if (mqttConnected) {
        publishData(rms, current);
        mqtt.loop();
    }

    unsigned long nowMs = millis();

    // WiFi reconnect every 30s
    if (!wifiConnected && nowMs - lastReconnect > 30000UL) {
        lastReconnect = nowMs;
        connectWiFi();
    }

    // MQTT reconnect every 5s
    if (wifiConnected && !mqttConnected && nowMs - lastMqttRetry > 5000UL) {
        lastMqttRetry = nowMs;
        connectMQTT();
    }
}
