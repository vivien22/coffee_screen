// The two flow sensors as the firmware counts them (drivers/FlowSensor.cpp, over platform/PinInterrupts.cpp): the pulses raised on the pins
// become volumes and rates, none lost and none counted twice. The other tests replace this driver by a mock; its own sources are included
// here, from the folder that keeps them as they are.
#include <cmath>
#include <cstdio>
#include "../src/hw/drivers/FlowSensor.cpp"
#include "TestSupport.h"

static void pulses(uint8_t pin, int count) { for (int i = 0; i < count; i++) stubInterrupt(pin); }
static bool near(float a, float b) { return std::fabs(a - b) < 0.001f * (1.0f + std::fabs(b)); }
static float outMl(long count) { return count / FLOW_K_FACTOR_OUT; }

// Pulses that come while the interrupts are masked, raised as soon as they are not
static long raisedIn = 0, raisedOut = 0;
static void pulseAtUnmask() {
  stubInterrupt(PIN_FLOW_OUT); raisedOut++;
  if (raisedOut % 3 == 0) { stubInterrupt(PIN_FLOW_IN); raisedIn++; }
}

int main() {
  t = 1000;
  FlowSensor flow;
  pulses(PIN_FLOW_IN, 5);   // before begin(): nothing counts them
  flow.begin();
  CHECK(flow.getVolumeIn() == 0 && flow.getVolumeOut() == 0 && flow.getNetVolumeLive() == 0);

  // the pulses wait for FLOW_UPDATE_MS; the live volume has them at once, and does not take them
  pulses(PIN_FLOW_IN, 30); pulses(PIN_FLOW_OUT, 74);
  t += FLOW_UPDATE_MS - 1; flow.update();
  CHECK(flow.getVolumeOut() == 0 && flow.volumeAgeMs() == FLOW_UPDATE_MS - 1);
  const float live = flowInCorrectedMl(30, FLOW_UPDATE_MS - 1, 0.0f) - outMl(74);
  CHECK(near(flow.getNetVolumeLive(), live) && near(flow.getNetVolumeLive(), live));
  t += 1; flow.update();
  const float in = flowInCorrectedMl(30, FLOW_UPDATE_MS, 0.0f);
  CHECK(near(flow.getVolumeIn(), in) && near(flow.getVolumeOut(), outMl(74)) && flow.volumeAgeMs() == 0);
  CHECK(near(flow.getOutflowRate(), outMl(74) * 60000.0f / FLOW_UPDATE_MS) && near(flow.getInflowRate(), in * 60000.0f / FLOW_UPDATE_MS));
  CHECK(near(flow.getNetVolumeLive(), flow.getNetVolume()));
  t += FLOW_UPDATE_MS; flow.update();
  CHECK(near(flow.getVolumeOut(), outMl(74)) && flow.getOutflowRate() == 0);   // given once

  // a pass far too long: the pulses are all there, over the time that really passed
  pulses(PIN_FLOW_OUT, 1000); t += 900; flow.update();
  CHECK(near(flow.getVolumeOut(), outMl(1074)) && near(flow.getOutflowRate(), outMl(1000) * 60000.0f / 900));

  // a new extraction: the pulses that wait do not count in it
  pulses(PIN_FLOW_IN, 40); pulses(PIN_FLOW_OUT, 40);
  flow.startExtraction();
  CHECK(flow.getVolumeIn() == 0 && flow.getVolumeOut() == 0 && flow.getNetVolumeLive() == 0);
  t += FLOW_UPDATE_MS; flow.update();
  CHECK(flow.getVolumeIn() == 0 && flow.getVolumeOut() == 0);

  // a pulse at each moment the loop unmasks the interrupts, for 2000 passes that read the live volume too
  stubUnmaskedHook = pulseAtUnmask;
  for (int i = 0; i < 2000; i++) { t += 7; flow.update(); flow.getNetVolumeLive(); }
  stubUnmaskedHook = nullptr;
  t += FLOW_UPDATE_MS; flow.update();
  CHECK(raisedOut > 2000 && near(flow.getVolumeOut(), outMl(raisedOut)));
  const float all = flow.getVolumeIn();
  CHECK(all > 0 && raisedIn == raisedOut / 3);

  flow.stopExtraction();
  CHECK(flow.getInflowRate() == 0 && flow.getOutflowRate() == 0 && flow.getVolumeIn() == all);   // the volumes stay

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
