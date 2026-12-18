/* Tests for the Pico firmware's logic. Runs on a PC, no hardware needed.
     cl /EHsc tests\pico_test.cpp      or      g++ tests/pico_test.cpp -o pico_test
*/
#include <stdio.h>
#include <stdlib.h>
#include <string>

#include "../FormulaRC_BOX_Pico/Console.h"
#include "../FormulaRC_BOX_Pico/RcController.h"
#include "../FormulaRC_BOX_Pico/ScreenText.h"
#include "../FormulaRC_BOX_Pico/StripColors.h"

int failures = 0;
void check(bool ok, const char *what)
{
  printf("%s  %s\n", ok ? "pass" : "FAIL", what);
  if (!ok)
    failures++;
}

// Feeds a controller a 50Hz receiver, calling update() every millisecond like the sketch does
struct Rig
{
  RcController rc;
  uint32_t now = 1000;
  int width[CHANNEL_COUNT] = {1500, 1500, 2000, 2000, 2000, 1000}; // Buttons rest high
  bool connected[CHANNEL_COUNT] = {true, true, true, true, true, true};
  int noise = 0;
  int changes = 0;

  Rig(const Settings &s) : rc(s) {}

  void run(int ms)
  {
    for (int t = 0; t < ms; t++, now++)
    {
      if (now % 20 == 0)
      {
        for (int c = 0; c < CHANNEL_COUNT; c++)
        {
          if (connected[c])
            rc.pulse(c, width[c] + (noise ? rand() % (2 * noise + 1) - noise : 0), now);
        }
      }
      if (rc.update(now))
        changes++;
    }
  }
};

Settings inMode(int mode)
{
  Settings s = defaultSettings();
  s.mode = mode;
  return s;
}

int axis(const uint8_t *report, int index) { return report[1 + index * 2] | report[2 + index * 2] << 8; }

std::string printed;
void capture(const char *text) { printed += text; }

ConsoleRequest type(Console &console, const char *text)
{
  printed = "";
  ConsoleRequest request = REQUEST_NONE;
  for (; *text; text++)
    request = console.receive(*text);
  return request;
}

// The Micro's steering and pedal steps, written out as they are in FormulaRC_BOX.ino
bool matchesMicro(int mode)
{
  Settings s = inMode(mode);
  bool xbox = s.profiles[mode].output == OUTPUT_XBOX;
  if (xbox)
    s.profiles[mode].knob = KNOB_STEERING; // The Micro has no pot or camera control
  bool pedalCurve = s.profiles[mode].knob == KNOB_PEDALS;
  RcController rc(s);
  for (uint32_t t = 0; t < 2000; t += 20)
  {
    for (int c = 0; c < CHANNEL_COUNT; c++)
      rc.pulse(c, 1500, t);
    rc.update(t);
  }

  PulseFilter steering(0.25f, 20), throttle(0.25f, 20), knobFilter(0.25f, 20);
  for (int i = 0; i < 100; i++)
  {
    steering.update(1500);
    throttle.update(1500);
    knobFilter.update(1500);
  }
  CenterDeadzone steeringZone(25, 35), throttleZone(25, 35);
  TurnBoost boost(0.15f);
  Hysteresis knobLevel(15, 40);
  knobLevel.update(500);
  float knobValue = 500;
  int s1 = 1500, s2 = 1500, s3 = 1500;

  for (uint32_t t = 2000; t < 400000; t += 20)
  {
    s1 = (int)clampFloat(s1 + rand() % 201 - 100, 1000, 2000);
    s2 = (int)clampFloat(s2 + rand() % 201 - 100, 1000, 2000);
    s3 = (int)clampFloat(s3 + rand() % 61 - 30, 1000, 2000);
    rc.pulse(CH_STEERING, s1, t);
    rc.pulse(CH_THROTTLE, s2, t);
    rc.pulse(CH_KNOB, s3, t);
    rc.update(t);

    steering.update(s1);
    throttle.update(s2);
    float knob = knobFilter.update(s3) - 1000;
    if (fabs(knob - knobValue) >= 10)
      knobValue = knob;
    bool on = knobLevel.update(knob);

    float value = steeringZone.update(-pulseToAxis(steering.value(), 1000, 1500, 2000));
    float quick = xbox && on ? clampFloat(knobValue / 1000, 0, 1) : 0;
    value = applySteeringExponent(value, 1.64f + (0.9f - 1.64f) * quick);
    if (xbox)
      value = skipGameDeadzone(boost.update(value, 0.6f * quick, true), 150);

    float pedal = throttleZone.update(pulseToAxis(throttle.value(), 1000, 1500, 2000));
    float amount = fabs(pedal);
    if (pedalCurve && on)
      amount = adjustedLogitCurve(amount, 1.0f, -0.1f + knobValue / 1000 * 1.6f);
    int expected = (int)(amount + 0.5f);

    const Outputs &out = rc.outputs();
    int actual = pedal >= 0 ? out.throttle : out.brake;
    // Allow 2 in 1000: the Micro rounds the knob to whole numbers
    if (abs(out.steering - (int)value) > 2 || abs(actual - expected) > 2)
    {
      printf("  at %u: steering %d wanted %d, pedal %d wanted %d\n", t, out.steering, (int)value, actual, expected);
      return false;
    }
  }
  return true;
}

void testDriving()
{
  for (int mode = 0; mode < MODE_COUNT - 1; mode++)
    check(matchesMicro(mode), (std::string("same steering and pedals as the Micro: ") + defaultSettings().profiles[mode].name).c_str());

  Settings s = inMode(0);
  Rig rig(s);
  rig.noise = 4;
  rig.width[CH_STEERING] = 1530; // Off center, as trim would leave it
  rig.width[CH_KNOB] = 1450;
  rig.run(5000);
  check(rig.rc.state() == RC_READY, "ready after calibration");
  rig.changes = 0;
  rig.run(60000);
  check(rig.changes == 0, "noisy signal at rest: nothing sent in a minute");

  rig.width[CH_STEERING] = 1000;
  rig.width[CH_THROTTLE] = 2000;
  rig.noise = 0;
  rig.run(500);
  check(rig.rc.outputs().steering == 1000 && rig.rc.outputs().throttle == 1000 && rig.rc.outputs().brake == 0, "full right and full throttle");
  rig.width[CH_STEERING] = 2000;
  rig.width[CH_THROTTLE] = 1000;
  rig.run(500);
  check(rig.rc.outputs().steering == -1000 && rig.rc.outputs().throttle == 0 && rig.rc.outputs().brake == 1000, "full left and full brake");
}

void testSignalLoss()
{
  Settings s = inMode(0);
  Rig rig(s);
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = false;
  rig.run(1000);
  check(rig.rc.state() == RC_WAITING && rig.changes == 0, "nothing sent before the receiver starts");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = true;
  rig.run(3000);

  rig.width[CH_THROTTLE] = 2000;
  rig.width[CH_BUTTON3] = 1000;
  rig.run(500);
  check(rig.rc.outputs().throttle == 1000 && rig.rc.outputs().buttons[2], "throttle and button held");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = false;
  rig.run(600);
  const Outputs &out = rig.rc.outputs();
  check(rig.rc.state() == RC_LOST && out.throttle == 0 && out.steering == 0 && !out.buttons[2], "signal lost: everything let go within 0.6s");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = true;
  rig.run(300);
  check(rig.rc.state() == RC_LOST && out.throttle == 0, "still asleep until the signal is steady");
  rig.run(400);
  check(rig.rc.state() == RC_READY && out.throttle == 1000, "signal back: works again without calibrating");

  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = false;
  rig.run(2000);
  rig.changes = 0;
  for (int i = 0; i < 2000; i++) // Random bursts of junk, as interference would make
  {
    for (int c = 0; c < CHANNEL_COUNT; c++)
    {
      rig.connected[c] = rand() % 2;
      rig.width[c] = 600 + rand() % 1800;
    }
    rig.run(20 * (1 + rand() % 5));
    for (int c = 0; c < CHANNEL_COUNT; c++)
      rig.connected[c] = false;
    rig.run(200 + rand() % 1000);
  }
  check(rig.changes == 0, "asleep: 25 minutes of interference moves nothing");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = true;
  rig.width[CH_STEERING] = 1500;
  rig.width[CH_THROTTLE] = 2000;
  for (int c = CH_BUTTON1; c <= CH_BUTTON3; c++)
    rig.width[c] = 2000;
  rig.run(1000);
  check(out.throttle == 1000, "wakes up normally after interference");
  rig.run(200);
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = false;
  rig.run(200);
  check(out.throttle == 1000, "a 0.2s dropout while driving is ignored");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = true;
  rig.run(200);

  rig.connected[CH_THROTTLE] = false;
  rig.run(600);
  check(out.throttle == 0, "one broken throttle wire lets go of the throttle");

  Rig sparse(s);
  for (int c = CH_BUTTON1; c < CHANNEL_COUNT; c++)
    sparse.connected[c] = false;
  sparse.width[CH_THROTTLE] = 1500;
  sparse.run(3000);
  sparse.width[CH_THROTTLE] = 2000;
  sparse.run(300);
  check(sparse.rc.outputs().throttle == 1000 && !sparse.rc.outputs().buttons[2], "drives with the buttons and knob unplugged");
}

void testButtons()
{
  Settings s = inMode(0);
  Rig rig(s);
  rig.width[CH_BUTTON1] = 1000; // Already on at power-up
  rig.run(3000);
  const Outputs &out = rig.rc.outputs();
  bool tapped = false;
  rig.width[CH_BUTTON1] = 1000;
  for (int i = 0; i < 200; i++)
  {
    rig.run(1);
    tapped |= out.buttons[0];
  }
  check(!tapped, "a tap button that is on at power-up is not a press");

  int held = 0;
  rig.width[CH_BUTTON1] = 2000;
  for (int i = 0; i < 600; i++)
  {
    rig.run(1);
    held += out.buttons[0];
  }
  check(held >= 95 && held <= 105, "switching off taps for 100ms");
  held = 0;
  rig.width[CH_BUTTON1] = 1000;
  for (int i = 0; i < 600; i++)
  {
    rig.run(1);
    held += out.buttons[0];
  }
  check(held >= 95 && held <= 105, "switching on taps for 100ms");

  rig.width[CH_BUTTON3] = 1000;
  rig.run(2000);
  check(out.buttons[2], "a hold button stays on");
  rig.width[CH_BUTTON3] = 2000;
  rig.run(200);
  check(!out.buttons[2], "a hold button lets go when switched off");
}

void testBurnout()
{
  Settings s = inMode(0);
  Rig rig(s);
  rig.run(3000);
  const Outputs &out = rig.rc.outputs();
  rig.width[CH_BUTTON2] = 1000;
  rig.width[CH_STEERING] = 1000;
  rig.run(300);
  uint8_t report[20];
  buildXboxReport(s.profiles[0], out, report);
  check(report[4] == 255 && report[5] == 255 && report[2] == 0 && report[3] == 0, "burnout: both triggers full, no buttons pressed");
  check(out.steering == 1000, "burnout: steering still works");
  rig.width[CH_THROTTLE] = 1000;
  rig.run(300);
  check(out.throttle == 1000 && out.brake == 1000, "burnout: the real trigger can't interrupt it");
  rig.width[CH_THROTTLE] = 2000;
  rig.run(300);
  rig.width[CH_BUTTON2] = 2000;
  rig.run(200);
  check(out.throttle == 1000 && out.brake == 0, "burnout off: launches if the throttle is held");
  rig.width[CH_THROTTLE] = 1500;
  rig.run(300);
  check(out.throttle == 0 && out.brake == 0, "burnout off: pedals back to rest");
  rig.width[CH_BUTTON2] = 1000;
  rig.run(300);
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = false;
  rig.run(600);
  check(out.throttle == 0 && out.brake == 0, "burnout: lost signal lets go");
}

// The X6PM's receiver with the transmitter off, as recorded: both controls parked, buttons repeating
void testTransmitterOff()
{
  Settings s = inMode(0);
  Rig rig(s);
  rig.width[CH_THROTTLE] = 1508; // Live rest positions, a little off from the parked ones
  rig.width[CH_STEERING] = 1494;
  rig.run(3000);
  const Outputs &out = rig.rc.outputs();
  rig.width[CH_BUTTON3] = 1000; // Nitrous and burnout on
  rig.width[CH_BUTTON2] = 1000;
  rig.run(60000);
  check(out.buttons[2] && out.throttle == 1000 && out.brake == 1000, "transmitter on, hands off: buttons stay on for a minute");

  rig.width[CH_STEERING] = 1160;
  rig.run(1000);
  rig.width[CH_STEERING] = rig.width[CH_THROTTLE] = 1500; // Switched off
  rig.run(6500);
  check(rig.rc.state() == RC_LOST && !out.buttons[2] && out.throttle == 0 && out.brake == 0 && out.steering == 0, "transmitter off: buttons let go within 6.5s");

  rig.changes = 0;
  for (int i = 0; i < 180000; i++) // Timing noise only makes pulses longer
  {
    rig.width[CH_STEERING] = 1500 + (rand() % 4 ? 0 : rand() % 24);
    rig.width[CH_THROTTLE] = 1500 + (rand() % 4 ? 0 : rand() % 24);
    rig.run(20);
  }
  check(rig.changes == 0, "transmitter off: nothing moves in an hour");

  rig.width[CH_BUTTON2] = rig.width[CH_BUTTON3] = 2000; // Switched on again, buttons start off
  rig.width[CH_THROTTLE] = 1508;
  rig.width[CH_STEERING] = 1494;
  rig.changes = 0;
  rig.run(1100);
  check(rig.rc.state() == RC_READY && rig.changes == 0, "transmitter on again: awake in about a second, nothing pressed");

  // As recorded: the Map channel reads "pressed" for a moment as the transmitter switches on
  int stray = 0;
  for (int length = 20; length <= 200; length += 20)
  {
    rig.width[CH_STEERING] = rig.width[CH_THROTTLE] = 1500;
    rig.run(7000 + length);
    rig.changes = 0;
    rig.width[CH_BUTTON1] = 988;
    rig.width[CH_THROTTLE] = 1508;
    rig.width[CH_STEERING] = 1494;
    rig.run(length);
    rig.width[CH_BUTTON1] = 2000;
    rig.run(2000);
    stray += rig.changes;
  }
  check(stray == 0, "transmitter on again: its switch-on glitch doesn't tap Map");
  rig.width[CH_BUTTON1] = 1000;
  rig.run(60);
  check(out.buttons[0], "a real Map press still works after that");
  rig.width[CH_BUTTON1] = 2000;
  rig.run(1000);

  // Worst case: trims happen to match the parked position exactly
  rig.width[CH_STEERING] = rig.width[CH_THROTTLE] = 1500;
  rig.run(10000);
  rig.width[CH_THROTTLE] = 2000;
  rig.run(100);
  check(out.throttle > 900, "trims match the parked position: the throttle still wakes it at once");
  rig.width[CH_THROTTLE] = 1500;
  rig.run(10000);
  rig.width[CH_BUTTON2] = 1000;
  rig.run(4000);
  check(out.throttle == 1000 && out.brake == 1000, "trims match the parked position: burnout still lasts");
}

void testReports()
{
  Settings s = inMode(0);
  Outputs out = {1000, 1000, 0, 0, {true, true, true}};
  uint8_t xbox[20];
  buildXboxReport(s.profiles[0], out, xbox);
  check(xbox[0] == 0 && xbox[1] == 20, "Xbox report header");
  check(xbox[2] == 0x60 && xbox[3] == 0, "Xbox buttons are View and L3");
  check(xbox[4] == 0 && xbox[5] == 255 && (xbox[6] | xbox[7] << 8) == 32767, "Xbox right trigger and full right");
  out.steering = -1000;
  buildXboxReport(s.profiles[0], out, xbox);
  check((int16_t)(xbox[6] | xbox[7] << 8) == -32767, "Xbox full left");

  uint8_t wheel[9];
  Outputs rest = {0, 0, 0, 0, {false, false, false}};
  buildWheelReport(s.profiles[1], rest, wheel);
  check(wheel[0] == 0 && axis(wheel, 0) == 65535 && axis(wheel, 1) == 65535 && axis(wheel, 2) == 65535 && axis(wheel, 3) == 32767, "wheel at rest");
  Outputs full = {1000, 1000, 0, 0, {true, false, true}};
  buildWheelReport(s.profiles[1], full, wheel);
  check(wheel[0] == 5 && axis(wheel, 0) == 0 && axis(wheel, 1) == 65535 && axis(wheel, 3) == 65535, "sim mode drives the throttle axis");
  buildWheelReport(s.profiles[2], full, wheel);
  check(wheel[0] == 0 && axis(wheel, 0) == 65535 && axis(wheel, 1) == 0, "arcade mode drives the accelerator axis");

  uint8_t modifier, keys[6];
  buildKeyReport(s.profiles[2], full, modifier, keys);
  check(modifier == 2 && keys[0] == 0x51 && keys[1] == 0, "arcade mode presses Down and Left Shift");
  buildKeyReport(s.profiles[0], full, modifier, keys);
  check(modifier == 0 && keys[0] == 0, "Xbox mode presses no keys");
}

void testSettings()
{
  Settings s = defaultSettings();
  s.checksum = settingsChecksum(s);
  check(settingsValid(s), "saved settings load");
  check(sizeof(Settings) <= 1024, "settings fit in the storage area");
  Settings bad = s;
  bad.profiles[0].skip = 151;
  check(!settingsValid(bad), "damaged settings are rejected");
  memset(&bad, 0xFF, sizeof(bad));
  check(!settingsValid(bad), "a new, blank board is rejected");
}

void testConsole()
{
  Settings s = defaultSettings();
  Console console(s, capture);
  type(console, "set 1 skip 120\r\n");
  check(s.profiles[0].skip == 120, "console: change a number");
  type(console, "SET 1 Exponent 1.25\n");
  check(s.profiles[0].exponent == 1.25f, "console: decimals and capitals");
  type(console, "set 1 skip 900\n");
  check(s.profiles[0].skip == 120 && printed.find("out of range") != std::string::npos, "console: bad number refused");
  type(console, "set 1 skip\n");
  type(console, "set 9 skip 100\n");
  type(console, "set 1 skip 1x\n");
  check(s.profiles[0].skip == 120, "console: incomplete commands refused");
  type(console, "button 1 1 a hold\n");
  check(s.profiles[0].buttons[0].code == 12 && !s.profiles[0].buttons[0].tap, "console: change a button");
  type(console, "button 1 1 key-q\n");
  check(s.profiles[0].buttons[0].code == 12 && s.profiles[0].buttons[0].type == ACTION_XBOX, "console: no keyboard keys in an Xbox mode");
  type(console, "button 3 1 key-q tap\n");
  check(s.profiles[2].buttons[0].type == ACTION_KEY && s.profiles[2].buttons[0].code == 0x14 && s.profiles[2].buttons[0].tap, "console: letter keys");
  type(console, "button 2 1 burnout\n");
  check(s.profiles[1].buttons[0].type == ACTION_BURNOUT, "console: burnout works in any mode");
  type(console, "button 1 1 burnout tap\n");
  check(s.profiles[0].buttons[0].type == ACTION_XBOX, "console: burnout can't be a tap");
  type(console, "set 4 output wheel\n");
  check(s.profiles[3].output == OUTPUT_WHEEL && s.profiles[3].buttons[0].type == ACTION_JOYSTICK, "console: changing type resets the buttons");
  type(console, "set 2 output xbox\nset 3 output xbox\n");
  type(console, "set 4 output xbox\n");
  check(s.profiles[3].output == OUTPUT_WHEEL && hasWheelMode(s), "console: the last wheel mode can't be removed");
  type(console, "mode 5\n");
  check(s.mode == 0, "console: no mode 5");
  type(console, "mode 2\n");
  check(s.mode == 1, "console: change mode");
  check(type(console, "save\n") == REQUEST_SAVE && type(console, "status\n") == REQUEST_STATUS, "console: save and status");
  std::string longLine(500, 'x');
  type(console, (longLine + "\n").c_str());
  type(console, "a b c d e f g h\n   \n\n");
  type(console, "reset\nshow\n");
  check(s.profiles[0].skip == 150 && printed.find("Mode 4: Custom") != std::string::npos, "console: long lines survive, reset and show work");
}

bool sameFile(const char *a, const char *b)
{
  std::string text[2];
  const char *names[2] = {a, b};
  for (int i = 0; i < 2; i++)
  {
    FILE *file = fopen(names[i], "rb");
    if (!file)
      return false;
    for (int c; (c = fgetc(file)) != EOF;)
    {
      if (c != '\r')
        text[i] += (char)c;
    }
    fclose(file);
  }
  return text[0] == text[1];
}

// Runs the rig with the screen attached, updating it every 100ms like the sketch does
struct ScreenRig
{
  Settings settings;
  Rig rig;
  ScreenWriter writer;
  ScreenText text;

  ScreenRig(int mode) : settings(inMode(mode)), rig(settings) {}

  void run(int ms)
  {
    for (int t = 0; t < ms; t++)
    {
      rig.run(1);
      writer.watch(rig.rc.outputs(), rig.now);
      if (rig.now % 100 == 0)
        text = writer.write(settings, rig.rc, rig.now);
    }
  }

  void shows(const char *top, const char *bottom, const char *what)
  {
    bool ok = strcmp(text.lines[0], top) == 0 && strcmp(text.lines[1], bottom) == 0;
    check(ok, what);
    if (!ok)
      printf("      [%s] [%s]\n", text.lines[0], text.lines[1]);
  }
};

void testScreen()
{
  ScreenRig s(0);
  for (int c = 0; c < CHANNEL_COUNT; c++)
    s.rig.connected[c] = false;
  s.run(300);
  s.shows("1 Xbox   STR  0%", "No receiver     ", "screen: no receiver");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    s.rig.connected[c] = true;
  s.rig.width[CH_THROTTLE] = 1510;
  s.run(1200);
  s.shows("1 Xbox   STR  0%", "Hands off...    ", "screen: measuring centers");
  s.rig.rc.setPot(420);
  s.run(4000);
  s.shows("1 Xbox   STR 42%", "Ready           ", "screen: ready, with the knob setting");
  s.rig.rc.setPot(1000);
  s.rig.width[CH_STEERING] = 1000;
  s.rig.width[CH_THROTTLE] = 2000;
  s.run(2000);
  s.shows("1 Xbox   STR100%", "R100%   GAS 100%", "screen: steering and gas");
  s.rig.width[CH_STEERING] = 2000;
  s.rig.width[CH_THROTTLE] = 1000;
  s.run(1000);
  s.shows("1 Xbox   STR100%", "L100%   BRK 100%", "screen: the other way and brake");
  s.rig.width[CH_STEERING] = 1500;
  s.rig.width[CH_THROTTLE] = 1510;
  s.rig.width[CH_BUTTON1] = 1000;
  s.run(400);
  s.shows("1 Xbox   STR100%", "MAP             ", "screen: a 100ms map tap stays long enough to read");
  s.run(1000);
  s.shows("1 Xbox   STR100%", "Ready           ", "screen: then it clears");
  s.rig.width[CH_BUTTON2] = s.rig.width[CH_BUTTON3] = 1000;
  s.run(1000);
  s.shows("1 Xbox   STR100%", "BURN NOS        ", "screen: burnout and nitrous left on");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    s.rig.connected[c] = false;
  s.run(1500);
  s.shows("1 Xbox   STR100%", "Asleep          ", "screen: asleep");

  ScreenRig sim(1);
  sim.rig.width[CH_KNOB] = 2000;
  sim.rig.width[CH_THROTTLE] = 1510;
  for (int i = 0; i < BUTTON_COUNT; i++)
    sim.rig.width[CH_BUTTON1 + i] = 1000;
  sim.run(4000);
  sim.shows("2 Sim wheel 100%", "B1 B2 B3        ", "screen: sim wheel fits");

  ScreenRig arcade(2);
  arcade.rig.width[CH_THROTTLE] = 1510;
  for (int i = 0; i < BUTTON_COUNT; i++)
    arcade.rig.width[CH_BUTTON1 + i] = 1000;
  arcade.run(4000);
  arcade.shows("3 Arcade wheel  ", "DOWN SPACE SHIFT", "screen: arcade wheel fits exactly");

  // Nothing a user can set may overflow the line
  bool fits = true;
  for (int mode = 0; mode < MODE_COUNT; mode++)
  {
    for (int a = 0; a < ACTION_COUNT; a++)
    {
      ScreenRig any(mode);
      strcpy(any.settings.profiles[mode].name, "FifteenLetters!");
      for (int i = 0; i < BUTTON_COUNT; i++)
      {
        any.settings.profiles[mode].buttons[i] = {ACTIONS[a].type, ACTIONS[a].code, 0};
        any.rig.width[CH_BUTTON1 + i] = 1000;
      }
      any.run(3000);
      fits = fits && strlen(any.text.lines[0]) == SCREEN_WIDTH && strlen(any.text.lines[1]) == SCREEN_WIDTH;
    }
  }
  check(fits, "screen: every mode and button label fits");
}

void testPot()
{
  // At any position, the pot must steer exactly as the transmitter's knob did
  bool same = true;
  for (int percent = 5; percent <= 100; percent += 5)
  {
    Settings old = inMode(0), s = inMode(0);
    old.profiles[0].knob = KNOB_STEERING;
    Rig knob(old), pot(s);
    knob.width[CH_KNOB] = 1000 + percent * 10;
    pot.width[CH_KNOB] = 1500;
    pot.rc.setPot(percent * 10.0f);
    knob.run(4000);
    pot.run(4000);
    for (int width = 1000; width <= 2000; width += 50)
    {
      knob.width[CH_STEERING] = pot.width[CH_STEERING] = width;
      for (int i = 0; i < 60; i++)
      {
        knob.run(10);
        pot.run(10);
        same = same && abs(knob.rc.outputs().steering - pot.rc.outputs().steering) <= 1;
      }
    }
  }
  check(same, "pot: steers the same as the knob did, at every position");

  Rig rig(inMode(0));
  rig.rc.setPot(500);
  rig.width[CH_STEERING] = 1300;
  rig.width[CH_THROTTLE] = 1700;
  rig.run(5000);
  rig.changes = 0;
  for (int i = 0; i < 2000; i++)
  {
    rig.rc.setPot(500.0f + rand() % 21 - 10);
    rig.run(10);
  }
  check(rig.rc.outputs().steering > 0 && rig.changes == 0, "pot: noise changes nothing");
  rig.rc.setPot(12);
  check(rig.rc.potPercent() == 0, "pot: reaches 0%");
  rig.rc.setPot(990);
  check(rig.rc.potPercent() == 100, "pot: reaches 100%");

  ScreenRig s(0);
  s.rig.width[CH_THROTTLE] = 1510; // Not where the receiver parks, or it would go to sleep
  s.rig.width[CH_KNOB] = 1500;
  s.rig.rc.setPot(400);
  s.run(4000);
  s.shows("1 Xbox   STR 40%", "Ready           ", "pot: no message until it's turned");
  s.rig.rc.setPot(650);
  s.run(500);
  s.shows("1 Xbox   STR 65%", "Steering     65%", "pot: shown while it's turned");
  s.run(2000);
  s.shows("1 Xbox   STR 65%", "Ready           ", "pot: then it clears");
}

void testLook()
{
  ScreenRig s(0);
  Rig &rig = s.rig;
  const Outputs &out = rig.rc.outputs();
  rig.width[CH_THROTTLE] = 1510;
  rig.width[CH_KNOB] = 1000;
  s.run(4000);
  check(rig.rc.state() == RC_READY && out.look == 0, "look: a knob left to one side doesn't spin the camera at power-up");
  rig.width[CH_KNOB] = 1500;
  s.run(500);
  check(out.look == 0, "look: still at the center");
  rig.width[CH_KNOB] = 2000;
  s.run(500);
  uint8_t report[20];
  buildXboxReport(s.settings.profiles[0], out, report);
  check(out.look == 1000 && report[10] == 0xFF && report[11] == 0x7F, "look: full right on the right stick");
  check(report[6] == 0 && report[7] == 0 && report[12] == 0 && report[13] == 0, "look: nothing else moves");
  s.shows("1 Xbox     LOOK>", "Ready           ", "look: shown on the screen");
  rig.width[CH_KNOB] = 1000;
  s.run(500);
  buildXboxReport(s.settings.profiles[0], out, report);
  check(out.look == -1000 && (int16_t)(report[10] | report[11] << 8) == -32767, "look: full left");
  rig.width[CH_KNOB] = 1600;
  s.run(500);
  check(out.look > 200 && out.look < 400, "look: a small turn looks slowly");

  rig.width[CH_KNOB] = 1550;
  s.run(500);
  rig.noise = 4;
  rig.changes = 0;
  s.run(20000);
  check(out.look == 0 && rig.changes == 0, "look: the center is wide and steady");
  rig.noise = 0;

  rig.width[CH_KNOB] = 2000;
  s.run(500);
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = false;
  s.run(600);
  check(out.look == 0, "look: lets go when the signal stops");
  for (int c = 0; c < CHANNEL_COUNT; c++)
    rig.connected[c] = true;
  s.run(2000);
  check(rig.rc.state() == RC_READY && out.look == 0, "look: and stays still on waking until the knob is centered");

  Rig unplugged(inMode(0));
  unplugged.connected[CH_KNOB] = false;
  unplugged.run(4000);
  check(unplugged.rc.outputs().look == 0, "look: no knob connected, no camera movement");
}

void testStrip()
{
  Color leds[STRIP_LEDS];
  Settings s = inMode(0);
  Rig rig(s);
  auto lit = [&](bool throttle) {
    stripColors(s, rig.rc, rig.now, leds);
    if (leds[0].r + leds[0].g + leds[0].b == 32)
      return 0; // The rainbow
    int count = 0;
    for (int i = 0; i < STRIP_LEDS; i++)
      count += throttle ? leds[i].r + leds[i].g >= 30 : leds[i].r == 50;
    return count;
  };
  rig.run(4000);
  check(lit(true) == 0, "strip: gauge empty at rest");
  rig.width[CH_THROTTLE] = 1508 + 8;
  rig.run(500);
  check(lit(true) == 0, "strip: a wandering trigger doesn't light it");
  rig.width[CH_THROTTLE] = 1745;
  rig.run(500);
  check(lit(true) == 4, "strip: half gas lights half");
  rig.width[CH_THROTTLE] = 2000;
  rig.run(500);
  check(lit(true) == STRIP_LEDS && leds[0].g == 40 && leds[STRIP_LEDS - 1].r == 55, "strip: full gas runs green to red");
  rig.width[CH_THROTTLE] = 1000;
  rig.run(500);
  check(lit(false) == STRIP_LEDS, "strip: full brake is all red");

  // The pot bar
  auto bar = [&](int percent) {
    stripColors(s, rig.rc, rig.now, leds, percent);
    int total = 0;
    for (int i = 0; i < STRIP_LEDS; i++)
      total += leds[i].b;
    return total;
  };
  bool grows = bar(0) == 0;
  for (int percent = 2; percent <= 100; percent += 2)
    grows = grows && bar(percent) > bar(percent - 2);
  check(grows, "strip: the pot bar grows with every 2%");
  bar(50);
  check(leds[3].b == 35 && leds[4].b == 0 && leds[4].r == 2, "strip: half the bar at 50%");
  bar(100);
  check(leds[STRIP_LEDS - 1].b == 35 && leds[0].r + leds[0].g + leds[0].b <= STRIP_LED_LIMIT, "strip: full bar at 100%");
  ScreenRig turned(0);
  turned.rig.width[CH_THROTTLE] = 2000; // Even at full gas
  turned.rig.rc.setPot(300);
  turned.run(4000);
  check(!turned.writer.showingPot(), "strip: no bar until the pot is turned");
  turned.rig.rc.setPot(600);
  turned.run(300);
  check(turned.writer.showingPot(), "strip: bar while the pot is turned");
  turned.run(2000);
  check(!turned.writer.showingPot(), "strip: bar goes away again");

  // Every state, pedal position, mode and button, at many moments
  int brightest = 0;
  for (int mode = 0; mode < MODE_COUNT; mode++)
  {
    for (int buttons = 0; buttons < 8; buttons++)
    {
      Settings any = inMode(mode);
      Rig r(any);
      for (int i = 0; i < BUTTON_COUNT; i++)
        r.width[CH_BUTTON1 + i] = buttons >> i & 1 ? 1000 : 2000;
      for (int t = 0; t < 8000; t += 10)
      {
        if (t > 4000)
          r.width[CH_THROTTLE] = 1000 + (t - 4000) / 4;
        r.run(10);
        stripColors(any, r.rc, r.now, leds);
        for (const Color &c : leds)
          brightest = c.r + c.g + c.b > brightest ? c.r + c.g + c.b : brightest;
      }
    }
  }
  check(brightest > 0 && brightest <= STRIP_LED_LIMIT, "strip: never brighter than its power limit");
}

int main()
{
  srand(1);
  testDriving();
  testSignalLoss();
  testButtons();
  testBurnout();
  testTransmitterOff();
  testReports();
  testSettings();
  testConsole();
  testScreen();
  testPot();
  testLook();
  testStrip();
  check(sameFile("RcSignal.h", "FormulaRC_BOX_Pico/RcSignal.h"), "both copies of RcSignal.h match (run from the repo's main folder)");
  printf("\n%s\n", failures ? "SOME TESTS FAILED" : "All tests passed");
  return failures ? 1 : 0;
}
