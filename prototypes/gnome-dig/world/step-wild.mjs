// the slice's wild things as built (world/app/wildBuilt.p37) against the page's right after its build (world/step-dump.mjs's wild0)
//   node world/step-wild.mjs     (run from prototypes/gnome-dig)
import fs from 'node:fs';
import { execFileSync } from 'node:child_process';
const st = JSON.parse(fs.readFileSync('world/ref/script-script1/state.json', 'utf8'));
for (const d of ['world/gnome', 'world/app']) for (const x of fs.readdirSync(d)) fs.copyFileSync(`${d}/${x}`, `play/gwapp/gw/w/${x}`);
const P = '../../../_build/default/bin/p37.exe', W = (process.env.CLAUDE_JOB_DIR ? process.env.CLAUDE_JOB_DIR + '/tmp' : '/tmp') + '/wild.wasm';
const OPT = { cwd: 'play/gwapp/gw', env: { ...process.env, ARBOR_EVENTS: '/dev/null', P37_FUEL: '1' } };
try { execFileSync(P, ['status'], OPT); } catch (e) { const o = String(e.stdout).split('\n').filter(l => /error|unbound|mismatch|broken/i.test(l)); if (o.length) console.log(o.slice(0, 20).join('\n')); }
execFileSync(P, ['wasm', 'w/wildBuilt', W], OPT);
const X = (await WebAssembly.instantiate(fs.readFileSync(W))).instance.exports;
const list = (l, f) => { const out = []; for (; !X.list_is_null(l); l = X.list_tail(l)) out.push(f(X.list_head(l))); return out; };
const got = list(X.main(st.frame0), r => list(r, p => list(p, v => X.box_float(v))));
['frogs', 'bugs', 'perches', 'songs', 'hawks', 'swims'].forEach((k, i) => { const want = st.wild0[k], g = got[i]; let bad = 0;
  want.forEach((w, j) => { const a = g[j] || []; if (w.length !== a.length || w.some((v, n) => !Object.is(v, a[n]))) { if (bad++ < 3) console.log(`${k} ${j}: the page ${JSON.stringify(w)}, arbor ${JSON.stringify(a)}`); } });
  console.log(`${k}: the page ${want.length}, arbor ${g.length}: ${bad || want.length !== g.length ? bad + ' differ' : 'the same'}`); });
