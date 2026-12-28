/*
  ProfileAnswers: what the web server says of the profiles, as JSON, for the tab Profiles of web/journal_viewer.html.
  No Arduino here: test/test_xiao_profiles.cpp.
*/

#pragma once
#include <stdio.h>
#include <string.h>
#include "../core/storage/ProfileFilesXiao.h"

// A text between its quotes; cut rather than written past the end
inline size_t jsonText(char *out, size_t size, const char *text) {
  size_t length = 0;
  out[length++] = '"';
  for (; *text != '\0' && length + 8 < size; text++) {
    const unsigned char c = (unsigned char)*text;
    if (c == '"' || c == '\\') {
      out[length++] = '\\';
      out[length++] = (char)c;
    } else {
      out[length++] = c < 0x20 || c > 0x7E ? '?' : (char)c;   // (the reader keeps none: only a record that is damaged has one)
    }
  }
  out[length++] = '"';
  out[length] = '\0';
  return length;
}

static const size_t PROFILE_LINE_SIZE = 640;

// The place of this id as the list gives it: the profile there, or the one whose file cannot be used. PROFILE_PLACES: none
inline uint8_t profilePlace(const ProfileFiles &files, const char *id) {
  for (uint8_t i = 0; i < PROFILE_PLACES && id[0] != '\0'; i++) {
    const ProfileFiles::Place &place = files.place(i);
    if (strcmp(id, place.profile != nullptr ? place.profile->id : place.why[0] != '\0' ? files.ownerOf(i) : "") == 0) {
      return i;
    }
  }
  return PROFILE_PLACES;
}

// {"id":"flat","slot":6,"name":"Flat","label":"Flat","utility":false,"from":"firmware","shown":true,"problem":""}
//   from: "firmware", "file", or "none" (a file that is refused, with nothing behind it); shown: in the menu of the machine (its sensors are fitted);
//   problem: why the file of this place is refused, "" = it is not
// false: there is nothing in this place, `out` is empty
inline bool profileLine(char *out, size_t size, const ProfileFiles &files, uint8_t index) {
  const ProfileFiles::Place &place = files.place(index);
  out[0] = '\0';
  if (place.profile == nullptr && place.why[0] == '\0') {
    return false;
  }
  const ShotProfile *profile = place.profile;
  const char *id = files.ownerOf(index);   // (the profile there, or the one whose file is refused)
  char name[32], label[160], problem[260], idText[72];
  jsonText(idText, sizeof(idText), profile != nullptr ? profile->id : id);
  jsonText(name, sizeof(name), profile != nullptr ? profile->shortName : id);
  jsonText(label, sizeof(label), profile != nullptr ? profile->label : id);
  jsonText(problem, sizeof(problem), place.why);
  static const char *const FROM[] = {"none", "firmware", "file"};
  const bool utility = index >= PROFILE_SLOTS;
  snprintf(out, size, "{\"id\":%s,\"slot\":%u,\"name\":%s,\"label\":%s,\"utility\":%s,\"from\":\"%s\",\"shown\":%s,\"problem\":%s}", idText,
           (unsigned)(utility ? 0 : index), name, label, utility ? "true" : "false", FROM[place.origin],
           profile != nullptr && profileInMenu(*profile) ? "true" : "false", problem);
  return true;
}

// {"field":"phases.2.pump.pressure","why":"..."}: the field as the page names it
inline void profileRefusalLine(char *out, size_t size, const ProfileRefusal &refusal) {
  char field[60], why[340];
  jsonText(field, sizeof(field), refusal.field);
  jsonText(why, sizeof(why), refusal.why);
  snprintf(out, size, "{\"field\":%s,\"why\":%s}", field, why);
}
