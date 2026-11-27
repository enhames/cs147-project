# Activity 5: Client-server classroom poll over HTTP

Your ESP32 is an HTTP **client**. It joins the classroom Wi-Fi, reads the potentiometer
(0-100 %), and POSTs your team's answer to the class poll **server** when you press Button 1.
The dashboard at the front of the room updates live.

1. Open this folder in VS Code with PlatformIO.
2. Edit `include/secrets.h` with the network name, password and server address shown on screen,
   and your team number.
3. Complete TODOs 1-6 in `src/main.cpp`.
4. Build, upload, and open the Serial Monitor at 115200 baud.
5. Turn the knob, press Button 1, and watch the class dashboard.

Wiring: nothing new. Potentiometer wiper on GPIO34, Button 1 on GPIO32 (to GND), SPI OLED (Stage 1).
