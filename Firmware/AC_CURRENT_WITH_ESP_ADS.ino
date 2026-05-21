#include <Arduino.h>

#define ADC_PIN 5        // Use any ADC1 pin
#define ADC_RESOLUTION 4095.0
#define VREF 3.3

const float CT_RATIO = 30.0;   // 30A per 1V
const float ADC_OFFSET = 1.65; // Bias voltage

/*void setup() {
  Serial.begin(115200);

  analogReadResolution(12);   // 12-bit ADC
  analogSetAttenuation(ADC_11db);  // Full 0-3.3V range

  Serial.println("ESP32 ADC Current Measurement Ready...");
}

float getCurrentRMS() {

  float sum = 0;
  int samples = 0;
  unsigned long startTime = millis();

  while (millis() - startTime < 1000) {

    int adc_raw = analogRead(ADC_PIN);

    float voltage = (adc_raw / ADC_RESOLUTION) * VREF;

    // Remove DC bias
    float centeredVoltage = voltage - ADC_OFFSET;

    float current = centeredVoltage * CT_RATIO;

    sum += current * current;
    samples++;
  }

  return sqrt(sum / samples);
}*/

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
}

void loop() {
  int val = analogRead(5);
  Serial.println(val);
  delay(500);
}