"""T5/T6 แบบจำลอง: ใช้โค้ดจริงของ service.py + notifier.py แต่บังคับค่าทำนายให้เป็น `now`
ไม่ส่งคำสั่งจริงไปที่ gateway (client ปลอม) และไม่ส่ง Discord จริง (บันทึกแทน) ใช้นาฬิกาจำลองให้รันจบเร็ว
"""
import os, sys, time
AI = sys.argv[1]
sys.path.insert(0, AI); os.chdir(AI)

import notifier as nt
sent = []
class FakeResp: status_code = 204; text = ""
nt.requests.post = lambda url, json=None, timeout=None: (sent.append((clock[0], json["content"].splitlines()[0])), FakeResp())[1]

clock = [time.time()]
real_time = time.time
nt.time.time = lambda: clock[0]

import service as sv            # โหลดโมเดลและ config จริง (ไม่ต่อ MQTT เพราะไม่ได้รัน __main__)
sv.load_history()
sv.forecast_latest = lambda pipeline, m: sv.TH_HIGH + 0.2   # บังคับให้ทำนายเกินเกณฑ์ now
class FakeClient:
    def __init__(self): self.cmds = []
    def publish(self, topic, payload): self.cmds.append(payload)
fc = FakeClient()

def minute(occupied):
    sv.predict_and_command(fc, {"occupied": occupied})
    clock[0] += 60

def t(x): return f"{(x - start) / 60:.0f}:00"

# ---------- T5: มีคนอยู่ 3 นาที แล้วออก ----------
sv.alerts = nt.Notifier()
start = clock[0]; sent.clear()
for _ in range(3): minute(1)
during = len(sent)
left_at = clock[0]
for _ in range(2): minute(0)
after = [s for s in sent if s[0] >= left_at]
print(f"T5: ระหว่าง occupied=1 (3 นาที) ข้อความ = {during} | หลัง occupied=0 ได้ข้อความที่นาที {t(after[0][0]) if after else '-'} (ออกที่ {t(left_at)}) | คำสั่งพัดลม {fc.cmds[-1]}")

# ---------- T6: สถานะ now ค้าง 8 นาที, cooldown 3 นาที ----------
sv.alerts = nt.Notifier(cooldown_sec=180)
start = clock[0]; sent.clear()
for _ in range(8): minute(0)
clean = [s for s in sent if "ทำความสะอาดตอนนี้" in s[1]]
gaps = [(clean[i][0] - clean[i - 1][0]) / 60 for i in range(1, len(clean))]
print(f"T6: 8 นาที ได้ข้อความ {len(clean)} ครั้ง ที่นาที {[t(s[0]) for s in clean]} ห่างกัน {gaps} นาที")
