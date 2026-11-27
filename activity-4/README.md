# Activity 4: The Observe-Decide-Act loop

The potentiometer (Observe) sets the servo angle (Act) through a mapping in your code (Decide).

1. Open this folder in VS Code with PlatformIO.
2. Complete TODOs 1-5 in `src/main.cpp`.
3. Build, upload, and open the Serial Monitor at 115200 baud.
4. Turn the knob slowly: the servo should follow it.

Wiring (Stage 3 of the kit build): servo signal (orange) on GPIO13, red to the 5 V rail fed from VIN,
brown/black to GND, and a 470 uF capacitor across the rail (stripe to GND).
