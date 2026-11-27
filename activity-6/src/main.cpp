#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>

#include "iot_common.h"
#include "iot_display.h"

// Activity 6 STARTER: LoRa Emergency Beacon. Complete TODO 1-4.
//
// Your kit sends one short packet over LoRa each time you press Button 1.
// No Wi-Fi, no router, no Internet: radio to radio. The instructor's receiver
// shows every packet with its RSSI (signal strength) and SNR (signal quality).
//
// Rule for the whole activity: no delay() in loop().

// United States LoRa band: 915 MHz. Do NOT change this value.
// Every transmitter and the instructor receiver must use the same frequency.
constexpr long LORA_FREQUENCY_HZ = 915E6;

// CHANGE ME: your two-digit team number from Canvas, e.g. "07".
const String TEAM_ID = "24";

constexpr uint32_t BUTTON_DEBOUNCE_MS = 180;

bool oledReady = false;
bool loraReady = false;
bool previousButtonState = HIGH;
uint32_t lastAcceptedPressMs = 0;
uint32_t sequenceNumber = 0;

bool initializeLoRa() {
  // The radio pins come from the kit pin map (include/iot_pins.h).
  LoRa.setPins(IoTPins::LORA_CS, IoTPins::LORA_RST, IoTPins::LORA_DIO0);

  bool initialized = false;

  // TODO 1: Initialize the LoRa radio.
  // Call LoRa.begin(LORA_FREQUENCY_HZ) and store the result in initialized.
  initialized = LoRa.begin(LORA_FREQUENCY_HZ);

  if (initialized) {
    // CRC lets the receiver drop corrupted packets.
    LoRa.enableCrc();
  }

  return initialized;
}

int readSensorPercent() {
  const int rawReading = analogRead(IoTPins::POT_ADC);

  int sensorPercent = 0;

  // TODO 2: Convert rawReading (0-4095) to a percentage (0-100).
  // Use map(...) for the conversion and constrain(...) to stay inside 0-100.
  sensorPercent = map(rawReading, 0, 4095, 0, 100);
  sensorPercent = constrain(sensorPercent, 0, 100);

  return sensorPercent;
}

String buildBeaconPacket(int sensorPercent) {
  String packet = "";

  // TODO 3: Build the packet with these exact field names and separators:
  //   TEAM=<team>;SEQ=<sequence>;SENSOR=<percent>
  //   Example: TEAM=07;SEQ=3;SENSOR=62
  // Use TEAM_ID, sequenceNumber and sensorPercent.
  packet = "TEAM=" + TEAM_ID +
           ";SEQ=" + String(sequenceNumber) +
           ";SENSOR=" + String(sensorPercent);

  return packet;
}

bool transmitPacket(const String& packet) {
  bool sent = false;

  // TODO 4: Send the packet over LoRa.
  // LoRa.beginPacket(), then LoRa.print(packet), then LoRa.endPacket().
  // endPacket() returns 1 on success: store (result == 1) in sent.
  LoRa.beginPacket();
  LoRa.print(packet);
  sent = (LoRa.endPacket() == 1);

  return sent;
}

bool button1Pressed() {
  const bool currentState = digitalRead(IoTPins::BUTTON_1);
  const uint32_t now = millis();
  bool pressed = false;

  if (previousButtonState == HIGH && currentState == LOW &&
      now - lastAcceptedPressMs >= BUTTON_DEBOUNCE_MS) {
    lastAcceptedPressMs = now;
    pressed = true;
  }

  previousButtonState = currentState;
  return pressed;
}

void showReadyScreen() {
  if (oledReady) {
    iotDisplayLines("LoRa Beacon", "Team: " + TEAM_ID, "Turn the knob", "Button 1: transmit");
  }
}

void sendBeacon() {
  if (!loraReady) {
    Serial.println("Cannot transmit: LoRa is not initialized.");
    if (oledReady) {
      iotDisplayLines("LoRa unavailable", "Check antenna", "and wiring", "then reset");
    }
    return;
  }

  const int sensorPercent = readSensorPercent();
  sequenceNumber++;

  const String packet = buildBeaconPacket(sensorPercent);
  const bool sent = transmitPacket(packet);

  Serial.println();
  Serial.println("----- LoRa Beacon -----");
  Serial.print("Packet: ");
  Serial.println(packet);
  Serial.print("Payload size: ");
  Serial.print(packet.length());
  Serial.println(" bytes");
  Serial.print("Transmission: ");
  Serial.println(sent ? "SUCCESS" : "FAILED");

  if (oledReady) {
    if (sent) {
      iotDisplayLines("Beacon sent",
                      "Team " + TEAM_ID + "  Seq " + String(sequenceNumber),
                      "Sensor: " + String(sensorPercent) + "%",
                      String(packet.length()) + " bytes");
    } else {
      iotDisplayLines("Send failed", "Team: " + TEAM_ID, "Check Serial", "Press to retry");
    }
  }
}

void setup() {
  iotStartSerial("Activity 6 - LoRa Emergency Beacon");
  iotPrintDeviceId();

  pinMode(IoTPins::BUTTON_1, INPUT_PULLUP);
  pinMode(IoTPins::POT_ADC, INPUT);

  // The OLED and the LoRa radio share the SPI bus. Keep both deselected
  // (chip select HIGH) while the bus starts.
  pinMode(IoTPins::OLED_CS, OUTPUT);
  pinMode(IoTPins::LORA_CS, OUTPUT);
  digitalWrite(IoTPins::OLED_CS, HIGH);
  digitalWrite(IoTPins::LORA_CS, HIGH);

  iotInitSPI();
  oledReady = iotInitDisplay();
  loraReady = initializeLoRa();

  Serial.print("Team ID: ");
  Serial.println(TEAM_ID);
  if (TEAM_ID == "00") {
    Serial.println("WARNING: TEAM_ID is still 00. Set your team number in src/main.cpp.");
  }
  Serial.print("LoRa frequency: ");
  Serial.print(LORA_FREQUENCY_HZ / 1000000);
  Serial.println(" MHz");
  Serial.println(loraReady ? "LoRa ready." : "LoRa initialization failed.");
  Serial.println("Turn the potentiometer and press Button 1 to transmit.");

  if (loraReady) {
    showReadyScreen();
  } else if (oledReady) {
    iotDisplayLines("LoRa init failed", "Check antenna", "Check TODO 1", "See Serial");
  }
}

void loop() {
  if (button1Pressed()) {
    sendBeacon();
  }
}