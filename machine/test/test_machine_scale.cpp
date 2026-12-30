// The scale of a coffee (decided by the owner 2026-12-29) through the whole machine: it comes with the result once the last drops are counted and the
// arc has gone, and with a past coffee; it goes at once with either, whatever ends them, and never holds a start back.
// (the rule: test_verdict; its drawing: test_scale_ring; in any order of gestures: test_screen_walk)
//
// test_machine_scale_files.cpp is the same file with the journal of the ESP32, whose past coffees are read from files.
#include "MachineRig.h"
#include "PlaceOf.h"
#ifdef JOURNAL_IN_FILES
#include "FakeFlash.h"
#include "src/core/storage/FlashXiao.cpp"   // (included: a new board empties its copy)
static void blankFlash(){ fake=FakeFlash(); loaded=false; curvePool()=CurvePool(); journalTellLines(); }
#else
static void blankFlash(){ memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); }
#endif

static const int PASS_MS=20;

// Its slices on the ring now, and as the pass before left them
static int slicesOn(){ int n=0; if(scaleOnScreen()) for(bool slice:arcSlices) n+=slice; return n; }

struct Bench {
  CoffeeMachine m;
  float in=0, perSecond=3;   // ml/s from the pump
  float bar=8;               // while it runs
  int on=0;                  // the slices of the scale

  explicit Bench(uint8_t slot=0,int target=30){
    blankFlash();
    SettingsStore st; st.load(); SAVE(st,volume,target); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,loss,30); SAVE(st,timeSeconds,20); SAVE(st,profile,profileIndexOfSlot(slot));
    probeAt(93); Serial.in.clear(); Serial.out.clear(); calls.clear(); eraseArc(); wordOnScreen=WORD_NONE;   // (the screen of the machine before)
    pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1);
    t+=10000; t-=t%100; m.begin(); for(int i=0;i<100;i++) pass();
  }
  ~Bench(){ Serial.in.clear(); Serial.out.clear(); stubPressureCount=0; probeAt(93); }

  const MachineSnapshot &s(){ return m.snapshot(); }
  // In every pass: the scale does not come nor change while the pump runs, a part of it at most goes in a pass
  void pass(){
    if(PUMPON){ in+=perSecond*PASS_MS/1000; flowOf(m).in=in; flowOf(m).rate=perSecond*60; } else flowOf(m).rate=0;
    pressureWindows(m,PUMPON ? bar : 0,1);
    const int now=slicesOn();
    CHECK(!PUMPON || now<=on); if(PUMPON) CHECK(on-now<=ARC_SEGMENTS/6); on=now;
  }
  void run(int ms){ for(int i=0;i<ms/PASS_MS;i++) pass(); }

  void brew(float speed=3){ perSecond=speed; in=0; flowOf(m).in=0; pressStart(m); pass(); CHECK(s().active); for(int i=0;i<6000 && s().active;i++) pass(); }
  // The result, once the drops are counted and the arc closed
  void result(){ for(int i=0;i<1000 && s().settlePending;i++) pass(); run(ARC_CLOSED_MS+200); }
  void detent(bool right){ encSet(right?1:0,right?0:1); pass(); encSet(0,0); pass(); encSet(right?0:1,right?1:0); pass(); encSet(1,1); pass(); }

  bool shows(ScaleWord word){ return slicesOn()==3*ARC_SEGMENTS/6-2 && wordOnScreen==word; }
  bool none(){ return slicesOn()==0 && wordOnScreen==WORD_NONE; }
};

// What it is on the screen when nothing hides it: the coffee of the flash read back gives the same as the result
static ScaleWord wordFor(const Verdict&v){
  return v.speed==Verdict::SLOW ? (v.lowPressure?WORD_SLOW_LOW_PRESSURE:WORD_SLOW) : v.speed==Verdict::NORMAL ? (v.lowPressure?WORD_LOW_PRESSURE:WORD_NORMAL) : v.speed==Verdict::FAST ? WORD_FAST : WORD_NONE;
}

// ----- When it comes

static void comesAfterTheCount(){
  Bench b; b.brew(); CHECK(b.s().endedOnTarget && b.s().settlePending);
  bool early=false; while(b.s().settlePending){ b.pass(); early=early || !(arcOnScreen && !scaleOnScreen()) || wordOnScreen!=WORD_NONE; }
  // the full circle, then the ring erased in a pass of its own, then a part of the scale in each of the next three
  for(int i=1;i<(int)ARC_CLOSED_MS/PASS_MS;i++){ b.pass(); early=early || slicesOn()>0 || wordOnScreen!=WORD_NONE; }
  CHECK(!early);
  int last=0, passes=0; bool erased=false;
  for(int i=0;i<10 && last<3*ARC_SEGMENTS/6-2;i++){ b.pass(); erased=erased || !arcOnScreen; const int now=slicesOn(); if(now) passes++; CHECK(now-last<=ARC_SEGMENTS/6 && (now==0 || erased)); last=now; }
  CHECK(erased && passes==3 && b.shows(WORD_NORMAL) && b.s().verdict.speed==Verdict::NORMAL);
}

static void words(){
  { Bench b; b.brew(1.7f); b.result(); CHECK(b.shows(WORD_SLOW)); }
  { Bench b; b.brew(6); b.result(); CHECK(b.shows(WORD_FAST)); }
  // "Flat" asks for a pressure, all the pump does not reach it
  { Bench b(6); b.bar=1.5f; b.brew(3); b.result(); CHECK(b.s().verdict.lowPressure && b.shows(WORD_LOW_PRESSURE)); }
  { Bench b(6); b.bar=1.5f; b.brew(6); b.result(); CHECK(b.s().verdict.lowPressure && b.shows(WORD_FAST)); }
}

static void withoutVerdict(){
  { Bench b; b.perSecond=3; pressStart(b.m); b.run(16000); CHECK(b.s().active); pressStart(b.m); b.pass(); b.result(); CHECK(resultShown(b.m) && b.none()); }   // stopped
  { Bench b(2); pressStart(b.m); b.run(20000); pressStart(b.m); b.pass(); b.result(); CHECK(b.none()); }                                                          // "Manual"
  { Bench b(3); b.brew(); b.result(); CHECK(!b.s().active && resultShown(b.m) && b.none()); }                                                                     // "Time"
  { Bench b(0,5); b.brew(); b.result(); CHECK(b.s().endedOnTarget && resultShown(b.m) && b.none()); }                                                              // under 10 g
  { Bench b; pushSelect(b.m,PUSH_SHORT); b.run(8000); CHECK(!b.s().active && b.none()); }                                                                         // a flush alone
}

// ----- How it goes: from the result or from a past coffee

// Three coffees, slow, normal, then fast, and what is on the screen: the result of the last, or the past coffee before it
struct Three : Bench {
  explicit Three(bool past) : Bench(0,70){
    for(float speed:{1.2f,2.1f,4.0f}){ brew(speed); result(); }
    if(past){ run(RESULT_MS+500); CHECK(none()); detent(false); run(400); detent(false); run(400); CHECK(s().pastCoffee.ready); }
    CHECK(shows(past?WORD_NORMAL:WORD_FAST));
  }
  // Gone: the word in the first pass, the ring in three
  void gone(){ pass(); CHECK(wordOnScreen==WORD_NONE); run(3*PASS_MS); CHECK(slicesOn()==0); }
};

static void goes(bool past){
  { Three b(past); b.in=0; pressStart(b.m); CHECK(PUMPON);   // the pump in the very pass of the push, nothing waited for
    b.gone(); b.run(3000); CHECK(b.s().active && b.none()); }
  // a flush: with the result it comes back after it, a past coffee is closed
  { Three b(past); pushSelect(b.m,PUSH_SHORT); CHECK(PUMPON); b.gone(); while(b.s().active) b.pass(); b.run(300); CHECK(past ? b.none() : b.shows(WORD_FAST)); }
  // the settings mode, by its long push: the arc of the hold has the ring, then its own; a hold given up gives the scale back
  { Three b(past); const auto hold=[&](int ms){ encSet(0,1); b.run(ms-100); CHECK(arcOnScreen && !scaleOnScreen()); b.run(100); encSet(1,1); b.run(200); };
    if(!past){ hold(LONG_PUSH_MS*3/4); CHECK(!inSettingsMode(b.m) && b.shows(WORD_FAST)); }
    hold(LONG_PUSH_MS+100); CHECK(inSettingsMode(b.m) && !scaleOnScreen() && arcOnScreen && wordOnScreen==WORD_NONE);
    encSet(0,1); b.run(LONG_PUSH_MS+100); encSet(1,1); b.run(1000); CHECK(!inSettingsMode(b.m) && b.none()); }
  { Three b(past); b.detent(true); b.run(200); if(!past){ CHECK(screenOf(b.m).profileScreen() && b.none()); } else { b.run(200); CHECK(b.shows(WORD_FAST)); } }
  { Three b(past); pins[PIN_STEAM_SWITCH]=0; b.run(300); CHECK(isSteaming(b.m) && b.none());
    pins[PIN_STEAM_SWITCH]=1; bool none=true; for(int i=0;i<100;i++){ b.pass(); none=none && slicesOn()==0 && wordOnScreen==WORD_NONE; } CHECK(!isSteaming(b.m) && none); }
  { Three b(past); forceStandby(b.m); b.run(100); CHECK(standbyPictureShown(screenOf(b.m)) && wordOnScreen==WORD_NONE); wake(b.m); b.run(400); CHECK(b.none() || (!past && b.shows(WORD_FAST))); }
  { Three b(past); rtdRegister=0; b.run(400); CHECK(!b.s().temperatureValid && b.none()); }   // "ERR" (until a restart)
  { Three b(past); b.run(past?PAST_COFFEE_SHOW_MS+500:RESULT_MS+500); CHECK(!b.s().pastCoffee.open && !resultShown(b.m) && b.none()); }
}

// ----- The recall: each click has its own, fast ones too, and the coffee read back from the flash has the verdict of its result
static void clicks(){
  Three b(true);
  static const ScaleWord WORDS[]={WORD_FAST,WORD_NORMAL,WORD_SLOW};
  int place=1;
  for(int i=0;i<60;i++){
    const bool older=place==0 || (place==1 && i%3); place+=older?1:-1;
    b.detent(!older); if(i%4==0) b.run(400);
    if(i%4==0){ CHECK(b.shows(WORDS[place]) && wordFor(b.s().pastCoffee.verdict)==WORDS[place]); }
  }
}

// After a coffee that has one: a coffee nobody judges, then a cleaning program, which leaves no line at all
static void notTheOneBefore(){
  for(bool clean:{false,true}){
    Bench b; b.brew(); b.result(); CHECK(b.shows(WORD_NORMAL)); b.run(RESULT_MS+500);
    if(clean) setDraft(b.m,&Settings::utility,profilePlace("clean")); else editor(b.m).setProfile(profileIndexOfSlot(3));
    saveDraft(b.m); b.run(400); b.brew(); CHECK(b.s().utility==clean); b.result(); b.run(400); CHECK(!b.s().active && b.s().verdict.speed==Verdict::NONE && b.none());
  }
}

int main(){
  SPI.hook=answer;
  comesAfterTheCount(); words(); withoutVerdict();
  for(bool past:{false,true}) goes(past);
  clicks(); notTheOneBefore();
  printf(fails ? "%d FAIL\n" : "ALL OK\n",fails); return fails!=0;
}
