#pragma once
#include <Arduino.h>

// Central configuration constants for Team 24's Connected Plant Moisture Monitor.

namespace PlantConfig {
  constexpr char TEAM_ID[] = "T24";
  constexpr char DEVICE_ID[] = "plant-monitor-01";

  // NVS namespaces (kept in ESP32 flash, separate from source code)
  constexpr char NVS_NET_NS[] = "plant-net";  // Wi-Fi and MQTT credentials
  constexpr char NVS_CFG_NS[] = "plant-cfg";  // Calibration endpoints and boot counter

  // MQTT connection settings (TLS port 8883; port 8084 is WebSocket for browsers)
  constexpr uint16_t MQTT_PORT = 8883;
  constexpr uint16_t MQTT_KEEPALIVE_S = 15;   // Broker detects offline device within ~1.5x keepalive
  constexpr uint16_t MQTT_BUFFER_SIZE = 768;  // Room for telemetry JSON + topic + MQTT header
  constexpr uint16_t MQTT_SOCKET_TIMEOUT_S = 5;

  // Non-blocking loop intervals (milliseconds)
  constexpr uint32_t SOIL_SAMPLE_MS = 5000;       // Soil ADC median read every 5 s
  constexpr uint32_t LIGHT_SAMPLE_MS = 5000;      // BH1750 lux read every 5 s
  constexpr uint32_t DISPLAY_UPDATE_MS = 1000;    // OLED refresh every 1 s
  constexpr uint32_t TELEMETRY_PERIOD_MS = 60000; // 1 msg/min = 4,320 msgs over 72 hours
  constexpr uint32_t QUEUE_FLUSH_MS = 300;        // Pace buffered replay so we don't flood EMQX
  constexpr uint32_t WIFI_RETRY_MS = 20000;       // Re-attempt Wi-Fi every 20 s when down
  constexpr uint32_t MQTT_BACKOFF_START_MS = 1000;
  constexpr uint32_t MQTT_BACKOFF_MAX_MS = 30000;

  // Hardware watchdog and button timing
  constexpr uint32_t WATCHDOG_TIMEOUT_S = 30;     // Auto-reboot if loop() ever stalls > 30 s
  constexpr uint32_t BUTTON_DEBOUNCE_MS = 250;    // Ignore mechanical switch bounce
  constexpr uint32_t ADMIN_UNLOCK_MS = 60000;     // Button 2 unlocks admin Serial cmds for 60 s

  // Soil moisture filtering and calibration defaults (from Team 24 Progress Report)
  // Override these in NVS using SETDRY and SETWET after pot calibration.
  constexpr uint8_t ADC_SAMPLES = 15;             // Odd count for clean median selection
  constexpr int DEFAULT_RAW_DRY = 3450;           // Dry reference (air/dry soil)
  constexpr int DEFAULT_RAW_WET = 1700;           // Wet reference (water/watered soil)
  constexpr int MIN_CALIBRATION_SPAN = 100;       // Reject endpoints too close together

  // Moisture classification thresholds (%)
  constexpr float DRY_THRESHOLD_PCT = 30.0f;
  constexpr float GETTING_DRY_THRESHOLD_PCT = 40.0f;
  constexpr float WET_THRESHOLD_PCT = 80.0f;
  constexpr uint8_t DRY_CONFIRMATION_SAMPLES = 5; // 5 consecutive dry samples (25 s) avoids alert spam

  // Local buzzer alert settings
  constexpr uint16_t BUZZER_FREQUENCY_HZ = 2400;
  constexpr uint16_t BUZZER_DURATION_MS = 180;

  // Offline ring buffer capacity (120 records = 2 hours at 1 msg/min, ~4.5 KB RAM)
  constexpr size_t OFFLINE_QUEUE_CAPACITY = 120;
}
