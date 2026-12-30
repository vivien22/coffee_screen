// The console at the bottom of the page /status, shared by the bridge and by the machine on the ESP32 (machine/src/link): the field, what the
// console says, and the list of its commands. The title of the section stays with each page.
#pragma once

// One line to /send, the answer under it (the last lines stay, the up arrow gives back the previous line)
#define CONSOLE_FIELD \
  "<form id=cf><input id=ci size=30 maxlength=39 autocomplete=off placeholder='b, p, c zero, g stop...'> " \
  "<button>Send</button> <button type=button onclick=\"co.textContent=''\">Clear</button></form>" \
  "<pre id=co style='background:#111;color:#ddd;padding:6px;max-height:50vh;overflow:auto;white-space:pre-wrap'></pre><script>" \
  "var cf=document.getElementById('cf'),ci=document.getElementById('ci'),co=document.getElementById('co'),h=[],k=0,next=null,busy=false;" \
  /* everything the R4 says comes by /console, followed from the position of the previous answer (a test of a minute, with silences) */ \
  "function add(t){var near=co.scrollHeight-co.scrollTop-co.clientHeight<40;co.textContent+=t;" \
  "if(co.textContent.length>60000)co.textContent=co.textContent.slice(-40000);if(near)co.scrollTop=co.scrollHeight;}" \
  "function poll(){if(busy)return;busy=true;fetch('/console'+(next===null?'':'?since='+next)).then(function(r){" \
  "var n=r.headers.get('X-Next');return r.text().then(function(t){if(next!==null){" \
  "if(r.headers.get('X-Lost')=='1')add('[some text was lost]\\n');if(t)add(t);}next=n;});})" \
  ".catch(function(x){}).then(function(){busy=false;});}" \
  "setInterval(poll,400);poll();" \
  "cf.onsubmit=function(e){e.preventDefault();var c=ci.value.trim();if(!c)return;h.push(c);k=h.length;ci.value='';add('> '+c+'\\n');" \
  "fetch('/send?c='+encodeURIComponent(c),{method:'POST',headers:{'X-Coffee':'1'}}).then(function(r){if(r.status!=200)return r.text().then(function(t){add('['+r.status+'] '+t);});})" \
  ".catch(function(x){add('[no answer from the bridge]\\n');});};" \
  "ci.onkeydown=function(e){if(e.key=='ArrowUp'&&k>0){k--;ci.value=h[k];e.preventDefault();}" \
  "else if(e.key=='ArrowDown'&&k<h.length){k++;ci.value=h[k]||'';e.preventDefault();}};" \
  "</script>"

// The commands of the machine (machine/src/console/SerialConsole.cpp): a click puts the line in the field above
#define CONSOLE_COMMANDS \
  "<details><summary>Commands</summary><style>#cl td{padding:2px 10px 2px 0;vertical-align:top}#cl code{cursor:pointer;color:#06c}</style>" \
  "<table id=cl onclick=\"if(event.target.tagName=='CODE'){ci.value=event.target.textContent;ci.focus();}\">" \
  "<tr><td><code>b</code><td>pressure: value, rate, min / max, zero, faults, stored OPV pressure" \
  "<tr><td><code>c zero</code><td>pressure zero (empty circuit, no pressure)" \
  "<tr><td><code>c opv</code><td>find the OPV pressure (stops at 11.5 bar) - <b>runs the pump</b>" \
  "<tr><td><code>c opv 5</code><td>the same, 5 measurements in a row (10 at most), then the mean, min and max - <b>runs the pump</b>" \
  "<tr><td><code>c opv 5 save</code><td>the same, and the mean is stored in the EEPROM if all are complete (shown by b) - <b>runs the pump</b>" \
  "<tr><td><code>c filter</code><td>pressure filter, valve closed: lag, noise, when Out opens - <b>runs the pump</b>" \
  "<tr><td><code>c flow 60</code><td>In against Out, valve closed, 30 s at that pump level - <b>runs the pump</b>" \
  "<tr><td><code>c flow 60 scale</code><td>the same, weighed: first put the return hose of the OPV into a container on the scale - <b>runs the pump</b>" \
  "<tr><td><code>c flow 60 open</code><td>In against the weight, valve OPEN: no portafilter, a container on the scale under the grouphead - <b>runs the pump</b>" \
  "<tr><td><code>c stop</code><td>stops the calibration" \
  "<tr><td><code>d</code><td>pump dimmer: I2C, frequency, level, errors" \
  "<tr><td><code>e</code><td>encoder push counters (then reset)" \
  "<tr><td><code>g start</code><td>start button: starts an extraction, or resumes what is paused (Clean too); never stops nor pauses - <b>runs the pump</b>" \
  "<tr><td><code>g stop</code><td>ends what runs (extraction, flush, warm up, cooldown, calibration); never starts anything" \
  "<tr><td><code>g flush</code><td>flush; in the settings mode: edit / validate the value - <b>runs the pump</b>" \
  "<tr><td><code>g warm</code><td>warm up of the cup - <b>runs the pump</b>" \
  "<tr><td><code>g defaults</code><td>select button held in the settings mode: the profile takes its default settings" \
  "<tr><td><code>g turn 1</code><td>encoder to the right, 1 to 20 detents (<code>g turn -1</code>: to the left)" \
  "<tr><td><code>g push</code><td>encoder, short push: tare, choice of the profile" \
  "<tr><td><code>g long</code><td>encoder, long push: into the settings mode and out of it" \
  "<tr><td><code>g steam 1</code><td>steam switch closed: the steaming mode - <b>heats the boiler</b>" \
  "<tr><td><code>g steam 0</code><td>steam switch open: out of it, through the cooldown - <b>runs the pump</b>" \
  "<tr><td><code>j</code><td>the journal with its curves (long), until END" \
  "<tr><td><code>l</code><td>water level of the tank: sensor, level, distance" \
  "<tr><td><code>o 0</code><td>close the valve" \
  "<tr><td><code>o 1</code><td>open the valve by hand (at rest only, pump off)" \
  "<tr><td><code>p</code><td>loop time (PERF and TASKS lines, then the maxima restart)" \
  "<tr><td><code>s</code><td>list of the settings, until END" \
  "<tr><td><code>s @3</code><td>list of the settings of profile 3 (0 to 8)" \
  "<tr><td><code>s temp 94</code><td>change a setting (<code>s @N name value</code> for a profile), refused during an extraction" \
  "<tr><td><code>s @3 defaults 1</code><td>all the settings of profile 3 back to their defaults (the button Reset of the journal page)" \
  "<tr><td><td>names and ranges: not listed here, the answer of <code>s</code> gives them (SET name value min max default lowest)" \
  "<tr><td><code>t 1</code><td>trace of the boiler regulator on: 4 lines a second, not shown here, kept by the bridge (<a href=/temp>/temp</a>)" \
  "<tr><td><code>t 0</code><td>trace of the boiler off (<code>t</code>: what it is)" \
  "<tr><td><code>v</code><td>version of the R4" \
  "<tr><td><code>w 36.5</code><td>a weight of the scale (the bridge sends them itself: not by hand)" \
  "</table></details></section>"
