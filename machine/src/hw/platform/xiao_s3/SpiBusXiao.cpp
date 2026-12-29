// SpiBusXiao.cpp: the lock of the SPI bus (SpiBus.h) on a mutex of FreeRTOS. A mutex and not a binary semaphore: it has an owner, and the priority of
// who waits passes to who holds it. NOT TRIED ON A BOARD YET.
#include "../SpiBus.h"
#include "SpiBusTurns.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

static_assert(configTICK_RATE_HZ == 1000, "SpiBusTurns counts in ticks of 1 ms");

namespace {

class BusMutex {
  public:
    BusMutex() : handle_(xSemaphoreCreateMutexStatic(&memory_)) {}   // (its memory is here: it cannot fail)
    void take() { xSemaphoreTake(handle_, portMAX_DELAY); }
    bool tryTake() { return xSemaphoreTake(handle_, 0) == pdTRUE; }
    void give() { xSemaphoreGive(handle_); }
    void sleepTick() { vTaskDelay(1); }

  private:
    StaticSemaphore_t memory_;
    SemaphoreHandle_t handle_;
};

// Made at its first use, so before any access whatever the order of the setup; the compiler guards it against two tasks at once.
SpiBusTurns<BusMutex> &turns() {
  static BusMutex mutex;
  static SpiBusTurns<BusMutex> theTurns(mutex);
  return theTurns;
}

}

void spiBusTake() { turns().take(); }
bool spiBusTryTake(bool comesBack) { return turns().tryTake(comesBack); }
void spiBusGive() { turns().give(); }
bool spiBusWanted() { return turns().wanted(); }
