# M5 Cardputer ADV – 24/7 Precision Laboratory Scale (LVGL 9)

Eine energieoptimierte, dauerlauffähige **24/7-Digital- und Laborwaage** auf Basis des **M5Stack Cardputer ADV** (ESP32-S3) und des **M5Stack Mini Scales Units** (5 kg Wägezelle, HX711 + STM32).

An energy-optimized, 24/7 continuous-duty **digital laboratory scale** based on the **M5Stack Cardputer ADV** (ESP32-S3) and the **M5Stack Mini Scales Unit** (5 kg load cell, HX711 + STM32).

---

## ✨ Features / Funktionen

* **Modernes Card- & Badge-UI (LVGL 9):** Farbcodiertes Modus-Badge (`WIEGEN g`, `WIEGEN oz`, `ZAEHLEN`, `KALIBR.`), bündig ausgerichtete Status-Pills (`AZ`, `SLP`), grafischer Batterie-Indikator, zentrale Messwert-Karte mit dynamischem Stabilitätsrahmen sowie farbige Tastenkappen-Badges in der Fußzeile.
* **Wiegen & Einheiten / Weighing:** Echtzeitanzeige in Gramm (`g`) und Unzen (`oz`) inkl. Auslastungsbalken (0–5.000 g) und Überlastschutz (`>= 4.850 g` -> `OVERLOAD!`).
* **Stückzählung / Piece Counting (`[P]`):** Berechnet das Einzelteilgewicht aus einer Referenzmenge und zählt Stückzahlen live (mit Schutz vor negativen Werten und Kleinstgewichten `< 0,05 g`).
* **Interaktive Kalibrierung / Calibration (`[C]`):** Kalibrierung direkt über die Tastatur inkl. verschleißarmer NVS-Flash-Speicherung (`Preferences`).
* **Labor-Toggles (`[Z]` & `[S]`):**
  * **`[Z]` Auto-Zero-Tracking (`AZ`):** Kompensiert thermischen Nullpunktdrift – per Tastendruck abschaltbar für langsames Zudosieren von Pulvern/Tropfen (NVS-gespeichert).
  * **`[S]` Deep-Standby (`SLP`):** Schaltet den Deep-Sleep im Akkubetrieb ein/aus für ununterbrochene Langzeit-Messreihen (NVS-gespeichert).
* **Optische Status-LED:** Integrierte SK6812-LED am Waagenmodul signalisiert Einschwingphase (Orange), stabilen Messwert `±0,15 g` (Grün) und Überlast (Rot).
* **24/7-Sicherheit & Power-Management:** 80 MHz CPU-Takt, Wi-Fi/BT aus, 100 % statische Speicherallokation, 50 ms I2C-Bus-Timeout, automatischer I2C-Reconnect und Hardware-Watchdog (5 s).

---

## 🔌 Hardware Setup

| Component | Details / Connection |
| :--- | :--- |
| **Controller** | M5Stack Cardputer ADV (ESP32-S3, 240×135 px Display, Rotation 0) |
| **Scale Module** | M5Stack Unit Mini Scales (SKU: U173, max. 5 kg, I2C-Adresse `0x26`) |
| **Connection** | HY2.0-4P Grove-Kabel an **Port A** (`SDA = GPIO 2`, `SCL = GPIO 1`) |

---

## 🛠️ Installation (PlatformIO)

1. Projektordner in VS Code mit **PlatformIO** öffnen:
   ```text
   ├── include/
   │   └── lv_conf.h
   ├── src/
   │   └── main.cpp
   ├── LICENSE
   ├── platformio.ini
   └── README.md
   ```
2. `platformio.ini` konfigurieren:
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
3. Kompilieren und auf den Cardputer ADV flashen (`Upload`).

---

## ⌨️ Controls / Bedienung

| Key / Taste | Badge | Funktion (DE) | Function (EN) |
| :--- | :--- | :--- | :--- |
| **`OK` (Enter)** | `OK Tar` | **Tara** (Nullstellen) / Eingabe bestätigen | **Tare** (zero scale) / confirm input |
| **`U`** | `U Unt` | Einheit wechseln (`g` / `oz`) | Toggle unit (`g` / `oz`) |
| **`P`** | `P Pcs` | **Stückzählung** starten / beenden | Start / exit **Piece Counting** |
| **`C`** | `C Cal` | **Kalibrierung** starten | Start **Calibration** |
| **`Z`** | `Z Az` | **Auto-Zero-Tracking** ein/aus (NVS) | Toggle **Auto-Zero Tracking** (NVS) |
| **`S`** | `S Slp` | **Deep-Standby** ein/aus (NVS) | Toggle **Deep-Standby** (NVS) |
| **`Fn` / `` ` ``** | – | Zahleneingabe abbrechen | Cancel numeric input |
| **`G0` (Body)** | – | Display / Deep-Sleep aufwecken | Wake display / Deep Sleep |

### Energiespar-Stufen / Power-Saving Stages (Battery)
* **30 s Inaktivität:** Display dimmt auf ~14 %, Sensor-LED schaltet ab.
* **90 s Inaktivität:** Display-Backlight geht komplett aus, Messrate sinkt auf 2 Hz (wacht bei Gewichtsänderung `> 0,5 g` oder Tastendruck sofort auf).
* **5 Min. Inaktivität:** Wechsel in den **Deep-Sleep** (nur im Akkubetrieb bei aktivem `SLP`; am USB-C-Netzteil bleibt die Waage für den 24/7-Betrieb durchgehend aktiv).

---

## 📄 License / Lizenz

This project is licensed under the **MIT License** – see the [LICENSE](LICENSE) file for details.
Dieses Projekt steht unter der **MIT-Lizenz** – Einzelheiten findest du in der Datei [LICENSE](LICENSE).
