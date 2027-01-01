# SAANS – System Methodology

## 1. Input – Sensor Unit
- **MQ-7:** Carbon monoxide (CO) sensing.
- **GP2Y1051A:** Particulate matter sensing.
- **BMP280:** Temperature and atmospheric pressure measurement.

## 2. Processing Unit – ESP32
The ESP32 collects sensor readings and performs:
- Sensor data acquisition.
- Signal processing and dust-reading smoothing.
- Project-specific AQI estimation.
- Air-quality status classification.
- Illustrative health-impact estimation.
- Five-reading pollution trend analysis.

## 3. Output and Communication
- **20×4 LCD:** Displays local sensor readings and air-quality status.
- **Wi-Fi:** Provides internet connectivity.
- **ThingSpeak:** Stores sensor readings in the cloud every 30 seconds when connected.
- **Telegram:** Sends periodic summaries and pollution/trend alerts.
- **Serial Monitor:** Displays readings for debugging.

## 4. Operating Sequence
1. Initialize the ESP32, sensors and LCD.
2. Connect to Wi-Fi.
3. Acquire sensor readings every 10 seconds.
4. Process the readings and estimate AQI.
5. Calculate the illustrative health-impact estimate.
6. Classify air quality and analyse trends.
7. Update the LCD and Serial Monitor.
8. Upload readings to ThingSpeak.
9. Send Telegram summaries and alerts.

## 5. Technical Limitations
- Sensor measurements require calibration for accurate concentration estimates.
- AQI is a project-specific estimate, not a certified official EPA AQI.
- Health-impact values are illustrative estimates, not official WHO calculations.
- Local web dashboard and offline data storage are not implemented in the current firmware.
