// The progress arc of a whole coffee, through the machine (decided by the user 2026-12-27): one circle, with or without the scale, filled by the
// water, then by the weight from the first drops on; still during the wait; it never goes back nor jumps, and is not cleared between
// two phases. After a stop on the target it closes with the time of the last drops, stays full for ARC_CLOSED_MS and goes; after a stop by the
// button, or on the duration of its last phase, it stays where it is for that time. It goes at once when that time is cut short or when the result leaves the screen.
// (ProgressRing::fill() alone, to the pixel: test_arc_progress; in any order of gestures: test_screen_walk)
//
// test_machine_arc_bare.cpp is the same file built for a machine without the pressure transducer.
#include "MachineRig.h"

static const int PASS_MS=20;

// A coffee of 40 g / ml on a blank machine: 10 ml of pre-infusion, 4 s of wait, then the drops, a moment after the main phase started.
// Everything that must hold in every pass is checked here.
struct Coffee {
  CoffeeMachine m;
  bool scale;               // it sends weights
  float cup=0;              // on the scale
  float in=0, runWater=0;   // the water of the pump, all of it and since the main phase started
  float speed=1;            // of that water: 1 = 4 ml/s, 3 g/s in the cup
  bool hard=false;          // a puck that resists at once: the phases that wait for a pressure are short
  int mostStep=6;           // segments in a pass (the water is counted again every VOLUME_PERIOD_MS: 3 segments)
  int arc=0, back=0, jumps=0, waitMoves=0, erased=0;
  unsigned long waitSince=0;
  ExtractionState state=EXTRACTION_IDLE;

  explicit Coffee(bool withScale,uint8_t slot=0,int target=40) : scale(withScale) {
    memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem));
    SettingsStore st; st.load(); SAVE(st,volume,target); SAVE(st,preinfusion,10); SAVE(st,preinfusionWait,4); SAVE(st,profile,profileIndexOfSlot(slot));
    probeAt(93); Serial.in.clear(); Serial.out.clear(); calls.clear(); graphsOverArc=0;
    pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1);
    t+=10000; t-=t%100; m.begin();
    for(int i=0;i<100;i++) pass();
  }
  ~Coffee(){ Serial.in.clear(); Serial.out.clear(); stubPressureCount=0; probeAt(93); }

  bool running() const { return m.snapshot().active; }
  int wanted(){ return arcWanted(screenOf(m)); }

  void pass(){
    const ExtractionState now=extractionOf(m).state();
    if(PUMPON){
      in+=0.08f*speed; flowOf(m).in=in; flowOf(m).rate=240*speed;
      if(now==EXTRACTION_RUNNING){ runWater+=0.08f*speed; if(runWater>8) cup+=0.06f*speed; }
    } else flowOf(m).rate=0;
    if(scale && t%100==0){ char s[24]; snprintf(s,24,"w %.1f\n",cup); Serial.in+=s; }
    const float bar=!PUMPON ? 1.0f : hard ? 9.0f : min(in*0.2f,9.0f);
    const int erasedBefore=arcsErased;
#ifdef NO_PRESSURE_SENSOR
    step(m,PASS_MS); (void)bar;
#else
    pressureWindows(m,bar,1);
#endif
    const int next=wanted(); const MachineSnapshot&s=m.snapshot();
    if(s.active && state!=EXTRACTION_IDLE){
      back+=next<arc; jumps+=next>arc+mostStep; erased+=arcsErased-erasedBefore;
      // (still from the first count after the stop of the pump on)
      if(s.state!=EXTRACTION_PREINFUSION_WAIT) waitSince=t;
      waitMoves+=t-waitSince>VOLUME_PERIOD_MS+PASS_MS && next!=arc;
    }
    arc=next; state=s.active?s.state:EXTRACTION_IDLE;
  }
  void passes(int ms){ for(int i=0;i<ms/PASS_MS;i++) pass(); }

  void start(){ pressStart(m); pass(); CHECK(running()); }
  // Until this phase has started, or until the end of the coffee
  void until(ExtractionState wantedState){ for(int i=0;i<6000 && m.snapshot().state!=wantedState;i++) pass(); CHECK(m.snapshot().state==wantedState); }
  void untilCup(float grams){ for(int i=0;i<6000 && running() && cup<grams;i++) pass(); CHECK(running()); }
  // To the stop on the target, and `ms` of the count of the drops
  void toTheStop(int ms=0){
    until(EXTRACTION_FINISHED);
    CHECK(m.snapshot().endedOnTarget && m.snapshot().settlePending && arc>ARC_SEGMENTS/2 && arc<ARC_SEGMENTS);
    CHECK(back==0 && jumps==0 && waitMoves==0 && erased==0);
    passes(ms);
  }
  // The arc from here to its end: a straight line to the full circle at the end of the count, full for ARC_CLOSED_MS, then nothing
  void closes(){
    const int from=arc, left=(int)m.snapshot().settleMs/PASS_MS; bool line=true, full=true;
    for(int i=1;i<left;i++){
      pass(); line=line && m.snapshot().settlePending && abs(arc-(int)(from+(ARC_SEGMENTS-from)*(float)i/left))<=2 && arc<ARC_SEGMENTS && arcOnScreen;
    }
    CHECK(line);
    pass(); CHECK(!m.snapshot().settlePending && arc==ARC_SEGMENTS);
    for(int i=1;i<(int)ARC_CLOSED_MS/PASS_MS;i++){ pass(); full=full && arc==ARC_SEGMENTS && arcDrawn(screenOf(m))==ARC_SEGMENTS; }
    CHECK(full && resultShown(m));
    pass(); CHECK(arc==0 && !arcOnScreen);
    gone();
  }
  // No arc comes back, the result stays; the ring is empty, or has the scale of this coffee if it has one (test_machine_scale)
  void gone(){
    bool none=true; for(int i=0;i<200;i++){ pass(); none=none && arc==0 && (!arcOnScreen || scaleOnScreen()); } CHECK(none);
    CHECK(scaleOnScreen()==(m.snapshot().verdict.speed!=Verdict::NONE && m.snapshot().temperatureValid));   // (not beside "ERR")
  }
};

static int drawn(const char*what){ int n=0; for(auto&c:calls) n+=c.rfind(what,0)==0; return n; }

// ----- The whole coffee

static void oneCircle(bool scale){
  Coffee c(scale); c.start();
  c.until(EXTRACTION_PREINFUSION_WAIT);
  const int preinfusion=c.arc; CHECK(preinfusion>ARC_SEGMENTS/20 && preinfusion<ARC_SEGMENTS/2);   // it has moved, with the scale too
  c.until(EXTRACTION_RUNNING); CHECK(c.arc-preinfusion<=3 && c.waitMoves==0);

  // The first drops: with the scale the weight takes over, without a step; at the half of what is left of the target, the half of the circle left
  c.untilCup(ARC_FIRST_DROPS_TENTHS/10.0f+0.3f); const int atFirstDrops=c.arc;
  c.untilCup(20.35f);
  if(scale) CHECK(abs(c.arc-(atFirstDrops+ARC_SEGMENTS)/2)<=8);

  calls.clear(); graphsOverArc=0; c.toTheStop();
  CHECK(c.m.snapshot().weighed==scale && c.m.snapshot().settleMs==(scale?SCALE_SETTLE_MS:STOP_SETTLE_MS));
  // The pass of the stop draws the graph of the result, whole, the arc on the screen; the next step of the arc has its own pass
#ifdef NO_PRESSURE_SENSOR
  CHECK(drawn("graph(")==0);
#else
  CHECK(drawn("graph(")==1 && graphsOverArc==1);
#endif
  CHECK(arcOnScreen);
  c.closes();
}

// "Adaptive": its pre-infusion ends on the pressure, nothing tells how far it is, and the arc moves in it all the same; no wait
static void adaptive(bool scale){
  Coffee c(scale,1); c.start(); c.until(EXTRACTION_PREINFUSION); c.passes(2000);
  CHECK(c.m.snapshot().state==EXTRACTION_PREINFUSION && c.arc>ARC_SEGMENTS/20);
  c.toTheStop(); c.closes();
}

// ----- The other ends

static void stoppedByTheButton(bool scale){
  Coffee c(scale); c.start(); c.untilCup(15);
  pressStart(c.m); c.pass(); const int atStop=c.arc; CHECK(!c.running() && c.m.snapshot().settlePending && !c.m.snapshot().endedOnTarget && atStop>0);
  bool still=true; for(int i=0;i<1000;i++){ c.pass(); if(!c.m.snapshot().settlePending) break; still=still && c.arc==atStop && arcOnScreen; }
  CHECK(still && !c.m.snapshot().settlePending && c.arc==0 && !arcOnScreen && resultShown(c.m));   // it goes with the end of the curve
  c.gone();

  // In the pre-infusion nothing is counted after the stop: at once
  Coffee early(scale); early.start(); early.until(EXTRACTION_PREINFUSION_WAIT); CHECK(early.arc>0);
  pressStart(early.m); early.pass(); CHECK(!early.m.snapshot().settlePending && early.arc==0);
  early.gone();
}

static void cupTakenOff(){
  Coffee c(true); c.start(); c.toTheStop(1000); CHECK(c.arc>0 && arcOnScreen);
  c.cup=-150; int passes=0; while(c.m.snapshot().settlePending && passes<100){ c.pass(); passes++; }
  CHECK(passes<=20 && c.arc==0 && !arcOnScreen && resultShown(c.m));
  c.gone();
}

// A cup touched during the coffee: the scale says 300 g for a second, the arc does not run to its end
static void cupTouched(){
  Coffee c(true); c.start(); c.untilCup(10);
  const int before=c.arc;
  for(int i=0;i<50;i++){ const float cup=c.cup; c.cup=300; c.pass(); c.cup=cup+(PUMPON?0.06f:0); }
  CHECK(c.arc-before<ARC_SEGMENTS/8 && c.running());
  c.toTheStop(); c.closes();
}

static void flushDuringTheCount(){
  Coffee c(true); c.start(); c.toTheStop(1000); const int before=c.arc;
  pushSelect(c.m,PUSH_SHORT); c.pass(); CHECK(extractionOf(c.m).isFlush() && before>ARC_SEGMENTS/2 && c.arc<=2);   // its own arc, from the start
  c.passes(1000); CHECK(c.arc>0 && c.arc<ARC_SEGMENTS/2);
  for(int i=0;i<1000 && c.running();i++) c.pass();
  CHECK(c.arc==0 && resultShown(c.m)); c.gone();
}

static void settingsDuringTheCount(){
  Coffee c(true); c.start(); c.toTheStop(1000);
  controlOf(c.m).activity(t); toggleSettings(c.m); CHECK(c.wanted()==0);
  c.pass(); CHECK(inSettingsMode(c.m) && c.m.snapshot().settlePending && c.arc==0);
  c.passes(1000); toggleSettings(c.m); c.pass(); CHECK(!inSettingsMode(c.m) && c.m.snapshot().settlePending);
  bool none=true; for(int i=0;i<300;i++){ c.pass(); none=none && c.arc==0; } CHECK(none && !arcOnScreen);   // it does not come back after the mode
}

static void nextCoffee(){
  // While the drops are counted a push starts nothing: the arc goes on
  Coffee c(false); c.start(); c.toTheStop(600); const int before=c.arc;
  pressStart(c.m); c.pass(); CHECK(!c.running() && c.arc>=before);
  // As soon as they are, while the full circle is still there: the new coffee has an empty one, in the pass of the push
  while(c.m.snapshot().settlePending) c.pass();
  c.passes(100); CHECK(c.arc==ARC_SEGMENTS);
  c.in=c.runWater=c.cup=0; flowOf(c.m).in=0; c.start(); CHECK(c.arc==0 && c.back==0);
  c.toTheStop(); c.closes();
}

#ifndef NO_PRESSURE_SENSOR   // (without the transducer no profile has a last phase with a duration)

// ----- The end on the duration of the last phase ("Adaptive": 80 s), its target not reached (decided by the owner 2026-12-29)

// What the machine has learned: the values the console lists, and the loss of the settings
static bool sameLearned(const LearnedValues&a,const LearnedValues&b){
  bool same=a.scaleStop==b.scaleStop;
  for(uint8_t i=0;i<PROFILE_SLOTS;i++) same=same && a.of(i).flowStop==b.of(i).flowStop && a.of(i).barLoss==b.of(i).barLoss && a.of(i).dropDelay==b.of(i).dropDelay && a.of(i).dropVolume==b.of(i).dropVolume;
  return same;
}

// A coffee too slow for its 95 g / ml, up to one second before the end of its time; it runs faster then, enough to teach a stop delay with either source
struct LateCoffee : Coffee {
  LearnedValues learned; float loss;
  explicit LateCoffee(bool withScale,bool hardPuck=false) : Coffee(withScale,1,95) {
    speed=0.2f; hard=hardPuck; start();
    for(int i=0;i<6000 && running() && extractionOf(m).phaseIndex()<4;i++) pass();
    CHECK(running() && extractionOf(m).phaseIndex()==4);
    passes(79000); CHECK(running()); speed=1; mostStep=12;
    learned=learningOf(m).learned(); loss=inForce(m).loss;
  }
  void timeOver(){
    until(EXTRACTION_FINISHED);
    CHECK(extractionOf(m).endReason()==END_TIMER && !m.snapshot().endedOnTarget && m.snapshot().settlePending && m.snapshot().settleMs==(scale?SCALE_SETTLE_MS:STOP_SETTLE_MS));
    CHECK(arc>0 && arc<ARC_SEGMENTS && back==0 && jumps==0);
  }
  // The last drops fall during the count: in the cup, and through the sensors
  void drops(){ cup+=1.5f; in+=1.5f; flowOf(m).in=in; }
  void nothingLearned(){
    CHECK(sameLearned(learned,learningOf(m).learned()) && inForce(m).loss==loss && !learningOf(m).writePending() && !calOffered(m) && !extractionOf(m).calibratable());
  }
};

static bool timeTag(CoffeeMachine&m){ return durationTagShown(screenOf(m))==PHASE_TAG_TIME; }

static void timeOver(bool scale,bool hard){
  LateCoffee c(scale,hard); calls.clear(); CHECK(!timeTag(c.m)); c.timeOver();
  CHECK(timeTag(c.m) && c.m.snapshot().endedOnTime);   // from the pass of the stop
  const int atStop=c.arc; const float cupAtStop=c.m.snapshot().volumeTenths/10.0f;
  CHECK(drawn("graph(")==1);
  // Over 90 s of coffee the curve of the Nano R4 is full: its graph is whole at the stop. Else it grows, in a width that does not change
  const PressureCurve stopped=c.m.snapshot().pressureCurve;
  CHECK(hard ? stopped.count<CURVE_SAMPLES && stopped.total==min((int)(stopped.count+c.m.snapshot().settleMs/CURVE_SAMPLE_MS),(int)CURVE_SAMPLES) : stopped.count==CURVE_SAMPLES && stopped.total==CURVE_SAMPLES);
  c.drops();
  bool still=true;
  for(int i=0;i<1000;i++){
    c.pass(); if(!c.m.snapshot().settlePending) break;
    still=still && c.arc==atStop && arcOnScreen && !scaleOnScreen() && wordOnScreen==WORD_NONE;
    still=still && c.m.snapshot().pressureCurve.total==stopped.total && timeTag(c.m);
  }
  CHECK(still && !c.m.snapshot().settlePending && c.arc==0 && !arcOnScreen && resultShown(c.m));
  const PressureCurve whole=c.m.snapshot().pressureCurve;
  CHECK(whole.count==stopped.total && whole.total==whole.count);
  CHECK(!hard || whole.tenths[whole.count-1]<20);   // the pressure has fallen in it
  CHECK(fabsf(c.m.snapshot().volumeTenths/10.0f-cupAtStop-1.5f)<0.3f);
  c.nothingLearned(); CHECK(timeTag(c.m));
  c.gone(); c.nothingLearned();
  CHECK(drawn("graph(")==1+whole.count-stopped.count);   // whole at the stop, then once per sample that came

  // Its line in the journal has the drops
  Journal kept; JournalEntry line; CHECK(kept.read(0,line) && line.reason==END_TIMER && line.cupTenths==c.m.snapshot().volumeTenths && line.cal==0);

  // The tag stays as long as the result
  for(int i=0;i<2000 && resultShown(c.m);i++){ CHECK(timeTag(c.m)); c.pass(); }
  CHECK(!resultShown(c.m) && !timeTag(c.m));
}

// The same coffee stopped by the button at that moment teaches: what the check above says is the end by the time
static void theButtonTeaches(bool scale){
  LateCoffee c(scale); c.passes(900); pressStart(c.m); c.pass(); CHECK(!c.running() && c.m.snapshot().settlePending); c.drops();
  while(c.m.snapshot().settlePending) c.pass();
  c.pass(); CHECK(!sameLearned(c.learned,learningOf(c.m).learned()) && (scale || calOffered(c.m)) && !timeTag(c.m) && resultShown(c.m));
}

// What ends the result, or runs over it: a flush has the place (FLUSH, then the result and TIME come back), a warm up and the next coffee end it, the
// probe fault hides the tag as it does the verdict and the graph
static void theTagGoes(){
  { LateCoffee c(true); c.timeOver(); c.passes(SCALE_SETTLE_MS+1000); CHECK(timeTag(c.m));
    pushSelect(c.m,PUSH_SHORT); c.pass(); CHECK(extractionOf(c.m).isFlush() && durationTagShown(screenOf(c.m))==PHASE_TAG_FLUSH);
    for(int i=0;i<1000 && c.running();i++) c.pass();
    CHECK(resultShown(c.m) && timeTag(c.m));
    rtdRegister=0; c.passes(3000); CHECK(!c.m.snapshot().temperatureValid && !timeTag(c.m)); }
  { LateCoffee c(false); c.timeOver(); c.passes(STOP_SETTLE_MS+5000); CHECK(timeTag(c.m)); c.in=0; startWarm(c.m); c.pass();
    CHECK(c.running() && durationTagShown(screenOf(c.m))==PHASE_TAG_WARM); c.passes(1000); pressStart(c.m); c.pass(); CHECK(!c.running() && !timeTag(c.m)); }
  { LateCoffee c(false); c.timeOver(); c.passes(STOP_SETTLE_MS+1000); pressStart(c.m); c.pass(); CHECK(c.running() && !timeTag(c.m)); }
  { LateCoffee c(false); c.timeOver(); c.passes(STOP_SETTLE_MS+1000); pins[PIN_STEAM_SWITCH]=0; c.passes(1000); CHECK(isSteaming(c.m));
    pins[PIN_STEAM_SWITCH]=1; c.passes(1000); CHECK(!timeTag(c.m)); }
}

// What comes during the count, as after a stop on the target
static void duringTheCountOfTheTime(){
  // A push starts nothing, nor a warm up; the steaming mode waits
  { LateCoffee c(true); c.timeOver(); const int atStop=c.arc; c.passes(1000);
    pressStart(c.m); c.pass(); CHECK(!c.running() && c.arc==atStop); startWarm(c.m); c.pass(); CHECK(!c.running() && c.m.snapshot().settlePending);
    pins[PIN_STEAM_SWITCH]=0; c.passes(1000); CHECK(!isSteaming(c.m) && c.m.snapshot().settlePending);
    while(c.m.snapshot().settlePending) c.pass(); c.passes(1000); CHECK(isSteaming(c.m)); c.nothingLearned(); }
  // A flush ends the count: the coffee keeps its volume at the stop and its line
  for(const bool scale:{false,true}){ LateCoffee c(scale); c.timeOver(); c.passes(500); const uint16_t atStop=c.m.snapshot().volumeTenths;
    pushSelect(c.m,PUSH_SHORT); c.pass(); CHECK(extractionOf(c.m).isFlush() && !extractionOf(c.m).settlePending());
    for(int i=0;i<1000 && c.running();i++) c.pass();
    CHECK(c.arc==0 && resultShown(c.m) && c.m.snapshot().volumeTenths==atStop); c.passes(2000); c.nothingLearned();
    Journal kept; JournalEntry line; CHECK(kept.read(0,line) && line.reason==END_TIMER && line.cupTenths==atStop); }
  // The cup taken away ends it at once, the scale that goes quiet too: the last good weight stays
  for(const bool quiet:{false,true}){ LateCoffee c(true); c.timeOver(); c.passes(500); const float before=c.m.snapshot().volumeTenths/10.0f;
    if(quiet) c.scale=false; else c.cup=-150;
    int passes=0; while(c.m.snapshot().settlePending && passes<300){ c.pass(); passes++; }
    CHECK(passes*PASS_MS<=(int)SCALE_TIMEOUT_MS+500 && c.arc==0 && !arcOnScreen && resultShown(c.m) && fabsf(c.m.snapshot().volumeTenths/10.0f-before)<0.5f);
    c.gone(); c.nothingLearned(); }
}
#endif

// ----- What goes wrong

// The scale stops sending in the pre-infusion or in the extraction. For a moment: the weight comes back; for good: the water ends the coffee
static void scaleLost(ExtractionState when,bool forGood){
  Coffee c(true); c.speed=0.6f;   // (slow: more than SCALE_DISTURB_MAX_MS from the first drops to the end)
  c.start(); c.until(when);
  if(when==EXTRACTION_RUNNING) c.untilCup(5); else c.passes(1000);
  c.scale=false; c.mostStep=12;   // the weight that comes back corrects the estimate of the cup, by 2 g here: in one drawing, no more
  if(forGood){ c.until(EXTRACTION_FINISHED); }
  else { c.passes(3000); c.scale=true; }
  c.toTheStop(); CHECK(c.m.snapshot().weighed!=forGood);
  c.closes();
}

// Back after the flow sensors have taken over: they keep the coffee to its end, and its arc
static void scaleBackTooLate(){
  Coffee c(true); c.start(); c.until(EXTRACTION_RUNNING); c.scale=false;
  for(int i=0;i<1000 && c.m.snapshot().weighed;i++) c.pass();
  CHECK(c.running() && !c.m.snapshot().weighed);
  c.scale=true; c.toTheStop(); CHECK(!c.m.snapshot().weighed); c.closes();
}

// The probe fails while the drops are counted: "ERR" takes the place of the graph, the arc closes all the same
static void probeLostDuringTheCount(){
  Coffee c(true); c.start(); c.toTheStop(); rtdRegister=0;
  c.closes(); CHECK(!c.m.snapshot().temperatureValid && drawn("temperr(")>0);
}

#ifndef NO_PRESSURE_SENSOR
// An overpressure while the drops are counted ends the count: no arc, the drop blinks
static void overpressureDuringTheCount(){
  Coffee c(true); c.start(); c.toTheStop(1000); CHECK(c.arc>0);
  pressureWindows(c.m,12.5f,PRESSURE_MAX_WINDOWS); CHECK(extractionOf(c.m).pressureLocked() && !c.m.snapshot().settlePending && c.wanted()==0);
  c.gone();
}
#endif

// An error during the extraction: nothing is counted, the arc goes at once, as before
static void errorDuringTheExtraction(){
  Coffee c(true); c.start(); c.untilCup(10); CHECK(c.arc>0);
  extractionOf(c.m).endedBy(END_DIMMER); extractionOf(c.m).stop(EXTRACTION_ERROR); c.pass();
  CHECK(!c.running() && !c.m.snapshot().settlePending && c.arc==0);
  c.gone();
}

int main(){
  SPI.hook=answer;
  for(const bool scale:{false,true}){ oneCircle(scale); adaptive(scale); stoppedByTheButton(scale); }
  cupTakenOff(); cupTouched(); flushDuringTheCount(); settingsDuringTheCount(); nextCoffee();
  for(const ExtractionState when:{EXTRACTION_PREINFUSION,EXTRACTION_RUNNING}) for(const bool forGood:{false,true}) scaleLost(when,forGood);
  scaleBackTooLate(); probeLostDuringTheCount(); errorDuringTheExtraction();
#ifndef NO_PRESSURE_SENSOR
  for(const bool scale:{false,true}){ timeOver(scale,false); timeOver(scale,true); theButtonTeaches(scale); }
  duringTheCountOfTheTime(); theTagGoes();
  overpressureDuringTheCount();
#endif
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
