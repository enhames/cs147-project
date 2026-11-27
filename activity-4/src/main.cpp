#include <Arduino.h>
#include "iot_common.h"
#include "iot_display.h"

// Activity 4: Observe-Decide-Act. The potentiometer steers the servo.
//
// A hobby servo expects one pulse every 20 ms (50 Hz). The pulse WIDTH sets the angle:
// about 0.6 ms at one end, 1.5 ms in the middle, 2.4 ms at the other end.
constexpr int SERVO_CH       = 2;      // LEDC channel. Channel 0 is used by tone() (buzzer).
constexpr int SERVO_HZ       = 50;     // 50 Hz = one pulse every 20 ms
constexpr int SERVO_RES_BITS = 16;     // 16-bit duty: 0..65535 per period
constexpr int SERVO_MIN_US   = 600;    // pulse width at one end of travel
constexpr int SERVO_MAX_US   = 2400;   // pulse width at the other end

// Convert a pulse width in microseconds into an LEDC duty value.
// One period is 20,000 us and holds 65,536 counts, so 1 us = 65536 / 20000 counts.
uint32_t usToDuty(int us) {
  return (uint32_t)us * 65536 / 20000;
}

void setup() {
  iotStartSerial("Activity 4: Observe-Decide-Act");
  iotInitSPI();
  iotInitDisplay();

  // TODO 1: Configure the potentiometer pin (IoTPins::POT_ADC) as an INPUT.
  pinMode(IoTPins::POT_ADC, INPUT);

  // TODO 2: Set up the servo PWM signal on LEDC channel SERVO_CH:
  //   - ledcSetup(channel, frequency, resolution_bits)  -> 50 Hz, 16 bits
  //   - ledcAttachPin(pin, channel)                     -> IoTPins::SERVO_PWM
  ledcSetup(SERVO_CH, SERVO_HZ, SERVO_RES_BITS);
  ledcAttachPin(IoTPins::SERVO_PWM, SERVO_CH);
}

void loop() {
  static uint32_t last = 0;

  if (iotEvery(100, last)) {        // run the loop every 100 ms

    // TODO 3: OBSERVE. Read the potentiometer (0..4095) with analogRead().
    int raw = analogRead(IoTPins::POT_ADC);

    // TODO 4: DECIDE. Map raw (0..4095) to a pulse width between SERVO_MIN_US and
    //         SERVO_MAX_US with map(), then convert it with usToDuty().
    int pulseUs = map(raw, 0, 4095, SERVO_MIN_US, SERVO_MAX_US);
    uint32_t duty = usToDuty(pulseUs);

    // TODO 5: ACT. Send the duty to the servo channel with ledcWrite(SERVO_CH, duty).
    ledcWrite(SERVO_CH, duty);

    Serial.print("Pot "); Serial.print(raw);
    Serial.print(" -> "); Serial.print(pulseUs);
    Serial.print(" us -> duty "); Serial.println(duty);

    int angle = map(pulseUs, SERVO_MIN_US, SERVO_MAX_US, 0, 180);

    iotDisplayLines("Observe-Decide-Act", "Pot:   " + String(raw),
                      "Pulse: " + String(pulseUs) + " us", "Angle: ~" + String(angle) + " deg");
  }

  // EXTENSION (optional): add a dead band. Only call ledcWrite() when the new pulse
  // differs from the last one you sent by more than 20 us. Does the servo stop
  // buzzing when you let go of the knob?
}