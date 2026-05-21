# ⚡ AC Current Monitoring System

A 4-channel AC current monitoring system built on **ESP32 + ADS1115**, with a smart 3-tier connectivity fallback: **WiFi → GSM (LTE) → SPIFFS offline buffer**. Designed and developed by **ThingsLinker**.

---

## 📌 Overview

This system continuously measures AC current on 4 independent channels using non-invasive CT sensors (SCT-013) and the ADS1115 16-bit ADC. Readings are transmitted to a remote server over HTTP. If the primary network fails, the system automatically falls back to cellular (LTE), and if that also fails, data is stored locally in SPIFFS flash and synced when connectivity is restored.

---

## 🔁 Connectivity Logic

```
WiFi available + Internet reachable?
    ✅ YES → Send via WiFi HTTP POST
    ❌ NO  ↓
        GSM/LTE available?
            ✅ YES → Send via GSM HTTP POST (A7672G)
            ❌ NO  ↓
                → Save to SPIFFS offline buffer
                → On next connection restore → sync buffer via HTTP
```

> This ensures **zero data loss** even during prolonged network outages.

---

## 🔧 Hardware

| Component | Description |
|-----------|-------------|
| ESP32-S3 DevKitC-1 | Main microcontroller with WiFi & BLE |
| ADS1115 | 16-bit I2C ADC (4-channel differential input) |
| SCT-013-000 | Non-invasive AC current transformer (0–100A / 50mA) |
| SCT-013-030 | Non-invasive AC current transformer (0–30A / 1V) |
| A7672G | LTE Cat-1 GSM module via AT commands |
| Custom PCB | ThingsLinker 4-channel AC monitoring board |

---

## 📂 Firmware Modules

All `.ino` files are located in the `Firmware/` folder.

| File | Description |
|------|-------------|
| `A7672G_ESP32_AT_TESTING.ino` | AT command validation for the LTE module |
| `AC_CURRECT_ADS_MQTT.ino` | ADS1115-based current reading with MQTT publish |
| `AC_CURRENT_MEASURE_ADS.ino` | Core AC RMS measurement logic using ADS1115 |
| `AC_CURRENT_SENSOR_4CH_TESTING.ino` | 4-channel sensor bring-up and validation |
| `AC_CURRENT_SENSOR_ADC_CHANNEL_READING.ino` | Raw ADC channel read test (debug utility) |
| `AC_CURRENT_SENSOR_HTTP.ino` | HTTP POST data transmission over WiFi |
| `AC_CURRENT_SENSOR_HTTP_GSM_BUFFER.ino` | Full system: WiFi → GSM → SPIFFS fallback |
| `AC_CURRENT_SENSOR_I2C_SCAN.ino` | I2C bus scanner — confirm ADS1115 address |
| `AC_CURRENT_SENSOR_MQTT_1CH.ino` | Single channel MQTT monitoring |
| `AC_CURRENT_SENSOR_MQTT_2CH.ino` | Dual channel MQTT monitoring |
| `AC_CURRENT_SENSOR_MQTT_4CH.ino` | 4-channel MQTT monitoring |
| `AC_CURRENT_WITH_ESP_ADS.ino` | Combined ESP32 internal ADC + ADS1115 |
| `GSM_HTTP_TEST.ino` | Standalone GSM HTTP connectivity test |
| `SPIFFS_BUFFER_CLEARING.ino` | Utility to wipe stored offline buffer from flash |

> **Recommended starting point:** `AC_CURRENT_SENSOR_HTTP_GSM_BUFFER.ino` — this is the full production firmware.

---

## 🗂️ Repository Structure

```
AC_CURRENT_MONITORING_SYSTEM/
│
├── README.md
├── LICENSE
│
├── Firmware/
│   ├── AC_CURRENT_SENSOR_HTTP_GSM_BUFFER.ino   ← main production firmware
│   ├── AC_CURRENT_SENSOR_MQTT_4CH.ino
│   ├── ... (other .ino files)
│
├── Hardware/
│   ├── Components for Testing/
│   │   ├── ADS1115-Analog-to-Digital-Converter-Module.webp
│   │   ├── SCT013_000_100A-50mA.jpg
│   │   ├── SCT013_030_30A-1V.avif
│   │   ├── esp32-S3-DevKitC-1.webp
│   │   └── sim-a7672g-4g-2g-lte-development-board.webp
│   └── Schematic/
│       └── AC_CURRENT_SYSTEM_SCH.png
│
├── Images/
│   ├── ACMS_Final_Product.jpeg
│   ├── ACMS_Setup.jpeg
│   └── AC_CURRENT_MONITORING_SYSTEM_PCB.jpeg
│
├── Libraries/
│   └── (required Arduino libraries)
│
└── Videos/
    └── (demo and setup videos)
```

---

## ⚙️ Getting Started

### Prerequisites

- [Arduino IDE 2.x](https://www.arduino.cc/en/software) or [PlatformIO](https://platformio.org/)
- ESP32 board package installed
  ```
  https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
  ```

### Required Libraries

Install via Arduino Library Manager:

| Library | Purpose |
|---------|---------|
| `ADS1X15` by Rob Tillaart | ADS1115 ADC driver |
| `PubSubClient` by Nick O'Leary | MQTT client |
| `ArduinoJson` by Benoit Blanchon | JSON serialization |
| `SPIFFS` (built-in ESP32) | Offline data buffering |

### Hardware Wiring (ADS1115 ↔ ESP32)

| ADS1115 | ESP32 |
|---------|-------|
| VCC | 3.3V |
| GND | GND |
| SDA | GPIO 8 |
| SCL | GPIO 9 |
| ADDR | GND (I2C address: 0x48) |

> CT sensors connect to ADS1115 differential input channels (A0–A3). Each channel requires a burden resistor and bias voltage divider — refer to `Hardware/Schematic/AC_CURRENT_SYSTEM_SCH.png`.

### Flash the Firmware

1. Open `Firmware/AC_CURRENT_SENSOR_HTTP_GSM_BUFFER.ino` in Arduino IDE
2. Select board: **ESP32S3 Dev Module**
3. Configure your credentials in the firmware:
   ```cpp
   const char* ssid     = "YOUR_WIFI_SSID";
   const char* password = "YOUR_WIFI_PASSWORD";
   const char* serverURL = "http://your-server.com/api/data";
   ```
4. Set baud rate to **115200**, upload, and open Serial Monitor

---

## 📸 PCB & Setup

| Final Product | PCB Top View | Setup |
|:---:|:---:|:---:|
| ![Final Product](Images/ACMS_Final_Product.jpeg) | ![PCB](Images/AC_CURRENT_MONITORING_SYSTEM_PCB.jpeg) | ![Setup](Images/ACMS_Setup.jpeg) |

---

## 📐 Schematic

![Schematic](Hardware/Schematic/AC_CURRENT_SYSTEM_SCH.png)

---

## 🏢 About

Developed by **ThingsLinker** — embedded IoT hardware and firmware solutions.

---

## 📄 License

See [LICENSE](LICENSE) for terms of use.
