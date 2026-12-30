#include <vector>
#include <string>
#include <cstring>
#include "EEPROM.h"
#include "src/common/config/Config.h"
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
void drawTemperature(double v,TextSize s){} void drawVolume(uint16_t v,TextSize s,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("vol",v,s,g,r);}
void drawDuration(uint16_t v,TextSize s,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("dur",v,s,g,r);}
void clearTemperature(){} void clearVolume(){L("clearVol");} void clearDuration(){L("clearDur");} void setTextBrightness(uint8_t){} void forgetField(uint8_t){} void repaintField(uint8_t){} void drawScaleWord(ScaleWord,bool){} void drawHeaterIndicator(bool,bool){} void drawPhaseTag(PhaseTag g,bool v){L("tag",0,g,v);} void drawDrop(bool v,DropInside i,uint8_t n,bool){L("drop",0,v,i,n);} uint8_t dropWaterRows(uint8_t p){return p;} void drawTopName(const char*,bool,bool){}   void drawTemperatureError(){L("temperr");}
void drawFlowLimit(uint16_t v,bool r){L("limit",v,r);} void drawPressureLimit(uint16_t v,bool r){L("bar",v,r);} void drawSteamIcon(){L("steamicon");} void drawArc(const ArcLook*,uint8_t,uint8_t){} bool arcDotCovers(uint8_t,uint8_t){return false;} void eraseArc(){} void clearScreen(){L("clearscreen");} void drawSteamTemperature(double v,bool e){L("steam",v,e);}
// "Off" / "Auto" are logged as the volume 0 / 1 with the tag PRE: the volume shows it as before
void drawSteps(uint8_t n,uint8_t of,PhaseTag g,bool r){L("steps",n,of,g,r);}
void drawUtilityWater(uint16_t v,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("water",v,0,g,r);} void drawUtilityTag(PhaseTag g,bool v){L("tag",0,g,v);}
void drawUtilityTime(uint16_t v,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("time",v);}
void drawPreinfusionSetting(uint16_t v,bool r){drawVolume(v,TEXT_SIZE_LARGE,PHASE_TAG_PREINFUSION,r,DISPLAY_ROLL_DONE);}
// The short name of a profile is logged as "name"
void drawProfileName(const char*n,bool){calls.push_back(std::string("name(")+n+")");}
void drawProfileTitle(){calls.push_back("profileTitle");}
void drawProfileDots(uint8_t,uint8_t){} void drawProfileNumber(int16_t,uint8_t,uint8_t,int8_t,uint8_t){}
void eraseUnderGraph(){} void drawPressureGraphFrame(){} void drawPressureGraph(const PressureCurve&,bool,uint16_t){} void drawPastCoffeeLines(uint8_t,const char*){}
void drawLiveTop(){} void drawLivePressure(float,bool){} void drawLiveTemperature(double,bool){} void eraseLiveRow(){} void drawPressureGraphColumns(const PressureCurve&,int16_t,int16_t){}
void drawTemperatureTop(){calls.push_back("temptop");}
void drawSteamPressure(float b,bool v){char s[40];snprintf(s,sizeof s,"spres(%.1f,%d)",b,v);calls.push_back(s);}
#define PUMP pins[4]
#define VALVE pins[16]
static bool has(const char*s){ for(auto&c:calls) if(c==s) return true; return false; }
// The pre-infusion ends by itself after the duration of its phase in the profile
static const uint32_t preinfusionTimeoutMs = makeAutoProfile(menu(10, 5, 0.0f)).phases[0].durationSeconds * 1000UL;

int main(){
  // ---- pre-infusion by volume: 10 ml, then 2 s of wait, then RUNNING
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(10, 2));
    CHECK(e.state()==EXTRACTION_PREINFUSION && PUMP==1 && VALVE==1 && e.preinfusionTenths()==100);
    f.in=2.5f; t=250; e.update(t,40); CHECK(e.state()==EXTRACTION_PREINFUSION && e.preinfusionTenths()==75 && e.phaseSecondsLeft()==0);
    f.in=9.0f; t=500; e.update(t,40); CHECK(e.preinfusionTenths()==10);
    f.out=0.5f; t=750; e.update(t,40); CHECK(e.state()==EXTRACTION_PREINFUSION && e.preinfusionTenths()==15);   // Out is subtracted
    f.in=10.49f; t=900; e.update(t,40); CHECK(e.state()==EXTRACTION_PREINFUSION && e.preinfusionTenths()==1);   // 9.99 net: not 0.0 yet
    f.in=10.5f; t=1000; e.update(t,40); CHECK(e.state()==EXTRACTION_PREINFUSION_WAIT && PUMP==0 && VALVE==1);   // 10.0 net
    CHECK(e.preinfusionTenths()==0 && e.phaseSecondsLeft()==2);
    t=2100; e.update(t,40); CHECK(e.state()==EXTRACTION_PREINFUSION_WAIT && e.phaseSecondsLeft()==1);
    t=3100; e.update(t,40); CHECK(e.state()==EXTRACTION_RUNNING && PUMP==1);
    CHECK(e.volumeMl()==0);                                                    // 10 ml entered: still nothing in the cup
  }
  // ---- the target volume ends the extraction during the pre-infusion too (decided by the user 2026-12-24; in RUNNING only before)
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(50, 0));
    f.in=45; t=300; e.update(t,5); CHECK(e.state()==EXTRACTION_FINISHED && e.volumeMl()==15);     // cup estimate 15 >= target 5
    CHECK(e.endReason()==END_TARGET && e.endPhase()==EXTRACTION_PREINFUSION && PUMP==0 && VALVE==0); }
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(50, 0));
    f.in=50; t=600; e.update(t,5);                                                              // in one pass: pre-infusion done, RUNNING, then the target (5) is already reached
    CHECK(e.state()==EXTRACTION_FINISHED && e.volumeMl()==20); }
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(50, 0));
    f.in=50; t=300; e.update(t,100); CHECK(e.state()==EXTRACTION_RUNNING);                      // 50 - 30 = 20 < 100
    f.in=130; t=600; e.update(t,100); CHECK(e.state()==EXTRACTION_FINISHED && e.volumeMl()==100); }
  // ---- safety: very low flow (0.5 ml/s: not a no-flow error), the pre-infusion ends after the duration of its phase in the profile
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(20, 3));
    for(t=250;t<preinfusionTimeoutMs;t+=250){ f.in=t*0.0005f; e.update(t,40); }
    CHECK(e.state()==EXTRACTION_PREINFUSION);
    t=preinfusionTimeoutMs; f.in=t*0.0005f; e.update(t,40); CHECK(e.state()==EXTRACTION_PREINFUSION_WAIT && PUMP==0); }
  // ---- pre-infusion volume 0: neither pre-infusion nor wait
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t=0; e.start(0, menu(0, 5)); CHECK(e.state()==EXTRACTION_RUNNING && PUMP==1); }
  // ---- settings
  blankSettings(); SettingsStore st; Settings s=st.load();
  CHECK(s.preinfusion==profilePreinfusionMl() && EEPROM.mem[MACHINE_SETTINGS_ADDRESS]==0xAA);
  SAVE(st,preinfusion,50); s=st.load(); CHECK(s.preinfusion==50);
  // a profile without its record takes its defaults
  memset(EEPROM.mem+PROFILE_VALUES_ADDRESS,0xFF,PROFILE_RECORD_SIZE); s=st.load();
  CHECK(s.preinfusion==profilePreinfusionMl() && s.preinfusionWait==profileWaitSeconds());
  // ---- screen: the pre-infusion volume is edited in the volume field, with the PRE tag
  { ScreenRig sc; Settings in={93,40,10,5,5}; in.profile=profileIndexOfSlot(0); sc.begin(in); sc.update(0);
    sc.selectNextParameter(); CHECK(sc.activeParameter()==PARAMETER_PREINFUSION);
    calls.clear(); sc.update(1); CHECK(has("vol(10,1,1,1)")); CHECK(!has("dur(10,1,1,1)"));
    CHECK(sc.adjustActiveParameter(3)); calls.clear(); sc.update(2); CHECK(calls.size()==1 && calls[0]=="vol(13,1,1,0)");   // number only
    CHECK(sc.adjustActiveParameter(100)); CHECK(sc.settings().preinfusion==50 && !sc.adjustActiveParameter(1));
    CHECK(sc.settings().preinfusionWait==5 && sc.settings().volume==40);
    // then WARM, then the flow limit
    sc.selectNextParameter(); CHECK(sc.activeParameter()==PARAMETER_WARM);
    // the flow limit comes after them: 0 = none, then 0.5 to 8.0 ml/s by steps of 0.1 (no value in between), shown by drawFlowLimit
    sc.selectNextParameter(); CHECK(sc.activeParameter()==PARAMETER_FLOW_LIMIT);
    calls.clear(); sc.update(500); CHECK(has("limit(0,1,0,0)"));                         // the whole field: tag drawn
    CHECK(sc.settings().flowLimit==0 && !sc.adjustActiveParameter(-1));                   // already none
    CHECK(sc.adjustActiveParameter(1) && sc.settings().flowLimit==FLOW_LIMIT_MIN_TENTHS); // from none to the lowest limit
    calls.clear(); sc.update(501); CHECK(calls.size()==1 && calls[0]=="limit(5,0,0,0)");   // number only
    CHECK(sc.adjustActiveParameter(3) && sc.settings().flowLimit==8);
    CHECK(sc.adjustActiveParameter(-3) && sc.settings().flowLimit==5);
    CHECK(sc.adjustActiveParameter(-1) && sc.settings().flowLimit==0);                    // below the lowest limit: none
    CHECK(sc.adjustActiveParameter(100) && sc.settings().flowLimit==FLOW_LIMIT_MAX_TENTHS && !sc.adjustActiveParameter(1));
    CHECK(sc.settings().preinfusion==50 && sc.settings().preinfusionWait==5 && sc.settings().volume==40);   // the others are not touched
    sc.selectNextParameter(); CHECK(sc.activeParameter()==PARAMETER_PREINFUSION_WAIT);
    calls.clear(); sc.update(701); CHECK(has("dur(5,1,2,1)")); CHECK(has("vol(40,0,0,1)"));   // wait in the duration field; the volume field is back to the target, small
    CHECK(sc.adjustActiveParameter(100)); CHECK(sc.settings().preinfusionWait==30); CHECK(!sc.adjustActiveParameter(1)); CHECK(sc.settings().preinfusionWait==30);
  }
  // ---- screen during an extraction
  { ScreenRig sc; Settings in={93,40,10,5,5}; in.profile=profileIndexOfSlot(0); sc.begin(in); sc.update(0); sc.showExtractionStarted(); sc.update(1);
    sc.showPreinfusion(100,0); calls.clear(); sc.update(2);
    CHECK(has("vol(100,1,12,1)")); CHECK(calls.size()==1);               // countdown 10.0 with the PRE tag (in tenths: 12), large digits (volume selected)
    sc.showPreinfusion(93,0); calls.clear(); sc.update(3); CHECK(calls.size()==1 && calls[0]=="vol(93,1,12,0)");   // number only
    sc.showPreinfusion(93,1); calls.clear(); sc.update(4); CHECK(calls.size()==1 && calls[0]=="dur(1,0,0,0)");   // elapsed time runs, no tag
    sc.showPreinfusionWait(0,5); calls.clear(); sc.update(5);
    CHECK(has("vol(0,1,9,1)") && has("dur(5,0,2,1)"));                    // PRE tag gone (whole volume field, in tenths: 9), WAIT tag appears
    sc.showPreinfusionWait(0,4); calls.clear(); sc.update(6); CHECK(calls.size()==1 && calls[0]=="dur(4,0,2,0)");
    sc.showExtractionProgress(124,9); calls.clear(); sc.update(7); CHECK(has("vol(124,1,9,0)") && has("dur(9,0,0,1)"));
  }
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0;
}
