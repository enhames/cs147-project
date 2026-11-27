#include <Arduino.h>

#include "iot_common.h"
#include "iot_display.h"
#include "iot_crypto.h"

// Activity 8 STARTER: Signed IoT Messages. Complete TODO 1-6.
//
// The ATECC608A secure element holds a private key in hardware (slot 0).
//   Button 1: build a sensor message, sign it in the chip, verify it   -> VALID
//   Button 2: tamper test - change the sensor value, keep the old signature -> INVALID
//   Button 2 again: replay test - resend the old message and signature -> signature VALID,
//             but the sequence number is not fresh -> REJECT
//
// This program never configures, provisions or locks the ATECC608A and never reads
// private-key bytes. If it says ATECC608A NOT PROVISIONED, post on Ed or ask a TA.
//
// Rule for the whole activity: no delay() in loop().

namespace {

constexpr uint32_t BUTTON_DEBOUNCE_MS = 180;

struct SignedPacket {
  uint32_t sequence = 0;
  int sensorPercent = 0;
  String message;
  byte signature[IoTCrypto::SIGNATURE_BYTES] = {};
  bool valid = false;
};

struct ButtonState {
  uint8_t previousRaw = HIGH;
  uint32_t lastAcceptedPressMs = 0;
};

enum class AttackDemo { TAMPER, REPLAY };

IoTCrypto::Context cryptoContext;
SignedPacket lastPacket;
ButtonState button1State;
ButtonState button2State;
AttackDemo nextAttack = AttackDemo::TAMPER;

bool oledReady = false;
bool cryptoReady = false;
uint32_t sequenceCounter = 0;
uint32_t lastAcceptedSequence = 0;

// Buttons use INPUT_PULLUP: LOW means pressed.
bool buttonPressed(uint8_t pin, ButtonState& state) {
  const uint8_t currentRaw = digitalRead(pin);
  const bool currentPressed = currentRaw == LOW;
  const bool previousPressed = state.previousRaw == LOW;
  const uint32_t now = millis();

  bool accepted = false;
  if (!previousPressed && currentPressed &&
      now - state.lastAcceptedPressMs >= BUTTON_DEBOUNCE_MS) {
    state.lastAcceptedPressMs = now;
    accepted = true;
  }

  state.previousRaw = currentRaw;
  return accepted;
}

// Green = authentic message accepted. Red = attack detected (or sign/verify failed).
void setStatusLeds(bool authentic, bool attackDetected) {
  digitalWrite(IoTPins::LED_3, authentic && !attackDetected ? HIGH : LOW);
  digitalWrite(IoTPins::LED_1, attackDetected ? HIGH : LOW);
}

int readSensorPercent() {
  const int raw = analogRead(IoTPins::POT_ADC);

  int percent = 0;

  // TODO 1: Map the potentiometer reading from 0-4095 to 0-100 percent.
  // Use map(...). The return line below already constrains the result.
  percent = map(raw, 0, 4095, 0, 100);  // ESP32 ADC1 uses 12-bit resolution (0 to 4095)

  return constrain(percent, 0, 100);
}

String buildMessage(uint32_t sequence, int sensorPercent) {
  String message = "";

  // TODO 2: Build the message using this exact format:
  //   DEVICE=<ATECC serial>;SEQ=<sequence>;SENSOR=<percent>
  // The serial is cryptoContext.serialNumber. sequence and sensorPercent are parameters.
  // Pack the ATECC608A's unique 72-bit hardware serial, monotonic sequence counter, and reading into one payload to sign
  message = "DEVICE=" + cryptoContext.serialNumber +
            ";SEQ=" + String(sequence) +
            ";SENSOR=" + String(sensorPercent);

  return message;
}

void printSignaturePrefix(const byte signature[IoTCrypto::SIGNATURE_BYTES]) {
  Serial.print("Signature prefix: ");
  for (size_t i = 0; i < 8; ++i) {
    if (signature[i] < 0x10) Serial.print('0');
    Serial.print(signature[i], HEX);
  }
  Serial.println("...");
}

void showReadyScreen() {
  if (!oledReady) return;
  iotDisplayLines("Signed Messages",
                  "ATECC: " + IoTCrypto::shortSerial(cryptoContext),
                  "B1: sign sensor msg",
                  "B2: attack demo");
}

void createAuthenticMessage() {
  SignedPacket packet;
  packet.sequence = ++sequenceCounter;
  packet.sensorPercent = readSensorPercent();
  packet.message = buildMessage(packet.sequence, packet.sensorPercent);

  bool signedOk = false;
  bool verified = false;

  // TODO 3: Ask the ATECC608A to hash and sign packet.message.
  // Use IoTCrypto::signMessage(...) and store the 64-byte signature in packet.signature.
  // Store the result (true/false) in signedOk.
  // Sends the payload over I2C to the ATECC608A to compute SHA-256 and an ECDSA P-256 signature using slot 0's private key (key never leaves the chip)
  signedOk = IoTCrypto::signMessage(packet.message, packet.signature);

  // TODO 4: Verify packet.message with packet.signature and cryptoContext.publicKey.
  // Use IoTCrypto::verifyMessage(...) and store the result in verified.
  // Re-hashes the payload on the ATECC608A and verifies the 64-byte (r || s) signature against the matching slot-0 public key
  verified = IoTCrypto::verifyMessage(packet.message, packet.signature, cryptoContext.publicKey);

  packet.valid = signedOk && verified;

  Serial.println();
  Serial.println("===== AUTHENTIC MESSAGE =====");
  Serial.print("Message: ");
  Serial.println(packet.message);
  Serial.print("Signing result: ");
  Serial.println(signedOk ? "SUCCESS" : "FAILED");
  Serial.print("Signature verification: ");
  Serial.println(verified ? "VALID" : "INVALID");
  if (signedOk) {
    printSignaturePrefix(packet.signature);
  }

  if (!packet.valid) {
    setStatusLeds(false, true);
    if (oledReady) {
      iotDisplayLines("SIGN/VERIFY FAILED", "Check TODO 3 and 4", "See Serial Monitor", "B1: retry");
    }
    return;
  }

  lastPacket = packet;
  lastAcceptedSequence = packet.sequence;
  nextAttack = AttackDemo::TAMPER;
  setStatusLeds(true, false);

  if (oledReady) {
    iotDisplayLines("AUTHENTIC MESSAGE",
                    "Sensor " + String(packet.sensorPercent) + "%  Seq " + String(packet.sequence),
                    "Signature: VALID",
                    "B2: tamper test");
  }
}

void runTamperTest() {
  // An attacker changes the sensor value but cannot make a new signature
  // (that needs the private key inside the chip), so the old one is reused.
  int tamperedSensor = (lastPacket.sensorPercent + 37) % 101;
  if (tamperedSensor == lastPacket.sensorPercent) {
    tamperedSensor = (tamperedSensor + 1) % 101;
  }
  const String tamperedMessage = buildMessage(lastPacket.sequence, tamperedSensor);

  bool tamperedSignatureValid = true;

  // TODO 5: Verify tamperedMessage with the ORIGINAL signature (lastPacket.signature)
  // and cryptoContext.publicKey. Do not create a new signature.
  // Store the result in tamperedSignatureValid. Expected: INVALID.
  // Re-hashing the modified sensor payload produces a different SHA-256 digest, so ECDSA verification against the original signature fails
  tamperedSignatureValid = IoTCrypto::verifyMessage(tamperedMessage, lastPacket.signature, cryptoContext.publicKey);

  const bool tamperDetected = !tamperedSignatureValid;

  Serial.println();
  Serial.println("===== TAMPER TEST =====");
  Serial.print("Original: ");
  Serial.println(lastPacket.message);
  Serial.print("Tampered: ");
  Serial.println(tamperedMessage);
  Serial.print("Original signature on tampered data: ");
  Serial.println(tamperedSignatureValid ? "VALID" : "INVALID");
  Serial.println(tamperDetected ? "RESULT: TAMPER DETECTED" : "RESULT: TAMPER NOT DETECTED");

  setStatusLeds(false, tamperDetected);

  if (oledReady) {
    iotDisplayLines(tamperDetected ? "TAMPER DETECTED" : "TAMPER MISSED",
                    String(lastPacket.sensorPercent) + "% -> " + String(tamperedSensor) + "%",
                    tamperedSignatureValid ? "Signature: VALID" : "Signature: INVALID",
                    "B2: replay test");
  }

  nextAttack = AttackDemo::REPLAY;
}

void runReplayTest() {
  // A replay resends an old message with its original, legitimate signature.
  bool signatureValid = false;
  bool fresh = true;

  // TODO 6A: Verify lastPacket.message with its original signature (lastPacket.signature)
  // and cryptoContext.publicKey. Store the result in signatureValid. Expected: VALID.
  // Because the replayed payload was never altered, the ATECC608A confirms the original ECDSA signature is still cryptographically valid
  signatureValid = IoTCrypto::verifyMessage(lastPacket.message, lastPacket.signature, cryptoContext.publicKey);

  // TODO 6B: A packet is fresh only if lastPacket.sequence is strictly greater than
  // lastAcceptedSequence. Store that comparison in fresh. Expected: not fresh.
  // Integrity is not freshness: enforce a strictly increasing sequence number so previously accepted packets are rejected as replays
  fresh = lastPacket.sequence > lastAcceptedSequence;

  const bool replayDetected = signatureValid && !fresh;

  Serial.println();
  Serial.println("===== REPLAY TEST =====");
  Serial.print("Replayed message: ");
  Serial.println(lastPacket.message);
  Serial.print("Signature: ");
  Serial.println(signatureValid ? "VALID" : "INVALID");
  Serial.print("Sequence received: ");
  Serial.println(lastPacket.sequence);
  Serial.print("Latest accepted sequence: ");
  Serial.println(lastAcceptedSequence);
  Serial.print("Freshness: ");
  Serial.println(fresh ? "FRESH" : "REJECT");
  Serial.println(replayDetected ? "RESULT: REPLAY DETECTED" : "RESULT: REPLAY NOT DETECTED");

  setStatusLeds(false, replayDetected);

  if (oledReady) {
    iotDisplayLines(replayDetected ? "REPLAY DETECTED" : "REPLAY MISSED",
                    signatureValid ? "Signature: VALID" : "Signature: INVALID",
                    fresh ? "Freshness: ACCEPT" : "Freshness: REJECT",
                    "B1: new message");
  }

  nextAttack = AttackDemo::TAMPER;
}

void handleButton2() {
  if (!lastPacket.valid) {
    Serial.println("Create a signed message with Button 1 first.");
    if (oledReady) {
      iotDisplayLines("No signed message", "Press Button 1 first");
    }
    return;
  }
  if (nextAttack == AttackDemo::TAMPER) {
    runTamperTest();
  } else {
    runReplayTest();
  }
}

void reportCryptoProblem(IoTCrypto::InitResult result) {
  Serial.println();
  Serial.println("!!!!! STOP !!!!!");
  Serial.println(IoTCrypto::initResultText(result));
  Serial.println(IoTCrypto::initResultHelp(result));

  if (!oledReady) return;
  switch (result) {
    case IoTCrypto::InitResult::NOT_PROVISIONED:
      iotDisplayLines("ATECC608A", "NOT PROVISIONED", "Post on Ed/ask a TA", "Do NOT lock chip");
      break;
    case IoTCrypto::InitResult::NOT_DETECTED:
      iotDisplayLines("ATECC608A", "NOT DETECTED", "Check Qwiic cable", "then Ed / a TA");
      break;
    default:
      iotDisplayLines("ATECC608A", "KEY UNAVAILABLE", "Post on Ed/ask a TA", "Do NOT change chip");
      break;
  }
}

}  // namespace

void setup() {
  iotStartSerial("Activity 8 - Signed IoT Messages");
  iotPrintDeviceId();

  pinMode(IoTPins::POT_ADC, INPUT);
  pinMode(IoTPins::BUTTON_1, INPUT_PULLUP);
  pinMode(IoTPins::BUTTON_2, INPUT_PULLUP);
  pinMode(IoTPins::LED_1, OUTPUT);
  pinMode(IoTPins::LED_3, OUTPUT);
  setStatusLeds(false, false);

  iotInitSPI();
  oledReady = iotInitDisplay();

  iotInitI2CForCrypto();
  Serial.println("Looking for the ATECC608A (0x60) on the I2C bus...");
  iotI2CScan();

  const IoTCrypto::InitResult cryptoResult = IoTCrypto::begin(cryptoContext);
  cryptoReady = cryptoResult == IoTCrypto::InitResult::READY;

  Serial.print("Secure element status: ");
  Serial.println(IoTCrypto::initResultText(cryptoResult));
  if (cryptoContext.serialNumber.length() > 0) {
    Serial.print("ATECC608A serial: ");
    Serial.println(cryptoContext.serialNumber);
  }

  if (!cryptoReady) {
    reportCryptoProblem(cryptoResult);
    return;
  }

  Serial.println("Signing key: hardware-protected slot 0");
  Serial.println("Private key bytes are never read by this program.");
  Serial.println("Button 1: create + sign a sensor message.");
  Serial.println("Button 2: tamper test, then replay test.");

  button1State.previousRaw = digitalRead(IoTPins::BUTTON_1);
  button2State.previousRaw = digitalRead(IoTPins::BUTTON_2);
  showReadyScreen();
}

void loop() {
  if (!cryptoReady) {
    return;  // nothing to do until staff fix the chip
  }

  if (buttonPressed(IoTPins::BUTTON_1, button1State)) {
    createAuthenticMessage();
  }

  if (buttonPressed(IoTPins::BUTTON_2, button2State)) {
    handleButton2();
  }
}