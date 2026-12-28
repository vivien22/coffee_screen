/*
  ConsoleSource: another way into the console than its serial line, a line at a time. On the ESP32: the web server (link/LineMailbox.h). The lines go
  through the same reader (console/SerialConsole.h), so they mean the same, are refused in the same cases and are answered by the same code.
*/

#pragma once

class ConsoleSource {
  public:
    // The next character of the line being read, its newline included; -1: none now. lineMayStart: a new line may start (nothing else is half read).
    // Called by the main loop: it never waits.
    virtual int read(bool lineMayStart) = 0;

  protected:
    ~ConsoleSource() {}
};
