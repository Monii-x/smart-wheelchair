# Smart Wheelchair

An AI-powered, IoT-based **omnidirectional** robotic wheelchair, built for
users with different physical disabilities. It runs on 4 mecanum wheels,
so it can move forward/backward, strafe sideways, rotate in place, or
combine all three for diagonal movement — useful for navigating tight
indoor spaces where a normal wheelchair would need to do a multi-point turn.

A physical rotary switch lets the user (or a caregiver) select between
three independent control methods:

- **Joystick** — direct wired manual control. The stick maps to
  strafe/forward, with two buttons for in-place rotation.
- **Headset** — a wearable IMU headband detects head tilt (nod =
  forward/back, side-tilt = rotate) for users who cannot operate a joystick.
- **Mobile App** — an AI-powered app with voice commands, supporting the
  full movement set including sideways strafing.

Regardless of which mode is active, an ultrasonic sensor continuously
watches for obstacles in the chair's path and stops the chair with an
audible alert if something gets too close.

This was my Best Graduation Project (Electrical Engineering, American
University of the Middle East, Kuwait).

## How it works

```
┌───────────────────┐        ┌──────────────────────┐
│   Headband Unit    │        │   Mobile App          │
│  (Arduino Nano +   │        │  + AI voice backend    │
│   MPU6050 IMU)      │        │  (voice_control_       │
│  → Bluetooth (HC-05)│        │   server.py)           │
│  fwd/back + rotate  │        │  fwd/back/strafe/rotate│
└─────────┬───────────┘        └───────────┬────────────┘
          │        serial commands over Bluetooth          │
          └──────────────────┬───────────────────────────┘
                              ▼
                ┌──────────────────────────────┐
                │   3-Position Mode Switch      │
                │   Joystick / Headset / App    │
                └───────────────┬────────────────┘
                                ▼
                ┌───────────────────────────────┐
                │  wheelchair_controller.ino     │
                │  (Arduino Mega + 2x L298N)     │
                │  - mecanum wheel mixing        │
                │  - ultrasonic obstacle alert   │
                │  - watchdog auto-stop          │
                └───────────────┬─────────────────┘
                                ▼
              4x Independent Mecanum Wheel Motors
              (Front-Left, Front-Right, Back-Left, Back-Right)
```

The mode switch is a hard safety cutoff: whichever position it's in is
the *only* input source the firmware will act on, so a stray Bluetooth
command from the headset or app can never move the chair while a
caregiver has it set to manual joystick control.

## Repository structure

```
smart-wheelchair/
├── firmware/
│   └── wheelchair_controller.ino   # Main chair: mecanum drive, mode switch, obstacle sensor
├── headset_unit/
│   └── headband_controller.ino     # Wearable IMU headband → Bluetooth commands
├── mobile_app/
│   └── voice_control_server.py     # AI voice-command backend for the mobile app
├── docs/
│   └── wiring.md                   # Full wiring diagrams and pinouts
├── requirements.txt
└── README.md
```

## Getting started

### 1. Main chair firmware
Flash `firmware/wheelchair_controller.ino` to the chair's Arduino Mega.
Wire the 4 mecanum motors (via 2x L298N), joystick, mode switch, and
ultrasonic sensor per `docs/wiring.md`.

### 2. Headband unit
Flash `headset_unit/headband_controller.ino` to the Arduino Nano in the
headband. It calibrates to the wearer's neutral head position on power-up,
then streams forward/backward/rotate commands over Bluetooth whenever the
chair's mode switch is set to Headset.

### 3. Mobile app voice backend
```bash
pip install -r requirements.txt
python mobile_app/voice_control_server.py --port /dev/ttyUSB0
```
The app records a short voice clip and posts it to `/voice-command`,
which transcribes it, matches it to a movement intent (forward, stop,
"turn left" for rotation, "slide left" for a sideways strafe, etc.),
and forwards the command to the chair — active only when the mode
switch is set to App.

## Serial command protocol

Shared by the headset unit and the mobile app backend when sending to the
main controller:

| Command | Meaning |
|---|---|
| `F` | Move forward |
| `B` | Move backward |
| `L` | Strafe left (slide sideways, no rotation) |
| `R` | Strafe right |
| `Q` | Rotate left (CCW, in place) |
| `E` | Rotate right (CW, in place) |
| `S` | Stop |
| `V<0-255>` | Set cruising speed, e.g. `V180` |

The headband only ever sends `F`, `B`, `Q`, `E` — sideways strafing
doesn't map to an intuitive head gesture, so it's only exposed through
the joystick (direct 2-axis control) and the app (explicit voice phrases).

## Mecanum drive kinematics

Each wheel's speed is a mix of the desired forward, strafe, and rotation
speeds:

```
FL =  forward + strafe + rotate
FR =  forward - strafe - rotate
BL =  forward - strafe + rotate
BR =  forward + strafe - rotate
```

This is what lets 4 independently driven wheels — with rollers mounted
at 45° — produce true omnidirectional movement instead of just
forward/back/turn.

## Safety features

- **Mode switch as hard cutoff:** only one control source can move the
  chair at a time — selected physically, not by software arbitration.
- **Obstacle detection:** ultrasonic sensor stops forward motion and
  sounds a buzzer if an obstacle is within range, in any mode.
- **Watchdog timeout:** in Headset/App mode, the chair auto-stops if no
  command is received for 500ms (dropped Bluetooth connection, etc.).
- **Emergency stop button**, active in every mode.

## Tech stack

`C++ (Arduino)` · `Python` · `Flask` · `SpeechRecognition` · `PySerial` ·
`MPU6050 IMU` · `HC-SR04 Ultrasonic Sensor` · `L298N Motor Driver` ·
`Mecanum/Omni Wheels` · `Bluetooth (HC-05)`

## Author

Mona Mohsen Alajmi — Electrical Engineering, American University of the
Middle East, Kuwait
[LinkedIn](https://www.linkedin.com/in/mona-a-677742387)
