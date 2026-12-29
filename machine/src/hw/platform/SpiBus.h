/*
  SpiBus: whose turn it is on the SPI bus that the screen and the probe of the boiler (MAX31865) share. EVERY transaction of either is made
  between a take and a give.

  On the XIAO ESP32-S3 the display will be a task of its own, that the control interrupts anywhere, in the middle of a drawing too. The mutexes of
  the SPI library wait without limit and have no "try" (SPIClass::beginTransaction(), core 2.0.17): the control would wait for the drawing. So this lock
  goes before them, and whoever has it finds those of the library free.
    - The control never waits: spiBusTryTake() answers at once. Refused with `comesBack`, the probe is noted as waiting.
    - The display takes the bus for a band of about 2 ms at most (Screen.h). Between two bands, if the probe waits, it gives the bus back, and
      spiBusTake() leaves it free for one period of the control before taking it again (xiao_s3/SpiBusTurns.h).
  The lock is not recursive: a take inside a take would block its own task for good.

  On the Nano R4 one loop does everything, each transaction is over before the next one begins: nothing to lock, and all this is empty.

  SPI_BUS_SHARED: the bus has that lock. The ESP32-S3, and the host test that plays the two tasks (test/test_xiao_spi.cpp).
*/

#pragma once

#if defined(BOARD_XIAO_S3) && !defined(SPI_BUS_SHARED)
#define SPI_BUS_SHARED
#endif

#ifdef SPI_BUS_SHARED

void spiBusTake();                    // waits for the bus: the display, and the setup
bool spiBusTryTake(bool comesBack);   // never waits. comesBack: refused, the caller tries again in its next pass, and the display makes room for it
void spiBusGive();
bool spiBusWanted();                  // the probe was refused, and waits

#else

inline void spiBusTake() {}
inline bool spiBusTryTake(bool) { return true; }
inline void spiBusGive() {}

#endif
