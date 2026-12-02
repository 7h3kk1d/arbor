// the slice's river plants (world/app/plantsCheck.p37) against the page's (R.plants, as world/step-dump.mjs wrote them)
//   node world/step-plants.mjs     (run from prototypes/gnome-dig)
import fs from 'node:fs';
import { execFileSync } from 'node:child_process';
const st = JSON.parse(fs.readFileSync('world/ref/script-script1/state.json', 'utf8'));
for (const d of ['world/gnome', 'world/app']) for (const x of fs.readdirSync(d)) fs.copyFileSync(`${d}/${x}`, `play/gwapp/gw/w/${x}`);
const P = '../../../_build/default/bin/p37.exe', W = (process.env.CLAUDE_JOB_DIR ? process.env.CLAUDE_JOB_DIR + '/tmp' : '/tmp') + '/plants.wasm';
const OPT = { cwd: 'play/gwapp/gw', env: { ...process.env, ARBOR_EVENTS: '/dev/null', P37_FUEL: '1' } };
try { execFileSync(P, ['status'], OPT); } catch (e) { const o = String(e.stdout).split('\n').filter(l => /error|unbound|mismatch|broken/i.test(l)); if (o.length) console.log(o.slice(0, 20).join('\n')); }
execFileSync(P, ['wasm', 'w/plantsCheck', W], OPT);
const X = (await WebAssembly.instantiate(fs.readFileSync(W))).instance.exports;
const list = (l, f) => { const out = []; for (; !X.list_is_null(l); l = X.list_tail(l)) out.push(f(X.list_head(l))); return out; };
const got = list(X.main(st.frame0), r => list(r, p => list(p, v => X.box_float(v))));
let bad = 0; st.plants.forEach((R, i) => R.forEach((p, j) => { const g = (got[i] || [])[j] || []; if (p.length !== g.length || p.some((v, k) => !Object.is(v, g[k]))) { if (bad++ < 4) console.log(`river ${i} plant ${j}: the page ${JSON.stringify(p)}, arbor ${JSON.stringify(g)}`); } }));
const counts = st.plants.map(R => R.length), gc = got.map(R => R.length);
console.log(`${counts.length} rivers, plants ${counts.join(', ')} (arbor ${gc.join(', ')}): ${bad || counts.join() !== gc.join() ? bad + ' differ' : 'every plant the same'}`);
