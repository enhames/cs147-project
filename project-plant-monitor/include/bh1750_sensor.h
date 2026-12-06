#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "iot_pins.h"

/* Register-level I2C driver for the ROHM BH1750FVI ambient light sensor.
   Shares GPIO 21 (SDA) and GPIO 22 (SCL) with the BMP280 and ATECC608A. */

struct LightReading {
  uint16_t raw = 0;     // Raw 16-bit big-endian count from BH1750
  float lux = NAN;      // Illuminance in physical units (lx = raw / 1.2)
  bool valid = false;
};

inline bool bh1750AddressResponds(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;  // 0 == ACK received on I2C bus
}

inline bool bh1750SendOpcode(uint8_t address, uint8_t opcode) {
  Wire.beginTransmission(address);
  Wire.write(opcode);                  // BH1750 expects a single opcode byte per transaction
  return Wire.endTransmission() == 0;
}

inline bool bh1750Begin(uint8_t& activeAddress) {
  // Probe 0x23 (ADDR low/floating) first, then 0x5C (ADDR tied high).
  if (bh1750AddressResponds(IoTPins::BH1750_ADDR_LOW)) {
    activeAddress = IoTPins::BH1750_ADDR_LOW;
  } else if (bh1750AddressResponds(IoTPins::BH1750_ADDR_HIGH)) {
    activeAddress = IoTPins::BH1750_ADDR_HIGH;
  } else {
    activeAddress = 0;
    return false;
  }

  // Send Power On (0x01) then Continuous H-Resolution Mode (0x10, 1 lx steps, ~120 ms/sample).
  if (!bh1750SendOpcode(activeAddress, 0x01)) return false;
  return bh1750SendOpcode(activeAddress, IoTPins::BH1750_CONT_HRES_MODE);
}

inline LightReading bh1750Read(uint8_t activeAddress) {
  LightReading result;
  if (activeAddress == 0) return result;

  uint8_t got = Wire.requestFrom(activeAddress, static_cast<uint8_t>(2));  // Read 2 bytes (MSB, LSB)
  if (got != 2) return result;  // Reject incomplete I2C transfer

  uint8_t highByte = Wire.read();
  uint8_t lowByte = Wire.read();
  result.raw = (static_cast<uint16_t>(highByte) << 8) | lowByte;
  result.lux = result.raw / 1.2f;  // Datasheet conversion factor for default measurement time
  result.valid = true;
  return result;
}
