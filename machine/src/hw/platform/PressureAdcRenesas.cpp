// PressureAdcRenesas.cpp: the ADC of the pressure transducer on the Nano R4 (see Platform.h).
//
// A timer of the RA4M1 (FspTimer of the core: one of the GPT or AGT left free by the core) calls onTick() PRESSURE_SAMPLE_HZ times
// a second. The interrupt only reads the ADC and adds: no float, no I2C, no Serial. analogRead() of this core waits for its
// conversion (a few microseconds at 14 bits), which is fine in an interrupt as long as nothing else uses the ADC (nothing does).
#include "../../common/config/Config.h"
#include "Platform.h"
#include <FspTimer.h>

static FspTimer timer;

// The queue of the finished windows: written by the interrupt (head), read by the loop (tail). 16 windows = 320 ms of slack for a
// slow pass of the loop.
static const uint8_t QUEUE_SIZE = 16;
static volatile PressureWindow queue[QUEUE_SIZE];
static volatile uint8_t head = 0;
static volatile uint8_t tail = 0;
static volatile uint32_t lost = 0;

// The window being filled (interrupt only)
static uint32_t sum = 0;
static uint16_t count = 0;

static void onTick(timer_callback_args_t *) {
  sum += (uint32_t)analogRead(PIN_PRESSURE);
  count++;
  if (count < PRESSURE_WINDOW_SAMPLES) {
    return;
  }

  const uint8_t next = (uint8_t)((head + 1) % QUEUE_SIZE);
  if (next == tail) {
    lost++;   // the loop did not take the windows for 320 ms: this one is dropped
  } else {
    queue[head].sum = sum;
    queue[head].count = count;
    head = next;
  }
  sum = 0;
  count = 0;
}

bool platformPressureBegin() {
  analogReadResolution(14);   // the whole resolution of the ADC (the core reads 14 bits and maps them to this)

  uint8_t type;
  const int8_t channel = FspTimer::get_available_timer(type);
  if (channel < 0) {
    return false;
  }
  if (!timer.begin(TIMER_MODE_PERIODIC, type, (uint8_t)channel, (float)PRESSURE_SAMPLE_HZ, 0.0f, onTick)) {
    return false;
  }
  timer.setup_overflow_irq();
  timer.open();
  return timer.start();
}

bool platformPressureTake(PressureWindow &window) {
  noInterrupts();
  if (tail == head) {
    interrupts();
    return false;
  }
  window.sum = queue[tail].sum;
  window.count = queue[tail].count;
  tail = (uint8_t)((tail + 1) % QUEUE_SIZE);
  interrupts();
  return true;
}

uint32_t platformPressureLost() {
  return lost;
}
