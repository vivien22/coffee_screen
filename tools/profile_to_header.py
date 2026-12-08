#!/usr/bin/env python3
"""Converts GaggiMate-format profiles (docs/profiles/*.json) into the constant tables of src/coffee/Profiles.h.

    python3 tools/profile_to_header.py docs/profiles/current_auto.json docs/profiles/gagne.json docs/profiles/manual.json docs/profiles/time.json docs/profiles/constant_flow.json docs/profiles/bloom.json > src/coffee/Profiles.h

One constant per file, named PROFILE_<ID> (the "id" of the JSON in capitals, or the name of the file without .json), then
PROFILE_LIST: the profiles the user chooses with the encoder, every one but those marked "utility": true, in alphabetical order of
their short names (the order of the command line does not matter). The machine leaves out of its menu those that need a sensor it does
not have (ShotProfile::requiredSensors()).
"slot" (not GaggiMate; 0..7, required for a profile of the list, unique) is the number of the profile in the data flash: the choice of
the user, the learned stop delay and the journal are kept under it. NEVER change the slot of a profile nor give the slot of a removed one
to another. current_auto has the slot 0.
"menu": true (not GaggiMate) marks a profile whose pre-infusion, wait and flow limit are those of the menu, as the AUTO one (makeMenuProfile()).
"menu": "own" (one profile only): the same, but with values of its OWN, stored apart; those of its JSON are their defaults.
The pump target "constant-flow" (not GaggiMate either) holds the flow In - Out measured at the start of the phase (ShotProfile.h).
Standard library only. Keys that start with "_" are notes and are ignored, and so is the "temperature" of a phase (decided by the user
2026-12-06: the temperature is the setting of the machine). What the machine cannot do is refused with a message, not skipped: another
target type, an unknown transition, more phases or targets than coffee/ShotProfile.h holds, a duration that is not whole.
"""
import json
import os
import re
import sys
import unicodedata

MAX_PHASES = 6
MAX_TARGETS = 3
MAX_SLOT = 7  # the 8 places of the learned stop delays (settings/Settings.h)
SHORT_NAME_MAX = 11  # the characters the profile screen shows (see ScreenController::selectProfile; its width is checked by test_text)

EMPTY_TARGET = "{ 0, 0, 0.0f }"
EMPTY_PHASE = ("    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { "
               + ", ".join([EMPTY_TARGET] * MAX_TARGETS) + " } }")


def ascii_text(text):
    folded = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode("ascii")
    return folded.replace("\\", "").replace('"', "'")


def number(value):
    return repr(float(value)) + "f"


def convert_pump(pump, where):
    if isinstance(pump, int):
        if not 0 <= pump <= 100:
            raise ValueError(f"{where}: pump level {pump} is not in 0..100")
        return f"{{ PROFILE_PUMP_LEVEL, {pump}, 0.0f, 0.0f }}"
    target = pump.get("target")
    flow, pressure = float(pump.get("flow", 0) or 0), float(pump.get("pressure", 0) or 0)
    if flow < 0 or pressure < 0 or pressure > 11:
        raise ValueError(f"{where}: flow {flow} / pressure {pressure} out of range (pressure 0..11 bar, the safety is at 11)")
    if target == "flow":
        return f"{{ PROFILE_PUMP_FLOW, 0, {number(flow)}, {number(pressure)} }}"
    if target == "constant-flow":
        return f"{{ PROFILE_PUMP_CONSTANT_FLOW, 0, {number(flow)}, {number(pressure)} }}"
    if target == "pressure":
        return f"{{ PROFILE_PUMP_PRESSURE, 0, {number(flow)}, {number(pressure)} }}"
    raise ValueError(f"{where}: the pump target '{target}' is not supported")


def convert_target(target, where):
    types = {"pumped": "PROFILE_TARGET_PUMPED", "volumetric": "PROFILE_TARGET_VOLUMETRIC",
             "pressure": "PROFILE_TARGET_PRESSURE", "flow": "PROFILE_TARGET_FLOW"}
    operators = {"gte": "PROFILE_OP_GTE", "lte": "PROFILE_OP_LTE"}
    if target["type"] not in types:
        raise ValueError(f"{where}: the target '{target['type']}' is not supported")
    if target["operator"] not in operators:
        raise ValueError(f"{where}: the operator '{target['operator']}' is not supported")
    return f"{{ {types[target['type']]}, {operators[target['operator']]}, {number(target['value'])} }}"


def convert_transition(transition, where):
    types = {"instant": "PROFILE_TRANSITION_INSTANT", "linear": "PROFILE_TRANSITION_LINEAR", "ease-in": "PROFILE_TRANSITION_EASE_IN",
             "ease-out": "PROFILE_TRANSITION_EASE_OUT", "ease-in-out": "PROFILE_TRANSITION_EASE_IN_OUT"}
    kind = transition.get("type", "instant")
    if kind not in types:
        raise ValueError(f"{where}: the transition '{kind}' is not supported")
    duration = float(transition.get("duration", 0) or 0)
    if duration < 0:
        raise ValueError(f"{where}: negative transition duration")
    if kind == "instant":
        duration = 0.0
    adaptive = 1 if transition.get("adaptive", False) else 0
    return f"{types[kind]}, {adaptive}, {number(duration)}"


def convert_phase(phase, index):
    where = f"phase {index} ({phase.get('name')})"
    kinds = {"preinfusion": "PROFILE_KIND_PREINFUSION", "brew": "PROFILE_KIND_BREW"}
    targets = phase.get("targets", [])
    if len(targets) > MAX_TARGETS:
        raise ValueError(f"{where}: {len(targets)} targets, PROFILE_MAX_TARGETS is {MAX_TARGETS}")
    duration = phase.get("duration", 0)
    if duration != int(duration) or duration < 0 or duration > 600:
        raise ValueError(f"{where}: the duration must be a whole number of seconds (0..600)")
    converted = [convert_target(t, where) for t in targets]
    converted += [EMPTY_TARGET] * (MAX_TARGETS - len(converted))
    return (f'    {{ "{ascii_text(phase["name"])}", {kinds[phase["phase"]]}, {1 if phase["valve"] else 0}, {int(duration)}, '
            f'{convert_transition(phase.get("transition", {}), where)}, '
            f'{convert_pump(phase["pump"], where)}, {len(targets)}, {{ {", ".join(converted)} }} }}')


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
    rows = [convert_phase(phase, i) for i, phase in enumerate(phases)]
    rows += [EMPTY_PHASE] * (MAX_PHASES - len(phases))
    ident = profile_id(profile, path)
    name = "PROFILE_" + ident.upper()
    menu = profile.get("menu", False)
    if menu not in (False, True, "own"):
        raise ValueError(f"{path}: \"menu\" is true, false or \"own\"")
    menu = 2 if menu == "own" else int(menu)
    utility = bool(profile.get("utility", False))
    slot = profile.get("slot")
    if slot is None and utility:
        slot = 0
    if not isinstance(slot, int) or not 0 <= slot <= MAX_SLOT:
        raise ValueError(f"{path}: a \"slot\" from 0 to {MAX_SLOT} is needed (its number in the data flash)")
    text = (f"// {path}\nstatic const ShotProfile {name} = {{\n"
            f"  \"{ident}\", \"{ascii_text(profile['label'])}\", \"{short_name(profile, path)}\", {menu}, {slot}, {len(phases)}, {{\n"
            + ",\n".join(rows) + "\n  }\n};\n")
    return name, ident, utility, text, menu, slot, short_name(profile, path)


def main(paths):
    if not paths:
        sys.exit(__doc__)
    converted = [convert_profile(p) for p in paths]
    listed = [c for c in converted if not c[2]]
    auto = [c for c in listed if c[1] == "current_auto"]
    if not auto or not auto[0][4] or auto[0][5] != 0:
        raise ValueError("current_auto must be in the list, with \"menu\": true and \"slot\": 0 (the AUTO profile of the menu)")
    slots = [c[5] for c in listed]
    if len(set(slots)) != len(slots):
        raise ValueError(f"two profiles have the same slot: {slots}")
    if [c[4] for c in listed].count(2) != 1:
        raise ValueError("exactly one profile has \"menu\": \"own\" (the data flash holds one set of such values)")
    sys.stdout.write("// GENERATED by tools/profile_to_header.py from docs/profiles/*.json: do not edit by hand.\n"
                     "// Run it again after a change of a profile (the command is in the header of the script).\n\n"
                     "#pragma once\n#include \"ShotProfile.h\"\n\n")
    sys.stdout.write("\n".join(c[3] for c in converted))
    listed.sort(key=lambda c: c[6].casefold())
    sys.stdout.write("\n// The profiles chosen with the encoder at rest (not the utilities), in alphabetical order of their short names\n"
                     "static const ShotProfile *const PROFILE_LIST[] = { "
                     + ", ".join("&" + c[0] for c in listed) + " };\n")


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (ValueError, KeyError) as error:
        sys.exit(f"profile_to_header.py: {error}")
