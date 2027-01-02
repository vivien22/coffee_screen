# Decisions log of the machine firmware

What the code alone cannot explain: what was decided, when, by whom and why, and the measurements the choices rest on.
[`DOCUMENTATION.md`](DOCUMENTATION.md) says what the machine does, [`ARCHITECTURE.md`](ARCHITECTURE.md) how the code is organised,
[`../CLAUDE.md`](../CLAUDE.md) the rules in force; this file is the memory behind them.

How to read an entry:

- **Who.** "Asked by the user", "validated by the user", "told by the user", "chosen by the user" are the owner's words or tests.
  "Choice of the assistant" is a choice made while coding that the user did not ask for (it may be changed without regret). An entry
  that names nobody has no author recorded in the notes it comes from.
- **In force.** Every entry describes what is in force today unless it says "superseded" or sits in "Tried and dropped". When a
  decision replaced another, the entry says what it replaced in one clause.
- **To confirm.** Marked so when the notes and the code do not settle whether it still holds.
- Volumes recorded before 2026-12-02 (journal, CSV, figures) are in the ml of the old In factor: multiply by 1.064.

Add an entry when a behaviour, a constant or a structure is decided for a reason the code does not show. Do not rewrite the past
entries: add the new one and mark the old one superseded.

---

## 1. Gestures and settings mode

- **2026-12-04, asked by the user.** A select button on A5 to GND takes over what the push of the encoder did. Where an older text
  says "push of the encoder" for a flush or a parameter, it is the select button ("bouton façade").
- **2026-12-05, asked by the user.** Select button: the flush starts AT THE PUSH itself; a long push OR a double push turns it into
  a warm up of the cup (tag WARM blinking in the duration field); a push stops either. It replaced the flush at the release and
  "double push = next parameter".
- **2026-12-05, asked by the user.** The settings mode is entered and left by a LONG push of the encoder (800 ms). No flush and no
  warm up in the mode. It is also left after `SETTINGS_MODE_TIMEOUT_MS` without action, by the start button and by the steam switch.
- **2026-12-06, asked by the user.** Entering the settings mode keeps the VOLUME selected (before, the parameter after the volume was
  selected to show the mode). The row being set blinks (no longer since 2026-12-23).
- **2026-12-07, asked by the user.** (Removed on 2026-12-23, below.) The blinking of the row being set: 50 % shown with fades, 0.45 s shown, 0.15 s out, 0.45 s
  hidden, 0.15 s in; a turn shows it at once.
- **2026-12-07.** The timeout of the settings mode is 5 s (30 s before). A hold of the encoder counts as an action.
- **2026-12-08, asked by the user.** Settings mode in two states. NAVIGATION: the parameter is shown large, NOT blinking, a turn goes
  to the next / previous parameter and wraps (one notch back from the volume = the temperature); a quick turn selects at once but only
  the parameter finally reached is drawn (`NAVIGATION_SETTLE_MS`). EDIT: a push of the select button (at its release) makes the row
  blink and a turn changes the value; a second push validates (same save / apply / CAL semantics as before) and goes back to
  navigation on the same parameter (CAL: back on the volume). It replaced "select button = next parameter" and the entry that blinked
  the row.
- **2026-12-08, asked by the user.** While the encoder is held, the progress ring fills over `LONG_PUSH_MS`, shown after 150 ms of
  hold (`ENCODER_HOLD_ARC_AFTER_MS`), only when nothing runs. (Its start: superseded on 2026-12-24, end of this section.)
- **2026-12-08, asked by the user** (after the encoder filter proved good). (The full ring: superseded on 2026-12-23, below.) The whole ring stays lit while in the settings mode
  (the visual confirmation of the entry that was missing), and a SHORT push of the encoder leaves the mode, like the long one.
  Outside the mode a short push does not enter it.
- **2026-12-08, asked by the user.** A DOUBLE push of the select button leaves the settings mode, like a push of the encoder: the
  first push starts / validates an edit at its release as usual, a second one within `DOUBLE_PUSH_MS` leaves.
- **2026-12-08, asked by the user.** (Superseded on 2026-12-23, below.) The ring of the settings mode blinks with the very cycle of the edited row. It first "breathed"
  on its own at 1.6 s; replaced the same day. It is drawn from a copy of its pixels (about 5 KB of RAM).
- **2026-12-08, asked by the user.** Filter of the short push of the encoder (no change of what a push does): a push whose press
  starts less than `ENCODER_PUSH_AFTER_TURN_MS` (300 ms) after the last counted detent is rejected, and one is cancelled when Gb moves
  between the press and the release or within `ENCODER_PUSH_GB_QUIET_MS` (100 ms) after it. Why: a turn stopped half way through a
  detent was read as a push. The long push is not concerned by the first rule (superseded on 2026-12-23, below). Counters on the
  console letter `e`.
- **2026-12-08.** On the profile screen the LONG push of the encoder does nothing: a turn stopped half way through a detent looks
  like a held button and opened the settings mode while a profile was being chosen.
- **2026-12-23, decided by the user.** The hold of the encoder (its arc and the long push) follows the two filters of the short push: a
  press that starts less than 300 ms after a detent, or less than 100 ms after a move of Gb, is no hold. Why: the arc appeared briefly,
  rarely, while the knob was turned at rest (cause read in the code, not measured: a knob that lingers half way through a detent). The long
  push was exempt because "holding 0.8 s is deliberate", but a knob can stay between two detents that long. Accepted: a long push
  made right after a turn is missed, a missed push is better than a false one. Such a press stays ignored until its release: a time that
  started to count after the 300 ms would turn a knob left between two detents into a long push. Not covered: a first detent to the left,
  from rest, that lingers half way (no turn before it: the same signals as a push).
- **2026-11-29.** Phantom pushes of the encoder since the pump dimmer switches next to its wires: a push must last 30 ms, its release
  counts once Ga has stayed up 20 ms, and a press is confirmed by a poll.
- **Decided by the user (rule).** A missed push is better than a false one: no encoder detection that can invent a push.
- **Decided by the user (rule).** During an extraction a long push does nothing and neither does a double push.
- **2026-12-07, asked by the user.** The start / stop button (A0 to GND) is always there (the `START_BUTTON` option was removed).
  Nothing running: keep what was being set, select the volume again, start the extraction of the profile. Something running: end
  it. No-water error: clear it. Standby: wake only. A push held longer does nothing more: the long push that turned an AUTO
  extraction into MANUAL was removed; manual extractions are the "Manual" and "Time" profiles.
- **2026-12-08 (review).** A push of the start button while the water after the stop is counted (2 s, 5 s weighed) starts NOTHING:
  the journal line of the last extraction, its CAL and its learned delay come first.
- **2026-12-21, on purpose.** The start button during the measure of the drops leaves the settings mode WITHOUT going back to the
  volume.
- **2026-12-21, asked by the user.** The pump starts AT ONCE on the start button, in the very pass of the push: the delay before
  the pump bothered them ("like haptic feedback"). See "Tare and scale". It replaced a start that waited up to 2 s for the tared
  weight.
- **2026-12-22, confirmed by the user.** Both double pushes of the select button are KEPT (the flush turned into a warm up of the
  cup, leaving the settings mode). A double push is never the way to change a parameter. It closes a session note of 2026-12-18
  ("double pushes are no longer current").
- **2026-12-23, chosen by the user on an HTML demo of several rings ("B + C").** The ring of the settings mode no longer blinks (the user
  does not like it) and says something instead. Navigation: one part per parameter, the one reached lit, the others faint, about
  3 px between two. Edit: the whole ring is a gauge of the value between its limits. The gauge of the TEMPERATURE goes from 85 to 100 °C
  (between its real limits, 0 to 150, a coffee would hardly move it); the setting gets no new limit (superseded the same day: it has these
  limits, section 8). The changes are swept, as the
  progress arc grows (superseded after the trial on the board, below). The blinking of the row in the edit stays (removed the same day, below). Dropped: the full ring that blinks with the row, and its drawing at
  any brightness.
- **2026-12-23, choices of the assistant, to be confirmed by the user.** The ring filled by the hold of the encoder becomes the parts,
  no blank between the two. The gauge of the pre-infusion counts in notches (Off, Auto, 1 ml...), so Auto is nearly empty. The flow limit
  is empty at 0.0 = none; CAL has the scale of the volume, 0 to 99. A count that does not divide the 240 slices gives parts that
  differ by one slice (1.5 degree). The ring follows each click at once, the row waits for the end of the turn (`NAVIGATION_SETTLE_MS`).
  The glide of the gauge, like the growth of the arc, does not hold back the writes of the data flash (`animating()`).
- **2026-12-23, measured on the board, seen by the user.** A pass of 62 ms in the settings mode: the exit from another parameter than the
  volume, which erased the whole ring (462 windows) in the pass that draws the three rows again; the same on `master` before. The ring
  was first swept away at the exit; it now goes in a pass of its own (below). `ring` in the line TASKS (command `p`).
- **2026-12-23, decided by the user after two trials on the machine: what moves in the ring of the settings mode.** At the entry the ring of
  the hold becomes the parts AT ONCE, and at the exit the ring is erased AT ONCE. When an edit starts the gauge grows from 0 each time ("more
  elegant and easier to understand"), and it moves progressively to each new value. Dropped, tried on the board: the sweep of the entry and
  of the exit, and the glide at a constant speed (600 ms for a full turn: one click was too short to be seen).
  PROPOSAL, to be validated by the user on the machine: every move of the gauge takes the same time, `SETTINGS_RING_GLIDE_MS` 250 ms.
  Choice of the assistant: the end of an edit (gauge -> parts) is at once, like the entry; no easing.
- **2026-12-23, choice of the assistant.** The ring that is erased or changes as a whole (30 ms) has its pass, the rows and the graph the next
  one: no pass of 62 ms again, and the graph never meets an arc that has ended, nor the ring of a mode that was left.
- **2026-12-23, measured on the board: 86.6 ms in the ring alone at the entry.** Each run of segments of one look was drawn by its own walk
  over the box of the ring, 13 of them for 7 parts: 6063 `atan2f` and 8338 `sqrtf` in one pass, on top of the 30 ms of the pixels. Now the
  geometry is computed once at start-up, for a quarter of the ring (the other three are its mirrors), with the segment and the opacity
  of each pixel; `drawArc()` takes the look of every segment and draws them all in one traversal, in whole numbers. The tests count
  the drawings of a pass (`bursts` of the GFX stub).
- **2026-12-23, asked by the user after the trial (the behaviour as a whole is liked).** The part of the ring that says which parameter is
  reached fades in, in place of lighting at once. Choices of the assistant, to be confirmed by the user: the same timings and the same curve as
  the row of the parameter, so both come up together, at the entry and at the end of an edit too; the old part goes at once; during the
  turn and the fade out of the row (130 ms) the part reached already has the brightness of the first frame (20 % of the way from faint
  to lit), so that a fast turn shows where it is. The gauge does not fade. A frame of the ring and a frame of a row are never in the same pass.
  (The old part at once: superseded the same day, next entry.)
- **2026-12-23, decided by the user after a try on the machine: a cross-fade.** At a click of the navigation the part of the parameter that is left
  fades out while the new one fades in ("at the same time"), with the duration and the curve the fade in already had. Choices of the
  assistant: on a fast turn a part that had not begun to come up is faint at once, and two parts at most are in a fade; the data flash is not
  written during it (`animating()`), as it was not while the row faded in.
- **2026-12-23, decided by the user after the same try: the row of the parameter no longer fades in while the parameters are scrolled** ("fade out
  alone"). The old row fades out (`FADE_OUT_MS`), is dark for one frame, then the new one is there at once. The navigation of the settings
  mode only: the tags, the return to ready, the entry, the exit and the steaming setpoint keep both fades.
  (The fade out: superseded the same day, next entry.)
- **2026-12-23, asked by the user: no fade out either while the parameters are scrolled.** The rows change at once in the navigation of the
  settings mode; the part of the ring that is left keeps its fade. Choice of the assistant: the row that is left is drawn one pass after the
  one reached, so that no pass draws two whole rows. The 70 ms without a turn before the change (`NAVIGATION_SETTLE_MS`) stay.
  (The fade in is back since the same day, end of this list; the fade out stays removed. The order of the two rows: superseded 2026-12-24, end of this list.)
- **2026-12-23, asked by the user: the row no longer blinks while its value is set.** In the edit it is large and steady, exactly as in the
  navigation; the ring alone tells the two apart (parts, or a gauge). Still blinking elsewhere: the drop (no water, tank at 0 %) and the
  tags FLUSH and WARM while the water runs.
- **2026-12-24, confirmed by the user ("ok"):** the 70 ms wait before the fade in of the row reached in the settings mode
  (`NAVIGATION_SETTLE_MS`, `UiConfig.h`).
- **2026-12-23, TRIAL asked by the user ("try without the fade in on the arc").** The part of the parameter reached is lit at once, at the click, at the
  entry and at the end of an edit; the part that is left still fades out, from full brightness. Choice of the assistant: it starts at the
  click, no longer 130 ms after it (that wait was for the row to come up with the new part). To be confirmed, or reverted alone.
- **2026-12-23, asked by the user after a try: this fade out faster, and without the small jolt at its very end.** Its frames too close to the
  last one were not drawn, so the end was a pause, then a step to faint: it now ends at the first frame that is hardly lit. Its own
  duration, `SETTINGS_RING_FADE_MS`, 300 ms instead of the 550 ms of `FADE_IN_MS`: a PROPOSAL, to be judged on the screen.
- **2026-12-23, decided by the user after a trial on the screen ("on garde le fondu"): the row of the parameter reached fades in again** while
  the parameters are scrolled in the settings mode, with the timings of the other fades in (`FADE_IN_MS`, from `FADE_IN_START_PERCENT`),
  once the turning has settled (`NAVIGATION_SETTLE_MS`). The fade OUT stays removed: the row that is left goes at once. The ring and the
  edit are unchanged.
- **2026-12-23, found by a review, confirmed by a test.** The row that is left waits one pass (`laterRows_`), and a second change could settle
  before that pass: a turn just after the first one was drawn, then the push that starts an edit, which draws its parameter at once. The
  second row left took the place of the first, which kept its large look until something else drew it again. The rows that wait now add
  up. `test_fade` (`settlesInARow()`) goes through every such pair of turns. (No row that is left waits any more since 2026-12-24, end of this list.)
- **2026-12-23, bug found by an agent, confirmed by a test.** A row left while it was still fading in jumped to full brightness, still large,
  before it went small: `activate()` finished its fade first. It happened for one pass at a turn to another row, for the gesture and the
  pass of the ring when the mode was left (start button, encoder, timeout), the parameter left being then on any row. The fade is now
  dropped where it is: the row stays dim until its new look is drawn. `test_fade` (`fadeInInterrupted()`) goes through each case. Two
  parameters on the same row are unchanged: the last one is still finished, in the pass that draws the first frame of the next one.
- **2026-12-24, asked by the user after the simulator: the row that is left goes small, and ONLY THEN the row reached fades in** (scrolling in the
  settings mode). Until then the first frame of the row reached came first, and the other row was still large for a pass (about 18 ms
  on the simulator). The de-zoom stays one drawing, without steps, and no duration changes: the fade in begins one row later, 11 to 18 ms. A turn
  during the fade in queues nothing: the row that was coming goes small, and the sequence starts again for the newest one.
  `leftRowFirst_` takes the place of `laterRows_` (the row left in the pass AFTER the one reached).
- **2026-12-24, asked by the user after the simulator: never two parts of the ring at full brightness.** The fade of the part that is left began at a
  click with a frame of 30 ms at full brightness, beside the new part. Its first step is now drawn in a pass of its own, BEFORE the new part is
  lit in the next one (in one drawing, the one that comes first clockwise could be the new one). Same curve and same steps, begun one
  frame earlier: faint 180 ms after the click, 210 before. Choice of the assistant: a click that comes between these two passes keeps the
  fade that goes on, for the part it skips was never lit. The gauge of the edit is unchanged.
- **2026-12-24, asked and validated by the user on the simulator: the ring fades out when the settings mode is left** (it was erased at once
  since 2026-12-23). What is lit, a part or the gauge, goes to the background by the fade of the part that is left (`SETTINGS_RING_FADE_MS`, no new
  timing). Choices of the assistant: the faint circle and the dot go at once, with the first step; no fade when an extraction
  starts, the pump and the progress arc come first; the graph of a result waits for the end of the fade. By the costs of the simulator (a guess), the
  first step takes 31 ms like the erasing before, the next ones 4 to 6 ms for a part and 25 ms for a gauge at 80 %.
- **2026-12-23, noted by an agent, confirmed by a test: the same flash between two parameters of the SAME row.** The screen has no frame
  buffer: the parameter left, finished at full brightness, was really sent to it, for the few milliseconds before the first frame of the next
  one came over it. A turn now drops its fade too, whatever the row. `test_fade` reads the pixels sent within each pass, not only its end.
- **2026-12-24, asked by the user** (seen on the simulator). The arc of the held encoder starts EMPTY when it appears, 150 ms after the press, and
  is full when the long push fires. It counted from the press, so it appeared with a fifth of the circle filled. No timing changes.
- **2026-12-24, decided by the user after seeing it on the machine: entering the settings mode ends the whole result**, its graph and its
  numbers, as the end of its 30 s does; the recall of a past coffee did it already. Before, the graph stayed during the mode (but with the
  temperature selected) and after it. A first version, the same day, dropped the graph alone and kept the numbers: the mode then showed the volume
  of the result where the target is set, and "40 ml / 33 s" (the target beside the duration of the last coffee) once another
  parameter had been selected. Accepted with it: a flush after the mode does not bring the result back, and a turn to the left starts from
  the last coffee. Only the screen changes: the count of the last drops, the journal, the learning and CAL go on.

- **2026-12-27, asked by the user: the select button held 3 s in the navigation of the settings mode puts the settings of the chosen profile back to their
  defaults.** All of them (with the loss, and the duration of "Time"), from the same source as a blank record (`profileDefaults()`); not the other profiles, warm, flush, the
  settings of the machine, what is learned nor the journal. The ring fills during the hold; once it shows, letting go changes nothing and starts no edit. In the edit the button keeps its behaviour.
- **2026-12-27, choices of the assistant for that hold.** It is validated at once, as the push that ends an edit, not at the exit of the mode: the loss belongs to the
  control, which gives it back to the draft at every pass (`MachineRequests::lossReset()`). Every exit validates anyway: there was no way to cancel. CAL is withdrawn, its estimate being
  made with the old loss. Nothing while the last drops are counted: that cup keeps the loss it began with. The ring is the gauge of the edit, without its glide.

## 2. Profiles and the profile screen

- **2026-12-06, decided by the user.** Profiles in the GaggiMate JSON format are built in (`docs/profiles/*.json`, converted by
  `tools/profile_to_header.py`): "Ascaso" (`current_auto.json`) and "Adaptive". Only the volume of the menu overrides a JSON; the
  temperatures of the phases are ignored (the temperature is the setting of the machine).
- **2026-12-06, asked by the user (variant B of the previews).** Turning the encoder at rest chooses the profile on a PROFILE SCREEN:
  "PROFILE", the short name, dots. The first turn fades the backlight (`PROFILE_FADE_OUT_MS` 80 / `PROFILE_FADE_IN_MS` 150). The
  target volume is set in the settings mode only.
- **2026-12-07, asked by the user.** The FIRST turn only opens the screen on the profile in use, without changing it. The usual
  screen comes back 2.5 s after the last turn (5 s before) or on any button.
- **2026-12-07, asked by the user.** "Manual" and "Time" profiles: no target volume, not journalled; "Time" ends on its duration (1
  to 120 s) with the arc, and its duration is set in place of the volume. On the "Time" screen the volume stays LARGE as with the
  other profiles; the duration is large only while it is set in the settings mode, and outside that mode a turn never changes it
  (not even over the result).
- **2026-12-07, asked by the user.** The A / M letter in the drop is gone: the choice of the profile replaces it (`DISPLAY_ICONS`,
  an option of the R3 flash, went with it).
- **2026-12-08.** The flash holds the SLOT of a profile (the `"slot"` of its JSON), never its index in the menu: the choice, the
  stop delays, the journal. A slot is never changed or reused; a new profile takes the next one (7 at most).
- **2026-12-08, asked by the user ("elegant", nothing removed by hand).** The menu is alphabetical by short name and lists only the
  profiles the machine can run: the sensors a profile needs are deduced from its phases and compared to those fitted. The scale
  never counts (plugged on the fly, said by the user). It replaced "the order of the menu is the order of the files".
- **2026-12-08, asked by the user.** The number of a profile is its place in the menu from 1 (the user wants 1, 2, 3, 4), shown
  inside the drop of the main screen and under the chosen dot of the profile screen. (The one in the drop: superseded on 2026-12-23 by
  the name at the top of the screen.)
- **2026-12-23, asked by the user, look validated on a picture.** The number leaves the drop; the main screen shows the NAME of the
  profile, small and dim, above the temperature row, with or without the water level sensor. Choices of the assistant: shown in every
  state of the main screen (settings mode, result, past coffee, "ERR" too), not on the profile, steaming and standby screens; over a past
  coffee it is the profile in use, as the number was; 3 px higher than on the picture, so that no row under it ever touches it.
  (The height: superseded the same day, next entry. Over a past coffee: superseded the same day, the entry after it.)
- **2026-12-23, asked by the user on the pictures: the name a little lower, the pressure and temperature rows of the extraction too.** The
  name 2 px down (baseline 32: 1 px over the picture, the lowest that keeps clear of the large digits of the temperature being set), the
  same in every state; the two rows and their icons 6 px down, which leaves 8 empty rows under the name. The volume row has not moved.
- **2026-12-23, decided by the user: over a past coffee, its number and ITS profile replace the name of the profile in use**, which comes
  back when they go; everywhere else, the result included, the name stays. Choice of the assistant: the name leaves and comes back with
  the two lines themselves, in one pass each; so with "ERR", which hides them, it is the name of the profile in use that is shown.
- **2026-12-23, asked by the user: these small grey texts a little lighter**, the name of the profile in use and the two lines of a past coffee
  alike: `TOP_NAME_LEVEL` 9/16 instead of 7/16. The level is a proposal of the assistant, to be confirmed on the screen.
- **2026-12-24, confirmed by the user:** the grey of the texts at the top of the main screen (`TOP_NAME_LEVEL`, 9/16) is right as it is.
- **2026-12-23, seen by the user: after a weighed result whose scale had gone, the target came in with "g", then jumped to "ml".** The unit
  of the rest is given with the target (`showReady(grams)`): the result fades out with its own unit, the target fades in with the other.
- **2026-12-23, found by a review: the same defect when the recall of a past coffee is closed**, and at the end of a warm up. A coffee weighed
  by the scale, looked at again with the scale off, showed "42.4 ml" while it faded out. In the pass where one of them leaves, the unit is no
  longer changed before the fade: `showReady(grams)` brings it with the target. `test_fade_feed` follows the frames, with the fades on.
- **2026-12-23, found by a review: the last exit with that defect, settings that come from the phone** over a weighed coffee, recalled or
  just made, with the scale off: the target came in as "40 g", then jumped to "40 ml". The target is now shown by `ScreenFeed`, as for every
  other exit (`showTarget()`), and no longer by the screen alone, which does not know the unit of the rest.
- **2026-12-23, found by a review: a past coffee closed while the scale shows its weight did not fade.** The weight took the volume field
  before the look to fade out was noted: the number was replaced in one frame. The weight (or the battery of the scale) now comes with the
  target, like the unit: the past coffee fades out, the weight fades in. Over a result the weight is there already: nothing changes.
- **2026-12-23, asked by the user: the middle of the temperature does not move up or down when it is enlarged** in the settings mode. Its
  large digits are 8 px lower (`TEMPERATURE_LARGE_BASELINE`), y 43 to 85. The degree sign and the "C", centered on the thermometer, stay
  where they are.
- **2026-12-23, asked by the user: the same for the volume and the duration.** The reference of the volume is its large digits (the rest): it is
  the small ones, shown while another row is being set, that are 8 px higher (`VOLUME_SMALL_LIFT`). The reference of the duration is its small
  digits: the large ones are 8 px lower (`DURATION_LARGE_DROP`). The units follow their number, the tags do not move. The "s" after the two
  large digits of "Time" ends at 101 px from the middle. Not moved: a number of three digits, small because it is too long for the
  large ones (a weight, a battery at 100 %), which would have moved the screens of an extraction and of its result; the flow limit; "Off" and
  "Auto" of the pre-infusion, whose end would run into the tag.
- **2026-12-08, asked by the user.** A short push of the encoder on the profile screen validates the choice (back to the usual
  screen, no settings mode). The number under the dot rolls sideways from the previous one, following the turn.
- **2026-12-08, asked by the user as a TRY.** While turning, only the numbers and the dots move; the name STAYS ("do not erase it")
  and gives way to the new one `PROFILE_NAME_DELAY_MS` after the last turn: 100 ms (400 at first, "shortened drastically" at the
  user's request the same day). It replaced the fade of the name at each turn and the quick scrolling that snapped the name.
- **2026-12-08, asked by the user.** (To the LEFT, superseded on 2026-12-23: the past coffees, section 11.)
  A turn over the result of an extraction opens the profile screen ("Toujours le profil"),
  ignored while the water of the stop is counted. CAL is set in the settings mode only. *Choice of the assistant:* a change of
  profile withdraws CAL. It replaced the "direct CAL" (see "Tried and dropped").
- **2026-12-08, asked by the user.** (The profile was removed on 2026-12-27, below; its pump mode and what was measured stay.) "Constant Flow" profile (slot 4): as "Ascaso", then the pump at 100 % for
  `CONSTANT_FLOW_SETTLE_MS`, In - Out averaged over `CONSTANT_FLOW_MEASURE_MS`, and that flow is a ceiling held by the flow limit
  (minimum 0.5 ml/s; a flow limit of the phase caps it if there is one, but the menu offers no LIMIT for this profile, asked by the
  user the same day: a constant flow sets its own flow). The pump target is "constant-flow" in the JSON, not a GaggiMate one. First
  coffees the same day.
  After journal #148 / #149 the pump jumps to `CONSTANT_FLOW_START_LEVEL` 85 % once measured (asked by the user); the gain is
  unchanged, to raise for this profile only if the flow still rises more than about 15 %.
- **2026-12-08.** "Bloom" profile (slot 5, `bloom.json`), and the wait of the menu goes up to 30 s (9 before; asked by the user). The
  progress arc takes the wait of the running profile.
- **2026-12-23, asked by the user.** Nine profiles instead of eight (`PROFILE_SLOTS` 9, slots 0..8). The records of the profiles
  are the LAST thing of each zone of the data flash, before its free bytes: the ninth record takes the first free bytes of each
  (settings +88..+95, learned +104..+115), nothing moves, the markers stay and the machine keeps its values. 32 and 12 bytes stay
  free. Ten would fit but would fill the zone of the learned values, and a slot must stay one digit in `s @<slot>`.
  NOT done: the profile screen. Its row of dots and its number are laid out for 8 profiles (`PROFILE_NUMBER_ROW_HALF`, 68 px);
  a ninth profile in the menu needs 76 px, 101 px from the middle (within the 104 of the content since 2026-12-23): to settle on the real screen
  with the user when that profile is made (seven profiles are in the menu today).
- **2026-12-24, asked by the user.** The pressure "Flat 6 bar" holds is a setting, `pressure`: whole bar, 3 to 9 (from 1 since 2026-12-26, below), effective for
  that profile only. Why: the coffee at 6 bar (#255) showed that the scale no longer gets more than In - Out when the pressure does
  not fall, and a coffee at a low constant pressure is wanted next. Decided by the user the same day: it is a value EACH profile
  keeps, its byte right after the flow limit in the record of the profile (9 bytes now, `SETTINGS_MAGIC` 0xAA: the settings are
  carried over with `flash_backup.py`), so that the map stays logical; a first version kept one value for the machine in the free
  byte after the boiler. The profile is renamed "Flat" (`flat.json`, id `flat`; its slot 6 is unchanged, so it keeps its values and the past lines of the
  journal take the new name). It is set on the machine too, in the settings mode right after the flow limit: the user chose the same tag LIMIT for it
  ("BAR" would repeat the unit under it), so "LIMIT 6 bar" beside "LIMIT 2.5 ml/s"; FontUnit got the letters b, a, r for it. Seen by
  the user on a rendered picture only (`docs/images/set-pressure.png`), not on the screen yet. Choices made while coding, not
  asked: the row has the size and the place of the flow limit; the profile is recognised by its phases (`takesPressure()`), not by a key of its JSON; a profile that holds no
  pressure keeps 0.
- **2026-12-23, asked by the user.** "Flat 6 bar" profile (slot 6, `flat_6_bar.json`): 6 bar held until the volume, with the
  pre-infusion (volume or "Auto") and the wait of the menu, none by default. Why: on the weighed coffees of "Adaptive" the scale gets
  about 0.36 ml/s more than In - Out during the main phase, and the user thinks water stored while the pressure rose comes out as it
  falls (9 to 2.5 bar in that profile); a coffee at a constant pressure tells that from an error that grows with time.
- **2026-12-08, asked by the user.** EVERY profile keeps its own temperature, volume, pre-infusion, wait, limit, pump level,
  pre-infusion timeout and loss (by slot, in the zone of the settings); the phone sets any profile (`s @<slot> ...`). A setting a profile does
  not use is shown NOWHERE (screen and phone).
- **2026-12-28, asked by the user: a button "Reset" beside the choice of the profile in the tab Settings of the page**, with the effect of the select button held in the
  settings mode. Choices of the assistant: a line of its own, `s @<slot> defaults 1`, not `g defaults`, which acts on the profile of the MACHINE and wants its settings mode,
  while the page may show another one. Written as a setting with a value, it goes through the bridge and the app as they are. The defaults are the
  ones of the hold, by the same function (`Settings::resetProfile()`). In place of the 3 s, a confirmation in the page that names the profile (`confirm()` shows nothing in the WebView of the app).
- **2026-12-06, decided by the user.** One learned stop delay per profile (EEPROM 8140, 8 slots; the AUTO profile keeps byte 14
  and the flow limit rule).
- **2026-12-02, decided.** On the ESP32, changing the temperature with the encoder will modify the JSON of the profile. Nothing
  coded.
- **Licence rule.** GaggiMate (CC BY-NC-SA) and Gaggiuino (CC BY-NC) are read for ideas only, never copied; GPL code
  (Beanconqueror) is never copied.
- **2026-12-24, asked by the user: a profile may have 9 phases** (`PROFILE_MAX_PHASES`, `MAX_PHASES` of the converter), 6 before.
  No profile uses more than 5 today ("Adaptive"), and none was added. Nothing in the data flash, the journal or the console depends
  on the number. Measured on the R4: flash about +1.2 KB (the empty phases of the seven constant profiles, 56 B each), RAM +168 B (the
  profile of the extraction in progress, `ShotProfile` 352 to 520 B; 21232 B used). Stack: the start of a profile of the menu holds
  two temporary copies at once (`MachineControl::startExtraction()`, `ExtractionController::start()`), so 336 B more, about 1.4 KB
  along that path (frames read in the disassembly, interrupts not counted). The linker reserves 1 KB (already passed before this
  change); the core disables the stack monitor, so the stack goes on into the top of the 8 KB of heap. Nothing measures the
  headroom.
- **2026-12-24, decided by the user: the last phase of "Adaptive" holds the flow measured at the end of the hold at 9 bar** (`"flow": -1`, the
  "maintain flow" of GaggiMate), in place of a fixed 2.2 ml/s of the pump. What is held is the flow **through the puck**, In - Out (on a
  GaggiMate it is the flow of the pump, given by a model): at 9 bar 1.2 to 2.5 ml/s of In go back through the OPV. The guard rails, all in
  `Tuning.h` (`HELD_FLOW_*`):
  - 0.5 ml/s at least (a choked puck) (superseded: 1.0 since 2026-12-29, below);
  - "if the 9 bar are not held, a constant flow by default": the phase before ended more than 0.5 bar under its setpoint, or was paused, or
    its pressure cannot be trusted: 2.2 ml/s of the PUMP, as before this change. It also covers the pucks that let everything through, so there is
    no upper limit;
  - 80 s for that phase (45 before): a fine grind held at its flow runs longer.
  Compatibility with the JSON files of GaggiMate is kept: -1 is accepted for a flow, right after a phase that regulates a pressure only; a
  pressure of -1 is refused.
  Why, from the curves of 16 "Adaptive" coffees (#231 to #254): with In fixed, In - Out rose from 0.45-0.9 ml/s (fine grinds) at the end of the hold to
  1.0-1.6 as the pressure fell and the OPV sent less back. The 9 bar were held on 6 of the 16 (#233, #239, #241, #244, #248, #254); on the others the pump was at its limit. One sample of 0.5 s was up to 0.35 ml/s away from the mean, a
  mean over 2 s and a low-pass of 1 s agreed within 0.1 ml/s.
  Choices of the assistant: the low-pass (`pump/HoldMeasure.h`), a start at 85 % of the pump at most (as "Constant Flow"), and the
  line `HELD FLOW` on the console, the journal and its curves being unchanged.
  NOT validated with coffee: the taste, the length (the fine grinds above are estimated at 39 to 74 s in that phase), the loop of the flow
  limit on 0.5 to 0.9 ml/s, and the 0.5 bar since the OPV was set again (2026-12-23).
- **2026-12-25, decided by the user: the held flow also follows the measured pressure**, 3 % of pump level per bar (`HELD_FLOW_PERCENT_PER_BAR`,
  `FlowLimit::shift()`). When the puck opens the pressure falls, the pump gives more and the OPV takes less back: the flow went 0.6 ml/s over the
  value held for about 12 s, the flow loop being a slow integrator (5 % per ml/s per window of 1 s). On the plant identified from real curves the
  overshoot goes from 0.66 to 0.38 ml/s on coffee #3 and from 0.59 to 0.21 on #4. **Simulated only, untried on a coffee.**
  - The held flow only: in the soak of "Adaptive" the pressure rises, so the term would raise the level there, and makes it worse.
  - Not after a pause: the pressure climbs back from about 0, and the term would add 3 % per bar to the level the pump restarts at.
  - Not for the 2.2 ml/s by default, "Constant Flow" (same structure, not simulated) nor any other mode.
  - A positive feedback: the simulation hunts at 5 %/bar.
- **2026-12-29, decided by the owner: the flow sensor gives the time of its volumes, not their age** (`FlowSensor::volumeAt()`, `volumeAgeMs()` before).
  - *Seen on coffee #10 of 2026-12-29*: two jumps of the pump in the last phase of "Adaptive", 67 to 78 % and 59 to 70 %, each 0.3 bar on the curve.
    The age was read later in the pass than the `now` it was taken off: when 1 ms went by between the two, the time of the volumes went back by 1 ms, right
    after a window began. The time elapsed wrapped round, the flow was read as 0 and the level climbed by 5 x 2.2 = 11 %. There since 2026-12-24.
  - *Refused: to ignore a time that goes back in `FlowLimit::tick()`.* It hides the cause. (The windows that seem to last 999 ms and wait
    for one count more, 1.25 s, would stay too, but they are very rare: 1 in about 3900 simulated.)
- **2026-12-29, decided by the owner: the flow held is at least 1.0 ml/s** (`HELD_FLOW_MIN_ML_PER_S`, 0.5 before).
  - *Seen on coffee #9 of 2026-12-29*, found too slow (50 g in 78 s): In - Out was 0.45 ml/s at the end of the hold at 9 bar, as the first drops came, so 0.5 was held. The puck
    then opened, and the pump gave way to stay at 0.5: 3.1 bar 10 s later, 0.6 bar at the end. #4 (0.60 ml/s, 65 s) went the same way; #3 (0.90 ml/s) lasted 43 s.
  - A puck that cannot pass 1.0 ml/s stays at the pressure limit of the phase, 9 bar, until it opens.
  - Untried on a coffee.
- **2026-12-29, decided by the owner: a negative flow through the puck counts as 0** (`FlowLimit::tick()`), so that the pump climbs back.
  - *Seen on coffee #8 of 2026-12-29*, ground far too fine: in the last phase of "Adaptive" the pressure fell from 9.0 to 5.0 bar in 11 s and the pump
    went down with it, 63 to 51 %, until the no-flow safety paused it. In - Out was negative in every window, a window under 0 corrected nothing, and the
    3 % per bar of the entry above worked alone. The recorded measures given to the code give the recorded levels again (1 % apart at most).
  - *The old test* (`entered >= 0`) dates from 2026-11-24, when the only volume was In. In never goes down, and the volumes start again from 0 before a
    regulation begins, never during one: it protected nothing, and nothing replaces it. "Constant Flow", held on In - Out too, gets the same rule.
  - *Simulated* on the pump and the OPV of the study of 2026-12-24 (the OPV set to what #8 shows), a puck that lets nothing through: the pressure
    stays between 8.6 and 9.1 bar where it fell to nothing (6.5 and 10.1 with an OPV that lets back twice as much); from 5 bar and 51 % it is back at 8.5 bar in 6 to 9 s. **Untried on a coffee.**
  - *Not cured, and not new:* a pressure that climbs back fast passes the limit of 9 bar, up to about 10.4 bar for 3 to 4 s in simulation (#8 itself, after its
    pause: 9.85 bar). The lock at 12 bar is far.
  - *Tried in simulation and not kept:* no move down with the pressure while the flow is under the one held. It changes nothing for a blocked puck
    and lets more water through on #4 (4.2 ml over instead of 3.1).
  - Coffees #3, #4, #248 and #254 replayed: the same levels at every step, their In - Out never goes down.
- **2026-12-25, decided by the user: a held flow stays the flow through the puck (In - Out), at the end of the hold.**
  - Not the flow into the cup (the scale): it comes late (the puck, the fall, Bluetooth and the phone), the scale may be missing or disturbed, and
    there is nothing to measure at the end of the hold (coffee #4: first drops at about 18 s, end of the hold at about 19.5 s), so the flow would have to be
    fixed in advance. The scale stays for the stop and to judge the result. The cup gets more than In - Out at first (#3: 2.2 g/s for 1.5 ml/s; #4:
    1.7 for 1.0), about the same at the end of #4; not fully explained. If the cup is ever wanted: a slow, bounded correction of the
    flow held by the scale, over the loop on In - Out, which works alone without the scale.
  - Not the mean over the hold (0.84 instead of 1.02 ml/s on #3, about the same on #4): the end is what the puck lets through now, and GaggiMate takes
    the value at the change of phase too. To look at again if the coffees whose flow rises during the hold run too fast or taste worse.
- **2026-12-24, decided by the user after a review: a flow does not climb behind a pressure limit**, whatever holds it (a flow of the pump, the LIMIT
  of the menu under the pressure of "Flat", a constant flow, a held flow and its 2.2 ml/s by default): while the limit gives the lower level of
  the pump, the level of the flow may come down, not climb (`PumpController::step()`). Else a fine puck that opens let up to 0.7 ml/s more than
  asked through, for a long time. On made up pucks (`test_held_flow`, `test_flow_under_pressure`) the overshoot goes from 0.37 to 0.20 ml/s for a held flow, from
  0.71 to 0.12 for "Flat" with a LIMIT of 2 ml/s; what is left is the slowness of the loop. A puck that does not meet the limit gets the same levels as
  before. A PRESSURE phase with a flow limit (no profile has one) keeps its climb. Not validated with coffee.
- **2026-12-24, decided by the user: the JSON may do more than GaggiMate, but a GaggiMate profile must still be imported.** First use:
  the end condition of the "Auto" pre-infusion can be written in a JSON (`{ "type": "resistance" }`) and chosen in the profile editor.
  It must NOT bring an "Auto" choice into the settings of Adaptive: only `"menu": true` gives a pre-infusion setting, never the targets
  (pinned by `test_puck_resistance` and `test_remote_settings`). Choices of the assistant: no threshold in the JSON; a pre-infusion phase
  whose pump runs only (the firmware watches the puck nowhere else); in a `menu` profile it is the default "Auto", refused beside `pumped`; when another
  target of the phase is reached first, that is a normal end, not the timeout of "Auto" (before, any other end counted as the
  timeout; the profiles of the menu have no other target in "Auto"). No profile was changed. Not tried with coffee.
  Decided by the user the same day: such a phase without a longest duration is refused, by the editor and the converter. A puck that never
  resists would run it to the target volume or to the error of 120 s.
- **2026-12-24, decided by the user: a ramp may follow the weight in the cup or the water pumped instead of the time**, to import the
  GaggiMate profiles faithfully. Before, `"target": "volumetric", "duration": 10` ran as 10 seconds instead of 10 g. The meaning is the one of GaggiMate (the
  code is ours): what came since the start of the phase over the length of the ramp; a length of 0 goes up to the target of the phase, else the
  ramp follows the time. No profile of the menu uses it.
  Choices of the assistant:
  - the cup is the one of the screen (`cupMl()`), without the water still expected after a stop, which only the end of the extraction adds. Not
    the live value of the end condition: what is counted before 1 bar is taken back at 1 bar;
  - the setpoint never goes back within a phase (on a GaggiMate it follows a weight that falls): a cup lifted must not lower the pressure;
  - always possible, without the scale too (a GaggiMate follows the time when the brew does not aim at a volume);
  - a ramp over the water that starts from a setpoint of 0 is refused by the converter and the editor. On a simulated puck the pump stayed
    off to the end (pressure), or was paused for a lack of water (flow). So is any ramp over the water in a `"menu": true` profile (not a
    GaggiMate key): a pre-infusion set to 0 or a flow limit would bring it to the same point;
  - a ramp over the time without a length lasts as long as its phase, as on a GaggiMate (`auto.json` of theirs has one). Before, its setpoint
    was reached at once; no profile of the menu has such a ramp.
  Cost: 360 B of flash, 8 B of RAM; the size of a profile does not change (the field was padding), nor does the data flash.
  NOT validated on the machine: the feel of such a ramp, the loop of a pressure that rises with the flow it makes, and a ramp from a very
  low pressure without the scale (after a long soak): the cup stays at 0 until 1 bar has held, so the ramp waits for it.

- **2026-12-27, asked by the user: a cleaning program (backflush, blind basket) as a utility profile, launched twice.** Once with detergent, once with
  clear water after the basket is rinsed; the second push of the start button is the pause, so the format gets no "wait for a push".
  Agreed with the user: five times 10 s at 9 bar and 10 s of release (9 phases, the most a profile holds); a pressure held and not the pump at 100 %,
  as the OPV opens at 10.5 bar and leaks; one flag `utility` ("this is not a coffee") from which everything else follows (no journal, curve, tare,
  weight, learning, CAL nor result; an overpressure is journalled); last in the list; the no-water safety kept; the program ends if the basket was forgotten.
  Choices of the assistant, to be confirmed:
  - Clean is chosen in the RAM only (`Settings::utility`, beside `profile`, which stays the coffee): it stays for the second launch, a standby or a
    restart gives the coffee back. The layout of the data flash does not change, and Clean needs no slot;
  - one threshold, `UTILITY_PRESSURE_BAR` 5 bar, for both questions (is no flow normal, is there a basket): half way between the 9 bar held and
    the free flow, under 2 bar. NOT measured on the machine;
  - the basket is judged at the end of EVERY pressurise phase, not of the first only: the same line of code, and a basket that leaks ends the program too;
  - the user sees "No basket" in orange in place of the name. Not the blinking drop: it means the tank, and it asks for a push that clears it;
  - no settings, so a utility phase must have a duration and no target (refused by the converter and the editor otherwise);
  - `s` leaves it out of its profiles (the page and the app find them by slot) and says `UTILITY Clean` in a line of its own, which they ignore.
- **2026-12-27, after a separate code review asked by the user (choices of the assistant).** With a utility chosen (`MachineControl::checkUtilityPressure()`): its programme needs a
  pressure to trust, before and while it runs ("No sensor"), as a regulated pump without its transducer goes to 100 %, which is meant for a coffee and not for a blind basket; and a
  flush stops when the pressure climbs over 5 bar, the basket being still there. The climb is asked too, because the boiler side may still hold the pressure of the programme. Not tried
  on the machine; the simulator has no basket during a flush, only `test_machine_clean` checks it.
- **2026-12-27, decided by the user: a utility has no settings mode and no warm up of the cup.** The long push of the encoder does nothing (as on the profile
  screen: no arc of the hold), because the settings left would be those of the machine and the temperature, which would change the one of the coffee under it. The select button
  makes a flush only: a long push and the second push of a double leave the flush that has just started alone. Refused in one place, `MachineControl::startWarm()`,
  so `g warm` too.
- **2026-12-28, decided by the user: the steps of "Clean" in place of the volume, "3/5" with the tag PUMP or WAIT** (first of three drawings shown; refused: a word,
  "Pressure" / "Release" / "Done", which does not say how far it is, and a row of bars and dots, which repeats the arc). "0/5" at rest, back at once at the end, no hold. The steps take the
  place of the weight of the scale too. The control counts them from the phases of the profile (`MachineSnapshot::step`, `stepCount`, `stepPumps`); at rest the screen reads the
  count in the profile chosen (`DraftView::readySteps()`), as it does the target volume. Choices of the assistant: the battery of the scale is hidden too while
  Clean is chosen; the row fades from one phase to the next, as for every other tag that changes.
- **2026-12-28, decided by the user: no temperature with "Clean" chosen, the steps and the time both in large digits** (second of three drawings shown; refused: the rows of
  before, only moved to the middle, and a giant counter over a small time). The layout is `UTILITY_*` in `Layout.h`; the steps are no longer in small digits anywhere. Its slash is the glyph
  '<' of `FontLarge`, 32 px high: the one of `FontUnit` is lost between two large digits. The temperature stays on the steaming screen, where it is what is
  being done. Choices of the assistant: a flush shows its water in whole ml and never the weight, because "57.3 ml" in large digits does not fit in the 104 px at that
  height; between this layout and the one of a past coffee the backlight goes dark, with the times of the profile screen: the icons, the rows and the graph
  are not at the same places, a fade row by row would have both layouts on the screen.
- **2026-12-28, decided by the user: "Clean" says nothing of a probe fault.** Its screen has no temperature, so no "ERR", and nothing takes its place (refused: words in place of the
  name): cleaning needs no heat. The heater is off and the fault latched as ever; "ERR" is there as soon as something else is shown: a coffee profile, a past coffee, the steaming screen.
- **2026-12-28, asked by the user: the arc of "Clean" makes a circle for each phase, PUMP and WAIT alike** (before: one for the 90 s). The time in digits stays the one of the whole
  programme. Choices of the assistant: the circle is full 0.3 s before the end of its phase (`ARC_CLOSED_MS`, as after a coffee), so the change of the tag and the return to 0 are the same moment;
  it goes back by unwinding, 12 segments a pass, not by the erasing of the ring, which takes two whole rings in a row with the pump on.
- **2026-12-28, asked by the user: the start button PAUSES "Clean", the next push resumes it** where it stopped (before: it ended it). Decided by the user: the select button ends a paused Clean,
  and so does another profile; the profile screen closed on Clean leaves it paused. Coffees, "Manual", "Time", the flush and the warm up end on the start button as ever.
  Choices of the assistant:
  - the pause has the valve closed, as the WAIT phases: no pressure is held in the basket for as long as nobody comes;
  - the other profile counts when its screen CLOSES, not at each turn: the turns pass over other profiles, and Clean may be the one come back to. The control ends the program when it is given another
    profile (`MachineControl::settingsValidated()`), whoever gives it;
  - the select button on that screen, with another profile: it ends the program and no flush starts, the blind basket may still be there;
  - a turn to the left does nothing: a past coffee would take the screen of the program that waits;
  - a pressure phase that was paused does not judge the basket: its last second may be too short to build 5 bar;
  - a forgotten pause ends after the 5 min of the pause for lack of water, without an error: nothing is wrong with the machine;
  - `g start` resumes but never pauses: sent twice it must not undo itself.

- **2026-12-29, decided by the user: no flush with a cleaning program chosen, as for the warm up** (before: the select button made a flush only, 2026-12-27). A double push that ends
  a paused "Clean" started a flush with its second push, with the blind basket maybe in place. Refused in one place, `MachineControl::startFlush()`, so `g flush` too
  (`ERR no flush with a cleaning program`); the select button still ends a paused program. Choices of the assistant: the stop of a flush against the blind basket
  (`SafetyRules::utilityFault()`) and its screen stay, as a backstop: a choice of "Clean" that crosses the start of a flush (the screen one pass behind: a knob turned in the pass of a
  `g flush`, or the two tasks of the ESP32) is not refused by this rule.
- **2026-12-27, decided by the user: the profile "Const Flow" is removed, its pump mode is KEPT.** `"constant-flow"` (`PROFILE_PUMP_CONSTANT_FLOW`, its constants, the
  rules of the converter and of the editor, its tests) has no user in the menu, on purpose: it may serve a profile to come. Do not clean it up as dead code. Its tests run on
  a profile of their own, `test/stubs/ConstantFlowProfile.h`.
  Slot 4 is free again. **Asked by the user the same day:** the values of a slot without a profile (4, and 7 and 8 never given) are blanked at the start, once, so that a new
  profile that takes the number starts from its own defaults. So a number may be reused, but never in the same firmware update as the removal: the version without the
  old profile must have started once. No identifier of the profile is kept per slot (the simplest thing: the move to the ESP32 is near). "Without a profile" is said of the
  whole `PROFILE_LIST`: a profile out of the menu for want of its sensor keeps its values. A machine whose choice was slot 4 starts on "Ascaso" (`profileIndexOfSlot()`). No name is kept for the old lines of the journal: their text says "Ascaso".
- **2026-12-30, chosen by the owner: the descaling program, "Descale", a second utility profile** (how to use it: [DOCUMENTATION.md](DOCUMENTATION.md#the-descaling-program)).
  The heater off; phases that end on a volume instead of a time; a second soak; a wait for the start button before the rinse.
- **2026-12-30, decided by the owner: once "Descale" has started, the machine is locked in it until its rinse has reached its volume**, so that no coffee nor steam is made with descaler in
  the boiler. Only the start button works, no pause expires, the heater stays off. The way out is the ON/OFF switch: the lock is in RAM only.
- **2026-12-30, decided by the owner:** nothing on the screen tells of the lock.
- **2026-12-30, decided by the owner: a fault leaves "Descale" where it was** (transducer, pump dimmer, buttons): a pause with the pump off, the water already pumped kept, and only the
  start button resumes, once the fault is gone. Before, it ended the program, which began again from its first phase. One rule for all the phases: a soak is paused too (choice of the
  assistant). The overpressure still ends it, until a restart.
- **2026-12-30, asked by the owner:** the screen says "Error" for all these faults, until the resume; which one is said by the console only.
- **2026-12-30, refused by the owner:** a limit on the temperature of the boiler at the start of "Descale"; the refusal by the bridge of an update of the Nano R4 during a descale. The
  documentation says not to do either.
- **2026-12-31, decided by the owner: the volumes of "Descale" follow the size of the boiler.** Twice 650 ml of descaler (300 before), then twice 900 ml of rinse with a rest of the pump of
  1 min in between (1 l in one go before). The boiler of this machine is a real one (told by the owner), about 325 ml by the sellers, not measured; the boiler of a Gaggia Classic, whose manual
  takes 300 ml at a time, is 74 ml. With a perfect mix, 300 ml left 40 % of water in the boiler for the first soak, and 1 l of rinse left 4 % of the descaler; now 14 %, then 0.4 %.
  The 1 min of rest is a guess: a vibration pump is not made to run for minutes on end. The grouphead is still not rinsed by the program: the documentation says to do it by hand
  (superseded the same day, below).
- **2026-12-31, asked by the owner: "Descale" ends with a rinse of the grouphead, the wand closed, of 100 ml at least.** The program waits for the start button ("Close wand"), then 150 ml go
  out by the open valve; the lock and the cold boiler last until then. Choices of the assistant: 150 ml; the pump holds 4 bar at most instead of 100 %, so that a blind basket left there
  makes a pause and not the overpressure lock; what a wait is for is read from the valve of the next phase (closed: "Fill tank", open: "Close wand"), without a new key in the JSON. A profile may
  now have 10 phases (9 before): `ShotProfile` 520 to 576 B, so the ceilings of the three functions that hold one in `check_stack.sh` go up by 56 B (two of them call each other: 112 B
  more at most, for 7.7 KB never touched on the board on 2026-12-24).
- **2026-12-30, asked by the owner:** a push in the first 1.5 s of the wait before the rinse is ignored (`FILL_TANK_PUSH_IGNORED_MS`): it was meant to pause the soak.

## 3. Extraction, pre-infusion, flush and warm up

- **2026-12-05, asked by the user.** The flush and the warm up of the cup are NOT part of an extraction (no flush after it, no
  `FLUSH_WAIT`). Short push of the select button = flush (setting `flush`, 1..10 s, default 5); long or double push = warm up
  (setting `warm`, 30..100 ml, default 60, tag WARM; In - Out without loss, not journalled, no 30 s result: ready at once).
- **2026-12-05, asked by the user.** A flush that becomes a warm up: the water of the flush is counted without being shown (superseded on 2026-12-27, below: it is shown) and is
  part of the warm up volume, its time is part of the duration, and the arc goes on from where the flush had it.
- **2026-12-05, asked by the user.** Pre-infusion Off / Auto: the setting is 0 = "Off", 1..50 = ml, 51 = "Auto"; the encoder goes
  Off, Auto, 1 ml... "Auto" ends when the puck resists: In - Out drops under 80 % of its peak for 0.3 s (60 % / 0.5 s until
  2026-12-09, changed because the end was often not detected; still guesses). Valid only if the OPV pressure is reached. The screen
  counts the ml sent UP during "Auto". The words "Off" / "Auto" are drawn with their own font (`FontWord`). (The flow judges the end only
  without a pressure since 2026-12-24, next entry.)
- **2026-12-24, decided by the user: the PRESSURE ends the "Auto" pre-infusion**, once it stays at `PREINFUSION_AUTO_PRESSURE_BAR` (2.0) or
  more for 0.3 s. It measures what is wanted, and a change of the pump level does not deceive it as it does the flow. The flow criterion
  stays for a pressure that cannot be trusted (no transducer, a fault), and only then: the two are never combined. The timeout
  and the end on the target are unchanged. No setting in the menu.
- **2026-12-24, choices of the assistant, to be tuned on the machine.** The 2 bar are a first guess from four "Adaptive" curves (1.2 to 3.5 bar
  in 2.5 to 4.5 s; noise 0.01 bar). The first 2 s stay not judged with the pressure too: the valve has just opened and the pump starts, and
  the weighed "Adaptive" coffees reached 1 bar at 7.5 to 9.5 s only (`tools/first_drop/compte_rendu.md`). The confirmation starts again when the signal changes during the phase.
- **2026-12-06, asked by the user.** At the timeout of an "Auto" pre-infusion without resistance the extraction is NOT lost: it
  goes straight on to the main phase, the wait skipped, up to the target. It replaced "the WHOLE extraction stops".
- **2026-12-06, asked by the user.** Such an extraction, and one paused for lack of water, is "degraded": no CAL offered and no loss
  correction by the scale.
- **2026-12-24, asked by the user: the target reached during the pre-infusion ends the extraction.** Nothing watched the target there: with a
  puck that does not resist, "Auto" ran to its timeout and the simulator gave 84 ml for a target of 40. The rule is the one of the main
  phase (estimate or weight, plus what comes after the stop), in the pumping phase and in the wait, for "Auto" as for a volume and
  for every profile: a phase of the pre-infusion without a volume target takes the one of the main phase that follows
  (`ShotProfile::volumeTarget()`), so the fill and the soak of "Adaptive" are concerned too. End reason `TARGET`, ended in `PRE` or
  `WAIT`: a complete coffee for the recall and for the filter of the journal page.
- **2026-12-24, proposed by the assistant, accepted by the user.** Such an extraction is treated as one stopped by hand before its main
  phase: no stop delay learned, no CAL, no loss corrected. The water that comes after the stop is therefore not counted: the volume shown and
  journalled is the one at the stop, under the target by the anticipation.
- **Asked by the user.** ONE timeout for the pre-infusion in volume and "Auto": `pretimeout` (phone setting, 5..120 s, default the
  30 s of the profile); in volume the timeout goes on to the next phase.
- **2026-12-06, asked by the user ("do not waste the coffee").** No water in an AUTO / profile extraction PAUSES it: pump off, the
  VALVE AS IT WAS, state and phase kept, the drop blinks, no journal line, the curve not recorded. The start button resumes: same
  phase, the times shifted by the pause (neither the duration nor `DURATION_MAX` count it). It replaced the stop with `END_NO_WATER`.
  MANUAL and the warm up still stop in error.
- **2026-12-08 (review).** A pause nobody ends stops in error after `NO_WATER_PAUSE_MAX_MS` (5 min): a paused extraction counted
  as activity and the standby never came.
- **2026-12-21 (review).** A regulated pump at level 0 by its own regulation (pressure over the setpoint or the limit, a choked
  puck) is not counted as "no water": the 5 s start again when it runs; `DURATION_MAX` still ends a shot that stays choked.
- **Asked by the user (precision on the volume).** The pump stops BEFORE the target: `volume + stopDelay x flow >= target`, checked
  on every pass. The stop delay is learned after every extraction that ends in the main phase (water that came / flow at the stop).
  Do not remove the learning. Measured 2026-11-19: 100 ml of In are followed by 2 to 3 ml more.
- **2026-11-24, decision of the user, may change (reminder). REPLACED 2026-12-23, next entry.** While a flow limit applies the stop delay is NOT learned (as coded: on the "Ascaso" profile only; "Bloom", added later with its own delay, learns it with its limit; kept so 2026-12-22): the flow
  read at the stop is noisy with a lowered pump, and the water after a stop is probably partly a fixed volume, so a delay in
  seconds does not carry over. Options for later: a second learned delay for the limited mode, or a stop by a fixed volume.
- **2026-12-23, decided by the user, replaces the entry above: the stop delay is always learned, no exception for a flow limit.** The settings
  of a profile change rarely, with or without a limit, and the learning adjusts to those selected: a delay learned even while they are
  being tuned probably does better than none. One delay per profile, no second one for the limited mode. Unchanged: a flow under 2 ml/s at the
  stop (0.5 g/s on the scale) teaches nothing, so a limit under 2 ml/s teaches nothing without the scale.
- **2026-12-24, decided by the user: an extraction that ends on the DURATION of its last phase teaches nothing.** When the last phase of a
  profile ("Adaptive") reaches its duration before the target, the drops after the stop are not counted, the stop delay is not learned
  (nor the loss corrected: the code already did both). This is wanted, not a defect: an extraction that stops on the time probably had a problem.
  (The drops: superseded on 2026-12-29, next entry. Still nothing is learned.)
- **2026-12-29, asked by the owner after coffee #8** ("Adaptive", 46.9 g of 50, ended by the 80 s of its last phase): **the curve and the arc stay still for a
  moment, as long as in the normal case, before the scale slow / normal / fast comes.** Done by the cause: a coffee that ends on the duration of its last phase has its last
  drops counted as one that reaches its target (`STOP_SETTLE_MS`, `SCALE_SETTLE_MS` weighed). The result, the line of the journal and the curve get them; the arc stays where it
  is and does not close, the target was not reached.
  - *Nothing more is learned:* no stop delay, no loss, no first drop, no CAL (`ExtractionController::endOnDuration()`; `test_machine_arc` compares with the same coffee stopped by
    the button, which teaches).
  - *What follows from it, as after any coffee:* for these 2 or 5 s a push starts nothing, the steaming mode waits, a flush cuts the count.
  - *Not changed:* "Manual", "Time", a utility, and an end within the pre-infusion, which counts no drops on the target either. The curve of the screen and of the R4 stops at 90 s: "Adaptive" ends by its time
    after 88 s at least, so the fall of its pressure is mostly missing there (the file of a curve of the ESP32 has it).
- **2026-12-29, chosen by the owner among six pictures: the tag TIME over the seconds says that a coffee was ended by the duration of its last phase**, on its result and on a recalled
  one (`PHASE_TAG_TIME`, `coffeeEndedOnTime()`). The word is TIME, not TIMEOUT.
  - *Not taken:* the arc left open over the scale, "Time out" beside the verdict, the missing grams ("-3 g"), an hourglass in place of the clock, the clock filled in orange.
  - *Choices of the assistant:* a flush over the result has the place, then TIME comes back; "ERR" hides it, as the scale and the graph; it wins over the word "Fast", at the same place.
- **2026-12-07, asked by the user.** The learning gains are phone settings: `flowgain` (0.3) and `scalegain` (0.5, was a fixed 0.3).
  The learned stop delays themselves too (`flowstop`, `scalestop`: first read only, then editable), and `barloss`.
- **2026-12-21.** The warm up by a long or double push is armed as soon as nothing ran BEFORE the push, without asking the machine
  again whether the flush started (the interface only knows the snapshot of the pass before); the long push and the second push
  check that a flush runs, passes later. Kept in mind for the port: a second push that comes before the flush is published would be
  taken for a stop; the control will have to decide.
- **2026-12-09, asked by the user.** The steps of the pump regulation are on a fixed grid (`PRESSURE_CONTROL_PERIOD_MS`), and the
  writes of a start are done before the pump starts (an old start time must not end the pre-infusion at once).
- **Decided by the user.** The writes at the start of an extraction (settings, the pending journal line, the rest of the curve)
  are done BEFORE the pump starts. Measured in the worst realistic case: 5 block operations, about 250 ms; 7 at most by the code.
- **Limits.** `DURATION_MAX` 120 s. The result of an extraction stays 30 s (10 s before 2026-11-24, asked by the user), no
  blinking (asked by the user 2026-11-19), then the target volume and 0 s come back.

- **2026-12-27, decided by the user on a mock-up: during a flush the volume field shows its water,** from 0.0 ml, for every profile. It replaced the target, which stood
  still ("Manual" and "Time": 0). The water is In - Out, as the warm up counts it, so the number goes on when the flush becomes one. At the end the target comes
  back at once: NO hold of the last value (refused by the user). Over a result the volume of the coffee stays. The water still counts for nothing.
  With the scale connected the field stays its display, as during a warm up (decided by the user the same day).
  Choice of the assistant: the field goes to 0.0 at once, without a fade, as at the start of an extraction.

## 4. Cup volume, loss and calibration (CAL)

- **The machine.** Cup volume = In - Out - loss: about 24 ml stay in the puck and 5 to 6 ml leave at the backflush when the valve
  opens. Pre-infusion is controlled by volume.
- **2026-11-24.** `DEFAULT_LOSS_ML` 50: with a 40 ml pre-infusion the journal showed 37 to 53 ml, and the loss was capped at 60.
  `LOSS_MAX_ML` 200, `CALIBRATION_GAIN` 0.75.
- **Rule.** MANUAL: the volume at rest is 0 (it is not a target). CAL comes right after the volume in the cycle of the settings;
  validating a weight goes back to the volume.
- **2026-12-06, asked by the user.** A weight of CAL is validated by itself or by the next action, which validates first and then
  does its own work; nothing is dropped (a setting changed from the phone still withdraws CAL: its estimate is void).
- **2026-12-21 (review).** A CAL withdrawn by the control is never validated later: the interface ends its edit and selects the
  volume, the control ignores a weight without an offer or while water runs. Before, the old weight corrected the loss against
  another extraction (50 -> 0).
- **2026-12-13.** Without the scale, once the pressure shows that the group and the puck are full, the water is counted from that
  point (1 bar), with its own loss `barloss` (per profile, 0 to 25 ml). Journal #180, #189..#192: In - Out - weight varies from 37
  to 55 ml; counted from 1 bar it is 3 to 7 ml above the weight on the same five.
- **2026-12-19, asked by the user ("code first drop ... ne code pas en dur en fonction du profil").** First drop without the scale
  (`volume/FirstDrop.h`): 1 bar plus a learned delay; the water of that interval against its learned typical value corrects the
  count from 1 bar. Which profiles: a rule (`ShotProfile::countsFirstDrop()`: a volume target, the pump running in every phase),
  never a list. Learned by the scale and by CAL; blank = nothing changes. Study and report in `tools/first_drop/`. Not tried on the
  machine when written.
- **2026-11-26 / 2026-11-28.** Without the Out sensor, Out is ESTIMATED (`volume/OutEstimate.h`): 1.10 x (5.48 - flow In) (5.15
  before the In factor of 2026-12-02), in the main phase without limit and in MANUAL, 3 s after the phase starts. Fitted on journal
  extraction #2 only (the user asked to use only that one): 35.2 ml estimated, 35.0 measured. Not used while `FLOW_OUT_SENSOR` is
  defined. Superseded on 2026-12-22: the estimate was removed (next entry).
- **2026-12-22, asked by the user.** The Out sensor is mandatory: the option `FLOW_OUT_SENSOR` and the estimate of the OPV water
  (`volume/OutEstimate.h`, `test_out_estimate`) were removed.
- **2026-12-22 (review).** A flush started while the water after the stop is still counted is NOT refused (the push must be felt),
  but it cuts the count short: that extraction is no longer calibratable (no CAL offered, no correction by the weight of the scale,
  nothing learned of barloss or the first drop). Its line of the journal keeps the volume at the stop of the pump.
- **2026-12-24, found by a review, confirmed by a test.** A weight of CAL is also dropped while a step of the pressure calibration
  (`c filter`, `c opv`, `c flow`) runs: leaving the settings mode wrote it to the journal, a block operation of about 50 ms with the
  pump on. It is dropped as it already was while water runs, and CAL does not come back for that extraction.
- **2026-12-24, found by a review, confirmed by a test; confirmed by the user the same day**
  ("oui je garde ainsi"). An extraction stopped by hand in the pre-infusion or
  in its wait corrects no loss and offers no CAL, as one that was paused or whose "Auto" pre-infusion reached its timeout. The drops
  after the stop are measured after the main phase only, so its volume was the one at the push: a cup of 11.6 g at the push, 15.6 g in
  the end, moved the loss from 50.0 to 46.4 and put 12 in the `cal` field. Taken as a defect, under the rule that only an extraction
  that reached its main phase teaches something (the stop delay follows it already).
- **2026-12-24, found by a review, confirmed by a test, decided by the user.** Without the scale, the cup kept at 0 until the pressure has
  held 1 bar stayed at 0 in the RESULT when it never did (a puck that does not resist): a coffee ended on its target was "0 ml" on the
  screen and in the journal. The 0 is for the extraction that runs only (no millilitres over an empty cup, no number that goes back); from
  the stop of the pump the result is In - Out - loss, on the screen as in the journal. The moment the pump stops does not change. Such a
  coffee teaches nothing: no CAL (already so, its cup being 0), and its stop delay, learned until then, no longer is.
- **Open points (2026-12-06).** Flow pumps measure In (not In - Out); the stop delay of the scale is shared by all profiles;
  `PUMP_START_LEVEL` 45 was a guess (2026-12-08: the pump starts at 42 % without pressure); since 2026-12-24 it is the measured 42, and the flow limit uses the same constant: one floor for the pump (asked by the user).

## 5. Tare and scale

- **2026-12-05, asked by the user.** Bluetooth scale (Timemore Dot): the app reads it and sends `w <grams>` (never answered) while
  the machine is connected; since 2026-12-08 the ESP32 bridge does too. An AUTO extraction started with fresh weights stops on the
  weight, with its own learned stop delay; it falls back to the flow sensors if the weight stops or drops; the loss is calibrated
  by the weight (no CAL offered).
- **2026-12-05, measured.** Water tests (journal #107 to #111, no coffee, about 5 g/s) ran 6 g over the target every time: the cap
  of the anticipation went from 8 g (as GaggiMate) to 20 g.
- **2026-12-30, asked by the user: the stop on the weight adapts to the flow.** Coffee #11 (4.3 g/s) ended at 47.9 g for 50, as #5 (48.1 g) before it: the
  rest was `delay x flow`, with a delay learned on slower coffees. On 19 weighed coffees (0.6 to 4.3 g/s) what falls after the stop follows
  `flow^0.6` (0.60 to 0.64 when any one is left out). The delay keeps its place in the flash and its setting `scalestop`, but is now the one at 2 g/s. Simulated on
  these coffees: error 0.84 -> 0.36 g (rms), above 2.5 g/s 1.55 -> 0.53 g; only 5 are that fast. The flow sensors keep `delay x flow` (not studied).
  - *Not done:* the slope of the weight by a regression over 1.5 s instead of two weights 1 s apart. Steadier, but it changed nothing more on
    the three coffees that could be replayed (#9 to #11).
- **2026-12-05, asked by the user ("a scale display").** While weights arrive the screen shows the weight as it is, tenths and
  negative included, except while the target is set.
- **2026-12-05, asked by the user.** Arc of a weighed extraction: its own circle for the pre-infusion in ml and for the wait, none
  in "Auto", then weight / target, kept after the stop while the drops are measured. The flow sensor mode keeps its single arc.
  (Superseded on 2026-12-27: one circle for the whole coffee, end of the list of section 11.)
- **2026-12-08, asked by the user.** Tare: the machine prints the console line `TARE`; the bridge or the app tares the scale. A
  short push of the encoder at rest asks one (nothing running, no drops measured).
- **2026-12-21, asked by the user.** At the start button with the scale there and not within `TARE_ZERO_G` (0.5 g) of 0, `TARE` is
  printed and THE PUMP STARTS AT ONCE (nothing falls into the cup for a while, so the tare runs in parallel). The zero of the
  weighed cup is the weight at the start and is taken AGAIN on the tared weight: within `TARE_WINDOW_MS` (2 s), a weight within
  `TARE_ARRIVED_G` (1 g) of 0 whose step is at least `TARE_ZERO_G` and half the start weight; once per extraction. No tare in the
  window: the zero stays the start weight. A tare after it: a weight that falls. LIMIT, accepted: what falls into the cup before the
  tared weight arrives is not counted. Flush and warm up: no tare. Rule kept from it: never compare a weight from before the tare
  with one from after it. It replaced the start that waited for the tared weight (and the pending start, its cancel by a second
  push, the console "busy" on it).
- **2026-12-22.** `TARE_WINDOW_MS` and `TARE_ARRIVED_G` are still without a measurement: no weighed extraction since 2026-12-21.
- **2026-12-08, measured.** Weights about 1 s late until the scale was switched off: the official app asks MTU 247 (the Dot then
  puts several frames in a packet); the app now does `requestMtu(247)` before the discovery (the bridge needs nothing: NimBLE asks
  255). The link details shown next to the state of the scale were removed. VALIDATED by the user on the phone. Why it works is
  NOT proven. Command `0x08` is no longer sent (not in the official protocol; it was NOT the cause). A forced disconnection did
  not help: Android keeps the link about 4 s after the last client leaves. The official app (`com.timemore.blackmirror`) can hold the link in the background: force-stop it before a test.
- **2026-12-11, fixed.** A cup LIFTED during the measure after the stop (journal #180 said 7 g for 60 g): a weight more than
  `SCALE_LIFT_G` (3 g) under the highest of the last 16 is not followed, the result stays that peak.
- **2026-12-19, asked by the user.** The cup moved or pressed, or the scale quiet for a moment: the weight is "disturbed", the cup
  is estimated, then followed again once steady.

## 6. Journal and data flash

- **2026-11-22, asked by the user (to understand a cup of 12 ml).** A journal of the last extractions in the EEPROM, read WITHOUT
  flashing by the console letter `j`. AUTO extractions only, whichever phase they ended in; the FIRST end reason is kept.
- **Asked by the user.** The user asked for 100 compact entries, then for all the fields back "even if there are fewer entries": do
  not trade them again without asking. 66 entries became 62 when `cal` was added, and 50 on 2026-11-24 for the flow curves, as the
  user allowed.
- **2026-11-24, asked by the user.** Flow curves (In, Out, then more): one sample every 500 ms from the start of an AUTO extraction.
- **2026-11-28.** The loss is kept in whole ml (quarters of ml wrapped above 63.75). The journal of that day is in
  `docs/calibration/journal_2026-11-28.txt`.
- **2026-12-05, asked by the user.** A weighed extraction records the weight of each sample too.
- **2026-12-06, asked by the user.** The curves are a CHAIN of records of variable length (EEPROM 975..7999): everything of every
  curve, as many curves as fit; losing the old curves once was accepted. 30 s = 366 bytes (19 curves); with the pressure and
  weighed 486 (14). The head is written LAST.
- **2026-12-08, asked by the user ("as clean as possible, even if everything is rewritten").** The entry is 19 bytes, one byte per
  value (25..974), in place of 16 bytes packed in bits. The one-time migration tool was removed once the machine was migrated.
- **2026-12-08 / 12 / 14.** The level of the pump, the setpoint of the pressure, then the temperature and the power of the heater
  (asked by the user 2026-12-14, to judge the regulation before any change of it) are recorded per sample. Older curves stay
  readable: no `journal_clear`.
- **2026-12-17, asked by the user.** The curve stops with the extraction (`JOURNAL_CURVE_TAIL` 0; 1 = it goes on up to 90 s).
- **2026-12-24, decided by the user.** The option `JOURNAL_CURVE_TAIL` is removed: unused since the entry above, and a curve that went on no
  longer worked with the pauses left out. The size of a curve and its place in the data flash do not change.
- **2026-11-25.** Writes to the data flash: the R4 "EEPROM" is the 8 KB data flash in blocks of 1 KB, and every change erases and
  programs a whole block while the loop waits. Hence `flashWrite()` (one operation per block touched), one block operation per pass,
  none during an extraction or an animation, the settings written 1.5 s after the last change.
- **Rule.** `storage/Flash` is the only file that includes `<EEPROM.h>`, reads included, so that the ESP32 port only changes it.
- **Rule.** Still a prototype: no EEPROM versioning or migration. When the layout of the settings changes, change `SETTINGS_MAGIC`:
  the settings take their defaults once. When the layout of the journal or of the curves changes, run
  `pio run -e journal_clear -t upload` once (settings kept). (For the journal and the curves: superseded on 2026-12-23, migrate them.)
- **2026-12-22, asked by the user.** The older layouts `SettingsStore` could still read are removed, as the rule above says: the
  shorter areas of the settings of the phone (7, 8 and 9 bytes), the values of before the records of the profiles (temperature,
  volume, pre-infusion, wait, loss and flow limit at the addresses 1..21, given to a profile without a record), and a pump level
  of 42 or 43 raised to the minimum. A profile without a valid record takes its defaults. Checked first on the machine (`s` and
  `s @<slot>` for every profile): its area is the one of 10 bytes, every profile has its record, no pump level is under 44; nothing
  is lost. The addresses of the other values do not change, `SETTINGS_MAGIC` neither.
- **2026-12-05.** `storage/BootLog` and `platformTrace()` keep why and where the board restarted (restarts of the board powered by
  a phone). It is written 30 s after the start, not at once: the block is not erased at each start of a brown-out loop.
- **2026-12-06.** Only a slot of 0xFF bytes is a blank journal entry: the reasons DIMMER and OVERPRESSURE were taken for blank
  slots before. Outside an AUTO extraction an overpressure makes a line of its own with the phase (FLUSH, WARM, MANUAL, IDLE).
- **2026-12-12, asked by the user.** The console line `NEWSHOT` once a line of the journal (or its CAL weight) and its curve are in
  the flash: the bridge then reads `j` again.
- **2026-12-21.** The settings read by the journal line are those the extraction STARTED with (a bug of settings read after the
  stop, fixed apart).
- **2026-12-22 (review).** A block of the data flash that could not be written was lost without a trace (every caller had already
  cleared its pending flag). `flashWriteFailed()` / `flashFailures()` say it: the line of the journal, the learned values, the
  settings, the pieces of the curve and the cause of the start stay pending and the scheduler asks again every `FLASH_RETRY_MS`
  (1 s); `s <name> <value>` answers `ERR not saved` instead of `OK`. Not retried: what must be written just before a start or a
  change of profile (one try, the pump does not wait), the CAL weight of a line already written, the zero of `c zero`. (Since 2026-12-26
  each write returns its result, in place of those two globals; the same retries.)

- **2026-12-22, asked by the user ("not ugly, optimised, as long as the values are kept").** New map of the data flash
  (`storage/FlashMap.h`). Before: the settings at 0..21 and at 8000..8191 with the learned values in the holes between them, 2 free
  bytes, and the block 7 erased up to 5 times per extraction though it held the values of the profiles. Now: the log of the restarts
  and the journal in the block 0, what the machine learned in the block 1 (1024..1151, a record of 12 bytes per slot), the settings
  in the block 7 (8064..8191, a record of 8 bytes per slot), 128 free bytes. An extraction no longer writes the block of the
  settings; the loss of a profile, which the machine corrects, is kept with the learned values for that reason. What an extraction
  taught is ONE block operation (it was one per value). The steaming temperature and the duration of "Time" are one byte. The curves
  lose 113 bytes (6912). The addresses given in the older entries of this file are those of before.
- **2026-12-22.** The values of the machine were carried over that change through the console (`tools/mapping/flash_backup.py`: read, flash,
  set again, compare), as asked by the user; the firmware still has no migration. `s opv <bar>` was added for it.
- **2026-12-22, asked by the user.** The map of the data flash is a picture kept in the repository (`docs/flash_map.html`), rewritten by
  `tools/mapping/flash_map.sh` only when the map changed. The addresses are not copied: `test/test_flash_map.cpp` saves each value and looks at
  the bytes it touched, and fails when two values share a byte.
- **2026-12-22, accepted by the user for the R4, not for the ESP32.** The ring of the curves enters the block of the settings
  (7168..8063) and the block of the learned values (1152..2047): the curve that falls there erases and programs that block, and a
  power cut at that moment (the R4 is switched off with the machine) loses the settings or what was learned. Found by a review;
  the sentence above ("an extraction no longer writes the block of the settings") is true of its line and of what it teaches, not
  of its curve. Kept as it is on the R4 (`CURVES_IN_SETTINGS_BLOCK` in `FlashMap.h`); the storage of the ESP32 must keep the curves
  out of those blocks. `test_machine` (`flashOfManyExtractions`) now follows every write of whole extractions until the ring has
  turned: no byte of the settings changes, nothing lands outside the zones, and only the curve touches the block of the settings
  (2 extractions of 16 in the test).
- **2026-12-23, decided by the user: the cup to the tenth, in ONE field.** `cupTenths`, 16 bits in tenths of ml or of g, rounded to the
  nearest, never cut (it was a byte of whole ml), like the volumes In and Out: no tenths kept apart from their number. The entry is 20
  bytes, so 49 entries fit the block in place of 50 (25..1004). `j` prints it with one decimal for ml and g alike. The volume shown,
  the journal and the recall come from that one number: the whole ml on the screen are the tenths rounded (superseded the same day: the
  control keeps the volume unrounded, the whole ml of the running extraction and the tenths of the end are each ONE rounding of it). `cal` stays one byte of whole
  grams: it is typed in whole grams, and for a weighed extraction it is only a copy of the cup.
- **2026-12-23, decided by the user: when the mapping changes, the data is migrated**, not erased: read the data flash, save it, convert
  it, write it back, reflash. Still nothing in the firmware: the conversion is on the PC (`tools/mapping/journal_migrate.py`). The console has no raw
  access to the data flash and none was added to the firmware: a sketch gives it (`tools/mapping/flash_image.cpp`), which also keeps both
  firmwares away from the journal between the reading and the writing. `journal_clear` stays the fallback.
- **2026-12-23, found by a code review, confirmed by a test: a curve in three blocks wrote two of them in one pass.** A record has up to
  1446 bytes, so it can touch three blocks of 1 KB (128 samples weighed with the pressure, 64 s, are enough); the two after the one of
  its header were ONE step: about 100 ms in one pass at rest, the pump off, no data at risk. `Journal::stepCurve()` now stops at the
  end of each block, from the one after the header up: the ORDER of the block operations and the bytes are those of before, only
  spread over one more pass (writing from the last block down was as simple but changed the order). The block of the header still
  comes after them and the head last, so a power cut between two parts leaves what it left before: the old head, the last curves, and
  the oldest ones where the new record fell not shown (their checksum). `flushCurve()` goes up to `CURVE_PARTS_MAX` (4) parts, worked
  out from the longest record: with 3 the head would be dropped, and the curve with it. A start waits for the same 4 block operations
  at most for a curve not written yet.
- **2026-12-24, found by a review, confirmed by a test.** The steaming mode asked during an extraction starts once the line of that
  extraction is made for the journal, one pass later at most. When the dimmer went silent with the steam switch already closed, the mode
  started in the pass of the fault: the extraction is not updated in the mode, so its line (`DIMMER`) waited for the end of the steam, was lost
  on a power cut, and its curve was filled with samples that never were.
- **2026-12-24, found by a review, confirmed by a test.** The curve stops at the pause when the extraction ends in it (nobody came back
  after `NO_WATER_PAUSE_MAX_MS`, or an overpressure). The recorder took at once every sample due since the pause began: 29 samples became
  180 for 14 s of extraction, on the graph and in the flash. The layout does not change, nor any curve without such an end: "record only
  while something runs or settles" was tried, and lost the last sample of 9 ordinary curves out of 400.
- **2026-12-24, found by a review, confirmed by a test.** An overpressure while the drops of an extraction are counted makes two lines:
  the one of the extraction, with its own reason and the volume at the stop (the count is cut, as by a flush), then `OVERPRESSURE` ended
  in `IDLE`. Before, the journal said `TARGET` only while the machine was locked. The first line and its curve are written in the pass of
  the overpressure, the pump being locked off already (up to 5 block operations), as when an overpressure comes at rest.
- **2026-12-24, found by a review, confirmed by a test.** A warm up is refused until the line of the last extraction is made for the
  journal. A dimmer fault ends an extraction after its step of the pass, so its line is made in the next one: a warm up asked in between
  cleared the end of the coffee, and its own (0 s) was written in its place. A flush clears nothing: it is not refused.

## 7. Console, phone, bridge and app

- **2026-11-22, asked by the user.** `tools/journal/journal_view.py` (standard library only) draws the journal as one HTML page. No
  automated test: check it by eye with `--demo`.
- **2026-12-05.** The USB write of the R4 waits without limit for the host (reading from a phone rebooted the board): console text
  goes through `platform/ConsoleOut`, never more than the USB buffer takes. Do not use `Serial.print` for the console.
- **2026-12-05, asked by the user; tried on their S26+.** Android app (`app/`): a WebView of the one journal page, tabs Journal /
  Settings (in the browser too). (Superseded on 2026-12-29, below.) Plugging the board in opens the app and connects (it replaced the "no automatic connection" asked
  earlier that day).
- **2026-12-05, asked by the user.** Settings from the phone: the line `s` / `s <name> <value>`, refused while anything runs,
  written at once: the settings of the menu, temperature offset, loss, standby, steaming timeout, pump level of the pre-infusion.
  `prepump` 0 = the level of the profile.
- **2026-12-09.** The app moved from `machine/tools/android/` to `app/`, and the journal page to `web/` on 2026-12-14. The old
  sketch `tools/journal_dump.cpp` is gone (the letter `j` does its work).
- **2026-12-06, asked by the user.** The CI builds the app on every push and keeps the debug APK.
- **2026-12-08.** ESP32-S3 bridge (`bridge/`), USB host of the R4: scale, journal page over Wi-Fi, R4 flash. It embeds the journal
  page at every build: a change of the page is a change of the bridge too.
- **2026-12-08, asked by the user.** Standby screen off: the backlight goes off `screenoff` minutes (default 10) after the standby
  began, until the wake-up; a phone setting. The remote area (10 bytes at 8100) is FULL.
- **2026-12-08, asked by the user (to leave the machine powered during the development).** Boiler on / off: remote setting
  `boiler`, kept through a restart, nothing on the screen of the machine. Since 2026-12-19 (asked) the page switches it with the
  button of its home page only, not in the Settings tab.
- **2026-12-09, asked by the user.** An image sent while the R4 is off waits in the bridge and is written at the next power-on.
  The console `v` answers `VERSION <v>` and the image holds `COFFEE_VERSION=<v>`: keep that format, the bridge reads it.
- **2026-12-09, asked by the user.** The answer to `j` goes out a little in each pass (in one go it kept the loop about 700 ms): what
  the USB takes, one curve search per pass, longest console pass about 29 ms. The journal and the drawing take turns meanwhile.
  The longest pass with the pump of each extraction is kept in its journal line (`slowPass`), and `p` prints a `TASKS` line (asked
  by the user: to know which tasks are long).
- **2026-12-14, asked by the user.** The calibration steps `c sweep` and `c step` were removed; `c zero|opv|filter [level]|stop`
  remain.
- **2026-12-19, asked by the user.** Update of the app over the Wi-Fi: the bridge keeps the APK and the app installs it.
- **2026-12-29, asked by the user: a faster transfer of the app.** The APK took 16 s from the bridge to a PC (2.8 MB at about 180 KB/s), and went twice from the PC to the
  bridge. Two changes, none in a firmware:
  - *R8 shrinks the debug build*, 2,776,861 -> 135,993 bytes: 2.5 MB were libraries in which the app calls almost nothing (Kotlin, brought by the annotations
    of the USB library). Still the debug variant, so the same name and the same key: it installs over the app of before. The names are kept
    (`-dontobfuscate`, a readable trace). The code is compressed in the APK too: 65 KB less, no difference seen in the time of the installation.
    What is reached by name has its rules in `app/app/proguard-rules.pro`.
  - *`curl --digest`* in place of `--anyauth` for the uploads (`/app`, `/update`): the question that brings the number of the Digest has an empty body, the file
    travels once. The handlers already took an empty body (`isMultipart()`).
  - The room kept for the app in the files (3 MB on the bridge, `appRoom()` on the ESP32) is not changed: an app without R8 still fits.
- **2026-12-21, chosen by the user (review).** The wait for a reader of the console that stalls or reads slowly is a budget of the
  PASS: 1 s in all at rest, 100 ms in all while the pump may run; once spent, the rest of what the pass prints is dropped; the
  console does not feed the watchdog. A reader that keeps up loses nothing; a slower one loses the end of what a pass prints:
  accepted by the user. It replaced one wait per answer, which added up: proven, 10 letters to a stalled reader made a pass of
  10 s at rest (60 s with a slow reader, the heater relay frozen, about 1.1 °C/s at full power) and of 1 s with the pump on.
- **2026-12-21 (review).** The first line of a step of the pressure calibration is printed with the budget of a running pump
  (proven: a pass of 1000 ms, pump on, valve closed, no overpressure check).
- **2026-12-21 (review).** The extraction and a calibration never own the pump together: a `c` or `o 1` read in the very pass of a
  start is refused by the control on its real state.
- **Noted 2026-12-21 (review), not changed.** The valve opened by hand (`o 1`) has no time limit and stays open in standby.
  Intended (it is a tuning tool), confirmed by the user 2026-12-22.
- **2026-12-22 (review).** A console line longer than 31 characters is dropped WITH its tail, up to its newline (the tail was read
  as commands: an `o 1` in it opened the valve). The drop also ends 500 ms after the last character, because noise may never send
  a newline and the bridge sends `j`, `p` and `v` without one.
- **2026-12-24, decided by the user.** What makes the machine or the scale act through the bridge (`/command`, `/send`, `/tare`) wants a
  POST with the header `X-Coffee: 1`: before, any web page opened on the home Wi-Fi could start the pump with one link. Still no password
  for the console (asked 2026-12-11). All the letters go by POST, also those that only read: no list of harmless letters to keep up to date.
- **2026-12-26, chosen by the assistant** (the check itself asked by the user). The header does not stop DNS rebinding (a hostile name that leads
  to the address of the bridge): every route of the bridge, those that read too, also refuses a `Host` that is not `coffee-screen`,
  `coffee-screen.local` or a numeric address. ANY numeric address: rebinding needs a name, and the user is never locked out by an address that has
  changed. No `Host` at all is accepted: no browser does that. The names made by a router (`coffee-screen.home`) are refused: nothing here uses them,
  and some of these endings can be bought.
- **2026-12-26, asked by the owner.** 10 samples per second of each extraction, kept by the bridge, 10 coffees at most: the R4 prints one line
  every 100 ms (`S ...`, `control/LiveSamples`) and keeps nothing. Choices of the assistant: a sample that finds no room in the USB buffer, or the
  journal being sent, is lost, never sent later; its `ms` is the real time of the pass, not the one of a grid (a pass that draws is late by some tens
  of ms, and a flow is computed from them); same span and same conditions as the 500 ms curve; `S END <n>` / `S DROP` go out with `NEWSHOT`, at
  rest, on the budget of the pass, whole or not at all (a number cut in two would name another coffee).
- **2026-12-27, asked by the user.** Every gesture can be made from the console (line `g`), so that the machine can be driven from afar. No
  password and no other safety limit, decided by the user knowing that any device of the Wi-Fi can start the pump: the header `X-Coffee`
  is enough, as for the other lines.
- **2026-12-27, asked by the user.** `g start` and `g stop` are two lines, not the toggle of the button: from afar nobody sees the machine, a line may be sent twice
  or come just after the end, and a toggle would then start a coffee nobody stands by. The stop has a request of its own
  (`MachineRequests::stopAsked()`), decided on the real state, with no way to the pump; it also ends a paused extraction, which the button resumes.
- **2026-12-27, choices of the assistant** on the line `g`:
  - the letter `g`: `b`, proposed, is the status line of the pressure transducer;
  - `g flush` over a flush or a warm up is refused, where the button stops it; `g warm` over a flush makes it a warm up, as the long push. In the
    settings mode `g flush` is the select button (edit / validate): without it no value could be set from afar;
  - in standby a gesture only wakes, as by hand, and is answered `ERR`, not `OK`: what it asked was not done. `g stop` does not even wake (it would heat the boiler);
  - the steam switch: the last move wins, by hand or by the console, and its position is never compared. Comparing it would undo a `g steam 1` at once, the switch being open;
  - one detent per pass and 20 at most: two gestures of the same pass are judged on the same snapshot, so detents made together would not open the profile screen and then choose in it;
  - the answer is read at the end of the pass on the snapshot and the interface, never supposed from what was asked;
  - a line that does not begin a line, or is left 5 s without its newline, never acts: a `g start` cut in two must not start the pump on a later newline;
  - no line for the double push of the select button: it gives nothing that the others do not.
- **2026-12-27 (checked).** The bridge needed no change: it sends a line once, or not at all when the R4 is not there, and never keeps nor repeats it
  (`bridge/test/test_command_once.cpp`, on the functions of its `main.cpp`).
- **2026-12-28, decided by the owner.** The Android app never connects to the scale: only the bridge holds the Timemore Dot.
  The Dot talks to one device at a time, and the app, which looked for it as soon as it opened, could take it from the bridge; the
  Bluetooth decoding existed twice, and that of the app had no test. `ScaleLink`, `TimemoreProtocol` and the Bluetooth and
  location permissions of the app are removed. Through the bridge the app shows the weight and tares as before; (superseded on 2026-12-29, below) by the USB to
  the R4 no weight reaches the machine, which counts with its flow sensors. The line `w` stays: the bridge sends it. The firmware
  comments that still name the phone app are left as they are, to make no new version to flash for a comment.
- **2026-12-29, decided by the owner.** The Android app no longer reads the R4 by USB: it only uses the Wi-Fi, through the bridge today and the ESP32
  machine later. The USB port of the R4 is taken by the bridge, and the ESP32 will not be read by USB either: it has another vendor id, and its curves are
  files read over the Wi-Fi. `MachineLink`, the USB library (the only thing taken from jitpack), its R8 rule and the opening of the app by the board
  plugged in are removed. It replaces "plugging the board in opens the app and connects" (2026-12-05) and the USB part of the entry above. The app installs over
  the one before and keeps the address of the bridge and the last journal; its APK goes from 135,993 to 99,108 bytes. Without a bridge, the R4 is read
  by a PC over its USB: the page in a browser (`web/read_journal.bat`). The journal page and the comments of the firmwares that name the USB of the phone are not touched, for
  the same reason as above.

## 8. Boiler regulation

- **The machine.** The PT100 is screwed on the OUTSIDE of the boiler body: the boiler answers with a delay of 10 s or more, and
  the pre-infusion changes the disturbance. The probe reads about 5 °C above the water at the grouphead (`TEMPERATURE_OFFSET`); the
  user measures the grouphead water himself to adjust it. Typical water inlet 22-24 °C (32 °C in summer).
- **2026-11-24, asked by the user (after an overshoot on a long extraction).** The heater feedforward uses the flow In - Out: the
  water that goes back through the OPV is not heated. Journal entry #5 of the R4: 67 ml of 172 ml went back (39 %), so In alone
  gave about 430 W too much for 46 s. It assumes that the OPV sends the water back BEFORE the boiler: NOT confirmed by a
  temperature log (to do). If the overshoot stays, the other cause is the heat stored in the boiler body.
- **2026-12-14, asked by the user.** The PID was REMOVED, with no setting to go back (the way back is to flash d5ac209). The
  regulation is a model of the boiler (`boiler/BoilerControl` = `FirmwareControl` of `tools/mpc/control.py`), its gains GENERATED
  into `boiler/BoilerModel.h` by `tools/mpc/export_firmware.py`.
- **2026-12-23, asked by the user.** The regulation is called an LQG (a stationary Kalman filter, an LQ state feedback and a
  feedforward on the flow, gains computed offline), no longer an "MPC": nothing is optimised on line. The folder `tools/mpc` and
  its scripts keep their names.
- **Approved by the user.** No more heat for the water 6 s before its end (`control/WaterEnd.h`). Not for the flush.
- **2026-12-14, asked by the user.** The warm up is cut 3 s before its end (it replaced "nor the warm up").
- **2026-12-14, asked by the user (against the overshoot after a blank shot and a warm up).** The error of the observer goes to
  the heat taken by the water while it runs, not to the unknown power, and is learned at 0.4 times the speed from 10 ml until 90 s
  after the water. In a cooldown the unknown power takes it as before. `FirmwareControl(share=False)` of `tools/mpc` is the
  firmware before it (4fe860d).
- **Approved by the user.** `HEATER_OVERHEAT_C`: relay off 10 °C over the setpoint, no message (asked 2026-12-14). The full power
  rule of the steaming mode.
- **Identification.** With the hood OPEN and near 90 °C only. Tried on the machine since 2026-12-14 (records #205 to #214 in
  `tools/mpc`: heat-up, blank shots, first coffee); other setpoints and the steaming mode are not recorded.
- **2026-12-05, asked by the user.** A probe fault is ONE faulty reading, latched until the reboot (3 in a row before): a white,
  larger "ERR" in place of the temperature, heater off.
- **2026-12-28, decided by the user: after a probe fault the coffee in progress goes to its end, no other starts until the restart** (before, the heater alone was cut and
  a coffee could be started with a boiler that cools). "Manual" and "Time" are coffees too. "Clean", the flush and the warm up still start, they need no heat; a coffee paused for lack of
  water is resumed, it is the one in progress. Written as the pressure lost: `SafetyRules::probeFaultRefused()`, asked by `startPushed()`, for both boards; nothing more on the screen,
  "ERR" says why, and `g start` answers it.
- **2026-12-28, decided by the owner, coded the same day: no heat when the probe has not been read for 1 s** (`PROBE_SILENT_MS`, `SafetyRules::probeSilentHeaterOff()`),
  in every mode, on both boards. It is not a probe fault: nothing is latched, no coffee is stopped nor refused, nothing is said on the screen, and the heat comes back in the
  pass of the next reading. The model of the boiler goes on alone meanwhile, told that the relay is off: corrected with a temperature that stands still it
  would learn a loss that does not exist. Simulated, the power asked at the return is within 0.03 of the one of a regulation that saw everything, after 2 to 60 s without a reading.
  With one loop the probe is read in the pass where it is due: only the command `p` sent again and again (it puts the next reading off by 250 ms), or once to
  a reader that lets the console wait its whole second, makes such a silence. The rule is for the two tasks of the ESP32. It sees a reading that does not COME, not a loop that hangs (the watchdog does).
- **2026-12-29, asked by the owner: a MAX31865 that no longer converts and gives its last value for ever is seen.** Its configuration is read with each value, in the same
  transfer (one byte more, 8 µs by calculation), and compared on the bits that keep what was written (`CONFIG_KEPT`). Different: the value is not used, the chip is set again as at the
  start, and it is read a whole period later. It is not a fault; if it lasts, the 1 s rule above cuts the heater. A reading that is wrong in itself (fault bit, value out of range) comes
  first and stays a latched fault, whatever the configuration: a chip that restarted, is absent, or a bus that is stuck, as before.
  Not seen: a chip stuck with the right configuration. Checked in the datasheet (Maxim, "Address and Data Bytes", Tables 1 and 2); tried on the PC only.

- **2026-12-24, found by a review; never seen on the machine.** After the command `p`, the probe is read again one period (250 ms) after the
  restart of its conversion. The diagnosis stops the conversion, and the register could be read later in the same pass, before the first
  new one was over: a single bad reading latches "ERR" and turns the heater off until the reboot.
- **2026-12-23, decided by the user after a try on the machine: the setting of the coffee temperature is bounded** (`BREWING_TEMPERATURE_MIN`
  / `_MAX`). It reverses "no cap of the setpoint" for the coffee only: the steaming temperature is still set by hand up to 150, and no
  safety changes. The values, 85 and 100 °C, are the range of the gauge the user had chosen; to be confirmed by the user. The limits hold for
  the encoder, the phone (`s temp`, refused out of them) and the data flash, where a value out of them takes the default (93), as any other
  setting: no migration. The gauge has no range of its own any more.
- **2026-12-24, found by a review.** `c flow [level] open` gives its flow to the model of the boiler, as an extraction does (the water is
  heated: it is not a cooldown). It ran the pump 30 s with the valve open and the heater allowed while the model was told 0 ml/s: the cold
  water passed for an unknown loss and the boiler overshot afterwards (simulated: 103.7 °C at the probe, against 98.0 with the flow
  given). The steps with the valve closed still give none: their water goes back through the OPV.

## 9. Steaming and cooldown

- **2026-11-19, asked by the user.** A steaming mode with its own setpoint (default 135 °C). `TEMPERATURE_OFFSET` applies as in the
  other modes (the user tried without it, then asked to keep it). Not saved across a reboot.
- **2026-11-26, measured.** Frothing drops the temperature 12 to 20 °C and the 1100 W heater is the limit; the pump during the
  steam makes it worse (cold water). So no pump "steam assist"; full power more than 1 °C under the setpoint instead. The overshoot
  of about 5 °C after it was accepted by the user.
- **2026-12-04, asked by the user.** The mode is selected by a two position switch between A6 and GND (internal pull-up validated on
  the machine that day), not by the long push of the encoder. Only a MOVE counts, not the position at power-up or after the timeout.
  Closed during an extraction: the mode starts once it is over and settled. The switch was a 230 V one: fully disconnected from the
  mains.
- **2026-12-04, asked by the user.** Leaving the mode COOLS the boiler: valve open, pump in pulses (water out of the grouphead)
  until the probe is at most 2 °C over the brewing setpoint. It replaced a refill with the valve closed. The first pulse is 10 s
  (asked by the user). Last step (asked): 20 s (10 before 2026-12-05) with the pump on and the valve CLOSED, to cool the OPV circuit.
- **Measured (pid-tuning data of 2026-11-17, 14 runs of 100 ml, valve open, heater on).** The probe starts to fall 7.5 s after the
  pump starts and falls on for 8 to 11 s after it stops (+4.4 °C per 100 ml); the lag correction 0.07 °C per ml is a guess. The
  thermal mass of the boiler is NOT known (energy balance 0.35-1 kJ/K, a fit 2.7-3.7 kJ/K: both poor): 135 -> 98 °C could need 50
  to 300 ml. Limits: 300 ml, 140 s, no probe, no water (checked in every pulse).
- **2026-12-04, validated by the user.** The cooldown values are FIRST GUESSES that WORK on the machine: do not retune them unasked.
- **2026-12-04, asked by the user.** The steaming screen stays during the cooldown with COOLDOWN in place of STEAM (no
  label since 2026-12-23). The steaming timeout is 5 min (10 before) and leaves the mode THROUGH the cooldown too.
- **2026-12-23, asked by the user after a trial on a page.** No label any more on the steaming screen: STEAM and COOLDOWN are gone, the
  pressure is in their place in every state (steaming, setpoint, ERR, cooldown), its ink centered on x 120, y 168. Without a transducer
  the place is empty. Nothing written tells the cooldown from the steaming, only the falling temperature and the
  heater dot, which stays off: the user was warned.
- **2026-12-23, asked by the user.** (Superseded, above.) While steaming the pressure takes the PLACE of the text STEAM, its ink
  centered on x 120, y 168 (validated on a preview). Choices of the assistant: without a transducer STEAM stays, so the place is never empty; the cooldown keeps
  COOLDOWN, which says something the pressure does not, and its pressure stays at the top (entry below).
- **2026-12-23, asked by the user.** (Superseded, above.) The pressure of the steaming screen is at the TOP, above the drawing of the
  steam, its ink centered on x 120, y 42 (validated on a preview); it was under STEAM. The cooldown is the
  same screen: it follows. The shift of the main screen (5 px) does not apply here: this screen is centered on the panel.
- **2026-12-05, asked by the user.** The heater is OFF for the whole cooldown. The start button stops the cooldown.
- **2026-12-22 (review).** The standby still comes in the steaming mode (the heater goes off), but the steaming timeout that
  follows WAKES the machine for its cooldown: with a standby shorter than the timeout the pump ran behind the welcome picture, and
  the start button only woke the machine. The standby comes back `standby` minutes after the cooldown.
- **2026-11-26.** The Out sensor melted (steam back through the OPV return).
- **Above about 120-130 °C the water turns to steam**: another system (why `pid-tuning` cuts the heater at 110 °C).
- **2026-12-22, asked by the user after a review.** The flow sensors are read by one call per pass, in every mode
  (`MachineControl::updatePressure()`); `FlowVolume` and `ScaleVolume` no longer call `FlowSensor::update()`. The steaming mode
  skips the extraction step, which was the only caller: the clock of the sensor stopped, and the first update after the mode
  applied the correction of In (0.266 ml/s) to the whole time of the steaming as soon as one pulse was there, about 80 ml of
  water that never flowed after 5 minutes, counted by the cooldown. Not seen on the machine: found by reading the code.
- **2026-12-23, found by a code review: a stamp compared with the `now` of the pass is taken from that `now`.** The steaming timeout,
  in the middle of a pass, took the time of the last action from a fresh `millis()`; the standby, later in the same pass, subtracted it from
  the older `now`. One millisecond between the two and the difference wrapped to 49 days: the standby came at once, with the pump of
  the cooldown running behind the welcome picture (the first push of the start button only woke the machine), or right behind
  the return to the brewing screen on an empty tank. `leaveSteaming()` now gets the `now` of its caller. A gesture may read `millis()`
  itself: it comes before the pass reads its `now`. Not seen on the machine; `test_machine` times out with a clock that moves.
- **2026-12-24, asked by the user: a second barrier against a standby that comes at once.** `updateStandby()` compares the time since
  the last action as a signed number, as `StorageScheduler::run()` does: a stamp a little later than the `now` of the pass means "no time
  has passed". Accepted cost: beyond 24.8 days without any action while the standby is disabled, then enabled again, the standby can
  come late. The screen that goes off after the standby keeps its unsigned comparison: it counts from the `now` of an earlier pass.
- **2026-12-23, found by a review: the same mistake in the delay before the settings are saved.** The timeout of the settings mode asks for
  the save after the pass has read its `now`, the stamp is a fresh `millis()`: one millisecond between the two and the block was written at
  once (about 50 ms of loop), just before the screen changes. Here the comparison is made safe (signed: a stamp ahead of `now` has
  waited nothing) instead of the stamp: the request comes through interfaces that carry no time, and nothing else reads that stamp.

## 10. Pump, pressure and flow limit

- **2026-11-29.** The pump dimmer (RobotDyn DimmerLink) replaced the 20 ms slots of the SSR. Flow limit of the main phase only: the
  flow In measured over windows of 1 s, the level corrected by `FLOW_LIMIT_GAIN` per ml/s, from 60 %, between 42 % and 100 %. First
  guesses, to tune.
- **2026-11-24, asked by the user.** The flow limit is always built (the `FLOW_LIMIT` option of the test branch was removed).
  Setting 0 = off, 0.5 to 8.0 ml/s, tag "LIMIT". "Const Flow" has none.
- **2026-12-08, measured (`docs/calibration/pump_level_2026-12-08.txt`).** The pump gives nothing up to 40 %, 0.14 ml/s at 42 %,
  0.93 at 44 %: `FLOW_LIMIT_MIN_LEVEL` 42, `PREINFUSION_PUMP_MIN` 44.
- **2026-12-06, decided by the user; coded before the transducer arrived.** Pumps `pressure` / `flow` with limits and transitions
  (`pump/PressureControl`: feedforward + PID on a drive mapped to `PUMP_START_LEVEL`..100 %). Without a valid pressure: pressure
  targets are never reached, a pressure pump runs at 100 %. The gains were GUESSES from a simulation when written.
- **2026-12-24, found by a review.** `c zero` starts the filter of the pressure again: until the next window (20 ms) the pressure is not
  valid, and a second `c zero` in that time is refused. The filtered pressure still had the old zero, so the second one added the same
  offset again and wrote it (0.1067 then 0.1133 for one offset of 0.1 bar). Nothing runs when `c zero` is accepted, and the overpressure
  reads the windows, not the filter.
- **2026-12-23, asked by the user.** Overpressure: `PRESSURE_MAX_WINDOWS` is 5 (100 ms), 3 before. The machine locked during a
  COOLDOWN: its last step pumps with the valve closed, so the pressure sits at the OPV, close to the 12 bar of the lock. The owner
  chose to tolerate a longer peak rather than raise `PRESSURE_MAX_BAR`, already the top of the range of the transducer.
- **2026-12-06, asked by the user.** Overpressure: 3 windows (60 ms; 5 since 2026-12-23, above) at or over `PRESSURE_MAX_BAR`
  stop the pump EVERYWHERE and lock it until a reboot; journalled. The limit is 12 bar (11 until 2026-12-11, asked by the user); since 2026-12-11 (asked) a reading
  over the range while the pump runs counts too.
- **2026-12-11, asked by the user.** The OPV step of the calibration stops at 11.5 bar (10.5 before).
- **2027-01-02, approved by the user: on the ESP32 the ADS1115 converts all the time** (continuous mode, 860 per second) instead of one conversion ordered per slot. Measured the same day on the board:
  the module of the carrier takes 6.6 ms for a single conversion (a chip of TI: 1.2), so the code before gave no good window. Continuous, it has a new value every 1.17 to 1.30 ms; after a
  change of input it gives the old one for 5.5 ms, never a mixture; a step of the pressure is complete after 6.5 ms (7.2 at worst).
  - *One code for that module and for a genuine chip:* two paths would double the tests, and the one not used would rot.
  - *The price:* a few % of the ripple of the pump stay in the windows, which single conversions cancelled. How large that ripple is at the transducer is not measured.
  - *The rail by an excursion across two windows, every 500 ms:* a window given up would put `saturated()` back to 0, hence a later overpressure. It starts at the place 4 of the window and not at 5 as in the
    study: the second window then has one reading to spare.
  - *A value at the top of the range just after an excursion* (the rail still, or a real pressure beyond the range?) is held back 3 readings, then counted in its place: refusing it, as in the study, would have
    given a window of 0 and up to 100 ms more before the lock.
  - *The resistors of the dividers* are the measured ones (9980, 12000, 9970, 12000 ohm): their ratio is 0.05 % from the nominal one. Do `c zero` again after this firmware.
- **2027-01-02, decided by the owner: without the pressure transducer the machine still works, but for the profiles based on the pressure.** Lost, or never good since the start, alike,
  on both boards: "Flat" and "Adaptive" are refused ("No sensor"), "Clean" and "Descale" too until later that day (below); Auto, "Bloom", "Manual", "Time", a flush, a warm up and the steam start. It
  replaces the rule of 2026-12-28 (pressure lost: no other coffee), and one of the same morning that refused every coffee on a transducer never good. Kept from 2026-12-28: the coffee
  that runs when the transducer is lost goes on, at full power where it regulated the pressure. **What it means: the overpressure safety sees nothing in this state, only the OPV limits
  the pressure.** Choices of the assistant:
  - *The need is the one of the profile as it would run*, with the settings of the menu (`Settings::needsPressure()`), one rule: `SafetyRules::pressureRefused()`.
  - *The start button still acts at once.* The verdict needs 5 windows (100 ms): a start before it is accepted, and the extraction ends in the pass where the verdict is "never good" only
    if its profile needs the pressure (`SafetyRules::blindStart()`), without a line in the journal.
  - *"No sensor" follows the choice:* it is in place of the name of a profile that would be refused, and of no other.
  - *The encoder does not change the pressure of "Flat" while it cannot be trusted:* the pump is at full power, the setpoint shown would do nothing. The one asked before is held again if
    the pressure comes back.
  - *A transducer over its range (a short to the 5 V) is still an overpressure as soon as the pump runs* (2026-12-11: it cannot be told from a pressure beyond the range): a coffee
    started then locks the machine. A cut wire reads 0 V and does not.
  - *A restart asked by the network* is still refused with a lost transducer and not with one that never was good, which a new firmware may cure.
- **2027-01-02, decided by the owner: "Clean" and "Descale" work without the pressure transducer too, on the flow** (the owner's idea: the way closed, the water comes back through the OPV and In - Out falls to
  about 0). It replaces the refusal of 2026-12-27 and the pause of "Descale" on a lost transducer (2026-12-30). With a good transducer nothing changes. Measured that day, cold, valve closed: In - Out
  -0.35 ml/s at 50 % (4.1 to 4.7 bar), -0.13 at 60 % (8.0 to 8.2), -0.12 at 65 % (9.8 to 10.1); on a blind basket at 60 %: 1.1 bar at 7 s, 5.4 at 14.7 s, 8.6 to 8.8 from 18.5 s. Choices of the assistant:
  - *One question, `ExtractionController::wayBlocked()`:* the pressure answers when it can be trusted, else `BlockedWay` (under 0.5 ml/s over 2 s). "No basket", "Open wand" and the no-water safety ask it
    without knowing which one answers.
  - *The pump at 60 % at most* (`UTILITY_BLIND_LEVEL`), in the phases at 100 % too: at 65 % 10 bar are reached and the overpressure safety sees nothing. A pump at a fixed level keeps it to the end of its phase if
    the transducer comes back: no jump.
  - *Three times the duration, for every phase that pumps* (`UTILITY_BLIND_STRETCH`), and not a time for "Clean" and others for "Descale": the first filling needs 20 s for 10, 900 ml need 450 s for 300. It holds to
    the end of a program that was blind once, so a transducer that comes back does not say "No basket" on a basket that was filling slowly.
  - *No longer hold once the basket holds:* the phase ends there, after its own duration at least. The 9 bar of the first cycle last no longer with the transducer.
  - *Blocked only after 2 ml of In:* an empty tank gives In = Out = 0 as well, and stays with the no-water safety. What is left cannot be told apart by these sensors: a tank that empties while the pump runs is taken for a
    closed way until the next start of the pump, and with an OPV that lets nothing back a wand still closed after a push is taken for an empty tank. The wand pauses "Descale"; a phase of
    "Clean" goes to its end, the pump dry for about 10 s.
  - *Not in a phase that ends on its water* (the rinse of the grouphead, the review of 2027-01-02): a basket that holds does not silence the no-water safety there. Before, a tank that emptied in it
    left the pump dry for up to 84 s (host test); now under 5 s, as with the transducer. Left there with an OPV that lets nothing back, a blind basket is then said as no water, not as "Low flow".
  - *Out is not asked:* the OPV leaks today and may be replaced by one that lets nothing back at 8 bar.
  - *The stop of a flush against the blind basket stays* on the pressure alone: a backstop, no flush starts with a utility.
- **2027-01-02, decided by the owner after a review: no steam with "Clean" or "Descale" chosen**, as no flush and no warm up. The cooldown after the steam runs the pump at full power with the valve open:
  against a blind basket it reached the overpressure lock, and without the transducer nothing but the OPV limited it. Not chosen: the steam without its cooldown. The request is dropped, as with an empty tank: the
  switch has to be moved again.
- **2026-12-22, asked by the user.** The In sensor is corrected by a straight line of its flow plus a term of the pressure
  (`FlowInCorrection.h`: real = 0.906 x read + 0.266 ml/s + 0.0159 ml/s per bar over 5 bar, while it gives pulses), from 21 points
  weighed the same day. Everything that reads In gets it (volume, journal, flow limit, model of the boiler, no-flow safety). Out
  agreed with the scale and is left alone. On the 7 coffees in memory (#231-237, each predicted from the 6 others) the cup
  without the scale goes from 3.1 to 2.3 g of mean error; a loss that depends on the duration of the extraction (15 ml - 0.30 ml/s)
  was looked at and NOT kept: 2.6 g alone, nothing more once In is corrected (most of it was the error of In). The dissolved
  coffee does not explain what is left (it would need 18 %). `barloss` and the learned loss were set with the old In: the scale
  corrects the loss by itself, `barloss` is to be looked at again on new coffees.
- **2026-12-30, asked by the user.** At a slow flow of In (under 0.34 ml/s read) the updates without a pulse get the offset of that line
  too, at the next pulse, when they lasted 1 s at most (`FlowInGap`): weighed that day, In gave 0.17 ml/s for 0.42. The no-flow safety
  does NOT get it (`getVolumeInPulsed()`): with it 9 pulses in 5 s would do instead of 14, and a pump that draws air would be found
  later. Lowering the pressure term at these flows was looked at and refused: it would move every coffee on five points of one day.
- **2026-12-22, asked by the user.** The valve is OPEN during the rest between two measurements of `c opv [count]` (closed at
  first, the pressure going back through the leak of the OPV, down to 2 bar). Reason: in the first series on the machine the first
  measurement read lower than the nine others (10.8 then 11.0 to 11.2 bar, mean 11.07); the user thinks the OPV does not close again
  between two. The rest now ends under 0.5 bar.
- **2026-12-22, agreed by the user (found by a review).** `s <name> <value>` answers `ERR busy` during a calibration (`c opv`,
  `c filter`, `c flow`), as during an extraction: the change wrote the data flash at once (two block operations, about 100 ms
  without a look at the pressure) while the pump pushed against the closed valve.
- **2026-12-22, decided by the user.** Closing the steam switch does NOT stop a `c opv [count]` series: the steaming waits for the end
  of the whole series, as it waits for any step of the calibration.
- **2026-12-22, asked by the user.** `c opv [count] save` keeps the mean in the EEPROM: an OPTION, never automatic (the user's choice,
  the same day). Only a complete series is stored. At 8187 .. 8190, free until then beside the zero (8180): nothing moved, no
  migration. The value is only stored and shown (`b`): using it in a regulation or a safety is for the user to decide.
- **2026-12-22, asked by the user.** `c opv [count]`: several measurements in a row and their mean, one alone being light. 10 at most
  (about a minute of pump at 100 % in all). Between two the pump rests with the valve CLOSED until the pressure is under 2 bar: the
  OPV lets about 0.34 ml/s per bar back from the first bar (measured the same day), so the pressure falls by itself, and opening the
  valve would empty the circuit into the drip tray. A measurement that fails stops the series: what stopped it would stop the next.
  A plateau needs more than 3 bar (what the measurement before leaves is not one), a pulse of In within 300 ms and a pressure that
  holds over its last 0.5 s: a tank that runs dry on it gave 4.1 bar. Not "0.3 bar under the peak": the start of the pump overshoots
  the plateau by up to 0.85 bar (2026-12-11), good measurements would be refused.
- **2026-12-22, asked by the user.** Option `open` of `c flow`: valve open, no portafilter, the water of the grouphead weighed.
  Reason: the weighed series with the closed valve (below) showed that Out agrees with the scale and that IN reads 0.16 to 0.21 ml/s
  too little from 0.6 to 2.2 ml/s (flow = 0.97 x In + 0.23 ml/s); a coffee runs from 2.3 to 4.4 ml/s, and the factor of In was
  weighed at 5.1 ml/s only. The user checked the scale loaded with the full container: same weight for the same object. No
  correction of In is coded yet.
- **2026-12-22, asked by the user.** Option `scale` of `c flow`: the return hose of the OPV goes into a container on the scale, and
  the line also gives the weight gained over the counted time. Reason: closed valve, Out read 0.1 to 0.25 ml/s more than In
  (Out = 0.92 x In + 0.30 ml/s from 0.7 to 2.4 ml/s), which does not say which sensor is wrong; the weight does, each sensor at its
  own place. Moving In after the OPV (the first idea of the user) was kept for later: it would not test In where it works.
- **2026-12-22, asked by the user.** Console step `c flow [level]`: valve closed, 30 s at one pump level, the water of In and of Out
  over the last 25 s and their ratio. Reason: since the user set the OPV again, 1 to 3 ml/s come back through Out during a whole
  coffee, the cup is the difference of two close flows, and Out read more than In at low flow on the 6 s of `c filter`.
- **2026-12-11, retuned on the machine (asked by the user), from `c filter`.** Kalman filter of the pressure R 0.001 / Q 5: the raw
  windows have only 8 mbar of noise against the closed valve; the values of GaggiMate (R 0.01 / Q 0.5) lagged 138 ms on the rise.
- **2026-12-11, asked by the user.** The pressure is shown with its tenths also from 10 bar.
- **2026-12-12.** `PRESSURE_KP` 20 (12 before: the ramp lagged 1.5 bar, journal #184), and the integral waits during a ramp.
- **2026-12-14.** `pump/PumpController` says HOW the pump is driven (SSR, valve and their order, lock, regulation);
  `ExtractionController` decides WHAT.
- **2026-12-06, asked by the user.** Calibration of the pressure from the console (the "wizard"), line `c`; the zero is kept at
  EEPROM 8180.
- **Pressure transducer.** 0.5-4.5 V = 0-12 bar on A7, between the pump and the boiler, same 5 V as the Nano (ratiometric). 1 kHz
  timer, windows of 20 ms (a mains period). Advised: 100 kOhm from A7 to GND. Started 2026-12-06 on a branch, merged 2026-12-07.

## 11. Display

- **2026-11-24, chosen by the user.** Anti-aliased fonts, Poppins Bold. 16 levels since 2026-12-03 (4 before: steps on slanted
  edges). `Fonts.h` is GENERATED.
- **2026-11-24, user.** The seconds roll; the volume does NOT roll (after trying the tens only).
- **Validated by the user on the real screen.** A change of parameter or mode fades out (60 ms) then fades in (550 ms, from 40 % since 2026-12-24: 20 % before, changed by the user after trying both on the simulator),
  uniform for every row, no zoom, old and new never drawn together. Ask before changing a timing.
- **Rule (user).** The numbers never change colour; the tags (PRE, WAIT, FLUSH, CAL) use the icon orange. A tag keeps its place and
  is not redrawn when only the number changes; the units move as little as possible while a value is set (flicker). Exception since
  2026-12-24: PRE follows the "ml" while the water of the pre-infusion runs (below).
- **2026-11-24, choices of the user.** Progress arc of an AUTO extraction: it must move from the start, not with the cup volume,
  and it must NOT stop during the wait of the pre-infusion (the wait counts as water). (The wait: superseded on 2026-12-27, below.)
- **2026-11-25.** Big changes of the screen (steaming, standby) fade the backlight out (150 ms), draw in the dark, fade in (250 ms).
  The backlight (D9) is driven by PWM only. Fast SPI output (`Screen::pushPixels()`).
- **2026-12-05, asked by the user.** The ring is 8 px thick at 80 % of the brightness of the icons, and EVERYTHING else but the
  welcome picture is reduced to 88 % (12 px of room instead of 2). The flush and the warm up use the arc too. The arc is erased as
  soon as an extraction, flush or warm up ends. (For an extraction: superseded on 2026-12-27, below.)
- **2026-12-23, decided by the user: the progress arc never goes back within an extraction.** Seen on #245 (Adaptive, no scale, a puck
  used twice): in the middle of the extraction the arc went back to 0, then to about two thirds. Cause: the arc showed water / (target +
  loss + wait), and since `f1d57ca` (2026-12-13, the cup counted from 1 bar) the loss changes at 1 bar, from the setting to the water there
  is at that moment plus `barloss`: far more when the puck lets the water through. A shorter arc is erased and drawn again: the longest
  pass with the pump on (60 ms on #245; not measured alone). `c46c88d` (2026-12-22) had removed the step of the first drop, not this one.
  Now each new part of the water takes its share of what is left of the circle (`ProgressRing::fill()`): another estimate changes
  the speed of the arc, not its place. The same when the flow sensors take over from a lost scale. The volume and the stop are not
  touched. With the scale each phase keeps its own circle (2026-12-05; superseded on 2026-12-27, below).
- **2026-12-06, asked by the user.** The welcome picture (96 x 96, 2 s) is drawn from the Twemoji vector; the icon of the app is
  the same cup.
- **2026-12-06, mockup validated by the user.** With the transducer, the top of the screen is compact during anything that runs: a
  pressure row and a smaller temperature row. (Removed on 2026-12-26: the graph in live, then the temperature row alone for a flush and a warm up.)
- **Icons.** 4 bits per pixel since 2026-11-24 (thermometer, drop and clock smoothed from the 4-level ones), the steam and the
  welcome picture on 2026-12-03. `png_to_icon.ps1` (4 levels only) was removed on 2026-12-22: the welcome picture comes from
  `tools/display/welcome_from_svg.py`.
- **Fonts.** Regenerated on 2026-12-05 from a Poppins-Bold.ttf that gives the same glyphs as before. The "/" of "ml/s" is the
  glyph '6' of `FontUnit`; the '/' of a profile name is the code ':' of `FontName`.
- **2026-12-22, confirmed by the user.** The colours (byte order of the fast SPI output) and the backlight fades of the big changes
  of the screen are right on the board. It closes two notes of 2026-11-25.
- **2026-12-22, asked by the user.** `BacklightOffAtBoot` was removed from `coffee_screen.ino` (a static object whose constructor
  drove the backlight pin LOW by `digitalWrite` before `main()`). The pin is set to 0 by `beginDisplay()`, called by the start of
  the interface in `CoffeeMachine::begin()`, and from then on it is driven by `analogWrite` only. Until that call the pin is in its
  state after the reset: to be looked at on the screen at the next power-up (a flash before the welcome picture).
- **2026-12-22.** The three Adafruit libraries are pinned in `platformio.ini` (GFX 2.0.1, BusIO 1.17.4, GC9A01A 1.2.0, commit
  `4ef00cc`): the machine ran with GFX 1.13.0 while a new download took the latest, so the CI, a new PC and the machine could
  differ. The code the firmware runs in the GFX is identical in 1.13.0 and 2.0.1. To be looked at on the screen after the next
  flash (colours, fades, welcome picture).
- **2026-12-23, decided by the user** (after a demo seen on the real screen). During the 30 s of the result the temperature row gives its
  place to a graph of the pressure of the extraction that has just ended: x 50 to 189, y 44 to 79, 3 px per bar, 12 bar at the top, a
  dotted line at 9 bar, a line of 2 px in the color of the icons with softened edges. Its corners are at 103 px from the middle, beyond
  the 100 px of the content: accepted, 9 px remain to the ring. The width is the whole extraction with its tail; the graph is shown AT ONCE
  at the stop, the room of the tail kept on the right. NO FADE on the graph for now (drawn and erased in one go, the pump is off); the
  temperature row keeps its own. No graph after "Manual" and "Time" (the RAM still holds the curve of an older extraction; they have theirs since 2026-12-26) nor without a
  pressure to trust; "ERR" goes before it. No gesture changes. First step of several: the previous coffee behind the curve and a mark on
  the ring come later. (The place, the width and the corners: superseded by the next entry.)
- **2026-12-23, asked by the user after a try on the machine.** The graph uses the width of the screen as much as possible, in place of
  the 140 px above: x 18 to 221 (204 px), the widest chord of the circle of 110 px of radius at the bottom of the graph; y 44 to 79 (6 px lower since: see the
  end of this list) and 3 px per bar as before. The graph and its dotted line are cut by that circle (a clean edge), beyond the 100 px of the content. Why 110:
  the ring, from 112, stays its own. A curve starts and ends near 0 bar, so the wide bottom suits it; accepted: a high pressure in the
  first or the last few percent of the time is cut. (Its width and the 110: replaced the same day, see "one rule for the content".)
- **2026-12-23, asked by the user after a try on the machine.** (Superseded on 2026-12-27, end of this list.) The progress arc is erased BEFORE the graph is drawn: the graph never
  shares the screen with it. For the graph only, this replaces the arc kept while the drops of a weighed extraction fall (2026-12-05,
  section 5); a weighed result without a graph (no pressure, "ERR") keeps it. A flush over the result has its arc as before, without the
  graph.
- **2026-12-23, measured on the board with the demo** (floating point for each pixel, a previous coffee in grey under the line): 32 ms for
  the graph, 2 ms for the future mark on the ring. Hence the integers of `DisplayGraph.cpp`, whose time on the board is still to be
  measured: the entry `graph` of the line `TASKS` (`p`), asked by the user the same day.
- **2026-12-23, choices of the assistant.** The tail is drawn once, when the last drops are counted, not sample by sample
  (replaced on 2026-12-24 by the user: it grows with each sample, see the end of this section). The
  first sample (0.5 s) is at the left edge. A pressure that was 0 from start to end counts as no pressure. A line of the journal that
  is ready at the stop itself waits one pass more when a graph is drawn (`snapshotStale()`: a drawing and a block of the data flash
  never share a pass). (The pass of the stop: see the last entry of this date.)
- **2026-12-23, asked by the user: the previous coffee under the curve** (the second step). (Superseded the same day: the setpoint in its
  place, see below. The look of the area stays.) A filled grey area, 13 % of the text over the
  background (the grey validated on the screen on 2026-12-22, `GRAPH_AREA_LEVEL`), its edge softened, under the dotted line and under the
  orange one. Both coffees have the same scale and start at the left edge; the width is the longer of the two, tails included, so
  the orange line ends earlier when the previous one lasted longer. The mark on the ring is still to come.
- **2026-12-23, choices of the assistant, to be confirmed by the user.** (Superseded with it, but for the 10 s: now those of the list of the
  past coffees, `PAST_COFFEE_MIN_SECONDS`.) The previous coffee is the most recent extraction of the journal before
  this one that has a pressure and lasted 10 s or more (`PREVIOUS_COFFEE_MIN_SECONDS`: false starts are skipped), whatever its
  profile. None: the graph as before, without grey. It is read once per extraction and kept in RAM (180 bytes), because this one takes its place as
  the newest of the journal a few seconds later, while the graph can still be drawn again after a flush. After a restart there is no result, so no graph.
- **2026-12-23, choice of the assistant.** (Superseded: two passes, see the setpoint below.) What is long after a stop is spread over three passes, the pump off: the last values and the
  arc erased; the data flash read (entry `previous` of the line `TASKS`); the graph drawn (entry `graph`). The graph comes two
  passes after the stop, which is not seen. No block of the data flash is written in the pass of any of them.
- **2026-12-23, decided by the user: the recall of the past coffees.** At rest a turn to the LEFT shows the last coffee again as its
  result looked (weight or volume, duration, graph, the coffee before it in grey); each further click the one before, as far as the data
  flash keeps them; to the right, back towards the most recent, then the rest screen, WITHOUT opening the profile screen in the same
  gesture. It stays 30 s after the last action; a short push of the encoder closes it and does not tare. The start button starts at
  once, as everywhere. A turn to the RIGHT at rest opens the profile screen as before. This replaces "a turn at rest, either way,
  opens the profile screen" (2026-12-06 and 2026-12-08, section 2).
- **2026-12-23, choices of the assistant for that recall, to be confirmed by the user.** Over the result of a coffee just made, that
  result is the most recent place of the same list: left goes to the coffee before it, right opens the profile screen. The list is the
  one of "the previous coffee" (a pressure curve, 10 s or more, any profile); empty, a left turn does nothing. The other gestures close
  the recall and do what they do at rest. Nothing says which coffee it is (superseded the same day: its number
  and its profile, end of this list). The rows fade as at a return to ready, the graph does not.
  A turn to the right opens the profile screen only `PAST_COFFEE_TURN_END_MS` (500 ms) after the clicks that closed the recall. A result
  left for a recall does not come back. The weight is in whole grams, as the journal keeps it (superseded the same day: to the tenth, the
  journal keeps it now, section 6).
- **2026-12-23, decided by the user: the result and the recall show the tenth of a volume in ml too**, "36.5 ml" as "36.4 g", in place of a
  whole number that hid it: the tenths the journal keeps, not rounded again. Whole ml while it runs (default of the assistant, not decided by
  the user; superseded the same day, next entry) and for the target. The tenths come in the pass of the stop, the graph in the next one: the field is drawn once. No fade, as when
  the weight changes. With the usual places "99.9 ml" ended 104.5 px from the middle: its number is 2 px further left and its unit 3 px
  closer (choice of the assistant), 99.6 px; closing the unit alone made it touch a 4.
- **2026-12-23, decided by the user: the tenth of ml also while the water runs**, with a simple limit of how often it is redrawn ("on limite
  de manière simple la fréquence d'affichage. Je veux du code simple."). One look from the push to the result: nothing moves at the stop. The
  limit was already there: the volume is counted again every `VOLUME_PERIOD_MS` (250 ms), so it is drawn 4 times per second at most, and in
  the pass of the stop. A constant for the screen (200 ms was proposed) would never have held a drawing back: not added. The weight of the scale has no limit of its own: it follows the scale, 10 values per second. The wait of the
  pre-infusion and the warm up follow the same rule (choice of the assistant). Whole: the target, and the countdown of PRE (that last one a choice
  of the assistant too, superseded on 2026-12-24, next entry).
- **2026-12-24, asked by the user: the tenth during the pre-infusion too**, "7.3 ml" with PRE, drawn as in the main phase (same digits, same
  places). The user's idea for the room: the tenth is in small digits, so PRE stays where it is, above it (from 10.0 ml on; under 10 the
  tag is over the "ml"). The block of that digit starts under the tag, which is never erased nor sent again. (The place of PRE is superseded
  the same day, next entry.)
- **2026-12-24, asked by the user: the right edge of PRE is always aligned with the right edge of the "l" of "ml"** while the water of the
  pre-infusion runs. The "ml" jumps by one large digit between 10.0 and 9.9, and the fixed tag was then no longer over it. The tag moves with
  the "ml", in the same drawing (`VOLUME_TAG_UNIT_DX`): an exception to "a tag keeps its place", for this tag only; it is still not redrawn when
  only the digits change. It is always over the "ml", never over a digit: the blocks cut under the tag are gone from `drawNumber()`.
  Choice of the assistant: the edge of a letter is its last column at half opacity or more. The "E" has one more column at 1/15, which nobody
  sees; counting it would put the visible edge 1 px left of the "l". The setting of the pre-infusion keeps its tag at its fixed place.
- **2026-12-24, choices of the assistant for it.** The water left is rounded UP to the tenth, as the whole number was: 0.0 only once the volume is
  reached, and the phase is then over, so PRE never shows it. "Auto" and the first phases of "Adaptive" count the water sent, to the nearest
  tenth as in the main phase. "Bloom" counts down as "Ascaso". The wait showed the tenths of the cup already: unchanged. Whole: the target
  at rest and the settings. No limit of its own for the drawing: the sensors are read every 250 ms (`FLOW_UPDATE_MS`), about 1.1 ml a step at
  full pump. The number may go back up by a tenth when hardly any water flows (simulator, pump at 44 %: 5 steps of 90), never at
  the usual flows (simulator, and the pre-infusions of 40 ml of the journal of 2026-11-28): no filter was added.
- **2026-12-23, decided by the user after a try on the machine: the grey area is the SETPOINT of the pressure** of the coffee shown,
  sample by sample, in place of the previous coffee, which is drawn nowhere any more (result and recall). Same look, under the dotted
  line and under the measured pressure. The time axis is the one of the coffee shown. No grey where no phase regulates the pressure: none
  with "Ascaso", "Bloom" and "Constant Flow"; with "Adaptive" only during the ramp and the hold at 9 bar (its last phase regulates the
  flow, 9 bar is only its ceiling). The setpoints come from the recorder for the coffee just made, from its curve (flag setpoint) for a
  recalled one: nothing is read from the data flash at a stop. After a stop: the last values and the arc erased in one pass, the graph
  drawn in the next one, no block written in either.
- **2026-12-23, decided by the user on a picture: the graph is 6 px lower**, y 50 to 85, for a result as for a past coffee: it does not jump
  from one to the other, and leaves the room of two lines of text above a past coffee. Same width and same circle: its top row is
  170 px wide in place of 160, 13 rows stay empty above the zone of the volume. Nothing more is drawn above the graph of a result.
- **2026-12-23, decided by the user on a picture: a past coffee says which one it is**, on two centred lines over its graph, small and dim: its
  number in the journal ("#245"), then the name of the profile IT ran, not the one in use. 12 px, 45 % of the text, baselines at 26 and 40.
  A slot this firmware does not know: the number alone. Nothing over the graph of a result.
- **2026-12-23, choices of the assistant for these lines.** The font (`FontTopName`), its size and its color (`TOP_NAME_LEVEL`) are those
  of the name of the profile on the main screen, made the same day on the branch `water-level`; the '#' is added at the code ';'. They
  belong to the graph (`PressureGraph`): drawn in the pass that draws it, erased with it, no fade; so none with "ERR". The corners of
  the number are at 104 px from the middle, beyond the 100 px of the content: 8 px remain to the ring.
- **2026-12-23, decided by the user: one rule for the content, everything stays 8 px from the ring, without exception.** So within 104 px of
  the middle (`CONTENT_RADIUS`), in place of 100 px and its four exceptions (the graph at 110, the name of the profile at 102, the
  number of a past coffee at 104, the "s" of the large duration of "Time" at 101). Nothing was moved outward. The graph is "very slightly"
  smaller: x 28 to 211 (184 px in place of 204), same height and scale, cut at 104. Choice of the assistant: 184 is the widest that hides
  no more of the start and of the end of the extraction than before, at any pressure.
- **2026-12-23, seen by the user on the screen: the "C" of the temperature stayed over the graph of a past coffee, one row in two.** Where the
  circle cuts the graph, each row had its own window, opened down to the bottom and left after one row; no other drawing leaves a window
  unfinished. The narrower graph (above) brought these rows over the "C". Every window is now filled, and the place is erased whole
  before the graph. The cause is deduced: the frame buffer of the
  tests draws such rows right, and one that loses the window after an unfinished one gives the same remnant. To be confirmed on the screen.
- **2026-12-23, validated by the user on a page that moves the pixels: the content of the main screen shifted.** The rows of values (icons,
  numbers, units, tags, heater dot, drop) are 5 px further left and 5 px lower; the name of the profile, the two lines of a past coffee and
  the graph 5 px lower (y 55 to 90, same x). The ring, the profile screen, the steaming mode, its cooldown and the welcome picture did not
  move. All within the 104 px. The positions given in the older entries are those of before.
- **2026-12-24, decided by the user: the other screens do NOT follow that shift** (profile, steaming, cooldown, standby).
- **2026-12-24, asked by the user after seeing it on the simulator: the tail of the graph grows with each sample** (every 0.5 s), from the
  stop to the end of the count of the last drops, in place of a tail completed all at once at the very end. The graph of the stop and the
  room on its right are as before. The width is settled at the stop, so what is drawn does not move, and the finished graph is the same to the
  pixel. Choice of the assistant: a sample draws only the columns it changes, from the last sample drawn to the new one with 1 px on each
  side for the round end of the line (`drawPressureGraph()`, `drawn`), so nothing flashes; about 200 pixels, 1 ms with the costs of the
  simulator, against 11 ms for the whole graph (to be measured on the board). For that a curve says which recording it is
  (`PressureCurve::recording`), beside its version. A block of the data flash that is due in the pass of a sample waits for the next one
  (`snapshotStale()`). What the journal records did not change. Kept as it was: a count that ends before its time (the cup taken off the
  scale), or in a late pass that takes one sample more, gives another width, and the graph is then drawn whole.
- **2026-12-24, asked by the user: the recall shows only the coffees that reached their target**, as the filter "only target reached" of
  the journal page. The others are skipped both ways and the numbers over the graph stay the real ones. This replaces "any extraction of 10 s
  or more with a pressure curve" (2026-12-23); the 10 s and the curve are still needed. One rule on both sides, the end reason `TARGET`:
  `reachedTarget()` (`storage/Journal.h`) and `render()` of the page. So a coffee whose last phase ends by its duration (`TIMER`: the
  45 s of the last one of "Adaptive") is skipped too, as on the page. Choice of the assistant: always on, without a setting and without a link to the
  box of the page, whose state is in the browser. The result of a coffee is not concerned. The list is still made once, by the same walk:
  no byte more is read, and a turn only moves in it. (`TIMER` skipped: superseded the same day, next entry.)
- **2026-12-24, asked by the user: a coffee that ends with `TIMER` is a complete coffee, it is kept**, by the filter of the journal page and by
  the recall of the machine. One rule on both sides, `TARGET` or `TIMER`: `wentToItsEnd()` (it was `reachedTarget()`) in
  `storage/Journal.h` and in the page. In a line of the journal, `TIMER` says only that the last phase of the profile is over: "Manual" and "Time"
  end with it too but have no line, a pre-infusion "Auto" at its timeout goes on with the next phase. Choice of the assistant: the box is
  called "only complete coffees" (it was "only target reached"); its id and the choice kept by the browser did not change.
- **2026-12-24, asked by the user: a cream dot at the tip of the progress arc**, "to improve the graphic look of the arc". Variant B chosen from
  four sketches (a cream head of 5 degrees, the dot, a comet, a thin line), on the condition that it does not cost too much. Measured on the simulator, whose costs are a
  guess (1.5 us per pixel, 42 us per window): a step of one segment goes from 27 to 135 pixels and from 7 to 15 windows, 0.34 to 0.84 ms; the
  drawing of a whole extraction grows by about 0.1 s (155 steps in 33 s) to 0.3 s (572 steps, weighed, 36 s), under 1 % of its time; the
  longest passes are the same ones, without a step of the arc in them. The computation is not counted by the simulator: to be read on the board
  (`ring` of the line `TASKS`). Choices of the assistant: a disc computed in whole numbers around a middle that is not rounded to a pixel, not a mask
  in the flash, with which the dot would tremble by half a pixel along the ring; the segments under the dot drawn again, not a square around it, so that
  one drawing does both places; no dot on the hold of the encoder, which is a gesture (superseded the same day, next entry). Its sine is made by hand: `sinf()` and
  `cosf()` alone added 4.1 KB of flash (0.5 KB for the whole dot without them). `ARC_DOT_SIZE` 0 removes it.
- **2026-12-24, asked by the user after seeing it on the real screen: the same dot in other places**, at the tip of the gauge while a parameter is
  set, and on the arc of the held encoder. The parts of the navigation keep none: they are not the length of something. Choices of the assistant:
  one look everywhere; an empty gauge (the lowest value) and an empty hold have no dot, as the progress arc before its first step; full, it is at
  12 o'clock. By the costs of the simulator (a guess, see above), a pass of the glide of the gauge every 5 ms goes from 104 to 212
  pixels and from 13 to 21 windows, 0.7 to 1.2 ms (1.6 ms at most, 0.9 before); a hold of 650 ms, 87 to 152 ms of drawing in all, its first pass
  (the whole circle, 30 ms) unchanged. The longest pass of the settings mode is the same one, the whole ring.
- **2026-12-24, asked by the user: a cream dot at the tip of the pressure curve while its tail grows**, on the last sample drawn. Decided by the
  user from a mock-up: 5 px (7 px, as on the arc, was the other one), cut at 104 px as the rest of the graph, gone when the curve is finished; none on a finished
  result nor on a past coffee. Choices of the assistant: no contour, unlike the dot of the arc (cream on a line of 2 px is seen without it, and
  a contour would cut the grey area); the dot is part of the graph and not a drawing over it: a sample draws the columns from the old place
  of the dot to the new one in one go, so what was under it comes back without a flash. The cost of a sample: about 270 to 390 pixels, 0.6 to 0.9 ms with the costs of the
  simulator, against 160 to 220 and 0.4 to 0.5 ms without it. A
  curve is growing while it has fewer samples than its width stands for, so nothing more is kept or sent for it. Near 0 bar the dot goes up to 3 px
  under the graph (rows that nothing uses), rather than being half a dot there. `GRAPH_DOT_SIZE` 0 removes it.
- **2026-12-24, found by a review, confirmed by tests.** "PRE" and "ml" no longer blink while the row of the pre-infusion fades in: since it counts
  in tenths, a new number came in each frame, and each one erased the end of the row. A frame is drawn over the last one, whatever its
  number; only a number that ends elsewhere (10.0 -> 9.9) erases. By the costs of the simulator (a guess), 7 ms a frame instead of 18, the pump on.
- **2026-12-24, found by the random walk of `test_screen_walk`.** A volume that changed in the first 0.6 s of the wait, with a stop in the very next
  pass (rare), left a roll awaited that nobody drew: the screen said it was animated until the end of the result (30 s), and the journal and the
  settings waited for it. And in standby, `animating()` is false whatever was asked behind the picture (never reached on the machine: the standby
  comes at least 1 min after an extraction, its drops are counted in a few seconds).
- **2026-12-26, asked by the user: the graph of the pressure is drawn in live during an extraction.** Chosen on animations, variant C of three: the
  graph at the place and in the look of the one of the result, under one row, "9.2 bar" in cream and "92 °C" small and dim, in place of the name of
  the profile and of the two compact rows. The arc stays on the screen with it: the rule "the graph never shares the screen with the arc"
  (2026-12-23, superseded on 2026-12-27) is the one of the result only. The time scale goes by steps, 30, 45, 60 and 90 s, then the final width at the stop. A flush, a
  warm up, "Manual" and "Time" keep the compact rows, as their curve is not recorded ("Manual" and "Time": superseded by the next entry; a flush and a warm up: by the last one of this list). The user worried about the time of a drawing with the pump on: a whole graph is about 26 ms on the board, and the
  pump is regulated every 50 ms. So it is never drawn whole then: a sample draws its own columns, a step draws 8 parts of 24 px, one per pass
  (3 to 4 ms each on the board, an estimate from the 26 ms). By the costs of the simulator (a guess), a part is 1.9 ms, the longest pass of an extraction goes from 46 to 35 ms (its first one:
  one row and no icons in place of two rows with theirs), and the longest one after it does not change (32 ms, the end of the pre-infusion). Not measured on the board yet.
- **2026-12-26, asked by the user: the pressure curve for all the profiles,** so for "Manual" and "Time" too: in live, then with the result for the same
  30 s. They stay out of the journal (2026-12-07): no line, no curve in the data flash, no number, no samples `S` for the bridge. They had no graph
  only because nothing recorded them, the RAM keeping the curve of the coffee before. They now use the same recorder (`ExtractionJournal::startUnkept()`): the
  pending line and curve of that coffee are written before the pump starts, as before any other extraction, and as was already done for them. No grey area: no phase asks for a pressure. No tail: their
  last drops are not measured, so the graph is whole at the stop. A turn to the left over their result shows the last coffee of the journal. A flush
  and a warm up are not profiles: they keep the compact rows (superseded the same day, end of this list). Left as it is: an overpressure in "Manual" or "Time" makes a line of its own in the
  journal, without a curve, as before, and that line takes the recorder: no graph after it.
- **2026-12-26, asked by the user: the encoder changes the pressure while "Flat" holds it.** 0.5 bar per notch, 1 to 9 bar, for the extraction in
  progress only (nothing is saved, the next coffee starts from the setting). "Flat" only: "Adaptive" and the others stay as they are. A phase says so in
  its JSON, `"adjustable": true`, refused where the pump does not hold a pressure. The minimum goes from 3 to 1 bar, for the setting too.
  For 2 s after a turn the row over the graph shows the setpoint in place of the measure. In the normal cream: orange was in the first
  brief, the user took the change of colour out the same day.
  Choices made while coding, not asked: the setpoint glides at 2 bar/s from where it is, which replaces what is left of the ramp of the phase (a ramp started again would
  fall back to its beginning); the row shows the value asked for, not the setpoint on its way; a turn at a limit shows it too, as an answer to the gesture;
  with a flow limit a turn does nothing, the pressure is only a ceiling there.
- **2026-12-26, asked by the user: a flush and a warm up show the temperature only,** exactly as at rest, no pressure. From rest nothing of the top of the
  screen is drawn at their start nor at their end. Nothing else used the two compact rows (what is active is a flush, a warm up, or an
  extraction, paused or not, which has its graph in live): they are removed with the gauge and the small thermometer. The C of `FontMini` is left in
  the font, drawn by nothing. Choice of the assistant, over a result: the graph goes at once and the row fades in, then the row fades out before
  the graph comes back, as everywhere the two replace each other at rest (before, the compact rows came and went without a fade).
  At 1 bar, on the simulator only (a puck of the model): the filling is slow, the pump settles at 47 to 48 % for about 0.9 ml/s, the coffee of 40 ml is ended by the
  120 s; no pause for lack of water. That margin is thin (it is told by less than 2 ml in 5 s). Not tried on the machine.
- **2026-12-27, decided by the user on animations: one progress arc for the whole coffee,** with or without the scale, whatever the profile.
  Until the first drops it follows the water sent against the target plus the loss; with the scale, from the first drops of the main extraction, the
  weight fills what is left of the circle. It never goes back, never jumps and is not cleared between two phases. It replaces the circles per
  phase of a weighed extraction (2026-12-05, section 5), of which "Adaptive" had none in its pre-infusion.
- **2026-12-27, decided by the user: the arc stands still during the wait of the pre-infusion,** with and without the scale. It replaces the wait counted as
  water at 4 ml/s (2026-11-24): nothing goes through then, and the arc now says so.
- **2026-12-27, decided by the user: the arc closes after the stop.** Stopped on the target it goes on steadily, by the time, while the last drops are
  counted (5 s with the scale, 2 s without): the dot is at the top when the curve ends, the circle stays full 0.3 s, then goes. By the time
  because the weight does not always reach the target. Stopped by the button it stays where it is and goes with the end of the curve. The cup taken off, a flush, the settings mode, a
  new coffee: gone at once. It replaces "the graph of a result never shares the screen with the arc" (2026-12-23). "Time" does not change (its arc
  goes at the stop, no drops are counted) and "Manual" has none. By the costs of the simulator (a guess), the stop is one pass of 28 ms, the graph, in place of
  two of 31 in a row (the ring erased, then the graph); the ring is erased (31 ms) after the count, the pump off.
- **2026-12-27, choices of the assistant for that arc.** The first drops are 0.7 g in the cup (`ARC_FIRST_DROPS_TENTHS`), less being the noise of a cup that is
  touched. The arc follows the cup of the machine, not the raw weight of the scale: a cup pressed or lifted does not move it. An extraction ended by a
  duration, not by its target, keeps its arc as one stopped by the button. An end on the target within the pre-infusion counts no drops: its arc goes at once.
- **2026-12-04.** The letters O, D, N of COOLDOWN were spliced into `FontTag` (a full regeneration changes other glyphs). D and N, the
  last two, were cut out on 2026-12-23 with the label (O is in PROFILE).
- **Measured on the board.** 311 ms of black screen between the welcome picture and the real screen, 193 ms of which are the first
  values.
- **Limits that keep the layout valid.** Volume <= 99, pre-infusion <= 50; from 10 s on a tagged duration is drawn in small digits.
- **Standby.** After 30 min without action: heater off, the welcome picture replaces the screen, the first action only wakes the
  machine, nothing is saved across a reboot.
- **2026-12-27, asked by the user (the profile screen opens in 76 ms and closes in 147 ms: quicker, without complexity).** A clear between two screens
  fills the disc only, in bands (`clearScreen()`): the corners of the round screen are a fifth of the pixels and are never seen. The clear of the start
  (`beginDisplay()`) stays whole, so the corners hold the background from then on. For the R4 only,
  to be undone at the ESP32 port (plain `fillScreen()` again): decided by the user 2026-12-27. Measured on the machine, with the drop drawn once and
  no more twice: 67 ms and 128 ms. Tried and dropped the same day: `Screen::pushColor()` refilling its buffer by 32-bit words, 3 ms of
  a whole screen only (its time is the SPI's).
- **2026-12-29, chosen by the owner (proposal 5 of the drawings shown): the verdict of a coffee on the ring**, with its result and in the past coffees. Three parts on the lower half, slow, normal, fast,
  the one of the coffee lit, a cream dot at its flow, one word in the orange of the icons: "Slow", "Normal", "Fast", and "Low pressure" for the "no resistance" of the journal page unless the coffee is fast.
  - One rule on two sides (`VerdictRule.h`, `verdict()` of the page), in whole tenths on both so that a coffee just on a limit falls on the same side. The curve is judged again at each
    recall, nothing more is stored. "Manual" and "Time" have none: they leave no line in the journal.
  - It waits for the end of the count and for the full circle to go: the weight is final then and the ring is free. The parts come and go at once, one per pass (3 to 5 ms each), the lit one last
    so that two are never lit together; the word fades. Refused: a fade of the ring, which would hold the passes for 0.8 s at each click.
  - "Low pressure" on one line: it fits at the bottom and between the drop and the clock, at 2 px at least from everything (`test_scale_ring`). Two spaces between its words, the one of this font is too thin.

## 12. Hardware and measurements

- **2026-11-24.** `master` is for the Arduino Nano R4 ONLY (RA4M1, 256 KB of flash, 32 KB of RAM). The Nano R3 version is the
  branch `r3` (commit 1e4b2ab), frozen: nothing is ported back unless asked. Kept from the R3 time because they work: `putText()`,
  the compressed icons, `F()` and `pgm_read_*`.
- **Sizes.** No flash budget (the R3 one, 30720 B, went with it). 2026-11-25: 102 KB of flash, 5.1 KB of RAM. 2026-12-21: 191336 B
  of flash, 21512 B of RAM. The RAM budget is 24000 B (a stack overflow corrupts the memory without any message).
- **2026-11-19.** The pins were chosen so that the same wiring works on the R3 and the R4 (the flow inputs of the R4 need an
  external interrupt): pump D4, valve A3, flow In A1, flow Out A2 (the user went through a few combinations that day; this is the
  last one). The pump and the valve are always driven: no option to leave them off.
- **2026-11-21, SOLVED: a POWER SUPPLY issue, not a firmware bug.** Relays that did not switch: the screen and its backlight on the
  5 V of the Nano (USB) left the SSR inputs at 3.4 V (threshold about 3-3.5 V). With a dedicated 5 V supply everything works. Do
  not look for a firmware cause.
- **2026-11-19.** Out sensor calibrated against the In one in series (10 sequences of 100 ml, the sixth left out): 74.18 pulses/ml
  (report in `DOCUMENTATION.md` and `docs/calibration/`). Superseded by the Digmesa below.
- **2026-11-21, at the user's request.** The options `FLOW_OUT_SENSOR` (with an estimated Out) and `FLOW_SIMULATOR` were removed;
  `FLOW_OUT_SENSOR` came back on 2026-11-26 when the sensor melted.
- **2026-12-02.** The Digmesa Nano Brass Ø1.2 works on the board. It gives NO pulse when the flow is reversed (told by the user).
- **2026-12-02, both sensors weighed.** In 11.81 pulses/ml (12.56 before), the old Out 69.75 (same ratio), Digmesa 30.68. The loss
  has to be learned again.
- **2026-12-02, later.** The user put the Digmesa on A2 just before the OPV valve as the Out sensor: `FLOW_OUT_SENSOR` is ON,
  factor 30.68 (it replaced the plan of a sensor at the boiler inlet). Rated 100 °C: steam melted the previous one.
- **Pump dimmer.** I2C (0x50) and not UART: in UART it hung when asked something while the pump ran (12 s at one frame a second; 60
  s without frames); in the earlier software I2C it held 60 s at 1 and at 20 reads a second. Since 2026-12-03 (asked by the user)
  on the HARDWARE I2C, D1 = SDA / D0 = SCL, open drain, external 10 k pull-ups NEEDED; the pump runs on it (stated by the user
  2026-12-19). Powered up without the mains it answers 0 Hz until a reset: no relay before its L, the pump SSR is between its OUT
  and the pump.
- **2026-12-24, found by a review.** Once the dimmer has given a good frequency, it takes TWO readings of 0 Hz in a row (about 2 s) to
  reset it. One was enough: a single stray 0 during an extraction reset the module, which restarts at 0 %, and the pump gave nothing for 3
  s. Before any good reading (powered before the mains) and after a silence, the first 0 still resets.
- **2026-12-08, chosen by the user.** A4 is reserved for a water level sensor of the tank: HC-SR04P in one wire mode (over its I2C
  mode). Nothing coded. (Superseded 2026-12-23, next entry: I2C, A4 is free.)
- **2026-12-23, decided by the user: the water level sensor of the tank is a Joy-IT SEN-US01 (HC-SR04P) in I2C**, on the bus of the pump
  dimmer. The user was told that a sensor that blocks the bus silences the dimmer, which stops the pump, and chose it all the same. The
  one wire mode on A4 is dropped. It is detected at the start (asked by the user); 5 cm from the sensor to the water when full, 25 cm when
  empty (approximate).
- **2026-12-23, choices of the assistant for it.** Asked at rest only, every 2 s, in the passes where the dimmer does not use the bus: a
  fault of the sensor then never meets a running pump, unless it holds the lines for good. 3 tries at the start, then never again.
  Three measurements without a distance: the level is not known, shown as without a sensor, and it is still asked. The median of 5
  distances and one point of hysteresis against the tremble. Console: the letter `l`.
- **2026-12-23, asked by the user: the two distances and the look of the drop are settings of the machine**, shown by the page and the
  app only when the sensor was detected. Choices of the assistant: `s` lists them only then, so the page needs no other sign; their
  limits (20 to 150 and 160 to 450 mm) do not meet, so "full" is always nearer than "empty". They are in a free place of the zone of
  the settings, which every firmware with the marker 0xA9 left blank: the marker stays, nothing is lost and nothing is to be done on
  the board.
- **2026-12-23, asked by the user, looks validated on a picture: the level is in the drop**, as a number or as water that fills it
  (`waterlook`), always in the orange of the icons; the outline of the icon does not change and the water keeps from it the gap of the
  thermometer. No low threshold: 0 % is the error, shown by the drop that blinks "as the software does" (the 600 ms of the no-water
  error, the whole drop, no fade). (It was a sign only: superseded the same day, below.) Choices of the assistant: the number
  is the look by default (superseded the same day, below); the drop is drawn again only when the number or the row of water changes.
- **2026-12-23, decided by the user: the drop that fills is the look by default**, the number is the option. `waterlook` 0 = filling,
  1 = number: the values were swapped (no board had them yet), so 0 and a blank byte both give the default.
- **2026-12-23, decided by the user: at 0 % the drop blinks and the pump is refused** ("à 0% on clignote et on bloque l'extraction. Je
  veux refuser le départ pompe"), **the steaming mode and the cooldown too** ("bloque aussi la vapeur et le refroidissement à 0 %").
  Only with a valid reading of a sensor that is there. Choices of the assistant: only the starts are refused, nothing that runs is
  stopped (an extraction, the steaming mode), and a paused extraction can go on; a steam switch closed on an empty tank is forgotten
  (only a move counts), so that a refill never makes the boiler heat by itself; the steaming mode is left straight to the brewing
  screen, without a "dry" cooldown: the heater is off anyway more than 10 °C over the setpoint (`HEATER_OVERHEAT_C`), and the model of
  the boiler goes on. The console (`c`, `v`) is not concerned.
- **2026-12-24, confirmed by the user:** what the firmware does at 0 % of water: the drop blinks, nothing that needs water starts.
- **2026-12-23, found by a code review, choice of the assistant: no level before 5 distances were measured.** The first distance after the
  power-up, or after a lost sensor came back, filled the 5 places of the median: one bad echo beyond "empty" gave 0 %, so a drop that
  blinks and every start refused for about 6 s. The level is now not known until the window is full of real distances, which refuses
  nothing. The cost: the drop stays empty about 8 s after the power-up, and a tank really empty is not refused during that time (the
  detection of the missing water by the flow is still there). Not 3 distances (about 4 s): it needs a median of a variable size, and
  two bad echoes out of 3 would still be the level.
- **2026-12-23, known consequence, kept.** After a refill from 0 % the starts stay refused 4 to 6 s (measured by the review): the median
  needs 3 good distances, one every 2 s.
- **Interrupts of the R4.** A1 = channel 6, A2 = channel 7, D2 / D3 = channels 0 / 1; no interrupt on A4 nor A5.
- **Relay inputs.** A pull-down resistor on each relay input is advised (`DOCUMENTATION.md`, hardware).
- **A GPIO of the R4 gives 8 mA at most.** No software safety replaces an independent thermal fuse.

## 13. Architecture and repository

- **2026-12-09, asked by the user.** One repository for the machine, the bridge, the app and the page, so that they can no longer
  drift apart. Licence PolyForm Noncommercial 1.0.0 (no commercial use).
- **Asked by the user (conventions).** Identifiers and comments in English; comments generous, saying why; airy code, easy to read
  before it is short; the word is "grouphead"; one class per file, members ending with `_`.
- **2026-12-19, decided by the user.** Restructure the firmware NOW, on the R4, in steps, without changing the behaviour, in view
  of the ESP32 (FreeRTOS tasks): one owner of the settings, inputs as events, outputs as a snapshot. The port comes after.
- **2026-12-19 to 21.** The steps: the loss computed outside the screen (in the machine: choice of the user); the settings owned
  by the machine; `ConsoleCommands`; `MachineSnapshot`; the screen fed by the snapshot alone; `UserInput`; `ShotLearning`;
  `MachineModes`; `StorageScheduler`; `Config.h` split; flash reads through `Flash`; the draft and the settings in force;
  `UserInterface`; the console on the snapshot and the requests; `ExtractionController::update()` as a row of steps (checked against
  the old code on 3000 random runs: identical, 104 459 manual stops included).
- **2026-12-21.** The folders of `src/` are the layers, enforced by `tools/check_layers.sh`; `control/MachineControl` is the
  control and `app/CoffeeMachine` only composes and orders the pass; an event towards the interface is a count in the snapshot.
- **2026-12-21.** No test redefines `private` / `protected`; `run.sh` refuses it.
- **2026-12-22.** The button driver and its debounce constant are named `PushButton` / `PUSH_BUTTON_DEBOUNCE_MS`: they serve the start
  and the select buttons. `SteamSwitch` stays a class of its own (its rule at power-up differs).
- **2026-12-22, decided by the user.** The encoder driver `hw/drivers/CJMCU111.{h,cpp}` was rewritten from scratch (clean room:
  from the datasheet, the tests and the behaviours the user had asked for; quadrature decoded by a state table). The earlier
  version came from the CJMCU-111 demo of Christian Pohl (GPL v3), which does not fit the PolyForm Noncommercial licence of the
  repository; it stays in the git history and on the branches `r3` and `pid-tuning`, untouched. Same public interface, same
  filters and tuning values; `CJMCU_111_DEBUG` is gone. Tried on the machine and validated by the user the same day.
- **Accepted differences of behaviour (do not report them again).** A start cut in the same pass (overpressure, silent dimmer) is
  never shown on the screen. A REFUSED select push, then the settings mode and another push within 350 ms: the latter leaves the
  mode. Two gestures in the same pass are judged on the same snapshot. A value not validated is neither in force, nor written, nor
  listed by `s`. The scale that corrects the loss during an edit no longer writes the half-set value.
- **Review of 2026-12-21.** Lots R1 (the new control / interface) and R2 (pump, valve, heater: the safeties) are done: no state
  switches the pump, the valve or the heater on without a way out; their defects are the "(review)" entries of this file, fixed.
  A theoretical race, not proven: `selectPushed()` does not know the settings mode (a `c stop` of the console and a select push in
  the same pass = a flush in the settings mode). Lots R3 (ready for tasks?), R4 (tests and documentation against the code) and R5
  (sorting with the user, then fixes: NOTHING without their agreement) were still open.
- **Sizes of the restructuring.** `CoffeeMachine.cpp` 1562 lines before; RAM 21496 B and flash 189584 B at the end of its steps
  (RAM 21048 B on 2026-12-14).
- **Later, at the port (not designed).** Tasks foreseen: control = pressure + extraction + dimmer; boiler = probe + heater;
  interface = gestures + screen; communications = console + Wi-Fi + BLE; storage = the scheduler. Settings and snapshot: copies
  under a mutex; events: a queue; the weight of the scale: an event, not a direct call. Then drop `oddPass_`, the journal sent in
  pieces and the `TASKS` line, and review the 50 ms grid.
- **Not to do (2026-12-21).** No tasks, queues or mutexes simulated on the R4. Do not rework the inside of `ScreenController` (the
  display library may change on the ESP32): this clause is superseded on 2026-12-22 (below). Do not touch the modules of pure
  logic for the port. Do not remove the mechanisms of the R4 before it.
- **2026-12-22, decided by the user.** Adafruit GFX is KEPT on the ESP32 (no LovyanGFX, no LVGL). Two blocks leave
  `ScreenController`: `ProfileScreen` (the profile screen) and `ProgressRing` (the progress arc and ring). Its core (pressure row,
  blinking of the settings mode, fades, temperature) stays as it is, because those are interleaved.
- **2026-12-22.** The learned values the line `s` lists are no longer asked of the control
  (five synchronous questions of `ConsoleRequests`): `ShotLearning` publishes them in `model/LearnedValues.h` at each change and
  the console reads that. Same numbers, same lines (proved by comparing the published table with the old answers after every
  pass of every host test). `flashQuiet()`, the zero of the transducer, accepted / refused and the status lines stay questions:
  their answer depends on the state at the very moment.
- **2026-12-22.** The snapshot counts the replacements of the settings in force
  (`settingsReplacedCount`). It is published and NOT read yet: `CoffeeMachine::applyRemoteSettings()` still tells the interface
  in the pass of the line. Following the count in `followMachine()` would replace the draft at the screen step instead of the
  console step, so a gesture of the same pass would validate the old draft over the settings of the phone: a change of
  behaviour, left for the port (the settings in force would have to be published too).
- **2026-12-22.** The public steps of `MachineControl` stay one by one (the console command `p` times each of them); grouping them
  waits for the split into tasks of the ESP32 port.
- **Trials on the machine by the user (2026-12-21).** Good: flush, warm up (long and double push), settings (validation, 5 s
  timeout, change from the phone during an edit), choice of the profile, steaming, tare then start, coffee #235 (target 50, cup
  48 g), journal. Still to do: a coffee stopped by hand; the volume changed then start while the value blinks; start during the
  drops in the settings mode; a cooldown to its end; a CAL weight entered by hand, scale off; wake-up after the standby.
- **2026-12-22, asked by the user after a review.** No `extern` variable in `display/` any more: the screen is an object of
  `Display.cpp` reached by `screen()`, the brightness of the texts is private to `DisplayText.cpp` (`dimColor()` gives a color at
  that brightness, unchanged at the full one), the cache of the arc is one object of `DisplayArc.cpp`. The drawing stays a set of
  functions over one screen (not an object given to every caller): on the ESP32 whatever draws runs in the task that owns it.
- **2026-12-22, asked by the user after a review.** `ExtractionController` cut into parts, without changing what it does: it stays
  the sequencer (states, starts and stops, the steps of a pass in their order) and five small files of pure logic left it, each
  with its host test: the classes `NoFlowWatch`, `PhaseSetpoint` and `OnDemandWater`, the data of `ExtractionOutcome`, the
  functions of `PhaseProgress`. Its public interface is the same, so nothing else moved. Checked against the code before on 3000
  random runs through that interface (`tools/extraction/extraction_diff.sh <commit>`: every value it shows hashed on every pass:
  pauses, flushes replaced by a warm up, regulated pumps, faults): identical. Not cut: the flush and the warm up stay states of the
  same sequencer (they share its pump, its stop and its safeties).
- **2026-12-22.** An independent review of that cut found what the random runs cannot see (their flow sensor is a mock that reads
  no clock): `preinfusionProgress()` read the water in an "Auto" pre-infusion before answering "nothing to show", one more reading
  of `millis()` and one more short time without interrupts in the real sensor on every pass. The question is now asked first
  (`pumpedPartKnown()`), as before the cut.
- **2026-12-23, asked by the user after a comparison with GaggiMate.** `core/` no longer writes a pin: the `pinMode` and
  `digitalWrite` of `HeaterController` (heater relay) and of `PumpController` (pump SSR, valve relay) moved to one small driver,
  `hw/drivers/DigitalOutput` (the pin as an output, `set(on)`, active high), which the two classes own instead of pin numbers.
  Layer hygiene only: the board belongs to `hw/`, `core/` decides. Nothing else moved: the same writes in the same order (valve
  before pump at a start, pump before valve at a stop, the heater relay written only when it changes), the same constructors.
  `begin()` of the driver writes no level, so that each owner still sets its outputs low itself, in its order. No interface, no
  virtual, header only: one machine, and the host tests already replace Arduino by stubs. Not needed for the ESP32 port (the
  SSRs stay on plain GPIOs there).
- **2026-12-23, asked for after a review of the architecture.** The top of the main screen (temperature row, compact rows (removed on 2026-12-26), graph of a result, graph of
  a past coffee with its two lines) is ONE state in `ScreenController`: `topWanted()` says what it should hold, `topShown_` what it holds,
  `showTop()` goes from one to the other. It was spread over four flags of `PressureGraph` and a test repeated in five places. `PressureGraph`
  keeps one flag, `drawn_` (the curve on the screen is the one wanted, with its end). "ERR" is not a value of that state: it is a content
  of the temperature row. Checked against the code before on random sequences of orders, the pixels and the traffic of every pass: identical for
  those the machine gives. One it never gives differs: a past coffee replaced by a result without a fade nor another screen between the two
  left its two lines there, the name now comes back.
- **2026-12-23, after the review of the architecture.** The samples of a curve of the pressure have a version (`PressureCurve::version`): the
  screen knew a new curve by its number of samples, the same for two coffees that last as long. One count for the recorder and the past
  coffees, so that a result and the coffee that replaces it never share a version. After the stop the snapshot gives the samples twice
  (the stop, the end of the tail) and not at each sample: a graph takes 30 to 40 ms to draw. Nothing changes on the screen. (Since
  2026-12-24 it gives each sample of the tail, and only the columns that a sample changes are drawn: section 11.)
- **2026-12-23, after the same review.** The width of the graph (the room of the tail of a result) comes with the curve (`PressureCurve::total`),
  from the source that counts the drops (`Volume::settleMs()`). `ScreenFeed` chose between `SCALE_SETTLE_MS` and `STOP_SETTLE_MS` itself: a
  measure of another length would have left a wrong width without a word. A result and a past coffee reach the screen in the same form.
- **2026-12-23, asked by the user after another review of the architecture.** The steaming mode and the cooldown that are shown are known by
  `ScreenController` alone: `ParameterPanel::followModes()` compares the snapshot with it and no longer keeps a copy of the two.
- **2026-12-23, same request.** The number of the volume field and its tag come from ONE list, `ScreenController::volumeContent()`. Two
  lists in the same order gave them before: a content at another rank in one of them would have had the unit of another.
- **2026-12-23, same request.** What takes the valve from the hand (console line `o`) has one name, `MachineControl::valveTaken()`. The other
  functions that ask whether something runs are not merged, their differences are deliberate: `ARCHITECTURE.md` (section 5) lists them.
- **2026-12-23, same request.** What a row shows is said once, by `ScreenController::lookOf()`: `render()` draws that look as the fades do
  (`drawContent()`). It had its own list of the settings: a difference between the two would have changed the row at the end of its fade.
- **2026-12-23, same request.** Which page is on the screen (standby, profile, steaming, main) is worked out in one place,
  `ScreenController::page()`, from the same flags: the order of the tests was repeated in each function. Tests of `steamScreen()` stay where
  the question is the mode, not the page: the steaming mode goes on under a standby.
- **2026-12-23, same request.** "ERR" is a look of the temperature field, which remembers it as it remembers its number
  (`Display.cpp`): `ScreenController::temperatureErrorShown_` and its nine resets by hand are gone, so code that draws over the row can no
  longer forget one. Pixels identical in the firmware as built (160000 random sequences). In a build WITHOUT fades (the logic tests only)
  one redundant redraw is gone: "ERR" shown, the temperature selected and left again before its row is drawn used to erase and redraw an
  "ERR" that never left the screen. Accepted: making it identical would need a function that serves the tests only.
- **2026-12-23, after the third review of the architecture.** The values of a curve beside In and Out are described in one place, `Journal.h`:
  their order in a record (`CurveSeries`) and the flag of each (`CURVE_SERIES_FLAG`). The functions take the flags byte of the record; five
  booleans went through eight of them, and the recorder, the journal and the console each knew the order. A new curve is a flag, a
  series, its label in `SerialConsole.cpp` (since 2026-12-26: `storage/JournalText.cpp`) and its sample in `FlowRecorder::update()`. Neither the bytes in the data flash nor the text of `j`
  change: compared byte for byte with the code before, for every combination of the values and every length from 0 to `CURVE_SAMPLES`.
- **2026-12-24, after a review of the whole architecture.** The control decides the zero of the transducer: `c zero` is ONE request
  (`MachineControl::zeroPressure()`), which answers what the console prints. The console used to compute the ratio and apply its range
  itself. Texts unchanged; a zero the data flash did not take is an `ERR` line, as for the OPV: it was announced as taken.
- **2026-12-24, same review.** Entering or leaving the steaming mode saves nothing, it applies the setpoint of the mode. The two saves
  around the change dated from the time when what was being set was in the settings in force: the first kept it, the second applied the
  setpoint. The interface validates its draft itself now. Same writes, same bytes; what waits behind them no longer waits for the pass
  of a save without a change.
- **2026-12-24, same review: the split of the tasks on the ESP32.** No storage task: a write of the flash stalls both cores, so it needs
  the quiet moments the control knows, whoever makes it. The steaming mode and the standby stay with the control, as the cooldown: they
  drive the heater.
- **2026-12-24, same review.** The scenarios of the whole machine that check a mechanism of the R4 are in `test/test_machine_r4.cpp`, those
  that check what the machine does stay in `test_machine.cpp`. Two stay although they look like the R4: `flashOutsideExtraction` (no write
  while the pump may have to stop is kept on the ESP32) and `journalSentWhileWritten` (a journal read while a line is added gives no
  line twice, whatever sends it).
- **2026-12-24, decided by the user: uploads and extractions on the ESP32.** No upload (firmware of the ESP32, APK) starts during an
  extraction, and an upload in progress is DROPPED when the start button is pushed: it can be sent again, and the start is immediate.
- **2026-12-24, asked by the user: the stack and the heap are measured on the board** (line `STACK` of the command `p`, `platform/MemoryUse`).
  Read in the linker script, the map and the disassembly of that day: the 32 KB are 21064 B of static data (all that "RAM" of
  `check_flash.sh` counts), 8192 B reserved for the heap, 2232 B that nobody has, 1024 B reserved for the stack, 256 B of vectors. The two
  reserves limit nothing: `_sbrk()` is the one of libnosys, without any limit, and the core turns the monitor of the stack pointer off
  (`arduino_main()`). The interrupts use the same stack. So a stack over its 1 KB goes into the 2232 B of nobody, then into the end of the 8 KB of the
  heap, and does harm only when it reaches what `malloc()` has really taken. It is over 1 KB at each drawing of the graph of the result
  (`drawPressureGraph()` alone has 1424 B on the stack). Static estimates: at most about 2.6 KB for the deepest chain of calls, 3.6 KB
  with every interrupt nested, for 11.4 KB shared by the stack and the heap. Not measured yet on the machine. Choices of the assistant: a
  line only when asked, no alarm and no stop. (Measured, and a warning added, the same day: next entry.)
- **2026-12-24, asked by the user: step 1 of the watch of the stack, be warned when the margin shrinks, with no risk of a false reset.** Measured
  on the board after a few coffees: stack 2008 B, heap 1676 B at most, 7716 B never touched. Two warnings, nothing that stops or resets:
  the line `STACK` of `p` ends with `LOW` under 2000 B (`MEMORY_LOW_BYTES`, value proposed by the assistant: the worst case estimated above is
  1.6 KB deeper than what was measured), and `tools/check_stack.sh` fails when a function of `src/` has a stack frame over 512 B. It reads what
  `-fstack-usage` makes the compiler write; the firmware is the same byte for byte with and without that option (compared). The six
  functions over the limit that day are in a list, each with its own ceiling, so that they cannot grow either; the next largest frame has
  488 B. The check knows one function at a time, not the chains of calls. The answer to `p` uses one buffer for its three lines instead
  of two buffers (frame 744 B -> 488 B). Left for later: the monitor of the stack pointer of the RA4M1 (a stop by the hardware).
- **2026-12-24, asked by the user: the graph of the pressure is drawn by strips of 8 px, no longer 23** (`STRIP_WIDTH`), to take 760 B off the
  deepest stack: `drawPressureGraph()` 1424 B -> 664 B, read in what the compiler writes; not measured on the board yet. The largest frame
  is now `putText()`, 672 B. Same picture, pixel for pixel (4000 random curves, with and without a tail, and the images of `docs/`). A whole graph
  goes from 28 windows to 41, about 0.6 ms more (10.9 -> 11.4 ms by the cost model of the simulator, a guess); a new sample of the tail from
  1.7 to 2.3 windows on average, 0.02 ms more, still in one pass. Nothing was tied to 23: the only rule is that the strips make the whole width.

- **2026-12-26, choices of the assistant, to prepare the ESP32: the encoder is decoded in the loop.** The interrupt only notes each edge
  (the lines and the time) in `platform/PinInterrupts.cpp`; `CJMCU111` takes them all in every pass, in their order, then looks at the
  lines as before. Same detents, same pushes, same times: compared with the decoder in the interrupt on 6000 random sequences (2.4 million
  edges, bounces, lost interrupts, late polls), identical. What is new is a limit: 256 edges (768 B of RAM) can wait, 64 detents without a
  bounce, for a loop that is away 1 s at most. Beyond it the edges are dropped and what was going on is forgotten, as at the start: turns are lost,
  no push is invented (the rule of the user: a missed push is better than a false one).

- **On the ESP32 the profiles are JSON files kept on the machine** (decided by the user 2026-12-24): it reads them directly to describe
  its profiles, and the editor of the journal page (the tab Profiles) changes them there. On the R4 they stay compiled in (`Profiles.h`),
  and the editor only makes the file. What it asks of the port is in `ARCHITECTURE.md`, section 7.
- **2026-12-28, decided by the owner, for the ESP32.** The slot of a removed profile may be given to another one (never before): its values are
  blanked first, and each line of the journal keeps the name of its profile. `PROFILE_SLOTS` stays 9 until the owner finds one is missing.
  A GaggiMate file that lacks something is completed on the page, with the agreement of the user; the machine stays strict.
- **2026-12-28, decided by the owner, for the ESP32.** The heater goes off when the probe has not been read for 1 s (the screen shares its bus), and
  comes back with the readings. Coded the same day: section 8.
- **2026-12-28, decided by the owner, for the ESP32.** The control and the display are two tasks: copies and one queue between them, one lock for
  the SPI bus, for which the control never waits. The start button is read by the control. One loop first, the tasks last
  (`ARCHITECTURE.md`, section 7).
- **2026-12-28, decided by the owner, for the ESP32: what the machine keeps is in NVS and in LittleFS.** The settings, the learned values and the
  causes of the starts are in NVS: small, and it only erases when a page is full. The journal and the curves are files of LittleFS, which the JSON
  profiles need anyway: if it must be formatted, the settings are elsewhere. Each zone is stored apart, so a curve never rewrites the settings.
- **2026-12-28, decided by the owner, for the ESP32: a partition of NVS for the machine alone** (`machine`, 64 KB taken from LittleFS). The Arduino core
  erases the whole partition `nvs` when it is full or of another version, and the Wi-Fi writes in it.
- **2026-12-28, decided by the owner, for the ESP32.** The causes of the last starts survive a power cut (OPEN 7). The map of the settings is
  the one of the R4; the table of the zones is in one place (`storage/FlashZonesXiao.h`), so that it can change later.
- **2026-12-28, decided by the owner, for the ESP32: the ON/OFF switch.** The ESP32 stays powered with the machine off. Off stops everything and
  darkens the screen; on restarts the board, so that the switch clears the latched faults as on the R4. Buttons or expander lost are NOT an off:
  the switch keeps its last good position, the pump and the heater being off already (`ARCHITECTURE.md`, section 7, step 3).
  Before that restart everything that waits is written, one block per pass, for 5 s at most (`MACHINE_RESTART_WAIT_MS`, a first value).
- **2026-12-28, choices of the assistant, for the ESP32: the scale (`link/`).** A tare that could only be sent more than 0.5 s late is dropped. A scale
  never paired is only connected at rest, because its keys are written in the flash; one already paired comes back during a coffee, as with the bridge.
  The code of the bridge is used where it is (`bridge/lib`, the headers of `bridge/src/bridge`), not copied nor moved: one copy, and the bridge in service
  serves the same thing.
- **2026-12-28, accepted by the owner, for the ESP32: the network (`link/`).** Choices of the assistant at first.
  - Its name is `coffee-screen-esp32` as long as the bridge answers to `coffee-screen`: two boards of one name on a network hide each other. (Still so on 2026-12-29: the ESP32-S3 NANO is probably the bridge for a time.)
  - A line of the network that may start water is refused (503) when the server was busy for the last 2 s: it would act late. What stops always passes.
  - A network lost during a coffee is joined again only after it.
  - No restart by the network while the drop of the no-water error blinks, nor with a fault that only a restart clears.
  - An update that starts but does not join the network is replaced by the USB port, for the first trials. Whether the machine goes back by itself
    to the previous firmware later stays open.
- **2026-12-28, accepted by the owner, for the ESP32: the profiles and the file system.** Choices of the assistant at first.
  - A file system that cannot be mounted is formatted after 3 tries: the journal and the profiles are then lost, not the settings.
  - The routes of the profiles have no password, `X-Coffee` only, as the other actions.
  - A removed profile stays removed: it is marked, else the one of the firmware would come back. "Ascaso" (`current_auto`) can be replaced, never removed.
- **2026-12-28, choices of the assistant, to confirm by the owner: the network (`link/`).**
  - It restarts the board only when nobody has touched the machine for 10 s and nothing runs (`RESTART_IDLE_MS`), also with the machine off.
  - A console line of the network waits behind one half typed on the USB port, which is dropped after 5 s.
  - `/state` has one more key, `machineOff`; every key of the bridge is kept, for the app and the page.
  - No scan of the Wi-Fi during a coffee, unlike the bridge: the scale shares the radio.
  - An update is accepted only if the image says it is for this machine (`COFFEE_BOARD=`), since the bridge has the same board. By `/update` only, no ArduinoOTA.
  - The tare is refused too (503) when the server was busy for the last 2 s; one answer lasts 60 s at most.
- **2026-12-29, decided by the owner, for the ESP32: the history of the journal and its curves is NOT carried over from the R4** at the port. The settings and
  the learned values are (`tools/mapping/flash_backup.py`). The journal of the ESP32 starts empty; the one of the R4 stays as text in the folder of
  the backup, to be read. Nothing is to be written to import it.
- **2026-12-28, choices of the assistant, to confirm by the owner: the profiles kept on the ESP32** (`ARCHITECTURE.md`, section 7, step 4).
  - One file per place, and the profiles of the firmware wherever there is no file: a new firmware can still bring one.
  - A file that cannot be used any more (refused, damaged, gone) gives the profile of the firmware if it is the same one, nothing otherwise. Its place, settings and learned values are kept
    until it is sent again or removed.
  - 9 slots and 3 utilities at most.
  - A change is refused, not queued, when the machine is in use for more than 5 s. "Clean" chosen counts as in use.
  - After a change, the weight of CAL is no longer offered for the last coffee: its profile may be gone.
  - Stricter than the converter: the defaults must fit in the limits of the settings; "Manual" and "Time" keep one phase.
  - A profile of the firmware that was removed or replaced comes back only by sending its JSON (`docs/profiles`).
  - With `"menu": true`, a phase "brew" is needed: the pre-infusion can be switched off. The converter of the R4 does not ask it.
  - The settings blanked just before a cut stay blank, even if the old profile is still there: a profile with its defaults rather than with the values of another.
- **2026-12-29, decided by the owner, for the ESP32: the XIAO of the bridge becomes the board of the machine; there is no second XIAO.** The owner still has the board
  the bridge started on, an ESP32-S3 NANO N16R8 (same firmware, a radio about 28 dB weaker), and will probably use it as the bridge of the R4 for a time: it is then the normal way back, and the names stay different. So all that needs
  the bridge comes before its board is taken (its `/log` for the rule of 2026-12-28, the backup of the R4), and before the program that tests the boards, which writes over it.
  Once soldered on the carrier it does not come off: the way back is the R4 with the NANO, the R4 alone (without the scale nor the network), or the copy of the bridge put back on that board. Choices of the assistant:
  `convert`, a word of its own in `tools/esp32_deploy.py`, erases the whole chip, since the bridge leaves files where the new table puts the settings and the profiles, and its
  program in the second place, where the tool would go on seeing the bridge; it wants a verified copy of the flash first,
  of that very chip (its MAC, asked of the chip), and `force` does not replace it while the board still starts the bridge: the NANO looks the same on the USB. The copies hold the password of the Wi-Fi: `logs/private/`, ignored by git.
- **2026-12-29, decided by the owner, for the ESP32: a trial build that crashes and blocks its loop on demand** (env `xiao_s3_crash`, `hw/platform/CrashTrial.h`), to prove on LEDs that the
  SSRs go off, before any 230 V. A build apart, so that the firmware of the machine holds no way to crash; its version ends with `CRASH-TEST`. No line for a stuck i2c task (the same
  watchdog, the same panic) nor for the network (it drives no output).
- **2026-12-29, decided by the owner, for the ESP32: the screen starts at 20 MHz** (`TFT_SPI_HZ` in `PinsXiao.h`), 40 MHz is tried once the image is clean. The ribbon is
  20 cm long and the documents of the board advise 20 to 27 MHz to begin with. The Nano R4 keeps the clock of the library. No console line to change it: the
  console does not reach the display (`check_layers.sh`), so it would cross four files; a build flag does the trial.
- **2026-12-29, decided by the owner, for the ESP32: the lock of the SPI bus and its flag "probe waiting"**, as proposed the day before, before the two tasks exist. The display leaves the bus
  free between two bands of about 2 ms, 6 ms at most, only when the probe was refused. What the assistant chose:
  - *The bus is not given back at every band*, only when the probe waits: a release that nobody uses costs a window and two mutexes, and changes nothing, since the control always tries first.
  - *The pause is before the next take, not after the give*: a drawing that is over does not wait.
  - *A refused reading is not noted*: the period of 250 ms goes on being due, so the next pass tries again. A refused diagnosis (`p`) does not raise the flag: nobody would lower it before the next
    reading, and the display would lose 6 ms per band meanwhile. It answers "ask again".
  - *The bands are of 1920 µs of pixels*, whatever the clock of the screen; a band under 4 ms in all is what the bound of ONE refusal rests on. By calculation on the PC: 261 ms between two readings;
    294 with three passes held up by the dimmer; over 1 s without the flag, for a screen that never stops drawing.
  - *The class of the screen hides* the calls of the library that go to the bus without `startWrite()` (`sendCommand()`, `setRotation()`, `invertDisplay()`): they no longer compile.
- **2026-12-29, decided by the owner, for the ESP32: no backup before each update.** A normal update keeps the settings, the profiles and the journal by itself: they are in
  partitions of their own. A backup now and then (`flash_backup.py`), and before an update that changes the layout of the data. It is for a dead board, a file
  system that cannot be read any more and a change of layout. Choices of the assistant: a slot whose profile is another one gets none of the values of the backup;
  `deploy esp32` only when it is named.
- **2026-12-29, asked by the owner, for the ESP32: 4 MB for each of the two programs, 7.8 MB for the files** (`partitions_xiao_s3.csv`; the entry below said 3 and 9.8 MB). Room
  for pictures of the display kept in the program: 2.8 MB are free, a whole picture of 240 x 240 is 115 KB when it is not compressed. The files lose nothing: the 50 coffees and the app
  take about 0.8 MB.
- **2026-12-29, for the ESP32: 9.8 MB for the files, 3 MB for each of the two programs** (`partitions_xiao_s3.csv`; it was 3.3 and 6.25 MB). The program is 1.4 MB, the phone app kept in
  the files 2.8 MB (0.14 since R8, the same day; the room stays), and a curve for each of the 50 coffees comes beside. Changed before the first flash of a board: later, it would lose the files. The first format does not
  grow with the partition: `esp_littlefs_format()` of this core calls `lfs_format()`, which erases some four sectors of 4 KB and no more (read in the library, 2026-12-29), so about 0.2 s
  by calculation at 45 ms a sector, before the watchdog of the machine starts.
- **2026-12-29, for the ESP32: one curve per coffee, for each of the 50 lines of the journal** (asked by the owner; the R4 keeps its ring of 500 ms and the bridge its fast curves). No more slow
  and fast curves: one file per coffee, each value at its own period (`storage/CurveFile.h`), so a damaged file loses itself only. The screen shows the same points as on the R4.
  - *A start does not wait for the curve of the coffee before* (it was OPEN: D8 of `docs/architecture_esp32_fr.html`): it stays in the PSRAM and is written after. A power cut meanwhile loses that
    curve, not its line. The settings and the line are still written before the pump.
  - *The date of each coffee stays* (the fast curves of the bridge had it): in the header of its file, taken at the push. A coffee made before the network has given the date has none, even if it comes
    during it. The journal page shows it under the curve, for the bridge too, whose list of fast curves gave it but where nothing showed it.
  - *The sizes:* 12.3 KB for 90 s, more than the 7.5 KB first thought: a value takes two bytes where one would lose what the sensor gives (0.01 bar, 0.025 ml, 0.01 C). The whole coffee is kept,
    130 s, 17.8 KB: 50 of them are 1 MB of 9.8.
  - *Chosen while coding, easy to change:* three places in RAM; a curve refused five times by the flash is given up; an app may take all the room but 1.4 MB, kept for the machine even when it is still empty.
- **2026-12-29, decided by the owner, for the ESP32: the water level sensor is read by Trig / Echo or by I2C, and the machine finds which by itself** (`DistanceSearch.h`).
  - *Not a constant of the build nor a setting:* the mode is a resistor soldered on the module, and each mode has its connector. A value to set could contradict the wiring. The two connectors share no
    pin, so one mode is tried without disturbing the other.
  - *Speed is not the reason to have both:* the sound takes the same time. Trig / Echo costs the loop about 20 µs of pulse and two short interrupts; I2C two short transactions on the shared bus, every 2 s.
  - *What I2C brings:* an acknowledge, which tells an absent sensor at once, and no level of Echo to worry about (about 2.6 V calculated for 2.5 V needed).
    *What it costs:* one more device on the bus of the buttons, of the dimmer and of the pressure, which it can hold.
  - *Choices of the assistant:* 10 failures in a row before the search starts again (20 s: well over the 3 that make the level unknown, so a few bad echoes change nothing); an I2C sensor that answers
    with a distance out of range is found all the same, its answer proves the mode; the search never ends, for a sensor plugged later (on the R4 it still ends after 3 tries).
  - *Without a sensor* the bus carries an order that nothing acknowledges every 4 s. It counts in no fault and starts no recovery of `I2cPort`. The driver of the ESP-IDF resets its own peripheral
    at every tenth (read in its binary, 2026-12-29), so every 40 s: to look at on the board, by the lost windows of the pressure.
  - *The code* (asked: elegant): two transports with the same two functions, the I2C one shared with the R4, and a small selector above them.
  - *The pulse on Trig is 20 µs*, no longer 10: the RCWL-9610 datasheet V3.0 asks for more than 10.
- **2026-12-29, for the ESP32: a restart begins by the SSRs** (`xiao_s3/SsrPins.h`, `__wrap_esp_restart()`). They went off in a shutdown handler, and `esp_restart()` runs those from the last registered
  to the first: the check of a new firmware and the end of the Wi-Fi came before, with the heater as it was.
  - *Wrapped at the link and not a call in `platformRestart()`,* its only caller once the machine runs (read in the image, 2026-12-29; the core has another, before `setup()`): a library that
    restarts the board one day, from another task, passes there too.
  - *The three pins stop being outputs,* the pull-downs of the board hold the SSRs. The level alone would not be enough for a restart asked by another task: the loop runs on until the two
    CPUs are stopped, and would switch the heater on again. A crash keeps the level only: the other core is already stopped.
- **2026-12-29, for the ESP32: the loop wakes the I2C task out of a transaction that does not end** (`xiao_s3/BusWatch.h`). The driver of ESP-IDF 4.4.7 waits 1 s at least for an interrupt that
  does not come. The safeties were right (pump and heater off after 0.5 s without the buttons), but ONE lost interrupt then cost the coffee, and the start button for that half second.
  - *`xTaskAbortDelay()` and not a driver of our own,* nor a newer ESP-IDF, which would change the whole core (Espressif corrected this wait in April 2024, a few weeks after that version): the
    driver goes through its own timeout, reset of the peripheral included. If it did nothing, the machine would be as before.
  - *A trial line, `x bus`,* in the build that crashes on demand: it masks the interrupts of one transaction. The rescue counts in the `bus recoveries` of the line `d`.
- **2026-12-29, for the ESP32: the loop never waits for a file** (`xiao_s3/FileLock.h`). LittleFS has one mutex, waited for without a limit: a push of the start button during the removal of an app
  or the count of the free space waited for its end. The writes of a start stay before the pump (decided by the owner); only a line that finds the files in use is written after the coffee.
  - *The line stays in the copy in RAM of the journal,* which every reading uses already: its number, its curve and the weight follow as usual, and several lines late are one file. A list of
    lines apart would have needed its own order, numbers and retries.
  - *Tried once, no wait, not even some ms:* the case is rare, and a delay "just in case" would be on every one of them. The price: a power cut during that coffee loses the line of the one before.
  - *A flash that REFUSES is another case,* left as it was: the line is asked again at rest, and lost if a coffee starts first.
  - *`/status` counts the free space at rest only,* and gives the last count under a coffee: it is a walk through the whole file system.

## 14. Tried and dropped

- **Direct CAL (2026-12-05 to 2026-12-08, asked then removed by the user).** A turn over the result selected CAL without the
  settings mode; from 2026-12-06 the weight validated itself 5 s after the last turn. Removed: a turn over the result opens the
  profile screen.
- **A safety "no pump under 70 degrees"** (2026-11-21): the user did not ask for it. The pump never depends on the temperature.
- **Releasing the heater relay 500 ms at the pump start** (2026-11-21): made it worse.
- **Other safety limits.** (The setpoint of the coffee has limits since 2026-12-23, section 8; the rest holds.) The user does NOT want
  a cap of the setpoint nor an over-temperature cut-off beyond those listed in `CLAUDE.md`: `TEMPERATURE_MAX` is 150 because the steaming temperature (140-145 °C) is set by hand.
- **Merging `drawVolume` and `drawDuration`**: tried on a branch, deleted (did not fit the R3: 30792 B).
- **Measuring the inlet water temperature at power-up**: abandoned by the user.
- **`-fno-jump-tables`, `-ffunction-sections`, `-Wl,--gc-sections`**: no gain on the R3.
- **The phase table** (one row per phase): saved about 400 B, merged on 2026-11-17; the user found it harder to read at first.
- **Pump "steam assist"**: makes the temperature drop worse (measured 2026-11-26).
- **A refill of the boiler after the steam** (`BoilerRefill`, valve closed until the OPV sent the water back): replaced by the
  cooldown on 2026-12-04.
- **The PID of the boiler**: removed 2026-12-14.
- **A start that waits for the tared weight**: removed 2026-12-21.
- **`c sweep`, `c step`** of the pressure calibration: removed 2026-12-14.
- **An automatic opening of the valve at rest when the pressure rises** (2026-12-21, confirmed by the user): coded, then
  removed from master on purpose the same day; only the console command `o` was kept. Do not put it back unasked.
- **Branches.** `pid-tuning`: tuning firmware without the UI (serial CSV, `set <temperature>`, setpoint limited to 105 °C, heater
  cut above 110 °C); not rebased on `master` (the user cancelled it). `steam-flow-test`: a local measurement tool, never merged or
  pushed. Both, and `r3`, keep the layout before the monorepo.
