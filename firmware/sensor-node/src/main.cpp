#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include "config.h"

#ifdef IR_BEAM
// KY-032 ให้ขา OUT เป็น LOW เมื่อมีคนอยู่หน้าเซ็นเซอร์ จึงนับด้วย interrupt ขอบ FALLING
// งานใน ISR ต้องสั้นที่สุด (ห้าม Serial.print ห้าม delay) ค่าที่นับไว้เอาไปประมวลผลนอก ISR
volatile uint32_t beamCount = 0;   // จำนวนครั้งที่นับได้ แต่ยังไม่ได้ส่ง
volatile uint32_t lastBeamMs = 0;  // เวลาที่นับครั้งล่าสุด ใช้ debounce
portMUX_TYPE beamMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t beamTaken = 0;            // ค่าที่ดึงไปใส่ข้อความรอบล่าสุด เผื่อส่งไม่สำเร็จ

void IRAM_ATTR onBeamBreak() {
  uint32_t now = millis();
  portENTER_CRITICAL_ISR(&beamMux);
  if (now - lastBeamMs > BEAM_DEBOUNCE_MS) {
    beamCount++;
    lastBeamMs = now;
  }
  portEXIT_CRITICAL_ISR(&beamMux);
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
void returnBeamCount(uint32_t n) {
  portENTER_CRITICAL(&beamMux);
  beamCount += n;
  portEXIT_CRITICAL(&beamMux);
}
#endif

#ifdef ULTRASONIC
#include <Ultrasonic.h>

Ultrasonic us(US_TRIG_PIN, US_ECHO_PIN);
TaskHandle_t UltrasonicTask;
QueueHandle_t UltrasonicQueue = NULL;

// สรุปสถานะล่าสุดไว้ให้ telemetry ใช้ (gateway รอฟิลด์ occupied กับ dist_cm)
volatile int usLastCm = -1;    // ระยะที่อ่านได้ล่าสุด, -1 = ยังไม่ได้อ่าน หรืออ่านไม่ได้
volatile int usOccupied = 0;   // 1 = มีคนอยู่ในห้อง

void UltrasonicTaskCode(void* pvParameters) {
  UltrasonicQueue = xQueueCreate(REPORT_INTERVAL_MS / US_INTERVAL_MS * (MAX_ATTEMPTS + 2), sizeof(int));

  for (;;) {
    int value = us.read(CM);
    usLastCm = value;
    // ไกลเกินระยะหรืออ่านไม่ได้ จะได้ 0 จึงต้องเช็ก > 0 ก่อน ไม่ให้นับเป็นมีคน
    usOccupied = (value > 0 && value < OCCUPIED_CM) ? 1 : 0;
    xQueueSend(UltrasonicQueue, &value, (TickType_t)10);
    delay(US_INTERVAL_MS);
  }
}
#endif

#ifdef WATER_LEVEL

#endif

#pragma region telemetry
TaskHandle_t TelemetryTask;

volatile bool sendDone = false;
volatile bool sendOk = false;
uint32_t seq = 0;
int failStreak = 0;

void buildDocument(JsonDocument& doc) {
#ifdef IR_BEAM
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
  doc["dist_cm"] = usLastCm < 0 ? 0 : usLastCm;
#endif
#ifdef WATER_LEVEL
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
    delay(REPORT_INTERVAL_MS);

    JsonDocument doc;
    doc["node_id"] = NODE_ID;
    doc["seq"] = seq;
    buildDocument(doc);

    unsigned char buf[512];
    size_t len = serializeJson(doc, buf);
    bool ok = sendWithRetry(buf, len);
    Serial.printf("%s  %s\n", buf, ok ? "OK" : "FAILED");
    seq++;

    if (ok) {
      failStreak = 0;
    } else {
#ifdef IR_BEAM
      returnBeamCount(beamTaken);  // ส่งไม่สำเร็จ เก็บจำนวนคนไว้ส่งรอบหน้า
#endif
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
  Serial.printf("\n=== Sensor node %s ===\n", NODE_ID);

#ifdef IR_BEAM
  pinMode(BEAM_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(BEAM_PIN), onBeamBreak, FALLING);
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
    "TelemetryTask",
    10000,
    NULL,
    2,
    &UltrasonicTask
  );
#endif
}

void loop() {

}

