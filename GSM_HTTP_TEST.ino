#include <HardwareSerial.h>

#define GSM_RX_PIN  18
#define GSM_TX_PIN  17
#define GSM_BAUD    115200
#define GSM_PWR_PIN 5

HardwareSerial gsmSerial(1);

String sendAT(const char* cmd, uint32_t timeout = 5000,
              const char* waitFor = "OK") {
    while (gsmSerial.available()) gsmSerial.read();
    Serial.printf(">>> %s\n", cmd);
    gsmSerial.println(cmd);
    String r = "";
    uint32_t start = millis();
    while (millis() - start < timeout) {
        while (gsmSerial.available()) r += (char)gsmSerial.read();
        if (r.indexOf(waitFor) != -1) break;
        if (r.indexOf("ERROR") != -1) break;
    }
    Serial.printf("<<< %s\n\n", r.c_str());
    return r;
}

void waitForModule() {
    Serial.print("Waiting for GSM");
    for (int i = 0; i < 15; i++) {
        delay(1000); Serial.print(".");
        gsmSerial.println("AT");
        delay(300);
        String r = "";
        while (gsmSerial.available()) r += (char)gsmSerial.read();
        if (r.indexOf("OK") != -1) { Serial.println(" Ready!\n"); return; }
    }
    Serial.println(" Timeout!");
}

void setup() {
    Serial.begin(115200);
    delay(1000);
    pinMode(GSM_PWR_PIN, OUTPUT);
    digitalWrite(GSM_PWR_PIN, HIGH);
    delay(3000);
    gsmSerial.begin(GSM_BAUD, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);
    delay(1000);

    Serial.println("=== GSM HTTPS Test — Post SSL Fix ===\n");
    waitForModule();
    sendAT("ATE0");

    // SSL config — TLS 1.3 now supported (client confirmed TLSv1.3)
    sendAT("AT+HTTPTERM", 2000);
    delay(500);
    sendAT("AT+HTTPINIT", 5000);
    sendAT("AT+CSSLCFG=\"sslversion\",0,4", 3000);      // 4 = TLS 1.3
    sendAT("AT+CSSLCFG=\"ignorelocaltime\",0,1", 3000);
    sendAT("AT+CSSLCFG=\"authmode\",0,0", 3000);
    sendAT("AT+CSSLCFG=\"enableSNI\",0,1", 3000);
    sendAT("AT+CSSLCFG=\"ignorecertCN\",0,1", 3000);
    sendAT("AT+HTTPPARA=\"SSLCFG\",0", 3000);
    sendAT("AT+HTTPPARA=\"URL\","
           "\"https://your-server.example.com/api/readings\"", 3000);
    sendAT("AT+HTTPPARA=\"CONTENT\",\"application/json\"", 3000);

    String testJson =
        "{\"machine_id\":\"cnc-001\","
        "\"machine_name\":\"CNC Machine 1\","
        "\"timestamp\":1700000000,"
        "\"rms\":0.007,"
        "\"current_amps\":0.43,"
        "\"machine_state\":\"ON\","
        "\"state\":\"RUNNING\","
        "\"firmware\":\"1.0.2\","
        "\"via\":\"GSM\"}";

    int len = testJson.length();
    String dataCmd = String("AT+HTTPDATA=") + len + ",10000";
    String r = sendAT(dataCmd.c_str(), 5000, "DOWNLOAD");

    if (r.indexOf("DOWNLOAD") != -1) {
        gsmSerial.print(testJson);
        delay(800);
        r = sendAT("AT+HTTPACTION=1", 30000, "+HTTPACTION:");
    }
    sendAT("AT+HTTPTERM", 2000);

    Serial.println("\n========================================");
    if (r.indexOf(",200,") != -1 || r.indexOf(",201,") != -1) {
        Serial.println("✅ GSM HTTPS POST SUCCESS — HTTP 200/201");
        Serial.println("GSM fallback is fully working!");
    } else {
        int idx = r.indexOf("+HTTPACTION: 1,");
        if (idx != -1) {
            String code = r.substring(idx+15, r.indexOf(",", idx+15));
            Serial.printf("❌ Still failing — error code: %s\n",
                code.c_str());
        } else {
            Serial.println("❌ No response received");
        }
    }
    Serial.println("========================================\n");
    Serial.println("Type AT commands below:");
}

void loop() {
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        if (cmd.length() > 0) sendAT(cmd.c_str(), 30000);
    }
    while (gsmSerial.available()) Serial.write(gsmSerial.read());
}