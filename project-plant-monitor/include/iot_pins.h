#pragma once
#include <Arduino.h>

/* Fall 2026 CS147 kit pin map (ESP32 DevKit V1) plus Team 24 soil and light sensors.
   Avoid GPIO 6-11 (connected to internal SPI flash) and GPIO 12 (boot strapping pin).
   GPIO 34, 35, 36 (VP), and 39 (VN) are input-only with no internal pull-up resistors. */

namespace IoTPins {
  // Status LEDs (wired through 220-ohm resistors to GND)
  constexpr uint8_t LED_1 = 2;             // Red: DRY alert
  constexpr uint8_t LED_2 = 4;             // Yellow: GETTING_DRY or UNCALIBRATED
  constexpr uint8_t LED_3 = 15;            // Green: NORMAL or WET

  // Passive piezo buzzer (driven with tone()/noTone())
  constexpr uint8_t BUZZER = 27;

  // Push buttons (wired to GND, configured with INPUT_PULLUP -> active LOW)
  constexpr uint8_t BUTTON_1 = 32;         // Acknowledge / silence dry buzzer alert
  constexpr uint8_t BUTTON_2 = 33;         // Unlock privileged Serial commands for 60 s

  // Analog inputs (ADC1 channels remain usable while Wi-Fi is active; ADC2 does not)
  constexpr uint8_t POT_ADC = 34;          // Kit potentiometer (unused here)
  constexpr uint8_t SOIL_MOISTURE_ADC = 36; // VP (ADC1_CH0), capacitive soil sensor AOUT

  // Shared I2C bus (100 kHz standard mode; ATECC608A wake pulse relies on 100 kHz)
  constexpr uint8_t I2C_SDA = 21;
  constexpr uint8_t I2C_SCL = 22;
  constexpr uint8_t BMP280_ADDR = 0x76;
  constexpr uint8_t MPU6050_ADDR = 0x68;
  constexpr uint8_t ATECC608A_ADDR = 0x60;
  constexpr uint8_t BH1750_ADDR_LOW = 0x23;   // BH1750 ADDR pin floating or tied to GND
  constexpr uint8_t BH1750_ADDR_HIGH = 0x5C;  // BH1750 ADDR pin tied to 3V3
  constexpr uint8_t BH1750_CONT_HRES_MODE = 0x10; // Continuous 1 lx resolution mode

  // Shared VSPI bus (SPI OLED uses MOSI/SCK and its own CS/DC/RST)
  constexpr uint8_t SPI_SCK = 18;
  constexpr uint8_t SPI_MISO = 19;
  constexpr uint8_t SPI_MOSI = 23;
  constexpr uint8_t OLED_CS = 5;
  constexpr uint8_t OLED_DC = 16;
  constexpr uint8_t OLED_RST = 17;
}
