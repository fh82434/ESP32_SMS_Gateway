#include <WiFi.h>
#include <WebServer.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include <time.h>

// --- Display-Einstellungen (128x64 Pixel, I2C Adresse 0x3C) ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SH1106G display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// --- Taster & Bildschirmschoner ---
#define BUTTON_PIN 4                         // Taster zwischen GPIO 4 und GND
const unsigned long displayTimeout = 30000;  // Display schaltet nach 30 Sek. ab
unsigned long lastActivityTime = 0;
bool isDisplayOn = true;

// --- WLAN-Einstellungen (Nur 2,4 GHz! Primär & Fallback) ---
const char* ssid1     = "SSID1";
const char* password1 = "PASSWORD1";

const char* ssid2     = "Schwach";
const char* password2 = "PASSWORD2";

int activeWifiIndex = 0; // 1 = Primär, 2 = Fallback, 0 = Getrennt
unsigned long lastPrimaryCheckTime = 0;
const unsigned long primaryCheckInterval = 300000; // Alle 5 Min. prüfen, ob Primär-WLAN wieder da ist

// --- NTP-Zeitserver Einstellungen ---
const char* ntp_server1  = "pool.ntp.org";
const char* ntp_server2  = "time.nist.gov";
const char* ntp_timezone = "CET-1CEST,M3.5.0,M10.5.0/3"; // Mitteleuropäische Zeit inkl. Sommer-/Winterzeit

// --- API-Sicherheit ---
const char* api_key = "80a463990de892ca61b10e039209f4df"; // Hier deinen eigenen API-Key eintragen!

// --- MQTT-Einstellungen ---
const char* mqtt_server    = "192.168.3.130";      // IP deines MQTT-Servers
const int   mqtt_port      = 1883;
const char* mqtt_user      = "MQTTUSER";           // Leer lassen "", falls nicht nötig
const char* mqtt_pass      = "MQTTPASSWORD";
const char* mqtt_client_id = "ESP32-SMS-Gateway";  // Feste Client-ID (OID)

// Basis-Topics
const char* topic_status      = "gateway/sms/status";
const char* topic_telemetry   = "gateway/sms/telemetry";

// Eingehende SMS (getrennte Objekte)
const char* topic_in_number   = "gateway/sms/in/number";
const char* topic_in_text     = "gateway/sms/in/text";
const char* topic_in_datetime = "gateway/sms/in/datetime";
const char* topic_in_date     = "gateway/sms/in/date";
const char* topic_in_time     = "gateway/sms/in/time";

// Ausgehende SMS (getrennte Objekte)
const char* topic_out_number  = "gateway/sms/out/number";
const char* topic_out_text    = "gateway/sms/out/text";
const char* topic_out_send    = "gateway/sms/out/send";

// --- Hardware-Pins (ESP32 Serial2) ---
#define SIM_RX 16 // Verbinden mit SIM800L TXD
#define SIM_TX 17 // Verbinden mit SIM800L RXD

WiFiClient espClient;
PubSubClient mqtt(espClient);
WebServer server(80);
HardwareSerial sim800(2);

const char* headerKeys[] = {"X-API-Key"};
const size_t headerKeysCount = 1;

String serialBuffer = "";
unsigned long lastTelemetryTime = 0;
const unsigned long telemetryInterval = 30000;
bool mqttTopicsInitialized = false;

// Zwischenspeicher für getrennten MQTT-SMS-Versand
String pendingOutNumber = "";
String pendingOutText   = "";

// Status-Variablen
int gsmRssiRaw = 99;
int gsmRssiDbm = -113;
String gsmQuality = "Suche...";
String gsmOperator = "Suche Netz...";
String lastAction = "Bereit";
int smsInCount = 0;
int smsOutCount = 0;

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  
  if (!display.begin(0x3C, true)) {
    Serial.println("SH1106 Display nicht gefunden!");
  }
  display.clearDisplay();
  display.setTextColor(SH110X_WHITE);
  showBootScreen("Starte SIM800L...");

  sim800.begin(9600, SERIAL_8N1, SIM_RX, SIM_TX);
  delay(3000);
  initSIM800();

  showBootScreen("Verbinde WLAN...");
  setupWiFi();

  // NTP-Zeit synchronisieren
  configTzTime(ntp_timezone, ntp_server1, ntp_server2);
  Serial.println("NTP-Zeitserver konfiguriert.");

  // Web-UI & REST-API Routen einrichten
  server.collectHeaders(headerKeys, headerKeysCount);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/send", HTTP_POST, handleWebSend);
  server.on("/api/sms", HTTP_ANY, handleApiSms);
  server.begin();
  Serial.println("Webserver & API gestartet unter: http://" + WiFi.localIP().toString());

  mqtt.setServer(mqtt_server, mqtt_port);
  mqtt.setBufferSize(1024);
  mqtt.setCallback(mqttCallback);
  
  wakeDisplay();
}

void loop() {
  // 1. Taster abfragen
  if (digitalRead(BUTTON_PIN) == LOW) {
    delay(50);
    if (digitalRead(BUTTON_PIN) == LOW) {
      wakeDisplay();
      while (digitalRead(BUTTON_PIN) == LOW) {
        delay(10);
      }
    }
  }

  // 2. Bildschirmschoner prüfen
  if (isDisplayOn && (millis() - lastActivityTime > displayTimeout)) {
    sleepDisplay();
  }

  // 3. WLAN überwachen & ggf. von Fallback zurück auf Primär wechseln
  if (WiFi.status() != WL_CONNECTED) {
    activeWifiIndex = 0;
    setupWiFi();
  } else if (activeWifiIndex == 2 && (millis() - lastPrimaryCheckTime > primaryCheckInterval)) {
    lastPrimaryCheckTime = millis();
    checkAndSwitchToPrimaryWiFi();
  }

  // 4. Webserver & MQTT bearbeiten
  server.handleClient();

  if (!mqtt.connected()) {
    reconnectMQTT();
  }
  mqtt.loop();

  // 5. Eingehende Daten vom SIM800L lesen
  while (sim800.available()) {
    char c = sim800.read();
    serialBuffer += c;
    if (c == '\n') {
      processSIMLine(serialBuffer);
      serialBuffer = "";
    }
  }

  // 6. Regelmäßig Signalstärke & Provider abfragen
  if (millis() - lastTelemetryTime > telemetryInterval) {
    lastTelemetryTime = millis();
    requestSimStatus();
  }
}

// =========================================================================
// NTP ZEIT-HILFSFUNKTIONEN
// =========================================================================

void getFormattedNtpTime(String &dateStr, String &timeStr, String &dateTimeStr) {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 100)) {
    dateStr     = "1970-01-01";
    timeStr     = "00:00:00";
    dateTimeStr = "1970-01-01 00:00:00";
    return;
  }
  char bufDate[16];
  char bufTime[16];
  char bufDateTime[28];

  strftime(bufDate, sizeof(bufDate), "%Y-%m-%d", &timeinfo);
  strftime(bufTime, sizeof(bufTime), "%H:%M:%S", &timeinfo);
  strftime(bufDateTime, sizeof(bufDateTime), "%Y-%m-%d %H:%M:%S", &timeinfo);

  dateStr     = String(bufDate);
  timeStr     = String(bufTime);
  dateTimeStr = String(bufDateTime);
}

// =========================================================================
// WLAN CLIENT LOGIK (PRIMÄR & FALLBACK)
// =========================================================================

bool connectToSingleWiFi(const char* targetSsid, const char* targetPass, int timeoutSeconds) {
  if (strlen(targetSsid) == 0) return false;

  Serial.print("Versuche WLAN: ");
  Serial.println(targetSsid);

  WiFi.disconnect(true);
  delay(100);
  WiFi.mode(WIFI_STA);
  WiFi.begin(targetSsid, targetPass);

  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - startAttempt < (unsigned long)timeoutSeconds * 1000)) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Verbunden mit " + String(targetSsid) + " | IP: " + WiFi.localIP().toString());
    return true;
  }
  return false;
}

void setupWiFi() {
  if (connectToSingleWiFi(ssid1, password1, 15)) {
    activeWifiIndex = 1;
    updateDisplay();
    return;
  }

  Serial.println("Primaeres WLAN nicht erreichbar. Wechsle auf Fallback...");
  if (connectToSingleWiFi(ssid2, password2, 15)) {
    activeWifiIndex = 2;
    lastPrimaryCheckTime = millis();
    updateDisplay();
    return;
  }

  activeWifiIndex = 0;
  Serial.println("Keines der beiden WLANs erreichbar!");
}

void checkAndSwitchToPrimaryWiFi() {
  Serial.println("Pruefe ob primaeres WLAN wieder verfuegbar ist...");
  int n = WiFi.scanNetworks();
  bool primaryFound = false;

  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == String(ssid1)) {
      primaryFound = true;
      break;
    }
  }
  WiFi.scanDelete();

  if (primaryFound) {
    Serial.println("Primaeres WLAN gefunden! Wechsle zurueck...");
    mqtt.disconnect();
    setupWiFi();
  }
}

// =========================================================================
// REST-API ENDPOINT FÜR CURL (/api/sms) MIT API-KEY-PRÜFUNG
// =========================================================================

void handleApiSms() {
  String providedKey = "";

  if (server.hasHeader("X-API-Key")) {
    providedKey = server.header("X-API-Key");
  } else if (server.hasArg("key")) {
    providedKey = server.arg("key");
  }

  if (strlen(api_key) > 0 && providedKey != String(api_key)) {
    server.send(401, "application/json", "{\"status\":\"error\",\"message\":\"Ungueltiger oder fehlender API-Key\"}");
    return;
  }

  String nummer = "";
  String text = "";

  if (server.hasArg("plain") && server.arg("plain").startsWith("{")) {
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, server.arg("plain"));
    if (error) {
      server.send(400, "application/json", "{\"status\":\"error\",\"message\":\"Ungueltiges JSON\"}");
      return;
    }
    if (doc["nummer"].is<const char*>()) nummer = doc["nummer"].as<String>();
    if (doc["text"].is<const char*>())   text   = doc["text"].as<String>();
  } else {
    if (server.hasArg("nummer")) nummer = server.arg("nummer");
    if (server.hasArg("text"))   text   = server.arg("text");
  }

  nummer.trim();
  text.trim();

  if (nummer.length() == 0 || text.length() == 0) {
    server.send(400, "application/json", "{\"status\":\"error\",\"message\":\"Parameter 'nummer' oder 'text' fehlt\"}");
    return;
  }

  lastAction = "API-SMS...";
  wakeDisplay();
  sendSMS(nummer, text);
  smsOutCount++;
  lastAction = "Gesendet";
  updateDisplay();

  JsonDocument resp;
  resp["status"] = "ok";
  resp["empfaenger"] = nummer;
  resp["nachricht"] = "SMS versendet";

  String jsonResponse;
  serializeJson(resp, jsonResponse);
  server.send(200, "application/json", jsonResponse);
}

// =========================================================================
// WEB-INTERFACE (HTML & Formular-Verarbeitung)
// =========================================================================

String buildWebPage(String alertMsg = "") {
  String dateStr, timeStr, dateTimeStr;
  getFormattedNtpTime(dateStr, timeStr, dateTimeStr);

  String html = "<!DOCTYPE html><html lang='de'><head><meta charset='UTF-8'>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<title>ESP32 SMS Gateway</title>";
  html += "<style>";
  html += "body{font-family:system-ui,-apple-system,sans-serif;background:#121212;color:#e0e0e0;margin:0;padding:20px;display:flex;justify-content:center;}";
  html += ".card{background:#1e1e1e;padding:24px;border-radius:12px;max-width:420px;width:100%;box-shadow:0 4px 15px rgba(0,0,0,0.4);}";
  html += "h2{margin-top:0;color:#4fc3f7;font-size:1.4rem;}";
  html += ".status{background:#2a2a2a;padding:12px;border-radius:8px;font-size:0.9rem;margin-bottom:20px;line-height:1.6;}";
  html += "label{display:block;margin-bottom:6px;font-weight:600;font-size:0.9rem;}";
  html += "input,textarea{width:100%;box-sizing:border-box;padding:10px;margin-bottom:16px;border:1px solid #444;border-radius:6px;background:#2c2c2c;color:#fff;font-size:1rem;}";
  html += "button{width:100%;padding:12px;background:#0288d1;color:#fff;border:none;border-radius:6px;font-size:1rem;font-weight:bold;cursor:pointer;}";
  html += "button:hover{background:#0277bd;}";
  html += ".alert{background:#1b5e20;color:#c8e6c9;padding:10px;border-radius:6px;margin-bottom:16px;text-align:center;}";
  html += ".counter{text-align:right;font-size:0.8rem;color:#aaa;margin-top:-12px;margin-bottom:16px;}";
  html += ".api-hint{margin-top:20px;padding-top:14px;border-top:1px solid #333;font-size:0.8rem;color:#999;}";
  html += "code{background:#2c2c2c;padding:2px 5px;border-radius:4px;color:#81d4fa;}";
  html += "</style></head><body><div class='card'>";
  html += "<h2>SMS Gateway</h2>";

  if (alertMsg != "") {
    html += "<div class='alert'>" + alertMsg + "</div>";
  }

  String wifiRole = (activeWifiIndex == 1) ? "Prim&auml;r" : ((activeWifiIndex == 2) ? "Fallback" : "Getrennt");

  html += "<div class='status'>";
  html += "<strong>Mobilfunk:</strong> " + gsmOperator + " (" + gsmQuality + ", " + String(gsmRssiDbm) + " dBm)<br>";
  html += "<strong>WLAN:</strong> " + WiFi.SSID() + " [" + wifiRole + "]<br>";
  html += "<strong>MQTT:</strong> " + String(mqtt.connected() ? "Verbunden" : "Getrennt") + "<br>";
  html += "<strong>Systemzeit:</strong> " + dateTimeStr + "<br>";
  html += "<strong>Statistik:</strong> " + String(smsInCount) + " empfangen / " + String(smsOutCount) + " gesendet";
  html += "</div>";

  html += "<form action='/send' method='POST'>";
  html += "<label for='nummer'>Empf&auml;ngernummer</label>";
  html += "<input type='tel' id='nummer' name='nummer' placeholder='+491701234567' required>";
  html += "<label for='text'>Nachricht</label>";
  html += "<textarea id='text' name='text' rows='4' maxlength='160' placeholder='SMS-Text eingeben...' oninput='document.getElementById(\"cnt\").innerText=this.value.length' required></textarea>";
  html += "<div class='counter'><span id='cnt'>0</span> / 160 Zeichen</div>";
  html += "<button type='submit'>SMS jetzt senden</button>";
  html += "</form>";
  html += "<div class='api-hint'>REST-API: <code>POST /api/sms</code> (Header: <code>X-API-Key</code>)</div>";
  html += "</div></body></html>";
  return html;
}

void handleRoot() {
  server.send(200, "text/html", buildWebPage());
}

void handleWebSend() {
  if (server.hasArg("nummer") && server.hasArg("text")) {
    String nummer = server.arg("nummer");
    String text = server.arg("text");
    nummer.trim();
    text.trim();

    if (nummer.length() > 0 && text.length() > 0) {
      lastAction = "Web-SMS...";
      wakeDisplay();
      sendSMS(nummer, text);
      smsOutCount++;
      lastAction = "Gesendet";
      updateDisplay();
      server.send(200, "text/html", buildWebPage("SMS an " + nummer + " wurde versendet!"));
      return;
    }
  }
  server.send(400, "text/html", buildWebPage("Fehler: Bitte Nummer und Text eingeben."));
}

// =========================================================================
// DISPLAY & BILDSCHIRMSCHONER
// =========================================================================

void wakeDisplay() {
  lastActivityTime = millis();
  isDisplayOn = true;
  updateDisplay();
}

void sleepDisplay() {
  isDisplayOn = false;
  display.clearDisplay();
  display.display();
}

void updateDisplay() {
  if (!isDisplayOn) return;

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  String opShort = gsmOperator;
  if (opShort.length() > 14) opShort = opShort.substring(0, 14);
  display.print(opShort);

  drawSignalBars(104, 0, gsmRssiRaw);
  display.drawLine(0, 11, 127, 11, SH110X_WHITE);

  display.setCursor(0, 16);
  display.print("GSM: ");
  display.print(gsmQuality);
  display.print(" (");
  display.print(gsmRssiDbm);
  display.println(")");

  display.setCursor(0, 27);
  display.print("IP: ");
  display.println(WiFi.localIP().toString());

  display.setCursor(0, 39);
  display.print("WLAN:");
  if (WiFi.status() == WL_CONNECTED) {
    display.print("OK[");
    display.print(activeWifiIndex);
    display.print("]");
  } else {
    display.print("ERR");
  }
  display.print(" | MQTT:");
  display.println(mqtt.connected() ? "OK" : "ERR");

  display.drawLine(0, 50, 127, 50, SH110X_WHITE);
  display.setCursor(0, 54);
  display.print("IN:");
  display.print(smsInCount);
  display.print(" OUT:");
  display.print(smsOutCount);
  display.print(" | ");
  display.print(lastAction);

  display.display();
}

void drawSignalBars(int x, int y, int csq) {
  int bars = 0;
  if (csq != 99 && csq > 0) {
    if (csq >= 20) bars = 4;
    else if (csq >= 15) bars = 3;
    else if (csq >= 10) bars = 2;
    else bars = 1;
  }

  for (int i = 0; i < 4; i++) {
    int barHeight = (i + 1) * 2 + 1;
    int barX = x + (i * 6);
    int barY = y + (9 - barHeight);
    if (i < bars) {
      display.fillRect(barX, barY, 4, barHeight, SH110X_WHITE);
    } else {
      display.drawRect(barX, barY, 4, barHeight, SH110X_WHITE);
    }
  }
}

void showBootScreen(String msg) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 15);
  display.println("SMS <-> MQTT Gateway");
  display.drawLine(0, 27, 127, 27, SH110X_WHITE);
  display.setCursor(0, 36);
  display.println(msg);
  display.display();
}

// =========================================================================
// SIM800L & MQTT LOGIK
// =========================================================================

void initSIM800() {
  sendAT("AT", 1000);
  sendAT("AT+CMGF=1", 1000);
  sendAT("AT+CSCS=\"GSM\"", 1000);
  sendAT("AT+CNMI=2,2,0,0,0", 1000);
}

void requestSimStatus() {
  sim800.println("AT+CSQ");
  delay(200);
  sim800.println("AT+COPS?");
}

bool waitingForSmsText = false;
String lastSender = "";

void processSIMLine(String line) {
  line.trim();
  if (line.length() == 0) return;

  if (line.startsWith("+CMT:")) {
    int q1 = line.indexOf('"');
    int q2 = line.indexOf('"', q1 + 1);
    if (q1 != -1 && q2 != -1) {
      lastSender = line.substring(q1 + 1, q2);
      waitingForSmsText = true;
    }
  } 
  else if (waitingForSmsText) {
    waitingForSmsText = false;
    smsInCount++;
    lastAction = "Empf.";
    publishIncomingSMS(lastSender, line);
    wakeDisplay();
  }
  else if (line.startsWith("+CSQ:")) {
    int colonIndex = line.indexOf(':');
    int commaIndex = line.indexOf(',');
    if (colonIndex != -1 && commaIndex != -1) {
      gsmRssiRaw = line.substring(colonIndex + 1, commaIndex).toInt();
      calculateSignalQuality(gsmRssiRaw);
    }
  }
  else if (line.startsWith("+COPS:")) {
    int firstQuote = line.indexOf('"');
    int secondQuote = line.indexOf('"', firstQuote + 1);
    if (firstQuote != -1 && secondQuote != -1) {
      gsmOperator = line.substring(firstQuote + 1, secondQuote);
    } else {
      gsmOperator = "Kein Netz";
    }
    publishTelemetry();
    updateDisplay();
  }
}

void calculateSignalQuality(int csq) {
  if (csq == 99 || csq == 0) {
    gsmRssiDbm = -113;
    gsmQuality = "Kein Netz";
  } else {
    gsmRssiDbm = -113 + (csq * 2);
    if (csq < 10) gsmQuality = "Schwach";
    else if (csq < 15) gsmQuality = "OK";
    else if (csq < 20) gsmQuality = "Gut";
    else gsmQuality = "Sehr gut";
  }
}

void publishTelemetry() {
  JsonDocument doc;
  doc["provider"] = gsmOperator;
  doc["feldstaerke"] = gsmRssiDbm;
  doc["feldstaerke_csq"] = gsmRssiRaw;
  doc["feldstaerke_qualitaet"] = gsmQuality;
  doc["wlan_ssid"] = WiFi.SSID();
  doc["wlan_profil"] = activeWifiIndex;
  doc["wlan_rssi"] = WiFi.RSSI();
  doc["ip_adresse"] = WiFi.localIP().toString();
  doc["sms_in"] = smsInCount;
  doc["sms_out"] = smsOutCount;
  doc["uptime_sek"] = millis() / 1000;

  char jsonBuffer[512];
  serializeJson(doc, jsonBuffer);
  mqtt.publish(topic_telemetry, jsonBuffer, true);
}

void publishIncomingSMS(String sender, String text) {
  String dateStr, timeStr, dateTimeStr;
  getFormattedNtpTime(dateStr, timeStr, dateTimeStr);

  // Getrennte Objekte für Nummer, Text und NTP-Zeitstempel veröffentlichen
  mqtt.publish(topic_in_number, sender.c_str(), true);
  mqtt.loop();
  delay(50);
  mqtt.publish(topic_in_text, text.c_str(), true);
  mqtt.loop();
  delay(50);
  mqtt.publish(topic_in_datetime, dateTimeStr.c_str(), true);
  mqtt.loop();
  delay(50);
  mqtt.publish(topic_in_date, dateStr.c_str(), true);
  mqtt.loop();
  delay(50);
  mqtt.publish(topic_in_time, timeStr.c_str(), true);
}

void publishInitTopic(const char* topic, const char* payload) {
  mqtt.publish(topic, payload, true);
  mqtt.loop();
  delay(100);
}

void initMqttTopicsOnBoot() {
  if (mqttTopicsInitialized) return;
  mqttTopicsInitialized = true;

  Serial.println("Initialisiere alle MQTT-Objekte...");

  // 1. Eingehende SMS-Ordner & Objekte anlegen
  publishInitTopic(topic_in_number, "-");
  publishInitTopic(topic_in_text, "-");
  publishInitTopic(topic_in_datetime, "-");
  publishInitTopic(topic_in_date, "-");
  publishInitTopic(topic_in_time, "-");

  // 2. Ausgehende SMS-Ordner & Objekte anlegen (kein Basis-Objekt gateway/sms/out, damit out ein Ordner bleibt!)
  publishInitTopic(topic_out_number, "-");
  publishInitTopic(topic_out_text, "-");
  publishInitTopic(topic_out_send, "false");

  // 3. Telemetrie anlegen
  publishTelemetry();
  mqtt.loop();
  delay(100);
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String topicStr = String(topic);
  String message;
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  message.trim();

  // 1. Getrenntes Objekt: Zielnummer speichern
  if (topicStr == String(topic_out_number)) {
    if (message != "-") {
      pendingOutNumber = message;
      Serial.println("MQTT Out-Nummer gesetzt: " + pendingOutNumber);
    }
    return;
  }

  // 2. Getrenntes Objekt: SMS-Text speichern
  if (topicStr == String(topic_out_text)) {
    if (message != "-") {
      pendingOutText = message;
      Serial.println("MQTT Out-Text gesetzt: " + pendingOutText);
    }
    return;
  }

  // 3. Getrenntes Objekt: Senden auslösen ("1" oder "true")
  if (topicStr == String(topic_out_send)) {
    if (message == "1" || message.equalsIgnoreCase("true")) {
      if (pendingOutNumber.length() > 0 && pendingOutText.length() > 0) {
        lastAction = "MQTT-SMS...";
        wakeDisplay();
        sendSMS(pendingOutNumber, pendingOutText);
        smsOutCount++;
        lastAction = "Gesendet";
        updateDisplay();
        // Trigger wieder auf "false" zurücksetzen
        mqtt.publish(topic_out_send, "false", true);
      } else {
        Serial.println("MQTT-Send abgebrochen: Nummer oder Text fehlt!");
        mqtt.publish(topic_out_send, "false", true);
      }
    }
    return;
  }
}

void sendSMS(String number, String text) {
  sim800.println("AT+CMGS=\"" + number + "\"");
  delay(500);
  sim800.print(text);
  delay(200);
  sim800.write(26);
  delay(3000);
}

void sendAT(String cmd, int waitMs) {
  sim800.println(cmd);
  delay(waitMs);
  while (sim800.available()) {
    Serial.write(sim800.read());
  }
}

void reconnectMQTT() {
  while (!mqtt.connected() && WiFi.status() == WL_CONNECTED) {
    updateDisplay();
    bool connected;

    // Last Will Testament (LWT) setzt Status bei Verbindungsabbruch auf "false"
    if (strlen(mqtt_user) > 0) {
      connected = mqtt.connect(mqtt_client_id, mqtt_user, mqtt_pass, topic_status, 1, true, "false");
    } else {
      connected = mqtt.connect(mqtt_client_id, topic_status, 1, true, "false");
    }

    if (connected) {
      // Status beim Start zunächst auf schwebend "false" setzen
      mqtt.publish(topic_status, "false", true);
      mqtt.loop();
      delay(100);

      // Getrennte Out-Topics abonnieren
      mqtt.subscribe(topic_out_number);
      mqtt.subscribe(topic_out_text);
      mqtt.subscribe(topic_out_send);

      // Alle Objekte einmalig beim Booten anlegen
      initMqttTopicsOnBoot();

      // Erst nach der kompletten Initialisierung Status auf "true" (Online) schalten
      mqtt.publish(topic_status, "true", true);
      mqtt.loop();

      requestSimStatus();
      updateDisplay();
    } else {
      delay(5000);
    }
  }
}
