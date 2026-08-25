/*
  Smart Wheelchair - Main Controller Firmware
  ---------------------------------------------
  Board: Arduino Mega (needs more I/O than an Uno provides - 4 independent
         motors + mode switch + joystick + obstacle sensor)
  Drive: 4x mecanum wheels (omnidirectional), one motor per wheel,
         driven by 2x L298N dual H-bridge drivers.
  Layout: FL/FR/BL/BR = front-left, front-right, back-left, back-right.

  Because the wheels are mecanum, the chair can move forward/backward,
  strafe sideways, rotate in place, or any combination (diagonal
  movement) by mixing the 4 wheel speeds - see driveMecanum() below.

  Control modes (selected by a physical 3-position rotary switch):
    JOYSTICK - joystick X/Y map directly to strafe/forward (holonomic),
               two buttons handle in-place rotation.
    HEADSET  - commands come over Bluetooth (HC-05) from the IMU
               headband unit (see /headset_unit). Pitch = forward/back,
               roll = rotate (the headband does not attempt strafe -
               tilting your head sideways to strafe isn't intuitive,
               so rotation is used for the "turn" gesture instead).
    APP      - commands come over Bluetooth from the mobile app's AI
               voice backend (see /mobile_app), supporting the full
               command set including strafe.

  Only one mode is active at a time - the switch is a hard safety
  cutoff, so a headset glitch or dropped app connection can never move
  the chair while a caregiver has manually selected joystick mode.

  Obstacle detection always runs regardless of mode: an ultrasonic
  sensor watches the direction of travel and stops the chair with an
  audible buzzer alert if something is too close (alert only - it does
  not attempt to steer around obstacles automatically).

  Serial command protocol (1 byte per command), used in HEADSET/APP mode:
    'F' = forward        'B' = backward
    'L' = strafe left    'R' = strafe right
    'Q' = rotate left (CCW)   'E' = rotate right (CW)
    'S' = stop
    "V<0-255>" sets cruising speed, e.g. "V180"
*/

#include <Arduino.h>

// ---- Motor pins: 2x L298N, one channel per wheel ----
// Driver 1: Front-Left + Front-Right   Driver 2: Back-Left + Back-Right
const int FL_PWM = 2, FL_IN1 = 30, FL_IN2 = 31;
const int FR_PWM = 3, FR_IN1 = 32, FR_IN2 = 33;
const int BL_PWM = 4, BL_IN1 = 34, BL_IN2 = 35;
const int BR_PWM = 5, BR_IN1 = 36, BR_IN2 = 37;

// ---- Joystick pins ----
const int JOY_X = A0;        // strafe axis
const int JOY_Y = A1;        // forward/backward axis
const int ROTATE_CCW_BTN = 6;
const int ROTATE_CW_BTN = 7;
const int JOY_ESTOP_BTN = 8; // emergency stop

// ---- Mode switch pins (3-position rotary switch) ----
const int MODE_PIN_JOYSTICK = 9;
const int MODE_PIN_HEADSET  = 10;
const int MODE_PIN_APP      = 11;

// ---- Ultrasonic obstacle sensor (HC-SR04) ----
const int TRIG_PIN = 12;
const int ECHO_PIN = 13;
const int BUZZER_PIN = A2;
const int OBSTACLE_THRESHOLD_CM = 25;

// ---- Tuning ----
const int JOY_CENTER = 512;
const int JOY_DEADZONE = 60;
const unsigned long WATCHDOG_TIMEOUT_MS = 500;
const unsigned long OBSTACLE_CHECK_INTERVAL_MS = 100;

int currentSpeed = 180;   // 0-255, magnitude used for discrete serial commands
unsigned long lastCommandTime = 0;
unsigned long lastObstacleCheck = 0;
bool obstacleBlocking = false;
bool movingForward = false; // tracks whether the obstacle check should apply

enum ControlMode { MODE_JOYSTICK, MODE_HEADSET, MODE_APP };
ControlMode currentMode = MODE_JOYSTICK;

void setup() {
  Serial.begin(9600); // shared with HC-05 (headset unit or mobile app, per mode)

  int motorPins[] = { FL_PWM, FL_IN1, FL_IN2, FR_PWM, FR_IN1, FR_IN2,
                       BL_PWM, BL_IN1, BL_IN2, BR_PWM, BR_IN1, BR_IN2 };
  for (int i = 0; i < 12; i++) pinMode(motorPins[i], OUTPUT);

  pinMode(ROTATE_CCW_BTN, INPUT_PULLUP);
  pinMode(ROTATE_CW_BTN, INPUT_PULLUP);
  pinMode(JOY_ESTOP_BTN, INPUT_PULLUP);

  pinMode(MODE_PIN_JOYSTICK, INPUT_PULLUP);
  pinMode(MODE_PIN_HEADSET, INPUT_PULLUP);
  pinMode(MODE_PIN_APP, INPUT_PULLUP);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  stopMotors();
  Serial.println("Smart Wheelchair controller ready (mecanum drive).");
}

void loop() {
  currentMode = readModeSwitch();
  checkObstacle();

  if (digitalRead(JOY_ESTOP_BTN) == LOW) {
    stopMotors();
    return;
  }

  if (obstacleBlocking && movingForward) {
    stopMotors();
    return; // refuse to keep moving forward until the obstacle clears
  }

  switch (currentMode) {
    case MODE_JOYSTICK:
      handleJoystick();
      break;
    case MODE_HEADSET:
    case MODE_APP:
      handleSerialCommands();
      checkWatchdog();
      break;
  }
}

ControlMode readModeSwitch() {
  if (digitalRead(MODE_PIN_HEADSET) == LOW) return MODE_HEADSET;
  if (digitalRead(MODE_PIN_APP) == LOW) return MODE_APP;
  return MODE_JOYSTICK; // default / safest position
}

// Holonomic joystick control: X = strafe, Y = forward/back, two buttons
// handle in-place rotation (a single 2-axis joystick can't express all
// 3 degrees of freedom at once, so rotation is a separate control).
void handleJoystick() {
  int xVal = analogRead(JOY_X) - JOY_CENTER;
  int yVal = analogRead(JOY_Y) - JOY_CENTER;

  int vx = (abs(xVal) > JOY_DEADZONE) ? map(xVal, -512, 512, -255, 255) : 0;
  int vy = (abs(yVal) > JOY_DEADZONE) ? map(yVal, -512, 512, -255, 255) : 0;
  int omega = 0;

  if (digitalRead(ROTATE_CCW_BTN) == LOW) omega = -currentSpeed;
  else if (digitalRead(ROTATE_CW_BTN) == LOW) omega = currentSpeed;

  if (vy > 0 && obstacleBlocking) vy = 0; // block forward only

  movingForward = (vy > 0);
  lastCommandTime = millis();
  driveMecanum(vx, vy, omega);
}

void handleSerialCommands() {
  if (!Serial.available()) return;

  char cmd = Serial.read();
  lastCommandTime = millis();

  switch (cmd) {
    case 'F':
      if (!obstacleBlocking) { driveMecanum(0, currentSpeed, 0); movingForward = true; }
      break;
    case 'B': driveMecanum(0, -currentSpeed, 0); movingForward = false; break;
    case 'L': driveMecanum(-currentSpeed, 0, 0); movingForward = false; break; // strafe left
    case 'R': driveMecanum(currentSpeed, 0, 0); movingForward = false; break;  // strafe right
    case 'Q': driveMecanum(0, 0, -currentSpeed); movingForward = false; break; // rotate CCW
    case 'E': driveMecanum(0, 0, currentSpeed); movingForward = false; break;  // rotate CW
    case 'S': stopMotors(); break;
    case 'V': {
      int newSpeed = Serial.parseInt();
      if (newSpeed >= 0 && newSpeed <= 255) currentSpeed = newSpeed;
      break;
    }
    default:
      break;
  }
}

void checkWatchdog() {
  if (millis() - lastCommandTime > WATCHDOG_TIMEOUT_MS) {
    stopMotors();
  }
}

void checkObstacle() {
  if (millis() - lastObstacleCheck < OBSTACLE_CHECK_INTERVAL_MS) return;
  lastObstacleCheck = millis();

  long distanceCm = measureDistanceCm();

  if (distanceCm > 0 && distanceCm < OBSTACLE_THRESHOLD_CM) {
    obstacleBlocking = true;
    digitalWrite(BUZZER_PIN, HIGH);
  } else {
    obstacleBlocking = false;
    digitalWrite(BUZZER_PIN, LOW);
  }
}

long measureDistanceCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 20000);
  if (duration == 0) return -1;

  return duration * 0.0343 / 2;
}

// ---- Mecanum kinematics ----
// Standard mecanum mixing (X-configuration rollers):
//   FL =  vy + vx + omega      FR =  vy - vx - omega
//   BL =  vy - vx + omega      BR =  vy + vx - omega
// vx: strafe speed (+right)   vy: forward speed (+forward)
// omega: rotation speed (+clockwise)
void driveMecanum(int vx, int vy, int omega) {
  int flSpeed = vy + vx + omega;
  int frSpeed = vy - vx - omega;
  int blSpeed = vy - vx + omega;
  int brSpeed = vy + vx - omega;

  setMotor(FL_PWM, FL_IN1, FL_IN2, clampSpeed(flSpeed));
  setMotor(FR_PWM, FR_IN1, FR_IN2, clampSpeed(frSpeed));
  setMotor(BL_PWM, BL_IN1, BL_IN2, clampSpeed(blSpeed));
  setMotor(BR_PWM, BR_IN1, BR_IN2, clampSpeed(brSpeed));
}

int clampSpeed(int s) {
  if (s > 255) return 255;
  if (s < -255) return -255;
  return s;
}

// speed: -255..255. Sign sets direction, magnitude sets PWM duty cycle.
void setMotor(int pwmPin, int in1, int in2, int speed) {
  if (speed > 0) {
    digitalWrite(in1, HIGH);
    digitalWrite(in2, LOW);
  } else if (speed < 0) {
    digitalWrite(in1, LOW);
    digitalWrite(in2, HIGH);
  } else {
    digitalWrite(in1, LOW);
    digitalWrite(in2, LOW);
  }
  analogWrite(pwmPin, abs(speed));
}

void stopMotors() {
  driveMecanum(0, 0, 0);
}
