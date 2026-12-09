#include "EventLog.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const uint32_t MAGIC = 0xE7E17106;

bool EventLog::begin(void *storage, size_t bytes) {
  header_ = nullptr;
  entries_ = nullptr;
  if (storage == nullptr || bytes < sizeof(Header) + 2 * sizeof(Entry) || ((uintptr_t)storage & 3) != 0) {
    return false;
  }
  Header *header = static_cast<Header *>(storage);
  const size_t capacity = (bytes - sizeof(Header)) / sizeof(Entry);
  const uint16_t cap = capacity > 65535 ? 65535 : (uint16_t)capacity;
  const bool valid = header->magic == MAGIC && header->capacity == cap && header->check == (MAGIC ^ cap ^ (uint32_t)sizeof(Entry)) &&
                     header->boot != 0 && header->boot != 65535;
  if (!valid) {
    memset(storage, 0, bytes);
    header->magic = MAGIC;
    header->capacity = cap;
    header->check = MAGIC ^ cap ^ (uint32_t)sizeof(Entry);
    header->boot = 0;
    header->total = 0;
  }
  header->boot++;
  header_ = header;
  entries_ = reinterpret_cast<Entry *>(header + 1);
  return valid;
}

void EventLog::add(uint32_t ms, const char *text) {
  if (header_ == nullptr) {
    return;
  }
  Entry &entry = entries_[header_->total % header_->capacity];
  entry.ms = ms;
  entry.boot = header_->boot;
  size_t i = 0;
  for (; text[i] != '\0' && i < TEXT_SIZE - 1; i++) {
    const char c = text[i];
    entry.text[i] = (c < ' ' || c == 127) ? ' ' : c;
  }
  entry.text[i] = '\0';
  header_->total++;
}

void EventLog::addf(uint32_t ms, const char *format, ...) {
  char text[TEXT_SIZE + 24];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  add(ms, text);
}

size_t EventLog::size() const {
  if (header_ == nullptr) {
    return 0;
  }
  return header_->total < header_->capacity ? header_->total : header_->capacity;
}

uint32_t EventLog::total() const {
  return header_ == nullptr ? 0 : header_->total;
}

uint16_t EventLog::boot() const {
  return header_ == nullptr ? 0 : header_->boot;
}

bool EventLog::get(size_t index, Entry &out) const {
  if (index >= size()) {
    return false;
  }
  const uint32_t first = header_->total - (uint32_t)size();
  out = entries_[(first + index) % header_->capacity];
  out.text[TEXT_SIZE - 1] = '\0';   // random memory after a crash: never an unended string
  return true;
}
