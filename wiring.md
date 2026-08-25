# Wiring Guide

## Components
- Arduino Mega (main chair controller — needs more I/O than an Uno for
  4 independent motors + mode switch + joystick + obstacle sensor)
- Arduino Nano (headband unit, battery powered)
- 2x L298N dual H-bridge motor drivers (one channel per mecanum wheel)
- 4x mecanum wheels + DC gear motors (front-left, front-right,
  back-left, back-right)
- Analog joystick module (2-axis) + 2 push buttons (rotate CCW/CW) +
  1 push button (emergency stop)
- 3-position rotary switch (Joystick / Headset / App mode select)
- HC-SR04 ultrasonic distance sensor + piezo buzzer (obstacle alert)
- MPU6050 IMU (in the headband unit)
- 2x HC-05 Bluetooth modules (one on the chair, one on the headband;
  the mobile app connects directly to the chair's module)
- 12V battery pack (motor supply) + 5V regulated supply for logic

---

## Main Controller (Arduino Mega)

### Motor Drivers (2x L298N — one channel per wheel)
| Wheel | PWM (speed) | Direction Pin 1 | Direction Pin 2 |
|---|---|---|---|
| Front-Left (FL) | D2 | D30 | D31 |
| Front-Right (FR) | D3 | D32 | D33 |
| Back-Left (BL) | D4 | D34 | D35 |
| Back-Right (BR) | D5 | D36 | D37 |

Driver #1 handles FL + FR, Driver #2 handles BL + BR. All four drivers
share a common ground with the Arduino and the 12V motor supply.

### Joystick + Rotation Buttons
| Input | Arduino Pin | Purpose |
|---|---|---|
| Joystick VRx | A0 | Strafe (left/right) |
| Joystick VRy | A1 | Forward/backward |
| Rotate CCW button | D6 | Spin left in place |
| Rotate CW button | D7 | Spin right in place |
| Emergency stop button | D8 | Cuts all motion, any mode |

A single 2-axis joystick can express forward/back and strafe at once,
but not rotation too — that's why rotation gets its own two buttons
rather than trying to cram a 3rd degree of freedom onto one stick.

### Mode Switch (3-position rotary)
Each position connects its pin to GND; the others float HIGH via
internal pull-ups. Defaults to JOYSTICK mode if nothing is grounded
(safest position — no remote control without an explicit selection).

| Switch Position | Arduino Pin |
|---|---|
| Joystick | D9 |
| Headset | D10 |
| App | D11 |

### Obstacle Sensor (HC-SR04) + Buzzer
| Sensor Pin | Arduino Pin |
|---|---|
| Trig | D12 |
| Echo | D13 |
| Buzzer + | A2 |

Mount the sensor facing forward on the chair's front frame, roughly
knee height.

### HC-05 Bluetooth (shared serial line for headset + app)
| HC-05 Pin | Arduino Pin |
|---|---|
| TXD | RX0 (D0) via voltage divider (5V→3.3V) |
| RXD | TX0 (D1) |
| VCC | 5V |
| GND | GND |

---

## Headband Unit (Arduino Nano)

### MPU6050 IMU (I2C)
| MPU6050 Pin | Nano Pin |
|---|---|
| SDA | A4 |
| SCL | A5 |
| VCC | 3.3V |
| GND | GND |

### HC-05 Bluetooth
| HC-05 Pin | Nano Pin |
|---|---|
| TXD | RX |
| RXD | TX |
| VCC | 5V (or 3.3V regulator, check module) |
| GND | GND |

Pair this HC-05 with the main chair's HC-05 as a fixed serial link
(SPP profile) so the headband transmits directly to the chair without
needing a phone or laptop in between.

Power the Nano + IMU + HC-05 from a small rechargeable LiPo cell
mounted in the headband housing.

---

## Power
- Motors and both L298N drivers run from the 12V battery pack directly.
- Main controller logic is powered from the same pack through a 5V
  regulator, **not** directly from 12V.
- Always share a common ground between the battery, both L298N drivers,
  and the Arduino.
- The headband unit has its own independent battery — it is not
  electrically connected to the chair, only linked wirelessly via Bluetooth.

## Wheel orientation

Mecanum wheels only work correctly if the roller angles are mirrored
correctly across the chair:

```
   FL ◤          ◥ FR
      \          /
       \        /
       /        \
      /          \
   BL ◢          ◣ BR
```

If the chair drives correctly forward/backward but strafing spins it
instead of sliding it sideways, one side's wheels are mounted as
mirror images of what they should be — swap that side's wheel pair.
