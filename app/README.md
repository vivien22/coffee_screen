# Ascaso connect: the Android app (app/)

A small app that shows the [journal page](../web/journal_viewer.html) of the coffee machine on an Android phone (10 or later). It talks to the machine
through the **coffee bridge** on the Wi-Fi (an ESP32-S3 plugged into the board of the machine, the [bridge](../bridge/README.md) of this repository,
http://coffee-screen.local): it looks for it when it opens, and again when **Connect** is pushed. The tab **Journal** reads the journal and keeps
the last one, to look at it again without the machine; the tab **Settings** lists and changes the settings of the machine ([Settings from the phone](../machine/docs/DOCUMENTATION.md#settings-from-the-phone)).
The weight and the Tare button are those of the scale the bridge holds, and the screen of the phone stays on while that scale is connected.

The bridge is the only use the app makes of the network, and it always goes
by the Wi-Fi the phone is on (`HomeWifi`), even when Android prefers the mobile data because that Wi-Fi is weak. While the
app is connected, the link "Coffee bridge: state and R4 update" at the bottom opens the bridge page `/status` inside
the app, by the same Wi-Fi, with the console of the board; Back returns to the journal. A firmware is not sent from there: from a PC. The bridge also serves the
journal page to a browser, and flashes the board over the Wi-Fi (see its README). Sent while the machine is off, the firmware is kept by
the bridge and written when the machine is switched on (`sh tools/check.sh deploy`, at the root of the repository, then prints a line `WAIT` and ends with the
status 2); the bridge page `/status` shows the version the board runs (its answer to `v`) and the one waiting. The journal page is `web/journal_viewer.html`, copied into the app at every build.

The app never connects to the Bluetooth scale: only the bridge holds it (a Timemore Dot talks to one device at a time). The app asks for no Bluetooth nor location
permission.

What the journal holds and how to read it: [The journal of the last extractions](../machine/docs/DOCUMENTATION.md#the-journal-of-the-last-extractions).

## Build

Build it with Android Studio (*Open*, the `app` folder at the root of the repository) or from this folder with `./gradlew assembleDebug` (`JAVA_HOME` = the
`jbr` folder of Android Studio, `local.properties` with `sdk.dir=...`), then install `app/build/outputs/apk/debug/app-debug.apk` on
the phone. A debug APK is signed with the key of the computer that built it: one built elsewhere needs the app uninstalled first.
The debug build is the one that is shipped, shrunk by R8 (about 100 KB after a `clean`; a build over an older one may leave holes in the APK): what is never called is removed, the names and the
line numbers stay, so the trace of a crash reads as it is. R8 does not see what is reached by its name only (a method called by the page, a
class a library finds by reflection): such code needs a rule in `app/proguard-rules.pro`, or it is missing on the phone while the build succeeds.
Later versions can come over the Wi-Fi: `sh tools/check.sh deploy app` (at the root) sends the APK to the bridge, and the app offers to
install it when it is not the one it runs ([bridge README](../bridge/README.md)). During the download, the background of the
line that says so fills with the share received.
