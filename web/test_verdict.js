// The verdict of the journal page (verdict() of journal_viewer.html) and the one of the machine (machine/src/core/control/VerdictRule.h) are ONE rule: they must say the same
// of the same coffees, the real ones of machine/test/reference/verdict_journal.txt and those made at random by machine/test/test_verdict.cpp:
//
//   node web/test_verdict.js <file>      the file that test_verdict has written (machine/test/run.sh does both)
"use strict";
const fs = require("fs"), path = require("path");
const page = fs.readFileSync(path.join(__dirname, "journal_viewer.html"), "utf8").replace(/\r\n/g, "\n");
const piece = (re) => re.exec(page)[0];
const code = [/^const LINE = .*$/m, /^function parse\([^]*?^}$/m, /^const CURVE = .*$/m, /^function parseCurves\([^]*?^}$/m, /^const FROM_BAR = .*$/m, /^const COMPLETE_ENDS = .*$/m,
  /^const wentToItsEnd = .*$/m, /\/\/ ==== VERDICT[^]*\/\/ ==== END OF VERDICT/].map(piece).join("\n");
const { parse, parseCurves, verdict } = new Function(code + "\nreturn { parse, parseCurves, verdict };")();

let fails = 0;
const check = (good, what) => { if (!good) { fails++; if (fails < 20) console.log("FAIL " + what); } };
// as test_verdict writes it: "fast low 283"
const said = (v) => {
  if (!v) return "none";
  const words = v.text.split(", ").slice(0, -1), speed = words.find((w) => w === "slow" || w === "fast") || "normal";
  return `${speed}${words.includes("no resistance") ? " low" : ""} ${Math.floor(v.rate * 100 + 0.5 + 1e-9)}`;
};
const verdicts = (text) => { const curves = parseCurves(text); return new Map(parse(text).map((e) => [e.n, said(verdict(curves[e.n], e))])); };

const real = verdicts(fs.readFileSync(path.join(__dirname, "../machine/test/reference/verdict_journal.txt"), "utf8"));
const wanted = { 3: "normal 143", 4: "slow 88", 5: "fast low 283", 255: "normal 126", 0: "none" };   // the same list as in test_verdict.cpp
for (const n in wanted) check(real.get(+n) === wanted[n], `#${n}: ${real.get(+n)}, not ${wanted[n]}`);

const text = fs.readFileSync(process.argv[2], "utf8"), page_ = verdicts(text);
let compared = 0;
for (const [, n, machine] of text.matchAll(/^VERDICT #(\d+) (.*?)\r?$/gm)) { compared++; check(page_.get(+n) === machine, `#${n}: the page says ${page_.get(+n)}, the machine ${machine}`); }
check(compared > 3000, "coffees compared: " + compared);
console.log(fails ? `verdict: ${fails} FAIL` : `verdict: the page and the machine agree on ${compared} coffees`);
process.exit(fails ? 1 : 0);
