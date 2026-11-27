# Activity 6: LoRa Emergency Beacon (starter)

Your kit sends one short text packet over LoRa each time you press Button 1. There is no Wi-Fi and no
router: radio to radio. The receiver at the front of the room shows your packet with its RSSI (signal
strength) and SNR (signal quality).

## Build and run
1. Attach the LoRa antenna before you power the kit. Never transmit without it.
2. Open this folder in VS Code with PlatformIO.
3. In `src/main.cpp`, change `TEAM_ID = "00"` to your two-digit team number (for example `"07"`).
4. Do not change `LORA_FREQUENCY_HZ` (915 MHz, the US band). The receiver listens on the same frequency.
5. Complete TODO 1-4 in `src/main.cpp`.
6. Build, Upload, then open the Serial Monitor at 115200 baud.
7. Turn the potentiometer, press Button 1 once, and check that your team appears on the receiver.

## Expected Serial output
```
----- LoRa Beacon -----
Packet: TEAM=07;SEQ=1;SENSOR=62
Payload size: 23 bytes
Transmission: SUCCESS
```
The OLED shows your team, sequence number, sensor value and packet size.

## What to show
Your packet on the receiver, and your Round A / Round B RSSI and SNR values (see the handout on Canvas).

## Kit parts
ESP32, LoRa RFM95W (SX1276) with antenna (CS 14, RST 26, DIO0 25), SPI OLED, potentiometer (GPIO 34),
Button 1 (GPIO 32). The OLED and the radio share the SPI bus (SCK 18, MISO 19, MOSI 23).
Libraries: `sandeepmistry/LoRa`, Adafruit SSD1306 and GFX (installed by PlatformIO from `platformio.ini`).
