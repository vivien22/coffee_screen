// test_flow_in_correction: the water of the In sensor from its pulses (src/hw/drivers/FlowInCorrection.h), against the points weighed on
// the machine on 2026-12-22 and 2026-12-30 (the flow read with FLOW_K_FACTOR_IN, the flow weighed by the scale, the pressure).
#include <math.h>
#include "TestSupport.h"
#include "src/common/config/Config.h"
#include "src/hw/drivers/FlowInCorrection.h"

struct Point { float read, weighed, bar; };

// What the correction gives for a flow read during 25 s, one update of the sensor at a time (the pulses are whole: the rest is carried)
static float corrected(float read, float bar) {
  float water = 0.0f, carried = 0.0f;
  FlowInGap gap;
  const int updates = 25000 / FLOW_UPDATE_MS;
  for (int i = 0; i < updates; i++) {
    carried += read * FLOW_K_FACTOR_IN * FLOW_UPDATE_MS / 1000.0f;
    const uint16_t pulses = (uint16_t)carried;
    carried -= pulses;
    water += flowInCorrectedMl(pulses, FLOW_UPDATE_MS, bar) + gap.ml(pulses);
    gap.counted(pulses, FLOW_UPDATE_MS);
  }
  return water / 25.0f;
}

int main() {
  // ---- the points weighed with the valve closed (the pressure of each) and open (no pressure): the worst is the pair at 70 %, which
  //      did not agree with itself
  const Point closed[] = {{2.16f, 2.32f, 11.4f}, {2.07f, 2.23f, 10.9f}, {1.90f, 2.07f, 9.9f}, {1.69f, 1.86f, 8.6f}, {1.41f, 1.58f, 6.9f},
                          {1.20f, 1.38f, 5.5f}, {1.00f, 1.20f, 4.4f}, {0.81f, 1.01f, 3.4f}, {0.63f, 0.84f, 2.5f}};
  const Point open[] = {{1.17f, 1.33f, 0.0f}, {1.30f, 1.48f, 0.0f}, {1.61f, 1.70f, 0.0f}, {1.60f, 1.70f, 0.0f}, {1.83f, 1.90f, 0.0f},
                        {1.89f, 1.96f, 0.0f}, {2.10f, 2.15f, 0.0f}, {2.88f, 2.82f, 0.0f}, {3.52f, 3.46f, 0.0f}, {4.61f, 4.54f, 0.0f},
                        {4.67f, 4.45f, 0.0f}, {5.28f, 5.05f, 0.0f}};
  float worstClosed = 0.0f, worstOpen = 0.0f, worstBefore = 0.0f;
  for (const Point &p : closed) {
    worstClosed = fmaxf(worstClosed, fabsf(corrected(p.read, p.bar) - p.weighed));
    worstBefore = fmaxf(worstBefore, fabsf(p.read - p.weighed));
  }
  for (const Point &p : open) worstOpen = fmaxf(worstOpen, fabsf(corrected(p.read, p.bar) - p.weighed));
  printf("In corrected against the scale: worst %.3f ml/s valve closed (%.3f before), %.3f valve open\n", worstClosed, worstBefore, worstOpen);
  CHECK(worstClosed < 0.04f && worstBefore > 0.2f);
  CHECK(worstOpen < 0.11f);

  // ---- no pulse is no water, whatever the pressure and the time; the line is not applied to nothing
  CHECK(flowInCorrectedMl(0, FLOW_UPDATE_MS, 0.0f) == 0.0f && flowInCorrectedMl(0, 60000, 11.0f) == 0.0f);
  CHECK(flowInCorrectedMl(5, 0, 9.0f) == 0.0f);

  // ---- the pressure: nothing up to FLOW_IN_PRESSURE_FROM_BAR (and for a pressure that is not known: 0), more water above
  const float none = flowInCorrectedMl(6, FLOW_UPDATE_MS, 0.0f);
  CHECK(flowInCorrectedMl(6, FLOW_UPDATE_MS, FLOW_IN_PRESSURE_FROM_BAR) == none && flowInCorrectedMl(6, FLOW_UPDATE_MS, -0.2f) == none);
  CHECK(fabsf(flowInCorrectedMl(6, FLOW_UPDATE_MS, 10.0f) - none - FLOW_IN_PRESSURE_ML_S_PER_BAR * 5.0f * FLOW_UPDATE_MS / 1000.0f) < 1e-6f);

  // ---- a flow too small for a pulse in every update, valve closed on 2026-12-30: the updates without a pulse get the offset too. The flow
  //      read is worked out from the volume the machine gave then (4.30, 6.16 and 12.65 ml in 25 s, before FlowInGap)
  const Point slow[] = {{0.102f, 0.42f, 4.1f}, {0.146f, 0.44f, 4.7f}, {0.288f, 0.55f, 6.4f}};
  for (const Point &p : slow) {
    printf("In at %.2f ml/s read: %.2f, weighed %.2f\n", p.read, corrected(p.read, p.bar), p.weighed);
    CHECK(fabsf(corrected(p.read, p.bar) - p.weighed) < 0.08f);
  }
  // ---- a pulse now and then is not a flow: nothing is added after more than FLOW_IN_GAP_MAX_MS, nor to the first pulse
  CHECK(corrected(0.04f, 0.0f) < 0.08f);
  {
    FlowInGap gap;
    CHECK(gap.ml(3) == 0.0f);
    gap.counted(0, FLOW_UPDATE_MS);
    CHECK(gap.ml(3) == 0.0f);
    gap.counted(3, FLOW_UPDATE_MS);
    CHECK(gap.ml(3) == 0.0f);
    gap.counted(0, FLOW_IN_GAP_MAX_MS);
    CHECK(gap.ml(0) == 0.0f && fabsf(gap.ml(1) - FLOW_IN_OFFSET_ML_S * FLOW_IN_GAP_MAX_MS / 1000.0f) < 1e-6f);
    gap.counted(0, 1);
    CHECK(gap.ml(1) == 0.0f);
    gap.counted(0, 0xFFFFFFFFUL);   // a very long count does not bring it back
    CHECK(gap.ml(1) == 0.0f);
    gap.counted(1, FLOW_UPDATE_MS);
    gap.counted(0, 0xFFFFFFFFUL);
    CHECK(gap.ml(1) == 0.0f);
    gap.counted(1, FLOW_UPDATE_MS);
    gap.reset();
    CHECK(gap.ml(1) == 0.0f);
  }
  // ---- and it never goes backwards: more pulses in the same time, more water
  for (uint16_t pulses = 1; pulses < 40; pulses++) CHECK(flowInCorrectedMl(pulses + 1, FLOW_UPDATE_MS, 6.0f) > flowInCorrectedMl(pulses, FLOW_UPDATE_MS, 6.0f));

  if (fails == 0) {
    printf("test_flow_in_correction: ALL OK\n");
  }
  return fails;
}
