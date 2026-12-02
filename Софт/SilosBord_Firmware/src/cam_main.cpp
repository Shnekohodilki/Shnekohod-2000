#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <esp_camera.h>
#include <soc/soc.h>
#include <soc/rtc_cntl_reg.h>
#include <cstring>

#include "espnow_video_proto.h"

// ============================================================================
// AI-Thinker ESP32-CAM Pinout
// ============================================================================
constexpr int CAM_PIN_PWDN     = 32;
constexpr int CAM_PIN_RESET    = -1;
constexpr int CAM_PIN_XCLK     = 0;
constexpr int CAM_PIN_SIOD     = 26;
constexpr int CAM_PIN_SIOC     = 27;

constexpr int CAM_PIN_D7       = 35;
constexpr int CAM_PIN_D6       = 34;
constexpr int CAM_PIN_D5       = 39;
constexpr int CAM_PIN_D4       = 36;
constexpr int CAM_PIN_D3       = 21;
constexpr int CAM_PIN_D2       = 19;
constexpr int CAM_PIN_D1       = 18;
constexpr int CAM_PIN_D0       = 5;
constexpr int CAM_PIN_VSYNC    = 25;
constexpr int CAM_PIN_HREF     = 23;
constexpr int CAM_PIN_PCLK     = 22;

constexpr uint8_t PIN_FLASH_LED  = 4;   // Bright white flash LED (active HIGH)
constexpr uint8_t PIN_STATUS_LED = 33;  // Rear red LED (active LOW)

// ============================================================================
// Globals
// ============================================================================
static SemaphoreHandle_t g_txSem = nullptr;
static volatile bool     g_lastTxOk = false;
static volatile bool     g_ledState = false;

static uint16_t g_chunkSize      = ESPNOW_CHUNK_SIZE_V2;
static uint16_t g_frameId        = 0;
static uint32_t g_framesSent     = 0;
static uint32_t g_txOkCount      = 0;
static uint32_t g_txFailCount    = 0;
static uint32_t g_lastFrameBytes = 0;

static uint8_t  g_pktBuf[sizeof(EspNowVideoHeader) + ESPNOW_CHUNK_SIZE_V2];
static String   g_serialCmdBuf;

static void applyFlashLed(bool on) {
    g_ledState = on;
    digitalWrite(PIN_FLASH_LED, on ? HIGH : LOW);
}

static void onEspNowSend(const esp_now_send_info_t* /*tx_info*/, esp_now_send_status_t status) {
    g_lastTxOk = (status == ESP_NOW_SEND_SUCCESS);
    if (g_txSem != nullptr) {
        xSemaphoreGiveFromISR(g_txSem, nullptr);
    }
}

static void onEspNowRecv(const esp_now_recv_info_t* /*recv_info*/, const uint8_t* data, int len) {
    if (len < static_cast<int>(sizeof(EspNowCtrlPacket))) {
        return;
    }
    const EspNowCtrlPacket* pkt = reinterpret_cast<const EspNowCtrlPacket*>(data);
    if (pkt->magic == ESPNOW_PROTO_MAGIC && pkt->type == ESPNOW_PKT_CTRL_LED) {
        applyFlashLed(pkt->ledOn != 0);
        Serial.printf("[CTRL] ESP-NOW LED -> %s\n", pkt->ledOn ? "ON" : "OFF");
    }
}

static bool initCamera() {
    // Hardware power-cycle camera sensor via PWDN to avoid stuck SCCB after soft reset
    pinMode(CAM_PIN_PWDN, OUTPUT);
    digitalWrite(CAM_PIN_PWDN, HIGH);
    delay(20);
    digitalWrite(CAM_PIN_PWDN, LOW);
    delay(20);

    camera_config_t config = {};
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer   = LEDC_TIMER_0;
    config.pin_d0       = CAM_PIN_D0;
    config.pin_d1       = CAM_PIN_D1;
    config.pin_d2       = CAM_PIN_D2;
    config.pin_d3       = CAM_PIN_D3;
    config.pin_d4       = CAM_PIN_D4;
    config.pin_d5       = CAM_PIN_D5;
    config.pin_d6       = CAM_PIN_D6;
    config.pin_d7       = CAM_PIN_D7;
    config.pin_xclk     = CAM_PIN_XCLK;
    config.pin_pclk     = CAM_PIN_PCLK;
    config.pin_vsync    = CAM_PIN_VSYNC;
    config.pin_href     = CAM_PIN_HREF;
    config.pin_sccb_sda = CAM_PIN_SIOD;
    config.pin_sccb_scl = CAM_PIN_SIOC;
    config.pin_pwdn     = CAM_PIN_PWDN;
    config.pin_reset    = CAM_PIN_RESET;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;

    if (psramFound()) {
        config.frame_size   = FRAMESIZE_QVGA; // 320x240 ~5-8 KB per JPEG frame
        config.jpeg_quality = 16;
        config.fb_count     = 2;
        config.fb_location  = CAMERA_FB_IN_PSRAM;
        config.grab_mode    = CAMERA_GRAB_LATEST;
        Serial.println("[CAM] PSRAM detected -> QVGA (q=16), fb_count=2");
    } else {
        config.frame_size   = FRAMESIZE_QVGA;
        config.jpeg_quality = 20;
        config.fb_count     = 1;
        config.fb_location  = CAMERA_FB_IN_DRAM;
        config.grab_mode    = CAMERA_GRAB_WHEN_EMPTY;
        Serial.println("[CAM] No PSRAM -> DRAM fallback, fb_count=1");
    }

    esp_err_t err = ESP_FAIL;
    for (int attempt = 1; attempt <= 3; ++attempt) {
        err = esp_camera_init(&config);
        if (err == ESP_OK) {
            break;
        }
        Serial.printf("[CAM] Attempt %d/3 failed (0x%x), retrying...\n", attempt, err);
        delay(150);
    }
    if (err != ESP_OK) {
        Serial.printf("[CAM] ERROR: esp_camera_init failed (0x%x)\n", err);
        return false;
    }

    sensor_t* s = esp_camera_sensor_get();
    if (s != nullptr) {
        s->set_brightness(s, 0);
        s->set_contrast(s, 0);
        s->set_saturation(s, 0);
        s->set_hmirror(s, 0);
        s->set_vflip(s, 0);
    }

    Serial.println("[CAM] OV2640 initialized successfully");
    return true;
}

static bool initEspNow() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, true);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_channel(ESPNOW_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

    uint32_t ver = 1;
    if (esp_now_get_version(&ver) == ESP_OK && ver >= 2) {
        g_chunkSize = ESPNOW_CHUNK_SIZE_V2;
    } else {
        g_chunkSize = ESPNOW_CHUNK_SIZE_V1;
    }

    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESPNOW] ERROR: esp_now_init failed");
        return false;
    }

    esp_now_register_send_cb(onEspNowSend);
    esp_now_register_recv_cb(onEspNowRecv);

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, SILOSBORD_RECEIVER_MAC, 6);
    peer.channel = ESPNOW_WIFI_CHANNEL;
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;

    if (esp_now_add_peer(&peer) != ESP_OK) {
        Serial.println("[ESPNOW] ERROR: esp_now_add_peer failed");
        return false;
    }

    // Use 24 Mbps OFDM instead of default 1 Mbps to slash channel airtime by ~24x
    esp_now_rate_config_t rateCfg = {};
    rateCfg.phymode = WIFI_PHY_MODE_11G;
    rateCfg.rate    = WIFI_PHY_RATE_24M;
    rateCfg.ersu    = false;
    rateCfg.dcm     = false;
    esp_err_t rateErr = esp_now_set_peer_rate_config(SILOSBORD_RECEIVER_MAC, &rateCfg);

    Serial.printf("[ESPNOW] Ready (v%lu, chunk=%u B, ch=%u, 24M=%s)\n",
                  static_cast<unsigned long>(ver),
                  g_chunkSize,
                  ESPNOW_WIFI_CHANNEL,
                  rateErr == ESP_OK ? "OK" : "DEFAULT");
    Serial.printf("[ESPNOW] Local STA MAC: %s -> Target MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  WiFi.macAddress().c_str(),
                  SILOSBORD_RECEIVER_MAC[0], SILOSBORD_RECEIVER_MAC[1], SILOSBORD_RECEIVER_MAC[2],
                  SILOSBORD_RECEIVER_MAC[3], SILOSBORD_RECEIVER_MAC[4], SILOSBORD_RECEIVER_MAC[5]);
    return true;
}

static void pollSerialCommands() {
    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            g_serialCmdBuf.trim();
            if (g_serialCmdBuf == "LED_ON") {
                applyFlashLed(true);
                Serial.println("[CTRL] Serial LED -> ON");
            } else if (g_serialCmdBuf == "LED_OFF") {
                applyFlashLed(false);
                Serial.println("[CTRL] Serial LED -> OFF");
            }
            g_serialCmdBuf = "";
        } else if (g_serialCmdBuf.length() < 32) {
            g_serialCmdBuf += c;
        }
    }
}

static void sendFrameOverEspNow(const camera_fb_t* fb) {
    const uint32_t totalLen = fb->len;
    if (totalLen == 0 || totalLen > ESPNOW_MAX_FRAME_SIZE) {
        return;
    }

    const uint16_t totalChunks = static_cast<uint16_t>((totalLen + g_chunkSize - 1) / g_chunkSize);
    const uint16_t frameId = ++g_frameId;
    g_lastFrameBytes = totalLen;

    uint32_t offset = 0;
    for (uint16_t idx = 0; idx < totalChunks; ++idx) {
        const uint16_t payloadLen = static_cast<uint16_t>(
            min<uint32_t>(g_chunkSize, totalLen - offset)
        );

        EspNowVideoHeader* hdr = reinterpret_cast<EspNowVideoHeader*>(g_pktBuf);
        hdr->magic       = ESPNOW_PROTO_MAGIC;
        hdr->type        = ESPNOW_PKT_VIDEO_CHUNK;
        hdr->flags       = 0;
        hdr->frameId     = frameId;
        hdr->chunkIdx    = idx;
        hdr->totalChunks = totalChunks;
        hdr->payloadLen  = payloadLen;
        hdr->frameSize   = totalLen;

        memcpy(g_pktBuf + sizeof(EspNowVideoHeader), fb->buf + offset, payloadLen);

        // Drain stale semaphore before sending
        xSemaphoreTake(g_txSem, 0);
        esp_err_t err = esp_now_send(SILOSBORD_RECEIVER_MAC,
                                     g_pktBuf,
                                     sizeof(EspNowVideoHeader) + payloadLen);
        if (err == ESP_OK) {
            if (xSemaphoreTake(g_txSem, pdMS_TO_TICKS(25)) == pdTRUE && g_lastTxOk) {
                ++g_txOkCount;
            } else {
                ++g_txFailCount;
            }
        } else {
            ++g_txFailCount;
            delay(2);
        }

        offset += payloadLen;
    }
    ++g_framesSent;
}

void setup() {
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

    pinMode(PIN_FLASH_LED, OUTPUT);
    applyFlashLed(false);
    pinMode(PIN_STATUS_LED, OUTPUT);
    digitalWrite(PIN_STATUS_LED, HIGH); // OFF (active LOW)

    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println("============================================");
    Serial.println("  SilosBord ESP32-CAM (ESP-NOW Video TX)    ");
    Serial.println("============================================");

    g_txSem = xSemaphoreCreateBinary();

    if (!initCamera()) {
        Serial.println("[FATAL] Camera init failed! Restarting in 2s...");
        for (int i = 0; i < 4; ++i) {
            digitalWrite(PIN_STATUS_LED, LOW);
            delay(200);
            digitalWrite(PIN_STATUS_LED, HIGH);
            delay(300);
        }
        ESP.restart();
    }

    if (!initEspNow()) {
        Serial.println("[FATAL] ESP-NOW init failed! Restarting in 2s...");
        delay(2000);
        ESP.restart();
    }

    // Signal ready with brief blink on rear red LED
    digitalWrite(PIN_STATUS_LED, LOW);
    delay(120);
    digitalWrite(PIN_STATUS_LED, HIGH);
}

void loop() {
    static uint32_t lastFrameMs = 0;
    static uint32_t lastStatMs  = millis();

    pollSerialCommands();

    uint32_t nowMs = millis();
    // Pace to ~10 FPS (100 ms) so SoftAP <-> Phone Wi-Fi on channel 6 stays uncongested
    if (nowMs - lastFrameMs >= 100U) {
        lastFrameMs = nowMs;
        camera_fb_t* fb = esp_camera_fb_get();
        if (fb != nullptr) {
            sendFrameOverEspNow(fb);
            esp_camera_fb_return(fb);
        } else {
            Serial.println("[CAM] Frame capture failed");
        }
    }

    nowMs = millis();
    if (nowMs - lastStatMs >= 2000U) {
        float dt = static_cast<float>(nowMs - lastStatMs) * 1e-3f;
        float fps = static_cast<float>(g_framesSent) / dt;
        Serial.printf("[TX] FPS=%.1f | LastFrame=%lu B | Pkts OK=%lu FAIL=%lu | LED=%s\n",
                      fps,
                      static_cast<unsigned long>(g_lastFrameBytes),
                      static_cast<unsigned long>(g_txOkCount),
                      static_cast<unsigned long>(g_txFailCount),
                      g_ledState ? "ON" : "OFF");
        g_framesSent  = 0;
        g_txOkCount   = 0;
        g_txFailCount = 0;
        lastStatMs = nowMs;
        digitalWrite(PIN_STATUS_LED, !digitalRead(PIN_STATUS_LED));
    }

    delay(10);
}
