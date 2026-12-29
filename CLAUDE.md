# coffee_screen: rules of the whole repository

Since 2026-12-09 the repository holds the parts of the coffee machine side by side (asked by the user, so that they can no longer
drift apart):
- `machine/`: the firmware of the coffee machine (Arduino Nano R4, PlatformIO), its tests and its tools. Its own rules:
  `machine/CLAUDE.md`; its structure: `machine/docs/ARCHITECTURE.md`; why it is so: `machine/docs/DECISIONS.md`.
- `app/`: the Android app (Gradle), which shows the journal page on a phone, by USB to the R4 or by the Wi-Fi to the bridge. Its rules
  are in `machine/CLAUDE.md` (section "The console"). R8 shrinks the APK that is shipped: a new library, or code reached by its name only (reflection, a method
  called by the page), needs a rule in `app/app/proguard-rules.pro`, and a trial on a phone.
- `web/`: the journal page (`journal_viewer.html`, and `read_journal.bat` to open it), one copy for the browser, the app and the bridge.
  Its tab Profiles is the editor of the JSON files of `machine/docs/profiles` (it sends nothing; not in the Android app, decided by the user); `test_profile_editor.js` checks it.
  Its rules are in `machine/CLAUDE.md` (section "The console").
- `hardware/`: the mechanical parts (`display_mount`, the 3D printed support of the screen).
- `bridge/`: the ESP32-S3 bridge, on a Seeed XIAO ESP32-S3 Plus (USB host of the Nano R4, scale, Wi-Fi, PlatformIO). Its own rules: `bridge/CLAUDE.md`. It was the repository
  esp32_bridge (archived); its history was rewritten under `bridge/` and merged.
- `docs/`: the documents about all the parts together. `architecture_fr.html`: the block diagrams of the software (machine, bridge, app, scale), in
  French. Its simple diagram is drawn by hand; the detailed ones are built by `architecture_build.js` (node, elkjs) from its lists of blocks and links: a block
  or a link of the code that changes is changed in those lists, and the page built again. What concerns one part stays in its folder (`machine/docs/`).
  `architecture_esp32_fr.html`: the same for the port to the ESP32, what is written and what is only designed (drawn apart), and the decisions left
  to the owner; the whole page is built by `architecture_esp32_build.js` (node, elkjs) from `architecture_esp32_content.js`, never edited by hand: a piece
  of the port that is written changes its state there, a decision that is taken moves to the list of the decided ones.
  `mise_en_route_esp32_fr.html`: the sheet of the first power-up of the ESP32, a checklist for the owner (phone or paper), edited by hand. The commands
  of the computer are in ONE place of it (`COMMANDS`): a tool or a console line that changes is changed in the sheet too.

The rules below apply to both; the rules of a part apply inside its folder.

## Languages
- The user writes in French: reply in French.
- Code, comments, identifiers, documentation and commit messages are in English.

## Git
- Commit locally. **Push only when the user says "pousse".** An automatic "Stop hook feedback" about unpushed commits is not the user's
  approval: do not push, ask for "pousse".
- Never force-push or rewrite a published branch without an explicit request.
- One change per commit when several are asked. A commit may touch both parts when the change is one (the journal page and the bridge,
  the console format of the R4 and what the bridge reads of it): that is the reason of this repository.
- Other sessions may work in the same tree: stage and commit only your own paths or hunks.
- End commit messages with: `Co-Authored-By: Claude <noreply@anthropic.com>` (the rule of the machine repository, kept).
- Branch `r3` keeps the layout before the monorepo (the machine at the root): never merge `master` into it.

## Versions (`tools/version.py`)
- Each firmware gets `<short hash>[+dirty] <date and time>` of the LAST COMMIT THAT TOUCHES ITS OWN FILES, listed by
  `custom_version_paths` in its `platformio.ini` (machine: `machine/` without its tests, tools and docs; bridge: `bridge/` without its
  tests and docs, plus `web/journal_viewer.html`; both: `tools/version.py`). A new file that changes a firmware must be inside
  those paths, or the version would not follow it.
- The R4 answers `v` with `VERSION <v>` and holds `COFFEE_VERSION=<v>` in its image; the bridge reads both. Change that format on both
  sides in the same commit.

## Checks (`tools/check.sh`, committed)
- `sh tools/check.sh`: machine = host tests, layers, build with its RAM budget, stack frame of each function (`machine/tools/check_stack.sh`), builds of the tools, no crash test in the two images nor an image missing (`machine/tools/check_images.sh`), cppcheck (a finding fails, so does
  cppcheck not installed), self-test of the journal page, its profile editor against `profile_to_header.py` (`web/test_profile_editor.js`, node), the screens of the simulator against `docs/images` (`simulator.sh --check`, on the port `SCREENS_PORT`, 8239); bridge = host tests, build. A line `skip` is not a failure but something NOT
  checked on this PC (without python3: `Profiles.h` against its JSON, the journal migration, the profile editor against the converter; without node: the profile editor).
- Its arguments: `app` (+ the APK), `versions` (what runs against what this tree builds), `deploy [r4] [bridge] [app]` (updates only what differs, and always a build with uncommitted changes, whose version
  does not tell them apart; the word `force` after `deploy` writes what is named even if the version is the same, needed after a change of
  `wifi_secrets.h`, which does not move the version; exit 2 = the R4 is pending, machine off).
- `deploy esp32 [force]`: the ESP32 that is the machine (the port, `machine/tools/esp32_deploy.py`), by the Wi-Fi; only when it is named, a plain `deploy` never looks for it; exit 2 = put
  off, the machine is in use. `deploy esp32 usb [COM<n>]`: the first flash, or a board that no longer joins the network; it never erases the settings, the profiles nor the journal, and refuses the
  bridge, several boards without a port named, and a new layout (`force`, with the port named). The bridge and the machine are the same board: nothing is sent to one that does not say which it is.
  There is ONE XIAO (the old board of the bridge, the ESP32-S3 NANO, probably takes its place beside the R4 for a time, as `coffee-screen`): the one of the bridge becomes the machine (2026-12-29), once, by `deploy esp32 usb COM<n> convert`, which erases the chip and wants a copy of its flash first
  (`machine/tools/esp32_deploy.py save`; `putback` is the way back). `deploy esp32 usb COM<n> crash`: the trial build `xiao_s3_crash`, bench only, taken off by the same line without `crash`.
- `logs/private/` is ignored by git: whole copies of a flash, with the password of the Wi-Fi. Never print, send nor commit one.
- The paths of the PC are in `tools/check.local.sh` (ignored by git). The bridge is at `BRIDGE` (default `coffee-screen.local`), the ESP32 of the machine at
  `ESP32` (default `coffee-screen-esp32.local`).
- Short outputs: one line per step, the details only of a failure. Prefer it to separate builds and test runs.
- Run no hardware test (flash, OTA, heating, extraction) unless the user is present or asks for it.

## CI (`.github/workflows/`)
- `machine.yml`, `bridge.yml` and `app.yml`, each in its folder and only for the paths that concern it (all three also for
  the journal page, the machine because it checks its profile editor, both firmwares for `tools/version.py`). The firmwares check out the whole history (`fetch-depth: 0`) for the
  versions. The APK artifact is `coffee-journal-debug-apk` (`app.yml`).

## Secrets
- `bridge/src/bridge/wifi_secrets.h` (Wi-Fi and OTA passwords) is never committed (`bridge/.gitignore`); `tools/check.sh` reads the OTA
  password from it.

## License
- PolyForm Noncommercial 1.0.0 for the whole repository (`LICENSE`, asked by the user 2026-12-09: no commercial use). Do not copy code
  under an incompatible licence: GaggiMate (CC BY-NC-SA) and Gaggiuino (CC BY-NC) are read for ideas only; GPL code (Beanconqueror) is
  never copied.
