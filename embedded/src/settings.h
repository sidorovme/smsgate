#pragma once

// Настройки устройства в NVS (namespace "cfg"): переживают перепрошивку, в том
// числе по OTA, — одна прошивка на все шлюзы. Все значения хранятся строками.
// Меняются командами в USB-консоли (115200): help / show / set / unset / reboot.
// Новые значения применяются после перезагрузки.

#include <Arduino.h>
#include <Preferences.h>
#include <esp_mac.h>
#include "defaults.h"

#define SETTINGS_STR_(x) #x
#define SETTINGS_STR(x)  SETTINGS_STR_(x)

struct Settings {
    String   wifiSsid;
    String   wifiPass;
    String   mqttHost;
    uint16_t mqttPort = 1883;
    String   mqttUser;
    String   mqttPass;
    String   name;       // client id MQTT, заголовок экрана, device_id в сообщениях
    String   mqttBase;   // корень топиков: <mqttBase>/incoming, /status, ...
};

Settings cfg;   // загружается в settingsLoad(); после этого не меняется
                // (PubSubClient хранит указатель на cfg.mqttHost)

struct SettingDef {
    const char* key;     // ключ NVS (до 15 символов)
    const char* seed;    // значение из config.h — переносится в NVS, если ключа там нет
    bool        secret;  // не показывать значение в консоли
    const char* help;
};

static const SettingDef SETTING_DEFS[] = {
    {"wifi_ssid", WIFI_SSID,                false, "имя сети WiFi"},
    {"wifi_pass", WIFI_PASS,                true,  "пароль WiFi"},
    {"mqtt_host", MQTT_BROKER,              false, "адрес MQTT-брокера"},
    {"mqtt_port", SETTINGS_STR(MQTT_PORT),  false, "порт брокера (по умолчанию 1883)"},
    {"mqtt_user", MQTT_USER,                false, "логин MQTT (пусто — без авторизации)"},
    {"mqtt_pass", MQTT_PASS,                true,  "пароль MQTT"},
    {"name",      DEVICE_ID,                false, "имя шлюза (пусто — gate-<MAC>)"},
    {"mqtt_base", MQTT_BASE,                false, "корень топиков (пусто — sms/<имя>)"},
};
static const size_t SETTING_COUNT = sizeof(SETTING_DEFS) / sizeof(SETTING_DEFS[0]);

Preferences cfgPrefs;

const SettingDef* findSetting(const String& key) {
    for (size_t i = 0; i < SETTING_COUNT; i++) {
        if (key == SETTING_DEFS[i].key) return &SETTING_DEFS[i];
    }
    return nullptr;
}

// Значение ключа или "" (без isKey библиотека пишет в лог ошибку NOT_FOUND).
String settingGet(const char* key) {
    return cfgPrefs.isKey(key) ? cfgPrefs.getString(key, "") : String("");
}

// Имя по умолчанию: gate-<последние 3 байта MAC> — уникально без настройки.
String defaultName() {
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char buf[16];
    snprintf(buf, sizeof(buf), "gate-%02x%02x%02x", mac[3], mac[4], mac[5]);
    return String(buf);
}

// Загрузка настроек. Ключи, которых нет в NVS, заполняются значениями из config.h
// (если он был при сборке) — так прежние «именные» прошивки переезжают в NVS.
// Возвращает число перенесённых ключей.
int settingsLoad() {
    cfgPrefs.begin("cfg", false);

    int seeded = 0;
    for (size_t i = 0; i < SETTING_COUNT; i++) {
        const SettingDef& d = SETTING_DEFS[i];
        if (d.seed[0] != '\0' && !cfgPrefs.isKey(d.key)) {
            cfgPrefs.putString(d.key, d.seed);
            seeded++;
        }
    }

    cfg.wifiSsid = settingGet("wifi_ssid");
    cfg.wifiPass = settingGet("wifi_pass");
    cfg.mqttHost = settingGet("mqtt_host");
    long port    = settingGet("mqtt_port").toInt();
    cfg.mqttPort = (port > 0 && port < 65536) ? (uint16_t)port : 1883;
    cfg.mqttUser = settingGet("mqtt_user");
    cfg.mqttPass = settingGet("mqtt_pass");

    cfg.name = settingGet("name");
    cfg.name.trim();
    if (cfg.name.length() == 0) cfg.name = defaultName();

    cfg.mqttBase = settingGet("mqtt_base");
    cfg.mqttBase.trim();
    while (cfg.mqttBase.endsWith("/")) cfg.mqttBase.remove(cfg.mqttBase.length() - 1);
    if (cfg.mqttBase.length() == 0) {
        cfg.mqttBase = "sms/" + cfg.name;
        cfg.mqttBase.toLowerCase();
    }
    return seeded;
}

// ── USB-консоль ────────────────────────────────────────

void consoleHelp() {
    Serial.println("Commands:");
    Serial.println("  show                 current settings");
    Serial.println("  set <key> <value>    save setting (value may contain spaces)");
    Serial.println("  unset <key>          remove setting (default is used)");
    Serial.println("  reboot               restart to apply changes");
    Serial.println("Keys:");
    for (size_t i = 0; i < SETTING_COUNT; i++) {
        Serial.printf("  %-10s %s\n", SETTING_DEFS[i].key, SETTING_DEFS[i].help);
    }
}

void consoleShow() {
    Serial.printf("fw_version %s\n", FW_VERSION);
    for (size_t i = 0; i < SETTING_COUNT; i++) {
        const SettingDef& d = SETTING_DEFS[i];
        if (!cfgPrefs.isKey(d.key)) {
            Serial.printf("  %-10s (not set)\n", d.key);
        } else if (d.secret) {
            String v = cfgPrefs.getString(d.key, "");
            Serial.printf("  %-10s %s\n", d.key, v.length() ? "***" : "(empty)");
        } else {
            Serial.printf("  %-10s \"%s\"\n", d.key, cfgPrefs.getString(d.key, "").c_str());
        }
    }
    Serial.printf("Running with: name=%s base=%s broker=%s:%u\n",
                  cfg.name.c_str(), cfg.mqttBase.c_str(), cfg.mqttHost.c_str(), cfg.mqttPort);
}

void consoleExec(String line) {
    line.trim();
    if (line.length() == 0) return;

    int sp = line.indexOf(' ');
    String cmd  = sp == -1 ? line : line.substring(0, sp);
    String rest = sp == -1 ? String("") : line.substring(sp + 1);
    rest.trim();
    cmd.toLowerCase();

    if (cmd == "help" || cmd == "?") {
        consoleHelp();
    } else if (cmd == "show") {
        consoleShow();
    } else if (cmd == "set" || cmd == "unset") {
        int sp2 = rest.indexOf(' ');
        String key   = sp2 == -1 ? rest : rest.substring(0, sp2);
        String value = sp2 == -1 ? String("") : rest.substring(sp2 + 1);
        const SettingDef* d = findSetting(key);
        if (!d) {
            Serial.printf("Unknown key '%s', see help\n", key.c_str());
            return;
        }
        if (cmd == "set") {
            cfgPrefs.putString(d->key, value);
            Serial.printf("%s = %s (saved, reboot to apply)\n", d->key,
                          d->secret ? "***" : ("\"" + value + "\"").c_str());
        } else {
            cfgPrefs.remove(d->key);
            Serial.printf("%s removed (reboot to apply)\n", d->key);
        }
    } else if (cmd == "reboot") {
        Serial.println("Rebooting...");
        delay(200);
        ESP.restart();
    } else {
        Serial.printf("Unknown command '%s', type help\n", cmd.c_str());
    }
}

// Читает строку из USB-консоли без блокировки; вызывать часто (loop и долгие ожидания).
void consolePoll() {
    static String buf;
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r' || c == '\n') {
            if (buf.length() > 0) {
                String line = buf;
                buf = "";
                consoleExec(line);
            }
        } else if (buf.length() < 200) {
            buf += c;
        }
    }
}
