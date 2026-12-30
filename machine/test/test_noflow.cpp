// No-flow safety: the pump runs but the water does not enter the boiler
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include <cstdio>
#include "TestSupport.h"
#include "MenuSettings.h"
#define PUMP pins[4]
#define VALVE pins[16]
int main(){
  // ---- RUNNING, empty tank: no water at all, paused after NO_FLOW_TIMEOUT_MS (the pump off, the valve as it was, the phase kept)
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=250;t<NO_FLOW_TIMEOUT_MS;t+=250) e.update(t,40);
    CHECK(e.state()==EXTRACTION_RUNNING && PUMP==1);
    t=NO_FLOW_TIMEOUT_MS; e.update(t,40);
    CHECK(e.state()==EXTRACTION_RUNNING && e.paused() && e.hasNoWaterError() && e.isActive() && PUMP==0 && VALVE==1);
    CHECK(e.endReason()==END_NONE);
    // a long pause: nothing happens, not even the maximum duration
    const uint16_t d=e.durationSeconds();
    for(;t<NO_FLOW_TIMEOUT_MS+(DURATION_MAX+30)*1000UL;t+=250) e.update(t,40);
    CHECK(e.paused() && PUMP==0 && VALVE==1 && e.durationSeconds()==d && e.state()==EXTRACTION_RUNNING);
    // nothing else starts meanwhile
    e.startFlush(t,5); e.start(t, menu(0, 0)); CHECK(e.paused() && PUMP==0);
    // it goes on where it stopped: the pump again, the safety watches again (no water: paused again after NO_FLOW_TIMEOUT_MS)
    CHECK(e.resume(t)>=(DURATION_MAX+30)*1000UL && !e.paused() && !e.hasNoWaterError() && PUMP==1 && VALVE==1);
    CHECK(e.resume(t)==0);
    const uint32_t r=t;
    for(t+=250;t<r+NO_FLOW_TIMEOUT_MS;t+=250){ f.in+=1.0f; e.update(t,40); }
    CHECK(e.state()==EXTRACTION_RUNNING && !e.paused() && e.durationSeconds()>=d+4 && e.durationSeconds()<=d+5);
    for(;t<r+60000 && e.isActive();t+=250){ f.in+=1.0f; e.update(t,40); }   // 4 ml/s: the target ends it
    CHECK(e.state()==EXTRACTION_FINISHED && e.endReason()==END_TARGET && PUMP==0);
    CHECK(e.degraded() && !e.calibratable());   // a pause: no CAL, no correction by the weight
    e.start(t, menu(0, 0)); CHECK(!e.degraded()); e.stop(EXTRACTION_FINISHED); }
  // ---- stopped during the pause (the start button after a resume, or stop()): the pause is not in the duration
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=250;t<=NO_FLOW_TIMEOUT_MS;t+=250) e.update(t,40);
    CHECK(e.paused());
    t+=60000; e.stop(EXTRACTION_FINISHED); CHECK(!e.paused() && !e.isActive() && PUMP==0 && VALVE==0 && e.durationSeconds()<=6); }
  // ---- MANUAL: no water stops it (error), nothing can start until clearError()
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.startManual(0, makeManualProfile());
    for(t=250;t<=NO_FLOW_TIMEOUT_MS;t+=250) e.update(t,40);
    CHECK(e.state()==EXTRACTION_ERROR_NO_WATER && e.hasNoWaterError() && !e.paused() && !e.isActive() && PUMP==0 && VALVE==0);
    e.start(t, menu(0, 0)); CHECK(e.state()==EXTRACTION_ERROR_NO_WATER && PUMP==0);
    e.clearError(); CHECK(e.state()==EXTRACTION_IDLE && !e.hasNoWaterError());
    e.start(t, menu(0, 0)); CHECK(e.state()==EXTRACTION_RUNNING && PUMP==1); }
  // ---- normal flow (3 ml/s): never an error
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=250;t<12000;t+=250){ f.in=t*0.003f; e.update(t,200); }
    CHECK(e.state()==EXTRACTION_RUNNING); }
  // ---- the flow stops during the extraction (tank emptied)
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=250;t<4000;t+=250){ f.in=t*0.003f; e.update(t,200); }
    float stuck=f.in; for(;t<4000+NO_FLOW_TIMEOUT_MS-250;t+=250){ f.in=stuck; e.update(t,200); }
    CHECK(e.state()==EXTRACTION_RUNNING);
    t+=250; e.update(t,200); CHECK(e.state()==EXTRACTION_RUNNING && e.paused() && PUMP==0 && VALVE==1); }
  // ---- choked puck: the water comes back through the OPV (In - Out stops) but In still counts: no error
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=250;t<=3*NO_FLOW_TIMEOUT_MS;t+=250){ f.in=t*0.003f; f.out=f.in; e.update(t,40); }
    CHECK(e.state()==EXTRACTION_RUNNING && PUMP==1); }
  // ---- In sensor disconnected: Out alone does not hide the error
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=250;t<=NO_FLOW_TIMEOUT_MS;t+=250){ f.out=t*0.003f; e.update(t,40); }
    CHECK(e.paused()); }
  // ---- a few pulses now and then (a pump that draws air): what the correction of In adds between them does not hide the error
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=250;t<=NO_FLOW_TIMEOUT_MS;t+=250){ f.in=t*0.0006f; f.credited=t*0.0003f; e.update(t,40); }
    CHECK(f.in>NO_FLOW_MIN_ML && e.paused()); }
  // ---- PREINFUSION without flow too (before the 30 s timeout): paused in the pre-infusion, its timeout does not run
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(10, 3));
    for(t=250;t<=NO_FLOW_TIMEOUT_MS;t+=250) e.update(t,40);
    CHECK(e.state()==EXTRACTION_PREINFUSION && e.paused() && PUMP==0 && VALVE==1);
    for(;t<=60000;t+=250) e.update(t,40);
    CHECK(e.state()==EXTRACTION_PREINFUSION && e.paused());
    e.resume(t); CHECK(e.state()==EXTRACTION_PREINFUSION && PUMP==1 && VALVE==1);
    for(t+=250;e.state()==EXTRACTION_PREINFUSION && t<120000;t+=250){ f.in+=1.0f; e.update(t,40); }   // its 10 ml, then the wait
    CHECK(e.state()==EXTRACTION_PREINFUSION_WAIT); }
  // ---- the pause of PREINFUSION_WAIT (pump off) is not a no-flow: the reference restarts with RUNNING
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(10, 8));
    for(t=250;t<4000;t+=250){ f.in=t*0.003f*2; e.update(t,200); if(e.state()!=EXTRACTION_PREINFUSION) break; }
    CHECK(e.state()==EXTRACTION_PREINFUSION_WAIT);
    for(;t<4000+8000+500;t+=250) e.update(t,200);
    CHECK(e.state()==EXTRACTION_RUNNING && PUMP==1);
    t+=250; f.in+=1; e.update(t,200); CHECK(e.state()==EXTRACTION_RUNNING); }
  // ---- the flush is not watched
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.startFlush(t,10);
    for(t=250;t<9000;t+=250) e.update(t,500); CHECK(e.state()==EXTRACTION_FLUSHING); }
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0;
}
