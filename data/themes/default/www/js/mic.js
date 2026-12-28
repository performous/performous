// Performous's web microphone: the page's script (mic.html)
'use strict';
window.webmikeStarted = true;
document.getElementById('early').remove();
const $ = (id) => document.getElementById(id);
const t0 = performance.now();
const logLines = [];
let ws = null, linkUp = false;

function log(msg, toGame = true) {
  const line = `${((performance.now() - t0) / 1000).toFixed(2).padStart(7)}  ${msg}`;
  logLines.push(line);
  if (logLines.length > 300) logLines.shift();
  if ($('logSheet').classList.contains('open')) showLog();
  if (toGame && linkUp) ws.send(JSON.stringify({ t: 'log', msg }));
}
function showLog() { $('log').textContent = logLines.join('\n'); }

// ---------- Popups ----------

let openSheet = null;
function openPopup(id) {
  closePopup(true);
  openSheet = $(id);
  openSheet.classList.add('open');
  if (id === 'logSheet') showLog();
  (openSheet.querySelector('.close') || openSheet.querySelector('input'))?.focus();
}
// The first-time prompt, closed any way, keeps what it shows (finishSetup closes it with force)
function closePopup(force = false) {
  if (!openSheet) return;
  if (openSheet.id === 'setupSheet' && !force) { finishSetup(); return; }
  openSheet.classList.remove('open');
  openSheet = null;
}
document.querySelectorAll('[data-open]').forEach((b) => { b.onclick = () => openPopup(b.dataset.open); });
document.querySelectorAll('.sheet').forEach((s) => {
  s.addEventListener('click', (e) => { if (e.target === s || e.target.closest('.close')) closePopup(); });
});
document.addEventListener('keydown', (e) => { if (e.key === 'Escape') closePopup(); });

// ---------- Check lists ----------

// A row: its state, the label, a detail, and a Retry button when retrying could help. The states: 'ok'; 'wait'; 'bad', the
// microphone cannot work without it; 'warn', it can, so neither the buttons' badges nor the microphone show it as a failure
function setItem(li, state, detail, retry) {
  li.className = state;
  const label = document.createElement('span');
  label.className = 'label';
  label.textContent = li.dataset.label;
  li.replaceChildren(label);
  if (retry && (state === 'bad' || state === 'warn')) {
    const b = document.createElement('button');
    b.className = 'pill retry';
    b.textContent = 'Retry';
    b.onclick = () => { closePopup(); refused = false; switchOn(); };
    li.append(b);
  }
  if (detail) { const s = document.createElement('span'); s.className = 'detail'; s.textContent = detail; li.append(s); }
}
function item(list, label, state, detail, retry) {
  const li = document.createElement('li');
  li.dataset.label = label;
  setItem(li, state, detail, retry);
  $(list).append(li);
  return li;
}
function setBadge(id, state) {
  const b = $(id);
  b.className = 'badge ' + state;
  b.textContent = { ok: '✓', bad: '✗', wait: '…', none: '•' }[state];
}

// ---------- Browser checks ----------

const report = { t: 'checks', ua: navigator.userAgent, page: location.protocol, checks: {} };
let browserWorks = true;
function check(name, ok, detail = '', needed = true) {
  report.checks[name] = ok;
  item('checks', name, ok ? 'ok' : needed ? 'bad' : 'warn', detail);
  if (needed && !ok) browserWorks = false;
  setBadge('browserBadge', browserWorks ? 'ok' : 'bad');
  return ok;
}

// To Performous, before there is any connection, so that a browser that fails early still says why
// (window.webmikePost is the ES5 bootstrap's, which also reports script errors)
const postReport = window.webmikePost;
window.addEventListener('unhandledrejection', (e) => postReport({ t: 'error', msg: 'unhandled: ' + (e.reason?.message || e.reason) }));

// The standard microphone API, or the prefixed one of older browsers
const legacyGetUserMedia = navigator.getUserMedia || navigator.webkitGetUserMedia || navigator.mozGetUserMedia;
const micApi = navigator.mediaDevices?.getUserMedia ? 'navigator.mediaDevices.getUserMedia'
  : legacyGetUserMedia ? 'legacy navigator.getUserMedia' : '';
function getMicrophone(constraints) {
  if (navigator.mediaDevices?.getUserMedia) return navigator.mediaDevices.getUserMedia(constraints);
  if (legacyGetUserMedia) return new Promise((ok, fail) => legacyGetUserMedia.call(navigator, constraints, ok, fail));
  return Promise.reject(new Error(window.isSecureContext
    ? 'this browser has no microphone API'
    : `the browser offers the microphone only to https:// pages, and this one is ${location.protocol}//`));
}

check('JavaScript, with modern syntax (ES2020)', true, 'this script parsed and ran');
check('Secure context (needed for the microphone)', window.isSecureContext, location.protocol + '//' + location.host);
check('Microphone API (getUserMedia)', !!micApi, micApi || (window.isSecureContext ? 'missing' : 'hidden: not a secure context'));
const AC = window.AudioContext || window.webkitAudioContext;
check('Web Audio (AudioContext)', !!AC, AC && !window.AudioContext ? 'prefixed only: webkitAudioContext' : '');
check('AudioWorklet', typeof AudioWorkletNode !== 'undefined');
check('WebSocket', typeof WebSocket !== 'undefined');
const bigInts = check('BigInt and 64-bit DataView (pitch packets)', typeof BigInt === 'function' && typeof DataView.prototype.setBigInt64 === 'function');

// A pitch packet: u8 1, u8 1, u16 frames, u32 the first frame's number, then for each frame i64 µs, f32 Hz, f32 dB;
// little-endian
function encodePitch(firstSeq, frames) {
  const b = new ArrayBuffer(8 + 16 * frames.length), v = new DataView(b);
  v.setUint8(0, 1); v.setUint8(1, 1); v.setUint16(2, frames.length, true); v.setUint32(4, firstSeq >>> 0, true);
  frames.forEach((f, i) => {
    const o = 8 + 16 * i;
    v.setBigInt64(o, BigInt(Math.round(f.us)), true);
    v.setFloat32(o + 8, f.hz, true);
    v.setFloat32(o + 12, f.db, true);
  });
  return b;
}
const hex = (bytes) => [...bytes].map((b) => b.toString(16).padStart(2, '0')).join('');
check('Pitch packets come out right',
  bigInts && hex(new Uint8Array(encodePitch(41, [{ us: 1000000, hz: 220, db: -30.5 }, { us: 1010000, hz: 0, db: -200 }]))) ===
  '010102002900000040420f000000000000005c430000f4c150690f000000000000000000000048c3');
check('Screen Wake Lock', 'wakeLock' in navigator, 'wakeLock' in navigator ? '' : 'optional: without it, the screen may turn off while singing', false);
postReport(report);

// ---------- Session ----------

// The address Performous shows ends in #CODE; after it, &autostart and &mutetest are for testing (see the end)
const hashParts = location.hash.slice(1).split('&');
const code = /^[0-9A-Za-z]+$/.test(hashParts[0]) ? hashParts[0].toUpperCase() : '';
window.addEventListener('hashchange', () => location.reload());  // The new code, opened in the same tab
let colour = '';  // The colour Performous gave this microphone, "#rrggbb"; '' while not connected
let place = '';   // "2 of 4": its microphone in Performous, while connected
// This page's own id, so that it gets its microphone back when it connects again. One per tab (and kept when the tab
// reloads): two tabs are two microphones, rather than taking one from each other. The name and colour are kept for all.
const kept = (store, k, v) => { try { if (v === undefined) return store.getItem(k); store.setItem(k, v); } catch {} return null; };
const phoneId = kept(sessionStorage, 'webmike.phone') || Math.random().toString(36).slice(2) + Math.random().toString(36).slice(2);
kept(sessionStorage, 'webmike.phone', phoneId);
// Whether to ask singers for their name. We can't really use this in Performous ... yet
const USE_NAMES = false;
const DEFAULT_NAME = 'User Nickname';
$('name').value = (USE_NAMES && kept(localStorage, 'webmike.name')) || DEFAULT_NAME;
$('name').hidden = $('setupNameRow').hidden = !USE_NAMES;
if (USE_NAMES) $('setupTitle').textContent = "Who's singing?";
$('name').addEventListener('change', () => kept(localStorage, 'webmike.name', $('name').value));

// The colours offered, from Performous (/suggest, with the code): {bright: [[name, "#rrggbb"], ...], pastel: [...]}.
// Performous gives the colour chosen, or the nearest one distinct from the other microphones'. The choice is kept in
// this browser, as the name is.
const isColour = (c) => /^#[0-9a-f]{6}$/.test(c || '');
let chosen = isColour(kept(localStorage, 'webmike.colour')) ? kept(localStorage, 'webmike.colour') : '';
let palette = null;
let setupColour = '';  // Picked in the first-time prompt; Performous's suggestion at first
const colourName = (c) => Object.values(palette || {}).flat().find(([, hex]) => hex === c)?.[0] || c;

// Fills a 1x1 canvas with a singer's colour ('' for none). They are the colours shown in the game, so they must look the
// same in every theme, but Samsung Internet's dark mode darkens the colours in CSS and SVG, and ignores color-scheme.
// It leaves canvases alone, and SVG floods (#mineFill in mic.html, for the switch and the level).
function paint(canvas, hex) {
  const g = canvas.getContext('2d');
  g.clearRect(0, 0, 1, 1);
  if (!hex) return;
  g.fillStyle = hex;
  g.fillRect(0, 0, 1, 1);
}

// Swatches in #<prefix>bright and #<prefix>pastel, which call pick(colour)
function swatches(prefix, pick) {
  for (const [group, list] of Object.entries(palette)) {
    $(prefix + group).replaceChildren(...list.map(([name, hex]) => {
      const b = document.createElement('button');
      b.type = 'button';
      b.style.background = hex;  // Behind the canvas, whose edge can be a fraction of a pixel short
      const c = document.createElement('canvas');
      c.width = c.height = 1;
      paint(c, hex);
      b.append(c);
      b.dataset.colour = hex;
      b.title = name;
      b.setAttribute('aria-label', name);
      b.addEventListener('click', () => pick(hex));
      return b;
    }));
  }
}
function mark(prefix, hex) {
  for (const b of document.querySelectorAll(`#${prefix}bright button, #${prefix}pastel button`)) b.setAttribute('aria-pressed', String(b.dataset.colour === hex));
}

async function loadPalette() {
  if (palette || !code) return;
  let m;
  try {
    const r = await fetch('/suggest', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ code, phone: phoneId }) });
    if (r.status === 403) { wrongCode = true; render(); }
    if (!r.ok) throw new Error(wrongCode ? 'wrong code' : `HTTP ${r.status}`);
    m = await r.json();
  } catch (e) {
    log(`no colours from Performous: ${e.message}`, false);
    return;
  }
  palette = { bright: m.bright || [], pastel: m.pastel || [] };
  const suggested = isColour(m.colour) ? m.colour : '';
  // Only if every colour of the palette was too near another microphone's: then the suggestion is none of them
  if (suggested && !Object.values(palette).flat().some(([, hex]) => hex === suggested)) palette.bright.unshift(['Suggested', suggested]);
  log(`colours from Performous: ${suggested ? 'suggests ' + suggested : 'no microphone free'}`, false);
  swatches('session-', choose);
  swatches('setup-', (hex) => { setupColour = hex; mark('setup-', hex); });
  setupColour ||= chosen || suggested;
  mark('setup-', setupColour);
  $('sessionColours').hidden = $('setupColours').hidden = false;
  showColour();
  if (!USE_NAMES && !chosen && !started) { openPopup('setupSheet'); $('setupDone').focus(); }
}

// The first time: a colour, once Performous has said which there are (loadPalette()); with USE_NAMES, a name too
$('setupName').value = $('name').value;
$('setupName').addEventListener('focus', () => $('setupName').select());  // Typing replaces it
$('setupName').addEventListener('keydown', (e) => { if (e.key === 'Enter') finishSetup(); });
$('setupDone').addEventListener('click', () => finishSetup());
function finishSetup() {
  if (USE_NAMES) {
    $('name').value = $('setupName').value.trim() || $('name').value;
    kept(localStorage, 'webmike.name', $('name').value);
  }
  if (setupColour) choose(setupColour);
  closePopup(true);
  log(`first time: ${$('name').value}, ${setupColour || 'no colour'}`, false);
}
if (USE_NAMES && code && !kept(localStorage, 'webmike.name')) openPopup('setupSheet');
loadPalette();

function choose(hex) {
  chosen = hex;
  kept(localStorage, 'webmike.colour', hex);
  showColour();
  if (linkUp) ws.send(JSON.stringify({ t: 'colour', colour: hex }));
}
// The colour Performous gave (nothing while not connected): on the switch while live, the swatch and the pitch trace
function given(c) {
  colour = isColour(c) ? c : '';
  if (colour) document.documentElement.style.setProperty('--mine', colour);
  else document.documentElement.style.removeProperty('--mine');
  paint($('swatch'), colour);
  showColour();
}
function showColour() {
  mark('session-', chosen);
  $('colourNote').textContent = colour && chosen && colour !== chosen
    ? `${colourName(chosen)} is too like another microphone's colour, so Performous gave this one the nearest that is not.` : '';
}

let ctx, stream, wakeLock, watchdog, reconnectTimer;
let on = false, started = false, starting = false;
let refusal = null, refused = false;  // Performous's error when it turned this phone away; final: do not try again
let wrongCode = false;  // Performous makes a new code each time it starts
let gaveWay = false;  // Idle, so Performous gave this phone's microphone to another: off until the switch is tapped
let lastPing = 0, seq = 0, lastFrame = 0, stallReported = false, level = 0, note = '';
let pending = [];           // frames not sent yet, {us, hz, db}
const trace = [];           // {ms, hz}, the last 6 s
const steps = {};
// Steps that a Retry can fix: a permission granted since, a file that failed to load, Performous back again
const RETRYABLE = new Set(['Microphone', 'Audio analysis', 'Screen kept on', 'Connection to Performous', 'Microphone in Performous']);

function step(name, state, detail) {
  $('notStarted')?.remove();
  if (!steps[name]) steps[name] = item('session', name, state, detail, RETRYABLE.has(name));
  else setItem(steps[name], state, detail, RETRYABLE.has(name));
  steps[name].dataset.state = state;
  render();
}
const anyStep = (state) => Object.values(steps).some((li) => li.dataset.state === state);

// The switch: off at first; the first time on starts everything, after that it mutes and unmutes
const track = () => stream?.getAudioTracks()[0];
function switchOn() {
  on = true;
  if (gaveWay) gaveWay = refused = false;
  if (track()) track().enabled = true;
  pending = [];
  sendState();
  render();
  run();
}
function switchOff() {
  on = false;
  if (track()) track().enabled = false;
  sendState();
  render();
}
function toggle() { if (on) switchOff(); else switchOn(); }
$('switch').addEventListener('click', toggle);
$('switch').addEventListener('keydown', (e) => { if (e.key === ' ' || e.key === 'Enter') { e.preventDefault(); toggle(); } });

function sendState() {
  if (linkUp) ws.send(JSON.stringify({ t: 'state', muted: !on }));
}

// What the microphone and the status line show
function render() {
  const live = on && linkUp && performance.now() - lastFrame < 1000;
  const mic = $('mic');
  mic.classList.toggle('on', on);
  mic.classList.toggle('error', on && anyStep('bad'));
  mic.classList.toggle('live', live && !anyStep('bad'));
  mic.classList.toggle('connecting', on && !live && !anyStep('bad'));
  $('switch').setAttribute('aria-checked', String(on));
  const bad = Object.entries(steps).find(([, li]) => li.dataset.state === 'bad');
  $('status').textContent =
    !code ? 'Open the address that Performous shows, or scan its code' :
    wrongCode ? 'Performous has a new code: scan it again' :
    !on && !started ? 'Tap the switch to start' :
    gaveWay ? 'Idle, so another phone has your microphone. Tap the switch to rejoin' :
    !on ? (linkUp ? 'Muted' : 'Muted, not connected') :
    bad ? `${bad[0]} failed: see Session` :
    live ? 'Live' : 'Connecting…';
  setBadge('sessionBadge', !Object.keys(steps).length ? 'none' : anyStep('bad') ? 'bad' : linkUp && started ? 'ok' : 'wait');
}

async function run() {
  if (starting) return;
  starting = true;
  try { await start(); } catch (e) {
    const msg = `${e.name || 'Error'}: ${e.message || e}`;
    log('error: ' + msg);
    postReport({ t: 'error', msg: 'start failed: ' + msg });
  } finally { starting = false; render(); }
}

// Each part is done once; what failed is tried again by the next run()
async function start() {
  // 1. Microphone, with the browser's voice processing off
  if (!stream) {
    step('Microphone', 'wait');
    try {
      stream = await getMicrophone({
        audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false, channelCount: 1 },
      });
    } catch (e) {
      const hint = e.name === 'NotAllowedError' ? ' (if the browser stopped asking, allow the microphone in its site settings)' : '';
      step('Microphone', 'bad', `${e.name}: ${e.message}${hint}`);
      throw e;
    }
    const t = track();
    t.enabled = on;
    step('Microphone', 'ok', t.label);
    log('track settings ' + JSON.stringify(t.getSettings()), false);
    t.onended = () => { log('microphone track ended'); stream = null; step('Microphone', 'bad', 'the microphone stopped'); };
    t.onmute = () => log('microphone track muted (by the system)');
    t.onunmute = () => log('microphone track unmuted');
  }

  // 2. Audio graph: microphone -> pitch worklet (-> silent output, so every browser keeps it running). Kept only
  //    once all of it works: a half-made one (the worklet failed to load, say) is closed, and the next run tries again
  if (!ctx) {
    step('Audio analysis', 'wait');
    const c = new AC({ latencyHint: 'interactive' });
    try {
      await c.audioWorklet.addModule('mic-worklet.js');
      const node = new AudioWorkletNode(c, 'pitch');
      const mute = c.createGain();
      mute.gain.value = 0;
      c.createMediaStreamSource(stream).connect(node).connect(mute).connect(c.destination);
      node.port.onmessage = (e) => onFrame(e.data);
      log('audio context ' + c.state + ', resuming', false);
      await Promise.race([c.resume(), new Promise((_, fail) =>
        setTimeout(() => fail(new Error(`the audio context did not start (state ${c.state})`)), 3000))]);
    } catch (e) {
      c.close().catch(() => {});
      step('Audio analysis', 'bad', `${e.name}: ${e.message}`);
      throw e;
    }
    ctx = c;
    step('Audio analysis', 'ok', `${ctx.sampleRate} Hz, baseLatency ${fmtS(ctx.baseLatency)}, outputLatency ${fmtS(ctx.outputLatency)}`);
    ctx.onstatechange = () => log('audio context ' + ctx.state);
  }

  // 3. Keep the screen on
  if ('wakeLock' in navigator && !wakeLock) {
    try {
      wakeLock = await navigator.wakeLock.request('screen');
      step('Screen kept on', 'ok');
      wakeLock.onrelease = () => { wakeLock = null; log('wake lock released'); };
    } catch (e) { step('Screen kept on', 'warn', `optional: the screen may turn off while singing (${e.name}: ${e.message})`); }
  }

  started = true;
  if (!ws) connect();
}
const fmtS = (s) => (typeof s === 'number' ? (s * 1000).toFixed(1) + ' ms' : 'n/a');

// 4. The connection to Performous: a WebSocket back to the server that sent this page. Muted or not, it stays
//    connected, and connects again when the connection is lost.
function connect() {
  clearTimeout(reconnectTimer);
  reconnectTimer = null;
  if (!code) {
    step('Microphone in Performous', 'bad', 'this address has no code: open the address that Performous shows, or scan its code');
    return;
  }
  const url = `wss://${location.host}/mic`;
  step('Connection to Performous', 'wait');
  step('Microphone in Performous', 'wait');
  refusal = null;
  const sock = ws = new WebSocket(url);
  sock.binaryType = 'arraybuffer';
  sock.onopen = () => {
    step('Connection to Performous', 'ok', url);
    sock.send(JSON.stringify({ t: 'hello', code, name: $('name').value, phone: phoneId, colour: chosen || undefined }));
    lastPing = performance.now();
    clearInterval(watchdog);
    watchdog = setInterval(tick, 500);
  };
  sock.onerror = () => log('WebSocket error', false);
  sock.onclose = (e) => {
    if (ws !== sock) return;
    log(`connection closed (${e.code})`, false);
    clearInterval(watchdog);
    ws = null;
    const was = linkUp;
    linkUp = false;
    given('');
    place = '';
    $('welcome').textContent = '';
    if (!refusal) step('Connection to Performous', 'bad', was ? 'the connection was lost' : 'could not connect to Performous');
    if (steps['Microphone in Performous'].dataset.state !== 'bad') step('Microphone in Performous', 'wait');
    reconnectLater();
  };
  sock.onmessage = (e) => onMessage(JSON.parse(e.data));
}

function reconnectLater() {
  if (!started || reconnectTimer || refused) return;
  log('connecting again in 3 s', false);
  reconnectTimer = setTimeout(() => { reconnectTimer = null; if (!ws) connect(); }, 3000);
}

function tick() {
  if (performance.now() - lastPing > 3000) {
    log('no ping from Performous for 3 s', false);
    ws?.close();
    return;
  }
  if (on && performance.now() - lastFrame > 2000 && !stallReported) {
    stallReported = true;
    const t = track();
    log(`no audio frames for 2 s: audio context ${ctx ? ctx.state : 'not created'}, ` +
      `microphone ${t ? t.readyState + (t.muted ? ', muted' : '') : 'none'}, page ${document.visibilityState}`);
    if (ctx?.state === 'suspended') ctx.resume().catch(() => {});
  }
  render();
}

function onMessage(m) {
  if (m.t === 'ping') {
    lastPing = performance.now();
    ws.send(JSON.stringify({ t: 'pong', id: m.id, t1: m.t1 }));
  } else if (m.t === 'welcome') {
    linkUp = true;
    log(`welcome: microphone ${m.slot} of ${m.slots}, ${m.colour}${chosen ? ', asked for ' + chosen : ''}`, false);
    given(m.colour);
    loadPalette();
    $('welcome').textContent = `Microphone ${m.slot} of ${m.slots}`;
    place = `${m.slot} of ${m.slots}`;
    step('Microphone in Performous', 'ok', `${place}, shown in ${m.colour}`);
    sendState();
  } else if (m.t === 'colour') {
    log(`colour ${m.colour}, asked for ${chosen}`, false);
    given(m.colour);
    if (place) step('Microphone in Performous', 'ok', `${place}, shown in ${m.colour}`);
  } else if (m.t === 'error') {
    log('Performous: ' + m.msg, false);
    refusal = m;
    refused = m.final;
    gaveWay = !!m.idle;
    wrongCode = !!m.wrongCode;
    if (gaveWay || wrongCode) {
      switchOff();
      wakeLock?.release().catch(() => {});  // The phone may go to sleep now
    }
    step('Microphone in Performous', 'bad', m.msg);
  } else if (m.t === 'stats') {
    const rtt = typeof m.rttMs === 'number' && m.rttMs >= 0 ? m.rttMs.toFixed(1) + ' ms' : '?';
    $('stats').textContent = `Performous receives ${m.fps} frames/s, missed ${m.lost} · round trip ${rtt}`;
  }
}

// 5. Frames from the worklet: 100 a second, sent two at a time; nothing when muted, or when the connection is
//    backed up (what is late is no use).
function onFrame({ c, hz, db, peak }) {
  // The context's clock to performance.now(), in µs: when the browser processed the samples
  const us = (performance.now() - (ctx.currentTime - c / ctx.sampleRate) * 1000) * 1000;
  lastFrame = performance.now();
  if (stallReported) { stallReported = false; log('audio frames again'); }
  if (!on) { show(0, -200); return; }
  pending.push({ us, hz, db });
  seq++;
  if (pending.length >= 2) {
    if (linkUp && ws.bufferedAmount < 4096) ws.send(encodePitch(seq - pending.length, pending));
    pending = [];
  }
  show(hz, peak);
}

const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const WAVES = [['w0l', 'w0r'], ['w1l', 'w1r'], ['w2l', 'w2r']];
let lastShown = 0;
function show(hz, peak) {
  const now = performance.now();
  trace.push({ ms: now, hz });
  while (trace.length && trace[0].ms < now - 6000) trace.shift();
  if (now - lastShown < 50) return;
  lastShown = now;
  if (hz) {
    const n = Math.round(12 * Math.log2(hz / 440) + 69);
    note = NOTE_NAMES[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
  } else note = '';
  level = Math.max(0, Math.min(1, peak / 43 + 1));  // As on Performous's practice screen
  $('note').textContent = note;
  WAVES.forEach((pair, i) => {
    const o = Math.max(0, Math.min(1, (level - i * 0.25) / 0.25));
    for (const id of pair) $(id).style.opacity = o;
  });
  if ($('pitchSheet').classList.contains('open')) {
    $('bigNote').textContent = note || '-';
    $('hz').textContent = hz ? hz.toFixed(1) + ' Hz' : '';
    $('level').firstElementChild.style.width = (level * 100) + '%';
    draw(now);
  }
}

function draw(now) {
  const cv = $('trace'), dpr = devicePixelRatio || 1;
  const w = cv.clientWidth * dpr, h = cv.clientHeight * dpr;
  if (cv.width !== w || cv.height !== h) { cv.width = w; cv.height = h; }
  const g = cv.getContext('2d');
  g.clearRect(0, 0, w, h);
  const lo = Math.log2(70), hi = Math.log2(1000);
  g.fillStyle = colour || getComputedStyle(document.body).color;
  for (const p of trace) {
    if (!p.hz) continue;
    const x = w - ((now - p.ms) / 6000) * w, y = h - ((Math.log2(p.hz) - lo) / (hi - lo)) * h;
    g.fillRect(x - 1.5 * dpr, y - 1.5 * dpr, 3 * dpr, 3 * dpr);
  }
}

document.addEventListener('visibilitychange', async () => {
  log('page ' + document.visibilityState);
  if (document.visibilityState === 'visible' && started && !gaveWay && !wakeLock && 'wakeLock' in navigator) {
    try { wakeLock = await navigator.wakeLock.request('screen'); step('Screen kept on', 'ok'); } catch {}
  }
});

render();

// For testing with a headless browser: &autostart turns it on; &mutetest also mutes it 3 s later, and unmutes it
// 3 s after that; &open=<popup id> opens a popup (for screenshots)
const opening = [...document.querySelectorAll('.sheet')].find((sheet) => hashParts.includes('open=' + sheet.id));
if (opening) openPopup(opening.id);
if (hashParts.includes('autostart')) {
  switchOn();
  if (hashParts.includes('mutetest')) {
    setTimeout(switchOff, 3000);
    setTimeout(switchOn, 6000);
  }
}
