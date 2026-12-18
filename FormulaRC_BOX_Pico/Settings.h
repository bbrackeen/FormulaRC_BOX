/* ----+====***** FormulaRC BOX Pico - Modes and settings *****====+----

  Each mode is a Profile. All four can be changed from the serial console and are
  saved on the board. Plain C++ with no Arduino dependencies (see tests/pico_test.cpp).
*/
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

const int MODE_COUNT = 4;
const int BUTTON_COUNT = 3;

// What the box pretends to be on USB
const uint8_t OUTPUT_XBOX = 0;
const uint8_t OUTPUT_WHEEL = 1;

// What the transmitter's knob adjusts
const uint8_t KNOB_NONE = 0;
const uint8_t KNOB_STEERING = 1; // 0 is gentle, full is quick
const uint8_t KNOB_PEDALS = 2;   // 0 is linear, full is the strongest pedal curve
const uint8_t KNOB_LOOK = 3;     // Turns the camera (right stick). Xbox modes only.

// Which wheel axis the throttle drives. F1 reads throttle, NFS reads accelerator.
const uint8_t AXIS_THROTTLE = 0;
const uint8_t AXIS_ACCELERATOR = 1;

const uint8_t ACTION_NONE = 0;
const uint8_t ACTION_XBOX = 1;     // code is the bit number in the Xbox report
const uint8_t ACTION_JOYSTICK = 2; // code is the button number, from 0
const uint8_t ACTION_KEY = 3;      // code is the USB keyboard usage
const uint8_t ACTION_BURNOUT = 4;  // Throttle and brake at 100% while the button is on

struct ButtonAction
{
  uint8_t type;
  uint8_t code;
  uint8_t tap; // 1: short tap on every press. 0: held while the button is on.
};

struct Profile
{
  char name[16];
  uint8_t output;
  uint8_t knob;
  uint8_t pedalAxis;
  ButtonAction buttons[BUTTON_COUNT];
  float exponent;      // Steering curve. 1 is linear, higher is gentler near center
  float quickExponent; // Steering curve at full knob
  float quickBoost;    // Extra push while turning, at full knob
  float skip;          // Start steering here (0-1000) to clear the game's own deadzone
  float deadzone;      // Center deadzone (0-1000) for steering and throttle
};

struct Settings
{
  uint32_t magic;
  uint16_t version;
  uint16_t size;
  uint8_t mode;              // Active mode, from 0
  uint8_t buttonsActiveHigh; // 0 for the DumboRC X6PM, whose buttons read high when off
  uint16_t tapMs;
  Profile profiles[MODE_COUNT];
  uint32_t checksum; // Must stay last
};

const uint32_t SETTINGS_MAGIC = 0x46524342; // "FRCB"
const uint16_t SETTINGS_VERSION = 2;        // Raise this when the layout or defaults change

// ----- Names -----

struct NamedAction
{
  const char *name;
  uint8_t type;
  uint8_t code;
};

const NamedAction ACTIONS[] = {
    {"none", ACTION_NONE, 0},
    {"burnout", ACTION_BURNOUT, 0},
    {"up", ACTION_XBOX, 0},
    {"down", ACTION_XBOX, 1},
    {"left", ACTION_XBOX, 2},
    {"right", ACTION_XBOX, 3},
    {"menu", ACTION_XBOX, 4},
    {"view", ACTION_XBOX, 5},
    {"l3", ACTION_XBOX, 6},
    {"r3", ACTION_XBOX, 7},
    {"lb", ACTION_XBOX, 8},
    {"rb", ACTION_XBOX, 9},
    {"a", ACTION_XBOX, 12},
    {"b", ACTION_XBOX, 13},
    {"x", ACTION_XBOX, 14},
    {"y", ACTION_XBOX, 15},
    {"button1", ACTION_JOYSTICK, 0},
    {"button2", ACTION_JOYSTICK, 1},
    {"button3", ACTION_JOYSTICK, 2},
    {"button4", ACTION_JOYSTICK, 3},
    {"key-down", ACTION_KEY, 0x51},
    {"key-up", ACTION_KEY, 0x52},
    {"key-left", ACTION_KEY, 0x50},
    {"key-right", ACTION_KEY, 0x4F},
    {"key-space", ACTION_KEY, 0x2C},
    {"key-enter", ACTION_KEY, 0x28},
    {"key-escape", ACTION_KEY, 0x29},
    {"key-tab", ACTION_KEY, 0x2B},
    {"key-shift", ACTION_KEY, 0xE1},
    {"key-ctrl", ACTION_KEY, 0xE0},
    {"key-alt", ACTION_KEY, 0xE2},
};
const int ACTION_COUNT = sizeof(ACTIONS) / sizeof(ACTIONS[0]);

inline const char *actionName(const ButtonAction &action)
{
  static char letter[] = "key-a";
  if (action.type == ACTION_KEY && action.code >= 0x04 && action.code <= 0x1D)
  {
    letter[4] = 'a' + (action.code - 0x04);
    return letter;
  }
  for (int i = 0; i < ACTION_COUNT; i++)
  {
    if (ACTIONS[i].type == action.type && ACTIONS[i].code == action.code)
      return ACTIONS[i].name;
  }
  return "none";
}

inline bool findAction(const char *name, ButtonAction &action)
{
  if (strncmp(name, "key-", 4) == 0 && name[4] >= 'a' && name[4] <= 'z' && name[5] == 0)
  {
    action.type = ACTION_KEY;
    action.code = 0x04 + (name[4] - 'a');
    return true;
  }
  for (int i = 0; i < ACTION_COUNT; i++)
  {
    if (strcmp(ACTIONS[i].name, name) == 0)
    {
      action.type = ACTIONS[i].type;
      action.code = ACTIONS[i].code;
      return true;
    }
  }
  return false;
}

// Number settings, with the range the console accepts
struct NumberField
{
  const char *name;
  float Profile::*value;
  float low;
  float high;
};

const NumberField NUMBER_FIELDS[] = {
    {"exponent", &Profile::exponent, 0.5f, 3.0f},
    {"quick-exponent", &Profile::quickExponent, 0.5f, 3.0f},
    {"quick-boost", &Profile::quickBoost, 0.0f, 2.0f},
    {"skip", &Profile::skip, 0.0f, 400.0f},
    {"deadzone", &Profile::deadzone, 0.0f, 200.0f},
};
const int NUMBER_FIELD_COUNT = sizeof(NUMBER_FIELDS) / sizeof(NUMBER_FIELDS[0]);

// Settings chosen from a list of words
struct ChoiceField
{
  const char *name;
  uint8_t Profile::*value;
  const char *choices[4];
};

const ChoiceField CHOICE_FIELDS[] = {
    {"output", &Profile::output, {"xbox", "wheel", nullptr, nullptr}},
    {"knob", &Profile::knob, {"none", "steering", "pedals", "look"}},
    {"throttle", &Profile::pedalAxis, {"throttle", "accelerator", nullptr, nullptr}},
};
const int CHOICE_FIELD_COUNT = sizeof(CHOICE_FIELDS) / sizeof(CHOICE_FIELDS[0]);

// ----- Defaults -----

inline Settings defaultSettings()
{
  Settings s;
  memset(&s, 0, sizeof(s));
  s.magic = SETTINGS_MAGIC;
  s.version = SETTINGS_VERSION;
  s.size = sizeof(Settings);
  s.mode = 0;
  s.buttonsActiveHigh = 0;
  s.tapMs = 100;

  // Mode 1: GTA 6 and other games that expect a gamepad. Drives like the Micro's Xbox build,
  // with steering quickness on the board's pot so the transmitter's knob can turn the camera.
  Profile xbox = {"Xbox", OUTPUT_XBOX, KNOB_LOOK, AXIS_THROTTLE,
                  {{ACTION_XBOX, 5, 1}, {ACTION_BURNOUT, 0, 0}, {ACTION_XBOX, 6, 0}}, // View, burnout, L3
                  1.64f, 0.9f, 0.6f, 150, 25};
  // Mode 2: F1, Assetto Corsa. Matches the Micro's wheel build with the knob up.
  Profile sim = {"Sim wheel", OUTPUT_WHEEL, KNOB_PEDALS, AXIS_THROTTLE,
                 {{ACTION_JOYSTICK, 0, 0}, {ACTION_JOYSTICK, 1, 0}, {ACTION_JOYSTICK, 2, 0}},
                 1.64f, 0.9f, 0.6f, 0, 25};
  // Mode 3: Need for Speed 2016. Matches the Micro's wheel build with the knob at 0.
  Profile arcade = {"Arcade wheel", OUTPUT_WHEEL, KNOB_NONE, AXIS_ACCELERATOR,
                    {{ACTION_KEY, 0x51, 0}, {ACTION_KEY, 0x2C, 0}, {ACTION_KEY, 0xE1, 0}}, // Down, Space, Shift
                    1.64f, 0.9f, 0.6f, 0, 25};
  // Mode 4: yours to change. Starts as an Xbox controller with linear steering.
  Profile custom = xbox;
  strcpy(custom.name, "Custom");
  custom.exponent = 1.0f;

  s.profiles[0] = xbox;
  s.profiles[1] = sim;
  s.profiles[2] = arcade;
  s.profiles[3] = custom;
  return s;
}

// ----- Checking and storage -----

inline uint32_t settingsChecksum(const Settings &s)
{
  const uint8_t *bytes = (const uint8_t *)&s;
  uint32_t hash = 2166136261u; // FNV-1a
  for (size_t i = 0; i < offsetof(Settings, checksum); i++)
    hash = (hash ^ bytes[i]) * 16777619u;
  return hash;
}

// The console only works in a wheel mode, so one must always exist
inline bool hasWheelMode(const Settings &s)
{
  for (int i = 0; i < MODE_COUNT; i++)
  {
    if (s.profiles[i].output == OUTPUT_WHEEL)
      return true;
  }
  return false;
}

inline bool settingsValid(const Settings &s)
{
  return s.magic == SETTINGS_MAGIC && s.version == SETTINGS_VERSION && s.size == sizeof(Settings) &&
         s.checksum == settingsChecksum(s) && s.mode < MODE_COUNT && hasWheelMode(s);
}

// ----- Changing one setting by name. Returns an error message, or nullptr if it worked. -----

inline bool parseNumber(const char *text, float &value)
{
  bool negative = *text == '-';
  if (negative)
    text++;
  float result = 0, place = 0;
  int digits = 0;
  for (; *text; text++)
  {
    if (*text == '.' && place == 0)
      place = 1;
    else if (*text >= '0' && *text <= '9')
    {
      digits++;
      result = result * 10 + (*text - '0');
      place *= 10;
    }
    else
      return false;
  }
  if (digits == 0 || digits > 7)
    return false;
  if (place > 0)
    result /= place;
  value = negative ? -result : result;
  return true;
}

inline const char *setField(Settings &s, int mode, const char *name, const char *text)
{
  if (mode < 0 || mode >= MODE_COUNT)
    return "mode must be 1-4";

  for (int i = 0; i < NUMBER_FIELD_COUNT; i++)
  {
    const NumberField &field = NUMBER_FIELDS[i];
    if (strcmp(field.name, name) != 0)
      continue;
    float value;
    if (!parseNumber(text, value))
      return "that is not a number";
    if (value < field.low || value > field.high)
      return "that number is out of range";
    s.profiles[mode].*field.value = value;
    return nullptr;
  }

  for (int i = 0; i < CHOICE_FIELD_COUNT; i++)
  {
    const ChoiceField &field = CHOICE_FIELDS[i];
    if (strcmp(field.name, name) != 0)
      continue;
    for (uint8_t choice = 0; choice < 4 && field.choices[choice]; choice++)
    {
      if (strcmp(field.choices[choice], text) != 0)
        continue;
      uint8_t previous = s.profiles[mode].*field.value;
      s.profiles[mode].*field.value = choice;
      if (!hasWheelMode(s))
      {
        s.profiles[mode].*field.value = previous;
        return "keep at least one wheel mode, or you can't reach these settings again";
      }
      // Xbox buttons mean nothing to a wheel and the other way round, so start from that type's defaults
      if (field.value == &Profile::output && choice != previous)
      {
        Settings defaults = defaultSettings();
        memcpy(s.profiles[mode].buttons, defaults.profiles[choice == OUTPUT_XBOX ? 0 : 1].buttons, sizeof(defaults.profiles[0].buttons));
      }
      return nullptr;
    }
    return "that is not one of the choices";
  }
  return "no setting with that name";
}

inline const char *setButton(Settings &s, int mode, int button, const char *name, const char *style)
{
  if (mode < 0 || mode >= MODE_COUNT)
    return "mode must be 1-4";
  if (button < 0 || button >= BUTTON_COUNT)
    return "button must be 1-3";
  ButtonAction action = s.profiles[mode].buttons[button];
  if (!findAction(name, action))
    return "no button or key with that name";
  if (strcmp(style, "tap") == 0)
    action.tap = 1;
  else if (strcmp(style, "hold") == 0)
    action.tap = 0;
  else if (*style)
    return "use tap or hold";

  if (action.type == ACTION_BURNOUT)
  {
    if (strcmp(style, "tap") == 0)
      return "burnout stays on while the button is on, so it can't be a tap";
    action.tap = 0;
    s.profiles[mode].buttons[button] = action;
    return nullptr;
  }

  bool xboxAction = action.type == ACTION_XBOX;
  bool xboxMode = s.profiles[mode].output == OUTPUT_XBOX;
  if (action.type != ACTION_NONE && xboxAction != xboxMode)
    return xboxMode ? "this mode is an Xbox controller, so use an Xbox button" : "this mode is a wheel, so use button1-4 or a key";
  s.profiles[mode].buttons[button] = action;
  return nullptr;
}

#endif
