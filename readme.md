# M5 Cardputer ADV – 24/7 Präzisionswaage (LVGL 9)

Eine energieoptimierte, dauerlauffähige Digitalwaage auf Basis des **M5Stack Cardputer ADV** (ESP32-S3) und des **M5Stack Mini Scales Units** (5 kg Wägezelle, HX711 + STM32).

## Features
* **Wiegen & Einheiten:** Echtzeitanzeige in Gramm (`g`) und Unzen (`oz`) inklusive Auslastungsbalken (0–5.000 g).
* **Stückzählung (`Pieces`):** Berechnet das Einzelteilgewicht aus einer Referenzmenge und zählt beliebige Stückzahlen live.
* **Interaktive Kalibrierung:** Direkt über die Cardputer-Tastatur inkl. dauerhafter Speicherung im NVS-Flash (`Preferences`).
* **Adaptiver Signalfilter:** Gleitender 8-fach-Mittelwert mit Sprung-Erkennung (`> 1,5 g`) und begrenztem Auto-Zero-Tracking gegen Temperaturdrift.
* **Optische Stabilitäts-LED:** Integrierte SK6812-LED am Waagenmodul wechselt von Orange (Einschwingen) auf Grün (Messwert stabil `±0,15 g`).
* **24/7- & Low-Power-Architektur:** CPU-Takt 80 MHz, Wi-Fi/BT deaktiviert, mehrstufiger Display-Dimmer, Deep-Sleep im Akkubetrieb, ESP32-Hardware-Watchdog (5 s) und I2C-Auto-Reconnect.

---

## Hardware-Aufbau

| Komponente | Details / Anschluss |
| :--- | :--- |
| **Controller** | M5Stack Cardputer ADV (ESP32-S3, Display 240×135 px) |
| **Waagenmodul** | M5Stack Unit Mini Scales (SKU: U173, max. 5 kg, I2C-Adresse `0x26`) |
| **Verbindung** | HY2.0-4P Grove-Kabel an **Port A** (`SDA = GPIO 2`, `SCL = GPIO 1`) |

---

## Installation (PlatformIO)

1. Projektordner in VS Code mit **PlatformIO** öffnen.
2. Sicherstellen, dass folgende Struktur vorhanden ist:
   ```text
   ├── include/
   │   └── lv_conf.h
   ├── src/
   │   └── main.cpp
   └── platformio.ini
   ```
3. Konfiguration in `platformio.ini`:
   ```ini
   [env:m5stack-cardputer-adv]
   platform = espressif32
   board = m5stack-stamps3
   framework = arduino
   monitor_speed = 115200

   build_flags =
       -DBOARD_HAS_PSRAM
       -DARDUINO_USB_CDC_ON_BOOT=1
       -DLV_CONF_INCLUDE_SIMPLE
       -Iinclude

   lib_deps =
       m5stack/M5Cardputer
       https://github.com
       lvgl/lvgl @ ^9.2.0
   ```
4. Kompilieren und auf den Cardputer ADV flashen (`Upload`).

---

## Bedienung

| Taste | Funktion |
| :--- | :--- |
| **`OK` (Enter)** | **Tara** (Nullstellen) bzw. Eingabe bestätigen |
| **`U`** | Einheit umschalten zwischen **Gramm (`g`)** und **Unzen (`oz`)** |
| **`P`** | **Stückzählung (`Pieces`)** starten / beenden |
| **`C`** | **Kalibrierung** starten (Waage vorher leeren, dann Referenzgewicht in Gramm eintippen + `OK`) |
| **`Fn` / `` ` ``** | Aktuelle Zahleneingabe abbrechen |
| **`G0` (Gehäusetaster)** | Display aufwecken / aus dem Deep-Sleep starten |

### Energiespar-Stufen (Akkubetrieb)
* **Nach 30 s Inaktivität:** Display dimmt auf ~14 %, Sensor-LED schaltet ab.
* **Nach 90 s Inaktivität:** Display-Backlight geht komplett aus, Messrate sinkt auf 2 Hz (wacht bei Gewichtsänderung `> 0,5 g` sofort auf).
* **Nach 5 Min. Inaktivität:** Wechsel in den **Deep-Sleep** (nur im Akkubetrieb; am USB-Netzteil bleibt die Waage für den 24/7-Betrieb dauerhaft aktiv).

---

## Weiterführende Dokumentation
Eine detaillierte technische Architektur- und Funktionsbeschreibung findest du in der Datei [PROGRAMMBESCHREIBUNG.md](PROGRAMMBESCHREIBUNG.md).
