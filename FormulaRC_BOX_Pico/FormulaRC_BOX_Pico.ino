/* ----+====***** FormulaRC BOX for Raspberry Pi Pico *****====+----

  Reads a 6-channel RC receiver and appears on USB as an Xbox 360 controller or a racing
  wheel. Four modes are stored on the board. Wiring and instructions: README.md in this folder.

  Switch modes: tap the Pico's BOOTSEL button (or a button from GP14 to GND).
  Screen and RGB strip on or off: hold that button for 1 second.
  Change a mode: switch to a wheel mode, open a serial monitor and type help.

  Arduino IDE: board "Raspberry Pi Pico", Tools > USB Stack > "Adafruit TinyUSB".
*/
#ifndef ARDUINO_ARCH_RP2040
#error This sketch is for the Raspberry Pi Pico. Use FormulaRC_BOX.ino for the Arduino Micro.
#endif
#ifndef USE_TINYUSB
#error Choose Tools > USB Stack > Adafruit TinyUSB, then build again.
#endif

#include <Adafruit_TinyUSB.h>
#include <EEPROM.h>
#include <hardware/adc.h>
#include <hardware/watchdog.h>

#include "Console.h"
#include "LedStrip.h"
#include "PulseReader.h"
#include "RcController.h"
#include "Screen.h"
#include "Settings.h"
#include "XboxUsb.h"

// Throttle, steering, button 1, button 2, button 3, knob.
// Every signal wire needs its resistor divider: the Pico's pins are damaged by 5V.
const uint8_t CHANNEL_PINS[CHANNEL_COUNT] = {0, 1, 2, 3, 4, 5};
const uint8_t MODE_PIN = 14; // Optional button to GND
const uint8_t SCREEN_SDA_PIN = 16; // Optional LCD. Its 5V lines need a resistor each, see README.md.
const uint8_t SCREEN_SCL_PIN = 17;
const uint8_t STRIP_PIN = 18; // Optional RGB strip
const uint8_t POT_PIN = 26;   // Optional steering quickness pot. It must run from 3.3V, not 5V.

const uint8_t REPORT_ID_KEYBOARD = 2;
const uint8_t REPORT_ID_WHEEL = 3;

// The same wheel layout as the Micro version
const uint8_t WHEEL_DESCRIPTOR[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(REPORT_ID_KEYBOARD)),
    0x05, 0x01,                   // Usage Page (Generic Desktop)
    0x09, 0x08,                   // Usage (Multi-axis Controller)
    0xA1, 0x01,                   // Collection (Application)
    0x85, REPORT_ID_WHEEL,        //   Report ID
    0x05, 0x09,                   //   Usage Page (Button)
    0x19, 0x01, 0x29, 0x04,       //   Buttons 1 to 4
    0x15, 0x00, 0x25, 0x01,       //   Logical 0 to 1
    0x75, 0x01, 0x95, 0x04,       //   4 x 1 bit
    0x81, 0x02,                   //   Input (Data, Variable, Absolute)
    0x75, 0x04, 0x95, 0x01,       //   4 bits of padding
    0x81, 0x03,                   //   Input (Constant)
    0x05, 0x02,                   //   Usage Page (Simulation Controls)
    0x15, 0x00,                   //   Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00, //   Logical Maximum (65535)
    0x75, 0x10, 0x95, 0x04,       //   4 x 16 bits
    0xA1, 0x00,                   //   Collection (Physical)
    0x09, 0xBB,                   //     Throttle
    0x09, 0xC4,                   //     Accelerator
    0x09, 0xC5,                   //     Brake
    0x09, 0xC8,                   //     Steering
    0x81, 0x02,                   //     Input (Data, Variable, Absolute)
    0xC0,                         //   End Collection
    0xC0};                        // End Collection

Settings settings; // In use until the next restart
Settings draft;    // What the console is editing

PulseReader pulses;
RcController *controller;
XboxUsb xbox;
Adafruit_USBD_HID wheel;
Screen screen;
ScreenWriter screenWriter;
LedStrip strip;

void printText(const char *text) { Serial.print(text); }
Console console(draft, printText);

const Profile &activeProfile() { return settings.profiles[settings.mode]; }
bool xboxMode() { return activeProfile().output == OUTPUT_XBOX; }

// ----- Settings storage -----

// The screen and strip can be switched off to save power. This is kept apart from the settings so that changing it
// doesn't restart USB.
const int LIGHTS_OFF_ADDRESS = 1000;
const uint8_t LIGHTS_OFF_MARK = 0xA5;
bool lightsOn = true;

static_assert(sizeof(Settings) <= LIGHTS_OFF_ADDRESS, "The settings have grown into the lights switch");

void loadSettings()
{
  EEPROM.begin(1024);
  EEPROM.get(0, settings);
  if (!settingsValid(settings))
    settings = defaultSettings();
  draft = settings;
  lightsOn = EEPROM.read(LIGHTS_OFF_ADDRESS) != LIGHTS_OFF_MARK;
  screen.setOn(lightsOn);
}

// Stores the settings and restarts, because USB can only change type on a fresh connection
void saveAndRestart(Settings &s)
{
  s.checksum = settingsChecksum(s);
  EEPROM.put(0, s);
  if (!EEPROM.commit())
  {
    Serial.println("Saving failed. Nothing was changed.");
    return;
  }
  Serial.flush();
  TinyUSBDevice.detach();
  delay(300); // Let the console notice the old controller has gone
  rp2040.reboot();
}

// ----- USB -----

void beginUsb()
{
  TinyUSBDevice.detach(); // The board support starts USB before setup()
  if (xboxMode())
  {
    xbox.begin();
  }
  else
  {
    wheel.setReportDescriptor(WHEEL_DESCRIPTOR, sizeof(WHEEL_DESCRIPTOR));
    wheel.setPollInterval(2);
    wheel.begin();
  }
  TinyUSBDevice.setManufacturerDescriptor("FormulaRC");
  TinyUSBDevice.setProductDescriptor("FormulaRC BOX");
  delay(20);
  TinyUSBDevice.attach();
}

// Each report is sent when it differs from the last one the host accepted
void sendXbox()
{
  static uint8_t sent[20];
  static bool sentOnce = false;
  uint8_t report[20];
  buildXboxReport(activeProfile(), controller->outputs(), report);

  if (!TinyUSBDevice.mounted())
    sentOnce = false;
  else if ((!sentOnce || memcmp(report, sent, sizeof(report)) != 0) && xbox.send(report, sizeof(report)))
  {
    memcpy(sent, report, sizeof(report));
    sentOnce = true;
  }
}

void sendWheel()
{
  static uint8_t sentWheel[9];
  static uint8_t sentKeys[7];
  static bool wheelSent = false;

  if (!TinyUSBDevice.mounted())
  {
    wheelSent = false;
    memset(sentKeys, 0, sizeof(sentKeys));
    return;
  }

  uint8_t keys[7]; // Modifier, then 6 keys
  buildKeyReport(activeProfile(), controller->outputs(), keys[0], keys + 1);
  if (memcmp(keys, sentKeys, sizeof(keys)) != 0 && wheel.ready() &&
      wheel.keyboardReport(REPORT_ID_KEYBOARD, keys[0], keys + 1))
    memcpy(sentKeys, keys, sizeof(keys));

  uint8_t report[9];
  buildWheelReport(activeProfile(), controller->outputs(), report);
  if ((!wheelSent || memcmp(report, sentWheel, sizeof(report)) != 0) && wheel.ready() &&
      wheel.sendReport(REPORT_ID_WHEEL, report, sizeof(report)))
  {
    memcpy(sentWheel, report, sizeof(report));
    wheelSent = true;
  }
}

// ----- Mode button and light -----

bool buttonDown() { return BOOTSEL || digitalRead(MODE_PIN) == LOW; }

void toggleLights()
{
  lightsOn = !lightsOn;
  screen.setOn(lightsOn);
  EEPROM.write(LIGHTS_OFF_ADDRESS, lightsOn ? 0 : LIGHTS_OFF_MARK);
  EEPROM.commit();
}

void checkModeButton(uint32_t now)
{
  static uint32_t lastCheck = 0;
  static int held = 0;
  static bool released = false; // Ignore a button still held from power-up
  static bool longPress = false;
  if (now - lastCheck < 20)
    return;
  lastCheck = now;

  if (buttonDown())
  {
    if (++held == 50 && released) // 1 second
    {
      longPress = true;
      toggleLights();
    }
    return;
  }
  if (released && held >= 3 && !longPress) // A tap of 60ms or more
  {
    settings.mode = (settings.mode + 1) % MODE_COUNT;
    saveAndRestart(settings);
  }
  released = true;
  longPress = false;
  held = 0;
}

// Fast flicker: no receiver signal. Steady: measuring centers, hands off.
// Otherwise it blinks the mode number, then pauses.
void updateLight(uint32_t now)
{
  bool on;
  switch (controller->state())
  {
  case RC_CALIBRATING:
    on = true;
    break;
  case RC_READY:
  {
    uint32_t step = (now / 200) % (2 * (settings.mode + 1) + 6);
    on = step < 2u * (settings.mode + 1) && step % 2 == 0;
    break;
  }
  default:
    on = (now / 60) % 2;
  }
  digitalWrite(LED_BUILTIN, on);
}

void updateScreen(uint32_t now)
{
  static uint32_t lastUpdate = 0;
  screenWriter.watch(controller->outputs(), now);
  if (now - lastUpdate < 100)
    return;
  lastUpdate = now;
  screen.show(screenWriter.write(settings, *controller, now));
}

void updateStrip(uint32_t now)
{
  static uint32_t lastUpdate = 0;
  if (now - lastUpdate < 20)
    return;
  lastUpdate = now;
  Color leds[STRIP_LEDS] = {};
  if (lightsOn)
    stripColors(settings, *controller, now, leds, screenWriter.showingPot() ? controller->potPercent() : -1);
  strip.show(leds);
}

// ----- Pot -----

void beginPot()
{
  adc_init();
  adc_gpio_init(POT_PIN);
  gpio_pull_down(POT_PIN); // Reads 0 if no pot is connected
}

void readPot(uint32_t now)
{
  static uint32_t lastRead = 0;
  static float smooth = -1;
  if (smooth >= 0 && now - lastRead < 10)
    return;
  lastRead = now;
  adc_select_input(POT_PIN - 26);
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++)
    sum += adc_read();
  float position = sum * 1000.0f / (16 * 4095);
  smooth = smooth < 0 ? position : smooth + (position - smooth) * 0.2f;
  controller->setPot(smooth);
}

// ----- Console -----

void printStatus()
{
  static const char *const STATES[] = {"waiting for the receiver", "measuring centers", "ready", "signal lost"};
  static const char *const NAMES[] = {"throttle", "steering", "button 1", "button 2", "button 3", "knob"};
  Serial.printf("Mode %d, %s\n", settings.mode + 1, STATES[controller->state()]);
  for (int i = 0; i < CHANNEL_COUNT; i++)
    Serial.printf("  %-9s %4d us\n", NAMES[i], (int)controller->pulse(i));
  const Outputs &out = controller->outputs();
  Serial.printf("  %-9s %4d %%\n", "pot", controller->potPercent());
  Serial.printf("Sending steering %d, throttle %d, brake %d, buttons %d %d %d\n", out.steering, out.throttle, out.brake,
                out.buttons[0], out.buttons[1], out.buttons[2]);
}

void checkConsole()
{
  while (Serial.available())
  {
    switch (console.receive(Serial.read()))
    {
    case REQUEST_STATUS:
      printStatus();
      break;
    case REQUEST_SAVE:
      Serial.println("Saving and restarting.");
      saveAndRestart(draft);
      break;
    case REQUEST_UPDATE:
      hw_clear_bits(&watchdog_hw->ctrl, WATCHDOG_CTRL_ENABLE_BITS); // Or it would interrupt the update
      rp2040.rebootToBootloader();
      break;
    default:
      break;
    }
  }
}

// ----- Main -----

void setup()
{
  loadSettings();
  beginUsb();

  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(MODE_PIN, INPUT_PULLUP);

  static RcController rc(settings);
  controller = &rc;
  pulses.begin(CHANNEL_PINS, CHANNEL_COUNT); // If this failed, the light would stay on "no signal"

  beginPot();
  strip.begin(STRIP_PIN);

  rp2040.wdt_begin(4000); // Restart if the code ever hangs, so a control can't stay stuck on
}

void loop()
{
  rp2040.wdt_reset();
  uint32_t now = millis();

  for (int i = 0; i < CHANNEL_COUNT; i++)
  {
    uint16_t width;
    while (pulses.read(i, width))
      controller->pulse(i, width, now);
  }
  readPot(now);
  controller->update(now);

  if (xboxMode())
    sendXbox();
  else
  {
    sendWheel();
    checkConsole();
  }
  checkModeButton(now);
  updateLight(now);
  updateScreen(now);
  updateStrip(now);
}

// The second core only runs the screen

void setup1() { screen.begin(SCREEN_SDA_PIN, SCREEN_SCL_PIN); }
void loop1() { screen.run(); }
