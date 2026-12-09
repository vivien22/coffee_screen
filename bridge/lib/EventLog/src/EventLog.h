// A ring of the last events (Wi-Fi lost, Bluetooth error, USB device gone...), each with the uptime in milliseconds.
// Pure C++ (tested on the PC, test/test_eventlog.cpp). It works on a storage given by the caller, so that the bridge can put it in
// memory that survives a software reset or a crash (RTC_NOINIT_ATTR): the events before the restart are still there after it.
// Not thread safe: the caller locks.
#pragma once
#include <stddef.h>
#include <stdint.h>

class EventLog {
  public:
    static const size_t TEXT_SIZE = 72;

    struct Entry {
      uint32_t ms;               // uptime of the boot in which it happened
      uint16_t boot;             // number of that boot (the count of begin() calls on a valid storage, from 1)
      char text[TEXT_SIZE];
    };

    // The storage is `bytes` long, 4-byte aligned. A storage that is not one of ours (first start, power loss: its content is random)
    // is cleared; one of ours is kept. Returns true if the earlier events were kept.
    bool begin(void *storage, size_t bytes);

    void add(uint32_t ms, const char *text);   // cut to TEXT_SIZE - 1, control characters replaced by spaces
    void addf(uint32_t ms, const char *format, ...) __attribute__((format(printf, 3, 4)));

    size_t size() const;                // entries kept
    uint32_t total() const;             // entries since the storage was cleared (more than size() once the ring is full)
    uint16_t boot() const;              // number of the running boot
    bool get(size_t index, Entry &out) const;   // 0 is the oldest kept

  private:
    struct Header {
      uint32_t magic;
      uint32_t total;
      uint16_t boot;
      uint16_t capacity;
      uint32_t check;     // magic ^ capacity ^ sizeof(Entry): a change of layout invalidates the old content
    };
    Header *header_ = nullptr;
    Entry *entries_ = nullptr;
};
