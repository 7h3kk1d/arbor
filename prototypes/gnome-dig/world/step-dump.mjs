// gnome-dig/world: the original Gnome world page (world/serve-original.mjs, headless Chrome), its world built fresh, then a key
// script stepped (WorldTest's tick, the page's own loop held by S.asking), and the world written to world/ref/script-NAME/: the
// tiles (mat, bg, wat, gem, stone, shape), top, the random state after each step and after each step's drawing, the camera, the wind, the smoke, the leaves, the gnome, its gems, hearts and the boulders; the beavers, the trees' felling and
// regrowing, the dams' logs and the rivers' levels; and the frame the build began at.
//   node world/step-dump.mjs SCRIPT.json [base url]
import fs from 'node:fs';
import path from 'node:path';
import { chrome } from '../../../../hazeljs-examples/node/cdp.mjs';
const CLOCK = process.env.CLOCK === '1', TRACE = +(process.env.TRACE || 0), SCRIPT = process.argv[2], BASE = process.argv[3] || 'http://127.0.0.1:8771/';
const segs = JSON.parse(fs.readFileSync(SCRIPT, 'utf8')).segments;
const OUT = new URL(`ref/script-${path.basename(SCRIPT, '.json')}/`, import.meta.url); fs.mkdirSync(OUT, { recursive: true });
const C = await chrome({ bin: process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' });
try {
  const P = await C.open(BASE + 'world/?test=1', 'original');
  await P.until('!!(window.WorldTest && WorldTest.S.g && WorldTest.S.built && WorldTest.S.built.ok)', 'the rules built and the world made');
  // (the page's Math.sin, cos, pow, atan and atan2 as fdlibm's, as arbor's: V8's own are a last bit apart now and then (draw-check does the same))
  await P.eval(`(() => { ${fs.readFileSync(new URL('fdlibm.mjs', import.meta.url), 'utf8').replace(/^export /gm, '')}; Math.sin = sin; Math.cos = cos; Math.pow = pow; Math.atan = atan; Math.atan2 = atan2; })()`);
  const info = await P.eval(`(() => { const T = WorldTest, S = T.S; S.asking = true; S.frame = 15; S.wind = undefined; S.windNow = 0; S.leaves = []; T.restartNow(); S.asking = true;   // (the wind and its leaves as a fresh page has them: a restart keeps them)
    if (${CLOCK}) performance.now = () => S.frame * 1000 / 60;   // (CLOCK=1: the page's clock its steps', so the creatures that read the clock (waves, sway) repeat)   // (the build at a fixed frame: the smoke and the house smoke go by the clock)
    const frame0 = S.frame, segs = ${JSON.stringify(segs)};
    const h = S.built.value; let steps = 0; const trace = [], drawsBy = [], seeds = [], cams = [], seed0 = T.seed(), vwh = T.VWH(), cam0 = [S.cam.x, S.cam.y];
    for (const sg of segs) for (let k = 0; k < sg.n; k++) {
      S.keys = { left: !!sg.left, right: !!sg.right, up: !!sg.up, down: !!sg.down, dig: !!sg.dig, dash: !!sg.dash };
      if (k === 0 && sg.jump) S.jumpQueued = true;
      if (steps < ${TRACE}) window.__RT = []; T.steps(1, true); const sT = T.seed(); if (window.__RT) { const by = {}; for (const f of window.__RT) by[f] = (by[f] || 0) + 1; drawsBy.push(by); window.__RT = null; } T.draw(); steps++; trace.push([S.g.x, S.g.y, S.g.vx, S.g.vy, S.g.ev, S.g.dc, S.g.dr, S.g.dt]);
      seeds.push([sT, T.seed()]); cams.push([S.cam.x, S.cam.y]); }
    const beavers = S.beavers.map(B => ({ ...B.b, px: B.px }));
    const trees = S.trees.map(t => ({ x: t.x, alive: t.alive, grow: t.grow, fallAt: t.fallAt, fallDir: t.fallDir || 0, regrow: t.regrow, logs: t.logs || 0, logsMax: t.logsMax || 0, pileSeed: t.pileSeed || 0, cut: t.cut || 0, pieces: t.pieces || 0 }));
    const homes = (S.treeHomes || []).map(H => ({ n: H.n, tree: H.tree ? S.trees.indexOf(H.tree) : -1, cx: H.cx, half: H.half, oy: H.oy, spH: H.spH, spOy: H.spOy, pts: H.graph.pts, nb: H.graph.nb }));
    const squirrels = S.squirrels.map(q => ({ home: S.treeHomes.indexOf(q.H), id: q.id, kind: q.kind, at: q.at, to: q.to, prev: q.prev, f: q.f, wait: q.wait, sat: !!q.sat, acorn: !!q.acorn, scared: !!q.scared, scold: q.scold ?? -1 }));
    const MODE = { stand: 0, walk: 1, busy: 2 }, villagers = S.villagers.map(v => [v.id, v.kind, v.where, v.rank, v.count, v.x, v.y, v.face, v.mode === undefined ? 0 : MODE[v.mode], v.timer ?? 0, v.to ?? v.x, v.step ?? 0, v.n, v.nextAt]);
    const talk = S.talk ? { who: S.villagers.indexOf(S.talk.v), name: S.talk.name, line: S.talk.line, until: S.talk.until } : null;
    const dams = S.dams.map(d => ({ at: d.at, logs: d.logs })), levels = S.rivers.map(R => R.level);
    return { frame0, steps, frame: S.frame, g: S.g, gems: S.gems, hearts: S.hearts, boulders: S.boulders, seed0, vwh, cam0, seeds, cams, drawsBy, seed: T.seed(), wind: S.wind, windNow: S.windNow, smoke: S.smoke, leaves: S.leaves, rain: S.rain, rainAt: S.rainAt, trace,
             beavers, trees, dams, levels, damAt: S.damAt, homes, squirrels, villagers, talk }; })()`);
  fs.writeFileSync(new URL('state.json', OUT), JSON.stringify(info, null, 1));
  for (const k of ['mat', 'wat', 'bg', 'gem', 'stone', 'shape']) {
    const b64 = await P.eval(`(() => { const a = WorldTest.${k}; const u = new Uint8Array(a.buffer, a.byteOffset, a.byteLength); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode.apply(null, u.subarray(i, i + 32768)); return btoa(s); })()`);
    fs.writeFileSync(new URL(k + '.bin', OUT), Buffer.from(b64, 'base64'));
  }
  console.log('stepped', info.steps, 'from frame', info.frame0, '; the gnome at', info.g.x, info.g.y, 'gems', info.gems, 'hearts', info.hearts);
  if (P.console.length) console.log(P.console.slice(0, 5).join('\n'));
} finally { C.close(); }
