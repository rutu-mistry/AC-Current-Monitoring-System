#include <Arduino.h>
#include <Wire.h>
#include <HardwareSerial.h>
#include <Adafruit_ADS1X15.h>


// ─────────────────────────────────────────
//  PIN CONFIG
// ─────────────────────────────────────────
#define GSM_RX_PIN  18
#define GSM_TX_PIN  17
#define GSM_BAUD    115200
#define SDA_PIN     8
#define SCL_PIN     9


// ─────────────────────────────────────────
//  MQTT / APN CONFIG  ← edit these
// ─────────────────────────────────────────
#define APN         "www"   // your SIM APN
#define MQTT_BROKER "test.mosquitto.org"
#define MQTT_PORT   1883
#define MQTT_CLIENT "ESP32_A7672G_001"
#define MQTT_TOPIC  "energy/current"
#define MQTT_USER   ""                 // leave blank if no auth
#define MQTT_PASS   ""


// ─────────────────────────────────────────
//  OBJECTS
// ─────────────────────────────────────────
HardwareSerial gsmSerial(1);
Adafruit_ADS1115 ads;


// ─────────────────────────────────────────
//  AT COMMAND HELPER
// ─────────────────────────────────────────
String sendAT(const char* cmd, uint32_t timeout = 3000, const char* waitFor = "OK") {
 while (gsmSerial.available()) gsmSerial.read(); // flush
 Serial.printf(">>> %s\n", cmd);
 gsmSerial.println(cmd);


 String response = "";
 uint32_t start = millis();
 while (millis() - start < timeout) {
   while (gsmSerial.available()) {
     response += (char)gsmSerial.read();
   }
   if (response.indexOf(waitFor) != -1)  break;
   if (response.indexOf("ERROR") != -1)  break;
 }
 Serial.printf("<<< %s\n", response.c_str());
 return response;
}


bool waitFor(const char* expected, uint32_t timeout = 10000) {
 String r = "";
 uint32_t start = millis();
 while (millis() - start < timeout) {
   while (gsmSerial.available()) r += (char)gsmSerial.read();
   if (r.indexOf(expected) != -1) return true;
 }
 Serial.printf("⚠️ Timeout waiting for: %s | got: %s\n", expected, r.c_str());
 return false;
}


// ─────────────────────────────────────────
//  GSM INIT
// ─────────────────────────────────────────
bool gsmInit() {
 Serial.println("\n[GSM] Initializing...");
 gsmSerial.begin(GSM_BAUD, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);
 delay(3000); // wait for module boot


 // sync baud
 for (int i = 0; i < 5; i++) {
   String r = sendAT("AT", 1000);
   if (r.indexOf("OK") != -1) break;
   delay(500);
 }


 sendAT("ATE0");              // echo off
 sendAT("AT+CMEE=2");         // verbose errors


 // wait for SIM
 Serial.println("[GSM] Checking SIM...");
 String cpin = sendAT("AT+CPIN?", 5000);
 if (cpin.indexOf("READY") == -1) {
   Serial.println("❌ SIM not ready");
   return false;
 }
 Serial.println("✅ SIM Ready");


 // wait for network registration
 Serial.println("[GSM] Waiting for network...");
 for (int i = 0; i < 20; i++) {
   String creg = sendAT("AT+CREG?", 2000);
   if (creg.indexOf(",1") != -1 || creg.indexOf(",5") != -1) {
     Serial.println("✅ Network Registered");
     break;
   }
   delay(2000);
   if (i == 19) { Serial.println("❌ Network registration failed"); return false; }
 }


 sendAT("AT+CSQ");  // print signal strength


 return true;
}


// ─────────────────────────────────────────
//  GPRS / PDP CONNECT
// ─────────────────────────────────────────
bool gprsConnect() {
 Serial.println("[GPRS] Connecting...");


 // Check if already connected
 String cgact = sendAT("AT+CGACT?", 3000);
 if (cgact.indexOf(",1") != -1) {
   Serial.println("✅ GPRS already active");
   return true;
 }


 // Set APN
 String apnCmd = String("AT+CGDCONT=1,\"IP\",\"") + APN + "\"";
 sendAT(apnCmd.c_str());
 sendAT("AT+CGACT=1,1", 15000, "OK");


 delay(2000);
 cgact = sendAT("AT+CGACT?", 3000);
 if (cgact.indexOf(",1") == -1) {
   Serial.println("❌ GPRS activation failed");
   return false;
 }
 Serial.println("✅ GPRS Connected");
 sendAT("AT+CGPADDR=1"); // print assigned IP
 return true;
}


// ─────────────────────────────────────────
//  MQTT CONNECT  (using AT+CMQTT commands)
// ─────────────────────────────────────────
bool mqttConnect() {

  Serial.println("[MQTT] Connecting...");

  // Full reset sequence
  sendAT("AT+CMQTTREL=0", 3000);
  sendAT("AT+CMQTTSTOP", 3000);
  delay(2000);

  sendAT("AT+CGACT=0,1");  // deactivate PDP
  delay(3000);

  sendAT("AT+CGACT=1,1");  // reactivate PDP
  delay(5000);

  sendAT("AT+CMQTTSTART", 5000);
  delay(2000);

  // Acquire client
  String acqCmd = String("AT+CMQTTACCQ=0,\"") + MQTT_CLIENT + "\"";
  sendAT(acqCmd.c_str(), 5000);

  // Connect
  String connCmd = String("AT+CMQTTCONNECT=0,\"tcp://") +
                   MQTT_BROKER + ":" + MQTT_PORT + "\",60,1";

  String r = sendAT(connCmd.c_str(), 15000, "+CMQTTCONNECT:");

  if (r.indexOf("+CMQTTCONNECT: 0,0") == -1) {
    Serial.println("❌ MQTT connect failed");
    return false;
  }

  Serial.println("✅ MQTT Connected");
  return true;
}

// ─────────────────────────────────────────
//  MQTT PUBLISH
// ─────────────────────────────────────────
bool mqttPublish(float irms) {
 // Build JSON payload
char payload[128];
snprintf(payload, sizeof(payload),
         "{\"Irms\": %.3f}",
         irms);

 int payloadLen = strlen(payload);
 int topicLen   = strlen(MQTT_TOPIC);


 Serial.printf("[MQTT] Publishing: %s\n", payload);


 // Set topic
 String topicCmd = String("AT+CMQTTTOPIC=0,") + topicLen;
 sendAT(topicCmd.c_str(), 3000, ">");
 gsmSerial.print(MQTT_TOPIC);
 delay(500);


 // Set payload
 String payloadCmd = String("AT+CMQTTPAYLOAD=0,") + payloadLen;
 sendAT(payloadCmd.c_str(), 3000, ">");
 gsmSerial.print(payload);
 delay(500);


 // Publish QoS 1
 String r = sendAT("AT+CMQTTPUB=0,1,60", 10000, "+CMQTTPUB:");
 if (r.indexOf("+CMQTTPUB: 0,0") == -1) {
   Serial.println("❌ Publish failed");
   return false;
 }
 Serial.println("✅ Published");
 return true;
}


// ─────────────────────────────────────────
//  CURRENT MEASUREMENT
// ─────────────────────────────────────────
float getCurrentRMS() {
 float sum = 0;
 int samples = 0;
 unsigned long start = millis();
 while (millis() - start < 1000) {
   int16_t raw = ads.readADC_Differential_0_1();
   float voltage = raw * 0.0000625;   // GAIN_TWO LSB
   float current = voltage * 30.0;    // 30A/1V
   sum += current * current;
   samples++;
 }
 return sqrt(sum / samples);
}


// ─────────────────────────────────────────
//  SETUP
// ─────────────────────────────────────────
void setup() {
 Serial.begin(115200);
 delay(1000);


 // ADS1115 init
 Wire.begin(SDA_PIN, SCL_PIN);
 if (!ads.begin()) {
   Serial.println("❌ ADS1115 not found!");
   while (1);
 }
 ads.setGain(GAIN_TWO);
 Serial.println("✅ ADS1115 Ready");


 // GSM init
 if (!gsmInit())     { Serial.println("❌ GSM init failed");  while(1); }
 if (!gprsConnect()) { Serial.println("❌ GPRS failed");      while(1); }
 if (!mqttConnect()) { Serial.println("❌ MQTT failed");      while(1); }


 Serial.println("\n🚀 System Ready — Publishing every 5s");
}


// ─────────────────────────────────────────
//  LOOP
// ─────────────────────────────────────────
unsigned long lastPublish = 0;
const unsigned long PUBLISH_INTERVAL = 5000; // 5 seconds


void loop() {
 unsigned long now = millis();


 if (now - lastPublish >= PUBLISH_INTERVAL) {
   lastPublish = now;


   float irms = getCurrentRMS();
   Serial.printf("Irms: %.3f A\n", irms);


   // Attempt publish, reconnect if failed
   if (!mqttPublish(irms)) {
     Serial.println("⚠️ Reconnecting MQTT...");
     mqttConnect();
   }
 }
}
