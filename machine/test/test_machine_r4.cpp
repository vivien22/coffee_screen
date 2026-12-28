// The mechanisms of the Nano R4 in the whole machine: one loop for everything (its passes, its times, a console that waits for its reader)
// and a data flash written by blocks. They go with the R4: at the ESP32 port these scenarios are rewritten or dropped with what they
// check. What the machine must do on any board is in test_machine.cpp.
#include "MachineRig.h"

// The causes of the starts are kept, the last first, and printed after the line of p
extern unsigned char resetCause, traceRegister;
static void bootLog(){
  bootLogWrite();   // the start of the machine of an earlier test, still waiting (on the board a start empties the RAM)
  memset(EEPROM.mem,0,sizeof(EEPROM.mem)); probeAt(90);   // an area never written
  resetCause=1; { CoffeeMachine m; t=1000; m.begin(); }
  resetCause=3; traceRegister=(1<<4)|8;                // the watchdog, in the screen, after a j
  CoffeeMachine m; t=1000; m.begin();
  Serial.out.clear(); Serial.in="p"; step(m,20);
  CHECK(Serial.out.find("PERF ")==0 && Serial.out.find("\nPROBE ")!=std::string::npos && Serial.out.find("\nBOOT watchdog (in screen, last command j), power-on\n")!=std::string::npos);
  for(int i=0;i<10;i++){ resetCause=2; CoffeeMachine m2; m2.begin(); }   // only the last 8 are kept
  Serial.out.clear(); Serial.in="p"; step(m,20);
  CHECK(Serial.out.find("watchdog")==std::string::npos && Serial.out.find("low voltage")!=std::string::npos);
  // the start is not written at once (the block holds the values of the profiles: a supply that fails again and again would erase it
  // at every start), but BOOT_LOG_WRITE_DELAY_MS later, by the StorageScheduler, one block operation; p shows it meanwhile
  { bootLogWrite(); const int ops=EEPROM.blockOps;
    resetCause=3; CoffeeMachine b; t=0; b.begin(); CHECK(EEPROM.blockOps==ops && bootLogPending());
    Serial.out.clear(); Serial.in="p"; step(b,20);
    CHECK(Serial.out.find("\nBOOT watchdog")!=std::string::npos && Serial.out.find("), low voltage")!=std::string::npos);
    for(int i=0;i<(int)(BOOT_LOG_WRITE_DELAY_MS/100)-10;i++) step(b,100);
    CHECK(EEPROM.blockOps==ops && bootLogPending());
    for(int i=0;i<20;i++) step(b,100);
    CHECK(EEPROM.blockOps==ops+1 && !bootLogPending()); }
  resetCause=1; memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
}

// The machine is a global object: its constructor runs before setup(), and reads nothing in the data flash (on the ESP32 NVS and LittleFS are made ready
// at the first reading, which must find the system started and the console open)
static void constructorsReadNoFlash(){
  const long reads=EEPROM.reads; const int ops=EEPROM.blockOps;
  CoffeeMachine m; CHECK(EEPROM.reads==reads && EEPROM.blockOps==ops);
  t=1000; m.begin(); CHECK(EEPROM.reads>reads);
}

// Every write of whole extractions, whoever makes it (the line of the journal, the curve, what was learned, the settings of a start):
// each pass is compared with the flash before it, until the ring of the curves has turned once. What an extraction writes never
// CHANGES a byte of the settings, and lands only in the zones of the map (storage/FlashMap.h). The block of the settings is erased
// and programmed by one writer only, the curve that falls in it: CURVES_IN_SETTINGS_BLOCK, accepted on the R4 (a power cut at that
// moment loses the settings), not on the ESP32. A new writer in that block fails here.
static void flashOfManyExtractions(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
  CoffeeMachine m; t=1000; m.begin(); settle(m);
  while(t<BOOT_LOG_WRITE_DELAY_MS+2000) step(m,100);   // the log of this restart is written (once per start: not a write of an extraction)
  const int BLOCK=EEPROMClass::BLOCK, settingsBlock=SETTINGS_ADDRESS/BLOCK;
  static uint8_t settingsBefore[SETTINGS_ZONE_SIZE]; memcpy(settingsBefore,EEPROM.mem+SETTINGS_ADDRESS,sizeof(settingsBefore));
  static uint8_t before[sizeof(EEPROM.mem)];
  bool blockWritten[8]={}; bool curveInBlock[8]={}; bool learnedWritten=false, lineWritten=false;
  int outsideZones=0, settingsBlockOps=0, settingsBlockByOthers=0, shots=0, shotsInSettingsBlock=0, lowestCurve=0, wraps=0;
  bool shotHitSettingsBlock=false; int shotLowestCurve=0;
  auto watched=[&](const std::function<void()> &action){
    memcpy(before,EEPROM.mem,sizeof(before)); action();
    bool inBlock[8]={}, curveBytes[8]={}, otherBytes[8]={};
    for(int a=0;a<(int)sizeof(before);a++){
      if(EEPROM.mem[a]==before[a]) continue;
      const int b=a/BLOCK; inBlock[b]=true;
      const bool journalZone = a>=CURVE_HEAD_ADDRESS && a<JOURNAL_AREA_END;
      const bool learnedZone = a>=LEARNED_ADDRESS && a<LEARNED_ADDRESS+LEARNED_ZONE_SIZE;
      const bool curveZone = a>=CURVE_ADDRESS && a<CURVE_AREA_END;
      if(journalZone) lineWritten=true;
      if(learnedZone) learnedWritten=true;
      if(curveZone){ curveBytes[b]=true; if(shotLowestCurve==0 || a<shotLowestCurve) shotLowestCurve=a; } else otherBytes[b]=true;
      if(!journalZone && !learnedZone && !curveZone) outsideZones++;   // the settings, the log of the restarts, a free byte
    }
    for(int b=0;b<8;b++){ blockWritten[b]|=inBlock[b]; curveInBlock[b]|=curveBytes[b]; }
    if(inBlock[settingsBlock]){ settingsBlockOps++; shotHitSettingsBlock=true; if(otherBytes[settingsBlock]) settingsBlockByOthers++; }
  };
  const int ringFirst=CURVE_ADDRESS/BLOCK, ringLast=(CURVE_AREA_END-1)/BLOCK;
  auto ringCovered=[&]{ for(int b=ringFirst;b<=ringLast;b++) if(!curveInBlock[b]) return false; return true; };
  while(shots<200 && !(wraps>=1 && ringCovered())){
    shotHitSettingsBlock=false; shotLowestCurve=0;
    watched([&]{ pressStart(m); });
    const unsigned long t0=t; float tail=2.0f;   // 3 ml/s of In; 2 ml still come after the pump stops: the stop delay is learned
    for(int i=0;i<600 && extractionOf(m).isActive();i++) watched([&]{ flowOf(m).in=(t+100-t0)*0.003f; flowOf(m).rate=180; t+=100; m.update(); });
    CHECK(m.snapshot().state==EXTRACTION_FINISHED);
    for(int i=0;i<80;i++) watched([&]{ const float d=tail<0.3f?tail:0.3f; flowOf(m).rate=0; flowOf(m).in+=d; tail-=d; t+=100; m.update(); });   // its line, what it taught, its curve: one block operation per pass
    shots++; if(shotHitSettingsBlock) shotsInSettingsBlock++;
    if(shotLowestCurve!=0 && lowestCurve!=0 && shotLowestCurve<lowestCurve) wraps++;   // the ring is back at its start
    if(shotLowestCurve!=0) lowestCurve=shotLowestCurve;
  }
  CHECK(wraps>=1 && ringCovered() && lineWritten && learnedWritten);        // everything an extraction writes was seen, the whole ring too
  CHECK(outsideZones==0);                                                   // nothing outside the journal, the learned values and the curves
  CHECK(memcmp(settingsBefore,EEPROM.mem+SETTINGS_ADDRESS,sizeof(settingsBefore))==0);   // no extraction changes a byte of the settings
  CHECK(settingsBlockByOthers==0);                                          // in the block of the settings: nobody but the curve
  if(CURVES_IN_SETTINGS_BLOCK) CHECK(settingsBlockOps>0); else CHECK(settingsBlockOps==0);   // and the curve only as long as the map says so
  for(int b=0;b<8;b++) CHECK(blockWritten[b]==(b==0 || (b>=ringFirst && b<=ringLast)));   // the blocks an extraction may erase: 0 and the ring
  printf("flash of %d extractions: the block of the settings erased by %d of them (%d block operations, the curve only: accepted on the R4)\n",shots,shotsInSettingsBlock,settingsBlockOps);
}

// The trace of the passes with the pump on (command p) counts only the passes that ran with the pump from their start: not the one that
// starts it (it may have written the settings first, before the pump: asked by the user 2026-12-09)
static void pumpPassesCounted(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<20;i++){ t+=10; m.update(); }
  char line[260];
  perfTakeLine(line,sizeof(line));
  pressStart(m); t+=10; m.update();   // the pass in which the pump runs for the first time
  CHECK(PUMPON);
  perfTakeLine(line,sizeof(line)); CHECK(strstr(line,"| pump 0 passes")!=nullptr);
  for(int i=0;i<3;i++){ t+=10; flowOf(m).in+=0.03f; m.update(); }
  perfTakeLine(line,sizeof(line)); CHECK(strstr(line,"| pump 3 passes")!=nullptr);
  extractionOf(m).stop(EXTRACTION_FINISHED); for(int i=0;i<700;i++){ t+=10; m.update(); }
  printf("pump passes counted: ok\n");
}

// While a journal is sent, the journal and the drawing of the screen never share a pass (each takes up to ~30 ms on the board:
// together they could pass the 50 ms period of the pump regulation)
static void journalAndScreenApart(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); probeAt(93);
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<300;i++){ t+=10; m.update(); }
  Serial.room=1; Serial.out.clear(); Serial.in="j"; stubMillisStep=1;   // a byte at a time: the journal takes many passes
  int both=0, journalPasses=0, drawPasses=0, passes=0;
  do {
    probeAt(passes%2 ? 90 : 96);   // a temperature that moves: the screen has something to draw
    const size_t before=Serial.out.size(); calls.clear();
    t+=50; m.update(); passes++;
    const bool sent=Serial.out.size()!=before, drew=!calls.empty();
    if(sent) journalPasses++;
    if(drew) drawPasses++;
    if(sent && drew) both++;
  } while(consoleOf(m).sendingJournal() && passes<100000);
  stubMillisStep=0; t=(t+9)/10*10; Serial.room=1<<20; probeAt(93);
  CHECK(both==0 && journalPasses>10 && drawPasses>0 && Serial.out.find("END")!=std::string::npos);
  Serial.out.clear();
  printf("journal and screen apart: ok (%d passes, %d journal, %d drawing)\n",passes,journalPasses,drawPasses);
}

// The longest pass with the pump running goes into the journal entry (steps of 2 ms; the clock of the test moves 4 ms at each millis())
static void slowPassJournaled(){
  for(int run=0; run<2; run++){
    memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0);
    pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; encSet(1,1);
    Journal j; JournalEntry e;
    CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<20;i++){ t+=10; m.update(); }
    pressStart(m); unsigned long t0=t;
    stubMillisStep = run ? 4 : 0;
    for(int i=0;i<600 && extractionOf(m).isActive();i++){ t+=100; flowOf(m).in=(t-t0)*0.003f; flowOf(m).out=0; m.update(); }
    stubMillisStep = 0; t=(t+9)/10*10;
    for(int i=0;i<60;i++){ t+=100; m.update(); }
    CHECK(j.read(0,e) && e.reason==END_TARGET);
    if(run==0) CHECK(e.slowPass==0);                       // passes of no time: nothing to say
    else       CHECK(e.slowPass>0 && e.slowPass<=63);      // the passes took several ms
    printf("slow pass journaled: run %d slowPass %d\n", run, e.slowPass);
  }
}

// The lines of the pressure calibration are answers like the others: the console waits for a stalled reader by the state of the machine
// WHEN the line is printed, not by the state when the command was read. The start line is printed in the very pass that
// switched the pump on: it must not keep the loop for the long wait of an idle answer (CONSOLE_PASS_IDLE_MS) with the SSR on, the valve closed
// and no overpressure check in that time.
extern unsigned long watchdogKicks;   // ArduinoStubs.cpp
static void calibrationLinesWait(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1;
  CoffeeMachine m; t+=1000; m.begin();
  for(int i=0;i<5;i++) pressureWindows(m,0.0f,16);
  for(int i=0;i<10;i++) step(m,20);
  CHECK(pressureOf(m).valid() && !PUMPON && stubDimmer.regs[0x10]==0);
  // 1. a step from rest, the reader stalled: the pass that starts the pump waits only as long as any pass with the pump on may
  Serial.out.clear(); Serial.in="c opv\n"; Serial.room=0;
  const unsigned moduleAtRest=stubDimmer.regs[0x10];   // (the pass gives the dimmer its level after the control: the module has this one meanwhile)
  unsigned long kicks=watchdogKicks; t+=20; unsigned long before=t; m.update(); const unsigned long waited=t-before;
  printf("c opv, reader stalled: pass %lu ms, SSR %d, valve %d, level %u, dimmer module before %u %%, watchdog kicks %lu\n",waited,(int)PUMPON,
         pins[PIN_VALVE_RELAY],(unsigned)extractionOf(m).pumpLevel(),moduleAtRest,watchdogKicks-kicks);
  CHECK(calibrationOf(m).active() && PUMPON && pins[PIN_VALVE_RELAY]==0);
  CHECK(waited<=110 && watchdogKicks==kicks);   // (busy limits: BUSY_STALL_MS 100, no kick of the watchdog)
  Serial.room=1<<20;
  // 2. a step running (the dimmer module at its level), then "c stop" and "c opv" sent together while the reader stalls: the module may
  // still hold the level of the step that stopped when the next one switches the SSR on
  controlOf(m).stopCalibration("test"); for(int i=0;i<20;i++) step(m,20);
  Serial.in="c filter\n"; for(int i=0;i<10;i++){ flowOf(m).in+=0.2f; pressureWindows(m,5.0f,1); }
  CHECK(calibrationOf(m).active() && stubDimmer.regs[0x10]==PRESSURE_CAL_FILTER_LEVEL);
  Serial.room=0; Serial.in="c stop\nc opv\n";
  t+=20; before=t; m.update(); const unsigned long stopPass=t-before;
  const unsigned moduleBefore=stubDimmer.regs[0x10];
  kicks=watchdogKicks; t+=20; before=t; m.update(); const unsigned long opvPass=t-before;
  printf("c stop + c opv, reader stalled: stop pass %lu ms, opv pass %lu ms, SSR %d, dimmer module before the opv pass %u %%, watchdog kicks %lu\n",
         stopPass,opvPass,(int)PUMPON,moduleBefore,watchdogKicks-kicks);
  CHECK(calibrationOf(m).active() && PUMPON && opvPass<=110 && watchdogKicks==kicks);
  Serial.room=1<<20; controlOf(m).stopCalibration("test"); for(int i=0;i<20;i++) step(m,20);
  CHECK(!PUMPON);
  Serial.in.clear(); Serial.out.clear(); stubPressureCount=0;
  printf("calibration lines wait: ok\n");
}

// The console waits for a reader that stalls or reads slowly (platform/ConsoleOut.h), and ONE pass answers every letter and line that
// came: the wait is a budget of the PASS, shared by all its answers. At rest a pass never waits more than 1 s in all (the heater relay
// keeps its state meanwhile, the probe is not read); with the pump on, 100 ms in all (the overpressure is not checked meanwhile).
// The watchdog is never fed by the console: no pass can come near WATCHDOG_MS, so a loop that hangs there is still reset.
static unsigned long consolePass(CoffeeMachine&m,const char*in,int room,const char*label){
  Serial.out.clear(); Serial.in=in; Serial.room=room; Serial.slowByteAt=0;
  const unsigned long kicks=watchdogKicks; t+=10; const unsigned long before=t;
  m.update();
  const unsigned long lasted=t-before;
  printf("  %-52s pass %5lu ms | watchdog kicks %lu | %3zu bytes out\n",label,lasted,watchdogKicks-kicks,Serial.out.size());
  CHECK(watchdogKicks==kicks);
  // the reader is back: the next pass answers whole again
  Serial.room=1<<20; Serial.in="v"; Serial.out.clear(); t+=10; m.update();
  CHECK(Serial.out.find("VERSION ")==0 && Serial.out.find("UPTIME ")!=std::string::npos && Serial.out.back()=='\n');
  Serial.in.clear(); Serial.out.clear();
  for(int i=0;i<5;i++) step(m,20);
  return lasted;
}
static void consolePassBudget(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,90);
  pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1;
  CoffeeMachine m; t+=1000; m.begin();
  for(int i=0;i<50;i++) step(m,20);
  printf("console, one wait budget per pass:\n");
  // a reader that keeps up loses nothing and waits for nothing: the longest answers (the list of the settings, the performance lines)
  Serial.out.clear(); Serial.in="s\n"; unsigned long before=t; m.update();
  CHECK(t==before && Serial.out.find("SETTINGS\n")==0 && Serial.out.rfind("END\n")==Serial.out.size()-4);
  printf("  the list s: %zu bytes\n",Serial.out.size());
  Serial.out.clear(); Serial.in="p"; before=t; m.update();
  CHECK(t==before && Serial.out.find("BOOT")!=std::string::npos && Serial.out.back()=='\n');
  printf("  the answer p: %zu bytes\n",Serial.out.size());
  // at rest: 1 s in all, however many answers the pass has and whatever the reader does
  CHECK(consolePass(m,"v",0,"rest, reader stalled, v")<=1000);
  CHECK(consolePass(m,"vvvvvvvvvv",0,"rest, reader stalled, 10 x v")<=1000);
  CHECK(consolePass(m,"pvpvpvpvpvpvpvpvpvpv",0,"rest, reader stalled, 10 x (p v)")<=1000);
  CHECK(consolePass(m,"s\n",0,"rest, reader stalled, s")<=1000);
  CHECK(consolePass(m,"s\n",-1,"rest, 1 byte / 900 ms, s")<=1000);
  CHECK(consolePass(m,"vvvv",-1,"rest, 1 byte / 900 ms, 4 x v")<=1000);
  CHECK(consolePass(m,"c zero\nvvvv",0,"rest, reader stalled, a line and 4 x v")<=1000);
  // the pump on: 100 ms in all (ten letters were 1 s without an overpressure check; sixty would have outlasted the watchdog)
  pressStart(m); for(int i=0;i<5;i++){ flowOf(m).in+=0.5f; step(m,100); }
  CHECK(m.snapshot().active && PUMPON);
  CHECK(consolePass(m,"v",0,"extraction, reader stalled, v")<=100);
  CHECK(consolePass(m,"vvvvvvvvvv",0,"extraction, reader stalled, 10 x v")<=100);
  { std::string sixty(60,'v'); CHECK(consolePass(m,sixty.c_str(),0,"extraction, reader stalled, 60 x v")<=100); }
  CHECK(consolePass(m,"vvvv",-1,"extraction, 1 byte / 900 ms, 4 x v")<=100);
  CHECK(consolePass(m,"pdbev",0,"extraction, reader stalled, p d b e v")<=100);
  CHECK(m.snapshot().active && PUMPON);
  extractionOf(m).stop(EXTRACTION_FINISHED); journalOf(m).forget();
  for(int i=0;i<300;i++) step(m,20);
  Serial.in.clear(); Serial.out.clear();
}

int main(){ SPI.hook=answer; probeAt(93.0); pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1);
  constructorsReadNoFlash(); bootLog(); flashOfManyExtractions(); pumpPassesCounted(); journalAndScreenApart(); slowPassJournaled(); calibrationLinesWait(); consolePassBudget();
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0; }
