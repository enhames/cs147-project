// Activity 3: I2C and SPI
// Scan the I2C bus, name each device, and show the results on the SPI OLED.
// Complete TODOs 1-6. The extension challenge at the bottom is optional.

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include "iot_common.h"
#include "iot_display.h"

constexpr int MAX_DEVICES = 8;

int i2cDeviceCount = 0;
String foundNames[MAX_DEVICES];   // names of the devices the scan found
bool displayOk = false;

// Returns a readable name for an I2C address.
String identifyI2CDevice(uint8_t addr) {
  // TODO 3: Return the name of each known device.
  //   0x60         -> "ATECC608A Secure Element"
  //   0x68         -> "MPU6050 Motion Sensor"
  //   0x76 or 0x77 -> "BMP280 Pressure Sensor"
  // Hint: if (addr == 0x68) return "MPU6050 Motion Sensor";

  if (addr == 0x60) return "ATECC608A Secure Element";
  else if (addr == 0x68) return "MPU6050 Motion Sensor";
  else if (addr == 0x76 || addr == 0x77) return "BMP280 Pressure Sensor";
  else return "Unknown Device";
}

// Tries every 7-bit address. A device that answers (ACK) is on the bus.
int scanI2CBus() {
  int count = 0;
  Serial.println("Scanning I2C bus...");

  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {      // 0 means the device ACKed

      // TODO 2: Print the address in hexadecimal, e.g. "Found I2C device at 0x68".
      // Print a leading 0 when addr < 0x10, so 0x08 does not print as 0x8.
      Serial.print("Found I2C device at 0x");
      if (addr < 0x10) Serial.print("0");   // leading zero padding
      Serial.print(addr, HEX);

      Serial.print(" -> ");
      Serial.println(identifyI2CDevice(addr));

      if (count < MAX_DEVICES) {
        foundNames[count] = identifyI2CDevice(addr);
      }
      count++;
    }
  }

  Serial.print("Total I2C devices found: ");
  Serial.println(count);
  return count;
}

void setup() {
  iotStartSerial("Activity 3: I2C and SPI");

  // TODO 1: Initialize the I2C bus shared by the sensors and the secure element.
  iotInitI2C();

  // TODO 4: Scan the bus and store how many devices answered.
  i2cDeviceCount = scanI2CBus();

  // TODO 5: Initialize the SPI bus, then the OLED. Keep whether the OLED started.
  iotInitSPI();
  displayOk = iotInitDisplay();

  if (displayOk) {
    // TODO 6: Show the device count and up to three names on the OLED.
    iotDisplayLines("I2C devices: " + String(i2cDeviceCount),
    foundNames[0], foundNames[1], foundNames[2]);
  } else {
    Serial.println("OLED not started: finish TODO 5 and check the SPI wiring.");
  }
}

void loop() {
  if (!displayOk) return;
  static unsigned long windowStart = millis();
  static int updates = 0;               // redraws in the current second
  static int lastRate = 0;              // result from the previous second

  int pot = analogRead(IoTPins::POT_ADC);
  iotDisplayLines("Pot: " + String(pot),
    "Updates/s: " + String(lastRate), "", "");
  updates++;

  if (millis() - windowStart >= 1000) { // one second has passed
    lastRate = updates;
    Serial.print("OLED updates per second: ");
    Serial.println(updates);
    updates = 0;
    windowStart += 1000;
  }
}
