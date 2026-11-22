# esp32_timemore_dot: rules for the assistant

- **Everything is in English**: code, comments, messages, documentation, commit messages (the same as the user's other project, coffee_screen).
- The library is `lib/TimemoreDot`. `TimemoreDotProtocol.*` has no Arduino in it and is tested on the PC (`./test/run.sh`); keep it
  that way, and add a test for every change of the protocol layer. `TimemoreDot.*` is the NimBLE-Arduino 1.4.x client (the API of
  NimBLE-Arduino 2.x is different: do not upgrade without porting).
- The protocol comes from the Decaid plugin and the Dot driver of esp-arduino-ble-scales (see README.md). Do not change what is sent
  to the scale (the frames, the order, the delays of `configureScale()`) without a confirmation from real hardware: the Dot is picky.
- Never tare on connect (the user's tare is kept).
- The board is the ESP32-S3 NANO N16R8: native USB (no USB-to-serial chip: its SOP-8 footprint is empty), so `Serial` is the USB-Serial-JTAG
  CDC (`ARDUINO_USB_CDC_ON_BOOT=1`); octal PSRAM, so GPIO 35 to 37 are not usable; 3.3 V pins only.
- The demo (`src/main.cpp`) prints on the serial line: keep it a thin layer on top of the library API.
- Before telling that something works: build it (`pio run -e esp32s3`) and run `./test/run.sh`. It has not been run against a real
  Dot by the assistant: say so when it matters.
- Commit only when asked, push only when asked ("pousse"). End commit messages with the `Co-Authored-By` line given by the session.
