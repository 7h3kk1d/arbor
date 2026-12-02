// gnome-dig/world: a compiled arbor build of Gnome world (its main a list of Ints, one for each part named, in order) against the
// original page's built world (world/ref/level-L/, from world-dump.mjs), part by part: how many tiles differ, where, and how.
//   node world/build-compare.mjs M.wasm PART,PART,... [level]      (parts: mat bg fix gem root stone shape treeMask surf0 wat)
//   (wat, a Floats part, is compared by its single-precision value)
import fs from 'node:fs';
const [file, partsArg, L = '1'] = process.argv.slice(2);   // L: a level's number, or a script's directory under world/ref
const parts = partsArg.split(',');
const X = (await WebAssembly.instantiate(await WebAssembly.compile(fs.readFileSync(file)))).exports;
const REF = new URL(/^\d+$/.test(L) ? `ref/level-${L}/` : `ref/${L}/`, import.meta.url), WW = 896;
const refOf = k => { const b = fs.readFileSync(new URL(k + '.bin', REF)); const u = new Uint8Array(b.buffer, b.byteOffset, b.byteLength).slice();
  return k === 'surf0' ? new Int16Array(u.buffer) : k === 'wat' ? new Float32Array(u.buffer) : u; };
const t0 = performance.now(); let l = X.main(); const t1 = performance.now();
console.log(`built in ${(t1 - t0).toFixed(1)} ms`);
let bad = 0;
for (const k of parts) {
  if (X.list_is_null(l)) { console.log(k, ': missing'); bad++; continue; }
  const v = X.list_head(l); l = X.list_tail(l);
  if (k === 'state') { const st = JSON.parse(fs.readFileSync(new URL('state.json', REF), 'utf8')), g = st.g, b = x => (x ? 1 : 0);
    const want = [st.frame, g.x, g.y, g.vx, g.vy, g.face, b(g.ground), b(g.climb), b(g.swim), b(g.under), g.air, b(g.gear), g.tool | 0, g.kit | 0, st.gems, st.hearts, st.rain, st.rainAt];
    const names = 'frame x y vx vy face ground climb swim under air gear tool kit gems hearts rain rainAt'.split(' ');
    const got = Array.from({ length: want.length }, (_, i) => X.ints_get(v, i)), off = names.filter((_, i) => got[i] !== want[i]);
    console.log('state: ' + (off.length ? off.map(n => `${n} ${want[names.indexOf(n)]}→${got[names.indexOf(n)]}`).join(', ') : 'equal')); if (off.length) bad++; continue; }
  const isF = X.kind(v) === 6, n = isF ? X.floats_length(v) : X.ints_length(v), ref = refOf(k);
  const get = isF ? i => Math.fround(X.floats_get(v, i)) : i => X.ints_get(v, i);
  if (n !== ref.length) { console.log(`${k}: length ${n}, the original's ${ref.length}`); bad++; continue; }
  let diff = 0; const pairs = new Map(), first = [];
  for (let i = 0; i < n; i++) { const a = get(i), b = ref[i]; if (a !== b) { diff++; const key = `${b}→${a}`; pairs.set(key, (pairs.get(key) || 0) + 1);
    if (first.length < 8) first.push(k === 'surf0' ? `c${i}` : `(${i % WW},${(i / WW) | 0})`); } }
  if (diff) bad++;
  console.log(`${k}: ${diff ? diff + ' differ' : 'equal'}` + (diff ? `; original→arbor ${[...pairs].sort((a, b) => b[1] - a[1]).slice(0, 8).map(([p, c]) => p + ' ×' + c).join(', ')}; first at ${first.join(' ')}` : ''));
}
process.exit(bad ? 1 : 0);
