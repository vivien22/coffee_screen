// PulsesXiao.cpp: the pulses of the two flow sensors on the ESP32-S3 (see Platform.h), counted by the hardware (PCNT): no interrupt per pulse, and
// none lost while the flash is written. NOT TRIED ON A BOARD YET.
#include "../../../common/config/Config.h"
#include "../ConsoleOut.h"
#include "../Platform.h"
#include "PulseCounter.h"
#include <driver/gpio.h>
#include <driver/pcnt.h>
#include <soc/io_mux_reg.h>

// A level shorter than this is not a pulse: the pump switches the mains beside these wires. The sensors give 300 Hz at most.
static const uint16_t GLITCH_US = 10;
static const uint16_t GLITCH_CYCLES = GLITCH_US * 80;   // of the 80 MHz of the peripherals; 1023 at most
static_assert(GLITCH_CYCLES <= 1023, "the filter of the PCNT has 10 bits");

struct FlowInput {
  uint8_t pin;
  pcnt_unit_t unit;
  PulseCounter pulses;
};
static FlowInput flowIn = {PIN_FLOW_IN, PCNT_UNIT_0, PulseCounter()};
static FlowInput flowOut = {PIN_FLOW_OUT, PCNT_UNIT_1, PulseCounter()};

// The falling edge, as on the Nano R4: one per pulse.
static bool beginInput(const FlowInput &input) {
  pcnt_config_t config = {};
  config.pulse_gpio_num = input.pin;
  config.ctrl_gpio_num = PCNT_PIN_NOT_USED;
  config.lctrl_mode = PCNT_MODE_KEEP;
  config.hctrl_mode = PCNT_MODE_KEEP;
  config.pos_mode = PCNT_COUNT_DIS;
  config.neg_mode = PCNT_COUNT_INC;
  config.counter_h_lim = PULSE_COUNTER_LIMIT;
  config.counter_l_lim = 0;
  config.unit = input.unit;
  config.channel = PCNT_CHANNEL_0;
  if (pcnt_unit_config(&config) != ESP_OK) {
    return false;
  }

  // The pull-ups and the dividers are on the boards. The driver has just switched the one of the chip on: it would raise the low level of the Out
  // sensor to 0.81 V, where a low level is 0.825 V at most (review of 2026-12-28, F5). Off, and looked at in the register of the pin.
  const gpio_num_t pin = (gpio_num_t)input.pin;
  gpio_set_pull_mode(pin, GPIO_FLOATING);
  const bool floating = (REG_READ(GPIO_PIN_MUX_REG[input.pin]) & (FUN_PU | FUN_PD)) == 0;

  // From 0, once the level of the pin is its own
  const bool counts = pcnt_set_filter_value(input.unit, GLITCH_CYCLES) == ESP_OK && pcnt_filter_enable(input.unit) == ESP_OK &&
                      pcnt_counter_pause(input.unit) == ESP_OK && pcnt_counter_clear(input.unit) == ESP_OK &&
                      pcnt_counter_resume(input.unit) == ESP_OK;
  return floating && counts;
}

// An input that does not count gives no pulse: the no-flow safety then stops the pump. The line says why.
void platformPulsesBegin() {
  const bool in = beginInput(flowIn);
  const bool out = beginInput(flowOut);
  if (!in || !out) {
    consolePrintln(!in ? "ERR flow In input not set" : "ERR flow Out input not set");
  }
}

// What the hardware has counted; a reading that fails gives the last one taken: no pulse, rather than any number
static int16_t countOf(const FlowInput &input) {
  int16_t count = 0;
  return pcnt_get_counter_value(input.unit, &count) == ESP_OK ? count : input.pulses.taken();
}

// The two counters are read one right after the other: about a microsecond apart, for pulses of some milliseconds
FlowPulses platformPulsesTake() {
  const int16_t in = countOf(flowIn), out = countOf(flowOut);
  FlowPulses pulses;
  pulses.in = flowIn.pulses.take(in);
  pulses.out = flowOut.pulses.take(out);
  return pulses;
}

FlowPulses platformPulsesWaiting() {
  const int16_t in = countOf(flowIn), out = countOf(flowOut);
  FlowPulses pulses;
  pulses.in = flowIn.pulses.waiting(in);
  pulses.out = flowOut.pulses.waiting(out);
  return pulses;
}
