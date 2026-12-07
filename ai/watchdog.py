"""เฝ้าระบบทั้งคืน: ถ้ามีปัญหาแจ้ง Discord (แจ้งครั้งเดียวต่อปัญหา และแจ้งอีกครั้งเมื่อกลับมาปกติ)
- collect.py ตาย → เปิดใหม่ให้เองแล้วแจ้ง
- ไม่มีข้อมูลใหม่เกิน 2 นาที (gateway / hotspot / NETPIE / เน็ตคอม)
- node WC-1 / WC-2 offline, odor = -1 (MQ-137 หลุด), กดหยุดฉุกเฉินค้าง
รัน: venv\\Scripts\\python watchdog.py
"""
import csv
import os
import subprocess
import sys
import time

import requests

from config_secrets import DISCORD_WEBHOOK_URL

HERE = os.path.dirname(os.path.abspath(__file__))
RAW = os.path.join(HERE, "data", "raw.csv")
CHECK_S = 60
STALE_S = 120
ESTOP_ALERT_S = 300   # กดหยุดฉุกเฉินค้างเกิน 5 นาทีค่อยแจ้ง (gateway แจ้งตอนกดอยู่แล้ว)

active = {}           # ปัญหาที่แจ้งไปแล้ว: key -> เวลาเริ่ม
collector = None


def send(text):
    print(time.strftime("%H:%M:%S"), text, flush=True)
    if not DISCORD_WEBHOOK_URL:
        return
    try:
        requests.post(DISCORD_WEBHOOK_URL, json={"content": text}, timeout=10)
    except Exception as e:
        print("[DISCORD] error", e, flush=True)


def problem(key, is_bad, msg_bad, msg_ok):
    if is_bad and key not in active:
        active[key] = time.time()
        send(f"⚠️ OnBed watchdog: {msg_bad}")
    elif not is_bad and key in active:
        mins = (time.time() - active.pop(key)) / 60
        send(f"✅ OnBed watchdog: {msg_ok} (เป็นอยู่ {mins:.0f} นาที)")


def collector_running():
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          "Get-CimInstance Win32_Process -Filter \"name='python.exe'\" | ForEach-Object CommandLine"],
                         capture_output=True, text=True).stdout
    return "collect.py" in out or "service.py" in out  # service.py บันทึก CSV แทน collect.py ได้


def start_collector():
    global collector
    collector = subprocess.Popen([sys.executable, "collect.py"], cwd=HERE,
                                 creationflags=subprocess.CREATE_NEW_CONSOLE)


def last_row():
    with open(RAW, "rb") as f:
        f.seek(0, 2)
        f.seek(max(0, f.tell() - 4000))
        tail = f.read().decode("utf-8", "replace").splitlines()
    with open(RAW, encoding="utf-8") as f:
        header = f.readline().strip().split(",")
    return dict(zip(header, next(csv.reader([tail[-1]]))))


send("👀 OnBed watchdog เริ่มเฝ้าระบบแล้ว (เช็กทุก 1 นาที จะแจ้งที่นี่ถ้ามีปัญหา)")
while True:
    try:
        dead = not collector_running()
        if dead:
            start_collector()
        problem("collector", dead, "collect.py หยุดทำงาน → เปิดใหม่ให้แล้ว", "collect.py ทำงานปกติ")

        row = last_row()
        age = time.time() - float(row["recv_ts"])
        problem("stale", age > STALE_S,
                f"ไม่มีข้อมูลใหม่ {age / 60:.0f} นาที (เช็ก hotspot / gateway / เน็ตคอม)",
                "ข้อมูลเข้าปกติแล้ว")
        if age <= STALE_S:
            problem("wc1", row.get("wc1_online") == "0", "node WC-1 (ประตู) ขาดการเชื่อมต่อ", "WC-1 กลับมาแล้ว")
            problem("wc2", row.get("wc2_online") == "0", "node WC-2 (พื้น) ขาดการเชื่อมต่อ", "WC-2 กลับมาแล้ว")
            problem("odor", row.get("odor") in ("-1", "-1.0"), "MQ-137 อ่านค่าไม่ได้ (odor = -1)", "MQ-137 กลับมาปกติ")
            estop = row.get("estop") == "1"
            if estop:
                active.setdefault("estop_since", time.time())
            else:
                active.pop("estop_since", None)
            problem("estop", estop and time.time() - active.get("estop_since", time.time()) > ESTOP_ALERT_S,
                    "ปุ่มหยุดฉุกเฉินค้างเกิน 5 นาที พัดลมไม่ทำงาน", "ปลดหยุดฉุกเฉินแล้ว")
    except Exception as e:
        print(time.strftime("%H:%M:%S"), "check error:", e, flush=True)
    time.sleep(CHECK_S)
