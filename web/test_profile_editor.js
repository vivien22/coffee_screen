// Checks the profile editor of the journal page (the tab Profiles of journal_viewer.html) against the files it is made for:
//   - every JSON of machine/docs/profiles is read and written back as it was, letter for letter, without an error nor a warning;
//   - what the editor refuses is what machine/tools/profile_to_header.py refuses, on one profile changed in many ways.
//
//   node web/test_profile_editor.js        (PYTHON=<python 3> if python3 does not run; tools/check.sh runs it)
"use strict";
const fs = require("fs"), os = require("os"), path = require("path"), { spawnSync } = require("child_process");
const root = path.join(__dirname, ".."), folder = path.join(root, "machine/docs/profiles");
const lines = (file) => fs.readFileSync(file, "utf8").replace(/\r\n/g, "\n");   // git writes CRLF on Windows

// The part of the page that has no page in it
const code = /\/\/ ==== PROFILE LOGIC[^]*\/\/ ==== END OF PROFILE LOGIC/.exec(lines(path.join(__dirname, "journal_viewer.html")))[0];
const { readProfile, profileText, checkProfile, nextSlot, profileTimeline, phaseEnd, rampWords, profileGaps, machineProblems } =
  new Function(code + "\nreturn { readProfile, profileText, checkProfile, nextSlot, profileTimeline, phaseEnd, rampWords, profileGaps, machineProblems };")();

let fails = 0;
const check = (good, what) => { if (!good) { fails++; console.log("FAIL " + what); } };
const resists = (p, more) => { p.phases[0].targets = [{ type: "resistance", ...more }]; };   // "Puck resists (Auto)"
const waterRamp = (p, target, more) => { Object.assign(p.phases[1], { pump: { target: "pressure", pressure: 9 }, transition: { type: "linear", target, duration: 10, adaptive: true, ...more } }); };
const words = (problems) => problems.map((q) => `${q.at}: ${q.text}`).join("; ");

// ---- the files of the repository
const files = fs.readdirSync(folder).filter((f) => f.endsWith(".json"));
const known = files.map((f) => { const { id, slot, label, utility } = JSON.parse(lines(path.join(folder, f))); return { id, slot, name: label, utility }; });
check(files.length > 0, "no JSON in " + folder);
for (const f of files) {
  const text = lines(path.join(folder, f)), { profile, style } = readProfile(text, f), problems = checkProfile(profile, known);
  check(profileText(profile, style) === text, f + " is not written back as it was");
  check(!problems.length, `${f}: ${words(problems)}`);
  check(profile.id + ".json" === f, f + " has not the name of its id");
  check(profileTimeline(profile).every((s) => s.to > s.from && s.points.every(([t, v]) => Number.isFinite(t) && Number.isFinite(v))), f + ": its chart");
}
const highest = Math.max(...known.filter((k) => !k.utility).map((k) => k.slot));
check(nextSlot(known) === (highest < 8 ? highest + 1 : null) && nextSlot([]) === null, "the next slot");
check(nextSlot([{ slot: 0 }, { slot: 3 }]) === 4 && nextSlot([{ slot: 0 }, { slot: 8 }]) === null, "the next slot: never a hole, nor one after the last");

// With a machine that keeps its profiles itself, the slot of a removed one may be given again (decided by the owner 2026-12-28)
check(nextSlot([{ slot: 0 }, { slot: 1 }, { slot: 3 }], true) === 2 && nextSlot([{ slot: 0 }, { utility: true }], true) === 1, "the next slot of such a machine: the lowest free");
check(nextSlot(Array.from({ length: 9 }, (_, slot) => ({ slot })), true) === null, "the next slot of such a machine: none left");

// ---- what a file of another machine lacks: nothing for ours, and once completed there is no error left
for (const f of files) {
  const gaps = profileGaps(readProfile(lines(path.join(folder, f)), f).profile, known);
  check(!gaps.length, `${f}: ${words(gaps)}`);
}
{
  const foreign = () => ({ label: "9 bar, prélevé à froid", phases: [{ name: "a", phase: "brew", valve: 1, duration: 30, pump: 100, targets: [{ type: "volumetric", value: 36 }, { type: "pressure", operator: "lte", value: 3 }] }] });
  const p = foreign(), gaps = profileGaps(p, known);
  check(JSON.stringify(p) === JSON.stringify(foreign()), "the gaps: the profile was changed");
  check(gaps.map((g) => `${g.at}=${g.value}`).join() === `id=p_9_bar_preleve_a_froid,shortName=9 bar prele,slot=${nextSlot(known, true)},phases.0.targets.0.operator=gte`, "the gaps: " + gaps.map((g) => `${g.at}=${g.value}`).join());
  Object.assign(p, Object.fromEntries(gaps.slice(0, 3).map((g) => [g.at, g.value])));
  p.phases[0].targets[0].operator = gaps[3].value;
  check(!checkProfile(p, known).some((q) => !q.warn) && !profileGaps(p, known).length, "the gaps, completed: " + words(checkProfile(p, known)));
  check(profileGaps({ ...foreign(), id: "flat" }, known).find((g) => g.at === "slot").value === known.find((k) => k.id === "flat").slot, "the gaps: the slot of a profile that is there");
}

{
  // an id has 31 characters at most in the machine, and "resistance" needs no operator
  const phases = [{ name: "a", phase: "preinfusion", valve: 1, duration: 30, pump: 100, targets: [{ type: "resistance" }] }];
  const id = (p) => (profileGaps(p, known).find((g) => g.at === "id") || {}).value;
  check(id({ label: "A very long name that goes on and on and on", phases }) === "a_very_long_name_that_goes_on_a", "a long id: " + id({ label: "A very long name that goes on and on and on", phases }));
  check(id({ label: "x".repeat(30) + " y", phases }) === "x".repeat(30) && id({ id: "z".repeat(31), label: "z", phases }) === undefined && id({ id: "z".repeat(32), label: "z", phases }) === "z", "a long id, its end");
  check(!profileGaps({ id: "a", label: "a", slot: 7, phases }, known).length, "resistance without an operator: " + words(profileGaps({ id: "a", label: "a", slot: 7, phases }, known)));
  // with the settings of the menu, something must be left once the pre-infusion is off
  check(machineProblems({ menu: true, phases }).length === 1 && !machineProblems({ phases }).length && !machineProblems({ menu: true, phases: [...phases, { phase: "brew" }] }).length, "menu without a brew phase");
  for (const f of files) check(!machineProblems(readProfile(lines(path.join(folder, f)), f).profile).length, f + ": the machine");
}

// ---- the slot of another file read is an error, another slot than the one of its own file a warning (the converter sees one file only)
{
  const flat = JSON.parse(lines(path.join(folder, "flat.json"))), slot = (p, others = known) => checkProfile(p, others).filter((q) => q.at === "slot").map((q) => q.warn).join();
  check(slot({ ...flat, id: "other" }) === "false", "the slot of another file is taken");
  check(slot({ ...flat, slot: 8 }, known.filter((k) => k.id === "flat")) === "true", "no warning for a slot that changed");
}

// ---- a held flow has no line in the chart: nothing at -1, only its pressure limit
const adaptive = profileTimeline(JSON.parse(lines(path.join(folder, "adaptive.json"))));
check(adaptive[4].mode === "held-flow" && adaptive[4].points.length === 0 && adaptive[4].limitOf === "pressure" && adaptive[4].limit === 9, "the chart of a held flow");

// ---- "the puck resists": written back as it was read, in words without a value, an end that may come earlier
{
  const p = JSON.parse(lines(path.join(folder, "adaptive.json")));
  p.phases[1].targets = [{ type: "resistance" }];
  const text = profileText(p, { inline: true, inlineTargets: true }), read = readProfile(text, "adaptive.json");
  check(text.includes('"targets": [ { "type": "resistance" } ]') && profileText(read.profile, read.style) === text, "the puck resists: not written back as it was");
  check(!checkProfile(read.profile, known).length, "the puck resists: " + words(checkProfile(read.profile, known)));
  check(phaseEnd(p.phases[1]) === "ends at 15 s, or when the puck resists" && profileTimeline(p)[1].early, "the puck resists: " + phaseEnd(p.phases[1]));
}

// ---- a ramp over the water: no warning, its words, drawn over the whole phase; "target" written back only if the file had it
{
  const p = JSON.parse(lines(path.join(folder, "adaptive.json"))), ramp = p.phases[2], style = { inline: true, inlineTargets: true };
  const trial = (target, duration) => {
    ramp.transition = { type: "linear", ...(target && { target }), duration, adaptive: true };
    const text = profileText(p, style), read = readProfile(text, "adaptive.json").profile, step = profileTimeline(read)[2];
    check(profileText(read, style) === text && text.includes('"target": "volumetric", "duration"') === (target === "volumetric"), `a ramp over ${target}: not written back as it was`);
    return { words: rampWords(ramp), problems: words(checkProfile(read, known)), water: step.water, end: step.points.find(([, v]) => v === 9)[0] - step.from };
  };
  const same = (got, want) => check(JSON.stringify(got) === JSON.stringify(want), `a ramp over the water: ${JSON.stringify(got)}, not ${JSON.stringify(want)}`);
  same(trial("volumetric", 10), { words: "ramp over 10 g", problems: "", water: true, end: 6 });
  same(trial("pumped", 12), { words: "ramp over 12 ml", problems: "", water: true, end: 6 });
  same(trial("volumetric", 0), { words: "ramp up to the end of the phase", problems: "", water: true, end: 6 });
  same(trial("time", 3), { words: "ramp over 3 s", problems: "", water: false, end: 3 });
  same(trial("", 3), { words: "ramp over 3 s", problems: "", water: false, end: 3 });
  same(trial("time", 0), { words: "ramp over 6 s", problems: "", water: false, end: 6 });
  const none = trial("pumped", 0);   // no water pumped to reach: the time of the phase, told
  check(none.words === "ramp over 6 s" && !none.water && none.problems.includes("follows the time"), "a ramp over nothing: " + JSON.stringify(none));
}

// ---- a duration out of the limits is drawn at the limit: the chart has a time mark every so many seconds, without end for 1e999
for (const duration of [601, 1e12, Infinity]) {
  const [step] = profileTimeline({ phases: [{ duration, pump: 100 }] });
  check(step.to === 600, `a duration of ${duration} drawn until ${step.to} s`);
}

// ---- a condition without a known type is an error, and still has words: a throw would leave the text of the file before in the form
for (const type of [undefined, null, 5, "constructor"]) {
  let words = "";
  try { words = phaseEnd({ duration: 0, targets: [{ type, operator: "gte", value: 3 }] }); } catch (e) { words = e.message; }
  check(words === `ends at ${type} ≥ 3 `, `a condition of the type ${type}: ${words}`);
}

// ---- only "Flat" lets the encoder set its pressure (decided by the user 2026-12-26), in the phase that holds it
{
  const adjustable = files.flatMap((f) => JSON.parse(lines(path.join(folder, f))).phases.map((phase, i) => (phase.adjustable ? f + " " + i : ""))).filter(Boolean);
  check(adjustable.join() === "flat.json 2", "the phases whose pressure is set with the encoder: " + adjustable);
}

// ---- one profile changed in many ways: does the converter take it?
const base = () => ({ id: "trial", slot: 8, label: "Trial", type: "pro", utility: false, phases: [
  { name: "Fill", phase: "preinfusion", valve: 1, duration: 8, transition: { type: "linear", duration: 2, adaptive: true }, pump: { target: "flow", pressure: 3, flow: 2 }, targets: [{ type: "pressure", operator: "gte", value: 2 }] },
  { name: "Main", phase: "brew", valve: 1, duration: 40, pump: 100, targets: [{ type: "volumetric", operator: "gte", value: 40 }] }] });
// A pressure, then the flow it ended with ("flow": -1)
const holdThenFlow = (p) => { p.phases[0].pump = { target: "pressure", pressure: 9, flow: 0 }; p.phases[1].pump = { target: "flow", pressure: 9, flow: -1 }; };
// A programme that is not a coffee runs on time alone
const utility = (p) => { p.utility = true; p.phases.forEach((phase) => { delete phase.targets; }); };
const TAKEN = {
  "as it is": () => {},
  "at the limits": (p) => { p.phases[0].duration = 600; p.phases[0].pump.pressure = 11; p.phases[1].duration = 0; p.label = "Abc 45678/1"; },
  "accents": (p) => { p.label = "Pré-infusé"; p.shortName = "Pré infusé"; },
  "ten phases": (p) => { while (p.phases.length < 10) p.phases.push(base().phases[1]); },
  "three conditions": (p) => { p.phases[1].targets.push({ type: "flow", operator: "lte", value: 0.5 }, { type: "pumped", operator: "gte", value: 90 }); },
  "constant flow": (p) => { p.phases[1].pump = { target: "constant-flow", flow: 0, pressure: 0 }; },
  "flow held after a pressure (GaggiMate: -1)": holdThenFlow,
  "flow held without a limit": (p) => { holdThenFlow(p); delete p.phases[1].pump.pressure; },
  "the puck resists": (p) => resists(p),
  "the puck resists, operator and value of nothing": (p) => resists(p, { operator: "gte", value: 0 }),
  "the puck resists or a pressure": (p) => { p.phases[0].targets.push({ type: "resistance" }); },
  "the puck resists or a volume pumped": (p) => { resists(p); p.phases[0].targets.push({ type: "pumped", operator: "gte", value: 30 }); },
  "the puck resists, settings of the menu": (p) => { resists(p); p.menu = true; },
  "a pressure set with the encoder": (p) => { p.phases[0].pump = { target: "pressure", pressure: 9 }; p.phases[0].adjustable = true; },
  "a pressure not set with the encoder": (p) => { p.phases[0].pump = { target: "pressure", pressure: 9 }; p.phases[0].adjustable = false; },
  "a flow not set with the encoder": (p) => { p.phases[0].adjustable = false; },
  "a pressure set with the encoder, settings of the menu": (p) => { p.phases[1].pump = { target: "pressure", pressure: 9 }; p.phases[1].adjustable = true; p.menu = true; },
  "no limit given": (p) => { p.phases[0].pump = { target: "flow", flow: 2 }; delete p.phases[0].duration; delete p.phases[0].transition; },
  "a pump at 0": (p) => { p.phases[0].pump = 0; },
  "utility that waits for the start button": (p) => { utility(p); p.phases[0].pump = 0; p.phases[0].duration = 0; },
  "utility that waits, no duration given": (p) => { utility(p); p.phases[0].pump = 0; delete p.phases[0].duration; },
  "utility that pumps a volume": (p) => { utility(p); p.phases[1].targets = [{ type: "pumped", operator: "gte", value: 300 }]; },
  "utility without heat": (p) => { utility(p); p.temperature = 0; },
  "utility without a slot": (p) => { utility(p); delete p.slot; },
  "ramp over the weight": (p) => waterRamp(p, "volumetric"),
  "ramp over the water pumped": (p) => waterRamp(p, "pumped"),
  "ramp over the weight, up to the volume": (p) => waterRamp(p, "volumetric", { duration: 0 }),
  "ramp over the water pumped, nothing to reach": (p) => waterRamp(p, "pumped", { duration: 0 }),
  "ramp over the weight, no duration given": (p) => waterRamp(p, "volumetric", { duration: undefined }),
  "ramp over the weight from the last pressure": (p) => { p.phases[0].pump = { target: "pressure", pressure: 3 }; waterRamp(p, "volumetric", { adaptive: false }); },
  "ramp of a flow over the weight from the last flow": (p) => { waterRamp(p, "volumetric", { adaptive: false }); p.phases[1].pump = { target: "flow", flow: 3 }; },
  "ramp over the weight after a wait": (p) => { p.phases.splice(1, 0, { name: "Wait", phase: "preinfusion", valve: 1, duration: 5, pump: 0 }); Object.assign(p.phases[2], { pump: { target: "pressure", pressure: 9 }, transition: { type: "linear", target: "volumetric", duration: 10, adaptive: true } }); },
  "ramp over the water of a pump that has none": (p) => { p.phases[0].transition.target = "volumetric"; p.phases[0].pump = 50; },
  "ramp over the weight, but at once": (p) => { Object.assign(p.phases[0].transition, { type: "instant", target: "volumetric" }); },
  "ramp over the time, settings of the menu": (p) => { waterRamp(p, "time"); p.menu = true; },
  "first ramp over the weight, nothing to reach": (p) => { Object.assign(p.phases[0].transition, { target: "volumetric", duration: 0 }); },
  "keys of others": (p) => { p.phases[0].transition.target = "time"; p.dose = 18; p._note = "mine"; }
};
const REFUSED = {
  "no phase": (p) => { p.phases = []; },
  "utility that ends on a condition": (p) => { utility(p); p.phases[0].targets = [{ type: "pressure", operator: "gte", value: 2 }]; },
  "utility with a phase without end": (p) => { utility(p); p.phases[1].duration = 0; },
  "utility that waits at its end": (p) => { utility(p); p.phases[1].pump = 0; p.phases[1].duration = 0; },
  "utility that pumps a volume without a duration": (p) => { utility(p); p.phases[0].targets = [{ type: "pumped", operator: "gte", value: 300 }]; p.phases[0].duration = 0; },
  "utility with a volume and the pump off": (p) => { utility(p); p.phases[0].pump = 0; p.phases[0].targets = [{ type: "pumped", operator: "gte", value: 300 }]; },
  "utility with the settings of the menu": (p) => { utility(p); p.menu = true; },
  "eleven phases": (p) => { while (p.phases.length < 11) p.phases.push(base().phases[1]); },
  "four conditions": (p) => { for (let i = 0; i < 3; i++) p.phases[1].targets.push({ type: "flow", operator: "lte", value: 0.5 }); },
  "slot 9": (p) => { p.slot = 9; },
  "slot -1": (p) => { p.slot = -1; },
  "no slot": (p) => { delete p.slot; },
  "slot of current_auto": (p) => { p.slot = 0; },
  "id with a dash": (p) => { p.id = "tri-al"; },
  "id with a digit first": (p) => { p.id = "9bar"; },
  "no label": (p) => { delete p.label; },
  "long name": (p) => { p.label = "Twelve chars"; },
  "a dash in the short name": (p) => { p.shortName = "Tri-al"; },
  "a phase without a name": (p) => { delete p.phases[0].name; },
  "unknown kind": (p) => { p.phases[0].phase = "decline"; },
  "no valve": (p) => { delete p.phases[0].valve; },
  "half a second": (p) => { p.phases[0].duration = 7.5; },
  "601 s": (p) => { p.phases[0].duration = 601; },
  "negative duration": (p) => { p.phases[0].duration = -1; },
  "no pump": (p) => { delete p.phases[0].pump; },
  "pump at true": (p) => { p.phases[1].pump = true; },
  "pump as a text": (p) => { p.phases[1].pump = "50"; },
  "an emptied limit": (p) => { p.phases[0].pump.pressure = null; },
  "a flow as a text": (p) => { p.phases[0].pump.flow = "2"; },
  "an emptied duration": (p) => { p.phases[0].duration = null; },
  "an emptied ramp": (p) => { p.phases[0].transition.duration = null; },
  "an emptied value": (p) => { p.phases[1].targets[0].value = null; },
  "an emptied valve": (p) => { p.phases[0].valve = null; },
  "slot true": (p) => { p.slot = true; },
  "pump at 101 %": (p) => { p.phases[1].pump = 101; },
  "pump at 50.5 %": (p) => { p.phases[1].pump = 50.5; },
  "pump on a power": (p) => { p.phases[0].pump.target = "power"; },
  "11.1 bar": (p) => { p.phases[0].pump.pressure = 11.1; },
  "flow held in the first phase": (p) => { p.phases[0].pump.flow = -1; },
  "flow held after a flow": (p) => { p.phases[1].pump = { target: "flow", pressure: 9, flow: -1 }; },
  "flow held after a level": (p) => { p.phases[0].pump = 50; p.phases[1].pump = { target: "flow", pressure: 9, flow: -1 }; },
  "flow held after a constant flow": (p) => { p.phases[0].pump = { target: "constant-flow" }; p.phases[1].pump = { target: "flow", flow: -1 }; },
  "flow held after a held flow": (p) => { holdThenFlow(p); p.phases.push(structuredClone(p.phases[1])); },
  "flow -2": (p) => { holdThenFlow(p); p.phases[1].pump.flow = -2; },
  "flow -1 as a limit": (p) => { holdThenFlow(p); p.phases[1].pump.target = "pressure"; },
  "constant flow -1": (p) => { holdThenFlow(p); p.phases[1].pump.target = "constant-flow"; },
  "pressure -1 (GaggiMate: held)": (p) => { holdThenFlow(p); p.phases[1].pump = { target: "pressure", pressure: -1, flow: 0 }; },
  "a flow set with the encoder": (p) => { p.phases[0].adjustable = true; },
  "a power set with the encoder": (p) => { p.phases[1].adjustable = true; },
  "a constant flow set with the encoder": (p) => { p.phases[1].pump = { target: "constant-flow" }; p.phases[1].adjustable = true; },
  "a held flow set with the encoder": (p) => { holdThenFlow(p); p.phases[1].adjustable = true; },
  "adjustable as a number": (p) => { holdThenFlow(p); p.phases[0].adjustable = 1; },
  "adjustable as a text": (p) => { holdThenFlow(p); p.phases[0].adjustable = "true"; },
  "adjustable emptied": (p) => { holdThenFlow(p); p.phases[0].adjustable = null; },
  "held-flow as a target": (p) => { holdThenFlow(p); p.phases[1].pump = { target: "held-flow", pressure: 9 }; },
  "the puck resists in the extraction": (p) => { p.phases[1].targets.push({ type: "resistance" }); },
  "the puck resists, without a longest duration": (p) => { resists(p); p.phases[0].duration = 0; },
  "the puck resists, no duration given": (p) => { resists(p); delete p.phases[0].duration; },
  "the puck resists or a pressure, without a longest duration": (p) => { p.phases[0].targets.push({ type: "resistance" }); p.phases[0].duration = 0; },
  "the puck resists, settings of the menu, without a longest duration": (p) => { resists(p); p.menu = true; p.phases[0].duration = 0; },
  "the puck resists, pump off": (p) => { resists(p); p.phases[0].pump = 0; },
  "the puck resists at a value": (p) => resists(p, { operator: "gte", value: 2 }),
  "the puck resists, an emptied value": (p) => resists(p, { value: null }),
  "the puck resists at most": (p) => resists(p, { operator: "lte" }),
  "the puck resists or a volume, settings of the menu": (p) => { resists(p); p.phases[0].targets.push({ type: "pumped", operator: "gte", value: 30 }); p.menu = true; },
  "unknown ramp": (p) => { p.phases[0].transition.type = "cubic"; },
  "ramp over the weight, settings of the menu": (p) => { waterRamp(p, "volumetric"); p.menu = true; },
  "ramp over the weight of a power, settings of the menu": (p) => { p.phases[1].transition = { type: "linear", target: "volumetric", duration: 10 }; p.menu = true; },
  "ramp over the pressure": (p) => { p.phases[0].transition.target = "pressure"; },
  "ramp over null": (p) => { p.phases[0].transition.target = null; },
  "ramp over a list": (p) => { p.phases[0].transition.target = ["time"]; },
  "ramp over something else, at once": (p) => { Object.assign(p.phases[0].transition, { type: "instant", target: "weight" }); },
  "ramp over the weight, negative": (p) => waterRamp(p, "volumetric", { duration: -1 }),
  "ramp over the weight, emptied": (p) => waterRamp(p, "volumetric", { duration: null }),
  "ramp over the weight in the first phase": (p) => { p.phases[0].transition.target = "volumetric"; },
  "ramp over the water pumped in the first phase, up to its condition": (p) => { Object.assign(p.phases[0].transition, { target: "pumped", duration: 0 }); p.phases[0].targets.push({ type: "pumped", operator: "gte", value: 30 }); },
  "ramp of a pressure over the weight, never a pressure before": (p) => waterRamp(p, "volumetric", { adaptive: false }),
  "ramp of a flow over the weight, never a flow before": (p) => { p.phases[0].pump = 50; waterRamp(p, "volumetric", { adaptive: false }); p.phases[1].pump = { target: "flow", flow: 3 }; },
  "ramp of a flow over the weight, measured after a pump off": (p) => { p.phases[0].pump = 0; waterRamp(p, "volumetric"); p.phases[1].pump = { target: "flow", flow: 3 }; },
  "negative ramp": (p) => { p.phases[0].transition.duration = -2; },
  "condition on the ratio": (p) => { p.phases[1].targets[0].type = "ratio"; },
  "unknown operator": (p) => { p.phases[1].targets[0].operator = "eq"; },
  "condition without a value": (p) => { delete p.phases[1].targets[0].value; }
};
const cases = [...Object.entries(TAKEN).map(([name, change]) => ({ name, change, taken: true })), ...Object.entries(REFUSED).map(([name, change]) => ({ name, change, taken: false }))];
for (const c of cases) {
  const p = base();
  c.change(p);
  const read = readProfile(JSON.stringify(p), "trial.json"), problems = checkProfile(read.profile).filter((q) => !q.warn);
  c.text = JSON.stringify(p);   // what the converter is given: the profile itself, not what the editor would write
  check(c.taken ? !problems.length : problems.length > 0, `${c.name}: ${c.taken ? "refused by the editor, " + words(problems) : "taken by the editor"}`);
}

// ---- the same ones given to the converter, all in one run of Python. A refusal is a message (ValueError, KeyError), never a crash
const DRIVER = `
import contextlib, io, json, os, sys
sys.path.insert(0, sys.argv[1])
sys.dont_write_bytecode = True
import profile_to_header as converter
answers = []
for text in json.load(open(sys.argv[3], encoding="utf-8")):
    trial = os.path.join(os.path.dirname(sys.argv[3]), "trial.json")
    with open(trial, "w", encoding="utf-8") as file:
        file.write(text)
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            converter.main([sys.argv[2], trial])
        answers.append("")
    except (ValueError, KeyError) as error:
        answers.append(type(error).__name__ + ": " + str(error))
    except Exception as error:
        answers.append("CRASH " + type(error).__name__ + ": " + str(error))
print(json.dumps(answers))
`;
const python = process.env.PYTHON || "python3";
if (spawnSync(python, ["-c", "import sys"]).status !== 0) {
  console.log("skip the converter: no " + python + ", the refusals of the editor are not compared with it");
} else {
  const temp = fs.mkdtempSync(path.join(os.tmpdir(), "profile_editor_")), list = path.join(temp, "cases.json");
  fs.writeFileSync(list, JSON.stringify(cases.map((c) => c.text)));
  const run = spawnSync(python, ["-c", DRIVER, path.join(root, "machine/tools"), path.join(folder, "current_auto.json"), list], { encoding: "utf8" });
  fs.rmSync(temp, { recursive: true });
  if (run.status !== 0) check(false, "the converter did not run: " + run.stderr);
  else JSON.parse(run.stdout).forEach((refusal, i) => check(cases[i].taken === !refusal && !refusal.startsWith("CRASH"), `${cases[i].name}: ${refusal || "taken"} by the converter`));
}
if (!fails) console.log(`ALL OK (${files.length} files, ${cases.length} profiles)`);
process.exit(fails ? 1 : 0);
