# AC-Current-Monitoring-System
IoT-based AC Current Monitoring System using SCT sensors, ESP32, ADS1115, MQTT, HTTP, GSM, and multi-channel current sensing.

# AC Current Monitoring System

An IoT-based AC Current Monitoring System developed using ESP32, ADS1115, MQTT, HTTP, and GSM communication for real-time monitoring and transmission of AC current data.

---

# 📌 Overview

This project is designed to monitor AC current from single and multiple channels using ESP32 and ADS1115 ADC modules. The collected data can be transmitted over MQTT, HTTP, and GSM networks for remote monitoring applications.

The system also supports SPIFFS-based data buffering to prevent data loss during communication failures.

---

# 🚀 Features

- Real-time AC current monitoring
- Single-channel and multi-channel support
- MQTT communication
- HTTP data transmission
- GSM-based internet communication
- ADS1115 high-resolution ADC integration
- SPIFFS data buffering
- I2C device scanning utility
- ESP32-based implementation
- Modular and scalable architecture

---

# 🛠 Hardware Components

- ESP32 Development Board
- ADS1115 ADC Module
- AC Current Sensors
- A7672G GSM Module
- Relay Module
- Power Supply Circuit
- Custom PCB

---

# 💻 Software & Technologies Used

- Arduino IDE
- Embedded C/C++
- MQTT Protocol
- HTTP APIs
- SPIFFS File System
- I2C Communication

---

# 📂 Project Structure

```text
AC_CURRENT_MONITORING_SYSTEM/
│
├── A7672G_ESP32_AT_TESTING
├── AC_CURRECT_ADS_MQTT
├── AC_CURRENT_MEASURE_ADS
├── AC_CURRENT_SENSOR_4CH_TESTING
├── AC_CURRENT_SENSOR_ADC_CHANNEL_READING
├── AC_CURRENT_SENSOR_HTTP
├── AC_CURRENT_SENSOR_HTTP_GSM_BUFFER
├── AC_CURRENT_SENSOR_I2C_SCAN
├── AC_CURRENT_SENSOR_MQTT_1CH
├── AC_CURRENT_SENSOR_MQTT_2CH
├── AC_CURRENT_SENSOR_MQTT_4CH
├── AC_CURRENT_WITH_ESP_ADS
├── GSM_HTTP_TEST
└── SPIFFS_BUFFER_CLEARING
```

---

# ⚙️ Working Principle

1. AC current sensors detect current flow.
2. ADS1115 converts analog signals into digital values.
3. ESP32 processes the sensor data.
4. Data is transmitted using:
   - MQTT
   - HTTP
   - GSM Network
5. SPIFFS stores buffered data when network connectivity is unavailable.

---

# 📡 Communication Methods

## MQTT
Used for lightweight real-time cloud communication.

## HTTP
Used for sending current data to web servers and APIs.

## GSM (A7672G)
Provides internet connectivity where WiFi is unavailable.

---

# 📊 Supported Functionalities

- Current monitoring
- Multi-channel sensing
- Remote data transmission
- Data buffering
- ADC testing
- GSM AT command testing
- I2C scanning
- HTTP communication
- MQTT communication

---

# 📷 Hardware Images

> Add hardware setup images inside the `Images/` folder and update paths below.

```markdown
![Hardware Setup](Images/Hardware_Setup.jpg)
![Prototype](Images/Prototype.jpg)
```

---

# 🔌 PCB Design

> Add PCB images and schematic files inside the `PCB_Designs/` folder.

```markdown
![PCB Top](PCB_Designs/PCB_TOP.png)
![PCB Bottom](PCB_Designs/PCB_BOTTOM.png)
```

---

# 🎥 Demo Video

Add your demo video link below:

```text
https://your-demo-video-link.com
```

---

# 📚 Libraries Used

- WiFi.h
- Wire.h
- PubSubClient.h
- HTTPClient.h
- SPIFFS.h
- TinyGSM.h
- Adafruit_ADS1X15.h
- ArduinoJson.h

---

# 🔮 Future Improvements

- Mobile application integration
- Cloud dashboard visualization
- AI-based anomaly detection
- Power consumption analytics
- Overcurrent alert notifications
- Energy usage tracking

---

# 🏭 Applications

- Industrial current monitoring
- Smart energy systems
- IoT-based monitoring
- Remote equipment supervision
- Smart factories
- Electrical safety systems

---

# 👨‍💻 Author

**Rutu Mistry**  
Electronics & Communication Engineering  
Dharmsinh Desai University

---

# 📄 License

This project is licensed under the MIT License.

---

# ⭐ Support

If you found this project useful, consider giving it a ⭐ on GitHub.
