/*
  UsbConsoleXiao: the USB port as the destination of the console (platform/ConsoleOut.h), in place of the one of ConsoleOut.cpp, whose
  Serial.flush() does not mean the same on this chip.

  Serial is here the USB Serial/JTAG of the ESP32-S3 (HWCDC of the Arduino core 2.0.17, read in its source):
    - its flush() waits for the reader as long as it takes something, then THROWS AWAY all that is not sent yet once its time limit has passed
      without progress. Nothing has to be flushed: write() starts the sending, and the interrupt goes on with it. So flush() does nothing here;
    - its write() only waits when there is no room for the text, and ConsoleOut never writes more than room(). The time limit is a second net under
      that, and it is 1 ms, NEVER 0: with 0 the count of the tries goes under 0 (unsigned) and write() never returns when its buffer is full and the computer
      reads nothing (seen on the board 2027-01-02, with its test program). With 1 it gives up after about 1 ms, and the end of the text is lost. The limit
      is also the wait for the lock of the port, which only the loop takes: free each time;
    - without a computer nothing empties its buffer: room() would soon be 0, and every answer would wait for its whole budget. So without
      one there is always room, and the text is lost, as on the Nano R4 before a monitor opens the port.
*/

#pragma once

// Call it before Serial.begin() (SerialConsole::begin()): the sizes of the buffers are only taken there
void usbConsoleBegin();

class ConsoleDestination;
ConsoleDestination &usbConsole();   // for whoever sends the console to another place too (link/ConsoleTee.h)
