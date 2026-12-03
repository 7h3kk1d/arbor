// gnome-dig/world: a part of Gnome world's drawing, arbor's against the original page's own, call by call. The page's code for the
// part (world/app.js between "// ---- PART: begin" and "end", run here as it is, as Matthew's node/*-check.mjs run it, with the
// page's helpers it uses) draws onto a canvas that writes down every call (each fill, stroke, fillRect and fillText, with its path,
// colour, opacity and line width; save and restore kept as a stack of the canvas's state), over level 1's world as the original
// built it (world/ref/level-1); arbor's term (its main, for each view a list of numbers that drawLog made from its draws) is played
// onto the same canvas; the two lists of calls compared.
//   node world/draw-check.mjs PART M.wasm
import fs from 'node:fs';
import * as fdl from './fdlibm.mjs';
const [PART, WASM] = process.argv.slice(2);
const HX = process.env.HOME + '/Projects/hazeljs-examples/world/';
const app = fs.readFileSync(HX + 'app.js', 'utf8');
const region = name => { const a = app.indexOf(`// ---- ${name}: begin`), b = app.indexOf(`// ---- ${name}: end`); if (a < 0 || b < 0) throw new Error('no region ' + name); return app.slice(a, b); };
const grab = re => { const m = app.match(re); if (!m) throw new Error('not in app.js: ' + re); return m[0]; };
// ---- the world as the original built it
const REF = new URL('ref/level-1/', import.meta.url), WW = 896, WH = 208;
const bin = (k, T = Uint8Array) => { const b = fs.readFileSync(new URL(k + '.bin', REF)); return new T(new Uint8Array(b).buffer); };
const W = { root: bin('root'), top: bin('top'), mat: bin('mat'), shape: bin('shape'), bg: bin('bg'), fix: bin('fix'), gem: bin('gem'), stone: bin('stone'), wat: bin('wat', Float32Array), surf0: bin('surf0', Int16Array) };
// ---- a canvas that writes down what is drawn
class Path2DRec { constructor() { this.ops = []; } rect(...a) { this.ops.push(['R', ...a]); } quadraticCurveTo(...a) { this.ops.push(['Q', ...a]); } moveTo(x, y) { this.ops.push(['M', x, y]); } lineTo(x, y) { this.ops.push(['L', x, y]); } closePath() { this.ops.push(['Z']); } }
globalThis.Path2D = Path2DRec;
function recorder() {
  const log = []; let path = [], stack = [];
  const st = { fillStyle: '#000', strokeStyle: '#000', lineWidth: 1, globalAlpha: 1, font: '10px sans-serif', lineCap: 'butt', lineJoin: 'miter', textAlign: 'start', textBaseline: 'alphabetic', smooth: true, dash: [], tf: [1, 0, 0, 1, 0, 0] };
  const fmt = v => (v && typeof v === 'object' && v.stops ? { gradient: v.args, stops: v.stops } : v);
  const g = {
    get fillStyle() { return st.fillStyle; }, set fillStyle(v) { st.fillStyle = v; }, get strokeStyle() { return st.strokeStyle; }, set strokeStyle(v) { st.strokeStyle = v; },
    get lineWidth() { return st.lineWidth; }, set lineWidth(v) { st.lineWidth = v; }, get globalAlpha() { return st.globalAlpha; }, set globalAlpha(v) { st.globalAlpha = v; },
    get font() { return st.font; }, set font(v) { st.font = v; }, get lineCap() { return st.lineCap; }, set lineCap(v) { st.lineCap = v; },
    get lineJoin() { return st.lineJoin; }, set lineJoin(v) { st.lineJoin = v; },
    get imageSmoothingEnabled() { return st.smooth; }, set imageSmoothingEnabled(v) { st.smooth = !!v; }, clearRect() {},
    get textAlign() { return st.textAlign; }, set textAlign(v) { st.textAlign = v; }, get textBaseline() { return st.textBaseline; }, set textBaseline(v) { st.textBaseline = v; },
    // (text measured as no font is: each character a fixed share of the font's size, the same for the page and for arbor's host)
    measureText(t) { const px = +((st.font.match(/(\d+(?:\.\d+)?)px/) || [0, 10])[1]); let w = 0; for (const ch of t) w += (ch.codePointAt(0) < 128 ? 0.55 : 1.1) * px; return { width: w }; }, globalCompositeOperation: 'source-over',
    setLineDash(a) { st.dash = a.slice(); },
    save() { stack.push({ ...st, tf: st.tf.slice() }); }, restore() { const s = stack.pop(); if (s) Object.assign(st, s); },
    translate(x, y) { st.tf[4] += st.tf[0] * x + st.tf[2] * y; st.tf[5] += st.tf[1] * x + st.tf[3] * y; },
    scale(x, y) { st.tf[0] *= x; st.tf[1] *= x; st.tf[2] *= y; st.tf[3] *= y; },
    rotate(a) { const c = Math.cos(a), s = Math.sin(a), [A, B, C, D] = st.tf; st.tf[0] = A * c + C * s; st.tf[1] = B * c + D * s; st.tf[2] = C * c - A * s; st.tf[3] = D * c - B * s; },
    setTransform(a, b, c, d, e, f) { st.tf = [a, b, c, d, e, f]; },
    createLinearGradient: (...args) => ({ args, stops: [], addColorStop(o, c) { this.stops.push([o, c]); } }),
    createRadialGradient: (...args) => ({ args, stops: [], addColorStop(o, c) { this.stops.push([o, c]); } }),
    beginPath() { path = []; }, moveTo(x, y) { path.push(['M', x, y]); }, lineTo(x, y) { path.push(['L', x, y]); }, rect(...a) { path.push(['R', ...a]); }, closePath() { path.push(['Z']); },
    quadraticCurveTo(...a) { path.push(['Q', ...a]); }, bezierCurveTo(...a) { path.push(['C', ...a]); }, arc(...a) { if (a.length > 5 && !a[5]) a.length = 5; path.push(['A', ...a]); }, ellipse(...a) { path.push(['E', ...a]); },
    roundRect(...a) { path.push(['RR', ...a]); }, clip() { log.push({ op: 'clip', path: path.slice(), tf: st.tf.slice() }); },
    fill(p) { log.push({ op: 'fill', path: p ? p.ops.slice() : path.slice(), fill: fmt(st.fillStyle), alpha: st.globalAlpha, tf: st.tf.slice() }); },
    stroke(p) { log.push({ op: 'stroke', path: p ? p.ops.slice() : path.slice(), line: fmt(st.strokeStyle), width: st.lineWidth, cap: st.lineCap, join: st.lineJoin, ...(st.dash.length ? { dash: st.dash.slice() } : {}), alpha: st.globalAlpha, tf: st.tf.slice() }); },
    fillRect(...a) { log.push({ op: 'fillRect', args: a, fill: fmt(st.fillStyle), alpha: st.globalAlpha, tf: st.tf.slice() }); },
    strokeRect(...a) { log.push({ op: 'strokeRect', args: a, line: fmt(st.strokeStyle), width: st.lineWidth, alpha: st.globalAlpha, tf: st.tf.slice() }); },
    strokeText(t, x, y) { log.push({ op: 'strokeText', text: t, x, y, line: fmt(st.strokeStyle), width: st.lineWidth, font: st.font, align: st.textAlign, baseline: st.textBaseline, alpha: st.globalAlpha, tf: st.tf.slice() }); },
    fillText(t, x, y) { log.push({ op: 'fillText', text: t, x, y, fill: fmt(st.fillStyle), font: st.font, align: st.textAlign, baseline: st.textBaseline, alpha: st.globalAlpha, tf: st.tf.slice() }); },
    // (a picture drawn: known by its size and what was painted on it; placed where its corner lands)
    // (an image of pixels drawn from a part of a canvas, scaled: what was put there, its part and where it goes)
    drawPixels(px, sw, sh, dst) { log.push({ op: 'pixels', w: sw, h: sh, px: hash(px.join(',')), dst, smooth: st.smooth, alpha: st.globalAlpha, tf: st.tf.slice() }); },
    drawImage(img, x = 0, y = 0, ...more) { if (img && img.pixels) { if (more.length === 2) { const d = img.pixels(img.width, img.height); return this.drawPixels(d, img.width, img.height, [x, y, more[0], more[1]]); }
      const [sw, sh] = [more[0], more[1]]; const d = img.pixels(sw, sh); return this.drawPixels(d, sw, sh, [more[2], more[3], more[4], more[5]]); } let src = null, dw = null, dh = null; if (more.length >= 6) { src = [x, y, more[0], more[1]]; [x, y, dw, dh] = more.slice(2, 6); } else if (more.length >= 2) [dw, dh] = more;
      const t = st.tf, e = { op: 'drawImage', img: img && (img.key || img.id), at: [t[0] * x + t[2] * y + t[4], t[1] * x + t[3] * y + t[5]], scale: t.slice(0, 4), alpha: st.globalAlpha };
      e.src = src || [0, 0, img.width, img.height]; e.dst = dw === null ? [img.width, img.height] : [dw, dh]; log.push(e); },
  };
  return { g, log };
}
// (a picture the page makes, newCanvas: a canvas of its own that writes down what is painted on it, known by its size and that)
const hash = s => { let h = 2166136261; for (let i = 0; i < s.length; i++) { h ^= s.charCodeAt(i); h = Math.imul(h, 16777619) >>> 0; } return h.toString(16); };
const PICS = new Map();   // (each picture's calls by its key, to show where two pictures differ)
function newCanvas(w, h) { const r = recorder(), W2 = Math.max(1, Math.ceil(w)), H2 = Math.max(1, Math.ceil(h)); return { width: W2, height: H2, getContext: () => r.g, get key() { const k = W2 + 'x' + H2 + ':' + hash(JSON.stringify(r.log)); PICS.set(k, r.log); return k; } }; }
// ---- arbor's numbers played onto a recorder: drawLog's codes
// (a kept picture made once for what is painted on it (its size and its draws' numbers), as the host keeps one picture a key)
const SUBS = new Map();
const CURSOR = { y: 0 };   // (the host's cursor under a Panel)
function replay(g, xs) {
  let k = 0; const num = () => xs[k++], txt = () => { const n = num(); let s = ''; for (let i = 0; i < n; i++) s += String.fromCharCode(num()); return Buffer.from(s, 'latin1').toString('utf8'); };
  while (k < xs.length) { const op = num();
    switch (op) {
      case 1: g.fillStyle = txt(); break; case 2: g.strokeStyle = txt(); break; case 3: g.lineWidth = num(); break; case 4: g.globalAlpha = num(); break;
      case 5: g.font = txt(); break; case 6: g.lineCap = txt(); break; case 7: g.lineJoin = txt(); break; case 8: g.globalCompositeOperation = txt(); break;
      case 9: g.save(); break; case 10: g.restore(); break; case 11: g.translate(num(), num()); break; case 12: g.rotate(num()); break; case 13: g.scale(num(), num()); break;
      case 14: g.beginPath(); break; case 15: g.moveTo(num(), num()); break; case 16: g.lineTo(num(), num()); break;
      case 17: g.quadraticCurveTo(num(), num(), num(), num()); break; case 18: g.bezierCurveTo(num(), num(), num(), num(), num(), num()); break;
      case 19: g.arc(num(), num(), num(), num(), num()); break; case 20: g.ellipse(num(), num(), num(), num(), num(), num(), num()); break;
      case 21: g.rect(num(), num(), num(), num()); break; case 22: g.closePath(); break; case 23: g.fill(); break; case 24: g.stroke(); break; case 25: g.clip(); break;
      case 26: g.fillRect(num(), num(), num(), num()); break; case 27: g.strokeRect(num(), num(), num(), num()); break;
      case 28: { const t = txt(); g.fillText(t, num(), num()); break; }
      case 29: case 30: { const args = []; for (let i = 0; i < (op === 29 ? 4 : 6); i++) args.push(num()); const gr = op === 29 ? g.createLinearGradient(...args) : g.createRadialGradient(...args);
        const n = num(); for (let i = 0; i < n; i++) { const o = num(); gr.addColorStop(o, txt()); } g.fillStyle = gr; break; }
      case 33: g.roundRect(num(), num(), num(), num(), num()); break;
      case 35: { const t = txt(), x = num(), y = num(), pl = num(), ew = num(), h = num(), r = num(), tw = g.measureText(t).width; g.roundRect(x - tw / 2 - pl, y, tw + ew, h, r); break; }
      case 40: g.arc(num(), num(), num(), num(), num(), true); break;
      case 41: { const cnt = num(), ps = []; for (let i = 0; i < cnt; i++) ps.push(txt()); const j = txt(), sp = txt(), a = []; for (let i = 0; i < 9; i++) a.push(num());
        const [room, mw, kk, x, y, tx, pl, pw, c] = a, rad = num(), lh = num(), ph = num(), tdy = num(), gap = num(), pf = txt(), fl = txt();
        // (the host's Panel, as webpaint/paint.ml lays it out)
        const top = y >= 0 ? y : CURSOR.y, w = t => g.measureText(t).width, tail = sp.trimEnd();
        const parts = ps.flatMap(p => sp.length > 0 && w(p) > room ? p.split(sp).map((q, i, all) => i < all.length - 1 ? q + tail : q) : [p]), lines = [];
        for (const p of parts) { const last = lines[lines.length - 1]; if (last !== undefined && w(last + j + p) <= room) lines[lines.length - 1] = last + j + p; else lines.push(p); }
        if (!lines.length) lines.push(''); const tw0 = Math.max(...lines.map(w)), tw = mw > 0 ? Math.min(mw, tw0) : tw0;
        g.fillStyle = pf; g.beginPath(); g.roundRect(c ? x - tw / 2 - pl : x, top, tw + pw, (ph + lh * lines.length) * kk, rad); g.fill();
        g.fillStyle = fl; lines.forEach((l, i) => g.fillText(l, c ? x : tx, top + (tdy + lh * i) * kk)); CURSOR.y = top + (ph + gap + lh * lines.length) * kk; break; }
      case 43: g.imageSmoothingEnabled = num() !== 0; break;
      case 45: g.setTransform(1, 0, 0, 1, 0, 0); break;
      case 46: { const t = txt(); g.strokeText(t, num(), num()); break; }
      case 44: { const a = num(), b = num(); g.setLineDash(a === 0 && b === 0 ? [] : [a, b]); break; }
      case 42: { const n = num(), inner = xs.slice(k, k + n); k += n;
        // (Below: the draws moved down to the host's cursor: each y the draws give, and so each point drawn, that far lower)
        const dy = CURSOR.y, off = (m, ys) => (...a) => g[m](...a.map((v, i) => ys.includes(i) ? v + dy : v));
        const h = new Proxy(g, { get: (t, p) => ({ moveTo: off('moveTo', [1]), lineTo: off('lineTo', [1]), rect: off('rect', [1]), roundRect: off('roundRect', [1]), fillRect: off('fillRect', [1]),
          strokeRect: off('strokeRect', [1]), arc: off('arc', [1]), ellipse: off('ellipse', [1]), fillText: off('fillText', [2]), strokeText: off('strokeText', [2]), quadraticCurveTo: off('quadraticCurveTo', [1, 3]),
          bezierCurveTo: off('bezierCurveTo', [1, 3, 5]) })[p] || (typeof t[p] === 'function' ? t[p].bind(t) : t[p]), set: (t, p, v) => { t[p] = v; return true; } });
        replay(h, inner); break; }
      case 39: { const x = num(), y = num(), w = num(), h = num(); g.roundRect(x, y, w, h, [num(), num(), num(), num()]); break; }
      case 36: g.textAlign = txt(); break; case 37: g.textBaseline = txt(); break;
      case 38: { const w = num(), h = num(), n = num(), key = w + 'x' + h + ':' + hash(xs.slice(k, k + n).join(',')); let sub = SUBS.get(key);
        if (!sub) { sub = newCanvas(w, h); replay(sub.getContext('2d'), xs.slice(k, k + n)); SUBS.set(key, sub); } k += n;
        const a = []; for (let i = 0; i < 8; i++) a.push(num()); g.drawImage(sub, ...a); break; }
      case 34: { const x = num(), y = num(), w = num(), h = num(), sw = num(), sh = num(), n = num(), px = [];
        for (let i = 0; i < n; i++) { const v = num() >>> 0; px.push(v >>> 24, (v >>> 16) & 255, (v >>> 8) & 255, v & 255); } g.drawPixels(px, sw, sh, [x, y, w, h]); break; }
      case 32: { const w = num(), h = num(), n = num(), inner = xs.slice(k, k + n); k += n;
        const sub = newCanvas(w, h); replay(sub.getContext('2d'), inner); g.drawImage(sub, 0, 0); break; }
      default: throw new Error('drawLog code ' + op + ' at ' + (k - 1)); } }
}
// ---- the parts: each its region, the page's helpers it needs, the names it reads, and its views drawn as arbor's check term draws them
// (the world after a key script, as world/step-dump.mjs wrote the page's (world/ref/script-NAME/state.json): for the parts that draw what
// the step moves; arbor's check term steps its own world through the same script, given the frame the build began at and the view)
const ST = name => JSON.parse(fs.readFileSync(new URL(`ref/script-${name}/state.json`, import.meta.url), 'utf8'));
const stepArgs = name => { const st = ST(name); return [st.frame0, ...st.cam0, ...st.vwh]; };
const PARTS = {
  // (the rain and the leaves: the page's own region; the leaves as script1 left them (not the petals, which the page's drawing blows off
  // by Math.random), the rain as each view's frame and wind make it over the land's top as built)
  weather: {
    helpers: [],
    pre: 'const S = { leaves: [], frame: 0, windNow: 0 };',
    names: ['Q', 'text', 'TNOW', 'WW', 'top'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.top],
    give: 'rainLayerJS, leavesLayerJS, S',
    setup: P => { P.S.leaves = ST('script1').leaves.filter(l => !l.petal); },
    mainArgs: () => stepArgs('script1'),
    views: [[46, 0, 29, 100, 117, 0, 0.2], [32, 120, 162, 105, 130, 777, -0.9], [56, 500, 525, 110, 126, 12345, 1.3], [17.333333333333332, 0, 895, 60, 140, 4321, 0.6]],
    draw: (P, v) => { P.S.frame = v[5]; P.S.windNow = v[6]; P.rainLayerJS(v[0], v[1], v[2], v[3], v[4]); P.leavesLayerJS(v[0]); } },
  // (the squirrels and the beavers as script1 left them: the page's own placing (squirrelPlaces, beaversPlaced: each view from that state,
  // as arbor's drawnKeep from its own) and drawing, each tree home swaying by the view's clock and wind)
  critters: {
    helpers: [/const riverAt = x => [^\n]*\n/, /const landY = c => [^\n]*\n/, /  const sway = \(seed, k = 1\) => [^\n]*\n/, /  function squirrelPlaces\(c0, c1\) \{[\s\S]*?\n  \}\n/,
              /  function squirrelBody\(c, s, q, run, sit\) \{[\s\S]*?\n  \}\n/, /  function beaversPlaced\(c0, c1, s\) \{[\s\S]*?\n  \}\n/, /  function drawBeaver\(B, x, y, swimming\) \{[\s\S]*?\n  \}\n/],
    pre: 'let T = 0, NOW = 0; const performance = { now: () => NOW }; const S = { squirrels: [], beavers: [], rivers: [], frame: 0, windNow: 0 }; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;',
    names: ['Q', 'text', 'TNOW', 'WW', 'shape', 'surf0', 'at'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.shape, W.surf0, (c, r) => r * WW + c],
    give: 'squirrelsLayerJS, beaversLayerJS, squirrelPlaces, beaversPlaced, sway, S, setT: v => { T = v; }, setNow: v => { NOW = v; }',
    mainArgs: () => stepArgs('script1'),
    views: [[17.333333333333332, 0, 895, 1234.5, 0.2], [46, 425, 455, 99999, -0.8], [32, 300, 345, 4321, 1.3], [56, 55, 80, 777, 0.5]],
    draw: (P, v) => { const st = ST('script1'), SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8'));
      P.setT(v[0]); P.setNow(v[3]); P.S.windNow = v[4]; P.S.frame = st.frame; P.S.rivers = SJ.rivers.map((R, i) => ({ ...R, level: st.levels[i] }));
      const homes = st.homes.map(h => ({ graph: { pts: h.pts }, spOy: h.spOy, oy: h.oy, spH: h.spH, tree: h.tree >= 0 ? st.trees[h.tree] : undefined, lean: () => P.sway(h.swaySeed, h.swayK) }));
      P.S.squirrels = st.squirrels.map(q => ({ ...q, H: homes[q.home], scold: q.scold >= 0 ? q.scold : undefined }));
      P.S.beavers = st.beavers.map(e => ({ b: { ...e }, px: e.px, py: e.py || undefined }));
      P.squirrelsLayerJS(P.squirrelPlaces(v[1], v[2])); P.beaversLayerJS(P.beaversPlaced(v[1], v[2], v[0])); } },
  // (the wild bunnies and Clover as script1 left them: the page's own placing and drawing (drawBunnies, drawClover, drawRabbit); in some views
  // the second bunny put in a hop (hopT, how far), Clover nibbling, the gnome by her (her word over her), carrots in hand)
  rabbits: {
    helpers: [/const RABBIT_FUR = [^\n]*\n/, /const landY = c => [^\n]*\n/, /  const nearClover = [^\n]*\n/, /  function drawRabbit\(c, x, y, s, o\) \{[\s\S]*?\n  \}\n/,
              /  function drawBunnies\(c0, c1, now\) \{[\s\S]*?\n  \}\n/, /  function drawClover\(c0, c1, now\) \{[\s\S]*?\n  \}\n/],
    pre: 'let T = 0; const LINE = false; const S = { bunnies: [], mount: null, ride: { on: false }, g: null, carrots: 0 }; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;',
    names: ['Q', 'text', 'TNOW', 'WW', 'shape', 'surf0', 'at'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.shape, W.surf0, (c, r) => r * WW + c],
    give: 'drawBunnies, drawClover, RABBIT_FUR, S, setT: v => { T = v; }',
    mainArgs: () => stepArgs('script1'),
    views: [[17.333333333333332, 0, 895, -1, 0, 0, 0, -1], [46, 30, 90, 0.3, 30, 1, 0, -1], [56, 35, 55, 0.75, 0, 1, 2, -1], [32, 30, 60, 0.05, 5, 0, 0, -1], [64, 70, 82, 0.5, 0, 0, 0, -1],
            [46, 30, 60, -1, 0, 1, 1, 0.2857142857142857], [56, 35, 55, -1, 40, 0, 0, 0.8571428571428571]],
    draw: (P, v) => { const st = ST('script1'); P.setT(v[0]);
      P.S.bunnies = st.bunnies.map(r => ({ x: r[0], home: r[1], face: r[2], wait: r[3], nib: r[4], ear: r[5], flee: !!r[6], hop: r[7] ? { x0: r[8], x1: r[9], y0: r[10], y1: r[11], t: r[12], dur: r[13], h: r[14] } : null, id: r[15], fur: P.RABBIT_FUR[r[16]] }));
      if (v[3] >= 0) P.S.bunnies[1].hop = { x0: 76.5, x1: 77.6, y0: 120, y1: 120.5, t: v[3], dur: 22, h: 0.45 };
      const m = st.mount[0]; P.S.mount = { x: m[0], y: m[1], face: m[2], tame: !!m[3], nib: v[4], ear: m[5], wait: m[6], hop: v[7] >= 0 ? { way: [[m[0], m[1]], [m[0] + 1000, m[1]]], k: 0, t: v[7] } : null };
      P.S.g = v[5] ? { x: m[0] + 500, y: m[1] } : st.g; P.S.carrots = v[6];
      P.drawBunnies(v[1], v[2], 0); P.drawClover(v[1], v[2], 0); } },
  // (the villagers as script1 left them: the page's own drawing (villagersLayerJS, drawVillager, drawVillagerProfile, drawBusy), each one's look
  // by the page's own makeVillagers' look from the seed (7), its room's act by the page's ACT; in some views every villager put in a mode
  // ((id + k) mod 3: standing, walking, busy) and a stride (id * 7 + k), so every pose, act and thing in hand is drawn; the page's filter
  // (in view, not gone up from a flooded room) over script1's water
  // (the gnome riding Clover: the page's drawRider and riderLayerJS (drawRabbit and gnomeProfileJS under them) over level 1's world as
  // built, in each pose: sitting, going along, rising with the pack, falling with the diving kit and shoes, climbing dug earth, on a
  // tunnel's floor, swimming and under the water (a river at 227), under a low roof (95, 131), and between tiles (lerped); then the top
  // of the rider (HEADTOP, the gem finder's anchor) as a one-pixel mark. (Not here: a great tree's ladder's sway, ladderPush, as gnome)
  rider: {
    noregion: true,
    helpers: [/const RABBIT_FUR = [^\n]*\n/, /  function drawRabbit\(c, x, y, s, o\) \{[\s\S]*?\n  \}\n/, /  const HEROES = \{[\s\S]*?\n  \};\n/, /  const heroLook = who => [^\n]*\n/,
              /  const TAIL_BANDS = [^\n]*\n/, /  function catTail\(c, x0, y0, dir, wag\) \{[\s\S]*?\n  \}\n/, /  const tailWag = now => [^\n]*\n[^\n]*\n/, /  const KIT = \{ shoes: 1[^\n]*\n/,
              /  function gnomeProfileJS\(c, x, y, u, face[^\n]*\n[\s\S]*?\n  \}\n/, /  const floorAt = \(c, r\) => [^\n]*\n/, /  function drawRider\(g, now\) \{[\s\S]*?\n  \}\n/,
              /  function riderLayerJS\(r, gnome\) \{[\s\S]*?\n  \}\n/],
    pre: 'let T = 0; const LINE = false; const S = { hero: "dad", g: null, tail: null }; const HEADTOP = { x: 0, y: 0 }; const AIR = 0, F_PLAT = 2, F_BRIDGE = 4, F_HATCH = 5;' +
         ' const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208; const boulderAt = () => false; const ladderPush = () => 0;' +
         ' const riderLayer = (r, gnome) => riderLayerJS(r, gnome); const gnomeProfile = (...a) => gnomeProfileJS(...a);',
    names: ['Q', 'text', 'TNOW', 'WW', 'mat', 'fix', 'wat', 'at'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.mat, W.fix, W.wat, (c, r) => r * WW + c],
    give: 'drawRider, S, HEADTOP, setT: v => { T = v; }',
    views: [[46, 44500, 120000, 0, 0, -1, 1, 0, 0, 0, 0, 0, 0, 0], [46, 44500, 120000, 300, 0, 1, 1, 0, 0, 0, 0, 0, 0, 500], [56, 50000, 117200, 200, -300, 1, 0, 0, 0, 0, 0, 1, 0, 900],
            [32, 52300, 118900, -150, 250, -1, 0, 0, 0, 0, 1, 0, 1, 1300], [46, 44500, 118400, 0, -60, 1, 0, 1, 0, 0, 0, 1, 0, 2000], [46, 44500, 120000, 0, 0, -1, 1, 1, 0, 0, 0, 0, 0, 2500],
            [46, 227500, 127500, 120, 0, 1, 0, 0, 1, 0, 0, 0, 2, 3100], [40.96, 227500, 128500, -80, 30, -1, 0, 0, 0, 1, 1, 0, 0, 3700], [46, 95500, 132000, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 4200],
            [17.333333333333332, 50321.7, 119876.3, 250, 120, 1, 0, 0, 0, 0, 0, 0, 0, 4800]],
    draw: (P, v) => { const [s, x, y, vx, vy, face, ground, climb, swim, under, gear, pack, kit, now] = v; P.setT(s);
      const g = { x, y, vx, vy, face, ground: !!ground, climb: !!climb, swim: !!swim, under: !!under, gear: !!gear, kit, climbPack: !!pack }; P.S.g = g;
      P.drawRider(g, now); const ctx = P.ctx(); ctx.fillRect(P.HEADTOP.x, P.HEADTOP.y, 1, 1); } },
  // (the magic carpet flying: the page's carpetLayerJS and carpetTop (its picture made on a canvas of its own, copied in strips) against
  // carpetDraw; at rest (bobbing), slow, fast, a dash, both ways, rising and sinking, the wind's curls along it and rolling round its
  // trailing end (each view's ph and wisps as carpetRipple would leave them))
  carpet: {
    noregion: true,
    helpers: [/  const CARPET = \{ fast: 233[^\n]*\n/, /  const carpetBob = now => [^\n]*\n/, /  const CARPET_FILL = [^\n]*\n/, /  let carpetArt = null;\n/, /  function carpetTop\(s\) \{[\s\S]*?\n  \}\n/,
              /  function carpetLayerJS\(g, now, s\) \{[\s\S]*?\n  \}\n/],
    pre: 'const LINE = false; const S = { carpet: null }; const dropCanvas = () => {};',
    names: ['newCanvas'], args: () => [newCanvas],
    give: 'carpetLayerJS, S',
    views: [[46, 14922, 118650, 0, 0, 1, 0.12, [], 0], [46, 20000, 112650, 233, 0, 1, 3.7, [[-0.3, -1], [0.0667, 1], [0.4333, -1], [0.8, 1], [1.1667, -1], [1.3, 1]], 1200], [56, 30000, 110000, -699, 0, -1, 11.25, [[0.2, 1], [0.9, -1], [0.97, 1], [1.2, -1], [-0.1, 1], [0.5, -1]], 2500], [32, 40000, 105000, 233, -150, 1, 7.9, [[0.96, 1], [1.0, -1], [1.1, 1], [1.34, -1], [0.0, 1], [0.6, -1]], 3700], [17.333333333333332, 50321.7, 119876.3, -47, 38, -1, 0.5, [[0.3, 1], [0.6, -1], [0.9, 1], [1.2, -1], [-0.2, 1], [0.1, -1]], 4800], [40.96, 60000, 100000, 141, -114, 1, 22.0, [[0.99, -1], [1.25, 1], [0.4, -1], [0.7, 1], [1.05, -1], [-0.25, 1]], 6100], [64, 70000, 100000, -233, 150, -1, 5.0, [[1.0, 1], [1.2, -1], [0.5, 1], [0.96, -1], [1.3, 1], [0.0, -1]], 7300]],
    draw: (P, v) => { const [s, x, y, vx, vy, face, ph, wisps, now] = v;
      P.S.carpet = { have: true, on: true, vx, vy, face, ph, wisps: wisps.length ? wisps.map(([u, side]) => ({ u, side })) : null };
      P.carpetLayerJS({ x, y }, now, s); } },
  villagers: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const mixHex = [^\n]*\n[^\n]*\n/, /  const ACT = \{[^\n]*\n/, /  const villagerAway = [^\n]*\n/,
              /  function drawVillager\(v, s, now, c0 = ctx, busy = false\) \{[\s\S]*?\n  \}\n/, /  function drawVillagerProfile\(v, s, now, c0 = ctx\) \{[\s\S]*?\n  \}\n/,
              /  function drawBusy\(v, s, now, c0 = ctx\) \{[\s\S]*?\n  \}\n/],
    pre: 'const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208, at = (c, r) => r * 896 + c;',
    names: ['Q', 'text', 'TNOW', 'wat'], args: () => [new URLSearchParams(''), async () => '', () => 0, new Float32Array(new Uint8Array(fs.readFileSync(new URL('ref/script-script1/wat.bin', import.meta.url))).buffer)],
    give: 'villagersLayerJS, villagerAway, ACT, LOOK',
    code: () => 'const LOOK = (k, kind) => { const r = seededR(7 * 17 + 3), q = j => r(k * 31 + j); return ' + grab(/\{ cap: kind === 1 \? V_WIFE[\s\S]*?cheeks: q\(15\) < 0\.6 \}/) + '; };\n' + grab(/  const V_CAPS = [^\n]*\n/) + grab(/  const V_BEARD = [^\n]*\n/) + grab(/  const V_TUNIC = [^\n]*\n/),
    mainArgs: () => stepArgs('script1'),
    views: [[17.333333333333332, 0, 895, 0, 207, 1234.5, -1], [46, 100, 160, 100, 140, 99999, 0], [32, 0, 895, 0, 207, 4321, 1], [56, 0, 895, 0, 207, 777, 2], [40, 0, 895, 0, 207, 52000, 5]],
    draw: (P, v) => { const st = ST('script1'), SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); const MODE = ['stand', 'walk', 'busy'];
      const rooms = []; for (const R of SJ.rooms) { const n = R.w >= 6 ? 2 : 1; for (let j = 0; j < n; j++) rooms.push(R); }
      const vs = st.villagers.map((a, i) => { const [id, kind, where, rank, count, x, y, face, mode, timer, to, step] = a, room = rooms[i];
        const k = v[6], m = k < 0 ? mode : (id + k) % 3;
        return { id, kind, where, x, y, face, mode: MODE[m], step: k < 0 ? step : id * 7 + k, room, act: room ? P.ACT[room.kind] || 'sweep' : null, look: P.LOOK(id, kind) }; });
      P.villagersLayerJS(vs.filter(q => q.x > v[1] - 2 && q.x < v[2] + 2 && q.y > v[3] - 2 && q.y < v[4] + 3 && !P.villagerAway(q)), v[0], v[5]); } },
  // (the wild things as script1 left them: the page's own region (wildLayerJS, birdsLayerJS) with drawFrog, drawBug, birdBody and drawBird;
  // the frogs' croaks, tongues and leaps, the insects' colours and the songbirds' hops and flights from the dump's wildMore; in some views
  // each put in a pose by its place in its list (i) and k, as arbor's check term does; each view with its own wind)
  wild: {
    helpers: [/const mixHex = [^\n]*\n[^\n]*\n/, /  const waterY = [^\n]*\n/, /  function drawFrog\(f, s, now\) \{[\s\S]*?\n  \}\n/, /  const BFLY = [^\n]*\n/, /  function drawBug\(b, s, now\) \{[\s\S]*?\n  \}\n/,
              /  const BIRD = \{[\s\S]*?\n  \};\n/, /  function birdBody\(c, u, K, flap, perched, now, id\) \{[\s\S]*?\n  \}\n/, /  function drawBird\(b, s, now\) \{[\s\S]*?\n  \}\n/],
    pre: 'const S = { frogs: [], bugs: [], birds: [], frame: 0, windNow: 0 };',
    names: ['Q', 'text', 'TNOW'], args: () => [new URLSearchParams(''), async () => '', () => 0],
    give: 'wildLayerJS, drawFrog, S',
    mainArgs: () => stepArgs('script1'),
    views: [[17.333333333333332, 0, 895, 0, 207, 1234.5, -1, 0.2], [46, 0, 895, 0, 207, 99999, 0, -0.8], [32, 0, 895, 0, 207, 4321, 1, 1.3], [56, 0, 895, 0, 207, 777, 2, 0],
            [40, 0, 895, 0, 207, 52000, 3, 0.6], [46, 300, 340, 90, 130, 8000, 4, -0.3]],
    draw: (P, v) => { const st = ST('script1'), SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')), W2 = st.wild, M = st.wildMore, k = v[6];
      const rivers = SJ.rivers.map((R, i) => ({ ...R, level: st.levels[i] }));
      P.S.frame = st.frame; P.S.windNow = v[7];
      P.S.frogs = W2.frogs.map((a, i) => { const [ri, x, y, mode, face] = a, m = M.frogs[i];
        const f = { R: rivers[ri], x, y, mode: ['sit', 'jump', 'swim'][mode], face, croak: m[0], tongue: m[1], tx: m[2], ty: m[3], jump: m[4] ? { x0: m[5], y0: m[6], x1: m[7], y1: m[8], t: m[9], dur: m[10], h: m[11], into: m[12] } : undefined };
        if (k >= 0) { const md = (i + k) % 3; if (md === 1) { f.mode = 'jump'; f.jump = { x0: x, y0: y, x1: x + 2, y1: y - 1, t: ((i + k) % 5) * 0.3, dur: 28, h: 0.75, into: 0 }; }
          else if (md === 2) { f.croak = st.frame - (i * 7 + k * 5) % 50; f.tongue = st.frame - (i * 3 + k) % 15; f.tx = x + 0.8; f.ty = y - 0.6; }
          else if (k % 2 === 1) f.mode = 'swim'; }
        return f; });
      P.S.bugs = W2.bugs.map((a, i) => { const [kind, x, y, vx, vy, tx, ty, wait, rest, land, face, gone, id] = a;
        const b = { kind: ['dragon', 'bee', 'fly'][kind], x, y, rest, face, gone, id, col: M.bugs[i] };
        if (k >= 0) { b.rest = (i + k) % 2; if ((i + k) % 3 === 0) b.face = -1; } return b; });
      const songs = W2.songs.map((a, i) => { const [kind, x, y, mode, face, wait, peck, home, perch, id] = a, m = M.songs[i];
        const b = { kind: ['sparrow', 'robin', 'jay'][kind], x, y, mode: ['ground', 'perch', 'fly'][mode], face, peck, id, hop: m[0] ? { t: m[1] } : null, fly: { y0: m[2], y1: m[3] } };
        if (k >= 0) { const md = (i + k) % 4; if (md === 1) { b.mode = 'fly'; b.fly = { y0: y, y1: y + ((i % 5) - 2) * 2 }; } else if (md === 2) b.hop = { t: ((i + k) % 7) / 7 }; else if (md === 3) b.peck = 5; }
        return b; });
      const hawks = W2.hawks.map((a, i) => { const [x, y, cx, an, r, face, wait, mode, id] = a; const b = { kind: 'hawk', x, y, face, mode: ['soar', 'fly', 'rest'][mode], id, fly: { y0: 0, y1: 0 } };
        if (k >= 0) { b.mode = ['soar', 'fly', 'rest'][(i + k) % 3]; b.fly = { y0: y, y1: y + 3 }; } return b; });
      const swims = W2.swims.map((a, i) => { const [ri, swan, x, tx, face, dab, wait, hen, id] = a; const b = { kind: swan ? 'swan' : 'duck', R: rivers[ri], x, face, dab, hen: !!hen, id };
        if (k >= 0) b.dab = (i + k) % 2 === 1 ? 5 : 0; return b; });
      P.S.birds = [...songs, ...hawks, ...swims];
      P.wildLayerJS(v[0], v[5], v[1], v[2], v[3], v[4]);
      const [s, c0, c1, now] = [v[0], v[1], v[2], v[5]], drawFrog = P.drawFrog;
      if (P.S.frogs) for (const f of P.S.frogs) if (f.mode === "swim" && f.x > c0 - 1 && f.x < c1 + 1) drawFrog(f, s, now); } },
  // (the rivers' plants under the water, then the lilies over it: the page's own region (plantsLayerJS, liliesLayerJS) with drawRiverUnder,
  // drawRiverOver, lotus, taper, bedOf, waterY and sway; the rivers as script1 left them (their levels, their plants from the dump), the bed
  // found in script1's ground; each view with its own clock (sway reads performance.now: the view's) and wind)
  plants: {
    helpers: [/const poly = \(c, pts, fill\) => [^\n]*\n/, /  function taper\(c, p0, p1, p2, w0, w1, fill\) \{[\s\S]*?\n  \}\n/, /  const sway = \(seed, k = 1\) => [^\n]*\n/,
              /  const waterY = [^\n]*\n/, /  const bedOf = [^\n]*\n[^\n]*\n/, /  function drawRiverUnder\(R, s, now\) \{[\s\S]*?\n  \}\n/, /  function drawRiverOver\(R, s, now\) \{[\s\S]*?\n  \}\n/,
              /  function lotus\(c, x, y, z, lean, bud, seed, now\) \{[\s\S]*?\n  \}\n/],
    pre: 'let NOW = 0; const performance = { now: () => NOW }; const S = { windNow: 0, rivers: [] }; const AIR = 0, WW = 896, WH = 208; const at = (c, r) => r * 896 + c;',
    names: ['Q', 'text', 'TNOW', 'mat', 'shape'], args: () => { const sb = k => new Uint8Array(fs.readFileSync(new URL(`ref/script-script1/${k}.bin`, import.meta.url))); return [new URLSearchParams(''), async () => '', () => 0, sb('mat'), sb('shape')]; },
    give: 'plantsLayerJS, liliesLayerJS, S, set: now => { NOW = now; }',
    mainArgs: () => stepArgs('script1'),
    views: [[17.333333333333332, 0, 895, 1234.5, 0.2], [46, 225, 250, 99999, -0.8], [32, 410, 450, 4321, 1.3], [56, 600, 620, 777, 0], [64, 805, 818, 52000, 0.6], [40, 0, 895, 8000, -1.4]],
    draw: (P, v) => { const st = ST('script1'), SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')), KIND = ['reed', 'tape', 'pondweed', 'milfoil', 'lily'];
      P.S.windNow = v[4]; P.set(v[3]);
      P.S.rivers = SJ.rivers.map((R, i) => ({ ...R, level: st.levels[i], plants: st.plants[i].map(a => { const [kind, k, x, n, cat, hgt, seed, lotus, lx, ...q] = a, pads = [];
        for (let j = 0; j < q.length; j += 4) pads.push({ x: q[j], rx: q[j + 1], notch: q[j + 2], seed: q[j + 3] });
        return { kind: KIND[kind], k, x, n, cat: !!cat, hgt, seed, pads, lotus: lotus === 1 ? 'bloom' : lotus === 2 ? 'bud' : null, lx }; }) }));
      P.plantsLayerJS(v[0], v[1], v[2], v[3]); P.liliesLayerJS(v[0], v[1], v[2], v[3]); } },
  // (the felled trees and the piles of logs: the frame's own loop over S.fallen (drawFallen, paintFallen, the page's picture of each) and the
  // page's pilesLayerJS (drawPile); S.fallen and S.piles made by the page's own fellView from the trees (fallenOf, cutPiece); script1's trees,
  // none felled, so each view puts some down by their place and k, as arbor's check term does)
  fallen: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const poly = \(c, pts, fill\) => [^\n]*\n/, /const mixHex = [^\n]*\n[^\n]*\n/, /const cubicAt = [^\n]*\n/, /const cubicTan = [^\n]*\n/,
              /function growLimbs\([\s\S]*?\n  \}\n/, /function leafyFrame\([\s\S]*?\n  \}\n/, /function drawLimbs\([\s\S]*?\n  \}\n/, /const PADS = \[\.\.\.Array\(8\)\][\s\S]*?\n  \}\);\n/,
              /function pad\(c, j, x, y, sx, sy, color\) \{[\s\S]*?\n  \}\n/, /const TREE_LOOK = [^\n]*\n[^\n]*\n/, /  function subCubic\(P, f\) [^\n]*\n/, /  function fallenOf\(t\) \{[\s\S]*?\n  \}\n/,
              /  function cutPiece\(fl\) [^\n]*\n/, /  const fallenLRU = [^\n]*\n/, /  function drawFallen\(fl, s\) \{[\s\S]*?\n  \}\n/, /  function paintFallen\(ctx, fl, s\) \{[\s\S]*?\n  \}\n/,
              /  function drawPile\(p, x, y\) \{[\s\S]*?\n  \}\n/, /  const lying = [^\n]*\n/, /  function fellView\(\) \{[\s\S]*?\n  \}\n/, /const landY = c => [^\n]*\n/],
    pre: 'let T = 0, LINE = false; const IOS = false; const S = { trees: [], fallen: [], piles: [], frame: 0 }; const dropCanvas = () => {}; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;',
    noregion: true,
    code: () => region('props').match(/  function pilesLayerJS\(s, c0, c1\) \{[\s\S]*?\n  \}\n/)[0]
      + 'function fallenJS(s, c0, c1) { T = s; for (const fl of S.fallen) if (fl.x >= c0 - 16 && fl.x <= c1 + 16 && S.frame - fl.t.fallAt >= 50) drawFallen(fl, s); pilesLayerJS(s, c0, c1); }',
    names: ['WW', 'shape', 'surf0', 'at', 'newCanvas'], args: () => [WW, W.shape, W.surf0, (c, r) => r * WW + c, newCanvas],
    give: 'fallenJS, fellView, S',
    mainArgs: () => stepArgs('script1'),
    views: [[17.333333333333332, 0, 895, -1], [17.333333333333332, 0, 895, 0], [46, 0, 60, 1], [32, 200, 300, 2], [56, 400, 480, 3], [24, 600, 895, 5], [17.333333333333332, 0, 895, 6]],
    draw: (P, v) => { const st = ST('script1'), SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')), k = v[3];
      P.S.frame = st.frame;
      P.S.trees = SJ.trees.map((t, i) => { const d = { ...t, ...st.trees[i] };
        if (k >= 0) { const md = (i + k) % 4;
          if (md === 0) Object.assign(d, { alive: false, fallAt: i % 5 === 0 ? st.frame - 40 : st.frame - 60 - i, fallDir: i % 3 === 0 ? 0 : i % 2 === 0 ? 1 : -1, cut: k === 6 ? d.pieces - 1 - i % 2 : (i * 3 + k) % d.pieces, logs: (i + k) % 7, logsMax: 6 + i % 5, pileSeed: i * 13 });
          else if (md === 1) Object.assign(d, { logs: 3, logsMax: 4, pileSeed: i }); }
        return d; });
      P.fellView(); P.fallenJS(v[0], v[1], v[2]); } },
  // (the boulders and the hearts: the page's own bouldersLayerJS (from its bits region; its x ** 6 as Math.pow, which ** is in V8, given
  // fdlibm's); script1's boulders, the level's hearts; in some views each boulder wobbling or slipping, some hearts taken, by their place
  // and k, as arbor's check term does)
  boulders: {
    helpers: [],
    pre: 'const LINE = false; const S = { boulders: [], heartItems: [] };',
    noregion: true,
    code: () => region('bits').match(/  function bouldersLayerJS\([\s\S]*?\n  \}\n/)[0].replace('Math.max(0, Math.sin(now / 160 + hh.x)) ** 6', 'Math.pow(Math.max(0, Math.sin(now / 160 + hh.x)), 6)'),
    names: [], args: () => [],
    give: 'bouldersLayerJS, S',
    mainArgs: () => stepArgs('script1'),
    views: [[17.333333333333332, 0, 895, 0, 207, 1234.5, -1], [46, 0, 895, 0, 207, 99999, 0], [32, 120, 200, 110, 160, 4321, 1], [56, 40, 90, 50, 100, 777, 2], [24, 500, 895, 100, 207, 52000, 3]],
    draw: (P, v) => { const st = ST('script1'), SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')), k = v[6];
      P.S.boulders = st.boulders.map((b, i) => k < 0 ? { ...b } : { ...b, wob: (i + k) % 3 === 0 ? 5 : b.wob, oy: ((i + k) % 4) * 0.1 });
      P.S.heartItems = SJ.heartItems.map((h, i) => k < 0 ? { ...h } : { ...h, taken: (i + k) % 4 === 0 });
      P.bouldersLayerJS(v[0], v[1], v[2], v[3], v[4], v[5]); } },
  // (the caverns: the page's own region (cavesLayerJS) with stalactite, stalagmite, caveShrooms, drawBat, drawCaveFish and caveLife;
  // script1's ground and water; CAVE the caverns' cells; the life of each cavern near the view made by caveLife, the page's cavesStep
  // filter, without its step (the bats and fish moved by the page's own dice), in some views posed by place and k as arbor's check term
  // does; the lights the caverns make (CAVEFX.lights) compared too, arbor's second list for each view)
  caves: {
    helpers: [/  const CAVEFX = [^\n]*\n/, /  const caveHash = [^\n]*\n/, /  const rockAt = [^\n]*\n/, /  function stalactite\([\s\S]*?\n  \}\n/, /  function stalagmite\([\s\S]*?\n  \}\n/,
              /  const SHROOM_GLOW = [^\n]*\n/, /  function caveShrooms\([\s\S]*?\n  \}\n/, /  function caveLife\(C\) \{[\s\S]*?\n  \}\n/, /  function drawBat\([\s\S]*?\n  \}\n/, /  function drawCaveFish\([\s\S]*?\n  \}\n/],
    pre: 'const WW = 896, WH = 208, NN = WW * WH, AIR = 0, SOIL = 1, GRANITE = 7, B_CAVE = 5; const at = (c, r) => r * WW + c; const inside = (c, r) => c >= 0 && c < WW && r >= 0 && r < WH;',
    names: ['Q', 'text', 'TNOW', 'mat', 'bg', 'wat', 'CAVE'], args: () => { const sb = (k, T = Uint8Array) => new T(new Uint8Array(fs.readFileSync(new URL(`ref/script-script1/${k}.bin`, import.meta.url))).buffer);
      const CAVE = new Uint8Array(WW * WH); for (const C of JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).caves) for (const i of C.cells) CAVE[i] = 1;
      return [new URLSearchParams(''), async () => '', () => 0, sb('mat'), sb('bg'), sb('wat', Float32Array), CAVE]; },
    give: 'cavesLayerJS, caveLife, CAVEFX',
    mainArgs: () => stepArgs('script1'),
    pairs: P => P.CAVEFX.lights.flatMap(l => [l.x, l.y, l.r]),
    views: [[17.333333333333332, 0, 895, 0, 207, 1234.5, -1], [46, 0, 895, 0, 207, 99999, 0], [32, 100, 300, 120, 207, 4321, 1], [56, 400, 700, 120, 207, 777, 2], [24, 0, 895, 100, 207, 52000, 3]],
    draw: (P, v) => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')), [s, c0, c1, r0, r1, now, k] = v;
      const lives = SJ.caves.filter(C => !(C.x + C.w + 12 < c0 - 4 || C.x - 12 > c1 + 4 || C.y + C.h + 6 < r0 - 4 || C.y - 3 > r1 + 4)).map(C => { const L = P.caveLife({ ...C });
        if (k >= 0) { L.bats.forEach((b, i) => { const md = (i + k) % 3; Object.assign(b, { mode: ['hang', 'fly', 'home'][md], x: b.hx + md * 0.7, y: b.hy + md * 0.4, vx: (i + k) % 2 === 0 ? -1.5 : 1.5, ph: i * 0.9 }); });
          L.fish.forEach((f, i) => { if ((i + k) % 2 === 0) f.vx = -f.vx; }); }
        return L; });
      P.cavesLayerJS(s, c0, c1, r0, r1, now, lives); } },
  // (the caverns' life stepped: the page's own cavesStep and cavesStepJS, its roll given the slice's dice in order (seededR 1013, from 0:
  // the page's own are Math.random), the gnome put by a cavern; n frames of a 60th of a second, then drawn by the page's cavesLayerJS)
  caveSteps: {
    helpers: [/const seededR = seed => [^\n]*\n/, /  const CAVEFX = [^\n]*\n/, /  const caveHash = [^\n]*\n/, /  const rockAt = [^\n]*\n/, /  function stalactite\([\s\S]*?\n  \}\n/, /  function stalagmite\([\s\S]*?\n  \}\n/,
              /  const SHROOM_GLOW = [^\n]*\n/, /  function caveShrooms\([\s\S]*?\n  \}\n/, /  function caveLife\(C\) \{[\s\S]*?\n  \}\n/, /  function drawBat\([\s\S]*?\n  \}\n/, /  function drawCaveFish\([\s\S]*?\n  \}\n/],
    region: 'caves',
    pre: 'const WW = 896, WH = 208, NN = WW * WH, AIR = 0, SOIL = 1, GRANITE = 7, B_CAVE = 5; const at = (c, r) => r * WW + c; const inside = (c, r) => c >= 0 && c < WW && r >= 0 && r < WH;'
       + ' const S = { g: null, caves: [], frame: 0 }; const DICE = { k: 0 }; const CDICE = { buf: [], cur: [0], from: 0 }; const diceRefill = () => {}; const CSH = { mode: "js" };',
    extra: /  function cavesStep\(c0, c1, r0, r1, now, mode = CSH\.mode\) \{[\s\S]*?\n  \}\n  function cavesStepJS\([\s\S]*?\n  \}\n/,
    names: ['Q', 'text', 'TNOW', 'mat', 'bg', 'wat', 'CAVE'], args: () => { const sb = (k, T = Uint8Array) => new T(new Uint8Array(fs.readFileSync(new URL(`ref/script-script1/${k}.bin`, import.meta.url))).buffer);
      const CAVE = new Uint8Array(WW * WH); for (const C of JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).caves) for (const i of C.cells) CAVE[i] = 1;
      return [new URLSearchParams(''), async () => '', () => 0, sb('mat'), sb('bg'), sb('wat', Float32Array), CAVE]; },
    give: 'cavesLayerJS, cavesStep, CAVEFX, S, DICE',
    mainArgs: () => stepArgs('script1'),
    views: [[46, 770, 810, 135, 160, 30, 789.5, 149.5], [32, 760, 830, 130, 165, 200, 789.5, 149.5], [40, 265, 305, 125, 150, 400, 283.5, 138.5], [40, 5, 45, 150, 185, 300, 26.5, 161.5], [24, 600, 700, 130, 200, 120, 100.5, 120.5], [40, 265, 305, 125, 150, 1200, 283.5, 138.5]],
    draw: (P, v) => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')), [s, c0, c1, r0, r1, n, gx, gy] = v;
      P.S.caves = SJ.caves.map(C => ({ ...C })); P.S.g = { x: Math.floor(gx * 1000), y: Math.floor(gy * 1000) }; P.DICE.k = 0; P.CAVEFX.at = 0;
      let lives = []; for (let j = 0; j < n; j++) { const now = 1000 + j * 16; P.CAVEFX.at = j === 0 ? now : now - 1000 / 60; lives = P.cavesStep(c0, c1, r0, r1, now); }
      if (process.env.OPS) console.log('  bats', JSON.stringify(lives.flatMap(L => L.bats.map(b => b.mode[0]))).replace(/"/g, ''));
      P.cavesLayerJS(s, c0, c1, r0, r1, 1000 + (n - 1) * 16, lives); } },
  // (the flights of birds up in the sky: the page's own skyBirds and skyBirdsLayer (birdBody, BIRD), its Math.random given the slice's
  // dice in order (seededR 1013, from each view's d0); level 1's land; the camera up in the sky; n frames, only the last recorded)
  flocks: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const mixHex = [^\n]*\n[^\n]*\n/, /  const BIRD = \{[\s\S]*?\n  \};\n/, /  function birdBody\(c, u, K, flap, perched, now, id\) \{[\s\S]*?\n  \}\n/,
              /  function skyBirdsLayerJS\([^\n]*\n[^\n]*\n/, /  function skyBirdsLayer\([\s\S]*?\n  \}\n/],
    pre: 'const WW = 896; const S = { windNow: 0 }; const SKYC = { flock: null, flockAt: 0, at: 0 }; const BDH = { mode: "js" }; const DICE = { k: 0 };',
    noregion: true,
    code: () => grab(/  function skyBirds\(now, s, W, Hh, camX, camY\) \{[\s\S]*?\n  \}\n/).replace(/Math\.random\(\)/g, 'seededR(1013)(DICE.k++ % 1000000)'),
    names: ['surf0'], args: () => [W.surf0],
    give: 'skyBirds, S, SKYC, DICE',
    mainArgs: () => stepArgs('script1'),
    views: [[46, 100, 60, 1, 0, 0.2], [46, 100, 60, 120, 0, 0.2], [32, 400, 40, 300, 7, -0.9], [40, 600, 50, 500, 3, 1.1], [46, 200, 55, 1700, 11, 0], [24, 700, 30, 2000, 2, 0.5]],
    draw: (P, v) => { const [s, cx, cy, n, d0, wind] = v, camX = Math.round(cx * s) / s, camY = Math.round(cy * s) / s, real = P.ctx();
      P.S.windNow = wind; P.SKYC.flock = null; P.SKYC.flockAt = 0; P.DICE.k = d0;
      for (let j = 0; j < n; j++) { const now = 1000 + j * 16; P.SKYC.at = j === 0 ? now : now - 1000 / 60; P.setCtx(j + 1 < n ? recorder().g : real); P.skyBirds(now, s, 1280, 720, camX, camY); }
      if (process.env.OPS) console.log('  flock', P.SKYC.flock ? P.SKYC.flock.kind + ' x ' + P.SKYC.flock.x.toFixed(2) : 'none, next at ' + P.SKYC.flockAt.toFixed(0)); } },
  // (the pebbles as script1 leaves them after n steps (the page's own, from its dump), drawn behind the gnome then before it; flip: each turned)
  pebbles: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const mixHex = [^\n]*\n[^\n]*\n/, /  const STONE_COLS = [^\n]*\n/, /  const stoneShape = [^\n]*\n/, /  function stonePath\([^\n]*\n/,
              /  function drawStone\(c, x, y, rad, v, set, dim\) \{[\s\S]*?\n  \}\n/, /  function drawPebbles\(front, c0, c1, r0, r1\) \{[\s\S]*?\n  \}\n/],
    pre: 'let T = 0; const S = { pebbles: [] };',
    noregion: true,
    names: [], args: () => [],
    give: 'drawPebbles, S, setT: v => { T = v; }',
    mainArgs: () => stepArgs('script1'),
    views: [[46, 0, 40, 110, 135, 467, 0], [32, 5, 30, 115, 130, 475, 0], [56, 10, 25, 118, 128, 480, 1], [17.333333333333332, 0, 895, 0, 207, 520, 0], [46, 0, 40, 110, 135, 800, 1], [46, 20, 60, 110, 135, 800, 0]],
    draw: (P, v) => { const [s, c0, c1, r0, r1, n, flip] = v; P.setT(s);
      P.S.pebbles = ST('script1').pebbleSteps[n - 1].map(([x, y, vy, vx, rad, pv, front, rest, floor]) => ({ x, y, vy, vx, rad, v: pv, front: flip ? !front : !!front, rest: !!rest, floor }));
      P.drawPebbles(false, c0, c1, r0, r1); P.drawPebbles(true, c0, c1, r0, r1); } },
  // (the pointers at the screen's edge to the things still to be found: the page's own edgePointer, over level 1's items, every k-th taken)
  edges: {
    helpers: [/const ITEM = \{[\s\S]*?\n  \};\n/],
    pre: '',
    noregion: true,
    code: () => { const a = app.indexOf('    const edgePointer = (tx, ty, icon, ring, fill) =>'), b = app.indexOf('    if (!LINE && S.vortex) edgePointer(', a);
      return 'function edgesJS(items, s, camX, camY, VW, VH, now, gx, gy) { const S = { items, g: { x: gx * 1000, y: gy * 1000 } }, LINE = false;\n' + app.slice(a, b) + '    ctx.textAlign = "left"; ctx.textBaseline = "alphabetic";\n}'; },
    names: [], args: () => [],
    give: 'edgesJS',
    setup: P => { P.items = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).items; },
    views: [[46, 0, 110, 0, 12.5, 119, 0], [32, 300, 60, 12345.6, 315.25, 70.5, 3], [17.333333333333332, 500, 100, 777.7, 530, 120, 0], [56, 700.5, 150.25, 98765.4, 712.123, 158.9, 2], [46, 868.17, 0, 4321, 880, 5, 0]],
    draw: (P, v) => { const [s, cx, cy, now, gx, gy, k] = v; P.edgesJS(P.items.map((it, i) => ({ ...it, taken: k > 0 && i % k === 0 })), s, cx, cy, 1280 / s, 720 / s, now, gx, gy); } },
  // (the gem finder: the page's gemAim, its glow and the finder over the gnome's head, and the pointers with the aimed gem's; the finder had
  // or not, its aim looked for at frame 100 from one place, then from another some frames on, the gem first aimed at dug out or not)
  finder: {
    helpers: [/const ITEM = \{[\s\S]*?\n  \};\n/],
    pre: '',
    noregion: true,
    code: () => { const a0 = app.indexOf('  const GEMAIM = { i: -1, at: -1e9 }'), b0 = app.indexOf('  // ---- picking things up', a0);
      const a1 = app.indexOf('    { const gi = !LINE && g ? gemAim() : -1;'), b1 = app.indexOf('    if (!LINE && ((S.rainbows', a1);
      const a2 = app.indexOf('    const edgePointer = (tx, ty, icon, ring, fill) =>'), b2 = app.indexOf('    ctx.textAlign = "left"; ctx.textBaseline = "alphabetic";', a2);
      return 'function finderJS(items, gem, s, camX, camY, now, ax, ay, bx, by, df, rm) { const WW = 896, NN = 896 * 208, VW = 1280 / s, VH = 720 / s, LINE = false;\n'
        + '  const S = { items, g: { x: ax * 1000, y: ay * 1000 }, frame: 100 };\n' + app.slice(a0, b0)
        + '  gemAim(); if (rm && GEMAIM.i >= 0) gem[GEMAIM.i] = 0;\n'
        + '  S.frame = 100 + df; S.g = { x: bx * 1000, y: by * 1000 }; const g = S.g, gx = bx; HEADTOP.x = gx; HEADTOP.y = g.y / 1000 - 1.31;\n'
        + app.slice(a1, b1) + app.slice(a2, b2) + '    ctx.textAlign = "left"; ctx.textBaseline = "alphabetic";\n}'; },
    names: [], args: () => [],
    give: 'finderJS',
    setup: P => { P.items = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).items; },
    views: [[46, 0, 110, 1000, 12.5, 119, 12.5, 119, 0, 0, 1], [46, 0, 110, 2000, 12.5, 119, 60, 119, 10, 0, 1], [46, 0, 110, 2500, 12.5, 119, 60, 119, 30, 0, 1],
      [32, 300, 60, 12345.6, 315.25, 70.5, 315.25, 70.5, 5, 1, 1], [56, 700.5, 150.25, 98765.4, 712.123, 158.9, 712.123, 158.9, 0, 0, 0],
      [17.333333333333332, 500, 100, 777.7, 530, 120, 531.5, 121.25, -5, 0, 1], [46, 300, 60, 500, 12.5, 119, 12.5, 119, 0, 0, 1]],
    draw: (P, v) => { const [s, cx, cy, now, ax, ay, bx, by, df, rm, taken] = v;
      P.finderJS(P.items.map(it => ({ ...it, taken: it.kind === 'finder' ? !!taken : it.taken })), W.gem.slice(), s, cx, cy, now, ax, ay, bx, by, df, rm); } },
  // (the bits flying: the page's bitsLayerJS over k bits, dirt of each kind of ground (its colour as the page writes it from the ground's
  // number) and dust, spread about a place)
  bits: {
    helpers: [],
    pre: 'const S = { parts: [] };',
    noregion: true,
    code: () => grab(/  function bitsLayerJS\(s\) \{[\s\S]*?\n  \}\n/),
    names: [], args: () => [],
    give: 'bitsLayerJS, S',
    views: [[46, 12.5, 119, 12], [32, 315.25, 70.5, 3], [17.333333333333332, 530, 120, 20], [56, 700.123, 150.9, 0]],
    draw: (P, v) => { const [s, x0, y0, k] = v, COL = [8014372, 10510154, 12755819, 13141850, 5988198, 13617848, 9078152, 10260352, 9133611];
      P.S.parts = Array.from({ length: k }, (_, i) => ({ x: x0 + i * 0.137 - 1, y: y0 + Math.sin(i) * 0.8, vx: 0, vy: 0, life: 10,
        col: i % 10 === 9 ? '#c8b48a' : '#' + COL[i % 9].toString(16).padStart(6, '0') }));
      P.bitsLayerJS(s); } },
  // (what a villager says: the page's own drawTalk, its words wrapped as the check's canvas measures them; no speech here, so no listen button)
  talk: {
    helpers: [],
    pre: 'const S = { talk: null }; const SPEECH = null; const LINE = false; const spoken = t => t;',
    noregion: true,
    code: () => grab(/  function drawTalk\(s\) \{[\s\S]*?\n  \}\n/),
    names: [], args: () => [],
    give: 'drawTalk, S',
    views: [[46, 20.5, 119, 1, 'Old Bramble', 'Good morning! The soil is soft today.'], [46, 20.5, 119, 0.8, '', '🙂'],
      [32, 300.25, 70.5, 0.9, 'Hazel', 'Have you seen the river? 🌊 It runs all the way to the east, past the beavers\' dam and the old willow, where the frogs sing at night.'],
      [17.333333333333332, 530, 120, 1.1, 'Tumbleweed the Younger', 'Supercalifragilisticexpialidociously-long-word and then some more words to wrap'],
      [56, 700.123, 150.9, 0.75, 'Pip', '💎💎 gems! ❤️']],
    draw: (P, v) => { const [s, x, y, size, name, line] = v; P.S.talk = { v: { x, y, look: { size } }, name, line }; P.drawTalk(s); } },
  // (the words floating up: the page's own loop over its words, a few words, each from when it came)
  words: {
    helpers: [],
    pre: '',
    noregion: true,
    code: () => { const a = app.indexOf('    ctx.textAlign = "center"; ctx.font = `bold ${Math.round(0.55 * s)}px sans-serif`;'), b = app.indexOf('    ctx.restore();', a);
      return 'function wordsJS(words, s, now) {\n' + app.slice(a, b) + '}'; },
    names: [], args: () => [],
    give: 'wordsJS',
    views: [[46, 1000], [32, 1600], [56, 2250.5], [17.333333333333332, 2900], [46, 5000]],
    draw: (P, v) => P.wordsJS([{ t: '💎', x: 20.5, y: 120.3, at: 1000 }, { t: '😵 out of breath', x: 18.25, y: 117.4, at: 1500 }, { t: '❤️', x: 30, y: 110.3, at: 1900 },
      { t: '💥 a boulder', x: 45.123, y: 130, at: 2100 }], v[0], v[1]) },
  // (the banner: the page's own hud block for it, over a short banner and long ones that wrap, at several screen widths and moments)
  banner: {
    helpers: [],
    pre: '',
    noregion: true,
    code: () => { const a = app.indexOf('    if (S.banner && now - S.banner.t < 3500) {'), b = app.indexOf('    if (S.map && g) {', a);
      return 'function bannerJS(text, t, now, W, Hh) { const S = { banner: { text, t } }, k = Math.max(1, Math.min(2.2, W / 900));\n'
        + '  const pill = (x, y, w, h) => { ctx.fillStyle = "rgba(0,0,0,0.35)"; ctx.beginPath(); ctx.roundRect(x, y, w, h, 10 * k); ctx.fill(); };\n' + app.slice(a, b) + '}'; },
    names: [], args: () => [],
    give: 'bannerJS',
    views: [[0, 100, 1280, 720], [1, 3200, 1280, 720], [2, 1500, 1280, 720], [2, 2000, 700, 500], [3, 500, 2400, 1300], [0, 3600, 1280, 720]],
    draw: (P, v) => { const texts = ['🌍 Gnome world', '💫 The gnome fainted, and wakes up back home',
        '🧭 The gem finder! A magic compass: over your head, its needle points to the nearest gem still in the ground, and the map shows that gem big. Dig it out, and it points to the next',
        '🪼 The flying jellyfish! Hold ↓ and press R to turn into it: ↑ pulses you up like a rocket (hold it to keep pulsing), ← → lean and drift, ↓ sinks, let go and you hover. R again to change back'];
      P.bannerJS(texts[v[0]], 0, v[1], v[2], v[3]); } },
  // (lightning in the sky, the page's skyLightning and skyFlash with the slice's dice: n frames 16 ms apart, the last drawn)
  lightning: {
    helpers: [/const seededR = seed => [^\n]*\n/],
    pre: 'const SKYC = { bolt: null }; const DICE = { k: 0 };',
    noregion: true,
    code: () => (grab(/  function skyLightning\(now, s, W, Hh, st\) \{[\s\S]*?\n  \}\n/) + grab(/  const skyFlash = [^\n]*\n[^\n]*\n/)).replace(/Math\.random\(\)/g, 'seededR(1013)(DICE.k++ % 1000000)'),
    names: [], args: () => [],
    give: 'skyLightning, skyFlash, SKYC, DICE',
    mainArgs: () => stepArgs('script1'),
    views: [[46, 1, 1, 0], [46, 1, 698, 0], [32, 1, 700, 5], [40, 0.9, 710, 3], [24, 0.85, 714, 9], [56, 1, 910, 5], [40, 0.5, 900, 1]],
    draw: (P, v) => { const [s, st, n, d0] = v, real = P.ctx(); P.SKYC.bolt = null; P.DICE.k = d0;
      for (let j = 0; j < n; j++) { const now = 1000 + j * 16; P.setCtx(j + 1 < n ? recorder().g : real); P.skyLightning(now, s, 1280, 720, st); if (j + 1 >= n) P.skyFlash(now, 1280, 720); }
      if (process.env.OPS) console.log('  bolt', P.SKYC.bolt ? 'age ' + (1000 + (n - 1) * 16 - P.SKYC.bolt.at) + ', ' + P.SKYC.bolt.pts.length + ' points' : 'none', 'dice', P.DICE.k); } },
  // (the village's works with the smoke as script1 left it)
  smoke: {
    helpers: [], region: 'works',
    pre: 'const S = { villages: [], ducts: [], rooms: [], smoke: [] };',
    names: ['Q', 'text', 'TNOW'], args: () => [new URLSearchParams(''), async () => '', () => 0],
    give: 'worksLayerJS, S',
    setup: P => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); P.S.villages = SJ.villages; P.S.rooms = SJ.rooms;
      P.S.ducts = SJ.ducts.map(d => ({ ...d, room: SJ.rooms.find(R => R.y === d.y1 && R.up === d.kind && d.x >= R.x && d.x < R.x + R.w) })); P.S.smoke = ST('script1').smoke; },
    mainArgs: () => stepArgs('script1'),
    views: [[46, 120, 150], [32, 500, 540]],
    draw: (P, v) => P.worksLayerJS(v[0], v[1], v[2]) },
  // (the HUD's words: the page's own hud(), cellWords and gemWords, the map off (not drawn yet), the gnome put as each view says (its x, y,
  // digging tile, digger, gear, under the water, air; the hearts, gems, carrots, the pack); the page's dig table filled by World.dig_steps'
  // JavaScript twin, as Hazel fills it)
  hud: {
    helpers: [/const ABOUT = \[[^\n]*\n[^\n]*\n/, /  function cellWords\(g\) \{[\s\S]*?\n  \}\n/, /const gemWords = [^\n]*\n/, /  function hud\(now\) \{[\s\S]*?\n  \}\n/,
              /const riverAt = x => [^\n]*\n/, /const boulderAt = [^\n]*\n/],
    pre: 'const AIR = 0, GRANITE = 7, MASON = 8, TIMBER = 9, WH = 208; const NAME = []; const PORES = [1, 0.45, 0, 0.35, 0.22, 0, 0.15, 0, 0, 0];'
       + ' const q = (a, b) => Math.trunc(a / b), dig = k => [0, 10, 18, 6, 26, 34, 0, 0, 0, 0][k] || 0;'
       + ' const ds = (w, r, tool) => w < 1 || w > 7 || r >= 207 ? 0 : tool <= 0 ? dig(w) : tool === 1 ? (w === 6 ? 16 : w === 7 ? (r >= 204 ? 0 : 24) : (dig(w) >= 18 ? q(dig(w) * 2, 9) : dig(w) < 6 ? 2 : q(dig(w), 3)))'
       + '   : tool >= 3 ? q(ds(w, r, 2) + 2, 3) : w === 6 ? 5 : w === 7 ? (r >= 204 ? 12 : 8) : Math.max(1, q(dig(w), 9));'
       + ' const digSteps = (m, r, tool) => ds(m, r, Math.min(3, Math.max(0, tool | 0)));'
       + ' const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208; const BOT = { on: false }; const BG = new Map(); const NUMF = new Intl.NumberFormat("en");'
       + ' const hasFinder = () => false, nearClover = () => false, nextRide = () => "clover"; const $ = id => id === "mount" ? null : { textContent: "", title: "" };'
       + ' const cv = { width: 1280, height: 720 }; const S = { windNow: 0.2, g: null, places: [], rivers: [], boulders: [], items: [], hearts: 5, found: 0, gemTotal: 0, carrots: 0, map: false, banner: null, frame: 1 };',
    noregion: true,
    names: ['WW', 'mat', 'wat', 'surf0', 'at'], args: () => [WW, W.mat, W.wat, W.surf0, (c, r) => r * WW + c],
    give: 'hud, S, cv',
    setup: P => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); P.S.places = SJ.places; P.S.rivers = SJ.rivers; P.S.boulders = SJ.boulders;
      P.S.gemTotal = W.gem.reduce((n, v) => n + (v ? 1 : 0), 0); P.g0 = { x: 12500, y: W.top[12] * 1000, vx: 0, vy: 0, face: 1, ground: true, climb: false, swim: false, under: false, air: 600, gear: false, tool: 0, kit: 0, dc: -1, dr: -1, dt: 0, ev: 0 }; },
    views: [[0.2, null, 5, 0, 0, false], [-0.6, [200500, 125000, 200, 126, 1, true, false, 600], 3, 4, 2, true], [1.0, [430500, 127500, -1, -1, 3, false, true, 100], 1, 0, 0, false],
            [0.1, [70500, 90000, -1, -1, 2, false, false, 600], 0, 0, 0, false], [-1.3, [140500, 135000, 140, 136, 0, false, false, 600], 5, 0, 0, false], [0.5, [300500, 205000, 300, 206, 1, false, false, 600], 5, 0, 0, false],
            [-0.9, [430500, 127500, -1, -1, 3, true, true, 100], 2, 12, 3, true]].flatMap(v => [1280, 420, 300].map(cw => [...v, cw])).sort((a, b) => [1280, 420, 300].indexOf(a[6]) - [1280, 420, 300].indexOf(b[6])),
    draw: (P, v) => { const [wind, gs, hp, found, carrots, pack] = v; P.S.windNow = wind; P.S.hearts = hp; P.S.found = found; P.S.carrots = carrots;
      P.cv.width = v[6]; P.S.g = gs ? { ...P.g0, x: gs[0], y: gs[1], dc: gs[2], dr: gs[3], tool: gs[4], gear: gs[5], under: gs[6], swim: gs[6], air: gs[7], climbPack: pack } : { ...P.g0 }; P.hud(0); } },
  hudmap: {
    helpers: [/const ITEM = \{[\s\S]*?\n  \};\n/, /const MAPCOL = [^\n]*\n/, /const MC = \(\(\) => \{[\s\S]*?\}; \}\)\(\);\n/, /  function minimap\(\) \{[\s\S]*?\n  \}\n/, /const ABOUT = \[[^\n]*\n[^\n]*\n/, /  function cellWords\(g\) \{[\s\S]*?\n  \}\n/, /const gemWords = [^\n]*\n/, /  function hud\(now\) \{[\s\S]*?\n  \}\n/,
              /const riverAt = x => [^\n]*\n/, /const boulderAt = [^\n]*\n/],
    pre: 'const AIR = 0, GRANITE = 7, MASON = 8, TIMBER = 9, WH = 208; const NAME = []; const PORES = [1, 0.45, 0, 0.35, 0.22, 0, 0.15, 0, 0, 0];'
       + ' const q = (a, b) => Math.trunc(a / b), dig = k => [0, 10, 18, 6, 26, 34, 0, 0, 0, 0][k] || 0;'
       + ' const ds = (w, r, tool) => w < 1 || w > 7 || r >= 207 ? 0 : tool <= 0 ? dig(w) : tool === 1 ? (w === 6 ? 16 : w === 7 ? (r >= 204 ? 0 : 24) : (dig(w) >= 18 ? q(dig(w) * 2, 9) : dig(w) < 6 ? 2 : q(dig(w), 3)))'
       + '   : tool >= 3 ? q(ds(w, r, 2) + 2, 3) : w === 6 ? 5 : w === 7 ? (r >= 204 ? 12 : 8) : Math.max(1, q(dig(w), 9));'
       + ' const digSteps = (m, r, tool) => ds(m, r, Math.min(3, Math.max(0, tool | 0)));'
       + ' const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208; const BOT = { on: false }; const BG = new Map(); const NUMF = new Intl.NumberFormat("en");'
       + ' const FINDER = { on: false }, hasFinder = () => FINDER.on, nearClover = () => false, nextRide = () => "clover"; const $ = id => id === "mount" ? null : { textContent: "", title: "" };'
       + ' const cv = { width: 1280, height: 720 }; const S = { windNow: 0.2, g: null, places: [], rivers: [], boulders: [], items: [], hearts: 5, found: 0, gemTotal: 0, carrots: 0, map: true, banner: null, frame: 1,'
       + ' cam: { x: 0, y: 0 }, trees: [], greats: [], houses: [], styles: [], minimapAt: -1e9 }; let VW = 0, VH = 0; const GEMAIM = { i: -1 }; const F_LADDER = 1, F_STAIR = 3, F_DOOR = 6, B_PLASTER = 2, B_WOOD = 3, B_STAIR = 4;'
       + ' const document = { documentElement: { classList: { contains: () => false } } };'
       + ' const mapImg = { data: new Uint8ClampedArray(896 * 208 * 4) }; const map32 = new Uint32Array(mapImg.data.buffer); const mapCv = { width: 896, height: 208, pixels: (sw, sh) => Array.from(mapImg.data) }; const mapCtx = { putImageData: () => {} };'
       + ' const map2Cv = newCanvas(1792, 416); const map2Ctx = map2Cv.getContext("2d");',
    noregion: true,
    names: ['WW', 'mat', 'wat', 'surf0', 'at', 'fix', 'bg', 'gem', 'newCanvas'], args: () => [WW, W.mat, W.wat, W.surf0, (c, r) => r * WW + c, W.fix, W.bg, W.gem, newCanvas],
    give: 'hud, S, cv, GEMAIM, FINDER, setView: (x, y, vw, vh) => { S.cam.x = x; S.cam.y = y; VW = vw; VH = vh; }',
    setup: P => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); P.S.places = SJ.places; P.S.rivers = SJ.rivers; P.S.boulders = SJ.boulders; P.S.items = SJ.items; P.items0 = SJ.items; P.S.trees = SJ.trees; P.S.greats = SJ.greats; P.S.houses = SJ.houses; P.S.styles = SJ.styles;
      P.S.gemTotal = W.gem.reduce((n, v) => n + (v ? 1 : 0), 0); P.g0 = { x: 12500, y: W.top[12] * 1000, vx: 0, vy: 0, face: 1, ground: true, climb: false, swim: false, under: false, air: 600, gear: false, tool: 0, kit: 0, dc: -1, dr: -1, dt: 0, ev: 0 }; },
    views: [[1280, null, 0, 95.6, 27.8, 15.6], [1280, [200500, 125000, 200, 126, 1, false, false, 600], 186.1, 117.2, 27.8, 15.6], [900, [430500, 127500, -1, -1, 0, false, true, 300], 420, 118, 19.5, 15.6],
      [1280, null, 0, 95.6, 27.8, 15.6, 131 * 896 + 32, 1234.5], [900, [430500, 127500, -1, -1, 0, false, true, 300], 420, 118, 19.5, 15.6, 129 * 896 + 541, 98765.4]],
    draw: (P, v) => { const [cw, gs, cx, cy, vw, vh, aim = -1, now = 0] = v; P.cv.width = cw; P.GEMAIM.i = aim; P.FINDER.on = aim >= 0; P.S.minimapT = now;   /* (one world for every view: its map drawn once, as the check's canvas keeps every call) */ P.S.items = P.items0.map(it => it.kind === 'finder' ? { ...it, taken: aim >= 0 } : it); P.setView(cx, cy, vw, vh); P.S.hearts = gs && gs[6] ? 2 : 5;
      P.S.g = gs ? { ...P.g0, x: gs[0], y: gs[1], dc: gs[2], dr: gs[3], tool: gs[4], gear: gs[5], under: gs[6], swim: gs[6], air: gs[7] } : { ...P.g0 }; P.hud(now); } },
  // (the open water: the page's own region ("open water"), the wind set for each view)
  water: {
    helpers: [], region: 'open water',
    pre: 'const S = { windNow: 0.2 }; const AIR = 0; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;',
    names: ['Q', 'text', 'TNOW', 'WW', 'mat', 'shape', 'wat', 'at'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.mat, W.shape, W.wat, (c, r) => r * WW + c],
    give: 'waterLayerJS, S',
    views: [[46, 410, 445, 110, 135, 0, 0.2], [32, 590, 640, 100, 140, 12345.6, -0.9], [17.333333333333332, 200, 300, 100, 207, 777.7, 1.0], [64, 230, 245, 115, 130, 98765.4, -1.3]],
    draw: (P, v) => { P.S.windNow = v[6]; P.waterLayerJS(v[0], v[1], v[2], v[3], v[4], v[5]); } },
  // (the lodges and dams: the page's own region, with drawLodgeCached and drawLodge; their rivers found again (the saved state cannot hold
  // them): a dam's the river whose dam it is, a lodge's the river under its middle; no beavers at home yet)
  lodges: {
    helpers: [/const seededR = seed => [^\n]*\n/, /function drawLodgeCached\(L, s\) \{[\s\S]*?\n  \}\n/, /function drawLodge\(L, s, cc = ctx, part = "all"\) \{[\s\S]*?\n  \}\n/,
              /function lodgeBeavers\([\s\S]*?\n  \}\n/],
    pre: 'let LINE = false; const S = { lodges: [], dams: [], beavers: [] }; const dropCanvas = () => {};',
    names: ['Q', 'text', 'TNOW', 'WW', 'surf0', 'newCanvas'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.surf0, newCanvas],
    give: 'lodgesLayerJS, S',
    setup: P => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8'));
      P.S.lodges = SJ.lodges.map(L => ({ ...L, river: SJ.rivers.find(R => L.x + L.w / 2 >= R.x - 3 && L.x + L.w / 2 < R.x + R.w + 3) }));
      P.S.dams = SJ.rivers.filter(R => R.dam).map(R => ({ ...R.dam, river: R })).sort((a, b) => a.x - b.x); },
    views: [[46, 420, 450], [32, 580, 640], [17.333333333333332, 0, 895], [64, 425, 445]],
    draw: (P, v) => P.lodgesLayerJS(v[0], v[1], v[2], 0, 207) },
  // (the village's works: the page's own region; the ducts' rooms found again (the saved state cannot hold them); no smoke yet)
  works: {
    helpers: [],
    pre: 'const S = { villages: [], ducts: [], rooms: [], smoke: [] };',
    names: ['Q', 'text', 'TNOW'], args: () => [new URLSearchParams(''), async () => '', () => 0],
    give: 'worksLayerJS, S',
    setup: P => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); P.S.villages = SJ.villages; P.S.rooms = SJ.rooms;
      P.S.ducts = SJ.ducts.map(d => ({ ...d, room: SJ.rooms.find(R => R.y === d.y1 && R.up === d.kind && d.x >= R.x && d.x < R.x + R.w) })); },
    views: [[46, 120, 150], [32, 100, 200], [17.333333333333332, 0, 895], [64, 480, 520]],
    draw: (P, v) => P.worksLayerJS(v[0], v[1], v[2]) },
  // (the rooms: the page's own region, with drawThing; the frame set for each view)
  rooms: {
    helpers: [/function drawThing\(k, x, y, w\) \{[\s\S]*?\n  \}\n/],
    pre: 'let T = 0; const S = { rooms: [], frame: 0 }; const F_DOOR = 6;',
    names: ['Q', 'text', 'TNOW', 'WW', 'fix', 'at'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.fix, (c, r) => r * WW + c],
    give: 'roomsLayerJS, S, setT: v => { T = v; }',
    setup: P => { P.S.rooms = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).rooms; },
    views: [[46, 0, 40, 110, 140, 0], [32, 100, 200, 100, 160, 1234], [17.333333333333332, 0, 895, 0, 207, 777], [64, 480, 520, 115, 140, 98765]],
    draw: (P, v) => { P.setT(v[0]); P.S.frame = v[5]; P.roomsLayerJS(v[0], v[1], v[2], v[3], v[4]); } },
  // (the tree houses: the frame's loop over S.houses, drawHouse, drawHouseFront, paintHouse, paintSmallHouse and their helpers; the gnome far
  // away, so no house is opened; the frame and the wind set for each view)
  houses: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const mixHex = [^\n]*\n[^\n]*\n/, /const hexOf = n => [^\n]*\n/, /const CURTAIN = [^\n]*\n/, /const SHUTTER = [^\n]*\n/, /const BLOOM = [^\n]*\n/,
              /function houseGeom\(st\) \{[\s\S]*?\n  \}\n/, /function roofPath\([\s\S]*?\n  \}\n/, /function paintHouse\(g, s, st, H0\) \{[\s\S]*?\n  \}\n/,
              /function paintSmallHouse\(g, s, H0\) \{[\s\S]*?\n  \}\n/, /function drawHouseFront\(H0, x, y\) \{[\s\S]*?\n  \}\n/, /function drawHouse\(H0, x, y\) \{[\s\S]*?\n  \}\n/,
              /function blitRows\(sp, sy, sh, dx, dy, f\) \{[\s\S]*?\n  \}\n/, /const drawSprite = [^\n]*\n/],
    pre: 'let T = 0, LINE = false; const S = { windNow: 0.2, houses: [], styles: [], frame: 0 }; const insideHouse = () => false; const drawRoom = () => {};'
       + ' const sprite = (key, wT, hT, ox, oy, paint) => { const res = Math.min(T, 56), W = Math.ceil(wT * res), Hp = Math.ceil(hT * res), c = newCanvas(W, Hp), g0 = c.getContext("2d");'
       + ' g0.translate(ox * res, oy * res); paint(g0, res); return { cv: c, ox, oy, res, T, w: W, h: Hp }; };',
    noregion: true,
    code: () => 'function housesJS(s, c0, c1) { T = s; for (const hs of S.houses) if (hs.x > c0 - 4 && hs.x < c1 + 4) drawHouse(hs, (hs.x + 0.5) * s, hs.row * s); }',
    names: ['newCanvas'], args: () => [newCanvas],
    give: 'housesJS, S',
    setup: P => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); P.S.houses = SJ.houses.map(h => ({ ...h, open: 0 })); P.S.styles = SJ.styles; },
    views: [[46, 50, 80, 0, 0.2], [32, 300, 360, 1234, -0.6], [17.333333333333332, 0, 895, 777, 1.0], [64, 320, 345, 98765, -1.3]],
    draw: (P, v) => { P.S.frame = v[3]; P.S.windNow = v[4]; P.housesJS(v[0], v[1], v[2]); } },
  // (the great trees' ladders: the page's drawTreeLadders and treePush, with greatCrown and greatBox for the trees' boxes)
  treeLadders: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const cubicAt = [^\n]*\n/, /const cubicTan = [^\n]*\n/, /function growLimbs\([\s\S]*?\n  \}\n/,
              /function greatCrown\([\s\S]*?\n  \}\n/, /function crownBox\(L, m\) \{[^\n]*\n[^\n]*\n/, /const greatBox = [^\n]*\n/,
              /function treePush\(G, hy\) [^\n]*\n/, /function drawTreeLadders\([\s\S]*?\n  \}\n/, /const sway = \(seed, k = 1\) => [^\n]*\n/],
    pre: 'let NOW = 0; const performance = { now: () => NOW }; const S = { windNow: 0.2, greats: [] };',
    noregion: true,
    names: [], args: () => [],
    give: 'drawTreeLadders, S, set: now => { NOW = now; }',
    setup: P => { P.S.greats = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).greats.map(G => ({ ...G, box: undefined })); },
    views: [[46, 50, 80, 0, 0.2], [32, 700, 760, 12345.6, -0.6], [17.333333333333332, 0, 895, 777.7, 1.0], [64, 60, 75, 2222.2, -1.3]],
    draw: (P, v) => { P.set(v[3]); P.S.windNow = v[4]; P.drawTreeLadders(v[1], v[2], v[0]); } },
  // (a climber on a ladder tree's ladder swaying with it: app.js ladderPush, ladderTree and treePush against ladderPush; each view where
  // the gnome is (tiles), climbing or not, the clock and the wind, the push drawn as a one-pixel mark a thousand times as far across)
  ladderSway: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const cubicAt = [^\n]*\n/, /const cubicTan = [^\n]*\n/, /function growLimbs\([\s\S]*?\n  \}\n/,
              /function greatCrown\([\s\S]*?\n  \}\n/, /function crownBox\(L, m\) \{[^\n]*\n[^\n]*\n/, /const greatBox = [^\n]*\n/,
              /function treePush\(G, hy\) [^\n]*\n/, /const ladderTree = [^\n]*\n/, /function ladderPush\([^\n]*\n/, /const sway = \(seed, k = 1\) => [^\n]*\n/],
    pre: 'let NOW = 0; const performance = { now: () => NOW }; const S = { windNow: 0.2, greats: [] };',
    noregion: true,
    names: [], args: () => [],
    give: 'ladderPush, S, set: now => { NOW = now; }',
    setup: P => { P.S.greats = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).greats.map(G => ({ ...G, box: undefined })); },
    views: [[70.5, 119.9, 1, 0, 0.2], [70.3, 100.2, 1, 1234.5, -0.6], [70.9, 60.0, 1, 777.7, 1.0], [70.5, 38.4, 1, 3000, -1.3], [70.5, 37.4, 1, 3000, 0.4], [71.2, 100.0, 1, 50, 0.2], [70.5, 100.0, 0, 50, 0.2], [729.5, 110.0, 1, 4321.9, 0.7], [729.5, 50.0, 1, 99.9, -0.2], [729.5, 43.6, 1, 6000, 0.0], [729.5, 42.6, 1, 6000, 0.0], [729.5, 118.0, 1, 10, 0.3]],
    draw: (P, v) => { P.set(v[3]); P.S.windNow = v[4]; const lp = P.ladderPush(v[0], v[1], !!v[2]); if (process.env.OPS) console.log("  push", lp); P.ctx().fillRect(lp * 1000, 1, 1, 1); } },
  // (the great trees: the frame's own loop over S.greats, cut from app.js, with greatSprite, greatCrown, greatBox and their helpers; the
  // gnome far away, so the stair tree's hollow is shut)
  greats: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const poly = \(c, pts, fill\) => [^\n]*\n/, /const mixHex = [^\n]*\n[^\n]*\n/,
              /const cubicAt = [^\n]*\n/, /const cubicTan = [^\n]*\n/, /function growLimbs\([\s\S]*?\n  \}\n/, /function drawLimbs\([\s\S]*?\n  \}\n/,
              /const PADS = \[\.\.\.Array\(8\)\][\s\S]*?\n  \}\);\n/, /function pad\(c, j, x, y, sx, sy, color\) \{[\s\S]*?\n  \}\n/,
              /function greatCrown\([\s\S]*?\n  \}\n/, /function crownBox\(L, m\) \{[^\n]*\n[^\n]*\n/, /const greatBox = [^\n]*\n/, /function greatSprite\([\s\S]*?\n  \}\n/,
              /function drawSwaying\([\s\S]*?\n  \}\n/, /function blitRows\(sp, sy, sh, dx, dy, f\) \{[\s\S]*?\n  \}\n/, /const sway = \(seed, k = 1\) => [^\n]*\n/],
    pre: 'let T = 0, NOW = 0, LINE = false; const performance = { now: () => NOW }; const S = { windNow: 0.2, greats: [] }; const VIEW = { y0: 0, y1: 0 }; const g = { x: -1e9, y: 0 };'
       + ' const sprite = (key, wT, hT, ox, oy, paint) => { const res = Math.min(T, 56), W = Math.ceil(wT * res), Hp = Math.ceil(hT * res);'
       + ' if (W * Hp > 6e6) return { strips: [], sh: 8 * res, w: W, h: Hp, ox, oy, res, T, key, paint }; const c = newCanvas(W, Hp), g0 = c.getContext("2d");'
       + ' g0.translate(ox * res, oy * res); paint(g0, res); return { cv: c, ox, oy, res, T, w: W, h: Hp }; };'
       + ' const stripOf = (sp, i) => { if (sp.strips[i]) return sp.strips[i]; const h = Math.min(sp.sh, sp.h - i * sp.sh), cv = newCanvas(sp.w, h), g0 = cv.getContext("2d");'
       + ' g0.translate(sp.ox * sp.res, sp.oy * sp.res - i * sp.sh); sp.paint(g0, sp.res); return (sp.strips[i] = cv); };',
    noregion: true,
    code: () => 'function greatsJS(s, c0, c1) {\n' + '    for (const G of S.greats) { const gm = greatBox(G).ox + 1; if (G.x + gm < c0 || G.x - gm > c1) continue; const x = (G.x + 0.5) * s, y = G.foot * s;\n      drawSwaying(greatSprite(G), x, y, 1, sway(G.v, 0.18));\n      if (G.kind === 31) {   // (the stair inside: the trunk cut away, a winding stair round a post, a door to each limb)\n        const top0 = y - (Math.max(...G.limbs.map(l => l.y)) + 1.2) * s, iw = (G.half + 0.2) * 2 * s * 0.75;\n        // (Matthew: "let\'s hide the internal of the tree that\'s hollow until we are there, as with the tree houses") the hollow\n        // and its stair shown only while the gnome is in the trunk, opening and closing as a house\'s front does; outside, the bark\n        const inTrunk = Math.abs(g.x / 1000 - (G.x + 0.5)) <= G.half + 0.3 && g.y / 1000 <= G.foot + 0.2 && g.y / 1000 >= G.foot - Math.max(...G.limbs.map(l => l.y)) - 2;\n        G.open = (G.open || 0) + ((inTrunk ? 1 : 0) - (G.open || 0)) * 0.15; ctx.save(); ctx.globalAlpha = G.open;\n        ctx.fillStyle = "#24160c"; ctx.beginPath(); ctx.roundRect(x - iw / 2, top0, iw, y - top0, [iw / 2, iw / 2, 0, 0]); ctx.fill();\n        ctx.strokeStyle = "#5e3d22"; ctx.lineWidth = Math.max(2, s / 8); ctx.stroke();\n        ctx.fillStyle = "#5e3d22"; ctx.fillRect(x - 0.12 * s, top0 + 0.3 * s, 0.24 * s, y - top0 - 0.3 * s);\n        for (let yy = y - 0.5 * s, j = 0; yy > top0 + 0.4 * s; yy -= 0.5 * s, j++) { const a = j * 0.9, sx = Math.sin(a); ctx.fillStyle = Math.cos(a) > 0 ? "#b07a48" : "#7a5230";\n          ctx.beginPath(); ctx.moveTo(x, yy); ctx.lineTo(x + sx * iw * 0.46, yy - 0.12 * s); ctx.lineTo(x + sx * iw * 0.46, yy + 0.02 * s); ctx.lineTo(x, yy + 0.12 * s); ctx.fill(); }\n        ctx.restore();\n        for (const L of G.limbs) { const ly = y - L.y * s; ctx.fillStyle = "#4a2e1a"; ctx.beginPath(); ctx.roundRect(x + L.side * (iw / 2) - (L.side > 0 ? 0 : 0.35 * s), ly - 1 * s, 0.35 * s, 1 * s, [0.15 * s, 0.15 * s, 0, 0]); ctx.fill(); } }\n    }\n' + '}',
    names: ['newCanvas'], args: () => [newCanvas],
    give: 'greatsJS, S, VIEW, set: (t, now) => { T = t; NOW = now; }',
    setup: P => { P.S.greats = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).greats.map(G => ({ ...G, box: undefined, open: 0 })); },
    views: [[46, 50, 80, 0, 0.2, 3000, 5600], [32, 300, 360, 12345.6, -0.6, 800, 3900], [17.333333333333332, 680, 780, 777.7, 1.0, 500, 2100], [64, 320, 345, 2222.2, 0.7, 5760, 8000]],
    draw: (P, v) => { P.set(v[0], v[3]); P.S.windNow = v[4]; P.VIEW.y0 = v[5]; P.VIEW.y1 = v[6]; P.greatsJS(v[0], v[1], v[2]); } },
  // (the mushrooms: the page's shroomsLayerJS and drawShroom)
  shrooms: {
    helpers: [/function drawShroom\(m, x, y\) \{[\s\S]*?\n  \}\n/, /const landY = c => [^\n]*\n/, /function shroomsLayerJS\(s, c0, c1\) \{[\s\S]*?\n  \}\n/],
    pre: 'let T = 0; const S = { shrooms: [] }; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;',
    noregion: true,
    names: ['WW', 'shape', 'surf0', 'at'], args: () => [WW, W.shape, W.surf0, (c, r) => r * WW + c],
    give: 'shroomsLayerJS, S, setT: v => { T = v; }',
    setup: P => { P.S.shrooms = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).shrooms; },
    views: [[46, 0, 60], [32, 200, 300], [17.333333333333332, 400, 560], [24, 0, 895]],
    draw: (P, v) => { P.setT(v[0]); P.shroomsLayerJS(v[0], v[1], v[2]); } },
  // (the trees: the page's drawTree and treeSprite over the kinds arbor draws so far (KINDS), standing, not tall; its sprite cache as for
  // the bushes; the gnome nowhere, so no tree is opened)
  trees: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const poly = \(c, pts, fill\) => [^\n]*\n/, /const mixHex = [^\n]*\n[^\n]*\n/,
              /function taper\(c, p0, p1, p2, w0, w1, fill\) \{[\s\S]*?\n  \}\n/, /function pineTree\([\s\S]*?\n  \}\n/, /const cubicAt = [^\n]*\n/, /const cubicTan = [^\n]*\n/, /function growLimbs\([\s\S]*?\n  \}\n/, /function leafyFrame\([\s\S]*?\n  \}\n/,
              /function drawLimbs\([\s\S]*?\n  \}\n/, /function leafyTree\([\s\S]*?\n  \}\n/, /const PADS = \[\.\.\.Array\(8\)\][\s\S]*?\n  \}\);\n/,
              /function pad\(c, j, x, y, sx, sy, color\) \{[\s\S]*?\n  \}\n/,
              /function taper3\([\s\S]*?\n  \}\n/, /function weepingWillow\([\s\S]*?\n  \}\n/,
              /function tallCrown\([\s\S]*?\n  \}\n/, /function paintTall\([\s\S]*?\n  \}\n/, /function crownBox\(L, m\) \{[^\n]*\n[^\n]*\n/, /const tallBox = [^\n]*\n/, /const propLRU = \[\];[^\n]*\n/, /function drawPropRoots\([\s\S]*?\n  \}\n/, /function paintPropRoots\([\s\S]*?\n  \}\n/, /const riverAt = x => [^\n]*\n/,
              /const TREE_LOOK = [^\n]*\n[^\n]*\n/, /function treeSprite\([\s\S]*?\n  \}\n/, /function drawTree\([\s\S]*?\n  \}\n/,
              /function underTree\([\s\S]*?\n  \}\n/, /function drawSwaying\([\s\S]*?\n  \}\n/,
              /function blitRows\(sp, sy, sh, dx, dy, f\) \{[\s\S]*?\n  \}\n/, /const sway = \(seed, k = 1\) => [^\n]*\n/, /const landY = c => [^\n]*\n/],
    pre: 'let T = 0, NOW = 0, LINE = false; const KINDS = [0, 1, 2, 3, 4]; const performance = { now: () => NOW }; const S = { windNow: 0.2, trees: [], g: null, frame: 0, rivers: [] }; const IOS = false; const dropCanvas = () => {}; const VIEW = { y0: 0, y1: 0 };'
       + ' const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;'
       + ' const sprite = (key, wT, hT, ox, oy, paint) => { const res = Math.min(T, 56), W = Math.ceil(wT * res), Hp = Math.ceil(hT * res);'
       + ' if (W * Hp > 6e6) return { strips: [], sh: 8 * res, w: W, h: Hp, ox, oy, res, T, key, paint }; const c = newCanvas(W, Hp), g0 = c.getContext("2d");'
       + ' g0.translate(ox * res, oy * res); paint(g0, res); return { cv: c, ox, oy, res, T, w: W, h: Hp }; };'
       + ' const stripOf = (sp, i) => { if (sp.strips[i]) return sp.strips[i]; const h = Math.min(sp.sh, sp.h - i * sp.sh), cv = newCanvas(sp.w, h), g0 = cv.getContext("2d");'
       + ' g0.translate(sp.ox * sp.res, sp.oy * sp.res - i * sp.sh); sp.paint(g0, sp.res); return (sp.strips[i] = cv); };',
    noregion: true,
    code: () => 'function treesJS(s, c0, c1) { const reach = t => t.tall ? tallBox(t).ox + 1 : t.h * (t.kind === 1 ? 0.4 : 0.75) + 2;'
      + ' for (const t of S.trees) { if (!KINDS.includes(t.kind) || !t.alive) continue; const m = reach(t); if (t.x >= c0 - m && t.x <= c1 + m) { drawTree(t, (t.x + 0.5) * s, landY(t.x) * s); drawPropRoots(t, (t.x + 0.5) * s, landY(t.x) * s, s); } } }',
    names: ['WW', 'shape', 'surf0', 'at', 'newCanvas', 'ctxRef'], args: () => [WW, W.shape, W.surf0, (c, r) => r * WW + c, newCanvas, null],
    give: 'treesJS, S, VIEW, set: (t, now) => { T = t; NOW = now; }',
    setup: P => { const SJ = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); P.S.trees = SJ.trees.map(t => ({ ...t, open: 0, box: undefined, props: undefined })); P.S.rivers = SJ.rivers; },
    views: [[46, 0, 60, 0, 0.2, 4600, 5300], [32, 200, 300, 12345.6, -0.6, 3000, 3800], [17.333333333333332, 400, 560, 777.7, 1.0, 1700, 2400], [64, 10, 40, 98765.4, -1.3, 6400, 7800], [24, 0, 895, 4321, 0, 0, 9000], [64, 325, 345, 2222.2, 0.7, 5760, 8000]],
    draw: (P, v) => { P.set(v[0], v[3]); P.S.windNow = v[4]; P.VIEW.y0 = v[5]; P.VIEW.y1 = v[6]; P.treesJS(v[0], v[1], v[2]); } },
  // (the bushes: the page's own drawing of them, its bushSprite, pad and PADS, drawSwaying and blitRows; its sprite cache as the page
  // keeps a picture that is not too big (painted when asked for, at the tile's size up to 56); the clock and the view set for each view)
  bushes: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const poly = \(c, pts, fill\) => [^\n]*\n/, /const PADS = \[\.\.\.Array\(8\)\][\s\S]*?\n  \}\);\n/,
              /function pad\(c, j, x, y, sx, sy, color\) \{[\s\S]*?\n  \}\n/, /const BUSH_GREENS = [^\n]*\n/,
              /const bushSprite = b => sprite\([\s\S]*?\} \}\);\n/, /function drawSwaying\([\s\S]*?\n  \}\n/,
              /function blitRows\(sp, sy, sh, dx, dy, f\) \{[\s\S]*?\n  \}\n/, /const sway = \(seed, k = 1\) => [^\n]*\n/, /const landY = c => [^\n]*\n/],
    pre: 'let T = 0, NOW = 0, LINE = false; const performance = { now: () => NOW }; const S = { windNow: 0.2, bushes: [] }; const VIEW = { y0: 0, y1: 0 };'
       + ' const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;'
       + ' const sprite = (key, wT, hT, ox, oy, paint) => { const res = Math.min(T, 56), W = Math.ceil(wT * res), Hp = Math.ceil(hT * res), c = newCanvas(W, Hp), g0 = c.getContext("2d");'
       + ' g0.translate(ox * res, oy * res); paint(g0, res); return { cv: c, ox, oy, res, T, w: W, h: Hp }; };',
    noregion: true,
    code: () => 'function bushesJS(s, c0, c1) { for (const b of S.bushes) if (b.x >= c0 - 6 && b.x <= c1 + 6) drawSwaying(bushSprite(b), (b.x + 0.5) * s, landY(b.x) * s, 1, sway(b.x * 3, 0.9)); }',
    names: ['WW', 'shape', 'surf0', 'at', 'newCanvas'], args: () => [WW, W.shape, W.surf0, (c, r) => r * WW + c, newCanvas],
    give: 'bushesJS, S, VIEW, set: (t, now) => { T = t; NOW = now; }',
    setup: P => { P.S.bushes = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).bushes; },
    views: [[46, 0, 60, 0, 0.2, 4600, 5300], [32, 200, 300, 12345.6, -0.6, 3000, 3800], [17.333333333333332, 400, 560, 777.7, 1.0, 1700, 2400], [64, 25, 55, 98765.4, -1.3, 7300, 7800], [24, 0, 895, 4321, 0, 0, 9000]],
    draw: (P, v) => { P.set(v[0], v[3]); P.S.windNow = v[4]; P.VIEW.y0 = v[5]; P.VIEW.y1 = v[6]; P.bushesJS(v[0], v[1], v[2]); } },
  // (the flowers: the page's flowersLayerJS and its drawFlowers, the wind set for each view as S.windNow)
  flowers: {
    helpers: [/const PETAL = [^\n]*\n/, /function drawFlowers\(f, x0, y0, now\) \{[\s\S]*?\n  \}\n/, /const landY = c => [^\n]*\n/,
              /function flowersLayerJS\(s, c0, c1, now\) \{[\s\S]*?\n  \}\n/],
    pre: 'let T = 0; const S = { windNow: 0.2, leaves: [], flowers: [] }; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;',
    noregion: true,
    names: ['WW', 'shape', 'surf0', 'top', 'at'], args: () => [WW, W.shape, W.surf0, W.top, (c, r) => r * WW + c],
    give: 'flowersLayerJS, S, setT: v => { T = v; }',
    setup: P => { P.S.flowers = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).flowers; },
    views: [[46, 0, 60, 0, 0.2], [32, 200, 300, 12345.6, -0.6], [17.333333333333332, 400, 560, 777.7, 1.0], [56, 600, 660, 98765.4, -1.3], [24, 0, 895, 4321, 0.75]],
    draw: (P, v) => { P.setT(v[0]); P.S.windNow = v[4]; P.S.leaves.length = 0; P.flowersLayerJS(v[0], v[1], v[2], v[3]); } },
  // (the things to find: the frame's own loop over S.items, cut from app.js, run as a function of the items, the size and the time)
  items: {
    helpers: [/const TAIL_BANDS = [^\n]*\n/, /const CARPET_FILL = [^\n]*\n/, /const ITEM = \{[\s\S]*?\n  \};\n/,
              /function pick\(c, s, sup, now\) \{[\s\S]*?\n  \}\n/, /function gemCompass\(c, u, ang, now\) \{[\s\S]*?\n  \}\n/,
              /function catTail\(c, x0, y0, dir, wag\) \{[\s\S]*?\n  \}\n/, /function carpetTop\(s\) \{[\s\S]*?\n  \}\n/],
    pre: 'let LINE = false, carpetArt = null; const dropCanvas = () => {};',
    noregion: true,
    code: () => { const a = app.indexOf('    for (const it of S.items) { if (it.taken) continue;'), b = app.indexOf('    drawClover(c0, c1, now);', a);
      return 'function itemsJS(items, s, now) { const S = { items };\n' + app.slice(a, b) + '}'; },
    names: ['newCanvas'], args: () => [newCanvas],
    give: 'itemsJS',
    setup: P => { P.items = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).items; },
    views: [[46, 0], [32, 12345.6], [17.333333333333332, 777.7], [56, 98765.4]],
    draw: (P, v) => P.itemsJS(P.items, v[0], v[1]) },
  ground: {
    helpers: [/const AIR = 0, SOIL = 1[^\n]*\n/, /const hexRGB = h => [^\n]*\n/, /const BANDS = [^\n]*\n/, /const bandAt = d => [^\n]*\n/, /const HUE = [^\n]*\n/,
              /const colCache = new Map\(\)[^\n]*\n/, /function groundCol\(m, d\) [^\n]*\n[^\n]*\n/, /function slopeTri\(c2, x, y, s, k\) [^\n]*\n/],
    names: ['Q', 'text', 'TNOW', 'WW', 'mat', 'shape', 'surf0', 'at'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.mat, W.shape, W.surf0, (c, r) => r * WW + c],
    give: 'groundLayerJS',
    views: [[46, 0, 29, 100, 117], [32, 211, 253, 110, 134], [56, 598, 622, 130, 145], [17.333333333333332, 300, 375, 115, 158], [40.96, 860, 895, 180, 207]],
    draw: (P, v) => P.groundLayerJS(...v) },
  walls: {
    helpers: [/const AIR = 0, SOIL = 1[^\n]*\n/, /const B_NONE = 0[^\n]*\n/],
    pre: 'let LINE = false, T = 0; const texCache = new Map(); const COLOR = [0, 8014372, 10510154, 12755819, 13141850, 5988198, 13617848, 9078152, 10260352, 9133611].map(c => "#" + c.toString(16).padStart(6, "0"));',
    extra: /  function tex\(kind, v\) \{[\s\S]*?\n  \}\n/,
    names: ['Q', 'text', 'TNOW', 'WW', 'mat', 'bg', 'at', 'newCanvas', 'setT'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.mat, W.bg, (c, r) => r * WW + c, newCanvas],
    give: 'wallsLayerJS, setT: v => { T = v; texCache.clear(); }',
    views: [[46, 120, 150, 117, 140], [32, 500, 545, 120, 145], [56, 770, 795, 140, 156], [17.333333333333332, 100, 175, 115, 158]],
    draw: (P, v) => { P.setT(v[0]); P.wallsLayerJS(...v); } },
  tunnels: {
    helpers: [/const AIR = 0, SOIL = 1[^\n]*\n/, /const B_NONE = 0[^\n]*\n/, /const hexRGB = h => [^\n]*\n/, /const BANDS = [^\n]*\n/, /const bandAt = d => [^\n]*\n/,
              /const colCache = new Map\(\)[^\n]*\n/, /const backCol = d => [^\n]*\n/],
    pre: 'let LINE = false, T = 0, edgeSet = null; const dropCanvas = () => {}; const drawRootChunks = () => {}, drawWorks = () => {}; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;',
    extra: /  function edges\(\) \{[\s\S]*?\n  \}\n/,
    names: ['Q', 'text', 'TNOW', 'WW', 'mat', 'bg', 'surf0', 'at', 'newCanvas'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.mat, W.bg, W.surf0, (c, r) => r * WW + c, newCanvas],
    give: 'tunnelsLayerJS, setT: v => { T = v; edgeSet = null; }',
    views: [[46, 800, 830, 125, 142], [32, 840, 880, 125, 160], [17.333333333333332, 100, 175, 130, 185]],
    draw: (P, v) => { P.setT(v[0]); P.tunnelsLayerJS(...v); } },
  surface: {
    helpers: [/const AIR = 0, SOIL = 1[^\n]*\n/, /const hexRGB = h => [^\n]*\n/, /const BANDS = [^\n]*\n/, /const bandAt = d => [^\n]*\n/, /const HUE = [^\n]*\n/,
              /const colCache = new Map\(\)[^\n]*\n/, /function slopeTri\(c2, x, y, s, k\) [^\n]*\n/, /const GEMS = [^\n]*\n/, /const STONE_COLS = [^\n]*\n/,
              /const stoneShape = v => [^\n]*\n/, /function stonePath\(c, x, y, rad, v\) [^\n]*\n/, /function drawStone\(c, x, y, rad, v, set, dim\) \{[\s\S]*?\n  \}\n/,
              /const stonesIn = v => [^\n]*\n/, /const stoneTiles = new Map\(\);\n/, /function stoneTile\(v\) [^\n]*\n[^\n]*\n[^\n]*\n/,
              /const seededR = seed => [^\n]*\n/, /const poly = \(c, pts, fill\) => [^\n]*\n/, /function taper\(c, p0, p1, p2, w0, w1, fill\) \{[\s\S]*?\n  \}\n/],
    pre: 'let LINE = false, T = 0; const dropCanvas = () => {}, mixHex = () => "", lineCtx = c => c; const inside = (c, r) => c >= 0 && c < 896 && r >= 0 && r < 208;'
       + ' const PORES = [1, 0.45, 0, 0.35, 0.22, 0, 0.15, 0, 0, 0].map(Math.fround); const S = { windNow: 0.2, frame: 0 };'
       + ' const DIGS = [0, 10, 18, 6, 26, 34, 0, 0, 0, 0]; const digSteps = (m, r, tool) => DIGS[m] || 0;',
    names: ['Q', 'text', 'TNOW', 'WW', 'mat', 'shape', 'surf0', 'top', 'root', 'wat', 'gem', 'stone', 'at', 'newCanvas'],
    args: () => { const root = new Uint8Array(W.root); for (let i = 0; i < root.length; i++) if (W.shape[i]) root[i] = 2;
      return [new URLSearchParams(''), async () => '', () => 0, WW, W.mat, W.shape, W.surf0, W.top, root, W.wat, W.gem, W.stone, (c, r) => r * WW + c, newCanvas]; },
    give: 'surfaceLayerJS, setT: v => { T = v; stoneTiles.clear(); }',
    views: [[46, 0, 29, 105, 125], [32, 770, 812, 100, 125], [56, 855, 880, 100, 118], [17.333333333333332, 200, 275, 105, 150]],
    draw: (P, v) => { P.setT(v[0]); P.surfaceLayerJS(...v, 12345.6, { dc: 22, dr: 121, dt: 3, tool: 0 }); } },
  sky: {
    helpers: [/const seededR = seed => [^\n]*\n/, /const mixHex = \(h, to, t\) => [^\n]*\n[^\n]*\n/],
    pre: 'let T = 0; const TCAP = 56, SKY = 80; const dropCanvas = () => {}; const S = { seed: 7, rain: 0 };',
    names: ['Q', 'text', 'TNOW', 'WW', 'newCanvas'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, newCanvas],
    give: 'skyLayerJS, SKYC, setT: v => { T = v; }',
    views: [[46, 1280, 720, 0, 104, 0, 0], [32, 1280, 720, 211.5, 98.25, 17.3, 0], [56, 1568, 882, 600.125, 60, 431.9, 0.4], [17.333333333333332, 1280, 720, 820, 120, 2.5, 1]],
    draw: (P, v) => { const [s, W, H, x, y, d, st] = v; P.setT(s); P.SKYC.drift = d; P.skyLayerJS(0, s, W, H, x, y, st); } },
  gnome: {
    helpers: [/  const HEROES = \{[\s\S]*?\n  \};\n/, /  const heroLook = who => [^\n]*\n/, /  const TAIL_BANDS = [^\n]*\n/, /  function catTail\(c, x0, y0, dir, wag\) \{[\s\S]*?\n  \}\n/,
              /  const tailWag = now => [^\n]*\n[^\n]*\n/, /  const KIT = \{ shoes: 1[^\n]*\n/, /  function gnomeJS\(c, x, y, u, d, ready[^\n]*\n[\s\S]*?\n  \}\n/],
    pre: 'const S = { hero: "dad", g: { kit: 0, swim: false, under: false }, tail: null }; const loverAt = () => {};',
    noregion: true,
    names: ['Q', 'text', 'TNOW', 'WW'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW],
    give: 'gnomeJS, S',
    views: JSON.parse(fs.readFileSync(new URL('gnome-cases.json', import.meta.url), 'utf8')),
    draw: (P, v) => { const [x, y, u, d, ready, moving, now, diving, lamp, cheer, swim, t, hero, shod, finned] = v;
      P.S.hero = ['dad', 'mom', 'girl', 'boy'][hero]; P.S.g = { kit: (shod ? 1 : 0) | (finned ? 2 : 0), swim: finned, under: false };
      const ctx = P.ctx(); P.gnomeJS(ctx, x, y, u, d, ready, moving, now, diving, false, lamp, cheer, swim ? { swim: true, stroke: swim === 2, t } : null, null); } },
  side: {
    helpers: [/  const HEROES = \{[\s\S]*?\n  \};\n/, /  const heroLook = who => [^\n]*\n/, /  const TAIL_BANDS = [^\n]*\n/, /  function catTail\(c, x0, y0, dir, wag\) \{[\s\S]*?\n  \}\n/,
              /  const tailWag = now => [^\n]*\n[^\n]*\n/, /  const KIT = \{ shoes: 1[^\n]*\n/, /  function gnomeProfileJS\(c, x, y, u, face[^\n]*\n[\s\S]*?\n  \}\n/],
    pre: 'const S = { hero: "dad", g: { kit: 0, swim: false, under: false }, tail: null };',
    noregion: true,
    names: ['Q', 'text', 'TNOW', 'WW'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW],
    give: 'gnomeProfileJS, S',
    views: JSON.parse(fs.readFileSync(new URL('side-cases.json', import.meta.url), 'utf8')),
    draw: (P, v) => { const [x, y, u, face, moving, ground, vy, now, diving, swim, hero, shod, finned] = v;
      P.S.hero = ['dad', 'mom', 'girl', 'boy'][hero]; P.S.g = { kit: (shod ? 1 : 0) | (finned ? 2 : 0), swim: finned, under: false };
      P.gnomeProfileJS(P.ctx(), x, y, u, face, moving, ground, vy, now, diving, swim ? { swim: true, stroke: swim === 2, t: now } : null, null); } },
  dark: {
    helpers: [],
    pre: 'const S = { lamps: [], items: [] }; const CAVEFX = { lights: [] }; const surf0i = null;'
       + ' let imgData = null; const darkCv = { width: 0, height: 0, pixels: (sw, sh) => { const out = []; for (let j = 0; j < sh; j++) for (let k = 0; k < sw; k++) { const o = (j * darkCv.width + k) * 4; out.push(imgData.data[o], imgData.data[o + 1], imgData.data[o + 2], imgData.data[o + 3]); } return out; } };'
       + ' const darkCtx = { putImageData: d => { imgData = d; } };'
       + ' function darkImg(w, h) { darkCv.width = w; darkCv.height = h; imgData = { data: new Uint8ClampedArray(w * h * 4) }; return imgData; }',
    names: ['Q', 'text', 'TNOW', 'WW', 'WH', 'top', 'surf0', 'setS'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, WH, W.top, W.surf0],
    give: 'darkLayerJS, S',
    views: [[46, 0, 29, 108, 126, 12.5, 119.55], [32, 120, 162, 115, 140, 140.3, 128.2], [56, 500, 525, 125, 141, 512, 134], [17.333333333333332, 760, 835, 130, 175, 790.7, 150.1]],
    setup: P => { const S0 = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')); P.S.lamps = S0.lamps; P.S.items = S0.items; },
    draw: (P, v) => P.darkLayerJS(...v) },
  fixtures: {
    helpers: [/const F_LADDER = 1[^\n]*\n/],
    pre: 'const S = { greats: [] }; const ladderTree = (c, r) => S.greats.find(G => G.kind === 30 && c === G.x && r < G.foot && r >= G.foot - Math.max(...G.limbs.map(l => l.y)) - 1);',
    names: ['Q', 'text', 'TNOW', 'WW', 'fix', 'at'], args: () => [new URLSearchParams(''), async () => '', () => 0, WW, W.fix, (c, r) => r * WW + c],
    give: 'fixturesLayerJS, S',
    setup: P => { P.S.greats = JSON.parse(fs.readFileSync(new URL('S.json', REF), 'utf8')).greats; },
    views: [[46, 120, 150, 112, 140], [32, 300, 345, 20, 60], [56, 50, 80, 30, 125], [17.333333333333332, 300, 375, 25, 110]],
    draw: (P, v) => P.fixturesLayerJS(...v) },
};
const part = PARTS[PART]; if (!part) throw new Error('no part ' + PART + ' (' + Object.keys(PARTS).join(', ') + ')');
const HELP = part.helpers.map(grab).join('').replace('Math.max(0, (v - 0.12) / 0.88) ** 1.3', 'Math.pow(Math.max(0, (v - 0.12) / 0.88), 1.3)');   // (** is not Math.pow: given fdlibm's pow too)
// (the page's Math.sin and cos as fdlibm works them, as arbor's sine and cosine: V8's own differ from fdlibm in the last bit now and then;
// and Math.pow as fdlibm's, as arbor's fpow: V8's is the platform's own, on macOS a last bit apart from fdlibm's one time in eleven;
// atan and atan2 as fdlibm's, as arbor's arctan and arctan2: V8's on arm64 a last bit apart now and then, likely its compiler's fused multiply-adds)
Math.sin = fdl.sin; Math.cos = fdl.cos; Math.pow = fdl.pow; Math.atan = fdl.atan; Math.atan2 = fdl.atan2;
const P = new Function(...part.names, `let ctx = null; const kept = (k, d) => d; ${part.pre || ''}\n${HELP}\n${part.extra ? grab(part.extra).replace('const roll = () => { const n = CDICE.cur[0], v = CDICE.buf[n]; CDICE.cur[0] = n + 1 >= 1024 ? 0 : n + 1; return v; };', 'const roll = () => seededR(1013)(DICE.k++ % 1000000);') : ''}\n${part.noregion ? '' : region(part.region || PART)}\n${part.code ? part.code() : ''}\nreturn { ${part.give}, setCtx: g => { ctx = g; }, ctx: () => ctx };`)(...part.args());
if (part.setup) part.setup(P);
// ---- arbor's
const X = (await WebAssembly.instantiate(await WebAssembly.compile(fs.readFileSync(WASM)))).exports;
const t0 = performance.now(); let l = X.main(...(part.mainArgs ? part.mainArgs() : [])); const ms = performance.now() - t0;
const arbor = []; while (!X.list_is_null(l)) { let f = X.list_head(l); const xs = []; while (!X.list_is_null(f)) { xs.push(X.box_float(X.list_head(f))); f = X.list_tail(f); } arbor.push(xs); l = X.list_tail(l); }
let bad = 0;
part.views.forEach((v, n) => {
  const a = recorder(); P.setCtx(a.g); part.draw(P, v);
  const b = recorder(); SUBS.clear(); replay(b.g, (part.pairs ? arbor[2 * n] : arbor[n]) || []);
  const A = a.log, B = b.log; let k = 0; while (k < A.length && k < B.length && JSON.stringify(A[k]) === JSON.stringify(B[k])) k++;
  const ok = k === A.length && k === B.length; if (!ok) bad++;
  console.log(`view ${JSON.stringify(v)}: the page ${A.length} calls, arbor ${B.length}: ${ok ? 'every call the same' : 'first differs at ' + k}`);
  if (part.pairs) { const pa = JSON.stringify(part.pairs(P)), pb = JSON.stringify(arbor[2 * n + 1] || []); if (pa !== pb) { bad++; console.log('  and their second lists differ: page', pa.slice(0, 300), 'arbor', pb.slice(0, 300)); } else console.log('  and their second lists the same (' + (arbor[2 * n + 1] || []).length + ' numbers)'); }
  if (process.env.OPS) { const c = {}; for (const e of A) c[e.op] = (c[e.op] || 0) + 1; const pics = A.filter(e => e.op === 'drawImage').map(e => (PICS.get(e.img) || []).length);
    console.log('  ops', JSON.stringify(c), pics.length ? 'pictures of ' + pics.join(', ') + ' calls' : '');
    if (process.env.OPS === 'fills') { const f = {}; for (const e of A) if (e.op === 'fill' && typeof e.fill === 'string') f[e.fill] = (f[e.fill] || 0) + 1; console.log('  fills', JSON.stringify(f)); } }
  if (!ok) { console.log('  page :', String(JSON.stringify(A[k])).slice(0, 400)); console.log('  arbor:', String(JSON.stringify(B[k])).slice(0, 400));
    const pa = A[k] && PICS.get(A[k].img), pb = B[k] && PICS.get(B[k].img);
    if (pa && pb) { let j = 0; while (j < pa.length && j < pb.length && JSON.stringify(pa[j]) === JSON.stringify(pb[j])) j++;
      console.log(`  (the pictures: the page's ${pa.length} calls, arbor's ${pb.length}, first differs at ${j})`);
      const where = (x, y, at = '') => { if (JSON.stringify(x) === JSON.stringify(y)) return null; if (x && y && typeof x === 'object' && typeof y === 'object') { for (const k of new Set([...Object.keys(x), ...Object.keys(y)])) { const w = where(x[k], y[k], at + '.' + k); if (w) return w; } } return at + ': page ' + JSON.stringify(x) + ', arbor ' + JSON.stringify(y); };
      console.log('    ' + String(where(pa[j], pb[j])).slice(0, 600)); } }
});
console.log(`(arbor's main, every view: ${ms.toFixed(1)} ms)`);
process.exit(bad ? 1 : 0);
