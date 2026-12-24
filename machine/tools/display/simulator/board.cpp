// board.cpp: see board.h

#include <chrono>
#include <condition_variable>
#include <thread>
#include <windows.h>   // (not with Arduino.h, see web_server.h: hence the declaration below)
#include "board.h"

extern unsigned long stubNow;   // what millis() returns (test/stubs/ArduinoStubs.cpp)

typedef std::chrono::steady_clock PcClock;

std::mutex boardLock;

static double nowMicros = 0;
static void (*everyMs)() = nullptr;

// The two clocks were together at this moment; the speed counts from there
static double speed = 1;
static bool paused = false;
static std::condition_variable_any pauseChanged;   // (a sleep of 1 ms can last 15 on Windows: a script makes thousands of steps)
static double anchorMicros = 0;
static PcClock::time_point anchorPc = PcClock::now();

// A board later than this does not run after the time lost (the PC slept, or was too slow): it goes on from now
static const double LATE_MAX_MICROS = 200000;

// As fast as the PC can: the page still gets its turn this often
static const std::chrono::milliseconds TURN_OF_THE_PAGE(20);

static void anchor() {
  anchorMicros = nowMicros;
  anchorPc = PcClock::now();
}

static void letThePageIn() {
  boardLock.unlock();
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
  boardLock.lock();
}

void boardWaitWhilePaused() {
  if (!paused) {
    return;
  }
  while (paused) {
    pauseChanged.wait(boardLock);   // the page has its turn meanwhile
  }
  anchor();
}

void boardWaitForPause() {
  while (!paused) {
    pauseChanged.wait(boardLock);
  }
}

// Waits until the clock of the PC has reached the one of the board
static void waitForPc() {
  boardWaitWhilePaused();
  for (;;) {
    const PcClock::time_point pc = PcClock::now();
    if (speed == 0) {
      if (pc - anchorPc > TURN_OF_THE_PAGE) {
        letThePageIn();
        anchor();
      }
      return;
    }
    const double pcMicros = std::chrono::duration<double, std::micro>(pc - anchorPc).count() * speed;
    const double ahead = nowMicros - anchorMicros - pcMicros;
    if (ahead < -LATE_MAX_MICROS) {
      anchor();
    }
    if (ahead <= 0) {
      return;
    }
    letThePageIn();
  }
}

double boardMicros() { return nowMicros; }

void boardStart() {
  timeBeginPeriod(1);   // else Windows sleeps 15 ms at a time: the passes would come in bursts, a frame of the page each
  anchor();
}

void boardSpend(double micros) {
  nowMicros += micros;
  // Millisecond by millisecond: an edge of the encoder in the middle of a long drawing has its own time
  while (nowMicros >= (stubNow + 1) * 1000.0) {
    stubNow++;
    if (everyMs) {
      everyMs();
    }
    waitForPc();
  }
}

void boardWholeMs() {
  if (nowMicros > stubNow * 1000.0) {
    nowMicros = (stubNow + 1) * 1000.0;
    boardSpend(0);   // (the world of that millisecond)
  }
}

void boardEveryMs(void (*world)()) { everyMs = world; }

void boardSetSpeed(double newSpeed) {
  speed = newSpeed;
  anchor();
}

double boardSpeed() { return speed; }

void boardPause(bool wanted) {
  paused = wanted;
  pauseChanged.notify_all();
}
bool boardPaused() { return paused; }
