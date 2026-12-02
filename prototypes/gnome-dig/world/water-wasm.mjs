// gnome-dig/world: run the water lowered to WebAssembly (lower/water.ml -> world/water.wasm)
// on the same world as water-ref.mjs, and print the same digests and timings.
//
//   dune exec lower/water.exe -- world/water.wasm && node world/water-wasm.mjs [STEPS] [EVERY]
//
// The world is made here (the same formulas) and loaded into the module's own arrays once;
// from then on every step is one call into the module, which returns the new water and wake
// table (persistent arrays: the old ones are untouched).
import fs from 'node:fs';
const WW = 896, WH = 208, NN = WW * WH, WBC = 112;
const G = [[100, 900, 0], [45, 10, 30], [0, 0, 0], [35, 35, 8], [22, 5, 15], [0, 0, 0], [15, 18, 10], [0, 0, 0], [0, 0, 0], [0, 0, 0]];
const PORES = new Float32Array(10), FLOW = new Float32Array(10), CLING = new Float32Array(10);
for (let k = 0; k < 10; k++) { PORES[k] = G[k][0] / 100; FLOW[k] = G[k][1] / 1000; CLING[k] = G[k][2] / 100; }
const surf = c => 86 + ((c * 37) % 23) / 4 + Math.abs(((c / 3 | 0) % 40) - 20) / 2 | 0;
function kindAt(c, r) {
  const s = surf(c);
  if (r < s) return 0; if (r >= WH - 4) return 7; if (r < s + 8) return 1;
  if (r > s + 14 && (((c / 9 | 0) + (r / 7 | 0)) * 31) % 17 === 0) return 0;
  if ((c % 150) < 30 && r === s + 12) return 0;
  return [1, 3, 2, 4, 6, 3][((r + (c * 13) % 7) / 18 | 0) % 6];
}
const { instance } = await WebAssembly.instantiate(fs.readFileSync(new URL(process.env.WASM || 'water.wasm', import.meta.url)));
const X = instance.exports;
const mat = X.imake(NN), root = X.imake(NN), wake0 = X.imake(WBC * 26);
let wat = X.fmake(NN), wake = wake0;
const pores = X.fmake(10), flow = X.fmake(10), cling = X.fmake(10);
for (let k = 0; k < 10; k++) { X.fpoke(pores, k, PORES[k]); X.fpoke(flow, k, FLOW[k]); X.fpoke(cling, k, CLING[k]); }
for (let r = 0; r < WH; r++) for (let c = 0; c < WW; c++) {
  const i = r * WW + c, m = kindAt(c, r), s = surf(c);
  X.ipoke(mat, i, m);
  X.ipoke(root, i, r >= s && r < s + 6 && c % 11 < 3 ? c % 3 + 1 : 0);
  X.fpoke(wat, i, m === 0 ? (r >= 140 && r > s ? 1 : 0) : PORES[m] > 0 ? (r >= 140 ? 1 : r < s + 1 ? 0.3 : m === 3 ? 0.15 : 0.3) : 0);
}
for (let k = 0; k < WBC * 26; k++) X.ipoke(wake, k, 300);
let low = WH; for (let c = 0; c < WW; c++) low = Math.min(low, surf(c)); const from = Math.max(0, low - 3);
const fnv = bytes => { let h = 0x811c9dc5; for (let i = 0; i < bytes.length; i++) { h ^= bytes[i]; h = Math.imul(h, 0x01000193) >>> 0; } return h.toString(16).padStart(8, '0'); };
const digest = () => {
  const w = new Float32Array(NN); for (let i = 0; i < NN; i++) w[i] = X.fget(wat, i);
  const k = new Int32Array(WBC * 26); for (let i = 0; i < k.length; i++) k[i] = X.iget(wake, i);
  return fnv(new Uint8Array(w.buffer)) + ' ' + fnv(new Uint8Array(k.buffer));
};
const [STEPS = 120, EVERY = 30] = process.argv.slice(2).map(Number);
console.log(`step 0: ${digest()}`);
let frame = 0, sweep = 1; const times = [];
for (let i = 1; i <= STEPS; i++) {
  const t0 = performance.now();
  [wat, wake] = X.step(mat, root, pores, flow, cling, wat, wake, frame, sweep, from);
  times.push(performance.now() - t0);
  frame++; sweep = -sweep;
  if (i % EVERY === 0 || i === 1) console.log(`step ${i}: ${digest()}`);
}
const s = [...times].sort((a, b) => a - b);
console.log(`a step: median ${s[s.length >> 1].toFixed(3)} ms, p90 ${s[Math.floor(s.length * 0.9)].toFixed(3)} ms (first ${times[0].toFixed(1)} ms)`);
