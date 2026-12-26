#include "MachineRig.h"
static void scenario(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  CoffeeMachine m; t=1000; m.begin(); calls.clear();
  pressStart(m);                          // start the extraction (volume selected)
  CHECK(extractionOf(m).state()==EXTRACTION_RUNNING);
  { ActiveParameter p=activeParameter(m); nextParam(m);   // ignored during the extraction
    CHECK(extractionOf(m).state()==EXTRACTION_RUNNING && activeParameter(m)==p && PUMPON); }
  for(int i=0;i<200;i++){ t+=100; flowOf(m).vol=(t-1000)/1000.0f*10; m.update(); if(m.snapshot().state!=EXTRACTION_RUNNING) break; }
  unsigned long tEnd=t; (void)tEnd;
  {
    CHECK(m.snapshot().state==EXTRACTION_FINISHED);
    // final values shown, held EXTRACTION_RESULT_DISPLAY_MS
    bool final=false; for(auto&c:calls) if(c.rfind("dur(",0)==0 && c!="dur(0,0,0,1)") final=true; CHECK(final);
    calls.clear(); unsigned long t0=t;
    while(t<t0+RESULT_MS-1700){ t+=100; m.update(); }
    while(t<t0+RESULT_MS-100){ t+=100; m.update(); }
    CHECK(!has("dur(0,0,0,1)"));     // still holding 0.1 s before the end
    while(t<t0+RESULT_MS+200){ t+=100; m.update(); }
    CHECK(has("dur(0,0,0,1)")); CHECK(has("vol(40,1,0,1)"));       // reset
    calls.clear(); { unsigned long t1=t; while(t<t1+3000){ t+=100; m.update(); } }
    // a new extraction during the hold cancels the reset
    pressStart(m); t+=100; m.update(); calls.clear();
    for(int i=0;i<30;i++){ t+=100; flowOf(m).vol=1; m.update(); }
    CHECK(m.snapshot().state==EXTRACTION_RUNNING);
    pressStart(m);   // stop it
    t0=t; calls.clear(); while(t<t0+4000){ t+=100; m.update(); }
    CHECK(!has("dur(0,0,0,1)"));
    pressStart(m); t+=100; m.update();     // start again: cancels the pending hold
    printf("result hold: ok\n");
  }
}
// No-water error: the drop blinks every DROP_BLINK_MS until a long push; short / double pushes do nothing
static void noWater(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  CoffeeMachine m; t=1000; m.begin(); calls.clear();
  pressStart(m); CHECK(extractionOf(m).state()==EXTRACTION_RUNNING);
  calls.clear();
  unsigned long tError=0, tHide=0, tShow=0, tHide2=0;
  for(int i=0;i<(int)(NO_FLOW_TIMEOUT_MS/100)+40;i++){                              // no water at all
    t+=100; calls.clear(); m.update();
    if(!tError && m.snapshot().noWaterError) tError=t;
    if(tError && !tHide && has("drop(0,0,0,0)")) tHide=t;                           // hidden at once
    else if(tHide && !tShow && has("drop(0,1,0,0)")) tShow=t;
    else if(tShow && !tHide2 && has("drop(0,0,0,0)")) tHide2=t;
  }
  // AUTO: paused, not stopped (asked by the user 2026-12-06): the phase is kept, the pump is off, the valve stays open
  CHECK(tError>0 && !PUMPON && extractionOf(m).paused() && extractionOf(m).isActive() && extractionOf(m).state()==EXTRACTION_RUNNING);
  CHECK(pins[PIN_VALVE_RELAY]==1 && extractionOf(m).endReason()==END_NONE);
  CHECK(tHide==tError);                                                              // hidden when the error is detected
  CHECK(tShow-tHide==DROP_BLINK_MS && tHide2-tShow==DROP_BLINK_MS);                  // toggled every 600 ms
  // the double push and a push of the select button are ignored; the time does not run during the pause
  const uint16_t pausedDuration=extractionOf(m).durationSeconds();
  nextParam(m); pushSelect(m,PUSH_SHORT); for(int i=0;i<300;i++){ t+=100; m.update(); }   // 30 s to fill the tank
  CHECK(extractionOf(m).paused() && !PUMPON && pins[PIN_VALVE_RELAY]==1 && extractionOf(m).durationSeconds()==pausedDuration);
  // the start button: it goes on where it stopped (same phase, the pump again), the drop stops blinking
  pressStart(m); calls.clear(); t+=100; flowOf(m).in+=0.3f; m.update();
  CHECK(m.snapshot().state==EXTRACTION_RUNNING && !extractionOf(m).paused() && !extractionOf(m).hasNoWaterError() && PUMPON);
  calls.clear(); for(int i=0;i<30;i++){ t+=100; flowOf(m).in+=0.3f; m.update(); } CHECK(!has("drop(0,0,0,0)"));
  CHECK(m.snapshot().durationSeconds>=pausedDuration+2 && m.snapshot().durationSeconds<=pausedDuration+4);   // the pause is not counted
  // the water comes: up to the target volume, as usual
  for(int i=0;i<600 && m.snapshot().active;i++){ t+=100; flowOf(m).in+=0.3f; m.update(); }
  CHECK(!m.snapshot().active && extractionOf(m).endReason()==END_TARGET);
  for(int i=0;i<40;i++){ t+=100; m.update(); }   // settled: a normal one would offer CAL now
  CHECK(extractionOf(m).degraded() && !editor(m).calibrationAvailable());
  // no water again, then the start button pushed twice: the second push ends it, as during any extraction
  for(int i=0;i<40;i++){ t+=100; m.update(); }
  pressStart(m); for(int i=0;i<(int)(NO_FLOW_TIMEOUT_MS/100)+5;i++){ t+=100; m.update(); }
  CHECK(extractionOf(m).paused());
  pressStart(m); CHECK(PUMPON && !extractionOf(m).paused());
  pressStart(m); CHECK(!extractionOf(m).isActive() && !PUMPON && extractionOf(m).endReason()==END_USER);
  // a pause nobody ends: after NO_WATER_PAUSE_MAX_MS the extraction ends in the no-water error (the valve closes), and the standby can
  // come again (a paused extraction counts as activity: the boiler would stay hot)
  for(int i=0;i<(int)(STOP_SETTLE_MS/100)+5;i++){ t+=100; m.update(); }
  pressStart(m); for(int i=0;i<(int)(NO_FLOW_TIMEOUT_MS/100)+5;i++){ t+=100; m.update(); }
  CHECK(extractionOf(m).paused() && pins[PIN_VALVE_RELAY]==1);
  for(unsigned long ms=0;ms<NO_WATER_PAUSE_MAX_MS-2000;ms+=1000){ t+=1000; m.update(); }
  CHECK(extractionOf(m).paused() && extractionOf(m).isActive());
  for(int i=0;i<4;i++){ t+=1000; m.update(); }
  CHECK(!m.snapshot().active && !extractionOf(m).paused() && extractionOf(m).state()==EXTRACTION_ERROR_NO_WATER);
  CHECK(!PUMPON && pins[PIN_VALVE_RELAY]==0 && extractionOf(m).endReason()==END_NO_WATER && extractionOf(m).hasNoWaterError());
  for(unsigned long ms=0;ms<=STANDBY_MINUTES*60000UL;ms+=1000){ t+=1000; m.update(); }
  CHECK(m.snapshot().standby && !HEATERON);
  pressStart(m); CHECK(extractionOf(m).state()==EXTRACTION_IDLE || !extractionOf(m).hasNoWaterError());   // the push clears it
  printf("no-water: ok\n");
}
// Temperature sensor fault: "ERR" replaces the temperature, which comes back with the sensor
static void temperatureError(){
  ScreenRig sc; Settings in={93,40,10,5,5}; in.profile=profileIndexOfSlot(0); sc.begin(in); sc.showLiveTemperature(0,91.5); calls.clear(); sc.update(0);
  CHECK(!has("temperr(0,0,0,0)"));
  sc.showTemperatureError(); calls.clear(); sc.update(1); CHECK(has("temperr(0,0,0,0)"));
  sc.showTemperatureError(); calls.clear(); sc.update(2); CHECK(calls.empty());             // drawn once
  // a double push while ERR is on the screen: that field does not change, so ERR is not erased and drawn again (flicker)
  sc.selectNextParameter(); calls.clear(); sc.update(2); CHECK(!has("temperr(0,0,0,0)"));
  sc.selectNextParameter(); calls.clear(); sc.update(2); CHECK(!has("temperr(0,0,0,0)"));
  // the setpoint is still shown while it is edited
  while(sc.activeParameter()!=PARAMETER_TEMPERATURE) sc.selectNextParameter(); CHECK(sc.activeParameter()==PARAMETER_TEMPERATURE);
  calls.clear(); sc.update(3); CHECK(!has("temperr(0,0,0,0)"));
  sc.selectNextParameter(); calls.clear(); sc.update(4); CHECK(has("temperr(0,0,0,0)"));     // back to the live value: still ERR
  sc.showLiveTemperature(5000,90.0); calls.clear(); sc.update(5000); CHECK(!has("temperr(0,0,0,0)") && !calls.empty());
  printf("temperature error: ok\n");
}
// The "Manual" profile: the push starts the pump, the next one stops it, the volume is In - Out
static void manualMode(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,profile,profileIndexOfSlot(2));
  CoffeeMachine m; t=1000; m.begin(); calls.clear();
  pushSelect(m,PUSH_SHORT); CHECK(extractionOf(m).isFlush());   // the short push of the select button flushes
  pushSelect(m,PUSH_SHORT); CHECK(!extractionOf(m).isActive() && !PUMPON);   // and stops it
  t+=100; m.update();
  pressStart(m);
  CHECK(extractionOf(m).state()==EXTRACTION_MANUAL && PUMPON && pins[PIN_VALVE_RELAY]==1);
  nextParam(m); CHECK(extractionOf(m).state()==EXTRACTION_MANUAL);
  CHECK(!adjustParameter(m,5) && settings(m).volume==profileVolumeMl());   // the volume is not a setting here
  const unsigned long tStart=t;
  for(int i=0;i<80;i++){ t+=100; flowOf(m).in=(t-tStart)*0.003f; flowOf(m).out=flowOf(m).in*0.1f; m.update(); }   // 8 s at 3 ml/s, 10 % back
  CHECK(m.snapshot().state==EXTRACTION_MANUAL);                                   // far above the target (40): no stop
  uint16_t vol=m.snapshot().volumeTenths; CHECK(vol>=200 && vol<=220 && m.snapshot().durationSeconds>=7);
  pressStart(m);                                   // stop
  CHECK(extractionOf(m).state()==EXTRACTION_FINISHED && !PUMPON && pins[PIN_VALVE_RELAY]==0);
  t+=100; m.update();
  pressStart(m); CHECK(extractionOf(m).state()==EXTRACTION_MANUAL);   // the profile stays
  printf("manual mode: ok\n");
}
// Automatic saving: at a double push and at the start of an extraction (the volume),
// and only what changed is written
static void autoSave(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0);
  CoffeeMachine m; t=1000; m.begin(); calls.clear();
  int16_t v; auto savedVolume=[&](){ v=SettingsStore().load().volume; return v; };
  auto savedTemperature=[&](){ return SettingsStore().load().temperature; };
  int w=EEPROM.writes;
  // volume: edited, not saved, then saved by the start of the extraction
  CHECK(activeParameter(m)==PARAMETER_VOLUME);
  adjustParameter(m,5); CHECK(savedVolume()==profileVolumeMl() && EEPROM.writes==w);
  pressStart(m); CHECK(savedVolume()==profileVolumeMl()+5 && EEPROM.writes==w+2 && extractionOf(m).isActive());
  extractionOf(m).stop(EXTRACTION_FINISHED); w=EEPROM.writes;
  // a start without change writes nothing
  pressStart(m); CHECK(EEPROM.writes==w); extractionOf(m).stop(EXTRACTION_FINISHED);
  // temperature: edited, applied and saved when the double push leaves it
  nextParam(m); nextParam(m); nextParam(m);                 // volume -> pre -> warm -> limit (no wait: the pre-infusion is Off)
  nextParam(m);                                                                     // -> flush
  nextParam(m); CHECK(activeParameter(m)==PARAMETER_TEMPERATURE); w=EEPROM.writes;
  adjustParameter(m,-3); CHECK(savedTemperature()==DEFAULT_TEMPERATURE && EEPROM.writes==w);
  int ops=EEPROM.blockOps;
  nextParam(m); CHECK(savedTemperature()==DEFAULT_TEMPERATURE && EEPROM.blockOps==ops);   // not at once...
  step(m,SETTINGS_SAVE_DELAY_MS-200); CHECK(EEPROM.blockOps==ops);                                // ...not before the delay...
  adjustParameter(m,1);                                                             // (what is edited next is not saved with it)
  step(m,300); step(m,20); CHECK(savedTemperature()==DEFAULT_TEMPERATURE-3 && EEPROM.writes==w+2 && EEPROM.blockOps==ops+1);   // ...then ONE block operation
  for(int i=0;i<100;i++) step(m,20); CHECK(EEPROM.blockOps==ops+1);                               // and nothing more
  // double pushes without any change write nothing
  adjustParameter(m,-1); nextParam(m); settle(m);
  w=EEPROM.writes; ops=EEPROM.blockOps; for(int i=0;i<10;i++) nextParam(m); settle(m); CHECK(EEPROM.writes==w && EEPROM.blockOps==ops);
  // the store itself: the settings are ONE block operation, nothing when nothing changed; the loss, which the machine corrects, is in
  // the block of what it learned (storage/FlashMap.h), and the stop delay too
  { SettingsStore s; Settings x=s.load(); const int o=EEPROM.blockOps;
    s.save(x); CHECK(EEPROM.blockOps==o);
    x.volume=x.volume+1; x.temperature=x.temperature+1; x.flowLimit=20; s.save(x); CHECK(EEPROM.blockOps==o+1);   // three fields, one operation
    s.save(x); CHECK(EEPROM.blockOps==o+1);
    { const int o1=EEPROM.blockOps; x.loss=x.loss+1.5f; s.save(x); CHECK(EEPROM.blockOps==o1+1); s.save(x); CHECK(EEPROM.blockOps==o1+1); }   // the loss alone: one, in the other block
    Settings y=s.load(); CHECK(y.volume==x.volume && y.temperature==x.temperature && y.loss==x.loss && y.flowLimit==20);
    s.saveStopDelay(0.42f); CHECK(EEPROM.blockOps==o+3); s.saveStopDelay(0.42f); CHECK(EEPROM.blockOps==o+3 && s.loadStopDelay()==0.42f);
    s.save(x); CHECK(EEPROM.blockOps==o+3 && s.loadStopDelay()==0.42f); }   // the settings keep the stop delay as it is
  printf("auto save: ok\n");
}
// Calibration of the loss: CAL appears after a normal AUTO extraction, the cup weight corrects the loss
static float savedLoss(){ return SettingsStore().load().loss; }
static void runAuto(CoffeeMachine&m){   // 3 ml/s, nothing back through the OPV, until the end of the extraction
  pressStart(m); unsigned long t0=t;
  for(int i=0;i<600 && extractionOf(m).isActive();i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; flowOf(m).out=0; m.update(); }
  t+=100; m.update();
  for(int i=0;i<25;i++){ t+=100; m.update(); }   // the water that comes after the stop is counted (STOP_SETTLE_MS), then CAL is offered
}
static void gotoParam(CoffeeMachine&m,ActiveParameter p){ for(int i=0;i<8 && activeParameter(m)!=p;i++) nextParam(m); }
static void calibration(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  CoffeeMachine m; t=1000; m.begin();
  CHECK(savedLoss()==DEFAULT_LOSS_ML);                    // written by the defaults
  runAuto(m);
  CHECK(m.snapshot().state==EXTRACTION_FINISHED && extractionOf(m).calibratable());
  float net=extractionOf(m).netVolumeMl(); CHECK(net>=DEFAULT_LOSS_ML+40 && net<DEFAULT_LOSS_ML+43);
  CHECK(editor(m).calibrationAvailable());
  // the 10 s of the display of the result pass: CAL does not go away, and what was entered is not touched
  { const int16_t estimate=editor(m).calibrationValue(); gotoParam(m,PARAMETER_CALIBRATION); adjustParameter(m,-3);
    calls.clear(); unsigned long tr=t; while(t<tr+EXTRACTION_RESULT_DISPLAY_MS+5000){ t+=100; m.update(); }
    CHECK(editor(m).calibrationAvailable() && activeParameter(m)==PARAMETER_CALIBRATION && editor(m).calibrationValue()==estimate-3);
    for(auto&c:calls) CHECK(c.rfind("vol(",0)!=0 || c.find(",1,0,")==std::string::npos);   // no vol(...) of the target (no tag) over the CAL one
    adjustParameter(m,3); }
  gotoParam(m,PARAMETER_CALIBRATION); CHECK(activeParameter(m)==PARAMETER_CALIBRATION);
  { char b[40]; snprintf(b,40,"vol(%d,1,%d,0)",editor(m).calibrationValue(),(int)PHASE_TAG_CALIBRATION);   // (the tag is already drawn)
    calls.clear(); t+=100; m.update(); CHECK(has(b)); }
  CHECK(editor(m).calibrationValue()==extractionOf(m).volumeMl());       // starts at the estimate
  adjustParameter(m,-(editor(m).calibrationValue()-30)); // the cup really holds 30 g
  nextParam(m);                                  // validates
  settle(m);
  { Journal jj; JournalEntry je; CHECK(jj.read(0,je) && je.cal==30 && je.reason==END_TARGET); }   // the weight is in the journal (last entry)
  float expect=DEFAULT_LOSS_ML+CALIBRATION_GAIN*((net-30)-DEFAULT_LOSS_ML);
  CHECK(settings(m).loss>expect-0.01f && settings(m).loss<expect+0.01f);
  CHECK(savedLoss()>expect-0.01f && savedLoss()<expect+0.01f);        // saved
  CHECK(activeParameter(m)==PARAMETER_VOLUME && !editor(m).calibrationAvailable());   // modified: back to the volume
  { CoffeeMachine m2; m2.begin(); CHECK(settings(m2).loss>expect-0.01f && settings(m2).loss<expect+0.01f); }
  gotoParam(m,PARAMETER_VOLUME);
  for(int i=0;i<8;i++){ nextParam(m); CHECK(activeParameter(m)!=PARAMETER_CALIBRATION); }   // gone from the cycle
  gotoParam(m,PARAMETER_VOLUME);
  // the next extraction stops with the new loss (net volume = 40 + loss)
  runAuto(m); net=m.snapshot().netVolumeMl; CHECK(net>=40+expect-0.5f && net<40+expect+3);
  // CAL not touched: the loss stays
  gotoParam(m,PARAMETER_CALIBRATION); float before=settings(m).loss; nextParam(m);
  CHECK(settings(m).loss==before && activeParameter(m)==PARAMETER_PREINFUSION);   // not modified: the cycle goes on
  { Journal jj; JournalEntry je; CHECK(jj.read(0,je) && je.cal==0 && jj.read(1,je) && je.cal==30); }   // not modified: nothing written, the older one keeps its weight
  // an extraction under CALIBRATION_MIN_ML is not offered
  gotoParam(m,PARAMETER_VOLUME); adjustParameter(m,5-settings(m).volume); runAuto(m);
  CHECK(m.snapshot().state==EXTRACTION_FINISHED && !extractionOf(m).calibratable());
  gotoParam(m,PARAMETER_FLUSH); for(int i=0;i<2;i++) nextParam(m); CHECK(activeParameter(m)!=PARAMETER_CALIBRATION);
  // MANUAL extraction: not offered
  editor(m).setProfile(profileIndexOfSlot(2)); pressStart(m); for(int i=0;i<60;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.3f; m.update(); }
  pressStart(m); t+=100; m.update(); CHECK(!extractionOf(m).calibratable() && !editor(m).calibrationAvailable());
  editor(m).setProfile(profileIndexOfSlot(0));
  // the clamp and the validity of the EEPROM value
  { ScreenRig sc; Settings in={93,40,10,5,5,50.0f}; in.profile=profileIndexOfSlot(0); sc.begin(in); sc.offerCalibration(40); sc.selectNextParameter();
    for(int i=0;i<8 && sc.activeParameter()!=PARAMETER_CALIBRATION;i++) sc.selectNextParameter();
    sc.adjustActiveParameter(-40);   // 0 g in the cup: measured loss = net, 100 -> clamp
    CHECK(sc.calibrationChanged());
    sc.setLoss(LossCalibration::byCup(sc.settings().loss,300.0f,sc.calibrationWeight())); sc.closeCalibration(true);   // as validateCalibration()
    CHECK(sc.settings().loss==LOSS_MAX_ML && sc.activeParameter()==PARAMETER_VOLUME && !sc.calibrationAvailable()); }
  blankSettings(); { SettingsStore s2; s2.load(); }
  // The loss of the profile, kept with what the machine learned: out of its range it is the default. A profile that lost its record
  // (the block of the settings) takes its defaults but keeps the loss the machine corrected.
  auto lossInRecord=[](float loss){ memcpy(EEPROM.mem+learnedAddress(0,LEARNED_LOSS),&loss,4); };
  lossInRecord(1000.0f); { SettingsStore s2; CHECK(s2.load().loss==DEFAULT_LOSS_ML); }
  lossInRecord(-3.0f); { SettingsStore s2; CHECK(s2.load().loss==DEFAULT_LOSS_ML); }
  lossInRecord(42.5f); { SettingsStore s2; CHECK(s2.load().loss==42.5f); }
  memset(EEPROM.mem+PROFILE_VALUES_ADDRESS,0xFF,PROFILE_RECORD_SIZE); { SettingsStore s2; CHECK(s2.load().loss==42.5f); }
  blankSettings(); { SettingsStore s2; CHECK(s2.load().loss==DEFAULT_LOSS_ML); }
  { blankSettings(); CoffeeMachine m3; t=1000; m3.begin(); CHECK(heaterSetpoint(m3)==DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET); }   // regulated on the probe
  printf("calibration: ok\n");
}
// A turn to the right over the result ends it and opens the profile screen (to the left: the past coffees, see pastCoffees()); CAL is set in
// the settings mode only
static void turnOverResult(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  CoffeeMachine m; t=1000; m.begin();
  const int16_t target=settings(m).volume;
  runAuto(m);
  const float before=settings(m).loss;
  calls.clear();
  turnActive(m,1);                           // the first turn: the profile in use, the result is over
  CHECK(!resultShown(m) && screenOf(m).profileScreen() && settings(m).profile==1 && activeParameter(m)==PARAMETER_VOLUME);
  CHECK(settings(m).volume==target && editor(m).calibrationAvailable());   // same profile: CAL stays in the settings cycle
  for(int i=0;i<100;i++) step(m,100);                   // the usual screen comes back, at the target and 0 s
  CHECK(!screenOf(m).profileScreen() && has("dur(0,0,0,1)") && settings(m).loss==before);
  // settings mode: leaving it validates the weight
  float net=extractionOf(m).netVolumeMl();
  toggleSettings(m); gotoParam(m,PARAMETER_CALIBRATION); turnActive(m,35-editor(m).calibrationValue());
  toggleSettings(m);
  { const float e=before+CALIBRATION_GAIN*((net-35)-before);
    CHECK(inForce(m).loss>e-0.01f && inForce(m).loss<e+0.01f); step(m,10);   // in force at once; the draft follows in section 4 of the pass
    CHECK(settings(m).loss>e-0.01f && settings(m).loss<e+0.01f && !editor(m).calibrationAvailable()); }
  { Journal jj; JournalEntry je; CHECK(jj.read(0,je) && je.cal==35); }
  // another profile: CAL is withdrawn
  gotoParam(m,PARAMETER_VOLUME); runAuto(m); CHECK(editor(m).calibrationAvailable());
  turnActive(m,1); turnActive(m,1);
  CHECK(settings(m).profile==2 && !editor(m).calibrationAvailable());
  turnActive(m,-1); CHECK(settings(m).profile==1);
  turnActive(m,3); CHECK(settings(m).profile==4);     // the notches that come together all count
  turnActive(m,-3); CHECK(settings(m).profile==1);
  printf("turn over the result: ok\n");
}
static bool startsWith(const std::string &s, const char *prefix);
static int count(const char*name){ int n=0; for(auto&c:calls) if(c==name) n++; return n; }
// The boiler switched off from the phone or the page ("s boiler 0", asked 2026-12-08): the heater never works, even cold, until "s boiler 1";
// kept through a restart
static void boilerOff(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); probeAt(60); CoffeeMachine m; t=1000; m.begin();
  for(int i=0;i<20;i++) step(m,100);
  CHECK(HEATERON);                                          // cold: full power
  Serial.out.clear(); Serial.in="s boiler 0\n"; step(m,20); CHECK(Serial.out=="OK boiler 0\n");
  bool on=false; for(int i=0;i<100;i++){ step(m,100); on=on||HEATERON; }
  CHECK(!on && EEPROM.mem[BOILER_ADDRESS]==BOILER_OFF);
  { CoffeeMachine r; t=1000; r.begin(); bool rOn=false; for(int i=0;i<50;i++){ step(r,100); rOn=rOn||HEATERON; } CHECK(!rOn); }   // after a restart too
  Serial.out.clear(); Serial.in="s boiler 1\n"; step(m,20); CHECK(Serial.out=="OK boiler 1\n");
  for(int i=0;i<20;i++) step(m,100);
  CHECK(HEATERON && EEPROM.mem[BOILER_ADDRESS]==0xFF);
  probeAt(93); memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  printf("boiler off: ok\n");
}
static void standby(){
  blankSettings(); CoffeeMachine m; t=1000; m.begin(); calls.clear();
  unsigned long t0=t; bool before=false;
  while(t<t0+STANDBY_MINUTES*60000UL-2000){ t+=1000; m.update(); before=before||m.snapshot().standby; }
  CHECK(!before && !m.snapshot().standby);
  CHECK(count("standbypic(0,0,0,0)")==0);                         // the screen is the normal one until then
  while(t<t0+STANDBY_MINUTES*60000UL+3000){ t+=1000; m.update(); }
  CHECK(m.snapshot().standby && !HEATERON);                         // heater off
  CHECK(count("standbypic(0,0,0,0)")==1);                         // the welcome picture replaces the screen, once
  // during the standby nothing is drawn over the picture, even when what is shown changes
  calls.clear();
  for(int i=0;i<30;i++){ t+=1000; screenOf(m).showLiveTemperature(t,80.0+i); screenOf(m).showReady(); m.update(); }   // showReady(): the volume and the duration are redrawn if anything is drawn
  CHECK(calls.empty());
  // the wake-up: the backlight goes off, the picture is cleared in the dark, the icons, the drop and every field are drawn again, then the backlight
  wake(m); screenOf(m).update(t); CHECK(!isStandby(m));
  {
    const int cleared=count("clearscreen(0,0,0,0)")>0 ? (int)(std::find(calls.begin(),calls.end(),"clearscreen(0,0,0,0)")-calls.begin()) : -1;
    CHECK(calls[0]=="backlight(0,0,0,0)" && cleared==1 && count("icons(0,0,0,0)")==1 && count("backlight(255,0,0,0)")==1 && calls.back()=="backlight(255,0,0,0)");
    bool temperature=false, volume=false, duration=false;
    for(size_t i=0;i<calls.size();i++){ temperature|=startsWith(calls[i],"temp(")||startsWith(calls[i],"temperr("); volume|=startsWith(calls[i],"vol("); duration|=startsWith(calls[i],"dur("); }
    CHECK(temperature && volume && duration);
  }
  wake(m); calls.clear(); wake(m); CHECK(calls.empty());     // already awake: nothing happens
  // and the standby comes again, then an extraction (not the encoder) wakes it too
  calls.clear();
  unsigned long t1=t; while(t<t1+STANDBY_MINUTES*60000UL+3000){ t+=1000; m.update(); }
  CHECK(m.snapshot().standby && count("standbypic(0,0,0,0)")==1);
  calls.clear(); pressStart(m); t+=100; m.update(); CHECK(!m.snapshot().standby && m.snapshot().active);   // an extraction wakes it
  CHECK(count("clearscreen(0,0,0,0)")==1 && count("backlight(255,0,0,0)")==1);   // the real screen came back
  CoffeeMachine m2; m2.begin(); CHECK(!isStandby(m2));               // nothing is remembered
  // a long standby: STANDBY_SCREEN_OFF_MINUTES after it began the backlight goes off, once, and nothing is drawn until the wake-up
  { CoffeeMachine s; s.begin(); for(int i=0;i<300 && !isStandby(s);i++){ t+=STANDBY_MINUTES*1000UL/4; s.update(); } CHECK(s.snapshot().standby);
    const unsigned long since=standbySince(s); calls.clear();
    t=since+STANDBY_SCREEN_OFF_MINUTES*60000UL-2000; s.update(); CHECK(count("backlight(0,0,0,0)")==0);
    t=since+STANDBY_SCREEN_OFF_MINUTES*60000UL+100; s.update(); CHECK(count("backlight(0,0,0,0)")==1 && s.snapshot().standby);
    calls.clear(); for(int i=0;i<100;i++){ t+=1000; s.update(); } CHECK(count("backlight(255,0,0,0)")==0 && count("backlight(0,0,0,0)")==0 && count("standbypic(0,0,0,0)")==0);
    calls.clear(); controlOf(s).activity(t); controlOf(s).wake(); t+=100; s.update(); CHECK(!s.snapshot().standby && count("icons(0,0,0,0)")==1 && count("backlight(255,0,0,0)")==1); }
  printf("standby: ok\n");
}
// An action stamped a little later than the `now` of the pass that judges the standby (a fresh millis(), any future caller): no time has passed
// since it, the machine must not go to standby. The standby still comes in the first pass standbyMinutes after the action.
static void standbyActivityAhead(){
  blankSettings(); pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93.0);
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,20);

  controlOf(m).activity(t+25); step(m,20);   // 5 ms ahead of that pass
  CHECK(!m.snapshot().standby);
  for(int i=0;i<20;i++){ step(m,20); CHECK(!m.snapshot().standby); }

  controlOf(m).activity(t); const unsigned long actionAt=t;
  while(t+1000<actionAt+STANDBY_MINUTES*60000UL) step(m,1000);
  t=actionAt+STANDBY_MINUTES*60000UL-1; m.update(); CHECK(!m.snapshot().standby);
  step(m,1); CHECK(m.snapshot().standby);
  printf("standby, an action ahead of the pass: ok\n");
}
// Start-up: the backlight is switched on once everything is drawn (the icons, the letter of the mode and the three
// values), so that the screen appears complete, not the icons first and the values a moment later
static bool startsWith(const std::string &s, const char *prefix){ return s.rfind(prefix,0)==0; }
static void startup(){
  calls.clear(); CoffeeMachine m;
  stubDelayHook=[](unsigned long ms){ t+=ms; };                      // time passes while the start-up waits
  t=1000; m.begin();
  stubDelayHook=nullptr;
  auto at=[](const char*name){ int found=-1; for(size_t i=0;i<calls.size();i++) if(calls[i]==name){ CHECK(found<0); found=(int)i; } return found; };
  const int welcome=at("welcome(0,0,0,0)"), cleared=at("endwelcome(0,0,0,0)"), icons=at("icons(0,0,0,0)"), show=at("backlight(255,0,0,0)");
  CHECK(welcome==0);                                                 // the welcome picture comes first
  CHECK(cleared>welcome && icons>cleared);                           // then it is cleared, then the icons are drawn
  CHECK(show>=0 && show==(int)calls.size()-1);                       // the backlight is the last thing of the start-up
  bool temperature=false, volume=false, duration=false;
  for(int i=0;i<show;i++){
    const bool isTemperature=startsWith(calls[i],"temp(")||startsWith(calls[i],"temperr("), isVolume=startsWith(calls[i],"vol("), isDuration=startsWith(calls[i],"dur(");
    if(isTemperature||isVolume||isDuration) CHECK(i>icons);          // the values come after the icons
    temperature|=isTemperature; volume|=isVolume; duration|=isDuration;
  }
  CHECK(temperature && volume && duration);                          // all drawn before the backlight
  CHECK(welcomeEnd-welcomeAt==WELCOME_MS);                           // shown WELCOME_MS, the 100 ms of the probe included
  printf("start-up: ok\n");
}
// The start / stop button: starts and stops the extraction only
static void pushButton(CoffeeMachine&m){ pins[PIN_START_BUTTON]=0; for(int i=0;i<5;i++){ t+=20; m.update(); } }      // pushed (the pin goes low)
static void releaseButton(CoffeeMachine&m){ pins[PIN_START_BUTTON]=1; for(int i=0;i<5;i++){ t+=20; m.update(); } }
// the water after the stop is counted (STOP_SETTLE_MS): a push meanwhile starts nothing
static void selectFor(CoffeeMachine&m,int level,int ms){ pins[PIN_SELECT_BUTTON]=level; for(int i=0;i<ms/20;i++){ t+=20; m.update(); } }
static void selectButton(){
  blankSettings(); pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=0;   // held at power-up
  CoffeeMachine m; t=1000; m.begin();
  selectFor(m,0,LONG_PUSH_MS+200); selectFor(m,1,600);                              // held at power-up: nothing, its release neither
  CHECK(!m.snapshot().active && !inSettingsMode(m));
  selectFor(m,0,100); CHECK(extractionOf(m).isFlush() && PUMPON);                     // the flush starts at the push, before the release
  selectFor(m,1,600); CHECK(extractionOf(m).isFlush() && activeParameter(m)==PARAMETER_VOLUME);
  selectFor(m,0,100); CHECK(!m.snapshot().active && !PUMPON);                  // a push stops it...
  selectFor(m,0,LONG_PUSH_MS); selectFor(m,1,100); selectFor(m,0,100);              // ...and does nothing else (held, or doubled)
  CHECK(!inSettingsMode(m) && extractionOf(m).isFlush()); selectFor(m,1,600);
  selectFor(m,0,100); selectFor(m,1,600); CHECK(!m.snapshot().active);
  // double push: the flush becomes a warm up, the pump never stops
  selectFor(m,0,100); selectFor(m,1,100); CHECK(extractionOf(m).isFlush() && PUMPON);
  selectFor(m,0,100); CHECK(extractionOf(m).isWarming() && PUMPON && pins[PIN_VALVE_RELAY]==1);
  selectFor(m,1,600); CHECK(extractionOf(m).isWarming() && durationTagShown(screenOf(m))==PHASE_TAG_WARM && tagBlinking(screenOf(m)));
  calls.clear(); for(int i=0;i<100;i++){ t+=20; m.update(); } CHECK(has("tag(0,6,0,0)") || has("tag(0,6,1,0)"));
  selectFor(m,0,100); selectFor(m,1,600); CHECK(!m.snapshot().active && !PUMPON && !tagBlinking(screenOf(m)));   // a push stops it
  // long push: the flush starts at once and, still held, becomes a warm up; the pump never stops, the release does nothing
  selectFor(m,0,100); CHECK(extractionOf(m).isFlush() && PUMPON);
  selectFor(m,0,LONG_PUSH_MS); CHECK(extractionOf(m).isWarming() && PUMPON && !inSettingsMode(m));
  selectFor(m,1,600); CHECK(extractionOf(m).isWarming());
  toggleSettings(m); CHECK(!inSettingsMode(m) && extractionOf(m).isWarming());    // no settings mode while the water runs
  selectFor(m,0,100); selectFor(m,1,600); CHECK(!m.snapshot().active && !PUMPON);
  // the settings mode (long push of the encoder): navigation on the volume; a push of the select button = edit, at its
  // release, however long; a second one validates; no water meanwhile
  toggleSettings(m); CHECK(inSettingsMode(m) && !editingParameter(m) && !PUMPON);
  const ActiveParameter first=activeParameter(m); CHECK(first==PARAMETER_VOLUME);   // the volume first (asked 2026-12-06)
  for(int i=0;i<150;i++){ t+=10; m.update(); }
  selectFor(m,0,100); CHECK(!editingParameter(m) && !PUMPON);
  selectFor(m,1,100); CHECK(editingParameter(m) && activeParameter(m)==first && !extractionOf(m).isActive() && !PUMPON);
  for(int i=0;i<150;i++){ t+=10; m.update(); }
  turnActive(m,1); turnActive(m,-1); controlOf(m).activity(t);
  selectFor(m,0,LONG_PUSH_MS+200); CHECK(editingParameter(m));
  selectFor(m,1,100); CHECK(!editingParameter(m) && inSettingsMode(m) && activeParameter(m)==first && !extractionOf(m).isActive() && !PUMPON);   // validated: navigation, same parameter
  toggleSettings(m); CHECK(!inSettingsMode(m) && activeParameter(m)==PARAMETER_VOLUME);
  for(int i=0;i<200;i++){ t+=10; m.update(); }
  // left after SETTINGS_MODE_TIMEOUT_MS without any action
  controlOf(m).activity(t); toggleSettings(m); CHECK(inSettingsMode(m));
  t+=SETTINGS_MODE_TIMEOUT_MS-1000; m.update(); CHECK(inSettingsMode(m));
  t+=1100; m.update(); CHECK(!inSettingsMode(m) && activeParameter(m)==PARAMETER_VOLUME);
  // the start button leaves it and starts an extraction
  toggleSettings(m); pushButton(m); releaseButton(m);
  CHECK(!inSettingsMode(m) && extractionOf(m).isActive()); pushButton(m); releaseButton(m);
  forceStandby(m); selectFor(m,0,100); CHECK(!m.snapshot().standby && !m.snapshot().active); selectFor(m,1,600);   // standby: only wakes
  forceStandby(m); selectFor(m,0,LONG_PUSH_MS+200); selectFor(m,1,100); CHECK(!m.snapshot().standby && !m.snapshot().active && !inSettingsMode(m));
}
// The flush and the warm up seen from the machine and the screen
static void water(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,flush,3);
  CoffeeMachine m; t=1000; m.begin(); calls.clear();
  pushSelect(m,PUSH_SHORT); CHECK(extractionOf(m).isFlush() && PUMPON && pins[PIN_VALVE_RELAY]==1);
  for(int i=0;i<15;i++){ t+=100; m.update(); } CHECK(arcWanted(screenOf(m))>ARC_SEGMENTS*2/5 && arcWanted(screenOf(m))<ARC_SEGMENTS*3/5);   // half of the 3 s
  { ActiveParameter p=activeParameter(m); nextParam(m); CHECK(extractionOf(m).isFlush() && activeParameter(m)==p); }
  for(int i=0;i<40 && extractionOf(m).isActive();i++){ t+=100; m.update(); }
  CHECK(!PUMPON && pins[PIN_VALVE_RELAY]==0);
  t+=100; m.update(); CHECK(has("dur(0,0,0,1)") && !resultShown(m));                // nothing was extracted: back to ready
  CHECK(arcWanted(screenOf(m))==0);
  // the warm up: 60 ml, followed like an extraction, then ready at once
  pushSelect(m,PUSH_DOUBLE); CHECK(extractionOf(m).isWarming());
  unsigned long t0=t; calls.clear();
  uint8_t arcMax=0;
  for(int i=0;i<300 && extractionOf(m).isActive();i++){ t+=100; flowOf(m).in=(t-t0)*0.005f; m.update(); if(arcWanted(screenOf(m))>arcMax) arcMax=arcWanted(screenOf(m)); }
  CHECK(arcMax>ARC_SEGMENTS*9/10);                                                 // the arc followed the water of the warm up
  CHECK(!PUMPON && extractionOf(m).volumeMl()>=59 && extractionOf(m).volumeMl()<=60);
  t+=100; m.update(); CHECK(!resultShown(m) && volumeShown(screenOf(m))==settings(m).volume && durationShown(screenOf(m))==0);
  // a flush while the result of an extraction is shown: the result comes back after it
  pressStart(m); t0=t; for(int i=0;i<30;i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; m.update(); }
  CHECK(arcWanted(screenOf(m))>0);
  pressStart(m); for(int i=0;i<30;i++){ t+=100; m.update(); } CHECK(resultShown(m) && arcWanted(screenOf(m))==0);   // interrupted: no arc
  // an extraction that reaches its target: its arc goes at once, the result stays without it (also once the last water is counted)
  pressStart(m); t0=t; for(int i=0;i<900 && extractionOf(m).isActive();i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; m.update(); }
  t+=100; m.update(); CHECK(extractionOf(m).endReason()==END_TARGET && resultShown(m) && arcWanted(screenOf(m))==0);
  for(int i=0;i<30;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.05f; m.update(); } CHECK(resultShown(m) && arcWanted(screenOf(m))==0);
  // a flush over that result: its own arc, none afterwards
  pushSelect(m,PUSH_SHORT); for(int i=0;i<15;i++){ t+=100; m.update(); } CHECK(arcWanted(screenOf(m))>0);
  for(int i=0;i<40 && extractionOf(m).isActive();i++){ t+=100; m.update(); } t+=100; m.update();
  CHECK(resultShown(m) && volumeInTenths(screenOf(m)) && volumeShown(screenOf(m))==extractionOf(m).volumeTenths() && durationShown(screenOf(m))==extractionOf(m).durationSeconds());
  CHECK(arcWanted(screenOf(m))==0);
  // an interrupted flush: no arc either
  pushSelect(m,PUSH_SHORT); for(int i=0;i<15;i++){ t+=100; m.update(); } CHECK(arcWanted(screenOf(m))>0);
  pressStart(m); t+=100; m.update(); CHECK(!m.snapshot().active && arcWanted(screenOf(m))==0 && resultShown(m));
  // the start button stops a warm up, it does not start an extraction
  pushSelect(m,PUSH_DOUBLE); pressStart(m); CHECK(!extractionOf(m).isActive() && !PUMPON);
  // nothing in the steaming mode
  forceSteaming(m,true); pushSelect(m,PUSH_SHORT); pushSelect(m,PUSH_DOUBLE); CHECK(!extractionOf(m).isActive() && !PUMPON);
  printf("flush and warm up: ok\n");
}
static void startButton(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1;                                           // released
  // a button held at power-up does nothing
  { pins[PIN_START_BUTTON]=0; CoffeeMachine h; t=1000; h.begin(); for(int i=0;i<20;i++){ t+=20; h.update(); }
    CHECK(!h.snapshot().active); pins[PIN_START_BUTTON]=1; }
  CoffeeMachine m; t=5000; m.begin(); for(int i=0;i<10;i++){ t+=20; m.update(); }
  CHECK(!m.snapshot().active);
  // a glitch shorter than the debounce time is not a push
  pins[PIN_START_BUTTON]=0; t+=10; m.update(); pins[PIN_START_BUTTON]=1; t+=10; m.update(); for(int i=0;i<5;i++){ t+=20; m.update(); }
  CHECK(!m.snapshot().active);
  // a push starts the extraction (the volume is selected), and acts once however long it is held
  pushButton(m);
  CHECK(m.snapshot().active && m.snapshot().state==EXTRACTION_RUNNING && PUMPON && pins[PIN_VALVE_RELAY]==1);
  CHECK(activeParameter(m)==PARAMETER_VOLUME);
  for(int i=0;i<30;i++){ t+=20; flowOf(m).in=flowOf(m).in+0.05f; m.update(); }
  CHECK(m.snapshot().state==EXTRACTION_RUNNING);                  // held: still running
  releaseButton(m);
  CHECK(m.snapshot().state==EXTRACTION_RUNNING);                  // the release does nothing
  // a push during the extraction ends it: nothing follows (no flush)
  pushButton(m);  CHECK(m.snapshot().state==EXTRACTION_FINISHED && !PUMPON && pins[PIN_VALVE_RELAY]==0);
  releaseButton(m);
  // pushed again at once: nothing starts while the water after the stop is counted (its journal line comes first)
  CHECK(m.snapshot().settlePending);
  pushButton(m); CHECK(!m.snapshot().active && !PUMPON); releaseButton(m);
  waitSettle(m); CHECK(!m.snapshot().settlePending && !m.snapshot().active);

  // a parameter being set is kept (saved), the volume is selected again and the extraction starts
  gotoParam(m,PARAMETER_TEMPERATURE); CHECK(activeParameter(m)==PARAMETER_TEMPERATURE);
  adjustParameter(m,4);                                 // 93 -> 97: not validated
  CHECK(SettingsStore().load().temperature==DEFAULT_TEMPERATURE);
  pushButton(m);
  CHECK(activeParameter(m)==PARAMETER_VOLUME && extractionOf(m).isActive());
  CHECK(SettingsStore().load().temperature==DEFAULT_TEMPERATURE+4);   // saved
  CHECK(heaterSetpoint(m)==DEFAULT_TEMPERATURE+4+TEMPERATURE_OFFSET);   // and applied to the heater
  releaseButton(m); pushButton(m); releaseButton(m);   // end
  CHECK(m.snapshot().state==EXTRACTION_FINISHED);
  waitSettle(m);
  // another parameter (the volume of the pre-infusion) and the same
  gotoParam(m,PARAMETER_PREINFUSION); adjustParameter(m,4);   // from Off: Auto, 1, 2, 3 ml
  pushButton(m); CHECK(activeParameter(m)==PARAMETER_VOLUME && extractionOf(m).isActive());
  CHECK(SettingsStore().load().preinfusion==3);
  releaseButton(m); pushButton(m); releaseButton(m);
  waitSettle(m);

  // a push held long does nothing more than a short one: the extraction goes on, the release too, the next push ends it
  pushButton(m); for(int i=0;i<(int)(LONG_PUSH_MS/20)+10;i++){ t+=20; flowOf(m).in=flowOf(m).in+0.1f; m.update(); }
  CHECK(m.snapshot().state==EXTRACTION_RUNNING && PUMPON);
  releaseButton(m); CHECK(m.snapshot().state==EXTRACTION_RUNNING);
  pushButton(m); releaseButton(m);   // end
  CHECK(!m.snapshot().active);
  // the weight that was being entered for CAL is validated (the loss is corrected), then the extraction starts
  { blankSettings(); SettingsStore s2; s2.load(); SAVE(s2,preinfusion,0); SAVE(s2,preinfusionWait,0);
    CoffeeMachine c; t=1000; c.begin(); pins[PIN_START_BUTTON]=1;
    runAuto(c); float net=c.snapshot().netVolumeMl; CHECK(editor(c).calibrationAvailable());
    gotoParam(c,PARAMETER_CALIBRATION); adjustParameter(c,-(editor(c).calibrationValue()-30));   // the cup holds 30 g
    pushButton(c);
    const float expect=DEFAULT_LOSS_ML+CALIBRATION_GAIN*((net-30)-DEFAULT_LOSS_ML);
    CHECK(settings(c).loss>expect-0.01f && settings(c).loss<expect+0.01f);
    CHECK(savedLoss()>expect-0.01f && savedLoss()<expect+0.01f);
    CHECK(activeParameter(c)==PARAMETER_VOLUME && extractionOf(c).isActive() && !editor(c).calibrationAvailable());
    releaseButton(c); }

  // no water in an AUTO extraction: the button makes it go on
  { blankSettings(); SettingsStore s3; s3.load();
    CoffeeMachine w; t=1000; w.begin(); pins[PIN_START_BUTTON]=1; for(int i=0;i<5;i++){ t+=20; w.update(); }
    pushButton(w); CHECK(w.snapshot().active);                   // no water counted by the (mock) flow sensor
    releaseButton(w);
    for(int i=0;i<80;i++){ t+=100; w.update(); }
    CHECK(w.snapshot().noWaterError && extractionOf(w).paused() && !PUMPON);
    pushButton(w); CHECK(!w.snapshot().noWaterError && PUMPON && w.snapshot().active);
    releaseButton(w); }
  // MANUAL: no water still stops it; the button clears the error and starts nothing
  { blankSettings(); SettingsStore s3; s3.load(); SAVE(s3,profile,profileIndexOfSlot(2));
    CoffeeMachine w; t=1000; w.begin(); pins[PIN_START_BUTTON]=1; for(int i=0;i<5;i++){ t+=20; w.update(); }
    pressStart(w); CHECK(extractionOf(w).isManual());
    for(int i=0;i<80;i++){ t+=100; w.update(); }
    CHECK(w.snapshot().noWaterError && !extractionOf(w).paused() && !extractionOf(w).isActive() && !PUMPON);
    pushButton(w); CHECK(!w.snapshot().noWaterError && !PUMPON && !w.snapshot().active);
    releaseButton(w); pushButton(w); CHECK(w.snapshot().active);   // cleared: the next push starts it again
    releaseButton(w); }

  // standby: the first push only wakes the machine
  { blankSettings(); SettingsStore s4; s4.load();
    CoffeeMachine b; t=1000; b.begin(); pins[PIN_START_BUTTON]=1; for(int i=0;i<5;i++){ t+=20; b.update(); }
    t+=STANDBY_MINUTES*60000UL+1000; b.update(); CHECK(b.snapshot().standby);
    pushButton(b); CHECK(!b.snapshot().standby && !b.snapshot().active);
    releaseButton(b); pushButton(b); CHECK(b.snapshot().active);   // the next one starts
    releaseButton(b); }
  printf("start button: ok\n");
}
// A cold boiler (the heater at full power, the relay on all the time): the pump and the valve work as usual, whatever the temperature
// The command s of the serial console: a change is applied and written at once, and refused while something runs
static void remoteSettings(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); probeAt(90); CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++){ t+=20; m.update(); }
  Serial.out.clear(); Serial.in="s offset 8\n"; step(m,20);
  CHECK(Serial.out=="OK offset 8\n" && heaterSetpoint(m)==DEFAULT_TEMPERATURE+8);
  Serial.out.clear(); Serial.in="s temp 95\n"; step(m,20);
  CHECK(Serial.out=="OK temp 95\n" && heaterSetpoint(m)==95+8 && settings(m).temperature==95);
  Serial.out.clear(); Serial.in="s loss 44.5\n"; step(m,20);
  CHECK(Serial.out=="OK loss 44.5\n" && m.snapshot().lossMl>44.4f && m.snapshot().lossMl<44.6f);
  { CoffeeMachine m2; m2.begin(); CHECK(settings(m2).tempOffset==8 && settings(m2).temperature==95); }   // saved at once
  Serial.out.clear(); Serial.in="s temp 400\n"; step(m,20); CHECK(Serial.out=="ERR out of range\n" && settings(m).temperature==95);
  Serial.out.clear(); Serial.in="s temp\n"; step(m,20); CHECK(Serial.out.find("ERR syntax")==0);
  Serial.out.clear(); Serial.in="s nothing 1\n"; step(m,20); CHECK(Serial.out=="ERR unknown name\n");
  // the standby follows the setting: 1 minute
  Serial.out.clear(); Serial.in="s standby 1\n"; step(m,20);
  t+=61000; m.update(); CHECK(m.snapshot().standby);
  // the boiler switched off leaves the standby as it is, switched on again it wakes the machine (and it stays awake)
  Serial.out.clear(); Serial.in="s boiler 0\n"; step(m,20); CHECK(Serial.out=="OK boiler 0\n" && m.snapshot().standby);
  Serial.out.clear(); Serial.in="s boiler 1\n"; step(m,20); CHECK(Serial.out=="OK boiler 1\n" && !m.snapshot().standby);
  step(m,100); CHECK(!m.snapshot().standby);
  t+=61000; m.update(); CHECK(m.snapshot().standby);
  // while an extraction runs: refused, the list is still given
  Serial.out.clear(); Serial.in="s standby 0\n"; step(m,20); CHECK(Serial.out=="OK standby 0\n");
  controlOf(m).wake(); startExtraction(m,t); step(m,100); CHECK(m.snapshot().active);
  Serial.out.clear(); Serial.in="s temp 90\n"; step(m,20); CHECK(Serial.out=="ERR busy\n" && settings(m).temperature==95);
  Serial.out.clear(); Serial.in="s\n"; step(m,20); CHECK(Serial.out.find("SET temp 95 ")!=std::string::npos);
  // the command e: one line of the filters of the encoder push, the counters start again
  Serial.out.clear(); Serial.in="e"; step(m,20); CHECK(Serial.out.find("ENCODER pushes ")==0 && Serial.out.find(" | rejected after turn ")!=std::string::npos && Serial.out.find(" | rejected gb ")!=std::string::npos);
  Serial.out.clear(); Serial.in="e"; step(m,20); CHECK(Serial.out=="ENCODER pushes 0 | rejected after turn 0 | rejected gb 0 | holds refused 0\n");
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  // the stop delays: in the list (the default ones, nothing was learned), changed, applied and written at once, refused out of range
  { CoffeeMachine d; t=1000; d.begin(); for(int i=0;i<10;i++){ t+=20; d.update(); }
    Serial.out.clear(); Serial.in="s\n"; step(d,20);
    CHECK(Serial.out.find("\nSET flowstop 0.40 0.00 1.50 0.40 0.00\n")!=std::string::npos && Serial.out.find("\nSET scalestop 1.00 0.00 4.00 1.00 0.00\n")!=std::string::npos);
    Serial.out.clear(); Serial.in="s flowstop 0.65\n"; step(d,20);
    CHECK(Serial.out=="OK flowstop 0.65\n" && cupOf(d).flowStopDelaySeconds()>0.649f && cupOf(d).flowStopDelaySeconds()<0.651f);
    Serial.out.clear(); Serial.in="s scalestop 2.5\n"; step(d,20);
    CHECK(Serial.out=="OK scalestop 2.50\n" && cupOf(d).scaleStopDelaySeconds()==2.5f);
    Serial.out.clear(); Serial.in="s flowstop 9\n"; step(d,20); CHECK(Serial.out=="ERR out of range\n" && cupOf(d).flowStopDelaySeconds()<0.651f);
    Serial.out.clear(); Serial.in="s scalestop 1,5x\n"; step(d,20); CHECK(Serial.out=="ERR bad value\n");
    // the loss counted from 1 bar of the profile: set, bounded to 25 ml, refused above
    Serial.out.clear(); Serial.in="s barloss 6.5\n"; step(d,20); CHECK(Serial.out=="OK barloss 6.50\n" && barLossHeld(d)>6.49f && barLossHeld(d)<6.51f);
    Serial.out.clear(); Serial.in="s barloss 26\n"; step(d,20); CHECK(Serial.out=="ERR out of range\n" && barLossHeld(d)>6.49f);
    { CoffeeMachine d3; d3.begin(); CHECK(barLossHeld(d3)>6.49f && barLossHeld(d3)<6.51f); }   // kept over a restart
    Serial.out.clear(); Serial.in="s barloss 4.45\n"; step(d,20); CHECK(Serial.out=="OK barloss 4.50\n" && barLossHeld(d)==4.5f);
    { CoffeeMachine d2; d2.begin(); CHECK(cupOf(d2).flowStopDelaySeconds()>0.649f && cupOf(d2).flowStopDelaySeconds()<0.651f && cupOf(d2).scaleStopDelaySeconds()==2.5f); }   // written at once
    Serial.out.clear(); Serial.in="s\n"; step(d,20);
    CHECK(Serial.out.find("\nSET flowstop 0.65 ")!=std::string::npos && Serial.out.find("\nSET scalestop 2.50 ")!=std::string::npos);
    // the first drop: listed for a profile that uses it, set and forgotten by 0 (AUTO without wait; with the wait it is not listed)
    Serial.out.clear(); Serial.in="s prewait 0\n"; step(d,20);
    Serial.out.clear(); Serial.in="s\n"; step(d,200);
    CHECK(Serial.out.find("\nSET dropdelay 0.00 0.00 25.00 0.00 0.00\n")!=std::string::npos);
    Serial.out.clear(); Serial.in="s dropdelay 10.5\n"; step(d,20); CHECK(Serial.out=="OK dropdelay 10.50\n");
    Serial.out.clear(); Serial.in="s dropvolume 19\n"; step(d,20); CHECK(Serial.out=="OK dropvolume 19.00\n");
    CHECK(cupOf(d).firstDrop().learned());
    Serial.out.clear(); Serial.in="s\n"; step(d,200);
    CHECK(Serial.out.find("\nSET dropdelay 10.50 ")!=std::string::npos && Serial.out.find("\nSET dropvolume 19.00 ")!=std::string::npos);
    Serial.out.clear(); Serial.in="s dropdelay 0\n"; step(d,20); CHECK(Serial.out=="OK dropdelay 0.00\n" && !cupOf(d).firstDrop().learned());
    Serial.out.clear(); Serial.in="s prewait 5\n"; step(d,20);
    Serial.out.clear(); Serial.in="s\n"; step(d,200);
    CHECK(Serial.out.find("dropdelay")==std::string::npos);
  }
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
}
static void coldBoiler(){
  for(double probe: {30.0, 60.0, 74.0, 76.0, 93.0}){
    blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
    probeAt(probe); CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<60;i++){ t+=100; m.update(); }
    const bool full = probe < DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET-20;
    if(full) CHECK(HEATERON);                                   // full power that far under the setpoint
    pressStart(m);
    bool pumpAlways=true, heaterSeen=false;
    for(int i=0;i<50;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.05f; m.update(); pumpAlways=pumpAlways&&PUMPON&&pins[PIN_VALVE_RELAY]==1; heaterSeen=heaterSeen||HEATERON; }
    CHECK(m.snapshot().state==EXTRACTION_RUNNING && pumpAlways);     // the pump and the valve follow the extraction at any temperature
    if(full) CHECK(heaterSeen);
    extractionOf(m).stop(EXTRACTION_FINISHED);
  }
  printf("cold boiler: ok\n");
}
// The steam switch moved (closed = steam: the pin goes low) and held until it counts
static void moveSteamSwitch(CoffeeMachine&m,bool closed){ pins[PIN_STEAM_SWITCH]=closed?0:1; m.update(); t+=100; m.update(); }
static void steamOn(CoffeeMachine&m){ moveSteamSwitch(m,true); }
static void steamOff(CoffeeMachine&m){ moveSteamSwitch(m,false); }
// The steaming mode (steam switch): the heater alone at SteamingTemp, no extraction, the temperature alone on the screen
static std::string lastSteam(){ std::string r; for(auto&c:calls) if(c.rfind("steam(",0)==0) r=c; return r; }
static void steaming(){
  blankSettings();
  CHECK(SettingsStore().load().steamingTemperature==DEFAULT_STEAMING_TEMPERATURE && DEFAULT_STEAMING_TEMPERATURE==135);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1;
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++){ t+=20; m.update(); }
  CHECK(!m.snapshot().steaming && heaterSetpoint(m)==DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET);
  // the switch closed enters it: the screen is cleared, the heater regulates SteamingTemp, BrewingTemp stays
  calls.clear(); steamOn(m);
  CHECK(m.snapshot().steaming && screenOf(m).steaming() && has("clearscreen(0,0,0,0)") && has("steamicon(0,0,0,0)") && !lastSteam().empty());   // the thermometer stays
  CHECK(fullPowerBelow(heaterOf(m))==STEAM_FULL_POWER_BELOW);   // full power under the setpoint in the steaming mode
  CHECK(heaterSetpoint(m)==135+TEMPERATURE_OFFSET && settings(m).temperature==DEFAULT_TEMPERATURE);
  // no extraction: the start button does nothing (held or not), the pushes of the encoder neither, the pump and the valve stay off
  pushButton(m); CHECK(!m.snapshot().active && !PUMPON && pins[PIN_VALVE_RELAY]==0); releaseButton(m);
  pushSelect(m,PUSH_SHORT); pushSelect(m,PUSH_DOUBLE); t+=100; m.update();
  CHECK(activeParameter(m)==PARAMETER_TEMPERATURE && !extractionOf(m).isActive());
  // the flow is not read: water that "flows" starts nothing, and no volume is drawn
  calls.clear(); for(int i=0;i<20;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.5f; m.update(); }
  CHECK(!m.snapshot().active && !has("vol(0,1,0,1)") && !PUMPON);
  for(auto&c:calls) CHECK(c.rfind("vol(",0)!=0 && c.rfind("dur(",0)!=0 && c.rfind("drop(",0)!=0 && c.rfind("temp(",0)!=0);
  // the encoder sets SteamingTemp: shown at once, saved, applied to the heater; BrewingTemp is not touched
  calls.clear(); { const int ops=EEPROM.blockOps; turnActive(m,5); t+=100; m.update();
  CHECK(lastSteam()=="steam(140,0,0,0)" && heaterSetpoint(m)==140+TEMPERATURE_OFFSET && EEPROM.blockOps==ops);   // applied at once, not written yet
  turnActive(m,1); step(m,100); turnActive(m,-1); step(m,100); turnActive(m,1); step(m,100); CHECK(EEPROM.blockOps==ops);   // a series of detents
  turnActive(m,-1); settle(m); CHECK(EEPROM.blockOps==ops+1); for(int i=0;i<50;i++) step(m,20); CHECK(EEPROM.blockOps==ops+1); }   // one write after the delay
  CHECK(SettingsStore().load().steamingTemperature==140 && SettingsStore().load().temperature==DEFAULT_TEMPERATURE);
  CHECK(heaterSetpoint(m)==140+TEMPERATURE_OFFSET);
  // after STEAM_SETPOINT_SHOW_MS the measured temperature is shown again
  turnActive(m,1); turnActive(m,-1); step(m,100);   // (the setpoint is shown now)
  calls.clear(); for(int i=0;i<(int)(STEAM_SETPOINT_SHOW_MS/100)+15;i++){ t+=100; m.update(); }
  CHECK(!lastSteam().empty() && lastSteam()!="steam(140,0,0,0)");
  probeAt(140); step(m,1500);   // the boiler is hot from the steam (the probe answers after a while)
  // the switch opened leaves it: the brewing setpoint (BrewingTemp), and the boiler is cooled down at once (the probe is at 140: far above the
  // brewing setpoint): the valve open, the pump in pulses, no extraction. The steaming screen stays
  calls.clear(); steamOff(m);
  CHECK(!m.snapshot().steaming && !screenOf(m).steaming() && screenOf(m).coolingDown() && !has("clearscreen(0,0,0,0)"));
  CHECK(fullPowerBelow(heaterOf(m))==0.0 && heaterSetpoint(m)==DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET);
  CHECK(cooldownRunning(m) && PUMPON && pins[PIN_VALVE_RELAY]==1 && !extractionOf(m).isActive());
  { const int ops=EEPROM.blockOps;
    for(int i=0;i<(int)(COOLDOWN_FIRST_PULSE_MS/100)+5;i++){ t+=100; flowOf(m).in+=0.5f; m.update(); }   // the first (long) pulse is over: the pump rests, the valve stays open
    CHECK(m.snapshot().cooldown && !PUMPON && pins[PIN_VALVE_RELAY]==1);
    for(int i=0;i<(int)(COOLDOWN_REST_MS/100)+5;i++){ t+=100; m.update(); }                      // the rest is over: the second pulse
    CHECK(m.snapshot().cooldown && PUMPON && pins[PIN_VALVE_RELAY]==1 && EEPROM.blockOps==ops);   // nothing is written meanwhile
    // the heater does not take the water that goes through for flow to heat: the probe is far above the setpoint.
    // The model of the boiler is told of it all the same (netFlowMlPerSec()): the cold water changes what is needed afterwards
    CHECK(extractionOf(m).inflowMlPerSec()==0.0f && !HEATERON);
    flowOf(m).rate=300; t+=300; m.update(); t+=300; m.update(); CHECK(extractionOf(m).netFlowMlPerSec()==5.0f && heaterModelFlow(m)>2.0f && !HEATERON); flowOf(m).rate=0;
    // nothing to set on the cooldown screen: the turns and the double push are ignored
    turnActive(m,5); pushSelect(m,PUSH_DOUBLE); t+=100; m.update();
    CHECK(settings(m).temperature==DEFAULT_TEMPERATURE && settings(m).steamingTemperature==140 && screenOf(m).coolingDown());
    // the probe is back near the setpoint: the last step (the pump on, the valve CLOSED: the water goes out through the OPV and the Out
    // sensor), the cooldown screen stays; then done, the pump and the valve are off, the real screen in full with the volume selected
    probeAt(DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET+1);
    for(int i=0;i<300 && pins[PIN_VALVE_RELAY]==1;i++){ t+=100; if(PUMPON) flowOf(m).in+=0.5f; m.update(); }
    CHECK(m.snapshot().cooldown && PUMPON && pins[PIN_VALVE_RELAY]==0 && screenOf(m).coolingDown() && !extractionOf(m).isActive());
    for(int i=0;i<(int)(COOLDOWN_RINSE_MS/100)-20;i++){ t+=100; flowOf(m).in+=0.5f; m.update(); }
    CHECK(m.snapshot().cooldown && PUMPON && pins[PIN_VALVE_RELAY]==0);
    calls.clear(); for(int i=0;i<300 && m.snapshot().cooldown;i++){ t+=100; if(PUMPON) flowOf(m).in+=0.5f; m.update(); }
    CHECK(!m.snapshot().cooldown && cooldownEnd(m)==COOLDOWN_DONE && !PUMPON && pins[PIN_VALVE_RELAY]==0 && !extractionOf(m).isActive());
    t+=100; m.update();
    CHECK(!screenOf(m).coolingDown() && has("clearscreen(0,0,0,0)") && activeParameter(m)==PARAMETER_VOLUME && !extractionOf(m).hasNoWaterError());
    { bool temp=false; for(auto&c:calls) temp|=c.rfind("temp(",0)==0||c.rfind("temperr(",0)==0;
      CHECK(has("icons(0,0,0,0)") && has("vol(40,1,0,1)") && has("dur(0,0,0,1)") && temp); }
  }
  // the tank runs dry during the cooldown (a later pulse gives no water): it stops, the brewing screen comes back with the no-water error
  probeAt(140); step(m,1500);
  steamOn(m); steamOff(m); CHECK(m.snapshot().cooldown);
  for(int i=0;i<(int)(COOLDOWN_FIRST_PULSE_MS/100)+5;i++){ t+=100; flowOf(m).in+=0.5f; m.update(); }   // the first pulse has water
  for(int i=0;i<(int)((COOLDOWN_REST_MS+COOLDOWN_NO_FLOW_MS)/100)+5 && m.snapshot().cooldown;i++){ t+=100; m.update(); }   // the second has none
  CHECK(!m.snapshot().cooldown && cooldownEnd(m)==COOLDOWN_NO_WATER && !PUMPON && pins[PIN_VALVE_RELAY]==0);
  CHECK(dropBlinking(screenOf(m)));   // the drop blinks from the pass that found the error (ScreenFeed, from the snapshot)
  t+=100; m.update(); CHECK(!screenOf(m).coolingDown() && extractionOf(m).hasNoWaterError());
  pushButton(m); releaseButton(m); CHECK(!m.snapshot().noWaterError && !m.snapshot().active);   // the start button clears it
  probeAt(DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET);
  // already cool when the mode is left (short steaming): no pulse, only the last step (the valve stays closed)
  for(int i=0;i<100;i++) step(m,100);
  steamOn(m); CHECK(m.snapshot().steaming);
  steamOff(m); CHECK(!m.snapshot().steaming && m.snapshot().cooldown && PUMPON && pins[PIN_VALVE_RELAY]==0);
  // the heater stays off for the whole cooldown, even with the probe under the brewing setpoint (asked by the user 2026-12-05), then heats again
  probeAt(DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET-30);   // far enough under it for full power
  { bool heated=false; for(int i=0;i<(int)(COOLDOWN_RINSE_MS/100)+10;i++){ t+=100; flowOf(m).in+=0.5f; m.update(); heated=heated||(m.snapshot().cooldown && HEATERON); }
    CHECK(!heated); }
  CHECK(!m.snapshot().cooldown && cooldownEnd(m)==COOLDOWN_DONE && !PUMPON && pins[PIN_VALVE_RELAY]==0);
  { bool heated=false; for(int i=0;i<30;i++){ t+=100; m.update(); heated=heated||HEATERON; } CHECK(heated); }
  probeAt(DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET);
  // a push of the start button during the cooldown stops it and starts nothing
  probeAt(140); for(int i=0;i<100;i++) step(m,100);
  steamOn(m); steamOff(m); for(int i=0;i<30;i++){ t+=100; flowOf(m).in+=0.5f; m.update(); } CHECK(!m.snapshot().steaming && m.snapshot().cooldown);
  pushButton(m); CHECK(!screenOf(m).coolingDown() && !cooldownRunning(m) && cooldownEnd(m)==COOLDOWN_STOPPED && !PUMPON && pins[PIN_VALVE_RELAY]==0 && !extractionOf(m).isActive()); releaseButton(m);
  CHECK(!m.snapshot().active && !PUMPON);
  // entering the steaming mode again during the cooldown stops it
  steamOn(m); steamOff(m); CHECK(!m.snapshot().steaming && m.snapshot().cooldown);
  steamOn(m); CHECK(m.snapshot().steaming && !m.snapshot().cooldown && !PUMPON && pins[PIN_VALVE_RELAY]==0);
  // leaving it and pushing the start button at once: the cooldown stops, then an extraction starts
  steamOff(m); pushButton(m); releaseButton(m); CHECK(!m.snapshot().steaming && !m.snapshot().cooldown && !PUMPON);
  probeAt(DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET);
  // an extraction works again, and the long push of the select button does nothing to the extraction
  pushButton(m); CHECK(m.snapshot().active && PUMPON); releaseButton(m);
  pushSelect(m,PUSH_LONG); t+=100; m.update(); CHECK(!m.snapshot().steaming && m.snapshot().active);
  pushButton(m); releaseButton(m);
  // SteamingTemp is remembered at the next start
  { pins[PIN_STEAM_SWITCH]=1; CoffeeMachine m2; t=1000; m2.begin(); steamOn(m2); CHECK(heaterSetpoint(m2)==140+TEMPERATURE_OFFSET); }
  printf("steaming: ok\n");
}
// The steaming mode left alone STEAM_TIMEOUT_MINUTES: back to the brewing through the cooldown, as when the switch is opened; an action restarts the time
static void steamTimeout(){
  blankSettings();
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1;
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++){ t+=20; m.update(); }
  steamOn(m); CHECK(m.snapshot().steaming);
  bool pump=false;
  for(unsigned long s=0;s<STEAM_TIMEOUT_MINUTES*60UL/2;s++){ t+=1000; m.update(); pump|=PUMPON; }
  pushButton(m); releaseButton(m);                                     // an action: the time starts again
  for(unsigned long s=0;s<STEAM_TIMEOUT_MINUTES*60UL-5;s++){ t+=1000; m.update(); pump|=PUMPON; }
  CHECK(m.snapshot().steaming && !pump);
  probeAt(140);   // the boiler is at the steaming temperature
  for(int s=0;s<10 && !pump;s++){ t+=1000; m.update(); pump|=PUMPON; }
  CHECK(!m.snapshot().steaming && !screenOf(m).steaming() && screenOf(m).coolingDown() && cooldownRunning(m) && pump && pins[PIN_VALVE_RELAY]==1 && !isStandby(m));
  CHECK(heaterSetpoint(m)==DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET && fullPowerBelow(heaterOf(m))==0.0);
  probeAt(DEFAULT_TEMPERATURE+TEMPERATURE_OFFSET);   // cool: the cooldown ends, the brewing screen comes back
  for(int s=0;s<60 && cooldownRunning(m);s++){ t+=1000; if(PUMPON) flowOf(m).in+=5.0f; m.update(); }
  t+=100; m.update();
  CHECK(!m.snapshot().cooldown && cooldownEnd(m)==COOLDOWN_DONE && !PUMPON && !screenOf(m).coolingDown() && !isSteaming(m));
  // the switch is still closed: the mode does not come back by itself, opening it does nothing, closing it again enters the mode
  for(int s=0;s<30;s++){ t+=1000; m.update(); }  CHECK(!m.snapshot().steaming);
  steamOff(m); CHECK(!m.snapshot().steaming && !m.snapshot().cooldown && !PUMPON);
  steamOn(m); CHECK(m.snapshot().steaming);
  // a standby shorter than the timeout comes first, in the steaming mode; the timeout then wakes the machine for its cooldown: the pump
  // never runs behind the welcome picture or a dark screen, and the start button stops it
  mutableInForce(m).standbyMinutes=3; pushButton(m); releaseButton(m);
  pump=false;
  for(int s=0;s<3*60+10;s++){ t+=1000; m.update(); pump|=PUMPON; }
  CHECK(m.snapshot().standby && m.snapshot().steaming && !pump);
  for(int s=0;s<2*60 && !pump;s++){ t+=1000; m.update(); pump|=PUMPON; }
  CHECK(pump && !m.snapshot().steaming && m.snapshot().cooldown && !m.snapshot().standby && screenOf(m).coolingDown());
  pushButton(m); releaseButton(m); CHECK(!m.snapshot().cooldown && !PUMPON);
  printf("steam timeout: ok\n");
}
// The steaming mode times out in the middle of a pass whose clock moves, as the real one does: the standby, judged later in that pass with the
// `now` of its start, must not see an activity of the future (it would come at once, the pump running behind the welcome picture)
static void steamTimeoutMovingClock(){
  for(bool emptyTank : {false, true}){
    blankSettings();
    pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93);
    stubWaterSensor=StubWaterSensor(); stubWaterSensor.present=emptyTank;
    CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<4000;i++){ t+=5; m.update(); }
    steamOn(m); CHECK(m.snapshot().steaming);
    probeAt(140);
    if(emptyTank){ stubWaterSensor.micrometres=250000; for(int i=0;i<4000;i++){ t+=5; m.update(); }  CHECK(m.snapshot().tankEmpty && m.snapshot().steaming); }

    stubMillisStep=1;   // every reading of the clock is 1 ms later than the one before
    for(unsigned long i=0;i<STEAM_TIMEOUT_MINUTES*600UL+100 && m.snapshot().steaming;i++){ t+=100; m.update(); }
    CHECK(!m.snapshot().steaming && !m.snapshot().standby);                // the very pass of the timeout
    CHECK(m.snapshot().cooldown==!emptyTank && PUMPON==!emptyTank);
    for(int i=0;i<20;i++){ t+=100; m.update(); CHECK(!m.snapshot().standby); }
    stubMillisStep=0; t=(t+9)/10*10;

    if(!emptyTank){ CHECK(m.snapshot().cooldown && PUMPON); pushButton(m); CHECK(!m.snapshot().cooldown && !PUMPON); releaseButton(m); }   // the FIRST push stops the pump
  }
  stubWaterSensor=StubWaterSensor(); probeAt(93); pins[PIN_STEAM_SWITCH]=1;
  printf("steam timeout, moving clock: ok\n");
}
// The moves of the steam switch (the rest of the mode is in steaming() and steamTimeout())
static void steamSwitch(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1;
  // closed at power-up: nothing, until it is opened and closed again
  { pins[PIN_STEAM_SWITCH]=0; CoffeeMachine h; t=1000; h.begin(); for(int i=0;i<50;i++){ t+=20; h.update(); }  CHECK(!h.snapshot().steaming);
    steamOff(h); CHECK(!h.snapshot().steaming && !h.snapshot().cooldown); steamOn(h); CHECK(h.snapshot().steaming); }
  pins[PIN_STEAM_SWITCH]=1;
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++){ t+=20; m.update(); }
  // a bounce shorter than the debounce does not count, and the double push of the select button warms the cup, it does not steam
  pins[PIN_STEAM_SWITCH]=0; m.update(); t+=10; m.update(); pins[PIN_STEAM_SWITCH]=1; for(int i=0;i<5;i++){ t+=20; m.update(); }
  CHECK(!m.snapshot().steaming);
  pushSelect(m,PUSH_DOUBLE); t+=100; m.update(); CHECK(!m.snapshot().steaming && extractionOf(m).isWarming());
  pressStart(m); t+=100; m.update(); CHECK(!m.snapshot().active);
  // closed during an extraction: it goes on; the mode starts once it is over and the water after the stop is counted (journalled)
  Journal j; JournalEntry e; memset(EEPROM.mem+24,0xFF,sizeof(EEPROM.mem)-24);
  pressStart(m); unsigned long t0=t;
  for(int i=0;i<20;i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; m.update(); }
  steamOn(m); CHECK(!m.snapshot().steaming && m.snapshot().active && PUMPON);
  for(int i=0;i<600 && m.snapshot().active;i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; m.update(); }
  CHECK(!m.snapshot().active && !m.snapshot().steaming);                     // the pump just stopped: not yet
  for(int i=0;i<60;i++){ t+=100; m.update(); }
  CHECK(m.snapshot().steaming && j.read(0,e) && e.reason==END_TARGET);
  steamOff(m); CHECK(!m.snapshot().steaming);
  pushButton(m); releaseButton(m);                                      // (stops the cooldown)
  // closed then opened during an extraction: nothing happens at its end, no cooldown
  pushButton(m); releaseButton(m); CHECK(m.snapshot().active);
  steamOn(m); steamOff(m); CHECK(m.snapshot().active && !m.snapshot().cooldown);
  pushButton(m); releaseButton(m); for(int i=0;i<60;i++){ t+=100; m.update(); }
  CHECK(!m.snapshot().active && !m.snapshot().steaming && !m.snapshot().cooldown);
  // standby: closing the switch wakes the machine and enters the mode
  for(int i=0;i<STANDBY_MINUTES*60+40;i++){ t+=1000; m.update(); }  CHECK(m.snapshot().standby);
  steamOn(m); CHECK(!m.snapshot().standby && m.snapshot().steaming);
  // opening it in standby (after the timeout, the switch left closed) only wakes the machine
  for(int i=0;i<(STEAM_TIMEOUT_MINUTES+STANDBY_MINUTES)*60+200;i++){ t+=1000; if(PUMPON) flowOf(m).in+=5.0f; m.update(); }
  CHECK(!m.snapshot().steaming && m.snapshot().standby);
  steamOff(m); CHECK(!m.snapshot().standby && !m.snapshot().steaming && !m.snapshot().cooldown && !PUMPON);
  printf("steam switch: ok\n");
}
// The steam switch closed during an extraction whose dimmer goes silent: the end is found after the step of the extraction, in the pass
// that could start the steaming mode at once. The line of the journal comes first (it waited for the end of the mode, a power cut lost
// it), written while the boiler heats, and the curve stops with the extraction.
static void dimmerFaultThenSteam(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; stubDimmer=StubDimmer();
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
  pressStart(m); for(int i=0;i<20;i++){ flowOf(m).in+=0.3f; step(m,100); }
  steamOn(m); CHECK(m.snapshot().active && PUMPON && !isSteaming(m));

  stubDimmer.present=false; int writesWithPump=0;
  for(int i=0;i<60 && !isSteaming(m);i++){
    const int ops=EEPROM.blockOps; const bool pump=PUMPON;
    flowOf(m).in+=0.3f; step(m,100);
    if(pump && EEPROM.blockOps!=ops) writesWithPump++;
  }
  CHECK(isSteaming(m) && !PUMPON && writesWithPump==0);   // the mode still starts by itself
  CHECK(!journalOf(m).waiting() && extractionOf(m).endReason()==END_DIMMER);
  const int samples=journalOf(m).pressureCurve().count;

  for(int i=0;i<50;i++) step(m,100);
  Journal j; JournalEntry e;
  CHECK(isSteaming(m) && j.read(0,e) && e.reason==END_DIMMER && e.phase==EXTRACTION_RUNNING);   // in the flash, in the steaming mode
  for(int i=0;i<600;i++) step(m,100);
  stubDimmer=StubDimmer(); steamOff(m); for(int i=0;i<10;i++) step(m,100);
  uint8_t curve[CURVE_BYTES]; uint16_t kept=0;
  CHECK(j.read(0,e) && !j.read(1,e) && journalOf(m).pressureCurve().count==samples);
  CHECK(j.read(0,e) && j.readCurve(e.sequence,curve,kept) && kept==samples && samples<=(int)(e.duration*1000/CURVE_SAMPLE_MS)+2);
  pressStart(m); step(m,20);   // (the cooldown stops)
  printf("dimmer fault, then the steaming mode: ok\n");
}
// The dimmer goes silent during an extraction: its line is made in the next pass, after the gestures. A push of the select button that
// comes in between does not replace the line: the warm up is refused in that pass, the flush clears nothing of the extraction.
static void dimmerFaultThenWater(PushEvent push){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; stubDimmer=StubDimmer();
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
  pressStart(m); for(int i=0;i<100;i++){ flowOf(m).in+=0.3f; step(m,100); }

  stubDimmer.present=false; for(int i=0;i<60 && extractionOf(m).isActive();i++){ flowOf(m).in+=0.3f; step(m,100); }
  CHECK(!PUMPON && journalOf(m).waiting() && extractionOf(m).endReason()==END_DIMMER);
  const int seconds=extractionOf(m).durationSeconds();

  pushSelect(m,push); CHECK(PUMPON==(push==PUSH_SHORT));
  for(int i=0;i<100;i++) step(m,100);
  Journal j; JournalEntry e, none;
  CHECK(j.read(0,e) && !j.read(1,none) && e.reason==END_DIMMER && e.phase==EXTRACTION_RUNNING && e.duration==seconds && seconds>=10);
  printf("dimmer fault, then a push: line %d s, phase %d\n",e.duration,e.phase);
  stubDimmer=StubDimmer();
}
// The curve ends with its line: what is recorded later is not in it. The line is told, the curve waits for its writes; the next start ends
// them before the buffer is used again.
static void curveEndsWithItsLine(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  ExtractionJournal j; uint32_t now=0; static uint8_t flows[CURVE_BYTES]; uint16_t kept=0; JournalEntry e;
  const auto record=[&](int samples){ for(int i=0;i<samples;i++){ now+=CURVE_SAMPLE_MS; j.record(now,true,40.0f,0.0f,nullptr,nullptr,0,nullptr,nullptr,10); } };
  const auto extraction=[&](int samples){ j.prepare(); j.start(now,93); record(samples);
    JournalEntry line={}; line.reason=END_USER; j.capture(line); record(30); j.write(); };

  extraction(60); CHECK(j.takeChanged() && !j.takeChanged() && j.curvePending());
  for(int i=0;i<8 && j.curvePending();i++) j.stepCurve();
  CHECK(!j.curvePending() && j.journal().read(0,e) && j.journal().readCurve(e.sequence,flows,kept) && kept==60);

  extraction(40); CHECK(j.curvePending()); j.prepare();
  CHECK(!j.curvePending() && j.journal().read(0,e) && j.journal().readCurve(e.sequence,flows,kept) && kept==40);
  printf("the curve ends with its line: ok\n");
}
// The journal of the last extractions: how each AUTO one ended and the volumes it counted (see Journal.h)
static void journal(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  Journal j; JournalEntry e;
  CoffeeMachine m; t=1000; m.begin();
  CHECK(!j.read(0,e));                                                 // nothing yet
  // 1. AUTO to the target: written when the water after the stop is counted (not before), once
  pressStart(m); unsigned long t0=t;
  for(int i=0;i<600 && extractionOf(m).isActive();i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; flowOf(m).out=0; m.update(); }
  CHECK(!j.read(0,e));                                                 // the pump just stopped: the water that comes after is being counted
  for(int i=0;i<40;i++){ t+=100; m.update(); }
  CHECK(j.read(0,e) && e.reason==END_TARGET && e.phase==EXTRACTION_RUNNING && e.sequence==0);
  CHECK(e.target==profileVolumeMl() && e.preinfusion==0 && e.wait==0 && e.duration>=(profileVolumeMl()+DEFAULT_LOSS_ML)/3-2 && e.duration<=(profileVolumeMl()+DEFAULT_LOSS_ML)/3+2 && e.outTenths==0 && e.loss==(uint8_t)(DEFAULT_LOSS_ML+0.5f));
  CHECK(e.cupTenths>=(profileVolumeMl()-1)*10 && e.cupTenths<=(profileVolumeMl()+2)*10 && e.cupTenths==extractionOf(m).volumeTenths() && e.delay100>0 && e.tempStart>=85 && e.tempStart<=90 && e.tempEnd>=85 && e.tempEnd<=90);
  { const float cup=(e.inTenths-e.outTenths)/10.0f-e.loss, kept=e.cupTenths/10.0f; CHECK(cup>kept-1.0f && cup<kept+1.0f); }   // the volumes add up: cup = In - Out - loss
  CHECK(fabsf(extractionOf(m).netVolumeMl()-extractionOf(m).loss()-e.cupTenths/10.0f)<=0.051f);   // to the NEAREST tenth: nothing cut
  CHECK(!j.read(1,e));
  for(int i=0;i<50;i++){ t+=100; m.update(); } CHECK(!j.read(1,e));    // written once
  // the curve of the flow In and Out of that extraction: in the curve ring, with the sequence of its entry; it adds up to the volumes
  {
    uint8_t cb[CURVE_BYTES]; uint16_t cn=0; unsigned sumIn=0, sumOut=0; CHECK(j.read(0,e));
    CHECK(e.pressure);   // the transducer of the test is read: its curve has the pressure after the In / Out samples
    { bool cw=true, cp=false; CHECK(readCurve(j, e.sequence, cb, cn, &cw, &cp) && cw==e.weighed && cp==e.pressure); }
    CHECK(e.sequence==0 && cn>=(unsigned)(e.duration*1000/CURVE_SAMPLE_MS) && cn<=(unsigned)(e.duration*1000/CURVE_SAMPLE_MS)+10);
    for(unsigned i=0;i<cn;i++){ sumIn+=cb[2*i]; sumOut+=cb[2*i+1]; }
    CHECK(sumIn>=e.inTenths-10 && sumIn<=e.inTenths+10 && sumOut==0);
    CHECK(cb[0]>0 && cb[2*(cn/2)]>0);                                  // the water flows from the start to the middle
    CHECK(!j.readCurve(1,cb,cn));                                       // one curve so far
  }
  // 2. stopped by the start button, in the main phase
  pressStart(m); t0=t;
  for(int i=0;i<15;i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; m.update(); }
  pressStart(m); for(int i=0;i<40;i++){ t+=100; m.update(); }
  CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_RUNNING && e.sequence==1 && e.cupTenths<(profileVolumeMl()-20)*10);
  // 3. no water: the pump runs, nothing counted: paused, no line yet; the start button makes it go on, then the button ends it
  pressStart(m);
  for(int i=0;i<80;i++){ t+=100; m.update(); }
  CHECK(extractionOf(m).paused() && j.read(0,e) && e.sequence==1);
  pressStart(m); CHECK(!extractionOf(m).paused() && PUMPON);
  t0=t; for(int i=0;i<15;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.3f; m.update(); }
  pressStart(m); for(int i=0;i<40;i++){ t+=100; m.update(); }
  CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_RUNNING && e.sequence==2 && e.duration<=8);   // the pause is not in it
  // 4. MANUAL: not in the journal (only the AUTO extractions are kept)
  editor(m).setProfile(profileIndexOfSlot(2)); pressStart(m); t0=t;
  for(int i=0;i<30;i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; flowOf(m).out=(t-t0)*0.001f; m.update(); }
  pressStart(m); for(int i=0;i<60;i++){ t+=100; m.update(); }
  CHECK(j.read(0,e) && e.reason==END_USER && e.sequence==2 && !j.read(3,e));
  editor(m).setProfile(profileIndexOfSlot(0));
  // 5. the maximum duration: the water trickles, the target is never reached
  pressStart(m); t0=t;
  for(int i=0;i<1400 && extractionOf(m).state()!=EXTRACTION_ERROR;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.05f; m.update(); }
  CHECK(m.snapshot().state==EXTRACTION_ERROR && j.read(0,e) && e.reason==END_MAX_TIME && e.sequence==3 && e.duration>=DURATION_MAX && e.duration<=DURATION_MAX+2);
  // the order and the count: the last one first, four in all
  CHECK(j.read(1,e) && e.reason==END_USER && e.sequence==2 && j.read(3,e) && e.reason==END_TARGET && !j.read(4,e));
  // 6. with a pre-infusion (10 ml, 3 s of wait): the extractions that end in the pre-infusion or in its wait are kept too, with the phase
  setDraft(m,&Settings::preinfusion,10); setDraft(m,&Settings::preinfusionWait,3);
  pressStart(m); for(int i=0;i<10;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.3f; m.update(); }
  CHECK(m.snapshot().state==EXTRACTION_PREINFUSION);
  pressStart(m); for(int i=0;i<40;i++){ t+=100; m.update(); }   // stopped in the pre-infusion
  CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_PREINFUSION && e.preinfusion==10 && e.wait==3 && e.sequence==4 && j.read(4,e) && !j.read(5,e));
  pressStart(m);
  for(int i=0;i<100 && extractionOf(m).state()!=EXTRACTION_PREINFUSION_WAIT;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.3f; m.update(); }
  CHECK(m.snapshot().state==EXTRACTION_PREINFUSION_WAIT);
  for(int i=0;i<10;i++){ t+=100; m.update(); }
  pressStart(m); for(int i=0;i<40;i++){ t+=100; m.update(); }   // stopped in the wait
  CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_PREINFUSION_WAIT && e.sequence==5 && j.read(5,e) && !j.read(6,e));
  pressStart(m);
  for(int i=0;i<200 && extractionOf(m).state()!=EXTRACTION_RUNNING;i++){ t+=100; if(extractionOf(m).state()==EXTRACTION_PREINFUSION) flowOf(m).in=flowOf(m).in+0.3f; m.update(); }
  CHECK(m.snapshot().state==EXTRACTION_RUNNING);
  for(int i=0;i<10;i++){ t+=100; flowOf(m).in=flowOf(m).in+0.3f; m.update(); }
  pressStart(m); for(int i=0;i<40;i++){ t+=100; m.update(); }   // stopped in the main phase
  CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_RUNNING && e.preinfusion==10 && e.sequence==6 && j.read(6,e) && !j.read(7,e));
  // 7. the ring keeps the last JOURNAL_COUNT (49): more extractions (quick ones) than it holds, the oldest ones go
  for(int n=0;n<110;n++){
    pressStart(m); for(int i=0;i<15;i++){ t+=100; m.update(); }
    pressStart(m); for(int i=0;i<30;i++){ t+=100; m.update(); }   // stopped in the pre-infusion
  }
  CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_PREINFUSION && e.sequence==(uint8_t)(6+110) && j.read(JOURNAL_COUNT-1,e) && !j.read(JOURNAL_COUNT,e));
  CHECK(j.read(JOURNAL_COUNT-1,e) && e.phase==EXTRACTION_PREINFUSION);   // the first ones are gone: the oldest is one of the last quick ones
  printf("journal: ok\n");
}
// The data flash is written outside of the extraction: a block operation takes the loop for some milliseconds and the stop of the pump
// must never wait for it (CoffeeMachine::flashQuiet(): not while an extraction, a flush or a warm up runs). What is due waits, and is written afterwards: the journal, the stop delay, the settings, the curve.
static void flashOutsideExtraction(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  CoffeeMachine m; t=1000; m.begin(); Journal j; JournalEntry e;
  int bad=0;   // block operations seen while the pump runs or a phase is timed
  auto pass=[&](unsigned long dt){ t+=dt; const int before=EEPROM.blockOps; m.update();
    if(EEPROM.blockOps!=before && m.snapshot().active) bad++;
    if(EEPROM.blockOps>before+1) bad++; };   // and one block operation per pass at most
  adjustParameter(m,2);
  int ops=EEPROM.blockOps; pressStart(m);
  CHECK(EEPROM.blockOps==ops+1 && extractionOf(m).isActive() && !PUMPON==false);       // what was set is written before the pump starts
  ops=EEPROM.blockOps; unsigned long t0=t; int last=ops;
  for(int i=0;i<600 && extractionOf(m).isActive();i++){
    last=EEPROM.blockOps;
    flowOf(m).in=(t+100-t0)*0.003f; pass(100);
    if(i==50){ setDraft(m,&Settings::temperature,settings(m).temperature+1); saveDraft(m); }                // a change during the extraction (not the user's way, but it can be pending)
    if(i==60){ setStopDelayPending(m); Serial.out.clear(); Serial.in="s\n"; }               // the phone lists the settings, a learned delay waits
    if(i==61) CHECK(Serial.out.find("\nSET flowstop ")!=std::string::npos);                    // listed (from where it waits), not written
  }
  CHECK(m.snapshot().state==EXTRACTION_FINISHED && bad==0 && last==ops);   // nothing written from the start of the pump to its stop (the pass that ends it may write)
  for(int i=0;i<40;i++) pass(100);                                                      // the extraction is over: the pump is off
  CHECK(bad==0 && j.read(0,e) && e.sequence==0 && EEPROM.blockOps>ops);                // the entry, the stop delay, the settings, the curve
  { const int16_t temp=SettingsStore().load().temperature; CHECK(temp==DEFAULT_TEMPERATURE+1); }
  pushSelect(m,PUSH_SHORT); CHECK(extractionOf(m).state()==EXTRACTION_FLUSHING && PUMPON);
  ops=EEPROM.blockOps;
  setDraft(m,&Settings::temperature,settings(m).temperature+1); saveDraft(m);
  for(int i=0;i<30 && extractionOf(m).isActive();i++) pass(100);                          // the flush runs: nothing is written, even long after the delay
  CHECK(m.snapshot().active==false || bad==0);
  for(int i=0;i<60;i++) pass(100);
  CHECK(bad==0 && EEPROM.blockOps==ops+1 && !m.snapshot().active);                 // the change waited for the end of the flush: one block operation
  { const int16_t temp=SettingsStore().load().temperature; CHECK(temp==DEFAULT_TEMPERATURE+2); }
  // a pump that is stopped by the user at once: the settings changed before the push are written first (before the pump), never after
  ops=EEPROM.blockOps; adjustParameter(m,1); pressStart(m); CHECK(EEPROM.blockOps==ops+1);
  for(int i=0;i<10;i++){ flowOf(m).in=flowOf(m).in+0.3f; pass(100); }
  pressStart(m); for(int i=0;i<100;i++) pass(100);
  CHECK(bad==0);
  printf("flash outside the extraction: ok\n");
}
// The flow sensors are read once per pass, in every mode: the sensor corrects In with the time since its last update, and a mode that
// skipped it (the steaming mode did) gave the cooldown that follows minutes of that correction at once, water that never flowed.
static void flowSensorEveryPass(){
  blankSettings(); CoffeeMachine m; t=1000; m.begin();
  auto onePerPass=[&](int passes){ bool ok=true; for(int i=0;i<passes;i++){ const int before=flowOf(m).updates; step(m,20); ok=ok && flowOf(m).updates==before+1; } return ok; };
  CHECK(onePerPass(20));                                                    // at rest
  pressStart(m); CHECK(extractionOf(m).isActive() && onePerPass(20));       // an extraction
  pressStart(m); CHECK(!extractionOf(m).isActive() && onePerPass(20));      // the water after its stop
  forceSteaming(m,true); CHECK(isSteaming(m) && onePerPass(50));            // the steaming mode: no extraction step, the sensor all the same
  forceSteaming(m,false); CHECK(onePerPass(20));
  forceStandby(m); CHECK(isStandby(m) && onePerPass(20));                   // the standby
  printf("flow sensor read once per pass in every mode: ok\n");
}
// The delay of the stop before the target is learned, saved and given back at the next start
static void stopDelay(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,5);
  CoffeeMachine m; t=1000; m.begin();
  CHECK(cupOf(m).stopDelaySeconds()==STOP_DELAY_DEFAULT_S);        // nothing learned yet: the default
  pressStart(m); unsigned long t0=t; bool pumped=false; float tail=0;
  for(int i=0;i<1500;i++){                                               // 5 ml/s of In; 3 ml still come after the pump stops
    t+=10;
    if(extractionOf(m).isActive()){ flowOf(m).in=(t-t0)*0.005f; flowOf(m).rate=300; pumped=true; tail=3.0f; }
    else if(pumped){ flowOf(m).rate=0; float d=tail<0.03f?tail:0.03f; flowOf(m).in+=d; tail-=d; }
    m.update();
  }
  const float learned=cupOf(m).stopDelaySeconds();
  CHECK(learned>STOP_DELAY_DEFAULT_S && learned<STOP_DELAY_DEFAULT_S+0.3f);   // 3 ml at 5 ml/s = 0.6 s: it moved toward it
  { CoffeeMachine m2; t+=1000; m2.begin(); CHECK(cupOf(m2).stopDelaySeconds()==learned); }   // saved, given back at the start
  printf("stop delay: ok\n");
}
// The weights of the scale come on the serial line ("w <grams>", the phone app): the extraction is stopped on the weight, the loss
// of the flow sensors is calibrated by it (no CAL offered), the weight goes into the journal and the delay learned on the scale is
// saved and given back at the next start
// The arc of a weighed extraction: its own circle for the pre-infusion and for the wait, then the weight against the target
static void weighedArc(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,10); SAVE(st,preinfusionWait,4); SAVE(st,volume,20);
  CoffeeMachine m; t=1000; m.begin();
  float cup=0, base=120.0f;   // a cup of 120 g on the scale; the bridge tares it when the machine asks (the line TARE)
  auto weigh=[&](){ if(Serial.out.find("TARE\n")!=std::string::npos){ base=-cup; Serial.out.clear(); }
                    if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",base+cup); Serial.in+=s; } };
  for(int i=0;i<50;i++){ t+=10; weigh(); m.update(); }
  pressStart(m); for(int i=0;i<30;i++){ t+=10; weigh(); m.update(); }   // (the pump is on at once: the tare comes meanwhile)
  CHECK(m.snapshot().active && base+cup==0); const unsigned long t0=t; float in=0;
  int preMax=0, waitStart=-1, waitMax=0, runStart=-1, atHalf=-1;
  for(int i=0;i<4000 && extractionOf(m).isActive();i++){
    t+=10;
    const ExtractionState state=extractionOf(m).state();
    if(state==EXTRACTION_PREINFUSION || state==EXTRACTION_RUNNING){ in+=0.05f; flowOf(m).in=in; flowOf(m).rate=300; }
    else flowOf(m).rate=0;
    if(state==EXTRACTION_RUNNING) cup+=0.02f;
    weigh(); m.update();
    const ExtractionState now=m.snapshot().state; const int arc=arcWanted(screenOf(m));
    if(now==EXTRACTION_PREINFUSION) { if(arc>preMax) preMax=arc; }
    if(now==EXTRACTION_PREINFUSION_WAIT){ if(waitStart<0) waitStart=arc; if(arc>waitMax) waitMax=arc; }
    if(now==EXTRACTION_RUNNING){ if(runStart<0) runStart=arc; if(atHalf<0 && cup>=10.0f) atHalf=arc; }
  }
  (void)t0;
  CHECK(preMax>ARC_SEGMENTS*9/10);                       // the pre-infusion: its circle
  CHECK(waitStart<ARC_SEGMENTS/10 && waitMax>ARC_SEGMENTS*9/10);   // the wait: another one, from the start
  CHECK(runStart<ARC_SEGMENTS/10);                       // the extraction: again from the start...
  CHECK(atHalf-ARC_SEGMENTS/2<=ARC_SEGMENTS/20 && ARC_SEGMENTS/2-atHalf<=ARC_SEGMENTS/20);   // ...half way with half of the target in the cup
  // the pump has stopped before the target: the arc stays and the drops complete it, then it goes
  const int atStop=arcWanted(screenOf(m));
  CHECK(!extractionOf(m).isActive() && atStop>ARC_SEGMENTS/2 && atStop<ARC_SEGMENTS);
  flowOf(m).rate=0;
  for(int i=0;i<200;i++){ t+=10; if(cup<20.5f) cup+=0.02f; weigh(); m.update(); }
  CHECK(m.snapshot().settlePending && arcWanted(screenOf(m))==ARC_SEGMENTS);
  for(int i=0;i<400;i++){ t+=10; weigh(); m.update(); }
  CHECK(!m.snapshot().settlePending && arcWanted(screenOf(m))==0);
  Serial.in.clear();
  printf("weighed arc: ok\n");
}

// The scale goes, or comes, while the result is shown: the target that comes back after it has the unit of the rest at once
// (it was drawn with the one of the result first, seen by the user 2026-12-23)
static void unitAfterResult(bool weighedResult){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  CoffeeMachine m; t=1000; m.begin();
  float cup=0, in=0;
  auto pass=[&](bool scale){ t+=10; if(scale && t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; } m.update(); };
  for(int i=0;i<50;i++) pass(weighedResult);
  pressStart(m);
  for(int i=0;i<6000 && !resultShown(m);i++){
    if(extractionOf(m).isActive()){ in+=0.05f; flowOf(m).in=in; flowOf(m).out=in*0.5f; flowOf(m).rate=300; cup+=0.02f; }
    pass(weighedResult);
  }
  flowOf(m).rate=0;
  CHECK(resultShown(m) && m.snapshot().weighed==weighedResult);
  for(int i=0;i<1500;i++) pass(!weighedResult);
  CHECK(resultShown(m) && m.snapshot().scaleReady!=weighedResult && volumeInGrams(screenOf(m))==weighedResult);
  calls.clear();
  while(resultShown(m)) pass(!weighedResult);
  for(int i=0;i<100;i++) pass(!weighedResult);
  CHECK(volumeInGrams(screenOf(m))!=weighedResult);
  const std::string wrong=weighedResult?",7,":",0,";   // PHASE_TAG_GRAMS, PHASE_TAG_NONE (ml)
  for(auto&c:calls) if(c.find("vol(20,")==0) CHECK(c.find(wrong)==std::string::npos);
}

static void weighed(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  CoffeeMachine m; t=1000; m.begin();
  const float loss=extractionOf(m).loss();
  float cup=0, drip=0, base=120.0f;   // a cup of 120 g on the scale; the bridge tares it when the machine asks (the line TARE)
  auto weigh=[&](){ if(Serial.out.find("TARE\n")!=std::string::npos){ base=-cup; Serial.out.clear(); }
                    if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",base+cup); Serial.in+=s; } };
  CHECK(!volumeInGrams(screenOf(m)));                                       // no scale yet: ml
  for(int i=0;i<50;i++){ t+=10; weigh(); m.update(); }
  CHECK(cupOf(m).scaleReady(t) && volumeInGrams(screenOf(m)));         // the scale is there: the target is in g
  pressStart(m); for(int i=0;i<30;i++){ t+=10; weigh(); m.update(); }   // (the pump is on at once: the tare comes meanwhile)
  CHECK(m.snapshot().active && base+cup==0); unsigned long t0=t; bool pumped=false;
  for(int i=0;i<2500;i++){                                               // 5 ml/s of In, 2 g/s into the cup, 3 g of drops after the stop
    t+=10;
    if(extractionOf(m).isActive()){ flowOf(m).in=(t-t0)*0.005f; flowOf(m).rate=300; cup+=0.02f; pumped=true; drip=3.0f; }
    else if(pumped){ flowOf(m).rate=0; float d=drip<0.04f?drip:0.04f; cup+=d; drip-=d; }
    weigh(); m.update();
  }
  CHECK(m.snapshot().weighed && m.snapshot().state==EXTRACTION_FINISHED);
  CHECK(volumeInGrams(screenOf(m)));                                        // the result is a weight
  { bool drawn=false; for(auto&c:calls) if(c.find("vol(")==0 && c.find(",8,")!=std::string::npos) drawn=true; CHECK(drawn); }   // PHASE_TAG_WEIGHT
  CHECK(std::abs(weightTenthsShown(screenOf(m))-(int)((base+cup)*10.0f+0.5f))<=1);   // the screen is the display of the scale: its weight as it is
  CHECK(extractionOf(m).volumeMl()>=19 && extractionOf(m).volumeMl()<=22);   // the weight in the cup
  CHECK(!editor(m).calibrationAvailable());                               // nothing to enter
  const float measured=extractionOf(m).netVolumeMl()-extractionOf(m).volumeMl();
  const float expected=loss+SCALE_CALIBRATION_GAIN*(measured-loss);
  CHECK(std::fabs(extractionOf(m).loss()-expected)<0.01f);
  { const float saved=SettingsStore().load().loss; CHECK(std::fabs(saved-expected)<0.01f); }   // ADDR_LOSS: written a moment later
  JournalEntry e; CHECK(journalOf(m).journal().read(0,e) && e.cal==extractionOf(m).volumeMl() && e.cupTenths==extractionOf(m).volumeTenths() && fabsf(e.cupTenths/10.0f-cup)<=0.5f);
  const float learned=cupOf(m).scaleStopDelaySeconds();
  CHECK(learned>SCALE_STOP_DELAY_DEFAULT_S);                              // 3 g at 2 g/s = 1.5 s: it moved toward it
  { CoffeeMachine m2; t+=1000; m2.begin(); CHECK(cupOf(m2).scaleStopDelaySeconds()==learned); }
  // the journal knows it was weighed, and its curve has the weight
  { Journal jj; JournalEntry je; uint8_t cb[CURVE_BYTES]; uint16_t cn=0;
    for(int i=0;i<800;i++){ t+=10; weigh(); m.update(); }
    bool cw=false, cp=false;
    CHECK(jj.read(0,je) && je.weighed && readCurve(jj, je.sequence, cb, cn, &cw, &cp) && cn>0 && cw && cp==je.pressure);
    const int pc=cp?cn:0;   // the weight comes after the pressure
    float sum=0; for(int i=0;i<cn;i++) sum+=(int8_t)cb[2*cn+pc+i]/10.0f;
    CHECK(std::fabs(sum-cup)<1.0f); }
  // the scale is switched off while the result is shown: the weight of the coffee stays, still to the tenth
  for(int i=0;i<300;i++){ t+=10; m.update(); }
  CHECK(resultShown(m) && !m.snapshot().scaleShown && volumeInGrams(screenOf(m)) && volumeTagShown(screenOf(m))==PHASE_TAG_WEIGHT && volumeFieldShown(screenOf(m),volumeShown(screenOf(m)))==extractionOf(m).volumeTenths());
  // at rest too; a turn at rest shows the name of the profile for a moment, then the weight comes back
  for(int i=0;i<3500;i++){ t+=10; weigh(); m.update(); }
  CHECK(weightTenthsShown(screenOf(m))!=ScreenController::NO_WEIGHT);
  turnActive(m,1); t+=10; weigh(); m.update();
  CHECK(screenOf(m).profileScreen() && settings(m).profile==1);
  for(int i=0;i<(int)(PROFILE_NAME_SHOW_MS/10)+10;i++){ t+=10; weigh(); m.update(); }
  CHECK(!screenOf(m).profileScreen() && weightTenthsShown(screenOf(m))!=ScreenController::NO_WEIGHT);
  // the target of the settings mode is shown a moment, not the weight
  toggleSettings(m); gotoParam(m,PARAMETER_VOLUME); turnActive(m,1); t+=10; weigh(); m.update();
  CHECK(weightTenthsShown(screenOf(m))==ScreenController::NO_WEIGHT || weightShown(screenOf(m))==false);
  turnActive(m,-1); toggleSettings(m);
  // no weight any more: back to ml once the result is gone
  for(int i=0;i<4000;i++){ t+=10; m.update(); }
  CHECK(!volumeInGrams(screenOf(m)));
  // weighed, with a pause for lack of water: the loss is NOT corrected by the weight (asked by the user 2026-12-06)
  { memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore s3; s3.load(); SAVE(s3,preinfusion,0); SAVE(s3,preinfusionWait,0); SAVE(s3,volume,20);
    CoffeeMachine m3; t+=1000; m3.begin(); drip=0; pumped=false;   // (the cup keeps its weight: a drop would be taken for a removed cup)
    flowOf(m3).in=0; flowOf(m3).out=0; flowOf(m3).rate=0;
    for(int i=0;i<50;i++){ t+=10; weigh(); m3.update(); }
    const float before=m3.snapshot().lossMl;
    pressStart(m3); for(int i=0;i<30;i++){ t+=10; weigh(); m3.update(); }   // (the pump is on at once: the tare comes meanwhile)
    CHECK(m3.snapshot().active);
    for(int i=0;i<(int)(NO_FLOW_TIMEOUT_MS/10)+50;i++){ t+=10; weigh(); m3.update(); }   // the tank is empty
    CHECK(extractionOf(m3).paused());
    pressStart(m3); CHECK(!extractionOf(m3).paused());
    float in=0;
    for(int i=0;i<2500;i++){
      t+=10;
      if(extractionOf(m3).isActive()){ in+=0.05f; flowOf(m3).in=in; flowOf(m3).rate=300; cup+=0.02f; pumped=true; drip=3.0f; }
      else if(pumped){ flowOf(m3).rate=0; float d=drip<0.04f?drip:0.04f; cup+=d; drip-=d; }
      weigh(); m3.update();
    }
    CHECK(m3.snapshot().weighed && extractionOf(m3).endReason()==END_TARGET && extractionOf(m3).degraded());
    CHECK(extractionOf(m3).loss()==before && !editor(m3).calibrationAvailable());
    { JournalEntry je; CHECK(journalOf(m3).journal().read(0,je) && je.cal==0); } }
  Serial.in.clear();
  printf("weighed: ok\n");
}
// Stopped by hand in the wait of the pre-infusion, on the scale, the puck still dripping: the drops after the stop are measured after the
// main phase only, so the weight at the push is not the one of the cup. It corrects no loss and is no CAL of the journal.
static void handStopBeforeMainPhase(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,50); SAVE(st,preinfusionWait,30); SAVE(st,loss,50.0f);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=1000; m.begin();
  float cup=0;
  auto pass=[&](float inMl,float grams){ flowOf(m).in+=inMl; cup+=grams; char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; step(m,100); };
  for(int i=0;i<10;i++) pass(0,0);
  pressStart(m); pass(0,0);
  for(int i=0;i<500 && m.snapshot().state==EXTRACTION_PREINFUSION;i++) pass(0.4f,0.08f);
  for(int i=0;i<20;i++) pass(0,0.08f);
  CHECK(m.snapshot().state==EXTRACTION_PREINFUSION_WAIT && m.snapshot().weighed && cup>=CALIBRATION_MIN_ML);

  pressStart(m); CHECK(!extractionOf(m).settlePending());
  for(int i=0;i<80;i++) pass(0,0.05f);   // 4 g more
  CHECK(!extractionOf(m).calibratable() && inForce(m).loss==50.0f && !calOffered(m));
  { Journal j; JournalEntry e; CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_PREINFUSION_WAIT && e.weighed && e.cal==0); }

  // The next one, stopped by hand in its main phase, corrects the loss as before
  pressStart(m); float drip=3.0f;
  for(int i=0;i<900 && m.snapshot().state!=EXTRACTION_RUNNING;i++) pass(m.snapshot().state==EXTRACTION_PREINFUSION?0.4f:0.0f,0.02f);
  for(int i=0;i<50;i++) pass(0.4f,0.2f);
  pressStart(m); for(int i=0;i<80;i++){ const float d=min(drip,0.2f); pass(0,d); drip-=d; }
  CHECK(extractionOf(m).calibratable() && inForce(m).loss!=50.0f);
  { Journal j; JournalEntry e; CHECK(j.read(0,e) && e.reason==END_USER && e.phase==EXTRACTION_RUNNING && e.cal>0); }
  Serial.in.clear(); Serial.out.clear();
  printf("stop by hand before the main phase: ok\n");
}
// The target reached during the "Auto" pre-infusion (a puck that does not resist) ends the extraction there. With the scale and without:
// no loss corrected, no CAL, no stop delay learned, and the line of the journal says TARGET, ended in the pre-infusion.
static void targetInPreinfusion(){
  for(int weighed=0;weighed<2;weighed++){
    memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load();
    SAVE(st,preinfusion,PREINFUSION_AUTO); SAVE(st,preinfusionWait,5); SAVE(st,loss,10.0f); SAVE(st,volume,40);
    pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; Serial.in.clear(); Serial.out.clear();
    CoffeeMachine m; t=1000; m.begin();
    float cup=0;
    auto pass=[&](float inMl,float grams){ flowOf(m).in+=inMl; flowOf(m).rate=inMl*600; cup+=grams;
      if(weighed){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; } step(m,100); };
    for(int i=0;i<10;i++) pass(0,0);
    pressStart(m); pass(0,0);
    for(int i=0;i<290 && m.snapshot().active;i++) pass(0.4f,0.35f);   // under the 30 s of the timeout
    CHECK(!m.snapshot().active && !PUMPON && pins[PIN_VALVE_RELAY]==0 && m.snapshot().weighed==(weighed==1));
    CHECK(extractionOf(m).endReason()==END_TARGET && extractionOf(m).endPhase()==EXTRACTION_PREINFUSION);

    const float delay=extractionOf(m).weighed()?SCALE_STOP_DELAY_DEFAULT_S:STOP_DELAY_DEFAULT_S;
    for(int i=0;i<80;i++) pass(0,i<20?0.1f:0.0f);   // the last drops
    CHECK(!extractionOf(m).calibratable() && inForce(m).loss==10.0f && !calOffered(m));
    { Journal j; JournalEntry e;
      CHECK(j.read(0,e) && e.reason==END_TARGET && e.phase==EXTRACTION_PREINFUSION && e.cal==0 && wentToItsEnd(e));
      CHECK(e.delay100==(uint8_t)(delay*100+0.5f)); }
  }
  Serial.in.clear(); Serial.out.clear();
  printf("target reached in the pre-infusion: ok\n");
}
// A coffee without the scale whose pressure never holds 1 bar (a puck that does not resist): the cup stays at 0 while it runs, and its
// result is In - Out - loss, on the screen as in the journal; nothing is learned from it. Beside it, 1 bar held late (the count from there)
// and a machine without the transducer (the count since the start, shown all along, and CAL): as before.
static void puckNeverFull(){
  enum { NEVER, LATE, NO_TRANSDUCER };
  for(int kind=NEVER;kind<=NO_TRANSDUCER;kind++){
    memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load();
    SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,loss,20.0f); SAVE(st,volume,36);
    pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; Serial.in.clear(); Serial.out.clear(); stubPressureCount=0;
    CoffeeMachine m; t+=1000; m.begin();
    auto pass=[&](float ml,float bar){ flowOf(m).in+=ml; flowOf(m).rate=ml*3000;
      if(kind==NO_TRANSDUCER) step(m,20); else pressureWindows(m,bar,1); };
    for(int i=0;i<50;i++) pass(0,0.2f);
    pressStart(m); const uint32_t t0=t; uint16_t shownMost=0, atStop=0;
    for(int i=0;i<3000 && (i<5 || m.snapshot().active);i++){
      pass(0.06f,kind==LATE && flowOf(m).in>=30 ? 3.0f : 0.4f);
      if(m.snapshot().active) shownMost=max(shownMost,m.snapshot().volumeTenths); else atStop=m.snapshot().volumeTenths;
    }
    CHECK(!m.snapshot().active && !PUMPON && extractionOf(m).endReason()==END_TARGET && extractionOf(m).endPhase()==EXTRACTION_RUNNING);
    const float waterAtStop=flowOf(m).in, lossUsed=extractionOf(m).loss();
    if(kind==LATE) CHECK(lossUsed>32 && lossUsed<37); else CHECK(lossUsed==20);
    CHECK(fabsf(atStop/10.0f-(waterAtStop-lossUsed))<0.11f && atStop>330 && atStop<=360);   // the value of the formula, from the stop on
    CHECK(kind==NEVER ? shownMost==0 : shownMost>300);
    CHECK(waterAtStop<(kind==LATE ? 75 : 57) && t-t0<30000);                                // the pump stops on the target as before

    for(int i=0;i<400;i++) pass(i<50?0.02f:0,0.2f);   // the last drops: 1 ml
    const uint16_t result=m.snapshot().volumeTenths;
    CHECK(!m.snapshot().settlePending && result>=atStop+9 && result<=atStop+11);
    { Journal j; JournalEntry e; CHECK(j.read(0,e) && e.reason==END_TARGET && e.cupTenths==result && e.cal==0); }

    CHECK(calOffered(m)==(kind!=NEVER) && extractionOf(m).calibratable()==(kind!=NEVER));
    if(kind==NEVER){
      CHECK(cupOf(m).flowStopDelaySeconds()==STOP_DELAY_DEFAULT_S && inForce(m).loss==20);
      Settings s=inForce(m); s.loss=10; controlOf(m).settingsValidated(s);   // another loss, a flush: still nothing
      pushSelect(m,PUSH_SHORT); for(int i=0;i<1000;i++) pass(PUMPON?0.1f:0,0.2f);
      CHECK(!calOffered(m) && !extractionOf(m).calibratable() && m.snapshot().volumeTenths==result);
    } else {
      CHECK(cupOf(m).flowStopDelaySeconds()!=STOP_DELAY_DEFAULT_S);
    }
    printf("1 bar %s: shown up to %.1f, %.1f at the stop, result and journal %.1f ml: ok\n",
           kind==NEVER?"never held":kind==LATE?"held late":"not measured",shownMost/10.0,atStop/10.0,result/10.0);
  }
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0;
}
// Overpressure (PRESSURE_MAX_BAR): whatever runs stops for good, the drop blinks as for the no-water error but the start button does not
// clear it, and it goes to the journal (an AUTO extraction with its own line, anything else with a line of its own)
static void overpressure(){
  // 1. during a flush
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  Journal j; JournalEntry e;
  {
    CoffeeMachine m; t=1000; m.begin();
    startFlush(m); t+=100; flowOf(m).in+=1.0f; m.update(); CHECK(extractionOf(m).isFlush() && PUMPON);
    pressureWindows(m,9.5f,5); CHECK(extractionOf(m).isFlush() && PUMPON);               // high, under the limit: nothing
    pressureWindows(m,12.3f,PRESSURE_MAX_WINDOWS-1); CHECK(PUMPON);                    // not yet
    pressureWindows(m,12.3f,1);
    CHECK(!PUMPON && extractionOf(m).pumpLevel()==0 && extractionOf(m).hasNoWaterError() && extractionOf(m).pressureLocked());
    pressureWindows(m,2.0f,5);                                                         // the pressure falls: still stopped
    pressStart(m); t+=100; m.update(); pressStart(m); t+=100; m.update();
    CHECK(m.snapshot().noWaterError && !m.snapshot().active && !PUMPON);   // the start button neither clears it nor starts
    startFlush(m); startWarm(m); t+=100; m.update(); CHECK(!PUMPON && !m.snapshot().active);
    for(int i=0;i<40;i++){ t+=100; m.update(); }
    CHECK(j.read(0,e) && e.reason==END_OVERPRESSURE && e.phase==EXTRACTION_FLUSHING);
    char line[160]; formatJournalEntry(e,line,sizeof(line)); CHECK(strstr(line,"OVERPRESSURE  ended in FLUSH")!=0);
  }
  // 2. during an AUTO extraction: its own line, with the reason
  {
    CoffeeMachine m; t+=1000; m.begin();
    pressStart(m); unsigned long t0=t;
    for(int i=0;i<20;i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; m.update(); }
    CHECK(m.snapshot().state==EXTRACTION_RUNNING);
    pressureWindows(m,12.5f,PRESSURE_MAX_WINDOWS);
    CHECK(!PUMPON && extractionOf(m).pressureLocked());
    for(int i=0;i<40;i++){ t+=100; m.update(); }
    CHECK(j.read(0,e) && e.reason==END_OVERPRESSURE && e.phase==EXTRACTION_RUNNING && e.inTenths>0 && j.read(1,e) && !j.read(2,e));
  }
  // 3. nothing running (the boiler under pressure): stopped all the same, journalled as IDLE
  {
    CoffeeMachine m; t+=1000; m.begin();
    pressureWindows(m,12.5f,PRESSURE_MAX_WINDOWS);
    CHECK(extractionOf(m).pressureLocked() && extractionOf(m).hasNoWaterError());
    for(int i=0;i<40;i++){ t+=100; m.update(); }
    CHECK(j.read(0,e) && e.reason==END_OVERPRESSURE && e.phase==EXTRACTION_IDLE && j.read(2,e) && !j.read(3,e));
    pressStart(m); t+=100; m.update(); pressStart(m); t+=100; m.update(); CHECK(!m.snapshot().active && !PUMPON);
  }
  // 3b. while the drops of an extraction that has ended are counted: its line, with the volume at the stop, then one for the overpressure
  {
    CoffeeMachine m; t+=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
    pressStart(m); for(int i=0;i<600 && extractionOf(m).isActive();i++){ flowOf(m).in+=0.3f; flowOf(m).rate=180; step(m,100); }
    CHECK(extractionOf(m).settlePending() && !PUMPON);
    const int samples=journalOf(m).pressureCurve().count;
    pressureWindows(m,12.5f,PRESSURE_MAX_WINDOWS); CHECK(extractionOf(m).pressureLocked() && !PUMPON);
    for(int i=0;i<60;i++){ step(m,100); CHECK(!PUMPON); }
    CHECK(j.read(0,e) && e.reason==END_OVERPRESSURE && e.phase==EXTRACTION_IDLE);
    CHECK(j.read(1,e) && e.reason==END_TARGET && e.phase==EXTRACTION_RUNNING && j.read(4,e) && !j.read(5,e));
    { uint8_t curve[CURVE_BYTES]; uint16_t kept=0; j.read(1,e); CHECK(j.readCurve(e.sequence,curve,kept) && kept==samples); }   // the curve stays with its line
    CHECK(!calOffered(m));
  }
  // 4. over the range of the transducer (over 4.8 V, "13.5 bar"): pump off = a fault only (a short to the 5 V), pump on = an
  //    overpressure (a pressure that jumped over what the transducer reads, never seen at 12 bar first)
  {
    CoffeeMachine m; t+=1000; m.begin();
    pressureWindows(m,13.5f,PRESSURE_MAX_WINDOWS+5);
    CHECK(pressureOf(m).faulty() && pressureOf(m).saturated() && !extractionOf(m).pressureLocked());
    pressureWindows(m,1.0f,5); CHECK(!pressureOf(m).saturated() && !pressureOf(m).faulty());
    startFlush(m); t+=100; flowOf(m).in+=1.0f; m.update(); CHECK(extractionOf(m).isFlush() && PUMPON);
    pressureWindows(m,13.5f,PRESSURE_MAX_WINDOWS-1); CHECK(PUMPON);                    // not yet
    pressureWindows(m,13.5f,1);
    CHECK(!PUMPON && extractionOf(m).pressureLocked());
  }
  stubPressureCount=0;
  printf("overpressure: ok\n");
}
// The curve holds the extraction, not the pause that ends it: nobody comes back to a pause for lack of water (NO_WATER_PAUSE_MAX_MS), or
// an overpressure comes during it. The samples "due" meanwhile must not be taken at once in the pass of the end.
static void pauseEndsCurve(bool byPressure){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; stubPressureCount=0;
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
  pressStart(m); for(int i=0;i<100;i++){ flowOf(m).in+=0.3f; flowOf(m).rate=180; step(m,100); }
  flowOf(m).rate=0; for(int i=0;i<200 && !extractionOf(m).paused();i++) step(m,100);
  CHECK(extractionOf(m).paused());
  const int samples=journalOf(m).pressureCurve().count, seconds=extractionOf(m).durationSeconds();
  CHECK(samples>=seconds*1000/CURVE_SAMPLE_MS);

  if(byPressure){
    for(int i=0;i<600;i++) step(m,100);   // a minute, then the overpressure
    pressureWindows(m,12.5f,PRESSURE_MAX_WINDOWS); CHECK(extractionOf(m).pressureLocked());
  } else {
    for(unsigned long ms=0;ms<=NO_WATER_PAUSE_MAX_MS && extractionOf(m).paused();ms+=100) step(m,100);
  }
  CHECK(!extractionOf(m).isActive() && journalOf(m).pressureCurve().count==samples);
  for(int i=0;i<100;i++) step(m,100);
  Journal j; JournalEntry e; uint8_t curve[CURVE_BYTES]; uint16_t kept=0;
  CHECK(j.read(0,e) && e.reason==(byPressure?END_OVERPRESSURE:END_NO_WATER) && e.duration<=seconds+1);
  CHECK(j.readCurve(e.sequence,curve,kept) && kept==samples);
  stubPressureCount=0;
  printf("curve of an extraction ended by %s: %d samples for %d s: ok\n",byPressure?"an overpressure in its pause":"a pause nobody ends",kept,e.duration);
}
// The profile chosen by turning the encoder at rest: saved, and the extraction runs it; its stop delay is its own
static void profiles(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load();
  float autoDelay; memcpy(&autoDelay,EEPROM.mem+learnedAddress(0,LEARNED_STOP_DELAY),4);   // the delay of the AUTO profile (address 14)
  {
    CoffeeMachine m; t=1000; m.begin();
    CHECK(settings(m).profile==1);
    calls.clear(); turnActive(m,1); step(m,20);
    CHECK(settings(m).profile==1 && screenOf(m).profileScreen() && has("name(Ascaso)") && has("profileTitle"));
    calls.clear(); turnActive(m,1); step(m,20); CHECK(settings(m).profile==2 && has("name(Bloom)"));
    turnActive(m,-1); CHECK(settings(m).profile==1);
    turnActive(m,-1); CHECK(settings(m).profile==0);
    turnActive(m,-1); CHECK(settings(m).profile==6);   // round (the last one: Time)
    turnActive(m,1);
    CHECK(settings(m).profile==0);                                // "Adaptive", slot 1
    settle(m); CHECK(EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_PROFILE]==1);
  }
  {
    CoffeeMachine m; t+=1000; m.begin();
    CHECK(settings(m).profile==0);
    pressureWindows(m,0.0f,3);
    pressStart(m); unsigned long t0=t;
    CHECK(extractionOf(m).isActive() && strcmp(extractionOf(m).profile().id,"adaptive")==0 && extractionOf(m).state()==EXTRACTION_PREINFUSION);
    CHECK(!screenOf(m).profileScreen());
    // the pressure climbs with the water; In - Out reaches the target volume in the last phase
    float bar=0.0f;
    for(int i=0;i<3000 && extractionOf(m).isActive();i++){
      flowOf(m).in=(t-t0)*0.004f; flowOf(m).rate=240.0f; bar=bar<9.0f?bar+0.01f:9.0f;
      pressureWindows(m,bar,1);
    }
    CHECK(m.snapshot().state==EXTRACTION_FINISHED && extractionOf(m).endReason()==END_TARGET && extractionOf(m).phaseIndex()==4);
    flowOf(m).rate=0.0f; for(int i=0;i<100;i++){ t+=50; m.update(); }
    settle(m);
    float profileDelay; memcpy(&profileDelay,EEPROM.mem+learnedAddress(1,LEARNED_STOP_DELAY),4);
    float autoAfter; memcpy(&autoAfter,EEPROM.mem+learnedAddress(0,LEARNED_STOP_DELAY),4);
    CHECK(profileDelay==profileDelay && profileDelay>=0.0f);   // written (not the blank NaN)
    CHECK(memcmp(&autoAfter,&autoDelay,4)==0);                   // the delay of the AUTO profile is not touched
    CHECK(st.loadProfileStopDelay(0)==profileDelay);
    // its line of the journal names the profile, its curve has the pressure (tenths of bar), up to the 9 bar of the test
    Journal jj; JournalEntry je; uint8_t cb[CURVE_BYTES]; uint16_t cn=0;
    CHECK(jj.read(0,je) && je.profile==1 && je.pressure && je.wait==0 && je.preinfusion==0);
    { bool cp=false; CHECK(readCurve(jj, je.sequence, cb, cn, nullptr, &cp) && cp && cn>0); }
    uint8_t peak=0; for(int i=0;i<cn;i++) peak=cb[2*cn+i]>peak?cb[2*cn+i]:peak;
    CHECK(peak>=85 && peak<=92);
  }
  stubPressureCount=0;
  printf("profiles: ok\n");
}
// "Bloom" has its own pre-infusion, wait and flow limit (defaults: its JSON), and every profile only shows the parameters it uses
static bool inCycle(CoffeeMachine &m, ActiveParameter wanted){
  ActiveParameter p=PARAMETER_TEMPERATURE;
  for(int i=0;i<PARAMETER_COUNT;i++){ p=editor(m).moved(p,1); if(p==wanted) return true; }
  return false;
}
static void ownValuesAndCycle(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load();
  SAVE(st,preinfusion,5); SAVE(st,preinfusionWait,2); SAVE(st,volume,36); SAVE(st,temperature,92);
  Settings s=st.load();
  s.switchProfile(2);   // Bloom: its own values, the defaults of its JSON
  CHECK(strcmp(profileAt(2).id,"bloom")==0 && s.preinfusion==10 && s.preinfusionWait==30 && s.volume==40 && s.temperature==DEFAULT_TEMPERATURE);
  s.switchProfile(1); CHECK(s.preinfusion==5 && s.preinfusionWait==2 && s.volume==36 && s.temperature==92);
  s.switchProfile(2); st.save(s);
  {
    CoffeeMachine m; t=1000; m.begin();
    CHECK(settings(m).profile==2);
    CHECK(inCycle(m,PARAMETER_PREINFUSION) && inCycle(m,PARAMETER_PREINFUSION_WAIT) && inCycle(m,PARAMETER_FLOW_LIMIT));
    CHECK(!inCycle(m,PARAMETER_PRESSURE));     // only the profile that holds a pressure has it
    editor(m).select(PARAMETER_PREINFUSION_WAIT); editor(m).adjust(-5,false);
    editor(m).select(PARAMETER_VOLUME); pressStart(m);
    CHECK(extractionOf(m).state()==EXTRACTION_PREINFUSION && extractionOf(m).waitTotalSeconds()==25.0f && extractionOf(m).pumpLevel()==50);
    pressStart(m); settle(m);
    Settings back=st.load(); CHECK(back.preinfusionWait==25 && back.stored[0].preinfusionWait==2);   // "Ascaso" is untouched
  }
  {
    // the phone: a profile that is not the one of the machine, then a value of the chosen one
    CoffeeMachine m; t+=1000; m.begin();
    consoleStart(true);   // as the machine does before each answer (a time left by an earlier test would drop it)
    Serial.out.clear(); commandsOf(m).handleSettingsLine(" @0 volume 44");
    CHECK(Serial.out=="OK volume 44\n" && settings(m).profile==2 && settings(m).volume==40);
    CHECK(st.load().stored[0].volume==44);
    Serial.out.clear(); commandsOf(m).handleSettingsLine(" temp 96"); CHECK(settings(m).temperature==96 && st.load().stored[0].temperature==92);
    Serial.out.clear(); commandsOf(m).handleSettingsLine(" @4");
    CHECK(Serial.out.find("PROFILE 5 1 Bloom\n")!=std::string::npos && Serial.out.find("EDIT 4\n")!=std::string::npos);
    CHECK(Serial.out.find("SET preml")!=std::string::npos && Serial.out.find("SET flowlimit")==std::string::npos);   // "Const Flow"
    Serial.out.clear(); commandsOf(m).handleSettingsLine(" @7 volume 44"); CHECK(Serial.out=="ERR unknown profile\n");
    Serial.out.clear(); commandsOf(m).handleSettingsLine(" @9 volume 44"); CHECK(Serial.out=="ERR unknown profile\n");   // no such slot
  }
  {
    CoffeeMachine m; t+=1000; m.begin();
    setDraft(m,&Settings::preinfusion,0);      // no pre-infusion: no wait to set
    CHECK(inCycle(m,PARAMETER_PREINFUSION) && !inCycle(m,PARAMETER_PREINFUSION_WAIT));
    editor(m).setProfile(3);   // "Const Flow": no flow limit
    CHECK(inCycle(m,PARAMETER_PREINFUSION) && !inCycle(m,PARAMETER_FLOW_LIMIT));
    editor(m).setProfile(0);   // "Adaptive": none of the three
    CHECK(!inCycle(m,PARAMETER_PREINFUSION) && !inCycle(m,PARAMETER_PREINFUSION_WAIT) && !inCycle(m,PARAMETER_FLOW_LIMIT) && inCycle(m,PARAMETER_VOLUME));
    editor(m).setProfile(4);   // "Flat": the pressure it holds, right after the flow limit
    CHECK(inCycle(m,PARAMETER_FLOW_LIMIT) && inCycle(m,PARAMETER_PRESSURE) && editor(m).moved(PARAMETER_FLOW_LIMIT,1)==PARAMETER_PRESSURE);
    editor(m).setProfile(5);   // "Manual": no volume either, the settings mode starts elsewhere
    CHECK(!inCycle(m,PARAMETER_VOLUME));
    toggleSettings(m); step(m,50); CHECK(activeParameter(m)!=PARAMETER_VOLUME);
    toggleSettings(m); step(m,50); CHECK(activeParameter(m)==PARAMETER_VOLUME);
  }
  printf("own values and cycle: ok\n");
}
// The "Manual" and "Time" profiles: no target volume, run until a push; "Time" also ends on its duration, with the arc
static void manualAndTime(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load();
  {
    CoffeeMachine m; t=1000; m.begin();
    for(int i=0;i<5;i++) turnActive(m,1);   // opens, then four profiles further: Manual
    screenOf(m).leaveProfileScreen(); step(m,50);
    CHECK(settings(m).profile==5 && editor(m).manualLike() && !editor(m).timed());
    CHECK(volumeShown(screenOf(m))==0 && durationShown(screenOf(m))==0);
    // runs until the push: volume and time go on, no arc, no line of the journal
    pressStart(m); unsigned long t0=t;
    CHECK(extractionOf(m).isActive() && extractionOf(m).state()==EXTRACTION_MANUAL && PUMPON);
    for(int i=0;i<600;i++){ flowOf(m).in=(t-t0)*0.004f; flowOf(m).rate=240.0f; step(m,100); }
    CHECK(m.snapshot().active && m.snapshot().durationSeconds>=59 && m.snapshot().volumeTenths>1000);
    CHECK(arcWanted(screenOf(m))==0);
    pressStart(m); CHECK(!extractionOf(m).isActive() && !PUMPON);
    flowOf(m).rate=0.0f; settle(m); Journal jj; JournalEntry je; CHECK(!jj.read(0,je));
    for(int i=0;i<320;i++) step(m,100);
    // "Time": its duration is shown at rest and set in the settings mode, 1 to 120 s
    turnActive(m,1); turnActive(m,1); screenOf(m).leaveProfileScreen(); step(m,50);
    CHECK(settings(m).profile==6 && editor(m).timed() && durationShown(screenOf(m))==30 && volumeShown(screenOf(m))==0);
    CHECK(durationSizeFor(screenOf(m),PARAMETER_VOLUME)==TEXT_SIZE_SMALL);
    controlOf(m).activity(t); toggleSettings(m); step(m,50); CHECK(durationSizeFor(screenOf(m),PARAMETER_VOLUME)==TEXT_SIZE_LARGE);
    turnActive(m,500); CHECK(settings(m).timeSeconds==120 && durationShown(screenOf(m))==120);
    turnActive(m,-500); CHECK(settings(m).timeSeconds==1);
    turnActive(m,19); CHECK(settings(m).timeSeconds==20);
    // no pre-infusion, limit nor wait in its cycle
    for(int i=0;i<8;i++){ nextParam(m); const ActiveParameter p=activeParameter(m);
      CHECK(p!=PARAMETER_PREINFUSION && p!=PARAMETER_FLOW_LIMIT && p!=PARAMETER_PREINFUSION_WAIT); }
    toggleSettings(m); settle(m);
  }
  {
    CoffeeMachine m; t+=1000; m.begin();   // kept across a reboot
    CHECK(settings(m).profile==6 && settings(m).timeSeconds==20 && durationShown(screenOf(m))==20);
    pressStart(m); unsigned long t0=t; uint8_t half=0;
    for(int i=0;i<400 && extractionOf(m).isActive();i++){ flowOf(m).in=(t-t0)*0.004f; flowOf(m).rate=240.0f; step(m,100);
      if(t-t0==10000) half=arcWanted(screenOf(m)); }
    CHECK(!m.snapshot().active && !PUMPON && m.snapshot().state==EXTRACTION_FINISHED && m.snapshot().durationSeconds==20);
    CHECK(half>=ARC_SEGMENTS*45/100 && half<=ARC_SEGMENTS*55/100);
    CHECK(durationShown(screenOf(m))==20 && arcWanted(screenOf(m))==0);   // the result, without the arc
    turnActive(m,5);   // over the result: a turn changes nothing
    CHECK(settings(m).timeSeconds==20 && durationShown(screenOf(m))==20 && settings(m).profile==6);
    for(int i=0;i<320;i++) step(m,100);
    CHECK(durationShown(screenOf(m))==20 && volumeShown(screenOf(m))==0);   // ready again
    // a push before the end stops it
    pressStart(m); t0=t; for(int i=0;i<50;i++){ flowOf(m).in=(t-t0)*0.004f; step(m,100); }
    pressStart(m); CHECK(!extractionOf(m).isActive() && !PUMPON && extractionOf(m).durationSeconds()<=6);
  }
  printf("manual and time: ok\n");
}
// One measurement of "c opv" as the machine sees it: the pressure climbs to bar and stays there, In counts, until the pump stops
static void opvPlateau(CoffeeMachine&m,float bar){
  for(int i=0;i<400 && PUMPON;i++){ flowOf(m).in+=0.05f; pressureWindows(m,bar,1); }
}
// The rest between two: no pressure any more, until the pump runs again (or not: false)
static bool opvRest(CoffeeMachine&m){
  for(int i=0;i<400 && !PUMPON;i++) pressureWindows(m,0.0f,1);
  return PUMPON;
}
static bool said(const char*text){ return Serial.out.find(text)!=std::string::npos; }
// "c opv [count]": the series on the whole machine
static void opvSeries(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); pins[PIN_START_BUTTON]=1;
  CoffeeMachine m; t+=1000; m.begin(); pressureWindows(m,0.0f,10);
  const char*const bad[]={"c opv 0\n","c opv 11\n","c opv five\n"};
  for(const char*line:bad){ Serial.out.clear(); Serial.in=line; step(m,20); CHECK(Serial.out=="ERR bad count (1 to 10)\n" && !PUMPON); }
  Serial.out.clear(); Serial.in="c opv 2\n"; step(m,20); CHECK(PUMPON && said(", 2 measurements"));
  opvPlateau(m,9.0f);
  step(m,20); CHECK(!PUMPON && calibrationOf(m).active() && pins[PIN_VALVE_RELAY]==1 && !controlOf(m).flashQuiet() && said("CAL OPV 1/2: 9.0 bar"));   // resting: still busy, the valve open
  CHECK(opvRest(m) && extractionOf(m).pumpLevel()==PUMP_LEVEL_FULL && pins[PIN_VALVE_RELAY]==0);
  opvPlateau(m,10.0f); step(m,20);
  CHECK(!PUMPON && !calibrationOf(m).active() && said("CAL OPV 2/2: 10.0 bar") && said("CAL OPV mean 9.50 bar (min 9.00, max 10.00), 2 measurements"));
  // a button in a rest: the series is over, nothing starts, the mean of the complete ones is still said
  Serial.out.clear(); Serial.in="c opv 3\n"; step(m,20); opvPlateau(m,9.0f); CHECK(!PUMPON && calibrationOf(m).active());
  pressStart(m); step(m,20);
  CHECK(!calibrationOf(m).active() && !extractionOf(m).isActive() && !PUMPON && said("CAL stopped: button") && said(", 1 of 3 measurements"));
  CHECK(!opvRest(m));
  // the option "save": where it may be, and nothing after it
  const char*const wrong[]={"c opv 3 keep\n","c opv save 3\n","c opv 3 save now\n","c filter 80 save\n","c flow save\n"};
  for(const char*line:wrong){ Serial.out.clear(); Serial.in=line; step(m,20); CHECK(Serial.out=="ERR unknown option\n" && !PUMPON); }
  // nothing was stored by the series above: every byte of the place is as it was, and b says so
  for(int i=0;i<100;i++) step(m,100);
  for(int a=OPV_PRESSURE_ADDRESS;a<OPV_PRESSURE_ADDRESS+4;a++) CHECK(EEPROM.mem[a]==0xFF);
  Serial.out.clear(); Serial.in="b\n"; step(m,20); CHECK(said("PRESSURE ") && said("| OPV stored none\n"));
  // "save": ONE block operation, once the pump is off, and nothing else of the flash moves
  uint8_t flashBefore[sizeof(EEPROM.mem)]; memcpy(flashBefore,EEPROM.mem,sizeof(flashBefore)); const int ops=EEPROM.blockOps;
  Serial.out.clear(); Serial.in="c opv 2 save\n"; step(m,20); opvPlateau(m,9.0f); CHECK(opvRest(m) && EEPROM.blockOps==ops);
  opvPlateau(m,10.0f); CHECK(!PUMPON); for(int i=0;i<100;i++) step(m,100);
  CHECK(said("2 measurements | to be stored") && said("CAL OPV stored: 9.50 bar") && Serial.out.find("to be stored")<Serial.out.find("CAL OPV stored"));
  float stored; memcpy(&stored,EEPROM.mem+OPV_PRESSURE_ADDRESS,4);
  CHECK(std::fabs(stored-9.5f)<0.02f && EEPROM.blockOps==ops+1);
  memcpy(flashBefore+OPV_PRESSURE_ADDRESS,&stored,4); CHECK(memcmp(flashBefore,EEPROM.mem,sizeof(flashBefore))==0);
  // stopped on the way, or without the option: the value kept stays
  for(int i=0;i<50;i++) pressureWindows(m,0.0f,1);   // (the pressure of the run before has gone)
  Serial.out.clear(); Serial.in="c opv 3 save\n"; step(m,20); opvPlateau(m,8.0f); Serial.in="c stop\n"; for(int i=0;i<50;i++) step(m,100);
  CHECK(said("1 of 3 measurements | not stored") && !said("CAL OPV stored"));
  Serial.out.clear(); Serial.in="c opv\n"; step(m,20); opvPlateau(m,8.0f); for(int i=0;i<50;i++) step(m,100);
  CHECK(said("CAL OPV 8.0 bar") && said("CAL OPV not stored (option save)") && EEPROM.blockOps==ops+1);
  // "save" without a count, and the start button right after: the pump starts at once, the write waits for its end
  Serial.out.clear(); Serial.in="c opv save\n"; step(m,20); opvPlateau(m,8.0f); CHECK(!PUMPON && !calibrationOf(m).active() && !said("CAL OPV stored"));
  pressStart(m); CHECK(PUMPON); for(int i=0;i<10;i++){ flowOf(m).in+=0.5f; step(m,100); CHECK(PUMPON && !said("CAL OPV stored")); }
  pressStart(m); waitSettle(m); for(int i=0;i<100;i++) step(m,100);
  CHECK(said("CAL OPV stored: 8.00 bar"));
  // the data flash does not take it: an error, never "stored" with the value of before
  EEPROM.refuses=true;
  Serial.out.clear(); Serial.in="c opv save\n"; step(m,20); opvPlateau(m,9.0f); for(int i=0;i<50;i++) step(m,100);
  CHECK(said("ERR CAL OPV not stored: the EEPROM did not take 9.00 bar") && !said("CAL OPV stored"));
  EEPROM.refuses=false;
  Serial.out.clear(); Serial.in="b\n"; step(m,20); CHECK(said("| OPV stored 8.00 bar"));
  // the value that is already there: nothing to write, and it is stored
  { const int same=EEPROM.blockOps; const SettingsStore store; CHECK(store.saveOpvPressure(store.loadOpvPressure()) && EEPROM.blockOps==same); }
  // shown after a start; the zero and the boiler beside it are not touched
  { CoffeeMachine again; again.begin(); Serial.out.clear(); Serial.in="b\n"; step(again,20); CHECK(said("| OPV stored 8.00 bar\n")); }
  for(int a=PRESSURE_ZERO_ADDRESS;a<PRESSURE_ZERO_ADDRESS+4;a++) CHECK(EEPROM.mem[a]==0xFF);
  CHECK(EEPROM.mem[BOILER_ADDRESS]==0xFF && EEPROM.mem[8191]==0xFF);
  // the pressure of the OPV set from the console (to carry it over a new layout of the data flash): kept, shown by b
  { CoffeeMachine again; again.begin(); Serial.out.clear(); Serial.in="s opv 10.95\n"; step(again,20); CHECK(Serial.out=="OK opv 10.95\n");
    Serial.out.clear(); Serial.in="b\n"; step(again,20); CHECK(said("| OPV stored 10.95 bar\n")); Serial.in="s opv 8\n"; step(again,20); }
  // not a pressure of an OPV (never written, another content): none
  for(float odd:{0.0f,-3.0f,55.0f}){ memcpy(EEPROM.mem+OPV_PRESSURE_ADDRESS,&odd,4); CHECK(SettingsStore().loadOpvPressure()==0.0f); }
  stubPressureCount=0;
  printf("opv series: ok\n");
}
// The zero of the transducer that the data flash does not take: an error, never "CAL ZERO" (it holds until the restart only)
static void zeroNotStored(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  CoffeeMachine m; t+=1000; m.begin();
  for(int i=0;i<20;i++) pressureWindows(m,0.15f,16);
  Serial.out.clear(); Serial.in="c zero\n"; EEPROM.refuses=true; step(m,20); EEPROM.refuses=false;
  CHECK(Serial.out=="ERR CAL ZERO not stored: the EEPROM did not take 11.00 % of 5 V\n");
  CHECK(pressureOf(m).zeroRatio()>PRESSURE_ZERO_RATIO && SettingsStore().loadPressureZero()==PRESSURE_ZERO_RATIO);
  printf("zero not stored: ok\n");
}
// The calibration of the pressure from the console (line c, pump/PressureCalibration.h): the zero, a step that runs the pump, the stops
static void pressureCalibration(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  CoffeeMachine m; t+=1000; m.begin();
  pressureWindows(m,0.0f,10);
  // the zero: it read 0.3 bar at rest -> that ratio is the zero, kept in the EEPROM and read at the next start
  pressureWindows(m,0.3f,16); for(int i=0;i<20;i++) pressureWindows(m,0.3f,16);
  Serial.out.clear(); Serial.in="c zero\n"; step(m,20);
  CHECK(Serial.out.find("CAL ZERO")==0);
  float zero; memcpy(&zero,EEPROM.mem+PRESSURE_ZERO_ADDRESS,4);
  CHECK(std::fabs(zero-(PRESSURE_ZERO_RATIO+0.3f*PRESSURE_SPAN_RATIO/PRESSURE_FULL_SCALE_BAR))<0.002f && pressureOf(m).zeroRatio()==zero);
  { CoffeeMachine again; again.begin(); CHECK(pressureOf(again).zeroRatio()==zero); }
  // asked again before a new window came: refused, the filtered pressure is still the one of the old zero (its offset would count twice).
  // Once a window came: the same zero
  Serial.out.clear(); Serial.in="c zero\n"; step(m,1);
  CHECK(Serial.out.find("ERR the pressure cannot be trusted")==0 && pressureOf(m).zeroRatio()==zero);
  pressureWindows(m,0.3f,1);
  Serial.out.clear(); Serial.in="c zero\n"; step(m,20);
  CHECK(Serial.out.find("CAL ZERO")==0 && std::fabs(pressureOf(m).zeroRatio()-zero)<0.0001f);
  memcpy(&zero,EEPROM.mem+PRESSURE_ZERO_ADDRESS,4); CHECK(pressureOf(m).zeroRatio()==zero);
  // a pressure left in the circuit: refused
  for(int i=0;i<20;i++) pressureWindows(m,4.0f,16);
  Serial.out.clear(); Serial.in="c zero\n"; step(m,20);
  CHECK(Serial.out.find("ERR zero refused")==0 && pressureOf(m).zeroRatio()==zero);
  // the OPV: valve closed, pump at 100 %; the start button stops it (and does nothing else)
  Serial.out.clear(); Serial.in="c opv\n"; step(m,20);
  CHECK(Serial.out.find("CAL OPV: valve closed")==0);
  for(int i=0;i<5;i++){ flowOf(m).in+=0.5f; pressureWindows(m,5.0f,1); }
  CHECK(PUMPON && pins[PIN_VALVE_RELAY]==0 && extractionOf(m).pumpLevel()==PUMP_LEVEL_FULL && !controlOf(m).flashQuiet());
  { // no setting is changed meanwhile (it would write the data flash, the pump running); the list is still answered
    const uint8_t before=settings(m).temperature; Serial.out.clear(); Serial.in="s temp 90\n"; pressureWindows(m,5.0f,1);
    CHECK(Serial.out=="ERR busy\n" && settings(m).temperature==before && PUMPON); Serial.out.clear(); }
  Serial.out.clear(); pressStart(m); step(m,20);
  CHECK(!PUMPON && extractionOf(m).pumpLevel()==0 && !extractionOf(m).isActive() && Serial.out.find("CAL stopped: button")==0);
  // a filter, stopped from the console; a bad level; nothing to stop
  Serial.out.clear(); Serial.in="c filter\n"; step(m,20); flowOf(m).in+=0.5f; step(m,20);
  CHECK(pins[PIN_VALVE_RELAY]==0 && extractionOf(m).pumpLevel()==PRESSURE_CAL_FILTER_LEVEL);
  Serial.out.clear(); Serial.in="c stop\n"; step(m,20);
  CHECK(extractionOf(m).pumpLevel()==0 && pins[PIN_VALVE_RELAY]==0 && Serial.out=="CAL stopped: asked\n");
  Serial.out.clear(); Serial.in="c filter 20\n"; step(m,20); CHECK(Serial.out=="ERR bad level\n");
  Serial.out.clear(); Serial.in="c stop\n"; step(m,20); CHECK(Serial.out=="CAL nothing to stop\n");
  Serial.out.clear(); Serial.in="c nonsense\n"; step(m,20); CHECK(Serial.out=="ERR unknown step\n");
  // the option "scale" of the flow step: only there, only that word, and not without a weight (the pump does not start)
  Serial.out.clear(); Serial.in="c opv scale\n"; step(m,20); CHECK(Serial.out=="ERR unknown option\n" && extractionOf(m).pumpLevel()==0);
  Serial.out.clear(); Serial.in="c flow 70 weight\n"; step(m,20); CHECK(Serial.out=="ERR unknown option\n" && extractionOf(m).pumpLevel()==0);
  Serial.out.clear(); Serial.in="c flow scale\n"; step(m,20); CHECK(Serial.out=="ERR no weight from the scale\n" && extractionOf(m).pumpLevel()==0);
  Serial.out.clear(); Serial.in="w 12.0\n"; step(m,20); Serial.out.clear(); Serial.in="c flow 70 scale\n"; step(m,20); flowOf(m).in+=0.5f; step(m,20);
  CHECK(Serial.out.find("CAL FLOW: valve closed, pump at 70 %")==0 && Serial.out.find("weighed")!=std::string::npos);
  CHECK(pins[PIN_VALVE_RELAY]==0 && extractionOf(m).pumpLevel()==70);
  Serial.out.clear(); for(int i=0;i<40;i++){ flowOf(m).in+=0.2f; step(m,20); }   // the scale says nothing more: stopped
  CHECK(extractionOf(m).pumpLevel()==0 && Serial.out.find("CAL stopped: no weight from the scale")!=std::string::npos);
  // the option "open": the valve open, weighed too
  Serial.out.clear(); Serial.in="c flow open\n"; step(m,20); CHECK(Serial.out=="ERR no weight from the scale\n" && extractionOf(m).pumpLevel()==0);
  Serial.out.clear(); Serial.in="w 12.0\n"; step(m,20); Serial.out.clear(); Serial.in="c flow 90 open\n"; step(m,20); flowOf(m).in+=0.5f; step(m,20);
  CHECK(Serial.out.find("CAL FLOW: valve OPEN, pump at 90 %")==0 && pins[PIN_VALVE_RELAY]==1 && extractionOf(m).pumpLevel()==90);
  Serial.out.clear(); Serial.in="c stop\n"; step(m,20);
  CHECK(extractionOf(m).pumpLevel()==0 && pins[PIN_VALVE_RELAY]==0 && Serial.out=="CAL stopped: asked\n");
  // busy: not during an extraction
  pressStart(m); for(int i=0;i<5;i++){ flowOf(m).in+=0.5f; step(m,100); }
  CHECK(m.snapshot().active);
  Serial.out.clear(); Serial.in="c opv\n"; step(m,20); CHECK(Serial.out=="ERR busy\n");
  pressStart(m); for(int i=0;i<100;i++) step(m,100);
  // an overpressure during a step stops it (and locks the machine as always)
  for(int i=0;i<5;i++) pressureWindows(m,0.0f,16);
  Serial.out.clear(); Serial.in="c opv\n"; step(m,20); CHECK(calibrationOf(m).active());
  pressureWindows(m,12.5f,PRESSURE_MAX_WINDOWS);
  CHECK(!calibrationOf(m).active() && !PUMPON && extractionOf(m).pressureLocked() && Serial.out.find("CAL stopped: overpressure")!=std::string::npos);
  stubPressureCount=0;
  printf("pressure calibration: ok\n");
}

// "c flow [level] open" sends the water of the tank through the boiler and out of the grouphead, the heater allowed: the model of the boiler
// is given that flow, as during an extraction. Without it the cold water passes for an unknown loss, and the boiler overshoots once it stops.
// With the valve closed the water goes back through the OPV: none in the boiler.
static void calibrationWaterInBoiler(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t+=1000; m.begin(); pressureWindows(m,0.0f,10);
  auto runs=[&](const char*line){   // the step for 5 s at 5 ml/s, the scale sending
    Serial.in="w 12.0\n"; step(m,20); Serial.in=line; step(m,20);
    flowOf(m).rate=300; for(int i=0;i<50;i++){ flowOf(m).in+=0.5f; Serial.in+="w 12.0\n"; step(m,100); }
    CHECK(calibrationOf(m).active() && PUMPON);
  };
  auto stops=[&]{ Serial.in="c stop\n"; step(m,20); flowOf(m).rate=0; for(int i=0;i<50;i++) step(m,100); CHECK(!PUMPON); };
  runs("c flow 90 open\n");
  CHECK(pins[PIN_VALVE_RELAY]==1 && std::fabs(heaterModelFlow(m)-5.0f)<0.01f);
  CHECK(heaterModelWater(m)>20.0f);   // the water of a coffee, not of a cooldown (which counts none): the heater is on
  stops(); CHECK(heaterModelFlow(m)<0.01f);
  runs("c flow 90 scale\n");
  CHECK(pins[PIN_VALVE_RELAY]==0 && heaterModelFlow(m)<0.01f);   // (smoothed: what is left of the step before)
  stops();
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0;
  printf("the water of a calibration in the boiler: ok\n");
}

// ---- The valve opened by hand (console line o): who may close it, and who keeps the valve (and the pump) when something starts
static void valveByHand(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1;
  CoffeeMachine m; t+=1000; m.begin();
  pressureWindows(m,0.0f,10);
  // o 1 then o 0: the valve relay follows, the pump stays off
  Serial.out.clear(); Serial.in="o 1\n"; step(m,20);
  CHECK(Serial.out=="VALVE open\n" && pins[PIN_VALVE_RELAY]==1 && !PUMPON && valveHeldByHand(m));
  Serial.out.clear(); Serial.in="o 0\n"; step(m,20);
  CHECK(Serial.out=="VALVE closed\n" && pins[PIN_VALVE_RELAY]==0 && !PUMPON && !valveHeldByHand(m));
  // o 1 then the steaming mode (which does not set the valve): the valve is closed, and "VALVE closed" is true
  Serial.in="o 1\n"; step(m,20); CHECK(pins[PIN_VALVE_RELAY]==1);
  steamOn(m); for(int i=0;i<3;i++) step(m,20);
  CHECK(m.snapshot().steaming && pins[PIN_VALVE_RELAY]==0 && !PUMPON && !valveHeldByHand(m));
  Serial.out.clear(); Serial.in="o 0\n"; step(m,20); CHECK(Serial.out=="VALVE closed\n" && pins[PIN_VALVE_RELAY]==0);
  Serial.out.clear(); Serial.in="o 1\n"; step(m,20); CHECK(Serial.out=="VALVE refused (busy)\n" && pins[PIN_VALVE_RELAY]==0 && !valveHeldByHand(m));   // busy while steaming
  steamOff(m); for(int i=0;i<(int)(COOLDOWN_FIRST_PULSE_MS/100)+5;i++){ t+=100; flowOf(m).in+=0.5f; m.update(); }
  modesOf(m).stopCooldown(); for(int i=0;i<5;i++) step(m,20);   // (back to rest: the cooldown is stopped by the test)
  CHECK(!modesOf(m).cooldown() && pins[PIN_VALVE_RELAY]==0 && !PUMPON);
  // o 1 then an extraction: the extraction keeps the valve (open) and the pump, then closes them at its end
  Serial.in="o 1\n"; step(m,20); CHECK(pins[PIN_VALVE_RELAY]==1);
  pressStart(m); for(int i=0;i<5;i++){ flowOf(m).in+=0.5f; step(m,100); }
  CHECK(m.snapshot().active && !valveHeldByHand(m) && PUMPON && pins[PIN_VALVE_RELAY]==1);
  // o 1 refused during the extraction (and nothing is taken by the refusal)
  Serial.out.clear(); Serial.in="o 1\n"; step(m,20); CHECK(Serial.out=="VALVE refused (busy)\n" && !valveHeldByHand(m) && PUMPON);
  pressStart(m); waitSettle(m);
  CHECK(!m.snapshot().active && !PUMPON && pins[PIN_VALVE_RELAY]==0);
  // o 1 then a pressure calibration: it keeps the pump (full) and sets the valve (closed) itself, a later pass does not cut it
  for(int i=0;i<5;i++) pressureWindows(m,0.0f,16);
  Serial.in="o 1\n"; step(m,20); CHECK(pins[PIN_VALVE_RELAY]==1);
  Serial.out.clear(); Serial.in="c opv\n"; step(m,20);
  CHECK(Serial.out.find("CAL OPV: valve closed")==0 && calibrationOf(m).active());
  for(int i=0;i<5;i++){ flowOf(m).in+=0.5f; pressureWindows(m,5.0f,1); }
  CHECK(calibrationOf(m).active() && !valveHeldByHand(m) && PUMPON && pins[PIN_VALVE_RELAY]==0 && extractionOf(m).pumpLevel()==PUMP_LEVEL_FULL);
  Serial.out.clear(); Serial.in="c stop\n"; step(m,20); CHECK(!PUMPON && pins[PIN_VALVE_RELAY]==0);
  stubPressureCount=0;
  printf("valve by hand: ok\n");
}

// ---- The settings mode through the real encoder (asked 2026-12-08): long push = navigation, a turn moves, the select button edits
static void encRun(CoffeeMachine&m,int ms){ for(int i=0;i<ms/10;i++){ t+=10; m.update(); } }
static void encTurn(CoffeeMachine&m,int dir){   // one detent, then a pause (the pushes ask 300 ms after a turn)
  if(dir<0){ encSet(0,1); encRun(m,10); encSet(0,0); encRun(m,10); encSet(1,0); encRun(m,10); encSet(1,1); }
  else     { encSet(1,0); encRun(m,10); encSet(0,0); encRun(m,10); encSet(0,1); encRun(m,10); encSet(1,1); }
  encRun(m,100);
}
static void encHoldLong(CoffeeMachine&m){ encSet(0,1); encRun(m,LONG_PUSH_MS+100); encSet(1,1); encRun(m,300); }   // enters / leaves the mode
static void settingsNavigation(){
  blankSettings(); pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  SettingsStore st; st.load(); SAVE(st,preinfusion,5); SAVE(st,preinfusionWait,2);
  CoffeeMachine m; t=1000; m.begin(); encRun(m,3000);
  int16_t temperature=settings(m).temperature;
  // enter: navigation on the volume
  encHoldLong(m);
  CHECK(inSettingsMode(m) && !editingParameter(m) && activeParameter(m)==PARAMETER_VOLUME);
  encRun(m,1500);
  // a turn does not change the volume: it moves, and the left turn from the first parameter wraps around to the temperature
  const int16_t volume=settings(m).volume;
  encTurn(m,-1); CHECK(activeParameter(m)==PARAMETER_TEMPERATURE && inSettingsMode(m) && !editingParameter(m) && settings(m).volume==volume);
  encRun(m,1500);
  CHECK(settings(m).temperature==temperature);
  // push of the select button (at the release): edit; no flush
  pins[PIN_SELECT_BUTTON]=0; encRun(m,100); CHECK(!editingParameter(m)); pins[PIN_SELECT_BUTTON]=1; encRun(m,100);
  CHECK(editingParameter(m) && !extractionOf(m).isActive() && !PUMPON);
  encRun(m,1500);
  // a turn changes the temperature now
  encTurn(m,1); encTurn(m,1); encTurn(m,1); CHECK(settings(m).temperature==temperature+3 && activeParameter(m)==PARAMETER_TEMPERATURE);
  // a second push validates (saved a moment later) and goes back to the navigation on the same parameter
  pins[PIN_SELECT_BUTTON]=0; encRun(m,100); pins[PIN_SELECT_BUTTON]=1; encRun(m,100);
  CHECK(inSettingsMode(m) && !editingParameter(m) && activeParameter(m)==PARAMETER_TEMPERATURE && settings(m).temperature==temperature+3);
  encRun(m,SETTINGS_SAVE_DELAY_MS+100); { const int16_t x=SettingsStore().load().temperature; CHECK(x==temperature+3); }
  // navigation wraps forward too, and follows the cycle: temperature -> volume -> pre-infusion -> warm -> limit -> wait -> flush -> temperature
  { const ActiveParameter order[]={PARAMETER_VOLUME,PARAMETER_PREINFUSION,PARAMETER_WARM,PARAMETER_FLOW_LIMIT,PARAMETER_PREINFUSION_WAIT,PARAMETER_FLUSH,PARAMETER_TEMPERATURE};
    for(int i=0;i<7;i++){ encTurn(m,1); CHECK(activeParameter(m)==order[i]); }
    for(int i=5;i>=0;i--){ encTurn(m,-1); CHECK(activeParameter(m)==order[i]); } }
  CHECK(activeParameter(m)==PARAMETER_VOLUME);
  // several notches at once (a fast turn seen by one pass): the machine goes straight to the parameter reached
  navigate(m,3); CHECK(activeParameter(m)==PARAMETER_FLOW_LIMIT);
  navigate(m,-12); CHECK(activeParameter(m)==PARAMETER_FLUSH);   // 12 back = 2 forward in a cycle of 7
  screenOf(m).settleNavigation();
  // the start button: leaves the mode and validates; the edit of a parameter is left with it
  pins[PIN_SELECT_BUTTON]=0; encRun(m,100); pins[PIN_SELECT_BUTTON]=1; encRun(m,100); CHECK(editingParameter(m));
  encTurn(m,1); CHECK(settings(m).flush==SettingsStore().load().flush+1 || settings(m).flush>0);
  const int16_t flush=settings(m).flush;
  encHoldLong(m); CHECK(inSettingsMode(m) && editingParameter(m));   // 100 ms after a turn: not a push, however long it is held
  encHoldLong(m);   // let go and held again: the long push leaves the mode, validating what was edited
  CHECK(!inSettingsMode(m) && !editingParameter(m) && activeParameter(m)==PARAMETER_VOLUME);
  encRun(m,SETTINGS_SAVE_DELAY_MS+100); { const int16_t x=SettingsStore().load().temperature; CHECK(x==temperature+3); }
  { Settings now=SettingsStore().load(); CHECK(now.flush==flush); }
  // the timeout leaves it and saves what was edited (the temperature, in an edit nobody validated)
  encHoldLong(m); CHECK(inSettingsMode(m) && !editingParameter(m));
  encTurn(m,-1); CHECK(activeParameter(m)==PARAMETER_TEMPERATURE);
  pins[PIN_SELECT_BUTTON]=0; encRun(m,100); pins[PIN_SELECT_BUTTON]=1; encRun(m,100); CHECK(editingParameter(m));
  encTurn(m,-1); encTurn(m,-1); CHECK(settings(m).temperature==temperature+1);
  encRun(m,SETTINGS_MODE_TIMEOUT_MS+500);
  CHECK(!inSettingsMode(m) && !editingParameter(m) && activeParameter(m)==PARAMETER_VOLUME);
  encRun(m,SETTINGS_SAVE_DELAY_MS+100); { const int16_t x=SettingsStore().load().temperature; CHECK(x==temperature+1); }
  // the start button leaves it from the navigation (and starts the extraction)
  encHoldLong(m); encTurn(m,1); CHECK(inSettingsMode(m));
  pushButton(m); releaseButton(m); CHECK(!inSettingsMode(m) && !editingParameter(m) && extractionOf(m).isActive());
  pushButton(m); releaseButton(m);
  encRun(m,2000);
  // the list and its availability rules (ParameterEditor::moved): CAL only after an extraction; "Time" has no pre-infusion, limit nor wait
  { ParameterEditor e; Settings x={}; x.profile = profileIndexOfSlot(0); e.begin(x);
    CHECK(e.moved(PARAMETER_VOLUME,-1)==PARAMETER_TEMPERATURE && e.moved(PARAMETER_TEMPERATURE,1)==PARAMETER_VOLUME);
    CHECK(e.moved(PARAMETER_VOLUME,1)==PARAMETER_PREINFUSION && e.moved(PARAMETER_PREINFUSION,-1)==PARAMETER_VOLUME);
    e.offerCalibration(30);
    CHECK(e.moved(PARAMETER_VOLUME,1)==PARAMETER_CALIBRATION && e.moved(PARAMETER_PREINFUSION,-1)==PARAMETER_CALIBRATION);
    e.withdrawCalibration();
    x.profile=profileIndexOfSlot(3); e.replace(x); CHECK(e.timed());
    CHECK(e.moved(PARAMETER_VOLUME,1)==PARAMETER_WARM && e.moved(PARAMETER_WARM,1)==PARAMETER_FLUSH && e.moved(PARAMETER_WARM,-1)==PARAMETER_VOLUME);
    CHECK(e.moved(PARAMETER_FLUSH,-1)==PARAMETER_WARM && e.moved(PARAMETER_VOLUME,-1)==PARAMETER_TEMPERATURE); }
  // a double push of the select button leaves the mode like a push of the encoder: from the navigation and from an edit, no flush
  auto click=[&](int after){ pins[PIN_SELECT_BUTTON]=0; encRun(m,100); pins[PIN_SELECT_BUTTON]=1; encRun(m,after); };
  encHoldLong(m); CHECK(inSettingsMode(m));
  click(100); CHECK(editingParameter(m));
  click(100); CHECK(!inSettingsMode(m) && !editingParameter(m) && !extractionOf(m).isActive() && !PUMPON);
  encRun(m,1000); CHECK(!m.snapshot().active);
  encHoldLong(m); encTurn(m,-1); click(DOUBLE_PUSH_MS+100); encTurn(m,1); temperature=settings(m).temperature;
  CHECK(editingParameter(m));
  click(100); CHECK(inSettingsMode(m) && !editingParameter(m));   // slow pushes: validated, still in the mode
  click(100); CHECK(!inSettingsMode(m) && activeParameter(m)==PARAMETER_VOLUME && !PUMPON);
  encRun(m,SETTINGS_SAVE_DELAY_MS+100); { const int16_t x=SettingsStore().load().temperature; CHECK(x==temperature); }
  printf("settings navigation: ok\n");
}
// The ring of the settings mode as it is on the screen: "count" parts, the one at "place" lit, one slice of background after each
static bool ringParts(CoffeeMachine&m,int count,int place){
  int part=0, gaps=0; bool ok=true;
  for(int i=0;i<ARC_SEGMENTS;i++){
    const ArcLook look=ringLook(screenOf(m),i);
    if(look==ARC_OFF){ gaps++; part++; } else ok = ok && look==(part==place?ARC_LIT:ARC_FAINT); }
  return ok && gaps==count && ringLook(screenOf(m),0)!=ARC_OFF; }
// The gauge of the edit: lit from 12 o'clock over value / range of the circle, faint after, without a gap
static bool ringGauge(CoffeeMachine&m,int value,int range){
  const int lit=(int)(ARC_SEGMENTS*(float)value/range+0.5f); int first=0; bool ok=true;
  while(first<ARC_SEGMENTS && ringLook(screenOf(m),first)==ARC_LIT) first++;
  for(int i=first;i<ARC_SEGMENTS;i++) ok = ok && ringLook(screenOf(m),i)==ARC_FAINT;
  return ok && abs(first-lit)<=1; }
static int ringSlices(CoffeeMachine&m){ int n=0; for(int i=0;i<ARC_SEGMENTS;i++) n+=ringLook(screenOf(m),i)!=ARC_OFF; return n; }
// The progress arc of the held encoder
static void settingsRing(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,10); SAVE(st,preinfusionWait,5); SAVE(st,volume,20); SAVE(st,temperature,93);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=1000; m.begin(); encRun(m,3000);
  auto push=[&]{ pins[PIN_SELECT_BUTTON]=0; encRun(m,100); pins[PIN_SELECT_BUTTON]=1; encRun(m,500); };
  encHoldLong(m); encRun(m,300); CHECK(ringParts(m,7,0));
  encTurn(m,1); encRun(m,200); CHECK(activeParameter(m)==PARAMETER_PREINFUSION && ringParts(m,7,1));
  // the pre-infusion: the notches are Off, Auto, 1 ml... 50 ml
  push(); CHECK(editingParameter(m) && ringGauge(m,11,51));
  encTurn(m,1); encRun(m,100); CHECK(ringGauge(m,12,51));
  for(int i=0;i<12;i++) encTurn(m,-1);
  encRun(m,200); CHECK(settings(m).preinfusion==0 && ringGauge(m,0,51));
  push(); CHECK(!editingParameter(m) && ringParts(m,6,1));   // no pre-infusion: the wait has left the cycle, and the ring
  encTurn(m,-1); encTurn(m,-1); encRun(m,200); CHECK(activeParameter(m)==PARAMETER_TEMPERATURE && ringParts(m,6,5));
  push(); CHECK(ringGauge(m,93-85,15));
  encTurn(m,1); encRun(m,300); CHECK(settings(m).temperature==94 && ringGauge(m,94-85,15));
  // the start button leaves the mode, the pump starts at once: the ring is erased at once
  arcsErased=0; pins[PIN_START_BUTTON]=0; encRun(m,60); pins[PIN_START_BUTTON]=1; CHECK(!inSettingsMode(m) && PUMPON);
  CHECK(ringSlices(m)==0 && arcsErased==1);
  while(extractionOf(m).isActive()){ t+=100; flowOf(m).in=flowOf(m).in+0.3f; m.update(); }
  encRun(m,(int)STOP_SETTLE_MS+500); CHECK(editor(m).calibrationAvailable());
  // after it CAL is one more parameter, the second one; its gauge is the one of the volume
  encHoldLong(m); encRun(m,300); CHECK(ringParts(m,7,0));
  encTurn(m,1); encRun(m,200); CHECK(activeParameter(m)==PARAMETER_CALIBRATION && ringParts(m,7,1));
  push(); CHECK(ringGauge(m,editor(m).calibrationValue(),VOLUME_MAX));
  encTurn(m,1); encRun(m,100); push();   // a weight was entered: CAL is done, back to the volume
  CHECK(activeParameter(m)==PARAMETER_VOLUME && ringParts(m,6,0));
  printf("settings ring: ok\n");
}
// The settings mode times out in the middle of a pass whose clock moves: what was set is saved SETTINGS_SAVE_DELAY_MS later, not in that very
// pass (a block operation just before the screen changes)
static void settingsTimeoutMovingClock(){
  blankSettings(); pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  CoffeeMachine m; t=1000; m.begin(); encRun(m,3000);
  encHoldLong(m); CHECK(inSettingsMode(m)); encRun(m,1500);
  pins[PIN_SELECT_BUTTON]=0; encRun(m,100); pins[PIN_SELECT_BUTTON]=1; encRun(m,100); CHECK(editingParameter(m));
  encTurn(m,1); const int16_t volume=settings(m).volume;
  const auto savedVolume=[]{ return (int16_t)SettingsStore().load().volume; };
  CHECK(savedVolume()!=volume);

  const int ops=EEPROM.blockOps;
  stubMillisStep=1;   // every reading of the clock is 1 ms later than the one before
  for(int i=0;i<1000 && inSettingsMode(m);i++) step(m,10);
  CHECK(!inSettingsMode(m) && EEPROM.blockOps==ops);   // the very pass of the timeout
  const unsigned long left=t;
  while(t-left<SETTINGS_SAVE_DELAY_MS-200) step(m,10);
  CHECK(EEPROM.blockOps==ops);
  while(t-left<SETTINGS_SAVE_DELAY_MS+200) step(m,10);
  CHECK(EEPROM.blockOps==ops+1 && savedVolume()==volume);
  stubMillisStep=0; t=(t+9)/10*10;
  printf("settings timeout, moving clock: ok\n");
}
static void holdArc(){
  blankSettings(); pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,flush,5);
  CoffeeMachine m; t=1000; m.begin(); encRun(m,3000);
  // a brush (shorter than ENCODER_HOLD_ARC_AFTER_MS): no ring at all
  encSet(0,1); encRun(m,100); CHECK(arcWanted(screenOf(m))==0 && !holdArcShown(screenOf(m))); encSet(1,1); encRun(m,300);
  CHECK(arcWanted(screenOf(m))==0 && !inSettingsMode(m));
  // held: it appears after ENCODER_HOLD_ARC_AFTER_MS, empty, and is full when the long push fires: the same share of the circle at each step
  { encSet(0,1); uint8_t last=0; int shown=0;
    while(!inSettingsMode(m)){
      encRun(m,10);
      if(!holdArcShown(screenOf(m))) continue;
      const uint8_t now=arcWanted(screenOf(m)); CHECK(now>=last && now-last<=5); last=now; shown++;   // (10 ms of 650: 3.7 segments)
    }
    CHECK(shown>=60 && last>=ARC_SEGMENTS-5); encSet(1,1); encRun(m,300); encHoldLong(m); CHECK(!inSettingsMode(m)); }
  encSet(0,1); encRun(m,ENCODER_HOLD_ARC_AFTER_MS-50); CHECK(arcWanted(screenOf(m))==0);
  encRun(m,100); const uint8_t first=arcWanted(screenOf(m)); CHECK(holdArcShown(screenOf(m)) && first>0 && first<ARC_SEGMENTS/3);   // 200 ms of 800
  encRun(m,300); const uint8_t second=arcWanted(screenOf(m)); CHECK(second>first && second<ARC_SEGMENTS*3/4);                   // 500 ms
  encRun(m,200); const uint8_t late=arcWanted(screenOf(m)); CHECK(late>second && late<=ARC_SEGMENTS && !inSettingsMode(m));       // 700 ms
  // the long push fires: the mode opens, the hold is over; the ring it filled becomes the parts at once, never erased between the two
  arcsErased=0; while(!inSettingsMode(m)) encRun(m,10);
  CHECK(!holdArcShown(screenOf(m)) && arcWanted(screenOf(m))==0 && ringParts(m,6,0));
  encSet(1,1); encRun(m,300); CHECK(arcWanted(screenOf(m))==0 && arcsErased==0);
  // one part per parameter (no pre-infusion: no wait, 6 of them), the volume lit; the ring stays, even while the encoder is held
  CHECK(ringParts(m,6,0));
  encSet(0,1); encRun(m,500); CHECK(inSettingsMode(m) && ringParts(m,6,0));
  // a short push leaves the mode, at its release (no wait for a second push), and the ring goes
  encSet(1,1); encRun(m,ENCODER_PUSH_GB_QUIET_MS+50); CHECK(!inSettingsMode(m)); encRun(m,300);
  CHECK(arcDrawn(screenOf(m))==0 && arcWanted(screenOf(m))==0 && !holdArcShown(screenOf(m)) && ringSlices(m)==0 && !arcOnScreen);
  // from an edit too: what was set is kept, no flush
  encHoldLong(m); encTurn(m,-1); pins[PIN_SELECT_BUTTON]=0; encRun(m,100); pins[PIN_SELECT_BUTTON]=1; encRun(m,100); CHECK(editingParameter(m));
  const int16_t before=settings(m).temperature; encTurn(m,1); encRun(m,400);
  encSet(0,1); encRun(m,150); encSet(1,1); encRun(m,300);
  CHECK(!inSettingsMode(m) && !editingParameter(m) && !extractionOf(m).isActive() && settings(m).temperature==before+1);
  encRun(m,SETTINGS_SAVE_DELAY_MS+100); CHECK(SettingsStore().load().temperature==before+1);
  // on the profile screen a short push keeps the profile shown and brings the usual screen back, without the settings mode
  encTurn(m,1); encTurn(m,1); encRun(m,400); CHECK(screenOf(m).profileScreen() && settings(m).profile==2);
  encSet(0,1); encRun(m,150); encSet(1,1); encRun(m,300); CHECK(!screenOf(m).profileScreen() && !inSettingsMode(m) && settings(m).profile==2);
  encTurn(m,1); encTurn(m,-1); encRun(m,400); CHECK(settings(m).profile==1);
  encSet(0,1); encRun(m,150); encSet(1,1); encRun(m,300); CHECK(!screenOf(m).profileScreen());
  // on the profile screen a long push does nothing (a turn stopped half way through a detent looks like it)
  encTurn(m,1); encRun(m,400); CHECK(screenOf(m).profileScreen());
  encHoldLong(m); CHECK(screenOf(m).profileScreen() && !inSettingsMode(m));
  encRun(m,PROFILE_NAME_SHOW_MS); CHECK(!screenOf(m).profileScreen() && !inSettingsMode(m));
  // outside the mode, without a scale, a short push does nothing (with one it tares it: tare())
  Serial.out.clear(); encSet(0,1); encRun(m,150); encSet(1,1); encRun(m,300);
  CHECK(!inSettingsMode(m) && !extractionOf(m).isActive() && Serial.out.find("TARE")==std::string::npos);
  // a turn that stops half way through the next detent, longer than a long push: no arc, no settings mode
  encTurn(m,-1); encSet(0,1);
  for(int i=0;i<150;i++){ encRun(m,10); CHECK(!holdArcShown(screenOf(m)) && !inSettingsMode(m)); }
  encSet(0,0); encRun(m,10); encSet(1,0); encRun(m,10); encSet(1,1); encRun(m,400); CHECK(!holdArcShown(screenOf(m)) && !inSettingsMode(m));
  // the long push still leaves it too
  encHoldLong(m); CHECK(inSettingsMode(m)); encHoldLong(m); CHECK(!inSettingsMode(m));
  // not while something runs: the arc of the extraction is not touched, the long push does nothing
  pressStart(m); flowOf(m).in=20.0f; encRun(m,300); CHECK(m.snapshot().active);
  const uint8_t extractionArc=arcWanted(screenOf(m)); CHECK(extractionArc>0);
  encSet(0,1); encRun(m,500); CHECK(!holdArcShown(screenOf(m)) && arcWanted(screenOf(m))==extractionArc);
  encRun(m,600); CHECK(!inSettingsMode(m) && arcWanted(screenOf(m))==extractionArc); encSet(1,1); encRun(m,300);
  CHECK(!inSettingsMode(m) && arcWanted(screenOf(m))==extractionArc);
  pressStart(m); encRun(m,3000);
  // a flush: the arc follows its time, the hold adds nothing
  pushSelect(m,PUSH_SHORT); CHECK(extractionOf(m).isFlush()); const unsigned long flushAt=t;
  encSet(0,1); encRun(m,1500);
  { const int expected=(int)((t-flushAt)*ARC_SEGMENTS/(settings(m).flush*1000UL));
    CHECK(!holdArcShown(screenOf(m)) && arcWanted(screenOf(m))+8>=expected && arcWanted(screenOf(m))<=expected+8 && !inSettingsMode(m)); }
  encSet(1,1); encRun(m,300); pushSelect(m,PUSH_SHORT); encRun(m,500);
  // an extraction that starts while the encoder is held takes the ring: the release does not wipe it
  encSet(0,1); encRun(m,500); CHECK(holdArcShown(screenOf(m)));
  pressStart(m); encRun(m,300); flowOf(m).in=20.0f; encRun(m,200); const uint8_t taken=arcWanted(screenOf(m)); CHECK(taken>0 && !holdArcShown(screenOf(m)));
  encSet(1,1); encRun(m,300); CHECK(arcWanted(screenOf(m))==taken && !inSettingsMode(m));
  pressStart(m); encRun(m,3000);
  printf("hold arc: ok\n");
}
// The scale connects: its battery ("a 80") in place of the weight for SCALE_BATTERY_SHOW_MS, then the weight
static void scaleBattery(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  CoffeeMachine m; t=1000; m.begin();
  auto feed=[&](int ms){ for(int i=0;i<ms/10;i++){ t+=10; if(t%100==0) Serial.in+="w 36.4\n"; m.update(); } };
  feed(200);
  Serial.in+="a 80\n"; feed(500);
  CHECK(scaleBatteryShown(screenOf(m))==80 && volumeTagShown(screenOf(m))==PHASE_TAG_BATTERY && volumeFieldShown(screenOf(m),0)==80);
  feed(600);
  CHECK(scaleBatteryShown(screenOf(m))==ScreenController::NO_BATTERY && volumeTagShown(screenOf(m))==PHASE_TAG_WEIGHT && volumeFieldShown(screenOf(m),0)==364);
  // and it disconnects: no more weights, the battery again for the same time
  auto idle=[&](int ms){ for(int i=0;i<ms/10;i++){ t+=10; m.update(); } };
  idle(WEIGHT_DISPLAY_TIMEOUT_MS+200);
  CHECK(scaleBatteryShown(screenOf(m))==80 && volumeTagShown(screenOf(m))==PHASE_TAG_BATTERY && volumeFieldShown(screenOf(m),0)==80);
  idle(SCALE_BATTERY_SHOW_MS);
  CHECK(scaleBatteryShown(screenOf(m))==ScreenController::NO_BATTERY && volumeTagShown(screenOf(m))!=PHASE_TAG_BATTERY);
}

// The snapshot: after every pass it says what the modules say, in every kind of pass (an
// extraction with its pre-infusion and wait, the flush, the warm up, a weighed extraction, the steaming mode and the cooldown, the
// settings mode). The modes are compared once the pass has settled: section 4 may still start the steaming mode after the snapshot.
static bool near(float a,float b){ return std::fabs(a-b)<1e-4f; }
static bool snapshotMatches(CoffeeMachine&m,bool modes=true){
  const MachineSnapshot&s=m.snapshot(); ExtractionController&x=extractionOf(m); CupCounter&c=cupOf(m); const uint32_t now=t;
  float progress=x.timedProgress(now);
  if(x.state()==EXTRACTION_PREINFUSION||x.state()==EXTRACTION_PREINFUSION_WAIT) progress=x.preinfusionProgress(now);
  else if(x.state()==EXTRACTION_FLUSHING||x.state()==EXTRACTION_WARMING) progress=x.onDemandProgress(now);
  float cup=0; const bool cupKnown=c.scaleCupGrams(now,cup);
  bool ok = s.at==now && s.temperatureValid==probeOf(m).isValid() && near(s.celsius,probeOf(m).celsius()-settings(m).tempOffset)
    && s.heaterOn==HEATERON && s.pressurePresent==pressureOf(m).present() && s.pressureValid==pressureOf(m).valid() && near(s.bar,pressureOf(m).bar())
    && s.state==x.state() && s.active==x.isActive() && s.weighed==x.weighed() && s.settlePending==x.settlePending()
    && s.noWaterError==x.hasNoWaterError() && s.tankEmpty==(s.waterPercent==0)
    && s.resultHasGraph==(s.pressureCurve.tenths!=nullptr && s.pressureCurve.count>=2 && probeOf(m).isValid()) && s.volumeTenths==x.volumeTenths() && s.durationSeconds==x.durationSeconds()
    && s.phaseSecondsLeft==x.phaseSecondsLeft() && s.preinfusionTenths==x.preinfusionTenths() && near(s.netVolumeMl,x.netVolumeMl())
    && near(s.lossMl,x.loss()) && near(s.waitElapsedSeconds,x.waitElapsedSeconds(now)) && near(s.waitTotalSeconds,x.waitTotalSeconds())
    && near(s.phaseProgress,progress) && s.scaleReady==c.scaleReady(now) && s.scaleShown==c.scaleShown(now) && near(s.scaleGrams,c.scaleGrams())
    && s.cupWeighed==cupKnown && near(s.cupGrams,cupKnown?cup:0.0f) && s.scaleBattery==scaleBatteryHeld(m) && s.scaleBatteryKnown==scaleBatteryKnown(m);
  if(modes) ok = ok && s.steaming==isSteaming(m) && s.cooldown==cooldownRunning(m) && s.standby==isStandby(m)
    && settingsModeOn(screenOf(m))==inSettingsMode(m)
    && s.calibrating==calibrationOf(m).active() && s.calOffered==editor(m).calibrationAvailable()
    && s.settingsLossMl==inForce(m).loss && settings(m).loss==inForce(m).loss && s.lastActivityAt==modesOf(m).lastActivityAt();
  return ok;
}
// The select button through the pins when the flush is REFUSED (the hold is armed before the machine answers, so the long
// push and the second push must still do nothing): the calibration of a step, then the no-water error
static void selectRefused(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1;
  CoffeeMachine m; t=1000; m.begin(); step(m,100);
  // a calibration step runs: the push stops it and starts nothing; held, then released, nothing
  Serial.out.clear(); for(int i=0;i<5;i++) pressureWindows(m,0.0f,16); Serial.in="c opv\n"; step(m,20); CHECK(calibrationOf(m).active());
  selectFor(m,0,100); CHECK(!calibrationOf(m).active() && !extractionOf(m).isActive() && !PUMPON);
  selectFor(m,0,LONG_PUSH_MS); CHECK(!m.snapshot().active && !PUMPON && !inSettingsMode(m));   // held: no warm up
  selectFor(m,1,100); CHECK(!m.snapshot().active && !PUMPON);
  selectFor(m,1,600);
  // the same, but pushed again right after the release: that push is a normal one, it flushes
  Serial.out.clear(); for(int i=0;i<5;i++) pressureWindows(m,0.0f,16); Serial.in="c opv\n"; step(m,20); CHECK(calibrationOf(m).active());
  selectFor(m,0,100); selectFor(m,1,100); CHECK(!calibrationOf(m).active() && !extractionOf(m).isActive());
  selectFor(m,0,100); CHECK(extractionOf(m).isFlush() && PUMPON && !extractionOf(m).isWarming());
  selectFor(m,1,600); selectFor(m,0,100); selectFor(m,1,600); CHECK(!m.snapshot().active && !PUMPON);
  // no water: the extraction ends in the error, the push is refused, held or doubled it still does nothing
  pressStart(m); for(int i=0;i<(int)(NO_FLOW_TIMEOUT_MS/100)+5;i++){ t+=100; m.update(); }
  for(unsigned long ms=0;ms<NO_WATER_PAUSE_MAX_MS+2000;ms+=1000){ t+=1000; m.update(); }
  CHECK(!m.snapshot().active && m.snapshot().noWaterError && !PUMPON);
  selectFor(m,0,100); CHECK(!m.snapshot().active && !PUMPON);
  selectFor(m,0,LONG_PUSH_MS); CHECK(!m.snapshot().active && !PUMPON && !extractionOf(m).isWarming());
  selectFor(m,1,100); selectFor(m,0,100); CHECK(!m.snapshot().active && !PUMPON);   // pushed again within DOUBLE_PUSH_MS
  selectFor(m,1,600); CHECK(!m.snapshot().active && !PUMPON && m.snapshot().noWaterError);
  printf("select refused: ok\n");
}
static void snapshot(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,10); SAVE(st,preinfusionWait,4); SAVE(st,volume,20);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1);
  CoffeeMachine m; t=1000; m.begin(); flowOf(m).in=0; flowOf(m).out=0; flowOf(m).rate=0;
  int bad=0; bool seen[EXTRACTION_ERROR_NO_WATER+1]={}; bool preArc=false, waitArc=false, onDemandArc=false;
  auto pass=[&](unsigned long dt){ t+=dt; m.update(); if(!snapshotMatches(m,false)) bad++;
    const MachineSnapshot&s=m.snapshot(); seen[s.state]=true;
    if(s.state==EXTRACTION_PREINFUSION && s.phaseProgress>0.5f) preArc=true;
    if(s.state==EXTRACTION_PREINFUSION_WAIT && s.phaseProgress>0.5f) waitArc=true;
    if((s.state==EXTRACTION_FLUSHING||s.state==EXTRACTION_WARMING) && s.phaseProgress>0.2f) onDemandArc=true; };
  for(int i=0;i<10;i++) pass(20);
  CHECK(snapshotMatches(m) && m.snapshot().temperatureValid && !m.snapshot().active);
  // an extraction with its pre-infusion and its wait, without the scale, then the water after the stop
  pressStart(m); { float in=0;
    for(int i=0;i<4000 && extractionOf(m).isActive();i++){
      const ExtractionState s=extractionOf(m).state();
      if(s==EXTRACTION_PREINFUSION||s==EXTRACTION_RUNNING){ in+=0.05f; flowOf(m).in=in; flowOf(m).rate=300; } else flowOf(m).rate=0;
      pass(10); } }
  flowOf(m).rate=0; for(int i=0;i<300;i++) pass(10);
  CHECK(seen[EXTRACTION_PREINFUSION] && seen[EXTRACTION_PREINFUSION_WAIT] && seen[EXTRACTION_RUNNING] && seen[EXTRACTION_FINISHED]);
  CHECK(preArc && waitArc && m.snapshot().volumeTenths>0 && m.snapshot().netVolumeMl>0 && !m.snapshot().settlePending);
  // the flush, then the warm up
  startFlush(m); for(int i=0;i<200 && extractionOf(m).isActive();i++){ flowOf(m).in=flowOf(m).in+0.03f; pass(10); }
  startWarm(m); for(int i=0;i<3000 && extractionOf(m).isActive();i++){ flowOf(m).in=flowOf(m).in+0.03f; flowOf(m).rate=300; pass(10); }
  flowOf(m).rate=0; for(int i=0;i<10;i++) pass(10);
  CHECK(seen[EXTRACTION_FLUSHING] && seen[EXTRACTION_WARMING] && onDemandArc && snapshotMatches(m));
  // the settings mode, navigation then edit
  toggleSettings(m); pass(10); CHECK(snapshotMatches(m) && settingsModeOn(screenOf(m)));
  toggleEdit(m); pass(10); CHECK(snapshotMatches(m));
  toggleEdit(m); leaveSettings(uiOf(m)); pass(10); CHECK(snapshotMatches(m) && !settingsModeOn(screenOf(m)));
  // a weighed extraction: the scale, its battery, the weight in the cup
  { float cup=0, base=120.0f;
    auto weigh=[&](){ if(Serial.out.find("TARE\n")!=std::string::npos){ base=-cup; Serial.out.clear(); }
                      if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",base+cup); Serial.in+=s; } };
    for(int i=0;i<50;i++){ weigh(); pass(10); }
    Serial.in+="a 80\n"; for(int i=0;i<20;i++){ weigh(); pass(10); }
    CHECK(m.snapshot().scaleReady && m.snapshot().scaleShown && m.snapshot().scaleBatteryKnown && m.snapshot().scaleBattery==80);
    pressStart(m); for(int i=0;i<30 && !extractionOf(m).isActive();i++){ weigh(); pass(10); }
    CHECK(extractionOf(m).isActive()); bool cupSeen=false; float in=flowOf(m).in;
    for(int i=0;i<4000 && extractionOf(m).isActive();i++){
      const ExtractionState s=extractionOf(m).state();
      if(s==EXTRACTION_PREINFUSION||s==EXTRACTION_RUNNING){ in+=0.05f; flowOf(m).in=in; flowOf(m).rate=300; } else flowOf(m).rate=0;
      if(s==EXTRACTION_RUNNING) cup+=0.02f;
      weigh(); pass(10);
      if(m.snapshot().state==EXTRACTION_RUNNING && m.snapshot().cupWeighed && m.snapshot().cupGrams>1.0f) cupSeen=true; }
    flowOf(m).rate=0; for(int i=0;i<600;i++){ weigh(); pass(10); }
    CHECK(cupSeen && m.snapshot().weighed && snapshotMatches(m)); }
  Serial.in.clear();
  // the steaming mode, then the cooldown
  steamOn(m); pass(10); CHECK(snapshotMatches(m) && m.snapshot().steaming);
  probeAt(140); for(int i=0;i<20;i++) pass(100);
  steamOff(m); pass(10); CHECK(snapshotMatches(m) && m.snapshot().cooldown && !m.snapshot().steaming);
  for(int i=0;i<50;i++){ flowOf(m).in=flowOf(m).in+0.5f; pass(100); }
  probeAt(93.0); for(int i=0;i<3000 && cooldownRunning(m);i++) pass(100);
  CHECK(snapshotMatches(m) && !m.snapshot().cooldown);
  CHECK(bad==0);
  printf("snapshot: ok\n");
}

// The tare (asked by the user 2026-12-08): the machine asks for it with the console line TARE (the ESP32 bridge or the phone app tares
// the scale): at a short push of the encoder at rest, and at the start button when the scale does not read 0. The pump does NOT wait
// for it (asked by the user 2026-12-21): it is on in the very pass of the push, and the zero of the cup is taken again when the tared
// weight arrives (volume/ScaleVolume.h; the stop on the target weight: startOnTare(), test_scale_volume).
static void tare(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  CoffeeMachine m; t=1000; m.begin();
  float weight=120.0f;   // what the scale reads (nobody tares it here: the test answers by hand)
  auto pass=[&](){ t+=10; if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",weight); Serial.in+=s; }
                   if(PUMPON) flowOf(m).in+=0.01f; m.update(); };
  auto feed=[&](int ms){ for(int i=0;i<ms/10;i++) pass(); };
  auto finish=[&](){ extractionOf(m).stop(EXTRACTION_FINISHED); pins[PIN_START_BUTTON]=1; feed(SCALE_SETTLE_MS+EXTRACTION_RESULT_DISPLAY_MS+500); };
  ScaleVolume &scale=scaleVolumeOf(m);
  feed(1000); CHECK(cupOf(m).scaleReady(t));
  // a short push of the encoder at rest asks for a tare, and does nothing else
  Serial.out.clear(); encSet(0,1); feed(150); encSet(1,1); feed(300);
  CHECK(Serial.out=="TARE\n" && !inSettingsMode(m) && !extractionOf(m).isActive());

  // the start button, a cup of 120 g on the scale: the pump is on in the very pass that takes the push (the SSR and its level; the
  // dimmer module gets the level in that pass too), and the line TARE is printed in it. Nothing waits for the tared weight.
  Serial.out.clear(); pins[PIN_START_BUTTON]=0;
  int passes=0; bool startedInOnePass=false;
  for(;passes<20 && !PUMPON;passes++){
    const bool before=extractionOf(m).isActive() || Serial.out.size()>0;
    pass();
    startedInOnePass=!before && PUMPON && pins[PIN_VALVE_RELAY]==1 && extractionOf(m).pumpLevel()>0 && said()=="TARE\n" && m.snapshot().active;
  }
  CHECK(startedInOnePass && passes<=(int)(PUSH_BUTTON_DEBOUNCE_MS/10)+2);   // (the passes before it: the debounce of the button)
  CHECK(extractionOf(m).state()==EXTRACTION_RUNNING && cupOf(m).startedWeighed() && scale.tareGrams()==120.0f);
  feed(40); CHECK(stubDimmer.regs[0x10]==extractionOf(m).pumpLevel() && stubDimmer.regs[0x10]>0);
  pins[PIN_START_BUTTON]=1;
  // until the tared weight arrives the zero is the weight at the start: the cup reads 0, the screen the scale as it is
  feed(250); CHECK(m.snapshot().cupWeighed && m.snapshot().cupGrams==0.0f && m.snapshot().scaleGrams==120.0f && !scale.disturbed());
  // the tared weight, 300 ms after the push: the zero again. The fall of 120 g is not a cup taken away
  weight=0.0f; feed(100);
  CHECK(scale.tareGrams()==0.0f && !scale.disturbed() && extractionOf(m).weighed() && PUMPON);
  CHECK(m.snapshot().cupWeighed && m.snapshot().cupGrams==0.0f && m.snapshot().scaleGrams==0.0f && m.snapshot().volumeTenths==0);
  feed(1000); CHECK(!scale.disturbed() && !cupOf(m).scaleLost() && PUMPON);
  // during the extraction a short push of the encoder asks nothing (the weight must not jump)
  Serial.out.clear(); encSet(0,1); feed(150); encSet(1,1); feed(300); CHECK(Serial.out.find("TARE")==std::string::npos);
  finish();

  // already at 0: no tare, and the same start at once
  weight=0.2f; feed(300); Serial.out.clear(); pressStart(m);
  CHECK(extractionOf(m).isActive() && PUMPON && Serial.out.find("TARE")==std::string::npos);
  feed(TARE_WINDOW_MS/2); weight=0.0f; feed(300); CHECK(scale.tareGrams()==0.2f && !scale.disturbed());   // (no tare was asked: no new zero)
  finish();

  // a second push shortly after the start, before the tared weight came: it stops the extraction, as any push during one does
  weight=50.0f; feed(300); Serial.out.clear(); pressStart(m);
  CHECK(extractionOf(m).isActive() && PUMPON && Serial.out=="TARE\n");   // (a gesture between two passes: started with no pass at all)
  feed(200); pressStart(m);
  CHECK(!PUMPON && extractionOf(m).endReason()==END_USER);
  weight=0.0f; feed(300);   // the tare arrives over the measure of the drops: the result does not move
  CHECK(scale.tareGrams()==50.0f && extractionOf(m).volumeMl()==0);
  finish();

  // no tare comes: nothing changes, the zero is the weight at the start
  weight=50.0f; feed(300); pressStart(m); CHECK(PUMPON);
  feed(TARE_WINDOW_MS+1500);
  CHECK(extractionOf(m).isActive() && extractionOf(m).weighed() && scale.tareGrams()==50.0f && !scale.disturbed() && m.snapshot().cupGrams==0.0f);
  finish();

  // the tare comes after TARE_WINDOW_MS: a weight that falls, as a cup taken away (the cup is estimated, then the flow sensors go on)
  weight=50.0f; feed(300); pressStart(m); feed(TARE_WINDOW_MS+200); CHECK(!scale.disturbed());
  weight=0.0f; feed(300);
  CHECK(scale.disturbed() && scale.tareGrams()==50.0f && extractionOf(m).weighed() && PUMPON);
  feed(SCALE_DISTURB_MAX_MS+500);
  CHECK(cupOf(m).scaleLost() && !extractionOf(m).weighed() && extractionOf(m).isActive() && PUMPON);
  finish();

  // The clock of the board moves during a pass: the extraction that starts in the gestures reads it BEFORE the pass reads its own, and
  // must not be taken for an old start (the pre-infusion ended at once and "no water" was declared: asked by the user 2026-12-09)
  weight=50.0f; feed(300); pins[PIN_START_BUTTON]=0;
  for(int i=0;i<10 && !extractionOf(m).isActive();i++){ stubMillisStep=1; if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",weight); Serial.in+=s; } t+=10; m.update(); stubMillisStep=0; }
  t=(t+9)/10*10;   // the clock that moved during the pass is a multiple of 10 ms again (feed() sends the weights on the hundreds)
  CHECK(extractionOf(m).isActive() && !extractionOf(m).paused() && !extractionOf(m).hasNoWaterError());
  pins[PIN_START_BUTTON]=1; weight=0.0f; feed(200);
  CHECK(extractionOf(m).isActive() && !extractionOf(m).paused() && PUMPON && scale.tareGrams()==0.0f);
  finish();

  // whoever reads the console stalls at the push: the line TARE is printed as with the pump on, the pass that starts the pump waits
  // no longer than any pass of an extraction may (platform/ConsoleOut.h), and the pump is on at its end
  weight=50.0f; feed(300); Serial.room=0; pins[PIN_START_BUTTON]=0;
  unsigned long longest=0;
  for(int i=0;i<10 && !PUMPON;i++){ const unsigned long before=t; pass(); if(t-before-10>longest) longest=t-before-10; }
  CHECK(PUMPON && longest==CONSOLE_PASS_BUSY_MS);
  Serial.room=1<<20; pins[PIN_START_BUTTON]=1; feed(100);
  finish(); Serial.in.clear(); Serial.out.clear();
  printf("tare: ok\n");
}

// The stop on the target WEIGHT of an extraction whose scale is tared after the start, against a twin that starts on a scale at 0:
// 3 ml/s through a puck that holds the first puckMl (nothing falls before), 80 % of the rest in the cup. The bridge tares the scale
// tareAfterMs after the line TARE (never: -1).
struct TaredRun { unsigned volume=0; float cup=0, atTare=-1, loss=0; std::vector<int> curve; std::string line; bool tareAsked=false, disturbed=false, lost=false; EndReason reason=END_NONE; };
static TaredRun taredRun(float base,int tareAfterMs,float puckMl){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,30);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1); Serial.in.clear(); Serial.out.clear();
  TaredRun r; float cup=0; long tareAt=-1;
  CoffeeMachine m; t=(t/100+20)*100; m.begin();
  auto pass=[&](){ t+=10;
    if(Serial.out.find("TARE\n")!=std::string::npos){ r.tareAsked=true; Serial.out.clear(); if(tareAfterMs>=0) tareAt=(long)t+tareAfterMs-10; }
    if(tareAt>=0 && (long)t>=tareAt){ r.atTare=cup; base=-cup; tareAt=-1; }   // the scale is tared: it shows the weight since now
    if(PUMPON){ flowOf(m).in+=0.03f; const float through=flowOf(m).in-puckMl; if(through>0) cup=through*0.8f; }
    if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",base+cup); Serial.in+=s; }
    m.update();
    if(scaleVolumeOf(m).disturbed()) r.disturbed=true; };
  for(int i=0;i<100;i++) pass();
  pressStart(m); CHECK(PUMPON);
  for(int i=0;i<9000 && extractionOf(m).isActive();i++) pass();
  for(int i=0;i<(int)(SCALE_SETTLE_MS/10)+400;i++) pass();   // the drops are measured, then the line and the curve are written
  r.volume=extractionOf(m).volumeMl(); r.cup=cup; r.loss=inForce(m).loss; r.lost=cupOf(m).scaleLost(); r.reason=extractionOf(m).endReason();
  // the line of the journal and the weight of its curve (tenths of g between two samples), as the console gives them
  Serial.out.clear(); Serial.in="j"; for(int i=0;i<200 || consoleOf(m).sendingJournal();i++){ t+=10; m.update(); if(i>100000) break; }
  const size_t first=Serial.out.find("#"); if(first!=std::string::npos) r.line=Serial.out.substr(first,Serial.out.find("\n",first)-first);
  size_t at=Serial.out.find("| weight ");
  if(at!=std::string::npos){ at+=9; while(at<Serial.out.size()){ r.curve.push_back(atoi(Serial.out.c_str()+at)); at=Serial.out.find_first_of(",|\n",at); if(at==std::string::npos || Serial.out[at]!=',') break; at++; } }
  Serial.in.clear(); Serial.out.clear();
  return r;
}
static void startOnTare(){
  const TaredRun zero=taredRun(0.0f,-1,12.0f);   // the twin: the scale at 0, no tare asked
  CHECK(!zero.tareAsked && zero.reason==END_TARGET && !zero.lost && !zero.disturbed && zero.curve.size()>10);
  CHECK(zero.volume>=27 && zero.volume<=32 && zero.line.find(" cal ")!=std::string::npos);
  printf("start on a tare, target 30 g: from 0 cup %.2f g, result %u | %s\n",zero.cup,zero.volume,zero.line.c_str());
  // a cup of 120 g, tared 300 ms and 1.5 s after the start: the same stop, the same result, the same line of the journal (the loss
  // corrected by the weight the same way) and the same curve of the weight: the fall of the tare is nowhere in it
  const int after[2]={300,1500};
  for(int k=0;k<2;k++){
    const TaredRun r=taredRun(120.0f,after[k],12.0f);
    int lowest=0; for(int v:r.curve) lowest=min(lowest,v);
    printf("  tared %4d ms after the start: cup %.2f g, result %u, lowest step of the curve %d\n",after[k],r.cup,r.volume,lowest);
    CHECK(r.tareAsked && r.atTare==0.0f && r.reason==END_TARGET && !r.lost && !r.disturbed);
    CHECK(fabsf(r.cup-zero.cup)<=0.05f && r.volume==zero.volume && r.loss==zero.loss);
    CHECK(r.curve==zero.curve && lowest>=0 && r.line==zero.line);
  }
  // the tare never comes: the zero stays the weight at the start, the same again
  { const TaredRun r=taredRun(120.0f,-1,12.0f);
    CHECK(r.tareAsked && r.reason==END_TARGET && !r.lost && !r.disturbed && fabsf(r.cup-zero.cup)<=0.05f && r.volume==zero.volume && r.curve==zero.curve); }
  // the tare comes after TARE_WINDOW_MS: the cup taken away (disturbed, then lost: the flow sensors end the extraction, no calibration)
  { const TaredRun r=taredRun(120.0f,(int)TARE_WINDOW_MS+300,12.0f);
    CHECK(r.tareAsked && r.disturbed && r.lost && r.reason==END_TARGET && r.line.find(" cal ")==std::string::npos); }
  // What is lost: water without a puck falls from the start, and what is in the cup when the scale is tared is not counted. The cup
  // ends over the one of the twin by that much, no more; the curve steps back by it once, not by the weight of the cup.
  { const TaredRun plain=taredRun(0.0f,-1,0.0f);
    const TaredRun r=taredRun(120.0f,1500,0.0f);
    int lowest=0; for(int v:r.curve) lowest=min(lowest,v);
    printf("  water from the start, tared after 1.5 s: %.2f g not counted, cup %.2f g (%.2f g from 0), result %u, lowest step of the curve %d\n",
           r.atTare,r.cup,plain.cup,r.volume,lowest);
    CHECK(r.reason==END_TARGET && !r.lost && !r.disturbed && r.atTare>2.0f && r.atTare<=2.4f*TARE_WINDOW_MS/1000.0f);
    CHECK(fabsf((r.cup-plain.cup)-r.atTare)<=0.5f && fabsf((float)r.volume-(r.cup-r.atTare))<=1.0f);
    CHECK(lowest>=-(int)(r.atTare*10.0f)-1); }
  printf("start on a tare: ok\n");
}

// The writes to the data flash done BEFORE the pump starts (decided by the user: the settings in force, the line and the curve of the
// last extraction, what it taught): how many block operations a start can do, each about 50 ms on the board. The worst realistic
// case: a long weighed extraction with the pressure (the longest curve, 90 s), counted from 1 bar (barloss and the first drop learned
// by the weight), has just ended its measure of the drops; a setting is changed and the start button pushed before the storage had
// a pass to write anything.
static void writesBeforeThePump(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,95);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=(t/100+20)*100; m.begin();
  float cup=0, bar=0;
  auto pass=[&](){
    if(PUMPON){ flowOf(m).in+=0.02f; bar=min(9.0f,bar+0.05f); const float through=flowOf(m).in-12.0f; if(through>0) cup=through*0.5f; } else bar=max(0.0f,bar-0.2f);
    if((t+10)%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; }
    if((t+10)%20==0){ const float ratio=PRESSURE_ZERO_RATIO+bar*PRESSURE_SPAN_RATIO/PRESSURE_FULL_SCALE_BAR;
      stubPressureCount=1; stubPressureWindows[0].count=PRESSURE_WINDOW_SAMPLES; stubPressureWindows[0].sum=(uint32_t)(ratio*16384.0f*PRESSURE_WINDOW_SAMPLES); }
    t+=10; m.update(); };
  for(int i=0;i<100;i++) pass();
  // nothing waits: a start writes nothing
  int ops=EEPROM.blockOps; pressStart(m); CHECK(PUMPON && EEPROM.blockOps==ops);
  for(int i=0;i<11500 && extractionOf(m).isActive();i++) pass();
  CHECK(extractionOf(m).endReason()==END_TARGET && extractionOf(m).durationSeconds()>=90 && extractionOf(m).weighed());
  ops=EEPROM.blockOps;
  for(int i=0;i<1000 && extractionOf(m).settlePending();i++) pass();   // the very pass that ends the measure: nothing is written in it
  CHECK(!m.snapshot().settlePending && EEPROM.blockOps==ops && journalOf(m).writePending());
  turnActive(m,1); screenOf(m).leaveProfileScreen();   // (a turn at rest: another profile, a setting in force that changes)
  pressStart(m);
  const int worst=EEPROM.blockOps-ops;
  printf("writes before the pump, worst case: %d block operations (about %d ms on the board)\n",worst,worst*50);
  // here: the settings, the line, its curve (2: it lies over two blocks), barloss. The most by the code: 7 (a curve over two blocks
  // whose head is in a third, and the first drop learned too)
  CHECK(PUMPON && worst>=4 && worst<=7);
  extractionOf(m).stop(EXTRACTION_FINISHED); journalOf(m).forget(); stubPressureCount=0;
  for(int i=0;i<300;i++){ t+=20; m.update(); }
  Serial.in.clear(); Serial.out.clear();
}

// No journal line holds the weight entered for a CAL that was withdrawn (it was never validated)
static bool journalHasCal(int16_t grams){
  Journal jj; JournalEntry je;
  for(int i=0;i<4;i++){ if(jj.read(i,je) && je.cal==grams) return true; }
  return false;
}

// A CAL withdrawn while the settings mode is on it (a weight entered, not validated) must not be validated later: its weight would
// correct the loss against the net volume of ANOTHER extraction. The interface goes back to the volume. Here the phone withdraws it:
// a setting changed from the console replaces the settings, the estimate of CAL was made with the old ones.
static void calWithdrawnThenValidated(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=1000; m.begin();
  runAuto(m);   // extraction A, no scale: CAL offered
  CHECK(editor(m).calibrationAvailable() && calOffered(m));
  toggleSettings(m); CHECK(inSettingsMode(m));   // the settings mode, CAL, a weight entered
  gotoParam(m,PARAMETER_CALIBRATION); CHECK(activeParameter(m)==PARAMETER_CALIBRATION);
  toggleEdit(m); turnActive(m,-10); CHECK(editor(m).calibrationChanged());
  const int16_t entered=editor(m).calibrationValue();
  const float lossBefore=inForce(m).loss;
  Serial.in="s flush 3\n"; step(m,20); CHECK(Serial.out.find("OK flush 3")!=std::string::npos);   // the phone changes a setting
  CHECK(!calOffered(m) && !editor(m).calibrationAvailable());   // CAL withdrawn...
  CHECK(activeParameter(m)==PARAMETER_VOLUME && !inputOf(m).editing());   // ...and no longer selected, nor edited
  CHECK(inForce(m).loss==lossBefore);
  if(inSettingsMode(m)) toggleSettings(m);   // the user leaves the settings mode (long push of the encoder)
  CHECK(!inSettingsMode(m) && inForce(m).loss==lossBefore);
  pressStart(m); CHECK(extractionOf(m).isActive());   // extraction B: its start validates nothing of A either
  toggleSettings(m); toggleSettings(m);
  CHECK(inForce(m).loss==lossBefore);
  extractionOf(m).stop(EXTRACTION_FINISHED); for(int i=0;i<(int)(STOP_SETTLE_MS/20)+25;i++) step(m,20);
  CHECK(!journalHasCal(entered));
  Serial.in.clear(); Serial.out.clear();
  printf("calWithdrawnThenValidated: ok\n");
}

// Variant: the control withdraws CAL alone (a warm up it was asked for restarts the counters of the water), and the interface learns it
// from the snapshot while CAL is being edited. CAL must not stay selected, or the start of the next extraction would validate it with
// the weight entered for A.
static void calWithdrawnValidatedAtNextStart(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=1000; m.begin();
  runAuto(m);
  toggleSettings(m); gotoParam(m,PARAMETER_CALIBRATION); toggleEdit(m); turnActive(m,-10);
  CHECK(activeParameter(m)==PARAMETER_CALIBRATION && editor(m).calibrationChanged());
  const int16_t entered=editor(m).calibrationValue();
  const float lossBefore=inForce(m).loss;
  controlOf(m).selectPushed(true);   // (the request alone: the interface sends no warm up from the settings mode)
  CHECK(extractionOf(m).isWarming() && !calOffered(m));
  step(m,20);   // the snapshot says the offer is gone
  CHECK(!editor(m).calibrationAvailable() && activeParameter(m)==PARAMETER_VOLUME && !inputOf(m).editing());
  pressStart(m); step(m,20);   // the warm up stopped by the start button: the settings mode ends, the volume is selected
  CHECK(!m.snapshot().active && !inSettingsMode(m) && activeParameter(m)==PARAMETER_VOLUME && !editor(m).calibrationAvailable());
  for(int i=0;i<(int)(STOP_SETTLE_MS/20)+25;i++) step(m,20);
  CHECK(inForce(m).loss==lossBefore);
  pressStart(m);   // the next extraction
  CHECK(extractionOf(m).isActive() && inForce(m).loss==lossBefore);
  CHECK(!journalHasCal(entered));
  extractionOf(m).stop(EXTRACTION_FINISHED); Serial.in.clear(); Serial.out.clear();
  printf("calWithdrawnValidatedAtNextStart: ok\n");
}

// The control alone (MachineRequests::cupWeightEntered()): a weight is refused when no CAL is offered or while the water runs, whatever
// the interface sends; the offer stays for a weight entered later
static void weightWithoutOffer(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  CoffeeMachine m; t=1000; m.begin();
  const float loss=inForce(m).loss;
  controlOf(m).cupWeightEntered(5,true);   // nothing offered yet
  CHECK(inForce(m).loss==loss && !calOffered(m));
  runAuto(m); CHECK(calOffered(m));
  controlOf(m).selectPushed(false); CHECK(extractionOf(m).isFlush());   // a flush keeps the offer...
  controlOf(m).cupWeightEntered(5,true);                                 // ...but no weight while it runs
  CHECK(inForce(m).loss==loss && calOffered(m) && !journalHasCal(5));
  extractionOf(m).stop(EXTRACTION_FINISHED);
  printf("weightWithoutOffer: ok\n");
}

// A weight entered in CAL, then a step of the pressure calibration asked from the console, then the settings mode left: the pump of the
// step runs, so nothing is written, and the weight is dropped as it is while water runs. The step goes on.
static void weightDuringPressureCalibration(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=1000; m.begin();
  runAuto(m); for(int i=0;i<200;i++) step(m,20);   // CAL is offered, and everything the extraction had to write is written
  pressureWindows(m,0.0f,3);
  controlOf(m).activity(t);   // (the gestures of the tests do not go through the pins: the settings mode must not time out)
  toggleSettings(m); gotoParam(m,PARAMETER_CALIBRATION); toggleEdit(m); turnActive(m,-10);
  CHECK(activeParameter(m)==PARAMETER_CALIBRATION && editor(m).calibrationChanged());
  const int16_t entered=editor(m).calibrationValue();
  const float lossBefore=inForce(m).loss;

  Serial.in="c filter\n"; step(m,20); flowOf(m).in+=0.5f; step(m,20);
  CHECK(PUMPON && calibrationOf(m).active() && inSettingsMode(m));
  const int ops=EEPROM.blockOps; toggleSettings(m);   // the user leaves the mode (push of the encoder)
  CHECK(EEPROM.blockOps==ops && PUMPON && calibrationOf(m).active());
  CHECK(!inSettingsMode(m) && activeParameter(m)==PARAMETER_VOLUME && !editor(m).calibrationAvailable());
  CHECK(inForce(m).loss==lossBefore);

  // The step over: the weight does not come back, neither in the menu nor at the next start, and it is in no line
  Serial.in="c stop\n"; for(int i=0;i<200;i++) step(m,20);
  CHECK(!PUMPON && !editor(m).calibrationAvailable());
  pressStart(m); CHECK(extractionOf(m).isActive() && !calOffered(m) && inForce(m).loss==lossBefore && !journalHasCal(entered));
  extractionOf(m).stop(EXTRACTION_FINISHED); stubPressureCount=0; Serial.in.clear(); Serial.out.clear();
  printf("weight during a pressure calibration: ok\n");
}
// The steps of the regulation of the pump are on a fixed grid of PRESSURE_CONTROL_PERIOD_MS (asked by the user 2026-12-09): passes of
// the loop of every length (a long one of 31 ms among them) delay a step, never the ones after it; a pass longer than a period starts
// the grid again from its end, without a burst of steps to catch up
static void regulationGrid(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,volume,200);
  int idx=-1; for(int i=0;i<64;i++){ if(strcmp(profileAt(i).id,"constant_flow")==0){ idx=i; break; } }
  CHECK(idx>=0); SAVE(st,profile,idx); SAVE(st,preinfusion,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<20;i++){ t+=10; m.update(); }
  pressStart(m); float in=0;
  for(int i=0;i<200 && !pumpRegulated(m);i++){ t+=10; in+=0.03f; flowOf(m).in=in; flowOf(m).rate=300; m.update(); }
  CHECK(extractionOf(m).isActive() && pumpRegulated(m));
  const uint32_t origin=pumpControlAt(m);
  const int lengths[]={1,3,7,2,31,1,1,5,13,2,1,1,19,4,1};   // ms: the passes of the loop, one of 31 ms
  int steps=0, offGrid=0; uint32_t last=origin; const unsigned long start=t;
  for(int i=0;t-start<10000;i++){
    t+=lengths[i%15]; in+=lengths[i%15]*0.003f; flowOf(m).in=in; m.update();
    const uint32_t due=pumpControlAt(m);
    if(due!=last){ steps++; if((due-origin)%PRESSURE_CONTROL_PERIOD_MS!=0) offGrid++; last=due; }
  }
  CHECK(extractionOf(m).isActive());
  CHECK(offGrid==0);                                                  // every step on the grid...
  CHECK(steps>=10000/(int)PRESSURE_CONTROL_PERIOD_MS-1 && steps<=10000/(int)PRESSURE_CONTROL_PERIOD_MS+1);   // ...and none lost: 200 in 10 s
  // a pass longer than a period: one step at its end, the grid starts again from there (no burst)
  t+=130; m.update(); const uint32_t restart=pumpControlAt(m); CHECK(restart==t);
  int burst=0; for(int i=0;i<10;i++){ t+=1; m.update(); if(pumpControlAt(m)!=restart) burst++; }
  CHECK(burst==0);
  t+=PRESSURE_CONTROL_PERIOD_MS-10; m.update(); CHECK(pumpControlAt(m)==restart+PRESSURE_CONTROL_PERIOD_MS);
  extractionOf(m).stop(EXTRACTION_FINISHED); for(int i=0;i<700;i++){ t+=10; m.update(); }
  printf("regulation grid: ok\n");
}

// The graph of the pressure on the result screen
static std::string lastGraph(){ for(size_t i=calls.size();i-->0;) if(startsWith(calls[i],"graph(")) return calls[i]; return ""; }
// The two lines over the graph of a past coffee, those drawn last
static std::string pastLines(){ for(size_t i=calls.size();i-->0;) if(startsWith(calls[i],"past(")) return calls[i]; return ""; }
static int graphsDrawn(){ int n=0; for(auto&c:calls) if(startsWith(c,"graph(")) n++; return n; }
static bool rowDrawn(){ for(auto&c:calls) if(startsWith(c,"temp(")) return true; return false; }   // the temperature
static bool anyPressure(){ for(auto&c:calls) if(startsWith(c,"lpres(")||startsWith(c,"spres(")) return true; return false; }
static void passWithPressure(CoffeeMachine&m,float bar){ pressureWindows(m,bar,1); }   // a pass of 20 ms, the time of one window of the transducer
// The cup is full at once: the extraction in progress ends on its target, so the recall of the past coffees shows it
template<class Pass> static void fillCup(CoffeeMachine&m,Pass pass){
  for(int i=0;i<10 && extractionOf(m).isActive();i++){ flowOf(m).in+=25; pass(); }
  CHECK(!extractionOf(m).isActive());
}
static uint32_t runWithPressure(CoffeeMachine&m,int seconds){   // the extraction in progress goes on, at 9 bar once it has climbed
  const unsigned long t0=t;
  for(int i=0;i<seconds*50 && extractionOf(m).isActive();i++){ flowOf(m).in+=0.06f; flowOf(m).rate=300; passWithPressure(m,min((t-t0)*0.002f,9.0f)); }
  return t-t0;
}
static void resultGraph(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<300;i++) passWithPressure(m,0);
  Journal j; JournalEntry e;

  // 1. at the stop: with the room of the tail, in a pass that writes nothing; the temperature is not drawn. In two passes: the stop
  // (its arc erased), then the graph; nothing is read from the data flash for it
  pressStart(m); calls.clear(); runWithPressure(m,60);
  CHECK(m.snapshot().settlePending && graphsDrawn()==0);
  const int atStop=m.snapshot().pressureCurve.count;
  { const long reads=EEPROM.reads; passWithPressure(m,9); CHECK(graphsDrawn()==1 && EEPROM.reads==reads); }
  { char s[48]; snprintf(s,sizeof s,"graph(%d,%d,",atStop,atStop+(int)(STOP_SETTLE_MS/CURVE_SAMPLE_MS)); CHECK(atStop>10 && startsWith(lastGraph(),s)); }
  CHECK(!screenOf(m).live());
  // ...then the tail, sample by sample while the water is counted; the journal is written in a later pass
  calls.clear(); int ops=EEPROM.blockOps, drawnInWritingPass=0; uint8_t kept[CURVE_SAMPLES]; int count=0; bool moved=false; const uint8_t*place=nullptr;
  for(int i=0;i<300;i++){
    flowOf(m).rate=0; const int before=graphsDrawn(); ops=EEPROM.blockOps; passWithPressure(m,1.5f);
    if(graphsDrawn()!=before && EEPROM.blockOps!=ops) drawnInWritingPass++;
    const PressureCurve&c=m.snapshot().pressureCurve;
    if(!m.snapshot().settlePending && !place){ place=c.tenths; count=c.count; memcpy(kept,c.tenths,count); }
    if(place && c.tenths!=place) moved=true;                               // the journal has taken the curve (appendExtras())...
    if(place) CHECK(c.count==count && memcmp(c.tenths,kept,count)==0);    // ...the screen reads the same pressures
  }
  CHECK(moved && graphsDrawn()==count-atStop && drawnInWritingPass==0 && j.read(0,e) && !journalOf(m).writePending());
  CHECK(count>atStop && count<=atStop+(int)(STOP_SETTLE_MS/CURVE_SAMPLE_MS)+1);
  { char s[48]; snprintf(s,sizeof s,"graph(%d,%d,15)",count,count); CHECK(lastGraph()==s); }
  probeAt(90); for(int i=0;i<100;i++) passWithPressure(m,0); CHECK(!rowDrawn()); probeAt(93);   // another temperature: not over the graph

  // 2. a flush over the result: the temperature row takes the place of the graph, then the graph again, from where the samples are now. Its time is an entry of its
  // own in the line TASKS (command p), a part of the one of the screen
  char tasks[350]; perfTakeTaskLine(tasks,sizeof(tasks)); graphMs=4;
  calls.clear(); startFlush(m); for(int i=0;i<10;i++) passWithPressure(m,1);
  CHECK(m.snapshot().active && !screenOf(m).live() && has("temptop") && rowDrawn() && !anyPressure() && graphsDrawn()==0);
  for(int i=0;i<3000 && m.snapshot().active;i++) passWithPressure(m,1);
  CHECK(resultShown(m) && graphsDrawn()==0);   // (the arc of the flush goes in this pass)
  calls.clear(); passWithPressure(m,1); CHECK(graphsDrawn()==1 && !rowDrawn());
  { char s[48]; snprintf(s,sizeof s,"graph(%d,%d,15)",count,count); CHECK(lastGraph()==s); }

  graphMs=0; t+=16;   // (back on the grid of 20 ms)
  perfTakeTaskLine(tasks,sizeof(tasks)); CHECK(strstr(tasks,"| screen 4.0 (0.0) | graph 4.0 (0.0)")!=nullptr);
  passWithPressure(m,0); perfTakeTaskLine(tasks,sizeof(tasks)); CHECK(strstr(tasks,"| graph 0.0 (0.0)")!=nullptr);   // once

  // 3. the end of the 30 s: the temperature comes back, the graph does not
  calls.clear(); for(int i=0;i<(int)(EXTRACTION_RESULT_DISPLAY_MS/20)+10;i++) passWithPressure(m,0);
  CHECK(!resultShown(m) && rowDrawn() && graphsDrawn()==0);

  // 4. the settings mode ends another result: the temperature takes its row back at the entry (the ring of the mode comes first), and nothing
  // of the result comes back, neither at the exit nor after a flush (asked by the user 2026-12-24)
  pressStart(m); runWithPressure(m,60); flowOf(m).rate=0; for(int i=0;i<150;i++) passWithPressure(m,0);   // (3 s: the mode times out 5 s after the last activity)
  CHECK(resultShown(m) && graphsDrawn()>0);
  calls.clear(); toggleSettings(m); CHECK(inSettingsMode(m) && !resultShown(m));
  for(int i=0;i<3;i++) passWithPressure(m,0); CHECK(rowDrawn() && graphsDrawn()==0);
  toggleSettings(m); for(int i=0;i<10;i++) passWithPressure(m,0); CHECK(!resultShown(m) && graphsDrawn()==0);
  startFlush(m); for(int i=0;i<3000 && (i<5 || m.snapshot().active);i++) passWithPressure(m,1);
  for(int i=0;i<10;i++) passWithPressure(m,0); CHECK(!resultShown(m) && graphsDrawn()==0);

  // 5. stopped by hand in the pre-infusion: no tail, the whole width at once, not in a pass that writes (its line is ready at once)
  setDraft(m,&Settings::preinfusion,30); saveDraft(m); for(int i=0;i<300;i++) passWithPressure(m,0);
  pressStart(m); runWithPressure(m,4); CHECK(m.snapshot().state==EXTRACTION_PREINFUSION);
  flowOf(m).rate=0; calls.clear(); ops=EEPROM.blockOps; pressStart(m); passWithPressure(m,1);
  CHECK(!m.snapshot().active && !m.snapshot().settlePending && graphsDrawn()==0);
  const int n=m.snapshot().pressureCurve.count;
  passWithPressure(m,1);
  CHECK(graphsDrawn()==1 && EEPROM.blockOps==ops && journalOf(m).writePending());
  { char s[48]; snprintf(s,sizeof s,"graph(%d,%d,",n,n); CHECK(n<count && startsWith(lastGraph(),s)); }
  for(int i=0;i<20;i++) passWithPressure(m,0);
  CHECK(!journalOf(m).writePending() && graphsDrawn()==1);

  // 6. "Manual", then "Time", right after: a graph of their own, whole at once (no drops are counted), though they are not journalled (asked by the
  // user 2026-12-26)
  for(const uint8_t slot:{(uint8_t)2,(uint8_t)3}){
    editor(m).setProfile(profileIndexOfSlot(slot)); saveDraft(m); if(slot==3){ setDraft(m,&Settings::timeSeconds,5); saveDraft(m); }
    calls.clear(); pressStart(m); CHECK(extractionOf(m).isManual()); runWithPressure(m,8);
    if(extractionOf(m).isActive()) pressStart(m);
    flowOf(m).rate=0; for(int i=0;i<200;i++) passWithPressure(m,0);
    const PressureCurve&c=m.snapshot().pressureCurve; const int own=c.count; const uint16_t version=c.version;
    CHECK(resultShown(m) && graphsDrawn()==1 && !rowDrawn() && c.tenths!=nullptr && c.setpoints==nullptr && c.total==own);
    CHECK(slot==2 ? own>=15 && own<=16 : own>=9 && own<=10);   // 8 s, and the 5 s of "Time"
    startFlush(m); for(int i=0;i<3000 && (i<5 || m.snapshot().active);i++) passWithPressure(m,1);   // back after a flush over it, which adds nothing to it
    passWithPressure(m,1); CHECK(resultShown(m) && graphsDrawn()==2 && c.count==own && c.version==version);
  }
  stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;

  // 7. a probe fault over the graph: ERR takes the row (latched until the reboot: on a machine of its own)
  { memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore s2; s2.load(); SAVE(s2,preinfusion,0); SAVE(s2,preinfusionWait,0); SAVE(s2,volume,20);
    CoffeeMachine m2; t+=1000; m2.begin(); for(int i=0;i<100;i++) passWithPressure(m2,0);
    calls.clear(); pressStart(m2); runWithPressure(m2,60); for(int i=0;i<2;i++) passWithPressure(m2,9);
    CHECK(graphsDrawn()==1);
    calls.clear(); rtdRegister=0;   // the probe is lost
     for(int i=0;i<200;i++) passWithPressure(m2,0);
    CHECK(!m2.snapshot().temperatureValid && has("temperr(0,0,0,0)") && has("temptop"));
    CHECK(resultShown(m2) && graphsDrawn()==0);   // (also when the tail is known)
    stubPressureCount=0; flowOf(m2).in=0; flowOf(m2).rate=0; probeAt(93); }

  // 8. no transducer: the temperature, as before
  { memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore s3; s3.load(); SAVE(s3,preinfusion,0); SAVE(s3,preinfusionWait,0);
    CoffeeMachine m3; t+=1000; m3.begin(); calls.clear(); runAuto(m3); CHECK(resultShown(m3) && graphsDrawn()==0 && m3.snapshot().pressureCurve.tenths==nullptr); }
  printf("graph of the result: ok\n");
}

// The graph in live while an extraction runs (asked by the user 2026-12-26): its samples one by one, its width by steps (LIVE_GRAPH_SECONDS), never
// more than one drawing of it in a pass, nor a whole graph; none during a flush; after the stop the graph of the result takes its place.
static int livesDrawn(){ int n=0; for(auto&c:calls) if(startsWith(c,"live(")) n++; return n; }
static void liveGraph(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,40);
  CoffeeMachine m; t+=1000; m.begin(); for(int i=0;i<300;i++) passWithPressure(m,0);

  // Slow enough to go through the first step (30 s) and over the second one (45 s)
  pressStart(m); calls.clear();
  const uint16_t first=30000/CURVE_SAMPLE_MS, second=45000/CURVE_SAMPLE_MS, third=60000/CURVE_SAMPLE_MS;
  int inPass=0, parts=0, grown=0, partsOfStep=0; uint16_t total=0; bool rowOver=false; std::vector<uint16_t> totals;
  for(int i=0;i<52*50;i++){
    calls.clear(); flowOf(m).in+=0.01f; flowOf(m).rate=50; passWithPressure(m,min(i*0.04f,9.0f));
    CHECK(m.snapshot().active && graphsDrawn()==0 && !rowDrawn() && !has("temptop"));
    const PressureCurve&c=m.snapshot().pressureCurve;
    CHECK(c.total>=c.count);
    if(c.total!=total){ if(total) CHECK(partsOfStep==8); total=c.total; totals.push_back(total); partsOfStep=0; }

    inPass=livesDrawn(); CHECK(inPass<=1);
    for(auto&call:calls){
      rowOver|=startsWith(call,"lpres(9.0,1)");
      int count,width,from,to; if(sscanf(call.c_str(),"live(%d,%d) %d..%d",&count,&width,&from,&to)!=4) continue;
      CHECK(width==total);
      if(from<0){ grown++; CHECK(count==c.count && partsOfStep==8); }   // the end of the curve: only over a graph that is whole
      else { parts++; CHECK(from==24*partsOfStep && to<=from+24); partsOfStep++; }
    }
  }
  CHECK(totals==(std::vector<uint16_t>{first,second,third}));
  CHECK(parts==3*8 && grown>=100-3 && rowOver && screenOf(m).live());

  // The stop: the row over the graph goes and the result comes, in one drawing
  calls.clear(); fillCup(m,[&]{ passWithPressure(m,9); }); for(int i=0;i<3;i++) passWithPressure(m,9);
  CHECK(has("liverow gone") && graphsDrawn()==1 && resultShown(m) && !screenOf(m).live());
  flowOf(m).rate=0; for(int i=0;i<300;i++) passWithPressure(m,0);

  // A flush, over the result: the temperature row, no pressure, no graph in live
  calls.clear(); startFlush(m); for(int i=0;i<100;i++) passWithPressure(m,1);
  CHECK(m.snapshot().active && has("temptop") && rowDrawn() && !anyPressure() && !has("livetop") && livesDrawn()==0 && graphsDrawn()==0);
  for(int i=0;i<3000 && m.snapshot().active;i++) passWithPressure(m,1);

  // The next extraction starts with an empty graph: nothing of the curve of the last one
  for(int i=0;i<10;i++) passWithPressure(m,1);
  calls.clear(); pressStart(m); for(int i=0;i<20;i++) passWithPressure(m,1);
  CHECK(has("livetop") && livesDrawn()==0);
  for(int i=0;i<60;i++) passWithPressure(m,1); CHECK(livesDrawn()>=8);
  stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
  printf("graph in live: ok\n");
}

// A flush and a warm up from rest (asked by the user 2026-12-26): the temperature row stays as it is, nothing of the top is drawn, no pressure; an
// extraction pushed right after them has its graph in live.
static void temperatureOnly(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,flush,5); SAVE(st,warm,60);
  CoffeeMachine m; t+=1000; m.begin(); for(int i=0;i<300;i++) passWithPressure(m,0);
  for(const bool warm:{false,true}){
    calls.clear(); if(warm) controlOf(m).selectPushed(true); else startFlush(m);
    for(int i=0;i<150;i++){ flowOf(m).in+=0.06f; flowOf(m).rate=300; passWithPressure(m,min(i*0.05f,6.0f)); }
    CHECK(m.snapshot().active && m.snapshot().state==(warm?EXTRACTION_WARMING:EXTRACTION_FLUSHING) && m.snapshot().bar>4);
    CHECK(!rowDrawn() && !has("temptop") && !has("livetop") && !anyPressure() && graphsDrawn()==0 && livesDrawn()==0);
    for(int i=0;i<4000 && m.snapshot().active;i++){ flowOf(m).in+=0.06f; passWithPressure(m,6); }
    flowOf(m).rate=0; for(int i=0;i<100;i++) passWithPressure(m,0);
    CHECK(!m.snapshot().active && !rowDrawn() && !has("temptop") && !anyPressure());
  }
  startFlush(m); for(int i=0;i<4000 && (i<5 || m.snapshot().active);i++) passWithPressure(m,1);
  calls.clear(); pressStart(m); for(int i=0;i<20;i++) passWithPressure(m,1);
  CHECK(m.snapshot().active && has("livetop") && anyPressure() && !rowDrawn());
  stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
  printf("temperature only: ok\n");
}

// "Manual" and "Time" (asked by the user 2026-12-26): their graph in live and on the result, and still nothing of them in the journal. They use the
// recorder of the coffees: the curve of the coffee before them, still waiting to be written at their start, is kept whole.
static void graphOfManual(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20); SAVE(st,timeSeconds,6);
  CoffeeMachine m; t+=1000; m.begin(); for(int i=0;i<300;i++) passWithPressure(m,0);
  Journal j; JournalEntry e; static uint8_t before[CURVE_BYTES], after[CURVE_BYTES]; uint16_t n=0, n2=0; uint8_t flags=0;
  const auto rest=[&](int passes,float bar=0){ flowOf(m).rate=0; for(int i=0;i<passes;i++) passWithPressure(m,bar); };
  const auto choose=[&](uint8_t slot){ editor(m).setProfile(profileIndexOfSlot(slot)); saveDraft(m); };

  uint8_t number=0;
  for(const uint8_t slot:{(uint8_t)2,(uint8_t)3}){
    // a coffee; its line and its curve still wait when the next extraction starts
    choose(0); rest(200); pressStart(m); for(int i=0;i<800;i++){ flowOf(m).in+=0.02f; flowOf(m).rate=100; passWithPressure(m,min(i*0.04f,9.0f)); } fillCup(m,[&]{ passWithPressure(m,9); });   // (16 s: long enough to be recalled)
    flowOf(m).rate=0; for(int i=0;i<500 && !journalOf(m).writePending();i++) passWithPressure(m,1.5f);
    CHECK(journalOf(m).writePending() && m.snapshot().pressureCurve.count>10);
    const int coffee=m.snapshot().pressureCurve.count; memcpy(before,m.snapshot().pressureCurve.tenths,coffee);

    choose(slot); calls.clear(); pressStart(m); CHECK(extractionOf(m).isManual() && !journalOf(m).waiting() && !journalOf(m).writePending() && !journalOf(m).curvePending());
    const int ops=EEPROM.blockOps;
    // in live, under its row, from an empty graph: nothing of the curve of the coffee
    passWithPressure(m,0); CHECK(m.snapshot().pressureCurve.count==0 && has("livetop") && !has("temptop"));
    calls.clear(); int inPass=0; 
    for(int i=0;i<250;i++){ const int lives=livesDrawn(); flowOf(m).in+=0.06f; flowOf(m).rate=300; passWithPressure(m,min(i*0.1f,9.0f)); inPass=max(inPass,livesDrawn()-lives); }
    CHECK(m.snapshot().active && inPass==1 && livesDrawn()>=8+5 && graphsDrawn()==0 && !rowDrawn() && m.snapshot().pressureCurve.total==30000/CURVE_SAMPLE_MS);
    CHECK(m.snapshot().pressureCurve.setpoints==nullptr);

    // the result: whole at once, nothing written, no number
    calls.clear(); if(slot==2) pressStart(m); else for(int i=0;i<100 && m.snapshot().active;i++) passWithPressure(m,9);
    rest(300); CHECK(resultShown(m) && graphsDrawn()==1 && EEPROM.blockOps==ops && journalOf(m).lastSequence()==-1);

    // the journal: the coffee alone, with its own curve
    CHECK(j.read(0,e) && e.sequence==number && e.reason==END_TARGET && e.duration>PAST_COFFEE_MIN_SECONDS); { JournalEntry none; CHECK(!j.read(number+1,none)); }
    CHECK(j.readCurve(number,after,n,&flags) && n==coffee && memcmp(after+curveSeriesStart(n,flags,SERIES_PRESSURE),before,n)==0);

    // a turn to the left over that result: the last coffee of the journal, not the one before it
    encTurn(m,-1); rest(50); CHECK(m.snapshot().pastCoffee.open && m.snapshot().pastCoffee.ready && m.snapshot().pastCoffee.number==number);
    CHECK(m.snapshot().pastCoffee.curve.count==coffee); encTurn(m,1); rest(20); CHECK(!m.snapshot().pastCoffee.open);
    number++;
  }

  // the steaming mode right after the stop, for a while: the curve does not go on when the mode is over
  choose(2); rest(50); pressStart(m); runWithPressure(m,4); const uint16_t count=m.snapshot().pressureCurve.count;
  pressStart(m); controlOf(m).steamSwitched(true); rest(500); CHECK(m.snapshot().steaming);
  controlOf(m).steamSwitched(false); rest(200,1); CHECK(m.snapshot().pressureCurve.count==count);
  // a flush pushed in the very pass of the stop: nothing of it either
  for(int i=0;i<20000 && m.snapshot().cooldown;i++) rest(1);
  pressStart(m); if(!extractionOf(m).isActive()) pressStart(m); runWithPressure(m,4); const uint16_t flushed=m.snapshot().pressureCurve.count;
  pressStart(m); startFlush(m); CHECK(extractionOf(m).isFlush()); rest(150,1); CHECK(m.snapshot().active && flushed>5 && m.snapshot().pressureCurve.count==flushed);
  for(int i=0;i<3000 && m.snapshot().active;i++) passWithPressure(m,0);
  CHECK(j.read(0,e) && e.sequence==number-1 && j.readCurve(number-1,after,n2));
  stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
  printf("graph of manual and time: ok\n");
}

// The encoder changes the pressure of "Flat" while it is held, for that extraction only; the screen shows the setpoint for 2 s, at once, then the
// measure again (asked by the user 2026-12-26)
static std::string lastBar(){ for(size_t i=calls.size();i-->0;) if(startsWith(calls[i],"lpres(")) return calls[i]; return ""; }
static void pressureTurnedInExtraction(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,profile,profileIndexOfSlot(6)); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  CoffeeMachine m; t+=1000; m.begin(); for(int i=0;i<300;i++) passWithPressure(m,0);
  setDraft(m,&Settings::volume,80); saveDraft(m); for(int i=0;i<400;i++) passWithPressure(m,0);
  const auto pass=[&](int ms,float bar=5.9f){ for(int i=0;i<ms/20;i++){ flowOf(m).in+=0.02f; flowOf(m).rate=100; passWithPressure(m,bar); } };

  pressStart(m); pass(4000); pass(3000);
  CHECK(m.snapshot().pressureAdjustable && m.snapshot().pressureTargetBar==6 && lastBar()=="lpres(5.9,1)");
  const Settings before=inForce(m); const int ops=EEPROM.blockOps;
  calls.clear(); turnActive(m,1); pass(20); CHECK(lastBar()=="lpres(6.5,1)");          // in the very pass
  turnActive(m,1); pass(20); CHECK(lastBar()=="lpres(7.0,1)");                          // (not every PRESSURE_DISPLAY_MS)
  pass(1000,6.4f); CHECK(lastBar()=="lpres(7.0,1)" && extractionOf(m).pressureSetpoint(t)==7);
  turnActive(m,-1); pass(20,6.4f); pass(1900,6.4f); CHECK(lastBar()=="lpres(6.5,1)");   // each turn starts the 2 s again
  pass(200,6.4f); CHECK(lastBar()=="lpres(6.4,1)" && extractionOf(m).pressureSetpoint(t)==6.5f);
  // at the limit too, though nothing changes there
  turnActive(m,20); pass(3000,8.8f); CHECK(lastBar()=="lpres(8.8,1)");
  turnActive(m,1); pass(20,8.8f); CHECK(lastBar()=="lpres(9.0,1)");
  // nothing else moved: the settings, the draft, the parameter shown, the data flash. The curve has the setpoint
  CHECK(settings(m).volume==80 && settings(m).pressureBar==6 && settings(m).profile==before.profile && inForce(m).pressureBar==6 && inForce(m).temperature==before.temperature);
  CHECK(activeParameter(m)==PARAMETER_VOLUME && EEPROM.blockOps==ops);
  pass(1000,8.8f); { const PressureCurve&c=m.snapshot().pressureCurve; CHECK(c.setpoints && c.setpoints[c.count-1]==90); }

  // the stop in the 2 s: the result; the next one starts from the setting
  turnActive(m,-1); pass(100,8.8f); pressStart(m); calls.clear(); pass(100,8.8f); CHECK(!m.snapshot().active && !m.snapshot().pressureAdjustable && lastBar()=="");
  flowOf(m).rate=0; for(int i=0;i<2000;i++) passWithPressure(m,0);
  pressStart(m); pass(4000); CHECK(m.snapshot().pressureAdjustable && extractionOf(m).pressureSetpoint(t)==6 && m.snapshot().pressureTurns==0 && lastBar()=="lpres(5.9,1)");
  // lack of water: a turn does nothing, on the screen neither
  turnActive(m,1); pass(100); flowOf(m).rate=0; for(int i=0;i<400;i++) passWithPressure(m,3); CHECK(extractionOf(m).paused() && lastBar()=="lpres(3.0,1)");
  turnActive(m,2); passWithPressure(m,3); CHECK(!m.snapshot().pressureAdjustable && extractionOf(m).pressureTargetBar()==6.5f && lastBar()=="lpres(3.0,1)");
  extractionOf(m).stop(EXTRACTION_FINISHED); for(int i=0;i<2000;i++) passWithPressure(m,0);

  // "Adaptive": a turn does nothing in any of its phases, and "Ascaso" neither
  for(const uint8_t slot:{(uint8_t)1,(uint8_t)0}){
    editor(m).setProfile(profileIndexOfSlot(slot)); saveDraft(m); for(int i=0;i<100;i++) passWithPressure(m,0);
    const Settings kept=inForce(m); int held=0; pressStart(m); const unsigned long t0=t;
    for(int i=0;i<30;i++){ pass(400,min((t-t0)*0.001f,8.9f)); if(!m.snapshot().active) break;
      const float asked=extractionOf(m).pressureSetpoint(t); turnActive(m,2); CHECK(extractionOf(m).pressureSetpoint(t)==asked && !m.snapshot().pressureAdjustable && m.snapshot().pressureTurns==0); held+=asked==9; }
    CHECK((slot==0 || held>5) && inForce(m).volume==kept.volume && settings(m).volume==kept.volume && inForce(m).profile==kept.profile && settings(m).temperature==kept.temperature);
    if(extractionOf(m).isActive()) pressStart(m); flowOf(m).rate=0; for(int i=0;i<2000;i++) passWithPressure(m,0);
  }
  stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
  printf("pressure turned in an extraction: ok\n");
}

// The settings mode entered 1 s after the stop ends the result on the screen only: the last drops are counted, the journal line, the curve,
// what is learned and the offer of CAL are those of the same coffee left alone. A turn to the left after it starts from this last coffee.
struct AfterCoffee { JournalEntry line; uint8_t curve[CURVE_BYTES]; uint16_t samples; float loss, barLoss, delay; int cal; };
static AfterCoffee coffeeThenSettings(bool scale,bool settings){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  Serial.in.clear(); Serial.out.clear(); probeAt(93);
  CoffeeMachine m; t+=10000; t-=t%10000; m.begin(); flowOf(m).in=0; flowOf(m).rate=0;
  float cup=0;
  const auto pass=[&](float bar){ if(scale && t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; } passWithPressure(m,bar); };
  for(int i=0;i<200;i++) pass(0);
  pressStart(m);
  for(int i=0;i<3000 && (i<5 || extractionOf(m).isActive());i++){ flowOf(m).in+=0.03f; flowOf(m).rate=150; cup+=0.02f; pass(9); }
  CHECK(!extractionOf(m).isActive() && m.snapshot().settlePending && m.snapshot().weighed==scale);
  flowOf(m).rate=0;
  for(int i=0;i<50;i++){ cup+=0.02f; flowOf(m).in+=0.01f; pass(3); }
  CHECK(resultShown(m) && m.snapshot().settlePending);

  if(settings){ controlOf(m).activity(t); toggleSettings(m); CHECK(inSettingsMode(m) && !resultShown(m) && m.snapshot().settlePending); }
  for(int i=0;i<50;i++){ cup+=0.01f; flowOf(m).in+=0.01f; pass(2); }
  for(int i=0;i<175;i++) pass(0);   // (the longest count is over, not yet the 5 s of the mode)
  CHECK(!m.snapshot().settlePending && inSettingsMode(m)==settings && resultShown(m)==!settings);

  AfterCoffee a; memset(&a,0,sizeof a);
  a.cal=calOffered(m) ? editor(m).calibrationValue() : -1;
  CHECK(calOffered(m)==!scale && editor(m).calibrationAvailable()==!scale);
  if(settings) toggleSettings(m);
  for(int i=0;i<300;i++) pass(0);
  Journal j; CHECK(j.read(0,a.line) && !journalOf(m).writePending() && !j.curvePending() && j.readCurve(a.line.sequence,a.curve,a.samples) && a.samples>5);
  a.loss=inForce(m).loss; a.barLoss=barLossHeld(m); a.delay=cupOf(m).stopDelaySeconds();

  if(settings){   // the turn to the left: the coffee just made; CAL: right after the volume, its weight counts, the volume comes back
    CHECK(!resultShown(m)); encTurn(m,-1); for(int i=0;i<20;i++) pass(0);
    CHECK(m.snapshot().pastCoffee.open && m.snapshot().pastCoffee.ready && m.snapshot().pastCoffee.number==a.line.sequence);
    controlOf(m).pastCoffeesClosed(); for(int i=0;i<10;i++) pass(0);
    if(!scale){
      controlOf(m).activity(t); toggleSettings(m); navigate(m,1); pass(0); CHECK(activeParameter(m)==PARAMETER_CALIBRATION);
      toggleEdit(m); turnActive(m,5); const int entered=editor(m).calibrationValue(); toggleEdit(m);
      CHECK(entered==a.cal+5 && inSettingsMode(m) && activeParameter(m)==PARAMETER_VOLUME && journalHasCal(entered) && barLossHeld(m)<a.barLoss);
    }
  }
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
  return a;
}
static void settingsDuringTheDrops(){
  for(const bool scale:{false,true}){
    const AfterCoffee alone=coffeeThenSettings(scale,false), entered=coffeeThenSettings(scale,true);
    CHECK(memcmp(&alone.line,&entered.line,sizeof(JournalEntry))==0);
    CHECK(alone.samples==entered.samples && memcmp(alone.curve,entered.curve,CURVE_BYTES)==0);
    CHECK(alone.loss==entered.loss && alone.delay==entered.delay && alone.barLoss==entered.barLoss && (!scale || alone.delay!=STOP_DELAY_DEFAULT_S) && alone.cal==entered.cal);
  }
  printf("settings during the drops: ok\n");
}

// A weighed extraction with a pressure: its arc is erased before the graph is drawn, it does not wait for the drops (without a graph it
// does: weighedArc()). A flush over the result has its arc as usual. lostProbe: "ERR" and no graph, so the arc stays with the drops.
static void graphWithoutArc(bool lostProbe){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  probeAt(93); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t+=1000; t-=t%100; m.begin();
  float cup=0;
  auto pass=[&](float bar){ if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; } passWithPressure(m,bar); };
  for(int i=0;i<100;i++) pass(0);
  pressStart(m); const unsigned long t0=t; int arcMost=0;
  for(int i=0;i<3000 && (i<5 || extractionOf(m).isActive());i++){
    flowOf(m).in+=0.06f; flowOf(m).rate=300; cup+=0.04f;
    if(lostProbe && cup>10) rtdRegister=0;
    calls.clear(); graphsOverArc=0;
    pass(min((t-t0)*0.002f,9.0f));
    if(extractionOf(m).isActive()) arcMost=arcDrawn(screenOf(m));
  }
  // the pass of the stop: the arc was there, the drops are weighed. It erases the arc; the graph is drawn in the next pass
  CHECK(m.snapshot().weighed && m.snapshot().settlePending && arcMost>ARC_SEGMENTS/2);
  CHECK(m.snapshot().resultHasGraph==!lostProbe);
  if(lostProbe) CHECK(!m.snapshot().temperatureValid && graphsDrawn()==0 && arcOnScreen && arcWanted(screenOf(m))>ARC_SEGMENTS/2);
  else {
    CHECK(graphsDrawn()==0 && !arcOnScreen && arcWanted(screenOf(m))==0);
    pass(9); CHECK(graphsDrawn()==1 && graphsOverArc==0 && !arcOnScreen);
  }

  flowOf(m).rate=0; int arcPasses=0;
  for(int i=0;i<400;i++){ if(cup<20.5f) cup+=0.02f; pass(1); if(m.snapshot().settlePending && arcOnScreen) arcPasses++; }
  CHECK(!m.snapshot().settlePending && !arcOnScreen);
  if(lostProbe) CHECK(arcPasses>100 && graphsDrawn()==0);
  else          CHECK(arcPasses==0 && graphsDrawn()==1+(int)(SCALE_SETTLE_MS/CURVE_SAMPLE_MS) && graphsOverArc==0);   // (at the stop, then at each sample of its tail)

  if(!lostProbe){   // the flush over the result: its arc, then the graph again without it
    calls.clear(); startFlush(m); int flushArc=0;
    for(int i=0;i<3000 && (i<5 || m.snapshot().active);i++){ pass(1); if(m.snapshot().active){ flushArc=max(flushArc,(int)arcDrawn(screenOf(m))); CHECK(graphsDrawn()==0); } }
    CHECK(flushArc>ARC_SEGMENTS/2 && graphsDrawn()==0 && !arcOnScreen);
    pass(1); CHECK(graphsDrawn()==1 && graphsOverArc==0 && !arcOnScreen);
  }
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0; probeAt(93);
  printf("graph without the arc%s: ok\n",lostProbe?" (lost probe)":"");
}

// The setpoint of the pressure in grey under the graph: the one the profile asked for, the same after the journal has taken the curve, after a
// flush and in the recall; none for a profile that regulates no pressure. And the passes of what is long (the arc erased, the graph drawn, a
// block written): never two of them in one, and nothing is read from the data flash for the result
static void setpointUnderGraph(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  Serial.in.clear(); Serial.out.clear(); probeAt(93); graphsOverArc=0; EEPROM.watched=JOURNAL_ADDRESS;
  CoffeeMachine m; t+=1000; m.begin(); for(int i=0;i<200;i++) passWithPressure(m,0);
  Journal j; JournalEntry e;
  int shared=0, drawn=0, readFor=0;
  const auto pass=[&](float bar){
    const int arcs=arcsErased, graphs=graphsDrawn(), ops=EEPROM.blockOps; const long reads=EEPROM.watchedReads;
    passWithPressure(m,bar);
    const bool d=graphsDrawn()!=graphs;
    if((int)(arcsErased!=arcs)+d+(EEPROM.blockOps!=ops)>1) shared++;
    if(d && EEPROM.watchedReads!=reads) readFor++;   // (the journal)
    drawn+=d;
  };
  // with this profile, its target reached after some seconds; what the curve of the journal says it was asked for, and measured
  uint8_t curve[CURVE_BYTES]; uint16_t n=0; const uint8_t*asked=nullptr;
  const auto brew=[&](uint8_t slot,int seconds){
    for(int i=0;i<(int)(EXTRACTION_RESULT_DISPLAY_MS/20)+50;i++) pass(0);
    editor(m).setProfile(profileIndexOfSlot(slot)); saveDraft(m); for(int i=0;i<200;i++) pass(0);
    calls.clear(); shared=drawn=readFor=0; pressStart(m); const unsigned long t0=t;
    while(t-t0<(unsigned long)seconds*1000 && extractionOf(m).isActive()){ flowOf(m).in+=0.02f; flowOf(m).rate=300; pass(min((t-t0)*0.002f,4.0f)); }
    fillCup(m,[&]{ pass(4); });
    flowOf(m).rate=0; pass(3); pass(3);
    const PressureCurve now=m.snapshot().pressureCurve; std::vector<uint8_t> before; if(now.setpoints) before.assign(now.setpoints,now.setpoints+now.count);
    for(int i=0;i<400;i++) pass(1);
    const int atStop=now.total-(int)(STOP_SETTLE_MS/CURVE_SAMPLE_MS);   // (the width is settled at the stop, with the room of the tail)
    CHECK(resultShown(m) && shared==0 && drawn==1+m.snapshot().pressureCurve.count-atStop && readFor==0 && !journalOf(m).writePending() && !journalOf(m).curvePending());
    bool weighed=false,pressure=false,pump=false,setpoint=false; CHECK(j.read(0,e) && readCurve(j, e.sequence, curve, n, &weighed, &pressure, &pump, &setpoint));
    CHECK(pressure && pump && setpoint); asked=curve+(2+pressure+weighed+pump)*n;
    const PressureCurve after=m.snapshot().pressureCurve; CHECK(after.count==n && memcmp(after.tenths,curve+2*n,n)==0);
    if(after.setpoints){ CHECK(memcmp(after.setpoints,asked,n)==0 && memcmp(after.setpoints,before.data(),before.size())==0); }   // the journal has moved them
    else for(int i=0;i<n;i++) CHECK(asked[i]==0);
  };
  const auto graphIs=[&](int top){ char s[64]; const int last=curve[2*n+n-1];
    if(top) snprintf(s,sizeof s,"graph(%d,%d,%d) asked(%d)",n,n,last,top); else snprintf(s,sizeof s,"graph(%d,%d,%d)",n,n,last);
    if(lastGraph()!=s) printf("%s instead of %s\n",lastGraph().c_str(),s); return lastGraph()==s; };

  brew(0,12); CHECK(m.snapshot().pressureCurve.setpoints==nullptr && graphIs(0));   // "Ascaso": the pump at a level, nothing asked
  brew(6,14); CHECK(graphIs(60) && asked[n/2]==60 && asked[n-1]==0);                // "Flat", until the stop
  brew(1,16); { int from=0; while(from<n && !asked[from]) from++;                   // "Adaptive": a flow, then the ramp to 9 bar
    CHECK(from>2 && from<n && graphIs(90) && asked[from]<90); for(int i=from;i+1<n && asked[i+1];i++) CHECK(asked[i+1]>=asked[i]); }
  // a flush over the result, then the graph again; and the same graph when it is recalled
  const std::string result=lastGraph(); calls.clear(); shared=readFor=0;
  startFlush(m); for(int i=0;i<3000 && (i<5 || m.snapshot().active);i++) pass(1); for(int i=0;i<5;i++) pass(1);
  CHECK(resultShown(m) && lastGraph()==result && shared==0 && readFor==0 && pastLines()=="");
  for(int i=0;i<(int)(EXTRACTION_RESULT_DISPLAY_MS/20)+50;i++) pass(0);
  const auto older=[&](){ encSet(0,1); pass(0); encSet(0,0); pass(0); encSet(1,0); pass(0); encSet(1,1); for(int i=0;i<50;i++) pass(0); };   // a detent to the left
  calls.clear(); older(); CHECK(m.snapshot().pastCoffee.ready && lastGraph()==result);
  older(); CHECK(lastGraph().find(" asked(60)")!=std::string::npos);
  older(); CHECK(m.snapshot().pastCoffee.ready && lastGraph().find("asked")==std::string::npos);
  CHECK(graphsOverArc==0); EEPROM.watched=-1;
  stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
  printf("setpoint under the graph: ok\n");
}

// The tail of the graph grows with the samples (asked by the user 2026-12-24): each one is drawn in the pass that takes it, after what the
// screen already shows, in a width that does not change. saveAt: settings are to be written that long after the stop (ms), at any moment
// of a sample: never in a pass that draws. cupTaken: the measure ends early, the graph is then drawn whole in its own width.
static void tailGrows(bool weighed,int saveAt,bool cupTaken){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  probeAt(93); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t+=1000; t-=t%100; m.begin();
  float cup=0; bool scale=weighed;
  const auto pass=[&](float bar){ if(scale && t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; } passWithPressure(m,bar); };
  for(int i=0;i<300;i++) pass(0);
  pressStart(m); const unsigned long t0=t;
  for(int i=0;i<3000 && (i<5 || extractionOf(m).isActive());i++){ flowOf(m).in+=0.06f; flowOf(m).rate=300; cup+=0.04f; pass(min((t-t0)*0.002f,9.0f)); }
  CHECK(m.snapshot().settlePending && m.snapshot().weighed==weighed);
  const unsigned long stop=t; const int atStop=m.snapshot().pressureCurve.count, room=(int)((weighed?SCALE_SETTLE_MS:STOP_SETTLE_MS)/CURVE_SAMPLE_MS);
  calls.clear(); pass(9); CHECK(graphsDrawn()==1 && graphKept==0);

  flowOf(m).rate=0; int steps=0, writes=0; bool asked=false;
  while(m.snapshot().settlePending){
    if(!asked && t-stop+SETTINGS_SAVE_DELAY_MS>=(unsigned long)saveAt){ asked=true; setDraft(m,&Settings::flush,inForce(m).flush==5?6:5); saveDraft(m); }
    if(cupTaken && t-stop>1200) cup=-150;
    const int before=m.snapshot().pressureCurve.count, graphs=graphsDrawn(), ops=EEPROM.blockOps;
    pass(9-(t-stop)*0.002f);
    const PressureCurve&c=m.snapshot().pressureCurve; const bool drew=graphsDrawn()!=graphs;
    writes+=EEPROM.blockOps!=ops; CHECK(!(drew && EEPROM.blockOps!=ops));
    if(cupTaken && !m.snapshot().settlePending){ CHECK(drew && graphKept==0 && c.total==c.count && c.count<atStop+room); break; }
    CHECK(c.total==atStop+room && c.count-before<=1 && drew==(c.count!=before));
    if(drew){ steps++; char s[48]; snprintf(s,sizeof s,"graph(%d,%d,%d)",before+1,atStop+room,c.tenths[before]); CHECK(lastGraph()==s && graphKept==before); }
  }
  if(!cupTaken) CHECK(steps==room && m.snapshot().pressureCurve.count==atStop+room);
  if(saveAt<(weighed?SCALE_SETTLE_MS:STOP_SETTLE_MS)-100 && !cupTaken) CHECK(writes==1);   // written while it grows: not only after it
  const int drawings=graphsDrawn(); for(int i=0;i<300;i++) pass(0); CHECK(graphsDrawn()==drawings);   // nothing more
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
}
static void tailGrowsWithItsSamples(){
  for(const bool weighed:{false,true}){
    for(int saveAt=1500;saveAt<=2020;saveAt+=20) tailGrows(weighed,saveAt,false);   // (more than a sample, in steps of a pass)
  }
  tailGrows(true,100000,true);
  printf("tail of the graph, sample by sample: ok\n");
}

// A coffee written in the journal as the machine would, without making it: its pressures go from bar0 (tenths) up by one, 50 times, and again
static void journalCoffee(uint8_t seconds,uint16_t samplesOf,uint8_t bar0,uint16_t cupTenths,bool weighed=false,uint8_t slot=0,EndReason reason=END_TARGET){
  static uint8_t samples[CURVE_BYTES]; Journal j; JournalEntry e; memset(&e,0,sizeof(e));
  e.reason=reason; e.phase=EXTRACTION_RUNNING; e.duration=seconds; e.cupTenths=cupTenths; e.weighed=weighed; e.pressure=1; e.profile=slot;
  memset(samples,3,sizeof(samples)); for(uint16_t i=0;i<samplesOf;i++) samples[2*samplesOf+i]=(uint8_t)(bar0+i%50);
  for(uint16_t i=0;i<samplesOf;i++) samples[(3+weighed)*samplesOf+i]=(uint8_t)((cupTenths+5)/10);   // its setpoint: another one for each coffee
  const uint8_t sequence=j.add(e).sequence; j.beginCurve(sequence, samples, samplesOf, curveFlags(weighed, true, false, true)); j.flushCurve();
}

// The coffees of the journal shown again by a turn to the left at rest: the gestures, what is shown, and the passes of what is long
static void pastCoffees(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20); SAVE(st,flush,5);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1); probeAt(93); Serial.in.clear(); Serial.out.clear();
  int shared=0, reads=0, graphs=0, longest=0; bool startedLate=false;
  // passes of 10 ms, each with at most one long work: a reading of the data flash, the graph drawn, a block written. None with the pump on.
  // (a reading of a coffee looks for the newest line first: the head of the ring of the lines is read; so it is when a line is written)
  EEPROM.watched=JOURNAL_ADDRESS;
  const auto run=[&](CoffeeMachine&m,int ms){
    for(int i=0;i<ms/10;i++){
      const bool openWas=m.snapshot().pastCoffee.open;
      const long before=EEPROM.reads, heads=EEPROM.watchedReads; const int ops=EEPROM.blockOps, drawn=graphsDrawn(); const bool pumpWas=PUMPON;
      t+=10; m.update();
      const int bytes=(int)(EEPROM.reads-before); const bool w=EEPROM.blockOps!=ops, d=graphsDrawn()!=drawn, r=!w && EEPROM.watchedReads!=heads;
      if(r) { reads++; longest=max(longest,bytes); if(pumpWas || PUMPON) startedLate=true; }
      graphs+=d; if((int)r+d+w>1) shared++;
      if(w && openWas!=m.snapshot().pastCoffee.open) shared++;   // (the rows and the graph change at the end of that pass)
    }
  };
  // one detent, by the pins of the encoder
  const auto turn=[&](CoffeeMachine&m,int dir){
    if(dir<0){ encSet(0,1); run(m,10); encSet(0,0); run(m,10); encSet(1,0); run(m,10); encSet(1,1); }
    else     { encSet(1,0); run(m,10); encSet(0,0); run(m,10); encSet(0,1); run(m,10); encSet(1,1); }
    run(m,20);
  };
  const auto shows=[&](CoffeeMachine&m,int volume,int seconds,const char*graph,bool grams=false){
    const bool ok=m.snapshot().pastCoffee.open && m.snapshot().pastCoffee.ready && volumeInTenths(screenOf(m)) && volumeShown(screenOf(m))==volume && durationShown(screenOf(m))==seconds &&
                  !resultShown(m) && !screenOf(m).profileScreen() && lastGraph()==graph && m.snapshot().pastCoffee.grams==grams &&
                  !weightShown(screenOf(m)) && volumeTagShown(screenOf(m))==(grams ? PHASE_TAG_WEIGHT : PHASE_TAG_TENTHS);   // to the tenth, "36.4 g" or "36.5 ml"
    if(!ok) printf("shows %d %d %s (open %d)\n",volumeShown(screenOf(m)),durationShown(screenOf(m)),lastGraph().c_str(),m.snapshot().pastCoffee.open);
    return ok;
  };
  const auto atRest=[&](CoffeeMachine&m){
    return !m.snapshot().pastCoffee.open && !resultShown(m) && !screenOf(m).profileScreen() && volumeShown(screenOf(m))==20 && durationShown(screenOf(m))==0;
  };

  // ---- an empty list: a turn to the left does nothing, a turn to the right opens the profiles
  { CoffeeMachine m; t+=1000; m.begin(); run(m,2000); calls.clear();
    turn(m,-1); run(m,300); CHECK(atRest(m) && graphs==0 && !has("name(Ascaso)"));
    turn(m,1); run(m,300); CHECK(screenOf(m).profileScreen() && settings(m).profile==1);
    turn(m,-1); run(m,200); CHECK(screenOf(m).profileScreen() && settings(m).profile==0);   // there, both ways choose
    turn(m,1); run(m,200); CHECK(settings(m).profile==1); run(m,SETTINGS_SAVE_DELAY_MS+4000); CHECK(atRest(m)); }

  // ---- five coffees (#0 to #4), one of them a false start; one with a profile this firmware does not know
  journalCoffee(25,50,10,312,false,8); journalCoffee(40,80,20,424,true,4); journalCoffee(5,10,30,30); journalCoffee(30,60,30,328,false,1); journalCoffee(35,70,40,350);
  const char *const newest="graph(70,70,59) asked(35)", *const second="graph(60,60,39) asked(33)", *const third="graph(80,80,49) asked(42)", *const oldest="graph(50,50,59) asked(31)";
  CoffeeMachine m; t+=1000; m.begin(); run(m,2000); reads=graphs=0; calls.clear();
  turn(m,-1); run(m,300); CHECK(shows(m,350,35,newest) && reads==2 && graphs==1 && !rowDrawn() && pastLines()=="past(#4 Ascaso)");   // the list, the coffee
  turn(m,-1); run(m,300); CHECK(shows(m,328,30,second) && reads==3 && graphs==2 && pastLines()=="past(#3 Adaptive)");
  calls.clear(); turn(m,-1); run(m,300); CHECK(shows(m,424,40,third,true) && pastLines()=="past(#1 Const Flow)");   // (the false start is skipped)
  { bool g=false; for(auto&c:calls) { int a,b,k,d; if(sscanf(c.c_str(),"vol(%d,%d,%d,%d)",&a,&b,&k,&d)==4 && a==424 && k==PHASE_TAG_WEIGHT) g=true; } CHECK(g); }
  turn(m,-1); run(m,300); CHECK(shows(m,312,25,oldest) && pastLines()=="past(#0 -)");
  { const int r=reads,g=graphs; turn(m,-1); run(m,300); CHECK(shows(m,312,25,oldest) && reads==r && graphs==g); }   // no other: it stays
  // back towards the most recent one, then the rest screen: the end of that gesture does not open the profiles, the next one does
  turn(m,1); run(m,300); CHECK(shows(m,424,40,third,true)); turn(m,1); run(m,300); turn(m,1); run(m,300); CHECK(shows(m,350,35,newest));
  calls.clear(); turn(m,1); CHECK(!m.snapshot().pastCoffee.open); turn(m,1); turn(m,1); run(m,300); CHECK(atRest(m) && rowDrawn() && graphsDrawn()==0);
  run(m,PAST_COFFEE_TURN_END_MS); turn(m,1); run(m,200); CHECK(screenOf(m).profileScreen() && settings(m).profile==1);
  run(m,4000); CHECK(atRest(m));

  // ---- quick turns: one reading of the list, then only the coffee they end on
  reads=graphs=0; calls.clear(); for(int i=0;i<3;i++){ turnActive(m,-1); run(m,30); } run(m,300);
  CHECK(shows(m,424,40,third,true) && reads==2 && graphs==1);
  turnActive(m,-1); run(m,20); turnActive(m,2); run(m,20); turnActive(m,-1); run(m,300); CHECK(shows(m,424,40,third,true) && reads<=3);
  turnActive(m,-9); run(m,300); CHECK(shows(m,312,25,oldest));      // the notches that come together all count
  turnActive(m,9); run(m,30); CHECK(atRest(m)); run(m,600);
  turnActive(m,-1); turnActive(m,1); run(m,300); CHECK(atRest(m)); run(m,600);   // back before anything was read

  // ---- it stays PAST_COFFEE_SHOW_MS after the LAST action
  turn(m,-1); run(m,PAST_COFFEE_SHOW_MS-2000); CHECK(shows(m,350,35,newest)); turn(m,-1); run(m,PAST_COFFEE_SHOW_MS-500); CHECK(shows(m,328,30,second));
  calls.clear(); run(m,1000); CHECK(atRest(m) && rowDrawn());

  // ---- a push of the encoder closes it, without a tare though the scale is there; its weight has left the screen meanwhile
  { const auto weigh=[&](int ms){ for(int i=0;i<ms/100;i++){ Serial.in+="w 12.3\n"; run(m,100); } };
    const auto push=[&](){ encSet(0,1); weigh(100); encSet(1,1); weigh(400); };
    weigh(3000); CHECK(m.snapshot().scaleShown && weightShown(screenOf(m)));
    turn(m,-1); weigh(500); CHECK(shows(m,350,35,newest) && !weightShown(screenOf(m)));
    Serial.out.clear(); push(); CHECK(!m.snapshot().pastCoffee.open && Serial.out.find("TARE")==std::string::npos && weightShown(screenOf(m)) && !inSettingsMode(m));
    push(); CHECK(Serial.out.find("TARE\n")!=std::string::npos);     // at rest it tares, as before
    run(m,3000); Serial.in.clear(); Serial.out.clear(); }

  // ---- the long push: the settings mode; the select button: the flush, and no coffee comes back after it; the steam switch
  turn(m,-1); run(m,400); CHECK(shows(m,350,35,newest)); encSet(0,1); run(m,LONG_PUSH_MS+100); encSet(1,1); run(m,300);
  CHECK(inSettingsMode(m) && !m.snapshot().pastCoffee.open && volumeShown(screenOf(m))==20 && activeParameter(m)==PARAMETER_VOLUME);
  encSet(0,1); run(m,LONG_PUSH_MS+100); encSet(1,1); run(m,600); CHECK(!inSettingsMode(m) && atRest(m));
  // a recall right after the exit: the ring of the mode has gone at once, the graph never meets it
  encSet(0,1); run(m,LONG_PUSH_MS+100); encSet(1,1); run(m,900); CHECK(inSettingsMode(m)); encSet(0,1); run(m,LONG_PUSH_MS+20); encSet(1,1); run(m,100); CHECK(!inSettingsMode(m) && ringSlices(m)==0);
  calls.clear(); turn(m,-1); run(m,300); CHECK(shows(m,350,35,newest) && graphsDrawn()==1); run(m,500); CHECK(ringSlices(m)==0 && graphsDrawn()==1); turn(m,1); run(m,600); CHECK(atRest(m));
  turn(m,-1); run(m,400); CHECK(shows(m,350,35,newest)); calls.clear(); pins[PIN_SELECT_BUTTON]=0; run(m,100);
  CHECK(m.snapshot().state==EXTRACTION_FLUSHING && PUMPON && !m.snapshot().pastCoffee.open); pins[PIN_SELECT_BUTTON]=1;
  for(int i=0;i<100 && m.snapshot().active;i++) run(m,100); run(m,300); CHECK(atRest(m) && graphsDrawn()==0);
  turn(m,-1); run(m,400); CHECK(shows(m,350,35,newest)); pins[PIN_STEAM_SWITCH]=0; run(m,300);
  CHECK(m.snapshot().steaming && !m.snapshot().pastCoffee.open); pins[PIN_STEAM_SWITCH]=1; run(m,300); if(cooldownRunning(m)) { pushButton(m); releaseButton(m); } run(m,3000); CHECK(atRest(m));

  // ---- a setting that waits to be written, its moment falling on each pass of a recall: opened, read, drawn, closed
  shared=0;
  for(int wait=0;wait<=700;wait+=10){
    setDraft(m,&Settings::flush,wait/10%2 ? 5 : 6); saveDraft(m); const int ops=EEPROM.blockOps; run(m,SETTINGS_SAVE_DELAY_MS-600+wait);
    turnActive(m,-1); run(m,200); turnActive(m,1); run(m,2500); CHECK(atRest(m) && EEPROM.blockOps>ops);
  }
  CHECK(shared==0);

  // ---- the settings replaced from the phone close it too (they are written at once, in the pass that closes it, as over a result: counted once)
  turn(m,-1); run(m,400); CHECK(shows(m,350,35,newest)); Serial.in="s volume 20\n"; run(m,400); CHECK(atRest(m)); Serial.in.clear(); Serial.out.clear();
  CHECK(shared==1 && !startedLate); shared=0;

  // ---- the start button: the pump in the very pass of the push, whatever the recall was doing: shown, waiting for the turns, reading
  for(int wait=0;wait<=200;wait+=10){
    run(m,1000); turnActive(m,-1); run(m,wait);
    long heads=0; bool inOnePass=false;
    pins[PIN_START_BUTTON]=0;
    for(int i=0;i<10 && !inOnePass;i++){ const bool active=m.snapshot().active; heads=EEPROM.watchedReads; t+=10; m.update(); inOnePass=!active && m.snapshot().active && PUMPON && pins[PIN_VALVE_RELAY]==1; }
    CHECK(inOnePass && !m.snapshot().pastCoffee.open && volumeShown(screenOf(m))==0);
    CHECK(EEPROM.watchedReads==heads);   // no coffee read in that pass
    pins[PIN_START_BUTTON]=1; run(m,100); CHECK(extractionOf(m).isActive() && !startedLate); pushButton(m); releaseButton(m); run(m,3000);
  }
  CHECK(!startedLate); run(m,(int)EXTRACTION_RESULT_DISPLAY_MS+1000); CHECK(atRest(m));

  // ---- over a result: to the left, the coffee BEFORE it; back, itself; then the rest screen
  const auto brew=[&](float seconds,bool byHand=false){   // to its target, or stopped by hand
    pressStart(m); const unsigned long t0=t;
    while(t-t0<seconds*1000){ flowOf(m).in+=0.01f; flowOf(m).rate=300; passWithPressure(m,min((t-t0)*0.002f,6.0f)); }
    if(byHand) pressStart(m); else fillCup(m,[&]{ passWithPressure(m,6); });
    flowOf(m).rate=0;
  };
  journalCoffee(35,70,40,350);   // (the starts above are in the journal, too short for the list)
  brew(15); passWithPressure(m,1); turn(m,-1); passWithPressure(m,1); CHECK(m.snapshot().settlePending && !m.snapshot().pastCoffee.open && resultShown(m));   // not while the drops are counted
  for(int i=0;i<300;i++) passWithPressure(m,1); CHECK(resultShown(m)); const int own=m.snapshot().pressureCurve.count, cup=extractionOf(m).volumeTenths(), seconds=(int)extractionOf(m).durationSeconds();
  const std::string result=lastGraph();
  turn(m,-1); run(m,400); { const PastCoffee&p=m.snapshot().pastCoffee; CHECK(p.open && p.ready && p.volumeTenths==350 && p.durationSeconds==35 && p.curve.count==70 && !resultShown(m)); }
  turn(m,1); run(m,400); CHECK(shows(m,cup,seconds,result.c_str()) && m.snapshot().pastCoffee.curve.count==own);   // exactly the graph of its result
  turn(m,1); run(m,400); CHECK(atRest(m)); run(m,600);
  // to the right over the result: the profiles, as before
  brew(15); for(int i=0;i<300;i++) passWithPressure(m,1); CHECK(resultShown(m)); turn(m,1); run(m,200); CHECK(screenOf(m).profileScreen() && !resultShown(m)); run(m,4000);
  // over a false start, which is not in the list: the most recent of the list
  brew(4,true); for(int i=0;i<300;i++) passWithPressure(m,1); CHECK(resultShown(m)); turn(m,-1); run(m,400);
  CHECK(m.snapshot().pastCoffee.ready && m.snapshot().pastCoffee.durationSeconds==15); turn(m,1); run(m,1000);
  // a turn made while the line and the curve wait to be written: they are written first, then the list is read
  brew(18); passWithPressure(m,1); while(m.snapshot().settlePending) passWithPressure(m,1); CHECK(journalOf(m).writePending()); shared=0; turnActive(m,-1); run(m,1000);
  CHECK(!journalOf(m).writePending() && !journalOf(m).curvePending() && m.snapshot().pastCoffee.ready && m.snapshot().pastCoffee.durationSeconds==15 && shared==0);
  turn(m,1); run(m,300); CHECK(m.snapshot().pastCoffee.ready && m.snapshot().pastCoffee.durationSeconds==18 && m.snapshot().pastCoffee.curve.count==m.snapshot().pressureCurve.count); turn(m,1); run(m,1000); CHECK(atRest(m));

  // ---- the only coffee of the journal is the one of the result: a turn to the left leaves it there
  { memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore s2; s2.load(); SAVE(s2,preinfusion,0); SAVE(s2,preinfusionWait,0); SAVE(s2,volume,20); }
  brew(15); for(int i=0;i<300;i++) passWithPressure(m,1); CHECK(resultShown(m)); turn(m,-1); run(m,400); CHECK(resultShown(m) && !m.snapshot().pastCoffee.open);
  run(m,(int)EXTRACTION_RESULT_DISPLAY_MS); CHECK(atRest(m));
  stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0; Serial.in.clear(); Serial.out.clear();
  EEPROM.watched=-1;
  printf("past coffees: ok (longest reading %d bytes)\n",longest);
}

// The recall shows only the coffees that went to their end, TARGET or TIMER (asked by the user 2026-12-24), as the box "only complete coffees" of
// the journal page: the others are not there for the turns, whatever their place in the journal. The result of a coffee is not concerned.
static void onlyCompleteRecalled(){
  const auto blank=[](){ memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20); };
  const auto pause=[](CoffeeMachine&m,int ms){ for(int i=0;i<ms/20;i++) passWithPressure(m,0); };
  // one detent, by the pins of the encoder: a gesture, for the time a recall lasts
  const auto turned=[&](CoffeeMachine&m,int dir){
    calls.clear(); encSet(dir>0,dir<0); pause(m,20); encSet(0,0); pause(m,20); encSet(dir<0,dir>0); pause(m,20); encSet(1,1); pause(m,400);
  };
  const auto recalled=[](CoffeeMachine&m,int number,const char*line){
    const PastCoffee&p=m.snapshot().pastCoffee; const bool ok=p.open && p.ready && p.number==number && pastLines()==line && !resultShown(m);
    if(!ok) printf("open %d #%d %s\n",p.open,p.number,pastLines().c_str());
    return ok;
  };
  const auto atRest=[](CoffeeMachine&m){ return !m.snapshot().pastCoffee.open && !resultShown(m) && !screenOf(m).profileScreen() && volumeShown(screenOf(m))==20; };
  const auto stoppedByHand=[](CoffeeMachine&m){
    pressStart(m); const unsigned long t0=t;
    while(t-t0<15000){ flowOf(m).in+=0.01f; flowOf(m).rate=300; passWithPressure(m,min((t-t0)*0.002f,6.0f)); }
    pressStart(m); flowOf(m).rate=0; for(int i=0;i<300;i++) passWithPressure(m,1);
    Journal j; JournalEntry e; CHECK(j.read(0,e) && e.reason==END_USER && e.duration==15);
  };
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1); probeAt(93); Serial.in.clear(); Serial.out.clear();

  // ---- the rule and the word of the journal line that the page filters on ("#12 TARGET ..."): the same for every reason there is
  for(int reason=END_TARGET;reason<=END_OVERPRESSURE;reason++){
    JournalEntry e; memset(&e,0,sizeof(e)); e.reason=(uint8_t)reason; char line[160], word[24]=""; int number=-1;
    formatJournalEntry(e,line,sizeof(line)); CHECK(sscanf(line,"#%d %23s",&number,word)==2);
    const bool complete=strcmp(word,"TARGET")==0 || strcmp(word,"TIMER")==0;
    CHECK(wentToItsEnd(e)==complete && complete==(reason==END_TARGET || reason==END_TIMER));
  }

  // ---- every reason in the journal, the last ones not to be shown: #5, #4 (TIMER), #2 and #0 are, with their own numbers, both ways
  blank();
  const EndReason mixed[]={END_TARGET,END_USER,END_TARGET,END_OVERPRESSURE,END_TIMER,END_TARGET,END_NO_WATER,END_MAX_TIME,END_DIMMER};
  for(const EndReason reason:mixed) journalCoffee(25,50,20,300,false,0,reason);
  { CoffeeMachine m; t+=1000; m.begin(); pause(m,3000);
    static uint8_t before[sizeof(EEPROM.mem)]; memcpy(before,EEPROM.mem,sizeof(before)); const int ops=EEPROM.blockOps;
    turned(m,-1); CHECK(recalled(m,5,"past(#5 Ascaso)"));
    turned(m,-1); CHECK(recalled(m,4,"past(#4 Ascaso)"));
    turned(m,-1); CHECK(recalled(m,2,"past(#2 Ascaso)"));
    turned(m,-1); CHECK(recalled(m,0,"past(#0 Ascaso)"));
    turned(m,-1); CHECK(m.snapshot().pastCoffee.open && m.snapshot().pastCoffee.number==0 && graphsDrawn()==0);   // the oldest one stays
    turned(m,1);  CHECK(recalled(m,2,"past(#2 Ascaso)"));
    turned(m,1);  CHECK(recalled(m,4,"past(#4 Ascaso)"));
    turned(m,1);  CHECK(recalled(m,5,"past(#5 Ascaso)"));
    turned(m,1);  CHECK(atRest(m) && rowDrawn() && graphsDrawn()==0);
    CHECK(EEPROM.blockOps==ops && memcmp(before,EEPROM.mem,sizeof(before))==0);   // looked at, never written
    pause(m,1000);

    // ---- a coffee stopped by hand: its own result and graph as ever; to the left the last one that went to its end, back: the rest screen
    calls.clear(); stoppedByHand(m); CHECK(resultShown(m) && graphsDrawn()>0 && pastLines()=="");
    turned(m,-1); CHECK(recalled(m,5,"past(#5 Ascaso)"));
    turned(m,1);  CHECK(atRest(m)); pause(m,1000); }

  // ---- none went to its end: as with an empty journal, from the rest screen and over a result
  blank(); for(const EndReason reason:mixed) if(reason!=END_TARGET && reason!=END_TIMER) journalCoffee(25,50,20,300,false,0,reason);
  { CoffeeMachine m; t+=1000; m.begin(); pause(m,3000);
    turned(m,-1); CHECK(atRest(m) && graphsDrawn()==0);
    stoppedByHand(m); turned(m,-1); CHECK(resultShown(m) && !m.snapshot().pastCoffee.open);
    pause(m,(int)EXTRACTION_RESULT_DISPLAY_MS+1000); CHECK(atRest(m));
    turned(m,1); CHECK(screenOf(m).profileScreen()); }

  // ---- the number of the lines goes from 255 back to 0: the coffees follow each other, by their numbers
  blank(); for(int i=0;i<258;i++) journalCoffee(25,50,20,300);
  { CoffeeMachine m; t+=1000; m.begin(); pause(m,3000);
    for(const int number:{1,0,255,254}){ char line[24]; snprintf(line,sizeof(line),"past(#%d Ascaso)",number); turned(m,-1); CHECK(recalled(m,number,line)); }
    turned(m,1); CHECK(recalled(m,255,"past(#255 Ascaso)")); turned(m,1); CHECK(recalled(m,0,"past(#0 Ascaso)"));
    // the lines of the list overwritten while it is open (nothing of the machine does it): none is shown in their place, the recall ends
    for(int i=0;i<JOURNAL_COUNT;i++) journalCoffee(30,60,30,400,false,1);
    calls.clear(); turned(m,-1); pause(m,2000); CHECK(!m.snapshot().pastCoffee.open && pastLines()=="");
    pause(m,1000); turned(m,-1); CHECK(recalled(m,50,"past(#50 Adaptive)")); }
  stubPressureCount=0; Serial.in.clear(); Serial.out.clear();
  printf("only the coffees that went to their end are recalled: ok\n");
}

// Run last: it moves the clock by hours after a console line
static void screenOffNever(){
  // "screenoff" 0: the picture stays lit
  { CoffeeMachine z; z.begin(); Serial.in="s screenoff 0\n"; for(int i=0;i<30;i++){ t+=10; z.update(); } CHECK(settings(z).screenOffMinutes==0);
    for(int i=0;i<300 && !isStandby(z);i++){ t+=STANDBY_MINUTES*1000UL/4; z.update(); } CHECK(z.snapshot().standby);
    calls.clear(); for(int i=0;i<200;i++){ t+=60000; z.update(); } CHECK(z.snapshot().standby && count("backlight(0,0,0,0)")==0);
    Serial.in="s screenoff 10\n"; for(int i=0;i<30;i++){ t+=10; z.update(); } Serial.in.clear(); Serial.out.clear(); }
  printf("screen off never: ok\n");
}

// The line NEWSHOT: once per change of the journal, when the line and its curve are in the flash (the bridge then reads the journal)
static void journalNotified(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  CoffeeMachine m; t=1000; m.begin();
  Serial.out.clear();
  auto count=[](){ int n=0; for(size_t at=Serial.out.find("NEWSHOT\n"); at!=std::string::npos; at=Serial.out.find("NEWSHOT\n",at+1)) n++; return n; };
  for(int i=0;i<100;i++){ t+=10; m.update(); }
  CHECK(count()==0);
  pressStart(m); const unsigned long t0=t;
  for(int i=0;i<3000;i++){
    t+=10;
    if(extractionOf(m).isActive()){ flowOf(m).in=(t-t0)*0.005f; flowOf(m).rate=300; CHECK(count()==0); } else flowOf(m).rate=0;
    const bool before=count()>0; m.update();
    if(!before && count()>0){
      Journal j; JournalEntry e; uint8_t curve[CURVE_BYTES]; uint16_t n=0;
      CHECK(!journalOf(m).curvePending() && j.read(0,e) && j.readCurve(e.sequence,curve,n) && n>0);
    }
  }
  CHECK(count()==1);
  journalOf(m).setLastCal(38); Serial.out.clear();
  for(int i=0;i<100;i++){ t+=10; m.update(); }
  CHECK(count()==1);
  printf("journal notified: ok\n");
}

// The pass where the water after the stop is final (ScreenFeed, from the snapshot): the final volume is shown in that very pass, and the
// line of the journal, ready in it too, is not written before it is drawn: in a later pass
static void settledShownThenWritten(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  CoffeeMachine m; t=1000; m.begin();
  for(int i=0;i<100;i++){ t+=10; m.update(); }
  pressStart(m); const unsigned long t0=t; int lastShown=-1, changes=0; unsigned long lastChange=0;
  m.update(); CHECK(m.snapshot().active && volumeInTenths(screenOf(m)) && volumeShown(screenOf(m))==0);   // "0.0 ml" in place of the target, in the pass that sees the start
  for(int i=0;i<3000 && extractionOf(m).isActive();i++){ t+=10; flowOf(m).in=(t-t0)*0.005f; flowOf(m).rate=300; m.update();
    if(m.snapshot().active){ const int shown=volumeShown(screenOf(m)), counted=m.snapshot().volumeTenths;
      CHECK(volumeInTenths(screenOf(m)) && volumeTagShown(screenOf(m))==PHASE_TAG_TENTHS && shown==counted);   // the look of the result: nothing moves at the stop
      if(shown!=lastShown){ CHECK(changes==0 || t-lastChange>=VOLUME_PERIOD_MS); lastChange=t; lastShown=shown; changes++; } } }   // drawn 4 times per second at most
  CHECK(changes>10);
  flowOf(m).rate=0;
  // the final volume in the very pass of the stop (the graph comes in the next pass)
  CHECK(!m.snapshot().active && volumeInTenths(screenOf(m)) && volumeTagShown(screenOf(m))==PHASE_TAG_TENTHS && volumeShown(screenOf(m))==extractionOf(m).volumeTenths());
  CHECK(extractionOf(m).settlePending() && busy(m));   // (its end counted, not shown yet or the water still coming: nothing from the console)
  const uint16_t atStop=extractionOf(m).volumeTenths(); flowOf(m).in=flowOf(m).in+6.0f;   // the water of the stop
  bool seen=false;
  for(int i=0;i<1000 && !seen;i++){
    t+=10; const int ops=EEPROM.blockOps; m.update();
    if(!m.snapshot().settlePending){
      seen=true;
      CHECK(m.snapshot().volumeTenths>atStop && volumeInTenths(screenOf(m)) && volumeShown(screenOf(m))==(int)extractionOf(m).volumeTenths() && resultShown(m));
      CHECK(journalOf(m).writePending() && EEPROM.blockOps==ops);
    }
  }
  CHECK(seen);
  for(int i=0;i<100;i++){ t+=10; m.update(); }
  CHECK(!journalOf(m).writePending() && !busy(m));
  // a flush over the result keeps the tenth; the target that comes back at the end is whole
  startFlush(m); for(int i=0;i<20;i++){ t+=10; m.update(); } CHECK(m.snapshot().state==EXTRACTION_FLUSHING && volumeInTenths(screenOf(m)) && volumeShown(screenOf(m))==extractionOf(m).volumeTenths());
  for(int i=0;i<3000 && m.snapshot().active;i++){ t+=10; m.update(); } CHECK(resultShown(m) && volumeInTenths(screenOf(m)));
  for(int i=0;i<(int)(EXTRACTION_RESULT_DISPLAY_MS/10)+100;i++){ t+=10; m.update(); } CHECK(!resultShown(m) && !volumeInTenths(screenOf(m)) && volumeShown(screenOf(m))==20);
  printf("settled shown then written: ok\n");
}

// The line of the journal is made some seconds after the stop, with the settings the extraction STARTED with: what is turned in the
// settings mode while the last water is counted belongs to the next one
static void journalKeepsItsSettings(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,10); SAVE(st,preinfusionWait,3);
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
  const int volume=settings(m).volume;
  pressStart(m); for(int i=0;i<200 && extractionOf(m).state()!=EXTRACTION_RUNNING;i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
  for(int i=0;i<20;i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
  pressStart(m); step(m,100);
  CHECK(!m.snapshot().active && m.snapshot().settlePending);
  toggleSettings(m); CHECK(inSettingsMode(m)); turnActive(m,7);
  gotoParam(m,PARAMETER_PREINFUSION); turnActive(m,5);
  gotoParam(m,PARAMETER_PREINFUSION_WAIT); turnActive(m,2);
  CHECK(settings(m).volume==volume+7 && settings(m).preinfusion==15 && settings(m).preinfusionWait==5 && extractionOf(m).settlePending());
  for(int i=0;i<150;i++) step(m,100);
  Journal j; JournalEntry e;
  CHECK(j.read(0,e) && e.reason==END_USER && e.target==volume && e.preinfusion==10 && e.wait==3);
  printf("journal keeps its settings: ok\n");
}

// The screen follows the modes from the snapshot (ParameterPanel::followModes()): the transitions that skip a step or share a pass
static void modesFollowed(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93.0);
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,20);
  const auto brewing=[&](){ return !screenOf(m).steaming() && !screenOf(m).coolingDown() && activeParameter(m)==PARAMETER_VOLUME; };

  // the result of an extraction is dropped by the steaming mode: it does not come back after it
  pressStart(m); for(int i=0;i<600 && extractionOf(m).isActive();i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
  waitSettle(m); CHECK(resultShown(m));
  steamOn(m); CHECK(m.snapshot().steaming && screenOf(m).steaming() && !resultShown(m) && activeParameter(m)==PARAMETER_TEMPERATURE);

  // steaming -> cooldown -> steaming again
  probeAt(140); for(int i=0;i<20;i++) step(m,100);
  steamOff(m); CHECK(m.snapshot().cooldown && screenOf(m).coolingDown() && !screenOf(m).steaming());
  steamOn(m); CHECK(m.snapshot().steaming && screenOf(m).steaming() && !screenOf(m).coolingDown() && activeParameter(m)==PARAMETER_TEMPERATURE);

  // nothing is written in the pass where the mode changes, even a line that is due: the screen has not begun its fade yet
  settle(m); saveDraft(m); t+=SETTINGS_SAVE_DELAY_MS+10;
  { const int ops=EEPROM.blockOps; setDraft(m,&Settings::steamingTemperature,settings(m).steamingTemperature+1); saveDraft(m);
    settingsChangedAt(m)=t-SETTINGS_SAVE_DELAY_MS-10; forceSteaming(m,false); m.update();
    CHECK(EEPROM.blockOps==ops && brewing()); step(m,10); CHECK(EEPROM.blockOps==ops+1); }
  forceSteaming(m,true); step(m,10); CHECK(screenOf(m).steaming());

  probeAt(93.0); steamOff(m); modesOf(m).stopCooldown(); step(m,20); CHECK(brewing());

  // the standby comes in the steaming mode (it is never left by itself here): the switch opened wakes and leaves the mode in one pass
  setDraft(m,&Settings::steamTimeoutMinutes,0); steamOn(m); CHECK(m.snapshot().steaming);
  for(int i=0;i<STANDBY_MINUTES*60+40;i++) step(m,1000);
  CHECK(m.snapshot().standby && m.snapshot().steaming && standbyPictureShown(screenOf(m)));
  probeAt(140); for(int i=0;i<200 && !(probeOf(m).isValid() && probeOf(m).celsius()>135);i++) step(m,100);
  CHECK(isStandby(m) && probeOf(m).isValid());
  steamOff(m); CHECK(!m.snapshot().standby && !standbyPictureShown(screenOf(m)) && cooldownRunning(m) && screenOf(m).coolingDown());
  pressStart(m); step(m,20); CHECK(!m.snapshot().cooldown && brewing() && !PUMPON);

  // the screen off in the standby is over with it, and comes again in the next one
  probeAt(93.0);
  for(int n=0;n<2;n++){
    for(int i=0;i<(STANDBY_MINUTES+STANDBY_SCREEN_OFF_MINUTES)*60+60;i++) step(m,1000);
    CHECK(m.snapshot().standby && m.snapshot().screenOff && backlightHeldOff(screenOf(m)));
    controlOf(m).activity(t); controlOf(m).wake(); step(m,20);
    CHECK(!m.snapshot().screenOff && !backlightHeldOff(screenOf(m)) && brewing());
  }
  // left without the probe: the cooldown is over in the same pass, the brewing screen comes back directly
  // (last: a probe that failed stays so until a restart)
  steamOn(m); CHECK(screenOf(m).steaming());
  rtdRegister=0; for(int i=0;i<50 && probeOf(m).isValid();i++) step(m,200);
  CHECK(!probeOf(m).isValid() && screenOf(m).steaming());
  steamOff(m); CHECK(!m.snapshot().cooldown && cooldownEnd(m)==COOLDOWN_NO_PROBE && brewing() && !PUMPON);
  probeAt(93.0);
  printf("modes followed by the screen: ok\n");
}

// What is being edited is a draft: the control, the heater and the flash get it when it is validated, not before
static void draftAndInForce(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93.0); Serial.in.clear(); Serial.out.clear();
  {
    CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
    const double setpoint=heaterSetpoint(m); const int before=inForce(m).temperature;
    toggleSettings(m); gotoParam(m,PARAMETER_TEMPERATURE); settle(m); toggleEdit(m); turnActive(m,3); settle(m);
    CHECK(settings(m).temperature==before+3 && inForce(m).temperature==before && heaterSetpoint(m)==setpoint && st.load().temperature==before);
    controlOf(m).activity(t); toggleEdit(m); CHECK(inForce(m).temperature==before+3 && heaterSetpoint(m)==setpoint+3);
    settle(m); CHECK(st.load().temperature==before+3);
    // the mode left by its timeout validates too
    controlOf(m).activity(t); toggleEdit(m); turnActive(m,-3); CHECK(inForce(m).temperature==before+3);
    for(int i=0;i<(int)(SETTINGS_MODE_TIMEOUT_MS/100)+2;i++) step(m,100);
    CHECK(!inSettingsMode(m) && inForce(m).temperature==before && heaterSetpoint(m)==setpoint); settle(m); CHECK(st.load().temperature==before);

    // the start button refused (the water after the stop is counted) leaves the mode: what was being set is in force all the same
    pressStart(m); for(int i=0;i<40;i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
    pressStart(m); step(m,20); CHECK(!m.snapshot().active && m.snapshot().settlePending);
    toggleSettings(m); toggleEdit(m); turnActive(m,4); CHECK(settings(m).volume==24 && inForce(m).volume==20);
    pressStart(m); CHECK(!inSettingsMode(m) && !extractionOf(m).isActive() && inForce(m).volume==24);
    waitSettle(m); settle(m); CHECK(st.load().volume==24);

    // a loss from the phone reaches the cup counter at once, in the draft and in force
    Serial.in="s loss 44\n"; step(m,20); CHECK(inForce(m).loss==44 && settings(m).loss==44 && extractionOf(m).loss()==44);
    // a turn at rest to another profile: the cup counter gets the loss of the new one
    turnActive(m,1); turnActive(m,1);   // (the first turn only opens the screen of the profiles)
    CHECK(inForce(m).profile==settings(m).profile && inForce(m).loss!=44 && extractionOf(m).loss()==inForce(m).loss);
  }

  // the scale corrects the loss during an edit: the loss is saved, the value being edited is not
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  CoffeeMachine m; t=1000; m.begin(); Serial.in.clear(); Serial.out.clear();
  const float loss=inForce(m).loss; float cup=0;
  const auto weigh=[&](){ if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; } };
  for(int i=0;i<50;i++){ t+=10; weigh(); m.update(); }
  pressStart(m); CHECK(extractionOf(m).isActive()); const unsigned long t0=t;
  for(int i=0;i<2500 && extractionOf(m).isActive();i++){ t+=10; flowOf(m).in=(t-t0)*0.005f; flowOf(m).rate=300; cup+=0.02f; weigh(); m.update(); }
  flowOf(m).rate=0; CHECK(extractionOf(m).settlePending() && extractionOf(m).endReason()==END_TARGET);
  toggleSettings(m); toggleEdit(m); turnActive(m,9); CHECK(settings(m).volume==29);
  for(int i=0;i<900;i++){ t+=10; weigh(); controlOf(m).activity(t); m.update(); }   // the drops, the correction, its write; still in the edit
  CHECK(inSettingsMode(m) && editingParameter(m) && extractionOf(m).weighed());
  CHECK(inForce(m).loss!=loss && settings(m).loss==inForce(m).loss && extractionOf(m).loss()==inForce(m).loss);
  CHECK(settings(m).volume==29 && inForce(m).volume==20);
  { const Settings saved=st.load(); CHECK(saved.volume==20 && std::fabs(saved.loss-inForce(m).loss)<0.01f); }
  toggleEdit(m); CHECK(inForce(m).volume==29 && inForce(m).loss!=loss);
  Serial.in.clear(); Serial.out.clear();
  printf("draft and settings in force: ok\n");
}

// The starts do not call the screen: it sees them in the snapshot of the same pass
static void startsSeen(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20); SAVE(st,flush,4);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93.0); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);

  // an extraction started over the profile screen: the usual screen, the values from 0, in that very pass
  turnActive(m,1); step(m,20); CHECK(screenOf(m).profileScreen());
  startExtraction(m,t); step(m,20);
  CHECK(m.snapshot().active && !screenOf(m).profileScreen() && volumeShown(screenOf(m))==0 && durationShown(screenOf(m))==0);
  for(int i=0;i<600 && extractionOf(m).isActive();i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
  waitSettle(m); CHECK(resultShown(m)); const int result=volumeShown(screenOf(m)); CHECK(result>10);

  // a flush over the result: its arc from empty, the result back at its end
  pushSelect(m,PUSH_SHORT); step(m,20);
  CHECK(extractionOf(m).isFlush() && arcWanted(screenOf(m))<=2 && volumeShown(screenOf(m))==result && durationTagShown(screenOf(m))==PHASE_TAG_FLUSH);
  for(int i=0;i<60;i++) step(m,100);
  CHECK(!m.snapshot().active && resultShown(m) && volumeShown(screenOf(m))==result && arcWanted(screenOf(m))==0);

  // a flush that becomes a warm up keeps its arc, the result does not come back
  pushSelect(m,PUSH_SHORT); for(int i=0;i<20;i++) step(m,100);
  { const int arc=arcWanted(screenOf(m)); CHECK(arc>ARC_SEGMENTS/3);
    pushSelect(m,PUSH_LONG); step(m,20);
    CHECK(extractionOf(m).isWarming() && arcWanted(screenOf(m))>=arc-3 && durationTagShown(screenOf(m))==PHASE_TAG_WARM); }
  pushSelect(m,PUSH_SHORT); step(m,20); CHECK(!m.snapshot().active && !resultShown(m) && volumeShown(screenOf(m))==20);
  waitSettle(m);

  // a flush stopped and an extraction started between two passes: never seen at rest, the extraction starts from 0 all the same
  pushSelect(m,PUSH_SHORT); for(int i=0;i<20;i++) step(m,100);
  CHECK(extractionOf(m).isFlush() && arcWanted(screenOf(m))>0);
  pressStart(m); pressStart(m); step(m,20);
  CHECK(m.snapshot().state==EXTRACTION_RUNNING && arcWanted(screenOf(m))==0 && volumeShown(screenOf(m))==0 && durationTagShown(screenOf(m))==PHASE_TAG_NONE);
  pressStart(m); step(m,20); waitSettle(m);
  printf("starts seen by the screen: ok\n");
}

// What the interface asks, in its order: the interface alone, over a control that only writes the requests down
struct RequestLog : MachineRequests {
  std::string log; Settings last;
  void activity(uint32_t) override {}
  void wake() override { log+="wake "; }
  void startPushed() override { log+="start "; }
  void selectPushed(bool warm) override { log+=warm?"warm ":"flush "; }
  void tareAsked() override { log+="tare "; }
  void pastCoffeesTurned(int16_t older, bool overResult) override { char s[24]; snprintf(s,24,"past%d%s ",older,overResult?"r":""); log+=s; }
  void pastCoffeesClosed() override { log+="pastclosed "; }
  void pressureTurned(int16_t steps) override { char s[24]; snprintf(s,24,"bar%+d ",steps); log+=s; }
  void steamSwitched(bool closed) override { log+=closed?"steam ":"steamoff "; }
  void settingsValidated(const Settings &settings) override { log+="settings "; last=settings; }
  void cupWeightEntered(uint8_t grams, bool changed) override { char s[24]; snprintf(s,24,"cup%d%s ",grams,changed?"!":""); log+=s; }
  std::string take(){ std::string r=log; log.clear(); return r; }
};
static void requestOrder(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1);
  RequestLog r; MachineSnapshot s; UserInterface ui(r,s);
  t+=1000; ui.begin(SettingsStore().load()); s.temperatureValid=true; s.celsius=93; s.settingsLossMl=editorOf(ui).settings().loss; ui.showFirstScreen();
  auto run=[&](int ms){ for(int i=0;i<ms/10;i++){ t+=10; s.at=s.lastActivityAt=t; ui.pollInputs(); ui.checkSettingsTimeout(t); ui.showMachine(); ui.showStatus(); ui.draw(t); } };
  auto click=[&](int pin,int ms){ pins[pin]=0; run(ms); pins[pin]=1; run(DOUBLE_PUSH_MS+100); };
  run(100); CHECK(r.take()=="");
  // CAL offered by the control: the weight, then the settings, then the start, and CAL is over though the control still offers it
  auto offer=[&](uint16_t ml){ s.calOffered=false; run(10); s.calOffered=true; s.calEstimateMl=ml; run(10); };
  auto setCal=[&](int delta){ toggleSettings(ui); panelOf(ui).selectNextParameter(); CHECK(editorOf(ui).active()==PARAMETER_CALIBRATION);
                              toggleEdit(ui); if(delta) turnActive(ui,delta); r.take(); };
  offer(40); CHECK(editorOf(ui).calibrationAvailable() && editorOf(ui).calibrationValue()==40);
  setCal(-5); click(PIN_START_BUTTON,100);
  CHECK(r.take()=="cup35! settings start " && !inputOf(ui).settingsMode() && editorOf(ui).active()==PARAMETER_VOLUME && !editorOf(ui).calibrationAvailable());
  run(100); CHECK(!editorOf(ui).calibrationAvailable());
  // the estimate left as it was; then the same when the mode is left by its double push, without a start
  offer(41); setCal(0); click(PIN_START_BUTTON,100); CHECK(r.take()=="cup41 settings start " && editorOf(ui).active()==PARAMETER_VOLUME);
  offer(42); setCal(1); leaveSettings(ui); CHECK(r.take()=="cup43! settings ");
  // a value being edited goes before a start, with the start
  toggleSettings(ui); toggleEdit(ui); const int volume=editorOf(ui).settings().volume; turnActive(ui,3); CHECK(r.take()=="");
  click(PIN_START_BUTTON,100); CHECK(r.take()=="settings start " && r.last.volume==volume+3);
  // the select button outside the settings mode: the settings, then the push; the warm up over the flush sends nothing more
  pins[PIN_SELECT_BUTTON]=0; run(100); CHECK(r.take()=="settings flush "); s.active=true; s.state=EXTRACTION_FLUSHING;
  run(LONG_PUSH_MS); CHECK(r.take()=="warm "); pins[PIN_SELECT_BUTTON]=1; s.state=EXTRACTION_WARMING; run(DOUBLE_PUSH_MS+100);
  click(PIN_SELECT_BUTTON,100); CHECK(r.take()=="flush ");   // (its stop: the control's to say)
  // a push over what runs, a calibration or a cooldown: the push alone
  click(PIN_START_BUTTON,100); CHECK(r.take()=="start "); s.active=false; s.state=EXTRACTION_FINISHED;
  s.calibrating=true; click(PIN_START_BUTTON,100); click(PIN_SELECT_BUTTON,100); CHECK(r.take()=="start flush "); s.calibrating=false;
  s.cooldown=true; click(PIN_START_BUTTON,100); click(PIN_SELECT_BUTTON,100); CHECK(r.take()=="start "); s.cooldown=false;
  // no start in the steaming mode, which leaves the settings mode and validates what was being set
  toggleSettings(ui); toggleEdit(ui); turnActive(ui,1); CHECK(r.take()=="");
  s.steaming=true; run(10); CHECK(r.take()=="settings " && r.last.volume==volume+4 && !inputOf(ui).settingsMode() && !settingsModeOn(screenOf(ui)) && screenOf(ui).steaming());
  click(PIN_START_BUTTON,100); click(PIN_SELECT_BUTTON,100); CHECK(r.take()=="");
  printf("order of the requests: ok\n");
}

// The gestures judged on the snapshot of the last pass, the control deciding with its real state
static void gesturesOnSnapshot(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20); SAVE(st,flush,5);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1); probeAt(93.0); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
  auto both=[&](int level){ pins[PIN_START_BUTTON]=level; pins[PIN_SELECT_BUTTON]=level; for(int i=0;i<10;i++) step(m,20); };

  // both buttons in one pass: the flush starts, and the start button, judged at rest too, stops it: no extraction, no water left
  both(0); CHECK(!m.snapshot().active && !PUMPON && pins[PIN_VALVE_RELAY]==0); both(1); for(int i=0;i<30;i++) step(m,20);
  CHECK(!m.snapshot().active && !PUMPON);
  // in standby: they only wake the machine, both of them
  forceStandby(m); step(m,20); both(0); both(1); CHECK(!m.snapshot().standby && !m.snapshot().active && !PUMPON); for(int i=0;i<30;i++) step(m,20);

  // the start button while the drops are measured: out of the settings mode, validated, WITHOUT going back to the volume; nothing starts
  pushButton(m); releaseButton(m); for(int i=0;i<40;i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
  pushButton(m); releaseButton(m); CHECK(!m.snapshot().active && m.snapshot().settlePending);
  const int warm=inForce(m).warm;
  toggleSettings(m); gotoParam(m,PARAMETER_WARM); toggleEdit(m); turnActive(m,2); CHECK(inForce(m).warm==warm && extractionOf(m).settlePending());
  pushButton(m); CHECK(!inSettingsMode(m) && !editingParameter(m) && activeParameter(m)==PARAMETER_WARM && inForce(m).warm==warm+2);
  releaseButton(m); CHECK(!m.snapshot().active && !PUMPON);
  waitSettle(m); CHECK(activeParameter(m)==PARAMETER_WARM);

  // the warm up through the pins, by a long push then by a double one; the push goes back to the volume
  selectFor(m,0,100); CHECK(extractionOf(m).isFlush() && activeParameter(m)==PARAMETER_VOLUME); selectFor(m,0,LONG_PUSH_MS); CHECK(extractionOf(m).isWarming() && PUMPON);
  selectFor(m,1,600); selectFor(m,0,100); selectFor(m,1,600); CHECK(!m.snapshot().active); waitSettle(m);
  selectFor(m,0,100); selectFor(m,1,100); selectFor(m,0,100); CHECK(extractionOf(m).isWarming() && PUMPON);
  selectFor(m,1,600); selectFor(m,0,100); selectFor(m,1,600); CHECK(!m.snapshot().active && !PUMPON); waitSettle(m);

  // the weight of CAL corrects the loss, and the settings that follow it do not bring the old one back: neither the start, nor another profile
  for(int i=0;i<300;i++) step(m,100);
  runAuto(m); CHECK(editor(m).calibrationAvailable()); const float loss=inForce(m).loss, net=extractionOf(m).netVolumeMl();
  toggleSettings(m); gotoParam(m,PARAMETER_CALIBRATION); turnActive(m,-8); const int cup=editor(m).calibrationValue();
  pushButton(m); releaseButton(m);
  const float corrected=LossCalibration::byCup(loss,net,cup);
  CHECK(m.snapshot().active && corrected!=loss && inForce(m).loss==corrected && settings(m).loss==corrected && extractionOf(m).loss()==corrected && savedLoss()==corrected);
  pushButton(m); releaseButton(m); waitSettle(m); for(int i=0;i<300;i++) step(m,100);
  const int profile=inForce(m).profile; const uint8_t slot=inForce(m).slot();
  turnActive(m,1); turnActive(m,1); CHECK(inForce(m).profile!=profile && inForce(m).stored[slot].loss==corrected);
  turnActive(m,-1); CHECK(inForce(m).profile==profile && inForce(m).loss==corrected && settings(m).loss==corrected && extractionOf(m).loss()==corrected);
  // a loss the control corrects alone while the draft holds the old one (the pass is not over): kept by the settings that come, and by a change of profile
  mutableInForce(m).loss=corrected+2; saveDraft(m); CHECK(inForce(m).loss==corrected+2);
  mutableInForce(m).loss=corrected+4; turnActive(m,1); CHECK(inForce(m).profile!=profile && inForce(m).stored[slot].loss==corrected+4);
  turnActive(m,-1); CHECK(inForce(m).profile==profile && inForce(m).loss==corrected+4); step(m,20); CHECK(settings(m).loss==corrected+4);
  screenOf(m).leaveProfileScreen(); settle(m);

  // the timeout of the settings mode: put off by a gesture of the very pass it was due in, and by what the control counts as an action
  if(inSettingsMode(m)) toggleSettings(m); encRun(m,3000);
  encHoldLong(m); CHECK(inSettingsMode(m)); const unsigned long left=lastActionAt(uiOf(m))+SETTINGS_MODE_TIMEOUT_MS-t;
  t+=left-40; m.update(); CHECK(inSettingsMode(m)); encSet(1,0); step(m,1); encSet(0,0); step(m,1); encSet(0,1); step(m,1); encSet(1,1); t+=60; m.update();
  CHECK(inSettingsMode(m) && t-modesOf(m).lastActivityAt()<100); encRun(m,500); CHECK(inSettingsMode(m));
  t+=SETTINGS_MODE_TIMEOUT_MS-1000; controlOf(m).activity(t); m.update(); t+=2000; m.update(); CHECK(inSettingsMode(m));
  t+=SETTINGS_MODE_TIMEOUT_MS; m.update(); CHECK(!inSettingsMode(m));
  printf("gestures judged on the snapshot: ok\n");
}

// The console sees the snapshot and the settings in force, and asks the control through requests
static void consoleOnSnapshot(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; pins[PIN_VALVE_RELAY]=0;
  { // "s" during an edit: the list shows the settings in force; a change validates what is being set first, and keeps it
    CoffeeMachine m; t=1000; m.begin(); pressureWindows(m,0.0f,10);
    const int volume=inForce(m).volume;
    toggleSettings(m); toggleEdit(m); turnActive(m,3); step(m,20);
    CHECK(settings(m).volume==volume+3 && inForce(m).volume==volume);
    Serial.out.clear(); Serial.in="s\n"; step(m,20);
    char shown[40]; snprintf(shown,sizeof shown,"SET volume %d ",volume);
    CHECK(Serial.out.find(shown)!=std::string::npos && inForce(m).volume==volume && settings(m).volume==volume+3);   // not validated by a list
    Serial.out.clear(); Serial.in="s temp 95\n"; step(m,20);
    CHECK(Serial.out=="OK temp 95\n" && inForce(m).temperature==95 && settings(m).temperature==95);
    CHECK(inForce(m).volume==volume+3 && settings(m).volume==volume+3);   // what was being set is in force too
    Serial.out.clear(); Serial.in="s temp 400\n"; step(m,20); CHECK(Serial.out=="ERR out of range\n" && inForce(m).temperature==95);
  }
  { // a refused line changes nothing of what is being set
    CoffeeMachine m; t=1000; m.begin(); pressureWindows(m,0.0f,10);
    const int volume=inForce(m).volume;
    toggleSettings(m); toggleEdit(m); turnActive(m,3); step(m,20);
    Serial.out.clear(); Serial.in="s nothing 1\n"; step(m,20);
    CHECK(Serial.out=="ERR unknown name\n" && inForce(m).volume==volume && settings(m).volume==volume+3);
  }
  { // two commands in the same pass: the second is decided on the real state, not on the snapshot
    CoffeeMachine m; t=1000; m.begin(); pressureWindows(m,0.0f,10);
    for(int i=0;i<5;i++) pressureWindows(m,0.0f,16);
    Serial.out.clear(); commandsOf(m).handleValveLine(" 1"); commandsOf(m).handleCalibrationLine("opv",t);   // the valve by hand, then a calibration
    CHECK(Serial.out.find("VALVE open\n")==0 && calibrationOf(m).active() && valveHeldByHand(m));   // (the pass takes the valve back: below)
    step(m,20); CHECK(!valveHeldByHand(m) && calibrationOf(m).active());
    Serial.out.clear(); commandsOf(m).handleCalibrationLine("opv",t); CHECK(Serial.out=="ERR busy\n");   // the snapshot is older than the first one
    Serial.out.clear(); commandsOf(m).handleValveLine(" 1"); CHECK(Serial.out=="VALVE refused (busy)\n");
    Serial.in="c stop\n"; step(m,20);
    // the other way round: a calibration, then the valve, in one pass
    Serial.out.clear(); commandsOf(m).handleCalibrationLine("filter",t); commandsOf(m).handleValveLine(" 1");
    CHECK(calibrationOf(m).active() && Serial.out.find("VALVE refused (busy)\n")!=std::string::npos && !valveHeldByHand(m));
  }
  { // refusals while something runs
    CoffeeMachine m; t=1000; m.begin(); pressureWindows(m,0.0f,10);
    pressStart(m); for(int i=0;i<5;i++){ flowOf(m).in+=0.5f; step(m,100); }
    CHECK(m.snapshot().active);
    Serial.out.clear(); Serial.in="s temp 90\n"; step(m,20); CHECK(Serial.out=="ERR busy\n" && inForce(m).temperature!=90);
    Serial.out.clear(); Serial.in="s flowstop 0.6\n"; step(m,20); CHECK(Serial.out=="ERR busy\n");
    Serial.out.clear(); Serial.in="c opv\n"; step(m,20); CHECK(Serial.out=="ERR busy\n" && !calibrationOf(m).active());
    Serial.out.clear(); Serial.in="o 1\n"; step(m,20); CHECK(Serial.out=="VALVE refused (busy)\n" && !valveHeldByHand(m));
    Serial.out.clear(); Serial.in="s\n"; step(m,20); CHECK(Serial.out.find("SETTINGS")==0);   // the list can always be read
    Serial.out.clear(); Serial.in="h\n"; step(m,20); CHECK(Serial.out.find("HEAT ")==0);
  }
  { // steaming and standby refuse too
    CoffeeMachine m; t=1000; m.begin(); pressureWindows(m,0.0f,10);
    steamOn(m); for(int i=0;i<3;i++) step(m,20);
    Serial.out.clear(); Serial.in="s temp 90\n"; step(m,20); CHECK(Serial.out=="ERR busy\n");
    Serial.out.clear(); Serial.in="c opv\n"; step(m,20); CHECK(Serial.out=="ERR busy\n");
  }
  printf("console on the snapshot: ok\n");
}
// A pressure calibration (or the valve by hand) asked from the console in the very pass the start button is pushed, with a cup on the
// scale (a tare is asked, the pump starts at once): the snapshot the console judges on does not know the extraction yet, the control
// refuses on its real state. Checked on every pass: the extraction and the calibration never own the pump together.
static void calibrationAtStart(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,200);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1);
  int both=0;   // passes where the extraction and the calibration ran together (the invariant: never)
  {
    CoffeeMachine m; t=1000; m.begin();
    float weight=50.0f;
    auto feed=[&](int ms){ for(int i=0;i<ms/10;i++){ t+=10; if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",weight); Serial.in+=s; }
                                                     if(extractionOf(m).pumpLevel()>0) flowOf(m).in+=0.03f; m.update();
                                                     if(m.snapshot().active && calibrationOf(m).active()) both++; } };
    for(int i=0;i<5;i++) pressureWindows(m,0.0f,16);
    feed(1000); CHECK(cupOf(m).scaleReady(t) && pressureOf(m).valid());
    // the valve by hand, its line read in the pass of the push (the console is the first step of a pass, the gestures come after it:
    // here the push comes just before the pass, the snapshot is still the one of a machine at rest)
    Serial.out.clear(); pressStart(m); CHECK(extractionOf(m).isActive() && PUMPON && !m.snapshot().active);
    Serial.in+="o 1\n"; feed(10);
    CHECK(!valveHeldByHand(m) && Serial.out.find("VALVE refused (busy)")!=std::string::npos && extractionOf(m).isActive());
    // the control refuses on its real state, whoever asks
    CHECK(!controlOf(m).startCalibration(PRESSURE_CAL_OPV,t,0) && !controlOf(m).openValve(true) && !calibrationOf(m).active());
    Serial.out.clear(); Serial.in+="c opv\n"; feed(20);
    CHECK(!calibrationOf(m).active() && Serial.out.find("ERR busy")!=std::string::npos);
    weight=0.0f; feed(300);            // the tare comes: the extraction goes on, alone
    CHECK(extractionOf(m).isActive() && !calibrationOf(m).active() && scaleVolumeOf(m).tareGrams()==0.0f);
    // the user stops what runs with the start button: everything stops
    pressStart(m); feed(20);
    CHECK(!m.snapshot().active && !PUMPON);
    extractionOf(m).stop(EXTRACTION_FINISHED); Serial.in.clear(); Serial.out.clear();
    feed(SCALE_SETTLE_MS+EXTRACTION_RESULT_DISPLAY_MS+500);
  }
  // 2. the calibration asked in the very pass of the push (its line is read before the gestures: accepted by the console on its
  // snapshot, refused by the control), and the extraction runs to its target: it ends there, and nothing pumps after it
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st2; st2.load(); SAVE(st2,preinfusion,0); SAVE(st2,preinfusionWait,0); SAVE(st2,volume,20);
  {
    CoffeeMachine k; t+=1000; k.begin();
    float w=50.0f; float in0=1e9f;
    auto feed2=[&](int ms){ for(int i=0;i<ms/10;i++){ t+=10; if(t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",w); Serial.in+=s; }
                                                      if(extractionOf(k).pumpLevel()>0) flowOf(k).in+=0.03f; if(extractionOf(k).isActive() && in0<1e8f) w=(flowOf(k).in-in0)*0.8f; k.update();
                                                      if(k.snapshot().active && calibrationOf(k).active()) both++; } };
    for(int i=0;i<5;i++) pressureWindows(k,0.0f,16);
    feed2(1000); Serial.out.clear(); pressStart(k); Serial.in+="c opv\n"; feed2(20);
    CHECK(extractionOf(k).isActive() && !calibrationOf(k).active() && Serial.out.find("ERR busy")!=std::string::npos);
    feed2(100); w=0.0f; in0=flowOf(k).in; feed2(300);   // the tare comes
    CHECK(extractionOf(k).isActive() && !calibrationOf(k).active());   // the calibration was refused: the extraction runs alone
    for(int i=0;i<3000 && extractionOf(k).isActive();i++) feed2(10);
    CHECK(!k.snapshot().active && extractionOf(k).endReason()==END_TARGET && extractionOf(k).weighed());
    feed2(100);
    CHECK(!PUMPON && !calibrationOf(k).active());   // the extraction is over, nothing pumps
    controlOf(k).stopCalibration("test");
  }
  CHECK(both==0);
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0;
  printf("calibration at the start: ok\n");
}

// What the review of 2026-12-22 found without a test on the whole machine: the outputs after a stop by hand in the pre-infusion and in
// its wait, after a silent dimmer and after a probe fault; the target of an extraction started while the volume was being set; a
// start over the result of the extraction before.
#define VALVEOPEN (pins[PIN_VALVE_RELAY]==1)
static void outputsAndStarts(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,10); SAVE(st,preinfusionWait,3); SAVE(st,volume,20);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93.0); Serial.in.clear(); Serial.out.clear(); stubDimmer=StubDimmer();
  Journal j; JournalEntry e;

  // 1. a stop by hand in the pre-infusion, then in its wait: the pump off and the valve closed at once, and they stay so
  {
    CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
    pressStart(m); for(int i=0;i<10;i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
    CHECK(m.snapshot().state==EXTRACTION_PREINFUSION && PUMPON && VALVEOPEN);
    pressStart(m); CHECK(!PUMPON && !VALVEOPEN);
    bool quiet=true; for(int i=0;i<60;i++){ step(m,100); quiet=quiet && !PUMPON && !VALVEOPEN; }
    CHECK(quiet && !m.snapshot().active && extractionOf(m).pumpLevel()==0);

    pressStart(m);
    for(int i=0;i<100 && m.snapshot().state!=EXTRACTION_PREINFUSION_WAIT;i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
    step(m,500); CHECK(m.snapshot().state==EXTRACTION_PREINFUSION_WAIT && !PUMPON && VALVEOPEN);   // the wait: the puck soaks, valve open
    pressStart(m); CHECK(!PUMPON && !VALVEOPEN);
    quiet=true; for(int i=0;i<60;i++){ step(m,100); quiet=quiet && !PUMPON && !VALVEOPEN; }
    CHECK(quiet && !m.snapshot().active && extractionOf(m).pumpLevel()==0);
  }

  // 2. the dimmer stops answering while the pump runs: everything stops (END_DIMMER in the journal), and nothing starts again by itself
  {
    CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
    setDraft(m,&Settings::preinfusion,0); saveDraft(m);
    pressStart(m); for(int i=0;i<10;i++){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
    CHECK(m.snapshot().state==EXTRACTION_RUNNING && PUMPON && VALVEOPEN);
    stubDimmer.present=false; const unsigned long hungAt=t;
    while(PUMPON && t-hungAt<10000){ flowOf(m).in=flowOf(m).in+0.3f; step(m,100); }
    CHECK(!PUMPON && !VALVEOPEN && extractionOf(m).pumpLevel()==0 && m.snapshot().state==EXTRACTION_ERROR && t-hungAt<=DIMMER_SILENT_MS+1000);
    bool quiet=true; for(int i=0;i<80;i++){ step(m,100); quiet=quiet && !PUMPON && !VALVEOPEN; }
    CHECK(quiet && !m.snapshot().active);
    CHECK(j.read(0,e) && e.reason==END_DIMMER);
    stubDimmer=StubDimmer();
  }

  // 3. the probe fails while the heater is on: the relay goes off in the pass that reads the fault and stays off (latched until a restart)
  {
    probeAt(60.0); CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,100);
    CHECK(m.snapshot().temperatureValid && HEATERON && m.snapshot().heaterOn);   // cold: full power
    rtdRegister=0; for(int i=0;i<50 && probeOf(m).isValid();i++) step(m,100);
    CHECK(!probeOf(m).isValid() && !HEATERON);
    step(m,20); CHECK(!m.snapshot().temperatureValid && !m.snapshot().heaterOn);
    probeAt(60.0); bool heated=false; for(int i=0;i<100;i++){ step(m,100); heated=heated || HEATERON; }
    CHECK(!heated && !m.snapshot().temperatureValid);   // the probe reads well again: still off
    probeAt(93.0);
  }

  // 4. the volume changed in the settings mode, not validated, then the start button: THAT extraction stops on the new volume
  {
    memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
    CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
    toggleSettings(m); toggleEdit(m); turnActive(m,10);
    CHECK(inSettingsMode(m) && activeParameter(m)==PARAMETER_VOLUME && settings(m).volume==30 && inForce(m).volume==20);
    pressStart(m); CHECK(!inSettingsMode(m) && inForce(m).volume==30 && PUMPON);
    for(int i=0;i<600 && extractionOf(m).isActive();i++){ flowOf(m).in=flowOf(m).in+0.2f; step(m,100); }
    waitSettle(m); settle(m);
    CHECK(!m.snapshot().active && m.snapshot().volumeTenths>=280 && m.snapshot().volumeTenths<=330);
    CHECK(j.read(0,e) && e.reason==END_TARGET && e.target==30 && st.load().volume==30);

    // 5. a start over that result: the pump at once, the screen from 0, and the 30 s of the first result no longer end anything
    CHECK(resultShown(m));
    for(int i=0;i<100;i++) step(m,100);   // 10 s of the 30
    const unsigned long firstEnds=t+RESULT_MS-10000;
    pressStart(m); CHECK(PUMPON);
    step(m,100); CHECK(m.snapshot().active && m.snapshot().volumeTenths==0 && m.snapshot().durationSeconds==0);
    for(int i=0;i<30;i++){ flowOf(m).in=flowOf(m).in+0.2f; step(m,100); }
    pressStart(m); waitSettle(m); CHECK(!m.snapshot().active && resultShown(m));
    while(t<firstEnds+2000) step(m,100);
    CHECK(resultShown(m));                                  // the end of the first hold has passed: the second result is still there
    for(int i=0;i<(int)(RESULT_MS/100);i++) step(m,100);
    CHECK(!resultShown(m));
  }
  Serial.in.clear(); Serial.out.clear();
  printf("outputs after the stops and the faults, starts over a setting and a result: ok\n");
}

// A journal asked while the line of the extraction that has just ended is not written yet: the line is written while the journal is
// being sent. What is sent must hold each extraction once.
static void journalSentWhileWritten(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93.0); Serial.in.clear(); Serial.out.clear(); Serial.room=1<<20;
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<10;i++) step(m,20);
  auto extraction=[&](){ pressStart(m); for(int i=0;i<600 && extractionOf(m).isActive();i++){ flowOf(m).in=flowOf(m).in+0.2f; step(m,100); } };
  for(int n=0;n<2;n++){ extraction(); waitSettle(m); settle(m); for(int i=0;i<50;i++) step(m,100); }
  Journal j; JournalEntry e; CHECK(j.read(1,e) && !j.read(2,e));

  extraction(); CHECK(!extractionOf(m).isActive() && !j.read(2,e));   // the third one has ended, its line is not written yet
  Serial.out.clear(); Serial.in="j"; Serial.room=1; stubMillisStep=1;   // a byte at a time: the journal takes many passes
  bool written=false; for(int i=0;i<3000 && !written;i++){ step(m,10); written=j.read(2,e); }
  CHECK(written && consoleOf(m).sendingJournal());                      // written while the journal is being sent
  Serial.room=1<<20; for(int i=0;i<2000 && consoleOf(m).sendingJournal();i++) step(m,10);
  stubMillisStep=0; t=(t+9)/10*10;

  const size_t from=Serial.out.find("JOURNAL\n"), end=Serial.out.find("END\n");
  CHECK(from!=std::string::npos && end!=std::string::npos);
  std::vector<std::string> lines; int curves=0; std::vector<std::string> curveHeads;
  { size_t at=from+8; while(at<end){ const size_t nl=Serial.out.find('\n',at); const std::string line=Serial.out.substr(at,nl-at); at=nl+1;
      if(line.compare(0,7,"NEWSHOT")==0 || line.empty()) continue;
      if(line.compare(0,5,"CURVE")==0){ curves++; curveHeads.push_back(line.substr(0,line.find(' ',6))); } else lines.push_back(line); } }
  bool twice=false; for(size_t a=0;a<lines.size();a++) for(size_t b=a+1;b<lines.size();b++) twice=twice || lines[a]==lines[b];
  bool curveTwice=false; for(size_t a=0;a<curveHeads.size();a++) for(size_t b=a+1;b<curveHeads.size();b++) curveTwice=curveTwice || curveHeads[a]==curveHeads[b];
  printf("journal sent while written: %d lines, %d curves\n",(int)lines.size(),curves);
  CHECK(!twice && !curveTwice && lines.size()<=3);
  Serial.in.clear(); Serial.out.clear();
}

// A flush started while the water after the stop is still counted: the count is cut short, so the volume of that extraction is not
// final and teaches nothing (no CAL offered, the loss stays)
static void flushCutsSettle(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,flush,3);
  CoffeeMachine m; t=1000; m.begin();
  pressStart(m); unsigned long t0=t;
  for(int i=0;i<600 && extractionOf(m).isActive();i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; flowOf(m).out=0; m.update(); }
  for(int i=0;i<3;i++){ t+=100; m.update(); }
  CHECK(m.snapshot().state==EXTRACTION_FINISHED && m.snapshot().settlePending);
  pushSelect(m,PUSH_SHORT); CHECK(extractionOf(m).isFlush());                       // the flush is not refused
  for(int i=0;i<80;i++){ t+=100; m.update(); }                                      // the flush ends, and long after
  CHECK(!extractionOf(m).isActive() && !m.snapshot().settlePending);
  CHECK(!extractionOf(m).calibratable() && !editor(m).calibrationAvailable());
  CHECK(savedLoss()==DEFAULT_LOSS_ML);
  { Journal jj; JournalEntry je; CHECK(jj.read(0,je) && je.reason==END_TARGET); }   // its line is in the journal all the same
  // the next extraction is offered again
  runAuto(m); CHECK(extractionOf(m).calibratable() && editor(m).calibrationAvailable());
  printf("flush during the settle: ok\n");
}

// A block of the data flash that cannot be written is not lost: the line of the journal, the learned stop delay and the settings wait
// and are asked again FLASH_RETRY_MS later; the console does not answer OK for what was not saved
static void flashFailureRetried(){
  blankSettings(); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,5);
  CoffeeMachine m; t=1000; m.begin();
  Journal jj; JournalEntry before; const bool had=jj.read(0,before);
  pressStart(m); unsigned long t0=t; bool pumped=false; float tail=0;
  for(int i=0;i<1500 && !(pumped && !extractionOf(m).isActive());i++){   // 5 ml/s of In, as stopDelay()
    t+=10; if(extractionOf(m).isActive()){ flowOf(m).in=(t-t0)*0.005f; flowOf(m).rate=300; pumped=true; tail=3.0f; } m.update();
  }
  EEPROM.failOps=3;                                                       // the next three block operations fail
  const int ops=EEPROM.blockOps;
  for(int i=0;i<250;i++){ t+=10; flowOf(m).rate=0; { float d=tail<0.03f?tail:0.03f; flowOf(m).in+=d; tail-=d; } m.update(); }   // the settle, and the first try
  { JournalEntry e; const bool has=jj.read(0,e); CHECK(EEPROM.failOps<3 && EEPROM.blockOps==ops && has==had && (!had || e.sequence==before.sequence)); }   // not written yet
  for(int i=0;i<800;i++){ t+=10; m.update(); }                           // the tries, one a second, then everything that waited
  const float learned=cupOf(m).stopDelaySeconds();
  { JournalEntry e; CHECK(EEPROM.failOps==0 && jj.read(0,e) && e.reason==END_TARGET && (!had || e.sequence==(uint8_t)(before.sequence+1))); }
  { CoffeeMachine m2; t+=1000; m2.begin(); CHECK(learned!=STOP_DELAY_DEFAULT_S && cupOf(m2).stopDelaySeconds()==learned); }   // the delay too
  // the console: a setting that could not be saved is not answered OK; the settings themselves wait and are written a moment later
  EEPROM.failOps=1; Serial.out.clear(); Serial.in="s temp 95\n"; step(m,20);
  CHECK(Serial.out=="ERR not saved\n" && SettingsStore().load().temperature!=95);
  for(int i=0;i<300;i++){ t+=10; m.update(); }
  CHECK(SettingsStore().load().temperature==95);
  Serial.out.clear(); Serial.in="s temp 94\n"; step(m,20); CHECK(Serial.out=="OK temp 94\n" && SettingsStore().load().temperature==94);
  EEPROM.failOps=1; Serial.out.clear(); Serial.in="s scalestop 1.20\n"; step(m,20); CHECK(Serial.out=="ERR not saved\n");
  Serial.out.clear(); Serial.in="s scalestop 1.20\n"; step(m,20); CHECK(Serial.out=="OK scalestop 1.20\n");
  Serial.out.clear(); EEPROM.failOps=0;
  printf("flash failure retried: ok\n");
}

// The console says "saved" for ALL that its line wrote, what was waiting included: a line of the journal or a learned value of the last
// extraction that could not be written makes an ERR, even though the value asked is in the flash. And the tries are one a second.
static void flashFailureOfWhatWaited(){
  blankSettings(); CoffeeMachine m; t=1000; m.begin(); settle(m);
  Journal jj; JournalEntry e; SettingsStore st;
  const auto say=[&](const char*line){ Serial.out.clear(); Serial.in=line; step(m,20); return Serial.out; };
  // one block refused, the first the line writes: the entry that waits; the value asked is written all the same
  const auto entryWaits=[&](uint8_t cup){ EEPROM.refuses=true; JournalEntry line={}; line.reason=END_TARGET; line.cupTenths=cup; journalOf(m).start(t,90); journalOf(m).capture(line);
    step(m,20); EEPROM.refuses=false; EEPROM.failOps=1; CHECK(journalOf(m).writePending()); };
  entryWaits(11); CHECK(say("s scalestop 1.10\n")=="ERR not saved\n" && EEPROM.failOps==0 && st.loadScaleStopDelay()==1.10f && journalOf(m).writePending());
  CHECK(say("s scalestop 1.10\n")=="OK scalestop 1.10\n" && !journalOf(m).writePending() && jj.read(0,e) && e.cupTenths==11);
  entryWaits(12); CHECK(say("s opv 9.00\n")=="ERR not saved\n" && EEPROM.failOps==0 && st.loadOpvPressure()==9.0f && journalOf(m).writePending());
  CHECK(say("s opv 9.00\n")=="OK opv 9.00\n" && jj.read(0,e) && e.cupTenths==12);
  entryWaits(13); CHECK(say("s temp 95\n")=="ERR not saved\n" && EEPROM.failOps==0 && st.load().temperature==95 && journalOf(m).writePending());
  CHECK(say("s temp 95\n")=="OK temp 95\n" && jj.read(0,e) && e.cupTenths==13);
  // the stop delay learned that waits, written before the value asked
  setStopDelayPending(m);
  EEPROM.failOps=1; CHECK(say("s barloss 7.0\n")=="ERR not saved\n" && EEPROM.failOps==0 && st.loadBarLoss(profileIndexOfSlot(0))==7.0f);
  CHECK(say("s barloss 7.0\n").find("OK barloss 7")==0);
  // the settings that wait: a try, then none for FLASH_RETRY_MS
  settle(m); step(m,2*FLASH_RETRY_MS);
  mutableInForce(m).temperature=91; EEPROM.failOps=100; storageOf(m).saveSettings(); settingsChangedAt(m)=t-SETTINGS_SAVE_DELAY_MS;
  for(int i=0;i<300;i++) step(m,10);                                      // 3 s: the first try, and those of 1 and 2 s later
  CHECK(EEPROM.failOps==97); EEPROM.failOps=0;
  for(int i=0;i<110;i++) step(m,10); CHECK(st.load().temperature==91);
  Serial.out.clear();
  printf("flash failure of what waited: ok\n");
}

// The settings that could not be written at once, long after the last change, are still written: the stamp of that change, too old for the
// signed comparison of the clock, would read as ahead
static void flashFailureLongAfterChange(){
  blankSettings(); CoffeeMachine m; t=1000; m.begin(); saveDraft(m); settle(m);
  step(m,30UL*24*3600*1000); settle(m);                                   // 30 days without a change
  mutableInForce(m).temperature=95; EEPROM.failOps=1; storageOf(m).saveSettingsNow();
  CHECK(EEPROM.failOps==0 && SettingsStore().load().temperature!=95);
  settle(m); CHECK(SettingsStore().load().temperature==95);
  printf("flash failure long after a change: ok\n");
}

// The stop delay of the line is one byte of hundredths: a delay of the scale above 2.55 s is bounded, not wrapped
static void journalDelayBounded(){
  ExtractionLineValues v={}; v.reason=END_TARGET;
  v.stopDelaySeconds=0.37f; CHECK(extractionLine(StartSettings(),v).delay100==37);
  v.stopDelaySeconds=2.55f; CHECK(extractionLine(StartSettings(),v).delay100==255);
  v.stopDelaySeconds=3.0f;  CHECK(extractionLine(StartSettings(),v).delay100==255);
  v.stopDelaySeconds=SCALE_STOP_DELAY_MAX_S; CHECK(extractionLine(StartSettings(),v).delay100==255);
  printf("journal delay bounded: ok\n");
}

// The arc never goes back within an extraction (seen by the user on #245, 2026-12-23): without the scale, a puck that lets the water
// through reaches 1 bar late, and the loss found then is far over the setting. The arc went from 78 to 57 %, erased and drawn again in a
// pass of 60 ms with the pump on. dropTypicalMl: the first drop of the profile learned (it moves the loss too), -1 = not learned.
// scaleLostAtG: weighed until then, the arc follows the weight, then the water.
static void arcNeverGoesBack(float barAt,float dropTypicalMl,float scaleLostAtG){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,volume,50); SAVE(st,loss,42); SAVE(st,profile,profileIndexOfSlot(1));   // "Adaptive"
  if(dropTypicalMl>=0) st.saveFirstDrop(profileIndexOfSlot(1),6.0f,dropTypicalMl);
  probeAt(93); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t+=1000; t-=t%100; m.begin();
  float net=0, cup=0, lossMost=0;
  auto pass=[&](float bar){ if(scaleLostAtG>0 && cup<scaleLostAtG && t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; } pressureWindows(m,bar,1); };
  for(int i=0;i<100;i++) pass(0);
  pressStart(m); const unsigned long t0=t; int last=0, back=0, erased=0; bool flowsAgain=false;
  for(int i=0;i<4000 && (i<5 || m.snapshot().active);i++){
    const float s=(t-t0)/1000.0f, rate=s<8 ? 5.0f : s<23 ? 2.0f : 3.2f;   // Fill, Soak, then the pump against a poor puck
    net+=rate*0.02f; flowOf(m).in=net; flowOf(m).rate=rate*60;
    if(scaleLostAtG>0 && s>5) cup+=0.15f;
    const int before=arcsErased; const bool weighed=m.snapshot().weighed;
    pass(s<barAt ? 0.3f : min(0.3f+(s-barAt)*3,8.0f));
    if(!m.snapshot().active) break;
    lossMost=max(lossMost,m.snapshot().lossMl);
    if(m.snapshot().weighed){ last=arcWanted(screenOf(m)); continue; }   // (each phase of a weighed extraction has its own circle)
    flowsAgain=flowsAgain||weighed;
    if((int)arcWanted(screenOf(m))<last) back++;
    erased+=arcsErased-before; last=arcWanted(screenOf(m));
  }
  CHECK(!m.snapshot().active && back==0 && erased==0);
  if(scaleLostAtG>0) CHECK(flowsAgain && last>ARC_SEGMENTS*8/10);
  else               CHECK(lossMost>50 && last>ARC_SEGMENTS*95/100);   // the loss did grow, and the arc is full at the target
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0; flowOf(m).in=0; flowOf(m).rate=0;
  printf("the arc never goes back: 1 bar at %.0f s, loss %.0f ml, arc %d of %d at the stop: ok\n",barAt,lossMost,last,ARC_SEGMENTS);
}

// The flow held by the last phase of "Adaptive" is told once on the console, with what it was taken from. No other line: whoever reads the
// console (the bridge, the page, the app) looks for its own lines only.
static void heldFlowTold(float mostBar,float net,const char*line){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,volume,99); SAVE(st,profile,profileIndexOfSlot(1));
  probeAt(93); Serial.in.clear(); Serial.out.clear();
  CoffeeMachine m; t+=1000; t-=t%100; m.begin();
  for(int i=0;i<100;i++) pressureWindows(m,0,1);
  Serial.out.clear(); pressStart(m); const unsigned long t0=t;
  for(int i=0;i<2000;i++){
    flowOf(m).in+=(net+1.8f)*0.02f; flowOf(m).out+=1.8f*0.02f; flowOf(m).rate=(net+1.8f)*60; flowOf(m).outRate=1.8f*60;   // 1.8 ml/s back through the OPV
    pressureWindows(m,min((t-t0)/1000.0f,mostBar),1);
  }
  CHECK(m.snapshot().active && said()==line);
  if(said()!=line) printf("said: %s",said().c_str());
  Serial.out.clear(); stubPressureCount=0;
  printf("the flow held is told once: ok\n");
}

// The water level sensor of the tank shares the bus of the dimmer: one transaction per pass in all, and it is asked at rest only
static void waterLevel(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  probeAt(93); Serial.in.clear(); Serial.out.clear(); stubDimmer=StubDimmer(); stubWaterSensor=StubWaterSensor(); stubWaterSensor.present=true;
  CoffeeMachine m; t+=1000; m.begin();
  unsigned most=0;
  auto pass=[&]{ const unsigned before=stubDimmer.transactions+stubWaterSensor.transactions; t+=5; m.update(); most=max(most,stubDimmer.transactions+stubWaterSensor.transactions-before); };
  CHECK(!m.snapshot().waterSensor && m.snapshot().waterPercent==-1);
  for(int i=0;i<4000;i++) pass();
  CHECK(m.snapshot().waterSensor && m.snapshot().waterPercent==50 && stubDimmer.transactions>50 && stubWaterSensor.measurements>=9);

  // water runs: the sensor is left alone, its level stays; then it is asked again
  startFlush(m); pass(); const unsigned asked=stubWaterSensor.transactions; stubWaterSensor.micrometres=250000;
  for(int i=0;i<2000 && m.snapshot().active;i++){ pass(); if(m.snapshot().active) CHECK(stubWaterSensor.transactions==asked && m.snapshot().waterPercent==50); }
  CHECK(!m.snapshot().active);
  for(int i=0;i<4000;i++) pass();
  CHECK(m.snapshot().waterPercent==0 && m.snapshot().tankEmpty && most==1);

  // 0 %: the drop blinks as for the no-water error, without that error
  CHECK(dropBlinking(screenOf(m)) && !m.snapshot().noWaterError);
  unsigned long hidden=0, shown=0;
  for(int i=0;i<400 && !shown;i++){ calls.clear(); pass(); if(has("drop(0,0,2,0)")) hidden=t; else if(hidden && has("drop(0,1,2,0)")) shown=t; }   // (2: the drop that fills, by default)
  CHECK(hidden && shown-hidden==DROP_BLINK_MS);
  // and the pump is refused, whatever the user asks: an extraction of any profile, a flush, a warm up. The drop goes on blinking.
  auto level=[&](long um){ stubWaterSensor.micrometres=um; for(int i=0;i<4000;i++) pass(); };
  auto refused=[&](const char*what){ bool ran=false; for(int i=0;i<100;i++){ pass(); ran=ran || m.snapshot().active || PUMPON; }
    if(ran) printf("started on an empty tank: %s\n",what); CHECK(!ran && !m.snapshot().noWaterError && dropBlinking(screenOf(m))); };
  // accepted: the pump runs in the very pass of the push. Then it is stopped, and the water of the stop is counted.
  auto accepted=[&](const char*what){ if(!(extractionOf(m).isActive() && PUMPON)) printf("refused: %s\n",what); CHECK(extractionOf(m).isActive() && PUMPON);
    pass(); pressStart(m); for(int i=0;i<4000;i++) pass(); CHECK(!m.snapshot().active && !PUMPON); };
  const Settings before=controlOf(m).settings();
  for(int p=0;p<profileCount();p++){
    Settings s=before; s.switchProfile(p); controlOf(m).settingsValidated(s);
    pressStart(m); refused("extraction");
  }
  controlOf(m).settingsValidated(before);
  pushSelect(m,PUSH_SHORT); refused("flush"); pushSelect(m,PUSH_LONG); refused("warm up");
  // 1 %: all of them start again (one point more than what is shown is ignored: the level comes from above)
  level(240000); level(248000); CHECK(m.snapshot().waterPercent==1 && !m.snapshot().tankEmpty);
  pressStart(m); accepted("extraction, 1 %"); pushSelect(m,PUSH_SHORT); accepted("flush, 1 %"); pushSelect(m,PUSH_LONG); accepted("warm up, 1 %");
  // a sensor that read 0 % and is lost, or no sensor at all: nothing is refused
  level(250000); CHECK(m.snapshot().waterPercent==0);
  stubWaterSensor.present=false; for(int i=0;i<20000;i++) pass();
  CHECK(m.snapshot().waterPercent==-1 && !m.snapshot().tankEmpty);
  pressStart(m); accepted("extraction, sensor lost"); pushSelect(m,PUSH_SHORT); accepted("flush, sensor lost"); pushSelect(m,PUSH_LONG); accepted("warm up, sensor lost");
  stubWaterSensor.present=true; for(int i=0;i<20000;i++) pass(); CHECK(m.snapshot().waterPercent==0);

  // the steaming mode is refused at 0 %; the switch left closed starts nothing when water is added, it has to be moved again
  auto turnSwitch=[&](bool closed){ pins[PIN_STEAM_SWITCH]=closed?0:1; for(int i=0;i<40;i++) pass(); };
  const float brewing=heaterSetpoint(m);
  turnSwitch(true); refused("steaming"); CHECK(!m.snapshot().steaming && heaterSetpoint(m)==brewing);
  level(150000); CHECK(m.snapshot().waterPercent==50 && !m.snapshot().steaming && heaterSetpoint(m)==brewing);
  turnSwitch(false); CHECK(!m.snapshot().cooldown && !PUMPON);
  turnSwitch(true); CHECK(m.snapshot().steaming && heaterSetpoint(m)>brewing);
  // the level is read in the steaming mode: the tank gets empty meanwhile, the mode goes on, and it is left without a cooldown. The boiler
  // cools by itself: no pump, no valve, no heat, the model goes on; the brewing screen shows the drop
  probeAt(140); level(250000); CHECK(m.snapshot().waterPercent==0 && m.snapshot().steaming);
  turnSwitch(false); refused("cooldown");
  CHECK(!m.snapshot().steaming && !m.snapshot().cooldown && !screenOf(m).coolingDown() && heaterSetpoint(m)==brewing);
  bool heat=false, water=false; for(int i=0;i<20000;i++){ pass(); heat=heat||HEATERON; water=water||PUMPON||pins[PIN_VALVE_RELAY]; }
  CHECK(!heat && !water);
  probeAt(brewing-20); for(int i=0;i<4000 && !HEATERON;i++) pass(); CHECK(HEATERON);   // cool again: it heats as usual
  // the timeout of the mode: the same, and the machine does not fall asleep right behind it
  level(150000); turnSwitch(true); CHECK(m.snapshot().steaming); probeAt(140); level(250000);
  mutableInForce(m).standbyMinutes=3; water=false;
  for(unsigned long i=0;i<STEAM_TIMEOUT_MINUTES*60000UL/5 && m.snapshot().steaming;i++){ pass(); water=water||PUMPON; }
  for(int i=0;i<400;i++){ pass(); water=water||PUMPON; }
  CHECK(!m.snapshot().steaming && !m.snapshot().cooldown && !m.snapshot().standby && !water && dropBlinking(screenOf(m)));
  mutableInForce(m).standbyMinutes=before.standbyMinutes; probeAt(93);
  // with water, or without the sensor, the cooldown comes as before
  turnSwitch(false); level(150000); turnSwitch(true); probeAt(140); for(int i=0;i<1000;i++) pass(); turnSwitch(false); CHECK(m.snapshot().cooldown && PUMPON);
  pressStart(m); for(int i=0;i<10;i++) pass(); CHECK(!m.snapshot().cooldown);
  stubWaterSensor.present=false; for(int i=0;i<20000;i++) pass(); CHECK(m.snapshot().waterPercent==-1);
  turnSwitch(true); CHECK(m.snapshot().steaming); turnSwitch(false); CHECK(m.snapshot().cooldown && PUMPON);
  pressStart(m); probeAt(93); stubWaterSensor.present=true; stubWaterSensor.micrometres=250000; for(int i=0;i<20000;i++) pass();
  CHECK(m.snapshot().waterPercent==0);
  // the tank is filled: the drop stays on, with its level
  stubWaterSensor.micrometres=90000; calls.clear(); for(int i=0;i<4000;i++) pass();
  CHECK(!dropBlinking(screenOf(m)) && has(("drop(0,1,2,"+std::to_string(dropWaterRows(80))+")").c_str()));
  calls.clear(); Serial.in="s waterlook 1\n"; for(int i=0;i<40;i++) pass(); CHECK(has("drop(0,1,1,80)"));   // the number is the option
  stubWaterSensor.micrometres=250000; for(int i=0;i<4000;i++) pass();

  // the command l
  Serial.out.clear(); Serial.in="l"; pass(); CHECK(Serial.out.find("WATER sensor 1 | level 0 % | distance 250 mm, last 250 mm | readings ")!=std::string::npos);
  // its settings: listed now that it is there, and the level follows a change of the distances at once
  Serial.out.clear(); Serial.in="s\n"; for(int i=0;i<40;i++) pass(); CHECK(Serial.out.find("SET tankempty 250 ")!=std::string::npos);
  Serial.in="s tankempty 450\n"; for(int i=0;i<40;i++) pass(); CHECK(Serial.out.find("OK tankempty 450\n")!=std::string::npos && m.snapshot().waterPercent==50);
  stubWaterSensor=StubWaterSensor(); Serial.out.clear();
  printf("water level: ok\n");
}

int main(){ selectButton(); SPI.hook=answer; probeAt(93.0); waterLevel(); scenario(); water(); selectRefused(); autoSave(); noWater(); temperatureError(); startup(); manualMode(); calibration(); flushCutsSettle(); journalDelayBounded(); flashFailureRetried(); flashFailureOfWhatWaited(); flashFailureLongAfterChange(); turnOverResult(); startButton(); journal(); coldBoiler(); remoteSettings(); steaming(); steamTimeout(); steamTimeoutMovingClock(); steamSwitch(); dimmerFaultThenSteam(); flashOutsideExtraction(); flowSensorEveryPass(); stopDelay(); weighed(); handStopBeforeMainPhase(); targetInPreinfusion(); puckNeverFull(); unitAfterResult(true); unitAfterResult(false); weighedArc(); standby(); standbyActivityAhead(); boilerOff(); overpressure(); pauseEndsCurve(false); pauseEndsCurve(true); profiles(); ownValuesAndCycle(); manualAndTime(); pressureCalibration(); calibrationWaterInBoiler(); opvSeries(); valveByHand(); settingsNavigation(); settingsTimeoutMovingClock(); holdArc(); settingsRing(); tare(); startOnTare(); writesBeforeThePump(); calWithdrawnThenValidated(); calWithdrawnValidatedAtNextStart(); weightWithoutOffer(); weightDuringPressureCalibration(); scaleBattery(); regulationGrid(); screenOffNever(); journalNotified(); settledShownThenWritten(); journalKeepsItsSettings(); modesFollowed(); draftAndInForce(); startsSeen(); requestOrder(); gesturesOnSnapshot(); snapshot(); consoleOnSnapshot(); calibrationAtStart(); outputsAndStarts(); journalSentWhileWritten(); resultGraph(); liveGraph(); temperatureOnly(); graphOfManual(); pressureTurnedInExtraction(); settingsDuringTheDrops(); setpointUnderGraph(); tailGrowsWithItsSamples(); pastCoffees(); onlyCompleteRecalled(); graphWithoutArc(false); graphWithoutArc(true); arcNeverGoesBack(23,-1,0); arcNeverGoesBack(23,12,0); arcNeverGoesBack(12,12,0); arcNeverGoesBack(8,-1,32);
  heldFlowTold(9.0f,0.8f,"HELD FLOW 0.80 ml/s In - Out | measured 0.80 ml/s at 9.0 bar, 8.5 needed\n");
  heldFlowTold(9.0f,0.2f,"HELD FLOW 0.50 ml/s In - Out | measured 0.20 ml/s at 9.0 bar, 8.5 needed\n");
  heldFlowTold(7.0f,2.4f,"HELD FLOW 2.20 ml/s In (default) | measured 2.40 ml/s at 7.0 bar, 8.5 needed\n");
  zeroNotStored(); dimmerFaultThenWater(PUSH_SHORT); dimmerFaultThenWater(PUSH_DOUBLE); curveEndsWithItsLine(); printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0; }
