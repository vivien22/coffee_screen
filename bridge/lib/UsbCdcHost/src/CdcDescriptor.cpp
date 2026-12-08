// CdcDescriptor.cpp: see CdcDescriptor.h

#include "CdcDescriptor.h"

namespace {
constexpr uint8_t TYPE_INTERFACE = 4;
constexpr uint8_t TYPE_ENDPOINT = 5;
constexpr uint8_t CLASS_COMMUNICATION = 0x02;
constexpr uint8_t SUBCLASS_ACM = 0x02;
constexpr uint8_t CLASS_DATA = 0x0A;
constexpr uint8_t TRANSFER_BULK = 0x02;
}

bool findCdcInterface(const uint8_t *descriptor, size_t length, CdcInterface &found) {
  CdcInterface cdc;
  bool control = false;   // the communication interface was seen
  bool inData = false;    // the endpoints that follow belong to the data interface

  size_t at = 0;
  while (at + 2 <= length) {
    const uint8_t size = descriptor[at];
    const uint8_t type = descriptor[at + 1];
    if (size < 2 || at + size > length) {
      return false;
    }
    const uint8_t *d = descriptor + at;

    if (type == TYPE_INTERFACE && size >= 9) {
      inData = false;
      if (d[5] == CLASS_COMMUNICATION && d[6] == SUBCLASS_ACM && !control) {
        control = true;
        cdc.controlInterface = d[2];
      } else if (d[5] == CLASS_DATA && control && d[3] == 0) {
        inData = true;
        cdc.dataInterface = d[2];
      }
    } else if (type == TYPE_ENDPOINT && size >= 7 && inData && (d[3] & 0x03) == TRANSFER_BULK) {
      if (d[2] & 0x80) {
        cdc.endpointIn = d[2];
        cdc.packetSize = (uint16_t)(d[4] | (d[5] << 8));
      } else {
        cdc.endpointOut = d[2];
      }
      if (cdc.endpointIn && cdc.endpointOut && cdc.packetSize) {
        found = cdc;
        return true;
      }
    }
    at += size;
  }
  return false;
}
