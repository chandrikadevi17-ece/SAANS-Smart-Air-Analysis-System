# SAANS – Smart Air ANalysis System

An ESP32-based IoT air quality monitor that measures carbon monoxide, particulate matter, temperature and pressure, then shows the readings locally, logs them to the cloud and sends alerts.

## Features
- Live readings on a 20x4 I2C LCD
- Web dashboard hosted on the ESP32
- Data logging with ThingSpeak
- Alerts through a Telegram bot
- US EPA AQI calculation
- Health impact estimate modelled on WHO 2021 guidelines

## Hardware
| Component | Purpose | ESP32 connection |
|---|---|---|
| MQ-7 | Carbon monoxide | GPIO35 (analog) |
| GP2Y1051A05Z | Particulate matter | GPIO34 (analog), GPIO32 (LED control) |
| BMP280 | Temperature and pressure | I2C: GPIO21 (SDA), GPIO22 (SCL) |
| 20x4 LCD | Display | I2C, address 0x27 |

## Software
Arduino IDE with: Adafruit BMP280, hd44780 (Bill Perry), ArduinoJson, AsyncTCP, ESPAsyncWebServer

## Setup
1. Install the ESP32 board package and the libraries above.
2. Copy `secrets.example.h` to `secrets.h` and enter your own credentials.
3. Open `SAANS.ino`, select your ESP32 board and upload.

## Engineering challenges solved
- **Blank LCD:** switched from LiquidCrystal_I2C to hd44780, which detects the I2C address automatically.
- **Dust sensor interface:** moved to analog reading on GPIO34.
- **Cloud logging:** replaced the Firebase client library, which had a regional URL incompatibility, with ThingSpeak.

## Limitations
Readings come from low-cost sensors and are indicative only. This is not a certified safety or medical device.

## Author
Chandrika Devi, B.Tech ECE, Vignan's Institute of Information Technology, Visakhapatnam

## Hardware Prototype

![SAANS Hardware Prototype](docs/docs/hardware%20prototype.webp)

## ThingSpeak Monitoring

![SAANS ThingSpeak Dashboard](docs/docs/hingspeak_dashboard.jpg.webp)

## System Flow Diagram

![SAANS Flow Diagram](docs/docs/flow_digram.png)

