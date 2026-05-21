// CT Channel Identification Test
// Connect all 4 CTs to machines and watch which channels show P-P > 100
// Run this WHILE machines are ON

#include <Wire.h>
#include <Adafruit_ADS1X15.h>

Adafruit_ADS1115 ads48;
Adafruit_ADS1115 ads49;

#define SAMPLE_COUNT 500

void measureChannel(Adafruit_ADS1115 &ads, int ch, const char* label) {
    int16_t minVal =  32767;
    int16_t maxVal = -32768;
    float   sumSq  = 0;
    float   mean   = 0;

    // First pass: mean
    float samples[SAMPLE_COUNT];
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        samples[i] = ads.computeVolts(ads.readADC_SingleEnded(ch));
        mean += samples[i];
    }
    mean /= SAMPLE_COUNT;

    // Second pass: RMS
    for (int i = 0; i < SAMPLE_COUNT; i++) {
        float c = samples[i] - mean;
        sumSq += c * c;
    }
    float rms     = sqrt(sumSq / SAMPLE_COUNT);
    float current = (rms / 33.0f) * 2000.0f;

    int16_t rawMin = ads.readADC_SingleEnded(ch);
    int16_t rawMax = rawMin;
    for (int i = 0; i < 200; i++) {
        int16_t v = ads.readADC_SingleEnded(ch);
        if (v < rawMin) rawMin = v;
        if (v > rawMax) rawMax = v;
    }

    Serial.printf("  %s: P-P=%4d | RMS=%.5fV | Current=%.3fA  %s\n",
        label,
        rawMax - rawMin,
        rms,
        current,
        current > 0.30f ? "  ← CT ACTIVE" :
        current > 0.10f ? "  ← idle/noise" : "");
}

void setup() {
    Serial.begin(115200);
    delay(2000);
    Wire.begin(8, 9);

    if (!ads48.begin(0x48)) { Serial.println("0x48 not found!"); while(1); }
    if (!ads49.begin(0x49)) { Serial.println("0x49 not found!"); while(1); }

    ads48.setGain(GAIN_ONE);
    ads48.setDataRate(RATE_ADS1115_860SPS);
    ads49.setGain(GAIN_ONE);
    ads49.setDataRate(RATE_ADS1115_860SPS);

    Serial.println("\n=== CT Channel Identification ===");
    Serial.println("Connect all CT sensors to running machines");
    Serial.println("Channels with Current > 0.30A have a CT connected\n");
}

void loop() {
    Serial.println("──────────────────────────────────────────────────");
    Serial.println("ADS @ 0x48:");
    measureChannel(ads48, 0, "AIN0");
    measureChannel(ads48, 1, "AIN1");
    measureChannel(ads48, 2, "AIN2");
    measureChannel(ads48, 3, "AIN3");

    Serial.println("ADS @ 0x49:");
    measureChannel(ads49, 0, "AIN0");
    measureChannel(ads49, 1, "AIN1");
    measureChannel(ads49, 2, "AIN2");
    measureChannel(ads49, 3, "AIN3");
    Serial.println();
    delay(3000);
}