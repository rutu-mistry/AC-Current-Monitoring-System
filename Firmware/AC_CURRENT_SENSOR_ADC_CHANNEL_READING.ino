#include <Wire.h>
#include <Adafruit_ADS1X15.h>

Adafruit_ADS1115 ads1;
Adafruit_ADS1115 ads2;

void measureChannel(Adafruit_ADS1115 &ads, int ch, const char *label) {
  int16_t minVal = 32767;
  int16_t maxVal = -32768;

  for (int i = 0; i < 500; i++) {
    int16_t v = ads.readADC_SingleEnded(ch);
    if (v < minVal) minVal = v;
    if (v > maxVal) maxVal = v;
  }

  Serial.print(label);
  Serial.print(" Min: ");
  Serial.print(minVal);
  Serial.print(" Max: ");
  Serial.print(maxVal);
  Serial.print(" P-P: ");
  Serial.println(maxVal - minVal);
}

void setup() {
  Serial.begin(115200);
  delay(2000);

  Wire.begin(8, 9);

  if (!ads1.begin(0x48, &Wire)) {
    Serial.println("ADS 0x48 not found");
    while (1);
  }

  if (!ads2.begin(0x49, &Wire)) {
    Serial.println("ADS 0x49 not found");
    while (1);
  }

  Serial.println("ADS current sensor variation test");
}

void loop() {
  Serial.println("---- ADS 0x48 ----");
  measureChannel(ads1, 0, "AIN0");
  measureChannel(ads1, 1, "AIN1");
  measureChannel(ads1, 2, "AIN2");
  measureChannel(ads1, 3, "AIN3");

  Serial.println("---- ADS 0x49 ----");
  measureChannel(ads2, 0, "AIN0");
  measureChannel(ads2, 1, "AIN1");
  measureChannel(ads2, 2, "AIN2");
  measureChannel(ads2, 3, "AIN3");

  Serial.println("-------------------");
  delay(2000);
}