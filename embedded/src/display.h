#pragma once

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "defaults.h"
#include "settings.h"

// ── Extern-переменные из main.cpp ───────────────────
extern bool     sim900Ok;
extern bool     modemEnabled;
extern uint32_t modemSeenMs;
extern uint32_t smsForwarded;
extern uint32_t smsPending;
extern uint32_t startTime;
extern PubSubClient mqtt;

// ── Bitmap-иконки 8x8 ──────────────────────────────

// Clock — часы
static const uint8_t PROGMEM icon_clock[] = {
    0b00111100,
    0b01000010,
    0b10010001,
    0b10010001,
    0b10011101,
    0b10000001,
    0b01000010,
    0b00111100
};

// ── Объект дисплея ──────────────────────────────────

Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

// ── Геометрия двухцветной панели ────────────────────
// Верхние 16px — ЖЁЛТАЯ зона, ниже (y>=16) — СИНЯЯ. На стыке (~y=16) у панели
// физический зазор, поэтому ничего не рисуем поперёк него: заголовок держим
// целиком в жёлтой зоне, весь контент — в синей (с отступом от стыка).
static const int HEADER_H = 16;   // высота жёлтой зоны
static const int BODY_TOP = 18;   // первая строка контента в синей зоне
static const int CHAR_W   = 6;    // шрифт 5x7 + 1px между знаками

int bootY = BODY_TOP;  // текущая Y для boot-сообщений (в синей зоне)

// ── Журнал событий ──────────────────────────────────
// Вторая страница экрана: последние события, инициированные прошивкой (питание
// модема, перезагрузка ESP, команды), и то, что сообщил сам модем (строки "M:...").
// Страницы переключает кнопка BOOT; новое событие на время показывает журнал.
#ifndef EVENT_HOLD_MS
#define EVENT_HOLD_MS   15000   // сколько держать журнал после нового события
#endif

#define EVT_N      8            // строк журнала: страница целиком, 8 строк по 8px
#define EVT_TEXT   16           // 15 символов текста: "мм:сс " + 15 = 21 знак = ширина экрана
#define EVT_MAGIC  0x45565432UL // меняется вместе с раскладкой RTC-журнала

struct DisplayEvent {
    uint32_t sec;               // uptime на момент события
    char     text[EVT_TEXT];
};

// RTC-память переживает программную перезагрузку, watchdog и panic — после
// рестарта ESP видно, что ему предшествовало. Сбрасывается при включении питания.
RTC_NOINIT_ATTR DisplayEvent evtLog[EVT_N];
RTC_NOINIT_ATTR uint32_t evtHead;    // куда писать следующее событие
RTC_NOINIT_ATTR uint32_t evtCount;
RTC_NOINIT_ATTR uint32_t evtMagic;

enum DisplayPage { PAGE_STATUS, PAGE_EVENTS };
DisplayPage userPage       = PAGE_STATUS;  // выбранная кнопкой
uint32_t    eventShowMs    = 0;            // когда событие вывело журнал (0 — не выводило)
bool        displayBooting = true;         // пока идёт boot-экран, события только копятся

void displayEvents();
void displayStatus();

// ── Хелперы ─────────────────────────────────────────

void drawSeparator(int y) {
    oled.drawFastHLine(0, y, OLED_WIDTH, SSD1306_WHITE);
}

int rssiToPercent(int rssi) {
    int pct = 2 * (rssi + 100);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return pct;
}

// Ширина текста шрифтом 1x в пикселях (без пустого столбца после последнего знака).
int textWidth(const char* s) {
    int n = strlen(s);
    return n ? n * CHAR_W - 1 : 0;
}

// Строки статуса: метка из 5 знаков ("WIFI:"), значения — одной колонкой с x=36,
// статус прижат вправо.
static const int VALUE_X = 6 * CHAR_W;

// Значение обрезается, чтобы между ним и статусом осталось не меньше 3px.
void drawRow(int y, const char* label, const char* value, const char* status) {
    oled.setCursor(0, y);
    oled.print(label);
    int valueX = VALUE_X;
    int statusX = OLED_WIDTH - textWidth(status);
    int room = (statusX - 3 - valueX + 1) / CHAR_W;  // сколько знаков значения влезает
    if (room > 0) {
        char buf[22];
        snprintf(buf, sizeof(buf), "%.*s", room < 21 ? room : 21, value);
        oled.setCursor(valueX, y);
        oled.print(buf);
    }
    oled.setCursor(statusX, y);
    oled.print(status);
}

// Полужирный текст: каждый знак рисуется дважды со сдвигом на 1px,
// шаг 7px (пробел — 4px). Возвращает ширину; draw=false — только измерить.
int drawBold(int x, int y, const char* s, bool draw = true) {
    int cx = x;
    for (const char* p = s; *p; p++) {
        if (*p == ' ') { cx += 4; continue; }
        if (draw) {
            oled.drawChar(cx,     y, *p, SSD1306_WHITE, SSD1306_WHITE, 1);
            oled.drawChar(cx + 1, y, *p, SSD1306_WHITE, SSD1306_WHITE, 1);
        }
        cx += 7;
    }
    return cx - x - 1;
}

// Сколько времени назад: 15s / 12m / 3h / 2d.
void formatAgo(uint32_t sec, char* buf, size_t n) {
    unsigned long s = sec;
    if (s < 60)         snprintf(buf, n, "%lus", s);
    else if (s < 3600)  snprintf(buf, n, "%lum", s / 60);
    else if (s < 86400) snprintf(buf, n, "%luh", s / 3600);
    else                snprintf(buf, n, "%lud", s / 86400);
}

// Счётчик для экрана: до 1000 как есть, дальше 1k..999k.
void formatCount(uint32_t v, char* buf, size_t n) {
    if (v < 1000) snprintf(buf, n, "%lu", (unsigned long)v);
    else          snprintf(buf, n, "%luk", (unsigned long)(v / 1000));
}

void drawHeader() {
    // Инверсная строка во всю жёлтую зону (0..15): слева имя шлюза, справа версия
    // прошивки. Имя обрезается, если не помещается перед версией.
    int y = (HEADER_H - 8) / 2;   // вертикальный центр 8px строки → y=4

    oled.fillRect(0, 0, OLED_WIDTH, HEADER_H, SSD1306_WHITE);
    oled.setTextColor(SSD1306_BLACK);

    char ver[15];
    snprintf(ver, sizeof(ver), "%s", FW_VERSION);
    int verX = OLED_WIDTH - 2 - textWidth(ver);
    oled.setCursor(verX, y);
    oled.print(ver);

    int room = (verX - 2 - CHAR_W) / CHAR_W;   // знаков имени: x=2 и пробел до версии
    char name[22];
    snprintf(name, sizeof(name), "%.*s", room > 0 ? (room < 21 ? room : 21) : 0, cfg.name.c_str());
    oled.setCursor(2, y);
    oled.print(name);

    oled.setTextColor(SSD1306_WHITE);
}

void formatUptime(uint32_t sec, char* buf) {
    uint32_t days = sec / 86400;
    uint32_t hours = (sec % 86400) / 3600;
    uint32_t mins = (sec % 3600) / 60;
    uint32_t secs = sec % 60;

    if (days > 0) {
        sprintf(buf, "%lud %02lu:%02lu:%02lu", days, hours, mins, secs);
    } else {
        sprintf(buf, "%02lu:%02lu:%02lu", hours, mins, secs);
    }
}

// Отметка времени события: до часа "мм:сс", дальше "ЧhММ", дальше дни.
void formatStamp(uint32_t sec, char* buf, size_t n) {
    unsigned long s = sec;
    if (s < 3600)        snprintf(buf, n, "%02lu:%02lu", s / 60, s % 60);
    else if (s < 360000) snprintf(buf, n, "%luh%02lu", s / 3600, (s % 3600) / 60);
    else                 snprintf(buf, n, "%lud", s / 86400);
}

// Нижняя строка статус-страницы: uptime + свободная куча.
void drawFooter() {
    drawSeparator(54);
    oled.drawBitmap(0, 56, icon_clock, 8, 8, SSD1306_WHITE);

    char uptimeBuf[24];
    uint32_t sec = (millis() - startTime) / 1000;
    formatUptime(sec, uptimeBuf);
    oled.setCursor(10, 56);
    oled.print(uptimeBuf);

    // Heap по правому краю в KB
    char heapBuf[12];
    snprintf(heapBuf, sizeof(heapBuf), "%luKB", (unsigned long)(ESP.getFreeHeap() / 1024));
    oled.setCursor(OLED_WIDTH - textWidth(heapBuf), 56);
    oled.print(heapBuf);
}

// ── Страницы ─────────────────────────────────────────

// Что показывать сейчас: журнал после свежего события, иначе выбранное кнопкой.
DisplayPage visiblePage() {
    if (eventShowMs != 0) {
        if (millis() - eventShowMs < EVENT_HOLD_MS) return PAGE_EVENTS;
        eventShowMs = 0;
    }
    return userPage;
}

void displayRedraw() {
    if (visiblePage() == PAGE_EVENTS) displayEvents();
    else displayStatus();
}

// Кнопка: переключить страницу (если журнал выведен событием — вернуться к статусу).
void displayNextPage() {
    if (displayBooting) return;
    userPage = (visiblePage() == PAGE_STATUS) ? PAGE_EVENTS : PAGE_STATUS;
    eventShowMs = 0;
    displayRedraw();
}

// Опрос кнопки BOOT из loop(): нажатие засчитывается после 30 мс устойчивого
// низкого уровня, следующее — только после отпускания.
void displayButtonPoll() {
    static bool     stable    = HIGH;
    static bool     last      = HIGH;
    static uint32_t changedMs = 0;
    bool now = digitalRead(PAGE_BUTTON_PIN);
    if (now != last) {
        last = now;
        changedMs = millis();
    }
    if (now != stable && millis() - changedMs >= 30) {
        stable = now;
        if (stable == LOW) displayNextPage();
    }
}

// ── Функции дисплея ─────────────────────────────────

// Добавить строку в журнал событий и сразу показать его (текст — ASCII, до 15 символов).
// Рисуем немедленно: после события обычно идёт блокирующий код (delay, AT-диалог).
void displayLogEvent(const char* text) {
    DisplayEvent& e = evtLog[evtHead];
    e.sec = (millis() - startTime) / 1000;
    snprintf(e.text, sizeof(e.text), "%s", text);
    evtHead = (evtHead + 1) % EVT_N;
    if (evtCount < EVT_N) evtCount++;

    if (displayBooting) return;
    eventShowMs = millis() | 1;   // 0 зарезервирован под «не выводило»
    displayEvents();
}

void displayInit() {
    // Журнал событий: после включения питания (или мусора в RTC-памяти) начинаем с чистого.
    if (esp_reset_reason() == ESP_RST_POWERON || evtMagic != EVT_MAGIC ||
        evtHead >= EVT_N || evtCount > EVT_N) {
        evtHead = 0;
        evtCount = 0;
        evtMagic = EVT_MAGIC;
    }
    for (int i = 0; i < EVT_N; i++) evtLog[i].text[EVT_TEXT - 1] = '\0';

    // Кнопка BOOT (GPIO0): на плате уже есть подтяжка к 3.3 В, нажатие — к земле.
    // Держать её при сбросе нельзя — ESP уйдёт в режим прошивки.
    pinMode(PAGE_BUTTON_PIN, INPUT_PULLUP);

    Wire.begin(OLED_SDA, OLED_SCL);

    if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
        Serial.println("[OLED] Init FAILED");
        return;
    }

    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);

    // Заголовок с именем шлюза и версией на всю жёлтую зону
    drawHeader();

    oled.display();
    Serial.println("[OLED] Init OK");
}

void displayBoot(const char* label, bool ok) {
    oled.setCursor(0, bootY);
    oled.print(label);
    oled.print("...");

    // [OK] или [FAIL] по правому краю
    const char* status = ok ? "[OK]" : "[FAIL]";
    int statusX = OLED_WIDTH - strlen(status) * 6;
    oled.setCursor(statusX, bootY);
    oled.print(status);

    oled.display();
    bootY += 9;
}

void displayBootReady() {
    drawSeparator(bootY);

    oled.setCursor(0, bootY + 3);
    oled.print("Ready!");

    oled.display();

    // Загрузка окончена: дальше события рисуются сразу; первым показываем журнал
    // (в нём причина старта ESP и то, что прошивка делала с модемом при загрузке).
    displayBooting = false;
    eventShowMs = millis() | 1;
}

// ── Макет статус-страницы ───────────────────────────
// Стык цветов (y=16) не пересекает ни один элемент.
//
//  y= 0..15  gate-Yauheni        v1.0.2   инверсный заголовок (== жёлтая зона)
//  ── стык цветов на y=16 ──
//  y=18      WIFI: HomeNet           66%  сигнал или "off"
//  y=27      MQTT: 10.9.7.15          OK  или "off"
//  y=36      GATW: AT                12s  модем отвечает, последний ответ N назад;
//                                         "off" — выключен командой, "--" — ещё не отвечал
//  y=45      SMS : 12 ok / 3 q            полужирным: передано в MQTT / ждут на SIM
//  y=54      ──────────────────────────   разделитель
//  y=56      🕐 2d 05:32:10        234KB  uptime + heap → до y=63

void displayStatus() {
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);

    drawHeader();

    char status[12];

    // ── WiFi: сеть и сигнал ──
    if (WiFi.status() == WL_CONNECTED) snprintf(status, sizeof(status), "%d%%", rssiToPercent(WiFi.RSSI()));
    else snprintf(status, sizeof(status), "off");
    drawRow(18, "WIFI:", cfg.wifiSsid.length() ? cfg.wifiSsid.c_str() : "not set", status);

    // ── MQTT: адрес брокера (без порта) ──
    drawRow(27, "MQTT:", cfg.mqttHost.length() ? cfg.mqttHost.c_str() : "not set",
            mqtt.connected() ? "OK" : "off");

    // ── Модем: отвечает ли и сколько назад прислал последний байт ──
    if (!modemEnabled) {
        drawRow(36, "GATW:", "off", "");
    } else if (modemSeenMs == 0) {
        drawRow(36, "GATW:", "--", "");
    } else {
        formatAgo((millis() - modemSeenMs) / 1000, status, sizeof(status));
        drawRow(36, "GATW:", "AT", status);
    }

    // ── SMS: передано в MQTT / ждут на SIM — полужирным, если влезает ──
    {
        char ok[8], queued[8], value[24];
        formatCount(smsForwarded, ok, sizeof(ok));
        formatCount(smsPending, queued, sizeof(queued));
        snprintf(value, sizeof(value), "%s ok / %s q", ok, queued);
        if (VALUE_X + drawBold(0, 45, value, false) <= OLED_WIDTH) {
            drawBold(0, 45, "SMS :");   // кончается на x=31, значение — с той же колонки x=36
            drawBold(VALUE_X, 45, value);
        } else {
            drawRow(45, "SMS :", value, "");
        }
    }

    drawFooter();
    oled.display();
}

// ── Макет страницы «События» ────────────────────────
// Вся страница под журнал: 8 строк по 8px, новые снизу; слева uptime события,
// "M:" — сообщил модем. Две строки в жёлтой зоне, шесть — в синей (с y=17).
//
//  y= 0      00:00 boot: power-on
//  y= 8      00:00 modem pwr cycle
//  ── стык цветов на y=16 ──
//  y=17..57  00:05 modem init OK ...

static const int EVT_Y[EVT_N] = {0, 8, 17, 25, 33, 41, 49, 57};

void displayEvents() {
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);

    if (evtCount == 0) {
        oled.setCursor(0, 0);
        oled.print("no events");
    }
    for (uint32_t i = 0; i < evtCount; i++) {
        const DisplayEvent& e = evtLog[(evtHead + EVT_N - evtCount + i) % EVT_N];
        char stamp[12];
        formatStamp(e.sec, stamp, sizeof(stamp));
        char line[24];
        snprintf(line, sizeof(line), "%-5.5s %s", stamp, e.text);
        oled.setCursor(0, EVT_Y[i]);
        oled.print(line);
    }

    oled.display();
}

// Перерисовка экрана из loop().
void displayTick() {
    displayRedraw();
}
