#include <Arduino.h>
#include <algorithm>
#include <cctype>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <Adafruit_BMP280.h>
#include <SparkFun_ATECCX08a_Arduino_Library.h>
#include <mbedtls/md.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

#include "iot_pins.h"
#include "plant_config.h"
#include "iot_ca_certs.h"
#include "iot_common.h"
#include "iot_display.h"
#include "iot_provision.h"
#include "moisture_sensor.h"
#include "bh1750_sensor.h"
#include "offline_queue.h"

/* Team 24 Connected Plant Moisture Monitor (CS 147 Fall 2026)

   Sensors:
     - Capacitive Soil Moisture Sensor v1.2 on GPIO 36 (VP, ADC1_CH0), 15-sample median
     - BMP280 temperature on I2C (0x76)
     - BH1750FVI ambient light on I2C (0x23 or 0x5C, auto-detected)

   Local Actuators & Inputs:
     - SPI SSD1306 OLED, 3 status LEDs (Red/Yellow/Green), passive buzzer
     - Button 1 (GPIO 32): silence dry-soil buzzer alert
     - Button 2 (GPIO 33): unlock privileged Serial commands for 60 seconds

   Security (Lab 6 hardened):
     - Verified TLS via net.setCACert(EMQX_ROOT_CA_PEM) on port 8883 (no setInsecure)
     - Credentials stored in ESP32 NVS flash, never in source code
     - ATECC608A slot-0 ES256 hardware signatures on telemetry (read-only; never locks chip)
     - Physical button gate on SETDRY, SETWET, CA GOOD/WRONG, PROVISION, and FORGET

   Topics:
     iot/T24/plant/telemetry      JSON telemetry (exact bytes signed by ATECC608A)
     iot/T24/plant/telemetry/sig  {"boot_count":..,"seq":..,"alg":"ES256","sig":"<128 hex>"}
     iot/T24/plant/pubkey         <128 hex = X||Y> (retained)
     iot/T24/plant/status         {"state":"online"|"offline",...} (retained, Last Will)
     iot/T24/plant/alert          JSON status-transition alerts */

// Fixed-size credential storage avoids dangling c_str() pointers inside PubSubClient.
struct Credentials {
  char wifiSsid[64] = "";
  char wifiPass[64] = "";
  char mqttHost[128] = "";
  char mqttUser[64] = "";
  char mqttPass[64] = "";
};

// Core networking, storage, and sensor objects
Preferences prefs;          // ESP32 NVS: small key-value store in flash that survives reboots
Credentials creds;
WiFiClientSecure net;       // TCP socket wrapped in TLS (mbedTLS) so MQTT traffic is encrypted
PubSubClient mqtt(net);     // MQTT client; sends its packets through the TLS socket above
Adafruit_BMP280 bmp(&Wire); // BMP280 temperature sensor on the shared I2C bus
ATECCX08A atecc;            // ATECC608A secure element (holds the private signing key)
OfflineQueue offlineQueue;  // RAM ring buffer for readings taken while offline

// MQTT topics and client identity (built once at boot)
constexpr char TOPIC_TELEMETRY[] = "iot/T24/plant/telemetry";
constexpr char TOPIC_SIG[]       = "iot/T24/plant/telemetry/sig";
constexpr char TOPIC_PUBKEY[]    = "iot/T24/plant/pubkey";
constexpr char TOPIC_STATUS[]    = "iot/T24/plant/status";
constexpr char TOPIC_ALERT[]     = "iot/T24/plant/alert";
char clientId[40] = "";

// Hardware status flags
bool bmpOk = false;
bool bh1750Ok = false;
uint8_t bh1750Address = 0;
uint8_t bh1750FailCount = 0;
bool eccSigning = false;        // True only when ATECC608A is staff-provisioned and readable
uint8_t devicePubKey[64] = {0}; // P-256 uncompressed X||Y public key from slot 0
bool useWrongCa = false;        // Toggle for live TLS certificate rejection demo
bool verboseLog = false;        // Optional 5-second sensor trace (off by default to keep Serial clean)

// Current sensor readings and state machine
MoistureReading moisture;
LightReading light;
SoilStatus soilStatus = SoilStatus::UNCALIBRATED;
int rawDry = PlantConfig::DEFAULT_RAW_DRY;
int rawWet = PlantConfig::DEFAULT_RAW_WET;
uint8_t consecutiveDry = 0;
bool alertSilenced = false;

// Reliability counters and diagnostics
const char* resetReasonText = "UNKNOWN_RESET";
uint32_t bootCount = 0;
uint32_t sequenceNumber = 0;
uint32_t wifiReconnects = 0;
uint32_t mqttReconnects = 0;
uint32_t publishOk = 0;
uint32_t publishFail = 0;
uint32_t bufferedSent = 0;
uint32_t sigOk = 0;
uint32_t sigFail = 0;

// Non-blocking scheduling timestamps
uint32_t lastSoilMs = 0;
uint32_t lastLightMs = 0;
uint32_t lastDisplayMs = 0;
uint32_t lastTelemetryMs = 0;
uint32_t lastQueueFlushMs = 0;
uint32_t lastWifiTryMs = 0;
uint32_t lastMqttTryMs = 0;
uint32_t mqttBackoffMs = PlantConfig::MQTT_BACKOFF_START_MS;
bool wifiStarted = false;
bool wifiWasUp = false;

// Interrupt-driven button flags (volatile so loop() always reads fresh RAM values)
volatile bool btn1Pressed = false;
volatile bool btn2Pressed = false;
uint32_t lastBtn1Ms = 0;
uint32_t lastBtn2Ms = 0;
uint32_t adminUnlockedUntilMs = 0;
bool adminWasUnlocked = false;

// Keep ISRs minimal and placed in IRAM so they can fire even during flash writes.
void IRAM_ATTR onButton1Press() {
  btn1Pressed = true;
}

void IRAM_ATTR onButton2Press() {
  btn2Pressed = true;
}

// Helpers: Reset Reason, Admin Gate, and NVS Persistence

const char* resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON:   return "POWERON_RESET";
    case ESP_RST_EXT:       return "EXTERNAL_RESET";
    case ESP_RST_SW:        return "SOFTWARE_RESET";
    case ESP_RST_PANIC:     return "PANIC_RESET";
    case ESP_RST_INT_WDT:   return "INT_WATCHDOG";
    case ESP_RST_TASK_WDT:  return "TASK_WATCHDOG";
    case ESP_RST_WDT:       return "OTHER_WATCHDOG";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP_RESET";
    case ESP_RST_BROWNOUT:  return "BROWNOUT_RESET";
    default:                return "UNKNOWN_RESET";
  }
}

bool isAdminUnlocked() {
  return adminUnlockedUntilMs != 0 &&
         static_cast<int32_t>(adminUnlockedUntilMs - millis()) > 0;
}

uint32_t adminSecondsLeft() {
  if (!isAdminUnlocked()) return 0;
  return (adminUnlockedUntilMs - millis() + 999) / 1000;
}

bool loadCredentials() {
  creds = Credentials();
  prefs.begin(PlantConfig::NVS_NET_NS, true);  // true = read-only NVS access
  prefs.getString("wifi_ssid", creds.wifiSsid, sizeof creds.wifiSsid);
  prefs.getString("wifi_pass", creds.wifiPass, sizeof creds.wifiPass);
  prefs.getString("mqtt_host", creds.mqttHost, sizeof creds.mqttHost);
  prefs.getString("mqtt_user", creds.mqttUser, sizeof creds.mqttUser);
  prefs.getString("mqtt_pass", creds.mqttPass, sizeof creds.mqttPass);
  prefs.end();
  return creds.wifiSsid[0] != '\0' && creds.mqttHost[0] != '\0' && creds.mqttUser[0] != '\0';
}

void saveCredentials() {
  prefs.begin(PlantConfig::NVS_NET_NS, false);  // false = read-write NVS access
  prefs.putString("wifi_ssid", creds.wifiSsid);
  prefs.putString("wifi_pass", creds.wifiPass);
  prefs.putString("mqtt_host", creds.mqttHost);
  prefs.putString("mqtt_user", creds.mqttUser);
  prefs.putString("mqtt_pass", creds.mqttPass);
  prefs.end();
}

void forgetCredentials() {
  prefs.begin(PlantConfig::NVS_NET_NS, false);
  prefs.clear();
  prefs.end();
  creds = Credentials();
  Serial.println("Credentials erased from NVS.");
}

void printCredentialsSummary() {
  Serial.printf("  Wi-Fi SSID    : %s\n", creds.wifiSsid);
  Serial.print("  Wi-Fi password: "); iotPrintMasked(creds.wifiPass);
  Serial.printf("  MQTT host     : %s\n", creds.mqttHost);
  Serial.printf("  MQTT username : %s\n", creds.mqttUser);
  Serial.print("  MQTT password : "); iotPrintMasked(creds.mqttPass);
}

void runProvisioning() {
  Serial.println("\nProvisioning credentials (saved in ESP32 NVS flash, never in code):");
  String ssid, pass, host, user, mpass;
  do {
    ssid = iotAsk("Wi-Fi SSID:");
  } while (ssid.length() == 0);
  pass = iotAsk("Wi-Fi password (Enter if open):");
  do {
    host = iotCleanHost(iotAsk("EMQX host (hostname only, no mqtts:// or :8883):"));
  } while (host.length() == 0);
  do {
    user = iotAsk("MQTT username:");
  } while (user.length() == 0);
  mpass = iotAsk("MQTT password:");

  strlcpy(creds.wifiSsid, ssid.c_str(), sizeof creds.wifiSsid);
  strlcpy(creds.wifiPass, pass.c_str(), sizeof creds.wifiPass);
  strlcpy(creds.mqttHost, host.c_str(), sizeof creds.mqttHost);
  strlcpy(creds.mqttUser, user.c_str(), sizeof creds.mqttUser);
  strlcpy(creds.mqttPass, mpass.c_str(), sizeof creds.mqttPass);

  saveCredentials();
  Serial.println("Saved to NVS:");
  printCredentialsSummary();
}

void loadPlantSettings() {
  prefs.begin(PlantConfig::NVS_CFG_NS, false);
  rawDry = prefs.getInt("raw_dry", PlantConfig::DEFAULT_RAW_DRY);
  rawWet = prefs.getInt("raw_wet", PlantConfig::DEFAULT_RAW_WET);
  bootCount = prefs.getUInt("boot_count", 0) + 1;  // Persists across reboots for gap tracking
  prefs.putUInt("boot_count", bootCount);
  prefs.end();
}

void saveCalibration() {
  prefs.begin(PlantConfig::NVS_CFG_NS, false);
  prefs.putInt("raw_dry", rawDry);
  prefs.putInt("raw_wet", rawWet);
  prefs.end();
}

// ATECC608A Hardware Signing (Read-Only, Never Locks or Configures Chip)

// Result of one ATECC608A startup attempt.
enum class EccInit { Ok, CommError, NotProvisioned };

EccInit tryInitSecureElement() {
  // begin() sends the I2C wake-up pulse and checks for the chip's 0x11 "awake" reply.
  if (!atecc.begin(IoTPins::ATECC608A_ADDR, Wire, Serial)) {
    Serial.println("ATECC608A not found at 0x60.");
    return EccInit::CommError;
  }

  // Read-only inspection of config zone. Never call lock() or writeConfigSparkFun().
  if (!atecc.readConfigZone(false)) {
    Serial.println("ATECC608A config read failed.");
    return EccInit::CommError;
  }

  char serialHex[SERIAL_NUMBER_SIZE * 2 + 1];
  iotToHex(atecc.serialNumber, SERIAL_NUMBER_SIZE, serialHex);
  Serial.printf("ATECC608A OK (serial %s, locked cfg=%s data=%s slot0=%s)\n",
                serialHex,
                atecc.configLockStatus ? "yes" : "no",
                atecc.dataOTPLockStatus ? "yes" : "no",
                atecc.slot0LockStatus ? "yes" : "no");

  if (!atecc.configLockStatus || !atecc.dataOTPLockStatus) {
    Serial.println("ATECC608A NOT PROVISIONED - ask a TA (do not lock it yourself).");
    return EccInit::NotProvisioned;
  }

  // Derive the P-256 public key from slot 0; the private key never leaves the chip.
  if (!atecc.generatePublicKey(0, false)) {
    Serial.println("ATECC608A public-key read failed.");
    return EccInit::CommError;
  }

  memcpy(devicePubKey, atecc.publicKey64Bytes, sizeof devicePubKey);
  char pubKeyHex[129];
  iotToHex(devicePubKey, sizeof devicePubKey, pubKeyHex);
  Serial.println("Device public key (P-256, X|Y, slot 0):");
  Serial.println(pubKeyHex);
  return EccInit::Ok;
}

/* Runs at boot before the task watchdog starts. A communication failure is retried after
   a short wait; an unprovisioned chip is not, since retrying cannot fix it. */
void initSecureElement() {
  for (uint8_t attempt = 1; attempt <= PlantConfig::ATECC_INIT_ATTEMPTS; attempt++) {
    const EccInit result = tryInitSecureElement();
    if (result == EccInit::Ok) {
      eccSigning = true;
      return;
    }
    if (result == EccInit::NotProvisioned) break;
    if (attempt < PlantConfig::ATECC_INIT_ATTEMPTS) {
      Serial.printf("ATECC608A retry %u of %u...\n",
                    static_cast<unsigned>(attempt + 1),
                    static_cast<unsigned>(PlantConfig::ATECC_INIT_ATTEMPTS));
      delay(PlantConfig::ATECC_RETRY_DELAY_MS);
    }
  }
  Serial.println("ATECC608A unavailable; continuing without signing (press EN to retry).");
}

/* Why the last signing attempt failed, printed to Serial so a SIG FAILED can be diagnosed.
   Chip status codes from the datasheet: 0x0F = execution error, 0x11 = chip had gone back to
   sleep, 0xEE = watchdog about to expire, 0xFF = the chip saw a corrupted command. */
const char* eccFailStep = "";
char eccFailReason[40] = "";

/* Reads one reply from the ATECC608A: [count, data..., crc0, crc1]. The caller must wait for the
   command to finish first; reading while the chip is busy stalls the ESP32 I2C driver for about
   a second (Error 263). A short reply is the chip reporting an error status instead of data. */
bool readEccReply(uint8_t* buf, uint8_t length) {
  if (Wire.requestFrom(IoTPins::ATECC608A_ADDR, length) != length) {
    snprintf(eccFailReason, sizeof eccFailReason, "no I2C reply");
    return false;
  }
  for (uint8_t i = 0; i < length; i++) buf[i] = Wire.read();

  const uint8_t count = buf[0];  // First byte = total reply length including itself and the CRC
  if (count < 4 || count > length) {
    snprintf(eccFailReason, sizeof eccFailReason, "bad length byte 0x%02X", count);
    return false;
  }
  atecc.atca_calculate_crc(count - 2, buf);
  if (buf[count - 2] != atecc.crc[0] || buf[count - 1] != atecc.crc[1]) {
    snprintf(eccFailReason, sizeof eccFailReason, "reply CRC mismatch");
    return false;
  }
  if (count != length) {
    snprintf(eccFailReason, sizeof eccFailReason, "chip status 0x%02X", buf[1]);
    return false;
  }
  return true;
}

/* One Nonce + Sign round trip. Same steps as the library's createSignature(), but with longer
   waits (the library's 7 ms / 70 ms were tuned for the older ATECC508A) and a record of which
   step failed and why, instead of the library's silent false. */
bool eccSignOnce(uint8_t* digest, uint8_t* sigOut) {
  uint8_t reply[1 + 64 + 2];  // count + signature (r||s) + CRC

  // Nonce in pass-through mode copies the digest into the chip's TempKey register.
  eccFailStep = "Nonce";
  if (!atecc.sendCommand(COMMAND_OPCODE_NONCE, NONCE_MODE_PASSTHROUGH, 0x0000, digest, 32)) {
    snprintf(eccFailReason, sizeof eccFailReason, "command not acknowledged");
    return false;
  }
  delay(PlantConfig::ECC_NONCE_WAIT_MS);
  bool ok = readEccReply(reply, 4);
  if (ok && reply[1] != 0x00) {  // 0x00 = TempKey loaded
    snprintf(eccFailReason, sizeof eccFailReason, "chip status 0x%02X", reply[1]);
    ok = false;
  }
  atecc.idleMode();  // Idle keeps TempKey; full sleep would erase it
  if (!ok) return false;

  // Sign the TempKey contents with the private key in slot 0 (the key never leaves the chip).
  eccFailStep = "Sign";
  if (!atecc.sendCommand(COMMAND_OPCODE_SIGN, SIGN_MODE_TEMPKEY, 0x0000)) {
    snprintf(eccFailReason, sizeof eccFailReason, "command not acknowledged");
    return false;
  }
  delay(PlantConfig::ECC_SIGN_WAIT_MS);
  ok = readEccReply(reply, sizeof reply);
  atecc.idleMode();
  if (!ok) return false;

  memcpy(sigOut, reply + 1, 64);
  return true;
}

/* Signs a 32-byte digest with the private key in slot 0. If an attempt fails, the reason is
   printed and the chip is put fully to sleep, which clears its internal state, before one retry
   starts again from a fresh wake-up. */
bool eccSignDigest(uint8_t* digest, uint8_t* sigOut) {
  for (uint8_t attempt = 1; attempt <= 2; attempt++) {
    if (eccSignOnce(digest, sigOut)) return true;
    Serial.printf("ATECC608A %s failed (attempt %u): %s\n", eccFailStep, attempt, eccFailReason);
    atecc.sleep();
    delay(PlantConfig::ECC_SIGN_RETRY_DELAY_MS);
  }
  return false;
}

// Hash exact JSON payload bytes with SHA-256 and sign the digest in ATECC608A slot 0.
bool signPayload(const char* payload, char* sigHex) {
  uint8_t digest[32] = {0};
  const mbedtls_md_info_t* sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (sha256 == nullptr) return false;
  if (mbedtls_md(sha256,
                 reinterpret_cast<const unsigned char*>(payload),
                 strlen(payload),
                 digest) != 0) {
    return false;
  }

  uint8_t signature[64];
  if (!eccSignDigest(digest, signature)) return false;
  iotToHex(signature, sizeof signature, sigHex);  // 64-byte raw r||s signature as hex
  return true;
}

// Wi-Fi & Verified TLS MQTT

const char* mqttStateText(int state) {
  switch (state) {
    case MQTT_CONNECTION_TIMEOUT:      return "-4 TIMEOUT";
    case MQTT_CONNECTION_LOST:         return "-3 CONNECTION_LOST";
    case MQTT_CONNECT_FAILED:          return "-2 CONNECT_FAILED (check TLS error)";
    case MQTT_DISCONNECTED:            return "-1 DISCONNECTED";
    case MQTT_CONNECTED:               return "0 CONNECTED";
    case MQTT_CONNECT_BAD_PROTOCOL:    return "1 BAD_PROTOCOL";
    case MQTT_CONNECT_BAD_CLIENT_ID:   return "2 BAD_CLIENT_ID";
    case MQTT_CONNECT_UNAVAILABLE:     return "3 UNAVAILABLE";
    case MQTT_CONNECT_BAD_CREDENTIALS: return "4 BAD_CREDENTIALS";
    case MQTT_CONNECT_UNAUTHORIZED:    return "5 UNAUTHORIZED";
    default:                           return "UNKNOWN";
  }
}

void configureMqtt() {
  // Always verify broker certificate chain and hostname against a root CA (never setInsecure).
  if (useWrongCa) {
    Serial.println("TLS: WRONG CA selected (ISRG Root X1) - handshake should fail");
    net.setCACert(WRONG_CA_PEM);
  } else {
    Serial.println("TLS: DigiCert Global Root G2 selected for EMQX Serverless");
    net.setCACert(EMQX_ROOT_CA_PEM);
  }

  /* Keep every blocking network step well under the 30 s task watchdog. The Arduino core
     defaults are 30 s for TCP connect/write and 120 s for the TLS handshake, so a slow or
     unreachable broker could otherwise stall loop() long enough to trigger a watchdog reboot. */
  net.setTimeout(PlantConfig::TLS_SOCKET_TIMEOUT_S);           // TCP connect / read / write limit (seconds)
  net.setHandshakeTimeout(PlantConfig::TLS_HANDSHAKE_TIMEOUT_S); // TLS handshake limit (seconds)

  mqtt.setServer(creds.mqttHost, PlantConfig::MQTT_PORT);
  mqtt.setKeepAlive(PlantConfig::MQTT_KEEPALIVE_S);          // PINGREQ interval; broker drops us after ~1.5x this
  mqtt.setSocketTimeout(PlantConfig::MQTT_SOCKET_TIMEOUT_S); // Max wait for the broker's CONNACK
  mqtt.setBufferSize(PlantConfig::MQTT_BUFFER_SIZE);         // Default 256 B is too small for our JSON
}

void maintainWiFi() {
  const bool up = (WiFi.status() == WL_CONNECTED);
  if (up && !wifiWasUp) {
    Serial.print("Wi-Fi connected, IP ");
    Serial.print(WiFi.localIP());
    Serial.printf(" (RSSI %d dBm)\n", WiFi.RSSI());
  } else if (!up && wifiWasUp) {
    Serial.println("Wi-Fi connection lost; buffering telemetry locally.");
  }
  wifiWasUp = up;

  if (up || creds.wifiSsid[0] == '\0') return;
  if (!wifiStarted || (millis() - lastWifiTryMs >= PlantConfig::WIFI_RETRY_MS)) {
    if (wifiStarted) wifiReconnects++;
    wifiStarted = true;
    lastWifiTryMs = millis();
    Serial.printf("Wi-Fi: connecting to %s...\n", creds.wifiSsid);
    WiFi.begin(creds.wifiSsid, creds.wifiPass);  // Non-blocking: connection finishes in the background
  }
}

bool connectMqtt() {
  /* Last Will and Testament (LWT): registered with the broker during CONNECT. If the broker
     stops hearing from us (no keepalive), it publishes this "offline" message on our behalf. */
  char lwtPayload[96];
  snprintf(lwtPayload, sizeof lwtPayload,
           "{\"state\":\"offline\",\"device_id\":\"%s\"}",
           PlantConfig::DEVICE_ID);

  bool ok = mqtt.connect(clientId,
                         creds.mqttUser,
                         creds.mqttPass,
                         TOPIC_STATUS,
                         1,        // QoS 1 for reliable Last Will delivery
                         true,     // Retained so new dashboard sessions see current state
                         lwtPayload);
  if (!ok) {
    char tlsErr[128] = "";
    int code = net.lastError(tlsErr, sizeof tlsErr);  // Reveals X.509 failures during CA WRONG test
    /* Real mbedTLS errors are negative (e.g. -9984 = certificate verify failed).
       After a successful handshake lastError() returns the socket number instead
       (48 is the first lwIP socket on the ESP32), which is not an error. */
    if (code < 0) {
      Serial.printf("TLS error %d: %s\n", code, tlsErr);
    }
    return false;
  }

  // Publish retained online status immediately upon connecting.
  char onlinePayload[128];
  snprintf(onlinePayload, sizeof onlinePayload,
           "{\"state\":\"online\",\"device_id\":\"%s\",\"boot_count\":%lu}",
           PlantConfig::DEVICE_ID,
           static_cast<unsigned long>(bootCount));
  mqtt.publish(TOPIC_STATUS, onlinePayload, true);  // true = retained: broker stores it for late subscribers

  // Publish retained P-256 public key so Node-RED and verify_signature.py can verify readings.
  if (eccSigning) {
    char pubKeyHex[129];
    iotToHex(devicePubKey, sizeof devicePubKey, pubKeyHex);
    mqtt.publish(TOPIC_PUBKEY, pubKeyHex, true);
  }
  return true;
}

void maintainMqtt() {
  if (WiFi.status() != WL_CONNECTED || mqtt.connected()) return;
  const uint32_t now = millis();
  if (now - lastMqttTryMs < mqttBackoffMs) return;
  lastMqttTryMs = now;

  if (connectMqtt()) {
    Serial.println("MQTT: connected over verified TLS");
    mqttReconnects++;
    mqttBackoffMs = PlantConfig::MQTT_BACKOFF_START_MS;
  } else {
    Serial.printf("MQTT: connect failed (%s)\n", mqttStateText(mqtt.state()));
    // Exponential backoff capped at 30 s, plus hardware-RNG jitter to prevent retry storms.
    mqttBackoffMs = std::min<uint32_t>(mqttBackoffMs * 2U, PlantConfig::MQTT_BACKOFF_MAX_MS);
    mqttBackoffMs += (esp_random() % 500U);
  }
}

void goOfflineCleanly() {
  if (!mqtt.connected()) return;
  char offlinePayload[96];
  snprintf(offlinePayload, sizeof offlinePayload,
           "{\"state\":\"offline\",\"device_id\":\"%s\"}",
           PlantConfig::DEVICE_ID);
  mqtt.publish(TOPIC_STATUS, offlinePayload, true);
  mqtt.disconnect();
}

// Sensors, Local Indicators, Alerts, and Telemetry

void setIndicators(SoilStatus status) {
  digitalWrite(IoTPins::LED_1, status == SoilStatus::DRY ? HIGH : LOW);
  digitalWrite(IoTPins::LED_2,
               (status == SoilStatus::GETTING_DRY || status == SoilStatus::UNCALIBRATED) ? HIGH : LOW);
  digitalWrite(IoTPins::LED_3,
               (status == SoilStatus::NORMAL || status == SoilStatus::WET) ? HIGH : LOW);
}

void publishAlert(const char* eventName) {
  if (!mqtt.connected()) return;

  char pctStr[16] = "null";
  if (!isnan(moisture.percent)) snprintf(pctStr, sizeof pctStr, "%.1f", moisture.percent);

  char luxStr[16] = "null";
  if (light.valid) snprintf(luxStr, sizeof luxStr, "%.1f", light.lux);

  char payload[256];
  snprintf(payload, sizeof payload,
           "{\"team\":\"%s\",\"device_id\":\"%s\",\"event\":\"%s\","
           "\"moisture_raw\":%d,\"moisture_pct\":%s,\"light_lux\":%s,\"uptime_s\":%lu}",
           PlantConfig::TEAM_ID,
           PlantConfig::DEVICE_ID,
           eventName,
           moisture.raw,
           pctStr,
           luxStr,
           static_cast<unsigned long>(millis() / 1000));

  mqtt.publish(TOPIC_ALERT, payload, false);
}

void updateSoilState() {
  moisture = readMoisture(rawDry, rawWet);
  SoilStatus candidate = classifyMoisture(moisture.percent);

  // Require consecutive dry samples before switching to DRY (debounces sensor noise).
  if (candidate == SoilStatus::DRY) {
    if (consecutiveDry < 255) consecutiveDry++;
    if (consecutiveDry < PlantConfig::DRY_CONFIRMATION_SAMPLES) {
      candidate = soilStatus;
    }
  } else {
    consecutiveDry = 0;
  }

  SoilStatus oldStatus = soilStatus;
  soilStatus = candidate;
  setIndicators(soilStatus);

  if (soilStatus != oldStatus) {
    Serial.printf("Soil status: %s -> %s (raw=%d)\n",
                  soilStatusName(oldStatus), soilStatusName(soilStatus), moisture.raw);
    char eventName[32];
    snprintf(eventName, sizeof eventName, "status_%s", soilStatusName(soilStatus));
    publishAlert(eventName);

    if (soilStatus == SoilStatus::DRY && !alertSilenced) {
      tone(IoTPins::BUZZER, PlantConfig::BUZZER_FREQUENCY_HZ, PlantConfig::BUZZER_DURATION_MS);
    }
    if (soilStatus != SoilStatus::DRY) {
      alertSilenced = false;  // Re-arm buzzer after soil recovers from DRY
    }
  }

  if (verboseLog) {
    if (isnan(moisture.percent)) {
      Serial.printf("Soil raw=%d pct=uncalibrated status=%s\n",
                    moisture.raw, soilStatusName(soilStatus));
    } else {
      Serial.printf("Soil raw=%d pct=%.1f%% status=%s\n",
                    moisture.raw, moisture.percent, soilStatusName(soilStatus));
    }
  }
}

void updateLightReading() {
  if (!bh1750Ok) return;

  LightReading candidate = bh1750Read(bh1750Address);
  if (!candidate.valid) {
    bh1750FailCount++;
    if (bh1750FailCount >= 3) {
      // Attempt graceful I2C recovery if a transient bus glitch occurred.
      bh1750FailCount = 0;
      bh1750Begin(bh1750Address);
    }
    return;
  }

  bh1750FailCount = 0;
  light = candidate;
  if (verboseLog) {
    Serial.printf("Light raw=%u lux=%.1f\n", light.raw, light.lux);
  }
}

TelemetryRecord captureTelemetryRecord() {
  TelemetryRecord rec;
  rec.seq = ++sequenceNumber;
  rec.uptimeS = millis() / 1000;
  rec.moistureRaw = static_cast<int16_t>(moisture.raw);
  rec.moisturePct = moisture.percent;
  rec.status = soilStatus;
  rec.bmpOk = bmpOk;
  if (bmpOk) {
    float t = bmp.readTemperature();
    if (!isnan(t) && t > -40.0f && t < 85.0f) {
      rec.tempC = t;
    } else {
      rec.bmpOk = false;
    }
  }
  rec.lightRaw = light.raw;
  rec.lightLux = light.lux;
  rec.lightOk = light.valid;
  rec.rssi = (WiFi.status() == WL_CONNECTED) ? static_cast<int8_t>(WiFi.RSSI()) : 0;
  rec.wifiReconnects = wifiReconnects;
  rec.mqttReconnects = mqttReconnects;
  return rec;
}

bool publishTelemetryRecord(const TelemetryRecord& rec, bool buffered) {
  if (!mqtt.connected()) return false;

  char pctStr[16] = "null";
  if (!isnan(rec.moisturePct)) snprintf(pctStr, sizeof pctStr, "%.1f", rec.moisturePct);

  char tempStr[16] = "null";
  if (rec.bmpOk && !isnan(rec.tempC)) snprintf(tempStr, sizeof tempStr, "%.2f", rec.tempC);

  char luxStr[16] = "null";
  if (rec.lightOk && !isnan(rec.lightLux)) snprintf(luxStr, sizeof luxStr, "%.1f", rec.lightLux);

  char payload[512];
  snprintf(payload, sizeof payload,
           "{\"team\":\"%s\",\"device_id\":\"%s\",\"boot_count\":%lu,\"seq\":%lu,\"uptime_s\":%lu,"
           "\"moisture_raw\":%d,\"moisture_pct\":%s,\"soil_status\":\"%s\","
           "\"temp_c\":%s,\"light_raw\":%u,\"light_lux\":%s,\"light_sensor_ok\":%s,"
           "\"rssi\":%d,\"wifi_reconnects\":%lu,\"mqtt_reconnects\":%lu,"
           "\"reset_reason\":\"%s\",\"raw_dry\":%d,\"raw_wet\":%d,\"buffered\":%s}",
           PlantConfig::TEAM_ID,
           PlantConfig::DEVICE_ID,
           static_cast<unsigned long>(bootCount),
           static_cast<unsigned long>(rec.seq),
           static_cast<unsigned long>(rec.uptimeS),
           static_cast<int>(rec.moistureRaw),
           pctStr,
           soilStatusName(rec.status),
           tempStr,
           static_cast<unsigned>(rec.lightRaw),
           luxStr,
           rec.lightOk ? "true" : "false",
           static_cast<int>(rec.rssi),
           static_cast<unsigned long>(rec.wifiReconnects),
           static_cast<unsigned long>(rec.mqttReconnects),
           resetReasonText,
           rawDry,
           rawWet,
           buffered ? "true" : "false");

  /* PubSubClient publishes at QoS 0 (fire-and-forget); false = not retained.
     Lost messages show up as seq gaps in Node-RED, and outages are covered by the offline queue. */
  bool ok = mqtt.publish(TOPIC_TELEMETRY, payload, false);
  if (!ok) return false;

  // Format matches Lab 6 tools/verify_signature.py --log parser.
  Serial.printf("PUB %s  %s\n", TOPIC_TELEMETRY, payload);

  if (eccSigning) {
    char sigHex[129];
    if (signPayload(payload, sigHex)) {
      char sigMsg[224];
      snprintf(sigMsg, sizeof sigMsg,
               "{\"boot_count\":%lu,\"seq\":%lu,\"alg\":\"ES256\",\"sig\":\"%s\"}",
               static_cast<unsigned long>(bootCount),
               static_cast<unsigned long>(rec.seq),
               sigHex);
      mqtt.publish(TOPIC_SIG, sigMsg, false);
      Serial.printf("SIG %s\n", sigHex);
      sigOk++;
    } else {
      Serial.println("SIG FAILED");
      sigFail++;
    }
  }
  return true;
}

void recordOrPublishTelemetry() {
  TelemetryRecord rec = captureTelemetryRecord();

  // Preserve chronological order: if offline OR backlog exists, enqueue first.
  if (mqtt.connected() && offlineQueue.empty()) {
    if (publishTelemetryRecord(rec, false)) {
      publishOk++;
      return;
    }
    publishFail++;
  }

  offlineQueue.push(rec);
  Serial.printf("OFFLINE QUEUED seq=%lu (queue=%u/%u)\n",
                static_cast<unsigned long>(rec.seq),
                static_cast<unsigned>(offlineQueue.size()),
                static_cast<unsigned>(PlantConfig::OFFLINE_QUEUE_CAPACITY));
}

void flushOfflineQueue() {
  if (!mqtt.connected() || offlineQueue.empty()) return;

  TelemetryRecord rec;
  if (!offlineQueue.peek(rec)) return;
  if (publishTelemetryRecord(rec, true)) {
    offlineQueue.pop();
    publishOk++;
    bufferedSent++;
  } else {
    publishFail++;
  }
}

void updateDisplay() {
  char line1[24], line2[24], line3[24], line4[24], line5[24];

  snprintf(line1, sizeof line1, "T24 %s", soilStatusName(soilStatus));

  if (isnan(moisture.percent)) {
    snprintf(line2, sizeof line2, "Moist: CAL (%d)", moisture.raw);
  } else {
    snprintf(line2, sizeof line2, "Moist:%4.1f%% (%d)", moisture.percent, moisture.raw);
  }

  // Read the BMP280 once per refresh and apply the same sanity range as the telemetry path.
  float tempC = NAN;
  if (bmpOk) {
    float t = bmp.readTemperature();
    if (!isnan(t) && t > -40.0f && t < 85.0f) tempC = t;
  }
  const bool tempValid = !isnan(tempC);

  if (light.valid && tempValid) {
    snprintf(line3, sizeof line3, "Lx:%4.0f  T:%4.1fC", light.lux, tempC);
  } else if (light.valid) {
    snprintf(line3, sizeof line3, "Lx:%4.0f  T:--", light.lux);
  } else if (tempValid) {
    snprintf(line3, sizeof line3, "Lx:--    T:%4.1fC", tempC);
  } else {
    snprintf(line3, sizeof line3, "Lx:--    T:--");
  }

  snprintf(line4, sizeof line4, "%s %s %s",
           (WiFi.status() == WL_CONNECTED) ? "WiFi" : "NoWF",
           mqtt.connected() ? "TLS" : "NoMQ",
           eccSigning ? "SIG" : "---");

  if (isAdminUnlocked()) {
    snprintf(line5, sizeof line5, "ADMIN UNLOCK %lus",
             static_cast<unsigned long>(adminSecondsLeft()));
  } else if (!offlineQueue.empty()) {
    snprintf(line5, sizeof line5, "Queued: %u  Seq:%lu",
             static_cast<unsigned>(offlineQueue.size()),
             static_cast<unsigned long>(sequenceNumber));
  } else {
    snprintf(line5, sizeof line5, "Seq:%lu Boot:%lu",
             static_cast<unsigned long>(sequenceNumber),
             static_cast<unsigned long>(bootCount));
  }

  iotDisplayLines(line1, line2, line3, line4, line5);
}

// Physical Buttons and Serial Console

void pollButtons() {
  const uint32_t now = millis();

  if (btn1Pressed) {
    btn1Pressed = false;
    if (now - lastBtn1Ms >= PlantConfig::BUTTON_DEBOUNCE_MS) {
      lastBtn1Ms = now;
      alertSilenced = true;
      noTone(IoTPins::BUZZER);
      Serial.println("Button 1: dry alert acknowledged.");
    }
  }

  if (btn2Pressed) {
    btn2Pressed = false;
    if (now - lastBtn2Ms >= PlantConfig::BUTTON_DEBOUNCE_MS) {
      lastBtn2Ms = now;
      adminUnlockedUntilMs = now + PlantConfig::ADMIN_UNLOCK_MS;
      adminWasUnlocked = true;
      tone(IoTPins::BUZZER, 1600, 60);  // Short confirmation chirp
      Serial.printf("Button 2: admin Serial commands unlocked for %lu s.\n",
                    static_cast<unsigned long>(PlantConfig::ADMIN_UNLOCK_MS / 1000));
    }
  }

  if (adminWasUnlocked && !isAdminUnlocked()) {
    adminWasUnlocked = false;
    adminUnlockedUntilMs = 0;
    Serial.println("Admin Serial commands locked.");
  }
}

void printHelp() {
  Serial.println("Read-only commands: HELP | STATUS | RAW | PUB | PUBKEY | QUEUE | ACK | VERBOSE | LOCK");
  Serial.println("Admin commands (press Button 2 first): SETDRY <n> | SETWET <n> | CA GOOD | CA WRONG | PROVISION | FORGET");
}

void printStatus() {
  char pctBuf[16] = "null";
  if (!isnan(moisture.percent)) snprintf(pctBuf, sizeof pctBuf, "%.1f%%", moisture.percent);

  char tempBuf[16] = "null";
  if (bmpOk) snprintf(tempBuf, sizeof tempBuf, "%.2f C", bmp.readTemperature());

  Serial.printf("Team %s  client=%s  boot=%lu  seq=%lu  uptime=%lus  reset=%s\n",
                PlantConfig::TEAM_ID, clientId,
                static_cast<unsigned long>(bootCount),
                static_cast<unsigned long>(sequenceNumber),
                static_cast<unsigned long>(millis() / 1000),
                resetReasonText);
  printCredentialsSummary();
  Serial.printf("  Soil  : raw=%d pct=%s status=%s (dry=%d wet=%d)\n",
                moisture.raw, pctBuf, soilStatusName(soilStatus), rawDry, rawWet);
  Serial.printf("  Light : %s", bh1750Ok ? "BH1750 OK" : "absent");
  if (bh1750Ok && light.valid) {
    Serial.printf(" (0x%02X, raw=%u, %.1f lx)\n", bh1750Address, light.raw, light.lux);
  } else {
    Serial.println();
  }
  Serial.printf("  Temp  : %s\n", tempBuf);
  Serial.printf("  Net   : WiFi=%s (RSSI %d, reconn %lu)  MQTT=%s (reconn %lu)\n",
                (WiFi.status() == WL_CONNECTED) ? "up" : "down",
                (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0,
                static_cast<unsigned long>(wifiReconnects),
                mqttStateText(mqtt.state()),
                static_cast<unsigned long>(mqttReconnects));
  Serial.printf("  Sec   : TLS=%s  ATECC=%s (sig ok/fail %lu/%lu)  Admin=%s\n",
                useWrongCa ? "WRONG_CA" : "DigiCert_G2",
                eccSigning ? "slot0" : "off",
                static_cast<unsigned long>(sigOk), static_cast<unsigned long>(sigFail),
                isAdminUnlocked() ? "UNLOCKED" : "locked");
  Serial.printf("  Queue : %u/%u pending, %lu synced, %lu dropped, pub ok/fail %lu/%lu\n",
                static_cast<unsigned>(offlineQueue.size()),
                static_cast<unsigned>(PlantConfig::OFFLINE_QUEUE_CAPACITY),
                static_cast<unsigned long>(bufferedSent),
                static_cast<unsigned long>(offlineQueue.droppedCount()),
                static_cast<unsigned long>(publishOk),
                static_cast<unsigned long>(publishFail));
}

bool requireAdminUnlock() {
  if (isAdminUnlocked()) return true;
  Serial.println("LOCKED: press physical Button 2 (GPIO 33) on the board to unlock admin commands.");
  return false;
}

bool parseRawArg(const char* line, const char* prefix, int& outVal) {
  size_t plen = strlen(prefix);
  if (strncmp(line, prefix, plen) != 0) return false;
  const char* num = line + plen;
  while (*num == ' ') num++;
  if (*num == '\0') return false;
  char* endPtr = nullptr;
  long parsed = strtol(num, &endPtr, 10);
  if (*endPtr != '\0' || parsed < 0 || parsed > 4095) return false;
  outVal = static_cast<int>(parsed);
  return true;
}

void handleCommand(char* rawLine) {
  // Trim leading/trailing whitespace and convert to uppercase in-place.
  while (*rawLine == ' ' || *rawLine == '\t') rawLine++;
  size_t len = strlen(rawLine);
  while (len > 0 && (rawLine[len - 1] == ' ' || rawLine[len - 1] == '\t')) {
    rawLine[--len] = '\0';
  }
  if (len == 0) return;

  char cmd[96];
  const size_t copyLen = std::min<size_t>(len, sizeof(cmd) - 1);
  for (size_t i = 0; i < copyLen; i++) {
    cmd[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(rawLine[i])));
  }
  cmd[copyLen] = '\0';

  // Read-only / operator commands (always allowed)
  if (strcmp(cmd, "HELP") == 0)   { printHelp(); return; }
  if (strcmp(cmd, "STATUS") == 0) { printStatus(); return; }
  if (strcmp(cmd, "RAW") == 0) {
    bool prev = verboseLog;
    verboseLog = true;
    updateSoilState();
    updateLightReading();
    verboseLog = prev;
    return;
  }
  if (strcmp(cmd, "PUB") == 0) {
    recordOrPublishTelemetry();
    return;
  }
  if (strcmp(cmd, "PUBKEY") == 0) {
    if (!eccSigning) {
      Serial.println("ERR ATECC608A signing not active.");
      return;
    }
    char hex[129];
    iotToHex(devicePubKey, sizeof devicePubKey, hex);
    Serial.println("Device public key (P-256, X|Y, slot 0):");
    Serial.println(hex);
    return;
  }
  if (strcmp(cmd, "QUEUE") == 0) {
    Serial.printf("Queue: %u/%u pending, %lu synced, %lu dropped\n",
                  static_cast<unsigned>(offlineQueue.size()),
                  static_cast<unsigned>(PlantConfig::OFFLINE_QUEUE_CAPACITY),
                  static_cast<unsigned long>(bufferedSent),
                  static_cast<unsigned long>(offlineQueue.droppedCount()));
    return;
  }
  if (strcmp(cmd, "ACK") == 0) {
    alertSilenced = true;
    noTone(IoTPins::BUZZER);
    Serial.println("OK dry alert silenced until soil recovers.");
    return;
  }
  if (strcmp(cmd, "VERBOSE") == 0) {
    verboseLog = !verboseLog;
    Serial.printf("Verbose 5s logging: %s\n", verboseLog ? "ON" : "OFF");
    return;
  }
  if (strcmp(cmd, "LOCK") == 0) {
    adminUnlockedUntilMs = 0;
    adminWasUnlocked = false;
    Serial.println("Admin Serial commands locked.");
    return;
  }

  // Privileged commands (require physical Button 2 press)
  int value = 0;
  if (parseRawArg(cmd, "SETDRY ", value)) {
    if (!requireAdminUnlock()) return;
    rawDry = value;
    saveCalibration();
    Serial.printf("OK raw_dry=%d saved to NVS.\n", rawDry);
    updateSoilState();
    return;
  }
  if (parseRawArg(cmd, "SETWET ", value)) {
    if (!requireAdminUnlock()) return;
    rawWet = value;
    saveCalibration();
    Serial.printf("OK raw_wet=%d saved to NVS.\n", rawWet);
    updateSoilState();
    return;
  }
  if (strcmp(cmd, "CA WRONG") == 0 || strcmp(cmd, "CA GOOD") == 0) {
    if (!requireAdminUnlock()) return;
    useWrongCa = (strcmp(cmd, "CA WRONG") == 0);
    goOfflineCleanly();
    net.stop();
    configureMqtt();
    mqttBackoffMs = PlantConfig::MQTT_BACKOFF_START_MS;
    lastMqttTryMs = millis() - mqttBackoffMs;  // Retry immediately for live demo
    return;
  }
  if (strcmp(cmd, "PROVISION") == 0) {
    if (!requireAdminUnlock()) return;
    goOfflineCleanly();
    esp_task_wdt_delete(NULL);  // Pause watchdog while waiting for human Serial input
    runProvisioning();
    Serial.println("Rebooting...");
    delay(200);
    ESP.restart();
  }
  if (strcmp(cmd, "FORGET") == 0) {
    if (!requireAdminUnlock()) return;
    goOfflineCleanly();
    forgetCredentials();
    Serial.println("Rebooting...");
    delay(200);
    ESP.restart();
  }

  Serial.println("ERR unknown command. Type HELP.");
}

void pollConsole() {
  static char buf[96];
  static size_t pos = 0;
  while (Serial.available()) {
    char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c == '\n') {
      buf[pos] = '\0';
      pos = 0;
      handleCommand(buf);
    } else if (pos < sizeof(buf) - 1) {
      buf[pos++] = c;
    }
  }
}

// Setup & Main Loop

void setup() {
  iotStartSerial("Team 24 Plant Monitor (Hardened)");
  iotInitI2C();
  iotInitSPI();
  iotInitDisplay();

  // Configure ADC1 (GPIO 36 / VP) for full 0..3.3 V measurement range.
  pinMode(IoTPins::SOIL_MOISTURE_ADC, INPUT);
  analogReadResolution(12);                                      // 12-bit result: 0..4095
  analogSetPinAttenuation(IoTPins::SOIL_MOISTURE_ADC, ADC_11db); // 11 dB lets the ADC see ~0..3.1 V

  // Configure local actuators and interrupt-driven push buttons.
  pinMode(IoTPins::LED_1, OUTPUT);
  pinMode(IoTPins::LED_2, OUTPUT);
  pinMode(IoTPins::LED_3, OUTPUT);
  pinMode(IoTPins::BUZZER, OUTPUT);
  ledcSetup(0, 2000, 10);  // Pre-initialize LEDC channel 0 before tone() uses it

  pinMode(IoTPins::BUTTON_1, INPUT_PULLUP);
  pinMode(IoTPins::BUTTON_2, INPUT_PULLUP);
  // FALLING = HIGH-to-LOW edge, i.e. the moment the button pulls the pin to GND.
  attachInterrupt(digitalPinToInterrupt(IoTPins::BUTTON_1), onButton1Press, FALLING);
  attachInterrupt(digitalPinToInterrupt(IoTPins::BUTTON_2), onButton2Press, FALLING);

  loadPlantSettings();
  resetReasonText = resetReasonName(esp_reset_reason());

  uint64_t chipMac = ESP.getEfuseMac();
  snprintf(clientId, sizeof clientId, "plant-%s-%08lX",
           PlantConfig::TEAM_ID, static_cast<unsigned long>(chipMac & 0xFFFFFFFF));

  Serial.printf("Client ID: %s | Boot #%lu | Reset: %s\n",
                clientId, static_cast<unsigned long>(bootCount), resetReasonText);
  iotI2CScan();

  bmpOk = bmp.begin(IoTPins::BMP280_ADDR);
  Serial.println(bmpOk ? "BMP280 OK at 0x76" : "BMP280 not found (temp will be null)");

  bh1750Ok = bh1750Begin(bh1750Address);
  if (bh1750Ok) {
    Serial.printf("BH1750 OK at 0x%02X\n", bh1750Address);
  } else {
    Serial.println("BH1750 not found at 0x23 or 0x5C (lux will be null)");
  }

  initSecureElement();

  // First BH1750 high-resolution conversion takes up to 180 ms.
  delay(200);
  updateSoilState();
  updateLightReading();
  updateDisplay();

  if (!loadCredentials()) {
    iotDisplayLines("Plant Monitor T24", "No NVS creds.", "Provision via", "Serial Monitor");
    runProvisioning();
  } else {
    Serial.println("Credentials loaded from NVS:");
    printCredentialsSummary();
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);  // Let ESP32 Wi-Fi stack assist with fast AP recovery
  configureMqtt();
  printHelp();

  // Enable hardware task watchdog after blocking setup/provisioning completes.
  esp_task_wdt_init(PlantConfig::WATCHDOG_TIMEOUT_S, true);  // true = reboot (panic) on timeout
  esp_task_wdt_add(NULL);                                     // NULL = watch the current (loop) task
}

void loop() {
  esp_task_wdt_reset();  // Feed the hardware watchdog each iteration

  pollButtons();
  pollConsole();
  maintainWiFi();
  maintainMqtt();
  mqtt.loop();  // Services MQTT keepalive pings and incoming broker packets

  if (iotEvery(PlantConfig::SOIL_SAMPLE_MS, lastSoilMs)) {
    updateSoilState();
  }
  if (iotEvery(PlantConfig::LIGHT_SAMPLE_MS, lastLightMs)) {
    updateLightReading();
  }
  if (iotEvery(PlantConfig::TELEMETRY_PERIOD_MS, lastTelemetryMs)) {
    recordOrPublishTelemetry();
  }
  if (iotEvery(PlantConfig::QUEUE_FLUSH_MS, lastQueueFlushMs)) {
    flushOfflineQueue();
  }
  if (iotEvery(PlantConfig::DISPLAY_UPDATE_MS, lastDisplayMs)) {
    updateDisplay();
  }
}
