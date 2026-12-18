/* ----+====***** FormulaRC BOX Pico - What the RGB strip shows *****====+----

  Plain C++ with no Arduino dependencies (see tests/pico_test.cpp).
*/
#ifndef STRIP_COLORS_H
#define STRIP_COLORS_H

#include "RcController.h"
#include "Settings.h"

const int STRIP_LEDS = 8;

// The strip runs from USB power along with everything else. No LED's three colors may add
// up to more than this (of 765), which keeps the whole strip under about 50mA.
const int STRIP_LED_LIMIT = 72;

struct Color
{
  uint8_t r, g, b;
};

inline void fillStrip(Color *leds, Color color)
{
  for (int i = 0; i < STRIP_LEDS; i++)
    leds[i] = color;
}

// A color wheel, 0-95, dim enough for the limit above
inline Color rainbow(int position)
{
  int part = position % 96 / 32, up = position % 32;
  uint8_t rising = (uint8_t)up, falling = (uint8_t)(32 - up);
  return part == 0 ? Color{falling, rising, 0} : part == 1 ? Color{0, falling, rising} : Color{rising, 0, falling};
}

// Gas fills the strip from green to red like shift lights. Brake fills it red from the other end.
// A slow rainbow runs while both are let go. While the pot is being turned, give its
// percentage as potBar and the strip becomes a bar showing it.
inline void stripColors(const Settings &settings, const RcController &rc, uint32_t now, Color *leds, int potBar = -1)
{
  const Color off = {0, 0, 0};
  fillStrip(leds, off);

  if (potBar >= 0)
  {
    // The last light of the bar dims, so every few percent shows
    int level = potBar * STRIP_LEDS * 35 / 100;
    for (int i = 0; i < STRIP_LEDS; i++, level -= 35)
    {
      int part = level > 35 ? 35 : level < 0 ? 0 : level;
      leds[i] = part ? Color{(uint8_t)(part * 10 / 35), (uint8_t)(part * 25 / 35), (uint8_t)part} : Color{2, 0, 0};
    }
    return;
  }

  if (rc.state() == RC_CALIBRATING)
  {
    fillStrip(leds, {12, 12, 12});
    return;
  }
  if (rc.state() != RC_READY)
  {
    // One dim light wandering back and forth
    int step = (int)((now / 150) % (2 * STRIP_LEDS - 2));
    leds[step < STRIP_LEDS ? step : 2 * STRIP_LEDS - 2 - step] = {0, 0, 12};
    return;
  }

  const Profile &profile = settings.profiles[settings.mode];
  const Outputs &out = rc.outputs();
  bool burnout = false, nitrous = false;
  for (int i = 0; i < BUTTON_COUNT; i++)
  {
    const ButtonAction &action = profile.buttons[i];
    burnout = burnout || (out.buttons[i] && action.type == ACTION_BURNOUT);
    nitrous = nitrous || (out.buttons[i] && action.type == ACTION_XBOX && action.code == 6); // L3
  }

  if (burnout)
  {
    for (int i = 0; i < STRIP_LEDS; i++)
      leds[i] = (i + now / 80) % 2 ? Color{60, 0, 0} : Color{50, 20, 0};
    return;
  }
  if (nitrous)
  {
    for (int i = 0; i < STRIP_LEDS; i++)
    {
      int tail = (int)((now / 40 + STRIP_LEDS * 1000 - i) % 4); // Streaks running along the strip
      leds[i] = tail == 0 ? Color{10, 20, 40} : tail == 1 ? Color{0, 5, 40} : Color{0, 0, 12};
    }
    return;
  }

  int pedal = out.throttle ? out.throttle : out.brake;
  int lit = (pedal * STRIP_LEDS + 999) / 1000;
  if (pedal < 20) // The trigger's rest position can wander by 1%
  {
    for (int i = 0; i < STRIP_LEDS; i++)
      leds[i] = rainbow((int)(now / 40 % 96) + i * 96 / STRIP_LEDS);
    return;
  }
  for (int i = 0; i < lit; i++)
  {
    if (!out.throttle)
      leds[STRIP_LEDS - 1 - i] = {50, 0, 0};
    else if (i * 2 < STRIP_LEDS)
      leds[i] = {0, 40, 0};
    else if (i * 4 < STRIP_LEDS * 3)
      leds[i] = {40, 25, 0};
    else
      leds[i] = {55, 0, 0};
  }
}

#endif
