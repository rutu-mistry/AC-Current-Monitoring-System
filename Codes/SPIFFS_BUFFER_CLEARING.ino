#include <SPIFFS.h>

void setup() {
    Serial.begin(115200);
    delay(1000);
    
    Serial.println("Mounting SPIFFS...");
    if (!SPIFFS.begin(true)) {
        Serial.println("SPIFFS mount failed!");
        return;
    }

    // Show current buffer size before clearing
    if (SPIFFS.exists("/offline.dat")) {
        File f = SPIFFS.open("/offline.dat", FILE_READ);
        int size = f.size();
        int records = size / 24; // OfflineRecord = 24 bytes
        f.close();
        Serial.printf("Found offline.dat: %d bytes = %d records\n", size, records);
        
        // Delete the file
        if (SPIFFS.remove("/offline.dat")) {
            Serial.println("✅ offline.dat deleted successfully!");
        } else {
            Serial.println("❌ Failed to delete offline.dat");
        }
    } else {
        Serial.println("No offline.dat found — buffer already empty.");
    }

    // Optional: format entire SPIFFS
    // SPIFFS.format();
    // Serial.println("SPIFFS formatted!");

    Serial.println("Done.");
}

void loop() {}