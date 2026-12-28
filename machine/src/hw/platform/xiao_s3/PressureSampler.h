/*
  PressureSampler: what is done with the ADC in one slot of the task of the bus (BusSchedule.h): the next conversion started, the one before read, and every
  slot accounted for (PressureWindows.h): the ones that went by without the task, or whose conversion could not be started or read, are readings that failed.

  Adc is the hardware (I2cTask.cpp) or its model (test/test_xiao_pressure.cpp):
    bool start(PressureWindows::Channel)   one conversion ordered
    bool read(int16_t &)                   the result of the last one that ended
    uint64_t nowUs()
    void window(const PressureWindow &)    a window is finished
*/

#pragma once
#include "BusSchedule.h"
#include "PressureWindows.h"

template <class Adc>
class PressureSampler {
  public:
    static const uint32_t MISSED_MAX = 5 * PressureWindows::READINGS;   // 5 windows: enough for a fault, whatever the time without the task

    explicit PressureSampler(Adc &adc) : adc_(adc) {}

    void slot(const BusSchedule::Slot &slot) {
      // The channels are taken in the order of the slots, before the results: the one of the last conversion is still to be read
      const uint32_t missed = slot.missed < MISSED_MAX ? slot.missed : MISSED_MAX;
      PressureWindows::Channel missedChannels[MISSED_MAX];
      for (uint32_t i = 0; i < missed; i++) {
        missedChannels[i] = windows_.nextChannel();
      }
      const PressureWindows::Channel channel = windows_.nextChannel();

      const uint64_t orderedAt = adc_.nowUs();
      const bool started = slot.onTime && adc_.start(channel);

      // Not read when the ADC has just refused the order: two transactions that time out would take two slots
      if (converting_) {
        int16_t raw = 0;
        bool good = (started || !slot.onTime) && adc_.read(raw);
        good = good && (!started || adc_.nowUs() - orderedAt <= BusSchedule::READ_BEFORE_US);
        add(channel_, good, raw);
      }
      for (uint32_t i = 0; i < missed; i++) {
        add(missedChannels[i], false, 0);
      }

      converting_ = started;
      channel_ = channel;
      if (!started) {
        add(channel, false, 0);
      }
    }

  private:
    void add(PressureWindows::Channel channel, bool good, int16_t raw) {
      PressureWindow window;
      if (windows_.add(channel, good, raw, window)) {
        adc_.window(window);
      }
    }

    Adc &adc_;
    PressureWindows windows_;
    bool converting_ = false;                                               // a conversion was started in the last slot...
    PressureWindows::Channel channel_ = PressureWindows::CHANNEL_PRESSURE;   // ...of this channel
};
