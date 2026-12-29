// Checks how the journal page (parseCurveFile() of journal_viewer.html) reads the files of the curves of the ESP32, written by the firmware code itself:
//
//   node web/test_curve_file.js <folder>      the folder that machine/test/test_xiao_curves.cpp has filled (machine/test/run.sh does both)
"use strict";
const fs = require("fs"), path = require("path"), folder = process.argv[2];
const page = fs.readFileSync(path.join(__dirname, "journal_viewer.html"), "utf8").replace(/\r\n/g, "\n");
const code = /\/\/ ==== CURVE FILE[^]*\/\/ ==== END OF CURVE FILE/.exec(page)[0];
const { parseCurveFile: parse, crc32 } = new Function(code + "\nreturn { parseCurveFile, crc32 };")();

let fails = 0, compared = 0;
const check = (good, what) => { if (!good) { fails++; if (fails < 20) console.log("FAIL " + what); } };
const file = (n) => { const b = fs.readFileSync(path.join(folder, n + ".bin")); return b.buffer.slice(b.byteOffset, b.byteOffset + b.length); };
const NAMES = [, "pressure", "pump", "inn", "out", "weight", "setpoint", "temp", "heat"], TENTHS = ["inn", "out", "weight"];   // (these three are changes, in tenths)

// every value of every series at its place, and only the series the coffee had
const curves = {}, held = {};
for (const line of fs.readFileSync(path.join(folder, "list.txt"), "utf8").trim().split(/\r?\n/)) {
  const [n, id, period, divisor, ...values] = line.trim().split(" ").map((v) => (v === "-" ? null : +v)), name = NAMES[id];
  (held[n] ??= new Set()).add(name);
  const c = (curves[n] ??= parse(file(n)) || {});
  if (!c.ms) { check(!values.length || values.length * period < 100, `#${n} is not read`); continue; }
  check(c.n === n && c.ms === 50, `#${n}: number or period`);
  check(c.start === (n ? 1798531200 + n : 0), `#${n}: the date ${c.start}`);
  let sum = 0;
  const list = c[name] && (TENTHS.includes(name) ? c[name].map((v) => (sum += v) / 10) : c[name]);
  values.forEach((v, i) => {
    const shown = list && list[((i + 1) * period) / 50 - 1];
    if (v === null) { check(name !== "temp" || shown == null, `#${n} ${name}: a value at ${i}, there was none`); return; }
    compared++;
    check(typeof shown === "number" && Math.abs(shown - v / divisor) < 1e-6, `#${n} ${name} at ${(i + 1) * period} ms: ${shown}, not ${v / divisor}`);
  });
}
for (const n in curves) for (const name of NAMES.slice(1)) if (curves[n].ms && !held[n].has(name)) check(curves[n][name] === null, `#${n} has a ${name}`);
check(compared > 20000, "values compared: " + compared);

// a damaged file, a cut one, another version, an empty one: no curve
const good = file(5), changed = (at, value) => { const b = good.slice(0); new Uint8Array(b)[at] = value ?? new Uint8Array(b)[at] ^ 1; return b; };
check(parse(good), "a good file");
for (let at = 0; at < 600; at++) check(!parse(changed(at)), "damaged at " + at);
const other = changed(12, 2);
new DataView(other).setUint32(4, crc32(new Uint8Array(other).subarray(8)), true);
check(!parse(other) && !parse(good.slice(0, 500)) && !parse(good.slice(0, 10)) && !parse(new ArrayBuffer(0)), "cut, or of another version");

console.log(fails ? `the page: ${fails} FAILED` : `the page reads the files: ok (${compared} values)`);
process.exit(fails ? 1 : 0);
