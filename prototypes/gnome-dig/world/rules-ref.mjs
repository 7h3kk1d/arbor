// gnome-dig/world: the original Hazel's Wind, Boulder and Pickup steps (hazeljs, a comparison tool: never arbor's runtime) on
// n states each, made by chance exactly as world/gnome/checkRules makes them; prints the same three digests.
//   node world/rules-ref.mjs SEED N
import Hazel from 'hazeljs';
import { readFileSync } from 'node:fs';
import * as fdl from './fdlibm.mjs';
const dir = process.env.HOME + '/Projects/hazeljs-examples/world/rules/';
const read = f => readFileSync(dir + f, 'utf8').replace(/\s+$/, '');
// Hazel's sin is the host's Math.sin, which JavaScript leaves unspecified (V8 uses glibc's); arbor's sine is fdlibm's, the same
// everywhere, so the comparison runs Hazel with fdlibm's sin and cos too
Math.sin = fdl.sin; Math.cos = fdl.cos; Math.atan = fdl.atan;
const r = Hazel.runProgram({ preamble: read('preamble.hz'), modules: ['Wind', 'Boulder', 'Pickup', 'Fly', 'Tail', 'Ride', 'Jelly', 'Bunny', 'Frog', 'Bird', 'Rivers', 'Path', 'Folk', 'Plan', 'World', 'Beavers'].map(name => ({ name, text: read(name + '.hz') })),
  tail: '(wind = Wind.step, boulder = Boulder.step, pickup = Pickup.step, fly = Fly.step, tail = Tail.step, ride_pre = Ride.pre, ride_post = Ride.post, jelly = Jelly.step, bunny = Bunny.step, frog = Frog.step, bird = Bird.step, swim = Bird.swim, rivers_hold = Rivers.hold, rivers_pump = Rivers.pump, rivers_starts = Rivers.starts, rivers_next = Rivers.next, rivers_rain = Rivers.rain, rivers_dry = Rivers.dry, way = Path.way, folk_walk = Folk.walk, folk_squirrel = Folk.squirrel, folk_bug = Folk.bug, folk_hawk = Folk.hawk, plan_order = Plan.order, plan_trees = Plan.trees, plan_nearest = Plan.nearest, plan_chunk = Plan.chunk, beavers_step = Beavers.step, roots = World.roots, threads = World.threads, beaver = World.beaver, water_row = World.water_row, ground = World.ground, village = World.village, furnish = World.furnish, limbs = World.limbs, styles = World.styles, greet = World.greet)' });
if (!r.ok) { console.log('did not build', JSON.stringify(r.errors).slice(0, 800)); process.exit(1); }
const H = r.value;
if (process.env.BEAVER1) {
  // World.beaver alone, on the states world/gnome/checkBeaver (and gnome-ref.mjs BEAVER=1, plain.js's) makes
  const [seed = '42', N = '10000'] = process.argv.slice(2), n = +N, per = 32;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const b = v => (v ? 1 : 0), mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
  let h = -2128831035;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m;
    const lodge = 100 + pick(0, 600), col = k => lodge - 40 + pick(k, 81);
    const list = (k, len) => [col(k), col(k + 1), col(k + 2)].slice(0, len);
    const trees = list(1, pick(4, 4)), piles = list(5, pick(8, 4)), fallen = list(9, pick(12, 4));
    const anyCol = k => (pick(k, 3) === 0 ? -1 : col(k + 1));
    const bv = { x: lodge * 100 - 4000 + pick(15, 8001), face: pick(16, 2) === 0 ? -1 : 1, job: pick(17, 8), t: pick(18, 90), tree: anyCol(19), lodge,
      dam: lodge + pick(21, 61) - 30, felled: -1, laid: false, cut: false };
    const o = H.beaver(bv, trees, piles, fallen);
    for (const v of [o.x, o.face, o.job, o.t, o.tree, o.lodge, o.dam, o.felled, b(o.laid), b(o.cut)]) h = mix(h, v);
  }
  console.log(`"${h}"`); process.exit(0);
}
if (process.env.BITS) {
  // World's tables and layouts, as world/gnome/checkWorldBits
  const [seed = '42', N = '400'] = process.argv.slice(2), n = +N;
  const rs = new Array(n * 12); let s = +seed; for (let k = 0; k < n * 12; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0);
  const text = (h, t) => mix([...Buffer.from(t, 'utf8')].reduce(mix, h), -1);
  const list = (h, l, f) => mix(l.reduce(f, h), -1);
  let h = -2128831035;
  for (let k = 0; k <= 10; k++) { const g = H.ground(k); h = mix([g.dig, g.pores, g.flow, g.cling, g.color].reduce(mix, text(mix(h, g.kind), g.name)), 0); }
  for (let k = 0; k <= 12; k++) for (let w = 4; w <= 12; w++) h = list(h, H.furnish(k, w), (a, t) => [t.kind, t.at, t.w].reduce(mix, a));
  h = list(h, H.styles, (a, x) => [x.roof, x.walls, x.roofc, x.trim, x.clad, x.win, x.more].reduce(mix, text(text(a, x.name), x.latin)));
  for (let i = 0; i < n; i++) {
    const pick = (k, m) => Math.floor(rs[i * 12 + k] / 7) % m;
    h = list(h, H.village(100 + pick(0, 400), 120 + pick(1, 20), pick(2, 2), pick(3, 100000)), (a, r) => [r.kind, r.x, r.y, r.w, r.h, r.up].reduce(mix, a));
    h = list(h, H.limbs(30 + pick(4, 2), 60 + pick(5, 50), pick(6, 100000)), (a, l) => [l.y, l.side, l.len, l.house, b(l.bridge)].reduce(mix, a));
    const t = H.greet(pick(7, 1000), pick(8, 3), pick(9, 4), pick(10, 40), pick(11, 12), pick(11, 12) + pick(10, 5));
    h = text(text(h, t.name), t.line);
  }
  console.log(`"${h}"`); process.exit(0);
}
if (process.env.ROOTS) {
  // World.roots and World.threads, as world/gnome/checkRoots
  const [seed = '42', N = '200'] = process.argv.slice(2), n = +N;
  const rs = new Array(n * 6); let s = +seed; for (let k = 0; k < n * 6; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
  const segs = (h, l) => mix(l.reduce((a, x) => [x.x0, x.y0, x.x1, x.y1, x.w].reduce(mix, a), h), -1);
  let h = -2128831035, count = 0;
  for (let i = 0; i < n; i++) {
    const pick = (k, m) => Math.floor(rs[i * 6 + k] / 7) % m;
    const x = pick(0, 89000) + 300, row = 110 + pick(1, 30);
    const r = H.roots(x, row, 80 + pick(2, 60), pick(3, 100000)), t = H.threads(x, row, pick(4, 100000));
    h = segs(segs(h, r), t); count += r.length + t.length;
  }
  if (process.env.SHOW) console.error(count + ' segments');
  console.log(`"${h}"`); process.exit(0);
}
if (process.env.BEAVERS) {
  // the beavers' step, as world/gnome/checkBeavers: the page's objects, linked as the page links them, which Hazel's Act writes into
  const [seed = '42', N = '20', K = '300'] = process.argv.slice(2), n = +N, k = +K, per = 200;
  const rs = new Array(n * per); let s = +seed; for (let j = 0; j < n * per; j++) { s = (s * 48271) % 2147483647; rs[j] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0), dv = new DataView(new ArrayBuffer(8));
  const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
  let h = -2128831035;
  const TRACE = process.env.TRACE ? readFileSync(process.env.TRACE, 'utf8').trim().split('\n').map(Number) : null;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (kk, m) => Math.floor(rs[base + kk] / 7) % m, u = kk => pick(kk, 1000000) / 1000000;
    const lodge = 40 + pick(0, 100);
    const trees = Array.from({ length: 12 }, (_, j) => { const kk = 10 + 8 * j;
      return { x: lodge - 40 + pick(kk, 80), alive: pick(kk + 1, 4) !== 0, grow: u(kk + 2) * 1.5, keep: pick(kk + 3, 6) === 0, fallAt: 0, fallDir: 1,
        regrow: 1 + pick(kk + 4, 60), logs: pick(kk + 5, 6) === 0 ? 1 : 0, logsMax: 4, pileSeed: 0, cut: pick(kk + 6, 3), pieces: 2 + pick(kk + 7, 4) }; });
    const d0 = lodge - 10 + pick(120, 20), d1 = lodge - 10 + pick(121, 20);
    const dams = [{ at: d0, logs: pick(122, 40), ri: 0 }, { at: d1, logs: pick(123, 40), ri: pick(124, 2) }];
    const rivers = [{ natural: 40 + pick(125, 5), bank: 30 + pick(126, 5), level: 40, di: 0 }, { natural: 42, bank: 35 + pick(127, 10), level: 42, di: pick(128, 2) }];
    for (const d of dams) d.river = rivers[d.ri]; for (const r of rivers) r.dam = dams[r.di];
    const beavers = [0, 1, 2].map(j => { const kk = 130 + 5 * j;
      return { b: { x: lodge * 100 + pick(kk, 2000) - 1000, face: 1, job: 0, t: pick(kk + 1, 30), tree: -1, lodge, dam: pick(kk + 2, 2) === 0 ? d0 : d1, felled: -1, laid: false, cut: false } }; });
    const clock = { frame: 1000 + pick(150, 5000), damAt: pick(151, 3000) };
    // (BEAVERS=js: the page's default, beaversStepJS, its lines as app.js has them, with Hazel's World.beaver and water_row)
    const lying = t => !t.alive && t.cut < t.pieces, level = d => { const R = d.river; R.level = R.dam ? H.water_row(R.natural, R.bank, R.dam.logs) : R.natural; };
    const stepJS = () => {
      for (const B of beavers) { const lodge = B.b.lodge, by = t => Math.abs(t.x - lodge) <= 36;
        const near = trees.filter(t => t.alive && t.grow >= 1 && !t.keep && by(t)).map(t => t.x);
        const piles = trees.filter(t => t.logs > 0 && by(t)).map(t => t.x), fallen = trees.filter(t => lying(t) && by(t)).map(t => t.x);
        const b2 = H.beaver(B.b, near, piles, fallen);
        if (b2.felled >= 0) { const t = trees.find(t => t.x === b2.felled && t.alive); if (t) { t.alive = false; t.fallAt = clock.frame; t.fallDir = b2.face; t.regrow = 90 * 60; t.cut = 0; t.logsMax = t.pieces; t.pileSeed = clock.frame; } }
        if (b2.cut) { const t = trees.find(t => t.x === b2.tree && lying(t)); if (t) { t.cut++; t.logs++; } }
        if (b2.job === 3 && B.b.job !== 3) { const t = trees.find(t => t.x === b2.tree && t.logs > 0); if (t) t.logs--; }
        if (b2.laid) { const d = dams.find(d => Math.abs(d.at - b2.dam) <= 2); if (d) { d.logs = Math.min(d.logs + 1, 40); level(d); } }
        B.b = b2; }
      if (clock.frame - clock.damAt > 60 * 60) { clock.damAt = clock.frame; for (const d of dams) if (d.logs > 0) { d.logs--; level(d); } }
      for (const t of trees) if (!t.alive && --t.regrow <= 0) { t.alive = true; t.grow = 0.15; } };
    for (let j = 0; j < k; j++) {
      if (process.env.BEAVERS === 'js') stepJS(); else H.beavers_step(clock, trees, dams, beavers);
      h = mix(mix(h, clock.frame), clock.damAt);
      for (const t of trees) { h = mix(mix(mix(h, t.x), b(t.alive)), b(t.keep)); h = mixF(h, t.grow); h = [t.fallAt, t.fallDir, t.regrow, t.logs, t.logsMax, t.pileSeed, t.cut, t.pieces].reduce(mix, h); }
      for (const d of dams) h = [d.at, d.logs, d.ri].reduce(mix, h);
      for (const r of rivers) h = [r.natural, r.bank, r.level, r.di].reduce(mix, h);
      for (const { b: x } of beavers) h = [x.x, x.face, x.job, x.t, x.tree, x.lodge, x.dam, x.felled, b(x.laid), b(x.cut)].reduce(mix, h);
      if (TRACE && TRACE[j] !== h) { console.log(`step ${j}: arbor ${TRACE[j]}, Hazel ${h}`);
        console.log(JSON.stringify({ clock, trees, dams: dams.map(d => ({ at: d.at, logs: d.logs, ri: d.ri })), rivers: rivers.map(r => ({ natural: r.natural, bank: r.bank, level: r.level, di: r.di })), beavers: beavers.map(x => x.b) }));
        process.exit(1); }
      clock.frame += 30;
    }
  }
  console.log(`"${h}"`); process.exit(0);
}
if (process.env.PLAN) {
  // Plan's four, as world/gnome/checkPlan
  const [seed = '42', N = '300'] = process.argv.slice(2), n = +N, per = 300;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
  const ints = (h, l) => mix(l.reduce(mix, h), -1);
  const parts = (h, l) => mix(l.reduce((a, p) => { a = mix(mix(a, p.c), p.r); for (const ch of Buffer.from(p.what, 'utf8')) a = mix(a, ch); return a; }, h), -1);
  const o = -2128831035; let ho = o, ht = o, hn = o, hc = o;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m, u = k => pick(k, 1000000) / 1000000;
    const nt = pick(0, 9), kinds = ['gem', 'shoes', 'good', 'super', 'gem', 'lantern', 'gem', 'gem'];
    const things = Array.from({ length: nt }, (_, j) => ({ x: pick(1 + 3 * j, 200), y: pick(2 + 3 * j, 60), kind: kinds[(pick(3 + 3 * j, 8) + j) % 8] }));
    const ord = H.plan_order(things, pick(30, 200), pick(31, 60));
    const ng = pick(40, 4);
    const limb = k => ({ y: 2 + pick(k, 20), side: pick(k + 1, 2) === 0 ? -1 : 1, len: 2 + pick(k + 2, 6), house: pick(k + 3, 200) - 50 });
    const greats = Array.from({ length: ng }, (_, j) => { const k = 41 + 30 * j;
      return { x: pick(k, 200), foot: 30 + pick(k + 1, 10), h: 12 + pick(k + 2, 15), kind: pick(k + 3, 3) === 0 ? 31 : 7, half: 1 + pick(k + 4, 2),
        limbs: Array.from({ length: pick(k + 25, 5) }, (_, m) => limb(k + 5 + 4 * m)) }; });
    const brs = [{ row: 30 + pick(170, 10) - 2 - pick(171, 20), x0: pick(172, 200), x1: pick(172, 200) + 3 + pick(173, 8) }, { row: 25 + pick(174, 10), x0: pick(175, 200), x1: pick(175, 200) + 4 }];
    const tr = H.plan_trees(greats, brs, pick(176, 200) + u(177));
    const targets = Array.from({ length: pick(179, 12) }, (_, m) => ({ c: pick(180 + 2 * m, 40), r: pick(181 + 2 * m, 30) }));
    const nr = H.plan_nearest(targets, pick(178, 40), pick(205, 30));
    const w = 3 + pick(210, 6), hg = 2 + pick(211, 5);
    const lefts = Array.from({ length: w * hg }, (_, k) => pick(220 + k, 3) === 0 ? pick(221 + k, 20) : 0);
    const ch = H.plan_chunk(lefts, w, pick(212, w), pick(213, hg), u(214));
    ho = ints(ho, ord); ht = parts(ht, tr); hn = ints(hn, nr); hc = mix(hc, ch);
  }
  console.log(`"order ${ho} trees ${ht} nearest ${hn} chunk ${hc}"`); process.exit(0);
}
if (process.env.FOLK) {
  // Folk's four, as world/gnome/checkFolk
  const [seed = '42', N = '500'] = process.argv.slice(2), n = +N, per = 700;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0), dv = new DataView(new ArrayBuffer(8));
  const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
  const fs = (h, l) => l.reduce(mixF, h);
  const o = -2128831035; let hw = o, hi = o, hk = o, hq = o;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m, u = k => pick(k, 1000000) / 1000000, fl = pick;
    const seed0 = fl(0, 2000000000), gx = 10 + u(1) * 30, gy = 5 + u(2) * 10;
    const vx = gx + (u(3) - 0.5) * 10;
    const v = { x: vx, y: 6 + u(4), face: pick(5, 2) === 0 ? -1 : 1, mode: fl(6, 3), timer: fl(7, 4) - 1, to: vx + (u(8) - 0.5) * 6, step: fl(9, 50), busy: pick(10, 2) === 0, fresh: pick(11, 5) === 0 };
    const c0 = Math.floor(vx) - 3;
    const wo = H.folk_walk(v, vx - u(12) * 4, vx + u(13) * 4, pick(14, 6) === 0, pick(15, 2) === 0, c0, [16, 17, 18, 19, 20, 21, 22].map(k => 6 + u(k)), seed0);
    hw = fs(hw, [wo.x, wo.y, wo.face, wo.mode, wo.timer, wo.to, wo.step, wo.s]);
    const ix = gx + (u(30) - 0.5) * 6;
    const bug = { x: ix, y: gy + (u(31) - 0.5) * 4, vx: (u(32) - 0.5) * 0.1, vy: (u(33) - 0.5) * 0.1, tx: ix + (u(34) - 0.5) * 3, ty: gy + (u(35) - 0.5) * 3,
      wait: fl(36, 4) - 1, rest: pick(37, 4) === 0 ? fl(38, 5) : 0, land: pick(39, 2) === 0, face: pick(40, 2) === 0 ? -1 : 1,
      gone: pick(41, 6) === 0 ? fl(42, 2000) : 0, kind: fl(43, 3), id: fl(44, 100), hx: ix + (u(45) - 0.5) * 4, hy: gy + u(46), hw: 1 + u(47) * 2 };
    const flowers = pick(48, 3) === 0 ? [] : [{ x: fl(49, 50), ly: 6 + u(50) }, { x: fl(51, 50), ly: 6 + u(52) }];
    const bo = H.folk_bug(bug, gx, gy, fl(53, 3000), flowers, seed0);
    hi = fs(mix(fs(hi, [bo.x, bo.y, bo.vx, bo.vy, bo.tx, bo.ty, bo.wait, bo.rest]), b(bo.land)), [bo.face, bo.gone, bo.s]);
    const hx = gx + (u(60) - 0.5) * 30;
    const hk0 = { x: hx, y: 2 + u(61) * 4, cx: hx + (u(62) - 0.5) * 10, a: u(63) * 6.3, r: 4 + u(64) * 4, face: 1, wait: fl(65, 4) - 1, mode: fl(66, 3),
      x0: hx - u(67) * 5, y0: 2 + u(68) * 3, x1: hx + u(69) * 5, y1: 2 + u(70) * 3, t: u(71), dur: 30 + u(72) * 50, next: fl(73, 3) };
    const hc0 = Math.floor(hk0.cx) - 4, gs = [74, 75, 76, 77, 78, 79, 80, 81, 82].map(k => 7 + u(k));
    const greats = pick(83, 3) === 0 ? [] : [{ x: hx + (u(84) - 0.5) * 70, foot: 7 + u(85), h: 8 + u(86) * 6 }, { x: hx + (u(87) - 0.5) * 70, foot: 7, h: 10 }];
    const ho = H.folk_hawk(hk0, gx, gy, hc0, gs, 4 + u(88), greats, seed0);
    hk = mixF(mix(mix(fs(hk, [ho.x, ho.y, ho.cx, ho.a, ho.face, ho.wait, ho.mode, ho.x0, ho.y0, ho.x1, ho.y1, ho.t, ho.dur, ho.next, ho.rest]), b(ho.call)), 0), ho.s);
    const np = 2 + pick(100, 79);
    const point = m => ({ x: gx + (u(200 + 2 * m) - 0.5) * 14, y: gy + (u(201 + 2 * m) - 0.5) * 9 });
    const nbs = m => { const l = []; if (pick(400 + m, 3) === 0) l.push(pick(500 + m, np)); if (m > 0) l.push(m - 1); if (m + 1 < np) l.push(m + 1); return l; };
    const ptc = [], nbc = [];
    for (let c = 0; c < np; c += 32) { ptc.push([]); nbc.push([]); for (let j = 0; j < 32 && c + j < np; j++) { ptc[ptc.length - 1].push(point(c + j)); nbc[nbc.length - 1].push(nbs(c + j)); } }
    const at = fl(101, np);
    const sq = { at, to: pick(102, 3) === 0 ? at : fl(103, np), prev: fl(104, np), f: u(105), wait: fl(106, 3), sat: pick(107, 3) === 0, acorn: pick(108, 2) === 0 };
    const so = H.folk_squirrel(sq, ptc, nbc, gx + (u(109) - 0.5) * 8, gy + (u(110) - 0.5) * 6, seed0);
    hq = mixF(mix(mix(mix(mix(fs(hq, [so.at, so.to, so.prev, so.f, so.wait]), b(so.sat)), b(so.acorn)), b(so.scared)), b(so.scold)), so.s);
  }
  console.log(`"walk ${hw} bug ${hi} hawk ${hk} squirrel ${hq}"`); process.exit(0);
}
if (process.env.PATH_) {
  // the speed run's A*, as world/gnome/checkPath
  const [seed = '42', N = '200'] = process.argv.slice(2), n = +N;
  const rs = new Array(n * 4000); let s = +seed; for (let k = 0; k < n * 4000; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
  let h = -2128831035, found = 0, len = 0;
  for (let i = 0; i < n; i++) {
    const base = i * 4000, pick = (k, m) => Math.floor(rs[base + k] / 7) % m;
    const w = 16 + pick(0, 24), ht = 12 + pick(1, 14);
    const tile = k => { const kind = pick(100 + 3 * k, 20), flags = pick(101 + 3 * k, 8);
      return kind < 3 ? 0 : kind < 11 ? 8000 + flags % 4 : kind < 13 ? 12800 + flags % 4 : kind < 14 ? 320000 + flags % 4 : 8 * (1000 + 1000 * (1 + pick(102 + 3 * k, 4))) + 4 + flags % 4; };
    const codes = Array.from({ length: w * ht }, (_, k) => tile(k));
    const way = H.way(codes, w, ht, pick(2, w * ht), pick(3, w * ht), [pick(4, w * ht), pick(5, w * ht)], pick(6, 4) === 0 ? 40 : 5000);
    for (const x of way) h = mix(h, x); h = mix(h, 0) - 1 | 0; if (way.length) { found++; len += way.length; }
  }
  if (process.env.SHOW) console.error(`${found} of ${n} found a way, ${len} tiles`);
  console.log(`"${h}"`); process.exit(0);
}
if (process.env.RIVERS) {
  // Rivers' six functions, as world/gnome/checkRivers
  const [seed = '42', N = '2000'] = process.argv.slice(2), n = +N, per = 64;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0), dv = new DataView(new ArrayBuffer(8));
  const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
  let h = -2128831035;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m, u = k => pick(k, 1000000) / 1000000;
    const wat = k => pick(k, 4) === 0 ? 0 : pick(k, 4) === 1 ? 1 : Math.fround(u(k + 1));
    const level = 10 + pick(0, 5);
    const cell = k => ({ r: 8 + pick(k, 8), w: pick(k + 1, 3) === 0 ? ((8 + pick(k, 8)) >= level ? 1 : 0) + u(k + 2) * 0.0002 : wat(k + 1) });
    const hold = H.rivers_hold([1, 4, 7, 10].map(cell), level);
    const pump = H.rivers_pump([wat(13), wat(15), Math.fround(u(17) * 0.005), 0]);
    const st = H.rivers_starts(pick(18, 2) === 0 ? 0 : 30, pick(19, 1000), pick(20, 1000));
    const nx = H.rivers_next(pick(21, 100000), u(22));
    const drop = k => ({ i: pick(k, 4), pores: pick(k + 1, 2) === 0 ? 0 : u(k + 1), w: wat(k + 2), land: pick(k + 3, 4) !== 0, j: 4 + pick(k + 4, 3), open: pick(k + 5, 3) !== 0, wj: wat(k + 5) });
    const rain = H.rivers_rain([23, 29, 35, 41, 47].map(drop));
    const col = k => ({ has: pick(k, 4) !== 0, pores: pick(k + 1, 2) === 0 ? 0 : 0.3, w: wat(k + 1), up: pick(k + 2, 3) !== 0, wj: pick(k + 3, 2) === 0 ? Math.fround(u(k + 3) * 0.3) : wat(k + 3), river: pick(k + 4, 4) === 0 });
    const dry = H.rivers_dry([col(53), col(58)]);
    h = pump.reduce(mixF, hold.map(b).reduce(mix, h));
    h = mixF(mixF(mix(h, b(st)), nx.rain), nx.at);
    h = rain.reduce((a, x) => mixF(mixF(a, x.i), x.w), h);
    h = dry.reduce((a, x) => mixF(mixF(a, x.w), x.wj), h);
  }
  console.log(`"${h}"`); process.exit(0);
}
if (process.env.BIRDS) {
  // the songbird and the duck, as world/gnome/checkBirds
  const [seed = '42', N = '2000'] = process.argv.slice(2), n = +N, per = 80;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0), dv = new DataView(new ArrayBuffer(8));
  const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
  let hb = -2128831035, hs = hb;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m, u = k => pick(k, 1000000) / 1000000;
    const x = 3 + u(0) * 40;
    const pc = k => ({ i: pick(k, 9), x: x + (u(k + 1) - 0.5) * 24, y: 1 + u(k + 2) * 4 });
    const perches = [2, 5, 8, 11].slice(0, pick(1, 5)).map(pc);
    const bd = { jay: pick(14, 3) === 0, x, y: 3 + u(15) * 3, mode: pick(16, 3), face: pick(17, 2) === 0 ? -1 : 1, wait: pick(18, 30) - 3,
      peck: pick(19, 6) - 2, home: x + (u(20) - 0.5) * 9, hashome: pick(21, 3) !== 0, perch: pick(22, 10) - 1,
      hop: { on: pick(23, 3) === 0, x0: x - 0.2, x1: x + u(24) * 0.5, t: u(25) },
      fly: { x0: x - u(26) * 4, y0: 2 + u(27) * 3, x1: x + u(28) * 4, y1: 2 + u(29) * 3, t: u(30), dur: 30 + u(31) * 40, next: pick(32, 2) } };
    const gg = { x: x + (u(33) - 0.5) * 12, y: 3 + u(34) * 4 };
    const c0 = Math.trunc(x) - 1, rv = k => { const a = c0 + u(k) * 3; return { x0: a, x1: a + u(k + 1) }; };
    const wb = { at: { ok: pick(35, 5) !== 0, x: x + u(36), y: 2 + u(37) }, homey: 5 + u(38), land: 5 + u(39), c0, ww: 46,
      land3: [5 + u(40), 5 + u(41), 5 + u(42)], rivers: pick(43, 3) === 0 ? [rv(44)] : [], perches };
    const bo = H.bird(bd, gg, wb, { a: u(50), b: u(51), c: u(52), d: u(53), e: u(54), f: u(55) }), o = bo.bird, fl = o.fly;
    let h = mix(mix(mix(mix(mixF(mixF(mix(hb, b(o.jay)), o.x), o.y), o.mode), o.face), o.wait), o.peck);
    h = mix(mixF(mixF(mixF(mix(mix(mixF(h, o.home), b(o.hashome)), o.perch), o.hop.x0), o.hop.x1), o.hop.t), b(o.hop.on));
    hb = mix(mix([fl.x0, fl.y0, fl.x1, fl.y1, fl.t, fl.dur].reduce(mixF, h), fl.next), b(bo.call));
    const sw = { swan: pick(56, 3) === 0, x, tx: x + (u(57) - 0.5) * 4, face: pick(58, 2) === 0 ? -1 : 1, dab: pick(59, 5) - 1, wait: pick(60, 8) - 2 };
    const so = H.swim(sw, { x: x + (u(61) - 0.5) * 8, y: u(62) * 6, wet: pick(63, 3) === 0 }, { x: x - 2, w: 3 + u(64) * 3, level: 3 + u(65) },
      { a: u(66) * 0.05, b: u(67), c: u(68), d: u(69), e: u(70), f: u(71) }), q = so.bird;
    hs = mix(mix(mix(mix(mixF(mixF(mix(hs, b(q.swan)), q.x), q.tx), q.face), q.dab), q.wait), b(so.call));
  }
  console.log(`"bird ${hb} swim ${hs}"`); process.exit(0);
}
if (process.env.CRITTERS) {
  // the bunny and the frog, as world/gnome/checkCritters
  const [seed = '42', N = '2000'] = process.argv.slice(2), n = +N, per = 80;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0), dv = new DataView(new ArrayBuffer(8));
  const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
  const mixH = (h, p) => [p.x0, p.x1, p.y0, p.y1, p.t, p.dur, p.h].reduce(mixF, mix(h, b(p.on)));
  const mixJ = (h, p) => mix([p.x0, p.y0, p.x1, p.y1, p.t, p.dur, p.h].reduce(mixF, h), p.into);
  let hb = -2128831035, hf = hb;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m, u = k => pick(k, 1000000) / 1000000;
    const x = 3 + u(0) * 40;
    const bn = { x, home: x + (u(1) - 0.5) * 14, face: pick(2, 2) === 0 ? -1 : 1, wait: pick(3, 60) - 5, nib: pick(4, 80) - 10, ear: u(5) * 0.5, flee: pick(6, 2) === 0,
      hop: { on: pick(7, 3) === 0, x0: x - 1 + u(8), x1: x + 2 * u(9) - 1, y0: u(10) * 10, y1: u(11) * 10, t: u(12), dur: pick(13, 2) === 0 ? 16 : 22, h: pick(13, 2) === 0 ? 0.9 : 0.45 } };
    const gb = { x: x + (u(14) - 0.5) * 12, y: 4 + u(15) * 4, riding: pick(16, 4) === 0 };
    const c0 = Math.trunc(x) - 3;
    const land = [17, 18, 19, 20, 21, 22, 23].map(k => 6 + (u(k) - 0.5) * 3);
    const rv = k => { const a = c0 + u(k) * 7; return { x0: a, x1: a + u(k + 1) * 2 }; };
    const nr = pick(24, 3), rivers = nr === 0 ? [] : nr === 1 ? [rv(25)] : [rv(25), rv(27)];
    const bo = H.bunny(bn, gb, { c0, ww: 46, land, rivers }, { a: u(30), b: u(31) * 0.02, c: u(32), d: u(33), e: u(34), f: u(35) });
    hb = mixH(mix(mix(mixF(mix(mix(mix(mixF(mixF(hb, bo.x), bo.home), bo.face), bo.wait), bo.nib), bo.ear), b(bo.flee)), 0), bo.hop);
    const fx = 5 + u(40) * 10;
    const pads = pick(41, 3) === 0 ? [] : [[42, 43], [44, 45], [46, 47]].map(([a, c]) => ({ x: fx + (u(a) - 0.5) * 5, y: 3 + u(c) }));
    const bugs = [[48, 49], [50, 51]].map(([a, c]) => ({ x: fx + (u(a) - 0.5) * 2, y: 2.5 + u(c) * 1.5 }));
    const fr = { x: fx, y: 3 + u(52), mode: pick(53, 3), face: pick(54, 2) === 0 ? -1 : 1, wait: pick(55, 60) - 5, pad: pick(56, 3) === 0 ? -1 : pick(57, 3),
      jump: { x0: fx - 1, y0: 3 + u(58), x1: fx + u(59) * 2 - 1, y1: 3 + u(60), t: u(61), dur: 24 + pick(62, 5), h: 0.6 + u(63) * 0.2, into: pick(64, 2) === 0 ? 0 : 2 } };
    const gf = { x: fx + (u(65) - 0.5) * 12, y: 2 + u(66) * 3, wet: pick(67, 3) === 0 };
    const wf = { level: 3.2 + u(68) * 0.3, rx: fx - 4, rw: 6 + u(69) * 4, land: 2.5 + u(70), bank: fx - 4 + u(71), banky: 2.4 + u(72), pads, bugs, lick: pick(73, 2) === 0 };
    const fo = H.frog(fr, gf, wf, { a: u(74), b: u(75), c: u(76) * 0.01, d: u(77), e: u(78) }), o = fo.frog;
    hf = mix(mix(mix(mixJ(mix(mix(mix(mix(mixF(mixF(hf, o.x), o.y), o.mode), o.face), o.wait), o.pad), o.jump), b(fo.croak)), fo.ate), b(fo.plop));
  }
  console.log(`"bunny ${hb} frog ${hf}"`); process.exit(0);
}
if (process.env.RIDE) {
  // Clover's ride and the jellyfish, as world/gnome/checkRide
  const [seed = '42', N = '2000'] = process.argv.slice(2), n = +N, per = 64;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0), q = (a, d) => Math.trunc(a / d) + 0;
  const mixG = (h, o) => [o.x, o.y, o.vx, o.vy, o.face, b(o.ground), b(o.climb), b(o.swim), b(o.under), o.air, b(o.gear), o.tool, o.kit, o.dc, o.dr, o.dt, o.ev].reduce(mix, h);
  const mixC = (h, c) => [c.want, b(c.leapt), b(c.hop), b(c.leap), b(c.safe), c.sx, c.sy].reduce(mix, h);
  const mixP = (h, p) => [p.dx, b(p.up), b(p.down), b(p.jump), b(p.dig), b(p.dash)].reduce(mix, h);
  let hr = -2128831035, hj = hr;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m;
    const x = 330 + pick(0, 895340), y = 880 + pick(1, 206000);
    const tl = k => pick(k, 12) + 16 * (pick(k + 1, 4) === 0 ? 1 : 0) + 64 * (pick(k + 3, 5) === 0 ? 1 + pick(k + 4, 2) : 0);
    const row = k => tl(k) + 512 * tl(k + 5) + 262144 * tl(k + 10);
    const g = { x, y, vx: pick(2, 561) - 280, vy: pick(3, 541) - 270, face: pick(4, 2) === 0 ? -1 : 1, ground: pick(5, 2) === 1, climb: pick(6, 4) === 0,
      swim: pick(7, 4) === 0, under: pick(8, 6) === 0, air: pick(9, 700), gear: pick(10, 3) === 0, tool: pick(11, 4), kit: pick(12, 8),
      dc: pick(13, 3) - 1, dr: pick(14, 3) - 1, dt: pick(15, 30), ev: pick(50, 4) };
    const nr = { cx: q(x, 1000), cy: q(y - 1, 1000), r0: row(16), r1: row(17), r2: row(18), r3: row(19), r4: row(20) };
    const p = { dx: pick(36, 3) - 1, up: pick(37, 3) === 0, down: pick(38, 4) === 0, jump: pick(39, 5) === 0, dig: pick(40, 4) === 0, dash: pick(41, 4) === 0 };
    const c = { want: pick(42, 50), leapt: pick(43, 2) === 0, hop: pick(44, 3) === 0, leap: pick(45, 3) === 0, safe: pick(46, 3) !== 0, sx: pick(47, 90000), sy: pick(48, 20000) };
    const pr = H.ride_pre(g, p, c), po = H.ride_post(g, p, c, pick(51, 2) === 0, pick(52, 4) === 0);
    hr = mixC(mixG(mix(mixC(mix(mixP(hr, pr.pad), b(pr.leap)), pr.clover), b(po.back)), po.gnome), po.clover);
    const jo = H.jelly(g, nr, p, { vx: pick(53, 801) - 400, vy: pick(54, 801) - 400, beat: pick(55, 45), lean: pick(56, 901) - 450, face: pick(57, 2) === 0 ? -1 : 1 });
    hj = [jo.jelly.vx, jo.jelly.vy, jo.jelly.beat, jo.jelly.lean, jo.jelly.face].reduce(mix, mixG(hj, jo.gnome));
  }
  console.log(`"ride ${hr} jelly ${hj}"`); process.exit(0);
}
if (process.env.FLY) {
  // the carpet and the cat tail, as world/gnome/checkFly
  const [seed = '42', N = '2000'] = process.argv.slice(2), n = +N, per = 64;
  const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
  const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0, b = v => (v ? 1 : 0), q = (a, d) => Math.trunc(a / d) + 0;
  const mixG = (h, o) => [o.x, o.y, o.vx, o.vy, o.face, b(o.ground), b(o.climb), b(o.swim), b(o.under), o.air, b(o.gear), o.tool, o.kit, o.dc, o.dr, o.dt, o.ev].reduce(mix, h);
  let hf = -2128831035, ht = hf;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m;
    const x = 330 + pick(0, 895340), y = 880 + pick(1, 206000);
    const tl = k => pick(k, 12) + 16 * (pick(k + 1, 4) === 0 ? 1 : 0) + 64 * (pick(k + 3, 5) === 0 ? 1 + pick(k + 4, 2) : 0);
    const row = k => tl(k) + 512 * tl(k + 5) + 262144 * tl(k + 10), two = k => tl(k) + 512 * tl(k + 7);
    const g = { x, y, vx: pick(2, 561) - 280, vy: pick(3, 541) - 270, face: pick(4, 2) === 0 ? -1 : 1, ground: pick(5, 2) === 1, climb: pick(6, 4) === 0,
      swim: pick(7, 4) === 0, under: pick(8, 6) === 0, air: pick(9, 700), gear: pick(10, 3) === 0, tool: pick(11, 4), kit: pick(12, 8),
      dc: pick(13, 3) - 1, dr: pick(14, 3) - 1, dt: pick(15, 30), ev: 0 };
    const nr = { cx: q(x, 1000), cy: q(y - 1, 1000), r0: row(16), r1: row(17), r2: row(18), r3: row(19), r4: row(20), e0: two(21), e1: two(22), e2: two(23), e3: two(24), e4: two(25) };
    const p = { dx: pick(36, 3) - 1, up: pick(37, 3) === 0, down: pick(38, 4) === 0, jump: pick(39, 5) === 0, dig: pick(40, 4) === 0, dash: pick(41, 4) === 0 };
    const fo = H.fly(g, nr, p, { vx: pick(42, 1001) - 500, vy: pick(43, 801) - 400, face: pick(44, 2) === 0 ? -1 : 1 });
    hf = [fo.carpet.vx, fo.carpet.vy, fo.carpet.face].reduce(mix, mixG(hf, fo.gnome));
    const to = H.tail(g, p, { meter: pick(45, 60), fly: pick(46, 250), lift: pick(47, 20), flut: pick(48, 40), rep: pick(49, 30) });
    ht = [to.pad.dx, b(to.pad.up), b(to.pad.down), b(to.pad.jump), b(to.pad.dig), b(to.pad.dash), to.tail.meter, to.tail.fly, to.tail.lift, to.tail.flut, to.tail.rep].reduce(mix, mixG(ht, to.gnome));
  }
  console.log(`"fly ${hf} tail ${ht}"`); process.exit(0);
}
const [seed = '42', N = '2000'] = process.argv.slice(2), n = +N, per = 48;
const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
const dv = new DataView(new ArrayBuffer(8));
const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
const b = v => (v ? 1 : 0);
const kinds = ['climb', 'gear', 'carrot', 'carpet', 'tail', 'finder', 'cathead', 'jelly', 'shoes', 'flippers', 'climber', 'super', 'good'];
let hw = -2128831035, hb = hw, hp = hw;
for (let i = 0; i < n; i++) {
  const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m, u = k => rs[base + k] / 2147483647;
  const o = H.wind({ v: u(0) * 2 - 1, aim: u(1) * 2 - 1, next: pick(2, 2000), gust: u(3) - 0.5 }, pick(4, 2000), { a: u(5), b: u(6), c: u(7), d: u(8), e: u(9) });
  hw = mixF(mixF(mix(mixF(mixF(hw, o.wind.v), o.wind.aim), o.wind.next), o.wind.gust), o.now);
  const c = pick(10, 896), rr = pick(11, 208);
  const bo = H.boulder({ c, r: rr, oy: u(12), wob: pick(13, 50) - 1, falling: pick(14, 2) === 0 },
    { below: pick(15, 3) !== 0, below2: pick(16, 3) !== 0, wet: pick(17, 3) === 0, gx: c + u(18) * 3 - 1.5, gy: rr + u(19) * 3 - 0.5 });
  hb = [bo.boulder.c, bo.boulder.r].reduce(mix, hb); hb = mixF(hb, bo.boulder.oy);
  hb = [bo.boulder.wob, b(bo.boulder.falling), b(bo.wobble), b(bo.landed), b(bo.hit)].reduce(mix, hb);
  const mx = u(20) * 20, my = u(21) * 20;
  const me = { x: mx, y: my, hearts: pick(22, 6), gear: pick(23, 2) === 0, tool: pick(24, 4), kit: pick(25, 8), pack: pick(26, 2) === 0, carrots: pick(27, 5) };
  const things = [], hearts = [];
  for (let k = 30, left = pick(28, 4); left > 0; k += 4, left--) things.push({ x: mx + u(k) * 3 - 1.5, y: my + u(k + 1) * 3 - 2, kind: kinds[pick(k + 2, 13)], taken: pick(k + 3, 4) === 0 });
  for (let k = 0, left = pick(29, 4); left > 0; k += 3, left--) hearts.push({ x: mx + u(k) * 3 - 1.5, y: my + u(k + 1) * 3 - 2, taken: pick(k + 2, 4) === 0 });
  const pk = H.pickup(me, things, hearts);
  hp = mixF(mixF(hp, pk.me.x), pk.me.y);
  hp = [pk.me.hearts, b(pk.me.gear), pk.me.tool, pk.me.kit, b(pk.me.pack), pk.me.carrots, ...pk.items, ...pk.hearts].reduce(mix, hp);
}
console.log(`"wind ${hw} boulder ${hb} pickup ${hp}"`);
