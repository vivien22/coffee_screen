// pc: what the PC does differently on Windows and on Linux, all in one place. Apart from the rest also because windows.h and the Arduino stub
// cannot be included together (INPUT, min, max): nothing of the system goes out of here.

#pragma once
#include <string>

// A sleep of 1 ms lasts 1 ms, as near as the system can
void pcSleepsShort();

// ---------- Connections, on 127.0.0.1 only ----------

typedef long long PcSocket;   // a SOCKET, or a file descriptor
static const PcSocket PC_NO_SOCKET = -1;

// PC_NO_SOCKET when the port is taken
PcSocket pcListen(int port);
PcSocket pcAccept(PcSocket listener);
// How many bytes went through; 0 or less once the connection is closed
int pcReceive(PcSocket from, char *data, int size);
int pcSend(PcSocket to, const char *data, int size);
void pcClose(PcSocket connection);

// ---------- Files and programs ----------

void pcMakeFolder(const std::string &path);

// What a command prints
std::string pcOutputOf(const std::string &command);
