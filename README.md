# Color Sorting Belt 

An ESP32-based conveyor belt that detects objects, identifies their color with a camera, and sorts them with a servo. Two ESP32 boards talk over Wi-Fi: one controls the belt, the other does the vision. No OpenCV, no cloud, no external libraries.

![Color Sorting Belt illustration](images/project-illustration.svg)

## Table of contents

- [How it works](#how-it-works)
- [Features](#features)
- [Hardware](#hardware)
- [Wiring](#wiring)
- [Power](#power)
- [Software](#software)
- [Vision](#vision)
- [Communication protocol](#communication-protocol)
- [Configuration](#configuration)
- [Troubleshooting](#troubleshooting)
- [Repository structure](#repository-structure)
- [Future improvements](#future-improvements)
- [License](#license)

## How it works

```
 belt running ──► ultrasonic sensor sees an object ──► belt STOPS
                                                          │
 belt resumes ◄── servo returns home ◄── servo sorts ◄── controller asks camera: 'C'
                                                          │
                                           camera votes on color, replies R / G / B / U
```

1. The belt runs continuously.
2. An HC-SR04 ultrasonic sensor, mounted under the camera at the capture position, detects an object. The belt stops immediately.
3. The belt stays stopped while the controller asks the ESP32-CAM for the color over Wi-Fi.
4. The camera takes several frames, votes, and replies with one letter.
5. The controller moves the servo to the angle for that color, returns it home, and starts the belt again.

## Features

- Belt stops as soon as an object reaches the capture position and only restarts after sorting finishes.
- Color detection in HSV space (red, green, blue) with no vision library.
- Multi-frame voting (3 out of 5 frames) for stable results.
- Safe fallback: an unreadable or mixed-color object is reported as unknown (`U`).
- Controller creates its own Wi-Fi access point, so no router is needed.
- Calibration mode that prints live HSV values over serial.
- Separate battery banks for the motor and for the electronics, with a fuse and switch on each.

## Hardware

| Qty | Part | Role |
|-----|------|------|
| 1 | ESP32 dev board | Controller: belt, servo, ultrasonic, Wi-Fi access point and TCP server |
| 1 | ESP32-CAM (AI Thinker) | Vision: detects the color, Wi-Fi client |
| 1 | L298N motor driver | Drives the belt motor |
| 1 | DC motor | Belt drive |
| 1 | Servo motor | Sorting arm |
| 1 | HC-SR04 ultrasonic sensor | Detects an object at the capture position |
| 6 | Battery cells | 2 banks of 3 cells |
| 2 | Fuse + switch | One of each per bank |
| 2 | Buck converter | One per bank. Bank B's has USB outputs |
| 2 | Resistors: 1 kΩ and 2 kΩ | ECHO voltage divider |

## Wiring

Full diagram, pin table and notes: **[docs/hardware_wiring.html](docs/hardware_wiring.html)**
(open it in a browser, or enable GitHub Pages on the `docs/` folder).

![Wiring diagram](images/wiring-diagram.svg)

### Controller pin map

| ESP32 pin | Connects to | Notes |
|-----------|-------------|-------|
| `GPIO25` | L298N `ENA` | PWM speed. Remove the ENA jumper |
| `GPIO26` | L298N `IN1` | Direction |
| `GPIO27` | L298N `IN2` | Direction |
| `GPIO18` | Servo signal | 50 Hz PWM |
| `GPIO17` | HC-SR04 `TRIG` | |
| `GPIO16` | HC-SR04 `ECHO` | **Through a 1 kΩ / 2 kΩ voltage divider** |
| `GND` | Common ground | Shared with everything |

The ESP32-CAM has no wires other than power. It talks to the controller over Wi-Fi.

## Power

Two independent battery banks keep motor noise away from the electronics.

| Bank | Chain | Feeds |
|------|-------|-------|
| A (3 cells) | Cells → Fuse → Switch → Buck converter | L298N `12V` and `GND`. Motor power only |
| B (3 cells) | Cells → Fuse → Switch → Buck 5 V | USB 1 → ESP32 controller, USB 2 → ESP32-CAM, 5 V rail → servo and HC-SR04 |

> **Warning: do not connect the positive (+) of bank A to the positive (+) of bank B.**
> Only the grounds (-) are shared. Joining both positives can cause a large current between the banks and damage the cells.

Notes:

- The servo takes its power from bank B's 5 V, **not** from a PC USB port and not from the ESP32 pins. Its current spikes can reset the ESP32 otherwise.
- All grounds must meet at one point: both banks, L298N, ESP32, servo and HC-SR04.
- A buck converter can only lower voltage. Three cells give about 11.1 V (9 V empty, 12.6 V full), so a buck on bank A has to be set to roughly 9 V. The L298N then drops about 2 V.
- Do not power the servo or the ESP32 from the L298N `5V` pin.

## Software

### Requirements

- [Arduino IDE](https://www.arduino.cc/en/software) 2.x
- ESP32 board package **3.x** by Espressif (the controller uses the 3.x `ledcAttach` API)
- No extra libraries. Everything used (`WiFi`, `esp_camera`) ships with the ESP32 package

### Upload

**Controller**

1. Open `firmware/belt_controller/belt_controller.ino`.
2. Select your ESP32 dev board and upload.

**Camera**

1. Open `firmware/color_sorter_cam/color_sorter_cam.ino`.
2. Select the board **AI Thinker ESP32-CAM**.
3. Put the board in upload mode (GPIO0 to GND, then reset), upload, then remove the GPIO0 link and reset.

### First run

1. Power the controller. It starts the access point `Belt_ESP32`.
2. Power the ESP32-CAM. It joins the network and connects to `192.168.4.1:5000`.
3. The serial monitor (115200) on the controller shows `Camera connected`. Until then the belt stays stopped.

## Vision

The camera captures RGB565 frames at QQVGA (160 × 120) and looks only at a region of interest in the middle of the image:

| Setting | Value |
|---------|-------|
| Region of interest | x = 40, y = 20, 80 × 80 pixels |
| Minimum area | 300 pixels |
| Voting | 3 matching frames out of 5 |

Each pixel is converted to HSV (hue 0–179, saturation and value 0–255) and classified:

| Color | Hue | Saturation | Value |
|-------|-----|------------|-------|
| Red | ≤ 10 or ≥ 170 | ≥ 100 | ≥ 80 |
| Green | 35 – 85 | ≥ 80 | ≥ 80 |
| Blue | 90 – 130 | ≥ 80 | ≥ 80 |

The color with the most matching pixels wins. If two colors each cover the minimum area, or something is visible but matches no color, the result is `UNKNOWN`. The onboard flash LED stays on for consistent lighting.

### Calibration

Set `#define CALIB_MODE 1` in the camera sketch and upload. It prints the detected color, position, area and the HSV of the center pixel every 300 ms without waiting for Wi-Fi. Place your objects under the camera and adjust the thresholds in `detectColor()` to match your lighting. Set it back to `0` when done.

## Communication protocol

Plain text over TCP, port `5000`.

| Direction | Message | Meaning |
|-----------|---------|---------|
| Controller → Camera | `C` | Detect the color now |
| Camera → Controller | `R` | Red |
| Camera → Controller | `G` | Green |
| Camera → Controller | `B` | Blue |
| Camera → Controller | `U` | Unknown, mixed, or nothing recognized |

The controller waits up to 2.5 seconds for a reply and treats silence as `U`.

| Network setting | Value |
|-----------------|-------|
| SSID | `Belt_ESP32` |
| Password | `12345678` |
| Controller IP | `192.168.4.1` |

Change the default password before using this anywhere other than your desk.

## Configuration

All settings are `#define`s at the top of `belt_controller.ino`:

| Setting | Default | Meaning |
|---------|---------|---------|
| `BELT_SPEED` | 180 | Belt PWM, 0–255 |
| `DETECT_CM` | 8.0 | Distance below which an object is detected |
| `DETECT_HITS` | 2 | Consecutive readings needed to confirm |
| `SETTLE_MS` | 400 | Pause before capture so the object is still |
| `CAM_TIMEOUT_MS` | 2500 | Max wait for the camera reply |
| `PUSH_AFTER_MS` | 900 | How long the servo stays in the sort position |
| `CLEAR_MS` | 1500 | Sensor is ignored this long after restart so the same object is not counted twice |
| `ANGLE_RED` / `ANGLE_GREEN` / `ANGLE_BLUE` / `ANGLE_UNK` | 30 / 90 / 150 / 90 | Servo angle per color |
| `ANGLE_HOME` | 90 | Servo resting angle |

## Troubleshooting

| Symptom | Likely cause |
|---------|--------------|
| Belt never moves | Camera not connected yet (belt stays stopped), or bank A switch or fuse is off |
| Belt runs the wrong way | Swap the motor wires on `OUT1` / `OUT2` |
| ESP32 resets when the servo moves | Servo is powered from the wrong supply, or the grounds are not shared |
| Object is never detected | `ECHO` divider wiring, `DETECT_CM` too low, or sensor aimed wrong |
| Same object sorted twice | Increase `CLEAR_MS` |
| Wrong colors | Recalibrate with `CALIB_MODE`, and keep lighting constant |
| Camera init fails | Weak 5 V supply or loose camera ribbon |
| Camera can't connect | SSID or password mismatch, or the controller is not powered first |

## Repository structure

```
color-sorting-belt/
├── README.md
├── firmware/
│   ├── belt_controller/
│   │   └── belt_controller.ino      # ESP32 controller (belt, servo, sensor, Wi-Fi AP)
│   └── color_sorter_cam/
│       └── color_sorter_cam.ino     # ESP32-CAM (color detection, Wi-Fi client)
├── docs/
│   ├── hardware_wiring.html         # Wiring diagram and pin tables
│   └── index.html                   # Project overview page (GitHub Pages)
└── images/                          # Illustrations used in this README
```

## Future improvements

- Sort more colors, or add a yellow/orange class.
- Count sorted objects per color and show it on a small display.
- Add a web page on the controller to tune thresholds without re-uploading.
- Use a limit or IR sensor in addition to the ultrasonic one.

## License

Add a license file (for example MIT) before publishing, and put your name and year here.
