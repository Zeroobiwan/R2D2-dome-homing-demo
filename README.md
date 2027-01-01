# Dome Homing and Position Test

This PlatformIO project is a beginner-friendly test firmware for an R2-D2-style rotating dome. It runs on a Seeed Studio XIAO ESP32-C6 and controls a SyRen motor driver while reading the dome position from two reflective sensors.

# You NEED some experience with ESP32 and programming. It's not a plug-and-play project; you have to make some changes to the code depending on how you want to use it.
# You NEED to make your own topRing with mounts for the lazy susan you use and the sensors. There are differences in dimensions!

The firmware:

1. Starts by rotating the dome slowly until the magnetic home switch detects the magnet.
2. Resets the encoder position to 0 degrees.
3. Moves to a target angle.
4. Waits 5 to 15 seconds after reaching the target.
5. Chooses a random new angle and rotation direction.
6. Repeats this process.

The software reports position and sensor values over USB Serial every 100 ms.

## Hardware required

- Seeed Studio XIAO ESP32-C6 -> You don't need this exact ESP32, every ESP32 should work. 
- USB-C data cable
- SyRen 10 or compatible SyRen motor driver
- One 12 V or otherwise appropriate dome drive motor
- Separate motor power supply suitable for the SyRen and motor
- One two-channel quadrature encoder made from reflective sensors, or a suitable QTR-RC sensor arrangement
- Normally open magnetic switch for the home position, such as a reed switch or magnetic Hall switch
- Wires, power connectors, fuse, and emergency-stop switch
- Optional oscilloscope or logic analyzer for debugging

Used in this project:
- two Pololu QTR-HD-01RC
- one Festo SME-8-K5-LED-24 175404 magnetic switch
- one 6mm magnet
I ordered the Pololu sensors, I had the Festo switch from an old machine, there are cheaper alternatives!  

Do not power the motor or motor driver from the XIAO ESP32-C6.

## How the sensors work

The dome has a pattern of dark and light reflective areas. The two QTR-RC inputs read that pattern:

- Input A on GPIO0
- Input B on GPIO1

The two inputs form a quadrature encoder:

```text
Dark/light pattern -> Sensor A -> GPIO0
                   -> Sensor B -> GPIO1
                          |
                          v
               ESP32 counts transitions
                          |
                          v
                 Position in degrees
```

The firmware contains 128 encoder counts per full dome revolution:

```text
128 counts = 360 degrees
1 count    = 2.8125 degrees
```

The current black and white calibration ranges are:

| Color | Range |
|---|---:|
| Black | 500-1000 us |
| White | 10-300 us |

These values are only starting values. Surface color, distance, lighting, and the type of QTR sensor can change the measured time. Adjust `BLACK_RANGES` and `WHITE_RANGES` in `src/main.cpp` if needed.


Precise mounting dimensions for the 2 sensors

• Mounting radius (track centerline): Position both sensors exactly at a radius of R = 196.5 mm (the midpoint between 381 mm and 405 mm).
• Sensor spacing (chord length, center-to-center):
	• Closest position (0.5-pitch offset): 9.64 mm
	• Alternative for wider housings (1.5-pitch offset): 28.92 mm
	• Alternative (2.5-pitch offset): 48.14 mm
• Angular offset between the sensors: 2.8125° (or 8.4375° for a 1.5-pitch offset, or 14.0625° for a 2.5-pitch offset).


## How the position is calculated

Every encoder transition changes `encoderCount`. At the home position, the firmware sets it to zero. It then converts the count to degrees:

```text
degrees = counts * 360 / 128
```

The dome stops when it is within 4 degrees of the target. If the random target is too close, the motor remains stopped.

The motor update interval is 50 ms. The normal movement power is 30-35 percent of the SyRen range. The homing power is 30 percent.

## Wiring

### XIAO ESP32-C6 pin map

| Function | XIAO pin name | ESP32-C6 GPIO |
|---|---|---:|
| QTR sensor A output | D0 | GPIO0 |
| QTR sensor B output | D1 | GPIO1 |
| Home magnetic switch | D2 | GPIO2 |
| SyRen Packet Serial TX | D5 | GPIO23 |
| Shared ground | GND | GND |

GPIO23 is used because `SYREN_TX_PIN` is set to 23 in the source code.

### QTR-RC sensor wiring

Connect each sensor according to its manufacturer pinout:

```text
Sensor A OUT ------------------- XIAO D0 / GPIO0
Sensor B OUT ------------------- XIAO D1 / GPIO1
Sensor VCC --------------------- 3.3 V or 5 V as supported by the module
Sensor GND --------------------- XIAO GND
Sensor emitters ----------------- Supply and resistor arrangement specified for the module
```

The sensor is only a 3.3 V logic output if it is compatible with that voltage. If you use a 5 V QTR module, verify that its signal output can be accepted by a 3.3 V ESP32 pin. A level-compatible interface or 5 V-to-3.3 V divider may be required.

Keep the sensor cable short and avoid running it beside motor power wires.

### Home magnetic switch wiring

```text
XIAO D2 / GPIO2 ---- Normally open magnetic switch ---- XIAO GND
```

The firmware enables `INPUT_PULLUP`, so no external pull-up resistor is required for a passive normally open reed switch or a compatible open-drain switch. The switch should connect GPIO2 to ground when the magnet is in range.

If you use a Hall sensor module instead of a reed switch, connect its VCC and GND to a supported power supply and connect the signal output to GPIO2. The output must be active-low or open collector when the magnet is detected, and its signal voltage must be compatible with the ESP32-C6 3.3 V input.

### SyRen 10 wiring

The firmware sends Packet Serial data through GPIO23.

```text
XIAO D5 / GPIO23 ---- 3.3 V TX ----> SyRen S1
XIAO GND --------------------------- SyRen GND
SyRen M1A --------------------------- Dome motor +
SyRen M1B --------------------------- Dome motor -
Motor battery + ---------------------- SyRen B+
Motor battery - ---------------------- SyRen B-
```

Do not connect GPIO23 to `S2`.

The ESP32 does not have to receive data from the SyRen for this firmware. Only the TX connection is used.

The SyRen must be configured for:

| Setting | Required value |
|---|---|
| Interface | Packet Serial |
| Baud rate | 9600 |
| Address | 129 |

The values in `src/main.cpp` must match the SyRen configuration:

```cpp
SYREN_ADDRESS = 129
SYREN_BAUD = 9600
SYREN_TX_PIN = 23
```

If you do not know how to configure DIP switches or Packet Serial mode, consult the SyRen 10 manual before applying power.

## Complete conceptual diagram

```text
                   USB-C
                     |
                  XIAO C6
                 /    |    \
GPIO0 <------ Sensor A Sensor B ------> GPIO1
GPIO2 <------ Normally open magnetic switch
GPIO23 ------- TX/S1 --------> SyRen 10
                                    |
                                    +--> Dome motor
Motor battery ----------------------> SyRen B+/B-
```

All signal grounds must be electrically connected to the motor-driver ground.

## Required software

- Windows, Linux, or macOS
- Visual Studio Code
- PlatformIO IDE extension
- Internet access for the first dependency download

The project uses the Pololu QTRSensors Arduino library. PlatformIO downloads it automatically from the `platformio.ini` dependency entry.

## Build and upload

Open this project folder in Visual Studio Code.

Build:

```bash
pio run --environment seeed_xiao_esp32_c6
```

Build and upload:

```bash
pio run --target upload --environment seeed_xiao_esp32_c6
```

Open the Serial Monitor at 115200 baud:

```bash
pio device monitor --environment seeed_xiao_esp32_c6
```

On Windows, PlatformIO may use a command such as:

```powershell
& "$HOME\.platformio\penv\Scripts\pio.exe" device monitor --environment seeed_xiao_esp32_c6
```

If `pio` is not recognized in the terminal, use the PlatformIO toolbar buttons in VS Code.

## First startup

1. Disconnect the motor from the SyRen.
2. Install the sensor and home magnetic switch.
3. Build and upload the firmware.
4. Open the serial monitor.
5. Verify that sensor A and sensor B produce changing values.
6. Verify that the home magnetic switch changes from `frei` to `gedrueckt` when the magnet is detected.
7. Configure and connect the SyRen.
8. Reconnect the motor and place the dome where the body can move freely.
9. Apply power and keep the emergency stop within reach.

The motor will start homing as soon as `homed` becomes false. The firmware does not stop itself at a sensor or mechanically defined limit.

## Reading the Serial output

Example position output:

```text
QTR-RC [A=850 B=120 us] | Home-Taster: frei | Winkel: 45.00 / 90 Grad | SyRen: 38 | Zaehler: 16
```

The fields mean:

| Field | Meaning |
|---|---|
| `A` / `B` | Raw RC sensor timing in microseconds |
| `Home-Taster` | Whether GPIO2 currently detects the home magnet |
| `Winkel` | Current and target angle |
| `SyRen` | Current motor power value, ranging from -126 to 126 |
| `Zaehler` | Internal encoder count |

While homing:

```text
Home nicht erkannt, Homing laeuft
```

means the home magnetic switch has not yet detected the magnet.

## Adjusting the firmware

The main settings are near the top of `src/main.cpp`.

### Change pins

```cpp
POSITION_A_PIN = 0
POSITION_B_PIN = 1
HOME_BUTTON_PIN = 2
SYREN_TX_PIN = 23
```

Only change these values if the physical wiring was changed to match.

### Reverse motor direction

```cpp
SYREN_DIRECTION_INVERTED = false
```

Set it to `true` if the motor turns in the opposite direction during both homing and positioning.

### Change movement power

```cpp
SYREN_MIN_POWER_PERCENT = 30
SYREN_MAX_POWER_PERCENT = 35
SYREN_HOMING_POWER_PERCENT = 30
```

Start with low values. Higher values can cause sudden or unsafe dome movement.

### Change encoder counts

```cpp
COUNTS_PER_REVOLUTION = 32 * 4
```

Only change this after accurately counting the encoder's state transitions over one complete revolution.

## Safety

- Disconnect battery power before changing wiring.
- Use a fuse close to the battery.
- Use an emergency stop that disables motor power.
- Keep hands, cables, and tools away from moving parts.
- Use the lowest safe motor power for testing.
- Mechanically prevent the dome from hitting the base or body.
- Do not rely only on the encoder because the count can become incorrect after slipping or losing power.
- Keep the XIAO and sensors away from the motor driver's high-current wiring.

## Troubleshooting

### The motor does not move

- Check SyRen power.
- Check that the motor is connected to M1A and M1B.
- Check that Packet Serial mode is enabled.
- Verify address 129.
- Verify baud rate 9600.
- Confirm GPIO23 is connected to S1.
- Check the ground connection.
- Use a separate fuse and emergency stop.

### The motor moves in the wrong direction

Set `SYREN_DIRECTION_INVERTED` to `true`, or swap the motor wires. Re-test at low power.

### The home magnetic switch never activates

- Confirm the normally open switch is connected between GPIO2 and GND.
- For a reed switch, confirm the magnet passes close enough to activate it.
- For a Hall sensor module, verify VCC, GND, and the signal connection.
- Confirm that the Hall module output is active-low and compatible with 3.3 V.
- Open the serial monitor and look for `gedrueckt`.
- Check for a damaged, incorrectly oriented, or incorrectly installed switch.

### Sensor values do not change

- Check QTR sensor power and ground.
- Confirm A is on GPIO0 and B is on GPIO1.
- Confirm the sensor is positioned close enough to the dark/light pattern.
- Make sure the emitter is powered according to the sensor module requirements.
- Adjust the black and white ranges.

### The encoder position is inaccurate

- Rotate the dome by one revolution and compare the count.
- Verify both sensors are producing quadrature transitions.
- Check the dark/light pattern width and sensor spacing.
- Check `COUNTS_PER_REVOLUTION`.
- Make sure the dome is not slipping on the motor or encoder mechanism.

### The dome overshoots

- Lower `SYREN_MAX_POWER_PERCENT`.
- Lower `SYREN_MIN_POWER_PERCENT`.
- Increase `POSITION_TOLERANCE_DEGREES`.
- Mechanically reduce backlash and dome free play.
