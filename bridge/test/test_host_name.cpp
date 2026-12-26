// Which names the bridge answers to (src/bridge/HostName.h), and that every route asks: the web server is not built on the PC, so main.cpp is
// read as text.
#include <assert.h>
#include <stdio.h>
#include <fstream>
#include <sstream>
#include <string>

#include "HostName.h"

static bool ours(const char *host) { return hostIsBridge(host, "coffee-screen"); }

static size_t count(const std::string &source, const std::string &text) {
  size_t n = 0;
  for (size_t at = 0; (at = source.find(text, at)) != std::string::npos; at++) n++;
  return n;
}

int main() {
  for (const char *host : {"coffee-screen.local", "coffee-screen.local:80", "Coffee-Screen.LOCAL", "coffee-screen.local.", "coffee-screen",
                           "COFFEE-SCREEN:80", "coffee-screen.",
                           "192.168.1.163", "192.168.1.163:80", "10.0.0.7", "192.168.43.1:8080", "0.0.0.0", "255.255.255.255",
                           "", "coffee-screen.local:"}) {
    if (!ours(host)) { printf("refused: '%s'\n", host); return 1; }
  }
  for (const char *host : {"evil.example", "evil.example:80", "coffee-screen.evil.example", "coffee-screen.local.evil.example", "coffee-screen.lan",
                           "evil-coffee-screen.local", "coffee-screen2.local", "coffee-screen.localx", "coffee-scree", "coffee-screen..local",
                           "coffee-screen.local..", "xcoffee-screen", ".", ".local", ":80", ":",
                           // names that look like an address: only four numbers are one
                           "192.168.1.163.evil.example", "192.168.1", "192.168.1.256", "192.168.1.163.4", "192.168.1.", "192.168..163", "1.2.3.4x",
                           "1.2.3.0004", "3232235939", "0x7f.0.0.1", ".1.2.3.4", "192.168.1.163.",
                           // not a port
                           "coffee-screen.local:80:80", "coffee-screen.local:evil", "192.168.1.163:80@evil.example", "[::1]", "[fe80::1]:80",
                           " coffee-screen.local", "coffee-screen.local evil.example", "coffee-screen.local/"}) {
    if (ours(host)) { printf("allowed: '%s'\n", host); return 1; }
  }

  std::ifstream file("src/bridge/main.cpp");
  std::stringstream text;
  text << file.rdbuf();
  std::string source;
  for (char c : text.str()) {
    if (c != '\r') source += c;
  }
  // The three on() of PieceWebServer hide those of the core and are the only ones that reach them: no route goes round the check
  assert(source.find("class PieceWebServer") != std::string::npos);
  assert(count(source, "WebServer::on(") == 2);
  assert(count(source, "if (hostAllowed()) {\n          handler();") == 2 && count(source, "if (hostKnown()) {\n          upload();") == 1);
  assert(count(source, "addHandler(") == 0 && count(source, "onNotFound(") == 0 && count(source, "serveStatic(") == 0 && count(source, "onFileUpload(") == 0);
  // Read as the other headers: hostHeader() of the core keeps the name of the request before when there is none
  assert(count(source, "hostHeader(") == 0 && count(source, "ACTION_HEADER, \"Host\"};") == 1);
  printf("host name: OK\n");
  return 0;
}
