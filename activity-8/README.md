# Activity 8: Signed IoT Messages (starter)

Remote activity: you do it on your own with your team's kit. Due date and the STRIDE questions are on Canvas.

The ATECC608A secure element on your kit (SparkFun Qwiic breakout, I2C address 0x60) holds a private key
that never leaves the chip. Your ESP32 builds a sensor message, the chip signs it, and the program checks:
1. an authentic message verifies (VALID),
2. a tampered message fails with the old signature (TAMPER DETECTED),
3. a replayed message still has a valid signature but is not fresh (REPLAY DETECTED).

## Build and run
1. Plug the ATECC608A breakout into the I2C bus with the Qwiic cable (SDA 21, SCL 22).
2. Open this folder in VS Code with PlatformIO.
3. Complete TODO 1-6 in `src/main.cpp` (TODO 6 has two parts, 6A and 6B).
4. Build, Upload, open the Serial Monitor at 115200 baud.
5. Turn the potentiometer. Press Button 1 (sign), Button 2 (tamper test), Button 2 again (replay test).

## Expected Serial output
```
Found I2C device at 0x60
Secure element status: READY
ATECC608A serial: 0123A1B2C3D4E5F6EE

===== AUTHENTIC MESSAGE =====
Message: DEVICE=0123A1B2C3D4E5F6EE;SEQ=1;SENSOR=67
Signing result: SUCCESS
Signature verification: VALID

===== TAMPER TEST =====
Original signature on tampered data: INVALID
RESULT: TAMPER DETECTED

===== REPLAY TEST =====
Signature: VALID
Freshness: REJECT
RESULT: REPLAY DETECTED
```
Green LED = authentic message accepted. Red LED = attack detected.

## If you see ATECC608A NOT PROVISIONED
Your chip has not been set up by course staff yet. **Post on Ed (include the serial number printed on
Serial) or ask a TA. Do not provision or lock the chip yourself.** Locking is permanent and the kits are reused
every quarter. This program only reads the chip; it never changes it.

Other messages: `ATECC608A NOT DETECTED` = check the Qwiic cable (the I2C scan must list 0x60).
`SIGNING KEY UNAVAILABLE` = post on Ed with your serial number.

## Kit parts
ESP32, ATECC608A Qwiic breakout (I2C 0x60), SPI OLED, potentiometer (GPIO 34), Button 1 (GPIO 32),
Button 2 (GPIO 33), red LED (GPIO 2), green LED (GPIO 15). Library: `arduino-libraries/ArduinoECCX08`
(installed by PlatformIO). The helper functions are in `include/iot_crypto.h`.
