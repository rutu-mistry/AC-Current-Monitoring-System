#include <Arduino.h>
#include <HardwareSerial.h>

// A7672G connected to UART1
#define GSM_RX_PIN 7   // ESP32 RX ← A7672G TX
#define GSM_TX_PIN 6   // ESP32 TX → A7672G RX
#define GSM_BAUD 115200
#define INPUT 5

HardwareSerial gsmSerial(1); // UART1

void sendAT(const char* cmd, uint32_t timeout = 2000) {
  Serial.print(">>> ");
  Serial.println(cmd);
  
  gsmSerial.println(cmd);
  
  uint32_t start = millis();
  String response = "";
  
  while (millis() - start < timeout) {
    while (gsmSerial.available()) {
      char c = gsmSerial.read();
      response += c;
    }
    if (response.indexOf("OK") != -1 || 
        response.indexOf("ERROR") != -1) break;
  }
  
  if (response.length() > 0) {
    Serial.print("<<< ");
    Serial.println(response);
  } else {
    Serial.println("<<< [NO RESPONSE]");
  }
  delay(200);
}

void setup() {
  delay(1000);
  Serial.begin(115200);
  delay(5000);
  pinMode(INPUT, OUTPUT);
  digitalWrite(INPUT,HIGH);
  // Try common baud rates automatically
  int bauds[] = {9600, 115200, 57600, 38400, 19200};
  bool found = false;

  for (int b : bauds) 
  {
    gsmSerial.begin(b, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);
    delay(500);
    gsmSerial.println("AT");
    delay(500);
    String resp = "";
    while (gsmSerial.available()) resp += (char)gsmSerial.read();
    if (resp.indexOf("OK") != -1) {
      Serial.print("✅ Found baud rate: ");
      Serial.println(b);
      found = true;
      break;
    }
    Serial.print("❌ Not: ");
    Serial.println(b);
    gsmSerial.end();
  }

  if (!found) Serial.println("⚠️ No response at any baud rate");
    delay(2000);
    
    Serial.println("=== A7672G AT Tester ===");
    Serial.println("Waiting for module to boot...");
    delay(3000);

    // Basic checks
    sendAT("AT");                  // Basic handshake
    sendAT("ATE0");                // Turn off echo
    sendAT("AT+CPIN?");            // SIM card status
    sendAT("AT+CSQ");              // Signal strength
    sendAT("AT+CREG?");            // Network registration
    sendAT("AT+COPS?");            // Operator name
    sendAT("AT+CGDCONT?");         // PDP context
    sendAT("AT+CGSN");             // IMEI
    sendAT("AT+CGMR");             // Firmware version

    Serial.println("\n=== Type AT commands in Serial Monitor ===");
}

void loop() {
  // Pass-through: Serial Monitor ↔ GSM module
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd.length() > 0) {
      sendAT(cmd.c_str(), 5000);
    }
  }

  // Print any unsolicited messages from module
  while (gsmSerial.available()) {
    Serial.write(gsmSerial.read());
  }
}