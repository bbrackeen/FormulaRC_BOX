/* ----+====***** FormulaRC BOX Pico - What the screen says *****====+----

  Two lines of 16 characters. Plain C++ with no Arduino dependencies (see tests/pico_test.cpp).
*/
#ifndef SCREEN_TEXT_H
#define SCREEN_TEXT_H

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "RcController.h"
#include "Settings.h"

const int SCREEN_WIDTH = 16;

struct ScreenText
{
  char lines[2][SCREEN_WIDTH + 1];
};

class ScreenWriter
{
public:
  // Call often, so that quick taps are noticed
  void watch(const Outputs &out, uint32_t now)
  {
    for (int i = 0; i < BUTTON_COUNT; i++)
    {
      if (!out.buttons[i])
        continue;
      lastOn[i] = now;
      shown[i] = true;
    }
  }

  // True for a moment after the board's pot is turned
  bool showingPot() const { return potShown; }

  ScreenText write(const Settings &settings, const RcController &rc, uint32_t now)
  {
    const Profile &profile = settings.profiles[settings.mode];
    ScreenText text;

    // Mode, then steering quickness or the pedal curve: "1 Xbox   STR 42%"
    char left[24], right[24] = "";
    snprintf(left, sizeof(left), "%d %.14s", settings.mode + 1, profile.name);
    bool pedals = profile.knob == KNOB_PEDALS;
    int percent = pedals ? rc.knobPercent() : rc.quicknessPercent();
    if (rc.outputs().look)
      strcpy(right, rc.outputs().look < 0 ? "<LOOK" : "LOOK>");
    else
      snprintf(right, sizeof(right), "%s%3d%%", pedals ? "PED" : "STR", percent);
    if (strlen(left) + 1 + strlen(right) > SCREEN_WIDTH)
      snprintf(right, sizeof(right), "%d%%", percent);
    if (strlen(left) + 1 + strlen(right) > SCREEN_WIDTH)
      *right = 0;
    join(text.lines[0], left, right);

    // Show the pot on the board for a moment when it's turned
    if (potKnown && rc.potPercent() != lastPot)
    {
      potShown = true;
      potMoved = now;
    }
    potKnown = true;
    lastPot = rc.potPercent();
    potShown = potShown && now - potMoved < POT_SHOW_MS;

    switch (rc.state())
    {
    case RC_WAITING:
      join(text.lines[1], "No receiver", "");
      break;
    case RC_CALIBRATING:
      join(text.lines[1], "Hands off...", "");
      break;
    case RC_LOST:
      join(text.lines[1], "Asleep", "");
      break;
    default:
      if (writeButtons(text.lines[1], settings, now))
        break;
      if (potShown)
      {
        snprintf(right, sizeof(right), "%d%%", rc.potPercent());
        join(text.lines[1], "Steering", right);
      }
      else
        writeControls(text.lines[1], rc.outputs());
    }
    return text;
  }

private:
  static const uint32_t SHOW_MS = 500; // Keep a tap on screen long enough to read
  static const uint32_t POT_SHOW_MS = 1500;

  // left at the left, right at the right, spaces between. Always fills the line.
  static void join(char *line, const char *left, const char *right)
  {
    int leftLength = (int)strlen(left), rightLength = (int)strlen(right);
    for (int i = 0; i < SCREEN_WIDTH; i++)
    {
      int fromRight = i - (SCREEN_WIDTH - rightLength);
      line[i] = fromRight >= 0 ? right[fromRight] : i < leftLength ? left[i] : ' ';
    }
    line[SCREEN_WIDTH] = 0;
  }

  static void buttonLabel(char label[8], const Settings &settings, const ButtonAction &action)
  {
    const char *name = actionName(action);
    if (action.type == ACTION_BURNOUT)
      name = "burn";
    else if (settings.mode == 0 && action.type == ACTION_XBOX && action.code == 5)
      name = "map"; // What these two do in GTA
    else if (settings.mode == 0 && action.type == ACTION_XBOX && action.code == 6)
      name = "nos";
    else if (strncmp(name, "key-", 4) == 0)
      name += 4;
    else if (strncmp(name, "button", 6) == 0)
    {
      snprintf(label, 8, "B%s", name + 6);
      return;
    }
    int i = 0;
    for (; name[i] && i < 5; i++)
      label[i] = (char)toupper((unsigned char)name[i]);
    label[i] = 0;
  }

  // The buttons that are on, for example "BURN NOS"
  bool writeButtons(char *line, const Settings &settings, uint32_t now)
  {
    char text[32] = "";
    for (int i = 0; i < BUTTON_COUNT; i++)
    {
      shown[i] = shown[i] && now - lastOn[i] < SHOW_MS;
      const ButtonAction &action = settings.profiles[settings.mode].buttons[i];
      if (!shown[i] || action.type == ACTION_NONE)
        continue;
      char label[8];
      buttonLabel(label, settings, action);
      if (*text)
        strcat(text, " ");
      strcat(text, label);
    }
    join(line, text, "");
    return *text != 0;
  }

  // Live steering and pedals, for example "R 45%   GAS 100%"
  static void writeControls(char *line, const Outputs &out)
  {
    char left[16] = "", right[16] = "";
    if (out.steering)
      snprintf(left, sizeof(left), "%c%3d%%", out.steering < 0 ? 'L' : 'R', percent(out.steering < 0 ? -out.steering : out.steering));
    if (out.throttle || out.brake)
      snprintf(right, sizeof(right), "%s%4d%%", out.throttle ? "GAS" : "BRK", percent(out.throttle ? out.throttle : out.brake));
    join(line, *left || *right ? left : "Ready", right);
  }

  static int percent(int value) { return (value + 5) / 10; }

  uint32_t lastOn[BUTTON_COUNT] = {0, 0, 0};
  bool shown[BUTTON_COUNT] = {false, false, false};
  int lastPot = 0;
  bool potKnown = false;
  bool potShown = false;
  uint32_t potMoved = 0;
};

#endif
