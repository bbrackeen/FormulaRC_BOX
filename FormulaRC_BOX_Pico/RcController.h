/* ----+====***** FormulaRC BOX Pico - Control logic *****====+----

  RC pulses in, steering, pedals and buttons out. The driving feel matches the Arduino
  Micro version. Plain C++ with no Arduino dependencies (see tests/pico_test.cpp).
*/
#ifndef RC_CONTROLLER_H
#define RC_CONTROLLER_H

#include "RcSignal.h"
#include "Settings.h"

// Receiver channels, in the same order as the Micro's wiring
enum Channel
{
  CH_THROTTLE,
  CH_STEERING,
  CH_BUTTON1,
  CH_BUTTON2,
  CH_BUTTON3,
  CH_KNOB,
  CHANNEL_COUNT
};

enum RcState
{
  RC_WAITING,     // No signal yet
  RC_CALIBRATING, // Measuring the resting positions. Hands off.
  RC_READY,
  RC_LOST // Asleep because the transmitter is off. Everything is let go until it is back.
};

struct Outputs
{
  int16_t steering; // -1000 to 1000
  int16_t throttle; // 0 to 1000
  int16_t brake;    // 0 to 1000
  int16_t look;     // -1000 to 1000, the camera
  bool buttons[BUTTON_COUNT];

  bool operator==(const Outputs &o) const
  {
    for (int i = 0; i < BUTTON_COUNT; i++)
    {
      if (buttons[i] != o.buttons[i])
        return false;
    }
    return steering == o.steering && throttle == o.throttle && brake == o.brake && look == o.look;
  }
};

class RcController
{
public:
  RcController(const Settings &settings)
      : settings(settings), profile(settings.profiles[settings.mode]),
        steeringZone(profile.deadzone, profile.deadzone + 10), throttleZone(profile.deadzone, profile.deadzone + 10)
  {
    letGo();
  }

  RcState state() const { return rcState; }
  const Outputs &outputs() const { return out; }
  float pulse(int channel) const { return channels[channel].filter.value(); }
  int knobPercent() const { return (int)(knob / 10 + 0.5f); }
  int potPercent() const { return (int)(pot / 10 + 0.5f); }
  int quicknessPercent() const { return (int)(quickness() * 100 + 0.5f); }

  // Position of the optional steering quickness pot on the board, 0-1000. 0 if there isn't one.
  void setPot(float position)
  {
    position = position < 20 ? 0 : position > 980 ? 1000 : position; // Make both ends easy to reach
    if (fabs(position - pot) >= 15 || ((position == 0 || position == 1000) && position != pot))
      pot = position;
  }

  // Give it each new pulse width in microseconds, as it arrives
  void pulse(int channel, uint16_t width, uint32_t now)
  {
    if (width < PULSE_VALID_MIN || width > PULSE_VALID_MAX)
      return;
    if (width < PULSE_MIN)
      width = PULSE_MIN;
    if (width > PULSE_MAX)
      width = PULSE_MAX;

    Input &input = channels[channel];
    input.filter.update(width);
    input.lastSeen = now;
    input.seen = true;

    if (channel <= CH_STEERING)
    {
      watch.pulse(channel, now);
      failsafe.pulse(channel, width);
    }
    else if (channel <= CH_BUTTON3 && fabs(level(channel) - watched[channel - CH_BUTTON1]) > 300)
    {
      watched[channel - CH_BUTTON1] = level(channel);
      failsafe.active(now);
    }
    else if (channel == CH_KNOB && fabs(level(channel) - watchedKnob) > 100)
    {
      watchedKnob = level(channel);
      failsafe.active(now);
    }
    if (rcState == RC_CALIBRATING && channel <= CH_STEERING)
      calibrate(channel);
    if (channel == CH_STEERING)
      steeringUpdated = true;
  }

  // Call often. Returns true when the outputs changed.
  bool update(uint32_t now)
  {
    Outputs before = out;

    bool signal = watch.update(now);
    bool parked = failsafe.update(now);
    if (!signal || parked)
    {
      if (rcState == RC_READY)
        rcState = RC_LOST;
      else if (rcState == RC_CALIBRATING)
        rcState = RC_WAITING;
      letGo();
      asleep = true;
      return !(out == before);
    }

    if (asleep)
    {
      asleep = false;
      wokeAt = now;
    }

    if (rcState == RC_WAITING)
    {
      for (int i = 0; i <= CH_STEERING; i++)
        calibration[i] = Calibration();
      rcState = RC_CALIBRATING;
    }
    else if (rcState == RC_LOST)
    {
      rcState = RC_READY;
    }

    if (rcState == RC_CALIBRATING)
    {
      if (calibration[CH_THROTTLE].count < CALIBRATION_TOTAL || calibration[CH_STEERING].count < CALIBRATION_TOTAL)
        return false;
      centers[CH_THROTTLE] = calibration[CH_THROTTLE].center();
      centers[CH_STEERING] = calibration[CH_STEERING].center();
      rcState = RC_READY;
    }

    updateKnob(now);
    updateSteering();
    updatePedals();
    updateLook(now);
    if (now - wokeAt >= WAKE_BUTTON_DELAY)
      updateButtons(now);
    applyBurnout(); // Last, because it overrides the pedals
    return !(out == before);
  }

private:
  static const int PULSE_VALID_MIN = 500;
  static const int PULSE_VALID_MAX = 2500;
  static const int PULSE_MIN = 1000;
  static const int PULSE_MAX = 2000;
  static const int PULSE_CENTER = 1500;
  // Where the X6PM's receiver parks steering and throttle when the transmitter is off.
  // The Micro measured 1504 with its slightly fast clock. Check this on the first Pico.
  static const int FAILSAFE_PULSE = 1500;
  static const int LOOK_SKIP = 200; // Games ignore the first part of the right stick
  static const uint32_t WAKE_BUTTON_DELAY = 500; // The X6PM glitches button 1 as it switches on
  static const uint32_t LOST_MS = 500; // Receivers send about every 20ms

  static const int CALIBRATION_SETTLE = 50; // Pulses ignored first, about 1 second
  static const int CALIBRATION_TOTAL = CALIBRATION_SETTLE + 25;

  // Finds a control's resting position. Uses the standard center if it was being moved.
  struct Calibration
  {
    int count = 0;
    float sum = 0;
    float low = PULSE_MAX;
    float high = PULSE_MIN;

    float center() const
    {
      float average = sum / (CALIBRATION_TOTAL - CALIBRATION_SETTLE);
      if (high - low > 30 || fabs(average - PULSE_CENTER) > 80)
        return PULSE_CENTER;
      return average;
    }
  };

  struct Input
  {
    PulseFilter filter = PulseFilter(0.25f, 20.0f);
    uint32_t lastSeen = 0;
    bool seen = false;
  };

  struct ButtonTracker
  {
    Hysteresis level = Hysteresis(150, 300);
    bool known = false; // False until its first position is known, so that isn't a press
    bool on = false;
    bool tapping = false;
    uint32_t tapStart = 0;
  };

  bool present(int channel, uint32_t now) const
  {
    return channels[channel].seen && now - channels[channel].lastSeen < LOST_MS;
  }

  // Channel position as 0-1000
  float level(int channel) const
  {
    return clampFloat((channels[channel].filter.value() - PULSE_MIN) * 1000.0f / (PULSE_MAX - PULSE_MIN), 0, 1000);
  }

  void letGo()
  {
    out.steering = out.throttle = out.brake = out.look = 0;
    lookArmed = false;
    for (int i = 0; i < BUTTON_COUNT; i++)
    {
      out.buttons[i] = false;
      buttons[i] = ButtonTracker();
    }
  }

  void calibrate(int channel)
  {
    Calibration &c = calibration[channel];
    if (c.count >= CALIBRATION_TOTAL)
      return;
    if (++c.count <= CALIBRATION_SETTLE)
      return;
    float value = channels[channel].filter.value();
    c.sum += value;
    c.low = value < c.low ? value : c.low;
    c.high = value > c.high ? value : c.high;
  }

  void updateKnob(uint32_t now)
  {
    float position = present(CH_KNOB, now) ? level(CH_KNOB) : 0;
    // Follow the knob in small steps so noise doesn't wobble the curves
    if (fabs(position - knob) >= 10)
      knob = position;
    knobOn = knobLevel.update(position);
  }

  // 0-1, from the board's pot, or the transmitter's knob in a mode that uses it for steering.
  // If both are in use, the higher one counts.
  float quickness() const
  {
    float value = profile.knob == KNOB_STEERING && knobOn && knob > pot ? knob : pot;
    return clampFloat(value / 1000.0f, 0, 1);
  }

  // The knob stays where it's left, so it has a wide center, and the camera doesn't move
  // after power-up or sleep until the knob has been at its center.
  void updateLook(uint32_t now)
  {
    float value = 0;
    if (profile.knob == KNOB_LOOK && present(CH_KNOB, now))
    {
      value = lookZone.update((knob - 500) * 2);
      lookArmed = lookArmed || value == 0;
    }
    out.look = lookArmed ? (int16_t)skipGameDeadzone(value, LOOK_SKIP) : 0;
  }

  void updateSteering()
  {
    // Flipped to reverse the servo direction
    float value = steeringZone.update(-pulseToAxis(pulse(CH_STEERING), PULSE_MIN, centers[CH_STEERING], PULSE_MAX));

    float quick = quickness();
    value = applySteeringExponent(value, profile.exponent + (profile.quickExponent - profile.exponent) * quick);
    value = boost.update(value, profile.quickBoost * quick, steeringUpdated);
    steeringUpdated = false;
    out.steering = (int16_t)skipGameDeadzone(value, profile.skip);
  }

  void updatePedals()
  {
    float value = throttleZone.update(pulseToAxis(pulse(CH_THROTTLE), PULSE_MIN, centers[CH_THROTTLE], PULSE_MAX));
    out.throttle = pedal(value > 0 ? value : 0);
    out.brake = pedal(value < 0 ? -value : 0);
  }

  int16_t pedal(float value) const
  {
    // The knob blends from slightly softer than linear (-0.1) to a strong curve (1.5)
    if (profile.knob == KNOB_PEDALS && knobOn)
      value = adjustedLogitCurve(value, 1.0f, -0.1f + knob / 1000.0f * 1.6f);
    return (int16_t)(value + 0.5f);
  }

  void updateButtons(uint32_t now)
  {
    for (int i = 0; i < BUTTON_COUNT; i++)
    {
      ButtonTracker &button = buttons[i];
      int channel = CH_BUTTON1 + i;

      if (!present(channel, now))
      {
        button = ButtonTracker();
        out.buttons[i] = false;
        continue;
      }

      bool on = button.level.update(level(channel)) == (settings.buttonsActiveHigh != 0);
      bool changed = button.known && on != button.on;
      button.known = true;
      button.on = on;

      if (!profile.buttons[i].tap)
      {
        out.buttons[i] = on;
        continue;
      }
      if (changed)
      {
        button.tapping = true;
        button.tapStart = now;
      }
      if (button.tapping && now - button.tapStart >= settings.tapMs)
        button.tapping = false;
      out.buttons[i] = button.tapping;
    }
  }

  void applyBurnout()
  {
    for (int i = 0; i < BUTTON_COUNT; i++)
    {
      if (out.buttons[i] && profile.buttons[i].type == ACTION_BURNOUT)
        out.throttle = out.brake = 1000;
    }
  }

  const Settings &settings;
  const Profile &profile;
  SignalWatch watch = SignalWatch(LOST_MS, 500);
  FailsafeWatch failsafe = FailsafeWatch(FAILSAFE_PULSE, 3, 5000);
  float watched[BUTTON_COUNT] = {0, 0, 0}; // Button positions the last time one changed
  bool asleep = true;
  uint32_t wokeAt = 0;
  RcState rcState = RC_WAITING;
  Outputs out;
  Input channels[CHANNEL_COUNT];
  Calibration calibration[2];
  float centers[2] = {PULSE_CENTER, PULSE_CENTER};
  CenterDeadzone steeringZone;
  CenterDeadzone throttleZone;
  TurnBoost boost = TurnBoost(0.15f);
  bool steeringUpdated = false;
  ButtonTracker buttons[BUTTON_COUNT];
  Hysteresis knobLevel = Hysteresis(15, 40);
  float knob = 0;
  bool knobOn = false;
  float pot = 0;
  float watchedKnob = 0; // Knob position the last time it was turned
  CenterDeadzone lookZone = CenterDeadzone(150, 200);
  bool lookArmed = false;
};

// ----- USB report contents -----

// The 20 byte Xbox 360 controller report
inline void buildXboxReport(const Profile &profile, const Outputs &out, uint8_t report[20])
{
  memset(report, 0, 20);
  report[1] = 20;
  uint16_t bits = 0;
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    if (out.buttons[i] && profile.buttons[i].type == ACTION_XBOX)
      bits |= 1u << profile.buttons[i].code;
  }
  report[2] = bits & 0xFF;
  report[3] = bits >> 8;
  report[4] = (uint8_t)(out.brake * 255L / 1000);
  report[5] = (uint8_t)(out.throttle * 255L / 1000);
  int16_t x = (int16_t)(out.steering * 32767L / 1000);
  report[6] = (uint16_t)x & 0xFF;
  report[7] = (uint16_t)x >> 8;
  int16_t look = (int16_t)(out.look * 32767L / 1000); // Right stick, left and right
  report[10] = (uint16_t)look & 0xFF;
  report[11] = (uint16_t)look >> 8;
}

// Buttons, then throttle, accelerator, brake and steering as 16-bit values.
// Pedals rest at 65535 and fall to 0, the same as the Micro.
inline void buildWheelReport(const Profile &profile, const Outputs &out, uint8_t report[9])
{
  report[0] = 0;
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    if (out.buttons[i] && profile.buttons[i].type == ACTION_JOYSTICK)
      report[0] |= 1u << profile.buttons[i].code;
  }
  bool accelerator = profile.pedalAxis == AXIS_ACCELERATOR;
  uint16_t axes[4] = {
      (uint16_t)(65535L - (accelerator ? 0 : out.throttle) * 65535L / 1000),
      (uint16_t)(65535L - (accelerator ? out.throttle : 0) * 65535L / 1000),
      (uint16_t)(65535L - out.brake * 65535L / 1000),
      (uint16_t)((out.steering + 1000L) * 65535L / 2000)};
  for (int i = 0; i < 4; i++)
  {
    report[1 + i * 2] = axes[i] & 0xFF;
    report[2 + i * 2] = axes[i] >> 8;
  }
}

// Modifier byte, then up to 6 keys
inline void buildKeyReport(const Profile &profile, const Outputs &out, uint8_t &modifier, uint8_t keys[6])
{
  modifier = 0;
  memset(keys, 0, 6);
  int count = 0;
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    if (!out.buttons[i] || profile.buttons[i].type != ACTION_KEY)
      continue;
    uint8_t code = profile.buttons[i].code;
    if (code >= 0xE0)
      modifier |= 1u << (code - 0xE0);
    else
      keys[count++] = code;
  }
}

#endif
