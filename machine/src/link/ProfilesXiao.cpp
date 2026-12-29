// ProfilesXiao.cpp: see ProfilesXiao.h

#include "ProfilesXiao.h"
#include <Arduino.h>
#include "../hw/platform/xiao_s3/FlashMedium.h"
#include "HandOver.h"
#include "LogXiao.h"
#include "ProfileAnswers.h"
#include "ProfileOrder.h"
#include "profiles_generated.h"   // tools/embed_page.py

static const char *const JSON = "application/json";

static uint32_t nowMs() { return millis(); }
static void restMs() { delay(5); }

void profilesTellLog() {
  if (flashMedium().filesProblem()[0] != '\0') {
    logEvent("Flash: %s", flashMedium().filesProblem());
  }
  unsigned files = 0;
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) {
    const ProfileFiles::Place &place = profileFiles().place(i);
    files += place.origin == ProfileFiles::FROM_FILE;
    if (place.why[0] != '\0') {
      logEvent("Profile, file %u refused: %s", (unsigned)i, place.why);
      logEvent("Profile, place %u: %s", (unsigned)i, place.profile != nullptr ? "the one of the firmware is used" : "kept for its profile, to be sent again or removed");
    }
  }
  logEvent("Profiles: %u from files", files);
}

// The text of its file, also when it is refused: the page shows it, to be corrected. Else the one of the firmware
static void answerText(WebServer &web, const String &id) {
  static char *text = nullptr;   // (kept: one task only)
  const uint8_t index = profilePlace(profileFiles(), id.c_str());
  if (index == PROFILE_PLACES) {
    web.send(404, "text/plain", "No profile of the machine has this id.\n");
    return;
  }
  const ProfileFiles::Place &place = profileFiles().place(index);
  if (place.origin == ProfileFiles::FROM_FILE || place.why[0] != '\0') {
    text = text != nullptr ? text : static_cast<char *>(ps_malloc(PROFILE_TEXT_MAX));
    size_t length = 0;
    if (text != nullptr) {
      const FileTurn turn(restMs);
      length = profileFiles().readText(index, text);
    }
    if (length > 0) {
      web.send_P(200, JSON, text, length);
      return;
    }
  }
  if (place.origin == ProfileFiles::BUILT_IN) {
    for (const EmbeddedProfile &embedded : EMBEDDED_PROFILES) {
      if (id == embedded.id) {
        web.send_P(200, JSON, reinterpret_cast<PGM_P>(embedded.text), embedded.length);
        return;
      }
    }
  }
  web.send(410, "text/plain", place.why[0] != '\0' ? String(place.why) + ".\n" : String("The file cannot be read.\n"));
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
