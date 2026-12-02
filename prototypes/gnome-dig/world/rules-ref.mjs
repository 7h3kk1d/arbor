// gnome-dig/world: the original Hazel's Wind, Boulder and Pickup steps (hazeljs, a comparison tool: never arbor's runtime) on
// n states each, made by chance exactly as world/gnome/checkRules makes them; prints the same three digests.
//   node world/rules-ref.mjs SEED N
import Hazel from 'hazeljs';
import { readFileSync } from 'node:fs';
const dir = process.env.HOME + '/Projects/hazeljs-examples/world/rules/';
const read = f => readFileSync(dir + f, 'utf8').replace(/\s+$/, '');
const r = Hazel.runProgram({ preamble: read('preamble.hz'), modules: ['Wind', 'Boulder', 'Pickup'].map(name => ({ name, text: read(name + '.hz') })),
  tail: '(wind = Wind.step, boulder = Boulder.step, pickup = Pickup.step)' });
if (!r.ok) { console.log('did not build', JSON.stringify(r.errors).slice(0, 800)); process.exit(1); }
const H = r.value;
const [seed = '42', N = '2000'] = process.argv.slice(2), n = +N, per = 48;
const rs = new Array(n * per); let s = +seed; for (let k = 0; k < n * per; k++) { s = (s * 48271) % 2147483647; rs[k] = s; }
const dv = new DataView(new ArrayBuffer(8));
const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
const b = v => (v ? 1 : 0);
const kinds = ['climb', 'gear', 'carrot', 'carpet', 'tail', 'finder', 'cathead', 'jelly', 'shoes', 'flippers', 'climber', 'super', 'good'];
let hw = -2128831035, hb = hw, hp = hw;
for (let i = 0; i < n; i++) {
  const base = i * per, pick = (k, m) => Math.floor(rs[base + k] / 7) % m, u = k => rs[base + k] / 2147483647;
  const o = H.wind({ v: u(0) * 2 - 1, aim: u(1) * 2 - 1, next: pick(2, 2000), gust: u(3) - 0.5 }, pick(4, 2000), { a: u(5), b: u(6), c: u(7), d: u(8), e: u(9) });
  hw = mixF(mixF(mix(mixF(mixF(hw, o.wind.v), o.wind.aim), o.wind.next), o.wind.gust), o.now);
  const c = pick(10, 896), rr = pick(11, 208);
  const bo = H.boulder({ c, r: rr, oy: u(12), wob: pick(13, 50) - 1, falling: pick(14, 2) === 0 },
    { below: pick(15, 3) !== 0, below2: pick(16, 3) !== 0, wet: pick(17, 3) === 0, gx: c + u(18) * 3 - 1.5, gy: rr + u(19) * 3 - 0.5 });
  hb = [bo.boulder.c, bo.boulder.r].reduce(mix, hb); hb = mixF(hb, bo.boulder.oy);
  hb = [bo.boulder.wob, b(bo.boulder.falling), b(bo.wobble), b(bo.landed), b(bo.hit)].reduce(mix, hb);
  const mx = u(20) * 20, my = u(21) * 20;
  const me = { x: mx, y: my, hearts: pick(22, 6), gear: pick(23, 2) === 0, tool: pick(24, 4), kit: pick(25, 8), pack: pick(26, 2) === 0, carrots: pick(27, 5) };
  const things = [], hearts = [];
  for (let k = 30, left = pick(28, 4); left > 0; k += 4, left--) things.push({ x: mx + u(k) * 3 - 1.5, y: my + u(k + 1) * 3 - 2, kind: kinds[pick(k + 2, 13)], taken: pick(k + 3, 4) === 0 });
  for (let k = 0, left = pick(29, 4); left > 0; k += 3, left--) hearts.push({ x: mx + u(k) * 3 - 1.5, y: my + u(k + 1) * 3 - 2, taken: pick(k + 2, 4) === 0 });
  const pk = H.pickup(me, things, hearts);
  hp = mixF(mixF(hp, pk.me.x), pk.me.y);
  hp = [pk.me.hearts, b(pk.me.gear), pk.me.tool, pk.me.kit, b(pk.me.pack), pk.me.carrots, ...pk.items, ...pk.hearts].reduce(mix, hp);
}
console.log(`"wind ${hw} boulder ${hb} pickup ${hp}"`);
