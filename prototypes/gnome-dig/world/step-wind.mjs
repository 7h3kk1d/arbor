// the slice's wind, leaves (not the petals: the page's drawing blows those off by Math.random) and smoke after a key script (world/app/stepWind.p37) against the page's (world/ref/script-NAME/state.json)
//   node world/step-wind.mjs NAME     (run from prototypes/gnome-dig)
import fs from 'node:fs';
import { execFileSync } from 'node:child_process';
const NAME = process.argv[2] || 'script1', st = JSON.parse(fs.readFileSync(`world/ref/script-${NAME}/state.json`, 'utf8'));
for (const d of ['world/gnome', 'world/app']) for (const x of fs.readdirSync(d)) fs.copyFileSync(`${d}/${x}`, `play/gwapp/gw/w/${x}`);
const P = '../../../_build/default/bin/p37.exe', W = (process.env.CLAUDE_JOB_DIR ? process.env.CLAUDE_JOB_DIR + '/tmp' : '/tmp') + '/wind.wasm';
const OPT = { cwd: 'play/gwapp/gw', env: { ...process.env, ARBOR_EVENTS: '/dev/null', P37_FUEL: '1' } };
try { execFileSync(P, ['status'], OPT); } catch (e) { }
execFileSync(P, ['wasm', 'w/stepWind', W], OPT);
const X = (await WebAssembly.instantiate(fs.readFileSync(W))).instance.exports;
const rows = []; for (let l = X.main(st.frame0, +NAME.replace(/\D/g, '') || 1, ...st.cam0, ...st.vwh); !X.list_is_null(l); l = X.list_tail(l)) { const r = []; for (let m = X.list_head(l); !X.list_is_null(m); m = X.list_tail(m)) r.push(X.box_float(X.list_head(m))); rows.push(r); }
const COLS = ['#5a8f2a', '#86a92e', '#c2a83a', '#2f7d32'];
const want = [[st.windNow, st.wind.v, st.wind.aim, st.wind.next, st.wind.gust], ...st.leaves.filter(l => !l.petal).map(l => [l.x, l.y, l.vy, l.a, l.life, COLS.indexOf(l.col)]), ...st.smoke.map(p => [p.x, p.y, p.r, p.life, p.drift])];
let bad = 0; want.forEach((w, i) => { const g = rows[i] || []; if (g.length !== w.length || w.some((v, j) => !Object.is(v, g[j]))) { bad++; if (bad <= (+process.env.SHOW || 5)) console.log(`row ${i}: the page ${JSON.stringify(w)}, arbor ${JSON.stringify(g)}`); } });
if (rows.length !== want.length) console.log(`rows: the page ${want.length}, arbor ${rows.length}`);
console.log(`${NAME}: the wind, ${st.leaves.filter(l => !l.petal).length} leaves (and ${st.leaves.filter(l => l.petal).length} petals the page's drawing blew off, by Math.random: not compared), ${st.smoke.length} puffs: ${bad || rows.length !== want.length ? bad + ' rows differ' : 'every one the same'}`);
