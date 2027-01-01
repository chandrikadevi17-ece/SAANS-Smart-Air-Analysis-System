// ============================================================
//  SAANS - Smart Air ANalysis System
//  VIIT Visakhapatnam
//  ESP32 + BMP280 + MQ-7 + GP2Y1051A05Z + 20x4 I2C LCD
//  ThingSpeak | Telegram
//
//  LIBRARIES:
//  1. Adafruit BMP280  -> by Adafruit
//  2. hd44780          -> by Bill Perry
//  3. ArduinoJson      -> by Benoit Blanchon
//
//  PINS:
//  MQ-7  analog -> GPIO35
//  GP2Y  AOUT   -> GPIO34
//  GP2Y  LED    -> GPIO32
//  I2C SDA/SCL  -> GPIO21 / GPIO22 (BMP280 and LCD)
//  LCD address  -> 0x27
// ============================================================

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>
#include <ArduinoJson.h>
#include <time.h>

// Wi-Fi, Telegram and ThingSpeak credentials 
#include "secrets.h"

// ── PINS ─────────────────────────────────────────────────────
#define MQ7_PIN        35
#define DUST_AOUT_PIN  34
#define DUST_LED_PIN   32
#define BMP_SDA        21
#define BMP_SCL        22
#define STATUS_LED     2

// ── LCD ──────────────────────────────────────────────────────
#define LCD_ADDR  0x27
#define LCD_COLS  20
#define LCD_ROWS  4

// ── DUST TIMING ──────────────────────────────────────────────
#define DUST_LED_ON_TIME    280
#define DUST_SAMPLING_TIME   40
#define DUST_SLEEP_TIME    9680
#define NO_DUST_VOLTAGE     0.6

// ── THRESHOLDS ───────────────────────────────────────────────
#define CO_ALERT_PPM    50.0
#define DUST_ALERT_UG   75.0
#define AQI_ALERT       100
#define TREND_WINDOW    5

// ── INTERVALS ────────────────────────────────────────────────
#define READ_INTERVAL     10000UL
#define TS_INTERVAL       30000UL
#define TELEGRAM_INTERVAL 300000UL
#define ALERT_COOLDOWN    300000UL
#define LCD_SCROLL_TIME   3000UL

// ── OBJECTS ──────────────────────────────────────────────────
Adafruit_BMP280    bmp;
hd44780_I2Cexp     lcd(LCD_ADDR);
WiFiClientSecure   secureClient;

// ── DATA ─────────────────────────────────────────────────────
struct SensorData {
  float temperature = 0;
  float pressure    = 0;
  float co_ppm      = 0;
  float dust_ugm3   = 0;
  int   aqi         = 0;
  float health_hrs  = 0;
  String status     = "UNKNOWN";
};

SensorData saans;
SensorData trendBuf[TREND_WINDOW];
int  trendIdx  = 0;
bool trendFull = false;
bool wifiReady = false;
int  lcdScreen = 0;

// ── TIMERS ───────────────────────────────────────────────────
unsigned long tRead     = 0;
unsigned long tTS       = 0;
unsigned long tTelegram = 0;
unsigned long tAlert    = 0;
unsigned long tLCD      = 0;

// ── CUSTOM LCD CHARS ─────────────────────────────────────────
byte heartChar[8] = {0x00,0x0A,0x1F,0x1F,0x0E,0x04,0x00,0x00};
byte leafChar[8]  = {0x00,0x02,0x06,0x0E,0x1E,0x0C,0x04,0x00};
byte waveChar[8]  = {0x00,0x00,0x0A,0x15,0x11,0x0A,0x04,0x00};
byte upChar[8]    = {0x04,0x0E,0x1F,0x04,0x04,0x04,0x04,0x00};

// ============================================================
//  SETUP
// ============================================================
void setup() {
  Serial.begin(115200);
  pinMode(STATUS_LED,   OUTPUT);
  pinMode(DUST_LED_PIN, OUTPUT);
  digitalWrite(DUST_LED_PIN, HIGH);
  delay(1000);
  printBanner();

  Wire.begin(BMP_SDA, BMP_SCL);
  initLCD();

  if (!bmp.begin(0x76))
    Serial.println("[BMP280] Not found!");

  lcdStatus("Connecting WiFi...");
  initWiFi();

  configTime(19800, 0, "pool.ntp.org");

  lcdStatus("SAANS Ready! :)");
  delay(1000);

  Serial.println("[SAANS] System ready!");
  sendTelegram("🟢 *SAANS Online!*\nThingSpeak + Telegram + LCD active.");
}

// ============================================================
//  LOOP
// ============================================================
void loop() {
  unsigned long now = millis();

  if (WiFi.status() != WL_CONNECTED) initWiFi();

  if (now - tRead >= READ_INTERVAL) {
    tRead = now;
    readBMP280();
    readMQ7();
    readDustAnalog();
    calculateAQI();
    calculateHealth();
    saans.status = getStatusStr();
    updateTrendBuf();
    checkAlerts();
    printSerial();
  }

  if (now - tTS >= TS_INTERVAL) {
    tTS = now;
    pushThingSpeak();
  }

  if (now - tTelegram >= TELEGRAM_INTERVAL) {
    tTelegram = now;
    sendTelegramSummary();
  }

  if (now - tLCD >= LCD_SCROLL_TIME) {
    tLCD = now;
    lcdScreen = (lcdScreen + 1) % 4;
    updateLCD();
  }
}

// ============================================================
//  SENSORS
// ============================================================
void readBMP280() {
  saans.temperature = bmp.readTemperature();
  saans.pressure    = bmp.readPressure() / 100.0F;
}

void readMQ7() {
  int   raw     = analogRead(MQ7_PIN);
  float voltage = (raw / 4095.0) * 3.3;
  if (voltage <= 0.01) { saans.co_ppm = 0; return; }
  float Ro    = 10.0;
  float Rs    = ((3.3 - voltage) / voltage) * 10.0;
  float ratio = Rs / Ro;
  saans.co_ppm = constrain(99.042 * pow(ratio, -1.518), 0, 1000);
}

void readDustAnalog() {
  digitalWrite(DUST_LED_PIN, LOW);
  delayMicroseconds(DUST_LED_ON_TIME);
  int raw = analogRead(DUST_AOUT_PIN);
  delayMicroseconds(DUST_SAMPLING_TIME);
  digitalWrite(DUST_LED_PIN, HIGH);
  delayMicroseconds(DUST_SLEEP_TIME);

  float voltage = (raw / 4095.0) * 3.3;
  float dust = 0;
  if (voltage > NO_DUST_VOLTAGE)
    dust = (voltage - NO_DUST_VOLTAGE) / 0.005;
  dust = constrain(dust, 0, 1000);
  saans.dust_ugm3 = (saans.dust_ugm3 * 0.7) + (dust * 0.3);
}

// ============================================================
//  AQI
// ============================================================
void calculateAQI() {
  float pm = saans.dust_ugm3;
  int   aqi;
  if      (pm <= 12.0)  aqi = mapAQI(pm, 0.0,   12.0,  0,   50);
  else if (pm <= 35.4)  aqi = mapAQI(pm, 12.1,  35.4,  51,  100);
  else if (pm <= 55.4)  aqi = mapAQI(pm, 35.5,  55.4,  101, 150);
  else if (pm <= 150.4) aqi = mapAQI(pm, 55.5,  150.4, 151, 200);
  else if (pm <= 250.4) aqi = mapAQI(pm, 150.5, 250.4, 201, 300);
  else                  aqi = 301;
  if (saans.co_ppm > 50.4)  aqi = max(aqi, 151);
  if (saans.co_ppm > 100.4) aqi = max(aqi, 201);
  saans.aqi = aqi;
}

int mapAQI(float c, float cLo, float cHi, int aLo, int aHi) {
  return (int)(((float)(aHi - aLo) / (cHi - cLo)) * (c - cLo) + aLo);
}

// ============================================================
//  HEALTH (illustrative estimate from AQI bands)
// ============================================================
void calculateHealth() {
  int aqi = saans.aqi;
  if      (aqi <= 50)  saans.health_hrs = aqi * 0.016;
  else if (aqi <= 100) saans.health_hrs = 0.8  + (aqi - 50)  * 0.038;
  else if (aqi <= 150) saans.health_hrs = 2.7  + (aqi - 100) * 0.08;
  else if (aqi <= 200) saans.health_hrs = 6.7  + (aqi - 150) * 0.11;
  else                 saans.health_hrs = 12.2 + (aqi - 200) * 0.15;
}

String getStatusStr() {
  int a = saans.aqi;
  if (a <= 50)  return "GOOD";
  if (a <= 100) return "MODERATE";
  if (a <= 150) return "SENSITIVE";
  if (a <= 200) return "UNHEALTHY";
  return "HAZARDOUS";
}

// ============================================================
//  TREND
// ============================================================
void updateTrendBuf() {
  trendBuf[trendIdx] = saans;
  trendIdx = (trendIdx + 1) % TREND_WINDOW;
  if (trendIdx == 0) trendFull = true;
}

bool isRising() {
  if (!trendFull) return false;
  for (int i = 1; i < TREND_WINDOW; i++) {
    int prev = (trendIdx - i - 1 + TREND_WINDOW) % TREND_WINDOW;
    int curr = (trendIdx - i     + TREND_WINDOW) % TREND_WINDOW;
    if (trendBuf[curr].aqi <= trendBuf[prev].aqi) return false;
  }
  return true;
}

// ============================================================
//  LCD (hd44780, address 0x27)
// ============================================================
void initLCD() {
  int status = lcd.begin(LCD_COLS, LCD_ROWS);
  if (status) {
    Serial.printf("[LCD] Failed! Error:%d\n", status);
    return;
  }
  lcd.backlight();
  lcd.createChar(0, heartChar);
  lcd.createChar(1, leafChar);
  lcd.createChar(2, waveChar);
  lcd.createChar(3, upChar);

  lcd.clear();
  lcd.setCursor(4, 0); lcd.write((byte)1); lcd.print(" SAANS "); lcd.write((byte)1);
  lcd.setCursor(2, 1); lcd.print("Smart Air Monitor");
  lcd.setCursor(3, 2); lcd.print("VIIT Vizag ECE");
  lcd.setCursor(5, 3); lcd.print("Starting...");
  delay(2000);
  Serial.println("[LCD] OK at 0x27 ✓");
}

void lcdStatus(String msg) {
  lcd.clear();
  lcd.setCursor(0, 0); lcd.write((byte)1); lcd.print(" SAANS "); lcd.write((byte)1);
  lcd.setCursor(0, 1); lcd.print(msg.substring(0, 20));
}

void updateLCD() {
  lcd.clear();
  switch (lcdScreen) {

    case 0: // AQI + Sensors
      lcd.setCursor(0, 0);
      lcd.write((byte)1);
      lcd.print(" AQI:"); lcd.print(saans.aqi);
      lcd.print("       ");
      lcd.write(isRising() ? (byte)3 : (byte)1);
      lcd.setCursor(0, 1);
      lcd.print("Status:"); lcd.print(saans.status.substring(0, 12));
      lcd.setCursor(0, 2);
      lcd.print("CO:"); lcd.print(saans.co_ppm, 1); lcd.print(" ppm       ");
      lcd.setCursor(0, 3);
      lcd.print("PM2.5:"); lcd.print(saans.dust_ugm3, 1); lcd.print(" ug/m3  ");
      break;

    case 1: // Temp + Pressure
      lcd.setCursor(0, 0); lcd.write((byte)2); lcd.print(" BMP280 SENSOR");
      lcd.setCursor(0, 1);
      lcd.print("Temp : "); lcd.print(saans.temperature, 1);
      lcd.print(" "); lcd.print((char)223); lcd.print("C     ");
      lcd.setCursor(0, 2);
      lcd.print("Pres : "); lcd.print(saans.pressure, 1); lcd.print(" hPa  ");
      lcd.setCursor(0, 3);
      lcd.print("WiFi : ");
      lcd.print(WiFi.status() == WL_CONNECTED ? "Connected   " : "Offline     ");
      break;

    case 2: // Health Impact
      lcd.setCursor(0, 0); lcd.write((byte)0); lcd.print(" Health Impact");
      lcd.setCursor(0, 1); lcd.print("Life Lost/Day:      ");
      lcd.setCursor(0, 2); lcd.print(saans.health_hrs, 2); lcd.print(" hrs/day      ");
      lcd.setCursor(0, 3); lcd.print("Estimate only       ");
      break;

    case 3: // System
      lcd.setCursor(0, 0); lcd.write((byte)1); lcd.print(" SAANS System");
      lcd.setCursor(0, 1);
      lcd.print("ThingSpeak: ");
      lcd.print(WiFi.status() == WL_CONNECTED ? "OK  " : "OFF ");
      lcd.setCursor(0, 2);
      lcd.print("RSSI:"); lcd.print(WiFi.RSSI()); lcd.print(" dBm      ");
      lcd.setCursor(0, 3);
      lcd.print("Trend:");
      lcd.print(isRising() ? "RISING! " : "Stable  ");
      break;
  }
}

// ============================================================
//  ALERTS
// ============================================================
void checkAlerts() {
  unsigned long now = millis();
  if (now - tAlert < ALERT_COOLDOWN) return;

  bool danger = (saans.co_ppm > CO_ALERT_PPM ||
                 saans.dust_ugm3 > DUST_ALERT_UG ||
                 saans.aqi > AQI_ALERT);

  if (isRising()) {
    tAlert = now;
    lcd.clear();
    lcd.setCursor(0, 0); lcd.print("!! TREND ALERT !!   ");
    lcd.setCursor(0, 1); lcd.print("AQI Rising Fast!    ");
    lcd.setCursor(0, 2); lcd.print("AQI: "); lcd.print(saans.aqi);
    lcd.setCursor(0, 3); lcd.print("Ventilate NOW!      ");
    delay(3000);
    String msg = "⬆️ *TREND ALERT — SAANS*\n";
    msg += "Air quality *rapidly deteriorating!*\n";
    msg += "AQI: *" + String(saans.aqi) + "* (" + saans.status + ")\n";
    msg += "Act before it worsens.";
    sendTelegram(msg);

  } else if (danger) {
    tAlert = now;
    lcd.clear();
    lcd.setCursor(0, 0); lcd.print("!! AIR  ALERT !!    ");
    lcd.setCursor(0, 1);
    lcd.print("CO:"); lcd.print(saans.co_ppm, 1);
    lcd.print(" PM:"); lcd.print(saans.dust_ugm3, 0);
    lcd.setCursor(0, 2);
    lcd.print("AQI:"); lcd.print(saans.aqi);
    lcd.print(" "); lcd.print(saans.status.substring(0, 9));
    lcd.setCursor(0, 3); lcd.print("Check Ventilation!  ");
    delay(3000);
    sendTelegramAlert();
  }
}

// ============================================================
//  THINGSPEAK
// ============================================================
void pushThingSpeak() {
  if (WiFi.status() != WL_CONNECTED) return;
  HTTPClient http;
  String url = "http://api.thingspeak.com/update?api_key=" + String(TS_API_KEY)
    + "&field1=" + String(saans.co_ppm,      1)
    + "&field2=" + String(saans.dust_ugm3,   1)
    + "&field3=" + String(saans.temperature, 1)
    + "&field4=" + String(saans.pressure,    1)
    + "&field5=" + String(saans.aqi)
    + "&field6=" + String(saans.health_hrs,  2);
  http.begin(url);
  int code = http.GET();
  http.end();
  Serial.println(code > 0 ? "[ThingSpeak] Synced ✓" : "[ThingSpeak] Failed ✗");
}

// ============================================================
//  TELEGRAM
// ============================================================
void sendTelegramAlert() {
  String emoji = saans.aqi > 200 ? "🚨" : "⚠️";
  String msg = emoji + " *SAANS AIR QUALITY ALERT*\n\n";
  msg += "🟤 *CO:* "         + String(saans.co_ppm,      1) + " ppm";
  if (saans.co_ppm > CO_ALERT_PPM)     msg += " ⚠️";
  msg += "\n💨 *PM2.5:* "    + String(saans.dust_ugm3,   1) + " µg/m³";
  if (saans.dust_ugm3 > DUST_ALERT_UG) msg += " ⚠️";
  msg += "\n🌡 *Temp:* "     + String(saans.temperature, 1) + " °C";
  msg += "\n🔵 *Pressure:* " + String(saans.pressure,    1) + " hPa";
  msg += "\n📊 *AQI:* *"     + String(saans.aqi) + "* — " + saans.status;
  msg += "\n *Health Loss:* ~" + String(saans.health_hrs, 1) + " hrs/day";
  msg += "\n📈 *Trend:* "    + String(isRising() ? "⬆️ Rising" : "➡️ Stable");
  sendTelegram(msg);
}

void sendTelegramSummary() {
  String msg = "📋 *SAANS — 5 Min Summary*\n\n";
  msg += "🟤 CO: "           + String(saans.co_ppm,      1) + " ppm\n";
  msg += "💨 PM2.5: "        + String(saans.dust_ugm3,   1) + " µg/m³\n";
  msg += "🌡 Temp: "         + String(saans.temperature, 1) + " °C\n";
  msg += "🔵 Pressure: "     + String(saans.pressure,    1) + " hPa\n";
  msg += "📊 AQI: *"         + String(saans.aqi) + "* — " + saans.status + "\n";
  msg += " Health Loss: *" + String(saans.health_hrs,  1) + " hrs/day*\n";
  msg += "📈 Trend: "        + String(isRising() ? "⬆️ RISING!" : "➡️ Stable") + "\n";
  msg += "📡 ThingSpeak: "   + String(WiFi.status() == WL_CONNECTED ? "Online ✓" : "Offline ✗");
  sendTelegram(msg);
}

void sendTelegram(String message) {
  if (WiFi.status() != WL_CONNECTED) return;
  secureClient.setInsecure();
  HTTPClient http;
  http.begin(secureClient,
    "https://api.telegram.org/bot" + String(TG_BOT_TOKEN) + "/sendMessage");
  http.addHeader("Content-Type", "application/json");
  StaticJsonDocument<1024> doc;
  doc["chat_id"]    = TG_CHAT_ID;
  doc["text"]       = message;
  doc["parse_mode"] = "Markdown";
  String body;
  serializeJson(doc, body);
  int code = http.POST(body);
  http.end();
  Serial.println("[Telegram] HTTP " + String(code));
}

// ============================================================
//  UTILITIES
// ============================================================
void initWiFi() {
  Serial.print("[WiFi] Connecting");
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 40) {
    delay(500); Serial.print("."); tries++;
  }
  if (WiFi.status() == WL_CONNECTED) {
    wifiReady = true;
    Serial.println("\n[WiFi] Connected: " + WiFi.localIP().toString());
  } else {
    wifiReady = false;
    Serial.println("\n[WiFi] Failed");
  }
}

void blinkLED() {
  digitalWrite(STATUS_LED, HIGH); delay(80); digitalWrite(STATUS_LED, LOW);
}

void printBanner() {
  Serial.println("================================");
  Serial.println("  SAANS - Smart Air ANalysis    ");
  Serial.println("  VIIT Visakhapatnam            ");
  Serial.println("  ThingSpeak + Telegram + LCD   ");
  Serial.println("================================");
}

void printSerial() {
  Serial.println("── SAANS READINGS ──────────────");
  Serial.printf("  CO (GPIO35)  : %.1f ppm\n",    saans.co_ppm);
  Serial.printf("  PM2.5(GPIO34): %.1f ug/m3\n",  saans.dust_ugm3);
  Serial.printf("  Temperature  : %.1f C\n",      saans.temperature);
  Serial.printf("  Pressure     : %.1f hPa\n",    saans.pressure);
  Serial.printf("  AQI          : %d\n",          saans.aqi);
  Serial.printf("  Status       : %s\n",          saans.status.c_str());
  Serial.printf("  Health Loss  : %.2f hrs/day\n", saans.health_hrs);
  Serial.printf("  Trend        : %s\n",          isRising() ? "RISING" : "STABLE");
  Serial.printf("  WiFi RSSI    : %d dBm\n",      WiFi.RSSI());
  Serial.printf("  LCD Screen   : %d/4\n",        lcdScreen + 1);
  Serial.println("────────────────────────────────");
}
