// PickMate web app. Plain script, no build step, so the same files can live inside the ESP32.
// It talks to /api/* on the board (or the laptop simulator). When there is no board it loads
// the firmware core as WebAssembly and runs a pretend machine inside the page: the demo.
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

// ================================================================ the demo machine (WebAssembly)
const Demo = {
  ex: null, timer: 0, last: 0, carry: 0, savedAt: 0,
  async start() {
    if (!this.ex) {
      if (!window.PICKMATE_CORE_WASM) await loadScript('js/core.wasm.js');
      const mod = await WebAssembly.compile(unb64(window.PICKMATE_CORE_WASM));
      const imports = {};
      for (const i of WebAssembly.Module.imports(mod)) (imports[i.module] = imports[i.module] || {})[i.name] = () => 0;
      this.ex = (await WebAssembly.instantiate(mod, imports)).exports;
      if (this.ex._initialize) this.ex._initialize();
      let have = 0;
      const saved = store.get('pm.demo.v1');
      if (saved) {
        try {
          const raw = unb64(saved);
          if (raw.length === this.ex.pm_w_store_size()) { new Uint8Array(this.ex.memory.buffer).set(raw, this.ex.pm_w_store()); have = 1; }
        } catch (e) { /* start fresh */ }
      }
      this.ex.pm_w_init((Math.random() * 0x7ffffffe | 0) + 1, have, Math.floor(Date.now() / 1000));
    }
    this.last = performance.now();
    clearInterval(this.timer);
    this.timer = setInterval(() => this.tick(), 50);
  },
  stop() { clearInterval(this.timer); this.timer = 0; },
  tick() {
    const now = performance.now();
    const due = now - this.last + this.carry;
    const ms = Math.floor(due / 5) * 5;
    this.last = now; this.carry = due - ms;
    if (ms > 0) this.ex.pm_w_tick(Math.min(ms, 3000));
    if (now - this.savedAt > 2000) {
      this.savedAt = now;
      if (this.ex.pm_w_save()) store.set('pm.demo.v1', b64(new Uint8Array(this.ex.memory.buffer, this.ex.pm_w_store(), this.ex.pm_w_store_size())));
    }
  },
  put(i, s) {
    const bytes = new TextEncoder().encode(s || '');
    const n = Math.min(bytes.length, this.ex.pm_w_in_size() - 1);
    const mem = new Uint8Array(this.ex.memory.buffer), p = this.ex.pm_w_in(i);
    mem.set(bytes.subarray(0, n), p); mem[p + n] = 0;
  },
  call(method, path, body) {
    const q = path.indexOf('?');
    this.put(0, method); this.put(1, q < 0 ? path : path.slice(0, q)); this.put(2, q < 0 ? '' : path.slice(q + 1)); this.put(3, body ? JSON.stringify(body) : '');
    const status = this.ex.pm_w_api();
    const out = new Uint8Array(this.ex.memory.buffer, this.ex.pm_w_out(), this.ex.pm_w_out_len());
    return { status, text: new TextDecoder().decode(out.slice()) };
  },
};
function loadScript(src) {
  return new Promise((ok, fail) => {
    const s = document.createElement('script');
    s.src = src; s.onload = ok; s.onerror = () => fail(new Error('The demo files are missing'));
    document.head.appendChild(s);
  });
}
function unb64(s) { const bin = atob(s), a = new Uint8Array(bin.length); for (let i = 0; i < bin.length; i++) a[i] = bin.charCodeAt(i); return a; }
function b64(a) { let s = ''; for (let i = 0; i < a.length; i++) s += String.fromCharCode(a[i]); return btoa(s); }

// ================================================================ talking to the machine
const T = { mode: 'starting', base: '', fails: 0, gen: 0, note: '' };   // mode: starting | board | laptop | demo
function timedFetch(url, opt, ms) {
  const c = new AbortController(), t = setTimeout(() => c.abort(), ms);
  return fetch(url, Object.assign({ signal: c.signal, cache: 'no-store' }, opt)).finally(() => clearTimeout(t));
}
async function api(method, path, body) {
  let r;
  if (T.mode === 'demo') r = Demo.call(method, path, body);
  else {
    // text/plain keeps the browser from sending a preflight request the board would have to answer
    const res = await timedFetch(T.base + path, { method, body: body ? JSON.stringify(body) : undefined, headers: body ? { 'Content-Type': 'text/plain' } : undefined }, 4000);
    r = { status: res.status, text: await res.text() };
  }
  if (/\.csv$/.test(path)) return r.text;
  let j;
  try { j = JSON.parse(r.text); } catch (e) { throw new Error('The machine sent an answer this page could not read'); }
  if (r.status !== 200 || j.ok === false) throw new Error(j.error || 'The machine refused that');
  return j;
}
async function probe(base) {
  try {
    const r = await timedFetch(base + '/api/info', {}, 1800);
    const j = await r.json();
    return j && j.name === 'PickMate' ? j : null;
  } catch (e) { return null; }
}
function resetState() { S = null; H = { hist: [], moves: [] }; C = null; LOG = []; seq = 0; histN = -1; cfgN = -1; lineSig = ''; T.fails = 0; T.gen++; }
async function useBoard(base, info) {
  Demo.stop(); resetState();
  T.base = base; T.mode = info.sim ? 'laptop' : 'board'; T.note = '';
  try { await api('POST', '/api/control', { action: 'time', epoch: Math.floor(Date.now() / 1000) }); } catch (e) { /* the clock is a nicety */ }
  poll(T.gen);
}
async function useDemo(note) {          // returns an error message, or '' when the demo is running
  try { await Demo.start(); } catch (e) { return e.message || 'The demo could not start in this browser'; }
  resetState();
  T.mode = 'demo'; T.base = ''; T.note = note || '';
  poll(T.gen);
  return '';
}
async function boot() {
  const saved = store.get('pm.base') || '';
  const ownHost = /^https?:$/.test(location.protocol) && /^(localhost|\d+\.\d+\.\d+\.\d+|.+\.local)$/.test(location.hostname);
  let info = null, base = '';
  if (store.get('pm.mode') !== 'demo') {
    if (saved) { base = saved; info = await probe(saved); }
    if (!info && ownHost) { base = ''; info = await probe(''); }
  }
  if (info) await useBoard(base, info);
  else {
    const err = await useDemo(saved ? 'No board answered at ' + saved + ', so this is the demo.' : '');
    if (err) { T.note = 'Nothing to show yet: no board answered, and the demo could not start (' + err + ').'; renderChrome(); }
  }
}

let S = null, H = { hist: [], moves: [] }, C = null, LOG = [], seq = 0, histN = -1, cfgN = -1;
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
  setTimeout(() => poll(gen), S && S.m.active ? 300 : 800);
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
async function loadHistory() { try { H = await api('GET', '/api/history'); renderOrders(); renderInventory(); renderLive(S); } catch (e) { /* next poll retries */ } }
async function loadConfig() { try { C = await api('GET', '/api/config'); renderConfig(); lineSig = ''; if (S) renderLine(S); } catch (e) { cfgN = -1; } }
async function act(path, body, done) {
  try {
    const r = await api('POST', path, body);
    if (done) toast(done);
    try { onState(await api('GET', '/api/state?since=' + seq)); } catch (e) { /* the poll will catch up */ }
    loadHistory();
    return r;
  } catch (e) { toast(e.name === 'AbortError' || e instanceof TypeError ? 'The machine did not answer. Check the connection.' : e.message, true); return null; }
}

// ================================================================ words
const RESULT = {
  ok: ['Correct', 'good'], mismatch: ['Sensors disagree', 'bad'], over: ['Too many', 'bad'], short: ['Too few', 'bad'],
  aborted: ['Stopped early', 'quiet'], unverified: ['Not checked', 'warn'],
};
const skuName = id => { const k = S && S.skus.find(x => x.id === id); return k ? k.name : (id || 'nothing'); };
const dur = sec => Math.floor(sec / 60) + ':' + String(Math.floor(sec % 60)).padStart(2, '0');
function clock(epoch) {
  if (!epoch) return '';
  const d = new Date(epoch * 1000);
  return d.toLocaleDateString(undefined, { day: 'numeric', month: 'short' }) + ', ' + d.toLocaleTimeString(undefined, { hour: '2-digit', minute: '2-digit' });
}
function statusLine(s) {
  const m = s.m, q = s.queue[0];
  if (m.state === 'fault') return [m.fault === 'empty' ? 'Stopped: no screws are coming out. Refill the magazine or clear the jam, then press Resume.' : 'Stopped: a motor did not finish its move. Check the wiring and the 5 V supply.', 'bad'];
  if (m.state === 'paused') return ['Paused at ' + m.ir1 + ' of ' + m.target + '.', 'warn'];
  if (m.state === 'running') return ['Picking order #' + m.orderId + ': ' + m.ir1 + ' of ' + m.target + ' ' + skuName(m.sku), ''];
  if (m.state === 'flushing') return ['Order #' + m.orderId + ': carrying the last screws to the box', ''];
  if (m.state === 'moving') return ['Order #' + m.orderId + (oneBox(s) ? ': getting the box ready' : ': turning the box to bay ' + (m.bay + 1)), ''];
  if (m.wait === 'changeover' && q) return ['Waiting: order #' + q.id + ' needs ' + skuName(q.sku) + ' in the magazine', 'warn'];
  if (m.wait === 'bays') return [oneBox(s) ? 'Waiting: the box is full. Take the screws out and mark it as emptied' : 'Waiting: no empty bay. Take the screws out and mark a bay as emptied', 'warn'];
  if (m.wait === 'stock' && q) return ['Waiting: not enough ' + skuName(q.sku) + ' in stock for order #' + q.id, 'warn'];
  if (m.wait === 'start') return ['Ready: press Start to run the queue', ''];
  return ['Ready. The magazine holds ' + skuName(s.loaded) + '.', ''];
}

// ================================================================ bars, header, floating buttons
let barAt = 0, barTimer = 0;
function barMessages() {
  const list = ['PickMate: you type the number, it picks exactly that.'];
  if (T.note) list.unshift(T.note);
  if (T.mode === 'demo') list.push('Demo mode: a pretend machine is running in your browser. Nothing here moves real hardware.');
  if (T.mode === 'laptop') list.push('Laptop simulator: the real firmware logic driving a pretend machine.');
  if (T.mode === 'board') list.push('Connected to the PickMate board' + (S && S.net.ip ? ' at ' + S.net.ip : '') + '.');
  list.push('Every screw is counted twice, by IR 1 and by IR 2. If the counts differ, the buzzer sounds.');
  if (S) for (const k of S.skus) if (k.stock <= k.reorder) list.push(k.name + ' is running low: ' + k.stock + ' left.');
  return list;
}
function showBar(step) {
  const list = barMessages();
  barAt = (barAt + step + list.length) % list.length;
  text($('#bar1-text'), list[barAt]);
}
function renderChrome() {
  const off = T.fails >= 3;
  const conn = $('#conn');
  conn.className = 'conn ' + (off ? 'is-off' : T.mode === 'board' ? 'is-board' : T.mode === 'starting' ? '' : 'is-sim');
  text($('#conn-text'), off ? 'Offline' : { board: 'Board', laptop: 'Simulator', demo: 'Demo', starting: 'Starting' }[T.mode]);
  const b2 = $('#bar2');
  let line = ['Starting up', ''];
  if (off) line = ['Cannot reach the machine' + (T.base ? ' at ' + T.base : '') + '. Trying again.', 'bad'];
  else if (T.mode === 'starting' && T.note) line = [T.note, 'bad'];
  else if (S) line = statusLine(S);
  text($('#bar2-text'), line[0]);
  b2.className = 'bar bar-status' + (line[1] === 'bad' ? ' is-bad' : line[1] === 'warn' ? ' is-warn' : '');
  showBar(0);

  const n = S ? S.queue.length : 0;
  const badge = $('#queue-badge'); badge.hidden = !n; text(badge, n);
  const bub = $('#bubble'), bt = $('#bubble-text');
  const active = S && S.m.active;
  bt.hidden = !active; $('svg', bub).style.display = active ? 'none' : '';
  if (active) text(bt, S.m.ir1 + '/' + S.m.target);
  bub.classList.toggle('is-bad', !!(S && S.m.state === 'fault'));
  $('#bench-tab').hidden = !(T.mode === 'demo' || T.mode === 'laptop');
  $('#csv-link').hidden = !(T.mode === 'board' || T.mode === 'laptop');
  if (!$('#csv-link').hidden) $('#csv-link').href = T.base + '/api/history.csv';
}

// ================================================================ pick view
const sel = { sku: '', bay: -1 };
// One box (the default) or several bays on the servo: the board lists only the bays that are switched on.
const oneBox = s => s.bays.length === 1;
const intoBay = (s, i) => oneBox(s) ? '' : ' into bay ' + (i + 1);
function renderPick(s) {
  if (!sel.sku || !s.skus.some(k => k.id === sel.sku)) sel.sku = s.loaded || (s.skus[0] && s.skus[0].id) || '';
  html($('#sku-cards'), s.skus.map(k => {
    const tag = k.id === s.loaded ? '<span class="tag tag-tray">In the magazine</span>' : '';
    const stock = k.stock <= 0 ? '<span class="tag tag-bad">Out of stock</span>' : k.stock <= k.reorder ? '<span class="tag tag-warn">Low</span>' : '';
    return '<button type="button" class="card' + (k.id === sel.sku ? ' on' : '') + '" data-sku="' + esc(k.id) + '" aria-pressed="' + (k.id === sel.sku) + '">' +
      '<span class="card-art"><svg viewBox="0 0 132 52"><use href="#screw"/></svg></span>' + tag +
      '<span class="card-name">' + esc(k.name) + '</span><span class="card-meta">' + k.stock + ' in stock ' + stock + '</span></button>';
  }).join('') || '<p class="empty">No screws yet. Add one under Inventory.</p>');
  renderOrderSum();

  // what the machine is waiting for, with the button that unblocks it
  const m = s.m, q = s.queue[0];
  let p = '';
  if (m.state === 'fault') p = '<p><b>' + esc(statusLine(s)[0]) + '</b></p><button class="btn btn-primary" data-act="resume">Resume</button><button class="btn btn-danger" data-act="abort">Stop this order</button>';
  else if (!m.active && q && m.wait === 'changeover') p = '<p><b>Order #' + q.id + ' needs ' + esc(skuName(q.sku)) + '.</b> The magazine holds ' + esc(skuName(s.loaded)) + '. Take those out, load the new screws, then confirm.</p><button class="btn btn-primary" data-load="' + esc(q.sku) + '">The magazine now holds ' + esc(skuName(q.sku)) + '</button>';
  else if (!m.active && q && m.wait === 'bays') p = oneBox(s) ? '<p><b>Order #' + q.id + ' is waiting for the box.</b> Take the screws of the last order out, then confirm.</p><button class="btn btn-primary" data-clear="-1">The box is emptied</button>'
    : '<p><b>Order #' + q.id + ' is waiting for an empty bay.</b> Take the screws out of the box, then mark the bays as emptied.</p><button class="btn btn-primary" data-clear="-1">All bays are emptied</button>';
  else if (!m.active && q && m.wait === 'stock') p = '<p><b>Order #' + q.id + ' needs ' + q.qty + ' &times; ' + esc(skuName(q.sku)) + '</b>, more than the stock list shows. Refill and update the stock, or remove the order.</p><a class="btn" href="#inventory">Open inventory</a>';
  else if (!m.active && q && m.wait === 'start') p = '<p><b>Order #' + q.id + ' is ready.</b></p><button class="btn btn-primary" data-act="start">Start</button>';
  const box = $('#prompt');
  box.hidden = !p; box.className = 'prompt' + (m.state === 'fault' ? ' is-bad' : '');
  html(box, p);

  html($('#now'), m.active
    ? '<div class="now">Order #' + m.orderId + ' is running: <b>' + m.ir1 + ' of ' + m.target + '</b>' + intoBay(s, m.bay) + '. <a href="#live">Watch it</a><div class="now-bar"><i style="width:' + pct(m.ir1, m.target) + '%"></i></div></div>'
    : '');
  html($('#queue'), s.queue.map(o =>
    '<li><span class="q-id">#' + o.id + '</span><span class="q-what"><b>' + o.qty + ' &times;</b> ' + esc(skuName(o.sku)) +
    '<small>' + [oneBox(s) ? '' : o.bay < 0 ? 'First empty bay' : 'Bay ' + (o.bay + 1), esc(o.note)].filter(Boolean).join(' &middot; ') + '</small></span>' +
    '<button class="link" data-cancel="' + o.id + '">Remove</button></li>').join('') ||
    (m.active ? '' : '<li class="empty">Nothing is waiting. Add an order to get going.</li>'));

  html($('#bays'), s.bays.map((b, i) => {
    const res = RESULT[b.result] || RESULT.ok;
    const tag = b.state === 'free' ? '<span class="tag tag-quiet">Empty</span>' : b.state === 'filling' ? '<span class="tag tag-tray">Filling</span>' : '<span class="tag tag-' + res[1] + '">' + res[0] + '</span>';
    return '<div class="bay is-' + b.state + '"><div class="bay-top"><span>' + (oneBox(s) ? 'Box' : 'Bay ' + (i + 1)) + '</span>' + tag + '</div>' +
      '<div class="bay-n' + (b.state === 'free' ? ' is-free' : '') + '">' + (b.state === 'free' ? '0' : b.qty) + '</div>' +
      '<div>' + (b.state === 'free' ? 'Ready for an order' : 'Order #' + b.orderId + ' &middot; ' + esc(skuName(b.sku))) + '</div>' +
      (b.state === 'ready' ? '<button class="btn btn-small" data-clear="' + i + '">Mark as emptied</button>' : '') + '</div>';
  }).join(''));

  text($('#bays-title'), oneBox(s) ? 'Output box' : 'Bays');
  $('#bay-field').hidden = oneBox(s);
  if (sel.bay >= s.bays.length) sel.bay = -1;
  $$('#bay-seg button').forEach(b => { b.classList.toggle('on', +b.dataset.bay === sel.bay); b.hidden = +b.dataset.bay >= s.bays.length; });
  $$('#jog-bays button').forEach(b => { b.hidden = +b.dataset.n >= s.bays.length; if (oneBox(s)) b.textContent = 'Box position'; else b.textContent = 'Bay ' + (+b.dataset.n + 1); });
  const hint = sel.bay < 0 ? 'Auto uses the first empty bay.' : s.bays[sel.bay].state === 'free' ? 'Bay ' + (sel.bay + 1) + ' is empty.' : 'Bay ' + (sel.bay + 1) + ' is in use. The order will wait until it is marked as emptied.';
  text($('#bay-hint'), hint);
}
const pct = (a, b) => b > 0 ? Math.max(0, Math.min(100, Math.round(a * 100 / b))) : 0;
function renderOrderSum() {
  if (!S) return;
  const k = S.skus.find(x => x.id === sel.sku), qty = parseInt($('#qty').value, 10) || 0;
  let t = k ? qty + ' × ' + k.name : 'Choose a screw';
  if (k && k.id !== S.loaded) t += '. Needs these screws loaded first';
  if (k && qty > k.stock) t += '. Only ' + k.stock + ' in stock';
  text($('#order-sum'), t);
}

// ================================================================ live view
function renderLive(s) {
  if (!s) return;
  const m = s.m, last = H.hist[0];
  const show = m.active ? { id: m.orderId, sku: m.sku, target: m.target, ir1: m.ir1, ir2: m.ir2, miss: m.miss, sec: m.elapsed / 1000, bay: m.bay, note: m.note }
    : last ? { id: last.id, sku: last.sku, target: last.qty, ir1: last.ir1, ir2: last.ir2, miss: last.miss, sec: last.seconds, bay: last.bay, note: last.note, result: last.result } : null;
  text($('#live-title'), m.active ? 'Order #' + m.orderId : show ? 'Last order: #' + show.id : 'Live line');
  text($('#live-sub'), show ? show.target + ' × ' + skuName(show.sku) + intoBay(s, show.bay) + (show.note ? ' · ' + show.note : '') : 'Nothing has run yet. Queue an order to see the line move.');
  text($('#n-target'), show ? show.target : 0); text($('#n-ir1'), show ? show.ir1 : 0); text($('#n-ir2'), show ? show.ir2 : 0);
  text($('#n-miss'), show ? show.miss : 0); text($('#n-time'), dur(show ? show.sec : 0));
  $('#progress').style.width = (show ? pct(show.ir1, show.target) : 0) + '%';
  const bad = show && show.result && RESULT[show.result] && RESULT[show.result][1] === 'bad';
  $('#n-ir1').parentNode.classList.toggle('is-bad', !!bad); $('#n-ir2').parentNode.classList.toggle('is-bad', !!bad);

  let v = '';
  if (m.active && C && C.cfg.verify === 2) v = 'IR 2 sits ' + (C.cfg.d2 - C.cfg.d1) + ' pockets after IR 1, so its count runs a little behind until the strip is clear.';
  else if (m.active && C && C.cfg.verify === 1) v = 'Only IR 1 is checking. IR 2 is switched off in the settings.';
  else if (m.active && C) v = 'The sensors are switched off, so the counts are what the drum was told to drop.';
  else if (show && show.result) v = { ok: 'Both sensors agree with the order. The count is correct.', mismatch: 'IR 1 and IR 2 counted different numbers. Recount by hand.', over: 'More screws went through than were ordered. Recount by hand.',
    short: 'Fewer screws went through than were ordered. Recount by hand.', aborted: 'This order was stopped early. The box holds what the sensors counted.', unverified: 'This order ran with the sensors switched off, so nothing checked the count.' }[show.result] || '';
  text($('#verdict'), v);

  const alert = $('#live-alert');
  alert.hidden = m.state !== 'fault'; alert.className = 'alert is-bad';
  if (m.state === 'fault') html(alert, '<p><b>' + esc(statusLine(s)[0]) + '</b></p>');

  const B = (label, a, cls) => '<button class="btn ' + (cls || '') + '" data-act="' + a + '">' + label + '</button>';
  let c = '';
  if (m.state === 'fault') c = B('Resume', 'resume', 'btn-primary') + B('Stop this order', 'abort', 'btn-danger');
  else if (m.state === 'paused') c = B('Resume', 'resume', 'btn-primary') + B('Stop this order', 'abort', 'btn-danger');
  else if (m.active) c = B('Pause', 'pause') + B('Stop this order', 'abort', 'btn-danger');
  else if (m.wait === 'start') c = B('Start', 'start', 'btn-primary');
  else c = '<a class="btn btn-primary" href="#pick">New order</a>';
  if (m.buzz) c += B('Silence the buzzer', 'mute');
  html($('#controls'), c);

  html($('#log'), LOG.slice().reverse().map(e =>
    '<li class="l' + e.l + '"><time>' + new Date(e.at).toLocaleTimeString(undefined, { hour: '2-digit', minute: '2-digit', second: '2-digit', hour12: false }) + '</time><span>' + esc(e.x) + '</span></li>').join('') ||
    '<li><span>Nothing yet.</span></li>');
}

// The picture of the machine: magazine and drum on the left, the strip with its pockets, two IR sensors, the box.
let lineSig = '', lineCycle = -1;
const X0 = 110, YS = 226, END_GAP = 24, BIN = 60;
function pitch() { return 700 / C.cfg.dEnd; }
function renderLine(s, prev) {
  if (!C) return;
  const c = C.cfg, P = pitch(), host = $('#line'), nb = s.bays.length;
  const sig = [c.dEnd, c.d1, c.d2, c.grooves, c.dropSensor, c.verify, nb].join();
  const xEnd = X0 + c.dEnd * P, xFall = xEnd + END_GAP;
  if (sig !== lineSig) {
    lineSig = sig; lineCycle = -1;
    let g = '';
    for (let k = 0; k < c.grooves; k++) g += '<rect x="' + (X0 - 9) + '" y="' + (128 - 46) + '" width="18" height="12" rx="3" fill="#edf4ef" stroke="#121212" stroke-width="2" transform="rotate(' + (k * 360 / c.grooves) + ' ' + X0 + ' 128)"/>';
    let v = '';
    for (let i = 0; i <= c.dEnd; i++) v += '<path d="M' + (X0 + i * P - 11) + ' ' + YS + 'l11 9 11-9" fill="none" stroke="#121212" stroke-width="2"/>';
    const ir = (n, d, on) => '<g class="m-ir" id="m-ir' + n + '" opacity="' + (on ? 1 : .3) + '"><text class="m-strong" x="' + (X0 + d * P) + '" y="150" text-anchor="middle">IR ' + n + '</text>' +
      '<rect class="eye" x="' + (X0 + d * P - 14) + '" y="158" width="28" height="18" rx="2"/><path class="beam" d="M' + (X0 + d * P) + ' 176V210"/></g>';
    let bins = '';
    for (let i = 0; i < nb; i++) bins += '<g class="m-bin" id="m-bin' + i + '"><rect x="' + (i * BIN - 26) + '" y="272" width="52" height="56" fill="#fff" stroke="#121212" stroke-width="2"/>' +
      '<text class="m-label" x="' + (i * BIN) + '" y="290" text-anchor="middle">' + (nb === 1 ? 'Box' : 'Bay ' + (i + 1)) + '</text><text class="m-num" id="m-binq' + i + '" x="' + (i * BIN) + '" y="318" text-anchor="middle">0</text></g>';
    host.innerHTML = '<svg viewBox="0 0 1050 344" role="img" aria-label="The machine: magazine and drum, link strip with two IR sensors, and the box the screws fall into">' +
      '<path d="M52 16h116l-34 60h-48z" fill="#fff" stroke="#121212" stroke-width="2"/><text class="m-strong" x="182" y="34" id="m-tray">Magazine</text><text class="m-label" x="182" y="54" id="m-stock"></text>' +
      '<g class="m-drum" id="m-drum"><circle cx="' + X0 + '" cy="128" r="46" fill="#fff" stroke="#121212" stroke-width="2"/>' + g + '<circle cx="' + X0 + '" cy="128" r="6" fill="#121212"/></g>' +
      '<text class="m-label" x="182" y="124">Drum, ' + c.grooves + ' grooves</text>' +
      (c.dropSensor ? '<g class="m-ir" id="m-ir0"><rect class="eye" x="' + (X0 + 24) + '" y="184" width="22" height="14" rx="2"/><text class="m-label" x="' + (X0 + 52) + '" y="196">Drum exit sensor</text></g>' : '') +
      '<rect x="' + (X0 - 30) + '" y="' + YS + '" width="' + (c.dEnd * P + 60) + '" height="24" rx="12" fill="#fff" stroke="#121212" stroke-width="2"/>' +
      '<circle cx="' + (X0 - 16) + '" cy="' + (YS + 12) + '" r="6" fill="#121212"/><circle cx="' + (xEnd + 16) + '" cy="' + (YS + 12) + '" r="6" fill="#121212"/>' + v +
      ir(1, c.d1, c.verify >= 1) + ir(2, c.d2, c.verify === 2) +
      '<g class="m-pockets" id="m-pockets" style="--pitch:-' + P.toFixed(1) + 'px"></g>' +
      '<path d="M' + xFall + ' ' + (YS + 6) + 'v34m-6-8 6 8 6-8" fill="none" stroke="#0b8442" stroke-width="2"/>' +
      '<g class="m-box" id="m-box">' + bins + '</g>' +
      '<text class="m-label" x="' + (X0 - 30) + '" y="' + (YS + 48) + '">Link strip, ' + (c.dEnd + 1) + ' pockets shown</text></svg>';
  }
  const m = s.m;
  text($('#m-tray'), 'Magazine: ' + skuName(s.loaded));
  const k = s.skus.find(x => x.id === s.loaded);
  text($('#m-stock'), k ? k.stock + ' in stock' : 'Nothing loaded');
  $('#m-drum').style.transform = 'rotate(' + (m.drum * 360 / c.grooves) + 'deg)';

  let p = '';
  for (let i = 0; i < m.pockets.length; i++) {
    const st = m.pockets[i], x = X0 + i * P;
    if (st === '4') p += '<path d="M' + (x - 6) + ' ' + (YS - 10) + 'l12 8m0-8-12 8" stroke="#c0262d" stroke-width="2.5"/>';
    else if (st !== '0') p += '<rect x="' + (x - 10) + '" y="' + (YS - 9) + '" width="20" height="10" rx="2" stroke-width="2" ' +
      (st === '1' ? 'fill="#fff" stroke="#121212"' : st === '2' ? 'fill="#bdeccf" stroke="#17ad56"' : 'fill="#0b6b36" stroke="#0b6b36"') + '/>';
  }
  const pk = $('#m-pockets');
  if (cache.get(pk) !== p) { cache.set(pk, p); pk.innerHTML = p; }
  if (m.cycle !== lineCycle) {
    if (lineCycle >= 0 && m.cycle > lineCycle) { pk.classList.remove('shift'); void pk.getBBox(); pk.classList.add('shift'); }
    lineCycle = m.cycle;
  }
  if (prev && m.active) {
    if (m.ir1 > prev.m.ir1) flash('#m-ir1');
    if (m.ir2 > prev.m.ir2) flash('#m-ir2');
    if (m.ir[0]) flash('#m-ir0');
  }
  // which bay sits under the end of the strip, from the servo angle
  const ang = [c.bay0, c.bay1, c.bay2, c.bay3];
  let f = 0;
  for (let i = 0; i < 3; i++) if (ang[i + 1] !== ang[i]) { const t = (m.servo - ang[i]) / (ang[i + 1] - ang[i]); if (t >= 0 && (t <= 1 || i === 2)) { f = i + Math.min(t, 1); break; } }
  $('#m-box').style.transform = 'translateX(' + (xFall - f * BIN) + 'px)';
  s.bays.forEach((b, i) => { const q = $('#m-binq' + i); if (!q) return; text(q, b.state === 'free' ? 0 : b.qty); $('#m-bin' + i).classList.toggle('on', m.active && m.bay === i); });
}
function flash(id) { const el = $(id); if (!el) return; el.classList.remove('flash'); void el.getBBox(); el.classList.add('flash'); }

// ================================================================ orders view
function renderOrders() {
  if (!S) return;
  const good = H.hist.filter(h => h.result === 'ok').length, judged = H.hist.filter(h => h.result !== 'aborted').length;
  html($('#order-tiles'),
    '<div class="tile"><span>Orders finished</span><b>' + S.totals.orders + '</b></div>' +
    '<div class="tile"><span>Screws delivered</span><b>' + S.totals.pieces + '</b></div>' +
    '<div class="tile tile-accent"><span>Correct, of the last ' + judged + '</span><b>' + good + '</b></div>');
  html($('#hist'), '<thead><tr><th>Order</th><th>Screw</th><th class="num">Ordered</th><th class="num">IR 1</th><th class="num">IR 2</th><th class="num">Empty grooves</th>' + (oneBox(S) ? '' : '<th class="num">Bay</th>') + '<th>Result</th><th class="num">Took</th><th>Finished</th></tr></thead><tbody>' +
    (H.hist.map(h => {
      const r = RESULT[h.result] || RESULT.ok, off = h.ir1 !== h.qty || (h.result === 'mismatch');
      return '<tr><td class="strong">#' + h.id + '</td><td>' + esc(skuName(h.sku)) + (h.note ? '<small>' + esc(h.note) + '</small>' : '') + '</td><td class="num">' + h.qty + '</td>' +
        '<td class="num' + (off ? ' diff' : '') + '">' + h.ir1 + '</td><td class="num' + (h.ir2 !== h.ir1 ? ' diff' : '') + '">' + h.ir2 + '</td><td class="num">' + h.miss + '</td>' + (oneBox(S) ? '' : '<td class="num">' + (h.bay + 1) + '</td>') +
        '<td><span class="tag tag-' + r[1] + '">' + r[0] + '</span></td><td class="num">' + dur(h.seconds) + '</td><td>' + (clock(h.epoch) || 'Clock not set') + '</td></tr>';
    }).join('') || '<tr><td colspan="10">No orders have finished yet.</td></tr>') + '</tbody>');
}

// ================================================================ inventory view
function renderInventory() {
  if (!S) return;
  html($('#stock'), '<thead><tr><th>Screw</th><th class="num">In stock</th><th class="num">Reorder at</th><th class="num">Picked so far</th><th>Status</th><th>Change</th></tr></thead><tbody>' +
    S.skus.map(k => {
      const st = k.stock <= 0 ? '<span class="tag tag-bad">Out of stock</span>' : k.stock <= k.reorder ? '<span class="tag tag-warn">Low</span>' : '<span class="tag tag-good">In stock</span>';
      const id = esc(k.id);
      return '<tr><td class="strong">' + esc(k.name) + '<small>' + id + '</small></td><td class="num strong">' + k.stock + '</td><td class="num">' + k.reorder + '</td><td class="num">' + k.picked + '</td>' +
        '<td>' + st + (k.id === S.loaded ? ' <span class="tag tag-tray">In the magazine</span>' : '') + '</td>' +
        '<td><div class="acts"><button class="link" data-refill="' + id + '">Refill</button><button class="link" data-count="' + id + '">Recount</button>' +
        (k.id === S.loaded ? '' : '<button class="link" data-load="' + id + '">Load into magazine</button>') +
        '<button class="link" data-edit="' + id + '">Edit</button><button class="link" data-del="' + id + '">Delete</button></div></td></tr>';
    }).join('') + '</tbody>');
  html($('#moves'), '<thead><tr><th>When</th><th>Screw</th><th class="num">Change</th><th class="num">Stock after</th><th>Why</th></tr></thead><tbody>' +
    (H.moves.map(v => '<tr><td>' + (clock(v.epoch) || 'Clock not set') + '</td><td>' + esc(skuName(v.sku)) + '</td><td class="num strong">' + (v.delta > 0 ? '+' : '') + v.delta + '</td><td class="num">' + v.after + '</td><td>' + esc(v.reason) + '</td></tr>').join('') ||
      '<tr><td colspan="5">No stock changes yet.</td></tr>') + '</tbody>');
}

// ================================================================ machine view
const YN = { 0: 'No', 1: 'Yes' }, DIR = { 1: 'Forward', '-1': 'Reversed' };
const CFG = [
  ['Motors', [
    ['drumSteps', 'Drum: steps per turn', '4096 for a 28BYJ-48 in half-step'], ['grooves', 'Grooves on the drum'],
    ['drumRpm10', 'Drum speed', 'In tenths of rpm: 100 is 10 turns a minute'], ['drumDir', 'Drum direction', '', DIR],
    ['stripSteps', 'Strip: steps per turn'], ['teeth', 'Sprocket teeth', 'Pockets moved per turn'],
    ['stripRpm10', 'Strip speed', 'In tenths of rpm'], ['stripDir', 'Strip direction', '', DIR],
    ['fast', 'Drop while the strip moves', 'Quicker, a little less forgiving', YN], ['hold', 'Keep motors powered when idle', 'Holds position, warms the motors', YN],
  ]],
  ['Sensors', [
    ['verify', 'Checking', '', { 2: 'IR 1 and IR 2', 1: 'IR 1 only', 0: 'Off, trust the drum' }],
    ['retry', 'Empty grooves before stopping', 'In a row'],
    ['d1', 'IR 1 position', 'Pockets from the drum'], ['d2', 'IR 2 position', 'Pockets from the drum'],
    ['dEnd', 'End of the strip', 'Pockets from the drum to the drop'], ['irLow', 'Sensor output on a screw', '', { 1: 'Low (most modules)', 0: 'High' }],
    ['dropSensor', 'Third sensor at the drum exit', '', { 0: 'Not fitted', 1: 'Fitted' }], ['dropWaitMs', 'Wait at the drum exit', 'Milliseconds'],
  ]],
  ['Box', [
    ['bayCount', 'Boxes to fill', '', { 1: 'One box', 2: '2 bays on the servo', 3: '3 bays on the servo', 4: '4 bays on the servo' }],
    ['bay0', 'Bay 1 angle (the single box)', 'Degrees'], ['bay1', 'Bay 2 angle', 'Degrees'], ['bay2', 'Bay 3 angle', 'Degrees'], ['bay3', 'Bay 4 angle', 'Degrees'],
    ['servoMinUs', 'Servo pulse at 0°', 'Microseconds'], ['servoMaxUs', 'Servo pulse at 180°', 'Microseconds'], ['settleMs', 'Wait after the box turns', 'Milliseconds'],
  ]],
  ['Behaviour', [
    ['autostart', 'Start orders', '', { 1: 'As soon as they are queued', 0: 'When Start is pressed' }], ['buzzer', 'Buzzer', '', { 1: 'On', 0: 'Off' }],
  ]],
];
function renderConfig() {
  if (!C) return;
  $('#cfg').innerHTML = CFG.map(g => '<div class="panel"><h3>' + g[0] + '</h3><div class="cfg-grid">' + g[1].map(f => {
    const key = f[0], val = C.cfg[key], lim = C.limits[key] || [0, 0, 0];
    const input = f[3]
      ? '<select id="cfg-' + key + '" data-key="' + key + '">' + Object.keys(f[3]).map(o => '<option value="' + o + '"' + (String(val) === o ? ' selected' : '') + '>' + esc(f[3][o]) + '</option>').join('') + '</select>'
      : '<input id="cfg-' + key + '" data-key="' + key + '" type="number" inputmode="numeric" min="' + lim[0] + '" max="' + lim[1] + '" value="' + val + '">';
    return '<label class="field" for="cfg-' + key + '">' + esc(f[1]) + input + '<small>' + esc(f[2] || '') + (f[3] ? '' : (f[2] ? '. ' : '') + lim[0] + ' to ' + lim[1]) + '</small></label>';
  }).join('') + '</div></div>').join('');
}
let wifiFor = '';
function renderMachine(s) {
  const up = Math.floor(s.up / 1000);
  const where = { board: 'on the board', laptop: 'in the laptop simulator', demo: 'as a demo in your browser' }[T.mode] || '';
  text($('#about'), 'Firmware ' + s.fw + ', running ' + where + ' for ' + (up >= 3600 ? Math.floor(up / 3600) + ' h ' : '') + Math.floor(up % 3600 / 60) + ' min.');
  text($('#foot-fw'), 'Firmware ' + s.fw + (T.mode === 'demo' ? ' · demo' : T.mode === 'laptop' ? ' · simulator' : ''));
  text($('#conn-long'), T.mode === 'board' ? 'Connected to the board' + (T.base ? ' at ' + T.base : ' that served this page') + '.'
    : T.mode === 'laptop' ? 'Connected to the laptop simulator. It runs the same firmware logic as the board, with a pretend machine.'
    : 'This is the demo. The firmware logic runs inside this page with a pretend machine, so nothing real moves.');
  if (T.mode + T.base !== wifiFor) {
    wifiFor = T.mode + T.base;
    const form = $('#wifi-form');
    form.hidden = T.mode !== 'board';
    if (T.mode !== 'board') text($('#wifi-now'), 'Wi-Fi is set on the board itself. Connect to a board to change it.');
    else api('GET', '/api/wifi').then(w => {
      text($('#wifi-now'), 'The board always offers its own network, ' + w.ap + ' (' + w.apIp + '). ' + (w.connected ? 'It has also joined ' + w.ssid + ' as ' + w.ip + '.' : w.ssid ? 'It is trying to join ' + w.ssid + '.' : 'It has not joined another network.'));
      $('#wifi-ssid').value = w.ssid || '';
    }).catch(() => text($('#wifi-now'), 'Could not read the Wi-Fi details from the board.'));
  }
}

// ================================================================ test bench (pretend machines only)
async function benchLoad() {
  if ($('#bench').hidden || !S) return;
  try {
    const b = await api('GET', '/api/sim');
    text($('#bench-tray'), b.tray + ' screws are really in the magazine.');
    for (const [id, v] of [['miss', b.missRate], ['ir1', b.ir1Blind], ['ir2', b.ir2Blind]]) {
      const el = $('#bench-' + id);
      if (document.activeElement !== el) el.value = v;
      text($('#bench-' + id + '-o'), el.value + '%');
    }
    $$('#bench-speed button').forEach(x => x.classList.toggle('on', +x.dataset.s === b.speed));
    html($('#bench-truth'), '<thead><tr><th>' + (oneBox(S) ? 'Box' : 'Bay') + '</th><th class="num">Really in it</th><th class="num">PickMate says</th></tr></thead><tbody>' +
      S.bays.map((y, i) => { const says = y.state === 'free' ? 0 : y.qty, wrong = y.state === 'ready' && says !== b.box[i];
        return '<tr><td>' + (oneBox(S) ? 'Box' : 'Bay ' + (i + 1)) + '</td><td class="num">' + b.box[i] + '</td><td class="num' + (wrong ? ' diff' : '') + '">' + says + '</td></tr>'; }).join('') +
      (b.lost ? '<tr><td colspan="2">Fell while the box was turning</td><td class="num diff">' + b.lost + '</td></tr>' : '') + '</tbody>');
  } catch (e) { /* drawer just stays as it was */ }
}
async function benchSet(body) { try { await api('POST', '/api/sim', body); } catch (e) { toast(e.message, true); } benchLoad(); }

// ================================================================ dialogs and toasts
let modalDone = null;
function dialog(o) {
  $('#modal-title').textContent = o.title;
  $('#modal-text').textContent = o.text || ''; $('#modal-text').hidden = !o.text;
  $('#modal-fields').innerHTML = (o.fields || []).map(f => f.type === 'area'
    ? '<textarea id="m-' + f.id + '" readonly>' + esc(f.value) + '</textarea>'
    : '<label class="field" for="m-' + f.id + '">' + esc(f.label) + '<input id="m-' + f.id + '" type="' + (f.type || 'text') + '"' + (f.type === 'number' ? ' inputmode="numeric" min="' + (f.min || 0) + '" max="' + (f.max || 1000000) + '"' : ' maxlength="' + (f.max || 31) + '"') +
      ' value="' + esc(f.value == null ? '' : f.value) + '"' + (f.readonly ? ' readonly' : '') + '>' + (f.hint ? '<small>' + esc(f.hint) + '</small>' : '') + '</label>').join('');
  const ok = $('#modal-ok');
  ok.textContent = o.ok || 'OK'; ok.className = 'btn ' + (o.danger ? 'btn-danger' : 'btn-primary');
  $('#modal-cancel').hidden = !!o.only;
  $('#modal').hidden = false;
  const first = $('#modal-fields input:not([readonly]), #modal-fields textarea') || ok;
  first.focus(); if (first.select) first.select();
  return new Promise(res => { modalDone = v => { $('#modal').hidden = true; modalDone = null; res(v); }; });
}
function modalValues() { const v = {}; $$('#modal-fields input, #modal-fields textarea').forEach(i => { v[i.id.slice(2)] = i.type === 'number' ? parseInt(i.value, 10) : i.value.trim(); }); return v; }
let toastTimer = 0;
function toast(msg, bad) {
  const t = $('#toast');
  t.textContent = msg; t.className = 'toast' + (bad ? ' is-bad' : ''); t.hidden = false;
  clearTimeout(toastTimer); toastTimer = setTimeout(() => { t.hidden = true; }, bad ? 5000 : 2600);
}

// ================================================================ drawing everything
function render(prev) {
  renderChrome();
  renderPick(S);
  renderLive(S);
  if (!$('#v-live').hidden) renderLine(S, prev);
  renderOrders();
  renderInventory();
  renderMachine(S);
  benchLoad();
}

const VIEWS = ['pick', 'live', 'orders', 'inventory', 'machine'];
function route() {
  const name = VIEWS.indexOf(location.hash.slice(1)) >= 0 ? location.hash.slice(1) : 'pick';
  for (const v of VIEWS) $('#v-' + v).hidden = v !== name;
  $$('.nav a').forEach(a => a.classList.toggle('on', a.dataset.view === name));
  if (name === 'live' && S) { lineCycle = -1; renderLine(S); }
  window.scrollTo(0, 0);
}

// ================================================================ clicks and forms
function wire() {
  window.addEventListener('hashchange', route);
  route();
  barTimer = setInterval(() => showBar(1), 7000);
  $('#bar1-prev').onclick = () => { showBar(-1); clearInterval(barTimer); };
  $('#bar1-next').onclick = () => { showBar(1); clearInterval(barTimer); };

  // links to a spot inside the Pick view must not change the address (only view names live in the hash)
  document.addEventListener('click', e => {
    const a = e.target.closest('a[href="#order-form"], a[href="#queue-panel"]');
    if (!a) return;
    e.preventDefault();
    if ($('#v-pick').hidden) { location.hash = 'pick'; route(); }
    $(a.getAttribute('href')).scrollIntoView({ behavior: 'smooth', block: 'start' });
  });

  document.addEventListener('click', async e => {
    const b = e.target.closest('button, a.btn');
    if (!b || !S) return;
    const d = b.dataset;
    if (d.sku) { sel.sku = d.sku; renderPick(S); }
    else if (d.bay !== undefined) { sel.bay = +d.bay; renderPick(S); }
    else if (d.q) { $('#qty').value = d.q; renderOrderSum(); }
    else if (d.act === 'abort') {
      if (await dialog({ title: 'Stop this order?', text: 'The drum stops now. The strip carries what is already on it into the box, and the order is marked as stopped early.', ok: 'Stop this order', danger: true })) act('/api/control', { action: 'abort' });
    }
    else if (d.act) act('/api/control', { action: d.act });
    else if (d.cancel) act('/api/order/cancel', { id: +d.cancel }, 'Order #' + d.cancel + ' removed');
    else if (d.clear !== undefined) act('/api/bay/clear', { bay: +d.clear }, oneBox(S) ? 'Box marked as emptied' : +d.clear < 0 ? 'All bays marked as emptied' : 'Bay ' + (+d.clear + 1) + ' marked as emptied');
    else if (d.load) act('/api/load', { sku: d.load }, 'The magazine now holds ' + skuName(d.load));
    else if (d.jog) act('/api/jog', { axis: d.jog, n: +d.n });
    else if (d.refill) {
      const v = await dialog({ title: 'Refill ' + skuName(d.refill), fields: [{ id: 'n', label: 'Screws added', type: 'number', value: 100, min: 1 }], ok: 'Add to stock' });
      if (v && v.n > 0) act('/api/stock', { sku: d.refill, delta: v.n, reason: 'Refill' }, 'Stock updated');
    }
    else if (d.count) {
      const k = S.skus.find(x => x.id === d.count);
      const v = await dialog({ title: 'Recount ' + skuName(d.count), text: 'Enter how many are really there.', fields: [{ id: 'n', label: 'In stock now', type: 'number', value: k ? k.stock : 0 }], ok: 'Save the count' });
      if (v && v.n >= 0) act('/api/stock', { sku: d.count, set: v.n, reason: 'Stock count' }, 'Stock updated');
    }
    else if (d.edit) {
      const k = S.skus.find(x => x.id === d.edit);
      const v = await dialog({ title: 'Edit ' + k.name, fields: [{ id: 'name', label: 'Name', value: k.name, max: 31 }, { id: 'reorder', label: 'Warn when stock falls to', type: 'number', value: k.reorder }], ok: 'Save' });
      if (v) act('/api/sku', { id: k.id, name: v.name, reorder: v.reorder || 0 }, 'Saved');
    }
    else if (d.del) {
      if (await dialog({ title: 'Delete ' + skuName(d.del) + '?', text: 'Its stock figure goes too. Finished orders keep their record.', ok: 'Delete', danger: true })) act('/api/sku/delete', { id: d.del }, 'Deleted');
    }
  });

  $('#qty-minus').onclick = () => { const q = $('#qty'); q.value = Math.max(1, (parseInt(q.value, 10) || 1) - 1); renderOrderSum(); };
  $('#qty-plus').onclick = () => { const q = $('#qty'); q.value = Math.min(999, (parseInt(q.value, 10) || 0) + 1); renderOrderSum(); };
  $('#qty').addEventListener('input', renderOrderSum);
  $('#order-form').addEventListener('submit', async e => {
    e.preventDefault();
    const qty = parseInt($('#qty').value, 10);
    if (!(qty >= 1 && qty <= 999)) { toast('Quantity must be between 1 and 999', true); $('#qty').focus(); return; }
    const r = await act('/api/order', { sku: sel.sku, qty, bay: sel.bay, note: $('#note').value.trim() });
    if (r) { toast('Order #' + r.id + ' added to the queue'); $('#note').value = ''; }
  });

  $('#sku-add').onclick = async () => {
    const v = await dialog({ title: 'Add a screw', fields: [
      { id: 'name', label: 'Name', value: '', max: 31, hint: 'For example: M3 × 8 Socket Head' },
      { id: 'id', label: 'Short code', value: '', max: 15, hint: 'Letters, numbers, - _ . only. For example: M3x8-SHCS' },
      { id: 'stock', label: 'In stock now', type: 'number', value: 0 }, { id: 'reorder', label: 'Warn when stock falls to', type: 'number', value: 20 }], ok: 'Add' });
    if (v) act('/api/sku', { id: v.id, name: v.name, stock: v.stock || 0, reorder: v.reorder || 0 }, 'Added');
  };

  $('#csv-copy').onclick = async () => {
    let csv;
    try { csv = await api('GET', '/api/history.csv'); } catch (e) { toast(e.message, true); return; }
    try { await navigator.clipboard.writeText(csv); toast('Copied. Paste it into a spreadsheet.'); }
    catch (e) { dialog({ title: 'Orders as CSV', text: 'Select all of it and copy.', fields: [{ id: 'csv', type: 'area', value: csv }], ok: 'Done', only: true }); }
  };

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

  $('#conn-go').onclick = async () => {
    let base = $('#base').value.trim().replace(/\/+$/, '');
    if (base && !/^https?:\/\//.test(base)) base = 'http://' + base;
    const info = await probe(base);
    if (!info) { toast('No PickMate answered at ' + (base || 'this address') + '. Check the Wi-Fi and the address.', true); return; }
    store.set('pm.base', base || null); store.set('pm.mode', null);
    await useBoard(base, info);
    toast(info.sim ? 'Connected to the simulator' : 'Connected to the board');
  };
  $('#conn-demo').onclick = async () => {
    const err = await useDemo('');
    if (err) { Demo.stop(); toast('The demo is not stored on the board. Open the web app from a laptop to use it.', true); return; }
    store.set('pm.mode', 'demo'); toast('Now showing the demo');
  };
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
renderChrome();
boot();
})();
