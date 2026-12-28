// Prints the profiles web/test_profile_editor.js gives to the converter, as a JSON list of { name, taken, text }, for profile_json_compare.py.
// They are read in that file, which stays the only place where they are written (as it reads the logic of the page in the page).
"use strict";
const fs = require("fs"), path = require("path");
const file = fs.readFileSync(path.join(__dirname, "../../web/test_profile_editor.js"), "utf8").replace(/\r\n/g, "\n");
const helpers = file.match(/^const (resists|waterRamp) = .*$/mg), cases = /^const base = [^]*?^const cases = .*$/m.exec(file);
if (!helpers || helpers.length !== 2 || !cases) {
  console.error("web/test_profile_editor.js has not its cases where they were: see machine/test/profile_editor_cases.js");
  process.exit(1);
}
const { base, list } = new Function(helpers.join("\n") + "\n" + cases[0] + "\nreturn { base, list: cases };")();
console.log(JSON.stringify(list.map((c) => { const p = base(); c.change(p); return { name: c.name, taken: c.taken, text: JSON.stringify(p) }; })));
