// The settings of the phone (console/RemoteSettings.cpp): the list, a change within and outside the limits, and the four that are
// stored apart (SettingsStore::saveRemote), which a blank EEPROM leaves at their defaults.
#include <cstdio>
#include <cstring>
#include <string>
#include "EEPROM.h"
#include "src/console/RemoteSettings.h"
#include "src/core/storage/SettingsStore.h"
#include "src/common/model/ShotProfile.h"
#include "src/common/config/Config.h"
#include "TestSupport.h"
#include "MenuSettings.h"

static bool has(const char *line) { return Serial.out.find(std::string(line) + "\n") != std::string::npos; }

int main() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  SettingsStore store;
  Settings s = store.load();   // blank: the defaults
  CHECK(s.tempOffset == TEMPERATURE_OFFSET && s.standbyMinutes == STANDBY_MINUTES);
  CHECK(s.steamTimeoutMinutes == STEAM_TIMEOUT_MINUTES && s.preinfusionPump == 0);

  // the list
  Serial.out.clear();
  printRemoteSettings(s);
  CHECK(Serial.out.find("SETTINGS\n") == 0 && has("END"));
  CHECK(has("SET temp 93 85 100 93 0"));
  CHECK(has("SET offset 5 0 15 5 0"));
  CHECK(has("SET prepump 0 0 100 0 44"));
  CHECK(has("MACHINE\nSET boiler 1 0 1 1 0") && s.boiler == 1);   // on by default, first of the machine
  CHECK(has("SET flowlimit 0.0 0.0 8.0 0.0 0.5"));
  CHECK(has("SET pretimeout 30 5 120 30 0"));
  CHECK(has("SET flowgain 0.3 0.0 1.0 0.3 0.0"));
  CHECK(has("SET scalegain 0.5 0.0 1.0 0.5 0.0"));
  CHECK(has("SET screenoff 10 0 240 10 0") && s.screenOffMinutes == STANDBY_SCREEN_OFF_MINUTES);
  CHECK(s.preinfusionTimeout == profilePreinfusionTimeoutSeconds());

  // the stop delays learned by the machine: in the list after the settings (two decimals), and changeable like them
  CHECK(Serial.out.find("flowstop") == std::string::npos);   // none given: left out
  {
    const LearnedDelay delays[] = {{"flowstop", 0.4f}, {"scalestop", 1.246f}, {"barloss", 4.4f}};
    Serial.out.clear();
    printRemoteSettings(s, delays, 3);
    CHECK(has("SET flowstop 0.40 0.00 1.50 0.40 0.00") && has("SET scalestop 1.25 0.00 4.00 1.00 0.00"));
    CHECK(has("SET barloss 4.40 0.00 25.00 4.40 0.00"));
    Settings manual = s;   // no count from 1 bar in MANUAL: not listed
    for (uint8_t i = 0; i < profileCount(); i++) {
      if (profileStyle(i) == PROFILE_STYLE_MANUAL) manual.switchProfile(i);
    }
    CHECK(profileStyle((uint8_t)manual.profile) == PROFILE_STYLE_MANUAL);
    Serial.out.clear();
    printRemoteSettings(manual, delays, 3);
    CHECK(Serial.out.find("barloss") == std::string::npos && Serial.out.find("SET scalestop") != std::string::npos);
    Serial.out.clear();
    printRemoteSettings(s, delays, 3);
    CHECK(Serial.out.find("SET flowstop") < Serial.out.find("MACHINE") && Serial.out.find("SET scalestop") > Serial.out.find("SET scalegain"));
  CHECK(Serial.out.find("SET scalestop") < Serial.out.find("END\n"));
  }
  CHECK(isDelaySetting("flowstop") && isDelaySetting("scalestop") && isDelaySetting("barloss") && !isDelaySetting("temp"));
  {
    float d = 0.0f;                                   // the first drop: tenths of a second, halves of ml, 0 allowed
    CHECK(isDelaySetting("dropdelay") && isDelaySetting("dropvolume"));
    CHECK(setDelaySetting("dropdelay", "10.46", d) == REMOTE_OK && d > 10.49f && d < 10.51f);
    CHECK(setDelaySetting("dropvolume", "19.3", d) == REMOTE_OK && d > 19.49f && d < 19.51f);
    CHECK(setDelaySetting("dropdelay", "0", d) == REMOTE_OK && d == 0.0f);
    CHECK(setDelaySetting("dropdelay", "26", d) == REMOTE_OUT_OF_RANGE);
  }
  {
    float d = -1.0f;
    CHECK(setDelaySetting("flowstop", "0.45", d) == REMOTE_OK && d > 0.449f && d < 0.451f);
    CHECK(setDelaySetting("flowstop", "1,5", d) == REMOTE_OK && d > 1.499f && d < 1.501f);
    CHECK(setDelaySetting("scalestop", "4", d) == REMOTE_OK && d == 4.0f);
    CHECK(setDelaySetting("scalestop", "0", d) == REMOTE_OK && d == 0.0f);
    d = 2.0f;
    CHECK(setDelaySetting("flowstop", "1.51", d) == REMOTE_OUT_OF_RANGE && d == 2.0f);   // more than STOP_DELAY_MAX_S
    CHECK(setDelaySetting("scalestop", "4.01", d) == REMOTE_OUT_OF_RANGE);
    CHECK(setDelaySetting("flowstop", "0.455", d) == REMOTE_BAD_VALUE);
    CHECK(setDelaySetting("flowstop", "-1", d) == REMOTE_BAD_VALUE && setDelaySetting("flowstop", "1.", d) == REMOTE_BAD_VALUE);
    CHECK(setDelaySetting("flowstop", "", d) == REMOTE_BAD_VALUE && setDelaySetting("flowstop", "1x", d) == REMOTE_BAD_VALUE);
    CHECK(setDelaySetting("temp", "1", d) == REMOTE_UNKNOWN_NAME && d == 2.0f);
    Serial.out.clear();
    printRemoteDelay("scalestop", 1.2f);
    CHECK(Serial.out == "OK scalestop 1.20\n");
  }
  Serial.out.clear();
  printRemoteSettings(s);
  CHECK(Serial.out.find("flowstop") == std::string::npos);

  // the settings of the tank: listed, among those of the machine, only when its sensor was detected
  CHECK(Serial.out.find("tank") == std::string::npos && Serial.out.find("waterlook") == std::string::npos);
  Serial.out.clear();
  printRemoteSettings(s, 0, 0, 255, true);
  CHECK(has("SET tankfull 50 20 150 50 0") && has("SET tankempty 250 160 450 250 0") && has("SET waterlook 0 0 1 0 0"));
  CHECK(Serial.out.find("SET tankfull") > Serial.out.find("MACHINE\n"));
  CHECK(setRemoteSetting(s, "tankfull", "60") == REMOTE_OK && s.tankFullMm == 60);
  CHECK(setRemoteSetting(s, "tankempty", "159") == REMOTE_OUT_OF_RANGE && s.tankEmptyMm == WATER_LEVEL_EMPTY_MM);
  CHECK(setRemoteSetting(s, "waterlook", "1") == REMOTE_OK && s.waterLook == WATER_LOOK_NUMBER);

  // changes
  CHECK(setRemoteSetting(s, "temp", "95") == REMOTE_OK && s.temperature == 95);
  CHECK(setRemoteSetting(s, "loss", "45.5") == REMOTE_OK && s.loss > 45.45f && s.loss < 45.55f);
  CHECK(setRemoteSetting(s, "loss", "40,2") == REMOTE_OK && s.loss > 40.15f && s.loss < 40.25f);
  CHECK(setRemoteSetting(s, "loss", "50") == REMOTE_OK && s.loss == 50.0f);
  CHECK(setRemoteSetting(s, "flowlimit", "2.5") == REMOTE_OK && s.flowLimit == 25);
  CHECK(setRemoteSetting(s, "flowlimit", "0") == REMOTE_OK && s.flowLimit == 0);
  CHECK(setRemoteSetting(s, "offset", "7.0") == REMOTE_OK && s.tempOffset == 7);
  CHECK(setRemoteSetting(s, "prepump", "60") == REMOTE_OK && s.preinfusionPump == 60);
  CHECK(setRemoteSetting(s, "standby", "0") == REMOTE_OK && s.standbyMinutes == 0);
  CHECK(setRemoteSetting(s, "steamtimeout", "12") == REMOTE_OK && s.steamTimeoutMinutes == 12);
  CHECK(setRemoteSetting(s, "pretimeout", "45") == REMOTE_OK && s.preinfusionTimeout == 45);
  CHECK(setRemoteSetting(s, "pretimeout", "4") == REMOTE_OUT_OF_RANGE && s.preinfusionTimeout == 45);
  CHECK(setRemoteSetting(s, "pretimeout", "121") == REMOTE_OUT_OF_RANGE);

  // the pressure "Flat" holds: whole bar, 3 to 9, kept by the profile and listed for it only
  {
    Serial.out.clear();
    printRemoteSettings(s);
    CHECK(Serial.out.find("SET pressure") == std::string::npos && s.pressureBar == 0);   // the profile chosen does not hold a pressure
    Settings flat = s;
    flat.switchProfile(profileIndexOfSlot(6));
    CHECK(flat.pressureBar == 6);   // its JSON
    CHECK(setRemoteSetting(flat, "pressure", "3") == REMOTE_OK && flat.pressureBar == 3);
    CHECK(setRemoteSetting(flat, "pressure", "9") == REMOTE_OK && flat.pressureBar == 9);
    CHECK(setRemoteSetting(flat, "pressure", "2") == REMOTE_OUT_OF_RANGE && setRemoteSetting(flat, "pressure", "10") == REMOTE_OUT_OF_RANGE);
    CHECK(setRemoteSetting(flat, "pressure", "4.5") == REMOTE_BAD_VALUE && flat.pressureBar == 9);
    Serial.out.clear();
    printRemoteSettings(flat);
    CHECK(has("SET pressure 9 3 9 6 0"));

    // each profile keeps its own, as its other values: 0 for those that hold none
    CHECK(profileDefaults(6).pressureBar == 6 && profileDefaults(0).pressureBar == 0 && profileDefaults(1).pressureBar == 0);
    flat.switchProfile(profileIndexOfSlot(1));
    CHECK(flat.pressureBar == 0 && flat.usedPressure() == 0);
    // "Adaptive" does not take the settings of the menu: no pre-infusion on the phone either, whatever is stored under it
    flat.preinfusion = PREINFUSION_AUTO;
    Serial.out.clear();
    printRemoteSettings(flat);
    CHECK(!profileOfSlot(1).menu && Serial.out.find("SET volume") != std::string::npos && Serial.out.find("SET pre") == std::string::npos && Serial.out.find("SET wait") == std::string::npos);
    flat.switchProfile(profileIndexOfSlot(6));
    CHECK(flat.pressureBar == 9 && flat.usedPressure() == 9);
  }

  // refused: nothing changes
  CHECK(setRemoteSetting(s, "temp", "400") == REMOTE_OUT_OF_RANGE && s.temperature == 95);
  CHECK(setRemoteSetting(s, "temp", "84") == REMOTE_OUT_OF_RANGE && setRemoteSetting(s, "temp", "101") == REMOTE_OUT_OF_RANGE && s.temperature == 95);
  CHECK(setRemoteSetting(s, "temp", "93.5") == REMOTE_BAD_VALUE && s.temperature == 95);
  CHECK(setRemoteSetting(s, "temp", "-1") == REMOTE_BAD_VALUE);
  CHECK(setRemoteSetting(s, "temp", "") == REMOTE_BAD_VALUE);
  CHECK(setRemoteSetting(s, "temp", "9x") == REMOTE_BAD_VALUE);
  CHECK(setRemoteSetting(s, "temp", "9999999999") == REMOTE_BAD_VALUE);
  CHECK(setRemoteSetting(s, "flowlimit", "0.3") == REMOTE_OUT_OF_RANGE);
  CHECK(setRemoteSetting(s, "prepump", "10") == REMOTE_OUT_OF_RANGE && s.preinfusionPump == 60);
  CHECK(setRemoteSetting(s, "flush", "0") == REMOTE_OUT_OF_RANGE);
  CHECK(setRemoteSetting(s, "kp", "1") == REMOTE_UNKNOWN_NAME);

  Serial.out.clear();
  printRemoteSetting(s, "loss");
  CHECK(Serial.out == "OK loss 50.0\n");

  CHECK(setRemoteSetting(s, "scalegain", "0.7") == REMOTE_OK && s.scaleStopGain == 7);
  CHECK(setRemoteSetting(s, "scalegain", "1.1") == REMOTE_OUT_OF_RANGE && s.scaleStopGain == 7);
  CHECK(setRemoteSetting(s, "flowgain", "0.4") == REMOTE_OK && s.flowStopGain == 4);
  CHECK(setRemoteSetting(s, "flowgain", "1.1") == REMOTE_OUT_OF_RANGE && s.flowStopGain == 4);

  CHECK(setRemoteSetting(s, "screenoff", "25") == REMOTE_OK && s.screenOffMinutes == 25);
  CHECK(setRemoteSetting(s, "screenoff", "241") == REMOTE_OUT_OF_RANGE && s.screenOffMinutes == 25);
  CHECK(setRemoteSetting(s, "boiler", "2") == REMOTE_OUT_OF_RANGE && s.boiler == 1);
  CHECK(setRemoteSetting(s, "boiler", "0") == REMOTE_OK && s.boiler == 0);

  // stored and read back; the four of the phone have their own write, after the journal and the curves
  store.save(s);
  store.saveRemote(s);
  const Settings back = store.load();
  CHECK(back.temperature == 95 && back.tempOffset == 7 && back.preinfusionPump == 60);
  CHECK(back.standbyMinutes == 0 && back.steamTimeoutMinutes == 12 && back.preinfusionTimeout == 45 && back.scaleStopGain == 7);
  CHECK(back.flowStopGain == 4 && back.screenOffMinutes == 25 && back.boiler == 0);
  // the boiler: its own byte, in the same block as the area (one operation); back on = blank again
  {
    Settings on = back; on.boiler = 1;
    const unsigned long before = EEPROM.blockOps;
    store.saveRemote(on);
    CHECK(EEPROM.blockOps == before + 1 && EEPROM.mem[BOILER_ADDRESS] == 0xFF && store.load().boiler == 1);
    store.saveRemote(back);
    CHECK(EEPROM.mem[BOILER_ADDRESS] == BOILER_OFF && store.load().boiler == 0);
  }
  {
    // a pump level under the minimum in the record of a profile is the level of the profile (0); 0 and a valid level are kept
    Settings low = store.load(); low.preinfusionPump = 42; store.save(low);
    CHECK(store.load().preinfusionPump == 0);
    low.preinfusionPump = PREINFUSION_PUMP_MIN; store.save(low);
    CHECK(store.load().preinfusionPump == PREINFUSION_PUMP_MIN);
    low.preinfusionPump = 60; store.save(low);   // as the tests below expect it
    store.saveRemote(back);
  }
  const unsigned long ops = EEPROM.blockOps;
  store.saveRemote(back);
  CHECK(EEPROM.blockOps == ops);   // unchanged: no write

  // an area never written, whatever it holds (0, 0xFF, noise), or damaged: the defaults
  for (int fill : {0x00, 0xFF, 0x07}) {
    memset(EEPROM.mem + SETTINGS_REMOTE_ADDRESS, fill, SETTINGS_REMOTE_SIZE);
    const Settings d = store.load();
    CHECK(d.tempOffset == TEMPERATURE_OFFSET && d.standbyMinutes == STANDBY_MINUTES && d.preinfusionPump == 60);   // the pump is the profile's
  }
  store.saveRemote(back);
  EEPROM.mem[SETTINGS_REMOTE_ADDRESS + 1] ^= 1;
  CHECK(store.load().tempOffset == TEMPERATURE_OFFSET);

  // the level of the pre-infusion reaches the profile; 0 leaves the one of the profile
  const ShotProfile asIs = makeAutoProfile(menu(10, 5, 0.0f)), low = makeAutoProfile(menu(10, 5, 0.0f, 60));
  CHECK(asIs.phases[0].pump.level == 100 && low.phases[0].pump.level == 60);
  CHECK(low.phases[1].pump.level == 0 && low.phases[2].pump.level == 100);   // the wait and the extraction are not touched

  if (fails == 0) printf("test_remote_settings: ALL OK\n");
  return fails ? 1 : 0;
}
