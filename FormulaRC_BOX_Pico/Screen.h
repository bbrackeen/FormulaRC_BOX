/* The optional 16x2 LCD with a 4-pin I2C board (PCF8574) on its back.
 *
 * It runs on the Pico's second core, so however slow it is, the controls never wait for it.
 * It can be missing, or plugged in later.
 */
#ifndef SCREEN_H
#define SCREEN_H

#include <Arduino.h>
#include <Wire.h>
#include <pico/mutex.h>

#include "ScreenText.h"

class Screen
{
public:
  Screen() { mutex_init(&lock); }

  // First core. Skips this update instead of waiting if the second core is reading.
  void show(const ScreenText &text)
  {
    if (!mutex_try_enter(&lock, nullptr))
      return;
    wanted = text;
    ready = true;
    mutex_exit(&lock);
  }

  // First core. Off blanks the screen and its backlight, to save power.
  void setOn(bool on) { wantOn = on; }

  // Second core
  void begin(uint8_t sda, uint8_t scl)
  {
    Wire.setSDA(sda);
    Wire.setSCL(scl);
    Wire.setClock(100000); // The PCF8574's limit
    Wire.setTimeout(25);
    Wire.begin();
    delay(100); // The LCD needs a moment after power-up
  }

  void run()
  {
    if (!address && !connect())
    {
      delay(1000);
      return;
    }

    bool want = wantOn;
    if (want != isOn)
    {
      backlight = want ? BACKLIGHT_ON : 0;
      Wire.beginTransmission(address);
      queue(want ? 0x0C : 0x08, 0); // Display on or off
      if (Wire.endTransmission() != 0)
      {
        address = 0;
        return;
      }
      isOn = want;
      memset(current.lines, 0, sizeof(current.lines)); // Draw both lines again
    }
    if (!isOn)
    {
      delay(50);
      return;
    }

    ScreenText next;
    mutex_enter_blocking(&lock);
    next = wanted;
    bool haveText = ready;
    mutex_exit(&lock);

    for (int i = 0; haveText && i < 2; i++)
    {
      if (memcmp(next.lines[i], current.lines[i], SCREEN_WIDTH) == 0)
        continue;
      if (!writeLine(i, next.lines[i]))
      {
        address = 0; // Unplugged. Look for it again.
        return;
      }
      memcpy(current.lines[i], next.lines[i], SCREEN_WIDTH);
    }
    delay(20);
  }

private:
  // How the board's eight outputs are wired to the LCD
  static const uint8_t TEXT = 0x01;
  static const uint8_t ENABLE = 0x04;
  static const uint8_t BACKLIGHT_ON = 0x08;

  bool connect()
  {
    static const uint8_t ADDRESSES[] = {0x27, 0x3F}; // PCF8574T and PCF8574AT boards
    for (uint8_t candidate : ADDRESSES)
    {
      Wire.beginTransmission(candidate);
      if (Wire.endTransmission() != 0)
        continue;
      address = candidate;
      if (start())
        return true;
      address = 0;
    }
    return false;
  }

  // The standard sequence for switching an HD44780 to 4 wires from any state
  bool start()
  {
    backlight = BACKLIGHT_ON; // run() switches it off again if it should be
    isOn = true;
    static const uint8_t COMMANDS[] = {0x28, 0x0C, 0x06, 0x01}; // 2 lines, on, left to right, clear
    for (int i = 0; i < 3; i++)
    {
      if (!sendNibble(0x30))
        return false;
      delay(5);
    }
    if (!sendNibble(0x20))
      return false;
    delay(1);
    for (uint8_t command : COMMANDS)
    {
      Wire.beginTransmission(address);
      queue(command, 0);
      if (Wire.endTransmission() != 0)
        return false;
      delay(3);
    }
    memset(current.lines, 0, sizeof(current.lines)); // Draw both lines again
    return true;
  }

  bool sendNibble(uint8_t bits)
  {
    Wire.beginTransmission(address);
    Wire.write(bits | backlight | ENABLE);
    Wire.write(bits | backlight);
    return Wire.endTransmission() == 0;
  }

  void queue(uint8_t value, uint8_t flags)
  {
    uint8_t halves[2] = {(uint8_t)(value & 0xF0), (uint8_t)(value << 4)};
    for (uint8_t half : halves)
    {
      Wire.write(half | flags | backlight | ENABLE);
      Wire.write(half | flags | backlight);
    }
  }

  bool writeLine(int line, const char *text)
  {
    Wire.beginTransmission(address);
    queue(line ? 0xC0 : 0x80, 0); // Start of the line
    for (int i = 0; i < SCREEN_WIDTH; i++)
      queue((uint8_t)text[i], TEXT);
    return Wire.endTransmission() == 0;
  }

  mutex_t lock;
  ScreenText wanted;
  bool ready = false;
  ScreenText current;
  uint8_t address = 0; // 0 until the screen is found
  uint8_t backlight = BACKLIGHT_ON;
  bool isOn = true;
  volatile bool wantOn = true;
};

#endif
