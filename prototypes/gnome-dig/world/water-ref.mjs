// gnome-dig/world: the JavaScript twin for the water experiment.
//
//   node world/water-ref.mjs [STEPS] [EVERY]
//
// The water's two passes are Matthew Hammer's `waterPasses` and `wakeNear` from
// hazeljs-examples/world/app.js (0.0.225, lines 125 and 549-577), copied unchanged but for
// the world they act on: here a synthetic world of the same size and kinds (896 x 208 tiles,
// the ten kinds of ground with World.hz's pores, flow and cling, a water table, hills, tunnels,
// caves, roots), made by `world/gen` below from integer formulas that arbor's
// world/gen reproduces. Prints, every EVERY steps, a digest of every tile's water (FNV-1a over
// the Float32 bytes) and of the wake table, and the time a step takes.
const WW = 896, WH = 208, NN = WW * WH;
const WAKE_FOR = 90, WAKE_EPS = 1e-3, WSH = 3, WM = 7, WBC = Math.ceil(WW / 8);
const AIR = 0;
const mat = new Uint8Array(NN), wat = new Float32Array(NN), root = new Uint8Array(NN), wakeTill = new Int32Array(WBC * Math.ceil(WH / 8));
const PORES = new Float32Array(10), FLOW = new Float32Array(10), CLING = new Float32Array(10);
// World.hz's ground: pores, flow, cling (in hundredths, thousandths, hundredths)
const G = [[100, 900, 0], [45, 10, 30], [0, 0, 0], [35, 35, 8], [22, 5, 15], [0, 0, 0], [15, 18, 10], [0, 0, 0], [0, 0, 0], [0, 0, 0]];
for (let k = 0; k < 10; k++) { PORES[k] = G[k][0] / 100; FLOW[k] = G[k][1] / 1000; CLING[k] = G[k][2] / 100; }
const S = { frame: 0 };
const WATER = { eps: WAKE_EPS };

// ---- the world (shared with arbor's world/gen: integers only, never below zero) ----
const surf = c => 86 + ((c * 37) % 23) / 4 + Math.abs(((c / 3 | 0) % 40) - 20) / 2 | 0;
function kindAt(c, r) {
  const s = surf(c);
  if (r < s) return 0;
  if (r >= WH - 4) return 7;                                                     // bedrock: granite
  if (r < s + 8) return 1;                                                       // soil
  if (r > s + 14 && (((c / 9 | 0) + (r / 7 | 0)) * 31) % 17 === 0) return 0;     // caves
  if ((c % 150) < 30 && r === s + 12) return 0;                                  // tunnels
  return [1, 3, 2, 4, 6, 3][((r + (c * 13) % 7) / 18 | 0) % 6];                  // bands: soil, sand, clay, sandstone, limestone, sand
}
const TABLE = 140;
function gen() {
  for (let r = 0; r < WH; r++) for (let c = 0; c < WW; c++) {
    const i = r * WW + c, m = kindAt(c, r), s = surf(c);
    mat[i] = m;
    root[i] = r >= s && r < s + 6 && c % 11 < 3 ? c % 3 + 1 : 0;
    wat[i] = m === AIR ? (r >= TABLE && r > s ? 1 : 0) : PORES[m] > 0 ? (r >= TABLE ? 1 : r < s + 1 ? 0.3 : m === 3 ? 0.15 : 0.3) : 0;
  }
  wakeTill.fill(300);
}
let wetFrom = 0;

// ---- Matthew's, unchanged ----
const wakeNear = (c, r, t = S.frame + WAKE_FOR) => { if (c < 0 || c >= WW || r < 0 || r >= WH) return; const k = (r >> WSH) * WBC + (c >> WSH), cm = c & WM, rm = r & WM; wakeTill[k] = t;
  if (cm === 0) { if (c > 0) wakeTill[k - 1] = t; } else if (cm === WM && c + 1 < WW) wakeTill[k + 1] = t;
  if (rm === 0) { if (r > 0) wakeTill[k - WBC] = t; } else if (rm === WM && r + 1 < WH) wakeTill[k + WBC] = t; };
function waterPasses(fr, wt, sw) {
  const W = wat, M = mat, P = PORES, F = FLOW, CL = CLING, RT = root, WK = wakeTill, from = wetFrom, eps = WATER.eps;
  for (let r = WH - 2; r >= from; r--) { const base = r * WW, rb = (r >> WSH) * WBC, edge = (r & WM) === WM;
    for (let bc = 0; bc < WBC; bc++) { if (WK[rb + bc] < fr) continue; const c0 = bc << WSH, cEnd = c0 + 8 < WW ? c0 + 8 : WW;
      for (let c = c0; c < cEnd; c++) { const a = base + c, wa = W[a]; if (wa <= 0.0005) continue;
        const ma = M[a], pa = P[ma]; if (pa === 0) continue;
        const b = a + WW, mb = M[b], pb = P[mb]; if (pb === 0) continue;
        const free = (wa - CL[ma]) * pa; if (free <= 0) continue;
        const room = (1 - W[b]) * pb; if (room <= 0.0001) continue;
        const fa = F[ma], fb = F[mb], ra = RT[a], kk = (fa < fb ? fa : fb) * (ra ? 1 + ra * 1.5 : 1), k = kk < 1 ? kk : 1;
        const fk = free * k, qv = fk < room ? fk : room;
        W[a] -= qv / pa; W[b] += qv / pb; if (qv > eps) { wakeNear(c, r, wt); if (edge) wakeNear(c, r + 1, wt); } } } }
  for (let r = from; r < WH - 1; r++) { const base = r * WW, rb = (r >> WSH) * WBC;
    for (let nb = 0; nb < WBC; nb++) { const bc = sw > 0 ? nb : WBC - 1 - nb; if (WK[rb + bc] < fr) continue; const cA = bc << WSH, cB = cA + 8 < WW ? cA + 8 : WW;
      for (let n = 0; n < cB - cA; n++) { const c = sw > 0 ? cA + n : cB - 1 - n, a = base + c; if (W[a] <= 0.002) continue;
        const ma = M[a], pa = P[ma]; if (pa === 0) continue;
        const b = a + WW; if (P[M[b]] > 0 && W[b] < 0.98) continue;
        const fa = F[ma], two = RT[a] ? 2 : 1;
        for (let side = 0; side < 2; side++) { const c2 = side ? c - sw : c + sw; if (c2 < 0 || c2 >= WW) continue;
          const n2 = base + c2, mn = M[n2], pn = P[mn]; if (pn === 0) continue;
          const sn = W[n2]; if (sn >= W[a] - 0.01) continue;
          if (mn === AIR && ma !== AIR && W[a] < 0.9) continue;
          const fn = F[mn], kk = (fa < fn ? fa : fn) * 0.5 * two, k = kk < 1 ? kk : 1;
          const qv = (W[a] - sn) * (pa < pn ? pa : pn) * 0.5 * k;
          W[a] -= qv / pa; W[n2] += qv / pn; if (qv > eps) wakeNear(c, r, wt); } } } }
}
// ---- a step, as waterStep makes it (the rivers, rain and drying left out) ----
let sweep = 1;
function step() {
  S.frame++;
  if (S.frame % 60 === 0 || !wetFrom) { let m = WH; for (let c = 0; c < WW; c++) if (surf(c) < m) m = surf(c); wetFrom = Math.max(0, m - 3); }
  sweep = -sweep;
  waterPasses(S.frame, S.frame + WAKE_FOR, sweep);
}
const fnv = bytes => { let h = 0x811c9dc5; for (let i = 0; i < bytes.length; i++) { h ^= bytes[i]; h = Math.imul(h, 0x01000193) >>> 0; } return h.toString(16).padStart(8, '0'); };
const digest = () => fnv(new Uint8Array(wat.buffer)) + ' ' + fnv(new Uint8Array(wakeTill.buffer));
const awake = () => { let n = 0; for (const t of wakeTill) if (t >= S.frame + 1) n++; return n; };

const [STEPS = 120, EVERY = 30] = process.argv.slice(2).map(Number);
gen();
console.log(`step 0: ${digest()}`);
const times = [];
for (let i = 1; i <= STEPS; i++) {
  const t0 = performance.now(); step(); times.push(performance.now() - t0);
  if (i % EVERY === 0 || i === 1) console.log(`step ${i}: ${digest()}  (${awake()} blocks awake of ${wakeTill.length})`);
}
times.sort((a, b) => a - b);
console.log(`fastest step ${times[0].toFixed(3)} ms`);
console.log(`a step: median ${times[times.length >> 1].toFixed(3)} ms, p90 ${times[Math.floor(times.length * 0.9)].toFixed(3)} ms`);
