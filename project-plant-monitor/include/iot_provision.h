#pragma once
#include <Arduino.h>

/* Blocking Serial helpers for one-time NVS credential provisioning (from Lab 5/6).
   Only call these during setup() or when the user explicitly triggers PROVISION. */

inline String iotReadLine(uint32_t timeoutMs = 0, size_t maxLen = 96) {
  String line;
  const uint32_t start = millis();
  while (timeoutMs == 0 || millis() - start < timeoutMs) {
    while (Serial.available()) {
      char c = static_cast<char>(Serial.read());
      if (c == '\r') continue;
      if (c == '\n') {
        line.trim();
        return line;
      }
      if (line.length() < maxLen) line += c;
    }
    delay(5);  // Yields to FreeRTOS idle task while waiting for human input
  }
  return String();
}

inline String iotAsk(const char* prompt) {
  Serial.print(prompt);
  Serial.print(" ");
  String value = iotReadLine(0);
  Serial.println();
  return value;
}

// Mask secrets before printing so passwords never appear in logs or screenshots.
inline void iotPrintMasked(const char* secret) {
  size_t len = strlen(secret);
  if (len == 0) {
    Serial.println("(empty)");
  } else {
    Serial.printf("******** (%u chars)\n", static_cast<unsigned>(len));
  }
}

/* Strip URI scheme, port, and path if pasted from the EMQX console:
   "mqtts://abc.emqxsl.com:8883" -> "abc.emqxsl.com" */
inline String iotCleanHost(String h) {
  h.trim();
  if (h.startsWith("mqtts://")) h = h.substring(8);
  if (h.startsWith("ssl://")) h = h.substring(6);
  int colon = h.indexOf(':');
  if (colon >= 0) h = h.substring(0, colon);
  int slash = h.indexOf('/');
  if (slash >= 0) h = h.substring(0, slash);
  return h;
}
