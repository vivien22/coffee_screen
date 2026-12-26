// pc.cpp: see pc.h

#include "pc.h"
#include <cstdio>

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>

void pcSleepsShort() { timeBeginPeriod(1); }   // else Windows sleeps 15 ms at a time: the passes would come in bursts, a frame of the page each

typedef SOCKET Handle;
static const int SEND_FLAGS = 0;

static bool startSockets() {
  WSADATA data;
  return WSAStartup(MAKEWORD(2, 2), &data) == 0;
}

// A port left a moment ago is free at once on Windows; asked there, SO_REUSEADDR would also take the port of a simulator that runs
static void allowPortJustLeft(Handle) {}

void pcClose(PcSocket connection) { closesocket((Handle)connection); }

void pcMakeFolder(const std::string &path) { _mkdir(path.c_str()); }

static FILE *openCommand(const char *command) { return _popen(command, "rb"); }   // (b: the text as it comes, without a change of its newlines)
static void closeCommand(FILE *output) { _pclose(output); }

#else

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

void pcSleepsShort() {}   // (it does)

typedef int Handle;
static const int SEND_FLAGS = MSG_NOSIGNAL;   // a browser that has gone is an error of send(), not the end of the program

static bool startSockets() { return true; }

// The connections of a simulator that has just ended keep its port for a minute on Linux: not a reason to refuse the next one. A port
// where a simulator still listens stays refused.
static void allowPortJustLeft(Handle listener) {
  const int on = 1;
  setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
}

void pcClose(PcSocket connection) { close((Handle)connection); }

void pcMakeFolder(const std::string &path) { mkdir(path.c_str(), 0755); }

static FILE *openCommand(const char *command) { return popen(command, "r"); }
static void closeCommand(FILE *output) { pclose(output); }

#endif

// ---------- The same on both ----------

PcSocket pcListen(int port) {
  if (!startSockets()) {
    return PC_NO_SOCKET;
  }
  const Handle listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  allowPortJustLeft(listener);
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_port = htons((unsigned short)port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this PC alone
  if (bind(listener, (const sockaddr *)&address, sizeof(address)) != 0 || listen(listener, SOMAXCONN) != 0) {
    pcClose(listener);
    return PC_NO_SOCKET;
  }
  return listener;
}

PcSocket pcAccept(PcSocket listener) {
  const Handle browser = accept((Handle)listener, nullptr, nullptr);
  if (browser == (Handle)-1) {   // (INVALID_SOCKET on Windows)
    return PC_NO_SOCKET;
  }
  const int noDelay = 1;   // a frame leaves at once
  setsockopt(browser, IPPROTO_TCP, TCP_NODELAY, (const char *)&noDelay, sizeof(noDelay));
  return browser;
}

int pcReceive(PcSocket from, char *data, int size) { return (int)recv((Handle)from, data, size, 0); }

int pcSend(PcSocket to, const char *data, int size) { return (int)send((Handle)to, data, size, SEND_FLAGS); }

std::string pcOutputOf(const std::string &command) {
  std::string printed;
  if (FILE *output = openCommand(command.c_str())) {
    char part[4096];
    for (size_t size; (size = fread(part, 1, sizeof(part), output)) > 0;) {
      printed.append(part, size);
    }
    closeCommand(output);
  }
  return printed;
}
