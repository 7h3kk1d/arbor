// the slice's random state after each stage of each step (world/app/stageSeeds.p37) against the page's, each step begun from the page's own
// state: the first step and stage where a stage draws other than the page does, and what the page's consumers drew there.
//   node world/step-stages.mjs NAME N     (run from prototypes/gnome-dig; builds in play/gwapp/gw)
import fs from 'node:fs';
import { execFileSync } from 'node:child_process';
const [NAME = 'script1', N = '300'] = process.argv.slice(2), n = +N;
const st = JSON.parse(fs.readFileSync(`world/ref/script-${NAME}/state.json`, 'utf8'));
// (the stages, in the page's order, and the page's consumers each covers: a stage's draws are those of its consumers)
const STAGES = [['the world up to its creatures', ['gnomeStep', 'digOut', 'bouldersStep', 'waterTail', 'beaversStep']], ['the air shafts\' smoke', ['tick']], ['the wind', ['windStep']], ['the house smoke', ['houseSmoke']], ['the squirrels', ['squirrelsJS', 'squirrelsHazel']]];
const seeds = [st.seed0, ...st.seeds.map(s => s[1])].slice(0, n);
for (const d of ['world/gnome', 'world/app']) for (const x of fs.readdirSync(d)) fs.copyFileSync(`${d}/${x}`, `play/gwapp/gw/w/${x}`);
const P = '../../../_build/default/bin/p37.exe', W = (process.env.CLAUDE_JOB_DIR ? process.env.CLAUDE_JOB_DIR + '/tmp' : '/tmp') + '/stages.wasm';
// (the terms taken in with a VM budget of one step: their values do not matter here, only the compiled module's; a second or so)
const OPT = { cwd: 'play/gwapp/gw', env: { ...process.env, ARBOR_EVENTS: '/dev/null', P37_FUEL: '1' } };
try { execFileSync(P, ['status'], OPT); } catch (e) { const o = String(e.stdout).split('\n').filter(l => /error|unbound|mismatch|broken/i.test(l)); if (o.length) console.log(o.slice(0, 20).join('\n')); }
execFileSync(P, ['wasm', 'w/stageSeeds', W], OPT);
const X = (await WebAssembly.instantiate(fs.readFileSync(W))).instance.exports;
const rows = []; let sl = X.list_nil(); for (let i = seeds.length - 1; i >= 0; i--) sl = X.list_cons_float(seeds[i], sl);
for (let l = X.main(st.frame0, +NAME.replace(/\D/g, '') || 1, n, sl, ...st.cam0, ...st.vwh); !X.list_is_null(l); l = X.list_tail(l)) { const r = []; for (let m = X.list_head(l); !X.list_is_null(m); m = X.list_tail(m)) r.push(X.box_float(X.list_head(m))); rows.push(r); }
const next = s => (s * 1103515245 + 12345) & 0x7fffffff;
const adv = (s, k) => { for (let i = 0; i < k; i++) s = next(s); return s; };
const count = (a, b) => { let k = 0; while (a !== b && k < 100000) { a = next(a); k++; } return a === b ? k : -1; };
let bad = 0;
rows.forEach((r, i) => { if (bad) return; let s = seeds[i]; const by = st.drawsBy[i] || {};
  for (let j = 0; j < r.length && !bad; j++) { const want = STAGES[j][1].reduce((a, c) => a + (by[c] || 0), 0); const ps = s; s = adv(s, want);
    if (r[j] !== s) { bad = 1; console.log(`step ${i + 1} (frame ${st.frame0 + i + 1}), ${STAGES[j][0]}: the page drew ${want}, arbor ${count(ps, r[j])}; the page's draws that step: ${JSON.stringify(by)}`); } } });
if (!bad) console.log(`${rows.length} steps: every stage (${STAGES.map(s => s[0]).join(', ')}) draws as the page's`);
