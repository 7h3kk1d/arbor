// gnome-dig/world: the gnome's step (World.step, as hazeljs-examples/world/plain.js has it) on n states made by
// chance from a seed, exactly as world/gnome/checkStep makes them; prints a digest of every field of every answer.
//   node world/gnome-ref.mjs SEED N [PLAIN_JS]          (BEAVER=1: the beaver's step, as world/gnome/checkBeaver)
import fs from 'node:fs'; import vm from 'node:vm';
const [seed = '42', N = '10000', plain = process.env.HOME + '/Projects/hazeljs-examples/world/plain.js'] = process.argv.slice(2);
const mod = { exports: {} }; vm.runInNewContext(fs.readFileSync(plain, 'utf8'), { module: mod, Math });
const W = mod.exports;
const next = s => (s * 48271) % 2147483647;
const per = 64, n = +N;
if (process.env.BEAVER) {
  const per = 32, rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = next(s); rs[k] = s; }
  const b = v => (v ? 1 : 0), mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
  let h = -2128831035;
  for (let i = 0; i < n; i++) {
    const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m;
    const lodge = 100 + pick(0, 600), col = k => lodge - 40 + pick(k, 81);
    const list = (k, len) => [col(k), col(k + 1), col(k + 2)].slice(0, len);
    const trees = list(1, pick(4, 4)), piles = list(5, pick(8, 4)), fallen = list(9, pick(12, 4));
    const anyCol = k => (pick(k, 3) === 0 ? -1 : col(k + 1));
    const bv = { x: lodge * 100 - 4000 + pick(15, 8001), face: pick(16, 2) === 0 ? -1 : 1, job: pick(17, 8), t: pick(18, 90), tree: anyCol(19), lodge,
      dam: lodge + pick(21, 61) - 30, felled: -1, laid: false, cut: false };
    const o = W.beaver(bv, trees, piles, fallen);
    for (const v of [o.x, o.face, o.job, o.t, o.tree, o.lodge, o.dam, o.felled, b(o.laid), b(o.cut)]) h = mix(h, v);
  }
  console.log(String(h)); process.exit(0);
}
const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = next(s); rs[k] = s; }
const q = (a, b) => Math.trunc(a / b) + 0;
const b = v => (v ? 1 : 0);
const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
let h = -2128831035;
for (let i = 0; i < n; i++) {
  const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m;
  const x = 330 + pick(0, 895340), y = 880 + pick(1, 206000);
  const tl = k => pick(k, 12) + 16 * (pick(k + 1, 4) === 0 ? 1 : 0) + 32 * (pick(k + 2, 6) === 0 ? 1 : 0) + 64 * (pick(k + 3, 5) === 0 ? 1 + pick(k + 4, 2) : 0);
  const row = k => tl(k) + 512 * tl(k + 5) + 262144 * tl(k + 10);
  const g = { x, y, vx: pick(2, 561) - 280, vy: pick(3, 541) - 270, face: pick(4, 2) === 0 ? -1 : 1, ground: pick(5, 2) === 1, climb: pick(6, 4) === 0,
    swim: pick(7, 4) === 0, under: pick(8, 6) === 0, air: pick(9, 601), gear: pick(10, 3) === 0, tool: pick(11, 4), kit: pick(12, 8),
    dc: q(x, 1000) + pick(13, 3) - 1, dr: q(y - 1, 1000) + pick(14, 3) - 1, dt: pick(15, 30), ev: 0 };
  const nr = { cx: q(x, 1000), cy: q(y - 1, 1000), r0: row(16), r1: row(17), r2: row(18), r3: row(19), r4: row(20) };
  const p = { dx: pick(36, 3) - 1, up: pick(37, 3) === 0, down: pick(38, 4) === 0, jump: pick(39, 5) === 0, dig: pick(40, 4) === 0, dash: pick(41, 4) === 0 };
  const o = W.step(g, nr, p);
  for (const v of [o.x, o.y, o.vx, o.vy, o.face, b(o.ground), b(o.climb), b(o.swim), b(o.under), o.air, b(o.gear), o.tool, o.kit, o.dc, o.dr, o.dt, o.ev]) h = mix(h, v);
}
console.log(String(h));
