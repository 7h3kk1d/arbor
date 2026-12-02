// the slice's tree homes (world/app/homesCheck.p37: the squirrels' trees, their limbs as paths) against the page's (S.treeHomes, as
// world/step-dump.mjs wrote them)
//   node world/step-homes.mjs [NAME]     (run from prototypes/gnome-dig)
import fs from 'node:fs';
import { execFileSync } from 'node:child_process';
const NAME = process.argv[2] || 'script1', st = JSON.parse(fs.readFileSync(`world/ref/script-${NAME}/state.json`, 'utf8'));
for (const d of ['world/gnome', 'world/app']) for (const x of fs.readdirSync(d)) fs.copyFileSync(`${d}/${x}`, `play/gwapp/gw/w/${x}`);
const P = '../../../_build/default/bin/p37.exe', W = (process.env.CLAUDE_JOB_DIR ? process.env.CLAUDE_JOB_DIR + '/tmp' : '/tmp') + '/homes.wasm';
const OPT = { cwd: 'play/gwapp/gw', env: { ...process.env, ARBOR_EVENTS: '/dev/null', P37_FUEL: '1' } };
try { execFileSync(P, ['status'], OPT); } catch (e) { const o = String(e.stdout).split('\n').filter(l => /error|unbound|mismatch|broken/i.test(l)); if (o.length) console.log(o.slice(0, 20).join('\n')); }
execFileSync(P, ['wasm', 'w/homesCheck', W], OPT);
const X = (await WebAssembly.instantiate(fs.readFileSync(W))).instance.exports;
const t0 = Date.now(); const rows = []; for (let l = X.main(st.frame0); !X.list_is_null(l); l = X.list_tail(l)) { const r = []; for (let m = X.list_head(l); !X.list_is_null(m); m = X.list_tail(m)) r.push(X.box_float(X.list_head(m))); rows.push(r); }
console.log(`built in ${Date.now() - t0} ms`);
let k = 0, bad = 0; const same = (a, b) => a.length === b.length && a.every((v, i) => Object.is(v, b[i]));
st.homes.forEach((H, h) => { const head = rows[k++], xy = rows[k++], nb = rows.slice(k, k + head[7]); k += head[7];
  const want = [H.n, H.tree, H.cx, H.half, H.oy, H.spH, H.spOy, H.pts.length];
  if (!same(want, head)) { bad++; console.log(`home ${h}: the page ${JSON.stringify(want)}, arbor ${JSON.stringify(head)}`); return; }
  const wxy = H.pts.flat(); const i = wxy.findIndex((v, j) => !Object.is(v, xy[j]));
  if (i >= 0) { bad++; console.log(`home ${h}: point ${i >> 1} the page ${wxy[i & ~1]},${wxy[i | 1]}, arbor ${xy[i & ~1]},${xy[i | 1]}`); return; }
  const j = H.nb.findIndex((l, p) => !same(l, nb[p])); if (j >= 0) { bad++; console.log(`home ${h}: point ${j}'s links: the page ${JSON.stringify(H.nb[j])}, arbor ${JSON.stringify(nb[j])}`); } });
console.log(`${st.homes.length} homes (${st.homes.map(H => H.pts.length).join(', ')} points): ${bad ? bad + ' differ' : 'every point and link the same'}`);
