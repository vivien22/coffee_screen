<div align="center">

# ☕ coffee_screen

**An open firmware that turns an espresso machine into a precise, programmable one, and the ESP32 bridge that puts it on the Wi-Fi.**

<img src="machine/docs/images/extraction.gif" alt="One extraction on the round screen: pre-infusion, then the live pressure graph with its setpoint in grey, the weight and the progress arc up to the target, and the result" width="280">
<br>
<sub>One extraction with the profile "Adaptive", about 4 times faster than real. In grey: the pressure asked for.</sub>

<img src="machine/docs/images/auto-ready.png" alt="Ready" width="200">
<img src="machine/docs/images/auto-running.png" alt="Extraction in progress" width="200">
<img src="machine/docs/images/steaming-pressure.png" alt="Steaming mode" width="200">

![Machine](https://img.shields.io/github/actions/workflow/status/vivien22/coffee_screen/machine.yml?label=machine)
![Bridge](https://img.shields.io/github/actions/workflow/status/vivien22/coffee_screen/bridge.yml?label=bridge)
![App](https://img.shields.io/github/actions/workflow/status/vivien22/coffee_screen/app.yml?label=app)
![License](https://img.shields.io/badge/license-PolyForm%20Noncommercial-lightgrey)

</div>

> [!WARNING]
> This code is not a substitute for an independent thermal fuse / thermostat on the boiler.
> You work on a mains-powered machine with hot water and pressure: do it at your own risk.

## The folders

| Folder | What it is | Read |
|---|---|---|
| [`machine/`](machine/) | The firmware of the machine on an **Arduino Nano R4**: boiler, pump, valve, flow sensors, round screen and knob, profiles, journal of the extractions. | [README](machine/README.md) · [Documentation](machine/docs/DOCUMENTATION.md) · [Architecture](machine/docs/ARCHITECTURE.md) · [Decisions](machine/docs/DECISIONS.md) |
| [`bridge/`](bridge/) | The **ESP32-S3** plugged into the Nano R4 by USB: the Timemore Dot scale, the journal page over the Wi-Fi (http://coffee-screen.local), the update of the Nano R4 over the Wi-Fi. | [README](bridge/README.md) |
| [`app/`](app/) | The **Android app** "Ascaso connect": the journal page on a phone, over the Wi-Fi through the bridge, with the weight of the bridge's scale. | [README](app/README.md) |
| [`web/`](web/) | The **journal page** (`journal_viewer.html`, and `read_journal.bat` to open it): the same one in a browser, in the app and in the bridge. In a browser it is also the **profile editor**. | [The journal](machine/docs/DOCUMENTATION.md#the-journal-of-the-last-extractions) · [Profile editor](machine/docs/DOCUMENTATION.md#profile-editor) |
| [`hardware/`](hardware/) | The mechanical parts: the 3D printed support of the screen. | [Display mount](hardware/display_mount/README.md) |
| [`docs/`](docs/) | What concerns all the parts together: the **block diagrams of the software** (machine, bridge, app, scale), a simple one and a detailed one. A page to download and open in a browser, in French. | [Block diagrams](docs/architecture_fr.html) |

`machine/` and `bridge/` are PlatformIO projects of their own: run `pio` from inside them (`cd machine && pio run`, `cd bridge && pio
run -e esp32s3_bridge`); `app/` is a Gradle project (`cd app && ./gradlew assembleDebug`).

## What ties them together

- **One journal page.** [`web/journal_viewer.html`](web/journal_viewer.html) is the only copy: the browser opens it, the Android app copies it in at its
  build, and the bridge embeds it in its firmware at every build.
- **One version script.** [`tools/version.py`](tools/version.py) gives each firmware the last commit that touches its own files (not the
  last commit of the repository): a change of the bridge alone does not make the Nano R4 look out of date.
- **One check.** [`tools/check.sh`](tools/check.sh) runs the tests and builds of both parts; `versions` compares what the machine and
  the bridge run to what the tree builds; `deploy` updates only what differs.
- **One load test.** [`tools/bridge_stress.py`](tools/bridge_stress.py) loads the bridge and the Nano R4 for hours, with a false scale if
  wanted ([`tools/fake_dot`](tools/fake_dot)), and writes a report (see [bridge/README.md](bridge/README.md)).

The bridge was a repository of its own until 2026-12-09 (github.com/vivien22/esp32_bridge, archived); its history is kept under
`bridge/`.

## License

[PolyForm Noncommercial 1.0.0](LICENSE): free for personal, hobby, research and non-profit use; **no commercial use**. Third-party parts
keep their own licences (see the READMEs of each part).
