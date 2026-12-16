/* ----+====***** FormulaRC BOX *****====+----

  Get values from an RC reciever and relay them to the USB Joystick object
  on the Arduino Micro.

  Steering Sensitivity:
  The exponent value can be adjusted to control the sensitivity
  of the steering input.
  * The higher the exponent, the more sensitive the steering will be. Twitchy.
  * The lower the exponent, the less sensitive the steering will be. Sluggish.
  The exponent value should be greater than 1 to have an effect.
  The default value 1.64 works very well for F1 2024.

  Accelerator and brake sensitivity: (Aux3, Channel 6, Joystick Z Axis)
  The curve is a logit based curve. The AUX3 channel can be used to adjust the sensitivity
  of the throttle and brake.
  * The higher the AUX3 value, the more sensitive the throttle and brake will be. Dry conditions.
  * The lower the AUX3 value, the less sensitive the throttle and brake will be. Wet conditions.

  @author: Billy.Brackeen@live.com

  Update: 2024-07 - Added support for Need for Seed (2016) and F1 2024. WIth AUX3 channel at 0,
  the throttle and brake are linear and output through the joystick accelerator, and the buttons are keys sent for NFS.
  With AUX3 channel > 0, the throttle and brake are logarithmic (Adjusted by AUX3 and blended with the curve) and output
  through the joystick throttle and brake and the buttons 1,2,3 are sent for F1 2024. Experimented with XInput, but it was
  not as responsive as the joystick due to most games treating it as an Xbox controller and not a wheel.

  Update: 2026-12 - Added Xbox controller mode and steadier signal handling.
  Select an "XInput AVR Boards" board in the Tools menu to build the Xbox controller version. Any other
  board builds the original wheel version. Noise handling lives in RcSignal.h.
*/

// Uncomment to run the Xbox code on a normal board. It prints to the Serial Monitor
// instead of acting as a controller, which is handy for checking the mapping.
// #define FORCE_XBOX_MODE

// The XInput boards package defines USB_XINPUT
#if defined(USB_XINPUT) || defined(FORCE_XBOX_MODE)
#define XBOX_MODE 1
#else
#define XBOX_MODE 0
#endif

// Include libraries
#include <PinChangeInterrupt.h>
#include <ServoInput.h>
#if XBOX_MODE
#include <XInput.h>
#else
#include <Joystick.h>
#include <Keyboard.h>
#endif
#include "RcSignal.h"

#define ON LOW
#define OFF HIGH

// Main configuration settings.
bool inputLoggingEnabled = false;  // Enable debug logging
bool serialLoggingEnabled = false; // Enable serial logging
bool printCurve = false;           // Print the adjustedLogitCurve for the throttle and brake on button press
bool dipSwitchEnabled = false;     // Enable dip switch settings
bool steeringExponential = true;   // Enable steering exponential, dip switch 1
bool acceleratorCurve = true;      // Enable accelerator curve, dip switch 2
bool brakeCurve = true;            // Enable brake curve, dip switch 3

// Function prototypes
void write(String message, bool newLine = false);
void write(int message, bool newLine = false);
void write(float message, bool newLine = false);
void write(unsigned long message, bool newLine = false);

#if !XBOX_MODE
Joystick_ Joystick(JOYSTICK_DEFAULT_REPORT_ID, JOYSTICK_TYPE_MULTI_AXIS,
                   4, 0,                // Button Count, Hat Switch Count
                   false, false, false, // X, Y, Z
                   false, false, false, // Rx, Ry, Rz
                   false, true,         // Rudder, Throttle
                   true, true, true);   // Accelerator, Brake, Steering
#endif

/* Signal pins for ServoInput MUST be interrupt-capable pins!
 *     Uno, Nano, Mini (328P): 2, 3
 *     Micro, Leonardo (32U4): 0, 1, 2, 3, 7
 *             Mega, Mega2560: 2, 3, 18, 19, 20, 21
 * Reference: https://www.arduino.cc/reference/en/language/functions/external-interrupts/attachinterrupt/
 *
 * You can use any pin that is not interrupt-capable, it just has a speed impact on that channels ability to see changes.
 */

// Pulse range for the RC receiver
const int PULSE_MIN = 1000;
const int PULSE_MAX = 2000;
const int PULSE_CENTER = 1500; // Used if the startup calibration is rejected

// Startup calibration: leave the wheel and trigger alone until the 3 ready flashes.
const int CALIBRATION_PULSES = 25;       // Pulses averaged per channel
const int CALIBRATION_MAX_OFFSET = 80;   // Ignore a center further than this from PULSE_CENTER (us)
const int CALIBRATION_MAX_MOVEMENT = 30; // Ignore the result if the control moved more than this (us)

// Smoothing. Lower FILTER_MIN_ALPHA = steadier but slower on tiny movements.
// Movements of FILTER_FAST_DELTA microseconds or more are never smoothed.
const float FILTER_MIN_ALPHA = 0.25f;
const float FILTER_FAST_DELTA = 20.0f;

// Center deadzones (of 1000). The control must pass EXIT to start moving and
// drop below ENTER to count as centered again, so noise can't flicker across one edge.
const int S_DEADZONE_ENTER = 25;
const int S_DEADZONE_EXIT = 35;
const int T_DEADZONE_ENTER = 25;
const int T_DEADZONE_EXIT = 35;

// Aux buttons (of 1000): turn on above ON, off below OFF
const int BUTTON_OFF_LEVEL = 150;
const int BUTTON_ON_LEVEL = 300;
// The DumboRC X6PM reads high when a button is released. Flip this if your buttons work backwards.
const bool BUTTON_ACTIVE_HIGH = false;

// Aux3 knob (of 1000): below OFF the pedals are linear, above ON the pedal curve is active
const int KNOB_OFF_LEVEL = 15;
const int KNOB_ON_LEVEL = 40;
const int KNOB_STEP = 10; // Ignore knob changes smaller than this

// Output ranges
const int STEERING_MIN = -1000;
const int STEERING_MAX = 1000;
const int PEDAL_MIN = 0;
const int PEDAL_MAX = 1000;
const int AUX_MIN = 0;
const int AUX_MAX = 1000;

const unsigned long TAP_LENGTH = 100; // How long a tap is held (ms)

#if XBOX_MODE
// Most games ignore the first 10-25% of stick travel. Steering starts at this point (of 1000).
// Raise it if the car ignores small corrections, lower it if it twitches off center.
const int XBOX_STEERING_SKIP = 150;

// The Aux3 knob sets how quickly the steering responds. At 0 it uses steeringExponent with
// no boost. These are the values at full knob, and it blends between the two.
const float XBOX_QUICK_EXPONENT = 0.9f; // Lower = more steering from a small turn of the wheel
const float XBOX_QUICK_BOOST = 0.6f;    // Extra push while the wheel is moving

// Xbox buttons for Aux0, Aux1, Aux2 (defaults suit GTA 6: look behind, enter/exit car, map)
// Choices: BUTTON_A, _B, _X, _Y, _LB, _RB, _BACK, _START, _L3, _R3, DPAD_UP, _DOWN, _LEFT, _RIGHT
const uint8_t XBOX_BUTTONS[] = {BUTTON_R3, BUTTON_Y, BUTTON_BACK};

// The X6PM buttons latch on and off. false: held for as long as the button is on.
// true: one short tap every time the button changes, on or off.
const bool BUTTON_TAPS[] = {false, true, true};
#else
// Keys for Aux0, Aux1, Aux2 when the Aux3 knob is at 0: look back, emergency brake, nitro
const uint8_t KEYBOARD_KEYS[] = {KEY_DOWN_ARROW, ' ', KEY_LEFT_SHIFT};
const bool BUTTON_TAPS[] = {false, false, false}; // Not used in the wheel build
#endif

// Signal pins for the RC receiver
const int THROTTLE_SIGNAL_PIN = 0; // MUST be interrupt-capable!
const int STEERING_SIGNAL_PIN = 1; // MUST be interrupt-capable!
const int AUX0_SIGNAL_PIN = 2;     // MUST be interrupt-capable!
const int AUX1_SIGNAL_PIN = 3;     // MUST be interrupt-capable!
const int AUX2_SIGNAL_PIN = 7;     // MUST be interrupt-capable!
const int AUX3_SIGNAL_PIN = 8;     // This is not an interupt-capable. We can use it for the 6th channel. It's performance is not critical.

// Dip switch pins
const int DIP1_PIN = 4;
const int DIP2_PIN = 5;
const int DIP3_PIN = 6;

// Dip switch values
bool dip1 = false;
bool dip2 = false;
bool dip3 = false;

// LED pins
const int RXLED = 17; // The RX LED has a defined Arduino pin
const int TXLED = 30; // The TX LED has a defined Arduino pin

// ServoInputPin objects for each channel
ServoInputPin<THROTTLE_SIGNAL_PIN> throttle(PULSE_MIN, PULSE_MAX); // Throttle Setup (Channel 1)
ServoInputPin<STEERING_SIGNAL_PIN> steering(PULSE_MIN, PULSE_MAX); // Steering Setup (Channel 2)
ServoInputPin<AUX0_SIGNAL_PIN> aux0(PULSE_MIN, PULSE_MAX);         // AUX0 Setup (Channel 3) Button 1
ServoInputPin<AUX1_SIGNAL_PIN> aux1(PULSE_MIN, PULSE_MAX);         // AUX1 Setup (Channel 4) Button 2
ServoInputPin<AUX2_SIGNAL_PIN> aux2(PULSE_MIN, PULSE_MAX);         // AUX2 Setup (Channel 5) Button 3
ServoInputPin<AUX3_SIGNAL_PIN> aux3(PULSE_MIN, PULSE_MAX);         // AUX3 Setup (Channel 6) X Axis

// Noise filters for each channel
PulseFilter throttleFilter(FILTER_MIN_ALPHA, FILTER_FAST_DELTA);
PulseFilter steeringFilter(FILTER_MIN_ALPHA, FILTER_FAST_DELTA);
bool steeringUpdated = false; // The latest update included a new steering pulse
PulseFilter auxFilter[] = {
    PulseFilter(FILTER_MIN_ALPHA, FILTER_FAST_DELTA),
    PulseFilter(FILTER_MIN_ALPHA, FILTER_FAST_DELTA),
    PulseFilter(FILTER_MIN_ALPHA, FILTER_FAST_DELTA),
    PulseFilter(FILTER_MIN_ALPHA, FILTER_FAST_DELTA)};

CenterDeadzone steeringDeadzone(S_DEADZONE_ENTER, S_DEADZONE_EXIT);
#if XBOX_MODE
TurnBoost turnBoost(0.15f);
#endif
CenterDeadzone throttleDeadzone(T_DEADZONE_ENTER, T_DEADZONE_EXIT);

const int BUTTON_COUNT = 3;
Hysteresis buttonLevel[] = {
    Hysteresis(BUTTON_OFF_LEVEL, BUTTON_ON_LEVEL),
    Hysteresis(BUTTON_OFF_LEVEL, BUTTON_ON_LEVEL),
    Hysteresis(BUTTON_OFF_LEVEL, BUTTON_ON_LEVEL)};
Hysteresis knobLevel(KNOB_OFF_LEVEL, KNOB_ON_LEVEL);

// Centers measured at startup
float steeringCenter = PULSE_CENTER;
float throttleCenter = PULSE_CENTER;

// Current input values
int steeringInput = 0;
int throttleInput = 0;
int auxInput[] = {0, 0, 0, 0}; // B1, B2, B3, Aux3
bool buttonState[] = {false, false, false};
bool buttonsReady = false; // False until the starting button positions are known
bool tapActive[] = {false, false, false};
unsigned long tapStart[] = {0, 0, 0};

// Aux3 knob state
bool curveMode = false; // Knob is above 0. Wheel build: pedal curve and joystick buttons. Xbox build: quicker steering
float knobValue = 0;

// Last values sent. NOT_SENT forces the first update.
const int NOT_SENT = -32768;
int lastSteeringOutput = NOT_SENT;
int lastAcceleratorOutput = NOT_SENT;
int lastBrakeOutput = NOT_SENT;

// State change tracking for optimization
bool stateChanged = false;

// Adjustment factors
float steeringExponent = 1.64; // F1-24 exponent, adjust based on desired sensitivity
float curveAdjustment = 1.0f;  // Example curve adjustment (0.5 to 1.5) 1.0 is neutral

// Custom map function for floating-point values
float mapFloat(float x, float in_min, float in_max, float out_min, float out_max)
{
  return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

// Find the resting position of a channel so trim and receiver offset don't push it
// out of the deadzone. Falls back to PULSE_CENTER if the control is being used.
float calibrateCenter(ServoInputSignal &channel)
{
  const int SETTLE_PULSES = 5;
  PulseFilter filter(FILTER_MIN_ALPHA, FILTER_FAST_DELTA);
  float sum = 0;
  float low = PULSE_MAX;
  float high = PULSE_MIN;
  unsigned long start = millis();

  for (int count = 0; count < SETTLE_PULSES + CALIBRATION_PULSES;)
  {
    if (millis() - start > 2000)
      return PULSE_CENTER; // Lost the signal
    if (!channel.available())
      continue;

    float pulse = filter.update(channel.getPulse());
    if (++count <= SETTLE_PULSES)
      continue;
    sum += pulse;
    low = min(low, pulse);
    high = max(high, pulse);
  }

  float center = sum / CALIBRATION_PULSES;
  if (high - low > CALIBRATION_MAX_MOVEMENT || fabs(center - PULSE_CENTER) > CALIBRATION_MAX_OFFSET)
    return PULSE_CENTER;
  return center;
}

void setup()
{
  Serial.begin(115200);

  // Set the LED pins as outputs
  pinMode(RXLED, OUTPUT);
  pinMode(TXLED, OUTPUT);

  // Attach to receiver channels
  throttle.attach();
  steering.attach();

  // Attach each AUX channel
  aux0.attach();
  aux1.attach();
  aux2.attach();
  aux3.attach();

  // set the dip switch pins as inputs
  if (dipSwitchEnabled)
  {
    pinMode(DIP1_PIN, INPUT_PULLUP);
    pinMode(DIP2_PIN, INPUT_PULLUP);
    pinMode(DIP3_PIN, INPUT_PULLUP);
  }

  // Configure the controller
  beginOutputs();

  Serial.print(F("Waiting for receiver signals."));

  bool ledState = false;

  // Wait for all signals to be ready
  while (!ServoInput.available())
  {
    digitalWrite(RXLED, ledState ? ON : OFF); // Toggle the LED
    digitalWrite(TXLED, ledState ? OFF : ON); // Toggle the LED
    ledState = !ledState;                     // Update the LED state for the next iteration
    Serial.print(F("."));
    delay(250);
  }

  // Wait for the receiver to be ready
  digitalWrite(RXLED, OFF);
  digitalWrite(TXLED, OFF);
  delay(500);

  // Measure the resting positions
  steeringCenter = calibrateCenter(steering);
  throttleCenter = calibrateCenter(throttle);

  // Flash the LED 3 times to indicate that the receiver is ready
  for (int i = 0; i < 3; i++)
  {
    digitalWrite(RXLED, ON);
    digitalWrite(TXLED, ON);
    delay(500);
    digitalWrite(RXLED, OFF);
    digitalWrite(TXLED, OFF);
    delay(500);
  }

  Serial.print(F("Ready to play!"));
}

void loop()
{
  clearLEDs();
  finishTaps();

  // Only do work when the receiver has delivered something new
  if (!readChannels())
  {
    return;
  }

  stateChanged = false;

  if (dipSwitchEnabled)
  {
    readDipSwitches();
  }
  processKnob(); // First, because it selects the pedal curve and button mode
  processSteering();
  processThrottle();
  processButtons();

  // Only send the controller state if something changed
  if (stateChanged)
  {
    sendOutputs();
  }

  write("\n");
}

// Feed a new pulse, if there is one, to the channel's filter
bool readChannel(ServoInputSignal &channel, PulseFilter &filter)
{
  if (!channel.available())
  {
    return false;
  }
  filter.update(channel.getPulse());
  return true;
}

// Returns true if any channel has new data and every channel has reported at least once
bool readChannels()
{
  bool updated = false;
  updated |= readChannel(throttle, throttleFilter);
  steeringUpdated = readChannel(steering, steeringFilter);
  updated |= steeringUpdated;
  updated |= readChannel(aux0, auxFilter[0]);
  updated |= readChannel(aux1, auxFilter[1]);
  updated |= readChannel(aux2, auxFilter[2]);
  updated |= readChannel(aux3, auxFilter[3]);

  if (!updated || !throttleFilter.ready() || !steeringFilter.ready())
  {
    return false;
  }
  for (int i = 0; i < 4; i++)
  {
    if (!auxFilter[i].ready())
    {
      return false;
    }
    auxInput[i] = (int)(mapFloat(auxFilter[i].value(), PULSE_MIN, PULSE_MAX, AUX_MIN, AUX_MAX) + 0.5f);
  }
  return true;
}

void readDipSwitches()
{
  dip1 = digitalRead(DIP1_PIN) == ON;
  dip2 = digitalRead(DIP2_PIN) == ON;
  dip3 = digitalRead(DIP3_PIN) == ON;

  write("Dip1: ");
  write(dip1);
  write(", Dip2: ");
  write(dip2);
  write(", Dip3: ");
  write(dip3);
  write(", ");

  // Update the steering exponential
  steeringExponential = dip1;
  // Update the accelerator curve
  acceleratorCurve = dip2;
  // Update the brake curve
  brakeCurve = dip3;
}

void processKnob()
{
  write("Aux3: ");
  write(auxInput[3]);

  // Follow the knob in small steps so noise doesn't wobble the curves
  if (abs(auxInput[3] - knobValue) >= KNOB_STEP)
  {
    knobValue = auxInput[3];
  }

  bool newCurveMode = knobLevel.update(auxInput[3]);
  if (newCurveMode == curveMode)
  {
    return;
  }

#if XBOX_MODE
  curveMode = newCurveMode;
#else
  // The wheel build sends buttons and throttle somewhere else in each mode.
  // Let go in the old mode before pressing in the new one so nothing sticks.
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    if (buttonState[i])
      outputButton(i, false);
  }
  curveMode = newCurveMode;
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    if (buttonState[i])
      outputButton(i, true);
  }
  lastAcceleratorOutput = NOT_SENT;
  stateChanged = true;
#endif
}

void processSteering()
{
  // Steering position -1000 to 1000, left to right. Flipped to reverse the servo.
  float position = -pulseToAxis(steeringFilter.value(), PULSE_MIN, steeringCenter, PULSE_MAX);
  steeringInput = (int)position;
  write(", S_In: ");
  write(steeringInput);

  float value = steeringDeadzone.update(position);
  if (value != 0)
  {
    toggleRXLED();
  }
  float exponent = steeringExponent;
#if XBOX_MODE
  float quickness = curveMode ? clampFloat(knobValue / AUX_MAX, 0.0f, 1.0f) : 0.0f;
  exponent += (XBOX_QUICK_EXPONENT - steeringExponent) * quickness;
#endif
  if (steeringExponential)
  {
    value = applySteeringExponent(value, exponent);
  }
#if XBOX_MODE
  value = turnBoost.update(value, XBOX_QUICK_BOOST * quickness, steeringUpdated);
  value = skipGameDeadzone(value, XBOX_STEERING_SKIP);
#endif

  int output = (int)value;
  if (output == lastSteeringOutput)
  {
    return;
  }
  lastSteeringOutput = output;
  logOutput('S', output, steeringInput);
  outputSteering(output);
  toggleTXLED();
  stateChanged = true;
}

void processThrottle()
{
  // Throttle position -1000-0 Brake 0-1000 Accelerator.
  float position = pulseToAxis(throttleFilter.value(), PULSE_MIN, throttleCenter, PULSE_MAX);
  throttleInput = (int)position;
  write(", T_In: ");
  write(throttleInput);

  float value = throttleDeadzone.update(position);
  if (value != 0)
  {
    toggleRXLED();
  }

  int accelerator = pedalOutput(value > 0 ? value : 0, acceleratorCurve);
  int brake = pedalOutput(value < 0 ? -value : 0, brakeCurve);

  if (accelerator != lastAcceleratorOutput)
  {
    lastAcceleratorOutput = accelerator;
    logOutput('A', accelerator, throttleInput);
    outputAccelerator(accelerator);
    toggleTXLED();
    stateChanged = true;
  }
  if (brake != lastBrakeOutput)
  {
    lastBrakeOutput = brake;
    logOutput('B', brake, throttleInput);
    outputBrake(brake);
    toggleTXLED();
    stateChanged = true;
  }
}

// Apply the pedal curve (0-1000) if it is enabled and the Aux3 knob is above 0.
// The Xbox build uses the knob for steering instead, so its pedals are always linear.
int pedalOutput(float value, bool curveEnabled)
{
  if (!XBOX_MODE && curveEnabled && curveMode)
  {
    // Map the knob from its range of 0-1000 to -.1 to 1.5 for the blend factor
    float blend = mapFloat(knobValue, AUX_MIN, AUX_MAX, -0.1f, 1.5f);
    value = adjustedLogitCurve(value, curveAdjustment, blend);
  }
  return (int)(value + 0.5f); // Round to the nearest integer
}

void processButtons()
{
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    write(", Aux");
    write(i);
    write(": ");
    write(auxInput[i]);

    bool pressed = buttonLevel[i].update(auxInput[i]) == BUTTON_ACTIVE_HIGH;
    if (pressed == buttonState[i])
    {
      continue;
    }
    buttonState[i] = pressed;

    if (BUTTON_TAPS[i])
    {
      // A button that was already on at startup is not a press
      if (buttonsReady)
      {
        startTap(i);
      }
      continue;
    }

    if (pressed && printCurve)
    {
      printAdjustedLogitCurve();
    }
    logOutput(pressed ? 'P' : 'R', i, auxInput[i]);
    outputButton(i, pressed);
    toggleTXLED();
    stateChanged = true;
  }
  buttonsReady = true;
}

void startTap(int button)
{
  tapActive[button] = true;
  tapStart[button] = millis();
  logOutput('P', button, auxInput[button]);
  outputButton(button, true);
  toggleTXLED();
  stateChanged = true;
}

// Let go of finished taps. Runs every loop so a lost signal can't leave one held.
void finishTaps()
{
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    if (tapActive[i] && millis() - tapStart[i] >= TAP_LENGTH)
    {
      tapActive[i] = false;
      logOutput('R', i, auxInput[i]);
      outputButton(i, false);
      sendOutputs();
    }
  }
}

// Log an output to the Serial Monitor to import into Excel as a graph over time.
// Columns: Type (S steering, A accelerator, B brake, P press, R release), Time, Output, Input, Aux3
void logOutput(char type, int output, int input)
{
  if (!serialLoggingEnabled)
    return;
  Serial.print(type);
  Serial.print(F(", "));
  Serial.print(millis());
  Serial.print(F(", "));
  Serial.print(output);
  Serial.print(F(", "));
  Serial.print(input);
  Serial.print(F(", "));
  Serial.println(auxInput[3]);
}

// ----- Controller output -----
// Everything above is shared. These functions are the only difference between the two builds.

#if XBOX_MODE

void beginOutputs()
{
  XInput.setAutoSend(false);
  XInput.setJoystickRange(STEERING_MIN, STEERING_MAX);
  XInput.setTriggerRange(PEDAL_MIN, PEDAL_MAX);
  XInput.begin();
}

void outputSteering(int value) { XInput.setJoystickX(JOY_LEFT, value); }
void outputAccelerator(int value) { XInput.setTrigger(TRIGGER_RIGHT, value); }
void outputBrake(int value) { XInput.setTrigger(TRIGGER_LEFT, value); }
void outputButton(int button, bool pressed) { XInput.setButton(XBOX_BUTTONS[button], pressed); }
void sendOutputs() { XInput.send(); }

#else

void beginOutputs()
{
  Joystick.setSteeringRange(STEERING_MIN, STEERING_MAX);
  Joystick.setThrottleRange(PEDAL_MAX, PEDAL_MIN);
  Joystick.setAcceleratorRange(PEDAL_MAX, PEDAL_MIN);
  Joystick.setBrakeRange(PEDAL_MAX, PEDAL_MIN);

  // Initialize the Joystick with autosend set to false
  Joystick.begin(false);
}

void outputSteering(int value) { Joystick.setSteering(value); }

// F1 reads the throttle axis, NFS reads the accelerator axis
void outputAccelerator(int value)
{
  Joystick.setThrottle(curveMode ? value : 0);
  Joystick.setAccelerator(curveMode ? 0 : value);
}

void outputBrake(int value) { Joystick.setBrake(value); }

void outputButton(int button, bool pressed)
{
  if (curveMode)
  {
    Joystick.setButton(button, pressed);
  }
  else if (pressed)
  {
    Keyboard.press(KEYBOARD_KEYS[button]);
  }
  else
  {
    Keyboard.release(KEYBOARD_KEYS[button]);
  }
}

void sendOutputs() { Joystick.sendState(); }

#endif

void printAdjustedLogitCurve()
{
  // Print the adjustedLogitCurve curve for the range 0-1000
  // With the blends from -.5 to 1.5
  Serial.println(F("-0.5, -0.25, -0.1, i, 0.1, 0.25, 0.5, 0.75, 1.0, 1.25, 1.5"));
  for (int i = 0; i <= 1000; i++)
  {
    float adjustedOutput_n50 = adjustedLogitCurve(i, curveAdjustment, -.5);
    float adjustedOutput_n25 = adjustedLogitCurve(i, curveAdjustment, -.25);
    float adjustedOutput_n10 = adjustedLogitCurve(i, curveAdjustment, -.1);
    float adjustedOutput_10 = adjustedLogitCurve(i, curveAdjustment, .1);
    float adjustedOutput_25 = adjustedLogitCurve(i, curveAdjustment, .25);
    float adjustedOutput_50 = adjustedLogitCurve(i, curveAdjustment, .5);
    float adjustedOutput_75 = adjustedLogitCurve(i, curveAdjustment, .75);
    float adjustedOutput_100 = adjustedLogitCurve(i, curveAdjustment, 1.0);
    float adjustedOutput_125 = adjustedLogitCurve(i, curveAdjustment, 1.25);
    float adjustedOutput_150 = adjustedLogitCurve(i, curveAdjustment, 1.5);

    Serial.print(adjustedOutput_n50);
    Serial.print(", ");
    Serial.print(adjustedOutput_n25);
    Serial.print(", ");
    Serial.print(adjustedOutput_n10);
    Serial.print(", ");
    Serial.print(i);
    Serial.print(", ");
    Serial.print(adjustedOutput_10);
    Serial.print(", ");
    Serial.print(adjustedOutput_25);
    Serial.print(", ");
    Serial.print(adjustedOutput_50);
    Serial.print(", ");
    Serial.print(adjustedOutput_75);
    Serial.print(", ");
    Serial.print(adjustedOutput_100);
    Serial.print(", ");
    Serial.print(adjustedOutput_125);
    Serial.print(", ");
    Serial.print(adjustedOutput_150);
    Serial.println();
  }
}

bool rxLedState = false;
bool txLedState = false;
unsigned long lastToggleRX = 0;
unsigned long lastToggleTX = 0;
const unsigned long toggleInterval = 25;

void toggleRXLED()
{
  unsigned long currentMillis = millis();
  if (currentMillis - lastToggleRX >= toggleInterval)
  {
    rxLedState = !rxLedState;
    digitalWrite(RXLED, rxLedState ? ON : OFF);
    lastToggleRX = currentMillis;
  }
}

void toggleTXLED()
{
  unsigned long currentMillis = millis();
  if (currentMillis - lastToggleTX >= toggleInterval)
  {
    txLedState = !txLedState;
    digitalWrite(TXLED, txLedState ? ON : OFF);
    lastToggleTX = currentMillis;
  }
}

// if the toggleInterval has passed, and no new signal has been received, turn off the LED
void clearLEDs()
{
  unsigned long currentMillis = millis();
  if (rxLedState && currentMillis - lastToggleRX >= toggleInterval)
  {
    rxLedState = false;
    digitalWrite(RXLED, OFF);
    lastToggleRX = currentMillis;
  }
  if (txLedState && currentMillis - lastToggleTX >= toggleInterval)
  {
    txLedState = false;
    digitalWrite(TXLED, OFF);
    lastToggleTX = currentMillis;
  }
}

void write(String message, bool newLine = false)
{
  if (!inputLoggingEnabled)
    return;
  Serial.print(message);
  if (newLine)
  {
    Serial.println();
  }
}

void write(int message, bool newLine = false)
{
  if (!inputLoggingEnabled)
    return;
  char formattedMessage[6]; // 5 characters + null terminator
  sprintf(formattedMessage, "%5d", message);
  Serial.print(formattedMessage);
  if (newLine)
  {
    Serial.println();
  }
}

void write(float message, bool newLine = false)
{
  if (!inputLoggingEnabled)
    return;
  char formattedMessage[10];                   // Adjust size as needed for your float formatting
  sprintf(formattedMessage, "%5.2f", message); // Adjust format as needed
  Serial.print(formattedMessage);
  if (newLine)
  {
    Serial.println();
  }
}

void write(unsigned long message, bool newLine = false)
{
  if (!inputLoggingEnabled)
    return;
  char formattedMessage[10];                  // Adjust size as needed for your long formatting
  sprintf(formattedMessage, "%5ld", message); // Adjust format as needed
  Serial.print(formattedMessage);
  if (newLine)
  {
    Serial.println();
  }
}