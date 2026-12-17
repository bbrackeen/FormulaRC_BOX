#include "XboxUsb.h"
#include "device/usbd_pvt.h"

namespace
{
const uint8_t XBOX_INTERFACE_COUNT = 4;
const uint8_t ENDPOINT_IN = 0x81;
const uint8_t ENDPOINT_OUT = 0x02;

const uint8_t XBOX_INTERFACES[] = {
    // Interface 0: controls
    0x09, 0x04, 0x00, 0x00, 0x02, 0xFF, 0x5D, 0x01, 0x00,
    0x11, 0x21, 0x00, 0x01, 0x01, 0x25, 0x81, 0x14, 0x00, 0x00, 0x00, 0x00, 0x13, 0x02, 0x08, 0x00, 0x00,
    0x07, 0x05, 0x81, 0x03, 0x20, 0x00, 0x04,
    0x07, 0x05, 0x02, 0x03, 0x20, 0x00, 0x08,
    // Interface 1: headset (unused)
    0x09, 0x04, 0x01, 0x00, 0x04, 0xFF, 0x5D, 0x03, 0x00,
    0x1B, 0x21, 0x00, 0x01, 0x01, 0x01, 0x83, 0x40, 0x01, 0x04, 0x20, 0x16, 0x85, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x16, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x07, 0x05, 0x83, 0x03, 0x20, 0x00, 0x02,
    0x07, 0x05, 0x04, 0x03, 0x20, 0x00, 0x04,
    0x07, 0x05, 0x85, 0x03, 0x20, 0x00, 0x40,
    0x07, 0x05, 0x05, 0x03, 0x20, 0x00, 0x10,
    // Interface 2: unused
    0x09, 0x04, 0x02, 0x00, 0x01, 0xFF, 0x5D, 0x02, 0x00,
    0x09, 0x21, 0x00, 0x01, 0x01, 0x22, 0x86, 0x07, 0x00,
    0x07, 0x05, 0x86, 0x03, 0x20, 0x00, 0x10,
    // Interface 3: security (unused)
    0x09, 0x04, 0x03, 0x00, 0x00, 0xFF, 0xFD, 0x13, 0x00,
    0x06, 0x41, 0x00, 0x01, 0x01, 0x03};
static_assert(sizeof(XBOX_INTERFACES) == 153 - 9, "Xbox descriptor has the wrong length");

volatile bool connected = false;
CFG_TUSB_MEM_ALIGN uint8_t inBuffer[32];
CFG_TUSB_MEM_ALIGN uint8_t outBuffer[32];

// usbd_edpt_xfer gained a fifth argument (called from an interrupt) in newer TinyUSB versions.
// These let the sketch build with both.
typedef bool (*OldTransfer)(uint8_t, uint8_t, uint8_t *, uint16_t);
typedef bool (*NewTransfer)(uint8_t, uint8_t, uint8_t *, uint16_t, bool);

[[maybe_unused]] bool startTransfer(OldTransfer transfer, uint8_t rhport, uint8_t endpoint, uint8_t *data, uint16_t size)
{
  return transfer(rhport, endpoint, data, size);
}

[[maybe_unused]] bool startTransfer(NewTransfer transfer, uint8_t rhport, uint8_t endpoint, uint8_t *data, uint16_t size)
{
  return transfer(rhport, endpoint, data, size, false);
}

// ----- TinyUSB class driver -----

void driverInit() {}

bool driverDeinit() { return true; }

void driverReset(uint8_t) { connected = false; }

uint16_t driverOpen(uint8_t rhport, tusb_desc_interface_t const *interface, uint16_t maxLength)
{
  bool ours = interface->bInterfaceClass == 0xFF &&
              (interface->bInterfaceSubClass == 0x5D || interface->bInterfaceSubClass == 0xFD);
  if (!ours)
    return 0;

  // Open every endpoint up to the next interface
  uint8_t const *start = (uint8_t const *)interface;
  uint16_t length = tu_desc_len(start);
  while (length < maxLength)
  {
    uint8_t const *desc = start + length;
    uint8_t type = tu_desc_type(desc);
    if (tu_desc_len(desc) == 0 || type == TUSB_DESC_INTERFACE || type == TUSB_DESC_INTERFACE_ASSOCIATION)
      break;
    if (type == TUSB_DESC_ENDPOINT && !usbd_edpt_open(rhport, (tusb_desc_endpoint_t const *)desc))
      return 0;
    length += tu_desc_len(desc);
  }

  if (interface->bInterfaceNumber == 0)
  {
    connected = true;
    startTransfer(usbd_edpt_xfer, rhport, ENDPOINT_OUT, outBuffer, sizeof(outBuffer));
  }
  return length;
}

bool driverControl(uint8_t, uint8_t, tusb_control_request_t const *) { return false; }

bool driverTransfer(uint8_t rhport, uint8_t endpoint, xfer_result_t, uint32_t)
{
  // The console sends rumble and light commands. Accept and ignore them.
  if (endpoint == ENDPOINT_OUT)
    startTransfer(usbd_edpt_xfer, rhport, ENDPOINT_OUT, outBuffer, sizeof(outBuffer));
  return true;
}

const usbd_class_driver_t XBOX_DRIVER = {
    .name = "Xbox",
    .init = driverInit,
    .deinit = driverDeinit,
    .reset = driverReset,
    .open = driverOpen,
    .control_xfer_cb = driverControl,
    .xfer_cb = driverTransfer,
    .xfer_isr = nullptr,
    .sof = nullptr};
} // namespace

extern "C" usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *count)
{
  *count = 1;
  return &XBOX_DRIVER;
}

extern "C" uint8_t const *tud_descriptor_device_cb(void);

// Call while detached from USB
bool XboxUsb::begin()
{
  TinyUSBDevice.clearConfiguration(); // Also removes the serial port
  TinyUSBDevice.setID(0x045E, 0x028E);
  TinyUSBDevice.setDeviceVersion(0x0114);
  TinyUSBDevice.setConfigurationMaxPower(500);

  // The library has no setter for the device class
  tusb_desc_device_t *device = (tusb_desc_device_t *)tud_descriptor_device_cb();
  device->bDeviceClass = 0xFF;
  device->bDeviceSubClass = 0xFF;
  device->bDeviceProtocol = 0xFF;

  return TinyUSBDevice.addInterface(*this);
}

uint16_t XboxUsb::getInterfaceDescriptor(uint8_t, uint8_t *buffer, uint16_t size)
{
  if (!buffer)
    return sizeof(XBOX_INTERFACES);
  if (size < sizeof(XBOX_INTERFACES))
    return 0;
  TinyUSBDevice.allocInterface(XBOX_INTERFACE_COUNT);
  memcpy(buffer, XBOX_INTERFACES, sizeof(XBOX_INTERFACES));
  return sizeof(XBOX_INTERFACES);
}

bool XboxUsb::ready()
{
  return connected && tud_ready() && usbd_edpt_ready(0, ENDPOINT_IN);
}

bool XboxUsb::send(const uint8_t *report, uint8_t length)
{
  if (length > sizeof(inBuffer) || !ready() || !usbd_edpt_claim(0, ENDPOINT_IN))
    return false;
  memcpy(inBuffer, report, length);
  if (startTransfer(usbd_edpt_xfer, 0, ENDPOINT_IN, inBuffer, length))
    return true;
  usbd_edpt_release(0, ENDPOINT_IN);
  return false;
}
