# coffee_screen: rules of the whole repository

Since 2026-12-09 the repository holds two PlatformIO projects side by side (asked by the user, so that they can no longer drift apart):
- `machine/`: the firmware of the coffee machine (Arduino Nano R4), its tests, the journal page and the Android app. Its own rules:
  `machine/CLAUDE.md`.
- `bridge/`: the ESP32-S3 bridge (USB host of the Nano R4, scale, Wi-Fi). Its own rules: `bridge/CLAUDE.md`. It was the repository
  esp32_bridge (archived); its history was rewritten under `bridge/` and merged.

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
- Branches `r3` and `pid-tuning` keep the layout before the monorepo (the machine at the root): never merge `master` into them.

## Versions (`tools/version.py`)
- Each firmware gets `<short hash>[+dirty] <date and time>` of the LAST COMMIT THAT TOUCHES ITS OWN FILES, listed by
  `custom_version_paths` in its `platformio.ini` (machine: `machine/` without its tests, tools and docs; bridge: `bridge/` without its
  tests and docs, plus `machine/tools/journal_viewer.html`; both: `tools/version.py`). A new file that changes a firmware must be inside
  those paths, or the version would not follow it.
- The R4 answers `v` with `VERSION <v>` and holds `COFFEE_VERSION=<v>` in its image; the bridge reads both. Change that format on both
  sides in the same commit.

## Checks (`tools/check.sh`, committed)
- `sh tools/check.sh` (tests, builds, cppcheck, page self-test, for both parts), `app` (+ the APK), `versions` (what runs against what
  this tree builds), `deploy [r4] [bridge] [app]` (updates only what differs; exit 2 = the R4 is pending, machine off).
- The paths of the PC are in `tools/check.local.sh` (ignored by git). The bridge is at `BRIDGE` (default `coffee-screen.local`).
- Short outputs: one line per step, the details only of a failure. Prefer it to separate builds and test runs.
- Run no hardware test (flash, OTA, heating, extraction) unless the user is present or asks for it.

## CI (`.github/workflows/`)
- `machine.yml` and `bridge.yml`, each in its folder and only for the paths that concern it (the bridge also for the journal page and
  `tools/version.py`). They check out the whole history (`fetch-depth: 0`) for the versions.

## Secrets
- `bridge/src/bridge/wifi_secrets.h` (Wi-Fi and OTA passwords) is never committed (`bridge/.gitignore`); `tools/check.sh` reads the OTA
  password from it.

## License
- PolyForm Noncommercial 1.0.0 for the whole repository (`LICENSE`, asked by the user 2026-12-09: no commercial use). Do not copy code
  under an incompatible licence: GaggiMate (CC BY-NC-SA) and Gaggiuino (CC BY-NC) are read for ideas only; GPL code (Beanconqueror) is
  never copied.
