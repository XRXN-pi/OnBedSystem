# OnBedSystem — ห้องน้ำดับกลิ่น (Smart Odor-Control Restroom)
2110356 Embedded System, Chulalongkorn University, 2026/1

## ภาพรวม
ระบบควบคุมกลิ่นในห้องน้ำ ประกอบด้วย sensor node ESP32 2 ตัว (ประตู: นับคนและตรวจการใช้งาน, พื้น: ตรวจพื้นเปียก) ส่งข้อมูลผ่าน ESP-NOW ให้ gateway ซึ่งวัดกลิ่น อุณหภูมิ ความชื้น และคุมพัดลม ข้อมูลขึ้น NETPIE2020 เพื่อแสดงบน dashboard ส่วน AI service (Chronos-2) พยากรณ์กลิ่นเพื่อปรับระดับพัดลม และมีการแจ้งเตือนแม่บ้านผ่าน Discord

![Block diagram](docs/img/block-diagram.png)

เอกสาร: [สถาปัตยกรรม](docs/architecture.md) · [รูปแบบข้อความ](docs/message-format.md) · [การต่อสาย](docs/wiring.md) · [การรวมระบบ](docs/integration.md) · [test plan](docs/test-plan.md) · [dashboard](dashboard/README.md)

## โครงสร้าง repo
| โฟลเดอร์ | เนื้อหา | ผู้รับผิดชอบ |
| --- | --- | --- |
| firmware/sensor-node | firmware sensor node (PlatformIO) | สิรวิชญ์ |
| firmware/gateway | firmware gateway (PlatformIO) | สุรสิทธิ์ |
| dashboard | การตั้งค่า NETPIE dashboard, schema | วัตตะนะ |
| ai | เก็บข้อมูล พยากรณ์กลิ่นด้วย Chronos-2 AI service | ณัฐณิชา |
| tools | เครื่องมือทดสอบ (fake gateway) | วัตตะนะ |
| docs | เอกสารออกแบบ test plan metrics | ไอริณ, ณัฐณิชา |
| starter-code | โค้ดตั้งต้น | |

## วิธีติดตั้งและใช้งาน

### สิ่งที่ต้องมี
- PlatformIO, Python 3
- hotspot ชื่อ `OnBed-Hotspot` แบบ 2.4 GHz
- NETPIE2020: device `gateway` และ `ai-service` อยู่ Device Group เดียวกัน

### ไฟล์ความลับ (ห้าม commit)
คัดลอกไฟล์ตัวอย่างแล้วใส่ค่าจริง

| คัดลอกจาก | ไปเป็น |
| --- | --- |
| `firmware/gateway/include/secrets.example.h` | `firmware/gateway/include/secrets.h` |
| `ai/config_secrets.example.py` | `ai/config_secrets.py` |
| `tools/gateway_secrets.example.py` | `tools/gateway_secrets.py` |

### Gateway
```bash
cd firmware/gateway
pio run -e gateway_calibrate -t upload   # หาค่า R0 ของ MQ-137 ในอากาศสะอาด
# แก้ MQ_R0_VALUE ใน platformio.ini
pio run -e gateway -t upload
pio device monitor
```
env อื่น: `gateway_fake` (จำลองข้อมูล node), `gateway_ota` (อัปโหลดผ่าน Wi-Fi ต้องตั้ง environment variable `OTA_PASSWORD`)

### Sensor node
ใส่ MAC ของ gateway (ดูจาก Serial) ใน `firmware/sensor-node/include/config.h` แล้ว
```bash
cd firmware/sensor-node
pio run -e wc1 -t upload
pio run -e wc2 -t upload
```

### AI service และการเก็บข้อมูล
```bash
cd ai
pip install -r requirements.txt     # ถ้าไม่รันโมเดล ใช้ requirements-light.txt
python collect.py                   # เก็บข้อมูลลง CSV
python service.py                   # AI closed loop
python watchdog.py                  # เฝ้าระบบ แจ้ง Discord เมื่อมีปัญหา และเปิด collect.py ใหม่ถ้าหยุด
```

### ทดสอบโดยไม่มีฮาร์ดแวร์
```bash
python tools/fake_gateway.py --live
```
ห้ามเปิดพร้อม gateway จริง เพราะใช้ Client ID เดียวกัน

### ลำดับเปิดระบบ
gateway → node WC-1 → node WC-2 → ตรวจ dashboard → โปรแกรม AI ดู checklist ใน [docs/integration.md](docs/integration.md)

## สมาชิก
| รหัสนิสิต | ชื่อ | บทบาท |
| --- | --- | --- |
| 6833298121 | ไอริณ ถิระพานิช | System Architect & Integration |
| 6833269021 | สิรวิชญ์ ตั้งตรงทรัพย์ | Embedded Developer (Sensor Node) |
| 6833272821 | สุรสิทธิ์ ประเสริฐสังข์ | Embedded Developer (Gateway & Cloud) |
| 6833246521 | วัตตะนะ จำปาทอง | UI/UX & Dashboard Developer |
| 6833083521 | ณัฐณิชา อินทอง | Project Manager & Test Lead + AI |

## Library และแหล่งอ้างอิง

| Library | License |
| --- | --- |
| ArduinoJson | MIT |
| PubSubClient | MIT |
| Adafruit DHT sensor library | MIT |
| Adafruit Unified Sensor | Apache 2.0 |
| Ultrasonic (ericksimoes) | MIT |
| paho-mqtt | EPL 2.0 / EDL 1.0 |
| pandas | BSD 3-Clause |
| PyArrow | Apache 2.0 |
| Matplotlib | Matplotlib License (PSF-based) |
| Requests | Apache 2.0 |
| chronos-forecasting, โมเดล amazon/chronos-2 | Apache 2.0 |
| PyTorch | BSD 3-Clause |

แหล่งอ้างอิง
- [เอกสาร NETPIE2020](https://docs.netpie.io/)
- [ESP-NOW (Espressif)](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html)
- starter code และแผนงานที่สร้างด้วย Claude (AI tool) สมาชิกนำมาปรับแก้และทดสอบ
