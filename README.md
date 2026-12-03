# SMS Gateway

SMS-шлюз на базе ESP32 + SIM900: принимает входящие SMS, передаёт через MQTT на бэкенд, который парсит PDU, склеивает multipart-сообщения и отправляет уведомления в Telegram.

## Архитектура

```
┌─────────────┐     UART       ┌─────────────┐     MQTT              ┌─────────────┐     HTTPS      ┌──────────┐
│   SIM900    │ ─────────────▶ │   ESP32 #1  │ ── sms/incoming/gw1 ─▶│             │ ──────────────▶│ Telegram │
│  GSM-модем  │   AT-команды   │  Прошивка   │                       │   Backend   │   Bot API      │ Bot #1   │
└─────────────┘                └─────────────┘                       │   Python    │                └──────────┘
                                                                     │             │
┌─────────────┐     UART       ┌─────────────┐                       │             │     HTTPS      ┌──────────┐
│   SIM900    │ ─────────────▶ │   ESP32 #2  │ ── sms/incoming/gw2 ─▶│             │ ──────────────▶│ Telegram │
│  GSM-модем  │   AT-команды   │  Прошивка   │                       │             │   Bot API      │ Bot #2   │
└─────────────┘                └─────────────┘                       └──────┬──────┘                └──────────┘
                                                                            │
                                                                       ┌────▼────┐
                                                                       │ SQLite  │
                                                                       └─────────┘
```

## Структура проекта

```
smsgate/
├── embedded/              # Прошивка ESP32 (PlatformIO)
│   ├── platformio.ini
│   ├── version.py         # Версия прошивки (тег / git describe) → FW_VERSION
│   └── src/
│       ├── main.cpp       # Основная логика
│       ├── settings.h     # Настройки устройства в NVS + USB-консоль
│       ├── defaults.h     # Общие значения (пины, таймауты)
│       ├── topics.h       # MQTT-топики от mqtt_base
│       ├── ota.h          # Обновление по воздуху с откатом
│       ├── display.h      # OLED: статус и журнал событий
│       └── config.h.sample  # Необязательные начальные настройки (не в git)
│
├── backend/               # Бэкенд на Python (Raspberry Pi)
│   ├── main.py            # Точка входа, MQTT-клиент
│   ├── pdu_parser.py      # Парсинг SMS PDU (SMSC, отправитель, UDH, текст)
│   ├── db.py              # SQLite: хранение частей, склейка multipart
│   ├── telegram.py        # Отправка уведомлений в Telegram
│   ├── config.py          # Загрузка конфигурации из gateways.yaml
│   ├── gateways.yaml.example  # Пример конфигурации шлюзов
│   ├── requirements.txt   # Python-зависимости
│   └── smsgate-backend.service  # systemd unit-файл
│
└── README.md
```

## Embedded (ESP32 + SIM900)

### Железо

- **ESP32-WROOM-32** — микроконтроллер с WiFi
- **SIM900** — GSM-модем для приёма SMS
- Подключение: UART (GPIO16 RX, GPIO17 TX)
- Управление питанием: GPIO4 (D4) — HIGH включает модем
- Питание: общий 5В блок (минимум 2.5А), ESP32 через Vin

### Что делает

1. Включает питание SIM900 через GPIO4 (D4 HIGH)
2. Подключается к WiFi и MQTT-брокеру
3. Слушает SIM900 по UART в PDU-режиме
4. При получении SMS (`+CMTI`) — читает PDU, публикует в свой MQTT-топик (например `sms/incoming/gate-1`)
5. Удаляет SMS с SIM-карты после успешной отправки
6. Каждые 30 сек опрашивает SIM на неотправленные SMS (ретрай)
7. Автоопределение baud rate SIM900 (115200 → 9600)
8. Публикует статус и доступность (keep-alive) в MQTT, принимает команды из MQTT (см. ниже)

### MQTT-топики

Для шлюза с базовым именем `<gw>` (например `gate-1`):

| Топик | Направление | Описание |
|---|---|---|
| `sms/incoming/<gw>` | публикация | Входящее SMS в формате PDU (JSON, см. ниже) |
| `sms/status/<gw>` | публикация (retained) | JSON-метрики: uptime, RSSI, IP, кол-во SMS, heap, состояние модема. Обновляется каждые 30 сек |
| `sms/status/<gw>/availability` | публикация (retained, LWT) | `online` / `offline` — keep-alive. `offline` выставляется брокером автоматически при обрыве связи (Last Will) |
| `sms/cmd/<gw>` | подписка | Команды устройству (см. ниже) |

**Команды** (payload — обычный текст в `sms/cmd/<gw>`):

| Команда | Действие |
|---|---|
| `reboot` | Перезагрузка ESP32 |
| `reset-modem` | Power cycle SIM900: выкл → вкл питание, переинициализация |
| `status` | Немедленно опубликовать статус в `sms/status/<gw>` |

Пример: `mosquitto_pub -h <broker> -t sms/cmd/gate-1 -m reboot`

### MQTT-сообщение

```json
{
  "pdu": "07919995599999F9440C91...",
  "device_id": "gate-01",
  "sim_index": 1
}
```

### Сборка и прошивка

Прошивка одна на все шлюзы: настройки устройства хранятся в NVS и переживают перепрошивку.

```bash
cd embedded
pio run -t upload           # первая прошивка — по USB
pio device monitor          # логи и консоль настроек
```

Новое устройство настраивается в консоли (115200), значения применяются после `reboot`:

```
set wifi_ssid MyWiFi
set wifi_pass secret
set mqtt_host 192.168.1.2
set mqtt_user gate          # если брокер требует логин
set mqtt_pass secret
set name gate-1             # по умолчанию gate-<MAC>; топики — sms/<name> (или set mqtt_base ...)
show
reboot
```

Вместо консоли можно положить `src/config.h` (шаблон — `config.h.sample`): при первом старте
его значения переносятся в NVS, уже заданные ключи не перезаписываются.

### Обновление по воздуху (OTA)

1. Поставить тег: `git tag fw-v1.2.0 && git push origin fw-v1.2.0`.
2. GitHub Actions (`.github/workflows/firmware.yml`) соберёт общую прошивку и создаст релиз
   с `smsgate-fw-v1.2.0.bin` и `firmware.json` (версия, SHA-256, размер).
3. В Telegram-боте шлюза: `/update` (последний релиз) или `/update v1.2.0`.

Шлюз скачивает образ с GitHub в свободный слот, проверяет SHA-256 и перезагружается.
Новая версия считается рабочей, только когда подключится к MQTT; иначе (или при сбое
на старте) загрузчик возвращает предыдущую версию, бот сообщает об откате.
Принимаются только ссылки на релизы этого репозитория (`OTA_URL_PREFIX` в `ota.h`).
Брокер MQTT должен требовать пароль: кто может писать в `<base>/ota` и `<base>/cmd`,
тот управляет шлюзом.

## Backend (Python)

### Что делает

1. Подписывается на MQTT-топики всех шлюзов (из `gateways.yaml`)
2. Парсит PDU — извлекает отправителя, текст, timestamp, UDH (multipart-информация)
3. Поддерживаемые кодировки: **UCS-2** (Unicode), **GSM 7-bit**
4. Маршрутизирует SMS в нужный Telegram-чат по MQTT-топику
5. Multipart SMS — сохраняет части, при получении всех — склеивает и отправляет
6. Автоочистка незавершённых multipart через 5 минут
7. Отслеживает доступность шлюзов (`sms/status/<gw>/availability`) и шлёт в Telegram алерт при уходе в offline / возврате online

### Настройка

Скопировать пример конфигурации и заполнить значения:

```bash
cd backend
cp gateways.yaml.example gateways.yaml
```

`gateways.yaml` — описание шлюзов и их привязка к Telegram:

```yaml
mqtt:
  broker: "192.168.1.2"
  port: 1883

db_path: "sms.db"
multipart_timeout_sec: 300

gateways:
  - name: "gate-1"
    mqtt_topic: "sms/incoming/gate-1"
    telegram_bot_token: "123456:ABC-DEF..."
    telegram_chat_id: "-100123456789"

  - name: "gate-2"
    mqtt_topic: "sms/incoming/gate-2"
    telegram_bot_token: "654321:XYZ-UVW..."
    telegram_chat_id: "-100987654321"
```

Каждый шлюз публикует SMS в свой MQTT-топик, бэкенд маршрутизирует их в соответствующий Telegram-бот/чат.

Путь к конфигу можно переопределить через переменную окружения `SMSGATE_CONFIG`.

### Установка и запуск

```bash
cd backend
python3 -m venv venv
source venv/bin/activate
pip install -r requirements.txt
cp gateways.yaml.example gateways.yaml  # заполнить свои значения
python main.py
```

### Запуск как systemd-сервис

```bash
sudo cp smsgate-backend.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable smsgate-backend
sudo systemctl start smsgate-backend

# Логи
journalctl -u smsgate-backend -f
```

## Формат Telegram-уведомления

```
📩 New SMS

SIM: gate-01
Sender: +1234567890123
Time: 2026-02-11 23:42:50 +04:00

Текст сообщения (склеенный из всех частей)
```

## Схема подключения

```
ESP32 GPIO16 (RX) ◄──── SIM900 TX (3.3V TTL)
ESP32 GPIO17 (TX) ────► SIM900 RX
ESP32 GPIO4  (D4) ────► Управление питанием SIM900 (HIGH = вкл)
ESP32 GND ─────────────  SIM900 GND ─────── БП GND
ESP32 Vin ◄────────────────────────────────── БП 5V
SIM900 Vin ◄───────────────────────────────── БП 5V
```

> Если SIM900 имеет только 5В линии TX/RX — на линии SIM900 TX → ESP32 RX нужен делитель напряжения (1кОм + 2кОм).
