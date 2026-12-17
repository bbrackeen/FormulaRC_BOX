# FormulaRC_BOX

FormulaRC_BOX is an Arduino-based project designed to allow a familiar remote control driving experience with modern driving simulators. It provides a customizable interface for adjusting the throttle curve, steering sensitivity, and other parameters to suit different driving conditions and games. Generally, everything is configured for a DumboRC X6PM-350 6 channel receiver which is cheap, comfortable, and has a good amount of channels (3 toggle buttons, and 1 range knob that I use for adjusting throttle/brake curves during the game). Although any modern RC transmitter should work, along with your own hours of experience if you come from an RC Car background. So keep in mind as I refer to the channels, generally I am speaking of the configuration of the X6PM. Also keep in mind my personal goal is racing in VR, so my tuning is based on that platform, but should apply to any platform that takes basic joystick inputs. 

## Why not XInput? 

The main advantage is that; being this is not using XInput, the controller is treated as a steering wheel instead of a gamepad. There seems to be two different input schemes in most racing games where XBox controllers are treated with a input buffer (Lagging your input to make it easier to control) instead of direct input as you would expect with a wheel. As a result you get instant steering control just as you would with a sim wheel.

That is still the best choice for sims. For arcade games that expect a gamepad, or for remote play, build the Xbox controller version below.

## Xbox Controller Mode

The same sketch can act as a wired Xbox 360 controller.

| RC control | Xbox control |
| --- | --- |
| Steering | Left stick, left/right |
| Throttle | Right trigger |
| Brake | Left trigger |
| Aux0, Aux1, Aux2 buttons | View (map), burnout (accelerator and brake both at 100%), L3 (horn/nitrous). Change `XBOX_BUTTONS` to suit the game. Burnout and L3 stay on while the button is on, View taps once per press (`BUTTON_TAPS`) |
| Aux3 knob | Steering response. 0 is gentle, turn it up for quicker steering. Pedals are always linear |

To build it:

1. In the Arduino IDE, open File > Preferences and add this to the additional boards manager URLs: `https://raw.githubusercontent.com/dmadison/ArduinoXInput_Boards/master/package_dmadison_xinput_index.json`
2. Install **XInput AVR Boards** from the Boards Manager and **XInput** from the Library Manager.
3. Select **Arduino Micro w/ XInput** (or the Leonardo version) under Tools > Board, then upload. Picking this board is what switches the sketch to Xbox mode.

**Uploading after that:** an Xbox controller has no serial port, so the IDE can't reset the board for you. Click Upload, and when it says "Uploading..." press the reset button (twice quickly on some boards). Make sure you can reach the reset button, or short RST to GND, before the first upload. To go back to the wheel version, select the normal Arduino Micro board and upload the same way.

**Consoles:** it can't plug straight into an Xbox, which only accepts licensed controllers. Remote play from a device that accepts a USB gamepad avoids that, because the device passes the inputs on to the console.

**Tuning:** if the car ignores small steering corrections, raise `XBOX_STEERING_SKIP`. If it twitches off center, lower it.

## Game Support (Tested)

- F1 2024 - Using the AUX set to > 0 for throttle.
- Need for Speed 2016 - Setting AUX to 0 switches to linear accelerator output and buttons send keydown/keyup for (look Back, Emergency Brake, Nitrous). Works very well, lot of fun. NFS Heat refuses to start after menu screen.
- Assetto Corsa and pretty much anything with configurable joystick inputs.

## Game Play Samples

- https://youtu.be/XU980FHxnNM - F1 2024 Monza Lap in VR
- https://youtu.be/Qxms8kgLgbo - NFS (2016)

## Features

- **Customizable Throttle Curve:** Adjust the throttle response curve to match your driving style or the specific requirements of your car. The throttle curve is based on a logit curve where low throttle stays relatively high, while center to high has the most amount of resolution snapping to full throttle in the very last 90% depending on how you set the AUX value in the curve (AUX value being channel 5). 50% is a good general predictable middle where you can hold traction in high-speed corners and snap to full throttle on the way out. Where 10% is more centered and seems to work best with a wet tire configuration where you need a slower ramp-up and full throttle almost doesn't exist until nearly full throttle.
- **Steering Sensitivity Adjustment:** Fine-tune the steering sensitivity for precise control at high speeds or in tight corners. The steering exponential allows for very fine control closer to the center and gradually gets higher as you reach full lock.
- **Steering and Throttle Deadzones:** Keeps long high-speed straights dead steady by reducing the noise at the zero point, while allowing for gentle corrections.
- **Runtime Dip Switches:** There are 3 dip switches configured for runtime to turn the steering/Accelerator/Brake curves On/Off. If you don't like the way the curves work, tune them yourself, or turn them off.
- **Performance Optimizations:** Smart state change detection ensures joystick updates are only sent when inputs actually change, reducing USB traffic and improving responsiveness.
- **Sleep When the Transmitter Is Off:** The steering centers and every pedal and button is let go half a second after the receiver stops sending, or 5 seconds after it parks at its transmitter-off position. The X6PM's receiver does the second (`FAILSAFE_PULSE`). It wakes as soon as you move a control or press a button.
- **Steady Idle:** Each channel is filtered, and the wheel and trigger centers are measured at startup. **Leave the wheel and trigger alone until the LEDs flash 3 times.** If you are holding them, the standard 1500us center is used instead.

## Hardware Requirements - Everything found on Amazon

- Arduino Uno/Nano/Micro/Mega or any compatible microcontroller board (I used an ATmega32U4 5V/16MHz Module Board)
- Transmitter and Receiver (DumboRC X6PM-350 6 channel receiver)
- 3 position Dip Switch
- Female to Female Breadboard Jumper Wires

## Libraries Used - All found on the Arduino IDE Library Installer

- PinChangeInterrupt.h
- ServoInput.h
- Joystick.h
- Keyboard.h
- XInput.h (Xbox controller mode only)

## Installation

1. **Clone the Repository:**
Clone the FormulaRC_BOX repository by running the following command in your terminal or command prompt:
git clone https://github.com/bbrackeen/FormulaRC_BOX.git

2. **Open the Project:**
Open the `FormulaRC_BOX.ino` file in the Arduino IDE or VS Code (see [VSCODE_SETUP.md](VSCODE_SETUP.md) for VS Code configuration).
3. **Connect the Hardware:**
Assemble your hardware according to the schematics provided in the [PDF file](https://github.com/bbrackeen/FormulaRC_BOX/blob/main/Formula%20RC%20BOX.pdf) or your specific hardware.
4. **Upload the Sketch:**
Connect your Arduino board to your computer and upload the sketch using the Arduino IDE.
5. **Have Fun!**

## Configuration

- **Main Configuration Settings** You can configure the behavior of the software by modifying the variables at the top of the .ino source file. If you don't want dip switches, and want to compile and push with everything set the way you want. Do it.
- **Buttons work backwards?** Flip `BUTTON_ACTIVE_HIGH`.
- **Still jittery, or too slow?** Adjust `FILTER_MIN_ALPHA` and the `_DEADZONE_` settings. `tests/signal_test.cpp` checks the signal handling on a PC.

## More Reading

See the [PDF file](https://github.com/bbrackeen/FormulaRC_BOX/blob/main/Formula%20RC%20BOX.pdf) for my tablet scribble. It has pictures and explains some finer details.

## Acknowledgements

- https://www.micropanoply.com/arduino/arduino-joystick First project I found that got me started in this.
