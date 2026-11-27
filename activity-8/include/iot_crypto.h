#pragma once
#include <Arduino.h>
#include <ArduinoECCX08.h>

#include "iot_pins.h"

// -----------------------------------------------------------------------------
// IoTCrypto: small helper around the ATECC608A secure element (I2C 0x60).
//
// SAFETY: this file only READS the chip and asks it to hash, sign and verify.
// It never writes the configuration, never generates a new private key and
// never locks a zone. Kits are reused every quarter and locking is PERMANENT.
// If your chip is not provisioned, post on Ed or ask a TA. Do not provision
// or lock the chip yourself.
// -----------------------------------------------------------------------------

namespace IoTCrypto {

constexpr int SIGNING_SLOT = 0;          // private key lives in hardware slot 0
constexpr size_t DIGEST_BYTES = 32;      // SHA-256
constexpr size_t SIGNATURE_BYTES = 64;   // ECDSA P-256 (r || s)
constexpr size_t PUBLIC_KEY_BYTES = 64;  // P-256 public key (x || y)

enum class InitResult {
  READY,
  NOT_DETECTED,
  NOT_PROVISIONED,
  PUBLIC_KEY_UNAVAILABLE
};

struct Context {
  String serialNumber;                        // unique 9-byte chip serial, as hex text
  byte publicKey[PUBLIC_KEY_BYTES] = {};      // public half of the slot-0 key pair
  bool ready = false;
};

inline InitResult begin(Context& context) {
  context.ready = false;
  context.serialNumber = "";

  if (!ECCX08.begin(IoTPins::ATECC608A_ADDR)) {
    return InitResult::NOT_DETECTED;
  }

  context.serialNumber = ECCX08.serialNumber();

  // Provisioned = configuration and data zones locked by course staff.
  if (!ECCX08.locked()) {
    return InitResult::NOT_PROVISIONED;
  }

  // Computes the public key from the existing slot-0 private key (read-only, nothing is written).
  if (!ECCX08.generatePublicKey(SIGNING_SLOT, context.publicKey)) {
    return InitResult::PUBLIC_KEY_UNAVAILABLE;
  }

  context.ready = true;
  return InitResult::READY;
}

inline const char* initResultText(InitResult result) {
  switch (result) {
    case InitResult::READY:                  return "READY";
    case InitResult::NOT_DETECTED:           return "ATECC608A NOT DETECTED";
    case InitResult::NOT_PROVISIONED:        return "ATECC608A NOT PROVISIONED";
    case InitResult::PUBLIC_KEY_UNAVAILABLE: return "SIGNING KEY UNAVAILABLE";
    default:                                 return "UNKNOWN CRYPTO ERROR";
  }
}

// What the student should do next (Serial). This activity is remote: no instructor in the room.
inline const char* initResultHelp(InitResult result) {
  switch (result) {
    case InitResult::NOT_DETECTED:
      return "Check the Qwiic cable to the ATECC608A breakout, then reset. "
             "The I2C scan above should list 0x60. Still missing? Post on Ed or ask a TA.";
    case InitResult::NOT_PROVISIONED:
      return "Your chip has not been set up by course staff. Post on Ed (include the serial "
             "number above) or ask a TA. Do not provision or lock the chip yourself: locking is permanent.";
    case InitResult::PUBLIC_KEY_UNAVAILABLE:
      return "The chip is locked but has no usable key in slot 0. Post on Ed with the serial "
             "number above or ask a TA. Do not try to change the chip.";
    default:
      return "";
  }
}

// SHA-256 computed inside the ATECC608A.
inline bool sha256(const String& message, byte digest[DIGEST_BYTES]) {
  return ECCX08.SHA256(reinterpret_cast<const byte*>(message.c_str()),
                       message.length(), digest) == 1;
}

// Hash the message, then sign the digest with the private key in slot 0.
// The private key never leaves the chip.
inline bool signMessage(const String& message, byte signature[SIGNATURE_BYTES]) {
  byte digest[DIGEST_BYTES] = {};
  if (!sha256(message, digest)) {
    return false;
  }
  return ECCX08.ecSign(SIGNING_SLOT, digest, signature) == 1;
}

// Hash the message, then check the signature against the public key.
// Returns true only if the message is unchanged AND was signed by the matching private key.
inline bool verifyMessage(const String& message,
                          const byte signature[SIGNATURE_BYTES],
                          const byte publicKey[PUBLIC_KEY_BYTES]) {
  byte digest[DIGEST_BYTES] = {};
  if (!sha256(message, digest)) {
    return false;
  }
  return ECCX08.ecdsaVerify(digest, signature, publicKey) == 1;
}

// Last 8 characters of the serial, short enough for the OLED.
inline String shortSerial(const Context& context) {
  if (context.serialNumber.length() <= 8) {
    return context.serialNumber;
  }
  return context.serialNumber.substring(context.serialNumber.length() - 8);
}

}  // namespace IoTCrypto
