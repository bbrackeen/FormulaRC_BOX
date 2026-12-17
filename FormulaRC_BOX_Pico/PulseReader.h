/* Measures all six receiver channels with the Pico's PIO hardware, so USB traffic and
 * button checks can't disturb the timing. Accurate to about a microsecond.
 */
#ifndef PULSE_READER_H
#define PULSE_READER_H

#include <Arduino.h>
#include <hardware/clocks.h>
#include <hardware/pio.h>

class PulseReader
{
public:
  bool begin(const uint8_t *pins, int count)
  {
    // Counts down from 0xFFFFFFFF while the pin is high, at 2 instructions per microsecond
    static uint16_t code[7];
    code[0] = pio_encode_wait_pin(false, 0);
    code[1] = pio_encode_wait_pin(true, 0);
    code[2] = pio_encode_mov_not(pio_x, pio_null);
    code[3] = pio_encode_jmp_x_dec(4);
    code[4] = pio_encode_jmp_pin(3);
    code[5] = pio_encode_mov_not(pio_isr, pio_x);
    code[6] = pio_encode_push(false, false);
    static pio_program_t program;
    program.instructions = code;
    program.length = 7;
    program.origin = -1;

    int offsets[2] = {-1, -1};
    for (int i = 0; i < count && i < MAX_CHANNELS; i++)
    {
      int block = i / 4; // Each PIO block has 4 state machines
      PIO pio = block == 0 ? pio0 : pio1;
      if (offsets[block] < 0)
      {
        if (!pio_can_add_program(pio, &program))
          return false;
        offsets[block] = pio_add_program(pio, &program);
      }
      int sm = pio_claim_unused_sm(pio, false);
      if (sm < 0)
        return false;

      pio_gpio_init(pio, pins[i]);
      gpio_disable_pulls(pins[i]); // The resistor divider already pulls the pin low
      pio_sm_set_consecutive_pindirs(pio, sm, pins[i], 1, false);

      pio_sm_config config = pio_get_default_sm_config();
      sm_config_set_wrap(&config, offsets[block], offsets[block] + program.length - 1);
      sm_config_set_in_pins(&config, pins[i]);
      sm_config_set_jmp_pin(&config, pins[i]);
      sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_RX);
      sm_config_set_clkdiv(&config, clock_get_hz(clk_sys) / 2000000.0f);
      pio_sm_init(pio, sm, offsets[block], &config);
      pio_sm_set_enabled(pio, sm, true);

      channels[i].pio = pio;
      channels[i].sm = sm;
    }
    return true;
  }

  // Returns true and the pulse width in microseconds when a new pulse is waiting
  bool read(int channel, uint16_t &width)
  {
    Reader &reader = channels[channel];
    if (!reader.pio || pio_sm_is_rx_fifo_empty(reader.pio, reader.sm))
      return false;
    uint32_t value = pio_sm_get(reader.pio, reader.sm);
    width = value > 65535 ? 65535 : value;
    return true;
  }

private:
  static const int MAX_CHANNELS = 8;
  struct Reader
  {
    PIO pio = nullptr;
    uint sm = 0;
  };
  Reader channels[MAX_CHANNELS];
};

#endif
