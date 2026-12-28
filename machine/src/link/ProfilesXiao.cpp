// ProfilesXiao.cpp: see ProfilesXiao.h

#include "ProfilesXiao.h"
#include <Arduino.h>
#include "HandOver.h"
#include "LogXiao.h"
#include "ProfileAnswers.h"
#include "ProfileOrder.h"
#include "profiles_generated.h"   // tools/embed_page.py

static const char *const JSON = "application/json";

void profilesTellLog() {
  unsigned files = 0;
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) {
    const ProfileFiles::Place &place = profileFiles().place(i);
    files += place.origin == ProfileFiles::FROM_FILE;
    if (place.why[0] != '\0') {
      logEvent("Profile, file %u refused: %s", (unsigned)i, place.why);
      logEvent("Profile, place %u: %s", (unsigned)i, place.profile != nullptr ? "the one of the firmware is used" : "nothing is there until its file is sent again");
    }
  }
  logEvent("Profiles: %u from files", files);
}

static void answerText(WebServer &web, const String &id) {
  static char *text = nullptr;   // (kept: one task only)
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) {
    const ShotProfile *profile = profileFiles().place(i).profile;
    if (profile == nullptr || id != profile->id) {
      continue;
    }
    if (profileFiles().place(i).origin == ProfileFiles::FROM_FILE) {
      text = text != nullptr ? text : static_cast<char *>(ps_malloc(PROFILE_TEXT_MAX));
      const size_t length = text != nullptr ? profileFiles().readText(i, text) : 0;
      if (length > 0) {
        web.send_P(200, JSON, text, length);
      } else {
        web.send(500, "text/plain", "The file cannot be read.\n");
      }
      return;
    }
    for (const EmbeddedProfile &embedded : EMBEDDED_PROFILES) {
      if (id == embedded.id) {
        web.send_P(200, JSON, reinterpret_cast<PGM_P>(embedded.text), embedded.length);
        return;
      }
    }
  }
  web.send(404, "text/plain", "No profile of the machine has this id.\n");
}

void profilesAnswer(WebServer &web) {
  web.sendHeader("Cache-Control", "no-store");
  if (web.hasArg("id")) {
    answerText(web, web.arg("id"));
    return;
  }
  String text;
  text.reserve(3000);
  text = "[";
  static char line[PROFILE_LINE_SIZE];
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) {
    if (profileLine(line, sizeof(line), profileFiles(), i)) {
      text += text.length() > 1 ? ",\n" : "";
      text += line;
    }
  }
  web.send(200, JSON, text + "]\n");
}

static void sendRefusal(WebServer &web, const ProfileRefusal &why) {
  char line[440];
  profileRefusalLine(line, sizeof(line), why);
  logEvent("Profile refused: %s: %s", why.field, why.why);
  web.send(400, JSON, line);
}

static uint32_t nowMs() { return millis(); }
static void restMs() { delay(5); }

static void carryAndAnswer(WebServer &web, const char *id, const char *done) {
  switch (carryProfileOrder(profileFiles(), flashGate, nowMs, restMs)) {
    case PROFILE_IN_PLACE:
      logEvent("Profile %s: %s", id, done);
      web.send(200, "text/plain", "OK\n");
      return;
    case PROFILE_MACHINE_IN_USE:
      web.send(409, "text/plain", "The machine is in use (a coffee, a setting, a result on its screen, \"Clean\" chosen): nothing was changed. Try again at rest.\n");
      return;
    default:
      const char *why = profileFiles().failure();
      logEvent("Profile %s not written: %s", id, why != nullptr ? why : "the file system is full or refuses");
      web.send(500, "text/plain", String(why != nullptr ? why : "the file system is full or refuses the file: nothing was changed") + ".\n");
  }
}

void profilesWrite(WebServer &web) {
  const String &text = web.arg("plain");   // (the body, whatever its type but a form; this reference stays good until the answer)
  ProfileRefusal why;
  if (!profileFiles().check(text.c_str(), text.length(), why)) {
    sendRefusal(web, why);
    return;
  }
  const String id = profileFiles().checkedId();
  carryAndAnswer(web, id.c_str(), "written");
}

void profilesRemove(WebServer &web) {
  const String id = web.arg("id");
  ProfileRefusal why;
  if (!profileFiles().checkRemoval(id.c_str(), why)) {
    sendRefusal(web, why);
    return;
  }
  carryAndAnswer(web, id.c_str(), "removed");
}
