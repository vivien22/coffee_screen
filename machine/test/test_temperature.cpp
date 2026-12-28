// Temperature sensor: PT100 resistance -> degrees C (polynomial) against the exact Callendar-Van Dusen formula
#include <cmath>
#include "src/common/config/Config.h"
#include "src/hw/drivers/TemperatureSensor.h"
#include <SPI.h>
#include <cstdio>
#include <string>
#include "TestSupport.h"
#include "FakeMax31865.h"   // rtdRegister (15 bits of ratio, then the fault bit), answer(), fakeProbe
static double exactCelsius(double r){ const double A=3.9083e-3,B=-5.775e-7; return (-A+sqrt(A*A-4*B*(1-r/RNOMINAL)))/(2*B); }
static uint16_t registerAt(double celsius){
  const double A=3.9083e-3,B=-5.775e-7; const double r=RNOMINAL*(1+A*celsius+B*celsius*celsius);
  return (uint16_t)(((uint16_t)(r/RREF*32768.0+0.5))<<1);
}
// The chip that loses its configuration while its registers keep a value that looks good
static void configuration(){
  const uint8_t base=0xC1;                                        // bias, automatic conversion, 2 / 4 wires, 50 Hz
  for(uint32_t start : {1000u, 0xFFFFFFFFu-900u}){
    // the normal case: 4 bytes a reading and nothing written, also with a bit that clears itself seen set
    fakeProbe=FakeMax31865(); rtdRegister=registerAt(93); t=start; TemperatureSensor s(6); s.begin();
    CHECK(s.isValid() && fakeProbe.config==base && fakeProbe.writes==2);
    fakeProbe.bytes=0;
    for(int n=0;n<8;n++){ if(n==4) fakeProbe.config|=0x2E; t+=SENSOR_PERIOD_MS; s.update(t); CHECK(s.sinceReading(t)==0); }
    CHECK(fakeProbe.writes==2 && fakeProbe.bytes==8*4 && s.configsLost()==0);
    fakeProbe.config=base; fakeProbe.conversionMs=66;
    // each bit that is kept, once: the value is not used, the chip is set again in two writes, the next period gives a real one
    uint16_t lost=0;
    for(uint8_t bit : {0x80,0x40,0x10,0x01}){
      const double before=s.celsius(); const int writes=fakeProbe.writes;
      fakeProbe.config^=bit; fakeProbe.held=registerAt(60);         // frozen on another value: it would show if it were used
      const bool converts=(fakeProbe.config&0xC0)==0xC0; if(converts) rtdRegister=registerAt(60);
      t+=SENSOR_PERIOD_MS; s.update(t); lost++;
      CHECK(s.isValid() && s.celsius()==before && s.sinceReading(t)==SENSOR_PERIOD_MS && s.configsLost()==lost);
      CHECK(fakeProbe.writes==writes+2 && fakeProbe.lastWrites[0]==0x81 && fakeProbe.lastWrites[1]==0xC3 && fakeProbe.config==base);
      rtdRegister=registerAt(93);
      const int bytes=fakeProbe.bytes; t+=SENSOR_PERIOD_MS-1; s.update(t); CHECK(fakeProbe.bytes==bytes);   // not before a whole period
      t+=1; s.update(t); CHECK(s.isValid() && s.sinceReading(t)==0 && s.celsius()>92.8 && fakeProbe.writes==writes+2);
    }
    // the period counts from the moment it is set again, not from the `now` of a pass that has lasted: before the first conversion the
    // registers hold what they held (here nothing: it would be a fault)
    { const uint32_t now=(uint32_t)(t+SENSOR_PERIOD_MS); t=now+240; fakeProbe.config=0x81; s.update(now); lost++; CHECK(s.configsLost()==lost);
      fakeProbe.held=0; const uint32_t setAt=(uint32_t)t;
      t=(uint32_t)(now+SENSOR_PERIOD_MS); s.update(t); CHECK(s.isValid());
      t=(uint32_t)(setAt+SENSOR_PERIOD_MS); s.update(t); CHECK(s.isValid() && s.sinceReading(t)==0); }
    // for good: never a good reading, never a fault either, one try a period
    fakeProbe.deaf=true; fakeProbe.config=0x81; const uint32_t from=(uint32_t)t; const int writes=fakeProbe.writes;
    for(int n=0;n<40;n++){ t+=SENSOR_PERIOD_MS; s.update(t); }
    CHECK(s.isValid() && s.sinceReading(t)==(uint32_t)t-from && s.configsLost()==lost+40 && fakeProbe.writes==writes+80); lost+=40;
    // the least and the most of the command p start at the first good one
    char text[160]; s.takeDiagnosis(text,sizeof(text)); fakeProbe.deaf=false;
    t+=SENSOR_PERIOD_MS; s.update(t); CHECK(s.configsLost()==++lost);
    rtdRegister=registerAt(80); t+=SENSOR_PERIOD_MS; s.update(t); CHECK(s.isValid() && s.sinceReading(t)==0);
    s.takeDiagnosis(text,sizeof(text)); CHECK(std::string(text).find("PROBE ok | config 0xC1 test 0x00 | 1 readings, 0 faults (bits 0x00), 0 out of range | 80.0 to 80.0 C |")==0);
    // the diagnosis changes the configuration itself: nothing is seen of it
    for(int n=0;n<5;n++){ t+=SENSOR_PERIOD_MS; s.update(t); CHECK(s.sinceReading(t)==0); s.takeDiagnosis(text,sizeof(text)); }
    CHECK(s.configsLost()==lost && s.isValid());
  }
  // A reading that is wrong in itself is a fault for good, whatever the configuration: 0x00 = the chip restarted, with its registers at 0
  // (or a bus stuck low); 0xFF everywhere = a bus stuck high
  struct { uint8_t config; uint16_t rtd; } wrong[]={{base,0},{base,0xFFFE},{base,(uint16_t)(registerAt(93)|1)},{0x00,0},{0xFF,0xFFFF},{0x81,(uint16_t)(registerAt(93)|1)},{0x81,0xFFFE}};
  for(const auto &w : wrong){
    fakeProbe=FakeMax31865(); rtdRegister=registerAt(93); t=1000; TemperatureSensor s(6); s.begin(); CHECK(s.isValid());
    fakeProbe.config=w.config; fakeProbe.held=rtdRegister=w.rtd; fakeProbe.deaf=true;
    t+=SENSOR_PERIOD_MS; s.update(t); CHECK(!s.isValid() && s.configsLost()==0);
    fakeProbe.deaf=false; rtdRegister=registerAt(93); fakeProbe.config=base;
    for(int n=0;n<8;n++){ t+=SENSOR_PERIOD_MS; s.update(t); CHECK(!s.isValid()); }
  }
  // At the start: no temperature until the first good one, and no fault kept
  fakeProbe=FakeMax31865(); rtdRegister=fakeProbe.held=registerAt(93); fakeProbe.config=0x81; fakeProbe.deaf=true; t=1000; TemperatureSensor s(6); s.begin();
  CHECK(!s.isValid() && s.sinceReading(t)==0);
  fakeProbe.deaf=false; t+=SENSOR_PERIOD_MS; s.update(t); t+=SENSOR_PERIOD_MS; s.update(t); CHECK(s.isValid());
  fakeProbe=FakeMax31865();
}
int main(){
  SPI.hook=answer;
  double worst=0;
  for(int celsius=1;celsius<=199;celsius++){
    const double A=3.9083e-3,B=-5.775e-7; double r=RNOMINAL*(1+A*celsius+B*celsius*celsius);
    uint16_t code=(uint16_t)(r/RREF*32768.0+0.5); rtdRegister=(uint16_t)(code<<1);
    TemperatureSensor s(6); t=0; s.begin();                       // first sample: not filtered
    CHECK(s.isValid());
    double exact=exactCelsius(code*RREF/32768.0);                // the exact formula on the same reading
    double e=fabs(s.celsius()-exact); if(e>worst) worst=e;
  }
  printf("worst error against the exact formula: %.4f C\n",worst);
  CHECK(worst<0.03);
  // out of range and sensor fault: not valid
  { rtdRegister=0; TemperatureSensor s(6); s.begin(); CHECK(!s.isValid()); }                      // 0 ohm
  { rtdRegister=(uint16_t)(32767u<<1); TemperatureSensor s(6); s.begin(); CHECK(!s.isValid()); }   // 428 ohm: far above 199 C
  { rtdRegister=(uint16_t)((8000u<<1)|1); TemperatureSensor s(6); s.begin(); CHECK(!s.isValid()); } // fault bit
  // ONE faulty reading makes the sensor invalid, and the good readings that follow do not bring it back (until the reboot)
  {
    const double A=3.9083e-3,B=-5.775e-7; const double r=RNOMINAL*(1+A*93+B*93*93);
    const uint16_t good=(uint16_t)(((uint16_t)(r/RREF*32768.0+0.5))<<1);
    const uint16_t faultBit=(uint16_t)((8000u<<1)|1), tooHot=(uint16_t)(32767u<<1);
    for(int kind=0;kind<2;kind++){                                 // 0: fault bit, 1: implausible value
      rtdRegister=good; TemperatureSensor s(6); t=0; s.begin(); CHECK(s.isValid());
      rtdRegister = kind==0 ? faultBit : tooHot; t+=SENSOR_PERIOD_MS; s.update(t); CHECK(!s.isValid());
      rtdRegister=good; for(int n=0;n<20;n++){ t+=SENSOR_PERIOD_MS; s.update(t); CHECK(!s.isValid()); }
    }
    // a faulty first reading as well; a new object (a reboot) starts afresh
    { rtdRegister=faultBit; TemperatureSensor s(6); t=0; s.begin(); rtdRegister=good; t+=SENSOR_PERIOD_MS; s.update(t); CHECK(!s.isValid()); }
    { TemperatureSensor s(6); t=0; s.begin(); CHECK(s.isValid()); }
  }
  // The diagnosis of the command p: what came since the last one
  {
    const double A=3.9083e-3,B=-5.775e-7; const double r=RNOMINAL*(1+A*93+B*93*93);
    const uint16_t good=(uint16_t)(((uint16_t)(r/RREF*32768.0+0.5))<<1);
    rtdRegister=good; TemperatureSensor s(6); t=0; s.begin();
    rtdRegister=(uint16_t)((8000u<<1)|1); t+=SENSOR_PERIOD_MS; s.update(t);
    rtdRegister=0; t+=SENSOR_PERIOD_MS; s.update(t);
    char text[120]; s.takeDiagnosis(text,sizeof(text)); printf("%s\n",text);
    CHECK(std::string(text)=="PROBE ERR | config 0xC1 test 0x00 | 3 readings, 1 faults (bits 0x00), 1 out of range | 93.0 to 93.0 C | last rtd 0x0000");
    s.takeDiagnosis(text,sizeof(text));
    CHECK(std::string(text)=="PROBE ERR | config 0xC1 test 0x00 | 0 readings, 0 faults (bits 0x00), 0 out of range | last rtd 0x0000");
  }
  // The diagnosis restarts the conversion: the register is not read before a whole period has passed since, not even later in the same
  // pass, whose `now` is older than the diagnosis. What it holds meanwhile is not a measurement: one bad reading would latch "ERR".
  // (also across the wrap of millis())
  for(uint32_t start : {1000u, 0xFFFFFFFFu-3u}){
    const double A=3.9083e-3,B=-5.775e-7; const double r=RNOMINAL*(1+A*93+B*93*93);
    const uint16_t good=(uint16_t)(((uint16_t)(r/RREF*32768.0+0.5))<<1);
    rtdRegister=good; TemperatureSensor s(6); t=(uint32_t)(start-SENSOR_PERIOD_MS); s.begin(); CHECK(s.isValid());
    const uint32_t now=start;                                      // a reading is due in this pass
    t=(uint32_t)(now+5); char text[160]; s.takeDiagnosis(text,sizeof(text));
    const uint32_t restartedAt=(uint32_t)t;
    rtdRegister=0;                                                 // the conversion is not over
    s.update(now); CHECK(s.isValid());
    s.update((uint32_t)(restartedAt+SENSOR_PERIOD_MS-1)); CHECK(s.isValid());
    rtdRegister=(uint16_t)(32767u<<1); s.update((uint32_t)(restartedAt+SENSOR_PERIOD_MS)); CHECK(!s.isValid());   // then it is read again
  }
  // The readings out of range are kept: the first ones since the start, whatever the diagnoses taken meanwhile
  {
    char line[160]; char text[160];
    const double A=3.9083e-3,B=-5.775e-7; const double r=RNOMINAL*(1+A*93+B*93*93);
    const uint16_t good=(uint16_t)(((uint16_t)(r/RREF*32768.0+0.5))<<1);
    rtdRegister=good; TemperatureSensor s(6); t=0; s.begin();
    CHECK(!s.outOfRangeLine(0,line,sizeof(line)));
    rtdRegister=0; t=12000; s.update(t);
    rtdRegister=(uint16_t)(32767u<<1); t=15000; s.update(t);
    s.takeDiagnosis(text,sizeof(text));                             // does not erase them
    CHECK(s.outOfRangeLine(0,line,sizeof(line))); printf("%s\n",line);
    CHECK(std::string(line)=="PROBE out 1/2 | 12 s | rtd 0x0000 | 0.0 ohm | -245.0 C");
    CHECK(s.outOfRangeLine(1,line,sizeof(line))); printf("%s\n",line);
    CHECK(std::string(line).find("PROBE out 2/2 | 15 s | rtd 0xFFFE | 428.0 ohm | ")==0);
    CHECK(!s.outOfRangeLine(2,line,sizeof(line)));
    rtdRegister=0; for(int n=0;n<20;n++){ t+=SENSOR_PERIOD_MS; s.update(t); }
    int kept=0; while(s.outOfRangeLine((uint8_t)kept,line,sizeof(line))) kept++;
    CHECK(kept==TemperatureSensor::OUT_OF_RANGE_KEPT);
    CHECK(s.outOfRangeLine(0,line,sizeof(line)) && std::string(line).find("PROBE out 1/22 | 12 s |")==0);
  }
  // How old the last good reading is, also across the wrap of millis() and after a silence longer than it
  for(uint32_t start : {1000u, 0xFFFFFFFFu-600u}){
    const double A=3.9083e-3,B=-5.775e-7; const double r=RNOMINAL*(1+A*93+B*93*93);
    const uint16_t good=(uint16_t)(((uint16_t)(r/RREF*32768.0+0.5))<<1);
    TemperatureSensor s(6); CHECK(s.sinceReading(start)==0 && s.sinceReading(start+5000)==0);   // never read
    rtdRegister=good; t=start; s.begin(); CHECK(s.sinceReading(start)==0 && s.sinceReading(start+1100)==1100 && s.isValid());
    t=(uint32_t)(start+300); s.update(t); CHECK(s.sinceReading(t)==0);
    t=(uint32_t)(start+1200); CHECK(s.takeLongestGap()==900);                         // the one going on
    s.update(t); CHECK(s.sinceReading(t)==0 && s.takeLongestGap()==900);              // the same, once it is over
    CHECK(s.takeLongestGap()==0);
    for(int n=0;n<4;n++){ t=(uint32_t)(t+SENSOR_PERIOD_MS); s.update(t); } CHECK(s.takeLongestGap()==SENSOR_PERIOD_MS);
    // asked in every pass (every 10 min here) for 100 days without a reading: it never looks recent again
    uint32_t now=t; bool old=true;
    for(uint32_t i=0;i<100u*24u*6u;i++){ now+=600000u; old=old && s.sinceReading(now)>=600000u; }
    CHECK(old && s.isValid());
    s.update(now); CHECK(s.sinceReading(now)==0);
    // a faulty reading is not a good one: the age goes on, the fault is latched
    rtdRegister=0; now+=SENSOR_PERIOD_MS; s.update(now); CHECK(s.sinceReading(now)==SENSOR_PERIOD_MS && !s.isValid());
  }
  configuration();
  printf(fails?"%d FAIL\n":"ALL OK\n",fails); return fails!=0;
}
