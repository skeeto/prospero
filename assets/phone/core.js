// A session, drawn by Prospero's own code (src/main_web.cpp)
//
// page.js makes one of these for each session it opens, with a canvas of
// its own, and never uses one again: for another session, for one that
// starts over, or when one fails, it ends this one and makes the next.
// That is how the memory comes back, which a phone has little of.
//
// It runs in a worker, so that nothing waits on the page for it: a long
// log is read while the user types. A browser whose workers can't draw
// (Safari before 17) runs it beside page.js.
//
//   page.js tells it                          and hears
//   {start:{canvas,module,sid,bytes,          {started:1}, or {failed:WHY}:
//           w,h,scale,ahead,more,look}}         graphics, memory, room, or an
//                                               error, and text for the console
//   {records:Uint8Array}                      {said:"{...}"}  by phonepage.cpp
//   {tell:{...}}   for phonepage.cpp          {picture:{name,w,h,scale,bytes}}
//   {touch:[what,id,x,y,time]}                  a diagram, to be shown large
//   {size:[w,h,scale]}
//   {image:Blob,w,h}, or without, {why}
'use strict';

function core(post) {
  const utf8 = new TextEncoder();
  let M = null;          // the program, once it runs
  let canvas = null;
  let early = [];        // what came before that
  let frame = 0, timer = 0;
  let over = false;      // it ended, or failed
  let full = false;      // it asked for more memory than it has,
  let room = true;       // or than the browser gives
  let scale = 1;

  function fail(e) {
    if (over) return;
    over = true;
    const why = String(e && e.message || e);
    post({failed: !room ? 'room' : full || /memory|allocat/i.test(why) ? 'memory' : why,
          text: String(e && e.stack || e)});
  }

  function guard(f) {
    return x => {
      if (over) return;
      try {
        f(x);
      } catch (e) {
        fail(e);
      }
    };
  }

  // Bytes for the program, in its memory, which may move as it grows
  function put(bytes) {
    const at = M._web_room(bytes.length);
    if (!at && bytes.length) {
      full = true;
      throw Error('memory');
    }
    M.HEAPU8.set(bytes, at);
    return bytes.length;
  }

  // Frames, as the program asks for them, with the display's where a
  // worker is told of those

  const [next, unnext] = self.requestAnimationFrame
    ? [requestAnimationFrame, cancelAnimationFrame]
    : [f => setTimeout(f, 16), clearTimeout];
  const tick = guard(() => {
    if (frame) unnext(frame);
    clearTimeout(timer);
    frame = timer = 0;
    const wait = M._web_tick();
    if (wait >= 0 && wait < 5) {
      kick();
    } else if (wait >= 0) {
      timer = setTimeout(kick, Math.min(wait - 3, 1e9));
    }
  });

  function kick() {
    if (frame || over) return;
    clearTimeout(timer);
    timer = 0;
    frame = next(tick);
  }

  // As large as the session needs, by its log, as phonepage.cpp's pageopen
  // counts it, and then something for all else. What it may grow to is
  // set aside by some browsers at once, so without the room for much,
  // less will do.
  function memory(bytes, more) {
    const mb = 1 << 20;
    const start = Math.ceil((74*mb + (11*mb + 3.5*bytes)*2**more + .2*bytes + 32*mb*more)/65536);
    let why;
    for (const grows of [192, 128, 64, 16]) {
      try {
        return new WebAssembly.Memory({initial: start, maximum: start + grows*16});
      } catch (e) {
        why = e;
      }
    }
    room = false;
    throw why;
  }

  // A small canvas, to have pixels from
  function sheet(w, h) {
    const c = self.OffscreenCanvas ? new OffscreenCanvas(w, h) : document.createElement('canvas');
    c.width = w;
    c.height = h;
    return c.getContext('2d', {willReadFrequently: true});
  }

  // A character that the program has no font for, by the browser's: how
  // far it goes, and its pixels, with where these begin from the pen's
  // place. White, but for one with colors of its own.
  let pen = null;
  function glyph(cp, px, how, draw) {
    pen = pen || sheet(64, 64);
    if (!pen) return null;
    const font = `${how & 2 ? 'italic ' : ''}${how & 1 ? 'bold ' : ''}${px}px ` +
                 (how & 4 ? 'monospace' : 'sans-serif');
    pen.font = font;
    // A mark goes onto the letter before it, which a space stands for here,
    // or in Thai and Lao, whose marks stay apart from one, a letter
    let text = String.fromCodePoint(cp), under = '', before = 0;
    if (/\p{M}/u.test(text)) {
      under = cp >> 7 === 0x1c ? '\u0e01' : cp >> 7 === 0x1d ? '\u0e81' : '\u00a0';
      before = pen.measureText(under).width;
      text = under + text;
    }
    const m = pen.measureText(text);
    const g = {advance: Math.max(0, m.width - before), x: 0, y: 0, w: 0, h: 0, colored: 0, bytes: null};
    if (!draw) return g;
    const left = Math.ceil(m.actualBoundingBoxLeft) + 1, top = Math.ceil(m.actualBoundingBoxAscent) + 1;
    const w = left + Math.ceil(m.actualBoundingBoxRight) + 1;
    const h = top + Math.ceil(m.actualBoundingBoxDescent) + 1;
    if (!(w > 2 && h > 2 && w*h < 1 << 20)) return g;  // nothing to be seen
    const c = pen.canvas;
    if (c.width < w || c.height < h) {
      c.width = Math.max(c.width, w);
      c.height = Math.max(c.height, h);
      pen.font = font;  // which that forgot
    }
    const drawn = what => {
      pen.clearRect(0, 0, w, h);
      pen.fillStyle = '#fff';
      pen.fillText(what, left, top);
      return pen.getImageData(0, 0, w, h).data;
    };
    const p = g.bytes = drawn(text);
    if (under) drawn(under).forEach((v, i) => { if (i%4 === 3) p[i] -= Math.min(p[i], v); });
    for (let i = 0; i < p.length && !g.colored; i += 4) {
      g.colored = p[i+3] > 60 && Math.min(p[i], p[i+1], p[i+2]) < 235 ? 1 : 0;
    }
    return Object.assign(g, {x: -left - before, y: -top, w, h});
  }

  async function start(m) {
    canvas = m.canvas;
    scale = m.scale;
    canvas.width = m.w;
    canvas.height = m.h;
    canvas.addEventListener('webglcontextlost', e => {
      e.preventDefault();
      fail('graphics');
    });
    let broke;
    const failure = new Promise((_, no) => { broke = no; });
    const program = await Promise.race([failure, Prospero({
      canvas,
      wasmMemory: memory(m.bytes, m.more),
      instantiateWasm(imports, done) {
        WebAssembly.instantiate(m.module, imports).then(i => done(i, m.module)).catch(broke);
        return {};
      },
      say: s => post({said: s}),
      full: () => { full = true; },
      glyph,
      picture(w, h, bytes, name) {
        // Its rows from the top, which come from the bottom
        const row = 4*w, one = new Uint8ClampedArray(row);
        for (let a = 0, b = row*(h - 1); a < b; a += row, b -= row) {
          one.set(bytes.subarray(a, a + row));
          bytes.copyWithin(a, b, b + row);
          bytes.set(one, b);
        }
        post({picture: {name, w, h, scale, bytes}}, [bytes.buffer]);
      },
    })]);
    if (over) return;
    M = program;
    const how = M._web_start(m.w, m.h, m.scale, m.ahead, put(utf8.encode(m.sid)), m.bytes, m.more);
    if (how === 1) throw Error('graphics');
    if (how === 2) throw Error('memory');
    tell({look: m.look});
    post({started: 1});
    const waiting = early;
    early = null;
    waiting.forEach(take);
  }

  const tell = what => M._web_message(put(utf8.encode(JSON.stringify(what))));

  // The browser decodes images, and makes them small
  async function image(m) {
    let w = 0, h = 0, W = 0, H = 0, bytes = null;
    try {
      if (!m.image) throw Error(m.why);
      const b = await createImageBitmap(m.image);
      W = b.width;
      H = b.height;
      const k = Math.min(1, m.w/W, m.h/H);
      w = Math.max(1, Math.round(W*k));
      h = Math.max(1, Math.round(H*k));
      const to = sheet(w, h);
      to.imageSmoothingQuality = 'high';
      to.drawImage(b, 0, 0, w, h);
      b.close();
      bytes = to.getImageData(0, 0, w, h).data;
    } catch (e) {
      w = h = 0;
      bytes = utf8.encode(m.why || 'this browser can\'t show it');
    }
    guard(() => {
      if (m.id) M._web_linked(m.id, w, h, W, H, put(bytes));
      else M._web_image(w, h, put(bytes));
      kick();
    })();
  }

  const take = guard(m => {
    if (m.records) {
      M._web_records(put(m.records));
    } else if (m.tell) {
      tell(m.tell);
    } else if (m.touch) {
      // Their times are the page's, whose clock may be another's
      const now = performance.now();
      const [what, id, x, y, at] = m.touch;
      const t = at - performance.timeOrigin;
      M._web_touch(what, id, x, y, t > now || t < now - 500 ? now : t);
    } else if (m.size) {
      const [w, h] = m.size;
      scale = m.size[2];
      canvas.width = w;
      canvas.height = h;
      M._web_size(w, h, scale);
      tick();  // at once, as a new size leaves it blank
      return;
    } else if ('image' in m) {
      image(m);
      return;
    }
    kick();
  });

  return m => {
    if (m.start) {
      start(m.start).catch(fail);
    } else if (m.end) {
      over = true;
    } else if (early) {
      early.push(m);
    } else {
      take(m);
    }
  };
}

if (typeof document === 'undefined') {
  importScripts('prospero.js');
  const hear = core((m, moves) => postMessage(m, moves || []));
  onmessage = e => hear(e.data);
}
