/*
  UsbConsoleXiao: the USB port as the destination of the console (platform/ConsoleOut.h), in place of the one of ConsoleOut.cpp, whose
  Serial.flush() does not mean the same on this chip.

  Serial is here the USB Serial/JTAG of the ESP32-S3 (HWCDC of the Arduino core 2.0.17, read in its source):
    - its flush() waits for the reader, 100 ms or more; with a time limit of 0 it no longer waits but THROWS AWAY all that is not sent yet.
      Nothing has to be flushed: write() starts the sending, and the interrupt goes on with it. So flush() does nothing here;
    - its write() only waits when there is no room for the text, and ConsoleOut never writes more than room(). The time limit is 0 all the same;
    - without a computer nothing empties its buffer: room() would soon be 0, and every answer would wait for its whole budget. So without
      one there is always room, and the text is lost, as on the Nano R4 before a monitor opens the port.
*/

#pragma once

// Call it before Serial.begin() (SerialConsole::begin()): the sizes of the buffers are only taken there
void usbConsoleBegin();

class ConsoleDestination;
ConsoleDestination &usbConsole();   // for whoever sends the console to another place too (link/ConsoleTee.h)
