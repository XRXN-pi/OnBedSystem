
# Sensor Node

One firmware (`src/main.cpp`), built per board with a PlatformIO env. `NODE_IDN` in `platformio.ini` selects the sensors (see `include/config.h`).

| Env | Node | Location | Sensors | Sends |
| --- | --- | --- | --- | --- |
| `wc1` | WC-1 | Entrance | KY-032 (GPIO27) + Ultrasonic (Trig 26 / Echo 33), both count people | `people`, `occupied`, `dist_cm` |
| `wc2` | WC-2 | Floor near low point | Water level module (GPIO35) | `leak` (sent immediately on wet/dry change) |
| `test` | TEST | bench | all of the above | all fields |

Flash: `pio run -e wc1 -t upload --upload-port COMx`
Some ESP32 boards do not enter download mode by themselves: hold **BOOT** for the whole upload.

## Behaviour

- **KY-032 (people):** the ISR only timestamps the edge; `BeamTask` waits `BEAM_SETTLE_MS` for the signal to settle, then counts one person when the beam is blocked for `BEAM_MIN_MS`–`BEAM_MAX_MS` after being clear. Flicker from loose wires is ignored. Serial prints `[KY-032] BLOCKED` / `clear` on each real change (use it while tuning the two potentiometers).
- **Ultrasonic people count (`PEOPLE_FROM_US`, WC-1):** samples every 100 ms, learns the empty-room distance (baseline) by itself, counts one person when the distance drops more than `US_PASS_DELTA_CM` below it for `US_PASS_CONFIRM` samples, and is ready again after `US_CLEAR_CONFIRM` clear samples. A changed distance that stays for `US_REBASE_MS` becomes the new baseline (door left open, object moved). Serial prints `[US] person ...` on each count. On WC-1 both sensors count together. Ultrasonic counts are at least `US_MIN_GAP_MS` apart. If `IR_BEAM` and `PEOPLE_FROM_US` are both enabled, the two sensors count together and a trigger from the other sensor within `PEOPLE_MERGE_MS` is the same person.
- **Ultrasonic (occupied):** reading < `OCCUPIED_CM` = occupied. No echo (the library returns ~357) is reported as `dist_cm: 0`; up to `US_MISS_TOLERANCE` misses in a row keep the last value. A reading that stays within ±`US_STILL_TOL_CM` for `US_STILL_MS` is treated as an object (bucket, cart), not a person.
- **Water level (leak):** ADC > `LEAK_THRESHOLD`, confirmed by `LEAK_CONFIRM_READS` reads. Serial shows `adc=<raw>/<threshold>` on every line for calibration.

## Calibrate in the real restroom

| Setting | How |
| --- | --- |
| `OCCUPIED_CM` | Read `dist_cm` with the room empty and with a person at the usual spot; use a value in between. |
| `LEAK_THRESHOLD` | Read `adc=` dry and with a wet sponge; use the midpoint. |
| KY-032 range | Clear path: LED fully off. Hand at door distance: LED fully on. Never dim/flickering. |

## Wiring notes

- KY-032 pin labels can be printed in the wrong order: check by function (+ / GND / OUT), the power LED must light.
- KY-032 on 5V outputs 5V: put a 10k/20k divider on OUT before GPIO27, or power it from 3V3.

## ที่มาของโค้ด (สำหรับคนที่เขียน branch `sensor-node`)

โค้ดใน `main` ต่อยอดจาก branch `sensor-node` (Chris Sophos) ทั้งหมด และ merge commit ล่าสุดของ branch แล้ว:

| ของเดิมใน branch `sensor-node` | ใน `main` ตอนนี้ |
| --- | --- |
| โครงโปรเจค, env `wc1`/`wc2`/`test`, `NODE_IDN` เลือกเซ็นเซอร์, `OPT_TELEM` | ใช้เหมือนเดิม |
| ESP-NOW + ACK + ส่งซ้ำ + สแกนหา channel | ใช้เหมือนเดิม |
| `usTimeout` / `maxDist` และตัดค่าที่ ≥ 90% ของ `maxDist` | ใช้เหมือนเดิม แต่ส่ง `0` แทน `-1` ตาม `docs/message-format.md` |
| คิวค่าดิบ ultrasonic ทิ้งค่าเก่าสุดเมื่อเต็ม | ใช้เหมือนเดิม (เก็บ 1 ค่า/วินาที เป็นตัวเลข ไม่ใช่ object เพราะข้อความ ESP-NOW ยาวได้ไม่เกิน 250 byte) |
| `restoreStore()` คืนข้อมูลเข้าคิวเมื่อส่งไม่สำเร็จ | ใช้เหมือนเดิม (แก้ index เริ่มที่ `size() - 1`) |
| คิว ADC ดิบ water level ส่งเป็น `"waterlevel"` | ใช้เหมือนเดิม และเพิ่ม `"leak"` 0/1 ที่ gateway ใช้ ส่งทันทีเมื่อเปลี่ยนสถานะ |
| `WATER_LEVEL_INTERVAL_MS` = 1000 | ใช้ชื่อเดิม ตั้ง 500 เพื่อให้แจ้งพื้นเปียกภายใน ~1 วินาที |
| `occupied` ต่อค่า | ส่ง `occupied` และ `dist_cm` ค่าล่าสุดที่ระดับบนของ JSON เพราะ gateway อ่าน field นี้ |

สิ่งที่เพิ่มหลังติดตั้งจริง (6–7 ธ.ค.): นับคนด้วย KY-032 + ultrasonic ร่วมกันพร้อมกรองสัญญาณรบกวน, แยกคนกับสิ่งของจากระยะที่นิ่ง, `leak` ยืนยัน 2 ครั้งก่อนเปลี่ยนสถานะ ผลทดสอบดู `docs/test-plan.md` (T1, T3, T8)
