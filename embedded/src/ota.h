#pragma once

// Обновление прошивки по воздуху (OTA).
//
// Команда приходит в <base>/ota (QoS 1):
//   {"id":N, "version":"v1.2.0", "url":"https://github.com/.../smsgate-fw-v1.2.0.bin",
//    "sha256":"<64 hex>", "size":N}
// Шлюз качает образ в свободный OTA-слот, считает SHA-256 на лету и переключается на
// новый слот, только если хеш совпал. Ход и результат — в <base>/ota-result:
//   {"id":N, "status":"progress", "progress":40}  ... {"status":"rebooting"}
//   после перезагрузки: {"status":"done"} или {"status":"rolled_back"}; ошибка — {"status":"error","error":"..."}
//
// Защита от «кирпича»: новая прошивка помечает себя рабочей только после подключения
// к MQTT. Не подключилась за OTA_CONFIRM_MS или перезагрузилась раньше — загрузчик
// возвращает предыдущую версию. URL принимается только с префиксом OTA_URL_PREFIX
// (релизы репозитория), так что даже чужая команда в MQTT не поставит чужой образ.

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Update.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <mbedtls/sha256.h>
#include "defaults.h"
#include "topics.h"

#ifndef OTA_URL_PREFIX
#define OTA_URL_PREFIX  "https://github.com/sidorovme/smsgate/releases/download/"
#endif
#ifndef OTA_CONFIRM_MS
#define OTA_CONFIRM_MS  300000   // сколько новая прошивка ждёт MQTT, прежде чем откатиться
#endif
#ifndef OTA_STALL_MS
#define OTA_STALL_MS    20000    // обрыв скачивания: нет данных дольше
#endif

// ── Из main.cpp ──
extern PubSubClient mqtt;
extern Preferences  prefs;
void dbg(const char* fmt, ...);
void logEvent(const char* fmt, ...);

// Ядро Arduino по умолчанию сразу помечает новую прошивку рабочей. Возвращаем true —
// подтверждение делаем сами, после подключения к MQTT (otaOnMqttConnected).
extern "C" bool verifyRollbackLater() { return true; }

struct OtaJob {
    long   id = 0;
    String version;
    String url;
    String sha256;   // 64 hex, нижний регистр
    long   size = 0;
};

OtaJob   otaJob;
bool     otaQueued        = false;
long     otaLastId        = 0;      // дедупликация повторной доставки (QoS 1)
bool     otaPendingVerify = false;  // запущена новая прошивка, ещё не подтверждена

void publishOtaResult(long id, const char* status, const String& version,
                      int progress = -1, const String& error = "") {
    if (!mqtt.connected()) return;
    JsonDocument doc;
    doc["id"]      = id;
    doc["status"]  = status;
    doc["version"] = version;
    doc["running"] = FW_VERSION;
    if (progress >= 0) doc["progress"] = progress;
    if (error.length()) doc["error"] = error;
    String body;
    serializeJson(doc, body);
    mqtt.publish(topics.otaResult.c_str(), body.c_str());
}

// При старте: запущена ли новая (ещё не подтверждённая) прошивка.
void otaInit() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        otaPendingVerify = true;
        Serial.println("[OTA] New firmware, waiting for MQTT to confirm");
    }
}

// После каждого подключения к MQTT: подтвердить новую прошивку и сообщить итог обновления.
void otaOnMqttConnected() {
    if (otaPendingVerify) {
        esp_ota_mark_app_valid_cancel_rollback();
        otaPendingVerify = false;
        logEvent("OTA confirmed");
    }

    // Обновление, начатое до перезагрузки: какую версию ставили и что запустилось.
    String target = prefs.getString("ota_ver", "");
    if (target.length() == 0) return;
    long id = prefs.getLong("ota_id", 0);
    prefs.remove("ota_ver");
    prefs.remove("ota_id");
    if (target == FW_VERSION) {
        dbg("OTA: running %s", FW_VERSION);
        publishOtaResult(id, "done", target);
    } else {
        logEvent("OTA rolled back");
        dbg("OTA: %s did not start, rolled back to %s", target.c_str(), FW_VERSION);
        publishOtaResult(id, "rolled_back", target);
    }
}

// Из loop(): новая прошивка не дождалась MQTT — откат на предыдущую.
void otaCheckConfirmTimeout() {
    if (!otaPendingVerify || millis() < OTA_CONFIRM_MS) return;
    Serial.println("[OTA] Not confirmed in time, rolling back");
    logEvent("OTA no MQTT");
    delay(500);
    esp_ota_mark_app_invalid_rollback_and_reboot();
}

// Разбор команды из <base>/ota (в MQTT callback — только проверка и постановка в очередь).
void enqueueOta(const byte* payload, unsigned int length) {
    JsonDocument doc;
    if (deserializeJson(doc, payload, length)) return;

    OtaJob job;
    job.id      = doc["id"] | 0L;
    job.version = doc["version"].as<String>();
    job.url     = doc["url"].as<String>();
    job.sha256  = doc["sha256"].as<String>();
    job.size    = doc["size"] | 0L;
    if (job.id == 0 || job.id == otaLastId) return;
    otaLastId = job.id;
    job.sha256.toLowerCase();

    String err;
    if (otaQueued)                                  err = "update already in progress";
    else if (!job.url.startsWith(OTA_URL_PREFIX))   err = "url not allowed";
    else if (job.sha256.length() != 64)             err = "bad sha256";
    else if (job.version.length() == 0)             err = "no version";
    else if (job.version == FW_VERSION)             err = "already running this version";
    if (err.length()) {
        dbg("OTA %s rejected: %s", job.version.c_str(), err.c_str());
        publishOtaResult(job.id, "error", job.version, -1, err);
        return;
    }
    otaJob = job;
    otaQueued = true;
}

// Скачивание в свободный слот с проверкой SHA-256. true — слот готов к загрузке.
bool otaDownload(const OtaJob& job, String& err) {
    WiFiClientSecure client;
    client.setInsecure();  // целостность обеспечивает SHA-256 из команды
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);  // GitHub отдаёт 302 на CDN
    http.setTimeout(15000);
    if (!http.begin(client, job.url)) { err = "bad url"; return false; }

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        err = "HTTP " + String(code);
        http.end();
        return false;
    }
    int len = http.getSize();
    if (len <= 0 || (job.size > 0 && len != job.size)) {
        err = "bad size " + String(len);
        http.end();
        return false;
    }
    if (!Update.begin(len)) {
        err = String("no space: ") + Update.errorString();
        http.end();
        return false;
    }

    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts_ret(&sha, 0);

    WiFiClient* stream = http.getStreamPtr();
    static uint8_t buf[2048];
    int done = 0, reported = 0;
    uint32_t lastData = millis();
    while (done < len) {
        esp_task_wdt_reset();
        size_t avail = stream->available();
        if (avail == 0) {
            if (millis() - lastData > OTA_STALL_MS) { err = "download stalled"; break; }
            mqtt.loop();
            delay(5);
            continue;
        }
        int n = stream->readBytes(buf, min(avail, sizeof(buf)));
        if (n <= 0) continue;
        if (Update.write(buf, n) != (size_t)n) {
            err = String("flash write: ") + Update.errorString();
            break;
        }
        mbedtls_sha256_update_ret(&sha, buf, n);
        done += n;
        lastData = millis();

        int pct = (int)((int64_t)done * 100 / len);
        if (pct >= reported + 20 && pct < 100) {
            reported = pct - pct % 20;
            publishOtaResult(job.id, "progress", job.version, reported);
        }
        mqtt.loop();
    }
    http.end();

    uint8_t digest[32];
    mbedtls_sha256_finish_ret(&sha, digest);
    mbedtls_sha256_free(&sha);

    if (err.length() == 0) {
        char hex[65];
        for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", digest[i]);
        if (job.sha256 != hex) err = "sha256 mismatch";
    }
    if (err.length()) {
        Update.abort();
        return false;
    }
    if (!Update.end()) {  // проверяет образ и делает новый слот загрузочным
        err = String("finalize: ") + Update.errorString();
        return false;
    }
    return true;
}

// Из loop(): выполнить поставленное обновление.
void otaProcess() {
    if (!otaQueued) return;
    OtaJob job = otaJob;

    Serial.printf("[OTA] %s -> %s from %s\n", FW_VERSION, job.version.c_str(), job.url.c_str());
    logEvent("OTA %s", job.version.c_str());
    dbg("OTA %s -> %s: downloading", FW_VERSION, job.version.c_str());
    publishOtaResult(job.id, "progress", job.version, 0);

    String err;
    uint32_t start = millis();
    bool ok = otaDownload(job, err);
    otaQueued = false;
    if (!ok) {
        logEvent("OTA FAIL");
        dbg("OTA %s failed: %s", job.version.c_str(), err.c_str());
        publishOtaResult(job.id, "error", job.version, -1, err);
        return;
    }

    dbg("OTA %s: downloaded and verified in %lu s, rebooting",
        job.version.c_str(), (unsigned long)((millis() - start) / 1000));
    prefs.putString("ota_ver", job.version);   // итог сообщим после перезагрузки
    prefs.putLong("ota_id", job.id);
    logEvent("OTA ok, reboot");
    publishOtaResult(job.id, "rebooting", job.version, 100);
    mqtt.publish(topics.availability.c_str(), "offline", true);
    for (int i = 0; i < 10; i++) { mqtt.loop(); delay(50); }
    ESP.restart();
}
