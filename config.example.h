#pragma once

// ============================================================================
// ESP32 SMS-to-MQTT Gateway - Configuration Template
// ============================================================================
// Copy this file to 'config.h' and fill in your personal credentials.
// Make sure 'config.h' is listed in your .gitignore so secrets stay private!
// ============================================================================

// --- Primary Wi-Fi (Main Network) ---
const char* ssid1     = "YOUR_PRIMARY_WIFI_SSID";
const char* password1 = "YOUR_PRIMARY_WIFI_PASSWORD";

// --- Secondary Wi-Fi (Failover Backup Network) ---
const char* ssid2     = "YOUR_BACKUP_WIFI_SSID";
const char* password2 = "YOUR_BACKUP_WIFI_PASSWORD";

// --- MQTT Broker Settings ---
const char* mqtt_server   = "192.168.1.100";
const int   mqtt_port     = 1883;
const char* mqtt_user     = "YOUR_MQTT_USERNAME"; // Leave empty "" if not required
const char* mqtt_password = "YOUR_MQTT_PASSWORD"; // Leave empty "" if not required
const char* mqtt_clientId = "ESP32_SMS_Gateway";

// --- MQTT Topics ---
const char* topic_sms_in     = "gateway/sms/in";
const char* topic_sms_out    = "gateway/sms/out";
const char* topic_status     = "gateway/sms/status";
const char* topic_telemetry  = "gateway/sms/telemetry";

// --- REST API Security ---
const char* api_key = "CHANGE_ME_TO_A_SECURE_RANDOM_API_KEY";

// --- Hardware Pin Definitions (Default) ---
#define SIM800_RX_PIN 16  // Connects to SIM800L TXD
#define SIM800_TX_PIN 17  // Connects to SIM800L RXD (via 1k/2k voltage divider)
#define BUTTON_PIN    4   // Wake-up push button (uses INPUT_PULLUP)
#define OLED_SDA_PIN  21  // SH1106 I2C SDA
#define OLED_SCL_PIN  22  // SH1106 I2C SCL
