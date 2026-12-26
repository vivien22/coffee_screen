// Random runs of ExtractionController through its public interface: one line per seed, a hash of everything it shows on every pass
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "TestSupport.h"
#if __has_include("src/common/model/MenuValues.h")
#include "src/common/model/MenuValues.h"
#define MENU_VALUES   // a commit before it (2026-12-26) takes the settings of the menu by setters
#endif

static uint64_t hashValue;
static void mix(const void *p, size_t n) { const unsigned char *b = (const unsigned char *)p; for (size_t i = 0; i < n; i++) { hashValue ^= b[i]; hashValue *= 1099511628211ULL; } }
template <class T> static void put(T v) { mix(&v, sizeof v); }
static uint32_t seedState;
static uint32_t rnd() { seedState = seedState * 1664525UL + 1013904223UL; return seedState >> 8; }
static float frand(float a, float b) { return a + (b - a) * (rnd() % 10001) / 10000.0f; }

static long counts[16];
int main(int argc, char **argv) {
  const int first = atoi(argv[1]), last = atoi(argv[2]);
  for (int seed = first; seed <= last; seed++) {
    seedState = (uint32_t)seed * 2654435761UL; hashValue = 1469598103934665603ULL;
    FlowSensor f; CupCounter c(f); ExtractionController e(PIN_PUMP_RELAY, PIN_VALVE_RELAY, f, c); e.begin();
    t = 1000 + rnd() % 5000;
    const int runs = 1 + rnd() % 4;
    for (int run = 0; run < runs; run++) {
      const float rate = frand(0.3f, 6.0f), outPart = (rnd() % 3 == 0) ? frand(0.0f, 0.4f) : 0.0f;
      const bool pressureValid = rnd() % 10 != 0;
      const uint16_t target = 15 + rnd() % 50;
      uint32_t dryFrom = (rnd() % 3 == 0) ? rnd() % 30000 : 0xFFFFFFFFUL, dryFor = 2000 + rnd() % 12000;
      float bar = 0, tail = 0;
      const float limit = rnd() % 3 == 0 ? frand(1.0f, 4.0f) : 0.0f;
      const uint8_t pump = rnd() % 3 == 0 ? 30 + rnd() % 70 : 0;
      const uint16_t timeout = rnd() % 3 == 0 ? 5 + rnd() % 30 : 0;
      const float hold = rnd() % 3 == 0 ? 2.0f + rnd() % 8 : 0.0f;
      const uint16_t pre = rnd() % 4 == 0 ? 0 : (rnd() % 4 == 0 ? PREINFUSION_AUTO : 1 + rnd() % 15);
      const uint16_t wait = rnd() % 3 == 0 ? 0 : rnd() % 10;
      const ShotProfile &any = profileAt(rnd() % profileCount());
      const int kind = rnd() % 8;
      const uint32_t press = t - rnd() % 300;
#ifdef MENU_VALUES
      const MenuValues menu(pre, wait, limit, pump, timeout, hold);
      if (kind <= 1) e.start(press, menu);
      else if (kind == 2) e.start(press, menu, &any);
#else
      e.setFlowLimit(limit); e.setPreinfusionPump(pump); e.setPreinfusionTimeout(timeout); e.setPressureTarget(hold);
      if (kind <= 1) e.start(press, pre, wait);
      else if (kind == 2) e.start(press, pre, wait, &any);
#endif
      else if (kind == 3 || kind == 4) e.startProfile(press, any);
      else if (kind == 5) e.startManual(press, any);
      else if (kind == 6) e.startFlush(t, 1 + rnd() % 8);
      else e.startWarm(press, 10 + rnd() % 50);
      const uint32_t t0 = t; uint32_t idleSince = 0;
      for (int pass = 0; pass < 20000; pass++) {
        const uint32_t dt = 5 + rnd() % 55; t += dt;
        const uint8_t level = e.pumpLevel();
        const bool dry = (uint32_t)(t - t0) >= dryFrom && (uint32_t)(t - t0) < dryFrom + dryFor;
        if (level > 0 && !dry) {
          const float ml = rate * dt / 1000.0f * level / 100.0f;
          f.in += ml; f.out += ml * outPart; f.rate = rate * 60.0f * level / 100.0f; f.outRate = f.rate * outPart; tail = frand(0.0f, 3.0f);
        } else {
          const float ml = tail < 0.05f ? tail : 0.05f; f.in += ml; tail -= ml; f.rate = 0; f.outRate = 0;
        }
        bar += ((level > 0 && !dry ? 0.11f * level : 0.0f) - bar) * dt / 1500.0f + frand(-0.05f, 0.05f);
        e.setPressure(bar < 0 ? 0 : bar, frand(-1.0f, 3.0f), pressureValid);

        const uint32_t event = rnd() % 4000;
        if (event < 6) { e.endedBy(END_USER); if (rnd() % 2) e.finish(t); else e.stop(EXTRACTION_FINISHED); counts[0]++; }
        else if (event < 9) { e.startFlush(t, 1 + rnd() % 8); counts[1]++; }
        else if (event < 12) { e.startWarm(t - rnd() % 200, 10 + rnd() % 50); counts[2]++; }
        else if (event < 30 && e.paused()) { put(e.resume(t)); counts[3]++; }
        else if (event < 34) { e.clearError(); }
        else if (event < 36) { e.pumpFault(); counts[4]++; }
        else if (event < 37 && run == runs - 1) { e.pressureFault(); counts[5]++; }
        else if (event < 39) { e.setCooldownPump(rnd() % 2, rnd() % 2); }
        else if (event < 40) { e.setNoWaterError(); }
        else if (event < 42) { e.setValveByHand(rnd() % 2); }
        else if (event < 44) { e.setCalibrationPump(rnd() % 2, rnd() % 100); }

        e.update(t, target);

        put((uint8_t)e.state()); put(e.pumpLevel()); put(pins[PIN_PUMP_RELAY]); put(pins[PIN_VALVE_RELAY]);
        put(e.volumeMl()); put(e.durationSeconds()); put(e.phaseSecondsLeft()); put(e.preinfusionTenths()); put(e.phaseIndex());
        put((uint8_t)e.endReason()); put(e.endPhase()); put(e.isManual()); put(e.paused()); put(e.hasNoWaterError());
        put(e.calibratable()); put(e.degraded()); put(e.weighed()); put(e.settlePending()); put(e.pressureLocked());
        put(e.netVolumeMl()); put(e.volumeInMl()); put(e.volumeOutMl()); put(e.liveInMl()); put(e.liveOutMl()); put(e.loss());
        put(e.pumpSetpoint(t)); put(e.pressureSetpoint(t)); put(e.timedProgress(t)); put(e.waitElapsedSeconds(t)); put(e.waitTotalSeconds());
        put(e.onDemandProgress(t)); put(e.preinfusionProgress(t)); put(e.inflowMlPerSec()); put(e.netFlowMlPerSec()); put(e.waterEnding());
        put(e.isActive()); put(e.isFlush()); put(e.isWarming());

        if (e.paused()) counts[6]++;
        if (e.state() == EXTRACTION_PREINFUSION_WAIT) counts[7]++;
        if (e.isWarming()) counts[8]++;
        if (e.pumpSetpoint(t) > 0) counts[9]++;
        if (e.endReason() == END_TARGET) counts[10]++;
        if (e.calibratable()) counts[11]++;
        if (e.waterEnding()) counts[12]++;
        if (e.state() == EXTRACTION_ERROR_NO_WATER) counts[13]++;
        if (!e.isActive()) { if (idleSince == 0) idleSince = t; if ((uint32_t)(t - idleSince) > 5000 + rnd() % 3000) break; } else idleSince = 0;
      }
    }
    printf("%d %016llx\n", seed, (unsigned long long)hashValue);
  }
  fprintf(stderr, "stops %ld flushes %ld warms %ld resumes %ld dimmer %ld overpressure %ld | passes: paused %ld wait %ld warming %ld regulated %ld target %ld calibratable %ld ending %ld nowater %ld\n",
          counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], counts[6], counts[7], counts[8], counts[9], counts[10], counts[11], counts[12], counts[13]);
  return 0;
}
