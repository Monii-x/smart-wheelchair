/*
  Smart Wheelchair - Headset Unit Firmware
  -------------------------------------------
  Board: Arduino Nano (worn in a headband, battery powered)
  Sensor: MPU6050 IMU (accelerometer + gyroscope), I2C
  Radio: HC-05 Bluetooth module, paired with the chair's controller

  Reads head tilt from the IMU and converts it into movement commands
  for the mecanum chair:
    'F' forward (nod down)      'B' backward (tilt up)
    'Q' rotate left / CCW (tilt head left)
    'E' rotate right / CW (tilt head right)
    'S' stop (head roughly level)

  The headband intentionally does not send strafe commands ('L'/'R' on
  the main controller) - tilting your head sideways to mean "slide
  sideways without turning" isn't an intuitive gesture, whereas tilting
  your head to mean "turn" is. Strafing is available in Joystick and
  App mode instead.

  This unit only needs to run while the chair's mode switch is set to
  HEADSET - the main controller ignores these commands otherwise, but
  the headband still transmits continuously so switching modes is
  instant with no re-pairing step.

  Library: MPU6050 by Electronic Cats / jrowberg i2cdevlib
    (Arduino IDE: Sketch > Include Library > Manage Libraries > "MPU6050")
*/

#include <Wire.h>
#include <MPU6050.h>

MPU6050 mpu;

// ---- Calibration ----
float neutralPitch = 0;
float neutralRoll = 0;

// ---- Tuning ----
const float PITCH_THRESHOLD = 12.0;   // degrees, forward/backward nod
const float ROLL_THRESHOLD  = 12.0;   // degrees, left/right tilt (rotate)
const unsigned long SEND_INTERVAL_MS = 150; // rate-limit repeated commands

char lastCommandSent = 'S';
unsigned long lastSendTime = 0;

void setup() {
  Serial.begin(9600);   // to HC-05, paired with the wheelchair controller
  Wire.begin();

  mpu.initialize();
  if (!mpu.testConnection()) {
    pinMode(LED_BUILTIN, OUTPUT);
    while (true) {
      digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
      delay(200);
    }
  }

  calibrate();
}

void loop() {
  float pitch, roll;
  readTiltAngles(pitch, roll);

  float relativePitch = pitch - neutralPitch;
  float relativeRoll = roll - neutralRoll;

  char command = classifyCommand(relativePitch, relativeRoll);
  sendCommandRateLimited(command);

  delay(20); // ~50Hz sampling
}

// Record the wearer's neutral head position so tilts are relative,
// not tied to an absolute IMU orientation (which varies headband to headband).
void calibrate() {
  const int samples = 50;
  float pitchSum = 0, rollSum = 0;

  for (int i = 0; i < samples; i++) {
    float pitch, roll;
    readTiltAngles(pitch, roll);
    pitchSum += pitch;
    rollSum += roll;
    delay(20);
  }

  neutralPitch = pitchSum / samples;
  neutralRoll = rollSum / samples;
}

void readTiltAngles(float &pitch, float &roll) {
  int16_t ax, ay, az;
  mpu.getAcceleration(&ax, &ay, &az);

  float axg = ax / 16384.0;
  float ayg = ay / 16384.0;
  float azg = az / 16384.0;

  pitch = atan2(ayg, sqrt(axg * axg + azg * azg)) * 180.0 / PI;
  roll  = atan2(-axg, azg) * 180.0 / PI;
}

char classifyCommand(float pitch, float roll) {
  // Pitch (nod) takes priority over roll (tilt) so a forward nod while
  // slightly tilted sideways doesn't get misread as a rotate command.
  if (pitch > PITCH_THRESHOLD) return 'F';
  if (pitch < -PITCH_THRESHOLD) return 'B';
  if (roll > ROLL_THRESHOLD) return 'E';   // tilt right -> rotate CW
  if (roll < -ROLL_THRESHOLD) return 'Q';  // tilt left  -> rotate CCW
  return 'S';
}

void sendCommandRateLimited(char command) {
  unsigned long now = millis();
  if (command == lastCommandSent && now - lastSendTime < SEND_INTERVAL_MS) {
    return;
  }
  Serial.write(command);
  lastCommandSent = command;
  lastSendTime = now;
}
