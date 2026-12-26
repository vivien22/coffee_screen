#include <cstring>
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include <cstdio>
#include "TestSupport.h"
#include "MenuSettings.h"
int main(){
  FlowSensor f; CupCounter c(f); ExtractionController e(PIN_PUMP_RELAY, PIN_VALVE_RELAY, f, c); e.begin(); f.begin(); t=0;
  e.start(0, menu(10, 3)); ExtractionState last=(ExtractionState)99;
  for(t=0;t<60000;t+=10){
    f.update(); e.update(t,36);   // a pass of the machine: the flow sensor first (MachineControl::updatePressure())
    if(e.state()!=last || t%2000==0){ printf("t=%5lu st=%d pump=%d valve=%d cup=%3d ml dur=%ds in=%.1f net=%.1f\n",t,e.state(),pins[PIN_PUMP_RELAY],pins[PIN_VALVE_RELAY],e.volumeMl(),e.durationSeconds(),f.getVolumeIn(),f.getNetVolume()); last=e.state(); }
    if(e.state()==EXTRACTION_FINISHED) break;
  }
  CHECK(e.state()==EXTRACTION_FINISHED && e.volumeMl()>=34 && e.volumeMl()<=36 && e.durationSeconds()>=26 && e.durationSeconds()<=28 && pins[PIN_PUMP_RELAY]==0 && pins[PIN_VALVE_RELAY]==0);
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0;
}
