#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <AccelStepper.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <ArduinoJson.h>
#include <esp_task_wdt.h>
#include <cmath>
#include <cstring>

#include "config.h"
#include "espnow_video_proto.h"
#include "web_page.h"

// ============================================================================
// Shared Motor State (Protected by Spinlock between Core 0 and Core 1)
// ============================================================================
struct MotionCommand {
    float targetLeftSpeed;
    float targetRightSpeed;
    bool  eStop;
};

struct MotionFeedback {
    float currentLeftRatio;
    float currentRightRatio;
};

static portMUX_TYPE g_motionMux = portMUX_INITIALIZER_UNLOCKED;
static MotionCommand  g_motionCmd = {0.0f, 0.0f, false};
static MotionFeedback g_motionFb  = {0.0f, 0.0f};

// ============================================================================
// Core 1: Hardware Stepper Drivers (Zero delays, Zero network)
// ============================================================================
static AccelStepper g_leftStepper(AccelStepper::DRIVER, PIN_LEFT_STEP, PIN_LEFT_DIR);
static AccelStepper g_rightStepper(AccelStepper::DRIVER, PIN_RIGHT_STEP, PIN_RIGHT_DIR);

static TaskHandle_t g_stepperTaskHandle = nullptr;
static TaskHandle_t g_networkTaskHandle = nullptr;

static float moveToward(float current, float target, float maxDelta) {
    if (current < target) {
        return fminf(current + maxDelta, target);
    }
    if (current > target) {
        return fmaxf(current - maxDelta, target);
    }
    return target;
}

static void stepperTask(void* /*pvParameters*/) {
    // Unsubscribe Core 1 IDLE task from TWDT if active so tight step generation never trips WDT
    TaskHandle_t idle1 = xTaskGetIdleTaskHandleForCore(CORE_STEPPER);
    if (idle1 != nullptr && esp_task_wdt_status(idle1) == ESP_OK) {
        esp_task_wdt_delete(idle1);
    }

    g_leftStepper.setEnablePin(PIN_LEFT_EN);
    g_leftStepper.setPinsInverted(LEFT_MOTOR_INVERT_DIR, false, true);  // EN active LOW
    g_leftStepper.setMaxSpeed(STEPPER_MAX_SPEED);
    g_leftStepper.setSpeed(0.0f);
    g_leftStepper.enableOutputs();

    g_rightStepper.setEnablePin(PIN_RIGHT_EN);
    g_rightStepper.setPinsInverted(RIGHT_MOTOR_INVERT_DIR, false, true); // EN active LOW
    g_rightStepper.setMaxSpeed(STEPPER_MAX_SPEED);
    g_rightStepper.setSpeed(0.0f);
    g_rightStepper.enableOutputs();

    float curLeftSpeed  = 0.0f;
    float curRightSpeed = 0.0f;
    bool  outputsEnabled = true;
    uint32_t lastRampUs = micros();

    for (;;) {
        MotionCommand cmd;
        portENTER_CRITICAL(&g_motionMux);
        cmd = g_motionCmd;
        portEXIT_CRITICAL(&g_motionMux);

        if (cmd.eStop) {
            if (outputsEnabled) {
                curLeftSpeed  = 0.0f;
                curRightSpeed = 0.0f;
                g_leftStepper.setSpeed(0.0f);
                g_rightStepper.setSpeed(0.0f);
                g_leftStepper.disableOutputs();
                g_rightStepper.disableOutputs();
                outputsEnabled = false;

                portENTER_CRITICAL(&g_motionMux);
                g_motionFb.currentLeftRatio  = 0.0f;
                g_motionFb.currentRightRatio = 0.0f;
                portEXIT_CRITICAL(&g_motionMux);
            }
            continue;
        }

        if (!outputsEnabled) {
            g_leftStepper.enableOutputs();
            g_rightStepper.enableOutputs();
            outputsEnabled = true;
            lastRampUs = micros();
        }

        uint32_t nowUs = micros();
        uint32_t elapsedUs = nowUs - lastRampUs;
        if (elapsedUs >= 5000U) {
            lastRampUs = nowUs;
            float dt = static_cast<float>(elapsedUs) * 1e-6f;
            float maxDelta = STEPPER_ACCEL * dt;

            curLeftSpeed  = moveToward(curLeftSpeed, cmd.targetLeftSpeed, maxDelta);
            curRightSpeed = moveToward(curRightSpeed, cmd.targetRightSpeed, maxDelta);

            g_leftStepper.setSpeed(curLeftSpeed);
            g_rightStepper.setSpeed(curRightSpeed);

            portENTER_CRITICAL(&g_motionMux);
            g_motionFb.currentLeftRatio  = curLeftSpeed / STEPPER_MAX_SPEED;
            g_motionFb.currentRightRatio = curRightSpeed / STEPPER_MAX_SPEED;
            portEXIT_CRITICAL(&g_motionMux);
        }

        g_leftStepper.runSpeed();
        g_rightStepper.runSpeed();
    }
}

// ============================================================================
// Core 0: Wi-Fi AP, AsyncWebServer, WebSocket, MPU-6050, Safety & Telemetry
// ============================================================================
enum AntiStuckPhase : uint8_t {
    AS_NONE = 0,
    AS_STOP,
    AS_REVERSE,
    AS_TURN
};

struct ControlState {
    float          joyX;
    float          joyY;
    uint32_t       lastJoyMs;
    bool           eStop;
    bool           ledOn;
    bool           antiStuckEnabled;
    bool           failsafeActive;
    AntiStuckPhase antiStuckPhase;
    uint32_t       antiStuckPhaseStartMs;
    uint32_t       antiStuckCooldownUntilMs;
    uint32_t       stallStartMs;
    bool           imuOk;
    float          rollDeg;
    float          pitchDeg;
    float          dynAccel;
    float          gyroMag;
};

static portMUX_TYPE g_ctrlMux = portMUX_INITIALIZER_UNLOCKED;
static ControlState g_ctrl = {
    0.0f, 0.0f, 0,
    false, false, true, false,
    AS_NONE, 0, 0, 0,
    false, 0.0f, 0.0f, 0.0f, 0.0f
};

static AsyncWebServer g_server(80);
static AsyncWebSocket g_ws("/ws");
static AsyncWebSocket g_videoWs("/video");
static Adafruit_MPU6050 g_mpu;

// ============================================================================
// ESP-NOW Video Receiver State
// ============================================================================
static SemaphoreHandle_t g_frameMutex = nullptr;

static uint8_t  g_rxFrameBuf[ESPNOW_MAX_FRAME_SIZE];
static uint16_t g_rxFrameId        = 0;
static uint32_t g_rxFrameSize      = 0;
static uint16_t g_rxTotalChunks    = 0;
static uint16_t g_rxChunksGot      = 0;
static uint16_t g_rxChunkStride    = 0;
static uint32_t g_rxChunkMask[6]   = {0}; // 192 chunks max

static uint8_t  g_readyFrameBuf[ESPNOW_MAX_FRAME_SIZE];
static uint32_t g_readyFrameSize   = 0;
static uint32_t g_readyFrameSeq    = 0;
static uint32_t g_rxCompletedTotal = 0;
static uint32_t g_rxPktsTotal      = 0;
static uint32_t g_joyRxTotal       = 0;
static uint32_t g_videoSentTotal   = 0;
static uint32_t g_rxLastFrameMs    = 0;

static uint8_t  g_camPeerMac[6]    = {
    ESP32CAM_DEFAULT_MAC[0], ESP32CAM_DEFAULT_MAC[1], ESP32CAM_DEFAULT_MAC[2],
    ESP32CAM_DEFAULT_MAC[3], ESP32CAM_DEFAULT_MAC[4], ESP32CAM_DEFAULT_MAC[5]
};
static bool     g_espNowReady      = false;

static void setCamLed(bool on) {
    Serial2.print(on ? "LED_ON\n" : "LED_OFF\n");
    if (g_espNowReady) {
        EspNowCtrlPacket pkt = {};
        pkt.magic = ESPNOW_PROTO_MAGIC;
        pkt.type  = ESPNOW_PKT_CTRL_LED;
        pkt.ledOn = on ? 1 : 0;
        esp_now_send(g_camPeerMac, reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
    }
    Serial.printf("[CAM] LED -> %s (UART2 + ESP-NOW)\n", on ? "ON" : "OFF");
}

static void onEspNowVideoRecv(const esp_now_recv_info_t* recvInfo, const uint8_t* data, int len) {
    ++g_rxPktsTotal;
    if (len < static_cast<int>(sizeof(EspNowVideoHeader))) {
        return;
    }

    const EspNowVideoHeader* hdr = reinterpret_cast<const EspNowVideoHeader*>(data);
    if (hdr->magic != ESPNOW_PROTO_MAGIC || hdr->type != ESPNOW_PKT_VIDEO_CHUNK) {
        return;
    }
    if (hdr->frameSize == 0 || hdr->frameSize > ESPNOW_MAX_FRAME_SIZE ||
        hdr->totalChunks == 0 || hdr->totalChunks > 192 ||
        hdr->chunkIdx >= hdr->totalChunks || hdr->payloadLen == 0) {
        return;
    }
    if (static_cast<int>(sizeof(EspNowVideoHeader) + hdr->payloadLen) > len) {
        return;
    }

    if (recvInfo != nullptr && recvInfo->src_addr != nullptr) {
        if (memcmp(g_camPeerMac, recvInfo->src_addr, 6) != 0) {
            memcpy(g_camPeerMac, recvInfo->src_addr, 6);
            esp_now_peer_info_t peer = {};
            memcpy(peer.peer_addr, g_camPeerMac, 6);
            peer.channel = ESPNOW_WIFI_CHANNEL;
            peer.ifidx   = WIFI_IF_STA;
            peer.encrypt = false;
            if (!esp_now_is_peer_exist(g_camPeerMac)) {
                esp_now_add_peer(&peer);
            }
        }
    }

    if (hdr->frameId != g_rxFrameId) {
        g_rxFrameId     = hdr->frameId;
        g_rxFrameSize   = hdr->frameSize;
        g_rxTotalChunks = hdr->totalChunks;
        g_rxChunksGot   = 0;
        g_rxChunkStride = 0;
        memset(g_rxChunkMask, 0, sizeof(g_rxChunkMask));
    }

    if (hdr->chunkIdx == 0) {
        g_rxChunkStride = hdr->payloadLen;
    } else if (g_rxChunkStride == 0) {
        // Missed chunk 0; cannot reassemble this frame reliably
        return;
    }

    const uint32_t offset = (hdr->chunkIdx == 0)
        ? 0U
        : static_cast<uint32_t>(hdr->chunkIdx) * static_cast<uint32_t>(g_rxChunkStride);

    if (offset + hdr->payloadLen > g_rxFrameSize) {
        return;
    }

    const uint8_t  wordIdx = static_cast<uint8_t>(hdr->chunkIdx >> 5);
    const uint32_t bitMask = (1UL << (hdr->chunkIdx & 31U));
    if ((g_rxChunkMask[wordIdx] & bitMask) == 0U) {
        memcpy(g_rxFrameBuf + offset, data + sizeof(EspNowVideoHeader), hdr->payloadLen);
        g_rxChunkMask[wordIdx] |= bitMask;
        ++g_rxChunksGot;
    }

    if (g_rxChunksGot == g_rxTotalChunks) {
        // Basic JPEG SOI check (0xFF 0xD8)
        if (g_rxFrameSize >= 2 && g_rxFrameBuf[0] == 0xFF && g_rxFrameBuf[1] == 0xD8) {
            if (g_frameMutex != nullptr && xSemaphoreTake(g_frameMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
                memcpy(g_readyFrameBuf, g_rxFrameBuf, g_rxFrameSize);
                g_readyFrameSize = g_rxFrameSize;
                ++g_readyFrameSeq;
                g_rxLastFrameMs = millis();
                ++g_rxCompletedTotal;
                xSemaphoreGive(g_frameMutex);
            }
        }
        g_rxChunksGot = 0;
    }
}

static const char* getStatusText(const ControlState& st) {
    if (st.eStop) {
        return "E-STOP";
    }
    switch (st.antiStuckPhase) {
        case AS_STOP:    return "ЗАЩИТА: СТОП";
        case AS_REVERSE: return "ЗАЩИТА: РЕВЕРС";
        case AS_TURN:    return "ЗАЩИТА: РАЗВОРОТ";
        case AS_NONE:
        default:
            break;
    }
    if (st.failsafeActive) {
        return "FAILSAFE";
    }
    if (fabsf(st.joyX) > JOYSTICK_DEADZONE || fabsf(st.joyY) > JOYSTICK_DEADZONE) {
        return "ДВИЖЕНИЕ";
    }
    return "ОЖИДАНИЕ";
}

static void handleWsMessage(const uint8_t* data, size_t len) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, data, len);
    if (err) {
        return;
    }

    const char* type = doc["type"] | "";
    if (strcmp(type, "joy") == 0) {
        ++g_joyRxTotal;
        float x = constrain(doc["x"] | 0.0f, -1.0f, 1.0f);
        float y = constrain(doc["y"] | 0.0f, -1.0f, 1.0f);
        portENTER_CRITICAL(&g_ctrlMux);
        g_ctrl.joyX = x;
        g_ctrl.joyY = y;
        g_ctrl.lastJoyMs = millis();
        g_ctrl.failsafeActive = false;
        portEXIT_CRITICAL(&g_ctrlMux);
    } else if (strcmp(type, "estop") == 0) {
        bool active = doc["state"] | true;
        portENTER_CRITICAL(&g_ctrlMux);
        g_ctrl.eStop = active;
        if (active) {
            g_ctrl.joyX = 0.0f;
            g_ctrl.joyY = 0.0f;
            g_ctrl.antiStuckPhase = AS_NONE;
            g_ctrl.stallStartMs = 0;
        } else {
            g_ctrl.lastJoyMs = millis();
        }
        portEXIT_CRITICAL(&g_ctrlMux);
        Serial.printf("[SAFETY] E-STOP %s\n", active ? "ACTIVATED" : "CLEARED");
    } else if (strcmp(type, "led") == 0) {
        bool ledState = doc["state"] | false;
        portENTER_CRITICAL(&g_ctrlMux);
        g_ctrl.ledOn = ledState;
        portEXIT_CRITICAL(&g_ctrlMux);
        setCamLed(ledState);
    } else if (strcmp(type, "antistuck") == 0) {
        bool enabled = doc["enabled"] | true;
        portENTER_CRITICAL(&g_ctrlMux);
        g_ctrl.antiStuckEnabled = enabled;
        if (!enabled) {
            g_ctrl.antiStuckPhase = AS_NONE;
            g_ctrl.stallStartMs = 0;
        }
        portEXIT_CRITICAL(&g_ctrlMux);
        Serial.printf("[SAFETY] Anti-Stuck %s\n", enabled ? "ENABLED" : "DISABLED");
    }
}

static void onWsEvent(AsyncWebSocket* /*server*/,
                      AsyncWebSocketClient* client,
                      AwsEventType type,
                      void* arg,
                      uint8_t* data,
                      size_t len) {
    switch (type) {
        case WS_EVT_CONNECT:
            Serial.printf("[WS] Client #%lu connected from %s\n",
                          static_cast<unsigned long>(client->id()),
                          client->remoteIP().toString().c_str());
            break;

        case WS_EVT_DISCONNECT:
            Serial.printf("[WS] Client #%lu disconnected\n",
                          static_cast<unsigned long>(client->id()));
            break;

        case WS_EVT_ERROR:
            Serial.printf("[WS] Client #%lu ERROR\n",
                          static_cast<unsigned long>(client->id()));
            break;

        case WS_EVT_DATA: {
            AwsFrameInfo* info = static_cast<AwsFrameInfo*>(arg);
            if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) {
                handleWsMessage(data, len);
            }
            break;
        }

        default:
            break;
    }
}

static void initCameraUart() {
    Serial2.begin(CAM_UART_BAUD, SERIAL_8N1, PIN_CAM_RX, PIN_CAM_TX);
    setCamLed(false);
    Serial.printf("[CAM] UART2 initialized (RX=%u, TX=%u, %lu baud)\n",
                  PIN_CAM_RX, PIN_CAM_TX, static_cast<unsigned long>(CAM_UART_BAUD));
}

static void initImu() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(I2C_CLOCK_HZ);

    bool ok = g_mpu.begin(MPU6050_I2C_ADDR, &Wire);
    if (ok) {
        g_mpu.setAccelerometerRange(MPU6050_RANGE_4_G);
        g_mpu.setGyroRange(MPU6050_RANGE_500_DEG);
        g_mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
        Serial.printf("[IMU] MPU-6050 initialized on SDA=%u, SCL=%u (0x%02X)\n",
                      PIN_I2C_SDA, PIN_I2C_SCL, MPU6050_I2C_ADDR);
    } else {
        Serial.printf("[IMU] WARNING: MPU-6050 not found on SDA=%u, SCL=%u (0x%02X)\n",
                      PIN_I2C_SDA, PIN_I2C_SCL, MPU6050_I2C_ADDR);
    }

    portENTER_CRITICAL(&g_ctrlMux);
    g_ctrl.imuOk = ok;
    portEXIT_CRITICAL(&g_ctrlMux);
}

static volatile bool g_videoPullReady = false;

static void configurePeer24M(const uint8_t* mac) {
    esp_now_rate_config_t rateCfg = {};
    rateCfg.phymode = WIFI_PHY_MODE_11G;
    rateCfg.rate    = WIFI_PHY_RATE_24M;
    rateCfg.ersu    = false;
    rateCfg.dcm     = false;
    esp_now_set_peer_rate_config(mac, &rateCfg);
}

static void onVideoWsEvent(AsyncWebSocket* /*server*/,
                           AsyncWebSocketClient* client,
                           AwsEventType type,
                           void* /*arg*/,
                           uint8_t* /*data*/,
                           size_t /*len*/) {
    if (type == WS_EVT_CONNECT) {
        g_videoPullReady = true;
        Serial.printf("[VIDEO-WS] Client #%lu connected\n",
                      static_cast<unsigned long>(client->id()));
    } else if (type == WS_EVT_DISCONNECT) {
        if (g_videoWs.count() == 0) {
            g_videoPullReady = false;
        }
        Serial.printf("[VIDEO-WS] Client #%lu disconnected\n",
                      static_cast<unsigned long>(client->id()));
    } else if (type == WS_EVT_DATA) {
        // Browser sends 'n' after displaying previous frame (pull-ack flow control)
        g_videoPullReady = true;
    }
}

static void initEspNow() {
    g_frameMutex = xSemaphoreCreateMutex();
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_channel(ESPNOW_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESPNOW] ERROR: esp_now_init failed");
        return;
    }

    esp_now_register_recv_cb(onEspNowVideoRecv);

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, g_camPeerMac, 6);
    peer.channel = ESPNOW_WIFI_CHANNEL;
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) {
        Serial.println("[ESPNOW] WARNING: failed to add default CAM peer");
    } else {
        configurePeer24M(g_camPeerMac);
    }

    g_espNowReady = true;
    Serial.printf("[ESPNOW] Receiver ready on STA MAC %s (ch=%u)\n",
                  WiFi.macAddress().c_str(), ESPNOW_WIFI_CHANNEL);
}

static void initWifiAndServer() {
    IPAddress apIp(AP_IP_OCTETS[0], AP_IP_OCTETS[1], AP_IP_OCTETS[2], AP_IP_OCTETS[3]);
    IPAddress apGw(AP_GW_OCTETS[0], AP_GW_OCTETS[1], AP_GW_OCTETS[2], AP_GW_OCTETS[3]);
    IPAddress apSub(AP_SUBNET_OCTETS[0], AP_SUBNET_OCTETS[1], AP_SUBNET_OCTETS[2], AP_SUBNET_OCTETS[3]);

    WiFi.mode(WIFI_AP_STA);
    esp_err_t macErr = esp_wifi_set_mac(WIFI_IF_STA, const_cast<uint8_t*>(SILOSBORD_RECEIVER_MAC));
    if (macErr != ESP_OK) {
        Serial.printf("[WIFI] WARNING: esp_wifi_set_mac failed (0x%x)\n", macErr);
    }
    WiFi.softAPConfig(apIp, apGw, apSub);
    bool apStarted = WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASS, WIFI_AP_CHANNEL, 0, WIFI_AP_MAX_CONN);

    Serial.printf("[WIFI] SoftAP '%s' %s | IP: %s | Pass: %s | STA MAC: %s\n",
                  WIFI_AP_SSID,
                  apStarted ? "STARTED" : "FAILED",
                  WiFi.softAPIP().toString().c_str(),
                  WIFI_AP_PASS,
                  WiFi.macAddress().c_str());

    initEspNow();

    g_ws.onEvent(onWsEvent);
    g_server.addHandler(&g_ws);

    g_videoWs.onEvent(onVideoWsEvent);
    g_server.addHandler(&g_videoWs);

    g_server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
        AsyncWebServerResponse* resp = request->beginResponse(200, "text/html; charset=utf-8", WEB_PAGE_HTML);
        resp->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
        request->send(resp);
    });

    g_server.on("/jpg", HTTP_GET, [](AsyncWebServerRequest* request) {
        if (g_frameMutex == nullptr || xSemaphoreTake(g_frameMutex, pdMS_TO_TICKS(10)) != pdTRUE) {
            request->send(503, "text/plain", "Busy");
            return;
        }
        if (g_readyFrameSize == 0) {
            xSemaphoreGive(g_frameMutex);
            request->send(404, "text/plain", "No frame yet");
            return;
        }
        AsyncResponseStream* resp = request->beginResponseStream("image/jpeg");
        resp->addHeader("Cache-Control", "no-store");
        resp->write(g_readyFrameBuf, g_readyFrameSize);
        xSemaphoreGive(g_frameMutex);
        request->send(resp);
    });

    g_server.onNotFound([](AsyncWebServerRequest* request) {
        request->redirect("/");
    });

    g_server.begin();
    Serial.println("[HTTP] AsyncWebServer + WebSocket (/ws, /video, /jpg) started on port 80");
}

static void updateImuAndFilter(float dtSec) {
    sensors_event_t accel, gyro, temp;
    if (!g_mpu.getEvent(&accel, &gyro, &temp)) {
        return;
    }

    const float ax = accel.acceleration.x;
    const float ay = accel.acceleration.y;
    const float az = accel.acceleration.z;

    const float accelRoll  = atan2f(ay, az) * RAD_TO_DEG;
    const float accelPitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * RAD_TO_DEG;

    const float gxDeg = gyro.gyro.x * RAD_TO_DEG;
    const float gyDeg = gyro.gyro.y * RAD_TO_DEG;

    const float aMag = sqrtf(ax * ax + ay * ay + az * az);
    const float dynA = fabsf(aMag - 9.80665f);
    const float gMag = sqrtf(gyro.gyro.x * gyro.gyro.x +
                             gyro.gyro.y * gyro.gyro.y +
                             gyro.gyro.z * gyro.gyro.z);

    portENTER_CRITICAL(&g_ctrlMux);
    g_ctrl.rollDeg  = 0.96f * (g_ctrl.rollDeg + gxDeg * dtSec) + 0.04f * accelRoll;
    g_ctrl.pitchDeg = 0.96f * (g_ctrl.pitchDeg + gyDeg * dtSec) + 0.04f * accelPitch;
    g_ctrl.dynAccel = dynA;
    g_ctrl.gyroMag  = gMag;
    portEXIT_CRITICAL(&g_ctrlMux);
}

static void evaluateSafetyAndPublishMotion(uint32_t nowMs) {
    float targetLeft  = 0.0f;
    float targetRight = 0.0f;
    bool  eStop       = false;

    portENTER_CRITICAL(&g_ctrlMux);

    // 1. Failsafe: smooth stop if no joystick packet > 500 ms
    if (!g_ctrl.eStop && g_ctrl.antiStuckPhase == AS_NONE) {
        if (nowMs - g_ctrl.lastJoyMs > FAILSAFE_TIMEOUT_MS) {
            if (!g_ctrl.failsafeActive &&
                (fabsf(g_ctrl.joyX) > JOYSTICK_DEADZONE || fabsf(g_ctrl.joyY) > JOYSTICK_DEADZONE)) {
                Serial.println("[SAFETY] Failsafe triggered (>500ms without joystick) -> smooth stop");
            }
            g_ctrl.failsafeActive = true;
            g_ctrl.joyX = 0.0f;
            g_ctrl.joyY = 0.0f;
        }
    }

    // 2. Anti-Stuck evaluation (roll > 35 deg OR no acceleration while driving > 2 sec)
    if (g_ctrl.eStop || !g_ctrl.antiStuckEnabled) {
        g_ctrl.antiStuckPhase = AS_NONE;
        g_ctrl.stallStartMs   = 0;
    } else if (g_ctrl.antiStuckPhase == AS_NONE) {
        if (g_ctrl.imuOk && nowMs >= g_ctrl.antiStuckCooldownUntilMs) {
            bool rollExceeded = fabsf(g_ctrl.rollDeg) > ANTISTUCK_MAX_ROLL_DEG;
            bool isDriving = !g_ctrl.failsafeActive &&
                             (fabsf(g_ctrl.joyX) > JOYSTICK_DEADZONE ||
                              fabsf(g_ctrl.joyY) > JOYSTICK_DEADZONE);
            bool stalled = false;
            if (isDriving) {
                if (g_ctrl.dynAccel < ANTISTUCK_ACCEL_DELTA &&
                    g_ctrl.gyroMag < ANTISTUCK_GYRO_DELTA) {
                    if (g_ctrl.stallStartMs == 0) {
                        g_ctrl.stallStartMs = nowMs;
                    } else if (nowMs - g_ctrl.stallStartMs >= ANTISTUCK_STALL_MS) {
                        stalled = true;
                    }
                } else {
                    g_ctrl.stallStartMs = 0;
                }
            } else {
                g_ctrl.stallStartMs = 0;
            }

            if (rollExceeded || stalled) {
                g_ctrl.antiStuckPhase        = AS_STOP;
                g_ctrl.antiStuckPhaseStartMs = nowMs;
                g_ctrl.stallStartMs          = 0;
                Serial.printf("[ANTISTUCK] Triggered (%s, roll=%.1f deg) -> STOP\n",
                              rollExceeded ? "ROLL > 35" : "NO ACCEL > 2s",
                              g_ctrl.rollDeg);
            }
        }
    } else {
        uint32_t elapsed = nowMs - g_ctrl.antiStuckPhaseStartMs;
        if (g_ctrl.antiStuckPhase == AS_STOP && elapsed >= ANTISTUCK_STOP_MS) {
            g_ctrl.antiStuckPhase        = AS_REVERSE;
            g_ctrl.antiStuckPhaseStartMs = nowMs;
            Serial.println("[ANTISTUCK] Phase -> REVERSE (2s)");
        } else if (g_ctrl.antiStuckPhase == AS_REVERSE && elapsed >= ANTISTUCK_REVERSE_MS) {
            g_ctrl.antiStuckPhase        = AS_TURN;
            g_ctrl.antiStuckPhaseStartMs = nowMs;
            Serial.println("[ANTISTUCK] Phase -> COUNTER-TURN (1s)");
        } else if (g_ctrl.antiStuckPhase == AS_TURN && elapsed >= ANTISTUCK_TURN_MS) {
            g_ctrl.antiStuckPhase           = AS_NONE;
            g_ctrl.antiStuckCooldownUntilMs = nowMs + ANTISTUCK_COOLDOWN_MS;
            g_ctrl.lastJoyMs                = nowMs;
            g_ctrl.joyX                     = 0.0f;
            g_ctrl.joyY                     = 0.0f;
            Serial.println("[ANTISTUCK] Recovery complete");
        }
    }

    // 3. Compute desired tank motor speeds
    eStop = g_ctrl.eStop;
    if (eStop) {
        targetLeft  = 0.0f;
        targetRight = 0.0f;
    } else if (g_ctrl.antiStuckPhase == AS_STOP) {
        targetLeft  = 0.0f;
        targetRight = 0.0f;
    } else if (g_ctrl.antiStuckPhase == AS_REVERSE) {
        const float revSpeed = -ANTISTUCK_SPEED_RATIO * STEPPER_MAX_SPEED;
        targetLeft  = revSpeed;
        targetRight = revSpeed;
    } else if (g_ctrl.antiStuckPhase == AS_TURN) {
        const float turnSpeed = ANTISTUCK_SPEED_RATIO * STEPPER_MAX_SPEED;
        targetLeft  = turnSpeed;
        targetRight = -turnSpeed;
    } else if (g_ctrl.failsafeActive) {
        targetLeft  = 0.0f;
        targetRight = 0.0f;
    } else {
        float x = (fabsf(g_ctrl.joyX) < JOYSTICK_DEADZONE) ? 0.0f : g_ctrl.joyX;
        float y = (fabsf(g_ctrl.joyY) < JOYSTICK_DEADZONE) ? 0.0f : g_ctrl.joyY;
        float leftNorm  = y + x;
        float rightNorm = y - x;
        float maxMag = fmaxf(fabsf(leftNorm), fabsf(rightNorm));
        if (maxMag > 1.0f) {
            leftNorm  /= maxMag;
            rightNorm /= maxMag;
        }
        targetLeft  = leftNorm * STEPPER_MAX_SPEED;
        targetRight = rightNorm * STEPPER_MAX_SPEED;
    }

    portEXIT_CRITICAL(&g_ctrlMux);

    portENTER_CRITICAL(&g_motionMux);
    g_motionCmd.targetLeftSpeed  = targetLeft;
    g_motionCmd.targetRightSpeed = targetRight;
    g_motionCmd.eStop            = eStop;
    portEXIT_CRITICAL(&g_motionMux);
}

static void sendTelemetry() {
    g_ws.cleanupClients();
    if (g_ws.count() == 0) {
        return;
    }
    for (auto& c : g_ws.getClients()) {
        if (c.status() == WS_CONNECTED && c.queueLen() > 2) {
            return;
        }
    }

    ControlState st;
    portENTER_CRITICAL(&g_ctrlMux);
    st = g_ctrl;
    portEXIT_CRITICAL(&g_ctrlMux);

    MotionFeedback fb;
    portENTER_CRITICAL(&g_motionMux);
    fb = g_motionFb;
    portEXIT_CRITICAL(&g_motionMux);

    JsonDocument doc;
    doc["type"]      = "telemetry";
    doc["roll"]      = roundf(st.rollDeg * 10.0f) / 10.0f;
    doc["pitch"]     = roundf(st.pitchDeg * 10.0f) / 10.0f;
    doc["status"]    = getStatusText(st);
    doc["estop"]     = st.eStop;
    doc["led"]       = st.ledOn;
    doc["antistuck"] = st.antiStuckEnabled;
    doc["failsafe"]  = st.failsafeActive;
    doc["imu"]       = st.imuOk;
    doc["left"]      = fb.currentLeftRatio;
    doc["right"]     = fb.currentRightRatio;

    String payload;
    serializeJson(doc, payload);
    g_ws.textAll(payload);
}

static void pushVideoFrameToClients(uint32_t& lastPushedSeq, uint32_t nowMs, uint32_t& lastVideoPushMs) {
    g_videoWs.cleanupClients();
    if (g_videoWs.count() == 0) {
        return;
    }
    if (!g_videoPullReady && (nowMs - lastVideoPushMs < 1500U)) {
        return;
    }
    if (nowMs - lastVideoPushMs < 70U || ESP.getFreeHeap() < 40000U) {
        return;
    }
    for (auto& c : g_videoWs.getClients()) {
        if (c.status() == WS_CONNECTED && (c.queueLen() > 0 || c.queueIsFull())) {
            return;
        }
    }
    if (g_frameMutex == nullptr || xSemaphoreTake(g_frameMutex, pdMS_TO_TICKS(5)) != pdTRUE) {
        return;
    }

    if (g_readyFrameSeq == lastPushedSeq || g_readyFrameSize == 0) {
        xSemaphoreGive(g_frameMutex);
        return;
    }

    AsyncWebSocketMessageBuffer* wsBuf = g_videoWs.makeBuffer(g_readyFrameSize);
    if (wsBuf == nullptr) {
        xSemaphoreGive(g_frameMutex);
        return;
    }
    memcpy(wsBuf->get(), g_readyFrameBuf, g_readyFrameSize);
    lastPushedSeq = g_readyFrameSeq;
    xSemaphoreGive(g_frameMutex);

    g_videoPullReady = false;
    g_videoWs.binaryAll(wsBuf);
    ++g_videoSentTotal;
    lastVideoPushMs = nowMs;
}

static void networkImuTask(void* /*pvParameters*/) {
    initCameraUart();
    initImu();
    initWifiAndServer();

    xTaskCreatePinnedToCore(
        stepperTask,
        "StepperCore1",
        STEPPER_TASK_STACK,
        nullptr,
        2,
        &g_stepperTaskHandle,
        CORE_STEPPER
    );
    Serial.printf("[RTOS] StepperCore1 started on Core %d | NetImuCore0 running on Core %d\n",
                  CORE_STEPPER, xPortGetCoreID());

    uint32_t lastImuMs        = millis();
    uint32_t lastTelemMs      = millis();
    uint32_t lastVideoPushMs  = 0;
    uint32_t lastVideoStatMs  = millis();
    uint32_t lastPushedSeq    = 0;
    uint32_t prevRxTotal      = 0;
    uint32_t prevRxPkts       = 0;
    uint32_t prevJoy          = 0;
    uint32_t prevVidSent      = 0;

    portENTER_CRITICAL(&g_ctrlMux);
    g_ctrl.lastJoyMs = millis();
    portEXIT_CRITICAL(&g_ctrlMux);

    for (;;) {
        uint32_t nowMs = millis();

        if (nowMs - lastImuMs >= IMU_SAMPLE_INTERVAL_MS) {
            float dt = static_cast<float>(nowMs - lastImuMs) * 1e-3f;
            lastImuMs = nowMs;
            if (g_ctrl.imuOk) {
                updateImuAndFilter(dt);
            }
        }

        evaluateSafetyAndPublishMotion(nowMs);
        pushVideoFrameToClients(lastPushedSeq, nowMs, lastVideoPushMs);

        if (nowMs - lastTelemMs >= TELEMETRY_INTERVAL_MS) {
            lastTelemMs = nowMs;
            sendTelemetry();
        }

        if (nowMs - lastVideoStatMs >= 2000U) {
            uint32_t curTotal = 0;
            uint32_t lastBytes = 0;
            if (g_frameMutex != nullptr && xSemaphoreTake(g_frameMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
                curTotal  = g_rxCompletedTotal;
                lastBytes = g_readyFrameSize;
                xSemaphoreGive(g_frameMutex);
            }
            uint32_t deltaFrames  = curTotal - prevRxTotal;
            uint32_t deltaPkts    = g_rxPktsTotal - prevRxPkts;
            uint32_t deltaJoy     = g_joyRxTotal - prevJoy;
            uint32_t deltaVidSent = g_videoSentTotal - prevVidSent;
            prevRxTotal = curTotal;
            prevRxPkts  = g_rxPktsTotal;
            prevJoy     = g_joyRxTotal;
            prevVidSent = g_videoSentTotal;

            float dt = static_cast<float>(nowMs - lastVideoStatMs) * 1e-3f;
            Serial.printf("[STAT] rxPkts=%lu rxFPS=%.1f (%lu B) | vidSent=%lu | joyPkts=%lu | ws=%u vidWs=%u | heap=%lu\n",
                          static_cast<unsigned long>(deltaPkts),
                          static_cast<float>(deltaFrames) / dt,
                          static_cast<unsigned long>(lastBytes),
                          static_cast<unsigned long>(deltaVidSent),
                          static_cast<unsigned long>(deltaJoy),
                          static_cast<unsigned>(g_ws.count()),
                          static_cast<unsigned>(g_videoWs.count()),
                          static_cast<unsigned long>(ESP.getFreeHeap()));
            lastVideoStatMs = nowMs;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// ============================================================================
// Entry Points
// ============================================================================
void setup() {
    Serial.begin(115200);
    delay(250);
    Serial.println();
    Serial.println("============================================");
    Serial.println("  SilosBord ('СилосБорд') Firmware Booting  ");
    Serial.println("============================================");
    Serial.printf("[PINS] Left(STEP=%u,DIR=%u,EN=%u) Right(STEP=%u,DIR=%u,EN=%u)\n",
                  PIN_LEFT_STEP, PIN_LEFT_DIR, PIN_LEFT_EN,
                  PIN_RIGHT_STEP, PIN_RIGHT_DIR, PIN_RIGHT_EN);

    xTaskCreatePinnedToCore(
        networkImuTask,
        "NetImuCore0",
        NETWORK_TASK_STACK,
        nullptr,
        1,
        &g_networkTaskHandle,
        CORE_NETWORK_IMU
    );

    // Delete Arduino loopTask so Core 1 is dedicated purely to stepperTask
    vTaskDelete(nullptr);
}

void loop() {
    // Unused; loopTask is deleted at the end of setup()
}
