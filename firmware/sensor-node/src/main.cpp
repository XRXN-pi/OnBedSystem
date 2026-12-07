#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include "config.h"

TaskHandle_t TelemetryTask = NULL;  // ประกาศไว้ก่อน เพราะ task ของเซ็นเซอร์ต้องปลุก task นี้

#if defined(IR_BEAM) || defined(PEOPLE_FROM_US)
// ตัวนับคน ใช้ร่วมกันไม่ว่าจะนับจาก KY-032 หรือ ultrasonic
volatile uint32_t beamCount = 0;   // จำนวนคนที่นับได้ แต่ยังไม่ได้ส่ง
portMUX_TYPE beamMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t beamTaken = 0;            // ค่าที่ดึงไปใส่ข้อความรอบล่าสุด เผื่อส่งไม่สำเร็จ

void addPeople(uint32_t n) {
  portENTER_CRITICAL(&beamMux);
  beamCount += n;
  portEXIT_CRITICAL(&beamMux);
}

// ดึงจำนวนคนออกมาแล้วรีเซ็ตเป็น 0
uint32_t takeBeamCount() {
  portENTER_CRITICAL(&beamMux);
  uint32_t n = beamCount;
  beamCount = 0;
  portEXIT_CRITICAL(&beamMux);
  return n;
}

// คืนจำนวนคนกลับเข้าตัวนับ ใช้เมื่อส่งไม่สำเร็จ จะได้ไม่นับหาย
void returnBeamCount(uint32_t n) { addPeople(n); }

// เวลาล่าสุดที่ ultrasonic เห็นระยะสั้นกว่าตอนว่าง (แม้ไม่ถึงเกณฑ์นับ) ใช้ยืนยันว่า KY-032 เห็นคนจริง ไม่ใช่สัญญาณรบกวน
volatile uint32_t usLastDipMs = 0;
volatile bool usDipValid = false;
volatile uint32_t usLastCountMs = 0;  // เวลาที่ ultrasonic นับคนครั้งล่าสุด
volatile bool usCountValid = false;

// เซ็นเซอร์ตัวใดตัวหนึ่งเห็นคน: นับ 1 คน เว้นแต่อีกตัวเพิ่งนับไปภายใน PEOPLE_MERGE_MS (= คนเดียวกัน)
// เรียกจาก BeamTask และ UltrasonicTask (คนละ task) จึงต้องล็อก
uint32_t lastPersonMs = 0;
bool lastPersonValid = false;
const char* lastPersonSrc = "";
void personSeen(const char* src) {
  uint32_t now = millis();
  bool counted = false;
  const char* prevSrc;
  portENTER_CRITICAL(&beamMux);
  prevSrc = lastPersonSrc;
  if (!lastPersonValid || now - lastPersonMs > PEOPLE_MERGE_MS) {
    beamCount++;
    lastPersonMs = now;
    lastPersonValid = true;
    lastPersonSrc = src;
    counted = true;
  }
  portEXIT_CRITICAL(&beamMux);
  if (counted) Serial.printf("[PEOPLE] +1 (%s)\n", src);
  else         Serial.printf("[PEOPLE] same person (%s after %s)\n", src, prevSrc);
}
#endif

#ifdef IR_BEAM
// KY-032 ให้ขา OUT เป็น LOW เมื่อมีคนอยู่หน้าเซ็นเซอร์
// ISR (CHANGE) แค่จดเวลาที่สัญญาณเปลี่ยนแล้วปลุก BeamTask งานใน ISR ต้องสั้นที่สุด (ห้าม Serial.print ห้าม delay)
// BeamTask รอให้สัญญาณนิ่ง BEAM_SETTLE_MS ก่อนอ่านค่ายืนยัน การกระพริบสั้นๆ (สายหลวม/สัญญาณรบกวน) จึงถูกทิ้งไป
// นับ 1 คนเมื่อพ้นจากการบัง โดยต้องบังนาน BEAM_MIN_MS–BEAM_MAX_MS (เกินนั้น = เซ็นเซอร์ค้าง/มีของวางขวาง)
TaskHandle_t BeamTask = NULL;
volatile uint32_t beamEdgeMs = 0;  // เวลาที่สัญญาณเปลี่ยนครั้งล่าสุด (ISR เขียน)

void IRAM_ATTR onBeamChange() {
  beamEdgeMs = millis();
  BaseType_t woken = pdFALSE;
  if (BeamTask != NULL) vTaskNotifyGiveFromISR(BeamTask, &woken);
  if (woken) portYIELD_FROM_ISR();
}

void BeamTaskCode(void* pvParameters) {
  bool blocked = digitalRead(BEAM_PIN) == LOW;
  uint32_t changedMs = millis();   // เวลาที่สถานะ (หลังกรองแล้ว) เปลี่ยนครั้งล่าสุด
  uint32_t clearBeforeMs = 0;      // ก่อนถูกบังรอบนี้ ทางโล่งมานานเท่าไร
  uint32_t lastCountMs = 0;
  Serial.printf("[KY-032] %s\n", blocked ? "BLOCKED" : "clear");

  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);                     // รอ ISR ปลุก
    while (millis() - beamEdgeMs < BEAM_SETTLE_MS) delay(5);     // รอจนไม่มีการเปลี่ยนอีก
    bool nowBlocked = digitalRead(BEAM_PIN) == LOW;
    if (nowBlocked == blocked) continue;                        // กระพริบแล้วกลับที่เดิม ไม่นับ

    uint32_t t = millis() - BEAM_SETTLE_MS;
    uint32_t heldMs = t - changedMs;                            // สถานะเดิมค้างอยู่นานเท่าไร
    blocked = nowBlocked;
    changedMs = t;
    Serial.printf("[KY-032] %s\n", blocked ? "BLOCKED" : "clear");

    if (blocked) {
      clearBeforeMs = heldMs;
    } else if (clearBeforeMs >= BEAM_MIN_MS && heldMs >= BEAM_MIN_MS && heldMs <= BEAM_MAX_MS &&
               t - lastCountMs > BEAM_DEBOUNCE_MS) {
#ifdef PEOPLE_FROM_US
      // KY-032 เคยนับหลอกเอง: นับเฉพาะเมื่อ ultrasonic ก็เห็นระยะสั้นลงในช่วงเดียวกัน
      // และ ultrasonic ยังไม่ได้นับคนนี้ไปแล้ว (คนยืนนานหน้าเซ็นเซอร์ KY-032 อาจติดหลัง ultrasonic นับไปเกิน 2 วินาที)
      uint32_t nowMs = millis();
      if (!usDipValid || nowMs - usLastDipMs >= PEOPLE_MERGE_MS)
        Serial.println("[PEOPLE] KY-032 ignored (ultrasonic saw nothing = noise)");
      else if (usCountValid && nowMs - usLastCountMs < US_KY_SAME_MS)
        Serial.println("[PEOPLE] KY-032 ignored (ultrasonic already counted this person)");
      else
        personSeen("KY-032");
#else
      personSeen("KY-032");
#endif
      lastCountMs = t;
    }
  }
}
#endif

#ifdef ULTRASONIC
#include <Ultrasonic.h>

// timeout และ maxDist มาจาก branch sensor-node: รอ echo 20 ms = ไกลสุด ~357 ซม. ถ้าไม่มี echo ไลบรารีจะคืนค่าใกล้ maxDist
const unsigned int usTimeout = 20000UL;
constexpr const unsigned int maxDist = usTimeout / CM / 2;

Ultrasonic us(US_TRIG_PIN, US_ECHO_PIN, usTimeout);
TaskHandle_t UltrasonicTask;
QueueHandle_t UltrasonicQueue = NULL;   // ค่าดิบ (ซม.) ส่งไปเป็นอาร์เรย์ "ultrasonic" ไว้ debug

// สรุปสถานะล่าสุดไว้ให้ telemetry ใช้ (gateway รอฟิลด์ occupied กับ dist_cm)
volatile int usLastCm = -1;    // ระยะที่อ่านได้ล่าสุด, -1 = ยังไม่ได้อ่าน หรืออ่านไม่ได้
volatile int usOccupied = 0;   // 1 = มีคนอยู่ในห้อง

#ifdef PEOPLE_FROM_US
// นับคนจากระยะ: เรียนรู้ระยะตอนว่าง (baseline) แล้วนับ 1 คนเมื่อระยะลดลงกว่า baseline เกิน US_PASS_DELTA_CM
// ติดกัน US_PASS_CONFIRM ครั้ง นับตอนเริ่มบัง (ยืนค้างก็นับครั้งเดียว) ต้องกลับมาว่างก่อนถึงนับคนต่อไป
float usBaseCm = -1;         // ระยะตอนไม่มีคน (เรียนรู้เอง)
bool usPersonIn = false;     // ตอนนี้มีคนอยู่หน้าเซ็นเซอร์
int usNearRun = 0, usClearRun = 0;
uint32_t usOffSinceMs = 0;   // เวลาที่ระยะเริ่มต่างจาก baseline (ไว้ตั้ง baseline ใหม่)

void usCountSample(int cm) {
  if (usBaseCm < 0) { usBaseCm = cm; Serial.printf("[US] baseline %d cm\n", cm); return; }
  bool near = cm < usBaseCm - US_PASS_DELTA_CM;
  if (cm < usBaseCm - US_CONFIRM_CM) { usLastDipMs = millis(); usDipValid = true; }
  bool atBase = fabsf(cm - usBaseCm) <= US_PASS_DELTA_CM;

  if (near) { usNearRun++; usClearRun = 0; }
  else      { usClearRun++; usNearRun = 0; }

  static uint32_t lastCountMs = 0;
  if (!usPersonIn && usNearRun >= US_PASS_CONFIRM) {
    usPersonIn = true;
    if (lastCountMs != 0 && millis() - lastCountMs < US_MIN_GAP_MS) return;  // คนเดิมขยับเข้าออก ไม่นับซ้ำ
    lastCountMs = millis();
    usLastCountMs = lastCountMs;
    usCountValid = true;
    Serial.printf("[US] person (%d cm, baseline %.0f)\n", cm, usBaseCm);
    personSeen("ultrasonic");
  } else if (usPersonIn && usClearRun >= US_CLEAR_CONFIRM) {
    usPersonIn = false;
  }

  // ระยะตอนว่างค่อยๆ ปรับตามจริง (อุณหภูมิเปลี่ยนความเร็วเสียงเล็กน้อย)
  if (atBase) { usBaseCm = usBaseCm * 0.95f + cm * 0.05f; usOffSinceMs = 0; return; }
  // ระยะค้างไม่ตรง baseline นานเกิน US_REBASE_MS (เช่น ย้ายของ, ประตูเปิดค้าง, คนยืนนาน) → ใช้ค่านี้เป็น baseline ใหม่
  // ถ้าเป็นคนยืนนาน พอเดินออกระยะจะไกลขึ้น แล้วก็ปรับกลับเองหลัง US_REBASE_MS โดยไม่นับเพิ่ม
  if (usOffSinceMs == 0) usOffSinceMs = millis();
  else if (millis() - usOffSinceMs > US_REBASE_MS) {
    usBaseCm = cm;
    usOffSinceMs = 0;
    usPersonIn = near;  // ยังใกล้อยู่ก็ถือว่าคนเดิม ไม่นับซ้ำ
    usNearRun = usClearRun = 0;
    Serial.printf("[US] new baseline %d cm\n", cm);
  }
}
#endif

void UltrasonicTaskCode(void* pvParameters) {
  UltrasonicQueue = xQueueCreate(REPORT_INTERVAL_MS / (US_INTERVAL_MS * US_QUEUE_EVERY) * (MAX_ATTEMPTS + 2), sizeof(int));

  int misses = 0;
  int stillAnchorCm = -1;          // ระยะอ้างอิงตอนเริ่มนิ่ง
  uint32_t stillSinceMs = millis();
  bool objectReported = false;
  uint32_t n = 0;
  for (;;) {
    int value = us.read(CM);
    // ไม่ได้ echo (ได้ 0 หรือ ≥ 90% ของ maxDist) = อ่านไม่ได้ (branch sensor-node ใช้ -1, ที่นี่ใช้ 0 ตาม docs/message-format.md)
    if (value <= 0 || value >= maxDist * 0.9) value = 0;

    if (value > 0) {
#ifdef PEOPLE_FROM_US
      usCountSample(value);
#endif
      misses = 0;
      usLastCm = value;
      // ระยะขยับเกิน ±US_STILL_TOL_CM = มีการเคลื่อนไหว เริ่มจับเวลานิ่งใหม่
      if (stillAnchorCm < 0 || abs(value - stillAnchorCm) > US_STILL_TOL_CM) {
        stillAnchorCm = value;
        stillSinceMs = millis();
      }
      bool close = value < OCCUPIED_CM;
      bool tooStill = millis() - stillSinceMs > US_STILL_MS;  // นิ่งนานผิดปกติ = สิ่งของ
      if (close && tooStill && !objectReported) {
        Serial.printf("[US] %d cm still for %lu min -> treat as object, not a person\n",
                      value, (unsigned long)(US_STILL_MS / 60000));
      }
      objectReported = close && tooStill;
      usOccupied = (close && !tooStill) ? 1 : 0;
    } else if (++misses > US_MISS_TOLERANCE) {
      // อ่านไม่ได้ติดกันหลายครั้ง = ไม่มีอะไรอยู่ในระยะ
      usLastCm = 0;
      usOccupied = 0;
    }
    // ถ้าพลาดแค่ครั้งสองครั้ง คงค่าเดิมไว้
    if (++n % US_QUEUE_EVERY == 0) {
      // คิวเต็ม (ส่งไม่ถึง gateway หลายรอบ) → ทิ้งค่าเก่าสุด เก็บค่าใหม่ (จาก branch sensor-node)
      if (uxQueueSpacesAvailable(UltrasonicQueue) == 0) {
        int _;
        xQueueReceive(UltrasonicQueue, &_, 0);
      }
      xQueueSend(UltrasonicQueue, &value, 0);
    }
    delay(US_INTERVAL_MS);
  }
}
#endif

#ifdef WATER_LEVEL
// water level module ให้ค่า ADC สูงขึ้นเมื่อแผ่นเซ็นเซอร์เปียก เทียบกับ LEAK_THRESHOLD
// เมื่อสถานะเปลี่ยน (แห้ง↔เปียก) ปลุก TelemetryTask ให้ส่งทันทีไม่ต้องรอครบ 10 วินาที
// branch sensor-node ส่งค่า ADC ดิบเป็นอาร์เรย์ "waterlevel" (เก็บไว้ ใช้ดูตอนตั้ง LEAK_THRESHOLD)
// เพิ่ม: แปลงเป็น "leak" 0/1 ที่ node เลย เพราะ gateway ใช้ field leak (docs/message-format.md) และส่งทันทีเมื่อสถานะเปลี่ยน
TaskHandle_t WaterLevelTask;
QueueHandle_t WaterlevelQueue = NULL;
volatile int leakState = 0;      // 1 = พื้นเปียก
volatile int waterLastAdc = 0;   // ค่า ADC ล่าสุด ไว้ดูตอน debug

int readLeak() {
  int raw = analogRead(WATER_LEVEL_PIN);
  waterLastAdc = raw;
  if (WaterlevelQueue != NULL) {
    if (uxQueueSpacesAvailable(WaterlevelQueue) == 0) {
      int _;
      xQueueReceive(WaterlevelQueue, &_, 0);
    }
    xQueueSend(WaterlevelQueue, &raw, 0);
  }
  return raw > LEAK_THRESHOLD ? 1 : 0;
}

void WaterLevelTaskCode(void* pvParameters) {
  WaterlevelQueue = xQueueCreate(REPORT_INTERVAL_MS / WATER_LEVEL_INTERVAL_MS * (MAX_ATTEMPTS + 2), sizeof(int));
  int confirm = 0;
  for (;;) {
    int wet = readLeak();
    if (wet != leakState) {
      if (++confirm >= LEAK_CONFIRM_READS) {
        leakState = wet;
        confirm = 0;
        if (TelemetryTask != NULL) xTaskNotifyGive(TelemetryTask);  // ส่งทันที
      }
    } else {
      confirm = 0;
    }
    delay(WATER_LEVEL_INTERVAL_MS);
  }
}
#endif

#pragma region telemetry

volatile bool sendDone = false;
volatile bool sendOk = false;
uint32_t seq = 0;
int failStreak = 0;

void buildDocument(JsonDocument& doc) {
#if defined(IR_BEAM) || defined(PEOPLE_FROM_US)
  beamTaken = takeBeamCount();
  doc["people"] = beamTaken;
#endif
#ifdef ULTRASONIC
  if (UltrasonicQueue != NULL) {
    int value;
    while (xQueueReceive(UltrasonicQueue, &value, (TickType_t)10) == pdTRUE) {
      doc["ultrasonic"].add(value);
    }
  }
  doc["occupied"] = usOccupied;
  doc["dist_cm"] = usLastCm < 0 ? 0 : usLastCm;  // 0 = อ่านไม่ได้ / ไม่มีอะไรในระยะ
#endif
#ifdef WATER_LEVEL
  if (WaterlevelQueue != NULL) {
    int value;
    while (xQueueReceive(WaterlevelQueue, &value, (TickType_t)10) == pdTRUE) {
      doc["waterlevel"].add(value);
    }
  }
  doc["leak"] = leakState;
#endif
}

// ส่งไม่สำเร็จ: คืนข้อมูลที่ดึงออกมาแล้วกลับเข้าที่เดิม จะได้ส่งรอบหน้า ไม่หาย (โครงจาก branch sensor-node)
void restoreStore(JsonDocument& doc) {
#if defined(IR_BEAM) || defined(PEOPLE_FROM_US)
  returnBeamCount(beamTaken);
#endif
#ifdef ULTRASONIC
  if (UltrasonicQueue != NULL) {
    JsonArray usData = doc["ultrasonic"];
    for (int i = (int)usData.size() - 1; i >= 0 && uxQueueSpacesAvailable(UltrasonicQueue) > 0; i--) {
      int data = usData[i];
      xQueueSendToFront(UltrasonicQueue, &data, 0);
    }
  }
#endif
#ifdef WATER_LEVEL
  if (WaterlevelQueue != NULL) {
    JsonArray wlData = doc["waterlevel"];
    for (int i = (int)wlData.size() - 1; i >= 0 && uxQueueSpacesAvailable(WaterlevelQueue) > 0; i--) {
      int data = wlData[i];
      xQueueSendToFront(WaterlevelQueue, &data, 0);
    }
  }
#endif
}

// ESP-NOW เรียกฟังก์ชันนี้หลังส่งแต่ละครั้ง บอกว่า gateway ตอบรับ (ACK) หรือไม่
void onDataSent(const uint8_t* mac, esp_now_send_status_t status) {
  sendOk = (status == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

// หา Wi-Fi channel ของ hotspot ที่ gateway ต่ออยู่ (ESP-NOW ต้องใช้ channel เดียวกัน)
int scanForChannel() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  int n = WiFi.scanNetworks();
  int found = -1;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) {
      found = WiFi.channel(i);
      break;
    }
  }
  WiFi.scanDelete();
  return found;
}

void startEspNow(int channel) {
  esp_now_deinit();  // ถ้าเคยเปิดไว้ ปิดก่อน
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed, restarting...");
    delay(1000);
    ESP.restart();
  }
  esp_now_register_send_cb(onDataSent);

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, GATEWAY_MAC, 6);
  peer.channel = channel;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  Serial.printf("ESP-NOW ready on channel %d\n", channel);
}

void findGatewayChannel() {
  int ch;
  while ((ch = scanForChannel()) < 0) {
#ifndef OPT_TELEM
    Serial.printf("WiFi '%s' not found, retry in 5 s\n", WIFI_SSID);
    delay(5000);
#else
    Serial.printf("WiFi '%s' not found, canceling\n", WIFI_SSID);
    return;
#endif
  }
  startEspNow(ch);
}

bool sendWithRetry(const uint8_t* data, size_t len) {
  for (int attempt = 1; attempt <= MAX_ATTEMPTS; attempt++) {
    sendDone = false;
    sendOk = false;
    if (esp_now_send(GATEWAY_MAC, data, len) == ESP_OK) {
      uint32_t t0 = millis();
      while (!sendDone && millis() - t0 < 100) delay(1);  // รอผลไม่เกิน 100 ms
      if (sendDone && sendOk) return true;
    }
    Serial.printf("  send failed (attempt %d/%d)\n", attempt, MAX_ATTEMPTS);
    delay(50 * attempt);  // รอนานขึ้นเรื่อยๆ ก่อนส่งซ้ำ
  }
  return false;
}

void TelemetryTaskCode(void* pvParameters) {
  for (;;) {
    // รอครบ 10 วินาที หรือถูกปลุกก่อนเมื่อสถานะพื้นเปลี่ยน (WC-2)
    bool urgent = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(REPORT_INTERVAL_MS)) > 0;

    JsonDocument doc;
    doc["node_id"] = NODE_ID;
    doc["seq"] = seq;
    buildDocument(doc);

    // ค่าดิบ (ultrasonic, waterlevel) เป็นข้อมูลเสริม ถ้าทำให้ข้อความยาวเกินขีดจำกัด ESP-NOW ก็ตัดทิ้ง
    if (measureJson(doc) > ESPNOW_MAX_LEN) doc.remove("ultrasonic");
    if (measureJson(doc) > ESPNOW_MAX_LEN) doc.remove("waterlevel");

    char buf[ESPNOW_MAX_LEN + 1];
    size_t len = serializeJson(doc, buf, sizeof(buf));
    bool ok = sendWithRetry((const uint8_t*)buf, len);
    char tag[48] = "";
#ifdef WATER_LEVEL
    // แสดงค่า ADC ดิบไว้ใช้ตั้ง LEAK_THRESHOLD (ดูเฉพาะใน Serial ไม่ได้ส่งให้ gateway)
    snprintf(tag, sizeof(tag), "  adc=%d/%d%s", waterLastAdc, LEAK_THRESHOLD,
             urgent ? (leakState ? "  (leak!)" : "  (dry)") : "");
#endif
    Serial.printf("%s  %s%s\n", buf, ok ? "OK" : "FAILED", tag);
    seq++;

    if (ok) {
      failStreak = 0;
    } else {
      restoreStore(doc);  // ส่งไม่สำเร็จ เก็บจำนวนคนและค่าดิบไว้ส่งรอบหน้า
      if (++failStreak >= FAILS_BEFORE_RESCAN) {
        Serial.println("Gateway unreachable, rescanning channel...");
        findGatewayChannel();
        failStreak = 0;
      }
    }
  }
}
#pragma endregion telemetry

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.printf("\n=== Sensor node %s (KY-032: %s, ultrasonic: %s%s, water level: %s) ===\n", NODE_ID,
#ifdef IR_BEAM
                "yes",
#else
                "no",
#endif
#ifdef ULTRASONIC
                "yes",
#else
                "no",
#endif
#ifdef PEOPLE_FROM_US
                " (counts people)",
#else
                "",
#endif
#ifdef WATER_LEVEL
                "yes"
#else
                "no"
#endif
  );

#ifdef IR_BEAM
  pinMode(BEAM_PIN, INPUT_PULLUP);
  xTaskCreate(BeamTaskCode, "BeamTask", 4096, NULL, 3, &BeamTask);  // ต้องสร้างก่อนเปิด interrupt
  attachInterrupt(digitalPinToInterrupt(BEAM_PIN), onBeamChange, CHANGE);
#endif

#ifdef WATER_LEVEL
  analogSetPinAttenuation(WATER_LEVEL_PIN, ADC_11db);  // อ่านได้เต็มช่วง 0–3.3 V
  leakState = readLeak();  // สถานะตอนเปิดเครื่อง ไม่นับเป็นการเปลี่ยน
  Serial.printf("Water level ADC=%d -> leak=%d\n", waterLastAdc, leakState);
#endif

  WiFi.mode(WIFI_STA);
  Serial.print("MAC: ");
  Serial.println(WiFi.macAddress());

  findGatewayChannel();

  xTaskCreate(
    TelemetryTaskCode,
    "TelemetryTask",
    10000,
    NULL,
    1,
    &TelemetryTask
  );

#ifdef ULTRASONIC
  xTaskCreate(
    UltrasonicTaskCode,
    "UltrasonicTask",
    10000,
    NULL,
    2,
    &UltrasonicTask
  );
#endif

#ifdef WATER_LEVEL
  xTaskCreate(
    WaterLevelTaskCode,
    "WaterLevelTask",
    4096,
    NULL,
    2,
    &WaterLevelTask
  );
#endif
}

void loop() {
  vTaskDelete(NULL);  // งานทั้งหมดอยู่ใน FreeRTOS task แล้ว
}

