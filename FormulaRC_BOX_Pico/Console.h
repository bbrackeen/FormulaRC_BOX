/* ----+====***** FormulaRC BOX Pico - Settings console *****====+----

  Text commands for changing the modes. Plain C++ with no Arduino dependencies
  (see tests/pico_test.cpp).
*/
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdarg.h>
#include <stdio.h>

#include "Settings.h"

// What the sketch must do after a command
enum ConsoleRequest
{
  REQUEST_NONE,
  REQUEST_STATUS,
  REQUEST_SAVE, // Store the settings and restart
  REQUEST_UPDATE // Restart ready for a new firmware file
};

class Console
{
public:
  typedef void (*PrintFunction)(const char *text);

  Console(Settings &draft, PrintFunction print) : draft(draft), output(print) {}

  // Feed it characters as they arrive. Runs the command at the end of each line.
  ConsoleRequest receive(char c)
  {
    if (c == '\r' || c == '\n')
    {
      bool tooLong = length >= (int)sizeof(line) - 1;
      line[length] = 0;
      bool empty = length == 0;
      length = 0;
      if (empty)
        return REQUEST_NONE;
      if (tooLong)
      {
        print("Sorry, that line is too long.\n");
        return REQUEST_NONE;
      }
      return run(line);
    }
    if (c == 8 || c == 127)
    {
      if (length > 0)
        length--;
    }
    else if (length < (int)sizeof(line) - 1)
      line[length++] = c;
    return REQUEST_NONE;
  }

private:
  static const int MAX_WORDS = 5;

  void print(const char *format, ...)
  {
    char text[160];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    output(text);
  }

  ConsoleRequest run(char *text)
  {
    const char *words[MAX_WORDS] = {"", "", "", "", ""};
    int count = 0;
    bool inWord = false;
    for (char *c = text; *c; c++)
    {
      if (*c >= 'A' && *c <= 'Z')
        *c += 'a' - 'A';
      if (*c == ' ' || *c == '\t')
      {
        *c = 0;
        inWord = false;
      }
      else if (!inWord)
      {
        if (count == MAX_WORDS)
        {
          print("Sorry, too many words. Type help.\n");
          return REQUEST_NONE;
        }
        words[count++] = c;
        inWord = true;
      }
    }
    if (count == 0)
      return REQUEST_NONE;

    const char *command = words[0];
    if (strcmp(command, "help") == 0)
      help();
    else if (strcmp(command, "show") == 0)
      show(words[1]);
    else if (strcmp(command, "actions") == 0)
      listActions();
    else if (strcmp(command, "status") == 0)
      return REQUEST_STATUS;
    else if (strcmp(command, "save") == 0)
      return REQUEST_SAVE;
    else if (strcmp(command, "update") == 0)
      return REQUEST_UPDATE;
    else if (strcmp(command, "reset") == 0)
    {
      draft = defaultSettings();
      print("All modes are back to their defaults. Type save to keep this.\n");
    }
    else if (strcmp(command, "mode") == 0)
    {
      int mode = number(words[1]);
      if (mode < 1 || mode > MODE_COUNT)
        result("mode must be 1-4");
      else
      {
        draft.mode = mode - 1;
        result(nullptr);
      }
    }
    else if (strcmp(command, "set") == 0)
      result(setField(draft, number(words[1]) - 1, words[2], words[3]));
    else if (strcmp(command, "button") == 0)
      result(setButton(draft, number(words[1]) - 1, number(words[2]) - 1, words[3], words[4]));
    else if (strcmp(command, "invert") == 0)
    {
      draft.buttonsActiveHigh = !draft.buttonsActiveHigh;
      result(nullptr);
    }
    else if (strcmp(command, "tap") == 0)
    {
      int ms = number(words[1]);
      if (ms < 20 || ms > 1000)
        result("tap must be 20-1000 milliseconds");
      else
      {
        draft.tapMs = ms;
        result(nullptr);
      }
    }
    else
      print("I don't know \"%s\". Type help.\n", command);
    return REQUEST_NONE;
  }

  void result(const char *error)
  {
    if (error)
      print("Not changed: %s.\n", error);
    else
      print("OK. Type save to keep this and restart.\n");
  }

  static int number(const char *text)
  {
    float value;
    return parseNumber(text, value) ? (int)value : -1;
  }

  void help()
  {
    print("show [mode]          List the settings\n");
    print("status               Show the live receiver signals\n");
    print("mode 2               Switch to mode 2\n");
    print("set 1 skip 120       Change a setting in mode 1 (names are in show)\n");
    print("button 1 1 view tap  In mode 1, make button 1 tap View. Use tap or hold\n");
    print("actions              List the buttons and keys you can use\n");
    print("tap 100              Length of a tap in milliseconds\n");
    print("invert               Swap which way the buttons count as on\n");
    print("save                 Keep your changes and restart\n");
    print("reset                Go back to the default settings\n");
    print("update               Restart ready for a new firmware file\n");
  }

  void show(const char *which)
  {
    int only = *which ? number(which) : 0;
    if (only < 0 || only > MODE_COUNT)
    {
      print("Mode must be 1-4.\n");
      return;
    }
    print("Active mode %d, tap %d ms, buttons on when %s\n", draft.mode + 1, draft.tapMs,
          draft.buttonsActiveHigh ? "high" : "low");
    for (int m = 0; m < MODE_COUNT; m++)
    {
      if (only && only != m + 1)
        continue;
      const Profile &profile = draft.profiles[m];
      print("\nMode %d: %s\n", m + 1, profile.name);
      for (int i = 0; i < CHOICE_FIELD_COUNT; i++)
      {
        const ChoiceField &field = CHOICE_FIELDS[i];
        uint8_t choice = profile.*field.value;
        print("  %-15s %s\n", field.name, choice < 3 && field.choices[choice] ? field.choices[choice] : "?");
      }
      for (int i = 0; i < NUMBER_FIELD_COUNT; i++)
        print("  %-15s %.2f\n", NUMBER_FIELDS[i].name, (double)(profile.*NUMBER_FIELDS[i].value));
      for (int i = 0; i < BUTTON_COUNT; i++)
        print("  button %d        %s %s\n", i + 1, actionName(profile.buttons[i]),
              profile.buttons[i].type == ACTION_NONE ? "" : profile.buttons[i].tap ? "tap" : "hold");
    }
  }

  void listActions()
  {
    print("Xbox modes:");
    listActions(ACTION_XBOX);
    print("\nWheel modes:");
    listActions(ACTION_JOYSTICK);
    listActions(ACTION_KEY);
    print(" key-a to key-z\nAny mode: burnout none\n");
  }

  void listActions(uint8_t type)
  {
    for (int i = 0; i < ACTION_COUNT; i++)
    {
      if (ACTIONS[i].type == type)
        print(" %s", ACTIONS[i].name);
    }
  }

  Settings &draft;
  PrintFunction output;
  char line[80];
  int length = 0;
};

#endif
