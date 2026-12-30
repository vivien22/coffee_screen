# bridge/ (the ESP32 bridge): rules for the assistant

The common rules of the repository (git, "pousse", commits, languages, the version, `tools/check.sh`) are in the `CLAUDE.md` at the
root; these are the rules of the bridge. Since 2026-12-09 the bridge is the folder `bridge/` of the repository coffee_screen (it was the
repository esp32_bridge, archived), beside the machine in `machine/`. It is a PlatformIO project of its own: run `pio` from `bridge/`.

- **Everything is in English**: code, comments, messages, documentation, commit messages (the same as the machine).
- The library is `lib/TimemoreDot`. `TimemoreDotProtocol.*` has no Arduino in it and is tested on the PC (`./test/run.sh`); keep it
  that way, and add a test for every change of the protocol layer. `TimemoreDot.*` is the NimBLE-Arduino 1.4.x client (the API of
  NimBLE-Arduino 2.x is different: do not upgrade without porting).
- The protocol comes from the Decaid plugin and the Dot driver of esp-arduino-ble-scales (see README.md). Do not change what is sent
  to the scale (the frames, the order, the delays of `configureScale()`) without a confirmation from real hardware: the Dot is picky.
- Never tare on connect (the user's tare is kept).
- A link with nothing received for 10 s is closed (`MuteGuard`, decided by the user 2026-12-30).
- The board is the Seeed Studio XIAO ESP32-S3 Plus (ESP32-S3R8, 16 MB of flash: a Puya chip, JEDEC ID 0x852018 on `/status`; it replaced
  the ESP32-S3 NANO N16R8 the bridge started on, same memory): native USB (no USB-to-serial chip), so `Serial` is the USB-Serial-JTAG
  CDC (`ARDUINO_USB_CDC_ON_BOOT=1`); octal PSRAM, so GPIO 35 to 37 are not usable; 3.3 V pins only.
- Decided by the user 2026-12-24, do not change unasked: `/update` accepts EVERY image of the R4 that passes the checks in place, with or
  without `COFFEE_VERSION` (its version is then "unknown"), and a pending image is written when the R4 comes back even if a newer
  firmware was flashed from a PC meanwhile.
- Decided by the user 2026-12-24: a route that makes the machine or the scale act begins with `actionAllowed()` (POST and the header
  `X-Coffee: 1`, no password), never an `Access-Control-Allow` header. A new route is added to `test/test_action_request.cpp`.
  Every route goes through the `on()` of `PieceWebServer`, which refuses the names that are not the bridge's (`HostName.h`).
- Its board becomes the ESP32 of the machine (decided by the user 2026-12-29, there is no second XIAO). The ESP32-S3 NANO N16R8, same firmware but a radio about 28 dB weaker, probably takes
  the place of the bridge for a time; without it the bridge no longer runs. Two boards of the name `coffee-screen` are never on together. `machine/tools/esp32_deploy.py save` copies it whole
  first, `putback` puts it back.
- The demo (`src/main.cpp`) prints on the serial line: keep it a thin layer on top of the library API.
- Before telling that something works: build it (`pio run -e esp32s3`) and run `./test/run.sh`. The real Dot is used every
  day on the bridge; what was only tried with the false one (`tools/fake_dot`) or on the PC: say so when it matters.
- `src/bridge` (env `esp32s3_bridge`, started 2026-12-08): the board as USB HOST of the Nano R4 of the coffee machine (`machine/`),
  through its console (`j`, `s`, `w <grams>`), with a web page and updates over the Wi-Fi (env `esp32s3_bridge_ota`). `lib/UsbCdcHost`
  is our own small CDC-ACM host (the Arduino core has no driver); `CdcDescriptor.*` is pure C++ (`test/test_cdc.cpp`). Never set 1200
  baud on the R4 except in `rebootToBootloader()`: with DTR low it reboots into its bootloader. `wifi_secrets.h` is never committed. The journal page is
  `web/journal_viewer.html` at the root of this repository (the only copy, embedded at every build by `tools/embed_page.py` with `web/bridge_shim.js`: `/`
  serves it, `/status` the bridge page); a change of the page is a change of the machine AND of the bridge (both read it). Done: the journal, the scale
  weights to the R4, the tare on its line TARE, `/command` and `/state` for the phone app (README). `/command?c=...` accepts EVERY console line of the R4
  (asked by the user 2026-12-11: `b`, `d`, `e`, `c ...`, ...): those of the app and `p` keep their end marker (kinds 1 to 3), any other printable
  line is kind 4, answered when the R4 has been quiet for 400 ms (`commandKind`). The console of `/status` does NOT use it (2026-12-11, asked by the user: a test like `c filter` has silences): it
  sends with `POST /send?c=` (answers at once) and follows `/console?since=N` (the last 16 KB the R4 said, in a ring with a count of the bytes; the
  answer carries `X-Next`, the position to ask next, and `X-Lost`), every 400 ms. R4 update by DFU over the Wi-Fi (POST /update),
  VALIDATED on the machine 2026-12-08 (twice, ~8 s, settings kept). The bootloader 2341:0374 has two alternate settings (CodeFlash,
  DataFlash): its DFU functional descriptor follows the second. The write order (first page last, bootloader restarted before a retry, `updateR4()`)
  is newer and NOT yet tried on the machine: trial plan at the end of README.md; the rules of the bootloader are at the top of `test/FakeBootloader.h`. An image sent while the R4 is absent is kept PENDING and written when it
  comes back (2026-12-09, validated on the machine), with a copy in LittleFS (`/pending.bin` + `/pending.txt`: tries, version) so a restart of the bridge keeps it (2026-12-09, VALIDATED: power cut of the bridge, then written at the R4 start). Versions: the R4 answers `v` with `VERSION <v>` and holds `COFFEE_VERSION=<v>`
  in its image (written by `machine/src/console/SerialConsole.cpp`: the two sides change together, in the same commit). The version
  of the bridge is the last commit that touches `bridge/` or the page (`tools/version.py` at the root). Planned next: a stored journal.
