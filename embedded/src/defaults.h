#pragma once

// Значения, общие для всех шлюзов (железо одинаковое). Настройки конкретного
// устройства — WiFi, брокер, имя — хранятся в NVS (см. settings.h), поэтому одна
// прошивка подходит для всех устройств.
//
// Необязательный config.h (не в git, шаблон — config.h.sample) может:
//   - задать WIFI_SSID / WIFI_PASS / MQTT_BROKER / MQTT_PORT / MQTT_USER / MQTT_PASS /
//     DEVICE_ID / MQTT_BASE — при старте они переносятся в NVS, но только в те
//     ключи, которых там ещё нет (NVS главнее; менять — командой set в консоли);
//   - переопределить любое значение ниже.
#if __has_include("config.h")
#include "config.h"
#endif

// ── Начальные настройки устройства (переносятся в NVS) ──
#ifndef WIFI_SSID
#define WIFI_SSID     ""
#endif
#ifndef WIFI_PASS
#define WIFI_PASS     ""
#endif
#ifndef MQTT_BROKER
#define MQTT_BROKER   ""
#endif
#ifndef MQTT_PORT
#define MQTT_PORT     1883
#endif
#ifndef MQTT_USER
#define MQTT_USER     ""
#endif
#ifndef MQTT_PASS
#define MQTT_PASS     ""
#endif
#ifndef DEVICE_ID
#define DEVICE_ID     ""             // пусто — gate-<последние 6 hex MAC>
#endif
#ifndef MQTT_BASE
#define MQTT_BASE     ""             // пусто — sms/<имя в нижнем регистре>
#endif

// Версия прошивки: подставляет version.py (git describe или FW_VERSION из окружения)
#ifndef FW_VERSION
#define FW_VERSION    "dev"
#endif

// ── SIM900 UART ────────────────────────────────────────
#ifndef SIM_RX_PIN
#define SIM_RX_PIN    16   // ESP32 RX ← SIM900 TX
#endif
#ifndef SIM_TX_PIN
#define SIM_TX_PIN    17   // ESP32 TX → SIM900 RX
#endif
#ifndef SIM_BAUD
#define SIM_BAUD      115200
#endif
#ifndef SIM_POWER_PIN
#define SIM_POWER_PIN 4    // HIGH = питание модема включено
#endif

// ── OLED SSD1306 (I2C) ───────────────────────────────
#ifndef OLED_SDA
#define OLED_SDA           21
#endif
#ifndef OLED_SCL
#define OLED_SCL           22
#endif
#ifndef OLED_ADDR
#define OLED_ADDR          0x3C
#endif
#ifndef OLED_WIDTH
#define OLED_WIDTH         128
#endif
#ifndef OLED_HEIGHT
#define OLED_HEIGHT        64
#endif
#ifndef DISPLAY_UPDATE_MS
#define DISPLAY_UPDATE_MS  1000
#endif
#ifndef PAGE_BUTTON_PIN
#define PAGE_BUTTON_PIN    0      // кнопка BOOT на плате: переключает страницы экрана
#endif

// ── Таймауты (мс) ─────────────────────────────────────
#ifndef AT_TIMEOUT
#define AT_TIMEOUT         2000
#endif
#ifndef WIFI_RETRY_MS
#define WIFI_RETRY_MS      5000
#endif
#ifndef MQTT_RETRY_MS
#define MQTT_RETRY_MS      5000   // пауза между попытками реконнекта к брокеру
#endif
#ifndef POLL_INTERVAL_MS
#define POLL_INTERVAL_MS   30000  // опрос SIM на неотправленные SMS
#endif
#ifndef STATUS_INTERVAL_MS
#define STATUS_INTERVAL_MS 30000  // публикация статуса в MQTT
#endif
#ifndef WDT_TIMEOUT_SEC
#define WDT_TIMEOUT_SEC    60
#endif
