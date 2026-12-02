// gnome-dig/world: the original Gnome world page (world/serve-original.mjs, headless Chrome), its world built fresh, then a key
// script stepped (WorldTest's tick, the page's own loop held by S.asking), and the world written to world/ref/script-NAME/: the
// tiles (mat, bg, wat, gem, stone, shape), top, the gnome, its gems, hearts and the boulders; the beavers, the trees' felling and
// regrowing, the dams' logs and the rivers' levels; and the frame the build began at.
//   node world/step-dump.mjs SCRIPT.json [base url]
import fs from 'node:fs';
import path from 'node:path';
import { chrome } from '../../../../hazeljs-examples/node/cdp.mjs';
const SCRIPT = process.argv[2], BASE = process.argv[3] || 'http://127.0.0.1:8771/';
const segs = JSON.parse(fs.readFileSync(SCRIPT, 'utf8')).segments;
const OUT = new URL(`ref/script-${path.basename(SCRIPT, '.json')}/`, import.meta.url); fs.mkdirSync(OUT, { recursive: true });
const C = await chrome({ bin: process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' });
try {
  const P = await C.open(BASE + 'world/?test=1', 'original');
  await P.until('!!(window.WorldTest && WorldTest.S.g && WorldTest.S.built && WorldTest.S.built.ok)', 'the rules built and the world made');
  const info = await P.eval(`(() => { const T = WorldTest, S = T.S; S.asking = true; T.restartNow(); S.asking = true;
    const frame0 = S.frame, segs = ${JSON.stringify(segs)};
    const h = S.built.value; let steps = 0; const trace = [];
    for (const sg of segs) for (let k = 0; k < sg.n; k++) {
      S.keys = { left: !!sg.left, right: !!sg.right, up: !!sg.up, down: !!sg.down, dig: !!sg.dig, dash: !!sg.dash };
      if (k === 0 && sg.jump) S.jumpQueued = true;
      T.tick(1); steps++; trace.push([S.g.x, S.g.y, S.g.vx, S.g.vy, S.g.ev, S.g.dc, S.g.dr, S.g.dt]); }
    const beavers = S.beavers.map(B => ({ ...B.b, px: B.px }));
    const trees = S.trees.map(t => ({ x: t.x, alive: t.alive, grow: t.grow, fallAt: t.fallAt, fallDir: t.fallDir || 0, regrow: t.regrow, logs: t.logs || 0, logsMax: t.logsMax || 0, pileSeed: t.pileSeed || 0, cut: t.cut || 0, pieces: t.pieces || 0 }));
    const dams = S.dams.map(d => ({ at: d.at, logs: d.logs })), levels = S.rivers.map(R => R.level);
    return { frame0, steps, frame: S.frame, g: S.g, gems: S.gems, hearts: S.hearts, boulders: S.boulders, rand: undefined, rain: S.rain, rainAt: S.rainAt, trace,
             beavers, trees, dams, levels, damAt: S.damAt }; })()`);
  fs.writeFileSync(new URL('state.json', OUT), JSON.stringify(info, null, 1));
  for (const k of ['mat', 'wat', 'bg', 'gem', 'stone', 'shape']) {
    const b64 = await P.eval(`(() => { const a = WorldTest.${k}; const u = new Uint8Array(a.buffer, a.byteOffset, a.byteLength); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode.apply(null, u.subarray(i, i + 32768)); return btoa(s); })()`);
    fs.writeFileSync(new URL(k + '.bin', OUT), Buffer.from(b64, 'base64'));
  }
  console.log('stepped', info.steps, 'from frame', info.frame0, '; the gnome at', info.g.x, info.g.y, 'gems', info.gems, 'hearts', info.hearts);
  if (P.console.length) console.log(P.console.slice(0, 5).join('\n'));
} finally { C.close(); }
