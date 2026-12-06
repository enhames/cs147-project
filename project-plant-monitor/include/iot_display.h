#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "iot_pins.h"

/* SPI SSD1306 128x64 OLED wrapper. Uses const char* overloads to avoid heap
   allocation and String fragmentation during the 72-hour unattended test. */

constexpr int IOT_SCREEN_WIDTH = 128;
constexpr int IOT_SCREEN_HEIGHT = 64;

inline Adafruit_SSD1306& iotDisplay() {
  static Adafruit_SSD1306 display(
      IOT_SCREEN_WIDTH,
      IOT_SCREEN_HEIGHT,
      &SPI,
      IoTPins::OLED_DC,
      IoTPins::OLED_RST,
      IoTPins::OLED_CS);
  return display;
}

inline bool iotInitDisplay() {
  auto& display = iotDisplay();
  if (!display.begin(SSD1306_SWITCHCAPVCC)) {  // Enable internal DC-DC charge pump for OLED pixels
    Serial.println("OLED init failed; check the 7 SPI OLED wires.");
    return false;
  }
  display.clearDisplay();
  display.setTextSize(1);       // 6x8 px font -> 21 characters per line, 8 lines max
  display.setTextWrap(false);   // Truncate long text cleanly instead of wrapping over the next line
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Plant Monitor T24");
  display.display();            // Push RAM frame buffer to OLED over SPI
  return true;
}

inline void iotDisplayLines(const char* line1,
                            const char* line2 = "",
                            const char* line3 = "",
                            const char* line4 = "",
                            const char* line5 = "") {
  auto& display = iotDisplay();
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println(line1);
  if (line2 && line2[0]) { display.setCursor(0, 12); display.println(line2); }
  if (line3 && line3[0]) { display.setCursor(0, 24); display.println(line3); }
  if (line4 && line4[0]) { display.setCursor(0, 36); display.println(line4); }
  if (line5 && line5[0]) { display.setCursor(0, 50); display.println(line5); }
  display.display();
}
