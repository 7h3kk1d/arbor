// gnome-dig/world: the picture between steps (app.js lerpOn, 0.0.174) in the slice against the original: both driven by one frame clock
// (a screen of 120 frames a second, wobbling by a seeded amount), right held, then left; each frame, where the gnome and the view are
// drawn (the page's LERP.last; the slice's dgx, dgy, dcx, dcy from world/app/lerpCheck.p37) and the world's frame
//   node world/lerp-check.mjs [FRAMES] [MS]     (run from prototypes/gnome-dig, the original served on 8771, the opam env set)
import fs from 'node:fs';
import { execFileSync } from 'node:child_process';
import { chrome } from '../../../../hazeljs-examples/node/cdp.mjs';
const FRAMES = +(process.argv[2] || 360), MS = +(process.argv[3] || 1000 / 120), NR = Math.floor(FRAMES / 2), sleep = ms => new Promise(r => setTimeout(r, ms));
const C = await chrome({ bin: process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' });
let page;
try {
  const P = await C.open('http://127.0.0.1:8771/world/?test=1', 'original');
  await P.until('!!(window.WorldTest && WorldTest.S.g && WorldTest.S.built && WorldTest.S.built.ok)', 'the rules built and the world made');
  for (let tries = 0; tries < 3; tries++) {   // (the canvas 1280 x 720, as the slice's: tiles of 46)
    const v = await P.eval('({ ch: document.querySelector("canvas").height, cw: document.querySelector("canvas").width, ih: innerHeight, iw: innerWidth })');
    if (v.ch === 720 && v.cw === 1280) break;
    await P.send('Emulation.setDeviceMetricsOverride', { width: v.iw - (v.cw - 1280), height: v.ih - (v.ch - 720), deviceScaleFactor: 1, mobile: false });
    await P.eval('dispatchEvent(new Event("resize")), true'); await sleep(600); }
  // (the page's own frames held; a frame a tenth of a second after the last runs four steps and so sets the page's acc to 0 (it carries
  // the rounding of every frame before); then the world built afresh at frame 15, and the kept picture (LERP.g) forgotten)
  page = await P.eval(`(() => { const T = WorldTest, S = T.S; S.simFrames = true; S.asking = false; S.menu = false; T.BOT.on = false; T.frameAt(performance.now() + 150);
    S.asking = true; S.frame = 15; T.restartNow(); S.asking = true; T.LERP.g = null; S.camFix = null;
    for (const k in S.keys) S.keys[k] = false; S.jumpQueued = false; const frame0 = S.frame;
    let seed = 7; const rnd = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
    let t = performance.now() + 200; const ts = [t]; T.frameAt(t); S.asking = false;   // (the first frame only sets the clock, as the slice's first does)
    const out = [], tile = T.tile(), cv = document.querySelector('canvas');
    for (let i = 1; i < ${FRAMES}; i++) { if (i === 1) S.keys.right = true; if (i === ${NR}) { S.keys.right = false; S.keys.left = true; }
      t += ${MS} + (rnd() - 0.5) * 2 * 2; ts.push(t); T.frameAt(t); const L = T.LERP.last; out.push([L.gx, L.gy, L.cx, L.cy, S.frame]); }
    S.simFrames = false; return { frame0, ts, out, tile, cw: cv.width, ch: cv.height }; })()`);
} finally { C.close(); }
console.log(`the page: tiles of ${page.tile}, canvas ${page.cw} x ${page.ch}, built at frame ${page.frame0}, ${page.out.length} frames`);
const OPT = { cwd: 'play/gwapp/gw', env: { ...process.env, ARBOR_EVENTS: '/dev/null', P37_FUEL: '1' } }, PX = '../../../_build/default/bin/p37.exe';
const W = (process.env.CLAUDE_JOB_DIR ? process.env.CLAUDE_JOB_DIR + '/tmp' : '/tmp') + '/lerp.wasm';
for (const d of ['world/gnome', 'world/app']) for (const x of fs.readdirSync(d)) fs.copyFileSync(`${d}/${x}`, `play/gwapp/gw/w/${x}`);
try { execFileSync(PX, ['status'], OPT); } catch (e) {}
execFileSync(PX, ['wasm', 'w/lerpCheck', W], OPT);
const X = (await WebAssembly.instantiate(fs.readFileSync(W))).instance.exports;
let tl = X.list_nil(); for (let i = page.ts.length - 1; i >= 0; i--) tl = X.list_cons_float(page.ts[i], tl);
const rows = []; for (let l = X.main(page.frame0, tl, NR); !X.list_is_null(l); l = X.list_tail(l)) { const r = []; for (let m = X.list_head(l); !X.list_is_null(m); m = X.list_tail(m)) r.push(X.box_float(X.list_head(m))); rows.push(r); }
const mine = rows.slice(1);
let bad = 0, between = 0;
page.out.forEach((p, i) => { const a = mine[i] || []; if (!Number.isInteger(p[0]) || !Number.isInteger(p[1]) || !Number.isInteger(p[2] * 1e9)) between++;
  if (p.some((v, j) => !Object.is(v, a[j]))) { if (bad++ < 4) console.log(`frame ${i + 1}: the page drew [gx, gy, cx, cy, world frame] ${JSON.stringify(p)}, arbor ${JSON.stringify(a)}`); } });
console.log(bad ? `${bad} of ${page.out.length} frames differ` : `${page.out.length} frames: the gnome and the view drawn where the page draws them, every frame (${between} with the gnome between steps)`);
