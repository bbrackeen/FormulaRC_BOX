# FormulaRC BOX for Raspberry Pi Pico

One firmware with four modes. You switch between them on the board, with no reprogramming.

> **Status:** the logic is tested on a PC and the firmware compiles, but it has not run on a real Pico yet.

| Mode | Appears as | Made for | Knob | Buttons 1, 2, 3 |
| --- | --- | --- | --- | --- |
| 1 Xbox | Xbox 360 controller | GTA 6 and other gamepad games | Steering quickness | Map (View) tap, burnout, horn/nitrous (L3) held |
| 2 Sim wheel | Wheel and pedals | F1, Assetto Corsa | Pedal curve | Wheel buttons 1, 2, 3 |
| 3 Arcade wheel | Wheel, pedals and keyboard | Need for Speed 2016 | Not used | Down, Space, Left Shift |
| 4 Custom | Xbox 360 controller | Yours to change | Steering quickness | Map (View) tap, burnout, horn/nitrous (L3) held |

**Burnout** holds the throttle and brake at 100% while the button is on. You can still steer.

Steering and pedals feel the same as on the Arduino Micro version.

## Wiring

**The Pico's pins can't take 5V. Every signal wire needs its own resistors.**

Each of the six signal wires uses three 10K resistors (18 in total):

```
receiver signal ---[10K]---+---[10K]---[10K]--- GND
                           |
                        Pico pin
```

| Receiver | Control | Pico pin (through the resistors) |
| --- | --- | --- |
| CH1 signal | Throttle | Pin 1 (GP0) |
| CH2 signal | Steering | Pin 2 (GP1) |
| CH3 signal | Button 1 | Pin 4 (GP2) |
| CH4 signal | Button 2 | Pin 5 (GP3) |
| CH5 signal | Button 3 | Pin 6 (GP4) |
| CH6 signal | Knob | Pin 7 (GP5) |
| + (any channel) | Receiver power | Pin 40 (VBUS, 5V), no resistor |
| - (any channel) | Ground | Pin 38 (GND), no resistor |

The receiver's channels should match the Micro's wiring: throttle was on Micro pin 0, steering 1, buttons 2, 3 and 7, knob 8.

Pin 1 is at the top left with the USB connector facing up. Pin 40 is at the top right.

Optional: a push button between pin 19 (GP14) and pin 18 (GND) switches modes, for use in a case.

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
| `knob` | `none`, `steering` or `pedals` |
| `throttle` | Wheel modes only: `throttle` (F1) or `accelerator` (Need for Speed) |
| `exponent` | Steering curve. 1 is linear, higher is gentler near center |
| `quick-exponent`, `quick-boost` | Steering curve and extra push at full knob |
| `skip` | Steering starts here, to clear the game's deadzone. Raise it if small corrections are ignored |
| `deadzone` | How far the wheel or trigger moves before anything happens |

## Building it

Arduino IDE with the [Arduino-Pico](https://github.com/earlephilhower/arduino-pico) package. Choose **Raspberry Pi Pico** and **Tools > USB Stack > Adafruit TinyUSB**.

`RcSignal.h` is a copy of the one in the main folder. If you change one, change both. Run the tests from the main folder: `cl /EHsc tests\pico_test.cpp`, then `pico_test`.
