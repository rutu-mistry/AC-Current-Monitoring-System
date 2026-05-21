#include <Wire.h>

void setup() {
  Serial.begin(115200);
  delay(2000);

  Wire.begin(8,9);   // SDA, SCL from your schematic
  Serial.println("I2C Scanner Started");
}

void loop() {
  byte error, address;
  int count = 0;

  Serial.println("Scanning I2C bus...");

  for (address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    error = Wire.endTransmission();

    if (error == 0) {
      Serial.print("Device found at 0x");
      if (address < 16) Serial.print("0");
      Serial.println(address, HEX);
      count++;
    }
  }

  if (count == 0) {
    Serial.println("No I2C devices found");
  } else {
    Serial.println("Scan complete");
  }

  delay(3000);
}