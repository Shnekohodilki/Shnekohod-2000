#pragma once

#include <stdint.h>

// ============================================================================
// Shared ESP-NOW Video & Control Protocol (ESP32-CAM <-> SilosBord ESP32)
// ============================================================================
constexpr uint16_t ESPNOW_PROTO_MAGIC        = 0x5342; // 'SB' (SilosBord)
constexpr uint8_t  ESPNOW_PKT_VIDEO_CHUNK    = 1;
constexpr uint8_t  ESPNOW_PKT_CTRL_LED       = 2;

// Must match WIFI_AP_CHANNEL in config.h so SoftAP + ESP-NOW share one radio channel
constexpr uint8_t  ESPNOW_WIFI_CHANNEL       = 6;

// Max payload per ESP-NOW packet:
// ESP-NOW v2.0 supports up to 1470 bytes; v1.0 supports up to 250 bytes.
constexpr uint16_t ESPNOW_CHUNK_SIZE_V2      = 1400;
constexpr uint16_t ESPNOW_CHUNK_SIZE_V1      = 220;

// Receiver (main SilosBord ESP32) STA MAC address (from esptool MAC: 28:05:a5:34:5f:b8)
constexpr uint8_t  SILOSBORD_RECEIVER_MAC[6] = {0x28, 0x05, 0xA5, 0x34, 0x5F, 0xB8};

// Default ESP32-CAM STA MAC address (from esptool MAC: 2c:bc:bb:84:56:ac)
constexpr uint8_t  ESP32CAM_DEFAULT_MAC[6]   = {0x2C, 0xBC, 0xBB, 0x84, 0x56, 0xAC};

// Max single JPEG frame size accepted over ESP-NOW
constexpr uint32_t ESPNOW_MAX_FRAME_SIZE     = 24576;

#pragma pack(push, 1)
struct EspNowVideoHeader {
    uint16_t magic;        // ESPNOW_PROTO_MAGIC
    uint8_t  type;         // ESPNOW_PKT_VIDEO_CHUNK
    uint8_t  flags;        // reserved
    uint16_t frameId;      // wrapping frame sequence number
    uint16_t chunkIdx;     // 0 .. totalChunks - 1
    uint16_t totalChunks;  // number of chunks in this JPEG frame
    uint16_t payloadLen;   // valid bytes following this header
    uint32_t frameSize;    // total JPEG size in bytes
};

struct EspNowCtrlPacket {
    uint16_t magic;        // ESPNOW_PROTO_MAGIC
    uint8_t  type;         // ESPNOW_PKT_CTRL_LED
    uint8_t  ledOn;        // 1 = ON, 0 = OFF
};
#pragma pack(pop)

static_assert(sizeof(EspNowVideoHeader) + ESPNOW_CHUNK_SIZE_V2 <= 1470,
              "Video packet exceeds ESP-NOW v2.0 limit (1470 bytes)");
static_assert(sizeof(EspNowVideoHeader) + ESPNOW_CHUNK_SIZE_V1 <= 250,
              "Video packet exceeds ESP-NOW v1.0 limit (250 bytes)");
