#!/usr/bin/env python3
"""Converts GaggiMate-format profiles (docs/profiles/*.json) into the constant tables of src/common/model/Profiles.h.

    python3 tools/profile_to_header.py docs/profiles/current_auto.json docs/profiles/adaptive.json docs/profiles/manual.json docs/profiles/time.json docs/profiles/bloom.json docs/profiles/flat.json docs/profiles/clean.json docs/profiles/descale.json > src/common/model/Profiles.h

One constant per file, named PROFILE_<ID> (the "id" of the JSON in capitals, or the name of the file without .json), then
PROFILE_LIST: the profiles the user chooses with the encoder, the coffees in alphabetical order of their short names, then the
utilities in the same order (the order of the command line does not matter). The machine leaves out of its menu those that need a sensor it does
not have (ShotProfile::requiredSensors()).
"slot" (not GaggiMate; 0..8, required for a profile of the list, unique) is the number of the profile in the data flash: the choice of
the user, the learned stop delay and the journal are kept under it. NEVER change the slot of a profile. That of a removed
one may be given to another, but not in the same firmware update as the removal (CLAUDE.md says why). current_auto has the slot 0.
"menu": true (not GaggiMate) marks a profile whose pre-infusion, wait and flow limit are those of the menu, as the AUTO one (makeMenuProfile()).
Every profile has its own stored values (model/Settings.h); those of its JSON are their defaults.
A flow of -1 (GaggiMate: "maintain flow") holds the flow through the puck (In - Out) that the phase before had at its end: only right after a
phase that regulates a pressure, which gives that measure its meaning (ShotProfile.h, HELD_FLOW). A pressure of -1 is refused.
The target type "resistance" (not GaggiMate either; no threshold in the JSON) ends a phase when the puck resists, as the "Auto" pre-infusion of
the menu (control/PuckResistance.h): only in a "preinfusion" phase whose pump runs. In a profile with "menu": true it makes "Auto" the
default of the setting, so it takes the place of "pumped": not both. The phase needs a "duration" over 0: the puck may never resist.
The pump target "constant-flow" (not GaggiMate either) holds the flow In - Out measured at the start of the phase (ShotProfile.h).
The "target" of a transition says what its "duration" is, as in GaggiMate: "time" (or no "target") seconds, "volumetric" g or ml arrived in
the cup, "pumped" ml pumped, both since the start of the phase. With a duration of 0 the ramp lasts up to the target of the phase of the same
kind, else (as with "time") as long as the phase (core/control/PhaseSetpoint.h). Another "target" is refused, and so is a ramp over the
water that starts from a setpoint of 0: the pump would give no water, so the ramp would never move (check_ramp_start()). For the same reason
a profile with "menu": true has none.
"utility": true (GaggiMate too) marks a programme that is not a coffee ("Clean"): the machine keeps nothing of it (no journal, nothing learned, no
result) and it has no settings, so no slot is needed. Its phases end on their time or on the water pumped, or wait for the start button (check_utility()).
"temperature": 0 in a utility: the boiler is not heated while it runs ("Descale"). Any other value, or none, is ignored, and so is that of a coffee.
"adjustable": true in a phase (not GaggiMate) lets the encoder change its pressure while it runs, for that extraction only: refused in a phase whose
pump does not regulate a pressure. Absent = false.
Standard library only. Keys that start with "_" are notes and are ignored, and so is the "temperature" of a phase (decided by the user
2026-12-06: the temperature is the setting of the machine). What the machine cannot do is refused with a message, not skipped: another
target type, an unknown transition, more phases or targets than model/ShotProfile.h holds, a duration that is not whole.
"""
import json
import math
import os
import re
import sys
import unicodedata

MAX_PHASES = 10
MAX_TARGETS = 3
MAX_SLOT = 8  # PROFILE_SLOTS - 1 of model/Settings.h: the 9 records of each zone of the data flash (storage/SettingsStore.h)
SHORT_NAME_MAX = 11  # the characters the profile screen shows (see ScreenController::selectProfile; its width is checked by test_text)

EMPTY_TARGET = "{ 0, 0, 0.0f }"
EMPTY_PHASE = ("    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { "
               + ", ".join([EMPTY_TARGET] * MAX_TARGETS) + " } }")


def ascii_text(text):
    folded = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode("ascii")
    return folded.replace("\\", "").replace('"', "'")


def number(value):
    return repr(float(value)) + "f"


def checked(value, where, what):
    """A number of the JSON: not null, not a text, not true"""
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise ValueError(f"{where}: {what} must be a number, not {json.dumps(value)}")
    return value


def holds_pressure(phase):
    return phase is not None and isinstance(phase["pump"], dict) and phase["pump"].get("target") == "pressure"


def convert_pump(pump, where, before):
    """before: the phase before this one, None for the first"""
    if not isinstance(pump, dict):
        level = checked(pump, where, "the pump level")
        if not 0 <= level <= 100 or level != int(level):
            raise ValueError(f"{where}: pump level {level} is not a whole number in 0..100")
        return f"{{ PROFILE_PUMP_LEVEL, {int(level)}, 0.0f, 0.0f }}"
    target = pump.get("target")
    flow, pressure = float(checked(pump.get("flow", 0), where, "the flow")), float(checked(pump.get("pressure", 0), where, "the pressure"))
    held = target == "flow" and flow == -1
    if held and not holds_pressure(before):
        raise ValueError(f"{where}: a flow of -1 holds the flow of the phase before, which must be a phase that regulates a pressure")
    if (flow < 0 and not held) or pressure < 0 or pressure > 11:
        raise ValueError(f"{where}: flow {flow} / pressure {pressure} out of range (pressure 0..11 bar: the safety stops the machine at 12)")
    if held:
        return f"{{ PROFILE_PUMP_HELD_FLOW, 0, 0.0f, {number(pressure)} }}"
    if target == "flow":
        return f"{{ PROFILE_PUMP_FLOW, 0, {number(flow)}, {number(pressure)} }}"
    if target == "constant-flow":
        return f"{{ PROFILE_PUMP_CONSTANT_FLOW, 0, {number(flow)}, {number(pressure)} }}"
    if target == "pressure":
        return f"{{ PROFILE_PUMP_PRESSURE, 0, {number(flow)}, {number(pressure)} }}"
    raise ValueError(f"{where}: the pump target '{target}' is not supported")


def pump_runs(phase):
    return isinstance(phase["pump"], dict) or phase["pump"] > 0


def check_resistance(phase, where, menu):
    """The firmware watches the puck in a pre-infusion whose pump runs, nowhere else"""
    if phase["phase"] != "preinfusion" or not pump_runs(phase):
        raise ValueError(f"{where}: the target 'resistance' is for a pre-infusion phase whose pump runs")
    if phase.get("duration", 0) == 0:
        raise ValueError(f"{where}: a phase that ends when the puck resists needs a longest duration (the puck may never resist)")
    if menu and any(t["type"] == "pumped" for t in phase["targets"]):
        raise ValueError(f"{where}: 'pumped' and 'resistance' are the two choices of one setting of the menu: keep one of them")


def convert_target(target, where):
    if target["type"] == "resistance":
        if target.get("operator", "gte") != "gte" or target.get("value", 0) != 0:
            raise ValueError(f"{where}: the target 'resistance' takes no operator and no value")
        return "{ PROFILE_TARGET_RESISTANCE, PROFILE_OP_GTE, 0.0f }"
    types = {"pumped": "PROFILE_TARGET_PUMPED", "volumetric": "PROFILE_TARGET_VOLUMETRIC",
             "pressure": "PROFILE_TARGET_PRESSURE", "flow": "PROFILE_TARGET_FLOW"}
    operators = {"gte": "PROFILE_OP_GTE", "lte": "PROFILE_OP_LTE"}
    if target["type"] not in types:
        raise ValueError(f"{where}: the target '{target['type']}' is not supported")
    if target["operator"] not in operators:
        raise ValueError(f"{where}: the operator '{target['operator']}' is not supported")
    return f"{{ {types[target['type']]}, {operators[target['operator']]}, {number(checked(target['value'], where, 'the value of a target'))} }}"


def check_adjustable(phase, where):
    """1 when the encoder may change the pressure of the phase"""
    adjustable = phase.get("adjustable", False)
    if not isinstance(adjustable, bool):
        raise ValueError(f"{where}: \"adjustable\" must be true or false, not {json.dumps(adjustable)}")
    if adjustable and not holds_pressure(phase):
        raise ValueError(f"{where}: \"adjustable\" is only for a phase that holds a pressure")
    return int(adjustable)


def convert_transition(transition, where, adjustable):
    types = {"instant": "PROFILE_TRANSITION_INSTANT", "linear": "PROFILE_TRANSITION_LINEAR", "ease-in": "PROFILE_TRANSITION_EASE_IN",
             "ease-out": "PROFILE_TRANSITION_EASE_OUT", "ease-in-out": "PROFILE_TRANSITION_EASE_IN_OUT"}
    ramps = {"time": "PROFILE_RAMP_TIME", "volumetric": "PROFILE_RAMP_CUP", "pumped": "PROFILE_RAMP_PUMPED"}
    kind, over = transition.get("type", "instant"), transition.get("target", "time")
    if kind not in types:
        raise ValueError(f"{where}: the transition '{kind}' is not supported")
    if over not in ramps:
        raise ValueError(f"{where}: a transition over '{over}' is not supported (time, volumetric or pumped)")
    duration = float(checked(transition.get("duration", 0), where, "the duration of the transition"))
    if duration < 0:
        raise ValueError(f"{where}: negative transition duration")
    if kind == "instant":
        duration, over = 0.0, "time"
    adaptive = 1 if transition.get("adaptive", False) else 0
    return f"{types[kind]}, {adaptive}, {ramps[over]}, {adjustable}, {number(duration)}"


def check_ramp_start(phases, index, menu=False):
    """A ramp that follows the water needs water to start: from a setpoint of 0 the pump stays off (or its trickle is taken for a lack of
    water) and the ramp never moves. Where the machine starts a ramp from (core/control/PhaseSetpoint.h): the last setpoint of the same
    kind, 0 without one; adaptive, the measure: no pressure before any pump has run, no flow right after a phase with the pump off. With the settings of the menu nobody knows: they may
    remove the phases before it, or turn its pump into a flow (makeMenuProfile())"""
    phase, before = phases[index], phases[:index]
    transition, pump = phase.get("transition", {}), phase["pump"]
    kind = pump.get("target") if isinstance(pump, dict) and pump.get("flow") != -1 else None
    over = transition.get("target", "time")
    if transition.get("type", "instant") == "instant" or over == "time":
        return
    if transition.get("duration", 0) == 0 and not any(t["type"] == over for t in phase.get("targets", [])):
        return  # nothing says how much water: it follows the time
    if menu:
        raise ValueError(f"phase {index} ({phase.get('name')}): no ramp over the water in a profile with \"menu\": true, its settings may leave "
                         "it without water to start")
    if kind not in ("pressure", "flow"):
        return  # a pump without a setpoint has no ramp
    if transition.get("adaptive", False):
        starts = any(pump_runs(p) for p in (before if kind == "pressure" else before[-1:]))
    else:
        same = ("pressure",) if kind == "pressure" else ("flow", "constant-flow")
        starts = any(isinstance(p["pump"], dict) and p["pump"].get("target") in same for p in before)
    if not starts:
        raise ValueError(f"phase {index} ({phase.get('name')}): a ramp over the water that starts from 0 would never move, the pump gives no "
                         "water: put a phase whose pump runs before it and make it \"adaptive\", or make it a ramp over the time")


def convert_phase(phase, index, before, menu=False):
    where = f"phase {index} ({phase.get('name')})"
    kinds = {"preinfusion": "PROFILE_KIND_PREINFUSION", "brew": "PROFILE_KIND_BREW"}
    targets = phase.get("targets", [])
    if len(targets) > MAX_TARGETS:
        raise ValueError(f"{where}: {len(targets)} targets, PROFILE_MAX_TARGETS is {MAX_TARGETS}")
    duration = checked(phase.get("duration", 0), where, "the duration")
    if duration != int(duration) or duration < 0 or duration > 600:
        raise ValueError(f"{where}: the duration must be a whole number of seconds (0..600)")
    if phase["valve"] is None:
        raise ValueError(f"{where}: the valve must be 1 (open) or 0 (closed)")
    if any(t["type"] == "resistance" for t in targets):
        check_resistance(phase, where, menu)
    converted = [convert_target(t, where) for t in targets]
    converted += [EMPTY_TARGET] * (MAX_TARGETS - len(converted))
    return (f'    {{ "{ascii_text(phase["name"])}", {kinds[phase["phase"]]}, {1 if phase["valve"] else 0}, {int(duration)}, '
            f'{convert_transition(phase.get("transition", {}), where, check_adjustable(phase, where))}, '
            f'{convert_pump(phase["pump"], where, before)}, {len(targets)}, {{ {", ".join(converted)} }} }}')


def check_utility(profile, path):
    """A phase of a utility ends on its duration, or if its pump runs on the water "pumped", the duration being then the safety. With the pump off and a
    duration of 0 it waits for the start button: not the last one, nothing would follow. Nothing is counted in a cup"""
    if profile.get("menu", False):
        raise ValueError(f"{path}: a utility has no settings: \"menu\" must be false")
    for index, phase in enumerate(profile["phases"]):
        where = f"{path}: phase {index} ({phase.get('name')})"
        if phase.get("duration", 0) == 0 and (pump_runs(phase) or index + 1 == len(profile["phases"])):
            raise ValueError(f"{where}: a phase of a utility has a duration, but one with the pump off that waits for the start button before another phase")
        if any(t["type"] != "pumped" or not pump_runs(phase) for t in phase.get("targets", [])):
            raise ValueError(f"{where}: the only target of a utility is 'pumped', in a phase whose pump runs")


def profile_id(profile, path):
    ident = profile.get("id") or os.path.splitext(os.path.basename(path))[0]
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", ident):
        raise ValueError(f"{path}: the id '{ident}' must be letters, digits and _")
    return ident


def short_name(profile, path):
    name = ascii_text(profile.get("shortName") or profile["label"])
    if not 1 <= len(name) <= SHORT_NAME_MAX:
        raise ValueError(f"{path}: the short name '{name}' must have 1 to {SHORT_NAME_MAX} letters (add a \"shortName\")")
    if not re.fullmatch(r"[A-Za-z0-9 /]+", name):
        raise ValueError(f"{path}: the short name '{name}' may only have letters, digits, spaces and / (the font of the screen)")
    return name


def convert_profile(path):
    with open(path, encoding="utf-8") as handle:
        profile = json.load(handle)
    phases = profile["phases"]
    if not 1 <= len(phases) <= MAX_PHASES:
        raise ValueError(f"{path}: {len(phases)} phases, PROFILE_MAX_PHASES is {MAX_PHASES}")
    menu = 1 if profile.get("menu", False) else 0
    rows = [convert_phase(phase, i, phases[i - 1] if i > 0 else None, menu) for i, phase in enumerate(phases)]
    for i in range(len(phases)):
        check_ramp_start(phases, i, menu)
    rows += [EMPTY_PHASE] * (MAX_PHASES - len(phases))
    ident = profile_id(profile, path)
    name = "PROFILE_" + ident.upper()
    utility = int(bool(profile.get("utility", False)))
    if utility:
        check_utility(profile, path)
    temperature = profile.get("temperature")
    unheated = int(utility and isinstance(temperature, (int, float)) and not isinstance(temperature, bool) and temperature == 0)
    slot = profile.get("slot")
    if slot is None and utility:
        slot = 0
    if not isinstance(slot, int) or isinstance(slot, bool) or not 0 <= slot <= MAX_SLOT:
        raise ValueError(f"{path}: a \"slot\" from 0 to {MAX_SLOT} is needed (its number in the data flash)")
    text = (f"// {path}\nstatic const ShotProfile {name} = {{\n"
            f"  \"{ident}\", \"{ascii_text(profile['label'])}\", \"{short_name(profile, path)}\", {menu}, {utility}, {unheated}, {slot}, {len(phases)}, {{\n"
            + ",\n".join(rows) + "\n  }\n};\n")
    return name, ident, utility, text, menu, slot, short_name(profile, path)


def convert_file(path):
    """A JSON that has not the shape of a profile (a text where a list is expected...) is refused with a message too"""
    try:
        return convert_profile(path)
    except (AttributeError, TypeError) as error:
        raise ValueError(f"{path}: not the shape of a profile ({error})")


def main(paths):
    if not paths:
        sys.exit(__doc__)
    converted = [convert_file(p) for p in paths]
    coffees = [c for c in converted if not c[2]]
    auto = [c for c in coffees if c[1] == "current_auto"]
    if not auto or not auto[0][4] or auto[0][5] != 0:
        raise ValueError("current_auto must be in the list, with \"menu\": true and \"slot\": 0 (the AUTO profile of the menu)")
    slots = [c[5] for c in coffees]
    if len(set(slots)) != len(slots):
        raise ValueError(f"two profiles have the same slot: {slots}")
    sys.stdout.write("// GENERATED by tools/profile_to_header.py from docs/profiles/*.json: do not edit by hand.\n"
                     "// Run it again after a change of a profile (the command is in the header of the script).\n\n"
                     "#pragma once\n#include \"ShotProfile.h\"\n\n")
    sys.stdout.write("\n".join(c[3] for c in converted))
    listed = sorted(converted, key=lambda c: (c[2], c[6].casefold()))  # the utilities last
    sys.stdout.write("\n// The profiles chosen with the encoder at rest, in alphabetical order of their short names, the utilities after the coffees\n"
                     "static const ShotProfile *const PROFILE_LIST[] = { "
                     + ", ".join("&" + c[0] for c in listed) + " };\n")


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (ValueError, KeyError) as error:
        sys.exit(f"profile_to_header.py: {error}")
