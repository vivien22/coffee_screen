// web_server.cpp: see web_server.h

#include "web_server.h"

#include <cstdlib>
#include <thread>
#include <winsock2.h>
#include <ws2tcpip.h>

static HttpHandler answer;

// More than the page ever sends (a journal is 50 KB, a file of many of them 1 MB): what goes over is not the page, and is not kept in memory
static const size_t REQUEST_MAX = 1 << 21;

// Adds what the browser sends to `received`; false once it has closed the connection
static bool receiveMore(SOCKET browser, std::string &received) {
  char part[4096];
  const int size = recv(browser, part, sizeof(part), 0);
  if (size <= 0 || received.size() + size > REQUEST_MAX) {
    return false;
  }
  received.append(part, size);
  return true;
}

static bool sendAll(SOCKET browser, const std::string &data) {
  size_t sent = 0;
  while (sent < data.size()) {
    const int size = send(browser, data.data() + sent, (int)(data.size() - sent), 0);
    if (size <= 0) {
      return false;
    }
    sent += size;
  }
  return true;
}

// The length of the body, from the header of the request (0 without one). The browsers do not agree on the case of the names.
static size_t bodyLength(const std::string &header) {
  static const char NAME[] = "\r\ncontent-length:";
  std::string lower = header;
  for (char &c : lower) {
    c = (c >= 'A' && c <= 'Z') ? c + 32 : c;
  }
  const size_t at = lower.find(NAME);
  return at == std::string::npos ? 0 : strtoul(lower.c_str() + at + sizeof(NAME) - 1, nullptr, 10);
}

// One connection, kept open for the next requests: a new one for each frame would use up the ports of the PC
static void serveConnection(SOCKET browser) {
  std::string received;
  for (;;) {
    size_t headerEnd;
    while ((headerEnd = received.find("\r\n\r\n")) == std::string::npos) {
      if (!receiveMore(browser, received)) { closesocket(browser); return; }
    }
    const std::string header = received.substr(0, headerEnd);
    const size_t bodyStart = headerEnd + 4;
    const size_t length = bodyLength(header);
    while (received.size() < bodyStart + length) {
      if (!receiveMore(browser, received)) { closesocket(browser); return; }
    }

    // "GET /frame HTTP/1.1"
    const size_t pathStart = header.find(' ') + 1;
    const std::string path = header.substr(pathStart, header.find(' ', pathStart) - pathStart);
    const HttpReply reply = answer(path, received.substr(bodyStart, length));
    received.erase(0, bodyStart + length);

    std::string head = reply.type.empty() ? "HTTP/1.1 404 Not Found\r\n" : "HTTP/1.1 200 OK\r\nContent-Type: " + reply.type + "\r\n";
    head += "Cache-Control: no-store\r\nContent-Length: " + std::to_string(reply.body.size()) + "\r\n\r\n";
    if (!sendAll(browser, head + reply.body)) { closesocket(browser); return; }
  }
}

static void acceptBrowsers(SOCKET listener) {
  for (;;) {
    const SOCKET browser = accept(listener, nullptr, nullptr);
    if (browser != INVALID_SOCKET) {
      const BOOL noDelay = TRUE;   // a frame leaves at once
      setsockopt(browser, IPPROTO_TCP, TCP_NODELAY, (const char *)&noDelay, sizeof(noDelay));
      std::thread(serveConnection, browser).detach();
    }
  }
}

bool startWebServer(int port, HttpHandler handler) {
  answer = handler;
  WSADATA data;
  if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
    return false;
  }

  const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_port = htons((unsigned short)port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this PC alone
  if (bind(listener, (const sockaddr *)&address, sizeof(address)) != 0 || listen(listener, SOMAXCONN) != 0) {
    closesocket(listener);
    return false;
  }
  std::thread(acceptBrowsers, listener).detach();
  return true;
}
