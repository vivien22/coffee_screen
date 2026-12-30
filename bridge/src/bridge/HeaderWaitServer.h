// The web server of the core, but a request goes to it only once its headers are all there (HeaderWait.h). Shared by the bridge and by
// the machine on the ESP32 (machine/src/link/WebXiao.cpp): each derives its own server from it.
#pragma once
#include <WebServer.h>
#include <lwip/sockets.h>
#include "HeaderWait.h"

class HeaderWaitServer : public WebServer {
  public:
    using WebServer::WebServer;

    void handleClient() override {
      if (_currentStatus == HC_NONE) {
        _currentClient = _server.available();
        if (!_currentClient) {
          if (_nullDelay) {
            delay(1);
          }
          return;
        }
        _currentStatus = HC_WAIT_READ;
        _statusChange = millis();
        headers_.reset();
      }
      if (_currentStatus == HC_WAIT_READ) {
        static char seen[1024];
        const int received = _currentClient.available();
        const int length = received > 0 ? recv(_currentClient.fd(), seen, sizeof(seen), MSG_PEEK | MSG_DONTWAIT) : 0;
        if (length > 0) {
          const HeaderWait::Verdict verdict = headers_.look(seen, length, sizeof(seen), received, millis());
          if (verdict == HeaderWait::WAIT) {
            return;
          }
          if (verdict == HeaderWait::DROP) {
            _currentClient = WiFiClient();
            _currentStatus = HC_NONE;
            return;
          }
        } else if (received <= 0 && HeaderWait::silentTooLong(_statusChange, millis(), _server.hasClient())) {
          _currentClient = WiFiClient();
          _currentStatus = HC_NONE;
          return;
        }
      }
      WebServer::handleClient();
    }

  private:
    HeaderWait headers_;
};
