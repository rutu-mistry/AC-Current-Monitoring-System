#include <Wire.h>
#include <Adafruit_ADS1X15.h>

Adafruit_ADS1115 ads;

#define SDA_PIN 8
#define SCL_PIN 9

const float ADC_LSB = 0.0000625;   // GAIN_TWO
const float CT_RATIO = 30.0;      // 30A per 1V

void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);

  if (!ads.begin()) {
    Serial.println("ADS1115 not found!");
    while (1);
  }

  ads.setGain(GAIN_TWO);

  Serial.println("System Ready...");
}

float getCurrentRMS() {

  float sum = 0;
  int samples = 0;
  unsigned long startTime = millis();

  while (millis() - startTime < 1000) {

    int16_t adc_raw = ads.readADC_Differential_0_1();

    float voltage = adc_raw * 0.0000625;

    float current = voltage * 30.0;

    sum += current * current;
    samples++;
  }

  return sqrt(sum / samples);
}

void loop() {
  float Irms = getCurrentRMS();

  Serial.print("Irms: ");
  Serial.print(Irms, 3);
  Serial.println(" A");
//Serial.println(ads.readADC_Differential_0_1());
//delay(200);
  delay(1000);
}