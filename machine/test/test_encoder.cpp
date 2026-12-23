// CJMCU111: pushes and rotations decoded by the interrupt routine (pins driven by the test)
#include "src/hw/drivers/CJMCU111.h"
#include <cstdio>
#include <cstring>
#include "TestSupport.h"

// What this test reaches inside the decoder
struct CJMCU111TestAccess {
  // The decoder is back at rest (both pins up, no push or turn in progress). No event is the only thing the interface says of a glitch
  // that was forgotten, and a decoder left in the middle of a push gives no event either until the next edge.
  static bool atRest() { return CJMCU111::lines_ == CJMCU111::kLinesRest && CJMCU111::press_ == CJMCU111::NOT_PRESSED && !CJMCU111::quietWait_; }
};
static bool decoderAtRest() { return CJMCU111TestAccess::atRest(); }

// The edge of Ga or Gb raises the interrupt that begin() attached (the same routine on both pins)
static void interrupt() { stubInterrupt(2); }
// Set Ga / Gb, 10 ms later, and run the interrupt routine
static void set(int ga,int gb){ t+=10; pins[2]=ga; pins[3]=gb; interrupt(); }
// The pins change and the interrupt is lost (a glitch faster than the interrupt, or a lost edge)
static void setNoIsr(int ga,int gb){ pins[2]=ga; pins[3]=gb; }
// A push: Ga down for 40 ms (a push must last 30 ms), then up for 110 ms (its release counts after 20 ms, and it
// is registered once Gb has stayed still ENCODER_PUSH_GB_QUIET_MS after the release); 1 s after the last turn, which the filters ask
static void push(){ t+=1000; set(0,1); t+=30; set(1,1); t+=110; }
// One detent to the left, at the pace of a hand
static void leftDetent(){ set(0,1); set(0,0); set(1,0); set(1,1); }
// What update() says while the loop polls every 10 ms for this long (progressMs: the longest progress of the hold)
struct Seen { int lefts=0; int shorts=0; int longs=0; unsigned long progressMs=0; };
static Seen watch(CJMCU111 &encoder, int ms){
  Seen seen;
  for (int past=0; past<ms; past+=10) {
    byte left, right; PushEvent event;
    t+=10; encoder.update(left, right, event);
    seen.lefts += left;
    if (event==PUSH_LONG) seen.longs++; else if (event!=PUSH_NONE) seen.shorts++;
    if (encoder.holdProgressMs()>seen.progressMs) seen.progressMs = encoder.holdProgressMs();
  }
  return seen;
}
int main(){
  CJMCU111 enc(2,3,800,350); pins[2]=1; pins[3]=1; enc.begin();
  byte l,r,p;
  // push: Ga LOW then HIGH, Gb does not move
  push(); l=r=p=0; enc.read(l,r,p); CHECK(p==1 && l==0 && r==0);
  // the release is counted only once Ga has stayed up 20 ms, and registered ENCODER_PUSH_GB_QUIET_MS after the release
  t+=1000; set(0,1); t+=30; set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(p==0);
  t+=25; l=r=p=0; enc.read(l,r,p); CHECK(p==0);
  t+=80; l=r=p=0; enc.read(l,r,p); CHECK(p==1);
  // left turn: Ga, both, Gb, rest
  set(0,1); set(0,0); set(1,0); set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(l==1 && r==0 && p==0);
  // right turn
  set(1,0); set(0,0); set(0,1); set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(r==1 && l==0 && p==0);
  // left turn started (both LOW) then cancelled: neither a rotation nor a push
  set(0,1); set(0,0); set(0,1); set(1,1); t+=30; l=r=p=0; enc.read(l,r,p); CHECK(p==0 && l==0 && r==0);
  // and a real push still works after that
  push(); l=r=p=0; enc.read(l,r,p); CHECK(p==1);
  // a push, then a right turn at once (Gb moves within 100 ms of the release): the push is cancelled, the turn counts
  t+=1000; set(0,1); t+=30; set(1,1); set(1,0); set(0,0); set(0,1); set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(p==0 && r==1);
  // a push, then a right turn 150 ms after its release: both
  t+=1000; set(0,1); t+=30; set(1,1); t+=150; l=r=p=0; enc.read(l,r,p); CHECK(p==1); set(1,0); set(0,0); set(0,1); set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(p==0 && r==1);
  // ---- glitches on Ga (the switching of the pump dimmer)
  // a glitch of 1 ms with both interrupts: too short, not a push
  { t+=10; pins[2]=0; interrupt(); t+=1; pins[2]=1; interrupt(); t+=30;
    l=r=p=0; enc.read(l,r,p); CHECK(p==0); }
  // a glitch UP of 2 ms while the button is held: still ONE push
  { t+=1000; set(0,1); t+=100; set(1,1); t+=2; pins[2]=0; interrupt(); t+=100; set(1,1); t+=130;
    l=r=p=0; enc.read(l,r,p); CHECK(p==1); }
  // the same with the interrupt of the glitch end lost (the poll sees Ga down again)
  { t+=1000; set(0,1); t+=100; set(1,1); t+=2; setNoIsr(0,1); enc.read(l,r,p); t+=100; set(1,1); t+=130;
    l=r=p=0; enc.read(l,r,p); CHECK(p==1); }
  // a double push with glitches up while held: one double push, nothing after
  { CJMCU111 e(2,3,800,350); byte l,r; PushEvent ev; int doubles=0, others=0;
    t+=1000;
    for (int k=0;k<2;k++){ set(0,1); t+=40; set(1,1); t+=1; pins[2]=0; interrupt(); t+=40; set(1,1);
                           for (int i=0;i<8;i++){ t+=10; e.update(l,r,ev); if (ev==PUSH_DOUBLE) doubles++; else if (ev!=PUSH_NONE) others++; } }
    for (int i=0;i<100;i++){ t+=10; e.update(l,r,ev); if (ev==PUSH_DOUBLE) doubles++; else if (ev!=PUSH_NONE) others++; }
    CHECK(doubles==1 && others==0); }
  // a glitch whose end lost its interrupt: the poll of update() sees the pins up and forgets it; no push, no long push later
  { CJMCU111 e(2,3,800,350); byte l,r; PushEvent ev; bool any=false;
    t+=1000; set(0,1); setNoIsr(1,1);
    for (int i=0;i<200;i++){ t+=10; e.update(l,r,ev); if (ev!=PUSH_NONE) any=true; }
    CHECK(!any);
    CHECK(decoderAtRest());
    // the next real edge is not taken for the end of a push
    set(1,0); set(1,1); t+=500; e.update(l,r,ev); CHECK(ev==PUSH_NONE); }
  // a real push whose release lost its interrupt: the poll saw it down, it is counted when the pins are back up
  { CJMCU111 e(2,3,800,350); byte l,r; PushEvent ev; PushEvent got=PUSH_NONE;
    t+=1000; set(0,1); t+=20; e.update(l,r,ev); t+=100; setNoIsr(1,1);
    for (int i=0;i<60;i++){ t+=10; e.update(l,r,ev); if (ev!=PUSH_NONE) got=ev; }
    CHECK(got==PUSH_SHORT); }
  // ---- the long push is reported while the button is held
  { CJMCU111 e3(2,3,800,350); byte l,r; PushEvent ev;
    t+=1000; set(0,1); t+=850; e3.update(l,r,ev); CHECK(ev==PUSH_LONG);
    t+=10; set(1,1); t+=1; e3.update(l,r,ev); CHECK(ev==PUSH_NONE);
    for (int i=0;i<60;i++){ t+=10; e3.update(l,r,ev); CHECK(ev==PUSH_NONE); } }
  // ---- filters of the short push
  { unsigned long acc, turn, gb; CJMCU111::takeStats(acc, turn, gb);   // counters from zero
    // a left turn, then the knob stops half way through the NEXT left detent (Ga down, Gb still up) and rests > 30 ms: not a push
    t+=1000; set(0,1); set(0,0); set(1,0); set(1,1);
    t+=100; set(0,1); t+=60; set(1,1); t+=150; l=r=p=0; enc.read(l,r,p); CHECK(l==1 && p==0);
    CJMCU111::takeStats(acc, turn, gb); CHECK(acc==0 && turn==1 && gb==0);
    // the same at 290 ms after the detent: still rejected; at 320 ms: a push
    t+=1000; set(0,1); set(0,0); set(1,0); set(1,1);
    t+=280; set(0,1); t+=60; set(1,1); t+=150; l=r=p=0; enc.read(l,r,p); CHECK(l==1 && p==0);
    t+=1000; set(0,1); set(0,0); set(1,0); set(1,1);
    t+=310; set(0,1); t+=60; set(1,1); t+=150; l=r=p=0; enc.read(l,r,p); CHECK(l==1 && p==1);
    CJMCU111::takeStats(acc, turn, gb); CHECK(acc==1 && turn==1 && gb==0);
    // a real push 1 s after a turn is accepted
    t+=1000; set(1,0); set(0,0); set(0,1); set(1,1); t+=1000; push(); l=r=p=0; enc.read(l,r,p); CHECK(p==1 && r==1);
    CJMCU111::takeStats(acc, turn, gb); CHECK(acc==1 && turn==0 && gb==0);
    // Gb moves during the press (its interrupt lost: the poll sees it): cancelled and counted
    t+=1000; set(0,1); t+=100; setNoIsr(0,0); l=r=p=0; enc.read(l,r,p); setNoIsr(0,1); t+=10; set(1,1); t+=200;
    l=r=p=0; enc.read(l,r,p); CHECK(p==0);
    CJMCU111::takeStats(acc, turn, gb); CHECK(acc==0 && turn==0 && gb==1);
    // Gb moves 50 ms after the release (a glitch, then back): cancelled
    t+=1000; set(0,1); t+=60; set(1,1); t+=50; set(1,0); set(1,1); t+=300; l=r=p=0; enc.read(l,r,p); CHECK(p==0);
    CJMCU111::takeStats(acc, turn, gb); CHECK(acc==0 && turn==0 && gb==1);
    // the start of a left turn (Gb follows Ga after a few ms) is not counted as a rejected push
    t+=1000; set(0,1); set(0,0); set(1,0); set(1,1); t+=1000;
    CJMCU111::takeStats(acc, turn, gb); CHECK(acc==0 && turn==0 && gb==0);
    // the line of the console, then zero again
    t+=1000; push(); l=r=p=0; enc.read(l,r,p); CHECK(p==1);
    char line[100]; CJMCU111::takeStatusLine(line, sizeof(line));
    CHECK(strcmp(line, "ENCODER pushes 1 | rejected after turn 0 | rejected gb 0 | holds refused 0")==0);
    CJMCU111::takeStatusLine(line, sizeof(line));
    CHECK(strcmp(line, "ENCODER pushes 0 | rejected after turn 0 | rejected gb 0 | holds refused 0")==0); }
  // ---- filters of the hold (its progress and the long push)
  { CJMCU111 e(2,3,800,0); char line[120]; CJMCU111::takeStatusLine(line, sizeof(line));   // counters from zero
    // a left turn that stops half way through the next detent, for longer than a long push: no progress, no push, even at its end
    t+=1000; leftDetent(); t+=100; set(0,1);
    Seen seen = watch(e, 1500); CHECK(seen.progressMs==0 && seen.longs==0 && seen.shorts==0);
    set(1,1); seen = watch(e, 600); CHECK(seen.progressMs==0 && seen.longs==0 && seen.shorts==0);
    // the same, and the knob goes on: the detent counts
    t+=1000; leftDetent(); t+=100; set(0,1); seen = watch(e, 400); CHECK(seen.progressMs==0 && seen.lefts==1);
    set(0,0); set(1,0); set(1,1); seen = watch(e, 600); CHECK(seen.progressMs==0 && seen.lefts==1 && seen.longs==0 && seen.shorts==0);
    // 290 ms after the detent: still refused
    t+=1000; leftDetent(); t+=280; set(0,1); seen = watch(e, 1000); CHECK(seen.progressMs==0 && seen.longs==0);
    set(1,1); watch(e, 600);
    CJMCU111::takeStatusLine(line, sizeof(line));
    CHECK(strcmp(line, "ENCODER pushes 0 | rejected after turn 0 | rejected gb 1 | holds refused 3")==0);

    // 310 ms after it: a real long push, and nothing at its release
    t+=1000; leftDetent(); t+=300; set(0,1); seen = watch(e, 700); CHECK(seen.progressMs==700 && seen.longs==0);
    seen = watch(e, 200); CHECK(seen.longs==1);
    set(1,1); seen = watch(e, 600); CHECK(seen.longs==0 && seen.shorts==0);
    // a refused press blocks nothing: let go, then held again
    t+=1000; leftDetent(); t+=100; set(0,1); watch(e, 200); set(1,1); watch(e, 200);
    set(0,1); seen = watch(e, 900); CHECK(seen.longs==1);
    set(1,1); watch(e, 600);

    // a turn given up half way gives no detent, but Gb has moved: no hold within 100 ms of that, a hold after
    t+=1000; set(0,1); set(0,0); set(0,1); set(1,1); t+=70; set(0,1); seen = watch(e, 1000); CHECK(seen.progressMs==0 && seen.longs==0);
    set(1,1); watch(e, 600);
    t+=1000; set(0,1); set(0,0); set(0,1); set(1,1); t+=90; set(0,1); seen = watch(e, 1000); CHECK(seen.longs==1);
    set(1,1); watch(e, 600);
    // a short push is judged as before: Gb is looked at from the press on
    t+=1000; set(0,1); set(0,0); set(0,1); set(1,1); t+=40; set(0,1); watch(e, 60); set(1,1);
    seen = watch(e, 600); CHECK(seen.shorts==1); }
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0;
}
