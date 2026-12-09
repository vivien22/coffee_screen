// Host test of CdcDescriptor: ./test/run.sh

#include <stdio.h>
#include <string.h>
#include "../lib/UsbCdcHost/src/CdcDescriptor.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); failures++; } } while (0)

// The shape of a CDC + DFU runtime device such as the Nano R4
static const uint8_t DEVICE[] = {
  9, 2, 84, 0, 3, 1, 0, 0x80, 250,          // configuration
  8, 11, 0, 2, 2, 2, 0, 0,                  // interface association
  9, 4, 0, 0, 1, 2, 2, 0, 0,                // communication interface 0 (ACM)
  5, 0x24, 0, 0x20, 1,                      // class specific
  7, 5, 0x81, 3, 8, 0, 16,                  // interrupt endpoint of the control interface: not wanted
  9, 4, 1, 0, 2, 10, 0, 0, 0,               // data interface 1
  7, 5, 0x02, 2, 64, 0, 0,                  // bulk OUT
  7, 5, 0x82, 2, 64, 0, 0,                  // bulk IN
  9, 4, 2, 0, 0, 0xFE, 1, 1, 0,             // DFU runtime
  9, 0x21, 0x0D, 0xE8, 3, 0, 16, 1, 1,
};

int main() {
  CdcInterface cdc;
  CHECK(findCdcInterface(DEVICE, sizeof(DEVICE), cdc));
  CHECK(cdc.controlInterface == 0);
  CHECK(cdc.dataInterface == 1);
  CHECK(cdc.endpointOut == 0x02);
  CHECK(cdc.endpointIn == 0x82);
  CHECK(cdc.packetSize == 64);

  // Cut before the second bulk endpoint, empty, or with a zero length: refused, and no endless loop
  CHECK(!findCdcInterface(DEVICE, 50, cdc));
  CHECK(!findCdcInterface(DEVICE, 0, cdc));
  uint8_t broken[sizeof(DEVICE)];
  memcpy(broken, DEVICE, sizeof(DEVICE));
  broken[9] = 0;
  CHECK(!findCdcInterface(broken, sizeof(broken), cdc));

  printf(failures ? "CDC descriptor: %d FAILURE(S)\n" : "CDC descriptor: all tests passed\n", failures);
  return failures ? 1 : 0;
}
