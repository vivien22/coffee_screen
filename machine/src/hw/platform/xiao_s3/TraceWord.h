/*
  TraceWord: the trace of the loop (Platform.h, "Trace for a restart by the watchdog") as it is kept in the RTC memory: one 32-bit word that a
  reset leaves alone and that nothing clears at a power-on. After a power cut that memory holds anything: the word carries a mark and the
  complement of its byte, so that garbage is not taken for a trace (one chance in 16 million). One word is one write: a reset cannot leave half of it.

  No Arduino call here: tested on the PC (test/test_xiao_platform.cpp).
*/

#pragma once
#include <stdint.h>

static const uint32_t TRACE_MARK = 0xC0FE0000UL;

inline uint32_t traceWord(uint8_t trace) {
  return TRACE_MARK | ((uint32_t)(uint8_t)~trace << 8) | trace;
}

// 0 (nowhere, no command) if the word is not one that traceWord() made
inline uint8_t traceOf(uint32_t word) {
  const uint8_t trace = (uint8_t)word;
  return word == traceWord(trace) ? trace : 0;
}
