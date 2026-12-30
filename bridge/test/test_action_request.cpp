// Which requests may make the machine act (src/bridge/ActionRequest.h), and that the routes of the bridge follow the rule: the web server is
// not built on the PC, so main.cpp is read as text.
#include <assert.h>
#include <stdio.h>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "ActionRequest.h"

static std::string source;

static bool has(const std::string &text) { return source.find(text) != std::string::npos; }

int main() {
  assert(actionRefusal(true, "1") == 0);
  assert(actionRefusal(true, "") == 403);    // a form of another site
  assert(actionRefusal(true, "0") == 403);
  assert(actionRefusal(false, "") == 405);   // a GET (a link, a picture), or OPTIONS
  assert(actionRefusal(false, "1") == 405);

  std::ifstream file("src/bridge/main.cpp");
  std::stringstream text;
  text << file.rdbuf();
  for (char c : text.str()) {
    if (c != '\r') source += c;
  }
  assert(!source.empty());

  // Every route, and the first thing its handler asks. A new route fails here until it is given its rule.
  const std::string ACTION = "actionAllowed", PASSWORD = "updateAllowed", READS = "";
  const std::map<std::string, std::string> rules = {
      {"handleSend", ACTION},     {"handleCommand", ACTION}, {"handleTare", ACTION},
      {"handleUpdate", PASSWORD}, {"handleApp", PASSWORD},   {"handleUpdateCancel", PASSWORD},
      {"handlePage", READS},      {"handleStatus", READS},   {"handleJournal", READS},     {"handleConsole", READS},
      {"handleState", READS},     {"handleLog", READS},      {"handleMemory", READS},      {"handleAppDownload", READS}, {"handleFast", READS},
      {"handleTemp", READS}};
  size_t routes = 0;
  for (size_t at = 0; (at = source.find("web.on(", at)) != std::string::npos; at++) {
    const std::string route = source.substr(at, source.find(';', at) - at);
    const size_t start = route.find("handle");
    assert(start != std::string::npos);
    const std::string handler = route.substr(start, route.find_first_of(",)", start) - start);
    if (!rules.count(handler)) {
      printf("a route without a rule: %s\n", route.c_str());
      return 1;
    }
    const std::string &rule = rules.at(handler);
    if (rule != READS && !has("static void " + handler + "() {\n  if (!" + rule + "()) {\n    return;")) {
      printf("%s does not begin with %s()\n", handler.c_str(), rule.c_str());
      return 1;
    }
    if (rule == ACTION) {
      assert(route.find("HTTP_") == std::string::npos);   // every method reaches the handler, which refuses the others in one line
    }
    routes++;
  }
  assert(routes == rules.size());

  // The header is one that the web server keeps, and no other site is ever allowed
  assert(has("headers[] = {\"Content-Type\", ACTION_HEADER, \"Host\"}") && has("collectHeaders(headers, 3)"));
  assert(!has("Access-Control") && !has("enableCORS") && !has("enableCrossOrigin"));
  printf("action requests: OK\n");
  return 0;
}
