// gnome-dig/world: the original Gnome world page (world/serve-original.mjs, headless Chrome), its world built fresh, then a key
// script stepped (R pressed where a segment says ride; WorldTest's tick, the page's own loop held by S.asking), and the world written to world/ref/script-NAME/: the
// tiles (mat, bg, wat, gem, stone, shape), top, the random state after each step and after each step's drawing, the camera, the wind, the smoke, the leaves, the gnome, its gems, hearts and the boulders; the beavers, the trees' felling and
// regrowing, the dams' logs and the rivers' levels; the pebbles (after each step); the bits flying (after each step's drawing, its
// Math.random held at a half, so the dust kicked up as the gnome is drawn can be made again); and the frame the build began at.
//   node world/step-dump.mjs SCRIPT.json [base url]
import fs from 'node:fs';
import path from 'node:path';
import { chrome } from '../../../../hazeljs-examples/node/cdp.mjs';
const CLOCK = process.env.CLOCK === '1', TRACE = +(process.env.TRACE || 0), SCRIPT = process.argv[2], BASE = process.argv[3] || 'http://127.0.0.1:8771/';
const spec = JSON.parse(fs.readFileSync(SCRIPT, 'utf8')), segs = spec.segments, give = spec.give || {};
const OUT = new URL(`ref/script-${path.basename(SCRIPT, '.json')}/`, import.meta.url); fs.mkdirSync(OUT, { recursive: true });
const C = await chrome({ bin: process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' });
try {
  const P = await C.open(BASE + 'world/?test=1', 'original');
  await P.until('!!(window.WorldTest && WorldTest.S.g && WorldTest.S.built && WorldTest.S.built.ok)', 'the rules built and the world made');
  // (the page's Math.sin, cos, pow, atan and atan2 as fdlibm's, as arbor's: V8's own are a last bit apart now and then (draw-check does the same))
  await P.eval(`(() => { ${fs.readFileSync(new URL('fdlibm.mjs', import.meta.url), 'utf8').replace(/^export /gm, '')}; Math.sin = sin; Math.cos = cos; Math.pow = pow; Math.atan = atan; Math.atan2 = atan2; })()`);
  const info = await P.eval(`(() => { const T = WorldTest, S = T.S; S.asking = true; S.frame = 15; S.wind = undefined; S.windNow = 0; S.leaves = []; T.restartNow(); S.asking = true;   // (the wind and its leaves as a fresh page has them: a restart keeps them)
    const BK = { sparrow: 0, robin: 1, jay: 2 }, flatPads = R => (R.plants || []).flatMap(P => P.kind === 'lily' ? P.pads : []);
    const wildNow = () => ({ frogs: S.frogs.map(f => [S.rivers.indexOf(f.R), f.x, f.y, ['sit', 'jump', 'swim'].indexOf(f.mode), f.face, f.wait, f.pad ? flatPads(f.R).indexOf(f.pad) : -1, f.bank ?? 0, f.id]),
      bugs: S.bugs.map(b => [{ dragon: 0, bee: 1, fly: 2 }[b.kind], b.x, b.y, b.vx || 0, b.vy || 0, b.tx, b.ty, b.wait | 0, b.rest | 0, +!!b.land, b.face | 0, b.gone | 0, b.id, b.hx, b.hy, b.hw]),
      perches: S.perches.map(p => [p.H ? S.treeHomes.indexOf(p.H) : -1, p.i ?? 0, p.tree ? S.trees.indexOf(p.tree) : -1, p.fx ?? 0, p.fy ?? 0, p.px]),
      songs: S.birds.filter(b => BK[b.kind] !== undefined).map(b => [BK[b.kind], b.x, b.y, ['ground', 'perch', 'fly'].indexOf(b.mode), b.face, b.wait | 0, b.peck | 0, b.home ?? 0, S.perches.indexOf(b.perch), b.id]),
      hawks: S.birds.filter(b => b.kind === 'hawk').map(b => [b.x, b.y, b.cx, b.a, b.r, b.face, b.wait, ['soar', 'fly', 'rest'].indexOf(b.mode), b.id]),
      swims: S.birds.filter(b => b.kind === 'duck' || b.kind === 'swan').map(b => [S.rivers.indexOf(b.R), +(b.kind === 'swan'), b.x, b.tx, b.face, b.dab, b.wait, +!!b.hen, b.id]) });
    const wild0 = wildNow();
    // (what the drawing reads besides: each frog's croak, tongue (where it reached) and jump; each insect's colour; each songbird's hop and flight's ends)
    const wildMore = () => ({ frogs: S.frogs.map(f => { const J = f.jump; return [f.croak, f.tongue, f.tx ?? 0, f.ty ?? 0, +!!J, ...(J ? [J.x0, J.y0, J.x1, J.y1, J.t, J.dur, J.h, J.into] : [0, 0, 0, 0, 0, 0, 0, 0])]; }),
      bugs: S.bugs.map(b => b.col), songs: S.birds.filter(b => BK[b.kind] !== undefined).map(b => [+!!b.hop, b.hop ? b.hop.t : 0, b.fly ? b.fly.y0 : 0, b.fly ? b.fly.y1 : 0]) });
    const bunniesNow = () => ({ bunnies: S.bunnies.map(b => { const H = b.hop; return [b.x, b.home, b.face, b.wait | 0, b.nib | 0, b.ear, +!!b.flee, +!!H, H ? H.x0 : 0, H ? H.x1 : 0, H ? H.y0 : 0, H ? H.y1 : 0, H ? H.t : 0, H ? H.dur : 0, H ? H.h : 0, b.id, ['#9c8466', '#a8a39a', '#8a6a4a', '#c9b89a'].indexOf(b.fur[0])]; }),
      mount: [[S.mount.x, S.mount.y, S.mount.face, +!!S.mount.tame, S.mount.nib, S.mount.ear, S.mount.wait]] });
    const bunnies0 = bunniesNow();
    if (${!!give.clover}) { const [cx, cy] = ${JSON.stringify(give.clover || [0, 0])}; S.mount.x = cx; S.mount.y = cy; }   // (Clover put there at the start)
    if (${!!give.carpet}) { S.carpet.have = true; S.use = 'carpet'; }   // (given at the start: had, and the ride last used)
    if (${CLOCK}) performance.now = () => S.frame * 1000 / 60;   // (CLOCK=1: the page's clock its steps', so the creatures that read the clock (waves, sway) repeat)   // (the build at a fixed frame: the smoke and the house smoke go by the clock)
    const frame0 = S.frame, segs = ${JSON.stringify(segs)};
    const peb = () => (S.pebbles || []).map(p => [p.x, p.y, p.vy, p.vx, p.rad, p.v, +!!p.front, +!!p.rest, p.floor ?? -1]), pebbleSteps = [];
    const rideSteps = [], banners = [], carpetSteps = [];   // (each step's ride (on, want, leapt, hop, leap, safe, its x and y), carrots, Clover (x, y, face, tame, nib, wait), and the banner)
    const bits = () => (S.parts || []).map(p => [p.x, p.y, p.vx, p.vy, p.life]), partSteps = [];
    const h = S.built.value; let steps = 0; const trace = [], drawsBy = [], seeds = [], cams = [], seed0 = T.seed(), vwh = T.VWH(), cam0 = [S.cam.x, S.cam.y];
    for (const sg of segs) for (let k = 0; k < sg.n; k++) {
      S.keys = { left: !!sg.left, right: !!sg.right, up: !!sg.up, down: !!sg.down, dig: !!sg.dig, dash: !!sg.dash };
      if (k === 0 && sg.jump) S.jumpQueued = true;
      if (k === 0 && sg.ride) T.mountToggle();   // (R pressed, after the keys: app.js keyDownJS)
      if (steps < ${TRACE}) window.__RT = []; T.steps(1, true); const sT = T.seed(); if (window.__RT) { const by = {}; for (const f of window.__RT) by[f] = (by[f] || 0) + 1; drawsBy.push(by); window.__RT = null; } { const MR = Math.random; Math.random = () => 0.5; T.draw(); Math.random = MR; } steps++; trace.push([S.g.x, S.g.y, S.g.vx, S.g.vy, S.g.ev, S.g.dc, S.g.dr, S.g.dt]);
      seeds.push([sT, T.seed()]); { const R = S.ride, M = S.mount; rideSteps.push([+!!R.on, R.want | 0, +!!R.leapt, +!!R.hop, +!!R.leap, +!!R.safe, R.safe ? R.safe.x : 0, R.safe ? R.safe.y : 0, S.carrots | 0, M.x, M.y, M.face, +!!M.tame, M.nib, M.wait, +!!M.hop, M.hop ? M.hop.k : 0, M.hop ? M.hop.t : 0]); banners.push(S.banner ? S.banner.text : ''); const Cp = S.carpet; carpetSteps.push([+!!Cp.have, +!!Cp.on, Cp.vx | 0, Cp.vy | 0, Cp.face]); } cams.push([S.cam.x, S.cam.y]); pebbleSteps.push(peb()); partSteps.push(bits()); }
    const beavers = S.beavers.map(B => ({ ...B.b, px: B.px, py: B.py ?? 0 }));
    const trees = S.trees.map(t => ({ x: t.x, alive: t.alive, grow: t.grow, fallAt: t.fallAt, fallDir: t.fallDir || 0, regrow: t.regrow, logs: t.logs || 0, logsMax: t.logsMax || 0, pileSeed: t.pileSeed || 0, cut: t.cut || 0, pieces: t.pieces || 0 }));
    const homes = (S.treeHomes || []).map(H => ({ n: H.n, tree: H.tree ? S.trees.indexOf(H.tree) : -1, cx: H.cx, half: H.half, oy: H.oy, spH: H.spH, spOy: H.spOy, pts: H.graph.pts, nb: H.graph.nb,
      swaySeed: H.tree ? H.tree.seed : (S.greats.find(G => G.x + 0.5 === H.cx) || { v: 0 }).v, swayK: H.tree ? 1 : 0.18 }));
    const squirrels = S.squirrels.map(q => ({ home: S.treeHomes.indexOf(q.H), id: q.id, kind: q.kind, at: q.at, to: q.to, prev: q.prev, f: q.f, wait: q.wait, sat: !!q.sat, acorn: !!q.acorn, scared: !!q.scared, scold: q.scold ?? -1, ang: q.ang ?? 0, face: q.face }));
    const MODE = { stand: 0, walk: 1, busy: 2 }, villagers = S.villagers.map(v => [v.id, v.kind, v.where, v.rank, v.count, v.x, v.y, v.face, v.mode === undefined ? 0 : MODE[v.mode], v.timer ?? 0, v.to ?? v.x, v.step ?? 0, v.n, v.nextAt]);
    const talk = S.talk ? { who: S.villagers.indexOf(S.talk.v), name: S.talk.name, line: S.talk.line, until: S.talk.until } : null;
    const PK = { reed: 0, tape: 1, pondweed: 2, milfoil: 3, lily: 4 }, plants = S.rivers.map(R => (R.plants || []).map(P => [PK[P.kind], P.k, P.x, P.n ?? 0, +!!P.cat, P.hgt ?? 0, P.seed, P.lotus === 'bloom' ? 1 : P.lotus === 'bud' ? 2 : 0, P.lx ?? 0, ...(P.pads || []).flatMap(q => [q.x, q.rx, q.notch, q.seed])]));
    const dams = S.dams.map(d => ({ at: d.at, logs: d.logs })), levels = S.rivers.map(R => R.level);
    return { frame0, steps, frame: S.frame, g: S.g, gems: S.gems, hearts: S.hearts, boulders: S.boulders, seed0, vwh, cam0, seeds, cams, drawsBy, seed: T.seed(), wind: S.wind, windNow: S.windNow, smoke: S.smoke, leaves: S.leaves, rain: S.rain, rainAt: S.rainAt, trace,
             beavers, trees, dams, levels, damAt: S.damAt, homes, squirrels, villagers, talk, plants, wild0, wild: wildNow(), wildMore: wildMore(), bunnies0, ...bunniesNow(),
             pebbles: peb(), pebbleSteps, partSteps, rideSteps, banners, carpetSteps }; })()`);
  fs.writeFileSync(new URL('state.json', OUT), JSON.stringify(info, null, 1));
  for (const k of ['mat', 'wat', 'bg', 'gem', 'stone', 'shape']) {
    const b64 = await P.eval(`(() => { const a = WorldTest.${k}; const u = new Uint8Array(a.buffer, a.byteOffset, a.byteLength); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode.apply(null, u.subarray(i, i + 32768)); return btoa(s); })()`);
    fs.writeFileSync(new URL(k + '.bin', OUT), Buffer.from(b64, 'base64'));
  }
  console.log('stepped', info.steps, 'from frame', info.frame0, '; the gnome at', info.g.x, info.g.y, 'gems', info.gems, 'hearts', info.hearts);
  if (P.console.length) console.log(P.console.slice(0, 5).join('\n'));
} finally { C.close(); }
