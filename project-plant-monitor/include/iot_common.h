#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include "iot_pins.h"

// Common hardware initialization and timing helpers matching the CS147 kit library.

inline void iotStartSerial(const char* appName) {
  Serial.begin(115200);  // UART0 over the board's USB-to-serial bridge
  delay(600);
  Serial.println();
  Serial.print("=== ");
  Serial.print(appName);
  Serial.println(" ===");
}

inline void iotInitI2C() {
  // Default 100 kHz I2C clock on GPIO 21/22; required for ATECC608A wake pulse
  Wire.begin(IoTPins::I2C_SDA, IoTPins::I2C_SCL);
  Wire.setTimeOut(50);  // Prevent a loose I2C wire from hanging Wire calls indefinitely
}

inline void iotInitSPI() {
  // Initialize VSPI native pins used by the SSD1306 SPI OLED
  SPI.begin(IoTPins::SPI_SCK, IoTPins::SPI_MISO, IoTPins::SPI_MOSI);
}

// Non-blocking periodic timer safe against 32-bit millis() wrap-around (~49.7 days).
inline bool iotEvery(uint32_t intervalMs, uint32_t& lastMs) {
  const uint32_t now = millis();
  if (now - lastMs >= intervalMs) {
    lastMs = now;
    return true;
  }
  return false;
}

// Convert raw bytes to lowercase hex. out must hold at least (2 * len + 1) chars.
inline void iotToHex(const uint8_t* data, size_t len, char* out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    out[2 * i] = digits[data[i] >> 4];
    out[2 * i + 1] = digits[data[i] & 0x0F];
  }
  out[2 * len] = '\0';
}

// Scan 7-bit I2C addresses (0x08..0x77 usable range) and print any devices that ACK.
inline void iotI2CScan() {
  Serial.print("I2C scan:");
  int found = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);  // Send START + 7-bit address + write bit
    if (Wire.endTransmission() == 0) {  // Status 0 means a peripheral pulled SDA low (ACK)
      Serial.printf(" 0x%02X", addr);
      found++;
    }
  }
  Serial.printf(" (%d found)\n", found);
}
