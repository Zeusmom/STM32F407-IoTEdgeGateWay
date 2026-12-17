#!/usr/bin/env python3
"""本地网页仪表盘：订阅 MQTT 上行数据 → 内存缓存 → 浏览器实时显示 + 下发控制命令。

启动：
  pip install -r tools/web/requirements.txt
  python tools/web/server.py

访问：
  本机  http://127.0.0.1:8000
  手机  http://<本机局域网IP>:8000   （同一 WiFi，防火墙放行 8000）

环境变量（均可省略）：
  MQTT_HOST / MQTT_PORT / MQTT_TOPIC / MQTT_CLIENT_ID / MQTT_USER / MQTT_PASS / HTTP_PORT
  巴法云：MQTT_HOST=mqtt.bemfa.com MQTT_PORT=9501 MQTT_TOPIC=DEMOTEST MQTT_CLIENT_ID=<私钥>
"""

import asyncio
import json
import os
import time
from collections import deque
from contextlib import asynccontextmanager

import paho.mqtt.client as mqtt
import uvicorn
from fastapi import FastAPI, HTTPException, WebSocket, WebSocketDisconnect
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
STATIC_DIR = os.path.join(BASE_DIR, "static")

MQTT_HOST = os.getenv("MQTT_HOST", "127.0.0.1")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_TOPIC = os.getenv("MQTT_TOPIC", "edge/property")
MQTT_CLIENT_ID = os.getenv("MQTT_CLIENT_ID", "edge-dashboard")
MQTT_USER = os.getenv("MQTT_USER", "")
MQTT_PASS = os.getenv("MQTT_PASS", "")
HTTP_PORT = int(os.getenv("HTTP_PORT", "8000"))

TOPIC_UP = MQTT_TOPIC + "/up"    # 设备上行（只更新数据）
TOPIC_DOWN = MQTT_TOPIC          # 设备订阅的基础主题（下发命令）

MAX_POINTS = 1800                # 10s 一条 ≈ 5 小时历史
OFFLINE_SEC = 30                 # 超过该时长无数据判定离线

samples = deque(maxlen=MAX_POINTS)
last_rx = 0.0
loop = None                      # 主事件循环，供 MQTT 线程投递消息
clients = set()                  # 已连接的 WebSocket


def _num(v):
    """固件把无效通道写成字符串 "null"，这里统一转成 None。"""
    if v is None:
        return None
    s = str(v).strip()
    if s == "" or s.lower() == "null":
        return None
    try:
        return float(s)
    except ValueError:
        return None


def _parse(payload):
    """解析一帧上行 JSON：{"id":"42","params":{"temp":"25.5",...}}"""
    try:
        msg = json.loads(payload.decode("utf-8", "ignore"))
    except json.JSONDecodeError:
        return None

    # 下行命令也发布在基础主题上，会被自己订阅回来；没有 params 的报文不是采样数据
    if "params" not in msg:
        return None

    params = msg.get("params") or {}
    try:
        seq = int(msg.get("id", 0))
    except (TypeError, ValueError):
        seq = 0

    return {
        "ts": round(time.time(), 1),
        "seq": seq,
        "temp": _num(params.get("temp")),
        "humi": _num(params.get("humi")),
        "lux": _num(params.get("lux")),
        "press": _num(params.get("press")),
        "uv": _num(params.get("uv")),
    }


def _on_connect(client, userdata, flags, reason_code, properties=None):
    # paho 1.x/VERSION1 传 rc 整数，2.x/VERSION2 传 ReasonCode 对象
    try:
        rc = int(reason_code)
    except (TypeError, ValueError):
        rc = getattr(reason_code, "value", 1)
    if rc == 0:
        # 巴法云只投递基础主题，本地 mosquitto 则用 /up；两边都订阅，谁有数据收谁
        client.subscribe([(TOPIC_UP, 0), (TOPIC_DOWN, 0)])
        print(f"[MQTT] connected {MQTT_HOST}:{MQTT_PORT}, subscribe {TOPIC_UP} + {TOPIC_DOWN}")
    else:
        print(f"[MQTT] connect failed rc={rc}")


def _on_message(client, userdata, msg):
    global last_rx
    sample = _parse(msg.payload)
    if sample is None:
        print(f"[MQTT] bad payload: {msg.payload[:80]!r}")
        return
    samples.append(sample)
    last_rx = time.time()
    if loop is not None:
        asyncio.run_coroutine_threadsafe(_fanout(sample), loop)


async def _fanout(sample):
    dead = []
    for ws in list(clients):
        try:
            await ws.send_json({"type": "sample", "data": sample})
        except Exception:
            dead.append(ws)
    for ws in dead:
        clients.discard(ws)


def _make_client():
    # paho-mqtt 2.x 需要显式声明回调版本；1.x 没有该枚举，退回旧构造
    try:
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=MQTT_CLIENT_ID)
    except AttributeError:
        return mqtt.Client(client_id=MQTT_CLIENT_ID)


mqtt_client = _make_client()


def mqtt_start():
    if MQTT_USER:
        mqtt_client.username_pw_set(MQTT_USER, MQTT_PASS or None)
    mqtt_client.on_connect = _on_connect
    mqtt_client.on_message = _on_message
    mqtt_client.reconnect_delay_set(min_delay=1, max_delay=15)
    mqtt_client.connect_async(MQTT_HOST, MQTT_PORT, keepalive=30)
    mqtt_client.loop_start()


@asynccontextmanager
async def lifespan(app):
    global loop
    loop = asyncio.get_running_loop()
    mqtt_start()
    print(f"[WEB] http://127.0.0.1:{HTTP_PORT}   (手机用本机局域网 IP)")
    yield
    mqtt_client.loop_stop()
    mqtt_client.disconnect()


app = FastAPI(title="IoTEdgeGateway 本地监控", lifespan=lifespan)
app.mount("/static", StaticFiles(directory=STATIC_DIR), name="static")


def _online():
    return (time.time() - last_rx) < OFFLINE_SEC


@app.get("/")
def index():
    return FileResponse(os.path.join(STATIC_DIR, "index.html"))


@app.get("/api/latest")
def api_latest():
    return {
        "online": _online(),
        "count": len(samples),
        "topic": {"up": TOPIC_UP, "down": TOPIC_DOWN},
        "sample": samples[-1] if samples else None,
    }


@app.get("/api/history")
def api_history(minutes: int = 0):
    if minutes <= 0 or not samples:
        return {"points": list(samples)}
    since = time.time() - minutes * 60
    return {"points": [s for s in samples if s["ts"] >= since]}


class Control(BaseModel):
    cmd: str
    val: int | None = None


ALLOWED_CMDS = ("led", "beep", "interval")


@app.post("/api/control")
def api_control(c: Control):
    if c.cmd not in ALLOWED_CMDS:
        raise HTTPException(400, f"cmd 只支持 {list(ALLOWED_CMDS)}")

    if c.cmd == "interval":
        if c.val is None:
            raise HTTPException(400, "interval 需要 val（10~300 秒）")
        val = max(10, min(300, c.val))
    else:
        val = 1 if (c.val is None or c.val) else 0

    payload = json.dumps({"cmd": c.cmd, "val": val}, separators=(",", ":"))
    info = mqtt_client.publish(TOPIC_DOWN, payload, qos=0)
    sent = info.rc == mqtt.MQTT_ERR_SUCCESS
    print(f"[CMD] {'ok ' if sent else 'fail'} {TOPIC_DOWN} <- {payload}")
    return {"sent": sent, "topic": TOPIC_DOWN, "payload": payload}


@app.websocket("/ws")
async def ws_endpoint(ws: WebSocket):
    await ws.accept()
    clients.add(ws)
    try:
        await ws.send_json({
            "type": "hello",
            "online": _online(),
            "count": len(samples),
            "sample": samples[-1] if samples else None,
        })
        while True:
            # 前端不需要发消息，这里只用于感知断开
            await ws.receive_text()
    except WebSocketDisconnect:
        pass
    except Exception:
        pass
    finally:
        clients.discard(ws)


if __name__ == "__main__":
    uvicorn.run(app, host="0.0.0.0", port=HTTP_PORT, log_level="info")
