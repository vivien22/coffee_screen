// BoilerControl.cpp: see BoilerControl.h

#include "BoilerControl.h"

using namespace BoilerModel;

static float limit(float value, float low, float high) {
  return value < low ? low : (value > high ? high : value);
}

template <int N> static void push(float (&queue)[N], float value) {
  for (int i = 0; i + 1 < N; i++) {
    queue[i] = queue[i + 1];
  }
  queue[N - 1] = value;
}

void BoilerControl::advance(float x[4], float duty, float flow) const {
  float next[4];
  for (int i = 0; i < 4; i++) {
    next[i] = A[i][0] * x[0] + A[i][1] * x[1] + A[i][2] * x[2] + A[i][3] * x[3];
  }
  next[0] += ELEMENT_C_PER_W * POWER_W * duty;
  next[1] += BLOCK_C_PER_W * (LOSS_W_PER_C * ROOM_C + unknownW_ + shareW_ * flow - WATER_J_PER_ML_C * flow * (next[1] - INLET_C));
  for (int i = 0; i < 4; i++) {
    x[i] = next[i];
  }
}

// How much water came and how long ago, and who takes the error of the observer
void BoilerControl::followWater(float flowMlPerSec, bool cooldown) {
  if (cooldown) {
    sharing_ = false;
    shareW_ = waterMl_ = 0.0f;
  } else if (flowMlPerSec > FLOWING_ML_PER_S) {
    if (!sharing_ || drySeconds_ >= NEW_WATER_S) {
      shareW_ = waterMl_ = 0.0f;
    }
    sharing_ = true;
    waterMl_ += flowMlPerSec * PERIOD_S;
    drySeconds_ = 0.0f;
  } else if (drySeconds_ < SLOW_FOR_S + NEW_WATER_S) {
    drySeconds_ += PERIOD_S;
  }
}

float BoilerControl::step(float probeC, float flowMlPerSec, float applied, bool heatWater, bool cooldown, bool probeKnown) {
  if (!started_ && !probeKnown) {
    return 0.0f;
  }
  if (!started_) {   // everything at the temperature of the probe, no heat and no water on their way
    started_ = true;
    x_[0] = x_[1] = x_[2] = x_[3] = probeC;
    unknownW_ = flow_ = shareW_ = waterMl_ = drySeconds_ = 0.0f;
    sharing_ = false;
    for (float &duty : duties_) duty = 0.0f;
    for (float &flow : flows_) flow = 0.0f;
  }

  // ----- The observer: the model one step on, then corrected by the probe -----
  flow_ += FLOW_ALPHA * (flowMlPerSec - flow_);
  push(flows_, flow_);
  duties_[HEAT_DELAY_STEPS] = applied;
  followWater(flowMlPerSec, cooldown);
  advance(x_, duties_[0], flows_[0]);
  const float error = probeKnown ? probeC - x_[3] : 0.0f;
  for (int i = 0; i < 4; i++) {
    x_[i] += L[i] * error;
  }
  const bool slow = sharing_ && waterMl_ >= SLOW_FROM_ML && drySeconds_ < SLOW_FOR_S;
  const float learnedW = L[4] * (slow ? SLOW : 1.0f) * error;
  const float arriving = flows_[0];   // the water that reaches the block now
  if (!sharing_ || (arriving <= FLOWING_ML_PER_S && flow_ <= FLOWING_ML_PER_S)) {
    unknownW_ = limit(unknownW_ + learnedW, -DISTURBANCE_MAX_W, DISTURBANCE_MAX_W);
  } else if (arriving > SHARE_LEARN_ML_PER_S) {
    shareW_ = limit(shareW_ + learnedW / (arriving > 1.0f ? arriving : 1.0f), -SHARE_MAX, SHARE_MAX);
  }

  // ----- The power: on the state at the end of the dead time of the heat (the state itself without one) -----
  float x[4] = {x_[0], x_[1], x_[2], x_[3]};
  for (int k = 1; k <= HEAT_DELAY_STEPS; k++) {
    advance(x, duties_[k], flows_[k < WATER_DELAY_STEPS ? k : WATER_DELAY_STEPS]);
  }
  const float holdW = LOSS_W_PER_C * (setpoint_ - ROOM_C) - unknownW_ +
                      (heatWater ? (WATER_J_PER_ML_C * (setpoint_ - INLET_C) - shareW_) * flow_ : 0.0f);
  const float elementC = setpoint_ + (holdW < POWER_W ? holdW : POWER_W) / ELEMENT_TO_BLOCK_W_PER_C;
  const float powerW = holdW + K[0] * (elementC - x[0]) + K[1] * (setpoint_ - x[1]) + K[2] * (setpoint_ - x[2]) + K[3] * (setpoint_ - x[3]);
  if (powerW != powerW) {   // not a number (it never should): no heat, and a fresh start
    restart();
    return 0.0f;
  }
  const float duty = limit(powerW / POWER_W, 0.0f, 1.0f);
  push(duties_, duty);   // the next step puts what was really applied in its place
  return duty;
}
