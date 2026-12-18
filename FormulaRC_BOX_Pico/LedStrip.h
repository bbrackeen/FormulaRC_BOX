/* Drives a WS2812 RGB strip with the Pico's PIO hardware. The whole strip fits in the
 * hardware's queue, so sending never makes the controls wait.
 */
#ifndef LED_STRIP_H
#define LED_STRIP_H

#include <Arduino.h>
#include <hardware/clocks.h>
#include <hardware/pio.h>

#include "StripColors.h"

static_assert(STRIP_LEDS <= 8, "The queue holds 8 LEDs. A longer strip would make loop() wait.");

class LedStrip
{
public:
  bool begin(uint8_t pin)
  {
    // The standard WS2812 program: 10 steps per bit, high for 2 (a 0) or 7 (a 1)
    static const uint16_t CODE[] = {0x6221, 0x1123, 0x1400, 0xa442};
    static pio_program_t program;
    program.instructions = CODE;
    program.length = 4;
    program.origin = -1;

    PIO block = pio1; // The pulse reader leaves two state machines free here
    if (!pio_can_add_program(block, &program))
      return false;
    int claimed = pio_claim_unused_sm(block, false);
    if (claimed < 0)
      return false;
    sm = claimed;
    uint offset = pio_add_program(block, &program);

    pio_gpio_init(block, pin);
    pio_sm_set_consecutive_pindirs(block, sm, pin, 1, true);
    pio_sm_config config = pio_get_default_sm_config();
    sm_config_set_wrap(&config, offset, offset + 3);
    sm_config_set_sideset(&config, 1, false, false);
    sm_config_set_sideset_pins(&config, pin);
    sm_config_set_out_shift(&config, false, true, 24);
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&config, clock_get_hz(clk_sys) / 8000000.0f);
    pio_sm_init(block, sm, offset, &config);
    pio_sm_set_enabled(block, sm, true);
    pio = block;
    return true;
  }

  // Leave at least 1ms between calls, which is how the strip knows a new picture starts
  void show(const Color *leds)
  {
    if (!pio || !pio_sm_is_tx_fifo_empty(pio, sm))
      return;
    for (int i = 0; i < STRIP_LEDS; i++)
      pio_sm_put(pio, sm, (uint32_t)leds[i].g << 24 | (uint32_t)leds[i].r << 16 | (uint32_t)leds[i].b << 8);
  }

private:
  PIO pio = nullptr;
  uint sm = 0;
};

#endif
