#pragma once
#include <Arduino.h>

#ifdef NODE_IDN
#define __NODE_ID(ID) "WC-" #ID
#define _NODE_ID(ID) __NODE_ID(ID)
#define NODE_ID _NODE_ID(NODE_IDN)
#else
#define NODE_ID "TEST"
#define IR_BEAM
#define ULTRASONIC
#define WATER_LEVEL
#define OPT_TELEM
#endif

// ---------- Gateway ----------
// MAC address ของ gateway (gateway พิมพ์ออกมาตอนเปิดเครื่อง: "Gateway MAC: ...")
static const uint8_t GATEWAY_MAC[6] = { 0x48, 0x9D, 0x31, 0xE3, 0xC9, 0x78 };

// ชื่อ Wi-Fi (hotspot) ที่ gateway ต่ออยู่ ใช้หา channel เท่านั้น node ไม่ได้ต่อ Wi-Fi
#define WIFI_SSID "OnBed-Hotspot"

// ---------- WC-1 ----------
#if NODE_IDN == 1
#define IR_BEAM           // KY-032 จับคนที่เดินใกล้เซ็นเซอร์ (นับร่วมกับ ultrasonic)
#define ULTRASONIC
#define PEOPLE_FROM_US    // ultrasonic ช่วยนับด้วย: ระยะลดลงกะทันหัน = มีคนเดินผ่าน (จับได้ไกลกว่า KY-032)
#endif

// ถ้าเปิดทั้ง KY-032 และ PEOPLE_FROM_US: ตัวไหนเห็นก่อนนับ 1 คน อีกตัวเห็นตามมาภายในเวลานี้ = คนเดิม
// ถ้าใช้ตัวเดียว ไม่ต้องรวม (KY-032 มี BEAM_DEBOUNCE_MS ของตัวเองอยู่แล้ว)
// KY-032 จะนับได้ก็ต่อเมื่อ ultrasonic เห็นระยะสั้นกว่าตอนว่างเกิน US_CONFIRM_CM ภายใน PEOPLE_MERGE_MS (กันนับหลอก)
#if defined(IR_BEAM) && defined(PEOPLE_FROM_US)
#define PEOPLE_MERGE_MS   2000
#define US_CONFIRM_CM     8
#else
#define PEOPLE_MERGE_MS   0
#endif
#define US_KY_SAME_MS     5000  // KY-032 ติดภายใน 5 วินาทีหลัง ultrasonic นับ = คนเดิม
#ifndef US_CONFIRM_CM
#define US_CONFIRM_CM     8
#endif

// ---------- WC-2 ----------
#if NODE_IDN == 2
#define WATER_LEVEL
#endif

// ---------- Sensors ----------
#ifdef IR_BEAM
#define BEAM_PIN          27  // KY-032 (obstacle avoidance) ขา OUT: LOW เมื่อมีคนผ่านหน้าเซ็นเซอร์
#define BEAM_DEBOUNCE_MS  500 // คนหนึ่งคนอาจทำให้สัญญาณกระพริบหลายครั้ง นับใหม่ได้หลัง 500 ms
#define BEAM_SETTLE_MS    20  // สัญญาณต้องนิ่ง 20 ms ถึงเชื่อว่าเปลี่ยนจริง (กรองการกระพริบจากสายหลวม)
#define BEAM_MIN_MS       50  // ต้องถูกบังอย่างน้อย 50 ms ถึงนับ (สัญญาณรบกวนสั้นๆ ไม่นับ)
#define BEAM_MAX_MS       5000 // บังนานเกิน 5 วินาที = เซ็นเซอร์ค้าง/มีของวางขวาง ไม่นับ
#endif

#ifdef ULTRASONIC
#define US_TRIG_PIN       26  // Ultrasonic Trigger (ตาม docs/wiring.md)
#define US_ECHO_PIN       33  // Ultrasonic Echo
#ifdef PEOPLE_FROM_US
#define US_INTERVAL_MS    100 // นับคนด้วย: อ่านทุก 0.1 วินาที (HC-SR04 ต้องเว้นอย่างน้อย 60 ms)
#define US_QUEUE_EVERY    10  // เก็บค่าดิบลงคิวทุก 10 ครั้ง (= 1 ค่า/วินาที) ไว้ดู debug
#define US_MISS_TOLERANCE 10  // อ่านไม่ได้ติดกันไม่เกิน 10 ครั้ง (1 วินาที) ยังใช้ค่าล่าสุด
#else
#define US_INTERVAL_MS    1000 // วัด occupied อย่างเดียว อ่านทุก 1 วินาทีพอ
#define US_QUEUE_EVERY    1
#define US_MISS_TOLERANCE 3   // อ่านไม่ได้ติดกันไม่เกิน 3 ครั้ง ยังใช้ค่าล่าสุดที่อ่านได้ (กัน occupied กระพริบ)
#endif
#define OCCUPIED_CM       60  // วัดได้ใกล้กว่านี้ = มีคนอยู่ในห้อง (ตั้งใหม่ตามห้องจริง)
// ระยะสูงสุดที่อ่านได้คำนวณจาก timeout ใน main.cpp (usTimeout / maxDist ตามโค้ดของ branch sensor-node)
// นับคนจาก ultrasonic (PEOPLE_FROM_US): เรียนรู้ระยะตอนว่าง (baseline) เอง ไม่ต้องตั้งตามห้อง
#define US_PASS_DELTA_CM  25  // ใกล้กว่า baseline เกิน 25 ซม. = มีคนอยู่หน้าเซ็นเซอร์
#define US_PASS_CONFIRM   2   // ต้องเห็นติดกัน 2 ครั้ง (0.2 วินาที) ถึงนับ กันค่ากระโดดครั้งเดียว
#define US_CLEAR_CONFIRM  10  // ต้องกลับมาว่างติดกัน 10 ครั้ง (1 วินาที) ถึงพร้อมนับคนต่อไป (คนยืนขยับตัวหน้าเซ็นเซอร์จะไม่ถูกนับซ้ำ)
#define US_MIN_GAP_MS     2000 // นับคนถัดไปได้เร็วสุด 2 วินาทีหลังคนก่อน
#define US_REBASE_MS      5000 // ระยะเปลี่ยนค้าง (ย้ายของ/ประตูเปิดค้าง) เกิน 5 วินาทีโดยไม่ใช่คน → ใช้เป็น baseline ใหม่
// แยกคนกับสิ่งของ: คนขยับตัวตลอด ระยะจะแกว่ง ส่วนของวาง (ถังน้ำ รถเข็น) ระยะนิ่งสนิท
#define US_STILL_TOL_CM   2   // ระยะแกว่งไม่เกิน ±2 ซม. = ถือว่านิ่ง
#define US_STILL_MS       (10UL * 60 * 1000)  // นิ่งนานเกิน 10 นาที = น่าจะเป็นสิ่งของ ไม่นับว่ามีคน
#endif

#ifdef WATER_LEVEL
#define WATER_LEVEL_PIN       35  // Water level sensor (ตาม docs/wiring.md, ต้องเป็น ADC1 เพราะเปิด Wi-Fi อยู่)
#define WATER_LEVEL_INTERVAL_MS  500  // อ่านค่าทุก 0.5 วินาที (branch sensor-node ตั้ง 1000; ใช้ 500 เพื่อให้แจ้งพื้นเปียกภายใน ~1 วินาที ตาม T3)
#define LEAK_THRESHOLD        1000  // ค่า ADC มากกว่านี้ = พื้นเปียก (แห้ง ~180 / ฟองน้ำเปียก ~1950 ตั้งใหม่ตามห้องจริง)
#define LEAK_CONFIRM_READS    2     // ต้องอ่านได้ค่าใหม่ติดกัน 2 ครั้ง (~1 วินาที) ถึงเปลี่ยนสถานะ กันค่ากระพริบ
#endif

// ---------- Telemetry ----------
#define REPORT_INTERVAL_MS 10000   // ส่งข้อมูลทุก 10 วินาที
#define ESPNOW_MAX_LEN     250     // ESP-NOW ส่งได้ไม่เกิน 250 byte ต่อข้อความ
#define MAX_ATTEMPTS       4       // ส่ง 1 ครั้ง + ส่งซ้ำได้อีก 3 ครั้ง
#define FAILS_BEFORE_RESCAN 3      // ส่งไม่ถึงติดกัน 3 รอบ → หา channel ใหม่
