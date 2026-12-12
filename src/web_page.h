// The page the Cardputer serves to a phone at http://dreoremote.local/.
//
// It shows the heater buttons, the AC settings and the wake alarm, and calls
// the /api/ URLs in main.cpp. It asks for /api/state every 3 seconds, so
// changes made on the Cardputer show up on the phone.

#pragma once

const char WEB_PAGE[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-title" content="Remote">
<meta name="theme-color" content="#000000">
<title>Remote</title>
<style>
:root {
  color-scheme: dark;
  --bar: #1a222e;
  --cell: #2e3a4c;
  --text: #fff;
  --quiet: #96a2b2;
  --alarm: #ffb81c;
  --good: #48dc78;
  --bad: #ff6050;
  --power: #c42424;
  --on: #1c7844;
}
* { box-sizing: border-box; }
body {
  margin: 0 auto;
  max-width: 480px;
  padding: 12px 12px calc(12px + env(safe-area-inset-bottom));
  background: #000;
  color: var(--text);
  font: 16px -apple-system, system-ui, sans-serif;
  -webkit-user-select: none;
  user-select: none;
}
header { display: flex; justify-content: space-between; align-items: baseline; padding: 4px 4px 12px; }
#clock { font-size: 22px; font-weight: 700; }
#note { color: var(--good); }
body.offline #note { color: var(--bad); }
section { background: var(--bar); border-radius: 12px; padding: 12px; margin-bottom: 12px; }
h2 { margin: 0 0 10px; color: var(--quiet); font-size: 13px; font-weight: 600; text-transform: uppercase; letter-spacing: .05em; }
button {
  font: inherit; font-weight: 600; color: var(--text);
  background: var(--cell); border: 0; border-radius: 8px; padding: 12px 6px;
  touch-action: manipulation;
}
button:active { background: #fff; color: #000; }
button:disabled { opacity: .35; }
.grid { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; }
.wide { grid-column: span 2; }
.full { width: 100%; margin-top: 8px; }
.power { background: var(--power); }
.hint { margin: 10px 2px 0; color: var(--quiet); font-size: 13px; }
.label { margin: 12px 2px 4px; color: var(--quiet); font-size: 13px; }
.seg { display: flex; gap: 4px; }
.seg button { flex: 1; padding: 10px 2px; font-size: 14px; }
.seg button.on { background: var(--on); }
.toggles { margin-top: 12px; }
.temp { display: flex; align-items: center; justify-content: space-between; }
.temp button { width: 64px; height: 64px; font-size: 28px; }
.readout { text-align: center; }
#acTemp { font-size: 52px; font-weight: 700; }
.unit { font-size: 20px; vertical-align: top; }
#acStatus { color: var(--quiet); }
#alarmStatus { margin-bottom: 10px; color: var(--alarm); }
.preset { display: flex; align-items: center; gap: 8px; padding: 6px 0; }
.preset .name { flex: 1; font-weight: 600; }
.preset .heat { color: var(--quiet); font-size: 13px; width: 70px; }
.preset input {
  font: inherit; color: var(--text); background: var(--cell);
  border: 0; border-radius: 8px; padding: 8px; width: 96px;
}
.preset button { width: 72px; padding: 8px 4px; }
.preset button.on { background: var(--on); }
.preset.timer input { width: 56px; }
.preset.timer span:not(.name) { color: var(--quiet); }
#build { text-align: center; }
#build.ready { color: var(--good); }
</style>
</head>
<body>
<header><span id="clock">--:--</span><span id="note"></span></header>

<section>
  <h2>Heater</h2>
  <div class="grid">
    <button class="power wide" data-heater="power">Power</button>
    <button data-heater="temp_down">Temp &minus;</button>
    <button data-heater="temp_up">Temp +</button>
    <button data-heater="mode">Mode</button>
    <button data-heater="timer">Timer</button>
    <button data-heater="mute">Mute</button>
    <button data-heater="lights">Lights off</button>
  </div>
  <p class="hint">Power switches the heater on or off. The remote can't see which.</p>
</section>

<section>
  <h2>Air conditioner</h2>
  <div class="temp">
    <button id="acDown">&minus;</button>
    <div class="readout"><span id="acTemp">--</span><span class="unit">&deg;C</span><div id="acStatus"></div></div>
    <button id="acUp">+</button>
  </div>
  <button id="acPower" class="power full">Turn on</button>
  <div class="label">Mode</div>
  <div class="seg" id="acMode"></div>
  <div class="label">Fan</div>
  <div class="seg" id="acFan"></div>
  <div class="seg toggles">
    <button data-flag="swing">Swing</button>
    <button data-flag="light">Light</button>
    <button data-flag="turbo">Turbo</button>
  </div>
</section>

<section>
  <h2>Wake alarm</h2>
  <div id="alarmStatus"></div>
  <div id="presets"></div>
  <div class="preset timer">
    <span class="name">Timer</span>
    <input id="timerHours" type="number" min="0" max="23" inputmode="numeric"><span>h</span>
    <input id="timerMinutes" type="number" min="0" max="59" step="5" inputmode="numeric"><span>m</span>
    <button id="timerStart">Start</button>
  </div>
  <button id="alarmOff" class="full">No alarm</button>
  <p class="hint">Pick the alarm for the next morning. The heater gets Power an hour before the wake time, once. The timer sends Power after the hours and minutes you set, in place of the alarm.</p>
</section>

<p class="hint" id="build"></p>

<script>
const MODE_NAMES = ['Auto', 'Cool', 'Dry', 'Fan', 'Heat'];
const MODE_COLORS = ['#48dc78', '#5ab4ff', '#5adcdc', '#d6dee8', '#ff8c28'];
const FAN_NAMES = ['Auto', 'Low', 'Med', 'High'];
const $ = id => document.getElementById(id);

let state = null;
let pin = new URLSearchParams(location.search).get('pin') || localStorage.getItem('pin') || '';
if (pin) localStorage.setItem('pin', pin);

async function call(path, params = {}) {
  if (pin) params.pin = pin;
  try {
    const response = await fetch(path + '?' + new URLSearchParams(params), {method: 'POST'});
    if (response.status === 403) {
      pin = prompt('PIN') || '';
      localStorage.setItem('pin', pin);
      return;
    }
    document.body.classList.remove('offline');
    const body = await response.json();
    if (!response.ok) {
      $('note').textContent = body.error === 'no clock' ? 'The Cardputer has no clock yet' : 'Not accepted: ' + body.error;
      return;
    }
    show(body);
  } catch (error) {
    document.body.classList.add('offline');
    $('note').textContent = 'No connection';
  }
}

function makeButtons(parent, names, onClick) {
  names.forEach((name, value) => {
    const button = document.createElement('button');
    button.textContent = name;
    button.onclick = () => onClick(value);
    parent.appendChild(button);
  });
}

document.querySelectorAll('[data-heater]').forEach(button => {
  button.onclick = () => call('/api/heater', {button: button.dataset.heater});
});
makeButtons($('acMode'), MODE_NAMES, value => call('/api/ac', {mode: value}));
makeButtons($('acFan'), FAN_NAMES, value => call('/api/ac', {fan: value}));
document.querySelectorAll('[data-flag]').forEach(button => {
  button.onclick = () => call('/api/ac', {[button.dataset.flag]: state.ac[button.dataset.flag] ? 0 : 1});
});
$('acUp').onclick = () => call('/api/ac', {temp: state.ac.temp + 1});
$('acDown').onclick = () => call('/api/ac', {temp: state.ac.temp - 1});
$('acPower').onclick = () => call('/api/ac', {power: state.ac.power ? 0 : 1});
$('alarmOff').onclick = () => call('/api/alarm', {preset: -1});
$('timerStart').onclick = () => {
  const minutes = (parseInt($('timerHours').value) || 0) * 60 + (parseInt($('timerMinutes').value) || 0);
  if (minutes > 0) call('/api/timer', {minutes});
};

function makePresetRows(presets) {
  presets.forEach((preset, index) => {
    const row = document.createElement('div');
    row.className = 'preset';
    row.innerHTML = '<span class="name"></span><input type="time" step="300"><span class="heat"></span><button></button>';
    row.querySelector('.name').textContent = preset.name;
    row.querySelector('input').onchange = event => call('/api/wake', {preset: index, time: event.target.value});
    row.querySelector('button').onclick = () => call('/api/alarm', {preset: index});
    $('presets').appendChild(row);
  });
}

function show(s) {
  if (!state) {
    makePresetRows(s.presets);
    $('timerHours').value = Math.floor(s.timerMinutes / 60);
    $('timerMinutes').value = s.timerMinutes % 60;
  }
  state = s;

  $('clock').textContent = s.clock || '--:--';
  $('note').textContent = s.sent ? 'Sent ' + s.sent : '';

  const ac = s.ac;
  $('acTemp').textContent = ac.temp;
  $('acTemp').style.color = ac.power ? MODE_COLORS[ac.mode] : 'var(--quiet)';
  $('acStatus').textContent = MODE_NAMES[ac.mode] + (ac.power ? ', on' : ', off');
  $('acPower').textContent = ac.power ? 'Turn off' : 'Turn on';
  $('acUp').disabled = ac.mode === 0 || ac.temp >= 30;
  $('acDown').disabled = ac.mode === 0 || ac.temp <= 16;
  [...$('acMode').children].forEach((button, value) => button.classList.toggle('on', value === ac.mode));
  [...$('acFan').children].forEach((button, value) => {
    button.classList.toggle('on', value === ac.fan);
    button.disabled = ac.mode === 2;
  });
  document.querySelectorAll('[data-flag]').forEach(button => {
    button.classList.toggle('on', ac[button.dataset.flag]);
  });

  [...$('presets').children].forEach((row, index) => {
    const preset = s.presets[index];
    const input = row.querySelector('input');
    if (document.activeElement !== input) input.value = preset.wake;
    row.querySelector('.heat').textContent = 'heat ' + preset.heat;
    const button = row.querySelector('button');
    button.textContent = index === s.armed ? 'Picked' : 'Pick';
    button.classList.toggle('on', index === s.armed);
  });
  const timerOn = s.armed === s.presets.length;
  $('timerStart').textContent = timerOn ? 'Restart' : 'Start';
  $('timerStart').classList.toggle('on', timerOn);
  if (timerOn) {
    $('alarmStatus').textContent = 'Timer, heater on ' + s.armedAt;
  } else if (s.armed >= 0) {
    const when = s.armedAt ? 'heater on ' + s.armedAt : 'waiting for the clock';
    $('alarmStatus').textContent = s.presets[s.armed].name + ' alarm, ' + when;
  } else if (s.lastAlarm) {
    $('alarmStatus').textContent = 'Sent Power at ' + s.lastAlarm + '. No alarm picked.';
  } else {
    $('alarmStatus').textContent = 'No alarm picked.';
  }

  const build = s.build ? 'Build ' + s.build : 'Build from a computer';
  const UPDATE_TEXT = {
    checking: 'Checking GitHub for a new build.',
    downloading: 'Saving build ' + s.newest + ' to the SD card.',
    current: 'This is the newest build.',
    ready: 'Build ' + s.onCard + ' is on the SD card. Install DreoRemote.bin from Launcher\'s SD menu.',
    nocard: 'Build ' + s.newest + ' is on GitHub. Put an SD card in to get it.',
    failed: 'The last update check failed.',
  };
  const ready = s.update === 'ready' && s.onCard > s.build;
  $('build').textContent = build + '. ' + (UPDATE_TEXT[s.update] || '');
  $('build').classList.toggle('ready', ready);
}

call('/api/state');
setInterval(() => { if (!document.hidden) call('/api/state'); }, 3000);
document.addEventListener('visibilitychange', () => { if (!document.hidden) call('/api/state'); });
</script>
</body>
</html>
)HTML";
