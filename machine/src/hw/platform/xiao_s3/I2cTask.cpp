// I2cTask.cpp: the task that owns the I2C bus of the XIAO, and the functions of the platform that go through it: I2cBus.h (the dimmer), the
// pressure of Platform.h, Contacts.h.
//
// It takes the place of the timer interrupt of the R4: a timer wakes it every 2.5 ms, and its priority is over the one of the loop, so the pressure is
// sampled at even times whatever the loop draws. What it does in a slot: BusSchedule.h. What the readings become: PressureSampler.h,
// PressureWindows.h, ExpanderInputs.h. NEVER RUN ON A BOARD: every time given here is calculated.
//
// The loop never waits for the task without a limit, and what it reads tells by its age that the task is stuck: the pressure becomes a fault
// (WindowSilence), the contacts are lost (platformContactsLost()), the dimmer is silent. Asleep in a transaction that will not end, it is woken by the loop
// (wakeStuckTask()). A task that hangs for good restarts the chip (task watchdog).

#include <Arduino.h>
#include <driver/timer.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include "../../../common/config/Config.h"
#include "../Contacts.h"
#include "../I2cBus.h"
#include "../Platform.h"
#include "BusRequest.h"
#include "BusSchedule.h"
#include "ExpanderInputs.h"
#include "I2cPort.h"
#include "PressureSampler.h"
#include "SlotClock.h"

static const uint32_t TASK_STACK_BYTES = 4096;
static const UBaseType_t TASK_PRIORITY = 20;      // over the loop (1), under the timers (22)
static const BaseType_t TASK_CORE = 1;            // with the loop, away from the radio
static const uint32_t TICK_WAIT_MS = 10;          // the timer does not come: the loop and the contacts are served all the same
static const uint32_t REQUEST_WAIT_MS = 20;       // the loop waits this long at most: about 3 ms normally, 4 transactions that time out at worst
static const uint32_t CONTACTS_WAIT_MS = 100;     // the first reading of the contacts, once, at the start (about 30 ms expected)

enum WakeBit : uint32_t { WAKE_TICK = 1, WAKE_REQUEST = 2 };

static TaskHandle_t task = nullptr;
static SlotClock slots;                           // told by the interrupt of the timer, read by the task
static volatile bool pressureWanted = false;

// ---------- Between the task and the loop: under the lock ----------
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static BusRequest request;
static ExpanderInputs inputs;
static StaticSemaphore_t answeredMemory;
static SemaphoreHandle_t answered = nullptr;      // a wake-up of the loop, no more: the answer is in `request`

// The queue of the finished windows. 16 windows = 320 ms of slack for a slow pass of the loop, as on the R4.
static const uint8_t QUEUE_SIZE = 16;
static PressureWindow queue[QUEUE_SIZE];
static uint8_t head = 0;
static uint8_t tail = 0;
static uint32_t lostWindows = 0;
static uint32_t lastWindowAt = 0;

// ---------- The task only ----------
static BusSchedule schedule;

class Lock {
  public:
    Lock() { portENTER_CRITICAL(&lock); }
    ~Lock() { portEXIT_CRITICAL(&lock); }
};

static uint64_t elapsedUs() { return slots.elapsedUs(esp_timer_get_time); }

// ---------- The pressure (ADS1115) ----------
struct Ads1115 {
  // A0 or A1 against GND, +/- 4.096 V, converting all the time, 860 SPS, comparator off. Bit 15 (start) is for single conversions only, and read back it
  // says whether one runs: it is not compared.
  static uint16_t configOf(PressureWindows::Channel channel) {
    const uint16_t input = channel == PressureWindows::CHANNEL_RAIL ? 5 : 4;
    return (uint16_t)(input << 12 | 1 << 9 | 0 << 8 | 7 << 5 | 3);
  }

  bool select(PressureWindows::Channel channel) {
    const uint16_t config = configOf(channel);
    const uint8_t data[] = {0x01, (uint8_t)(config >> 8), (uint8_t)config};
    return i2cPortWrite(I2C_ADDRESS_ADC, data, sizeof(data));
  }

  bool configured(PressureWindows::Channel channel, bool &same) {
    uint8_t data[2];
    if (!i2cPortReadRegister(I2C_ADDRESS_ADC, 0x01, data, sizeof(data))) {
      return false;
    }
    same = ((data[0] << 8 | data[1]) & 0x7FFF) == configOf(channel);
    return true;
  }

  bool read(int16_t &raw) {
    uint8_t data[2];
    if (!i2cPortReadRegister(I2C_ADDRESS_ADC, 0x00, data, sizeof(data))) {
      return false;
    }
    raw = (int16_t)(data[0] << 8 | data[1]);
    return true;
  }

  uint64_t nowUs() { return elapsedUs(); }

  void window(const PressureWindow &window) {
    Lock locked;
    lastWindowAt = millis();
    const uint8_t next = (uint8_t)((head + 1) % QUEUE_SIZE);
    if (next == tail) {
      lostWindows++;   // the loop did not take the windows for 320 ms: this one is dropped
      return;
    }
    queue[head] = window;
    head = next;
  }
};

static Ads1115 adc;
static PressureSampler<Ads1115> sampler(adc);

// ---------- The expander (AW9523) ----------
static bool readPair(uint8_t reg, uint16_t &value) {
  uint8_t data[2];
  if (!i2cPortReadRegister(I2C_ADDRESS_EXPANDER, reg, data, sizeof(data))) {
    return false;
  }
  value = (uint16_t)(data[0] | data[1] << 8);
  return true;
}

// (`inputs` is read here without the lock where only the task changes it; the loop changes it in startedBlind() only)
static void serveExpander() {
  if (inputs.configuring()) {
    const ExpanderInputs::Write write = inputs.nextWrite();
    const bool ok = i2cPortWrite(I2C_ADDRESS_EXPANDER, write.bytes, write.length);
    Lock locked;
    inputs.written(ok, millis());
    return;
  }
  uint16_t levels = 0, directions = 0;
  const bool ok = readPair(ExpanderInputs::REG_LEVELS, levels) && readPair(ExpanderInputs::REG_DIRECTIONS, directions);
  Lock locked;
  inputs.read(ok, levels, directions, millis());
}

// ---------- The requests of the loop ----------
static void serveRequest() {
  BusRequest::Job job;
  {
    Lock locked;
    if (!request.take(job)) {
      return;   // given up in the meantime
    }
  }
  const bool ok = job.isRead ? i2cPortRead(job.address, job.data, job.length) : i2cPortWrite(job.address, job.data, job.length);
  bool wanted;
  {
    Lock locked;
    wanted = request.finish(job, ok);
  }
  if (wanted) {
    xSemaphoreGive(answered);
  }
}

// ---------- The task ----------
// A timer of the chip and not esp_timer, whose callbacks come from a task of core 0: the radio there would make the ticks late, a late tick loses a reading, and
// 100 ms of them lose the pressure. Its interrupt is on the core of this task, which asks for it. In IRAM with all it calls, so that a write of the flash
// does not hold it back: the ticks go on being counted (SlotClock), and the task, which waits for the end of that write, finds the slot it is in.
static const timer_group_t TICK_GROUP = TIMER_GROUP_1;
static const timer_idx_t TICK_TIMER = TIMER_1;

static bool IRAM_ATTR onTick(void *) {
  slots.tick(esp_timer_get_time());
  BaseType_t woken = pdFALSE;
  xTaskNotifyFromISR(task, WAKE_TICK, eSetBits, &woken);
  return woken == pdTRUE;
}

// The timer reloads itself: a tick served late does not move the next ones, which stay on the slots
static bool startTicks() {
  timer_config_t config = {};
  config.divider = APB_CLK_FREQ / 1000000;   // 1 us
  config.counter_dir = TIMER_COUNT_UP;
  config.counter_en = TIMER_PAUSE;
  config.alarm_en = TIMER_ALARM_EN;
  config.auto_reload = TIMER_AUTORELOAD_EN;
  return timer_init(TICK_GROUP, TICK_TIMER, &config) == ESP_OK && timer_set_counter_value(TICK_GROUP, TICK_TIMER, 0) == ESP_OK &&
         timer_set_alarm_value(TICK_GROUP, TICK_TIMER, BusSchedule::SLOT_US) == ESP_OK && timer_enable_intr(TICK_GROUP, TICK_TIMER) == ESP_OK &&
         timer_isr_callback_add(TICK_GROUP, TICK_TIMER, onTick, nullptr, ESP_INTR_FLAG_IRAM) == ESP_OK && timer_start(TICK_GROUP, TICK_TIMER) == ESP_OK;
}

static void runTask(void *) {
  esp_task_wdt_add(nullptr);
  pinMode(PIN_EXPANDER_INT, INPUT);   // its pull-up is on the carrier
  i2cPortOpen();

  startTicks();   // (refused: the task goes on every TICK_WAIT_MS, the pressure is a fault, the rest works)

  for (;;) {
    uint32_t woken = 0;
    xTaskNotifyWait(0, UINT32_MAX, &woken, pdMS_TO_TICKS(TICK_WAIT_MS));
    esp_task_wdt_reset();

    const BusSchedule::Slot slot = schedule.wake(elapsedUs());
    if (slot.isNew && pressureWanted) {
      sampler.slot(slot);
    }

    // INT is looked at here and not by an interrupt: it stays low until the ports are read, so a change waits 2.5 ms at most, and a line that chatters
    // costs nothing
    const uint32_t now = millis();
    const bool expanderDue = inputs.due(now, digitalRead(PIN_EXPANDER_INT) == LOW);
    bool requestWaiting;
    {
      Lock locked;
      requestWaiting = request.waiting();
    }
    switch (schedule.choose(slot.isNew, elapsedUs(), requestWaiting, expanderDue, inputs.lateMs(now))) {
      case BusSchedule::SERVE_REQUEST:  serveRequest(); break;
      case BusSchedule::SERVE_EXPANDER: serveExpander(); break;
      default: break;
    }
  }
}

// ---------- I2cBus.h: called by the loop ----------
// The task and all it owns start with the first of these that is called: PumpDimmer::begin(), before the contacts and the pressure.
void i2cBusBegin() {
  if (task != nullptr) {
    return;
  }
  answered = xSemaphoreCreateBinaryStatic(&answeredMemory);
  inputs.begin(millis());
  if (xTaskCreatePinnedToCore(runTask, "i2c", TASK_STACK_BYTES, nullptr, TASK_PRIORITY, &task, TASK_CORE) != pdPASS) {
    task = nullptr;   // nothing answers: the dimmer is silent, the contacts lost, the pressure not read
  }
}

uint16_t i2cBusRecoveries() { return i2cPortRecoveries(); }

static bool ask(uint8_t address, bool isRead, uint8_t *data, uint8_t length) {
  if (task == nullptr) {
    return false;
  }
  uint32_t number;
  {
    Lock locked;
    number = request.post(address, isRead, data, length);
  }
  if (number == 0) {
    return false;
  }
  xTaskNotify(task, WAKE_REQUEST, eSetBits);

  const uint32_t askedAt = millis();
  for (;;) {
    // The state is looked at BEFORE each wait and after the last one: a wake-up left from a request given up, or one that came before the wait,
    // changes nothing
    const uint32_t waited = millis() - askedAt;
    {
      Lock locked;
      bool ok;
      if (request.collect(number, ok, data)) {
        return ok;
      }
      if (waited >= REQUEST_WAIT_MS) {
        request.giveUp();
        return false;
      }
    }
    xSemaphoreTake(answered, pdMS_TO_TICKS(REQUEST_WAIT_MS - waited));
  }
}

bool i2cBusWrite(uint8_t address, const uint8_t *data, uint8_t length) {
  return ask(address, false, const_cast<uint8_t *>(data), length);   // (a write only reads them)
}

bool i2cBusRead(uint8_t address, uint8_t *data, uint8_t length) { return ask(address, true, data, length); }

// ---------- The pressure of Platform.h: called by the loop ----------
// True even if the ADC does not answer: the windows then say it (a ratio of 0), and the sensor is a fault rather than absent
bool platformPressureBegin() {
  i2cBusBegin();
  if (task == nullptr) {
    return false;
  }
  {
    Lock locked;
    lastWindowAt = millis();
  }
  pressureWanted = true;
  return true;
}

bool platformPressureTake(PressureWindow &window) {
  static WindowSilence silence;
  if (!pressureWanted) {
    return false;
  }
  Lock locked;
  if (tail != head) {
    window = queue[tail];
    tail = (uint8_t)((tail + 1) % QUEUE_SIZE);
    return true;
  }
  if (!silence.due(millis(), lastWindowAt)) {
    return false;
  }
  window.sum = 0;   // the task gives nothing any more: a window that cannot be trusted, in its place
  window.count = PRESSURE_WINDOW_SAMPLES;
  return true;
}

uint32_t platformPressureLost() {
  Lock locked;
  return lostWindows;
}

// ---------- Contacts.h: called by the loop ----------
// Waits for the first reading: the caller takes it at once for the position at power-up. Once in all, 100 ms at most: without an expander the
// machine starts all the same.
void platformContactBegin(uint8_t) {
  static bool waited = false;
  i2cBusBegin();
  if (waited || task == nullptr) {
    return;
  }
  waited = true;
  const uint32_t from = millis();
  for (;;) {
    {
      Lock locked;
      if (inputs.known()) {
        return;
      }
      if ((uint32_t)(millis() - from) >= CONTACTS_WAIT_MS) {
        inputs.startedBlind();
        return;
      }
    }
    delay(1);
  }
}

bool platformContactClosed(uint8_t pin) {
  Lock locked;
  return pin < 16 && (inputs.closed() >> pin & 1);
}

// xTaskAbortDelay() ends the sleep of a task as if its time were over: the driver then goes through its own timeout. The transaction may end just before it: the
// task is then woken in its own wait, looks at what there is to do and sleeps again; at worst a next transaction is refused, one reading in all.
// (Not in an interrupt nor in a critical section.)
static void wakeStuckTask() {
  if (i2cPortStuck(millis())) {
    xTaskAbortDelay(task);
  }
}

// (Asked in every pass, whatever runs: the task is looked at here)
bool platformContactsLost() {
  if (task == nullptr) {
    return true;
  }
  wakeStuckTask();
  Lock locked;
  return inputs.lost(millis());
}

bool platformMachineOff() {
  Lock locked;
  return inputs.machineOff();
}
