// PickMate web app. Plain script, no build step, so the same files can live inside the ESP32.
// It talks to /api/* on the board, or on the laptop simulator (firmware/sim), which runs the same core.
//
// The machine it shows: magazine A and magazine B each drop screws one at a time past an exit
// sensor onto a belt, and the belt carries them to the box. An order is: one magazine, one number.
(function () {
'use strict';

const $ = (s, r) => (r || document).querySelector(s);
const $$ = (s, r) => Array.from((r || document).querySelectorAll(s));
const esc = s => String(s == null ? '' : s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const store = {
  get(k) { try { return localStorage.getItem(k); } catch (e) { return null; } },
  set(k, v) { try { v == null ? localStorage.removeItem(k) : localStorage.setItem(k, v); } catch (e) { /* private mode: carry on without */ } },
};
const cache = new WeakMap();
function html(el, s) { if (cache.get(el) !== s) { cache.set(el, s); el.innerHTML = s; } }
function text(el, s) { s = String(s); if (el.textContent !== s) el.textContent = s; }
const calm = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;

// ================================================================ talking to the machine
const T = { mode: 'search', base: '', fails: 0, gen: 0 };   // mode: search | board | laptop
function timedFetch(url, opt, ms) {
  const c = new AbortController(), t = setTimeout(() => c.abort(), ms);
  return fetch(url, Object.assign({ signal: c.signal, cache: 'no-store' }, opt)).finally(() => clearTimeout(t));
}
async function api(method, path, body) {
  // text/plain keeps the browser from sending a preflight request the board would have to answer
  const res = await timedFetch(T.base + path, { method, body: body ? JSON.stringify(body) : undefined, headers: body ? { 'Content-Type': 'text/plain' } : undefined }, 4000);
  const raw = await res.text();
  if (/\.csv$/.test(path)) return raw;
  let j;
  try { j = JSON.parse(raw); } catch (e) { throw new Error('The machine sent an answer this page could not read'); }
  if (res.status !== 200 || j.ok === false) throw new Error(j.error || 'The machine refused that');
  return j;
}
async function probe(base) {
  try {
    const r = await timedFetch(base + '/api/info', {}, 1800);
    const j = await r.json();
    return j && j.name === 'PickMate' ? j : null;
  } catch (e) { return null; }
}

let S = null, H = { hist: [], moves: [] }, C = null, LOG = [], seq = 0, histN = -1, cfgN = -1;
function resetState() { S = null; H = { hist: [], moves: [] }; C = null; LOG = []; seq = 0; histN = -1; cfgN = -1; T.fails = 0; T.gen++; }
async function useBoard(base, info) {
  clearTimeout(searchTimer);
  resetState();
  T.base = base; T.mode = info.sim ? 'laptop' : 'board';
  try { await api('POST', '/api/control', { action: 'time', epoch: Math.floor(Date.now() / 1000) }); } catch (e) { /* the clock is a nicety */ }
  poll(T.gen);
}
// Look for a machine: the address typed earlier, then whoever served this page, then the board's own network.
let searchTimer = 0;
async function search() {
  const list = [];
  const saved = store.get('pm.base');
  if (saved) list.push(saved);
  if (/^https?:$/.test(location.protocol)) list.push('');
  if (location.protocol !== 'https:') list.push('http://192.168.4.1');
  for (const base of list) {
    const info = await probe(base);
    if (T.mode !== 'search') return;
    if (info) { await useBoard(base, info); return; }
  }
  searchTimer = setTimeout(search, 2500);
}
async function connectTo(typed) {
  let base = (typed || '').trim().replace(/\/+$/, '');
  if (base && !/^https?:\/\//.test(base)) base = 'http://' + base;
  const info = await probe(base);
  if (!info) { toast('No PickMate answered at ' + (base || 'this address') + '. Check the Wi-Fi and the address.', true); return; }
  store.set('pm.base', base || null);
  await useBoard(base, info);
  toast(info.sim ? 'Connected to the simulator' : 'Connected to the board');
}

async function poll(gen) {
  if (gen !== T.gen) return;
  try {
    const s = await api('GET', '/api/state?since=' + seq);
    if (gen !== T.gen) return;
    T.fails = 0;
    onState(s);
  } catch (e) {
    if (gen !== T.gen) return;
    if (++T.fails >= 3) renderChrome();
  }
  setTimeout(() => poll(gen), S && (S.m.active || S.queue.length || (S.m.run || []).some(Boolean)) ? 250 : 800);
}
function onState(s) {
  if (s.seq < seq) { LOG = []; seq = 0; }          // the board restarted
  for (const e of s.ev) if (e.s > seq) LOG.push({ s: e.s, l: e.l, x: e.x, at: Date.now() - (s.up - e.t) });
  if (LOG.length > 80) LOG = LOG.slice(-80);
  seq = Math.max(seq, s.seq);
  const prev = S; S = s;
  if (s.histN !== histN) { histN = s.histN; loadHistory(); }
  if (s.cfgN !== cfgN) { cfgN = s.cfgN; loadConfig(); }
  render(prev);
}
async function loadHistory() { try { H = await api('GET', '/api/history'); if (S) render(S); } catch (e) { histN = -1; } }
async function loadConfig() { try { C = await api('GET', '/api/config'); renderConfig(); if (S) render(S); } catch (e) { cfgN = -1; } }
async function act(path, body, done) {
  try {
    const r = await api('POST', path, body);
    if (done) toast(done);
    try { onState(await api('GET', '/api/state?since=' + seq)); } catch (e) { /* the poll will catch up */ }
    if (/stock|sku|bay/.test(path)) loadHistory();
    return r;
  } catch (e) { toast(e.name === 'AbortError' || e instanceof TypeError ? 'The machine did not answer. Check the connection.' : e.message, true); return null; }
}

// ================================================================ words
const RESULT = {
  ok: ['Correct count', 'good'], unverified: ['Correct count', 'good'], short: ['Too few', 'bad'], over: ['Too many', 'bad'],
  mismatch: ['Recount needed', 'bad'], aborted: ['Stopped early', 'warn'],
};
const LET = ['A', 'B'];
// What each magazine's own sensor sees right now, whichever header it is plugged into.
const eyes = m => m.eye || [m.ir[1], m.ir[2]];
// True when that magazine is set to run without a sensor and count by the turns of its dropper.
const blind = i => !!C && C.cfg[i === 0 ? 'sensorA' : 'sensorB'] === 4;
// Which screw each magazine holds. The settings store it as a position in the screw list, counted from 1.
function magazines(s) {
  const c = C ? C.cfg : { magazineA: 1, magazineB: 2 };
  const at = n => s.skus.find(k => k.slot === n - 1) || (s.skus.length && s.skus[0].slot === undefined ? s.skus[n - 1] : null) || null;
  return [c.magazineA, c.magazineB].map((n, i) => ({ i, L: LET[i], sku: n > 0 ? at(n) : null }));
}
function magOf(s, id) { const m = magazines(s).find(x => x.sku && x.sku.id === id); return m ? m.L : ''; }
const skuName = id => { const k = S && S.skus.find(x => x.id === id); return k ? k.name : (id || 'nothing'); };
const dur = sec => Math.floor(sec / 60) + ':' + String(Math.floor(sec % 60)).padStart(2, '0');
const pct = (a, b) => b > 0 ? Math.max(0, Math.min(100, Math.round(a * 100 / b))) : 0;
const screws = n => n + (n === 1 ? ' screw' : ' screws');
function clock(epoch) {
  if (!epoch) return '';
  const d = new Date(epoch * 1000);
  return d.toLocaleDateString(undefined, { day: 'numeric', month: 'short' }) + ', ' + d.toLocaleTimeString(undefined, { hour: '2-digit', minute: '2-digit' });
}
// One box (the default) or several sections on the servo: the board lists only the sections that are switched on.
const oneBox = s => s.bays.length === 1;
const tailSecs = m => Math.max(1, Math.ceil((m.beltTailMs || 0) / 1000));
function faultText(s) {
  const L = LET[s.m.dropper] || '';
  return s.m.fault === 'empty' ? 'No screws are coming out of magazine ' + L + '. It is empty or a screw is stuck.'
    : 'A sensor counted something it should not have. Check the belt and recount the box.';
}
function statusLine(s) {
  const m = s.m, q = s.queue[0], L = LET[m.dropper] || '';
  if (m.state === 'fault') return ['Stopped: ' + faultText(s), 'bad'];
  if (m.state === 'paused') return ['Paused at ' + m.ir1 + ' of ' + m.target, 'warn'];
  if (m.state === 'running' && m.recovery) return ['Freeing a stuck screw in magazine ' + L + ', try ' + m.attempt + ' of 3', 'warn'];
  if (m.state === 'running') return ['Picking order #' + m.orderId + ': ' + m.ir1 + ' of ' + m.target, ''];
  if (m.state === 'flushing') return ['All ' + m.target + ' counted. The belt is carrying the last ones to the box: ' + tailSecs(m) + ' s', ''];
  if (m.state === 'moving') return ['Order #' + m.orderId + ': getting the box ready', ''];
  const turning = ['dropper A', 'dropper B', 'the belt'].filter((x, i) => (m.run || [])[i]);
  if (turning.length) return ['Motor test: ' + turning.join(' and ') + ' running. Press Stop on the Machine page when done.', 'warn'];
  if (q && m.wait === 'bays') return ['Waiting: take the screws out of the box', 'warn'];
  if (q && m.wait === 'stock') return ['Waiting: not enough ' + skuName(q.sku) + ' in the stock list', 'warn'];
  if (q && m.wait === 'changeover') return ['Waiting: no magazine holds ' + skuName(q.sku), 'warn'];
  if (q) return ['Order #' + q.id + ' is ready to start', ''];
  if (oneBox(s) && s.bays[0].state === 'ready') {
    const r = s.bays[0].result;
    return r === 'ok' || r === 'unverified' ? ['Done: ' + screws(s.bays[0].qty) + ' counted', 'good']
      : r === 'aborted' ? ['Stopped early at ' + s.bays[0].qty, 'warn'] : ['The count needs checking', 'warn'];
  }
  return ['Ready', ''];
}

// ================================================================ header, status strip, floating count
let view = 'pick';
function renderChrome() {
  const off = T.mode !== 'search' && T.fails >= 3;
  const conn = $('#conn');
  conn.className = 'conn ' + (off ? 'is-off' : T.mode === 'board' ? 'is-board' : T.mode === 'laptop' ? 'is-sim' : '');
  text($('#conn-text'), off ? 'Offline' : { board: 'Connected', laptop: 'Simulator', search: 'Searching' }[T.mode]);

  let line = ['Looking for the machine', ''];
  if (off) line = ['Cannot reach the machine' + (T.base ? ' at ' + T.base : '') + '. Trying again.', 'bad'];
  else if (S) line = statusLine(S);
  text($('#status-text'), line[0]);
  $('#status').className = 'status' + (line[1] ? ' is-' + line[1] : '');

  const m = S && S.m, active = !!(m && m.active);
  const bub = $('#bubble');
  bub.hidden = !(active && view !== 'pick');
  if (active) { text($('#bubble-text'), m.ir1 + ' / ' + m.target); bub.classList.toggle('is-bad', m.state === 'fault'); }
  document.title = (active ? m.ir1 + '/' + m.target + ' · ' : '') + 'PickMate';
  $('#bench-tab').hidden = T.mode !== 'laptop';
  const csv = $('#csv-link');
  csv.hidden = !S; if (S) csv.href = T.base + '/api/history.csv';
}

// ================================================================ pick view: one stage that follows the order
const sel = { sku: store.get('pm.sku') || '', bay: -1 };
let startingAt = 0;       // when Start was pressed, so the form does not flicker while the order is picked up
function stageMode(s) {
  if (!s) return 'off';
  const m = s.m;
  if (m.active) return 'live';
  if (s.queue.length) return Date.now() - startingAt < 1500 && (m.wait === 'none' || m.wait === 'start') ? 'starting' : 'wait';
  if (oneBox(s) && s.bays[0].state === 'ready') return 'done';
  return 'form';
}
let shown = '';
function renderPick(s, prev) {
  const mode = stageMode(s);
  const show = mode === 'starting' ? 'form' : mode;
  if (show !== shown) { if (shown && view === 'pick') window.scrollTo(0, 0); shown = show; }   // keep the count in sight when the stage changes
  for (const k of ['off', 'form', 'live', 'done', 'wait']) $('#st-' + k).hidden = k !== show;
  $('#headline').hidden = show !== 'form' && show !== 'off';
  let tone = '';
  if (show === 'live') tone = s.m.state === 'fault' ? 'is-bad' : s.m.state === 'paused' || s.m.recovery || (s.m.attempt && stalled(s.m)) ? 'is-warn' : 'is-run';
  else if (show === 'done') tone = RESULT[s.bays[0].result] && RESULT[s.bays[0].result][1] === 'good' ? 'is-good' : 'is-warn';
  else if (show === 'wait') tone = 'is-warn';
  $('#stage').className = 'stage' + (tone ? ' ' + tone : '');
  if (s) {
    if (show === 'form') renderForm(s, mode === 'starting');
    else if (show === 'live') renderLive(s, prev);
    else if (show === 'done') renderDone(s);
    else if (show === 'wait') renderWait(s);
    renderSections(s);
  }
  renderRig(s, prev, show);
}

function chosen(s) {
  const mags = magazines(s).filter(x => x.sku);
  let m = mags.find(x => x.sku.id === sel.sku);
  if (!m) { m = mags.find(x => x.sku.stock > 0) || mags[0]; sel.sku = m ? m.sku.id : ''; }
  return m || null;
}
function renderForm(s, starting) {
  const pick = chosen(s);
  html($('#mags'), magazines(s).filter(x => x.sku).map(x => {
    const k = x.sku, on = pick && k.id === pick.sku.id;
    const tag = k.stock <= 0 ? ' <span class="tag tag-bad">Empty</span>' : k.stock <= k.reorder ? ' <span class="tag tag-warn">Low</span>' : '';
    return '<button type="button" class="mag' + (on ? ' on' : '') + '" data-sku="' + esc(k.id) + '" aria-pressed="' + !!on + '">' +
      '<span class="mag-l">' + x.L + '</span>' +
      '<span class="mag-name">' + esc(k.name) + '</span>' +
      '<span class="mag-stock"><b>' + k.stock + '</b> in stock' + tag + '</span></button>';
  }).join('') || '<p class="empty">No magazine has a screw assigned yet. Choose one under Machine, Settings.</p>');

  const multi = !oneBox(s);
  $('#bay-field').hidden = !multi;
  if (sel.bay >= s.bays.length) sel.bay = -1;
  if (multi) html($('#bay-seg'), '<button type="button" data-bay="-1"' + (sel.bay < 0 ? ' class="on"' : '') + '>First empty</button>' +
    s.bays.map((b, i) => '<button type="button" data-bay="' + i + '"' + (sel.bay === i ? ' class="on"' : '') + (b.state === 'free' ? '' : ' disabled') + '>' + (i + 1) + '</button>').join(''));

  // the newest finished order, while its screws are still in the box (several sections only)
  const note = $('#last-result'), last = H.hist[0];
  const bay = multi && last ? s.bays[last.bay] : null;
  note.hidden = !(bay && bay.state === 'ready' && bay.orderId === last.id);
  if (!note.hidden) {
    const r = RESULT[last.result] || RESULT.ok;
    note.className = 'note is-' + r[1];
    html(note, '<b>Order #' + last.id + ': ' + r[0].toLowerCase() + '.</b> ' + screws(last.ir1) + ' of ' + esc(skuName(last.sku)) + ' in section ' + (last.bay + 1) + '.');
  }
  $('#headline').hidden = !note.hidden;      // the note takes the headline's room, so Start stays in sight
  renderGo(s, starting);
}
function renderGo(s, starting) {
  const pick = chosen(s), go = $('#go'), qty = parseInt($('#qty').value, 10) || 0;
  go.disabled = !!starting || !pick;
  text(go, starting ? 'Starting…' : 'Start picking');
  let sum = '';
  if (pick) {
    sum = qty + ' × ' + pick.sku.name + ' from magazine ' + pick.L + (oneBox(s) ? '' : sel.bay < 0 ? ' into the first empty section' : ' into section ' + (sel.bay + 1));
    if (qty > pick.sku.stock) sum += '. The stock list shows ' + pick.sku.stock + ', so you will be asked for the real count.';
  }
  text($('#go-sum'), sum);
}

const flow = { id: 0, n: -1, at: 0 };   // when the count last moved, to tell "dropping" from "waiting for the next one"
function stalled(m) {
  if (flow.id !== m.orderId || flow.n !== m.ir1) { flow.id = m.orderId; flow.n = m.ir1; flow.at = Date.now(); }
  return m.state === 'running' && !m.recovery && Date.now() - flow.at > 1800;
}
function renderLive(s, prev) {
  const m = s.m, L = LET[m.dropper] || '', slow = stalled(m);
  text($('#live-eyebrow'), 'Order #' + m.orderId + ' · ' + skuName(m.sku) + (L ? ' · magazine ' + L : '') + (oneBox(s) ? '' : ' · section ' + (m.bay + 1)));
  text($('#live-time'), dur(m.elapsed / 1000));
  const n = $('#live-n');
  if (n.textContent !== String(m.ir1)) {
    text(n, m.ir1);
    if (!calm && prev && prev.m.active) { n.classList.remove('bump'); void n.offsetWidth; n.classList.add('bump'); }
  }
  text($('#live-target'), m.target);
  $('#live-bar').style.width = pct(m.ir1, m.target) + '%';

  let phase;
  if (m.state === 'fault') phase = faultText(s) + ' Stop this order, fix it, then start a new one.' +
    (m.fault === 'empty' ? ' If its sensor is not connected, set that magazine to No sensor under Machine, Settings, Exit sensors.' : '');
  else if (m.state === 'paused') phase = 'Paused. Press Resume to carry on.';
  else if (m.state === 'moving') phase = 'Getting the box ready.';
  else if (m.state === 'flushing' && m.feeding === 1) phase = 'The dropper is turning by hand. Stop it when enough have fallen.';
  else if (m.state === 'flushing' && m.feeding === 2) phase = 'Dropper stopped. The belt is carrying the screws to the box: ' + tailSecs(m) + ' s.';
  else if (m.state === 'flushing') phase = 'All ' + m.target + ' counted. The belt is carrying the last ones to the box: ' + tailSecs(m) + ' s.';
  else if (m.recovery) phase = 'No screw for a moment. Backing up to free it: try ' + m.attempt + ' of 3.';
  else if (slow) phase = 'Waiting for the next screw from magazine ' + L + '.' + (m.attempt ? ' Tried to free it ' + m.attempt + ' of 3 times.' : '');
  else phase = 'Magazine ' + L + ' is dropping screws one at a time. Each one is counted.';
  text($('#live-phase'), phase);

  const B = (label, a, cls) => '<button class="btn ' + (cls || '') + '" type="button" data-act="' + a + '">' + label + '</button>';
  let c;
  if (m.state === 'fault') c = B('Stop this order', 'abort', 'btn-danger btn-go');
  else if (m.state === 'paused') c = B('Resume', 'resume', 'btn-primary') + B('Stop', 'abort', 'btn-danger');
  else if (m.state === 'running') c = B('Pause', 'pause') + B('Stop the dropper', 'hold') + B('Stop', 'abort', 'btn-danger');
  else if (m.state === 'flushing') c = (m.feeding === 1 ? B('Stop the dropper', 'hold', 'btn-primary') : B('Run the dropper', 'feed'))
    + B('Screws are in the box: stop the belt', 'done', 'btn-primary') + B('Stop', 'abort', 'btn-danger');
  else c = B('Stop', 'abort', 'btn-danger');
  html($('#live-controls'), c);
}

function renderDone(s) {
  const b = s.bays[0], h = H.hist.find(x => x.id === b.orderId);
  const ordered = h ? h.qty : b.qty, L = magOf(s, b.sku), res = b.result;
  const good = res === 'ok' || res === 'unverified';
  text($('#done-eyebrow'), 'Order #' + b.orderId + ' · ' + skuName(b.sku) + (L ? ' · magazine ' + L : ''));
  text($('#done-title'), good ? screws(b.qty) + (b.qty === 1 ? ' is' : ' are') + ' in the box'
    : res === 'aborted' ? 'Stopped at ' + b.qty + ' of ' + ordered
    : res === 'short' ? 'Only ' + b.qty + ' of ' + ordered + ' came out'
    : res === 'over' ? b.qty + ' counted, ' + ordered + ' ordered' : 'The count is uncertain');
  text($('#done-sub'), good ? 'Counted one at a time' + (h ? ', in ' + dur(h.seconds) : '') + '.'
    : res === 'aborted' ? 'Clear the belt before the next order.'
    : 'Count the box by hand, then clear the belt before the next order.');
  $('#done-mark').className = 'done-mark' + (good ? '' : ' is-warn');
}

function renderWait(s) {
  const m = s.m, q = s.queue[0], k = s.skus.find(x => x.id === q.sku), L = magOf(s, q.sku);
  const name = k ? k.name : q.sku;
  let why, btn;
  if (m.wait === 'bays') {
    why = oneBox(s) ? 'The box still holds the last order. Take those screws out first.' : 'Every section of the box is full. Take the screws out first.';
    btn = '<button class="btn btn-primary btn-go" type="button" data-clear="-1">' + (oneBox(s) ? 'The box is emptied' : 'All sections are emptied') + '</button>';
  } else if (m.wait === 'stock') {
    why = 'The stock list shows only ' + (k ? k.stock : 0) + (L ? ' in magazine ' + L : '') + '. Fill the magazine and enter the real count. The order then starts by itself.';
    btn = '<button class="btn btn-primary btn-go" type="button" data-setstock="' + esc(q.sku) + '">Update the stock</button>';
  } else if (m.wait === 'changeover') {
    why = 'No magazine is set to hold ' + name + '.';
    btn = '<a class="btn btn-go" href="#machine">Open the settings</a>';
  } else {
    const blocked = eyes(m)[0] ? 'A' : eyes(m)[1] ? 'B' : '';
    why = blocked ? 'Sensor ' + blocked + ' sees something. Clear it, then press Start. If that sensor is not connected, run without it.' : 'Ready when you are.';
    btn = '<button class="btn btn-primary btn-go" type="button" data-act="start">Start</button>' +
      (blocked ? '<button class="btn" type="button" data-nosensor="' + (blocked === 'A' ? 0 : 1) + '">Sensor ' + blocked + ' is not connected</button>' : '');
  }
  html($('#st-wait'),
    '<p class="eyebrow">Order #' + q.id + ' is waiting</p>' +
    '<h2 class="done-title">' + q.qty + ' &times; ' + esc(name) + '</h2>' +
    '<p>' + esc(why) + '</p>' +
    '<div class="btn-row">' + btn + '</div>' +
    '<p class="wait-foot"><button class="link" type="button" data-cancel="' + q.id + '">Remove this order</button>' +
    (s.queue.length > 1 ? ' &middot; ' + (s.queue.length - 1) + ' more waiting' : '') + '</p>');
}

function renderSections(s) {
  const box = $('#sections');
  box.hidden = oneBox(s);
  if (oneBox(s)) return;
  html(box, s.bays.map((b, i) => {
    const r = RESULT[b.result] || RESULT.ok;
    return '<div class="section is-' + b.state + '"><span class="eyebrow">Section ' + (i + 1) + '</span>' +
      (b.state === 'free' ? '<b class="is-free">Empty</b>' : '<b>' + (b.state === 'filling' ? s.m.ir1 : b.qty) + ' &times; ' + esc(skuName(b.sku)) + '</b>') +
      (b.state === 'ready' ? '<span class="tag tag-' + r[1] + '">' + r[0] + '</span><button class="link" type="button" data-clear="' + i + '">Emptied</button>'
        : b.state === 'filling' ? '<span class="tag tag-run">Filling</span>' : '') + '</div>';
  }).join(''));
}

// ---------------------------------------------------------------- the picture of the machine
const flying = [];
function dropScrew(i, delay) {
  const g = document.createElementNS('http://www.w3.org/2000/svg', 'g');
  g.setAttribute('class', 'tscrew');
  g.innerHTML = '<rect class="h" x="-10" y="-5" width="6" height="10" rx="1.500"/><rect x="-4" y="-2.500" width="14" height="5" rx="1"/>';
  $('#rig-screws').appendChild(g);
  const x0 = i === 0 ? 104 : 264, fall = 0.3, ride = (408 - x0) / 64, tip = 0.4, total = fall + ride + tip;
  const a = g.animate([
    { transform: 'translate(' + x0 + 'px,128px)', opacity: 0, offset: 0 },
    { transform: 'translate(' + x0 + 'px,152px)', opacity: 1, offset: fall / total },
    { transform: 'translate(408px,152px)', opacity: 1, offset: (fall + ride) / total },
    { transform: 'translate(432px,198px)', opacity: 0, offset: 1 },
  ], { duration: total * 1000, delay: delay || 0, fill: 'both' });
  flying.push(a);
  a.onfinish = a.oncancel = () => { g.remove(); const k = flying.indexOf(a); if (k >= 0) flying.splice(k, 1); };
}
function renderRig(s, prev, show) {
  const rig = $('#rig'), m = s && s.m, active = !!(m && m.active);
  const beltOn = active && (m.state === 'running' || m.state === 'flushing');
  rig.classList.toggle('belt-on', beltOn);
  const pickL = s && show === 'form' && magOf(s, sel.sku);
  LET.forEach((L, i) => {
    const g = $('#rig-' + L.toLowerCase()), mine = active && m.dropper === i;
    g.classList.toggle('sel', pickL === L);
    g.classList.toggle('run', mine && m.state === 'running' && !m.recovery);
    g.classList.toggle('jam', mine && m.state === 'running' && !!m.recovery);
    g.classList.toggle('wait', mine && m.state === 'paused');
    g.classList.toggle('bad', mine && m.state === 'fault');
    g.classList.toggle('hold', mine && (m.state === 'moving' || m.state === 'flushing'));
    $('.eye', g).classList.toggle('on', !!(m && eyes(m)[i]));
  });

  // the box: one bin, or one per section with the section in use marked
  const bays = s ? s.bays : [{ state: 'free' }], n = bays.length, gap = 4, w = (92 - gap * (n - 1)) / n, lean = Math.min(5, w / 5);
  html($('#rig-bins'), bays.map((b, i) => {
    const x = 420 + i * (w + gap), on = active && m.bay === i;
    return '<g class="bin' + (on ? ' on' : b.state === 'ready' ? ' full' : '') + '"><path d="M' + x + ' 174l' + lean + ' 46h' + (w - 2 * lean) + 'l' + lean + '-46"/>' +
      '<text x="' + (x + w / 2) + '" y="204" text-anchor="middle">' + (n === 1 ? 'Box' : i + 1) + '</text></g>';
  }).join(''));

  // every newly counted screw drops onto the belt and rides to the box
  if (active && prev && prev.m.active && prev.m.orderId === m.orderId && m.ir1 > prev.m.ir1) {
    const eye = $('#rig-' + (LET[m.dropper] || 'A').toLowerCase() + ' .eye');
    eye.classList.remove('hit'); void eye.getBBox(); eye.classList.add('hit');
    if (!calm) for (let j = 0; j < Math.min(m.ir1 - prev.m.ir1, 6); j++) dropScrew(m.dropper, j * 140);
  }
  if (!active) flying.slice().forEach(a => a.finish());
  else flying.forEach(a => { if (beltOn) a.play(); else a.pause(); });

  if (s) html($('#rig-key'), magazines(s).map(x => '<li><b class="key-l">' + x.L + '</b><span>' + (x.sku ? esc(x.sku.name) + ' &middot; ' + x.sku.stock + ' left' : 'not in use') + '</span></li>').join(''));
}

// ================================================================ orders view
function renderOrders() {
  if (!S) return;
  const judged = H.hist.filter(h => h.result !== 'aborted'), good = judged.filter(h => h.result === 'ok' || h.result === 'unverified').length;
  html($('#order-tiles'),
    '<div class="tile"><span>Orders finished</span><b>' + S.totals.orders + '</b></div>' +
    '<div class="tile"><span>Screws picked</span><b>' + S.totals.pieces + '</b></div>' +
    '<div class="tile tile-accent"><span>Correct counts, of the last ' + judged.length + '</span><b>' + good + '</b></div>');
  html($('#hist'), '<thead><tr><th>Order</th><th>Screw</th><th class="num">Ordered</th><th class="num">Counted</th>' + (oneBox(S) ? '' : '<th class="num">Section</th>') + '<th>Result</th><th class="num">Took</th><th>Finished</th></tr></thead><tbody>' +
    (H.hist.map(h => {
      const r = RESULT[h.result] || RESULT.ok;
      return '<tr><td class="strong">#' + h.id + '</td><td>' + esc(skuName(h.sku)) + '</td><td class="num">' + h.qty + '</td>' +
        '<td class="num strong' + (h.ir1 !== h.qty ? ' diff' : '') + '">' + h.ir1 + '</td>' + (oneBox(S) ? '' : '<td class="num">' + (h.bay + 1) + '</td>') +
        '<td><span class="tag tag-' + r[1] + '">' + r[0] + '</span></td><td class="num">' + dur(h.seconds) + '</td><td>' + (clock(h.epoch) || 'Clock not set') + '</td></tr>';
    }).join('') || '<tr><td colspan="8">No orders have finished yet.</td></tr>') + '</tbody>');
}

// ================================================================ stock view
function stockTag(k) {
  return k.stock <= 0 ? '<span class="tag tag-bad">Empty</span>' : k.stock <= k.reorder ? '<span class="tag tag-warn">Low</span>' : '<span class="tag tag-good">In stock</span>';
}
function renderStock() {
  if (!S) return;
  const mags = magazines(S), used = mags.filter(x => x.sku).map(x => x.sku.id);
  html($('#stock-cards'), mags.map(x => {
    if (!x.sku) return '<div class="panel stock-card"><div class="stock-top"><span class="mag-l">' + x.L + '</span><div><p class="eyebrow">Magazine ' + x.L + '</p><h2>No screw set</h2></div></div>' +
      '<p class="hint">Choose the screw this magazine holds, so the Pick page can offer it.</p>' +
      '<div class="btn-row"><button class="btn btn-primary btn-small" type="button" data-mag="' + x.i + '">Choose a screw</button></div></div>';
    const k = x.sku, id = esc(k.id);
    return '<div class="panel stock-card"><div class="stock-top"><span class="mag-l">' + x.L + '</span><div><p class="eyebrow">Magazine ' + x.L + '</p><h2>' + esc(k.name) + '</h2></div>' + stockTag(k) + '</div>' +
      '<p class="stock-n">' + k.stock + '<span> in stock</span></p>' +
      '<p class="hint">Warns at ' + k.reorder + ' &middot; ' + k.picked + ' picked so far</p>' +
      '<div class="btn-row"><button class="btn btn-primary btn-small" type="button" data-refill="' + id + '">Add screws</button>' +
      '<button class="btn btn-small" type="button" data-setstock="' + id + '">Set the count</button>' +
      '<button class="btn btn-small" type="button" data-edit="' + id + '">Rename</button>' +
      '<button class="btn btn-small" type="button" data-mag="' + x.i + '">Change screw</button></div></div>';
  }).join(''));
  const other = S.skus.filter(k => used.indexOf(k.id) < 0);
  html($('#stock-other'), '<h2 class="sec">Other screw types</h2>' +
    (other.length ? '<div class="table-box"><table class="table"><thead><tr><th>Screw</th><th class="num">In stock</th><th>Change</th></tr></thead><tbody>' +
      other.map(k => '<tr><td class="strong">' + esc(k.name) + '</td><td class="num">' + k.stock + '</td><td><div class="acts">' +
        '<button class="link" type="button" data-setstock="' + esc(k.id) + '">Set the count</button><button class="link" type="button" data-edit="' + esc(k.id) + '">Rename</button>' +
        '<button class="link" type="button" data-del="' + esc(k.id) + '">Remove</button></div></td></tr>').join('') + '</tbody></table></div>'
      : '<p>None yet. Add a screw type, then put it in a magazine with Change screw.</p>'));
  html($('#moves'), '<thead><tr><th>When</th><th>Screw</th><th class="num">Change</th><th class="num">Stock after</th><th>Why</th></tr></thead><tbody>' +
    (H.moves.map(v => '<tr><td>' + (clock(v.epoch) || 'Clock not set') + '</td><td>' + esc(skuName(v.sku)) + '</td><td class="num strong">' + (v.delta > 0 ? '+' : '') + v.delta + '</td><td class="num">' + v.after + '</td><td>' + esc(v.reason) + '</td></tr>').join('') ||
      '<tr><td colspan="5">No stock changes yet.</td></tr>') + '</tbody>');
}

// ================================================================ machine view
const YN = { 0: 'No', 1: 'Yes' }, DIR = { 1: 'Forward', '-1': 'Reversed' };
const NONE = 'No sensor: count by the turns of the dropper';
const HDR_A = { 0: 'IR1 header (J5)', 2: 'IR2 header (J6)', 3: 'IR3 header (J7)', 4: NONE }, HDR_B = { 0: 'IR2 header (J6)', 1: 'IR1 header (J5)', 3: 'IR3 header (J7)', 4: NONE };
// [title, [[setting, label, hint, choices]]]. choices 'sku' lists the screws.
const CFG = [
  ['Dropper A (motor M1)', [['drumRpm10', 'Speed', 'In tenths of a turn per minute: 100 is 10 rpm'], ['drumDir', 'Direction', '', DIR], ['drumSteps', 'Steps in one full rotation', 'To calibrate: press One full rotation under Test the parts, and change this until the dropper turns exactly once. 4096 for a 28BYJ-48'],
    ['grooves', 'Screws released in one turn', 'Used only when magazine A runs without a sensor'],
    ['lastTurn', 'Extra steps after the last screw', 'Both droppers, without a sensor: how far the dropper keeps turning so the last screw drops. 2048 is half a rotation, 4096 a full one']]],
  ['Dropper B (motor M2)', [['stripRpm10', 'Speed', 'In tenths of a turn per minute'], ['stripDir', 'Direction', '', DIR], ['stripSteps', 'Steps in one full rotation', 'To calibrate: press One full rotation under Test the parts, and change this until the dropper turns exactly once'],
    ['teeth', 'Screws released in one turn', 'Used only when magazine B runs without a sensor']]],
  ['Belt (motor M3)', [['beltRpm10', 'Speed', 'In tenths of a turn per minute'], ['beltDir', 'Direction', '', DIR], ['beltSteps', 'Steps per turn'],
    ['transportAMs', 'Keep running after the last screw from A', 'Milliseconds. Long enough for a screw to ride from A to the box'],
    ['transportBMs', 'Keep running after the last screw from B', 'Milliseconds']]],
  ['Exit sensors', [['sensorA', 'Magazine A counts with the sensor on', '', HDR_A], ['sensorB', 'Magazine B counts with the sensor on', '', HDR_B],
    ['sensorActiveMs', 'Count a screw after it is seen for', 'Milliseconds'], ['sensorClearMs', 'Ready for the next after clear for', 'Milliseconds']]],
  ['Stuck screws', [['noFlowMs', 'Try to free a screw after no count for', 'Milliseconds'], ['jamShakes', 'Back-and-forward shakes in one try'], ['jamBackSteps', 'Steps backward'], ['jamForwardSteps', 'Steps forward again'],
    ['jamRpm10', 'Speed while freeing', 'In tenths of a turn per minute'], ['jamSettleMs', 'Pause between back and forward', 'Milliseconds']]],
  ['Sorting box (servo)', [['bayCount', 'Sections in use', '1 is a single box that does not turn'], ['bay0', 'Section 1 angle'], ['bay1', 'Section 2 angle'], ['bay2', 'Section 3 angle'], ['bay3', 'Section 4 angle'],
    ['settleMs', 'Time to reach a section', 'Milliseconds'], ['servoMinUs', 'Pulse at 0 degrees', 'Microseconds'], ['servoMaxUs', 'Pulse at 180 degrees', 'Microseconds']]],
];
function renderConfig() {
  if (!C || !S) return;
  const open = $$('#cfg details').map(d => d.open);
  $('#cfg').innerHTML = CFG.map((g, gi) => '<details class="cfg-group"' + (open.length ? (open[gi] ? ' open' : '') : gi === 0 ? ' open' : '') + '><summary>' + g[0] + '</summary><div class="cfg-grid">' + g[1].map(f => {
    const key = f[0], val = C.cfg[key], lim = C.limits[key] || [0, 0, 0];
    if (val === undefined) return '';
    const choices = f[3] === 'sku' ? Object.assign({ 0: 'Nothing' }, ...S.skus.map((k, i) => ({ [i + 1]: k.name }))) : f[3];
    const input = choices
      ? '<select id="cfg-' + key + '" data-key="' + key + '">' + Object.keys(choices).map(o => '<option value="' + o + '"' + (String(val) === o ? ' selected' : '') + '>' + esc(choices[o]) + '</option>').join('') + '</select>'
      : '<input id="cfg-' + key + '" data-key="' + key + '" type="number" inputmode="numeric" min="' + lim[0] + '" max="' + lim[1] + '" value="' + val + '">';
    return '<label class="field" for="cfg-' + key + '">' + esc(f[1]) + input + '<small>' + esc(f[2] || '') + (choices ? '' : (f[2] ? '. ' : '') + lim[0] + ' to ' + lim[1]) + '</small></label>';
  }).join('') + '</div></details>').join('');
  const n = C.cfg.bayCount || 1;
  html($('#servo-bays'), [C.cfg.bay0, C.cfg.bay1, C.cfg.bay2, C.cfg.bay3].slice(0, n).map((deg, i) =>
    '<button class="btn btn-small" type="button" data-jog="servodeg" data-n="' + deg + '">' + (n === 1 ? 'Box position' : 'Section ' + (i + 1)) + ' &middot; ' + deg + '&deg;</button>').join(''));
}
let wifiFor = '';
function renderMachine(s) {
  const up = Math.floor(s.up / 1000);
  const where = T.mode === 'laptop' ? 'in the laptop simulator' : 'on the board';
  text($('#about'), 'Firmware ' + s.fw + ', running ' + where + ' for ' + (up >= 3600 ? Math.floor(up / 3600) + ' h ' : '') + Math.floor(up % 3600 / 60) + ' min.');
  text($('#foot-fw'), 'Firmware ' + s.fw + (T.mode === 'laptop' ? ' · simulator' : ''));
  text($('#conn-long'), T.mode === 'laptop' ? 'Connected to the laptop simulator. It runs the same firmware logic as the board, with a pretend machine.'
    : 'Connected to the board' + (T.base ? ' at ' + T.base : ' that served this page') + '.');
  const run = s.m.run || [0, 0, 0];
  $$('#test [data-run]').forEach(b => {
    const on = run[+b.dataset.run[1] - 1] === +b.dataset.dir;
    b.classList.toggle('btn-primary', on);
    text(b, on ? 'Stop' : +b.dataset.dir < 0 ? '\u25C0 Run back' : 'Run forward \u25B6');
  });
  $('#lamp-a').classList.toggle('on', !!eyes(s.m)[0]); $('#lamp-b').classList.toggle('on', !!eyes(s.m)[1]);
  const seen = s.m.pulses || [0, 0];
  text($('#lamp-a span'), blind(0) ? 'Counts by the turns of the dropper' : (eyes(s.m)[0] ? 'Its sensor sees something' : 'Its sensor is clear') + ' · ' + seen[0] + ' seen since power-up');
  text($('#lamp-b span'), blind(1) ? 'Counts by the turns of the dropper' : (eyes(s.m)[1] ? 'Its sensor sees something' : 'Its sensor is clear') + ' · ' + seen[1] + ' seen since power-up');
  html($('#log'), LOG.slice().reverse().map(e =>
    '<li class="l' + e.l + '"><time>' + new Date(e.at).toLocaleTimeString(undefined, { hour: '2-digit', minute: '2-digit', second: '2-digit', hour12: false }) + '</time><span>' + esc(e.x) + '</span></li>').join('') ||
    '<li><span>Nothing yet.</span></li>');
  if (T.mode + T.base !== wifiFor) {
    wifiFor = T.mode + T.base;
    $('#wifi-form').hidden = T.mode !== 'board';
    if (T.mode !== 'board') text($('#wifi-now'), 'Wi-Fi is set on the board itself. Connect to a board to change it.');
    else api('GET', '/api/wifi').then(w => {
      text($('#wifi-now'), 'The board always offers its own network, ' + w.ap + ' (' + w.apIp + '). ' + (w.connected ? 'It has also joined ' + w.ssid + ' as ' + w.ip + '.' : w.ssid ? 'It is trying to join ' + w.ssid + '.' : 'It has not joined another network.'));
      $('#wifi-ssid').value = w.ssid || '';
    }).catch(() => text($('#wifi-now'), 'Could not read the Wi-Fi details from the board.'));
  }
}

// ================================================================ test bench (laptop simulator only)
async function benchLoad() {
  if ($('#bench').hidden || !S || T.mode !== 'laptop') return;
  try {
    const b = await api('GET', '/api/sim');
    text($('#bench-tray'), screws(b.tray) + ' really in magazine A.');
    for (const [id, v] of [['miss', b.missRate], ['ir1', b.ir1Blind], ['ir2', b.ir2Blind]]) {
      const el = $('#bench-' + id);
      if (document.activeElement !== el) el.value = v;
      text($('#bench-' + id + '-o'), el.value + '%');
    }
    $$('#bench-speed button').forEach(x => x.classList.toggle('on', +x.dataset.s === b.speed));
    html($('#bench-truth'), '<thead><tr><th>' + (oneBox(S) ? 'Box' : 'Section') + '</th><th class="num">Really in it</th><th class="num">PickMate says</th></tr></thead><tbody>' +
      S.bays.map((y, i) => { const says = y.state === 'free' ? 0 : y.state === 'filling' ? S.m.ir1 : y.qty, wrong = y.state === 'ready' && says !== b.box[i];
        return '<tr><td>' + (oneBox(S) ? 'Box' : 'Section ' + (i + 1)) + '</td><td class="num">' + b.box[i] + '</td><td class="num' + (wrong ? ' diff' : '') + '">' + says + '</td></tr>'; }).join('') +
      (b.lost ? '<tr><td colspan="2">Fell while the box was turning</td><td class="num diff">' + b.lost + '</td></tr>' : '') + '</tbody>');
  } catch (e) { /* the drawer just stays as it was */ }
}
async function benchSet(body) { try { await api('POST', '/api/sim', body); } catch (e) { toast(e.message, true); } benchLoad(); }

// ================================================================ dialogs and toasts
let modalDone = null;
function dialog(o) {
  $('#modal-title').textContent = o.title;
  $('#modal-text').textContent = o.text || ''; $('#modal-text').hidden = !o.text;
  $('#modal-fields').innerHTML = (o.fields || []).map(f => f.type === 'select'
    ? '<label class="field" for="m-' + f.id + '">' + esc(f.label) + '<select id="m-' + f.id + '">' + Object.keys(f.options).map(v => '<option value="' + esc(v) + '"' + (String(f.value) === v ? ' selected' : '') + '>' + esc(f.options[v]) + '</option>').join('') + '</select></label>'
    : f.type === 'area'
    ? '<textarea id="m-' + f.id + '" readonly>' + esc(f.value) + '</textarea>'
    : '<label class="field" for="m-' + f.id + '">' + esc(f.label) + '<input id="m-' + f.id + '" type="' + (f.type || 'text') + '"' + (f.type === 'number' ? ' inputmode="numeric" min="' + (f.min || 0) + '" max="' + (f.max || 1000000) + '"' : ' maxlength="' + (f.max || 31) + '"') +
      ' value="' + esc(f.value == null ? '' : f.value) + '">' + (f.hint ? '<small>' + esc(f.hint) + '</small>' : '') + '</label>').join('');
  const ok = $('#modal-ok');
  ok.textContent = o.ok || 'OK'; ok.className = 'btn ' + (o.danger ? 'btn-danger' : 'btn-primary');
  $('#modal-cancel').hidden = !!o.only;
  $('#modal').hidden = false;
  const first = $('#modal-fields input, #modal-fields textarea, #modal-fields select') || ok;
  first.focus(); if (first.select) first.select();
  return new Promise(res => { modalDone = v => { $('#modal').hidden = true; modalDone = null; res(v); }; });
}
function modalValues() { const v = {}; $$('#modal-fields input, #modal-fields textarea, #modal-fields select').forEach(i => { v[i.id.slice(2)] = i.type === 'number' ? parseInt(i.value, 10) : i.value.trim(); }); return v; }
let toastTimer = 0;
function toast(msg, bad) {
  const t = $('#toast');
  t.textContent = msg; t.className = 'toast' + (bad ? ' is-bad' : ''); t.hidden = false;
  clearTimeout(toastTimer); toastTimer = setTimeout(() => { t.hidden = true; }, bad ? 5000 : 2600);
}

// ================================================================ what the buttons do
async function setStock(id, title, okLabel, least) {
  const k = S && S.skus.find(x => x.id === id);
  if (!k) return false;
  const L = magOf(S, id), place = L ? 'magazine ' + L : 'stock';
  const v = await dialog({ title: title || 'How many are in ' + place + '?', text: 'Count the ' + k.name + ' screws in ' + place + ' and enter the number.',
    fields: [{ id: 'n', label: 'In ' + place + ' now', type: 'number', value: Math.max(k.stock, least || 0), min: 0 }], ok: okLabel || 'Save the count' });
  if (!v || !(v.n >= 0)) return false;
  return !!(await act('/api/stock', { sku: id, set: v.n, reason: 'Stock count' }, 'Stock updated'));
}
// A sensor that is unplugged or unpowered can read as "something there". Offer to run that magazine without it.
async function withoutSensor(i) {
  const L = LET[i];
  const yes = await dialog({ title: 'Sensor ' + L + ' sees something', ok: 'Run magazine ' + L + ' without its sensor',
    text: 'Clear whatever is in front of sensor ' + L + ' and press Start again. If that sensor is not connected, magazine ' + L + ' can run without it: the machine then counts by the turns of the dropper. You can switch the sensor back on under Machine, Settings, Exit sensors.' });
  if (yes) act('/api/config', { [i === 0 ? 'sensorA' : 'sensorB']: 4 }, 'Magazine ' + L + ' now runs without its sensor. Press Start again.');
}
let sending = false;
async function startOrder() {
  if (!S || sending || S.m.active || S.queue.length) return;
  const pick = chosen(S), qty = parseInt($('#qty').value, 10);
  if (!pick) { toast('Choose a screw first', true); return; }
  if (!(qty >= 1 && qty <= 999)) { toast('Type a number from 1 to 999', true); $('#qty').focus(); return; }
  const blocked = eyes(S.m)[0] ? 'A' : eyes(S.m)[1] ? 'B' : '';
  if (blocked) { withoutSensor(blocked === 'A' ? 0 : 1); return; }
  sending = true;
  try {
    if (pick.sku.stock < qty) {
      const ok = await setStock(pick.sku.id, 'How many are in magazine ' + pick.L + '?', 'Save and start', qty);
      const now = S.skus.find(x => x.id === pick.sku.id);
      if (!ok) return;
      if (!now || now.stock < qty) { toast('That is fewer than the ' + qty + ' you asked for', true); return; }
    }
    store.set('pm.sku', pick.sku.id); store.set('pm.qty', String(qty));
    startingAt = Date.now();                // from here the form shows "Starting" until the machine picks the order up
    const r = await act('/api/order', { sku: pick.sku.id, qty, bay: sel.bay, note: '' });
    if (!r) { startingAt = 0; render(S); return; }
    startingAt = Date.now();
    await act('/api/control', { action: 'start' });
  } finally { sending = false; }
}
async function stopOrder() {
  if (!S) return;
  if (S.m.state !== 'fault' && !(await dialog({ title: 'Stop this order?', text: 'Every motor stops. The screws already counted stay in the box.', ok: 'Stop the order', danger: true }))) return;
  act('/api/control', { action: 'abort' });
}

// ================================================================ drawing everything
function render(prev) {
  renderChrome();
  renderPick(S, prev);
  if (!S) return;
  renderOrders();
  renderStock();
  renderMachine(S);
  benchLoad();
}

const VIEWS = ['pick', 'orders', 'stock', 'machine'], OLD = { live: 'pick', inventory: 'stock' };
function route() {
  const h = location.hash.slice(1);
  view = VIEWS.indexOf(h) >= 0 ? h : OLD[h] || 'pick';
  for (const v of VIEWS) $('#v-' + v).hidden = v !== view;
  $$('.nav a').forEach(a => a.classList.toggle('on', a.dataset.view === view));
  renderChrome();
  window.scrollTo(0, 0);
}

function wire() {
  window.addEventListener('hashchange', route);
  route();

  document.addEventListener('click', async e => {
    const b = e.target.closest('button, a.btn');
    if (!b || !S) return;
    const d = b.dataset;
    if (d.sku) { sel.sku = d.sku; store.set('pm.sku', d.sku); render(S); }
    else if (d.bay !== undefined) { sel.bay = +d.bay; render(S); }
    else if (d.q) { $('#qty').value = d.q; renderGo(S); }
    else if (d.act === 'abort') stopOrder();
    else if (d.act) act('/api/control', { action: d.act });
    else if (d.cancel) act('/api/order/cancel', { id: +d.cancel }, 'Order #' + d.cancel + ' removed');
    else if (d.clear !== undefined) act('/api/bay/clear', { bay: +d.clear }, oneBox(S) ? 'Ready for the next order' : +d.clear < 0 ? 'All sections marked as emptied' : 'Section ' + (+d.clear + 1) + ' marked as emptied');
    else if (d.run) {             // keep this motor turning, or stop it if it already turns that way
      const now = (S.m.run || [])[+d.run[1] - 1] || 0;
      act('/api/jog', { axis: d.run + 'run', n: now === +d.dir ? 0 : +d.dir });
    }
    else if (d.jog) act('/api/jog', { axis: d.jog, n: +d.n });
    else if (d.mag !== undefined) {       // which screw this magazine holds. The two magazines themselves are permanent
      const i = +d.mag, key = i === 0 ? 'magazineA' : 'magazineB', options = {};
      S.skus.forEach((k, n) => { options[(k.slot === undefined ? n : k.slot) + 1] = k.name; });
      const v = await dialog({ title: 'What is in magazine ' + LET[i] + '?', text: 'Load the magazine with that screw before you start an order.',
        fields: [{ id: 'slot', label: 'Magazine ' + LET[i] + ' holds', type: 'select', options, value: C ? C.cfg[key] : 0 }], ok: 'Save' });
      if (v && parseInt(v.slot, 10) > 0) act('/api/config', { [key]: parseInt(v.slot, 10) }, 'Magazine ' + LET[i] + ' updated');
    }
    else if (d.addsku) {
      const v = await dialog({ title: 'Add a screw type', fields: [{ id: 'name', label: 'Name', value: '', max: 31, hint: 'For example: M4 x 16 mm' },
        { id: 'stock', label: 'In stock now', type: 'number', value: 0 }, { id: 'reorder', label: 'Warn when stock falls to', type: 'number', value: 5 }], ok: 'Add' });
      if (!v) return;
      const id = v.name.replace(/\u00D7/g, 'x').replace(/[^A-Za-z0-9._-]/g, '').slice(0, 15);
      if (!id) { toast('Give the screw a name with letters or numbers', true); return; }
      if (S.skus.some(k => k.id === id)) { toast('There is already a screw type called that', true); return; }
      act('/api/sku', { id, name: v.name, stock: v.stock || 0, reorder: v.reorder || 0 }, 'Added. Put it in a magazine with Change screw.');
    }
    else if (d.del) {
      if (await dialog({ title: 'Remove ' + skuName(d.del) + '?', text: 'Its stock figure goes too. Finished orders keep their record.', ok: 'Remove', danger: true })) act('/api/sku/delete', { id: d.del }, 'Removed');
    }
    else if (d.nosensor !== undefined) withoutSensor(+d.nosensor);
    else if (d.setstock) setStock(d.setstock);
    else if (d.refill) {
      const v = await dialog({ title: 'Add ' + skuName(d.refill), fields: [{ id: 'n', label: 'Screws added', type: 'number', value: 50, min: 1 }], ok: 'Add to stock' });
      if (v && v.n > 0) act('/api/stock', { sku: d.refill, delta: v.n, reason: 'Refill' }, 'Stock updated');
    }
    else if (d.edit) {
      const k = S.skus.find(x => x.id === d.edit);
      if (!k) return;
      const v = await dialog({ title: 'Rename ' + k.name, fields: [{ id: 'name', label: 'Name', value: k.name, max: 31 }, { id: 'reorder', label: 'Warn when stock falls to', type: 'number', value: k.reorder }], ok: 'Save' });
      if (v && v.name) act('/api/sku', { id: k.id, name: v.name, reorder: v.reorder || 0 }, 'Saved');
    }
  });

  const qty = $('#qty');
  const savedQty = parseInt(store.get('pm.qty'), 10);
  if (savedQty >= 1 && savedQty <= 999) qty.value = savedQty;
  $('#qty-minus').onclick = () => { qty.value = Math.max(1, (parseInt(qty.value, 10) || 1) - 1); if (S) renderGo(S); };
  $('#qty-plus').onclick = () => { qty.value = Math.min(999, (parseInt(qty.value, 10) || 0) + 1); if (S) renderGo(S); };
  qty.addEventListener('input', () => { if (S) renderGo(S); });
  $('#st-form').addEventListener('submit', e => { e.preventDefault(); startOrder(); });
  $('#off-form').addEventListener('submit', e => { e.preventDefault(); connectTo($('#off-base').value); });

  $('#csv-copy').onclick = async () => {
    let csv;
    try { csv = await api('GET', '/api/history.csv'); } catch (e) { toast(e.message, true); return; }
    try { await navigator.clipboard.writeText(csv); toast('Copied. Paste it into a spreadsheet.'); }
    catch (e) { dialog({ title: 'Orders as CSV', text: 'Select all of it and copy.', fields: [{ id: 'csv', type: 'area', value: csv }], ok: 'Done', only: true }); }
  };

  $('#servo-go').onclick = () => {
    const n = parseInt($('#servo-deg').value, 10);
    if (!(n >= 0 && n <= 180)) { toast('The angle must be 0 to 180', true); return; }
    if (S) act('/api/jog', { axis: 'servodeg', n });
  };
  $('#stop-all').onclick = () => { if (!S) return; if (S.m.active) stopOrder(); else act('/api/control', { action: 'stop' }, 'All motors stopped'); };

  $('#cfg-form').addEventListener('submit', e => {
    e.preventDefault();
    if (!C) return;
    const body = {};
    $$('#cfg [data-key]').forEach(i => { const v = parseInt(i.value, 10); if (!isNaN(v) && v !== C.cfg[i.dataset.key]) body[i.dataset.key] = v; });
    if (!Object.keys(body).length) { toast('Nothing was changed'); return; }
    act('/api/config', body, 'Settings saved');
  });
  $('#cfg-reset').onclick = async () => {
    if (await dialog({ title: 'Back to factory settings?', text: 'Every motor, sensor and box setting returns to its default. Stock and finished orders are kept.', ok: 'Reset the settings', danger: true })) act('/api/config/reset', {}, 'Settings reset');
  };

  $('#conn-go').onclick = () => connectTo($('#base').value);
  $('#base').value = store.get('pm.base') || '';
  $('#wifi-form').addEventListener('submit', async e => {
    e.preventDefault();
    const ssid = $('#wifi-ssid').value.trim();
    if (!ssid) { toast('Enter the network name', true); return; }
    try { await api('POST', '/api/wifi', { ssid, pass: $('#wifi-pass').value }); toast('Saved. The board is joining ' + ssid + '. Its own network stays on.'); $('#wifi-pass').value = ''; wifiFor = ''; }
    catch (err) { toast(err.message, true); }
  });
  $('#wifi-forget').onclick = async () => { try { await api('POST', '/api/wifi', { ssid: '', pass: '' }); toast('Forgotten. The board keeps its own network.'); wifiFor = ''; } catch (err) { toast(err.message, true); } };

  const bench = $('#bench');
  $('#bench-tab').onclick = () => { bench.hidden = !bench.hidden; benchLoad(); };
  $('#bench-close').onclick = () => { bench.hidden = true; };
  $('#bench-empty').onclick = () => benchSet({ tray: 0 });
  $('#bench-fill').onclick = () => benchSet({ tray: -1 });
  for (const [id, key] of [['miss', 'missRate'], ['ir1', 'ir1Blind'], ['ir2', 'ir2Blind']]) {
    const el = $('#bench-' + id);
    el.addEventListener('input', () => text($('#bench-' + id + '-o'), el.value + '%'));
    el.addEventListener('change', () => benchSet({ [key]: +el.value }));
  }
  $('#bench-speed').addEventListener('click', e => { const b = e.target.closest('button'); if (b) benchSet({ speed: +b.dataset.s }); });

  $('#modal-form').addEventListener('submit', e => { e.preventDefault(); if (modalDone) modalDone(modalValues()); });
  $('#modal-cancel').onclick = () => modalDone && modalDone(null);
  $('#modal').addEventListener('mousedown', e => { if (e.target.id === 'modal' && modalDone) modalDone(null); });
  document.addEventListener('keydown', e => {
    if (e.key !== 'Escape') return;
    if (modalDone) modalDone(null); else bench.hidden = true;
  });
}

wire();
render(null);
search();
})();
