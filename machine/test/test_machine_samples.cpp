// The samples of an extraction printed on the console every LIVE_SAMPLE_MS (control/LiveSamples.h), and the line that ends them
// ("S END <n>" / "S DROP", ExtractionJournal::tellSamplesOver()): their text, when they come, and that they never wait for the reader.
#include "MachineRig.h"
#include "src/core/control/LiveSamples.h"

static std::vector<std::string> linesOf(const std::string&text){
  std::vector<std::string> lines; size_t at=0;
  while(at<text.size()){ size_t nl=text.find('\n',at); if(nl==std::string::npos) nl=text.size(); lines.push_back(text.substr(at,nl-at)); at=nl+1; }
  return lines;
}
static bool isSample(const std::string&line){ return line.size()>2 && line.compare(0,2,"S ")==0 && line[2]>='0' && line[2]<='9'; }
static std::vector<std::string> samplesOf(const std::string&text){
  std::vector<std::string> samples; for(auto&line:linesOf(text)) if(isSample(line)) samples.push_back(line); return samples;
}
static long msOf(const std::string&sample){ return atol(sample.c_str()+2); }
static int countOf(const std::string&text,const std::string&line){ int n=0; for(auto&l:linesOf(text)) n+=l==line; return n; }
static std::string taken(){ std::string out; out.swap(Serial.out); return out; }

// The text: units, rounding, negative values, "-", the first sample at 0, the period
static void format(){
  ConsoleEvents events; LiveSamples s(events); Serial.out.clear(); Serial.room=1<<20;
  float g=18.44f, bar=9.016f, set=9.04f, c=93.14f;
  s.begin(5000);
  s.update(5070,true,0.0f,0.0f,&g,&bar,85,&set,&c,40);          // the writes of the start took 70 ms: still the ms 0
  CHECK(taken()=="S 0 0 0 902 184 85 90 931 40\n");
  s.update(5099,true,0.1f,0.0f,&g,&bar,85,&set,&c,40); CHECK(taken().empty());
  s.update(5103,true,52.104f,18.736f,&g,&bar,100,&set,&c,0);    // the real time of the sample...
  CHECK(taken()=="S 103 5210 1874 902 184 100 90 931 0\n");
  s.update(5199,true,52.1f,18.7f,&g,&bar,100,&set,&c,0); CHECK(taken().empty());
  g=-0.26f;
  s.update(5200,true,52.1f,18.7f,&g,&bar,100,&set,&c,0);        // ...and the period does not drift
  CHECK(taken()=="S 200 5210 1870 902 -3 100 90 931 0\n");
  s.update(5300,true,52.1f,18.7f,nullptr,nullptr,0,nullptr,nullptr,100);
  CHECK(taken()=="S 300 5210 1870 - - 0 - - 100\n");
  s.update(5790,true,60.0f,18.7f,nullptr,&bar,0,nullptr,&c,100);   // a loop that was away: one sample, not the five that were due
  CHECK(taken()=="S 790 6000 1870 902 - 0 - 931 100\n");
  s.skip(10000); s.update(15850,true,60.0f,18.7f,nullptr,&bar,0,nullptr,&c,100);
  CHECK(taken()=="S 850 6000 1870 902 - 0 - 931 100\n");        // the pause is not counted
  g=-9999.0f; bar=99.0f; set=99.0f; c=-200.0f;                  // the longest values: nothing is cut
  s.begin(0); s.update(0,true,0,0,&g,&bar,100,&set,&c,100); taken();
  s.update(4000000000UL,true,99999.0f,99999.0f,&g,&bar,100,&set,&c,100);
  CHECK(taken()=="S 4000000000 9999900 9999900 9900 -99990 100 990 -2000 100\n");
  printf("text of a sample: ok\n");
}

// No room, or not for the whole line: nothing goes out, nothing waits, the ms jump
static void noRoom(){
  ConsoleEvents events; LiveSamples s(events); Serial.out.clear(); Serial.room=1<<20;
  const std::string first="S 0 0 0 - - 0 - - 0\n";
  const auto at=[&](uint32_t now,bool consoleFree=true){ s.update(now,consoleFree,0,0,nullptr,nullptr,0,nullptr,nullptr,0); return taken(); };
  s.begin(0); CHECK(at(0)==first);
  const unsigned long clock=t; stubMillisStep=1;                // (a wait would read the clock)
  Serial.room=20; CHECK(at(100).empty());                       // one byte too few ("S 200 0 0 - - 0 - - 0\n" is 22, "S 100" too)
  Serial.room=21; CHECK(at(200).empty());
  Serial.room=22; CHECK(at(300)=="S 300 0 0 - - 0 - - 0\n");
  CHECK(t==clock); stubMillisStep=0;
  Serial.room=0;  CHECK(at(400).empty() && t==clock+10); t=clock;   // (10 ms: what one look at a stalled reader costs in the stub)
  Serial.room=1<<20;
  CHECK(at(450).empty());                                       // the sample lost is not sent later
  CHECK(at(500,false).empty() && at(550).empty());              // nor the one due while the journal is sent
  CHECK(at(600)=="S 600 0 0 - - 0 - - 0\n");
  s.begin(1000); CHECK(at(1000,false).empty() && at(1100)=="S 100 0 0 - - 0 - - 0\n");   // the first one too: no late 0

  // a text dropped in the middle left its line open: it is ended first
  consolePrint("VERS"); CHECK(at(1200)=="VERS\nS 200 0 0 - - 0 - - 0\n");
  consolePrint("VERS"); Serial.out.clear(); Serial.room=22; CHECK(at(1300).empty());   // room for the line, not for both
  Serial.room=23; CHECK(at(1400)=="\nS 400 0 0 - - 0 - - 0\n");
  Serial.room=1<<20;
  printf("no room, no sample: ok\n");
}

static void blank(){
  memset(EEPROM.mem,0xFF,sizeof(EEPROM.mem)); SettingsStore st; st.load(); SAVE(st,preinfusion,0); SAVE(st,preinfusionWait,0); SAVE(st,volume,20);
  pins[PIN_START_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; probeAt(93.0); Serial.in.clear(); Serial.out.clear(); Serial.room=1<<20;
}
static void water(CoffeeMachine&m){ if(extractionOf(m).isActive() && !extractionOf(m).paused()){ flowOf(m).in+=0.05f; flowOf(m).rate=300; } else flowOf(m).rate=0; }
// Until the line NEWSHOT, 10 ms at a time
static void untilNewShot(CoffeeMachine&m){ for(int i=0;i<4000 && Serial.out.find("NEWSHOT")==std::string::npos;i++){ water(m); step(m,10); } }

// A coffee that goes to its end, then one stopped by hand: the samples over the span of the curve, and the line that ends them
static void wholeExtraction(){
  blank(); CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,10);
  CHECK(samplesOf(Serial.out).empty());
  Journal j; JournalEntry e; uint8_t curve[CURVE_BYTES]; uint16_t n=0;

  Serial.out.clear(); pressStart(m); long stopAt=0; const unsigned long t0=t;
  while(Serial.out.find("S END")==std::string::npos && t-t0<60000){ water(m); step(m,10); if(!stopAt && !extractionOf(m).isActive()) stopAt=(long)(t-t0); }
  CHECK(!journalOf(m).writePending() && !journalOf(m).curvePending() && j.read(0,e) && j.readCurve(e.sequence,curve,n));   // all of it written
  CHECK(Serial.out.size()>18 && Serial.out.substr(Serial.out.size()-16)=="S END 0\nNEWSHOT\n");                               // in the same pass, last
  std::vector<std::string> samples=samplesOf(Serial.out);
  CHECK(!samples.empty() && msOf(samples[0])==0 && countOf(Serial.out,samples[0])==1);
  bool regular=true; for(size_t i=1;i<samples.size();i++) regular=regular && msOf(samples[i])==(long)(i*LIVE_SAMPLE_MS);
  CHECK(regular && stopAt>0 && msOf(samples.back())>stopAt+(long)STOP_SETTLE_MS/2);                                          // the drops too
  CHECK(msOf(samples.back())/(long)CURVE_SAMPLE_MS==n);                                                                      // the span of the curve
  long ms=0, in=0, out=0; CHECK(sscanf(samples.back().c_str(),"S %ld %ld %ld",&ms,&in,&out)==3);
  CHECK(labs(in-e.inTenths*10L)<=5 && labs(out-e.outTenths*10L)<=5);                                                          // cumulated: those of the line
  CHECK(e.reason==END_TARGET);
  printf("  %zu samples, the last one: %s\n",samples.size(),samples.back().c_str());

  // a weight entered in CAL afterwards: NEWSHOT again, no other end
  journalOf(m).setLastCal(38); Serial.out.clear(); for(int i=0;i<100;i++) step(m,10);
  CHECK(countOf(Serial.out,"NEWSHOT")==1 && Serial.out.find("S ")==std::string::npos);

  // stopped by hand
  Serial.out.clear(); pressStart(m); for(int i=0;i<300;i++){ water(m); step(m,10); }
  pressStart(m); CHECK(!extractionOf(m).isActive()); untilNewShot(m);
  CHECK(countOf(Serial.out,"S DROP")==1 && Serial.out.find("S DROP\nNEWSHOT\n")!=std::string::npos && Serial.out.find("S END")==std::string::npos);
  CHECK(msOf(samplesOf(Serial.out)[0])==0);

  // started again before the end of the coffee is told: it is told first, then the samples of the new one
  Serial.out.clear(); pressStart(m); for(int i=0;i<4000 && !journalOf(m).writePending();i++){ water(m); step(m,10); }
  CHECK(journalOf(m).writePending() && Serial.out.find("S END")==std::string::npos); Serial.out.clear();
  pressStart(m); step(m,10);
  CHECK(extractionOf(m).isActive() && Serial.out.find("S END 2\nS 0 ")==0); Serial.out.clear();
  // (the NEWSHOT of the coffee before comes as soon as the pump is off, while the drops are counted: it ends no samples)
  untilNewShot(m); CHECK(Serial.out.find("S END")==std::string::npos && journalOf(m).waiting()); Serial.out.clear();
  untilNewShot(m); CHECK(Serial.out.find("S END 3\nNEWSHOT\n")!=std::string::npos);

  // its line could not be written before the start: it has no number
  Serial.out.clear(); pressStart(m); for(int i=0;i<4000 && !journalOf(m).writePending();i++){ water(m); step(m,10); }
  Serial.out.clear(); EEPROM.failOps=1000; pressStart(m); EEPROM.failOps=0; step(m,10);
  CHECK(Serial.out.find("S DROP\nS 0 ")==0);
  Serial.out.clear();
  printf("samples of an extraction and their end: ok\n");
}

// "Manual" is not in the journal: no sample, no end
static void manualSaysNothing(){
  blank(); { SettingsStore st; st.load(); int manual=0; while(profileStyle(manual)!=PROFILE_STYLE_MANUAL) manual++; SAVE(st,profile,manual); }
  CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,10);
  Serial.out.clear(); pressStart(m); CHECK(extractionOf(m).isManual());
  for(int i=0;i<300;i++){ water(m); step(m,10); }
  pressStart(m); for(int i=0;i<1000;i++) step(m,10);
  CHECK(!extractionOf(m).isActive() && Serial.out.empty());
  printf("manual, no sample: ok\n");
}

// No water, then the tank filled: nothing during the pause, and its time is not in the ms
static void pauseNotCounted(){
  blank(); CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,10);
  Serial.out.clear(); pressStart(m); for(int i=0;i<100;i++){ water(m); step(m,10); }
  flowOf(m).rate=0; for(int i=0;i<3000 && !extractionOf(m).paused();i++) step(m,10);
  CHECK(extractionOf(m).paused()); const long before=msOf(samplesOf(Serial.out).back());
  Serial.out.clear(); for(int i=0;i<1000;i++) step(m,10); CHECK(samplesOf(Serial.out).empty());
  pressStart(m); for(int i=0;i<30;i++){ water(m); step(m,10); }
  const std::vector<std::string> after=samplesOf(Serial.out);
  CHECK(!after.empty() && msOf(after[0])>before && msOf(after[0])<=before+2*(long)LIVE_SAMPLE_MS);
  Serial.out.clear();
  printf("a pause is not counted: ok\n");
}

// The journal asked during an extraction: no sample in it, and they come back after it, the ms true
static void nothingInAJournal(){
  blank(); CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,10);
  pressStart(m); untilNewShot(m); for(int i=0;i<50;i++) step(m,10);
  pressStart(m); const unsigned long t0=t; for(int i=0;i<30;i++){ water(m); step(m,10); }
  const long before=msOf(samplesOf(Serial.out).back());
  Serial.out.clear(); Serial.in="j"; Serial.room=30; stubMillisStep=1;   // 30 bytes at a time: many passes, room enough for a short sample
  bool sent=false; for(int i=0;i<5000 && !(sent && !consoleOf(m).sendingJournal());i++){ water(m); step(m,10); sent=sent||consoleOf(m).sendingJournal(); }
  CHECK(sent && !consoleOf(m).sendingJournal() && extractionOf(m).isActive());
  const std::string answer=taken(); const size_t end=answer.find("\nEND\n");
  CHECK(answer.find("JOURNAL\n")==0 && end!=std::string::npos && answer.substr(0,end).find("\nS ")==std::string::npos);
  stubMillisStep=0; t=(t+9)/10*10; Serial.room=1<<20; for(int i=0;i<30;i++){ water(m); step(m,10); }
  const std::vector<std::string> after=samplesOf(Serial.out);
  CHECK(!after.empty() && msOf(after[0])>before+(long)LIVE_SAMPLE_MS && labs(msOf(after.back())-(long)(t-t0))<=(long)LIVE_SAMPLE_MS);
  Serial.out.clear();
  printf("no sample in a journal: ok\n");
}

// Nobody reads any more: no pass of the extraction waits, the end does within the budget of a pass at rest, and never half of a line
static void stalledReader(int room){
  blank(); CoffeeMachine m; t=1000; m.begin(); for(int i=0;i<50;i++) step(m,10);
  pressStart(m); for(int i=0;i<30;i++){ water(m); step(m,10); }
  Serial.out.clear(); Serial.room=room;
  unsigned long longest=0, atRest=0; const unsigned long t0=t;
  while((extractionOf(m).isActive() || journalOf(m).waiting() || journalOf(m).writePending() || journalOf(m).curvePending()) && t-t0<60000){
    water(m); t+=10; const unsigned long before=t; m.update(); longest=max(longest,t-before);
  }
  CHECK(longest<=10 && samplesOf(Serial.out).empty());   // one look at the room at most (10 ms in the stub, nothing on the board)
  stubMillisStep=room>0 ? 1 : 0;
  for(int i=0;i<30;i++){ t+=10; const unsigned long before=t; m.update(); atRest=max(atRest,t-before); }
  stubMillisStep=0; t=(t+9)/10*10;
  CHECK(atRest>=900 && atRest<=CONSOLE_PASS_IDLE_MS+50 && Serial.out.empty());
  Serial.room=1<<20; pressStart(m); step(m,10); CHECK(Serial.out.find("S 0 ")==0);   // the reader is back: the next extraction is whole
  Serial.out.clear();
  printf("reader stalled, room for %d: longest pass %lu ms, at the end %lu ms: ok\n",room,longest,atRest);
}

int main(){ SPI.hook=answer; probeAt(93.0); pins[PIN_START_BUTTON]=1; pins[PIN_SELECT_BUTTON]=1; pins[PIN_STEAM_SWITCH]=1; encSet(1,1);
  format(); noRoom(); wholeExtraction(); manualSaysNothing(); pauseNotCounted(); nothingInAJournal(); stalledReader(0); stalledReader(5);
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0; }
