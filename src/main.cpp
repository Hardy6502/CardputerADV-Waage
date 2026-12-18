/**
 * @file main.cpp
 * @brief Energieoptimierte 24/7-Digitalwaage für M5Stack Cardputer ADV + Mini Scales Unit.
 *
 * @details
 * Kombiniert maximale Batterielaufzeit mit industrieller 24/7-Ausfallsicherheit:
 * - CPU-Frequenzskalierung auf 80 MHz (statt 240 MHz) & Deaktivierung von Wi-Fi/BT
 * - Mehrstufiges Power-Management (Aktiv -> Dimmen -> Backlight-Aus -> Deep-Sleep)
 * - Automatisches Aufwecken bei Gewichtsänderung (> 0,5 g) oder Tastendruck
 * - Am USB-Netzteil bleibt die Waage im 24/7-Dauerbetrieb ohne Deep-Sleep aktiv
 * - Statische Speicherallokation, Hardware-Watchdog (5 s) & I2C-Auto-Reconnect
 */

#include <M5Cardputer.h>
#include <UNIT_SCALES.h>
#include <lvgl.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <esp_sleep.h>
#include <WiFi.h>
#include <cmath>
#include <cstring>

// ============================================================================
// 1. HARDWARE- & ENERGIE-KONFIGURATION
// ============================================================================
static constexpr uint16_t SCREEN_WIDTH = 240;   ///< Display-Breite in Pixeln
static constexpr uint16_t SCREEN_HEIGHT = 135;  ///< Display-Höhe in Pixeln
static constexpr uint8_t I2C_SDA_PIN = 2;       ///< Grove-Port SDA (GPIO 2)
static constexpr uint8_t I2C_SCL_PIN = 1;       ///< Grove-Port SCL (GPIO 1)
static constexpr uint8_t SCALE_I2C_ADDR = 0x26; ///< I2C-Adresse Mini Scales Unit
static constexpr uint8_t WAKEUP_BUTTON_PIN = 0; ///< GPIO 0 (BtnA / G0) für Deep-Sleep-Wakeup

static constexpr uint32_t WDT_TIMEOUT_MS = 5000;  ///< 5 Sekunden Hardware-Watchdog
static constexpr float MAX_SCALE_GRAMS = 5000.0f; ///< Nennlast der Wägezelle (5 kg)
static constexpr float MAX_ZERO_DRIFT_G = 25.0f;  ///< Max. erlaubter Auto-Zero-Offset
static constexpr size_t FILTER_SIZE = 8;          ///< Ringpuffer-Größe für Mittelwert
static constexpr size_t INPUT_MAX_LEN = 10;       ///< Max. Eingabelänge (Ziffern + Punkt)

// Power-Management-Zeitstufen (ms)
static constexpr uint32_t TIME_TO_DIM_MS = 30000;      ///< 30 s -> Display dimmen & LED aus
static constexpr uint32_t TIME_TO_SCREEN_OFF = 90000;  ///< 90 s -> Display aus, Abtastrate 2 Hz
static constexpr uint32_t TIME_TO_DEEP_SLEEP = 300000; ///< 5 Min. -> Deep-Sleep (nur Akku)

// Display-Helligkeit (0..255)
static constexpr uint8_t BRIGHTNESS_ACTIVE = 160; ///< ~63 % Helligkeit im Normalbetrieb
static constexpr uint8_t BRIGHTNESS_DIM = 35;     ///< ~14 % Helligkeit im Sparmodus
static constexpr uint8_t BRIGHTNESS_OFF = 0;      ///< Backlight ausgeschaltet

// ============================================================================
// 2. GLOBALE INSTANZEN & STATISCHE PUFFER
// ============================================================================
UNIT_SCALES scale;
Preferences prefs;

static constexpr size_t DRAW_BUF_BYTES = SCREEN_WIDTH * 20 * 2;
static uint8_t draw_buf[DRAW_BUF_BYTES];

static lv_obj_t *label_mode = nullptr;
static lv_obj_t *label_bat_pct = nullptr;
static lv_obj_t *bat_body = nullptr;
static lv_obj_t *bat_fill = nullptr;
static lv_obj_t *bat_tip = nullptr;
static lv_obj_t *label_weight = nullptr;
static lv_obj_t *label_sub = nullptr;
static lv_obj_t *bar_load = nullptr;
static lv_obj_t *label_keys = nullptr;

enum class AppMode : uint8_t
{
  WEIGH,
  COUNT,
  CALIBRATE
};
enum class PowerState : uint8_t
{
  ACTIVE,
  DIMMED,
  SCREEN_OFF
};

static AppMode currentMode = AppMode::WEIGH;
static PowerState powerState = PowerState::ACTIVE;
static uint32_t lastActivityMs = 0;

static bool useOunces = false;
static float unitPieceWeight = 0.0f;
static float zeroDriftOffset = 0.0f;
static bool sensorOnline = false;
static uint8_t i2cErrorCount = 0;

static constexpr size_t INPUT_BUF_SIZE = INPUT_MAX_LEN + 1;
static char inputBuffer[INPUT_BUF_SIZE] = {0};
static size_t inputLen = 0;

static float weightBuffer[FILTER_SIZE] = {0.0f};
static size_t filterIndex = 0;
static size_t filterCount = 0;
static bool lastStableState = false;

static constexpr size_t WEIGHT_CACHE_SIZE = 32;
static constexpr size_t SUB_CACHE_SIZE = 64;
static char lastWeightText[WEIGHT_CACHE_SIZE] = {0};
static char lastSubText[SUB_CACHE_SIZE] = {0};

// ============================================================================
// 3. POWER-MANAGEMENT & HELPER
// ============================================================================

/** @brief Weckt Display und LED bei Benutzer- oder Lastaktivität sofort wieder auf. */
static void registerActivity()
{
  lastActivityMs = millis();
  if (powerState != PowerState::ACTIVE)
  {
    powerState = PowerState::ACTIVE;
    M5Cardputer.Display.wakeup();
    M5Cardputer.Display.setBrightness(BRIGHTNESS_ACTIVE);
    lastStableState = !lastStableState;
  }
}

/** @brief Versetzt den Cardputer im reinen Akkubetrieb sicher in den Deep-Sleep. */
static void enterDeepSleep()
{
  if (sensorOnline)
  {
    scale.setLEDColor(0x000000);
  }
  M5Cardputer.Display.setBrightness(0);
  M5Cardputer.Display.sleep();

  esp_task_wdt_delete(nullptr);
  esp_task_wdt_deinit();

  esp_sleep_enable_ext0_wakeup((gpio_num_t)WAKEUP_BUTTON_PIN, 0);
  delay(50);
  esp_deep_sleep_start();
}

/** @brief Steuert Dimmen, Screen-Off und Deep-Sleep abhängig von der Inaktivitätszeit. */
static void updatePowerManagement(bool isCharging)
{
  uint32_t idleTime = millis() - lastActivityMs;

  if (!isCharging && idleTime >= TIME_TO_DEEP_SLEEP)
  {
    enterDeepSleep();
  }

  if (idleTime >= TIME_TO_SCREEN_OFF)
  {
    if (powerState != PowerState::SCREEN_OFF)
    {
      powerState = PowerState::SCREEN_OFF;
      M5Cardputer.Display.setBrightness(BRIGHTNESS_OFF);
      M5Cardputer.Display.sleep();
      if (sensorOnline)
      {
        scale.setLEDColor(0x000000);
      }
    }
  }
  else if (idleTime >= TIME_TO_DIM_MS)
  {
    if (powerState != PowerState::DIMMED)
    {
      powerState = PowerState::DIMMED;
      M5Cardputer.Display.setBrightness(BRIGHTNESS_DIM);
      if (sensorOnline)
      {
        scale.setLEDColor(0x000000);
      }
    }
  }
}
/** @brief Aktualisiert ein LVGL-Label nur bei tatsächlicher Textänderung (spart SPI-Traffic). */
static void setLabelIfChanged(lv_obj_t *label, char *cache, size_t cacheSize, const char *newText)
{
  if (strncmp(cache, newText, cacheSize) != 0)
  {
    strncpy(cache, newText, cacheSize - 1);
    cache[cacheSize - 1] = '\0';
    lv_label_set_text(label, cache);
  }
}

/** @brief Leert den statischen Tastatur-Eingabepuffer sicher. */
static void clearInputBuffer()
{
  memset(inputBuffer, 0, sizeof(inputBuffer));
  inputLen = 0;
}

/** @brief Setzt den gleitenden Mittelwert-Filter zurück und schaltet die Status-LED auf Orange. */
static void resetFilter()
{
  filterIndex = 0;
  filterCount = 0;
  lastStableState = false;
  if (sensorOnline && powerState == PowerState::ACTIVE)
  {
    scale.setLEDColor(0xFF8800);
  }
}

/** @brief Prüft per I2C-Ping, ob das Mini Scales Unit auf dem Bus antwortet. */
static bool checkScaleConnection()
{
  Wire.beginTransmission(SCALE_I2C_ADDR);
  return (Wire.endTransmission() == 0);
}

/** @brief Initialisiert das Waagenmodul, lädt gespeicherte Kalibrierdaten und nullt den Sensor. */
static bool initScaleHardware()
{
  if (!scale.begin(&Wire, I2C_SDA_PIN, I2C_SCL_PIN, SCALE_I2C_ADDR))
  {
    sensorOnline = false;
    return false;
  }

  prefs.begin("scale_cfg", true);
  float savedGap = prefs.getFloat("gap_val", 0.0f);
  prefs.end();

  if (savedGap > 1.0f && std::isfinite(savedGap))
  {
    scale.setGapValue(savedGap);
  }

  scale.setOffset();
  zeroDriftOffset = 0.0f;
  sensorOnline = true;
  i2cErrorCount = 0;
  resetFilter();
  return true;
}

/** @brief Liest einen Messwert, validiert ihn (NaN/Inf/Ausreißer) und wendet den Filter an. */
static bool readFilteredWeight(float &outGrams)
{
  if (!checkScaleConnection())
  {
    if (i2cErrorCount < 255)
      i2cErrorCount++;
    if (i2cErrorCount >= 5)
    {
      sensorOnline = false;
    }
    return false;
  }

  float raw = scale.getWeight();
  if (!std::isfinite(raw) || fabsf(raw) > 20000.0f)
  {
    if (i2cErrorCount < 255)
      i2cErrorCount++;
    return false;
  }

  i2cErrorCount = 0;
  sensorOnline = true;

  if (filterCount > 0)
  {
    float sum = 0.0f;
    for (size_t i = 0; i < filterCount; i++)
    {
      sum += weightBuffer[i];
    }
    float currentAvg = sum / (float)filterCount;
    if (fabsf(raw - currentAvg) > 1.5f)
    {
      resetFilter();
      registerActivity();
    }
  }

  weightBuffer[filterIndex] = raw;
  filterIndex = (filterIndex + 1) % FILTER_SIZE;
  if (filterCount < FILTER_SIZE)
  {
    filterCount++;
  }

  float total = 0.0f;
  for (size_t i = 0; i < filterCount; i++)
  {
    total += weightBuffer[i];
  }
  outGrams = total / (float)filterCount;
  return true;
}

/** @brief Prüft, ob alle Werte im Ringpuffer maximal 0,15 g auseinanderliegen. */
static bool isWeightStable()
{
  if (filterCount < FILTER_SIZE)
    return false;

  float minVal = weightBuffer[0];
  float maxVal = weightBuffer[0];
  for (size_t i = 1; i < FILTER_SIZE; i++)
  {
    if (weightBuffer[i] < minVal)
      minVal = weightBuffer[i];
    if (weightBuffer[i] > maxVal)
      maxVal = weightBuffer[i];
  }
  return (maxVal - minVal) <= 0.15f;
}

// ============================================================================
// 4. LVGL 9 DISPLAY-TREIBER & UI
// ============================================================================

/** @brief Überträgt den gerenderten LVGL-Bildausschnitt per DMA/SPI an das ST7789-Display. */
static void my_disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
  uint32_t w = lv_area_get_width(area);
  uint32_t h = lv_area_get_height(area);

  M5Cardputer.Display.startWrite();
  M5Cardputer.Display.setAddrWindow(area->x1, area->y1, w, h);
  M5Cardputer.Display.pushPixels((uint16_t *)px_map, w * h, true);
  M5Cardputer.Display.endWrite();

  lv_display_flush_ready(disp);
}

/** @brief Aktualisiert den grafischen Batterie-Indikator und die Prozentanzeige oben rechts. */
static void update_battery_ui()
{
  int32_t batLevel = constrain(M5Cardputer.Power.getBatteryLevel(), 0, 100);
  bool isCharging = M5Cardputer.Power.isCharging();

  static constexpr size_t BAT_TXT_SIZE = 12;
  char batText[BAT_TXT_SIZE];
  snprintf(batText, sizeof(batText), "%d%%", (int)batLevel);
  lv_label_set_text(label_bat_pct, batText);

  int fillWidth = (batLevel * 20) / 100;
  if (fillWidth < 2 && batLevel > 0)
    fillWidth = 2;
  lv_obj_set_width(bat_fill, fillWidth);

  lv_color_t fillColor;
  if (isCharging)
  {
    fillColor = lv_color_hex(0x00E5FF);
  }
  else if (batLevel <= 20)
  {
    fillColor = lv_color_hex(0xFF4D4D);
  }
  else if (batLevel <= 50)
  {
    fillColor = lv_color_hex(0xFFD166);
  }
  else
  {
    fillColor = lv_color_hex(0x00FF88);
  }

  lv_obj_set_style_bg_color(bat_fill, fillColor, 0);
  lv_obj_set_style_text_color(label_bat_pct, isCharging ? lv_color_hex(0x00E5FF) : lv_color_hex(0xCCCCCC), 0);
}

/** @brief Erstellt alle LVGL-Widgets und richtet das Layout für 240x135 Pixel ein. */
static void setup_ui()
{
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x101418), 0);

  label_mode = lv_label_create(scr);
  lv_label_set_text(label_mode, "WIEGEN (g)");
  lv_obj_set_style_text_color(label_mode, lv_color_hex(0x4DA6FF), 0);
  lv_obj_align(label_mode, LV_ALIGN_TOP_LEFT, 8, 6);

  bat_tip = lv_obj_create(scr);
  lv_obj_remove_style_all(bat_tip);
  lv_obj_set_size(bat_tip, 2, 6);
  lv_obj_set_style_bg_color(bat_tip, lv_color_hex(0xAAAAAA), 0);
  lv_obj_set_style_bg_opa(bat_tip, LV_OPA_COVER, 0);
  lv_obj_align(bat_tip, LV_ALIGN_TOP_RIGHT, -8, 10);

  bat_body = lv_obj_create(scr);
  lv_obj_remove_style_all(bat_body);
  lv_obj_set_size(bat_body, 24, 12);
  lv_obj_set_style_border_width(bat_body, 1, 0);
  lv_obj_set_style_border_color(bat_body, lv_color_hex(0xAAAAAA), 0);
  lv_obj_set_style_radius(bat_body, 2, 0);
  lv_obj_align_to(bat_body, bat_tip, LV_ALIGN_OUT_LEFT_MID, -1, 0);

  bat_fill = lv_obj_create(bat_body);
  lv_obj_remove_style_all(bat_fill);
  lv_obj_set_size(bat_fill, 20, 8);
  lv_obj_set_style_bg_color(bat_fill, lv_color_hex(0x00FF88), 0);
  lv_obj_set_style_bg_opa(bat_fill, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(bat_fill, 1, 0);
  lv_obj_align(bat_fill, LV_ALIGN_LEFT_MID, 1, 0);

  label_bat_pct = lv_label_create(scr);
  lv_label_set_text(label_bat_pct, "100%");
  lv_obj_set_style_text_font(label_bat_pct, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(label_bat_pct, lv_color_hex(0xCCCCCC), 0);
  lv_obj_align_to(label_bat_pct, bat_body, LV_ALIGN_OUT_LEFT_MID, -5, 0);
  label_weight = lv_label_create(scr);
  lv_label_set_text(label_weight, "0.0 g");
  lv_obj_set_style_text_color(label_weight, lv_color_hex(0x00FF88), 0);
  lv_obj_set_style_text_font(label_weight, &lv_font_montserrat_36, 0);
  lv_obj_align(label_weight, LV_ALIGN_CENTER, 0, -14);

  label_sub = lv_label_create(scr);
  lv_label_set_text(label_sub, "");
  lv_obj_set_style_text_color(label_sub, lv_color_hex(0xFFD166), 0);
  lv_obj_align(label_sub, LV_ALIGN_CENTER, 0, 18);

  bar_load = lv_bar_create(scr);
  lv_obj_set_size(bar_load, 224, 10);
  lv_obj_align(bar_load, LV_ALIGN_BOTTOM_MID, 0, -24);
  lv_bar_set_range(bar_load, 0, 100);
  lv_obj_set_style_bg_color(bar_load, lv_color_hex(0x2A323D), LV_PART_MAIN);
  lv_obj_set_style_bg_color(bar_load, lv_color_hex(0x00FF88), LV_PART_INDICATOR);

  label_keys = lv_label_create(scr);
  lv_label_set_text(label_keys, "[OK] Tara  [U]nit  [P]cs  [C]alib");
  lv_obj_set_style_text_font(label_keys, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(label_keys, lv_color_hex(0x8899A6), 0);
  lv_obj_align(label_keys, LV_ALIGN_BOTTOM_MID, 0, -5);
}

// ============================================================================
// 5. TASTATUR-VERARBEITUNG
// ============================================================================

/** @brief Verarbeitet Tastendrücke (Zahleneingabe, OK-Tara, Einheiten-, Stückzähl- und Kalibriermodus). */
static void handle_keyboard()
{
  if (!M5Cardputer.Keyboard.isChange() || !M5Cardputer.Keyboard.isPressed())
    return;

  registerActivity();
  if (!sensorOnline)
    return;

  Keyboard_Class::KeysState status = M5Cardputer.Keyboard.keysState();

  // --- ZUSTAND A: Numerische Eingabe aktiv (Kalibrierung oder Stückzähl-Referenz) ---
  if (currentMode == AppMode::CALIBRATE || (currentMode == AppMode::COUNT && unitPieceWeight <= 0.0f))
  {
    for (char c : status.word)
    {
      if (((c >= '0' && c <= '9') || c == '.') && inputLen < INPUT_MAX_LEN)
      {
        if (c == '.' && strchr(inputBuffer, '.') != nullptr)
          continue;
        inputBuffer[inputLen++] = c;
        inputBuffer[inputLen] = '\0';
      }
    }
    if (status.del && inputLen > 0)
    {
      inputBuffer[--inputLen] = '\0';
    }
    if (status.enter && inputLen > 0)
    {
      float val = strtof(inputBuffer, nullptr);
      float currentFiltered = 0.0f;

      if (val > 0.0f && std::isfinite(val) && readFilteredWeight(currentFiltered))
      {
        float measured = currentFiltered - zeroDriftOffset;

        if (currentMode == AppMode::CALIBRATE && fabsf(measured) > 0.5f)
        {
          float currentGap = scale.getGapValue();
          float newGap = currentGap * (measured / val);

          if (newGap > 1.0f && std::isfinite(newGap))
          {
            scale.setGapValue(newGap);
            prefs.begin("scale_cfg", false);
            prefs.putFloat("gap_val", newGap);
            prefs.end();
          }
          zeroDriftOffset = 0.0f;
          resetFilter();
          currentMode = AppMode::WEIGH;
          clearInputBuffer();
          lv_label_set_text(label_mode, useOunces ? "WIEGEN (oz)" : "WIEGEN (g)");
          setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "Kalibrierung gespeichert!");
        }
        else if (currentMode == AppMode::COUNT && measured > 0.1f)
        {
          unitPieceWeight = measured / val;
          clearInputBuffer();
        }
      }
    }
    if (status.fn || M5Cardputer.Keyboard.isKeyPressed('`'))
    {
      currentMode = AppMode::WEIGH;
      clearInputBuffer();
      lv_label_set_text(label_mode, useOunces ? "WIEGEN (oz)" : "WIEGEN (g)");
      setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "");
    }
    return;
  }

  // --- ZUSTAND B: OK-Taste -> Tara ausführen ---
  if (status.enter)
  {
    scale.setOffset();
    zeroDriftOffset = 0.0f;
    resetFilter();
    setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "Tara gesetzt");
    return;
  }

  // --- ZUSTAND C: Modus-Umschaltung ---
  if (M5Cardputer.Keyboard.isKeyPressed('u') || M5Cardputer.Keyboard.isKeyPressed('U'))
  {
    useOunces = !useOunces;
    if (currentMode == AppMode::WEIGH)
    {
      lv_label_set_text(label_mode, useOunces ? "WIEGEN (oz)" : "WIEGEN (g)");
    }
    setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "");
  }
  else if (M5Cardputer.Keyboard.isKeyPressed('p') || M5Cardputer.Keyboard.isKeyPressed('P'))
  {
    if (currentMode == AppMode::COUNT)
    {
      currentMode = AppMode::WEIGH;
      unitPieceWeight = 0.0f;
      lv_label_set_text(label_mode, useOunces ? "WIEGEN (oz)" : "WIEGEN (g)");
      setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "");
    }
    else
    {
      currentMode = AppMode::COUNT;
      unitPieceWeight = 0.0f;
      clearInputBuffer();
      lv_label_set_text(label_mode, "STUECKZAEHLUNG");
    }
  }
  else if (M5Cardputer.Keyboard.isKeyPressed('c') || M5Cardputer.Keyboard.isKeyPressed('C'))
  {
    currentMode = AppMode::CALIBRATE;
    clearInputBuffer();
    scale.setOffset();
    zeroDriftOffset = 0.0f;
    resetFilter();
    lv_label_set_text(label_mode, "KALIBRIERUNG");
  }
}

// ============================================================================
// 6. SETUP & 24/7 LOW-POWER HAUPTSCHLEIFE
// ============================================================================

/** @brief Systemstart: Drosselt CPU auf 80 MHz, deaktiviert Funk, startet Watchdog, LVGL & Waage. */
void setup()
{
  setCpuFrequencyMhz(80);
  WiFi.mode(WIFI_OFF);
  btStop();

  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);

  M5Cardputer.Display.setRotation(0);
  M5Cardputer.Display.setBrightness(BRIGHTNESS_ACTIVE);

  // ESP-IDF 5.x / Arduino-ESP32 v3 Watchdog-Initialisierung
  esp_task_wdt_config_t wdt_config = {
      .timeout_ms = WDT_TIMEOUT_MS,
      .idle_core_mask = 0,
      .trigger_panic = true};
  esp_task_wdt_init(&wdt_config);
  esp_task_wdt_add(nullptr);

  lv_init();
  lv_tick_set_cb(millis);

  lv_display_t *disp = lv_display_create(SCREEN_WIDTH, SCREEN_HEIGHT);
  lv_display_set_flush_cb(disp, my_disp_flush);
  lv_display_set_buffers(disp, draw_buf, nullptr, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);

  setup_ui();
  update_battery_ui();
  lastActivityMs = millis();

  while (!initScaleHardware())
  {
    setLabelIfChanged(label_weight, lastWeightText, sizeof(lastWeightText), "NO SENSOR");
    setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "Pruefe Grove-Kabel (Port A)...");
    lv_timer_handler();
    esp_task_wdt_reset();
    delay(250);
  }
  setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "");
}

/** @brief Nicht-blockierende 24/7-Hauptschleife mit adaptiver Abtastrate & Auto-Reconnect. */
void loop()
{
  esp_task_wdt_reset();

  M5Cardputer.update();
  handle_keyboard();

  if (M5Cardputer.BtnA.wasPressed())
  {
    registerActivity();
  }

  // 1. Auto-Reconnect bei I2C-Verbindungsabbruch
  static uint32_t last_reconnect_try = 0;
  if (!sensorOnline)
  {
    registerActivity();
    setLabelIfChanged(label_weight, lastWeightText, sizeof(lastWeightText), "I2C ERR");
    setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "Suche Waage...");
    if (millis() - last_reconnect_try >= 1000)
    {
      last_reconnect_try = millis();
      Wire.end();
      delay(10);
      if (initScaleHardware())
      {
        setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), "Waage wieder verbunden");
      }
    }
    lv_timer_handler();
    delay(20);
    return;
  }

  // 2. Abtastrate dynamisch anpassen (10 Hz aktiv, 2 Hz bei ausgeschaltetem Display)
  uint32_t measureInterval = (powerState == PowerState::SCREEN_OFF) ? 500 : 100;

  static uint32_t last_weight_update = 0;
  if (millis() - last_weight_update >= measureInterval)
  {
    last_weight_update = millis();

    float filteredRaw = 0.0f;
    if (readFilteredWeight(filteredRaw))
    {
      float grams = filteredRaw - zeroDriftOffset;

      // Begrenztes Auto-Zero-Tracking gegen Temperaturdrift
      static float prevGrams = 0.0f;
      if (currentMode == AppMode::WEIGH && isWeightStable())
      {
        if (fabsf(grams) > 0.0f && fabsf(grams) < 1.5f && fabsf(grams - prevGrams) < 0.06f)
        {
          float candidateOffset = zeroDriftOffset + (grams * 0.25f);
          if (fabsf(candidateOffset) <= MAX_ZERO_DRIFT_G)
          {
            zeroDriftOffset = candidateOffset;
            grams = filteredRaw - zeroDriftOffset;
          }
        }
      }

      if (fabsf(grams - prevGrams) > 0.5f)
      {
        registerActivity();
      }
      prevGrams = grams;

      // RGB-LED nur im aktiven Zustand betreiben
      if (powerState == PowerState::ACTIVE)
      {
        bool stable = isWeightStable();
        if (stable != lastStableState)
        {
          lastStableState = stable;
          scale.setLEDColor(stable ? 0x00FF00 : 0xFF8800);
        }
      }

      // UI-Updates nur rendern, wenn das Display eingeschaltet ist
      if (powerState != PowerState::SCREEN_OFF)
      {
        if (fabsf(grams) < 0.08f)
          grams = 0.0f;

        float rawPct = (grams / MAX_SCALE_GRAMS) * 100.0f;
        int pct = constrain((int)rawPct, 0, 100);
        lv_bar_set_value(bar_load, pct, LV_ANIM_OFF);
        char weightBuf[WEIGHT_CACHE_SIZE];
        char subBuf[SUB_CACHE_SIZE];
        if (currentMode == AppMode::CALIBRATE)
        {
          snprintf(weightBuf, sizeof(weightBuf), "%.1f g", grams);
          snprintf(subBuf, sizeof(subBuf), "Gewicht & g eingeben: %s_", inputBuffer);
          setLabelIfChanged(label_weight, lastWeightText, sizeof(lastWeightText), weightBuf);
          setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), subBuf);
        }
        else if (currentMode == AppMode::COUNT)
        {
          if (unitPieceWeight <= 0.0f)
          {
            snprintf(weightBuf, sizeof(weightBuf), "%.1f g", grams);
            snprintf(subBuf, sizeof(subBuf), "Menge auflegen & Zahl: %s_", inputBuffer);
            setLabelIfChanged(label_weight, lastWeightText, sizeof(lastWeightText), weightBuf);
            setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), subBuf);
          }
          else
          {
            int pieces = (int)lroundf(grams / unitPieceWeight);
            snprintf(weightBuf, sizeof(weightBuf), "%d Stk.", pieces);
            snprintf(subBuf, sizeof(subBuf), "Gesamt: %.1f g (%.2f g/Stk)", grams, unitPieceWeight);
            setLabelIfChanged(label_weight, lastWeightText, sizeof(lastWeightText), weightBuf);
            setLabelIfChanged(label_sub, lastSubText, sizeof(lastSubText), subBuf);
          }
        }
        else
        {
          if (useOunces)
          {
            snprintf(weightBuf, sizeof(weightBuf), "%.2f oz", grams * 0.03527396f);
          }
          else
          {
            snprintf(weightBuf, sizeof(weightBuf), "%.1f g", grams);
          }
          setLabelIfChanged(label_weight, lastWeightText, sizeof(lastWeightText), weightBuf);
        }
      }
    }
  }
  // 3. Batterie-Status & Power-Management alle 5 Sekunden prüfen
  static uint32_t last_bat_update = 0;
  if (millis() - last_bat_update >= 5000)
  {
    last_bat_update = millis();
    update_battery_ui();
    updatePowerManagement(M5Cardputer.Power.isCharging());
  }
  // 4. LVGL-Rendering
  if (powerState != PowerState::SCREEN_OFF)
  {
    lv_timer_handler();
    delay(10);
  }
  else
  {
    delay(50);
  }
}