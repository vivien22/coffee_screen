// web_server: the few lines of HTTP that the page of the simulator needs, on 127.0.0.1 only (the sockets themselves: pc.h).

#pragma once
#include <string>

struct HttpReply {
  std::string type;   // the Content-Type; empty = 404
  std::string body;
};

// Answers one request; called from the threads of the server
typedef HttpReply (*HttpHandler)(const std::string &path, const std::string &body);

// Starts to listen, in threads of its own. False when the port is taken (a simulator already runs).
bool startWebServer(int port, HttpHandler handler);
