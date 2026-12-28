/*
  ProfilesXiao: the routes of the profiles, which the tab Profiles of the page uses (web/journal_viewer.html). The rules are in storage/ProfileFilesXiao.h and
  model/ProfileReader.h, the way to the main loop in ProfileOrder.h.

      GET  /profiles               the list (ProfileAnswers.h)
      GET  /profiles?id=flat       the text of one: its file, else the JSON the firmware was made from
      POST /profiles               the body is a JSON: checked, then written, then in place. A new profile, or the one with the same id is replaced
      POST /profiles/remove?id=x

  The two POST want the header X-Coffee: 1, as every action. 200: done; 400: refused, {"field", "why"}; 409: the machine is in use, nothing was changed;
  500: the flash refused.
*/

#pragma once
#include <WebServer.h>

void profilesTellLog();   // the files that are refused, once, at the start
void profilesAnswer(WebServer &web);
void profilesWrite(WebServer &web);
void profilesRemove(WebServer &web);
