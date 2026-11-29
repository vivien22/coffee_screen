// CJMCU111: pushes and rotations decoded by the interrupt routine (pins driven by the test)
#define private public
#include "src/drivers/CJMCU111.h"
#undef private
#include <cstdio>
#include "TestSupport.h"
// Set Ga / Gb, 10 ms later, and run the interrupt routine
static void set(int ga,int gb){ t+=10; pins[2]=ga; pins[3]=gb; CJMCU111::isrGx(); }
// The pins change and the interrupt is lost (a glitch faster than the interrupt, or a lost edge)
static void setNoIsr(int ga,int gb){ pins[2]=ga; pins[3]=gb; }
// A push: Ga down for 40 ms (a push must last isrGxDebounceDuration_), then up for 30 ms (its release counts after kReleaseMs)
static void push(){ set(0,1); t+=30; set(1,1); t+=30; }
int main(){
  CJMCU111 enc(2,3,800,350); pins[2]=1; pins[3]=1; enc.begin();
  byte l,r,p;
  // push: Ga LOW then HIGH, Gb does not move
  push(); l=r=p=0; enc.read(l,r,p); CHECK(p==1 && l==0 && r==0);
  // the release is counted only once Ga has stayed up kReleaseMs
  set(0,1); t+=30; set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(p==0);
  t+=25; l=r=p=0; enc.read(l,r,p); CHECK(p==1);
  // left turn: Ga, both, Gb, rest
  set(0,1); set(0,0); set(1,0); set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(l==1 && r==0 && p==0);
  // right turn
  set(1,0); set(0,0); set(0,1); set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(r==1 && l==0 && p==0);
  // left turn started (both LOW) then cancelled: neither a rotation nor a push
  set(0,1); set(0,0); set(0,1); set(1,1); t+=30; l=r=p=0; enc.read(l,r,p); CHECK(p==0 && l==0 && r==0);
  // and a real push still works after that
  push(); l=r=p=0; enc.read(l,r,p); CHECK(p==1);
  // a push, then a right turn at once: the push and the turn
  set(0,1); t+=30; set(1,1); set(1,0); set(0,0); set(0,1); set(1,1); l=r=p=0; enc.read(l,r,p); CHECK(p==1 && r==1);
  // ---- glitches on Ga (the switching of the pump dimmer)
  // a glitch of 1 ms with both interrupts: too short, not a push
  { t+=10; pins[2]=0; CJMCU111::isrGx(); t+=1; pins[2]=1; CJMCU111::isrGx(); t+=30;
    l=r=p=0; enc.read(l,r,p); CHECK(p==0); }
  // a glitch UP of 2 ms while the button is held: still ONE push
  { set(0,1); t+=100; set(1,1); t+=2; pins[2]=0; CJMCU111::isrGx(); t+=100; set(1,1); t+=30;
    l=r=p=0; enc.read(l,r,p); CHECK(p==1); }
  // the same with the interrupt of the glitch end lost (the poll sees Ga down again)
  { set(0,1); t+=100; set(1,1); t+=2; setNoIsr(0,1); enc.read(l,r,p); t+=100; set(1,1); t+=30;
    l=r=p=0; enc.read(l,r,p); CHECK(p==1); }
  // a double push with glitches up while held: one double push, nothing after
  { CJMCU111 e(2,3,800,350); byte l,r; PushEvent ev; int doubles=0, others=0;
    t+=1000;
    for (int k=0;k<2;k++){ set(0,1); t+=40; set(1,1); t+=1; pins[2]=0; CJMCU111::isrGx(); t+=40; set(1,1);
                           for (int i=0;i<8;i++){ t+=10; e.update(l,r,ev); if (ev==PUSH_DOUBLE) doubles++; else if (ev!=PUSH_NONE) others++; } }
    for (int i=0;i<100;i++){ t+=10; e.update(l,r,ev); if (ev==PUSH_DOUBLE) doubles++; else if (ev!=PUSH_NONE) others++; }
    CHECK(doubles==1 && others==0); }
  // a glitch whose end lost its interrupt: the poll of update() sees the pins up and forgets it; no push, no long push later
  { CJMCU111 e(2,3,800,350); byte l,r; PushEvent ev; bool any=false;
    t+=1000; set(0,1); setNoIsr(1,1);
    for (int i=0;i<200;i++){ t+=10; e.update(l,r,ev); if (ev!=PUSH_NONE) any=true; }
    CHECK(!any);
    CHECK(CJMCU111::rotationStatus_==CJMCU111::kRotationStatusWaiting);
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
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0;
}
