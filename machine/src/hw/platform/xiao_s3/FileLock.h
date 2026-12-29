/*
  FileLock: whose turn it is to use LittleFS, between the main loop and the task of the web server, the only two that use it once the setup is over.

  LittleFS has a mutex of its own, one for the whole file system, waited for without a limit: the main loop would wait for whatever the network is doing (the
  count of the blocks used, the removal of an app), and the control with it. So every operation on a file is done under this lock, which the loop NEVER waits for:

    main loop      FileTry    has it at once or does something else: the line of the journal stays in RAM (FlashXiao.cpp), a curve or a reading waits for the next pass
    web server     FileTurn   waits for its turn (the loop keeps it for one short step), and gives it back after ONE operation, never between two pieces

  Whoever has it finds the mutex of LittleFS free. Order: this lock, then the one of LittleFS, then the one of the flash; none of them in a critical section
  (portENTER_CRITICAL). What the web server writes also needs the FlashGate (link/FlashGate.h), looked at once the turn is had: a coffee may have started during the wait.
  NVS is not concerned, it has its own mutex.

  A flag and not a mutex of FreeRTOS: nobody waits on it with a priority to lend, the loop does not wait at all. No Arduino here: the tests are on the PC.
*/

#pragma once
#include <atomic>

class FileLock {
  public:
    bool tryTake() { return !taken_.exchange(true); }
    void give() { taken_.store(false); }
    bool taken() const { return taken_.load(); }   // for the tests

  private:
    std::atomic<bool> taken_{false};
};

inline FileLock &fileLock() {
  static FileLock lock;
  return lock;
}

// The main loop, for the life of the object: only if mine()
class FileTry {
  public:
    FileTry() : mine_(fileLock().tryTake()) {}
    ~FileTry() {
      if (mine_) fileLock().give();
    }
    FileTry(const FileTry &) = delete;
    FileTry &operator=(const FileTry &) = delete;
    bool mine() const { return mine_; }

  private:
    const bool mine_;
};

// A task of the network, for the life of the object. rest(): a moment for the other tasks. Never two at once in the same task: the second one would wait for ever
class FileTurn {
  public:
    explicit FileTurn(void (*rest)()) {
      while (!fileLock().tryTake()) {
        rest();
      }
    }
    ~FileTurn() { fileLock().give(); }
    FileTurn(const FileTurn &) = delete;
    FileTurn &operator=(const FileTurn &) = delete;
};
