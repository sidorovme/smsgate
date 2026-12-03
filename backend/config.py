"""
Configuration loader — reads gateways.yaml and exposes settings.
"""

import os
import sys

import yaml


def _load(path: str) -> dict:
    with open(path, "r", encoding="utf-8") as f:
        return yaml.safe_load(f)


_CONFIG_PATH = os.environ.get("SMSGATE_CONFIG", "gateways.yaml")

# Числовые настройки, которые можно задать переменной окружения (имя = ключ в верхнем регистре).
_TUNABLES = (
    "multipart_timeout_sec", "send_max_parts", "send_rate_limit_per_min",
    "send_result_timeout_sec", "ussd_timeout_sec", "forward_timeout_sec",
    "alert_offline_after_sec", "alert_network_after_sec", "alert_recover_hold_sec",
    "ota_timeout_sec",
)


def _from_env() -> dict:
    """Конфиг из переменных окружения (для Docker/TrueNAS).

    MQTT_BROKER, MQTT_PORT, MQTT_USERNAME, MQTT_PASSWORD, DB_PATH, FIRMWARE_REPO,
    а также числовые настройки (SEND_MAX_PARTS и т.д.).
    Шлюзы: GATEWAY_1_NAME, GATEWAY_1_MQTT_BASE, GATEWAY_1_TELEGRAM_BOT_TOKEN,
    GATEWAY_1_TELEGRAM_CHAT_ID, затем GATEWAY_2_* и так далее.
    """
    env = os.environ
    raw = {"mqtt": {"broker": env["MQTT_BROKER"]}, "gateways": []}
    if env.get("MQTT_PORT"):
        raw["mqtt"]["port"] = int(env["MQTT_PORT"])
    if env.get("MQTT_USERNAME"):
        raw["mqtt"]["username"] = env["MQTT_USERNAME"]
        raw["mqtt"]["password"] = env.get("MQTT_PASSWORD", "")
    if env.get("DB_PATH"):
        raw["db_path"] = env["DB_PATH"]
    if env.get("FIRMWARE_REPO"):
        raw["firmware_repo"] = env["FIRMWARE_REPO"]
    for key in _TUNABLES:
        if env.get(key.upper()):
            raw[key] = int(env[key.upper()])
    n = 1
    while f"GATEWAY_{n}_MQTT_BASE" in env:
        p = f"GATEWAY_{n}_"
        raw["gateways"].append({
            "name": env.get(p + "NAME", f"gate-{n}"),
            "mqtt_base": env[p + "MQTT_BASE"],
            "telegram_bot_token": env[p + "TELEGRAM_BOT_TOKEN"],
            "telegram_chat_id": env[p + "TELEGRAM_CHAT_ID"],
        })
        n += 1
    return raw


try:
    _raw = _load(_CONFIG_PATH)
except FileNotFoundError:
    if "MQTT_BROKER" in os.environ and "GATEWAY_1_MQTT_BASE" in os.environ:
        try:
            _raw = _from_env()
        except (KeyError, ValueError) as e:
            print(f"Invalid environment configuration: {e!r}", file=sys.stderr)
            sys.exit(1)
    else:
        print(f"Config file not found: {_CONFIG_PATH}", file=sys.stderr)
        print("Copy gateways.yaml.example to gateways.yaml and fill in your values,", file=sys.stderr)
        print("or set MQTT_BROKER and GATEWAY_1_* environment variables.", file=sys.stderr)
        sys.exit(1)

# ── MQTT ──────────────────────────────────────────────
MQTT_BROKER = _raw["mqtt"]["broker"]
MQTT_PORT = _raw["mqtt"].get("port", 1883)
MQTT_USERNAME = _raw["mqtt"].get("username")       # None — без авторизации
MQTT_PASSWORD = _raw["mqtt"].get("password")

# ── Firmware updates (/update) ────────────────────────
FIRMWARE_REPO = _raw.get("firmware_repo", "sidorovme/smsgate")  # релизы fw-v*, см. firmware.py
OTA_TIMEOUT_SEC = _raw.get("ota_timeout_sec", 600)   # скачивание + перезагрузка + подтверждение

# ── Database ─────────────────────────────────────────
DB_PATH = _raw.get("db_path", "sms.db")

# ── Multipart ────────────────────────────────────────
MULTIPART_TIMEOUT_SEC = _raw.get("multipart_timeout_sec", 300)

# ── Gateways ──────────────────────────────────────────
# Каждый шлюз задаётся одним параметром mqtt_base (например "sms/gate-yauheni"),
# все топики — <mqtt_base>/<суффикс>. Та же схема в прошивке (embedded/src/topics.h).
#
# Словари ниже: {топик: entry}, где entry = {name, telegram_bot_token, telegram_chat_id,
# и топики шлюза для публикации: send_topic, cmd_topic, ussd_topic, forward_topic,
# а также availability_topic и status_topic для поиска состояния шлюза}.
GATEWAYS = {}               # <base>/incoming — входящие SMS (PDU)
AVAILABILITY_TOPICS = {}    # <base>/availability — online/offline (LWT, retained)
STATUS_TOPICS = {}          # <base>/status — метрики устройства, в т.ч. состояние сети SIM
SEND_RESULT_TOPICS = {}     # <base>/send-result — результат отправки SMS
REPORT_TOPICS = {}          # <base>/report — отчёты о доставке (SMS-STATUS-REPORT, PDU)
USSD_RESULT_TOPICS = {}     # <base>/ussd-result — ответы на USSD-запросы
FORWARD_RESULT_TOPICS = {}  # <base>/forward-result — состояние переадресации звонков
DEBUG_TOPICS = {}           # <base>/debug — диагностические строки прошивки (только в журнал)
OTA_RESULT_TOPICS = {}      # <base>/ota-result — ход и итог обновления прошивки
BOTS = []                   # по одному на шлюз: приём команд из Telegram
for gw in _raw["gateways"]:
    if "mqtt_topic" in gw or "mqtt_base" not in gw:
        print(
            f"Gateway {gw.get('name')!r}: задайте mqtt_base (например \"sms/gate-1\"), "
            "старый параметр mqtt_topic больше не поддерживается.",
            file=sys.stderr,
        )
        sys.exit(1)

    base = gw["mqtt_base"].rstrip("/")
    entry = {
        "name": gw["name"],
        "telegram_bot_token": gw["telegram_bot_token"],
        "telegram_chat_id": str(gw["telegram_chat_id"]),
        # топики, в которые бэкенд публикует
        "send_topic": f"{base}/send",
        "cmd_topic": f"{base}/cmd",
        "ussd_topic": f"{base}/ussd",
        "forward_topic": f"{base}/forward",
        "ota_topic": f"{base}/ota",
        # топики шлюза, по которым ищется его последнее состояние
        "availability_topic": f"{base}/availability",
        "status_topic": f"{base}/status",
    }
    GATEWAYS[f"{base}/incoming"] = entry
    AVAILABILITY_TOPICS[entry["availability_topic"]] = entry
    STATUS_TOPICS[entry["status_topic"]] = entry
    SEND_RESULT_TOPICS[f"{base}/send-result"] = entry
    REPORT_TOPICS[f"{base}/report"] = entry
    USSD_RESULT_TOPICS[f"{base}/ussd-result"] = entry
    FORWARD_RESULT_TOPICS[f"{base}/forward-result"] = entry
    DEBUG_TOPICS[f"{base}/debug"] = entry
    OTA_RESULT_TOPICS[f"{base}/ota-result"] = entry
    BOTS.append(entry)

# ── Outgoing SMS limits ───────────────────────────────
SEND_MAX_PARTS = _raw.get("send_max_parts", 6)             # максимум частей в одном сообщении
SEND_RATE_LIMIT_PER_MIN = _raw.get("send_rate_limit_per_min", 5)  # на шлюз
SEND_RESULT_TIMEOUT_SEC = _raw.get("send_result_timeout_sec", 120)
USSD_TIMEOUT_SEC = _raw.get("ussd_timeout_sec", 60)
FORWARD_TIMEOUT_SEC = _raw.get("forward_timeout_sec", 180)  # до 4 запросов к сети по ~30 с

# ── Alerts (health) ───────────────────────────────────
# Шлюз считается здоровым, когда он online И SIM зарегистрирована в сети.
# О проблеме сообщаем, только если она держится дольше порога; о восстановлении — если до
# этого было сообщение о проблеме (или после перезагрузки по команде) и состояние
# продержалось здоровым ALERT_RECOVER_HOLD_SEC.
ALERT_OFFLINE_AFTER_SEC = _raw.get("alert_offline_after_sec", 120)
ALERT_NETWORK_AFTER_SEC = _raw.get("alert_network_after_sec", 180)
ALERT_RECOVER_HOLD_SEC = _raw.get("alert_recover_hold_sec", 30)
