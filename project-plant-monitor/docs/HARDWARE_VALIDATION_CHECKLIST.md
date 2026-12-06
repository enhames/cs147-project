# Hardware & Security Validation Checklist (Team 24)

## Wiring & Sensors
- [ ] Confirm soil sensor wiring: Black -> GND, Red -> 3V3 (never VIN), Yellow/AOUT -> GPIO 36 (VP).
- [ ] Confirm BH1750FVI wiring on shared I2C bus: VCC -> 3V3, GND -> GND, SDA -> GPIO 21, SCL -> GPIO 22, ADDR -> GND (`0x23`) or 3V3 (`0x5C`).
- [ ] Confirm startup I2C scan detects `0x23`/`0x5C` (BH1750), `0x60` (ATECC608A), `0x68` (MPU-6050), and `0x76` (BMP280).
- [ ] Cover BH1750 and confirm lux drops; shine light and confirm lux rises.
- [ ] Calibrate soil sensor in the real pot: press Button 2, run `SETDRY <median>` and `SETWET <median>`.
- [ ] Confirm LEDs (Red = DRY, Yellow = GETTING_DRY, Green = NORMAL/WET), OLED, buzzer, and Button 1 alert silence all work.

## Security Mitigations (Final Demo)
- [ ] Verify privileged command lock: type `SETDRY 3000` without pressing Button 2 -> confirm `LOCKED`.
- [ ] Press Button 2 (GPIO 33) -> confirm 60-second admin unlock on Serial and OLED.
- [ ] Run `CA WRONG` -> confirm X.509 certificate verification fails against ISRG Root X1.
- [ ] Run `CA GOOD` -> confirm reconnect over verified TLS with DigiCert Global Root G2.
- [ ] Confirm Node-RED displays `VALID ES256` and/or verify a saved Serial log with `python tools/verify_signature.py --log <file>`.
- [ ] Run `bash tools/check_secrets.sh` before pushing to GitHub.
- [ ] Before returning the kit, press Button 2 and run `FORGET` to wipe NVS credentials.

## Reliability & 72-Hour Run
- [ ] Disable Wi-Fi briefly -> confirm OLED shows `Queued:` incrementing and readings sync with `"buffered":true` when Wi-Fi returns.
- [ ] Unplug ESP32 -> confirm Node-RED shows `OFFLINE` via MQTT Last Will within ~25 seconds.
- [ ] Open the dashboard -> confirm the Moisture, Light, and Raw ADC charts show points within 1-2 minutes of the first telemetry message.
- [ ] Measure real current draw using the lab USB power meter and run `python tools/analyze_72h.py plant_t24_reliability.csv --period 60 --measured-ma <mA>`.
