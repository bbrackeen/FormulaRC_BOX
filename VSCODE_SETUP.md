# VS Code Arduino Configuration

## ✅ Setup Complete!

Your FormulaRC_BOX project is now configured to compile in VS Code with the Arduino extension.

## 📦 Installed Libraries
- ✅ Joystick 2.1.1
- ✅ Keyboard 1.0.6  
- ✅ PinChangeInterrupt 1.2.9
- ✅ ServoInput 2.1.0
- ✅ XInput 1.2.6

## 🛠️ How to Compile

### Method 1: Using Tasks (Recommended)
Press `Ctrl+Shift+B` to build (compile) the sketch

### Method 2: Using Arduino Commands
1. Press `Ctrl+Shift+P` to open the command palette
2. Type "Arduino" and select:
   - `Arduino: Verify` - Compile the sketch
   - `Arduino: Upload` - Compile and upload to board
   - `Arduino: Select Board Type` - Change board configuration
   - `Arduino: Select Serial Port` - Choose COM port

### Method 3: Using the Status Bar
Look at the bottom of VS Code for Arduino controls:
- Board type (currently: Arduino Micro)
- Serial port selector
- Verify and Upload buttons

## 🔧 Build Information
- **Board:** Arduino Micro (ATmega32U4)
- **CPU Frequency:** 16MHz
- **Program Storage:** 19,984 bytes used (69% of 28,672 bytes)
- **RAM:** 805 bytes used (31% of 2,560 bytes)

## 📝 Configuration Files
- `.vscode/arduino.json` - Arduino-specific settings
- `.vscode/c_cpp_properties.json` - IntelliSense configuration
- `.vscode/settings.json` - VS Code workspace settings
- `.vscode/tasks.json` - Build tasks (Ctrl+Shift+B)

## 🔌 Before Uploading
1. Connect your Arduino Micro via USB
2. Update the COM port in `.vscode/arduino.json` if needed
3. Press `Ctrl+Shift+P` → `Arduino: Select Serial Port`
4. Press `Ctrl+Shift+P` → `Arduino: Upload`

## 🐛 Troubleshooting

### Red Squiggles on Include Files
This is normal - the libraries are found during compilation. The IntelliSense paths are configured but may need adjustment based on your specific library versions.

### Can't Find Serial Port
1. Check Device Manager for the COM port number
2. Update `.vscode/arduino.json` with the correct port
3. Or use the Arduino: Select Serial Port command

### Compilation Errors
- Make sure all libraries are installed via Arduino IDE Library Manager
- Check that you're using Arduino Micro board type
- Verify the sketch file is named `FormulaRC_BOX.ino`

## 🎮 Next Steps
1. Connect your RC receiver to the Arduino Micro
2. Upload the sketch
3. Test your controls in your racing sim!

Happy racing! 🏎️
