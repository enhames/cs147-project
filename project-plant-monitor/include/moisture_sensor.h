#pragma once
#include <Arduino.h>
#include "iot_pins.h"
#include "plant_config.h"

/* Capacitive Soil Moisture Sensor v1.2 driver with 15-sample median filtering.
   Connected to GPIO 36 (VP / ADC1_CH0) so analog reads remain valid while Wi-Fi is active. */

enum class SoilStatus : uint8_t {
  UNCALIBRATED = 0,
  DRY = 1,
  GETTING_DRY = 2,
  NORMAL = 3,
  WET = 4
};

struct MoistureReading {
  int raw = 0;           // 12-bit ESP32 ADC median value (0..4095)
  float percent = NAN;   // Calibrated soil moisture percentage (0..100%)
  bool calibrated = false;
};

inline const char* soilStatusName(SoilStatus status) {
  switch (status) {
    case SoilStatus::DRY:         return "DRY";
    case SoilStatus::GETTING_DRY: return "GETTING_DRY";
    case SoilStatus::NORMAL:      return "NORMAL";
    case SoilStatus::WET:         return "WET";
    default:                      return "UNCALIBRATED";
  }
}

inline void sortSamples(int* values, uint8_t count) {
  for (uint8_t i = 1; i < count; i++) {
    int key = values[i];
    int j = i - 1;
    while (j >= 0 && values[j] > key) {
      values[j + 1] = values[j];
      j--;
    }
    values[j + 1] = key;
  }
}

inline int readSoilMedian() {
  int samples[PlantConfig::ADC_SAMPLES];
  for (uint8_t i = 0; i < PlantConfig::ADC_SAMPLES; i++) {
    samples[i] = analogRead(IoTPins::SOIL_MOISTURE_ADC);  // 12-bit read on ADC1_CH0
    delayMicroseconds(200);  // Brief settling gap between successive ADC conversions
  }
  sortSamples(samples, PlantConfig::ADC_SAMPLES);  // Median filter rejects single-sample ADC spikes
  return samples[PlantConfig::ADC_SAMPLES / 2];
}

inline MoistureReading readMoisture(int rawDry, int rawWet) {
  MoistureReading result;
  result.raw = readSoilMedian();
  result.calibrated = abs(rawWet - rawDry) >= PlantConfig::MIN_CALIBRATION_SPAN;
  if (!result.calibrated) return result;

  // Works regardless of whether dry > wet (typical capacitive sensor) or wet > dry.
  float pct = 100.0f * (result.raw - rawDry) / static_cast<float>(rawWet - rawDry);
  result.percent = constrain(pct, 0.0f, 100.0f);
  return result;
}

inline SoilStatus classifyMoisture(float percent) {
  if (isnan(percent)) return SoilStatus::UNCALIBRATED;
  if (percent < PlantConfig::DRY_THRESHOLD_PCT) return SoilStatus::DRY;
  if (percent < PlantConfig::GETTING_DRY_THRESHOLD_PCT) return SoilStatus::GETTING_DRY;
  if (percent >= PlantConfig::WET_THRESHOLD_PCT) return SoilStatus::WET;
  return SoilStatus::NORMAL;
}
