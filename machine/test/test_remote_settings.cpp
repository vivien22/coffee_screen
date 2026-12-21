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
  CHECK(has("SET temp 93 0 150 93 0"));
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

  // refused: nothing changes
  CHECK(setRemoteSetting(s, "temp", "400") == REMOTE_OUT_OF_RANGE && s.temperature == 95);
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
  // the area of before the screen off (9 bytes): its values are kept, the screen off is the default
  {
    uint8_t old[10] = {0x5E, 7, 0, 12, 60, 45, 7, 4, 0, 0xFF};
    uint8_t sum = 0;
    for (int i = 0; i < 8; i++) sum = (uint8_t)(sum + old[i]);
    old[8] = (uint8_t)~sum;
    memcpy(EEPROM.mem + SETTINGS_REMOTE_ADDRESS, old, 10);
    const Settings o = store.load();
    CHECK(o.tempOffset == 7 && o.scaleStopGain == 7 && o.flowStopGain == 4 && o.screenOffMinutes == STANDBY_SCREEN_OFF_MINUTES);
    // a pump level of the old minimum (42) in the record of a profile is raised to the new one, not dropped to the profile's level (0)
    Settings low = store.load(); low.preinfusionPump = 42; store.save(low);
    CHECK(store.load().preinfusionPump == PREINFUSION_PUMP_MIN);
    low.preinfusionPump = 0; store.save(low);
    CHECK(store.load().preinfusionPump == 0);
    low.preinfusionPump = 60; store.save(low);   // as the tests below expect it
    store.saveRemote(back);
  }
  CHECK(SETTINGS_REMOTE_ADDRESS >= 8085 && SETTINGS_REMOTE_ADDRESS + SETTINGS_REMOTE_SIZE <= 8110);   // the boot log is at 8110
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

  // the area of the firmware of before the gain of the scale (7 bytes: five values and their checksum): the five are kept, the gain is
  // the default
  {
    uint8_t old[7] = {0x5E, 7, 0, 12, 60, 45, 0};
    uint8_t sum = 0;
    for (int i = 0; i < 6; i++) sum = (uint8_t)(sum + old[i]);
    old[6] = (uint8_t)~sum;
    memcpy(EEPROM.mem + SETTINGS_REMOTE_ADDRESS, old, 7);
    EEPROM.mem[SETTINGS_REMOTE_ADDRESS + 7] = 0xFF;   // the byte after it, blank
    const Settings o = store.load();
    CHECK(o.tempOffset == 7 && o.standbyMinutes == 0 && o.steamTimeoutMinutes == 12 && o.preinfusionPump == 60);
    CHECK(o.preinfusionTimeout == 45 && o.scaleStopGain == SCALE_STOP_GAIN_TENTHS && o.flowStopGain == STOP_DELAY_GAIN_TENTHS);
  }

  // the area of before the gain of the flow sensors (8 bytes): the gain of the scale is kept too
  {
    uint8_t old[8] = {0x5E, 7, 0, 12, 60, 45, 8, 0};
    uint8_t sum = 0;
    for (int i = 0; i < 7; i++) sum = (uint8_t)(sum + old[i]);
    old[7] = (uint8_t)~sum;
    memcpy(EEPROM.mem + SETTINGS_REMOTE_ADDRESS, old, 8);
    EEPROM.mem[SETTINGS_REMOTE_ADDRESS + 8] = 0xFF;
    const Settings o = store.load();
    CHECK(o.tempOffset == 7 && o.preinfusionTimeout == 45 && o.scaleStopGain == 8 && o.flowStopGain == STOP_DELAY_GAIN_TENTHS);
  }

  // the level of the pre-infusion reaches the profile; 0 leaves the one of the profile
  const ShotProfile asIs = makeAutoProfile(10, 5, 0.0f), low = makeAutoProfile(10, 5, 0.0f, 60);
  CHECK(asIs.phases[0].pump.level == 100 && low.phases[0].pump.level == 60);
  CHECK(low.phases[1].pump.level == 0 && low.phases[2].pump.level == 100);   // the wait and the extraction are not touched

  if (fails == 0) printf("test_remote_settings: ALL OK\n");
  return fails ? 1 : 0;
}
