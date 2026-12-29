// The routes of the web server of the ESP32: what each asks first (bridge/src/bridge/ActionRequest.h), as bridge/test/test_action_request.cpp for the bridge.
// The web server is not built on the PC, so WebXiao.cpp is read as text.
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include "TestSupport.h"

static std::string source;
static bool has(const std::string &text) { return source.find(text) != std::string::npos; }

int main() {
  std::ifstream file("src/link/WebXiao.cpp");
  std::stringstream text;
  text << file.rdbuf();
  for (char c : text.str()) if (c != '\r') source += c;
  CHECK(!source.empty());

  // A new route fails here until it is given its rule. BOTH: a GET reads, anything else is an action
  const std::string ACTION = "actionAllowed", PASSWORD = "updateAllowed", UPLOAD = "finishUpload", BOTH = "both", READS = "";
  const std::map<std::string, std::string> rules = {
      {"/send", ACTION},     {"/command", ACTION}, {"/tare", ACTION},        {"/profiles/remove", ACTION}, {"/profiles", BOTH},
      {"/update", UPLOAD},   {"/app", UPLOAD},     {"/update/cancel", PASSWORD},
      {"/", READS},          {"/status", READS},   {"/journal", READS},      {"/console", READS},          {"/curve", READS},
      {"/state", READS},     {"/log", READS},      {"/memory", READS},       {"/app.apk", READS}};
  size_t routes = 0;
  for (size_t at = 0; (at = source.find("web.on(\"", at)) != std::string::npos; at++) {
    const std::string route = source.substr(at, source.find(';', at) - at);
    const std::string path = route.substr(8, route.find('"', 8) - 8);
    const size_t start = route.find("handle");
    const std::string handler = route.substr(start, route.find_first_of(",)", start) - start), head = "static void " + handler + "() {\n";
    const auto rule = rules.find(path);
    if (rule == rules.end()) { printf("a route without a rule: %s\n", route.c_str()); fails++; continue; }
    bool kept = has(head);
    if (rule->second == ACTION) {
      kept = (has(head + "  if (!actionAllowed()) {\n    return;") || has(head + "  if (actionAllowed()) {\n    profilesRemove(web);\n  }\n}")) && route.find("HTTP_") == std::string::npos;
    } else if (rule->second == BOTH) {
      kept = has(head + "  if (web.method() == HTTP_GET) {\n    profilesAnswer(web);\n  } else if (actionAllowed()) {\n    profilesWrite(web);\n  }\n}") &&
             route.find("HTTP_") == std::string::npos;   // every method reaches the handler, which refuses the others in one line
    } else if (rule->second == PASSWORD) {
      kept = has(head + "  if (updateAllowed()) {");
    } else if (rule->second == UPLOAD) {
      kept = has(head + "  if (!finishUpload(") || has(head + "  if (finishUpload(");
    }
    if (!kept) { printf("%s does not follow its rule\n", path.c_str()); fails++; }
    routes++;
  }
  CHECK(routes == rules.size());
  CHECK(has("static bool finishUpload(GuardedUpload &of, const char *what) {\n  if (!updateAllowed()) {\n    return false;"));
  CHECK(has("  if (!passwordProven()) {\n    return;\n  }\n  wifiHold();"));   // each piece of an upload
  CHECK(has("void on(const char *path, HTTPMethod method, Handler handler) {\n      WebServer::on(path, method, [this, handler] {\n        if (hostAllowed()) {"));
  CHECK(has("const int refusal = actionRefusal(web.method() == HTTP_POST, web.header(ACTION_HEADER).c_str());\n  if (refusal == 0) {\n    return true;"));

  // What starts the pump does not come late (console/LateLine.h): both ways of a line, and the tare
  size_t late = 0;
  const std::string LATE = "  if (kind != 0 && (!lateLineMayStart(line.c_str()) || stillWanted())) {\n";
  for (size_t at = 0; (at = source.find(LATE, at)) != std::string::npos; at++) late++;
  CHECK(late == 2 && has("  if (!stillWanted()) {") && has("    if (web.idle()) {\n      held.idle(millis());\n    }\n    web.handleClient();"));

  // The header is one that the web server keeps, and no other site is ever allowed
  CHECK(has("headers[] = {\"Content-Type\", ACTION_HEADER, \"Host\"}") && has("collectHeaders(headers, 3)"));
  CHECK(!has("Access-Control") && !has("enableCORS") && !has("enableCrossOrigin"));

  // The date of the curves: asked by the task of the network, which does not wait for the answer
  std::ifstream wifi("src/link/WifiXiao.cpp");
  std::stringstream wifiText;
  wifiText << wifi.rdbuf();
  const size_t begin = wifiText.str().find("void wifiBegin() {"), asked = wifiText.str().find("  configTime(0, 0, ");
  CHECK(begin != std::string::npos && asked != std::string::npos && asked > begin && wifiText.str().find("getLocalTime") == std::string::npos);
  // Nor for the end of a file, which a Stream takes for a sender that is slow (1 s), while it keeps the turn of the files (FileLock.h)
  std::ifstream updates("src/link/UpdatesXiao.cpp");
  std::stringstream updatesText;
  updatesText << updates.rdbuf();
  CHECK(updatesText.str().find("void updatesBegin() {") != std::string::npos);
  for (const char *waits : {".readString()", ".readStringUntil(", ".find(", ".parseInt("}) CHECK(!has(waits) && updatesText.str().find(waits) == std::string::npos);
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}
