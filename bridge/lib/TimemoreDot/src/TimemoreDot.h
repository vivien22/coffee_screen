/*
  TimemoreDot: a Bluetooth LE client for the Timemore Dot (TES017) scale, for the ESP32 (Arduino framework, NimBLE-Arduino 1.4.x).

  It looks for the scale, connects, secures the link (the Dot only streams once the link is encrypted), subscribes to the weight
  notifications, puts the scale in grams (again if the unit is changed on the scale: no sample is given meanwhile), and reconnects by itself when
  the link is lost. The values are the latest ones received:

      TimemoreDot dot;
      void setup() { Serial.begin(115200); dot.setLog(&Serial); dot.begin(); }
      void loop() {
        dot.update();                              // call it often: it runs the connection
        TimemoreDot::Reading r;
        if (dot.takeReading(r)) Serial.println(r.grams);   // true once for each new sample
      }

  Everything the scale reports (weight, flow rate, timer, battery) is available, and the commands (tare, timer, power off) are
  sent with tare(), startTimer()... The wire protocol is in TimemoreDotProtocol.h.

  Threads: the notifications arrive in the Bluetooth task. The readings are copied under a lock (reading(), takeReading()), so
  the loop can read them at any time. The optional callback (onReading) runs in the Bluetooth task: keep it short, do not block.
  update() blocks while it connects (up to a few seconds): call it from the loop, not from a time critical task.
*/

#pragma once
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <string>
#include "TimemoreDotProtocol.h"

class TimemoreDot {
  public:
    enum State : uint8_t {
      STATE_IDLE,         // begin() was not called (or end() was)
      STATE_SCANNING,     // looking for the scale (it must be switched on)
      STATE_CONNECTING,   // found: connecting, securing the link, subscribing, configuring (update() is blocked meanwhile)
      STATE_CONNECTED,    // the readings flow
      STATE_RETRY_WAIT    // the link was lost or the connection failed: a short pause, then the scan starts again
    };

    // One sample of the scale
    struct Reading {
      float grams = 0.0f;
      float gramsPerSecond = 0.0f;   // flow rate (the library puts the scale in grams)
      uint16_t timerSeconds = 0;     // the timer of the scale
      uint8_t flags = 0;             // byte 8 of the report, never with its overload bit (such a sample is dropped)
      uint32_t timestampMs = 0;      // millis() when it was received
      uint32_t sequence = 0;         // 1 for the first sample of the session, +1 for each one: tells a new sample
    };

    typedef void (*ReadingCallback)(const Reading &reading, void *context);

    TimemoreDot();
    ~TimemoreDot();

    // Where the messages of the library go (state changes, errors), e.g. &Serial. None by default.
    void setLog(Print *log) { log_ = log; }

    // Logs each Bluetooth device that is seen while scanning (address, name, signal, FFF0 service), once each: to find out what the
    // scale advertises. Needs setLog(). The messages come from the Bluetooth task.
    void setScanLog(bool on) { scanLog_ = on; seenCount_ = 0; }

    // Called for each sample, in the Bluetooth task (see above).
    void onReading(ReadingCallback callback, void *context = nullptr) { callback_ = callback; callbackContext_ = context; }

    // Starts the Bluetooth stack and the search for the scale. With an address ("aa:bb:cc:dd:ee:ff") only that scale is used,
    // whatever it advertises (useful when it advertises no name); without, the first Dot that advertises itself is used.
    void begin(const char *address = nullptr);

    // Disconnects and stops the search. begin() starts it again.
    void end();

    // Runs the connection: call it on every pass of loop().
    void update();

    // Forgets the pairing keys that the ESP32 keeps (use it if the connection keeps failing after the scale was reset).
    void forgetBonds();

    // How many advertisements the scan has received since begin(): 0 for a long time means the radio or the scan does not work
    uint32_t advertisementsSeen() const { return advertisements_; }

    bool isConnected() const { return state_ == STATE_CONNECTED; }
    State state() const { return state_; }
    static const char *stateName(State state);

    // The latest sample (a copy). sequence == 0: nothing received yet in this session.
    Reading reading() const;

    // True once for each new sample (and fills reading); false if there is none since the last call.
    bool takeReading(Reading &reading);

    // Battery in percent, -1 while unknown (the scale reports it a few times; requestBattery() asks for it).
    int batteryPercent() const { return battery_; }

    // The commands. False if the scale is not connected or the write failed.
    bool tare();
    bool startTimer();
    bool stopTimer();
    bool resetTimer();
    bool requestBattery();
    bool powerOff();   // switches the scale off: it disconnects, and has to be switched on by hand

    // The address of the scale that is used (empty before it was found)
    std::string deviceAddress() const { return found_ ? target_.toString() : forcedAddress_; }

  private:
    class ScanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
      public:
        explicit ScanCallbacks(TimemoreDot &owner) : owner_(owner) {}
        void onResult(NimBLEAdvertisedDevice *device) override;
      private:
        TimemoreDot &owner_;
    };

    class ClientCallbacks : public NimBLEClientCallbacks {
      public:
        explicit ClientCallbacks(TimemoreDot &owner) : owner_(owner) {}
        void onDisconnect(NimBLEClient *client) override;
      private:
        TimemoreDot &owner_;
    };

    ScanCallbacks scanCallbacks_;
    ClientCallbacks clientCallbacks_;

    Print *log_ = nullptr;
    ReadingCallback callback_ = nullptr;
    void *callbackContext_ = nullptr;

    State state_ = STATE_IDLE;
    uint32_t stateSince_ = 0;

    std::string forcedAddress_;          // from begin(address); empty: any Dot
    NimBLEAddress target_;               // the scale that was found
    volatile bool found_ = false;        // set in the scan callback (Bluetooth task), read in update()
    volatile bool disconnected_ = false; // set in the client callback
    volatile bool scanLog_ = false;      // see setScanLog()
    volatile uint32_t advertisements_ = 0;
    std::string seen_[24];               // the addresses already logged
    volatile uint8_t seenCount_ = 0;

    NimBLEClient *client_ = nullptr;
    NimBLERemoteCharacteristic *weightCharacteristic_ = nullptr;
    NimBLERemoteCharacteristic *commandCharacteristic_ = nullptr;
    timemore_dot::FrameParser parser_;
    timemore_dot::UnitGuard unitGuard_;
    timemore_dot::MuteGuard muteGuard_;

    mutable portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
    Reading reading_;
    uint32_t takenSequence_ = 0;
    volatile int battery_ = -1;

    void setState(State state);
    void startScan();
    bool connectToScale();
    bool openLink();
    void cleanupClient();
    bool discoverAndSubscribe();
    void configureScale();
    bool sendGram();
    void onNotify(const uint8_t *data, size_t length);
    bool sendCommand(uint8_t type, const uint8_t *payload = nullptr, size_t length = 0, uint8_t frameClass = timemore_dot::CLASS_COMMAND);
    void log(const char *format, ...) const;
};
