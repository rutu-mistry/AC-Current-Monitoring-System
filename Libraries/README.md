Required Arduino libraries for this project.

Install via Arduino Library Manager:

| Library      | Author          | Version Tested | Purpose                              |
|--------------|-----------------|----------------|--------------------------------------|
| ADS1X15      | Rob Tillaart    | 0.3.x          | ADS1115 ADC driver                   |
| PubSubClient | Nick O'Leary    | 2.8.x          | MQTT client                          |
| ArduinoJson  | Benoit Blanchon | 6.x            | JSON serialization for HTTP payloads |

Built-in (ESP32 Core — no install needed):

| Library    | Purpose                                |
|------------|----------------------------------------|
| SPIFFS     | Offline data buffering in flash memory |
| WiFi       | WiFi connectivity                      |
| HTTPClient | HTTP POST requests                     |

Install Instructions:

1. Open Arduino IDE
2. Go to **Sketch → Include Library → Manage Libraries**
3. Search and install each library listed above
4. Verify board package: **esp32 by Espressif** (version 2.x recommended)

⚠️ If you update library versions after the project was developed, check for API changes — especially in 'ADS1X15' (the read method signatures changed between versions).
