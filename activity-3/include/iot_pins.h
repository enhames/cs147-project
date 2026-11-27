#pragma once
#include <Arduino.h>

// -----------------------------------------------------------------------------
// Pin map for the team IoT kit (ESP32-WROOM-32 DevKit V1), Fall 2026.
// Matches the "Build in Stages" wiring handout.
// Avoid GPIO 6-11: they are connected to the module's flash.
// GPIO 34/35/36/39 are input-only and have no internal pull-up/down.
// -----------------------------------------------------------------------------

namespace IoTPins {
  // Stage 1: basic I/O
  constexpr uint8_t LED_1      = 2;    // red LED (also the onboard LED)
  constexpr uint8_t LED_2      = 4;    // yellow LED
  constexpr uint8_t LED_3      = 15;   // green LED
  constexpr uint8_t BUTTON_1   = 32;   // INPUT_PULLUP, button to GND
  constexpr uint8_t BUTTON_2   = 33;   // INPUT_PULLUP, button to GND
  constexpr uint8_t POT_ADC    = 34;   // potentiometer wiper (ADC1, input-only)
  constexpr uint8_t BUZZER     = 27;

  // Stage 2: I2C bus (BMP280, MPU-6050, ATECC608A)
  constexpr uint8_t I2C_SDA    = 21;
  constexpr uint8_t I2C_SCL    = 22;
  constexpr uint8_t BMP280_ADDR    = 0x76;  // SDO to GND (0x77 if SDO to 3V3)
  constexpr uint8_t MPU6050_ADDR   = 0x68;  // AD0 to GND
  constexpr uint8_t ATECC608A_ADDR = 0x60;
  constexpr uint8_t MPU6050_INT    = 35;    // optional

  // Stage 3: servo
  constexpr uint8_t SERVO_PWM  = 13;

  // Shared VSPI bus: OLED now, LoRa later
  constexpr uint8_t SPI_SCK    = 18;
  constexpr uint8_t SPI_MISO   = 19;   // the OLED does not use MISO; LoRa does
  constexpr uint8_t SPI_MOSI   = 23;

  // SPI OLED (128x64 SSD1306)
  constexpr uint8_t OLED_CS    = 5;
  constexpr uint8_t OLED_DC    = 16;
  constexpr uint8_t OLED_RST   = 17;

  // Stage 4: LoRa (RFM95W / SX1276), shares SCK/MISO/MOSI with the OLED
  constexpr uint8_t LORA_CS    = 14;
  constexpr uint8_t LORA_RST   = 26;
  constexpr uint8_t LORA_DIO0  = 25;
}
