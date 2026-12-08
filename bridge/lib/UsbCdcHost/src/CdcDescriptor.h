// What a USB host needs to know about a CDC-ACM serial device, read from its configuration descriptor. Pure C++ (no Arduino, no
// ESP-IDF): tested on the PC by test/test_cdc.cpp.

#pragma once
#include <stddef.h>
#include <stdint.h>

struct CdcInterface {
  uint8_t controlInterface = 0;   // takes the line coding and the control lines
  uint8_t dataInterface = 0;      // the one to claim: it holds the two bulk endpoints
  uint8_t endpointIn = 0;         // address with its direction bit (0x8x)
  uint8_t endpointOut = 0;
  uint16_t packetSize = 0;        // of the IN endpoint
};

// The first CDC-ACM function of the descriptor. False if there is none or if the descriptor is broken.
bool findCdcInterface(const uint8_t *descriptor, size_t length, CdcInterface &found);
