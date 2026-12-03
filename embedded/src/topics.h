#pragma once

#include <Arduino.h>

// Дерево MQTT-топиков шлюза: строится при старте от настройки mqtt_base (NVS,
// например "sms/gate-yauheni"); backend строит такие же топики из mqtt_base в gateways.yaml.
struct Topics {
    String incoming;       // входящие SMS (PDU)
    String status;         // метрики устройства (retained)
    String availability;   // online/offline (LWT, retained)
    String cmd;            // команды: reboot, reset-modem, modem-off, modem-on, status
    String send;           // задания на отправку SMS (JSON с PDU)
    String sendResult;     // результат отправки
    String report;         // отчёты о доставке (PDU)
    String ussd;           // USSD-запросы (JSON)
    String ussdResult;     // ответы на USSD
    String forward;        // управление переадресацией звонков (JSON)
    String forwardResult;  // состояние переадресации
    String debug;          // диагностические строки (не retained)
    String ota;            // команда обновления прошивки (JSON, см. ota.h)
    String otaResult;      // ход и итог обновления
};

Topics topics;

void buildTopics(const String& base) {
    topics.incoming      = base + "/incoming";
    topics.status        = base + "/status";
    topics.availability  = base + "/availability";
    topics.cmd           = base + "/cmd";
    topics.send          = base + "/send";
    topics.sendResult    = base + "/send-result";
    topics.report        = base + "/report";
    topics.ussd          = base + "/ussd";
    topics.ussdResult    = base + "/ussd-result";
    topics.forward       = base + "/forward";
    topics.forwardResult = base + "/forward-result";
    topics.debug         = base + "/debug";
    topics.ota           = base + "/ota";
    topics.otaResult     = base + "/ota-result";
}
