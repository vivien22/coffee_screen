# The ESP32 bridge (bridge/)

The ESP32-S3 between the coffee machine (its Arduino Nano R4, `machine/` of this repository) and the rest: the Timemore Dot scale and the Wi-Fi
(see "Bridge to the coffee machine" below). It was `esp32_timemore_dot`, the scale library and its demo, which it still holds.

A Bluetooth LE client for the **Timemore Dot** (TES017) coffee scale, for the ESP32 (Arduino framework, PlatformIO / VS Code).

- **A demo program** (`src/main.cpp`) that connects to the scale and prints the weight, the flow rate, the timer and the battery on
  the serial line, as soon as the board is plugged into the PC. It also takes one-letter commands (tare, timer, power off).
- **A library** (`lib/TimemoreDot`) that does the work, to be used in another project.

> Status: in use with a real Dot, on the bridge of the coffee machine; the protocol layer is tested on the PC. The protocol comes from
> published sources (below). What has not been tried on the real scale is said where it is described. If something does not connect,
> see [Troubleshooting](#troubleshooting).

## Quick start

1. Install [VS Code](https://code.visualstudio.com/) and its **PlatformIO IDE** extension, and open this folder.
2. Plug the ESP32-S3 board into the PC with its USB port (the first upload may need the BOOT button held while plugging).
3. Build and upload: `pio run -e esp32s3 -t upload` (or the PlatformIO buttons of the status bar).
4. Open the serial monitor: `pio device monitor`. Switch the scale on; it is found, connected and you see:

```
[TimemoreDot] State: scanning
[TimemoreDot] Scale found: aa:bb:cc:dd:ee:ff
[TimemoreDot] State: connecting
[TimemoreDot] State: connected
[   3.412 s]      0.0 g | flow    0.0 g/s | timer    0 s | battery 87 %
[   4.020 s]     12.3 g | flow    4.1 g/s | timer    0 s | battery 87 %
```

One line is printed for each change of the weight, and one every second otherwise. For lines to paste in a spreadsheet, build with
`-DCSV_OUTPUT=1` (`milliseconds,grams,grams_per_second,timer_seconds,battery_percent`).

Commands typed in the monitor: `t` tare, `s` start the timer, `x` stop it, `r` reset it, `b` ask for the battery, `o` power off
the scale, `f` forget the pairing keys, `v` list the Bluetooth devices that are seen (to find what the scale advertises), `h` help.

While the scale is not connected (switched off, out of range, connected to a phone), a line is printed every 5 seconds:
`waiting for the scale (scanning, N advertisements seen)`. That is the normal state without the scale.

The board is the **Seeed Studio XIAO ESP32-S3 Plus** (it replaced the ESP32-S3 NANO N16R8 the bridge started on, which has the same
memory): an ESP32-S3R8 (8 MB of octal PSRAM) with 16 MB of external flash, a Type-C port, BOOT and
RESET buttons, 3.3 V pins (never connect a 5 V signal to them). Its Type-C port goes **straight to the USB pins of the chip**: there is no
USB-to-serial chip on the board. So the serial line is the
USB-Serial-JTAG of the chip (a CDC device: no driver, no baud rate to set), which is what the build flags `ARDUINO_USB_MODE=1` and
`ARDUINO_USB_CDC_ON_BOOT=1` select. If an upload does not start: hold BOOT, press and release RESET, release BOOT, upload again.

The reset that esptool does after an upload leaves this board in its bootloader ("waiting for download"): the program would only start
after a press on RST. `tools/upload_reset.py` (a PlatformIO post-upload script) resets the chip itself, with DTR and RTS set low
before the port is opened, so the program starts right after the upload. The same reset can be done by hand in Python with pyserial. For
another board, change the `[env:esp32s3]` section of `platformio.ini` (with a USB-to-serial chip, use `ARDUINO_USB_MODE=0` and
`ARDUINO_USB_CDC_ON_BOOT=0`).

## Live viewer on the PC

`tools/dot_viewer.html` is a single page (no install, no network) that draws what the scale reports **in real time**: the weight and
the flow rate on a scrolling chart, and the weight, flow, scale timer, battery, peak and sample rate as numbers.

1. Flash the demo program and **close the PlatformIO serial monitor** (only one program can hold the port).
2. Open `tools/dot_viewer.html` in **Chrome or Edge** (it reads the serial port with the Web Serial API) and press **Connect**.
3. Choose the port of the board. The page reads the lines of the demo program (the text format, or the CSV one with
   `-DCSV_OUTPUT=1`) and shows the serial log of the library (`scanning`, `connecting`, `connected`...) in the status.

You can choose the time window (10 s to 10 min, or all), pause and resume the chart, hover it for the exact values, send the tare and
the timer commands with the buttons, and **download everything as a CSV**. The **Demo** button plays a simulated pour-over, to try the
page without a board. The board may restart when the page opens the port (the library then connects again by itself).

## Using the library in another project

To use it in another project, copy the folder `lib/TimemoreDot` into its `lib` folder (since the bridge moved into a folder of this
repository, a git URL in `lib_deps` no longer finds it), and in its `platformio.ini`:

```ini
[env:myboard]
platform = espressif32@6.9.0
framework = arduino
lib_deps =
    h2zero/NimBLE-Arduino@1.4.3
```

Then:

```cpp
#include <TimemoreDot.h>

TimemoreDot dot;

void setup() {
  Serial.begin(115200);
  dot.setLog(&Serial);        // optional: what the library does
  dot.begin();                // starts the search; dot.begin("aa:bb:cc:dd:ee:ff") uses that scale only
}

void loop() {
  dot.update();               // runs the connection: call it on every pass

  TimemoreDot::Reading r;
  if (dot.takeReading(r)) {   // true once for each new sample
    Serial.printf("%.1f g, %.1f g/s, timer %u s\n", r.grams, r.gramsPerSecond, r.timerSeconds);
  }
  // dot.isConnected(), dot.batteryPercent(), dot.tare(), dot.startTimer() ...
}
```

### API

| | |
|---|---|
| `begin(address = nullptr)` | starts the Bluetooth stack and the search; with an address only that scale is used |
| `end()` | disconnects and stops |
| `update()` | runs the connection (scan, connect, reconnect); blocks for a few seconds while it connects |
| `isConnected()`, `state()`, `stateName(s)` | `STATE_IDLE`, `STATE_SCANNING`, `STATE_CONNECTING`, `STATE_CONNECTED`, `STATE_RETRY_WAIT` |
| `takeReading(r)` | true once for each new sample; fills `r` |
| `reading()` | a copy of the latest sample (`sequence == 0`: none yet) |
| `Reading` | `grams`, `gramsPerSecond`, `timerSeconds`, `flags`, `timestampMs`, `sequence` |
| `batteryPercent()` | percent, `-1` while unknown |
| `tare()`, `startTimer()`, `stopTimer()`, `resetTimer()`, `requestBattery()`, `powerOff()` | commands; false if not connected |
| `onReading(callback, context)` | called for each sample, in the Bluetooth task: keep it short |
| `setLog(&Serial)` | where the messages of the library go |
| `forgetBonds()` | erases the pairing keys kept by the ESP32 |

The readings are copied under a lock, so `loop()` can read them while the Bluetooth task receives. The library reconnects by
itself when the link is lost (the scale switched off, out of range...): the scan starts again after one second.
A link that stays open but says nothing for 10 s is closed too, and the scale looked for again (`MuteGuard`; a real Dot sends 9.5 to 9.6
weights a second, also at rest). Without it a scale that hangs stayed "connected" for ever, with its last weight. Measured
2026-12-30 with a false scale: left 10.0 and 10.1 s after its last weight. The real Dot ended its link by itself after 10 min 25 s at rest.

## How it works

The Dot is a Bluetooth LE peripheral with the GATT service `FFF0`: notifications on `FFF1` (the readings) and writes on `FFF2`
(the commands). Everything is in frames, big-endian:

```
A5 5A | class | type | payload length (2) | payload | CRC (2)
```

The CRC is CRC-16/MODBUS (initial value `0xFFFF`, reflected polynomial `0xA001`). The commands carry it; the notifications of the
scale do not (`00 00`), so the parser trusts the magic bytes and the length only.

| Command (class `03`, to `FFF2`) | Frame |
|---|---|
| tare | `A5 5A 03 0D 00 00 64 D1` |
| timer start / stop / reset | `A5 5A 03 02 00 01 01\|02\|03 CRC` |
| unit: gram | `A5 5A 03 06 00 01 00 E8 A7` |
| mode: standard weighing | `A5 5A 03 08 00 02 01 00 EB 31` |
| battery query (class `02`) | `A5 5A 02 05 00 00 5A 51` |
| power off | type `0B` |

| Report (class `01`, or `02` for the answer to a query, from `FFF1`) | Payload |
|---|---|
| `01` weight | int32 weight in tenths of g, int16 flow in tenths of g/s, uint16 timer in seconds, one overload byte |
| `05` battery | bar count, percentage |
| `06` unit | 0 gram, 1 ounce (sent when it changes) |

What the library does on connect: it finds the scale (its name is `TIMEMORE_Dot...`, or contains `TES017`; or a name with `dot` and
the service `FFF0`), connects (three attempts: the scale can keep its end of an old link open), **secures the link** (the Dot only
streams on an encrypted link: bonding, no PIN), subscribes to `FFF1`, then sends "gram", "standard mode" and one battery query.
It never tares by itself.

The overload byte (byte 8 of the weight report, `Reading::flags`) is 1 when the positive or negative limit of the scale is
exceeded (official protocol); the library drops such a sample.

If the scale reports that its unit is no longer the gram, the library drops the samples and writes "gram" again (every second until
the scale confirms). This has not been tried on a real Dot yet. The "standard mode" command (type `08`) is not in the official
protocol: it comes from the third-party drivers.

### Other Timemore scales

The Beanconqueror app (GPL-3.0, `src/classes/devices/`) has three Timemore drivers. Two of them are this protocol; the third is another one:

| Scale | Service / characteristics | Protocol |
|---|---|---|
| Dot (TES017), Basic 3 (TES016) | `FFF0`: `FFF1` notifications, `FFF2` commands (write without response) | the frames above: the two drivers are the same code, they only differ by the name they look for |
| "Timemore Scale" (older, name contains `timemore scale`) | `181D`, notifications on `2A9D`, commands on `553F4E49-BF21-4468-9C6C-0E4FB5B17697` (write with response) | no frames: tare = `00`, timer start / stop / reset = `08` / `09` / `0A`; the notification holds **two weights**, int16 little-endian in tenths of g at bytes 1 to 2 and at bytes 5 to 6 |

What Beanconqueror does at connect (Dot): on Android it asks for an **MTU of 247** (a failure is ignored), subscribes to `FFF1`, waits 500 ms,
sends "gram", waits 200 ms, sends "standard mode". That is what this library does too (the same pauses), except for the MTU request: a
frame is 15 bytes, so the default MTU is enough, but a notification may carry several frames and Beanconqueror's parser expects that (so does
`FrameParser`). `NimBLEDevice::setMTU(247)` before connecting would do the same here; it is not done, to keep what is sent to the scale as it
was tested. Beanconqueror reads only the weight (and the battery from byte 2 of a `05` report); it ignores the flow, the timer and the
flags byte (no more information there about its meaning), and it never asks for the battery, never powers the scale off and does no explicit
bonding (nothing in its code: on Android the pairing may happen by itself when the scale asks for an encrypted link, which an ESP32 client has to do on purpose, as here).

## Troubleshooting

- **Nothing is found**: the scale must be on and not connected to a phone (a Dot talks to one device at a time). Close the official
  Timemore app on the phone. If it advertises without a name, give its address to `begin("aa:bb:cc:dd:ee:ff")`.
- **"Securing the link failed"**: the ESP32 may keep pairing keys that the scale no longer knows (after a factory reset of the
  scale). Send `f` in the monitor (or call `forgetBonds()`), then switch the scale off and on.
- **It connects but no weight comes**: the link is probably not encrypted. Look at the log; tell me what it says.
- **No serial output**: the serial line is the native USB of the chip. Open the monitor (or the viewer) after the board has restarted;
  in the monitor, DTR and RTS are not toggled (`monitor_dtr = 0`, `monitor_rts = 0`), which would reset the chip.
- **The Basic 3 Link** (TES016) uses the same protocol: the Beanconqueror app drives it with exactly the same code as the Dot (same service,
  same frames, same CRC), which confirms the reports of others. It advertises `Basic3 Link`. Not tested here: give its address to `begin()`
  to try (`isBasic3Name()` recognises its name, the library does not connect to it by itself).

## Tests

`./test/run.sh` builds and runs the tests of the protocol on the PC (any `g++`): the command frames are compared with the published
ones byte for byte (which checks the CRC), the notifications are decoded, and the byte stream is cut, glued and filled with garbage.
GitHub Actions runs them, and builds the firmware, on every push.

## Layout

```
lib/TimemoreDot/src/TimemoreDotProtocol.*   frames, CRC, parser, decoding (no Arduino: tested on the PC)
lib/TimemoreDot/src/TimemoreDot.*           the Bluetooth client (NimBLE-Arduino): scan, connect, secure, subscribe, reconnect
src/main.cpp                                the demo: serial output and commands
tools/dot_viewer.html                       the live viewer for the PC (Web Serial, one page)
library.json                                makes the repository usable as a PlatformIO library (lib_deps = the git URL)
test/                                       the host test
```

## Sources and licence

The protocol is the one of Timemore's published *Black Mirror SCALE BLE Protocol* (v1.0.3,
[open-scale-protocol](https://github.com/TIMEMORE-COFFEE/open-scale-protocol/)), as used for the Dot by the
[Decaid plugin](https://github.com/Sofronio/decaid-timemore-dot), by the Dot and Basic 3 drivers of
[Beanconqueror](https://github.com/graphefruit/Beanconqueror) (read to compare, nothing copied: it is GPL-3.0) and by the Dot driver of
[esp-arduino-ble-scales](https://github.com/gaggimate/esp-arduino-ble-scales) as used by
[GaggiMate](https://github.com/gaggimate/gaggimate). The Bluetooth client follows the structure of that driver (MIT licence,
Copyright (c) 2023 kstam); the library here is written for the Dot only, without the plugin registry of that project.

PolyForm Noncommercial 1.0.0 (no commercial use), as the whole repository: see [LICENSE](../LICENSE). Until 2026-12-09 the
bridge was a repository of its own (github.com/vivien22/esp32_bridge, archived) under the MIT licence; the copies taken then keep it.

## Bridge to the coffee machine

`pio run -e esp32s3_bridge` builds a second program: the board is the USB host of the Arduino Nano R4 of the coffee machine.

- **Scale:** it connects to the Timemore Dot and sends each weight to the R4 (`w 36.4`), so an extraction can stop on the weight.
  When the scale connects, the bridge first sends its battery to the R4 (`a 80`, percent; the R4 shows it for 1 s), then the weights.
  When the R4 prints the line `TARE` (its start button, or a short push of its encoder), the scale is tared.
- **Journal page:** http://coffee-screen.local is the journal page of the machine (the curves, every extraction, the settings, the
  weight and the Tare button), from a PC or a phone on the same Wi-Fi, no cable. The page is `web/journal_viewer.html` at the root of
  this repository (the only copy); `web/bridge_shim.js` links it to the bridge; `tools/embed_page.py` puts both, compressed, into the
  firmware at every build. A change of the page changes the version of the bridge: `tools/check.sh deploy` (at the root) updates it.
- **Bridge page:** http://coffee-screen.local/status shows the R4, the scale, the Wi-Fi, the R4 update and the journal as text.
  At the bottom, the console of the R4 with the list of its commands: a click puts one in the field, `Send` sends it.
  The phone app opens it inside itself (its link "Coffee bridge: state and R4 update"), on the Wi-Fi as below, with its console; what asks
  for the update password (sending a firmware, cancelling a pending one) does not work there, and says so: from a PC.
- **What makes the machine or the scale act** (`/command`, `/send`, `/tare`) wants a `POST` with the header `X-Coffee: 1`, for example
  `curl -X POST -H "X-Coffee: 1" "http://coffee-screen.local/command?c=v"`; else 405 (not a POST) or 403 (no header), with one line
  that says so. No password: any program on the Wi-Fi can send it, but a page of another site opened in a browser cannot (the browser
  would first ask the bridge, which never allows it). The rule is in `src/bridge/ActionRequest.h`; `test/test_action_request.cpp`
  wants a rule for every route. The routes that only read stay plain `GET`; those that write a firmware or the app want the password.
- **The names it answers to:** `coffee-screen.local`, `coffee-screen`, or any numeric address (so the address always works, also after it has
  changed), with or without a port. A request whose `Host` header has another name gets 403 and one line with the addresses to use, on every
  route, those that read too; nothing is kept of an upload. It stops DNS rebinding: a hostile site whose own name leads to the
  address of the bridge would be taken by the browser for the site itself, and the header above would not stop it. The names a
  router makes (`coffee-screen.home`...) are refused: use one of those above. Without the header `Host` (no browser does that) the request
  is accepted. The rule is in `src/bridge/HostName.h` (`test/test_host_name.cpp`).
- **For the phone app** (`app/` of this repository; it calls the bridge on the Wi-Fi of the
  phone even when the mobile data is the default network of Android):
  - `POST /command?c=<cmd>`: a console command of the app (`j`, `s`, `s @N`, `s [@N ]name value`, and `p`: the performance line of the R4, `PERF loop max ... ms | screen max ... ms | ...`; it starts the maxima again), answered with the text of the R4
    (200; 206 if cut; 400 for what is not one printable line of 1 to 39 characters; 503 without the R4; 504 without an answer).
    Any other line of the console is accepted too, its answer ends when the R4 has been quiet for 400 ms: among them the gestures of the user (`g start`, `g stop`,
    `g turn 3`..., `machine/docs/DOCUMENTATION.md`), which run the pump: `curl -X POST -H "X-Coffee: 1" "http://coffee-screen.local/command?c=g%20start"`.
    A line is sent once, never again after a timeout nor kept for an R4 that is off (`test/test_command_once.cpp`). A 504 does not say that the R4 did not receive it: send `g stop` if in doubt;
  - the last complete journal (`j`) read from the R4 is kept in the PSRAM and in the flash (LittleFS, `/journal.txt`). When the
    R4 is off or does not answer, `j` gets that copy (200) with the header `X-Journal-Time` (the time of the read, seconds since
    1970 from NTP, 0 if unknown); the page and the app show its date. The bridge also reads the journal by itself when the R4
    connects and when it prints the line `NEWSHOT` (a line of the journal and its curve were written). The settings are not kept;
  - `GET /state`: JSON `{"r4":true,"scale":"connected","grams":36.4,"battery":80,"weightsSent":..,"weightsFailed":..,"rssi":-84}`,
    `grams` null without a weight, `battery` -1 without the scale;
  - `POST /tare`; `GET /journal` (the same text as the command `j`).
- **Fast curves:** during an extraction the R4 prints a sample every 100 ms, `S <ms> <in> <out> <bar> <g> <pump> <setpoint>
  <celsius> <heat>` (volumes since the start in hundredths of ml, `-` for no value; `S 0 ...` = the first one), then `S END <n>` (keep it:
  the coffee `n` of the journal) or `S DROP`. The lines that start with `S ` are taken out of the text of the R4: they are **not** in
  `/console`, nor in the answer of a command, nor in the copy of the journal. A coffee kept becomes one text file in the flash (LittleFS),
  `/fast-<order>-<n>-<time>.txt`, its samples as printed (`src/bridge/SampleSplit.h`, `FastCurve.h`, `FastFiles.h` and their tests).
  - `GET /fast`: one line per file, newest first: number of the coffee, its time (seconds since 1970, 0 if the clock was not set), size;
  - `GET /fast?n=<number>`: the samples of that coffee; 404 if there is none.
  - 10 files at most and 250 KB together, the oldest replaced (a coffee of 40 s is about 16 KB). Of the flash (3.4 MB) they leave 256 KB
    free for the pending R4 image and the copy of the journal, and give way (oldest first) to these and to an APK sent.
  - The journal page served by the bridge draws the coffee selected with its fast curve when there is one (not the page of the phone
    app, nor the one opened from a file).
- **Trace of the boiler:** after its console line `t 1` the R4 prints a line `T ...` for each step of the boiler regulator, 4 per second
  (`machine/docs/DOCUMENTATION.md`; off after its restart). The lines that start with `T ` are taken out as the samples are, and kept in a
  ring of 2 MB in the PSRAM: about 3 h, the oldest go first, nothing after a restart of the bridge (`src/bridge/TraceRing.h`, `test/test_trace_ring.cpp`).
  When the R4 connects again a line `# <seconds since 1970, 0 if unknown>` is added, its clock may have started again.
  - `GET /temp?from=<N>`: the whole lines from the byte `N` on (0: the oldest), 16 KB at most. `X-Next`: the position to ask next, `X-Total`: up to
    date when `X-Next` is equal to it, `X-Lost: 1`: some of the text between `N` and this answer is gone.
  - `machine/tools/mpc/fetch_trace.py` makes a CSV of it.
- **Last starts:** at the top of `GET /log`, the last 20 starts, oldest first, one line each: a start number that goes on counting, the
  reset reason (a restart of the bridge because its loop was frozen is told apart from an update), how long the run before lasted
  (`unknown` after a power cut), the date if the clock was still set (after a software restart or a crash), the bridge version. Kept in
  NVS, apart from the event log: it survives a power cut and no event can push it out. One write per start
  (`src/bridge/BootHistory.h`, `test/test_boot_history.cpp`).
- **Event log:** then, in the same page, the last 90 events, oldest first, each with its boot number and uptime:
  Wi-Fi association, IP, disconnections (with the reason, repeats counted), weak signal (< -82 dBm), scale Bluetooth messages (state
  changes, failed connections), USB state of the R4, failed weights, R4 update steps, low memory, and at each boot the reset reason
  (power on, CRASH, watchdog, BROWNOUT...). Kept in RTC memory: it survives a crash or software restart, not a power loss.
  `lib/EventLog` is pure C++ (`test/test_eventlog.cpp`).
- **Frozen loop:** an upload whose sender goes silent holds the web server of the core for ever. When the loop has not advanced for
  60 s the bridge restarts, with a line in `/log` (`src/bridge/LoopWatch.h`, `test/test_loop_watch.cpp`). Never while the R4 is
  written, the bridge updated, or the bytes of an upload, of the APK download or of any answer (page, journal, log) still pass.
- **Cut request:** a request is given to the web server of the core only once its headers are all there, and a client that sends
  nothing more for 2 s is dropped, so a phone that leaves the Wi-Fi does not hold the others (`src/bridge/HeaderWait.h`,
  `test/test_header_wait.cpp`; the server of the two firmwares: `src/bridge/HeaderWaitServer.h`).
  Known and left: only the first packet can be looked at, so headers cut in a later packet hold the server 10 s (measured), and a
  client that sends them byte by byte as long as it goes on.
- **Silent connection:** the server answers one client at a time. A connection that has sent nothing (browsers open some in advance)
  leaves its place after 1 s when another client waits; alone, it keeps the 5 s of the core. Known and left: a POST whose body does not
  come holds the server 5 s.
- **Load test:** `tools/bridge_stress.py` at the root loads the bridge for hours (reading only) and reports restarts, silences, memory
  and slow requests; `--fake-scale COM<n>` adds a false Dot on a spare ESP32-S3 (`tools/fake_dot`), `--wake` the standby of the R4;
  `tools/app_sim.py` asks beside it what the phone app asks. Night of 2026-12-30: 7.6 h, 68863 requests, no restart, no leak (158 to
  159 KB free in each calm period), no ping lost, 94 connections refused by the full queue, 10 wakings of the R4 out of 10.
- **R4 update over the Wi-Fi:** send the `firmware.bin` of the machine (`machine/.pio/build/nano_r4/firmware.bin`), from the page (user
  `admin`, the OTA password) or with
  `curl --digest -u admin:<OTA password> -F firmware=@.pio/build/nano_r4/firmware.bin http://coffee-screen.local/update`
  (HTTP Digest: the password is proven, never sent; `--digest` makes curl ask the bridge first with an empty body, so the file travels once; with `--anyauth` it travels twice).
  The file must come as a multipart form (`-F`); any other body (`--data-binary`) is refused with 415, here and on `/app`.
  The bridge checks it is a Nano R4 sketch, restarts the R4 into its bootloader (1200 baud, DTR low) and writes it by DFU
  (`updateR4()` in `lib/UsbCdcHost/src/DfuProtocol.*`): about 10 s (8 s measured before the last checks were added); `/state` follows it (`update`, `updatePercent`, `usb`). It is
  `done` once the R4 is back on the USB and answers the version of the image (an image without a version, or a firmware that does
  not answer `v`: back on the USB is enough). The settings and the journal of the R4 (data flash) are kept.
  The answer (202) starts with `STARTED:` when the R4 is there, `PENDING:` when it is absent (the machine is off): the image is
  then kept in the PSRAM, with a copy in the flash (LittleFS, the `spiffs` partition: a restart of the bridge keeps it, with its
  tries), and written 3 s after the R4 comes back. It stays pending until the R4 runs it, 3 tries at most, then it is dropped: send
  it again. A new upload replaces the pending image; `POST /update/cancel` (same user) drops it (also a button on `/status`). After a
  restart of the bridge, `pendingMinutes` counts from that restart.
- **A write that is cut** (see `test/FakeBootloader.h` for the rules of the bootloader, read in its binary):
  - The bootloader starts any sketch whose first word looks like a stack. The first page is therefore erased first and written last:
    a cut write leaves no sketch that starts, the R4 stays in its bootloader (machine switched on again too) and is written again.
  - One moment is left, which the bootloader does not allow to avoid: the programming of that last page (2 KB, some tens of ms by
    estimate). A power cut exactly then may leave a sketch that crashes: see "Trial of the R4 update on the machine" at the end.
  - The bootloader keeps the blocks of a cut write in a buffer that only a restart empties. An R4 found in its bootloader has its
    first page erased and is restarted before the write.
  - The empty block that ends a DFU download is not sent: the bootloader would program its last page twice.
  - A sketch written whole is never erased by a retry: the restart is asked up to 3 times, then the update ends with "switch the
    machine off and on".
- **Why DETACH is enough** (checked 2026-12-24). After the last block the bootloader is in the state dfuDNLOAD-IDLE, and DETACH is
  sent from there, without an ABORT before it:
  - TinyUSB 0.17.0, the version named by the README of arduino-renesas-bootloader, `src/class/dfu/dfu_device.c`,
    `dfu_moded_control_xfer_cb()`, lines 253 to 262. No state is looked at (`DNLOAD`, below it, does: `TU_VERIFY(_dfu_ctx.state == ...)`):
    `case DFU_REQUEST_DETACH: if ( stage == CONTROL_STAGE_SETUP ) { tud_control_status(rhport, request); }
    else if ( stage == CONTROL_STAGE_ACK ) { if ( tud_dfu_detach_cb ) tud_dfu_detach_cb(); } break;`
  - arduino-renesas-bootloader, `src/main.c`, `tud_dfu_detach_cb()`: it runs `tud_task()` for 100 ms, then `NVIC_SystemReset()`. It
    neither programs nor erases, and looks at no state.
  - The binary that ships for the Nano R4 (`bootloaders/NANOR4/dfu_nano.hex` of the Arduino core 1.6.0) does the same: the table of the
    requests at 0x2716 sends DETACH to 0x2722, which answers at the setup stage and calls 0x16D8 at the ACK stage; 0x16D8 waits
    100 ms and writes 0x05FA0004 (SYSRESETREQ) to the AIRCR register. No state is read on the way.
  - Not proven without the board: that the R4 comes back on the USB of this bridge after it. That is step 1 of the trial below.
- **The phone app over the Wi-Fi:** `POST /app` (user `admin`, the OTA password) keeps one APK in the flash (LittleFS,
  `/app.apk`, 3 MB at most with the other files, about 100 KB since 2026-12-29; the fast curves give way to it), `GET /app.apk` gives it back and `/state` tells its MD5 (`appMd5`, empty without
  one). `tools/check.sh deploy app` sends it; the app offers to install it when it is not the one it runs. The web server answers
  nothing else during the two transfers. The first time, Android asks to allow the app to install apps (on Samsung the "Auto
  Blocker" may also have to be off), and it only takes an APK signed with the same key (the same PC).
- **Versions** (on `/status`, in `/state`, and the bridge's at each boot in `/log`): `bridgeVersion`, from git at the build
  (`tools/version.py` at the root of the repository writes `src/bridge/version.h`, not committed: `<hash>[+dirty] <date and time of
  the commit>`, the last commit that touches the bridge or the journal page, `custom_version_paths` of `platformio.ini`); `r4Version`, the answer
  of the R4 to the console command `v` (line `VERSION <version>`), asked 2 s after it connects, `unknown` for a firmware that does
  not answer it, the last one seen while the R4 is off; `pending`, the version of the pending image (the text
  `COFFEE_VERSION=<version>` ended by a zero in the firmware, `unknown` without it) or null, with `pendingMinutes` and
  `pendingTries`. A version is letters, digits and ` .:+_-` only.

1. Copy `src/bridge/wifi_secrets.example.h` to `src/bridge/wifi_secrets.h` and fill it in. A second network is optional (`WIFI_SSID_2`,
   and `WIFI_PASSWORD_2` if its password differs): with no order of preference, the bridge scans at start-up and after 10 s
   without a connection. It remembers, from one start to the next, the access point it was last connected to, and joins it again
   unless it is heard below -75 dBm while another is at least 10 dB better (or it did not connect at the previous try); without
   one, it joins the known access point it hears best. Every access point heard of the known networks is written in the log (but for the repeats of a scan that finds nothing better: the first one only, then one line with their count before the next change, or every 6 h; `src/bridge/RoamRepeats.h`). While connected, every 5 min and only when the signal is
   bad (below -75 dBm), it scans again and moves to a known access point heard at least 10 dB better (never during an update of
   the R4 or of the bridge); a good signal is never left.
2. First upload by USB: `pio run -e esp32s3_bridge -t upload`.
3. Wiring: the USB cable to the R4 with its VBUS wire cut, both boards fed by the same 5 V supply (common ground). Disconnect the 5 V of
   the supply from the ESP32 board before plugging it into a PC.
4. Later updates go over the Wi-Fi: `pio run -e esp32s3_bridge_ota -t upload` (if the name is not found, add
   `--upload-port <IP>`; with a weak signal, retry).

### Trial of the R4 update on the machine

To do before this sequence is relied on: it is tested only against a simulation. The reset button of the R4 must be in reach, and a
PC with a USB cable near. Keep `http://coffee-screen.local/status` open (reload it), and `/log` for the steps.

How to recover, at any step:
- The R4 does not come back: double tap its reset button (its LED fades in and out: it is in its bootloader). A pending image is then
  written by itself; otherwise send the update again.
- Still nothing: plug the R4 into the PC, double tap its reset, and run `pio run -t upload` in `machine/`.

0. **Install the new bridge first.** `tools/check.sh deploy` writes the R4 BEFORE it updates the bridge: a new update sequence is
   only used at the following write of the R4. Run `sh tools/check.sh deploy bridge app`, check the version of the bridge on `/status`,
   then `sh tools/check.sh deploy r4` (or the page, as below) for step 1.
1. **Normal update.** Machine on, send a firmware of another version. The page says "restarting the R4 into its bootloader", "writing"
   with a percentage that goes up to 100 %, "written, the R4 restarts", then "done: the R4 runs its new firmware". The version of
   the R4 is the new one, nothing is pending any more, the settings and the journal of the machine are unchanged.
2. **R4 already in its bootloader.** Double tap its reset, wait for "State: in its bootloader", send the update. The page says
   "restarting the bootloader of the R4" first, then the same as in step 1. If it says "the bootloader did not restart", stop the
   trial: the new preparation does not work on the real bootloader.
3. **Machine switched off in the middle of a write.** Send an update, switch the machine off near 50 %. The page says "try 1 of 3
   failed: ...; tried again when the R4 is back", the image is pending. Wait 10 s, switch on: the R4 must come "in its bootloader",
   without any double tap, and 3 s later the write starts again up to "done". The screen of the machine stays black until then.
4. **Bridge power cut in the middle of a write**, the machine left on. Send an update, cut the power of the bridge near 50 %, give it
   back. The page says the image is pending with 1 try used, then "restarting the bootloader of the R4", "writing", "done". The version
   of the R4 is the new one: this is the case that used to write a shifted image.
5. **Sent again while in the bootloader.** As in step 3, but before switching on, press "Cancel the pending update". Switch on: the
   R4 waits in its bootloader and nothing is written. Send the update: the same as in step 2.

After the steps, make a flush and check the settings: the machine works as before.
