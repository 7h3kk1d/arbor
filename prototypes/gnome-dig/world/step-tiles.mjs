// gnome-dig/world: the slice's tiles after a key script (world/gw/w/stepTiles.p37 and stepWater.p37 compiled) against the original's (world/ref/script-NAME):
// mat, bg, gem, and the water to the bit (its Float32 values)
//   node world/step-tiles.mjs TILES.wasm WATER.wasm [NAME]
import fs from 'node:fs';
const [WASM, WWASM, NAME = 'script1'] = process.argv.slice(2);
const dir = new URL(`ref/script-${NAME}/`, import.meta.url), st = JSON.parse(fs.readFileSync(new URL('state.json', dir), 'utf8'));
const X = (await WebAssembly.instantiate(fs.readFileSync(WASM))).instance.exports, XW = (await WebAssembly.instantiate(fs.readFileSync(WWASM))).instance.exports;
const which = +NAME.replace(/\D/g, '') || 1, lst = X.main(st.frame0, which, ...st.cam0, ...st.vwh), arrs = []; for (let l = lst; !X.list_is_null(l); l = X.list_tail(l)) arrs.push(X.list_head(l));
const water = XW.main(st.frame0, which, ...st.cam0, ...st.vwh);
const bin = (k, T) => new T(new Uint8Array(fs.readFileSync(new URL(k + '.bin', dir))).buffer);
let bad = 0;
for (const [k, T] of [['mat', Uint8Array], ['bg', Uint8Array], ['gem', Uint8Array], ['wat', Float32Array]]) {
  const want = bin(k, T), a = k === 'wat' ? water : arrs[['mat', 'bg', 'gem'].indexOf(k)], M = k === 'wat' ? XW : X; let n = 0, first = -1;
  for (let i = 0; i < want.length; i++) { const v = k === 'wat' ? M.floats_get(a, i) : M.ints_get(a, i); if (!Object.is(Math.fround(v), want[i])) { n++; if (first < 0) first = i; } }
  if (n) { bad++; console.log(`${k}: ${n} tiles differ, the first at ${first} (column ${first % 896}, row ${Math.floor(first / 896)}): the page ${want[first]}, arbor ${k === 'wat' ? M.floats_get(a, first) : M.ints_get(a, first)}`); }
  else console.log(`${k}: every tile the same`);
}
process.exit(bad ? 1 : 0);
