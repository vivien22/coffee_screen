#include <vector>
#include <string>
#include <cstring>
#include "Arduino.h"
#include "EEPROM.h"
#include "src/core/storage/SettingsStore.h"
#include "settings_test.h"
#include "src/core/control/ExtractionController.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include <cstdio>
#include "src/common/model/ShotProfile.h"
#include "TestSupport.h"
#include "MenuSettings.h"
std::vector<std::string> calls;
static void L(const char*f,double a=0,int b=0,int c=0,int d=0){char s[80];snprintf(s,80,"%s(%g,%d,%d,%d)",f,a,b,c,d);calls.push_back(s);}
void beginDisplay(){} void showDisplay(){} void setBacklight(uint8_t){} void beginWelcome(){} void endWelcome(){} void showStandbyPicture(){} void drawIcons(bool){}
void drawTemperature(double v,TextSize s){L("temp",v,s);} void drawVolume(uint16_t v,TextSize s,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("vol",v,s,g,r);}
void drawDuration(uint16_t v,TextSize s,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("dur",v,s,g,r);}
void clearTemperature(){L("clearTemp");} void clearVolume(){L("clearVol");} void clearDuration(){L("clearDur");}
void setTextBrightness(uint8_t){} void forgetField(uint8_t){} void repaintField(uint8_t){} void drawScaleWord(ScaleWord,bool){} void drawHeaterIndicator(bool,bool){} void drawPhaseTag(PhaseTag g,bool v){L("tag",0,g,v);} void drawDrop(bool v,DropInside i,uint8_t n,bool){L("drop",0,v,i,n);} uint8_t dropWaterRows(uint8_t p){return p;} void drawTopName(const char*,bool,bool){}   void drawTemperatureError(){L("temperr");}
void drawFlowLimit(uint16_t,bool){} void drawPressureLimit(uint16_t,bool){} void drawSteamIcon(){L("steamicon");} void drawArc(const ArcLook*,uint8_t,uint8_t){} bool arcDotCovers(uint8_t,uint8_t){return false;} void eraseArc(){} void clearScreen(){L("clearscreen");} void drawSteamTemperature(double v,bool e){L("steam",v,e);}
void drawSteps(uint8_t n,uint8_t of,PhaseTag g,bool r){L("steps",n,of,g,r);}
void drawUtilityWater(uint16_t v,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("water",v,0,g,r);} void drawUtilityTag(PhaseTag g,bool v){L("tag",0,g,v);}
void drawUtilityTime(uint16_t v,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("time",v);}
// "Off" / "Auto" are logged as the volume 0 / 1 with the tag PRE: the volume shows it as before
void drawPreinfusionSetting(uint16_t v,bool r){drawVolume(v,TEXT_SIZE_LARGE,PHASE_TAG_PREINFUSION,r,DISPLAY_ROLL_DONE);}
// The short name of a profile is logged as "name"
void drawProfileName(const char*n,bool){calls.push_back(std::string("name(")+n+")");}
void drawProfileTitle(){calls.push_back("profileTitle");}
void drawProfileDots(uint8_t,uint8_t){} void drawProfileNumber(int16_t,uint8_t,uint8_t,int8_t,uint8_t){}
void eraseUnderGraph(){} void drawPressureGraphFrame(){} void drawPressureGraph(const PressureCurve&,bool,uint16_t){} void drawPastCoffeeLines(uint8_t,const char*){}
void drawLiveTop(){} void drawLivePressure(float,bool){} void drawLiveTemperature(double,bool){} void eraseLiveRow(){} void drawPressureGraphColumns(const PressureCurve&,int16_t,int16_t){}
void drawTemperatureTop(){calls.push_back("temptop");}
void drawSteamPressure(float b,bool v){char s[40];snprintf(s,sizeof s,"spres(%.1f,%d)",b,v);calls.push_back(s);}
const char* nm[]={"IDLE","PRE","WAIT","RUN","WARM","FLUSHING","FIN","ERR"};
#define PUMP pins[4]
#define VALVE pins[16]
int main(){
  // ---- the extraction ends by itself: no flush follows. A flush is asked afterwards and keeps the values of the extraction
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    CHECK(e.state()==EXTRACTION_RUNNING && PUMP==1 && VALVE==1);
    e.startFlush(t,3); CHECK(e.state()==EXTRACTION_RUNNING);                  // ignored during an extraction
    for(t=0;t<30000;t+=50){ f.vol=t/1000.0f*30; e.update(t,40); if(!e.isActive()) break; }
    CHECK(e.state()==EXTRACTION_FINISHED && PUMP==0 && VALVE==0);
    { unsigned long ts=t; for(t=ts;t<ts+STOP_SETTLE_MS+500;t+=50) e.update(t,40); }   // the water that comes after the stop is counted
    const uint16_t vol=e.volumeMl(), dur=e.durationSeconds(); CHECK(vol>=40 && vol<=45);
    e.startFlush(t,3); CHECK(e.state()==EXTRACTION_FLUSHING && e.isFlush() && PUMP==1 && VALVE==1);
    unsigned long t1=t; int seen[4]={0};
    for(;t<t1+10000;t+=50){ f.vol+=5; e.update(t,40); if(e.state()!=EXTRACTION_FLUSHING) break; if(e.phaseSecondsLeft()<=3) seen[e.phaseSecondsLeft()]=1; }
    CHECK(seen[3]&&seen[2]&&seen[1]);                         // 3, 2, 1
    CHECK(e.state()==EXTRACTION_FINISHED && PUMP==0 && VALVE==0 && !e.isActive());
    CHECK(t-t1>=3000 && t-t1<=3100);                          // lasts 3 s
    CHECK(e.volumeMl()==vol && e.durationSeconds()==dur);     // still the extraction values
    e.startFlush(t,10); t+=500; e.update(t,40); e.stop(EXTRACTION_FINISHED);                // stopped before its end
    CHECK(e.state()==EXTRACTION_FINISHED && PUMP==0 && VALVE==0 && e.volumeMl()==vol && e.durationSeconds()==dur); }
  // ---- a flush when nothing was ever extracted: no reason of end is recorded
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.startFlush(t,5); CHECK(e.state()==EXTRACTION_FLUSHING);
    for(t=0;t<9000;t+=50) e.update(t,40);
    CHECK(e.state()==EXTRACTION_FINISHED && PUMP==0 && e.endReason()==END_NONE); }
  // ---- the warm up: pump and valve until the water (In - Out, no loss) has entered
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); c.setLossMl(50); t=0; e.startWarm(0,60);
    CHECK(e.state()==EXTRACTION_WARMING && e.isWarming() && PUMP==1 && VALVE==1 && e.pumpLevel()==PUMP_LEVEL_FULL);
    for(t=0;t<60000;t+=50){ f.vol=t/1000.0f*5; e.update(t,40); if(!e.isActive()) break; }   // 5 ml/s, the target volume (40) does not matter
    CHECK(e.state()==EXTRACTION_FINISHED && PUMP==0 && VALVE==0);
    CHECK(e.volumeMl()>=59 && e.volumeMl()<=60 && e.durationSeconds()>=11 && e.durationSeconds()<=12);
    CHECK(!e.calibratable() && !e.settlePending() && !c.stopDelayLearned()); }
  // ---- a flush that becomes a warm up: its water is counted (not shown) and goes on, so does its progress
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); c.setLossMl(50); t=0; e.startFlush(0,5);
    for(t=0;t<=1000;t+=50){ f.vol=t/1000.0f*5; e.update(t,40); }
    CHECK(e.volumeMl()==0 && e.durationSeconds()==0);                                    // nothing shown during the flush
    const float before=e.onDemandProgress(t=1000); e.startWarm(t,60);
    CHECK(e.isWarming() && PUMP==1 && e.volumeMl()==5 && e.durationSeconds()==1 && e.onDemandProgress(t)>=before-0.001f && e.onDemandProgress(t)<=before+0.001f);
    float last=before; bool back=false;
    for(t=1050;t<60000;t+=50){ f.vol=(t-1000)/1000.0f*5; e.update(t,40); if(!e.isActive()) break;   // the counters restarted
      const float p=e.onDemandProgress(t); if(p<last-0.001f) back=true; last=p; }
    CHECK(!back && last>0.97f && e.state()==EXTRACTION_FINISHED && e.endReason()==END_NONE);   // its own end, nothing interrupted it
    CHECK(e.volumeMl()>=59 && e.volumeMl()<=60 && t>=12000 && t<=12200);   // 60 ml in all: 5 of the flush, 55 after it
    CHECK(e.durationSeconds()>=12 && e.durationSeconds()<=13); }
  // ---- the warm up without water: the no-water error, then nothing starts
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.startWarm(0,60);
    for(t=0;t<=NO_FLOW_TIMEOUT_MS+500;t+=250) e.update(t,40);
    CHECK(e.state()==EXTRACTION_ERROR_NO_WATER && PUMP==0 && VALVE==0);
    e.startFlush(t,5); e.startWarm(t,60); CHECK(e.state()==EXTRACTION_ERROR_NO_WATER && PUMP==0); }
  // ---- ERROR (duration guard) does not go to flush
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 0));
    for(t=0;t<1100000;t+=1000){ f.vol=t*0.0005f; e.update(t,999); if(!e.isActive()) break; }
    CHECK(e.state()==EXTRACTION_ERROR && PUMP==0 && VALVE==0); }
  // ---- settings
  blankSettings(); SettingsStore st; Settings s=st.load();
  CHECK(s.flush==DEFAULT_FLUSH_SECONDS && s.warm==DEFAULT_WARM_ML && s.preinfusion==10 && s.preinfusionWait==5 && EEPROM.mem[MACHINE_SETTINGS_ADDRESS]==0xAA);
  SAVE(st,flush,8); SAVE(st,preinfusion,2); SAVE(st,warm,100); s=st.load(); CHECK(s.flush==8 && s.preinfusion==2 && s.warm==100);
  EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_FLUSH]=0; EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_WARM]=0; s=st.load(); CHECK(s.flush==DEFAULT_FLUSH_SECONDS && s.warm==DEFAULT_WARM_ML);   // as the older firmware left them
  EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_FLUSH]=200; EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_WARM]=200; s=st.load(); CHECK(s.flush==DEFAULT_FLUSH_SECONDS && s.warm==DEFAULT_WARM_ML);
  // unknown magic (there is no migration of another layout): defaults
  blankSettings(); EEPROM.mem[MACHINE_SETTINGS_ADDRESS]=0xA8; EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_FLUSH]=7; EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_WARM]=90; memset(EEPROM.mem+PROFILE_VALUES_ADDRESS,36,PROFILE_RECORD_SIZE-1); EEPROM.mem[PROFILE_VALUES_ADDRESS+PROFILE_RECORD_SIZE-1]=(uint8_t)~(7*36);   // a valid record of another layout
  s=st.load(); CHECK(s.temperature==DEFAULT_TEMPERATURE&&s.volume==profileVolumeMl()&&s.preinfusion==profilePreinfusionMl()&&s.preinfusionWait==profileWaitSeconds()&&s.flush==5&&EEPROM.mem[MACHINE_SETTINGS_ADDRESS]==0xAA);
  s=st.load(); CHECK(s.temperature==DEFAULT_TEMPERATURE&&s.flush==5);   // stable on the next boot
  SAVE(st,temperature,95); SAVE(st,volume,75); SAVE(st,preinfusion,7); SAVE(st,preinfusionWait,0); SAVE(st,flush,9);
  s=st.load(); CHECK(s.temperature==95&&s.volume==75&&s.preinfusion==7&&s.preinfusionWait==0&&s.flush==9);
  // ---- screen: parameter order and flush display
  ScreenRig sc; Settings in={93,40,5,5,6}; in.profile=profileIndexOfSlot(0); in.warm=60; sc.begin(in);
  ActiveParameter seq[]={PARAMETER_PREINFUSION,PARAMETER_WARM,PARAMETER_FLOW_LIMIT,PARAMETER_PREINFUSION_WAIT,PARAMETER_FLUSH,PARAMETER_TEMPERATURE,PARAMETER_VOLUME};
  for(int i=0;i<7;i++){ sc.selectNextParameter(); CHECK(sc.activeParameter()==seq[i]); }
  sc.selectNextParameter(); sc.selectNextParameter();   // pre, warm
  CHECK(sc.activeParameter()==PARAMETER_WARM);
  { char b[40]; snprintf(b,40,"vol(60,1,%d,1)",(int)PHASE_TAG_WARM); calls.clear(); sc.update(0); bool ok=false; for(auto&c:calls) if(c==b) ok=true; CHECK(ok); }
  CHECK(sc.adjustActiveParameter(100) && sc.settings().warm==WARM_MAX_ML && !sc.adjustActiveParameter(1));
  CHECK(sc.adjustActiveParameter(-100) && sc.settings().warm==WARM_MIN_ML && !sc.adjustActiveParameter(-1));
  sc.selectNextParameter(); sc.selectNextParameter(); sc.selectNextParameter();   // limit, wait, flush
  CHECK(sc.activeParameter()==PARAMETER_FLUSH);
  calls.clear(); sc.update(0); bool ok=false; for(auto&c:calls) if(c=="dur(6,1,3,1)") ok=true; CHECK(ok);   // 6 s, large, FLUSH tag, tag drawn
  CHECK(sc.adjustActiveParameter(3)); CHECK(sc.settings().flush==9 && sc.settings().preinfusionWait==5);
  calls.clear(); sc.update(1); CHECK(calls.size()==1 && calls[0]=="dur(9,1,3,0)");   // number only
  CHECK(sc.adjustActiveParameter(50)); CHECK(sc.settings().flush==FLUSH_MAX_SECONDS); CHECK(!sc.adjustActiveParameter(1));
  CHECK(sc.adjustActiveParameter(-50)); CHECK(sc.settings().flush==FLUSH_MIN_SECONDS);
  // flush during an extraction: tag appears once, then number-only redraws
  { ScreenRig s2; Settings i2={93,40,5,5,5}; i2.profile=profileIndexOfSlot(0); s2.begin(i2); s2.update(0);
    s2.showExtractionProgress(401,28); s2.update(1);
    s2.showFlush(401,5,false,true); calls.clear(); s2.update(2); bool full=false; for(auto&c:calls) if(c=="dur(5,0,3,1)") full=true; CHECK(full && calls.size()==1);
    s2.showFlush(401,5,false,true); calls.clear(); s2.update(3); CHECK(calls.empty());
    s2.showFlush(401,4,true,true); calls.clear(); s2.update(4); CHECK(calls.size()==1 && calls[0]=="dur(4,0,3,0)");
    // blinking during FLUSHING: hidden at +500 ms, shown at +1000 ms, only the tag is redrawn
    calls.clear(); s2.update(300); CHECK(calls.empty());
    s2.showFlush(401,4,true,true); calls.clear(); s2.update(4+599); CHECK(calls.empty());
    s2.update(4+600); CHECK(calls.size()==1 && calls[0]=="tag(0,3,0,0)");     // hidden
    s2.showFlush(401,3,true,true); calls.clear(); s2.update(4+700); CHECK(calls.size()==1 && calls[0]=="dur(3,0,3,0)");   // countdown: number only, tag left hidden
    calls.clear(); s2.update(4+1200); CHECK(calls.size()==1 && calls[0]=="tag(0,3,1,0)");   // shown
    calls.clear(); s2.update(4+1800); CHECK(calls.size()==1 && calls[0]=="tag(0,3,0,0)");   // hidden again
    // end of the flush while the tag is hidden: whole field redrawn without tag, blinking stops
    s2.showExtractionProgress(401,28); calls.clear(); s2.update(4+1900); CHECK(calls.size()==1 && calls[0]=="dur(28,0,0,1)");
    calls.clear(); s2.update(4+6000); CHECK(calls.empty());
  }
  // ---- mode: AUTO by default (blank EEPROM, or EEPROM written before the mode existed), saved at each change
  // the mode is never saved; the byte left unused is written as 0
  blankSettings(); { SettingsStore m; s=m.load(); CHECK(EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_WARM]==DEFAULT_WARM_ML && EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_PROFILE]==0);
    SAVE(m,volume,33); s=m.load(); CHECK(EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_PROFILE]==0 && s.volume==33);
    EEPROM.mem[MACHINE_SETTINGS_ADDRESS+MACHINE_PROFILE]=30; s=m.load(); CHECK(s.volume==33); }
  printf(fails?"%d FAIL\n":"ALL OK\n",fails);
  return fails!=0;
}
