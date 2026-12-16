/* ----+====***** FormulaRC BOX - RC signal conditioning *****====+----

  Turns noisy RC pulse widths into steady control values.
  Plain C++ with no Arduino dependencies, so it can be tested on a PC
  (see tests/signal_test.cpp).
*/
#ifndef RC_SIGNAL_H
#define RC_SIGNAL_H

#include <math.h>
#include <stdint.h>

inline float clampFloat(float x, float low, float high)
{
  return x < low ? low : (x > high ? high : x);
}

/* Median-of-3 followed by adaptive smoothing.
 * The median throws away single bad pulses. The smoothing is heavy for small
 * changes (noise) and switches off for large ones (you moved the control).
 */
class PulseFilter
{
public:
  // minAlpha: 0-1, smoothing applied to tiny changes. Lower = steadier, slower.
  // fastDelta: a change of this many microseconds passes straight through.
  PulseFilter(float minAlpha, float fastDelta) : minAlpha(minAlpha), fastDelta(fastDelta) {}

  float update(uint16_t pulse)
  {
    if (!primed)
    {
      previous[0] = previous[1] = pulse;
      smoothed = pulse;
      primed = true;
    }

    float median = median3(previous[0], previous[1], pulse);
    previous[0] = previous[1];
    previous[1] = pulse;

    float delta = median - smoothed;
    float alpha = clampFloat(fabs(delta) / fastDelta, minAlpha, 1.0f);
    smoothed += delta * alpha;
    return smoothed;
  }

  float value() const { return smoothed; }
  bool ready() const { return primed; } // Has seen at least one pulse

private:
  static uint16_t median3(uint16_t a, uint16_t b, uint16_t c)
  {
    if (a > b)
    {
      uint16_t t = a;
      a = b;
      b = t;
    }
    if (c <= a)
      return a;
    return c < b ? c : b;
  }

  float minAlpha;
  float fastDelta;
  uint16_t previous[2] = {0, 0};
  float smoothed = 0;
  bool primed = false;
};

// On/off decision with separate thresholds, so a value near one can't chatter.
class Hysteresis
{
public:
  Hysteresis(float offBelow, float onAbove) : offBelow(offBelow), onAbove(onAbove) {}

  bool update(float value)
  {
    if (on && value < offBelow)
      on = false;
    else if (!on && value > onAbove)
      on = true;
    return on;
  }

private:
  float offBelow;
  float onAbove;
  bool on = false;
};

// Center deadzone for a -1000 to 1000 axis. Output is rescaled so travel starts
// near 0 at the deadzone edge and still reaches the full 1000.
class CenterDeadzone
{
public:
  CenterDeadzone(float enter, float exit) : enter(enter), moving(enter, exit) {}

  float update(float value)
  {
    float magnitude = fabs(value);
    if (!moving.update(magnitude))
      return 0;

    float scaled = clampFloat((magnitude - enter) / (1000.0f - enter) * 1000.0f, 0.0f, 1000.0f);
    return value < 0 ? -scaled : scaled;
  }

private:
  float enter;
  Hysteresis moving;
};

/* Pushes the stick further while the wheel is turning, then settles back to the real
 * position within about a fifth of a second. This works against games that ease the
 * steering in slowly for thumbstick players.
 */
class TurnBoost
{
public:
  // follow: 0-1 per pulse, how quickly the push fades
  TurnBoost(float follow) : follow(follow) {}

  // Call once per update. newPulse is true only when the steering channel has new data.
  float update(float value, float strength, bool newPulse)
  {
    if (newPulse)
      trailing += (value - trailing) * follow;

    float out = clampFloat(value + (value - trailing) * strength, -1000.0f, 1000.0f);
    // Letting go may cut the steering early, but must never steer the other way
    return out * value > 0 ? out : 0;
  }

private:
  float follow;
  float trailing = 0;
};

// Convert a pulse width to -1000 to 1000 around a calibrated center.
inline float pulseToAxis(float pulse, float pulseMin, float center, float pulseMax)
{
  float span = pulse >= center ? pulseMax - center : center - pulseMin;
  return clampFloat((pulse - center) / span * 1000.0f, -1000.0f, 1000.0f);
}

// Exponential steering curve, -1000 to 1000
inline float applySteeringExponent(float value, float exponent)
{
  float curved = pow(fabs(value) / 1000.0f, exponent) * 1000.0f;
  return value < 0 ? -curved : curved;
}

// The logit function output range is approximately -6 to +6 for inputs near 0 and 1
// We map this to 0-1000 by: (logitOutput + 6) / 12 * 1000
const float LOGIT_OUTPUT_MIN = -6.0f;   // Minimum expected logit output
const float LOGIT_OUTPUT_RANGE = 12.0f; // Range of logit output (from -6 to +6)
const float OUTPUT_SCALE = 1000.0f;     // Scale to output range 0-1000

// The logit curve is almost vertical near zero. Fade it in over this much of the
// pedal travel (0-1) so light throttle starts gently instead of jumping.
const float CURVE_FADE_IN = 0.10f;

inline float logit(float x)
{
  // Ensure x is within (0, 1) to avoid division by zero or negative values under log
  x = clampFloat(x, 0.0001f, 0.9999f);
  return log(x / (1 - x));
}

// Logit pedal curve, 0-1000 in and out. blendFactor 0 is linear, 1 is fully curved.
inline float adjustedLogitCurve(float input, float adjustment, float blendFactor)
{
  float normalizedInput = clampFloat(input / OUTPUT_SCALE, 0.0f, 1.0f);
  float curved = (logit(normalizedInput) * adjustment - LOGIT_OUTPUT_MIN) / LOGIT_OUTPUT_RANGE * OUTPUT_SCALE;
  curved = clampFloat(curved, 0.0f, OUTPUT_SCALE);

  if (normalizedInput < CURVE_FADE_IN)
    blendFactor *= normalizedInput / CURVE_FADE_IN;

  float blended = blendFactor * curved + (1.0f - blendFactor) * input;
  return clampFloat(blended, 0.0f, OUTPUT_SCALE);
}

// Games ignore the first part of an Xbox stick's travel. Start just past it so
// small steering corrections register. value: -1000 to 1000, skip: 0-1000.
inline float skipGameDeadzone(float value, float skip)
{
  if (value == 0)
    return 0;
  float out = skip + fabs(value) * (1000.0f - skip) / 1000.0f;
  return value < 0 ? -out : out;
}

#endif
