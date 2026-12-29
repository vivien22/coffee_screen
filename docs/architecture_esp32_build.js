// Builds architecture_esp32_fr.html, the software architecture of the ESP32 port. The page is never edited by hand: its texts, its blocks, its
// links, its tables and its list of decisions are in architecture_esp32_content.js, this file only draws them. Run it after a change:
//   npm install elkjs   (once, outside the repository)
//   NODE_PATH=<that folder>/node_modules node docs/architecture_esp32_build.js
//
// Every block, link, row and paragraph has a STATE, drawn the same way everywhere (never by the colour alone):
//   run  "codé ●"      written, and running today on the machine (R4 or bridge): full line, full colour
//   pc   "codé ○"      written for the ESP32, never run on a board: full line, full colour
//   new  "conception"  nothing written: dashed line, hatched
//   ext  no state: hardware, people, or what goes away
// It stops with an error when a text does not fit, a link names an unknown block, a decision is never quoted or a quoted one does not exist.
const fs = require("fs");
const path = require("path");
const ELK = require("elkjs/lib/elk.bundled.js");

const TAG = {run: "codé ●", pc: "codé ○", new: "conception", ext: ""};
const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
const fail = (text) => { throw new Error(text); };
const needState = (state, where) => { if (!(state in TAG)) fail(`state "${state}" unknown: ${where}`); };
const textWidth = (text, size, bold) => String(text).length * size * (bold ? 0.575 : 0.53);

// ----- One box, with its state -----
function box(x, y, w, h, state, style, name, lines, id) {
  needState(state, name);
  const middle = x + w / 2;
  let s = `<g class="b ${style} s-${state}"${id ? ` data-n="${esc(id)}" tabindex="0" role="button"` : ""}><rect class="f" x="${x}" y="${y}" width="${w}" height="${h}" rx="5"/>`;
  if (state === "new") s += `<rect class="ha" x="${x}" y="${y}" width="${w}" height="${h}" rx="5" fill="url(#hatch)"/>`;
  let base = y + 18;
  if (TAG[state]) {
    s += `<text class="tg" x="${middle}" y="${y + 13}">${TAG[state]}</text>`;
    base = y + 29;
  }
  s += `<text class="bt" x="${middle}" y="${base}">${esc(name)}</text>`;
  lines.forEach((line, i) => { s += `<text class="bs" x="${middle}" y="${base + 16 * (i + 1)}">${esc(line)}</text>`; });
  return s + "</g>";
}
const boxWidth = (name, lines) => Math.ceil(Math.max(textWidth(name, 13.5, true), ...lines.map((l) => textWidth(l, 12)), 66) + 22);
const boxHeight = (state, lines) => (TAG[state] ? 40 : 29) + 16 * lines.length;

function svg(id, w, h, title, body) {
  return `<div class="scroll" tabindex="0" role="region" aria-label="${esc(title)}"><svg id="s-${id}" class="fig" width="${Math.ceil(w)}" height="${Math.ceil(h)}" viewBox="0 0 ${Math.ceil(w)} ${Math.ceil(h)}" role="group" aria-label="${esc(title)}">
<defs><pattern id="hatch-${id}" width="7" height="7" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><line class="hl" x1="0" y1="0" x2="0" y2="7"/></pattern><marker id="ar-${id}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path class="ah" d="M0 1 10 5 0 9z"/></marker></defs>
${body.replace(/url\(#hatch\)/g, `url(#hatch-${id})`).replace(/url\(#ar\)/g, `url(#ar-${id})`)}</svg></div>`;
}

// ----- Blocks and links, placed by ELK -----
// nodes: {id: [state, style, name, ...lines]}; groups: [[style, title, [ids]]]; links: [[from, to, label, state?, "<>" both ways or "<" the other way?]]
async function blocks(d) {
  const nodeOf = (id) => {
    const [state, style, name, ...lines] = d.nodes[id] || fail(`${d.id}: no block ${id}`);
    needState(state, `${d.id}.${id}`);
    return {id, width: boxWidth(name, lines), height: boxHeight(state, lines)};
  };
  const grouped = new Set((d.groups || []).flatMap((g) => g[2]));
  const spacing = {"elk.spacing.nodeNode": "26", "elk.layered.spacing.nodeNodeBetweenLayers": "36", "elk.spacing.edgeNode": "16", "elk.spacing.edgeEdge": "13",
    "elk.layered.spacing.edgeNodeBetweenLayers": "18", "elk.layered.spacing.edgeEdgeBetweenLayers": "13", "elk.spacing.edgeLabel": "4"};
  const graph = {
    id: "root",
    layoutOptions: {"elk.algorithm": "layered", "elk.direction": d.dir || "DOWN", "elk.edgeRouting": "ORTHOGONAL", "elk.hierarchyHandling": "INCLUDE_CHILDREN",
      "elk.layered.nodePlacement.strategy": "NETWORK_SIMPLEX", "elk.layered.thoroughness": "60", "elk.padding": "[top=8,left=8,bottom=8,right=8]", ...spacing},
    children: [
      ...(d.groups || []).map(([, title, ids], i) => ({id: `g${i}`, layoutOptions: {"elk.padding": "[top=34,left=14,bottom=14,right=14]", ...spacing,
        "elk.nodeSize.constraints": "MINIMUM_SIZE", "elk.nodeSize.minimum": `(${Math.ceil(textWidth(title, 14, true)) + 30},40)`}, children: ids.map(nodeOf)})),
      ...Object.keys(d.nodes).filter((id) => !grouped.has(id)).map(nodeOf),
    ],
    edges: d.links.map(([from, to, label], i) => {
      if (!d.nodes[from] || !d.nodes[to]) fail(`${d.id}: link ${from} -> ${to}`);
      return {id: `e${i}`, sources: [from], targets: [to], labels: label ? [{id: `l${i}`, text: label, width: textWidth(label, 12.5) + 8, height: 16}] : []};
    }),
  };
  const out = await new ELK().layout(graph);
  const at = {root: [0, 0]};
  let groups = "", titles = "", boxes = "", edges = "", labels = "";
  const walk = (parent, x, y) => {
    for (const c of parent.children || []) {
      const cx = x + c.x, cy = y + c.y;
      at[c.id] = [cx, cy];
      if (c.children) {
        const [style, title] = d.groups[Number(c.id.slice(1))];
        // no taller nor wider than what it holds: ELK leaves room below when a group shares its layers with a longer one
        const w = Math.max(...c.children.map((n) => n.x + n.width)) + 14, h = Math.max(...c.children.map((n) => n.y + n.height)) + 14;
        groups += `<rect class="g ${style}" x="${cx}" y="${cy}" width="${Math.max(w, textWidth(title, 14, true) + 30)}" height="${h}" rx="8"/>`;
        titles += `<text class="gt" x="${cx + 12}" y="${cy + 21}">${esc(title)}</text>`;
        walk(c, cx, cy);
      } else {
        const [state, style, name, ...lines] = d.nodes[c.id];
        boxes += box(cx, cy, c.width, c.height, state, style, name, lines, c.id);
      }
    }
  };
  walk(out, 0, 0);
  let right = 0, bottom = 0;
  const reach = (x, y) => { right = Math.max(right, x); bottom = Math.max(bottom, y); };
  const reachAll = (n) => { for (const c of n.children || []) { if (c.children) reachAll(c); else reach(at[c.id][0] + c.width + 14, at[c.id][1] + c.height + 14); } };
  reachAll(out);
  const edgesOf = (n) => [...(n.edges || []), ...(n.children || []).flatMap(edgesOf)];
  for (const e of edgesOf(out)) {
    const [from, to, , state = "run", both] = d.links[Number(e.id.slice(1))];
    const [ox, oy] = at[e.container || "root"];
    const data = `data-a="${esc(from)}" data-b="${esc(to)}"`;
    for (const s of e.sections) {
      for (const q of [s.startPoint, ...(s.bendPoints || []), s.endPoint]) reach(q.x + ox, q.y + oy);
      const points = [s.startPoint, ...(s.bendPoints || []), s.endPoint].map((p) => `${(p.x + ox).toFixed(1)} ${(p.y + oy).toFixed(1)}`);
      edges += `<path class="e s-${state}" ${data} d="M${points.join("L")}" ${both === "<" ? "" : ' marker-end="url(#ar)"'}${both ? ' marker-start="url(#ar)"' : ""}/>`;
    }
    for (const l of e.labels || []) reach(l.x + ox + l.width, l.y + oy + l.height);
    for (const l of e.labels || []) labels += `<text class="l" ${data} x="${(l.x + ox + 4).toFixed(1)}" y="${(l.y + oy + 12).toFixed(1)}">${esc(l.text)}</text>`;
  }
  return svg(d.id, right + 10, bottom + 10, d.title, groups + edges + titles + boxes + labels);
}

// ----- Time: lanes and bars -----
// scale: px per unit; ticks: [[at, text]]; lanes: [[name, ...bars]], a bar: [from, to, state, style, text, under?]; marks: [[at, text]] vertical lines
function time(d) {
  const left = d.left || 150, laneH = d.laneH || 50, top = 34 + 18 * (d.marks || []).length;
  const xOf = (t) => left + (t - d.from) * d.scale;
  const width = xOf(d.to) + 26, height = top + d.lanes.length * laneH + 34;
  let s = "";
  d.lanes.forEach((lane, i) => { if (i % 2 === 0) s += `<rect class="lane" x="0" y="${top + i * laneH}" width="${width}" height="${laneH}"/>`; });
  for (const [at, text] of d.ticks) s += `<line class="tick" x1="${xOf(at)}" y1="${top}" x2="${xOf(at)}" y2="${height - 30}"/><text class="tk" x="${xOf(at)}" y="${height - 14}">${esc(text)}</text>`;
  (d.marks || []).forEach(([at, text], i) => {
    const y = 18 + 18 * i, right = xOf(at) + textWidth(text, 12.5) + 10 < width;
    s += `<line class="mark" x1="${xOf(at)}" y1="${y - 10}" x2="${xOf(at)}" y2="${height - 30}"/><text class="l" x="${xOf(at) + (right ? 6 : -6)}" y="${y}" text-anchor="${right ? "start" : "end"}">${esc(text)}</text>`;
  });
  d.lanes.forEach(([name, ...bars], i) => {
    const y = top + i * laneH;
    String(name).split("|").forEach((part, k, all) => { s += `<text class="${k ? "bs" : "bt"} ln" x="8" y="${y + laneH / 2 + 5 - (all.length - 1) * 8 + k * 16}">${esc(part)}</text>`; });
    for (const [from, to, state, style, text] of bars) {
      const x = xOf(from), w = xOf(to) - x, h = laneH - 12;
      const lines = String(text).split("|");
      for (const line of lines) if (textWidth(line, 12) > w - 4) fail(`${d.id}: "${line}" needs ${textWidth(line, 12).toFixed(0)} px, has ${w.toFixed(0)}`);
      if (lines.length * 15 > h) fail(`${d.id}: too many lines in "${text}"`);
      s += `<g class="b ${style} s-${state}"><rect class="f" x="${x}" y="${y + 6}" width="${w}" height="${h}" rx="3"/>`;
      if (state === "new") s += `<rect x="${x}" y="${y + 6}" width="${w}" height="${h}" rx="3" fill="url(#hatch)"/>`;
      lines.forEach((line, k) => { s += `<text class="bs" x="${x + w / 2}" y="${y + laneH / 2 + 4 - (lines.length - 1) * 7.5 + k * 15}">${esc(line)}</text>`; });
      s += "</g>";
    }
  });
  return svg(d.id, width, height, d.title, s);
}

// ----- Who says what to whom, from top to bottom -----
// actors: [[id, state, style, name, line?]]; steps: [from, to, text, state?] a message, [id, null, text, state?] a note on one or [[a, b], null, text] over several
function sequence(d) {
  const gap = d.gap || 230, half = gap / 2 + 8;
  const xOf = {};
  let head = "", s = "";
  d.actors.forEach(([id, state, style, name, ...lines], i) => {
    xOf[id] = half + i * gap;
    const w = boxWidth(name, lines);
    if (w > gap - 10) fail(`${d.id}: actor ${name} too wide`);
    head += box(xOf[id] - w / 2, 6, w, boxHeight(state, lines), state, style, name, lines);
  });
  const headH = Math.max(...d.actors.map(([, state, , , ...lines]) => boxHeight(state, lines))) + 12;
  let y = headH + 14;
  for (const [from, to, text, state = "run"] of d.steps) {
    needState(state, `${d.id}: ${text}`);
    const lines = text.split("|");
    if (to === null) {
      const ids = Array.isArray(from) ? from : [from];
      const xs = ids.map((id) => xOf[id] || fail(`${d.id}: ${id}`));
      const need = Math.max(...lines.map((l) => textWidth(l, 12))) + 18;
      const a = Math.min(...xs), b = Math.max(...xs), w = Math.max(need, b - a + 60), h = 12 + 16 * lines.length;
      if (ids.length === 1 && w > gap + 40) fail(`${d.id}: note too wide: ${text}`);
      const x = Math.max(4, (a + b) / 2 - w / 2);
      s += `<g class="b note s-${state}"><rect class="f" x="${x}" y="${y}" width="${w}" height="${h}" rx="3"/>${state === "new" ? `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="3" fill="url(#hatch)"/>` : ""}`;
      lines.forEach((line, k) => { s += `<text class="bs" x="${x + w / 2}" y="${y + 17 + 16 * k}">${esc(line)}</text>`; });
      s += "</g>";
      y += h + 12;
    } else {
      const a = xOf[from] ?? fail(`${d.id}: ${from}`), b = xOf[to] ?? fail(`${d.id}: ${to}`), room = Math.abs(b - a) - 14;
      for (const line of lines) if (textWidth(line, 12.5) > room) fail(`${d.id}: "${line}" needs ${textWidth(line, 12.5).toFixed(0)} px, has ${room}`);
      y += 16 * lines.length;
      lines.forEach((line, k) => { s += `<text class="l" text-anchor="middle" x="${(a + b) / 2}" y="${y - 6 - 16 * (lines.length - 1 - k)}">${esc(line)}</text>`; });
      s += `<path class="e s-${state}" d="M${a} ${y}L${b} ${y}" marker-end="url(#ar)"/>`;
      y += 14;
    }
  }
  const width = half * 2 + gap * (d.actors.length - 1);
  let life = "";
  for (const id in xOf) life += `<line class="life" x1="${xOf[id]}" y1="${headH - 6}" x2="${xOf[id]}" y2="${y}"/>`;
  return svg(d.id, width, y + 10, d.title, life + s + head);
}

// ----- A memory: zones one under the other, the height does not follow the size (written beside) -----
// zones: [[address, size, state, style, name, line]]
function memory(d) {
  const left = 84, w = 520, h = 50;
  let s = "", y = 6;
  for (const [address, size, state, style, name, line] of d.zones) {
    s += `<text class="tk" style="text-anchor:end" x="${left - 8}" y="${y + 18}">${esc(address)}</text>`;
    s += box(left, y, w, h - 4, state, style, "", []);
    s += `<text class="bt" style="text-anchor:start" x="${left + 12}" y="${y + 30}">${esc(name)}</text><text class="bs" style="text-anchor:end" x="${left + w - 12}" y="${y + 30}">${esc(line)}</text>`;
    s += `<text class="bt" style="text-anchor:start" x="${left + w + 10}" y="${y + 28}">${esc(size)}</text>`;
    if (textWidth(name, 13.5, true) + textWidth(line, 12) > w - 34) fail(`${d.id}: ${name}`);
    y += h;
  }
  return svg(d.id, left + w + 90, y + 4, d.title, s);
}

const DRAW = {blocks, time, sequence, memory};

// ----- The page -----
(async () => {
  const content = require("./architecture_esp32_content.js");
  const {TITLE, SECTIONS, DIAGRAMS, DECISIONS, INVENTORY} = content;
  const number = {};
  DECISIONS.forEach((d) => { if (number[d.id]) fail(`decision ${d.id} twice`); number[d.id] = d.n; });
  const quoted = {}, drawn = new Set(), counts = {run: 0, pc: 0, new: 0};

  const badge = (state) => TAG[state] ? `<span class="tag t-${state}">${TAG[state]}</span>` : "";
  let where = "";
  const part = (_, id) => {
    const i = SECTIONS.findIndex((s) => s.id === id);
    return i < 0 ? fail(`section ${id} unknown in ${where}`) : `<a href="#${id}">partie ${i + 1}</a>`;
  };
  // {D:id} a decision (D@id inside a drawing: no link), {run} {pc} {new} a state, {S:id} a section
  const nb = (text) => text.replace(/ ([:;?!»])/g, "\u00a0$1").replace(/« /g, "«\u00a0")
    .replace(/(\d) (ms|s|ml|g|bar|V|Ko|Mo|MHz|kHz|min|%|°C)(?![\wà-ÿ])/g, "$1\u00a0$2");   // French punctuation never starts a line, nor a unit
  const marks = (text) => nb(text)
    .replace(/\{D:([\w-]+)\}/g, (_, id) => {
      if (!number[id]) fail(`decision ${id} unknown in ${where}`);
      const list = (quoted[id] = quoted[id] || []);
      const anchor = `r${number[id]}-${list.length + 1}`;
      list.push([anchor, where]);
      return `<a class="dec" id="${anchor}" href="#D${number[id]}">D${number[id]}</a>`;
    })
    .replace(/\{(run|pc|new)\}/g, (_, state) => badge(state))
    .replace(/\{S:([\w-]+)\}/g, part);
  const state = (s) => { needState(s, where); if (s in counts) counts[s]++; return s; };

  // One item of a section: a string (HTML), or [kind, ...]
  const item = async (x) => {
    if (typeof x === "string") return marks(x);
    const [kind, ...a] = x;
    if (kind === "h") return `<h3>${marks(a[1])} ${badge(state(a[0]))}</h3>`;
    if (kind === "p") return `<div class="para p-${state(a[0])}">${badge(a[0])}<p>${marks(a[1])}</p></div>`;
    if (kind === "table") {
      const [heads, rows] = a;
      return `<div class="scroll" tabindex="0" role="region" aria-label="Tableau"><table><thead><tr>${heads.map((h) => `<th>${h}</th>`).join("")}<th class="st">État</th></tr></thead><tbody>${rows.map(([s, ...cells]) => {
        if (cells.length !== heads.length) fail(`${where}: a row of ${cells.length} cells for ${heads.length}: ${cells[0]}`);
        return `<tr class="p-${s === "ext" ? "ext" : state(s)}">${cells.map((c, i) => i ? `<td>${marks(c)}</td>` : `<th scope="row">${marks(c)}<span class="sm">${badge(s)}</span></th>`).join("")}<td class="st">${badge(s)}</td></tr>`;
      }).join("")}</tbody></table></div>`;
    }
    if (kind === "list") {
      const [heads, rows] = a;
      return `<div class="scroll" tabindex="0" role="region" aria-label="Tableau"><table><thead><tr>${heads.map((h) => `<th>${h}</th>`).join("")}</tr></thead><tbody>${rows.map((r) => `<tr>${r.map((c, i) => i ? `<td>${marks(c)}</td>` : `<th scope="row">${marks(c)}</th>`).join("")}</tr>`).join("")}</tbody></table></div>`;
    }
    if (kind === "code") {   // a state, a title, the lines: a sketch of the mechanism, never the whole code
      const [s, title, text] = a;
      const lines = text.split("\n");
      if (lines.length > 18) fail(`${where}: ${lines.length} lines of code in "${title}"`);
      return `<div class="code p-${state(s)}"><div class="ch">${marks(title)} ${badge(s)}</div><pre tabindex="0" role="region" aria-label="${esc(title.replace(/<[^>]*>/g, ""))}">${esc(text)}</pre></div>`;
    }
    if (kind === "fig") {
      if (!DIAGRAMS[a[0]]) fail(`no diagram ${a[0]}`);
      const d = JSON.parse(JSON.stringify(DIAGRAMS[a[0]]), (_, v) => typeof v === "string" ? v.replace(/D@([\w-]+)/g, (_m, id) => "D" + (number[id] || fail(`decision ${id} unknown in ${a[0]}`))) : v);
      drawn.add(a[0]);
      d.id = a[0];
      for (const n of Object.values(d.nodes || {})) state(n[0]);
      return `<figure id="fig-${d.id}"><h4>${esc(d.title)}</h4>${await DRAW[d.kind](d)}<figcaption>${marks(d.text)}</figcaption></figure>`;
    }
    if (kind === "inventory") return inventory();
    if (kind === "decisions") return "\u0000DECISIONS\u0000";
    return fail(`kind ${kind}`);
  };
  const share = {run: 0, pc: 0, new: 0};
  for (const [, rows] of INVENTORY) for (const [s] of rows) share[s]++;
  const total = share.run + share.pc + share.new;
  const inventory = () => `<div class="count" role="img" aria-label="${share.run} codés et en service, ${share.pc} codés jamais sur une carte, ${share.new} en conception">${["run", "pc", "new"].map((s) => `<div class="c-${s}" style="flex:${share[s]}"><b>${share[s]}</b> ${TAG[s]}</div>`).join("")}</div>
<p class="mut">${total} morceaux en tout. La barre compte les morceaux, pas le travail.</p>` +
    INVENTORY.map(([title, rows]) => `<details><summary>${title} <span class="mut">(${rows.length})</span></summary><ul class="inv">${rows.map(([s, name, note]) => `<li>${badge(s)} <b>${marks(name)}</b>${note ? ` : ${marks(note)}` : ""}</li>`).join("")}</ul></details>`).join("");

  let body = "", toc = "";
  for (const [i, section] of SECTIONS.entries()) {
    where = `${i + 1}. ${section.title}`;
    toc += `<li><a href="#${section.id}">${section.title}</a></li>`;
    body += `<section id="${section.id}"><h2>${i + 1}. ${section.title}</h2>`;
    for (const x of section.items) body += await item(x);
    body += "</section>";
  }
  for (const id in DIAGRAMS) if (!drawn.has(id)) fail(`diagram ${id} is in no section`);

  where = "la liste";
  const WHENS = [["power", "Avant la première mise sous tension"], ["coffee", "Avant le premier café"], ["later", "Plus tard"]];
  const plain = (text) => nb(text).replace(/\{D:([\w-]+)\}/g, (_, id) => number[id] ? `<a href="#D${number[id]}">D${number[id]}</a>` : fail(`decision ${id} unknown`)).replace(/\{(run|pc|new)\}/g, (_, s) => badge(s)).replace(/\{S:([\w-]+)\}/g, part);
  const list = WHENS.map(([when, title]) => {
    let last = -1;   // a decision whose moment changes keeps its number
    const some = DECISIONS.filter((d) => d.when === when);
    return `<h3>${title} (${some.length})</h3>` + some.map((d) => {
      const n = number[d.id];
      if (!(n > last)) fail(`decision ${d.id}: the list must follow the order of the numbers in each moment`);
      last = n;
      if (!quoted[d.id]) fail(`decision ${d.id} is quoted nowhere`);
      return `<article class="decision p-${d.state}" id="D${n}"><h4><span class="n">D${n}</span> ${plain(d.ask)} ${badge(d.state)}</h4><dl><dt>Proposé</dt><dd>${plain(d.take)}</dd><dt>Pourquoi</dt><dd>${plain(d.why)}</dd><dt>Autre choix</dt><dd>${plain(d.other)}</dd><dt>Vu dans</dt><dd>${quoted[d.id].map(([a, w]) => `<a href="#${a}">${w}</a>`).join(" · ")}</dd></dl></article>`;
    }).join("");
  }).join("");
  body = body.replace("\u0000DECISIONS\u0000", () => list);

  const page = `<!DOCTYPE html>
<!-- Built by architecture_esp32_build.js from architecture_esp32_content.js: change these, not this page -->
<html lang="fr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>${TITLE}</title>
<style>${CSS}</style></head><body>
<div id="legend"><span class="tag t-run">${TAG.run}</span><span class="lt">en service</span><span class="tag t-pc">${TAG.pc}</span><span class="lt">jamais sur une carte</span><span class="tag t-new">${TAG.new}</span><span class="lt">rien d'écrit</span><span class="nav"><a href="#toc">Sommaire</a> <a href="#${SECTIONS.find((s) => s.items.some((x) => x[0] === "decisions")).id}">Décisions</a></span></div>
<main><h1>${TITLE}</h1>
${content.INTRO.map(marks).join("\n")}
<nav id="toc"><h2>Sommaire</h2><ol>${toc}</ol></nav>
${body}</main><script>${SCRIPT}</script></body></html>
`;
  if (/https?:\/\/(?!www\.w3\.org)/.test(page)) fail("the page names an address outside");
  fs.writeFileSync(path.join(__dirname, "architecture_esp32_fr.html"), page);
  console.log(`${Object.keys(DIAGRAMS).length} diagrams, ${DECISIONS.length} decisions\npieces: ${JSON.stringify(share)}\nmarked on the page (blocks, rows, paragraphs, headings): ${JSON.stringify(counts)}`);
})().catch((e) => { console.error(e.message || e); process.exit(1); });

const CSS = `
:root{color-scheme:light dark;--bg:light-dark(#fff,#15110f);--ink:light-dark(#1b1512,#f3ece6);--mut:light-dark(#5e534c,#b9aca2);--line:light-dark(#54483f,#b5a69a);--hot:light-dark(#b04600,#ff9a3c);
--ui:light-dark(#d5e6ff,#1d3a5f);--ctl:light-dark(#ffd9ad,#6b3a0c);--con:light-dark(#e3d8fb,#433163);--sto:light-dark(#fbd3de,#642a3d);--hw:light-dark(#e6e1dc,#3b3430);--br:light-dark(#c9ece8,#15484a);--app:light-dark(#f4ecc2,#514512);--soft:light-dark(#f6f2ee,#1f1916)}
:root[data-theme=light]{color-scheme:light}:root[data-theme=dark]{color-scheme:dark}
*{box-sizing:border-box;min-width:0}html{scroll-padding-top:64px}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.55 system-ui,"Segoe UI",Roboto,sans-serif}
main{max-width:1600px;margin:auto;padding:24px max(16px,2vw) 56px}
h1{font-size:clamp(28px,4vw,42px);line-height:1.08;font-weight:800;margin:0 0 14px}h2{font-size:26px;line-height:1.15;margin:60px 0 10px;font-weight:800}
h3{font-size:20px;line-height:1.25;margin:34px 0 8px;font-weight:700}h4{font-size:16px;margin:0 0 10px;font-weight:700}
p,ul,ol{max-width:72ch;margin:0 0 14px}li{margin-bottom:4px}a{color:var(--hot)}code{font-size:.92em;overflow-wrap:anywhere}.mut{color:var(--mut)}
figure{margin:22px 0 30px}figcaption{max-width:75ch;color:var(--mut);margin-top:10px}
#toc ol{columns:2;column-gap:40px;max-width:none}#toc h2{margin-top:30px}
.scroll{overflow-x:auto;margin-bottom:12px;padding-bottom:4px}svg{display:block;font-family:inherit}
:focus-visible{outline:3px solid var(--hot);outline-offset:2px}
#legend{position:sticky;top:0;z-index:5;display:flex;flex-wrap:wrap;align-items:center;gap:4px 8px;padding:8px max(16px,2vw);background:var(--bg);border-bottom:1px solid var(--line);font-size:14px}
#legend .lt{margin-right:10px}#legend .nav{margin-left:auto}#legend .nav a{margin-left:10px}
.tag{display:inline-block;font-size:12px;line-height:1.3;font-weight:700;padding:2px 7px;border-radius:4px;white-space:nowrap;vertical-align:middle;color:var(--ink);border:1.5px solid var(--ink)}
.t-run,.t-pc{background:light-dark(#e2ded9,#453d38)}
.t-new{border-style:dashed;background:repeating-linear-gradient(135deg,transparent 0 4px,light-dark(#1b151230,#f3ece638) 4px 5.5px)}
.para{border-left:5px solid var(--line);padding:2px 0 2px 14px;margin:0 0 16px;max-width:76ch}.para p{margin:4px 0 0}
.para.p-new{border-left-style:dashed}
table{max-width:1180px;border-collapse:collapse;font-size:15px;line-height:1.4;width:100%}th,td{text-align:left;vertical-align:top;padding:8px 10px;border-bottom:1px solid light-dark(#54483f55,#b5a69a55);min-width:92px}
thead th{border-bottom:2px solid var(--line);font-weight:700}tbody th{font-weight:600}
tr.p-new>*{border-bottom:2px dashed var(--line);background:repeating-linear-gradient(135deg,transparent 0 7px,light-dark(#1b151212,#f3ece616) 7px 8.5px) fixed}
.dec{display:inline-block;font-weight:700;font-size:13px;line-height:1.3;padding:0 6px;border:1.5px solid var(--hot);border-radius:10px;text-decoration:none;white-space:nowrap}
.decision{border:1.5px solid var(--line);border-radius:6px;padding:12px 16px;margin:0 0 14px;max-width:900px}.decision.p-new{border-style:dashed}
.decision .n{color:var(--hot)}dl{display:grid;grid-template-columns:96px 1fr;gap:5px 12px;margin:0}dt{color:var(--mut)}dd{margin:0;max-width:72ch}
:target{outline:3px solid var(--hot);outline-offset:3px}
.code{border:1.5px solid var(--line);border-radius:6px;max-width:900px;margin:0 0 18px;overflow:hidden}.code.p-new{border-style:dashed}.ch{padding:7px 14px;font-weight:600;font-size:15px}
pre{margin:0;padding:10px 14px;overflow-x:auto;background:var(--soft);font:13.5px/1.5 ui-monospace,Consolas,"DejaVu Sans Mono",monospace;tab-size:2}
.count{display:flex;gap:4px;max-width:900px;margin:14px 0 6px}.count div{border:1.5px solid var(--ink);border-radius:5px;padding:10px;min-width:92px}.count b{font-size:24px;display:block;line-height:1.1}
.c-run,.c-pc{background:light-dark(#e2ded9,#453d38)}.c-new{border-style:dashed!important;background:repeating-linear-gradient(135deg,transparent 0 6px,light-dark(#1b151226,#f3ece630) 6px 7.5px)}
details{max-width:900px;border-top:1px solid light-dark(#54483f55,#b5a69a55);padding:6px 0}summary{cursor:pointer;font-weight:600;min-height:32px}.inv{list-style:none;padding:6px 0 0;margin:0}.inv li{margin-bottom:7px}
.g{fill:none;stroke:var(--mut);stroke-opacity:.45}.g.ui{fill:var(--ui)}.g.ctl{fill:var(--ctl)}.g.con{fill:var(--con)}.g.sto{fill:var(--sto)}.g.hw{fill:var(--hw)}.g.br{fill:var(--br)}.g.app{fill:var(--app)}.g{fill-opacity:.28}
.gt{font-size:14px;font-weight:700;fill:var(--mut);stroke:var(--bg);stroke-width:4px;paint-order:stroke;stroke-linejoin:round}
.b[data-n]{cursor:pointer}.b .f{stroke:var(--line);stroke-width:1.4}.b.s-new .f{stroke-dasharray:6 4;stroke-width:1.8;fill-opacity:.45}.b.s-ext .f{stroke-width:.8}
.b.ui .f{fill:var(--ui)}.b.ctl .f{fill:var(--ctl)}.b.con .f{fill:var(--con)}.b.sto .f{fill:var(--sto)}.b.hw .f{fill:var(--hw)}.b.br .f{fill:var(--br)}.b.app .f{fill:var(--app)}.b.mat .f,.b.note .f{fill:var(--bg)}
.hl{stroke:var(--ink);stroke-opacity:.2;stroke-width:1.6}
.bt{font-size:13.5px;font-weight:600;text-anchor:middle;fill:var(--ink)}.bs{font-size:12px;text-anchor:middle;fill:var(--ink)}.ln{text-anchor:start}
.tg{font-size:10.5px;font-weight:700;text-anchor:middle;fill:var(--ink)}
.s-new text{paint-order:stroke;stroke:var(--bg);stroke-width:3px;stroke-opacity:.75;stroke-linejoin:round}
.e{fill:none;stroke:var(--line);stroke-width:1.5}.e.s-new{stroke-dasharray:7 5;stroke-width:1.9}.ah{fill:context-stroke}
.l{font-size:12.5px;fill:var(--ink);stroke:var(--bg);stroke-width:4px;paint-order:stroke;stroke-linejoin:round}
.lane{fill:var(--soft)}.tick{stroke:var(--mut);stroke-opacity:.35}.tk{font-size:12px;fill:var(--mut);text-anchor:middle}.mark{stroke:var(--hot);stroke-width:1.6}.life{stroke:var(--mut);stroke-opacity:.6}
.sel [data-a]:not(.on){opacity:.13}.sel .b:not(.on){opacity:.35}.sel .e.on{stroke:var(--hot);stroke-width:2.6}
/* a phone shows the state under the name: the last column is out of its sight */
.sm{display:none}
@media(max-width:640px){.st{display:none}.sm{display:block;margin-top:4px}#toc ol{columns:1}dl{grid-template-columns:1fr;gap:2px}dd{margin-bottom:8px}#legend{font-size:12px;padding:6px 12px;gap:3px 5px}#legend .lt{margin-right:4px}#legend .tag{font-size:11px;padding:1px 5px}h2{margin-top:44px}html{scroll-padding-top:90px}}
@media (min-width:1200px){.fig{max-width:100%;height:auto}}
@media print{h2,h3,h4{break-after:avoid}*{print-color-adjust:exact;-webkit-print-color-adjust:exact}#legend{position:static}.scroll{overflow:visible}.fig{max-width:100%;height:auto}section{break-before:auto}figure,.decision,.code,tr{break-inside:avoid}pre{white-space:pre-wrap}}
`;

// A click on a block keeps its links only; a second click shows all again
const SCRIPT = `for(const s of document.querySelectorAll('svg')){let cur=null;
const pick=n=>{cur=n===cur?null:n;s.classList.toggle('sel',!!cur);const near=new Set([cur]);
for(const e of s.querySelectorAll('[data-a]')){const on=!!cur&&(e.dataset.a===cur||e.dataset.b===cur);e.classList.toggle('on',on);if(on){near.add(e.dataset.a);near.add(e.dataset.b)}}
for(const b of s.querySelectorAll('.b'))b.classList.toggle('on',near.has(b.dataset.n))};
s.addEventListener('click',e=>{const b=e.target.closest('.b[data-n]');if(b)pick(b.dataset.n);else if(cur)pick(cur)});
s.addEventListener('keydown',e=>{const b=e.target.closest('.b[data-n]');if(b&&(e.key==='Enter'||e.key===' ')){e.preventDefault();pick(b.dataset.n)}})}
addEventListener('beforeprint',()=>document.querySelectorAll('details').forEach(d=>d.open=true))`;
