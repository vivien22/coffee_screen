// MachineRig: the whole machine (app/CoffeeMachine) for the tests, with a screen that only logs what is drawn (calls), the probe it reads
// and the helpers the bodies of the tests call. Shared by the test_machine*.cpp: a program includes it once, it
// DEFINES the drawing functions of display/Display.h.
#pragma once
#include <algorithm>
#include <functional>
#include <memory>
#include <vector>
#include <string>
#include <cstring>
#include "src/app/CoffeeMachine.h"
#include "src/common/config/Config.h"
#include <cstdio>
#include "EEPROM.h"
#include "settings_test.h"
#include "src/core/storage/SettingsStore.h"
#include "src/core/storage/BootLog.h"
#include "src/hw/platform/ConsoleOut.h"
#include <SPI.h>
#include "src/common/model/ShotProfile.h"
#include "src/core/volume/LossCalibration.h"
#include "src/core/storage/JournalFormat.h"
#include "src/core/control/JournalLines.h"
#include "src/hw/platform/Platform.h"   // PressureWindow (the stub queue of the pressure transducer)
#include "CurveFlags.h"
#include "TestSupport.h"
#include "ScreenRig.h"   // the screen alone, with the editor of the machine
// What the helpers below reach inside the classes (their test accesses): the bodies of the tests call the helpers, never these
#include "MachineTestAccess.h"
#include "ScreenControllerTestAccess.h"
#include "HeaterControllerTestAccess.h"
#include "BoilerControlTestAccess.h"
#include "src/hw/platform/Perf.h"
static const unsigned long RESULT_MS = EXTRACTION_RESULT_DISPLAY_MS;   // how long the values of an extraction stay on the screen (Config.h)
// The MAX31865 answers the RTD register: the probe is at 93 degrees (PT100, Callendar-Van Dusen) unless a test sets another one
#include "FakeMax31865.h"   // rtdRegister, answer(), fakeProbe
static void probeAt(double celsius){
  const double A=3.9083e-3,B=-5.775e-7; const double r=RNOMINAL*(1+A*celsius+B*celsius*celsius);
  rtdRegister=(uint16_t)(((uint16_t)(r/RREF*32768.0+0.5))<<1);
}
static unsigned long welcomeAt=0, welcomeEnd=0;   // the clock when the welcome picture starts and ends
std::vector<std::string> calls;
static void L(const char*f,double a=0,int b=0,int c=0,int d=0){char s[80];snprintf(s,80,"%s(%g,%d,%d,%d)",f,a,b,c,d);calls.push_back(s);}
void beginDisplay(){} void showDisplay(){} void setBacklight(uint8_t v){L("backlight",v);} void beginWelcome(){L("welcome"); welcomeAt=t;} void endWelcome(){L("endwelcome"); welcomeEnd=t;} void drawIcons(bool){L("icons");}
void drawTemperature(double v,TextSize s){L("temp",v,s);} void drawVolume(uint16_t v,TextSize s,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("vol",v,s,g,r);}
void drawDuration(uint16_t v,TextSize s,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("dur",v,s,g,r);}
void clearTemperature(){} void clearVolume(){} void clearDuration(){} void setTextBrightness(uint8_t){} void forgetField(uint8_t){} void repaintField(uint8_t){} void drawHeaterIndicator(bool,bool){} void drawPhaseTag(PhaseTag g,bool v){L("tag",0,g,v);} void drawDrop(bool v,DropInside i,uint8_t n,bool){L("drop",0,v,i,n);} uint8_t dropWaterRows(uint8_t p){return p;} void drawTopName(const char*n,bool,bool alert){ calls.push_back("topName("+std::string(n)+(alert?",1)":",0)")); }   void drawTemperatureError(){L("temperr");}
void drawFlowLimit(uint16_t,bool){} void drawPressureLimit(uint16_t,bool){} void drawSteamIcon(){L("steamicon");} static bool arcOnScreen=false; static int arcsErased=0; static bool arcSlices[ARC_SEGMENTS];
bool arcDotCovers(uint8_t,uint8_t){ return false; }
void drawArc(const ArcLook*looks,uint8_t,uint8_t){ for(int i=0;i<ARC_SEGMENTS;i++) if(looks[i]!=ARC_KEEP) arcSlices[i]=looks[i]!=ARC_OFF; arcOnScreen=false; for(bool slice:arcSlices) arcOnScreen|=slice; }
static ScaleWord wordOnScreen=WORD_NONE;   // the word of the scale of a coffee
// The scale of a coffee is on the ring, a part of it at least, and nothing else is: it has the lower half only, any arc starts from 12 o'clock
static bool scaleOnScreen(){ int inside=0; for(int i=0;i<ARC_SEGMENTS;i++) if(arcSlices[i]){ if(i<ARC_SEGMENTS/4 || i>=ARC_SEGMENTS*3/4) return false; inside++; } return inside>0; }
 void eraseArc(){arcOnScreen=false; memset(arcSlices,0,sizeof(arcSlices)); arcsErased++;} static void nothingOnRing(){wordOnScreen=WORD_NONE; arcOnScreen=false; memset(arcSlices,0,sizeof(arcSlices));}   // (whatever covers the whole screen)
void clearScreen(){nothingOnRing(); L("clearscreen");} void showStandbyPicture(){nothingOnRing(); L("standbypic");} void drawSteamTemperature(double v,bool e){L("steam",v,e);}
void drawSteps(uint8_t n,uint8_t of,PhaseTag g,bool r){L("steps",n,of,g,r);}
void drawUtilityWater(uint16_t v,PhaseTag g,bool r,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("water",v,0,g,r);} void drawUtilityTag(PhaseTag g,bool v){L("tag",0,g,v);}
void drawUtilityTime(uint16_t v,uint8_t p){if(p==DISPLAY_ROLL_DONE)L("time",v);}
// "Off" / "Auto" are logged as the volume 0 / 1 with the tag PRE: the volume shows it as before
void drawPreinfusionSetting(uint16_t v,bool r){drawVolume(v,TEXT_SIZE_LARGE,PHASE_TAG_PREINFUSION,r,DISPLAY_ROLL_DONE);}
// The short name of a profile is logged as "name"
void drawProfileName(const char*n,bool){calls.push_back(std::string("name(")+n+")");}
void drawProfileTitle(){calls.push_back("profileTitle");}
void drawProfileDots(uint8_t,uint8_t){} void drawProfileNumber(int16_t,uint8_t,uint8_t,int8_t,uint8_t){}
// The graph of the result is logged with its samples, those its width stands for and the last pressure (tenths of bar), then the highest
// setpoint of the pressure when there is one
static unsigned long graphMs=0;  // how long a graph takes (0: no time, as the rest of the screen)
static int graphsOverArc=0;   // graphs drawn while an arc was on the ring (not the scale of a coffee: it stays there from one past coffee to the next)
static int graphKept=0;       // the samples the last drawing left as they were on the screen (0: a whole graph)
// The graph of the extraction that runs is logged as "live", with the part of it that is drawn: a sample more, or some columns
static bool liveTop=false;   // the top of the screen is the one of a graph in live
static void logLive(const PressureCurve&c,int first,int end){char s[64]; snprintf(s,sizeof s,"live(%d,%d) %d..%d",c.count,c.total,first,end); calls.push_back(s);}
void drawLiveTop(){liveTop=true; calls.push_back("livetop");} void eraseLiveRow(){liveTop=false; calls.push_back("liverow gone");}
void drawLivePressure(float b,bool v){char s[32];snprintf(s,sizeof s,"lpres(%.1f,%d)",b,v);calls.push_back(s);}
void drawLiveTemperature(double c,bool e){char s[32];snprintf(s,sizeof s,"ltemp(%.0f,%d)",c,e);calls.push_back(s);}
void drawPressureGraphColumns(const PressureCurve&c,int16_t first,int16_t end){logLive(c,first,end);}
void eraseUnderGraph(){} void drawPressureGraphFrame(){} void drawPressureGraph(const PressureCurve&c,bool,uint16_t drawn){if(liveTop){logLive(c,-1,-1); return;} graphKept=drawn; if(arcOnScreen && !scaleOnScreen())graphsOverArc++; stubNow+=graphMs; char s[64];
  int top=0; for(int i=0;c.setpoints && i<c.count;i++) top=max(top,(int)c.setpoints[i]);
  if(top) snprintf(s,sizeof s,"graph(%d,%d,%d) asked(%d)",c.count,c.total,c.tenths[c.count-1],top); else snprintf(s,sizeof s,"graph(%d,%d,%d)",c.count,c.total,c.tenths[c.count-1]);
  calls.push_back(s);}
// The two lines over the graph of a past coffee
void drawScaleWord(ScaleWord w,bool v){ if(v||w==wordOnScreen) wordOnScreen=v?w:WORD_NONE; L("word",w,v); }
void drawPastCoffeeLines(uint8_t n,const char*p){char s[48];snprintf(s,sizeof s,"past(#%u %s)",n,p?p:"-");calls.push_back(s);}
void drawTemperatureTop(){calls.push_back("temptop");}
void drawSteamPressure(float b,bool v){char s[40];snprintf(s,sizeof s,"spres(%.1f,%d)",b,v);calls.push_back(s);}

#define PUMPON (pins[PIN_PUMP_RELAY]==1)
#define HEATERON (pins[PIN_HEATER_RELAY]==1)   // the relay of the heater, as PUMPON: the pins are those of the machine that ran last
static bool has(const char*s){ for(auto&c:calls) if(c==s) return true; return false; }
static void step(CoffeeMachine&m,unsigned long dt){ t+=dt; m.update(); }
// What the console said, without the samples of the extraction (console/ConsoleEvents.h: test_machine_samples.cpp looks at them)
static std::string said(){
  std::string kept;
  for(size_t at=0; at<Serial.out.size();){
    const size_t nl=Serial.out.find('\n',at), next=nl==std::string::npos ? Serial.out.size() : nl+1;
    if(Serial.out.compare(at,2,"S ")!=0) kept+=Serial.out.substr(at,next-at);
    at=next;
  }
  return kept;
}
// ---- How the tests reach the machine. The bodies of the tests call these helpers only: a helper decides HOW a value is read or an
// action made (a pin, the snapshot, the console, the public interface of a module, or the test access of a class, test/stubs/*TestAccess.h).
// When a module moves to another class, or a value becomes visible from outside, only its helper changes, not the tests.
//
// The control and its modules, one helper each. The tests use the public interface of the module returned, at this very moment: the
// snapshot of the machine is the state at the end of the last pass, not after the request a test has just made.
// So a test reads m.snapshot() where nothing touched the machine since the end of its last pass, and the module (or the mode: isSteaming(m)...)
// wherever something did (a gesture, a request, a value set by hand): there the snapshot would be the old one.
static MachineControl &controlOf(CoffeeMachine&m){ return CoffeeMachineTestAccess::control(m); }   // what decides: the requests, the snapshot, the state of its own
static FlowSensor &flowOf(CoffeeMachine&m){ return mockFlowSensorOf(m); }   // hardware, as pins[]: the mock sensor that lies in this machine (test/mock/FlowSensor.h)
static TemperatureSensor &probeOf(CoffeeMachine&m){ return MachineControlTestAccess::probe(controlOf(m)); }
static HeaterController &heaterOf(CoffeeMachine&m){ return MachineControlTestAccess::heater(controlOf(m)); }
static CupCounter &cupOf(CoffeeMachine&m){ return MachineControlTestAccess::cup(controlOf(m)); }
static ExtractionController &extractionOf(CoffeeMachine&m){ return MachineControlTestAccess::extraction(controlOf(m)); }
static PressureSensor &pressureOf(CoffeeMachine&m){ return MachineControlTestAccess::pressure(controlOf(m)); }
static ShotLearning &learningOf(CoffeeMachine&m){ return MachineControlTestAccess::learning(controlOf(m)); }
static ExtractionJournal &journalOf(CoffeeMachine&m){ return MachineControlTestAccess::journal(controlOf(m)); }
static PressureCalibration &calibrationOf(CoffeeMachine&m){ return MachineControlTestAccess::calibration(controlOf(m)); }
static MachineModes &modesOf(CoffeeMachine&m){ return MachineControlTestAccess::modes(controlOf(m)); }
static StorageScheduler &storageOf(CoffeeMachine&m){ return MachineControlTestAccess::storage(controlOf(m)); }
// The console: a line handled now (commandsOf(m).handle...Line()), and whether a journal is being sent
static SerialConsole &consoleOf(CoffeeMachine&m){ return CoffeeMachineTestAccess::console(m); }
static ConsoleCommands &commandsOf(CoffeeMachine&m){ return CoffeeMachineTestAccess::commands(m); }
// The user's side and its parts (also of a UserInterface alone: requestOrder())
static UserInterface &uiOf(CoffeeMachine&m){ return CoffeeMachineTestAccess::ui(m); }
static ParameterEditor &editorOf(UserInterface&ui){ return UserInterfaceTestAccess::editor(ui); }
static ScreenController &screenOf(UserInterface&ui){ return UserInterfaceTestAccess::screen(ui); }
static ScreenController &screenOf(CoffeeMachine&m){ return screenOf(uiOf(m)); }
static UserInput &inputOf(UserInterface&ui){ return UserInterfaceTestAccess::input(ui); }
static UserInput &inputOf(CoffeeMachine&m){ return inputOf(uiOf(m)); }
static ParameterPanel &panelOf(UserInterface&ui){ return UserInterfaceTestAccess::panel(ui); }
// Every access of the tests to the settings and to the modes of the machine goes through these helpers: when they move to another
// class, only the helpers change, not the tests.
static ParameterEditor &editor(CoffeeMachine&m){ return editorOf(uiOf(m)); }
static const Settings &settings(CoffeeMachine&m){ return editor(m).settings(); }   // the draft: what the user sees and edits
// A value of the draft changed by hand (not the user's way: the turns are bounded and go through the menu): the draft is replaced by
// itself with that value, as the application replaces it by the settings of the phone
template<class T,class V> static void setDraft(CoffeeMachine&m,T Settings::*field,V value){ Settings s=settings(m); s.*field=(T)value; editor(m).replace(s); }
static const Settings &inForce(CoffeeMachine&m){ return controlOf(m).settings(); }              // the settings validated, which the control uses
static Settings &mutableInForce(CoffeeMachine&m){ return MachineControlTestAccess::settings(controlOf(m)); }   // to change one as the control does
static ActiveParameter activeParameter(CoffeeMachine&m){ return editor(m).active(); }
static bool adjustParameter(CoffeeMachine&m,int16_t delta){ return panelOf(uiOf(m)).adjustActiveParameter(delta); }
static void selectNextParameter(CoffeeMachine&m){ panelOf(uiOf(m)).selectNextParameter(); }
// The gestures of the user, one place to change when they move: they go through the interface, which judges them on the snapshot of the
// last pass. The tests make them between two passes, often right after a change made by hand: the snapshot is taken again first, as the
// pass in between would have done.
static void look(CoffeeMachine&m){ controlOf(m).takeSnapshot(t); }
// (on a UserInterface alone: what the gesture does, on the snapshot the test gave it)
static void pressStart(UserInterface&ui){ UserInterfaceTestAccess::handleStartButton(ui); }
static void pushSelect(UserInterface&ui,PushEvent e){ UserInterfaceTestAccess::handlePush(ui,e); }
static void turnActive(UserInterface&ui,int16_t delta){ UserInterfaceTestAccess::adjustActiveParameter(ui,delta); }
static void toggleSettings(UserInterface&ui){ UserInterfaceTestAccess::toggleSettingsMode(ui); }
static void leaveSettings(UserInterface&ui){ UserInterfaceTestAccess::leaveSettingsMode(ui); }
static void toggleEdit(UserInterface&ui){ UserInterfaceTestAccess::toggleEdit(ui); }
static void navigate(UserInterface&ui,int16_t steps){ UserInterfaceTestAccess::navigateSettings(ui,steps); }
static void pressStart(CoffeeMachine&m){ look(m); pressStart(uiOf(m)); }
static void pushSelect(CoffeeMachine&m,PushEvent e){ look(m); pushSelect(uiOf(m),e); }
static void turnActive(CoffeeMachine&m,int16_t delta){ look(m); turnActive(uiOf(m),delta); }
static void toggleSettings(CoffeeMachine&m){ look(m); toggleSettings(uiOf(m)); }
static void toggleEdit(CoffeeMachine&m){ look(m); toggleEdit(uiOf(m)); }
static void navigate(CoffeeMachine&m,int16_t steps){ look(m); navigate(uiOf(m),steps); }
static void saveDraft(CoffeeMachine&m){ uiOf(m).validateDraft(); }   // what was changed by hand in the draft is validated
static bool inSettingsMode(CoffeeMachine&m){ return inputOf(m).settingsMode(); }
static bool editingParameter(CoffeeMachine&m){ return inputOf(m).editing(); }
static uint32_t lastActionAt(UserInterface&ui){ return UserInterfaceTestAccess::lastActionAt(ui); }
// The modes: as they are now, and forced by a test that wants one without the minutes or the switch that lead to it
static bool isSteaming(CoffeeMachine&m){ return modesOf(m).steaming(); }
static bool isStandby(CoffeeMachine&m){ return modesOf(m).standby(); }
static void forceSteaming(CoffeeMachine&m,bool on){ MachineModesTestAccess::setSteaming(modesOf(m),on); }
static void forceStandby(CoffeeMachine&m){ MachineModesTestAccess::setStandby(modesOf(m)); }
static uint32_t standbySince(CoffeeMachine&m){ return MachineModesTestAccess::standbySince(modesOf(m)); }
// The end of the standby, and the screen that follows it at once (it does in section 4 of the pass, from the snapshot)
static void wake(CoffeeMachine&m){ controlOf(m).wake(); controlOf(m).takeSnapshot(t); uiOf(m).followMachine(); }
static bool cooldownRunning(CoffeeMachine&m){ return modesOf(m).cooldown(); }
static CooldownEnd cooldownEnd(CoffeeMachine&m){ return MachineModesTestAccess::cooldown(modesOf(m)).end(); }   // how the last one ended
static bool resultShown(CoffeeMachine&m){ return UserInterfaceTestAccess::feed(uiOf(m)).resultShown(); }   // the values of the last extraction are kept on the screen (ui/ScreenFeed)
// What the control holds, and its private steps (why each: MachineControlTestAccess)
static bool valveHeldByHand(CoffeeMachine&m){ return MachineControlTestAccess::manualValve(controlOf(m)); }
static bool calOffered(CoffeeMachine&m){ return MachineControlTestAccess::calOffered(controlOf(m)); }
static uint8_t scaleBatteryHeld(CoffeeMachine&m){ return MachineControlTestAccess::scaleBattery(controlOf(m)); }
static bool scaleBatteryKnown(CoffeeMachine&m){ return MachineControlTestAccess::scaleBatteryKnown(controlOf(m)); }
static bool busy(CoffeeMachine&m){ return MachineControlTestAccess::busy(controlOf(m)); }
static void startExtraction(CoffeeMachine&m,uint32_t pressTime){ MachineControlTestAccess::startExtraction(controlOf(m),pressTime); }
static void startFlush(CoffeeMachine&m){ MachineControlTestAccess::startFlush(controlOf(m)); }
static void startWarm(CoffeeMachine&m){ MachineControlTestAccess::startWarm(controlOf(m)); }
// Inside the modules of the control (why each: their test accesses)
static float barLossHeld(CoffeeMachine&m){ return ShotLearningTestAccess::barLoss(learningOf(m)); }
static void setStopDelayPending(CoffeeMachine&m){ ShotLearningTestAccess::setStopDelayPending(learningOf(m)); }
static void setScaleStopDelayPending(CoffeeMachine&m){ ShotLearningTestAccess::setScaleStopDelayPending(learningOf(m)); }
static uint32_t &settingsChangedAt(CoffeeMachine&m){ return StorageSchedulerTestAccess::settingsChangedAt(storageOf(m)); }
static uint32_t pumpControlAt(CoffeeMachine&m){ return PumpControllerTestAccess::controlAt(ExtractionControllerTestAccess::pump(extractionOf(m))); }
static bool pumpRegulated(CoffeeMachine&m){ return ExtractionControllerTestAccess::pumpRegulated(extractionOf(m)); }
static ScaleVolume &scaleVolumeOf(CoffeeMachine&m){ return CupCounterTestAccess::scaleVolume(cupOf(m)); }
static float heaterSetpoint(CoffeeMachine&m){ return heaterOf(m).setpoint(); }
static float heaterModelFlow(CoffeeMachine&m){ return modelFlow(HeaterControllerTestAccess::model(heaterOf(m))); }   // the flow the model of the boiler was given
static float heaterModelWater(CoffeeMachine&m){ return waterMl(HeaterControllerTestAccess::model(heaterOf(m))); }   // the ml it counted
// The settings are written SETTINGS_SAVE_DELAY_MS after the last change, when nothing is going on: let that time pass
// Validates the parameter and selects the next one, in one call: the tests use it to reach a parameter or to check the validation.
// The machine has no such gesture (a turn navigates, the select button edits).
static void nextParam(CoffeeMachine&m){
  if(extractionOf(m).isActive()||extractionOf(m).hasNoWaterError()) return;
  if(!UserInterfaceTestAccess::validateParameter(uiOf(m))) return;
  selectNextParameter(m);
}
static void settle(CoffeeMachine&m){ step(m,SETTINGS_SAVE_DELAY_MS+10); for(int i=0;i<5;i++) step(m,20); }
static void waitSettle(CoffeeMachine&m){ for(int i=0;i<(int)(STOP_SETTLE_MS/100)+5;i++){ t+=100; m.update(); } }
extern PressureWindow stubPressureWindows[16]; extern int stubPressureCount;
static void pressureWindows(CoffeeMachine&m,float bar,int n){
  const float ratio=PRESSURE_ZERO_RATIO+bar*PRESSURE_SPAN_RATIO/PRESSURE_FULL_SCALE_BAR;
  stubPressureCount=n; for(int i=0;i<n;i++){ stubPressureWindows[i].count=PRESSURE_WINDOW_SAMPLES; stubPressureWindows[i].sum=(uint32_t)(ratio*16384.0f*PRESSURE_WINDOW_SAMPLES); }
  t+=20; m.update();
}
static void encSet(int ga,int gb){ pins[PIN_ENCODER_GA]=ga; pins[PIN_ENCODER_GB]=gb; stubInterrupt(PIN_ENCODER_GA); }
