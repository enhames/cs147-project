#pragma once
#include <Arduino.h>
#include "moisture_sensor.h"
#include "plant_config.h"

/* Fixed-size in-RAM circular buffer for offline telemetry retention.
   Stores compact binary records (no heap allocation) so readings taken during a
   Wi-Fi or broker outage can be replayed in order once connectivity returns. */

struct TelemetryRecord {
  uint32_t seq = 0;
  uint32_t uptimeS = 0;
  int16_t moistureRaw = 0;
  float moisturePct = NAN;
  SoilStatus status = SoilStatus::UNCALIBRATED;
  float tempC = NAN;
  bool bmpOk = false;
  uint16_t lightRaw = 0;
  float lightLux = NAN;
  bool lightOk = false;
  int8_t rssi = 0;
  uint32_t wifiReconnects = 0;
  uint32_t mqttReconnects = 0;
};

class OfflineQueue {
public:
  bool push(const TelemetryRecord& rec) {
    bool overwritten = false;
    if (count_ == PlantConfig::OFFLINE_QUEUE_CAPACITY) {
      // Drop the oldest sample if the 2-hour buffer fills up during a long outage.
      head_ = (head_ + 1) % PlantConfig::OFFLINE_QUEUE_CAPACITY;
      count_--;
      dropped_++;
      overwritten = true;
    }
    buffer_[tail_] = rec;
    tail_ = (tail_ + 1) % PlantConfig::OFFLINE_QUEUE_CAPACITY;
    count_++;
    return !overwritten;
  }

  bool peek(TelemetryRecord& out) const {
    if (count_ == 0) return false;
    out = buffer_[head_];
    return true;
  }

  bool pop() {
    if (count_ == 0) return false;
    head_ = (head_ + 1) % PlantConfig::OFFLINE_QUEUE_CAPACITY;
    count_--;
    return true;
  }

  size_t size() const { return count_; }
  bool empty() const { return count_ == 0; }
  uint32_t droppedCount() const { return dropped_; }

private:
  TelemetryRecord buffer_[PlantConfig::OFFLINE_QUEUE_CAPACITY];
  size_t head_ = 0;
  size_t tail_ = 0;
  size_t count_ = 0;
  uint32_t dropped_ = 0;
};
