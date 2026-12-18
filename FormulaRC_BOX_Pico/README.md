# FormulaRC BOX for Raspberry Pi Pico

One firmware with four modes. You switch between them on the board, with no reprogramming.

> **Status:** everything works on a real Pico with the DumboRC receiver: steering, gas, brake, buttons, camera look, the steering pot, the screen, the RGB strip, mode switching and the settings console. Not yet tried in a game with the camera and buttons.

| Mode | Appears as | Made for | Knob | Buttons 1, 2, 3 |
| --- | --- | --- | --- | --- |
| 1 Xbox | Xbox 360 controller | GTA 6 and other gamepad games | Look left and right | Map (View) tap, burnout, horn/nitrous (L3) held |
| 2 Sim wheel | Wheel and pedals | F1, Assetto Corsa | Pedal curve | Wheel buttons 1, 2, 3 |
| 3 Arcade wheel | Wheel, pedals and keyboard | Need for Speed 2016 | Not used | Down, Space, Left Shift |
| 4 Custom | Xbox 360 controller | Yours to change | Look left and right | Map (View) tap, burnout, horn/nitrous (L3) held |

**Burnout** holds the throttle and brake at 100% while the button is on. You can still steer.

**Look** turns the camera with the right stick. The knob has a wide center, and turning it further looks faster. After power-up or sleep, the camera stays still until the knob has been at its center.

Steering and pedals feel the same as on the Arduino Micro version. Steering quickness moved from the transmitter's knob to a pot on the board.

## Wiring

**The Pico's pins can't take 5V. Every signal wire needs its own resistors.**

Each of the six signal wires uses three 10K resistors (18 in total):

```
                 +--[10K]--+
receiver signal -+         +---+---[10K]--- GND
                 +--[10K]--+   |
                            Pico pin
```

| Receiver | Control | Pico pin (through the resistors) |
| --- | --- | --- |
| CH2 signal | Throttle | Pin 1 (GP0) |
| CH1 signal | Steering | Pin 2 (GP1) |
| CH3 signal | Button 1 | Pin 4 (GP2) |
| CH4 signal | Button 2 | Pin 5 (GP3) |
| CH6 signal | Button 3 | Pin 6 (GP4) |
| CH5 signal | Knob | Pin 7 (GP5) |
| + (any channel) | Receiver power | Pin 40 (VBUS, 5V), no resistor |
| - (any channel) | Ground | Pin 38 (GND), no resistor |

Check each one before connecting it to the Pico: with 5V on the signal side, the Pico side should read about 3.3V.

The receiver's channels should match the Micro's wiring: throttle was on Micro pin 0, steering 1, buttons 2, 3 and 7, knob 8.

Pin 1 is at the top left with the USB connector facing up. Pin 40 is at the top right.

Optional: a push button between pin 19 (GP14) and ground does the same as BOOTSEL, for use in a case. No resistor is needed.

### Steering pot

A 10K pot sets how quick the steering is, in every mode. Without one, steering stays at its gentlest.

| Pot | Pico |
| --- | --- |
| One outer leg | Pin 36 (3.3V) |
| Middle leg | Pin 31 (GP26) |
| Other outer leg | Pin 33 (GND) |

**Use 3.3V, never 5V.** If it works backwards, swap the two outer wires.

### RGB strip (optional)

A WS2812 strip with up to 8 LEDs. Gas fills it green to red like shift lights, brake fills it red from the other end, and burnout and nitrous have their own patterns. A slow rainbow runs while you coast. While you turn the steering pot, the strip becomes a bar showing its setting. The brightness is limited so that USB can power it.

| Strip | Pico |
| --- | --- |
| +5V | Pin 40 (VBUS, 5V) |
| GND | Ground |
| DIN | Pin 24 (GP18) |

### Screen (optional)

A 16x2 LCD with a 4-pin I2C board (PCF8574) on its back. It shows the mode, the steering quickness, the buttons that are on, and live steering and pedals. It runs on the Pico's second core, so it doesn't slow the controls down.

| LCD | Pico |
| --- | --- |
| GND | Ground |
| VCC | Pin 40 (VBUS, 5V) |
| SDA | Pin 21 (GP16), plus a 10K resistor from SDA to GND |
| SCL | Pin 22 (GP17), plus a 10K resistor from SCL to GND |

**Don't leave out the two resistors.** The LCD board pulls SDA and SCL up to 5V through its own 4.7K resistors. The 10K resistors bring that down to about 3.4V. Measure both lines before connecting them to the Pico: they must read 3.5V or less. For a permanent build, use a level shifter instead.

If the screen lights up but shows nothing, turn the small blue contrast screw on its back.

## First start

Try the Pico on its own before wiring anything.

1. Hold the **BOOTSEL** button, plug the Pico into the PC, then let go. A drive named **RPI-RP2** appears.
2. Drag `FormulaRC_BOX_Pico.uf2` onto it. The Pico restarts by itself.
3. The light flickers quickly, because there is no receiver. Windows should list an Xbox 360 controller.
4. Unplug it, wire the receiver, and check every signal wire has its resistors.
5. Turn on the transmitter, center the trims, and plug the Pico in. Leave the wheel and trigger alone while the light is steady (about 2 seconds).

| Light | Meaning |
| --- | --- |
| Fast flicker | No signal from the receiver |
| Steady | Measuring the centers, hands off |
| 1 to 4 blinks, then a pause | Ready, in that mode |

**Sleep:** if the receiver's signal stops, everything is let go after half a second. The X6PM's receiver keeps sending with the transmitter off, parked at one exact position, so that counts as off after 5 seconds. It wakes when you use the transmitter.

## Switching modes

Tap **BOOTSEL** (or your GP14 button) while the Pico is running. It moves to the next mode, remembers it and reconnects. The light blinks the new mode number.

## Screen and RGB strip on or off

Hold the same button for 1 second to turn both off and save power, for example when a headset powers the board. The board remembers this when unplugged.

## Changing a mode

The settings console works in the wheel modes, since a real Xbox controller has no serial port.

1. Switch to mode 2 and open the Arduino IDE's Serial Monitor, with line ending set to **New Line**.
2. Type `help`.

Examples:

```
status               live receiver signals, useful for checking the wiring
show 1               settings for mode 1
set 1 skip 120       start steering closer to center in mode 1
button 1 3 a hold    in mode 1, button 3 holds A
mode 1               go back to mode 1
save                 keep the changes and restart
```

Nothing is stored until you type `save`. `reset` then `save` restores the defaults.

| Setting | Effect |
| --- | --- |
| `output` | `xbox` or `wheel`. Changing it resets that mode's buttons |
| `knob` | `none`, `steering`, `pedals` or `look` (Xbox modes only) |
| `throttle` | Wheel modes only: `throttle` (F1) or `accelerator` (Need for Speed) |
| `exponent` | Steering curve. 1 is linear, higher is gentler near center |
| `quick-exponent`, `quick-boost` | Steering curve and extra push with the pot at full |
| `skip` | Steering starts here, to clear the game's deadzone. Raise it if small corrections are ignored |
| `deadzone` | How far the wheel or trigger moves before anything happens |

## Building it

Arduino IDE with the [Arduino-Pico](https://github.com/earlephilhower/arduino-pico) package. Choose **Raspberry Pi Pico** and **Tools > USB Stack > Adafruit TinyUSB**.

`RcSignal.h` is a copy of the one in the main folder. If you change one, change both. Run the tests from the main folder: `cl /EHsc tests\pico_test.cpp`, then `pico_test`.
