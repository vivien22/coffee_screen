#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string>
typedef uint8_t byte;
#define PROGMEM
#define ARDUINO_STUB 1   // the tests on the PC (Display.cpp: F() is a plain pointer here)
#define HIGH 1
#define LOW 0
#define INPUT_PULLUP 2
#define OUTPUT 1
#define CHANGE 1
#define FALLING 2
#define HEX 16
#define A0 14
#define A1 15
#define A2 16
#define A3 17
#define A4 18
#define A5 19
#define A6 20
#define A7 21
// F("...") gives a string of the "flash" of the stub: its characters are scrambled (xor 0x80) and only pgm_read_byte() brings them back,
// as on the board where a plain read of a flash string gives the RAM at that address. A code that reads such a string with *p fails here.
const char *stubFlashString(const char *literal);
#define F(x) stubFlashString(x)
#define constrain(a,lo,hi) ((a)<(lo)?(lo):((a)>(hi)?(hi):(a)))
#define min(a,b) ((a)<(b)?(a):(b))
extern bool stubNoPsram;   // the ESP32 without its PSRAM
inline void *ps_malloc(size_t size) { return stubNoPsram ? nullptr : malloc(size); }
#define max(a,b) ((a)>(b)?(a):(b))
unsigned long millis(); unsigned long micros(); void delay(unsigned long);
void pinMode(uint8_t,uint8_t); void digitalWrite(uint8_t,uint8_t); int digitalRead(uint8_t);
void analogWrite(uint8_t pin, int value);   // keeps the value in stubPins and calls stubAnalogHook
void noInterrupts(); void interrupts();
extern void (*stubUnmaskedHook)();   // called by interrupts(), if set: an interrupt that came while they were masked runs then
struct SerialT {
  template<class T> void print(T){} template<class T,class U> void print(T,U){} template<class T> void println(T){} template<class T,class U> void println(T,U){} void begin(long){}
  // Text sent with print / println of a "const char *" is kept in out, and what a test puts in "in" is what read() gives (the serial console)
  // Integers printed with print are kept as decimal text (as on the board: the curve numbers go out one by one)
  std::string in, out;
  void print(const char *s) { out += s; }
  void print(char *s) { out += s; }   // a char buffer (the header of a curve line) is text too
  void print(int v) { out += std::to_string(v); }
  void print(unsigned int v) { out += std::to_string(v); }
  void print(long v) { out += std::to_string(v); }
  void print(unsigned long v) { out += std::to_string(v); }
  void println(const char *s) { out += s; out += "\n"; }
  // What the USB buffer takes. 0 = the host does not read any more (availableForWrite() then lets 10 ms pass). -1 = a slow reader:
  // one byte every 900 ms (slowByteAt: when the next one is taken), 10 ms passing at each call in between.
  int room = 1 << 20;
  unsigned long slowByteAt = 0;
  int availableForWrite();
  void write(const uint8_t *data, size_t size) { out.append((const char *)data, size); }
  void flush() {}
  int available() { return (int)in.size(); }
  int read() { if (in.empty()) return -1; const int c = (unsigned char)in[0]; in.erase(0, 1); return c; }
};
extern SerialT Serial;

// The pump dimmer behind src/hw/platform/I2cBus.h (its functions are in ArduinoStubs.cpp): the registers of a DimmerLink at 50 Hz. A
// read answers the register that was asked at the read before, as the real module does. Tests change the fields.
struct StubDimmer {
  bool present = true;        // false: nothing is acknowledged (hung, no power)
  bool mains = true;          // the mains is there: a reset calibrates
  bool calibrated = true;     // false: started before the mains, 0 Hz and a level that always reads 100
  bool garbage = false;       // every byte read is 255
  int readLess = 0;           // the level reads back this much less (49 for 50)
  unsigned failEvery = 0;     // one transaction out of this many is not acknowledged (0: none)
  unsigned transactions = 0, levelWrites = 0, resets = 0;
  uint8_t regs[256] = {0};
  uint8_t asked = 0, askedBefore = 0;
};
extern StubDimmer stubDimmer;
// The water level sensor of the tank on the same bus (I2C_ADDRESS_WATER_LEVEL): a measurement asked is what the next read gives. None by default.
struct StubWaterSensor {
  bool present = false;
  uint32_t micrometres = 150000;
  bool asked = false;         // a measurement was asked and not read yet
  unsigned transactions = 0, measurements = 0;
};
extern StubWaterSensor stubWaterSensor;
// The state of this stand-in (ArduinoStubs.cpp), driven by the tests
extern unsigned long stubNow;   // what millis() returns
extern unsigned long stubMillisStep;   // added to stubNow after each call of millis() (0: the clock only moves when the test moves it)
extern int stubPins[32];        // the level written to each pin by digitalWrite(), read by digitalRead()
extern void (*stubDigitalHook)(uint8_t pin, uint8_t level);   // called at each digitalWrite(), to check the order of the outputs
extern void (*stubAnalogHook)(uint8_t pin, int value);   // called by analogWrite(), if set (a test can look at the screen at that moment)
extern void (*stubDelayHook)(unsigned long);   // called by delay(), if set (a test can look at the screen meanwhile)
char* itoa(int,char*,int);
// (inline: the tests of the screen read hundreds of millions of bytes of the fonts and of the icons)
extern uint8_t stubFlash[4096];
inline uint8_t stubPgmReadByte(const void *address) {
  const uint8_t *p = (const uint8_t *)address;
  return (p >= stubFlash && p < stubFlash + sizeof(stubFlash)) ? (uint8_t)(*p ^ 0x80) : *p;
}
#define pgm_read_byte(p) stubPgmReadByte(p)
#define pgm_read_word(p) (*(p))
// The interrupt of a pin: attachInterrupt() keeps its routine, and a test raises it with stubInterrupt(pin) after it has set the level
// of the pin, as the board does at an edge (nothing is called for a pin without a routine)
void attachInterrupt(uint8_t pin, void (*routine)(), int mode);
void stubInterrupt(uint8_t pin);
#define digitalPinToInterrupt(x) x
