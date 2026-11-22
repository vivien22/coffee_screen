# esp32_timemore_dot

A Bluetooth LE client for the **Timemore Dot** (TES017) coffee scale, for the ESP32 (Arduino framework, PlatformIO / VS Code).

- **A demo program** (`src/main.cpp`) that connects to the scale and prints the weight, the flow rate, the timer and the battery on
  the serial line, as soon as the board is plugged into the PC. It also takes one-letter commands (tare, timer, power off).
- **A library** (`lib/TimemoreDot`) that does the work, to be used in another project.

> Status: the code builds and the protocol layer is tested on the PC. The protocol comes from published sources (below) that were
> run against real scales. This project has **not been run against a real Dot yet**: if something does not connect, see
> [Troubleshooting](#troubleshooting) and tell me what the log says.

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
the scale, `f` forget the pairing keys, `h` help.

The board is configured for an **ESP32-S3 N16R8** (16 MB of flash, 8 MB of octal PSRAM, Type-C port, BOOT and RST buttons: the
"ESP32-S3 NANO" boards). Two environments, because the Type-C port can be wired in two ways:

| Environment | When | Serial line |
|---|---|---|
| `esp32s3` (default) | the Type-C port is the native USB of the chip | a USB CDC device, no baud rate to set |
| `esp32s3_uart` | the Type-C port goes through a USB-to-serial chip (CH340, CP210x...) | UART0 at 115200 baud |

If the serial monitor stays empty with the first one, upload the second one (`pio run -e esp32s3_uart -t upload`). The Windows Device
Manager tells: "USB Serial Device" / "USB JTAG/serial debug unit" is the native USB, "USB-SERIAL CH340" or "CP210x" is a bridge. If an
upload does not start, hold BOOT, press and release RST, release BOOT, then upload again. The pins are 3.3 V only: never connect a
5 V signal to them.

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

In the `platformio.ini` of the other project:

```ini
[env:myboard]
platform = espressif32@6.9.0
framework = arduino
lib_deps =
    https://github.com/vivien22/esp32_timemore_dot.git
    h2zero/NimBLE-Arduino@1.4.3
```

(or copy the folder `lib/TimemoreDot` into the `lib` folder of the other project). Then:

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
| `01` weight | int32 weight in tenths of g, int16 flow in tenths of g/s, uint16 timer in seconds, one flags byte |
| `05` battery | a percentage (second byte) |

What the library does on connect: it finds the scale (its name is `TIMEMORE_Dot...`, or contains `TES017`; or a name with `dot` and
the service `FFF0`), connects (three attempts: the scale can keep its end of an old link open), **secures the link** (the Dot only
streams on an encrypted link: bonding, no PIN), subscribes to `FFF1`, then sends "gram", "standard mode" and one battery query.
It never tares by itself.

The flags byte (byte 8 of the weight report) is passed on as it is: a reference driver calls it an overload flag, nobody has
confirmed it, so it is not interpreted.

## Troubleshooting

- **Nothing is found**: the scale must be on and not connected to a phone (a Dot talks to one device at a time). Close the app on
  the phone. If it advertises without a name, give its address to `begin("aa:bb:cc:dd:ee:ff")`.
- **"Securing the link failed"**: the ESP32 may keep pairing keys that the scale no longer knows (after a factory reset of the
  scale). Send `f` in the monitor (or call `forgetBonds()`), then switch the scale off and on.
- **It connects but no weight comes**: the link is probably not encrypted. Look at the log; tell me what it says.
- **No serial output**: the default environment assumes the native USB port. Try `esp32s3_uart` (see above). In the monitor, DTR and
  RTS are not toggled (`monitor_dtr = 0`, `monitor_rts = 0`), which would reset the chip.
- **The Basic 3.0 Link** (TES016) is reported by others to use the same protocol; it advertises `Basic3 Link`. Not tested here: give
  its address to `begin()` to try.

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
[Decaid plugin](https://github.com/Sofronio/decaid-timemore-dot) and by the Dot driver of
[esp-arduino-ble-scales](https://github.com/gaggimate/esp-arduino-ble-scales) as used by
[GaggiMate](https://github.com/gaggimate/gaggimate). The Bluetooth client follows the structure of that driver (MIT licence,
Copyright (c) 2023 kstam); the library here is written for the Dot only, without the plugin registry of that project.

MIT licence, see [LICENSE](LICENSE).
