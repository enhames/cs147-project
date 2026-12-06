# Team 24 - Connected Plant Moisture Monitor (CS 147, Fall 2026)

An unattended ESP32-based indoor plant monitoring system that senses soil moisture, ambient light, and temperature, alerts locally via OLED/LEDs/buzzer, buffers readings offline, and streams hardware-signed telemetry over verified TLS MQTT to a Node-RED Dashboard 2.0 interface.

## Team 24

* Emily Hames (`ehames@uci.edu`)
* Timothy Nguyen (`timotn14@uci.edu`)
* Rebecca Tio (`tior@uci.edu`)

## Architecture

`Capacitive Soil Sensor (GPIO 36) + BMP280 (I2C 0x76) + BH1750FVI (I2C 0x23/0x5C) + ATECC608A (I2C 0x60)`
`-> ESP32 DevKit V1 (15-sample median, dry debounce, 120-entry offline ring buffer, ES256 signing, SPI OLED, LEDs, buzzer, Buttons 1 & 2)`
`-> Wi-Fi + MQTT over verified TLS (port 8883, DigiCert Global Root G2)`
`-> EMQX Serverless`
`-> Node-RED Dashboard 2.0 (live gauges, 72h charts, ES256 verifier, gap detector, CSV logger)`

## Hardware & Wiring

Disconnect USB power before changing any wire. Power all 3.3 V peripherals from `3V3`, never `VIN`.

| Component | Pin / Bus | ESP32 DevKit V1 Pin | Notes |
|---|---|---|---|
| Capacitive Soil Sensor v1.2 | AOUT / VCC / GND | GPIO 36 (`VP`) / `3V3` / `GND` | ADC1 channel (works with Wi-Fi active) |
| BH1750FVI Light Sensor | SDA / SCL / VCC / GND | GPIO 21 / GPIO 22 / `3V3` / `GND` | `ADDR` to `GND` (`0x23`) or `3V3` (`0x5C`, auto-probed) |
| BMP280 Temp/Pressure | SDA / SCL / VCC / GND | GPIO 21 / GPIO 22 / `3V3` / `GND` | `CSB -> 3V3`, `SDO -> GND` (`0x76`) |
| ATECC608A Crypto Element | SDA / SCL / 3V3 / GND | GPIO 21 / GPIO 22 / `3V3` / `GND` | `0x60`; read-only use, never lock |
| SPI OLED (SSD1306 128x64) | D0 / D1 / CS / DC / RES | GPIO 18 / 23 / 5 / 16 / 17 | `VCC -> 3V3`, `GND -> GND` |
| Red / Yellow / Green LEDs | Anode via 220 ohm | GPIO 2 / 4 / 15 | DRY / GETTING_DRY / NORMAL-WET |
| Passive Piezo Buzzer | Signal / GND | GPIO 27 / `GND` | Driven via `tone()` |
| Button 1 / Button 2 | Signal / GND | GPIO 32 / GPIO 33 | `INPUT_PULLUP`: B1 = silence alert, B2 = 60s admin unlock |

## Build, Flash & Provision

1. Open this project folder (the one containing `platformio.ini`) in VS Code with **PlatformIO** (`PlatformIO -> Open Project`).
2. Build and upload to the `esp32dev` target (`platform = espressif32@6.9.0`).
3. Open Serial Monitor at **115200 baud** (`monitor_eol = LF`).
4. On first boot, enter your Wi-Fi SSID/password and EMQX Serverless hostname (`ufb82712.ala.us-east-1.emqxsl.com`), username, and password when prompted. Credentials are saved in ESP32 NVS flash, never in source code.
5. Before returning the kit, press **Button 2** and run `FORGET` to wipe NVS credentials.

## Soil Calibration

Default endpoints (`raw_dry = 3470`, `raw_wet = 3180`, from our 2026-11-27 pot calibration) are used only when NVS has no saved values. To recalibrate in your pot:

1. Place the probe at final depth in dry soil, run `RAW` several times (or `VERBOSE`), and take the median.
2. Press **Button 2** (GPIO 33) on the board to unlock admin commands for 60 seconds.
3. Run `SETDRY <median>`.
4. Water the pot, let excess water drain, record the watered median, press **Button 2**, and run `SETWET <median>`.

## Serial Console Commands

* **Always available:** `HELP`, `STATUS`, `RAW`, `PUB`, `PUBKEY`, `QUEUE`, `ACK`, `VERBOSE`, `LOCK`
* **Physical Button 2 required:** `SETDRY <0-4095>`, `SETWET <0-4095>`, `CA GOOD`, `CA WRONG`, `PROVISION`, `FORGET`

## MQTT Topics

* `iot/T24/plant/telemetry` - JSON telemetry every 60 s (QoS 0, signed bytes)
* `iot/T24/plant/telemetry/sig` - ATECC608A ES256 signature (`{"boot_count":..,"seq":..,"alg":"ES256","sig":"<128 hex>"}`)
* `iot/T24/plant/pubkey` - Retained P-256 public key (`128 hex = X||Y`)
* `iot/T24/plant/status` - Retained JSON `online` / `offline` (QoS 1 Last Will)
* `iot/T24/plant/alert` - Soil state transition alerts

## Node-RED Dashboard 2.0 Setup

1. Install Node-RED and `@flowfuse/node-red-dashboard` (Manage palette -> Install).
2. In `~/.node-red/settings.js`, set `functionExternalModules: true` (needed for the live ES256 signature check), then restart Node-RED.
3. If an older copy of this flow is already deployed, delete the **T24 Plant Monitor** tab first (or choose **Replace** when importing), then import `nodered/flows.json`.
4. Double-click the **EMQX Serverless (T24)** MQTT broker node:
   * **Server:** `ufb82712.ala.us-east-1.emqxsl.com` (already filled in)
   * **Port:** `8883` with **TLS** checked (`verifyservercert: true`)
   * **Security tab:** enter your MQTT username and password (stored in `flows_cred.json`, never in `flows.json`; never commit `flows_cred.json`).
5. Click **Deploy** and open `http://localhost:1880/dashboard/plant-t24`.

### Dashboard charts

* Charts plot from the first telemetry message (one point per minute) and keep up to 72 hours of history, so they work for a short demo and for the full reliability run.
* Fixed y-axis ranges: moisture 0-100 %, light from 0 lx (auto max), raw ADC 0-4095 (12-bit full scale). A steady reading is drawn as a visible line instead of on the plot edge.
* Readings replayed from the offline queue (`"buffered": true`) are plotted at their estimated sample time (boot start + `uptime_s`), so an outage does not show up as a burst of points.
* Chart history lives in Node-RED's memory: it survives closing the browser but clears when Node-RED restarts. The CSV log is the permanent record.

## Security Verification & Pre-Push Checks

* **TLS rejection test:** Press **Button 2**, run `CA WRONG` (switches to ISRG Root X1 -> observe X.509 verification failure), then `CA GOOD` (restores DigiCert Global Root G2 and reconnects).
* **Signature verification:** Verified live in Node-RED and offline via `python tools/verify_signature.py --log <serial_log.txt>`.
* **Secret scan before Git push:** `bash tools/check_secrets.sh`.

## 72-Hour Reliability Analysis

After leaving the ESP32 and Node-RED running unattended for 72 hours (with computer sleep disabled):

```bash
python tools/analyze_72h.py plant_t24_reliability.csv --period 60 --measured-ma <USB_METER_MA>
```
