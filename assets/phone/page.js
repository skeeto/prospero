// The phones' page: which session is open, the connection to Prospero on
// the computer, and all that isn't the transcript itself. That one is
// drawn by Prospero's own code (core.js), out of the records passed on
// from here as they come.
//
// What the server takes and says is in src/phoneserve.cpp, and what the
// transcript has to say in src/phonepage.cpp. Whatever comes from either
// is shown as text, never as HTML.
//
// The browser keeps, for this address: the key that pairing gave, which
// session is open and where the user was in it, what was typed and not
// sent, the theme and the text's size. Never a transcript. More than one tab may
// have the page, so what is kept is read anew each time.
'use strict';

const $ = id => document.getElementById(id);

// says is for those who hear the page. (Firefox before 119 has no property
// for that.)
function el(tag, {says, ...props}, ...kids) {
  const e = document.createElement(tag);
  Object.assign(e, props);
  if (says) e.setAttribute('aria-label', says);
  e.append(...kids.filter(k => k !== null && k !== undefined));
  return e;
}

const kept = {};  // what the browser wouldn't keep
function load(name, or) {
  if (name in kept) return kept[name];
  try {
    const v = JSON.parse(localStorage.getItem('prospero.' + name));
    if (v !== null) return v;
  } catch (e) {}
  return or;
}
function save(name, v) {
  delete kept[name];
  try {
    localStorage.setItem('prospero.' + name, JSON.stringify(v));
  } catch (e) {
    kept[name] = v;
  }
}
function drop(name) {
  delete kept[name];
  try {
    localStorage.removeItem('prospero.' + name);
  } catch (e) {}
}
function names(start) {
  const all = new Set(Object.keys(kept));
  try {
    for (const k of Object.keys(localStorage)) if (k.startsWith('prospero.')) all.add(k.slice(9));
  } catch (e) {}
  return [...all].filter(n => n.startsWith(start));
}

let list = null;       // the sessions shared, once they are known
let cur = {sid: ''};   // the session open: its core, and place
let ahead = 0;         // the computer's clock against this one's, ms
let version = '';      // the Prospero there

// Which page this is, if tools/phonezip.py packed it
const page = (document.querySelector('meta[name=version]') || {}).content || '';

const row = sid => (list || []).find(s => s.sid === sid);
const titled = s => s && s.title || 'New session';
const steers = () => !!(cur.state && cur.state.steer);


// Layers over the page, which the phone's Back closes one by one. All
// of them have one entry in the browser's history together, which is
// there as long as one is open. It takes the browser a moment to go back,
// and until it has, none is added.

const layers = [];
let leaving = false;

function entries() {
  const has = history.state === 'layer';
  if (leaving || has === layers.length > 0) return;
  if (has) {
    leaving = true;
    history.back();
  } else {
    history.pushState('layer', '');
  }
}

function openlayer(close) {
  layers.push(close);
  entries();
}

function closelayer(close) {
  const i = layers.indexOf(close);
  if (i < 0) return;
  layers.splice(i, 1);
  setTimeout(entries, 60);  // unless another follows at once
}

addEventListener('popstate', () => {
  if (!leaving && layers.length && history.state !== 'layer') layers[layers.length-1]();
  leaving = false;
  entries();
});

addEventListener('keydown', e => {
  if (e.key === 'Escape' && layers.length) {
    e.preventDefault();
    layers[layers.length-1]();
  }
});

// Move one in or out, along with the shade behind it: how far it is in,
// 0 to 1, and whether it glides there
const shadow = $('shade');
function slide(e, axis, sign, at, glide, done) {
  for (const x of [e, shadow]) x.classList.toggle('slides', glide);
  e.style.transform = `translate${axis}(${sign*105*(1 - at)}%)`;
  shadow.style.opacity = .5*at;
  clearTimeout(e.after);
  if (done) e.after = setTimeout(done, glide ? 210 : 0);
}
shadow.addEventListener('click', () => {
  if (layers.length) layers[layers.length-1]();
});

// Sheets, from below

let closesheet = () => {};
function sheet(label, kids) {
  closesheet();
  const s = $('sheet');
  const close = () => {
    if (closesheet !== close) return;
    closesheet = () => {};
    closelayer(close);
    slide(s, 'Y', 1, 0, true, () => {
      s.hidden = true;
      s.replaceChildren();
      shadow.hidden = $('drawer').hidden;
    });
    if (s.contains(document.activeElement)) document.activeElement.blur();
  };
  s.setAttribute('aria-label', label);
  s.replaceChildren(...kids.filter(Boolean));
  s.hidden = shadow.hidden = false;
  slide(s, 'Y', 1, 0, false);
  s.getBoundingClientRect();
  slide(s, 'Y', 1, 1, true);
  openlayer(close);
  closesheet = close;
}

const choice = (text, go, how = '') => el('button', {
  textContent: text, className: how, onclick() { closesheet(); go(); },
});

// One that is on or off
const toggle = (text, on, go) => {
  const b = choice(text, () => go(!on), on ? 'on' : '');
  b.setAttribute('role', 'switch');
  b.setAttribute('aria-checked', !!on);
  return b;
};

// A question with one way on, and one back
function sure(title, text, yes, go) {
  sheet(title, [
    el('h2', {textContent: title}), el('p', {textContent: text}),
    el('div', {className: 'pair'},
       el('button', {textContent: 'Cancel', onclick: () => closesheet()}),
       el('button', {textContent: yes, className: 'bad', onclick() { closesheet(); go(); }})),
  ]);
}

// Text to be typed, over the page's own box
function typesheet(title, hint, text, max, yes, go, touch) {
  const box = el('textarea', {
    className: 'field', rows: 3, placeholder: hint, value: text, maxLength: max || 100000,
    oninput: touch,
  });
  box.setAttribute('aria-label', title);
  sheet(title, [
    el('h2', {textContent: title}),
    el('div', {className: 'enter'}, box),
    el('div', {className: 'pair'},
       el('button', {textContent: 'Cancel', onclick: () => closesheet()}),
       el('button', {textContent: yes, className: 'main', onclick() { closesheet(); go(box.value); }})),
  ]);
  box.focus({preventScroll: true});
  box.setSelectionRange(text.length, text.length);
}

let toasts = 0;
function toast(text) {
  const t = $('toast');
  t.textContent = text;
  t.hidden = false;
  clearTimeout(toasts);
  toasts = setTimeout(() => { t.hidden = true; }, 1200 + 50*text.length);
}

async function copy(text) {
  try {
    await navigator.clipboard.writeText(text);
    toast('Copied');
  } catch (e) {
    showtext('Copy it from here', text, false);
  }
}

function showtext(title, text, code) {
  sheet(title, [
    el('h2', {textContent: title}),
    el('pre', {textContent: text, className: code ? 'code' : ''}),
    el('div', {className: 'pair'}, el('button', {textContent: 'Done', onclick: () => closesheet()})),
  ]);
}


// The connection: one request whose reply doesn't end, with the list and
// the open session's records

const con = {
  ctl: null,     // what ends it
  key: null,     // the phone's, as it was asked with: none if it needs none
  live: false,   // the server has greeted,
  since: 0,      // at this time
  heard: 0,      // when anything came last: by the clock, which goes on
                 // while the phone sleeps
  lost: 0,       // when one was lost
  tries: 0,
  timer: 0,
  why: '',       // it failed so
  halt: null,    // and is not tried again until the user says, {text,label,go},
                 // or comes back to the page, unless it stays
};

const headers = key => ({'Content-Type': 'application/json', 'X-Prospero-Key': key});

function post(path, body, signal, key = load('key', '')) {
  return fetch(path, {
    method: 'POST', headers: headers(key), body: JSON.stringify(body), signal,
    cache: 'no-store', redirect: 'manual', referrerPolicy: 'no-referrer',
  });
}

// Any other request, whose reply take reads. One that was on its way as
// the stream was lost may never end, since a phone that changes networks
// leaves its connections behind: it is given up as the next one greets.
const asks = new Set();
async function ask(path, body, ms, take) {
  const ctl = new AbortController();
  const late = setTimeout(() => ctl.abort(), ms);
  ctl.since = Date.now();
  asks.add(ctl);
  try {
    return await take(await post(path, body, ctl.signal));
  } finally {
    clearTimeout(late);
    asks.delete(ctl);
  }
}

const gone = () => ({end: 'lost', text: navigator.onLine === false ? 'No network' : 'No connection'});

// What a reply that isn't 200 comes to, as the end of a stream has it
async function refusal(r) {
  if (r.type === 'opaqueredirect') {
    return {end: 'refused', text: 'Something in front of Prospero wants you to sign in.'};
  }
  let j = {};
  try {
    j = await r.json();
  } catch (e) {}
  const text = typeof j.err === 'string' ? j.err : '';
  if (r.status === 401 && text) return {end: 'unpaired', text};
  if (r.status === 403 && text) return {end: 'unshared', text};
  if (r.status >= 500 || r.status === 408 || r.status === 429) {
    return {end: 'lost', text: text || 'Prospero isn\'t running there'};
  }
  return {end: 'refused', text: text || `Something in front of Prospero refuses it (${r.status}).`};
}

function disconnect() {
  clearTimeout(con.timer);
  if (con.ctl) con.ctl.abort();
  con.ctl = null;
  con.live = false;
}

async function connect() {
  disconnect();
  const ctl = con.ctl = new AbortController();
  const core = cur.core;
  con.key = load('key', '');
  con.halt = null;
  con.heard = Date.now();
  shownet();
  let e = null;
  try {
    const r = await post('stream', cur.sid ? {sid: cur.sid, seq: core ? core.seq : 0} : {},
                         ctl.signal, con.key).catch(() => null);
    e = !r ? gone() : r.ok ? await read(r.body.getReader(), ctl) : await refusal(r);
  } catch (x) {
    console.error(x);
    e = {end: 'lost', text: 'This page made a mistake'};
  }
  if (con.ctl !== ctl) return;  // another has taken its place
  con.ctl = null;
  con.live = false;
  ended(e);
}

function again(ms, why) {
  con.why = why;
  clearTimeout(con.timer);
  con.timer = setTimeout(() => {
    if (!document.hidden) connect();
  }, ms);
  shownet();
}

function halt(text, label, go, stays) {
  con.halt = {text, label, go, stays};
  shownet();
}

function reconnect() {
  con.lost = Date.now();
  connect();
}

function ended(e) {
  switch (e.end) {
  case 'unpaired': {
    const key = load('key', '');
    if (key && key !== con.key) {
      connect();  // another tab has paired the phone anew
      break;
    }
    // Removed at the computer, or another Prospero has the port for now,
    // one that doesn't know this phone: so what is kept stays
    const open = load('open', '');
    putaway();
    save('open', open);
    pairing('This device isn\'t paired with the computer now.');
  } break;
  case 'unshared': {
    const s = row(cur.sid);
    if (list) list = list.filter(x => x.sid !== cur.sid);
    leave();
    connect();  // for the list alone
    showempty(s ? `“${titled(s)}” is no longer shared with mobile devices.` : sentence(e.text), 'Sessions', opendrawer);
  } break;
  case 'replaced':
    halt('This device shows Prospero in other places too, and too many at once.', 'Show it here', connect, true);
    break;
  case 'off':
    halt('Mobile access is switched off at the computer.', 'Try again', connect);
    break;
  case 'refused':
    halt(e.text, 'Try again', () => location.reload());
    break;
  case 'closing':
    con.tries = 1;
    again(3000, 'Prospero is closing');
    break;
  default:
    con.lost = Date.now();
    if (con.since && con.lost - con.since > 10000) con.tries = 0;  // it was good for a while
    con.since = 0;
    again([500, 1000, 2000, 4000, 8000, 15000][Math.min(con.tries++, 5)], e.text || 'No connection');
  }
}

const sentence = s => s ? s[0].toUpperCase() + s.slice(1) + (/[.!?]$/.test(s) ? '' : '.') : '';

// Every 5 seconds. A stream that says nothing for so long is gone: it says
// that all is well every 20 seconds. And a program that doesn't begin
// waits for its files, over a slow connection, or one that hangs: the user
// hears of it, and in the end they are asked for again, the next time with
// more patience.
let patience = 12;
function watch() {
  if (document.hidden) return;
  if (con.ctl && Date.now() - con.heard > 45000) reconnect();
  const c = cur.core;
  if (!c || c.started || !con.live) return;
  c.waited++;
  if (c.waited > patience) {
    patience *= 2;
    if (getting) getting.abort();
    crash(c, 'load');
  } else if (c.waited === 2) {
    showempty('Still loading…', 'Try again', () => location.reload());
  }
}
setInterval(watch, 5000);

async function wake() {
  if (document.hidden || (con.halt && con.halt.stays)) return;
  if ($('pairing')) {
    if (await known()) location.reload();  // by another tab, or the one it is paired with is back
  } else if (cur.redo) {
    cur.redo = false;
    connect();
  } else if (con.key !== null && (!con.ctl || Date.now() - con.heard > 25000)) {
    con.tries = 0;
    reconnect();
  }
}
addEventListener('online', wake);
addEventListener('pageshow', e => { if (e.persisted) wake(); });
document.addEventListener('visibilitychange', () => {
  if (document.hidden) {
    keep();
  } else {
    wake();
  }
});
addEventListener('pagehide', keep);

// Another tab of the page has changed what is kept
addEventListener('storage', e => {
  if (e.key === 'prospero.key' && e.newValue) wake();
  if (e.key && e.key.startsWith('prospero.out.')) showoutbox();
  if (e.key === 'prospero.theme') settheme();
});

// The stream's lines: the server's own are for here, and the session's
// records, which begin with its sid, go on as they are

const utf8 = new TextDecoder();
const record = [0x7b, 0x22, 0x73, 0x69, 0x64, 0x22];  // {"sid"

async function read(reader, ctl) {
  let parts = [];  // of a line whose end is still to come
  let e = null;
  for (;;) {
    const {done, value} = await reader.read().catch(() => ({done: true}));
    if (con.ctl !== ctl) {
      reader.cancel().catch(() => {});
      return null;
    }
    con.heard = Date.now();
    if (done) return e || gone();
    parts.push(value);
    if (value.indexOf(10) < 0) {
      count(value.length);
      continue;
    }
    const buf = parts.length > 1 ? join(parts) : value;
    let from = 0, run = -1;
    for (let nl; (nl = buf.indexOf(10, from)) >= 0; from = nl + 1) {
      if (record.every((c, i) => buf[from+i] === c)) {
        const m = /^\{"sid":"[^"]*","seq":(\d+),/.exec(utf8.decode(buf.subarray(from, from + 80)));
        if (cur.core && m) cur.core.seq = +m[1];
        run = run < 0 ? from : run;
        continue;
      }
      if (run >= 0) records(buf.slice(run, from));
      run = -1;
      if (nl > from) e = said(JSON.parse(utf8.decode(buf.subarray(from, nl)))) || e;
    }
    if (run >= 0) records(buf.slice(run, from));
    parts = from < buf.length ? [buf.slice(from)] : [];
    count(value.length);
  }
}

function join(parts) {
  const all = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) {
    all.set(p, at);
    at += p.length;
  }
  return all;
}

function records(bytes) {
  if (cur.core) cur.core.post({records: bytes}, [bytes.buffer]);
}

// How far the log has come
function count(n) {
  const c = cur.core;
  const p = $('progress');
  if (!c || c.all) {
    p.hidden = true;
    return;
  }
  c.got += n;
  p.hidden = c.bytes < 300000;
  p.style.transform = `scaleX(${Math.min(1, c.got/c.bytes)})`;
}

// A line of the server's own. Returns one that ends the stream.
function said(j) {
  if (j.hello) {
    if (page && j.hello.page && j.hello.page !== page && !reloaded(j.hello.page)) {
      disconnect();
      location.reload();
      return null;
    }
    ahead = j.hello.now - Date.now();
    version = j.hello.version;
    save('name', j.hello.phone);
    con.live = true;
    con.since = Date.now();
    con.why = '';
    for (const a of asks) if (a.since <= con.lost) a.abort();
    shownet();
    deliverall();
    pictures();
  } else if (j.sessions) {
    list = j.sessions;
    listed();
    handback();
  } else if (j.open) {
    const c = cur.core;
    if (!c || !j.open.from || j.open.from !== c.seq) {
      newcore(j.open.bytes);
    } else {
      c.got = 0;
    }
  } else if (j.now && cur.core) {
    const c = cur.core;
    const place = c.all ? null : load('places', {})[c.sid];
    const how = c.all ? null : load('brief', {})[c.sid];
    c.post({tell: {all: 1, ...(place && place.seq && {place}), ...(how && {brief: how === 'on' ? 1 : 0})}});
    c.all = true;
    count(0);
  } else if (j.end) {
    return j;
  }
  return null;
}

// The Prospero there has another page: it was updated, while this one was
// open, or before a browser that had put the tab away brought it back as
// it was. Whether the page was loaded again for that already, which a
// browser may have answered with the old one.
function reloaded(to) {
  try {
    if (sessionStorage.getItem('prospero.page') === to) return true;
    sessionStorage.setItem('prospero.page', to);
    return false;
  } catch (e) {
    return true;
  }
}


// The list, and which of it is open

function listed() {
  showlist();
  if (cur.sid) {
    showtop();
    return;
  }
  const was = row(load('open', ''));
  const tops = list.filter(s => !s.parent);
  if (was) {
    opensession(was.sid);
  } else if (tops.length === 1 && !cur.left) {
    opensession(tops[0].sid);
  } else if (!list.length) {
    cur.left = false;  // the next one shared may open by itself
    showempty('No session is shared with mobile devices now.\n\n' +
              'Share one at the computer: right-click it there, then “Share with mobile”.');
  } else if (!cur.left && !cur.asked) {
    cur.asked = true;
    showempty('Which session?', 'Sessions', opendrawer);
    opendrawer();
  }
  showtop();
}

function opensession(sid) {
  closedrawer();
  if (sid === cur.sid && !con.halt) return;
  leave();
  cur = {sid, core: null, state: null, place: null};
  save('open', sid);
  $('empty').hidden = true;
  text.value = load('drafts', {})[sid] || '';
  showlist();
  showtop();
  controls();
  showoutbox();
  connect();
  grow();  // which measures it, so not before it is shown
}

// Put the open session away
function leave() {
  const was = cur.sid;
  keep();
  if (cur.core) cur.core.end();
  cur = {sid: '', left: true};
  save('open', '');
  text.value = '';
  $('progress').hidden = true;
  $('latest').hidden = true;
  if (was) closesheet();
  showtop();
  controls();
  showoutbox();
}

// What the browser keeps of it, now and then
let keeping = 0;
function keepsoon() {
  if (!keeping) keeping = setTimeout(keep, 1500);
}
function keep() {
  clearTimeout(keeping);
  keeping = 0;
  if (!cur.sid) return;
  const drafts = {...load('drafts', {})};
  drafts[cur.sid] = text.value;
  const some = o => Object.fromEntries(Object.entries(o).filter(([, v]) => v).slice(-30));
  save('drafts', some(drafts));
  if (cur.place) {
    const places = {...load('places', {})};
    delete places[cur.sid];  // the latest last
    places[cur.sid] = cur.place;
    save('places', some(places));
  }
}

const states = {ask: 'needs you', working: 'working', paused: 'paused'};
const tones = {ask: 'ask', working: 'work', paused: 'wait'};

function when(ms) {
  const m = Math.max(0, Date.now() + ahead - ms)/60000;
  return m < 1 ? 'just now' : m < 60 ? `${Math.floor(m)} min ago` :
         m < 1440 ? `${Math.floor(m/60)} h ago` : `${Math.floor(m/1440)} d ago`;
}

const folder = s => (s.cwd || '').replace(/[\\/]+$/, '').split(/[\\/]/).pop();

function showlist() {
  const rows = (list || []).map(s => {
    const what = states[s.state] || (s.at ? when(s.at) : '');
    const jobs = s.jobs ? ` · ${s.jobs} in background` : '';
    const line = [s.parent ? '' : folder(s), what].filter(Boolean).join(' · ') + jobs;
    const b = el('button', {
      className: `row${s.parent ? ` sub d${Math.min(3, s.depth || 1)}` : ''}`,
      onclick: () => opensession(s.sid),
    }, el('b', {textContent: titled(s)}),
       el('span', {className: tones[s.state] || ''}, el('i', {className: 'dot'}), line));
    b.setAttribute('aria-current', s.sid === cur.sid);
    return b;
  });
  if (list && !rows.length) rows.push(el('p', {textContent: 'None is shared now.'}));
  $('list').replaceChildren(...rows);
  $('sessions').classList.toggle('asks', (list || []).some(s => s.state === 'ask' && s.sid !== cur.sid));
}

function showabout() {
  const sizes = [.8, .9, 1, 1.15, 1.3, 1.5, 1.75, 2];
  const step = by => () => {
    const i = sizes.indexOf(load('text', 1));
    save('text', sizes[Math.max(0, Math.min(sizes.length-1, (i < 0 ? 2 : i) + by))]);
    look();
  };
  const theme = (name, text) => {
    const b = el('button', {textContent: text, onclick() {
      save('theme', name);
      settheme();
      for (const o of b.parentNode.querySelectorAll('button')) o.setAttribute('aria-pressed', o === b);
    }});
    b.setAttribute('aria-pressed', theming() === name);
    return b;
  };
  const themes = el('div', {className: 'themes', says: 'Theme'}, el('span', {textContent: 'Theme'}),
                    theme('system', 'System'), theme('light', 'Light'), theme('dark', 'Dark'));
  themes.setAttribute('role', 'group');
  $('about').replaceChildren(
    themes,
    el('div', {}, el('span', {textContent: 'Text size'}),
       el('button', {textContent: 'A−', says: 'Smaller text', onclick: step(-1)}),
       el('button', {textContent: 'A+', says: 'Larger text', onclick: step(1)})),
    el('div', {}, el('span', {textContent: `${load('name', 'This device')}, Prospero ${version}`}),
       load('key', '') && el('button', {
         textContent: 'Unpair', onclick: () => sure('Unpair this device?',
          'It forgets the computer, and what you typed and didn\'t send. ' +
          'At the computer it stays in Settings, Mobile, until you remove it there.',
          'Unpair', () => { forget(); pairing(); })})));
}

// The drawer, which a finger may pull out too

const drawer = $('drawer');
function opendrawer() {
  if (layers.includes(closedrawer)) return;
  showlist();
  showabout();
  if (drawer.hidden) {
    drawer.hidden = shadow.hidden = false;
    slide(drawer, 'X', -1, 0, false);
    drawer.getBoundingClientRect();
  }
  slide(drawer, 'X', -1, 1, true);
  openlayer(closedrawer);
  if (text === document.activeElement) text.blur();
}
function closedrawer() {
  if (drawer.hidden) return;
  closelayer(closedrawer);
  slide(drawer, 'X', -1, 0, true, () => {
    drawer.hidden = true;
    shadow.hidden = $('sheet').hidden;
  });
}
$('sessions').onclick = () => { closesheet(); opendrawer(); };

// Follow a finger that moves sideways: from is how far the drawer is in
// as it begins
function puller(from) {
  let last = from, speed = 0, at = performance.now();
  if (drawer.hidden) {
    showlist();
    showabout();
    drawer.hidden = shadow.hidden = false;
  }
  return {
    move(dx) {
      const now = performance.now();
      const to = Math.max(0, Math.min(1, from + dx/drawer.offsetWidth));
      speed = .6*speed + .4*(to - last)/Math.max(1, now - at);
      last = to;
      at = now;
      slide(drawer, 'X', -1, to, false);
    },
    up() {
      const open = Math.abs(speed) > .001 ? speed > 0 : last > .5;
      if (open) {
        slide(drawer, 'X', -1, 1, true);
        opendrawer();
      } else {
        closedrawer();
      }
    },
  };
}
for (const e of [drawer, shadow]) {
  let down = null, pull = null;
  e.addEventListener('pointerdown', p => {
    down = !layers.includes(closedrawer) || !$('sheet').hidden ? null : {id: p.pointerId, x: p.clientX, y: p.clientY};
    pull = null;
  });
  e.addEventListener('pointermove', p => {
    if (!down || p.pointerId !== down.id) return;
    const dx = p.clientX - down.x;
    if (!pull && dx < -12 && -dx > 2*Math.abs(p.clientY - down.y)) {
      pull = puller(1);
      try {
        e.setPointerCapture(p.pointerId);
      } catch (x) {}
    }
    if (pull) pull.move(dx);
  });
  const up = () => {
    if (pull) pull.up();
    down = pull = null;
  };
  e.addEventListener('pointerup', up);
  e.addEventListener('pointercancel', up);
}


// What the page shows around the transcript

function showtop() {
  const s = row(cur.sid);
  const st = cur.state;
  $('title').textContent = cur.sid ? st && st.title || titled(s) : 'Prospero';
  let tone = '', label = '';
  if (!con.live && con.late) {
    label = con.halt ? 'Not connected' : con.why || 'Connecting…';
  } else if (st) {
    tone = st.tone;
    label = st.label;
    if (st.busy && st.since) {
      const sec = Math.max(0, Math.floor((Date.now() + ahead - st.since)/1000));
      label += sec < 60 ? ` · ${sec} s` : ` · ${Math.floor(sec/60)} min ${sec%60} s`;
    }
    if (st.jobs.length && !st.busy) label += ` · ${st.jobs.length} in background`;
    if (st.mode !== 'Build') label += ` · ${st.mode} mode`;
  } else if (s) {
    tone = tones[s.state] || '';
    label = states[s.state] || folder(s);
  }
  $('state').className = tone;
  $('dot').hidden = !tone || tone === 'rest';
  $('label').textContent = label;
  $('more').hidden = !cur.sid || !st || !st.shared;
  document.title = (list || []).some(x => x.state === 'ask') ? 'Needs you: Prospero' : 'Prospero';
}
setInterval(() => {
  if (!document.hidden && cur.state && cur.state.busy) showtop();
}, 1000);

// The connection's state, once it lasts
function shownet() {
  clearTimeout(con.slow);
  con.late = !con.live && (con.late || con.tries > 1 || !!con.halt);
  if (!con.live && !con.late) {
    con.slow = setTimeout(() => { con.late = !con.live; showtop(); }, 1500);
  }
  showtop();
  shownotice();
  if (con.halt && !(cur.core && cur.core.drawn)) {
    showempty(con.halt.text, con.halt.label, con.halt.go);
  } else if (!cur.sid && !con.live && !list && con.late) {
    showempty(con.why ? sentence(con.why) + '\n\nIt is tried again by itself.' : 'Connecting…');
  }
}

function showempty(text, label, go) {
  $('empty').hidden = false;
  $('emptytext').textContent = text;
  $('emptygo').hidden = !label;
  $('emptygo').textContent = label || '';
  $('emptygo').onclick = go || null;
}

function shownotice() {
  const st = cur.state;
  let text = '', label = '', go = null;
  if (con.halt) {
    if (cur.core && cur.core.drawn) ({text, label, go} = con.halt);  // else in its place
  } else if (st && st.shared && !st.steer) {
    text = `This device can watch, stop and deny, not steer: ${st.why}.`;
  } else if (st && (st.paused || st.left)) {
    text = st.paused ? 'Paused: nothing more is asked of the model.' :
           st.left > 1 ? `${st.left} messages wait since you stopped the agent.` :
           'A message waits since you stopped the agent.';
    label = 'Continue';
    go = () => act({do: 'continue'});
  }
  $('notice').hidden = !text;
  $('noticetext').textContent = text;
  $('noticego').hidden = !label;
  $('noticego').textContent = label;
  $('noticego').onclick = go;
  $('foot').hidden = !cur.sid;
}

// Messages only: each turn's work is one line, which a tap opens. What is
// picked stays with the session on this phone.
function setbrief(on) {
  const all = {...load('brief', {})};
  delete all[cur.sid];  // the latest last
  all[cur.sid] = on ? 'on' : 'off';
  save('brief', Object.fromEntries(Object.entries(all).slice(-30)));
  if (cur.core) cur.core.post({tell: {brief: on ? 1 : 0}});
}

$('more').onclick = () => {
  const st = cur.state;
  if (!st) return;
  sheet('Session', [
    el('h2', {textContent: st.title || 'New session'}),
    el('p', {textContent: st.until ? `Shared until ${new Date(st.until - ahead).toLocaleString([], {
      weekday: 'short', hour: '2-digit', minute: '2-digit'})}, and longer each time a mobile device shows it.` : ''}),
    st.steer && (st.paused || st.left) && choice('Continue', () => act({do: 'continue'})),
    st.steer && st.busy && !st.paused && choice('Pause before the next request', () => act({do: 'pause'})),
    ...st.jobs.map(j => choice(`Stop “${j.name}”, in the background`, () => act({do: 'job.kill', job: j.n}))),
    toggle('Messages only', st.brief, setbrief),
    toggle('Wrap code', load('wrap', 0), on => { save('wrap', on ? 1 : 0); look(); }),
    choice('Stop sharing…', () => sure('Stop sharing this session?',
      'No mobile device shows it then, until you share it again at the computer. The agent goes on.',
      'Stop sharing', () => {
        let s = row(cur.sid);
        for (let n = 0; n < 20 && s && s.parent && row(s.parent); n++) s = row(s.parent);
        act({do: 'unshare', sid: s ? s.sid : cur.sid});
      }), 'bad'),
  ]);
};
$('what').onclick = () => {
  if (cur.core && cur.core.all) $('more').onclick();
  else opendrawer();
};
$('latest').onclick = () => { if (cur.core) cur.core.post({tell: {latest: 1}}); };


// What the user would have done

// Send a command. How it went: {ok}, {err}, or {err, lost} where it may
// not have come through. By the name it has (once) it is done once, and
// has the same reply if it is sent again, which browsers do as well.
async function command(body) {
  try {
    return await ask('do', body, 40000, async r => {
      const j = r.type === 'opaqueredirect' ? {} : await r.json().catch(() => ({}));
      if (j.ok) return j;
      if (r.status === 401 && j.err) connect();  // which hears it too
      return {err: j.err || 'Prospero isn\'t running there',
              lost: r.status >= 500 || r.status === 401 || !j.err};
    });
  } catch (e) {
    return {err: 'no connection', lost: true};
  }
}

// What the user does now: tried once more if it's lost. A message waits
// for as long as it takes (deliver). But a Stop, and what else names only
// its session, could meet another turn after a while than it was for.
async function insist(what) {
  const body = {once: name(), ...what};
  const by = ['cancel', 'pause', 'continue'].includes(what.do) ? performance.now() + 5000 : Infinity;
  const r = await command(body);
  if (!r.lost || con.halt || performance.now() > by) return r;
  await new Promise(go => setTimeout(go, 1000));
  return command(body);
}

async function act(body) {
  const r = await insist({sid: cur.sid, ...body});
  if (!r.ok) toast(sentence(r.err));
  return r;
}

// One that the transcript asks for, which hears how it went
async function docommand(c, m) {
  const {cmd, id, ...rest} = m;
  if (cmd === 'ask.touch') {
    command({...rest, do: cmd});  // no matter if it's lost
    return;
  }
  const r = await insist({...rest, do: cmd});
  c.post({tell: {done: r.ok ? {id} : {id, err: r.err}}});
  if (r.ok && cmd === 'unqueue' && typeof r.text === 'string') {
    giveback(m.sid, r.text);
  } else if (!r.ok) {
    // An ask waits still if its answer didn't get there, and the
    // transcript says so below it. What was written for one that is
    // gone, or whose box can't open again, goes into the message's box
    const waits = cmd === 'answer' && r.lost;
    if (!waits || cur.core !== c) toast(sentence(r.err));
    if (waits && m.note && noted && noted.req === m.req && cur.sid === m.sid && !layers.length) {
      notesheet(c, noted, m.note);
    } else if (m.note) {
      giveback(m.sid, m.note);
    }
  }
}

// Text for the box again, before what is there
function giveback(sid, s) {
  const both = was => was ? `${s}\n\n${was}` : s;
  if (sid !== cur.sid) {
    const drafts = load('drafts', {});
    save('drafts', {...drafts, [sid]: both(drafts[sid])});
    return;
  }
  text.value = both(text.value);
  grow();
  controls();
  keep();
  if (!layers.length) text.focus({preventScroll: true});
}

// Messages, which wait until Prospero has them, a session's in the order
// they were written. One that may have come through is sent again under
// the same name (once), and taken once. The browser keeps each by itself,
// so that a tab never writes over what another has.

const text = $('text');

function outbox(sid) {
  return names('out.').map(n => load(n, null)).filter(m => m && (!sid || m.sid === sid))
                      .sort((a, b) => a.at - b.at);
}

function name() {
  return Array.from(crypto.getRandomValues(new Uint8Array(12)), b => b.toString(16).padStart(2, '0')).join('');
}

function put(sid, text, at) {
  const once = name();
  save(`out.${once}`, {once, sid, text, at});
}

let turned = 0;  // when the button that sends became the one that stops
function send() {
  const s = text.value.trim();
  if (!s && cur.state && cur.state.busy) {
    // Not by a second tap on what was the other just now
    if (performance.now() - turned > 700) act({do: 'cancel'});
  } else if (s && cur.sid && steers()) {
    put(cur.sid, s, Date.now());
    text.value = '';
    grow();
    controls();
    keep();
    deliver(cur.sid);
    if (cur.core) cur.core.post({tell: {latest: 1}});
  }
}

// By session: the name of the message on its way, or none while it waits
// to be tried again
const sending = {};
const naps = new Set();
async function deliver(sid) {
  if (sid in sending) return;
  for (let n = 0, pause = 2000, m; (m = outbox(sid).find(m => !m.err));) {
    sending[sid] = m.once;
    showoutbox();
    const s = sid === cur.sid && cur.state;
    const live = con.since;
    const r = await command({do: n || (s && s.busy) ? 'steer' : 'prompt', sid, text: m.text, once: m.once});
    if (r.ok) {
      drop(`out.${m.once}`);
      n++;
      pause = 2000;
    } else if (!r.lost) {
      if (load(`out.${m.once}`, null)) save(`out.${m.once}`, {...m, err: sentence(r.err)});
      if (sid !== cur.sid && row(sid)) toast(`Not sent to “${titled(row(sid))}”: ${sentence(r.err)}`);
      handback();
    } else if (!con.live) {
      break;  // until it is there again (deliverall)
    } else if (live === con.since) {
      sending[sid] = '';
      showoutbox();
      await new Promise(go => { naps.add(go); setTimeout(go, pause); });
      pause = Math.min(2*pause, 30000);
    }
  }
  delete sending[sid];
  showoutbox();
}

// Those that the connection kept, now that it is there
function deliverall() {
  naps.forEach(go => go());
  naps.clear();
  new Set(outbox().map(m => m.sid)).forEach(deliver);
}

// Those refused of a session that isn't in the list any more, to be seen
// there: the user has the words back, here, and in its box if it comes back
let backs = 0;
function handback() {
  clearTimeout(backs);
  const back = outbox().filter(m => m.err && m.sid !== cur.sid && list && !row(m.sid));
  if (!back.length) return;
  if (!$('sheet').hidden) {
    backs = setTimeout(handback, 2000);
    return;
  }
  for (const m of [...back].reverse()) {
    drop(`out.${m.once}`);
    giveback(m.sid, m.text);
  }
  showtext('Not sent', `${back[0].err}\n\n${back.map(m => m.text).join('\n\n')}`, false);
}

let waits = 0;
function showoutbox() {
  clearTimeout(waits);
  const mine = cur.sid ? outbox(cur.sid) : [];
  const box = $('outbox');
  const show = () => {
    box.replaceChildren(...mine.map(m => el('div', {
      className: `unsent${m.err ? ' bad' : ''}`,
    }, el('p', {textContent: m.text}),
       el('small', {textContent: m.err ? `Not sent: ${m.err}` : sending[m.sid] ? 'Sending…' :
                    con.live ? 'Not there yet: it is sent again' : 'Waits for the connection'}),
       m.err ? el('div', {},
         el('button', {className: 'plain', textContent: 'Send again', onclick() {
           drop(`out.${m.once}`);
           put(m.sid, m.text, m.at);  // under another name, as this was refused
           deliver(m.sid);
         }}),
         el('button', {className: 'plain', textContent: 'Edit', onclick() {
           drop(`out.${m.once}`);
           showoutbox();
           giveback(m.sid, m.text);
         }})) : null)));
    box.scrollTop = box.scrollHeight;
  };
  if (mine.some(m => m.err) || !mine.length || box.firstChild) {
    show();
  } else {
    waits = setTimeout(show, 700);  // most are there before that
  }
}

// The box

function grow() {
  text.style.height = '44px';
  if (text.value) {
    text.style.height = Math.min(text.scrollHeight + 2, Math.floor($('app').clientHeight*.35)) + 'px';
  }
}

function controls() {
  const st = cur.state;
  const stop = !!(st && st.busy) && !text.value.trim();
  const b = $('send');
  if (stop && b.className !== 'stop') turned = performance.now();
  b.className = stop ? 'stop' : 'main';
  b.setAttribute('aria-label', stop ? 'Stop' : 'Send');
  b.disabled = !stop && !(steers() && text.value.trim());
  text.disabled = !!st && !st.steer;
  text.placeholder = st && !st.steer ? 'Only at the computer' :
                     st && st.busy ? 'Steer the agent' : 'Message the agent';
}

text.addEventListener('input', () => { grow(); controls(); keepsoon(); });
text.addEventListener('keydown', e => {
  // Enter sends on a computer's keyboard, and is a new line on a phone's.
  // One that ends an input method's work is none, which Safari tells by
  // the code alone.
  if (e.key === 'Enter' && !e.shiftKey && !e.isComposing && e.keyCode !== 229 &&
      matchMedia('(pointer: fine)').matches) {
    e.preventDefault();
    if (text.value.trim()) send();
  }
});
$('send').addEventListener('pointerdown', e => e.preventDefault());  // the keyboard stays
$('send').addEventListener('mousedown', e => e.preventDefault());
$('send').addEventListener('click', send);


// The transcript: a canvas, and Prospero's code that draws into it, in a
// worker of its own where those can draw (core.js)

const workers = (() => {
  try {
    const c = new OffscreenCanvas(1, 1).getContext('webgl2');
    const gone = c && c.getExtension('WEBGL_lose_context');
    if (gone) gone.loseContext();
    return !!c && !!HTMLCanvasElement.prototype.transferControlToOffscreen;
  } catch (e) {
    return false;
  }
})();

// The program is compiled once, and each session has its own memory
let program = null;
let getting = null;  // what ends its loading
function compiled() {
  if (!program) {
    getting = new AbortController();
    const all = [WebAssembly.compileStreaming(fetch('prospero.wasm', {cache: 'no-cache', signal: getting.signal}))];
    if (!workers) all.push(script('prospero.js'), script('core.js'));
    const p = program = Promise.all(all).then(([m]) => m);
    p.catch(() => { if (program === p) program = null; });
  }
  return program;
}
function script(src) {
  return new Promise((yes, no) => {
    document.head.append(el('script', {src, onload: yes, onerror: () => no(Error(`${src} didn't load`))}));
  });
}

let spare = null;  // a worker on its way before it is needed
function prepare() {
  const w = spare = new Worker('core.js');
  w.onerror = () => { if (spare === w) spare = null; };  // its files didn't come
}
function worker() {
  const w = spare || new Worker('core.js');
  spare = null;
  return w;
}

// The theme is the system's, as it changes, or the one picked on this
// device: page.css goes by the attribute, and what is around the page by
// the colors in index.html, whose conditions then hold always, or never.
const dark = matchMedia('(prefers-color-scheme: dark)');
const theming = () => ['light', 'dark'].find(t => t === load('theme', '')) || 'system';
const isdark = () => theming() === 'system' ? dark.matches : theming() === 'dark';
const ios = CSS.supports('-webkit-touch-callout', 'none');
function settheme() {
  const now = theming();
  document.documentElement.dataset.theme = now;
  for (const [i, m] of document.querySelectorAll('meta[name=theme-color]').entries()) {
    const own = ['light', 'dark'][i];
    m.media = now === 'system' ? `(prefers-color-scheme: ${own})` : now === own ? 'all' : 'not all';
  }
  look();
  // Safari there takes its own bars' colors from the page, but looks again
  // only as what is at the edges goes and comes. (Not from under a finger
  // that writes: the keyboard would go.)
  if (ios && text !== document.activeElement) {
    const app = $('app');
    app.style.visibility = 'hidden';
    requestAnimationFrame(() => requestAnimationFrame(() => { app.style.visibility = ''; }));
  }
}

const looks = () => ({dark: isdark() ? 1 : 0, text: load('text', 1), wrap: load('wrap', 0)});
function look() {
  if (cur.core) cur.core.post({tell: {look: looks()}});
}
dark.addEventListener('change', settheme);
settheme();

function newcore(bytes) {
  if (cur.core) cur.core.end();
  const canvas = el('canvas', {className: 'next'});
  canvas.setAttribute('role', 'img');
  canvas.setAttribute('aria-label', 'Transcript');
  const c = cur.core = {
    sid: cur.sid, seq: 0, got: 0, bytes, all: false, canvas, wants: {}, sides: [],
    started: false, waited: 0, ended: false,
  };
  cur.state = null;
  $('stage').prepend(canvas);
  const [w, h, scale] = c.size = measure();
  let kill;
  if (workers) {
    const wk = worker();
    wk.onmessage = e => heard(c, e.data);
    wk.onerror = e => {  // before it began, its files didn't come
      e.preventDefault();
      heard(c, {failed: c.started && e.message || 'load', text: e.message});
    };
    c.post = (m, moves) => wk.postMessage(m, moves || []);
    kill = () => wk.terminate();
  } else {
    let hear = null;
    const early = [];
    c.post = m => hear ? hear(m) : early.push(m);
    kill = () => c.post({end: 1});
    compiled().then(() => {
      hear = core(m => setTimeout(heard, 0, c, m));
      early.forEach(hear);
    }, () => {});
  }
  c.end = () => {
    c.ended = true;
    c.letgo();
    kill();
    canvas.remove();
    if (cur.core === c) cur.core = null;
  };
  const place = workers ? canvas.transferControlToOffscreen() : canvas;
  compiled().then(module => {
    if (c.ended) return;
    c.post({start: {canvas: place, module, sid: c.sid, bytes, w, h, scale, ahead, more: cur.more || 0, look: looks()}},
           workers ? [place] : []);
  }, e => {
    if (!c.ended) crash(c, /memory/i.test(e) ? 'room' : 'load');
  });
  listen(c);
}

// It failed. Another takes its place, unless that keeps happening.
const crashes = [];
function crash(c, why) {
  keep();
  c.end();
  if (why === 'memory') cur.more = Math.min(4, (cur.more || 0) + 1);
  if (document.hidden) {
    cur.redo = true;  // as it is seen again: the browser took it away
    disconnect();
    return;
  }
  const now = performance.now();
  crashes.push(now);
  const n = crashes.filter(t => now - t < 60000).length;
  if (n <= 3) {
    disconnect();
    con.timer = setTimeout(connect, [0, 0, 1000, 4000][n]);
    return;
  }
  disconnect();
  crashes.length = 0;
  halt(why === 'memory' || why === 'room' ?
         'This device hasn\'t enough memory now to show this session. ' +
         'It may have once other tabs or apps are closed.' :
       why === 'graphics' ? 'This browser gives no graphics to draw the session with (WebGL 2).' :
       why === 'load' ? 'The rest of the page didn\'t load.' : `It stopped: ${why}`,
       'Try again', connect);
}

// The one that takes what the user typed for c: another of the same
// session by now, if that one failed meanwhile
const heir = c => cur.core && cur.core.sid === c.sid ? cur.core : c;

// The ask that is being answered has its time over, so that it doesn't
// run out amid a sentence. It is no matter if that gets lost.
function toucher(c, req) {
  let last = -Infinity;
  const touch = () => {
    if (performance.now() - last < 10000) return;
    last = performance.now();
    command({do: 'ask.touch', sid: c.sid, req});
  };
  touch();
  return touch;
}

// Words for an ask, to deny it with. Should they not get there, the user
// has them again.
let noted = null;
function notesheet(c, ask, words = '') {
  noted = ask;
  typesheet(ask.plan ? 'What should be different?' : 'Deny, and say why',
            ask.plan ? 'What the plan lacks, or should do instead' : 'What it should do instead', words,
            0, ask.plan ? 'Send' : 'Deny',
            s => heir(c).post({tell: {answer: {req: ask.req, decision: 'deny', note: s}}}), toucher(c, ask.req));
}

function heard(c, m) {
  if (cur.core !== c) return;
  if (m.started) {
    c.started = true;
  } else if (m.failed) {
    console.warn(m.text || m.failed);
    crash(c, m.failed);
  } else if (m.picture) {
    viewpicture(m.picture);
  } else if (m.said) {
    const j = JSON.parse(m.said);
    if (j.cmd) docommand(c, j.cmd);
    if (j.state) onstate(c, j.state);
    if (j.place) {
      cur.place = j.place;
      keepsoon();
    }
    for (const k of ['image', 'picture']) {
      if (!j[k]) continue;
      c.wants[k] = j[k];
      picture(c, k);
    }
    if (j.zoom) viewimage(j.zoom);
    if (j.side) c.sides = j.side.rows;
    if (j.link) linksheet(j.link.url);
    if (j.hint) toast(sentence(j.hint.text));
    if (j.press) presssheet(c, j.press);
    if (j.field) {
      const f = j.field;
      typesheet('Your answer', f.hint, f.text, f.max, 'Done',
                s => heir(c).post({tell: {field: {key: f.key, text: s}}}), toucher(c, f.req));
    }
    if (j.note) notesheet(c, j.note);
  }
}

function onstate(c, st) {
  const was = cur.state;
  cur.state = st;
  if (!c.drawn) {
    c.drawn = true;
    c.canvas.className = '';
    if (!con.halt) $('empty').hidden = true;
  }
  $('latest').hidden = !!st.end;
  $('latest').classList.toggle('ask', !!st.asks);
  showtop();
  shownotice();
  if (!was || was.busy !== st.busy || was.steer !== st.steer) controls();
}

// Its size, in the display's own pixels

let exact = [0, 0];  // the stage's, where the browser says it
function measure() {
  const s = $('stage').getBoundingClientRect();
  const dpr = devicePixelRatio || 1;
  // Which way it is rounded, no more: Chrome's imitation of a phone has
  // it in the pixels of the computer it runs on
  const side = (css, say) => Math.max(1, Math.abs(say - css*dpr) < 1.5 ? say : Math.round(css*dpr));
  return [side(s.width, exact[0]), side(s.height, exact[1]), dpr];
}
function resize() {
  const c = cur.core;
  const size = measure();
  if (c && size.join() !== c.size.join()) {
    c.size = size;
    c.post({size});
  }
}
const sizes = new ResizeObserver(es => {
  const b = es[es.length-1].devicePixelContentBoxSize;
  exact = b ? [b[0].inlineSize, b[0].blockSize] : [0, 0];
  resize();
});
try {
  sizes.observe($('stage'), {box: 'device-pixel-content-box'});
} catch (e) {
  sizes.observe($('stage'));
}

// iOS lays its keyboard over the page, rather than make it smaller, so
// page.css is told what it leaves in sight. As it comes, innerHeight is
// for a moment no more than that.
const seen = window.visualViewport;
let tall = 0;
function fit() {
  const root = document.documentElement;
  // A page that fingers have made larger can be made small again from
  // anywhere, also where they mostly do something else (page.css)
  root.classList.toggle('zoomed', !!seen && seen.scale > 1.01);
  if (seen && seen.scale < 1.01) {
    const whole = root.clientHeight;
    const keys = whole - seen.height > 80;
    const above = keys ? Math.max(0, seen.offsetTop) : 0;
    const below = keys ? Math.max(0, whole - seen.height - above) : 0;
    root.classList.toggle('keys', keys);
    root.style.setProperty('--above', `${above}px`);
    root.style.setProperty('--below', `${below}px`);
    if (whole - above - below !== tall) {
      tall = whole - above - below;
      grow();
      const at = document.activeElement;
      if (keys && at && at.closest('#pairing')) at.scrollIntoView({block: 'center'});
    }
  }
  if (scrollY) scrollTo(0, 0);
}
if (seen) {
  seen.addEventListener('resize', fit);
  seen.addEventListener('scroll', fit);
}

// Fingers on it. Down and up go on as they are, but for one that moves
// to the right, which pulls out the list of sessions, but where it moves
// code back that is scrolled sideways (sides).

function listen(c) {
  const canvas = c.canvas;
  let first = null, pull = null, moved = false;
  const DOWN = 0, MOVE = 1, UP = 2, CANCEL = 3, WHEEL = 4;
  const tell = (what, e) => {
    const r = canvas.getBoundingClientRect();
    const dpr = devicePixelRatio || 1;
    // From below, where the picture ends
    c.post({touch: [what, e.pointerId & 0x7fffffff, (e.clientX - r.left)*dpr, c.size[1] - (r.bottom - e.clientY)*dpr,
                    performance.timeOrigin + e.timeStamp]});
  };
  canvas.addEventListener('pointerdown', e => {
    if (e.button) return;
    if (!first) {
      first = {id: e.pointerId, x: e.clientX, y: e.clientY};
      pull = null;
      moved = false;
      const y = c.size[1] - (canvas.getBoundingClientRect().bottom - e.clientY)*(devicePixelRatio || 1);
      first.side = c.sides.some((y0, i) => i%2 === 0 && y >= y0 && y < c.sides[i+1]);
    }
    try {
      canvas.setPointerCapture(e.pointerId);
    } catch (x) {}
    tell(DOWN, e);
  });
  const move = e => {
    if (first && e.pointerId === first.id) {
      const dx = e.clientX - first.x, dy = e.clientY - first.y;
      if (!moved && dx > 12 && dx > 2*Math.abs(dy) && e.pointerType !== 'mouse' && !first.side) {
        tell(CANCEL, e);
        pull = puller(0);
      }
      moved = moved || Math.hypot(dx, dy) > 12;
      if (pull) {
        pull.move(dx - 12);
        return;
      }
    }
    if (e.buttons) tell(MOVE, e);
  };
  canvas.addEventListener('onpointerrawupdate' in window ? 'pointerrawupdate' : 'pointermove', move);
  const up = (what, e) => {
    if (first && e.pointerId === first.id) {
      const p = pull;
      if (!moved && what === UP && text === document.activeElement) text.blur();
      first = pull = null;
      if (p) {
        p.up();
        return;
      }
    }
    tell(what, e);
  };
  canvas.addEventListener('pointerup', e => up(UP, e));
  canvas.addEventListener('pointercancel', e => up(CANCEL, e));
  c.letgo = () => {
    if (pull) pull.up();
    pull = null;
  };
  canvas.addEventListener('contextmenu', e => e.preventDefault());
  // No click of the browser's own, which would meet what a long press has
  // brought under the finger
  canvas.addEventListener('touchend', e => { if (e.cancelable) e.preventDefault(); });
  canvas.addEventListener('wheel', e => {
    e.preventDefault();
    const line = e.deltaMode === 1 ? 20 : e.deltaMode === 2 ? $('stage').clientHeight : 1;
    c.post({touch: [WHEEL, 0, 0, e.deltaY*line*(devicePixelRatio || 1), performance.timeOrigin + e.timeStamp]});
  }, {passive: false});
}


// Images: thumbnails for the transcript, pictures that its messages link,
// and one large. Which one, for /file: by its name, or as it is linked
const which = ({name, seq, src, root}) => ({name, seq, src, root});

async function picture(c, k) {
  const want = c.wants[k];
  if (!want || !con.live || want.busy || c.ended) return;
  want.busy = true;
  let m = null;
  try {
    m = await ask('file', {sid: c.sid, ...which(want)}, 120000, async r => {
      if (r.ok) return {image: await r.blob()};
      const e = await refusal(r);
      return e.end === 'lost' || e.end === 'unpaired' ? null : {image: null, why: e.text};
    });
  } catch (e) {}
  want.busy = false;
  if (c.wants[k] !== want) return;
  want.tries = (want.tries || 0) + 1;
  if (!m && want.tries < 6) {
    setTimeout(picture, 1000*2**want.tries, c, k);  // or as the connection is there again
    return;
  }
  c.wants[k] = null;
  c.post({...(m || {image: null, why: 'it didn\'t load'}), id: want.id, w: want.w, h: want.h});
}
function pictures() {
  if (cur.core) for (const k in cur.core.wants) picture(cur.core, k);
}

// One over the whole page. What make comes to: the element, its size, and
// what is to be done with it in the end.
const unview = $('unview');
async function view(make, how = '') {
  const v = $('viewer');
  const note = el('p', {textContent: 'Loading…'});
  let shown = true, last = null;
  const close = () => {
    shown = false;
    closelayer(close);
    v.hidden = true;
    v.replaceChildren();
    if (last) last();
  };
  unview.onclick = close;
  v.className = how;
  v.replaceChildren(note, unview);
  v.hidden = false;
  openlayer(close);
  try {
    const it = await make();
    if (shown) {
      note.replaceWith(it.e);
      const still = pinches(v, it.e, it.w, it.h);
      last = () => {
        still();
        if (it.last) it.last();
      };
    } else if (it.last) {
      it.last();
    }
  } catch (e) {
    note.textContent = sentence(e.message || 'it can\'t be shown');
  }
}

const viewimage = image => view(async () => {
  const blob = await ask('file', {sid: cur.sid, ...which(image)}, 120000, async r => {
    if (!r.ok) throw Error((await refusal(r)).text);
    return r.blob();
  }).catch(e => { throw e.name === 'Error' ? e : Error(gone().text); });
  const src = URL.createObjectURL(blob);
  const last = () => URL.revokeObjectURL(src);
  const e = el('img', {alt: image.name || image.src, src, draggable: false});
  try {
    await e.decode();
  } catch (x) {
    last();
    throw Error('this browser can\'t show it');
  }
  return {e, w: e.naturalWidth, h: e.naturalHeight, last};
});

const viewpicture = p => view(async () => {
  const e = el('canvas', {width: p.w, height: p.h});
  e.setAttribute('role', 'img');
  e.setAttribute('aria-label', p.name || 'Diagram');
  e.getContext('2d').putImageData(new ImageData(p.bytes, p.w, p.h), 0, 0);
  const w = p.w/p.scale, h = p.h/p.scale;
  e.style.width = `${w}px`;
  e.style.height = `${h}px`;
  return {e, w, h};
}, 'picture');

// One finger moves it, two make it larger, a double tap goes in and out.
// Returns what ends it.
function pinches(v, img, W, H) {
  const fits = () => Math.min(1, v.clientWidth/W, v.clientHeight/H);
  let k = fits(), x = 0, y = 0, tap = 0;
  const down = new Map();
  const put = () => {
    const hold = (at, size, room) => size <= room ? (room - size)/2 : Math.min(0, Math.max(room - size, at));
    k = Math.max(fits(), Math.min(Math.max(4, 3*fits()), k));
    x = hold(x, W*k, v.clientWidth);
    y = hold(y, H*k, v.clientHeight);
    img.style.transform = `translate(${x}px, ${y}px) scale(${k})`;
  };
  const zoom = (to, cx, cy) => {
    const was = k;
    k = Math.max(fits(), Math.min(Math.max(4, 3*fits()), to));
    x = cx - (cx - x)*k/was;
    y = cy - (cy - y)*k/was;
    put();
  };
  put();
  v.onpointerdown = e => {
    if (e.target !== v && e.target !== img) return;
    v.setPointerCapture(e.pointerId);
    down.set(e.pointerId, {x: e.clientX, y: e.clientY, x0: e.clientX, y0: e.clientY});
  };
  v.onpointermove = e => {
    const p = down.get(e.pointerId);
    if (!p) return;
    const ps = [...down.values()];
    if (ps.length === 1) {
      x += e.clientX - p.x;
      y += e.clientY - p.y;
      put();
    } else {
      const [a, b] = ps;
      const was = Math.hypot(a.x - b.x, a.y - b.y), cx = (a.x + b.x)/2, cy = (a.y + b.y)/2;
      p.x = e.clientX;
      p.y = e.clientY;
      x += (a.x + b.x)/2 - cx;
      y += (a.y + b.y)/2 - cy;
      zoom(k*Math.hypot(a.x - b.x, a.y - b.y)/Math.max(1, was), (a.x + b.x)/2, (a.y + b.y)/2);
    }
    p.x = e.clientX;
    p.y = e.clientY;
  };
  v.onpointerup = v.onpointercancel = e => {
    const p = down.get(e.pointerId);
    down.delete(e.pointerId);
    if (!p || down.size || e.type === 'pointercancel' || Math.hypot(p.x - p.x0, p.y - p.y0) > 10) return;
    if (e.timeStamp - tap < 350) {
      zoom(k > fits()*1.05 ? fits() : Math.max(1, 2.5*fits()), e.clientX, e.clientY);
      tap = 0;
    } else {
      tap = e.timeStamp;
    }
  };
  v.onwheel = e => {
    e.preventDefault();
    zoom(k*Math.exp(-e.deltaY/300), e.clientX, e.clientY);
  };
  let small = fits();
  const sized = new ResizeObserver(() => {
    if (k < 1.01*small) k = 0;  // it was seen whole, and is again
    small = fits();
    put();
  });
  sized.observe(v);
  return () => sized.disconnect();
}


// What the transcript has the page offer

// A link, whole, before it is opened: the agent wrote it, and what it
// tells the other side is in there
function linksheet(url) {
  const web = /^(https?|mailto):/i.test(url);
  sheet('Link', [
    el('h2', {textContent: 'Open this link?'}),
    el('p', {textContent: url, className: 'url'}),
    web && choice('Open', () => open(url, '_blank', 'noopener,noreferrer')),
    choice('Copy', () => copy(url)),
  ]);
}

function presssheet(c, p) {
  if (navigator.vibrate) navigator.vibrate(8);
  const code = !!p.code;
  const chart = p.chart;
  sheet('Copy', [
    p.link && choice('Open the link…', () => linksheet(p.link)),
    'block' in p && choice(code ? 'Copy the code' : 'Copy this paragraph', () => copy(p.block)),
    choice('Copy the message', () => copy(p.text)),
    p.markdown && p.markdown !== p.text && choice('Copy it as Markdown', () => copy(p.markdown)),
    chart && choice(chart.source ? (chart.diagram ? 'Show the diagram' : 'Show the chart')
                                 : 'Show its source',
      () => c.post({tell: {source: {msg: chart.msg, block: chart.block, on: chart.source ? 0 : 1}}})),
    choice('Select text…', () => showtext('Select and copy', 'block' in p ? p.block : p.text, code)),
  ]);
}


// Pairing

// What the phone is called, as far as the browser tells
async function guess() {
  const ua = navigator.userAgent;
  try {
    const m = (await navigator.userAgentData.getHighEntropyValues(['model'])).model;
    if (m) return m;
  } catch (e) {}
  return /iPhone/.test(ua) ? 'iPhone' : /iPad/.test(ua) || (/Macintosh/.test(ua) && navigator.maxTouchPoints > 1)
       ? 'iPad' : /Android/.test(ua) ? 'Android phone' : 'Browser';
}

// The page has nothing of any session,
function putaway() {
  disconnect();
  leave();
  cur = {sid: ''};
  list = null;
  showtop();
}

// nor does the browser
function forget() {
  putaway();
  ['key', 'name', 'open', 'places', 'drafts', 'brief', ...names('out.')].forEach(drop);
}

const iscode = s => /^[\w-]{16,64}$/.test(s);

// On an iPhone or iPad, the page on the Home Screen has storage of its
// own, so it is paired by itself, with a code that the browser has to hand
// on, as the camera opens that
const app = matchMedia('(display-mode: standalone)').matches || navigator.standalone === true;
const hands = !app && /iPhone|iPad|Macintosh/.test(navigator.userAgent) && navigator.maxTouchPoints > 1;
const handon = code => el('button', {
  type: 'button', className: 'plain', textContent: 'Copy the code, for the Home Screen', onclick: () => copy(code),
});

// The form that pairs it, with the code that the page's address has, if any
let forms = 0;
async function pairing(note) {
  const code = givencode();
  const form1 = ++forms;
  const phone = await guess();
  if (form1 !== forms) return;  // another came meanwhile
  if ($('pairing')) $('pairing').remove();
  disconnect();
  [...layers].reverse().forEach(close => close());
  $('app').hidden = true;
  const says = el('p', {textContent: (note ? `${note}\n\n` : '') + (code
    ? 'This device then sees the sessions you share at the computer, and can steer them.'
    : 'At the computer, open Settings, Mobile, and pair a mobile device. Then scan the code there with ' +
      (navigator.standalone ? 'this device\'s camera: that opens the browser, which can copy it. Paste it here.'
                            : 'this device\'s camera, or paste it here.'))});
  const called = el('input', {maxLength: 64, autocomplete: 'off', required: true, value: phone});
  const typed = el('input', {autocomplete: 'off', autocapitalize: 'off', spellcheck: false, value: code, required: true});
  const go = el('button', {className: 'main', textContent: 'Pair'});
  const codes = el('label', {hidden: !!code}, 'Code', typed);
  const form = el('form', {}, el('img', {src: 'icon.png', alt: ''}), el('h1', {textContent: 'Pair with Prospero'}), says,
    el('label', {}, 'This device\'s name', called), codes, go,
    code && hands ? handon(code) : null,
    code && hands ? el('p', {textContent: 'To have it as an app: Share, then Add to Home Screen, ' +
      'which may be under More. Open it there, and paste the code. The browser itself forgets a page ' +
      'not used for a week.'}) : null,
    load('key', '') && !code ? el('button', {
      type: 'button', className: 'plain', textContent: 'Try again', onclick: () => location.reload(),
    }) : null);
  form.onsubmit = async e => {
    e.preventDefault();
    go.disabled = true;
    says.className = '';
    let err = '';
    try {
      const entered = typed.value.trim().replace(/^.*#/, '');
      if (!iscode(entered)) throw Error('That isn\'t a code that the computer shows.');
      const r = await post('pair', {name: called.value.trim() || 'Mobile'}, undefined, entered);
      if (r.ok) {
        const j = await r.json();
        forget();  // another's sessions
        save('key', j.key);
        save('name', j.name);
        codeused();
        if (navigator.storage && navigator.storage.persist) navigator.storage.persist().catch(() => {});
        $('pairing').remove();
        $('app').hidden = false;
        connect();
        return;
      }
      err = sentence((await refusal(r)).text);
    } catch (x) {
      err = x.name === 'Error' ? x.message : 'No connection to the computer.';
    }
    says.textContent = err;
    says.className = 'bad';
    codes.hidden = false;
    go.disabled = false;
  };
  document.body.append(el('section', {id: 'pairing'}, form));
}

// The code in the page's address, which has it until it was used: what
// read it off the computer's screen may show the page itself at first, and
// then pass the address on to the phone's browser. It is good for two
// minutes, and once.
function givencode() {
  const code = location.hash.slice(1);
  return iscode(code) ? code : '';
}
function codeused() {
  if (location.hash) history.replaceState(history.state, '', location.pathname + location.search);
}

// The page's style, which the network may have kept away as it failed for
// a moment: without it the page is no use
async function dressed() {
  while (!getComputedStyle(document.documentElement).getPropertyValue('--main')) {
    const again = el('link', {rel: 'stylesheet', href: 'page.css'});
    if (await new Promise(done => {
      again.onload = () => done(false);
      again.onerror = () => done(true);
      document.head.append(again);
    })) await new Promise(done => setTimeout(done, 2000));
  }
}

async function start() {
  await dressed();
  $('bare').remove();
  // Another program may have had the port before, and have left something
  // in this browser that answers in Prospero's place
  if (navigator.serviceWorker) {
    navigator.serviceWorker.getRegistrations().then(rs => rs.forEach(r => r.unregister())).catch(() => {});
  }
  if (!self.WebAssembly) {
    showempty('This browser has no WebAssembly, which the page needs to show a session. ' +
              'In Lockdown Mode an iPhone has it only for pages that are let out of that.');
    return;
  }
  if (await needscode()) {
    pairing();
    return;
  }
  if (workers) prepare();
  compiled().catch(() => {});
  connect();
}

// Whether Prospero lets this phone in (400), or not (401): by the key that
// it has, which may be another Prospero's, or with none, where phones
// needn't be paired. 0 if it can't be asked now
async function standing() {
  try {
    return (await post('do', {})).status;
  } catch (e) {
    return 0;
  }
}
const known = async () => await standing() === 400;

// Whether the phone is to be paired: it isn't yet, or a code is given and
// it isn't there
async function needscode() {
  const code = givencode();
  if (!code) return !load('key', '') && await standing() === 401;  // else it is tried again
  if (!load('key', '') || !await known()) return true;
  codeused();
  if (hands) {
    sheet('Paired already', [
      el('h2', {textContent: 'This browser is paired already'}),
      el('p', {textContent: 'The page on your Home Screen is paired by itself: copy the code, and paste it there.'}),
      handon(code),
      choice('Close', () => {}),
    ]);
  } else {
    toast('This device is paired already');
  }
  return false;
}
addEventListener('hashchange', async () => {
  if (givencode() && await needscode()) pairing();
});

showtop();
start();
