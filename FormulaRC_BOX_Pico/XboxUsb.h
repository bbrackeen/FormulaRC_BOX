/* Makes the Pico appear as a wired Xbox 360 controller.
 *
 * The descriptor is the one used by the ArduinoXInput AVR core (MIT, Copyright (c) 2019
 * David Madison), which this project's Micro version already uses.
 */
#ifndef XBOX_USB_H
#define XBOX_USB_H

#include <Adafruit_TinyUSB.h>

class XboxUsb : public Adafruit_USBD_Interface
{
public:
  bool begin();
  bool ready();                                // True when a new report can be sent
  bool send(const uint8_t *report, uint8_t length);

  uint16_t getInterfaceDescriptor(uint8_t, uint8_t *buffer, uint16_t size) override;
};

#endif
