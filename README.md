# ESP32 SMS-to-MQTT Gateway

[![Platform](https://img.shields.io/badge/Platform-ESP32-blue.svg)](https://www.espressif.com/)
[![Framework](https://img.shields.io/badge/Framework-Arduino-00979D.svg)](https://www.arduino.cc/)
[![Protocol](https://img.shields.io/badge/Protocol-MQTT%20%7C%20REST-orange.svg)](#)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

🌐 **Language / Sprache:** [🇬🇧 English](#-english) | [🇩🇪 Deutsch](#-deutsch)

---

## 🇬🇧 English

A reliable **2G SMS-to-MQTT & REST API Gateway** built on an ESP32 and a SIM800L GSM module. It bridges cellular SMS messages with your smart home or automation system (e.g., Home Assistant, Node-RED, ioBroker) and features automatic Wi-Fi failover plus an OLED status display.

### 1. Features

* **Bidirectional SMS Bridge:** Receives SMS via the 2G cellular network (SIM800L) and forwards them as JSON payloads to your MQTT broker.
* **Three Ways to Send SMS:** Trigger outgoing SMS via **MQTT**, the built-in **Web Interface**, or a **`curl` REST API** (secured via API key).
* **Fail-Safe Wi-Fi:** Connects primarily to your main Wi-Fi (`ssid1`), automatically fails over to a backup Wi-Fi (`ssid2`) if the connection drops, and checks every 5 minutes to switch back once `ssid1` is online again.
* **OLED Status Display:** A 1.3" SH1106 display shows carrier name, signal strength, IP address, Wi-Fi/MQTT status, and SMS counters. Automatically turns off after 30 seconds to prevent burn-in (wakes up on button press or SMS activity).

---

### 2. Bill of Materials (Hardware)

* **Microcontroller:** ESP32 DevKit (e.g., ESP32-WROOM-32)
* **GSM Module:** SIM800L (2G)
* **Display:** 1.3" OLED Display (SH1106, I2C, 128×64)
* **Power Supply:** 5V / 2A+ power adapter + DC-DC Step-Down Converter (e.g., LM2596)
* **Passives & Controls:**
  * 1× 1000µF electrolytic capacitor (buffer capacitor for SIM800L power spikes)
  * 1× 1kΩ resistor & 1× 2kΩ resistor (voltage divider for `SIM800L RXD`)
  * 1× Momentary push button (display wake-up)

---

### 3. Schematic & Wiring

> [!IMPORTANT]
> **Read before powering on:** The SIM800L strictly requires a dedicated **4.0V power supply** capable of handling **2A peak current** bursts, as well as a **SIM card with PIN lock disabled**. All ground lines (`GND`) must share a common ground.

#### Power Supply Diagram

```text
[ Power Supply 5V / 2A+ ]
  |
  +--> [ ESP32 VIN / USB ] (5V)
  |
  +--> [ Step-Down LM2596 (adjusted to exact 4.0V!) ]
         |
         +-- (+ 4.0V) --+---> [ SIM800L VCC ]
         |              |
         |          [1000uF Cap] <-- Buffer capacitor directly across VCC/GND
         |              |
         +-- (GND) -----+---> [ SIM800L GND ] --+---> [ ESP32 GND ]
                                                +---> [ OLED GND ]
                                                +---> [ Button Pin 2 ]
```

#### Data & Control Lines on ESP32

```text
+-------------------+
|       ESP32       |
|                   |
| GPIO 16 (RX2)     |<-------------------- [ SIM800L TXD ]
| GPIO 17 (TX2)     |---[ 1kOhm ]--+-----> [ SIM800L RXD ] (Voltage divider to 2.8V)
|                   |              |
|                   |          [ 2kOhm ]
|                   |              |
|                   |             GND
|                   |
| GPIO 21 (SDA)     |<-------------------> [ SH1106 OLED SDA ]
| GPIO 22 (SCL)     |--------------------> [ SH1106 OLED SCL ]
| 3V3               |--------------------> [ SH1106 OLED VCC ]
|                   |
| GPIO 4            |<-------------------- [ Button Pin 1 ] (Internal Pull-Up active)
+-------------------+
```

#### Pinout Table

| Component | Component Pin | ESP32 Pin | Note |
| :--- | :--- | :--- | :--- |
| **SIM800L** | `TXD` / `RXD` | `GPIO 16` / `GPIO 17` | Connect `RXD` via 1kΩ / 2kΩ voltage divider |
| **SIM800L** | `VCC` / `GND` | `External 4.0V` / `GND` | 1000µF cap in parallel; common GND with ESP32 |
| **SH1106 OLED** | `SDA` / `SCL` | `GPIO 21` / `GPIO 22` | I2C interface (default address `0x3C`) |
| **SH1106 OLED** | `VCC` / `GND` | `3V3` / `GND` | Display power supply |
| **Wake Button** | `Pin 1` / `Pin 2` | `GPIO 4` / `GND` | Uses internal `INPUT_PULLUP` |

---

### 4. Installation & Setup

#### A. Prepare SIM Card
Insert your SIM card into a regular smartphone and **disable the SIM PIN lock**. Make sure your local carrier still supports 2G (GSM).

#### B. Required Arduino Libraries
Install the following libraries via the Arduino IDE Library Manager:
* `PubSubClient` (by Nick O'Leary)
* `ArduinoJson` (**v7.x** by Benoit Blanchon)
* `Adafruit SH110X`
* `Adafruit GFX Library`

#### C. Configure & Flash
1. Clone this repository:
   ```bash
   git clone https://github.com/fh82434/ESP32_SMS_Gateway.git
   ```
2. Open `ESP32_SMS_MQTT_Gateway.ino` in the Arduino IDE.
3. Configure your primary & backup Wi-Fi credentials (`ssid1`, `ssid2`), your `api_key`, and your MQTT broker IP address at the top of the sketch.
4. Flash the sketch to your ESP32.
5. After booting, the assigned IP address appears on the second line of the OLED display (and is published via MQTT telemetry).

---

### 5. Usage

#### Device Controls (OLED & Button)
* **Wake Display:** Press the button connected to `GPIO 4`. The screen turns off automatically after 30 seconds.
* **Status Overview:** Top right shows 4 signal bars for GSM reception. The bottom lines display `IN` (received SMS count), `OUT` (sent SMS count), and the last action.

#### MQTT API

| Direction | Topic | Payload Example / Description |
| :--- | :--- | :--- |
| **Incoming SMS** | `gateway/sms/in` | `{"absender":"+491709876543","text":"Hello from cellular"}` |
| **Outgoing SMS** | `gateway/sms/out` | `{"nummer":"+491701234567","text":"Test message via MQTT"}` |
| **Availability** | `gateway/sms/status` | `online` or `offline` (MQTT Last Will & Testament) |
| **Telemetry** | `gateway/sms/telemetry` | Published every 30s (carrier, signal in `dBm`, active SSID, IP) |

#### Web Interface & REST API (`curl`)
* **Web UI:** Open `http://<ESP-IP>/` in any browser to check live status and send SMS via form.
* **REST API:**
  ```bash
  curl -X POST http://<ESP-IP>/api/sms \
    -H "Content-Type: application/json" \
    -H "X-API-Key: YOUR_API_KEY" \
    -d '{"nummer": "+491701234567", "text": "Message via curl"}'
  ```

---

### 6. Troubleshooting

* **SIM800L keeps rebooting / won't register to network:** Check the voltage directly at the SIM800L pins under load. It must be **4.0V** (3.3V from the ESP32 is not enough, and 5V will damage the module). Ensure the 1000µF capacitor is soldered close to `VCC`/`GND`.
* **No network signal:** Verify that 2G (GSM) is still active in your region and that the SIM PIN is disabled.

---

### 7. License

This project is licensed under the **MIT License** – see the [LICENSE](LICENSE) file for details.

---
---

## 🇩🇪 Deutsch

Ein zuverlässiges **2G SMS-zu-MQTT & REST-API Gateway** auf Basis eines ESP32 und eines SIM800L-GSM-Moduls. Es verbindet das Mobilfunknetz mit deinem Smart-Home-System (z. B. Home Assistant, Node-RED, ioBroker) und bietet ein automatisches WLAN-Failover sowie eine OLED-Statusanzeige.

### 1. Funktionsumfang

* **SMS-Brücke:** Empfängt SMS über das 2G-Mobilfunknetz (SIM800L) und leitet sie als JSON an deinen MQTT-Broker weiter.
* **Drei Sendewege:** SMS können wahlweise über **MQTT**, über die integrierte **Webseite** oder per **`curl`-REST-API** (geschützt mit API-Key) verschickt werden.
* **Ausfallsicheres WLAN:** Verbindet sich primär mit dem Haupt-WLAN (`ssid1`), wechselt bei Ausfall automatisch auf ein Backup-WLAN (`ssid2`) und kehrt alle 5 Minuten selbstständig zurück, sobald `ssid1` wieder online ist.
* **OLED-Statusanzeige:** Ein 1,3"-Display (SH1106) zeigt Netzbetreiber, Signalstärke, IP-Adresse, WLAN/MQTT-Status sowie die SMS-Zähler an und schaltet sich nach 30 Sekunden zum Schutz vor Einbrennen ab (Wecken per Taster oder bei SMS-Aktivität).

---

### 2. Stückliste (Hardware)

* **Mikrocontroller:** ESP32 DevKit (z. B. ESP32-WROOM-32)
* **GSM-Modul:** SIM800L (2G)
* **Display:** 1,3" OLED-Display (SH1106, I2C, 128×64)
* **Stromversorgung:** 5V / 2A+ Netzteil + DC-DC Step-Down-Wandler (z. B. LM2596)
* **Kleinteile:**
  * 1× 1000µF Elektrolytkondensator (Pufferkondensator für Stromspitzen des SIM800L)
  * 1× 1kΩ Widerstand & 1× 2kΩ Widerstand (Spannungsteiler für `SIM800L RXD`)
  * 1× Taster (zum Aufwecken des Displays)

---

### 3. Schaltplan & Verdrahtung

> [!IMPORTANT]
> **Wichtig vor dem Einschalten:** Das SIM800L benötigt zwingend eine eigene **4,0V-Stromversorgung** (bis **2A Spitzenstrom**) und eine **SIM-Karte ohne PIN-Abfrage**. Alle Masseleitungen (`GND`) müssen miteinander verbunden sein.

#### Stromversorgung & Schaltbild

```text
[ Netzteil 5V / 2A+ ]
  |
  +--> [ ESP32 VIN / USB ] (5V)
  |
  +--> [ Step-Down LM2596 (auf genau 4,0V eingestellt!) ]
         |
         +-- (+ 4,0V) --+---> [ SIM800L VCC ]
         |              |
         |          [1000uF Elko] <-- Pufferkondensator direkt an VCC/GND
         |              |
         +-- (GND) -----+---> [ SIM800L GND ] --+---> [ ESP32 GND ]
                                                +---> [ OLED GND ]
                                                +---> [ Taster Pin 2 ]
```

#### Daten- & Steuerleitungen am ESP32

```text
+-------------------+
|       ESP32       |
|                   |
| GPIO 16 (RX2)     |<-------------------- [ SIM800L TXD ]
| GPIO 17 (TX2)     |---[ 1kOhm ]--+-----> [ SIM800L RXD ] (Spannungsteiler auf 2,8V)
|                   |              |
|                   |          [ 2kOhm ]
|                   |              |
|                   |             GND
|                   |
| GPIO 21 (SDA)     |<-------------------> [ SH1106 OLED SDA ]
| GPIO 22 (SCL)     |--------------------> [ SH1106 OLED SCL ]
| 3V3               |--------------------> [ SH1106 OLED VCC ]
|                   |
| GPIO 4            |<-------------------- [ Taster Pin 1 ] (Interner Pull-Up aktiv)
+-------------------+
```

#### Pinbelegung im Überblick

| Bauteil | Pin am Bauteil | Pin am ESP32 | Hinweis |
| :--- | :--- | :--- | :--- |
| **SIM800L** | `TXD` / `RXD` | `GPIO 16` / `GPIO 17` | `RXD` über 1kΩ / 2kΩ Spannungsteiler anschließen |
| **SIM800L** | `VCC` / `GND` | `Extern 4,0V` / `GND` | 1000µF Elko parallel; gemeinsame Masse mit ESP32 |
| **SH1106 OLED** | `SDA` / `SCL` | `GPIO 21` / `GPIO 22` | I2C-Schnittstelle (Standardadresse `0x3C`) |
| **SH1106 OLED** | `VCC` / `GND` | `3V3` / `GND` | Stromversorgung des Displays |
| **Weck-Taster** | `Pin 1` / `Pin 2` | `GPIO 4` / `GND` | Nutzt internen `INPUT_PULLUP` |

---

### 4. Installation & Inbetriebnahme

#### A. SIM-Karte vorbereiten
Lege die SIM-Karte kurz in ein normales Smartphone ein und **deaktiviere die SIM-PIN-Abfrage**. Stelle sicher, dass dein Mobilfunkanbieter noch 2G (GSM) unterstützt.

#### B. Benötigte Arduino-Bibliotheken
Installiere folgende Bibliotheken über den Bibliotheksverwalter der Arduino IDE:
* `PubSubClient` (von Nick O'Leary)
* `ArduinoJson` (**v7.x** von Benoit Blanchon)
* `Adafruit SH110X`
* `Adafruit GFX Library`

#### C. Code anpassen & flashen
1. Repository klonen:
   ```bash
   git clone https://github.com/fh82434/ESP32_SMS_Gateway.git
   ```
2. Öffne die Datei `ESP32_SMS_MQTT_Gateway.ino` in der Arduino IDE.
3. Trage oben im Sketch deine beiden WLANs (`ssid1`, `ssid2`), deinen `api_key` und die IP-Adresse deines MQTT-Servers ein.
4. Lade den Sketch auf den ESP32 hoch.
5. Nach dem Einschalten erscheint die aktuelle IP-Adresse direkt in der zweiten Zeile auf dem OLED-Display (sowie im MQTT-Telemetrie-Topic).

---

### 5. Bedienung

#### Bedienung am Gerät (OLED & Taster)
* **Anzeige aktivieren:** Drücke den Taster an `GPIO 4`, um das Display aus dem Bildschirmschoner zu wecken. Nach 30 Sekunden dunkelt es sich wieder ab.
* **Status prüfen:** Oben rechts zeigen 4 Balken den GSM-Empfang. Unten siehst du `IN` (empfangene SMS), `OUT` (gesendete SMS) und die letzte Aktion.

#### MQTT-Schnittstelle

| Richtung | Topic | JSON-Beispiel / Beschreibung |
| :--- | :--- | :--- |
| **Empfangene SMS** | `gateway/sms/in` | `{"absender":"+491709876543","text":"Hallo aus dem Mobilfunknetz"}` |
| **SMS versenden** | `gateway/sms/out` | `{"nummer":"+491701234567","text":"Testnachricht via MQTT"}` |
| **Gerätestatus** | `gateway/sms/status` | `online` oder `offline` (MQTT Last Will) |
| **Telemetrie** | `gateway/sms/telemetry` | Alle 30s (Netzbetreiber, Signalstärke in `dBm`, aktive SSID, IP) |

#### Webseite & REST-API (`curl`)
* **Web-Interface:** Öffne `http://<ESP-IP>/` im Browser, um den Live-Status zu sehen und SMS bequem über das Formular zu verschicken.
* **curl-Aufruf (mit API-Key):**
  ```bash
  curl -X POST http://<ESP-IP>/api/sms \
    -H "Content-Type: application/json" \
    -H "X-API-Key: DEIN_API_KEY" \
    -d '{"nummer": "+491701234567", "text": "Nachricht per curl"}'
  ```

---

### 6. Fehlerbehebung (Troubleshooting)

* **SIM800L startet ständig neu / bucht sich nicht ins Netz ein:** Miss die Spannung unter Last direkt am Modul. Sie muss exakt **4,0V** betragen (3,3V vom ESP32 reichen nicht aus, 5V zerstören das Modul). Der 1000µF-Elko muss direkt an `VCC`/`GND` des SIM800L sitzen.
* **Kein Mobilfunkempfang:** Prüfe, ob die SIM-PIN wirklich deaktiviert ist und die Antenne fest am SIM800L angeschlossen ist.

---

### 7. Lizenz

Dieses Projekt steht unter der **MIT-Lizenz** – Details findest du in der Datei [LICENSE](LICENSE).
