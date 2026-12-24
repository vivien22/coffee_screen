// The link of the journal page to the machine when the bridge serves it: the same window.AndroidSerial as the phone app gives
// (app/ in this repository, MainActivity), through /command, /state and /tare. Put before the script of the page at the build
// (tools/embed_page.py).
(function () {
  const TEXT_KEY = "bridge-journal", TIME_KEY = "bridge-journal-time";
  const ACTION = { method: "POST", headers: { "X-Coffee": "1" } };   // what the bridge wants of a request that acts (ActionRequest.h)
  const POLL_MS = 500, POLL_FAILURES_MAX = 6;
  let timer = null, session = 0, failures = 0;

  function stored(key) { try { return localStorage.getItem(key); } catch (e) { return null; } }

  // A console command of the machine: its text, or the reason of the bridge as an error. copyTime: null for an answer of the machine,
  // the time of the read (ms, 0 if unknown) when the bridge answers with the journal it kept.
  async function exchange(text) {
    const answer = await fetch("/command?c=" + encodeURIComponent(text), { ...ACTION, cache: "no-store" });
    const body = await answer.text();
    if (!answer.ok) throw new Error(body.trim() || "the bridge answered " + answer.status);
    const kept = answer.headers.get("X-Journal-Time");
    return { body, copyTime: kept === null ? null : Number(kept) * 1000 };
  }

  async function command(text) { return (await exchange(text)).body; }

  function settingsCommand(text) {
    command(text).then((body) => settingsReceived(body), (e) => settingsFailed("Cannot talk to the machine: " + e.message));
  }

  function disconnect(message) {
    session++;
    clearTimeout(timer);
    $("weight").hidden = true;
    linkChanged(false, message || "");
  }

  // The state and the weight of the scale, one request after the other (the bridge serves one at a time)
  async function poll(mine) {
    try {
      const state = await (await fetch("/state", { cache: "no-store" })).json();
      if (mine !== session) return;
      failures = 0;
      scaleChanged(state.scale, state.grams, state.r4);
    } catch (e) {
      if (mine !== session) return;
      if (++failures >= POLL_FAILURES_MAX) { disconnect("The coffee bridge does not answer any more (Wi-Fi)."); return; }
    }
    timer = setTimeout(() => poll(mine), POLL_MS);
  }

  window.AndroidSerial = {
    connect() {
      const mine = ++session;
      clearTimeout(timer);
      failures = 0;
      fetch("/state", { cache: "no-store" }).then((a) => a.json()).then(() => {
        if (mine !== session) return;
        linkChanged(true, "");
        poll(mine);
      }, () => { if (mine === session) linkChanged(false, "The coffee bridge does not answer."); });
    },
    disconnect() { disconnect(""); },
    read() {
      journalBusy();
      exchange("j").then(({ body, copyTime }) => {
        const copy = copyTime !== null;
        const when = copy ? copyTime : Date.now();
        // a copy of the bridge never replaces a journal read later
        if (/^END\r?$/m.test(body) && (!copy || !stored(TEXT_KEY) || when > Number(stored(TIME_KEY)))) {
          try { localStorage.setItem(TEXT_KEY, body); localStorage.setItem(TIME_KEY, String(when)); } catch (e) { /* not kept */ }
        }
        journalReceived(body, when, copy);
      }, (e) => journalFailed("Cannot talk to the machine: " + e.message));
    },
    settings(slot) { settingsCommand(/^[0-8]$/.test(slot) ? "s @" + slot : "s"); },
    set(name, value) { settingsCommand("s " + name + " " + value); },
    heat() { command("h").then((body) => heatReceived(body), () => heatReceived("")); },
    tare() { fetch("/tare", { ...ACTION, redirect: "manual" }).catch(() => {}); },
    savedText() { return stored(TEXT_KEY) || ""; },
    savedTime() { return Number(stored(TIME_KEY)) || 0; }
  };

  // Connected as soon as the page is there; a link to the page of the bridge itself (state, R4 update) at the bottom
  addEventListener("load", () => {
    const foot = document.createElement("p");
    foot.style.textAlign = "center";
    foot.innerHTML = '<a href="/status">Coffee bridge: state and R4 update</a>';
    document.body.appendChild(foot);
    if (location.hash !== "#test" && location.hash !== "#demo") window.AndroidSerial.connect();
  });
})();
