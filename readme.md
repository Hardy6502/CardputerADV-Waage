# M5 Cardputer ADV – 24/7 Precision Scale (LVGL 9)

An energy-optimized, 24/7 continuous-duty digital laboratory scale based on the **M5Stack Cardputer ADV** (ESP32-S3) and the **M5Stack Mini Scales Unit** (5 kg load cell, HX711 + STM32).

## Features
* **Weighing & Units:** Real-time readout in grams (`g`) and ounces (`oz`) including a load bar graph (0–5,000 g) and overload warning (`>= 4,850 g`).
* **Piece Counting (`Pieces`):** Calculates single-unit weight from a reference quantity and counts parts live with numerical safeguards.
* **Interactive Calibration:** Calibrate directly via the Cardputer keyboard with wear-leveled persistent storage in NVS flash (`Preferences`).
* **Adaptive Signal Filtering:** 8-sample moving average filter with fast step detection (`> 1.5 g`) and bounded auto-zero tracking (`[Z]` toggle) against thermal drift.
* **Optical Stability LED:** Built-in SK6812 RGB LED on the scale unit switches from orange (settling) to green (stable within `±0.15 g`), and red on overload.
* **24/7 & Low-Power Architecture:** 80 MHz CPU clock, Wi-Fi/BT disabled, multi-stage display dimmer, toggleable deep sleep (`[S]`) on battery, ESP32 hardware watchdog (5 s), 50 ms I2C timeout, and automatic I2C bus recovery.

---

## Hardware Setup

| Component | Details / Connection |
| :--- | :--- |
| **Controller** | M5Stack Cardputer ADV (ESP32-S3, 240×135 px display) |
| **Scale Module** | M5Stack Unit Mini Scales (SKU: U173, max. 5 kg, I2C address `0x26`) |
| **Connection** | HY2.0-4P Grove cable connected to **Port A** (`SDA = GPIO 2`, `SCL = GPIO 1`) |

---

## Installation (PlatformIO)

1. Open the project folder in VS Code with **PlatformIO**.
2. Ensure the following directory structure is in place:
   ```text
   ├── include/
   │   └── lv_conf.h
   ├── src/
   │   └── main.cpp
   └── platformio.ini
   ```
3. Configure `platformio.ini`:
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
4. Build and flash the firmware to the Cardputer ADV (`Upload`).

---

## Controls

| Key | Function |
| :--- | :--- |
| **`OK` (Enter)** | **Tare** (zero the scale) or confirm numeric input |
| **`U`** | Toggle unit between **grams (`g`)** and **ounces (`oz`)** |
| **`P`** | Start / exit **Piece Counting (`Pieces`)** mode |
| **`C`** | Start **Calibration** (empty the scale first, then enter reference weight in grams + `OK`) |
| **`Z`** | Toggle **Auto-Zero Tracking** (`AZ:ON` / `AZ:OFF`, saved in NVS flash – disable for slow dosing) |
| **`S`** | Toggle **Deep-Standby** (`SLP:ON` / `SLP:OFF`, saved in NVS flash – disable for long battery runs) |
| **`Fn` / `` ` ``** | Cancel current numeric input |
| **`G0` (Body Button)** | Wake display or wake device from Deep Sleep |

### Power-Saving Stages (Battery Operation)
* **After 30 s inactivity:** Display dims to ~14 %, scale status LED turns off.
* **After 90 s inactivity:** Display backlight turns off completely, sampling rate drops to 2 Hz (wakes instantly on weight change `> 0.5 g` or keypress).
* **After 5 min inactivity:** Enters **Deep Sleep** (only when running on battery and `SLP:ON` is active; when powered via USB-C, the scale stays continuously active for 24/7 operation).

---

## Detailed Documentation
For an in-depth technical architecture and software safety breakdown, see [PROGRAMMBESCHREIBUNG.md](PROGRAMMBESCHREIBUNG.md).

## License / Lizenz

This project is licensed under the **MIT License** – see the [LICENSE](LICENSE) file for details.