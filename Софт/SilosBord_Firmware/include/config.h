#pragma once

#include <Arduino.h>

// ============================================================================
// Pin Configuration (Strapping pins strictly excluded for motor drivers)
// ============================================================================
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    // ESP32-S3 DevKitC-1
    // Strapping pins avoided: GPIO0, GPIO3, GPIO45, GPIO46
    // Flash/PSRAM pins avoided: GPIO26..GPIO37
    // USB/UART0 pins avoided: GPIO19, GPIO20, GPIO43, GPIO44

    // Left Screw Stepper Driver (A4988 / DRV8825)
    constexpr uint8_t PIN_LEFT_STEP  = 4;
    constexpr uint8_t PIN_LEFT_DIR   = 5;
    constexpr uint8_t PIN_LEFT_EN    = 6;

    // Right Screw Stepper Driver (A4988 / DRV8825)
    constexpr uint8_t PIN_RIGHT_STEP = 7;
    constexpr uint8_t PIN_RIGHT_DIR  = 15;
    constexpr uint8_t PIN_RIGHT_EN   = 16;

    // MPU-6050 I2C Bus
    constexpr uint8_t PIN_I2C_SDA    = 8;
    constexpr uint8_t PIN_I2C_SCL    = 9;

    // ESP32-CAM UART2 (115200 baud)
    constexpr uint8_t PIN_CAM_RX     = 18;
    constexpr uint8_t PIN_CAM_TX     = 17;
#else
    // Standard ESP32 DevKit (ESP32-D0WD-V3)
    // Strapping pins avoided: GPIO0, GPIO2, GPIO5, GPIO12, GPIO15
    // Flash SPI pins avoided: GPIO6..GPIO11
    // Input-only pins avoided: GPIO34, GPIO35, GPIO36, GPIO39

    // Left Screw Stepper Driver (A4988 / DRV8825)
    constexpr uint8_t PIN_LEFT_STEP  = 25;
    constexpr uint8_t PIN_LEFT_DIR   = 26;
    constexpr uint8_t PIN_LEFT_EN    = 27;

    // Right Screw Stepper Driver (A4988 / DRV8825)
    constexpr uint8_t PIN_RIGHT_STEP = 32;
    constexpr uint8_t PIN_RIGHT_DIR  = 33;
    constexpr uint8_t PIN_RIGHT_EN   = 23;

    // MPU-6050 I2C Bus (Hardware default I2C)
    constexpr uint8_t PIN_I2C_SDA    = 21;
    constexpr uint8_t PIN_I2C_SCL    = 22;

    // ESP32-CAM UART2 (Hardware UART2 defaults)
    constexpr uint8_t PIN_CAM_RX     = 16;
    constexpr uint8_t PIN_CAM_TX     = 17;
#endif

// ============================================================================
// Stepper Motor & Tank Drive Configuration
// ============================================================================
constexpr float   STEPPER_MAX_SPEED        = 2400.0f;  // steps/sec at 100% throttle
constexpr float   STEPPER_ACCEL            = 4000.0f;  // steps/sec^2 for smooth start/stop
constexpr bool    LEFT_MOTOR_INVERT_DIR    = false;
constexpr bool    RIGHT_MOTOR_INVERT_DIR   = true;     // Mirrored physical mounting
constexpr float   JOYSTICK_DEADZONE        = 0.08f;

// ============================================================================
// Wi-Fi Access Point Configuration
// ============================================================================
constexpr char    WIFI_AP_SSID[]           = "Shnekohod_AP";
constexpr char    WIFI_AP_PASS[]           = "12345678";
constexpr uint8_t WIFI_AP_CHANNEL          = 6;
constexpr uint8_t WIFI_AP_MAX_CONN         = 4;

constexpr uint8_t AP_IP_OCTETS[4]          = {192, 168, 4, 1};
constexpr uint8_t AP_GW_OCTETS[4]          = {192, 168, 4, 1};
constexpr uint8_t AP_SUBNET_OCTETS[4]      = {255, 255, 255, 0};

// ============================================================================
// ESP32-CAM UART2 & Stream Configuration
// ============================================================================
constexpr uint32_t CAM_UART_BAUD           = 115200;
constexpr char     CAM_DEFAULT_IP[]        = "192.168.4.2";

// ============================================================================
// IMU (MPU-6050) & Safety (Failsafe + Anti-Stuck) Configuration
// ============================================================================
constexpr uint8_t  MPU6050_I2C_ADDR        = 0x68;
constexpr uint32_t I2C_CLOCK_HZ            = 400000;
constexpr uint32_t IMU_SAMPLE_INTERVAL_MS  = 20;       // 50 Hz IMU polling
constexpr uint32_t TELEMETRY_INTERVAL_MS   = 100;      // 10 Hz WebSocket telemetry

constexpr uint32_t FAILSAFE_TIMEOUT_MS     = 500;      // Smooth stop if no joystick > 500 ms

constexpr float    ANTISTUCK_MAX_ROLL_DEG  = 35.0f;    // Trigger if |roll| > 35 deg
constexpr float    ANTISTUCK_ACCEL_DELTA   = 0.35f;    // m/s^2 dynamic accel threshold vs 1g
constexpr float    ANTISTUCK_GYRO_DELTA    = 0.08f;    // rad/s rotation threshold
constexpr uint32_t ANTISTUCK_STALL_MS      = 2000;     // No motion > 2 sec while driving
constexpr uint32_t ANTISTUCK_STOP_MS       = 300;      // Brief halt before reversing
constexpr uint32_t ANTISTUCK_REVERSE_MS    = 2000;     // Auto reverse duration: 2 sec
constexpr uint32_t ANTISTUCK_TURN_MS       = 1000;     // Counter-phase turn duration: 1 sec
constexpr uint32_t ANTISTUCK_COOLDOWN_MS   = 1500;     // Cooldown after recovery maneuver
constexpr float    ANTISTUCK_SPEED_RATIO   = 0.65f;    // 65% speed during recovery

// ============================================================================
// FreeRTOS Task Configuration
// ============================================================================
constexpr BaseType_t CORE_NETWORK_IMU      = 0;
constexpr BaseType_t CORE_STEPPER          = 1;
constexpr uint32_t   NETWORK_TASK_STACK    = 8192;
constexpr uint32_t   STEPPER_TASK_STACK    = 4096;
