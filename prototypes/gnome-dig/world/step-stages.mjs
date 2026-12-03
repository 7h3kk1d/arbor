// the slice's random state after each stage of each step (world/gw/w/stageSeeds.p37) against the page's, each step begun from the page's own
// state: the first step and stage where a stage draws other than the page does, and what the page's consumers drew there.
//   node world/step-stages.mjs NAME N     (run from prototypes/gnome-dig; builds in world/gw)
import fs from 'node:fs';
import { execFileSync } from 'node:child_process';
const [NAME = 'script1', N = '300'] = process.argv.slice(2), n = +N;
const st = JSON.parse(fs.readFileSync(`world/ref/script-${NAME}/state.json`, 'utf8'));
// (the stages, in the page's order, and the page's consumers each covers: a stage's draws are those of its consumers)
const STAGES = [['the world up to its creatures', ['gnomeStep', 'digOut', 'bouldersStep', 'waterTail', 'beaversStep']], ['the air shafts\' smoke', ['tick']], ['the wind', ['windStep']], ['the house smoke', ['houseSmoke']], ['the squirrels', ['squirrelsJS', 'squirrelsHazel']], ['the villagers', ['villagerMove', 'villagerMoveHazel']], ['the wild', ['frogStep', 'bugsJS', 'bugsHazel', 'songStep', 'hawkJS', 'hawkHazel', 'stepFlight', 'swimStep']], ['the rabbits', ['bunniesStep', 'bunnyStep']]];
const seeds = [st.seed0, ...st.seeds.map(s => s[1])].slice(0, n);
const P = '../../_build/default/bin/p37.exe', W = (process.env.CLAUDE_JOB_DIR ? process.env.CLAUDE_JOB_DIR + '/tmp' : '/tmp') + '/stages.wasm';
// (the terms taken in with a VM budget of one step: their values do not matter here, only the compiled module's; a second or so)
const OPT = { cwd: 'world/gw', env: { ...process.env, ARBOR_EVENTS: '/dev/null', P37_FUEL: '1' } };
try { execFileSync(P, ['status'], OPT); } catch (e) { const o = String(e.stdout).split('\n').filter(l => /error|unbound|mismatch|broken|^ +⚠|✗ parse/i.test(l)); if (o.length) console.log(o.slice(0, 20).join('\n')); }
execFileSync(P, ['wasm', 'w/stageSeeds', W], OPT);
const X = (await WebAssembly.instantiate(fs.readFileSync(W))).instance.exports;
let sl = X.list_nil(); for (let i = seeds.length - 1; i >= 0; i--) sl = X.list_cons_float(seeds[i], sl);
const read2 = l0 => { const rows = []; for (let l = l0; !X.list_is_null(l); l = X.list_tail(l)) { const r = []; for (let m = X.list_head(l); !X.list_is_null(m); m = X.list_tail(m)) r.push(X.box_float(X.list_head(m))); rows.push(r); } return rows; };
const parts = []; for (let l = X.main(st.frame0, +NAME.replace(/\D/g, '') || 1, n, sl, ...st.cam0, ...st.vwh); !X.list_is_null(l); l = X.list_tail(l)) parts.push(read2(X.list_head(l)));
const [rows, squirrels, villagers, ...rest] = parts, wild = rest.slice(0, 6), [bunnies, mount, pebs, traceR, rideR, bannerR] = rest.slice(6);
const next = s => (s * 1103515245 + 12345) & 0x7fffffff;
const adv = (s, k) => { for (let i = 0; i < k; i++) s = next(s); return s; };
const count = (a, b) => { let k = 0; while (a !== b && k < 100000) { a = next(a); k++; } return a === b ? k : -1; };
let bad = 0;
rows.forEach((r, i) => { if (bad) return; let s = seeds[i]; const by = st.drawsBy[i] || {};
  for (let j = 0; j < r.length && !bad; j++) { const want = STAGES[j][1].reduce((a, c) => a + (by[c] || 0), 0); const ps = s; s = adv(s, want);
    if (r[j] !== s) { bad = 1; console.log(`step ${i + 1} (frame ${st.frame0 + i + 1}), ${STAGES[j][0]}: the page drew ${want}, arbor ${count(ps, r[j])}; the page's draws that step: ${JSON.stringify(by)}`); } } });
// (the creatures after the steps, beside the page's: only when every step was run, and every stage drew as the page's)
const cmp = (what, want, got) => { let k = 0; want.forEach((w, i) => { const g = got[i] || []; if (w.length !== g.length || w.some((v, j) => !Object.is(v, g[j]))) { if (k++ < 3) console.log(`${what} ${i}: the page ${JSON.stringify(w)}, arbor ${JSON.stringify(g)}`); } }); return k; };
if (!bad && n >= st.steps) {
  const sb = cmp('squirrel', st.squirrels.map(q => [q.home, q.id, q.kind, q.at, q.to, q.prev, q.f, q.wait, +q.sat, +q.acorn, +q.scared, q.scold, q.ang, q.face]), squirrels);
  const vb = cmp('villager', st.villagers, villagers);
  const wb = ['frogs', 'bugs', 'perches', 'songs', 'hawks', 'swims'].map((k, i) => [k, cmp(k, st.wild[k], wild[i])]).map(([k, d]) => `${st.wild[k].length} ${k} ${d ? d + ' differ' : 'the same'}`);
  const bb = cmp('bunny', st.bunnies, bunnies), mb = cmp('Clover', st.mount, mount);
  wb.push(`${st.bunnies.length} bunnies ${bb ? bb + ' differ' : 'the same'}`, `Clover ${mb ? 'differs' : 'the same'}`);
  console.log(`after ${n} steps: ${st.squirrels.length} squirrels ${sb ? sb + ' differ' : 'the same'}; ${st.villagers.length} villagers ${vb ? vb + ' differ' : 'the same'}; ${wb.join(', ')}`); }
// (the pebbles after each step, beside the page's: each step's world the slice's own, only its random state the page's)
const SEP = -12345.5, pebsOnly = pebs.map(r => r.slice(0, r.indexOf(SEP))), bitsOf = pebs.map(r => r.slice(r.indexOf(SEP) + 1));
if (st.pebbleSteps) { let pb = 0; pebsOnly.forEach((r, i) => { const want = (st.pebbleSteps[i] || []).flat(); if (pb) return;
    if (want.length !== r.length || want.some((v, j) => !Object.is(v, r[j]))) { pb = i + 1; console.log(`pebbles after step ${i + 1}: the page ${JSON.stringify(st.pebbleSteps[i])}, arbor ${JSON.stringify(r)}`); } });
  if (!pb) console.log(`${pebs.length} steps: the pebbles as the page's every step (${st.pebbleSteps.filter(ps => ps.some(p => !p[7])).length} with one falling)`); }
if (!bad) console.log(`${rows.length} steps: every stage (${STAGES.map(s => s[0]).join(', ')}) draws as the page's`);
// (the bits flying after each step's drawing, beside the page's: dirt from each tile dug, the dust from a slide (the world's random
// numbers) and from a dash (the dump held the page's Math.random at a half, as the slice's check does))
if (st.partSteps) { let bb = 0; bitsOf.forEach((r, i) => { const want = (st.partSteps[i] || []).flat(); if (bb) return;
    if (want.length !== r.length || want.some((v, j) => !Object.is(v, r[j]))) { bb = i + 1; console.log(`bits after step ${i + 1}: the page ${JSON.stringify(st.partSteps[i]).slice(0, 400)}, arbor ${JSON.stringify(r).slice(0, 400)}`); } });
  if (!bb) console.log(`${bitsOf.length} steps: the bits flying as the page's every step (${Math.max(...st.partSteps.slice(0, bitsOf.length).map(p => p.length))} at most at once)`); }
// (the gnome after each step (x, y, vx, vy, ev, dc, dr, dt), beside the page's: each step's world the slice's own)
{ let tb = 0; traceR.forEach((r, i) => { if (tb) return; const want = st.trace[i]; if (!want || want.some((v, j) => v !== r[j])) { tb = i + 1; console.log(`the gnome after step ${i + 1}: the page ${JSON.stringify(want)}, arbor ${JSON.stringify(r)}`); } });
  if (!tb) console.log(`${traceR.length} steps: the gnome as the page's every step`); }
// (riding Clover: each step's ride (the restart's own banner before the script aside), carrots and Clover, and the banner standing (where the page's is a ride's: a thing found pauses the
// page instead, its card not a banner, which the slice shows as a banner))
if (st.rideSteps) { let rb = 0; rideR.forEach((r, i) => { if (rb) return; const want = [...st.rideSteps[i], ...(st.carpetSteps ? st.carpetSteps[i] : [])]; if (want.some((v, j) => v !== r[j])) { rb = i + 1; console.log(`the ride after step ${i + 1}: the page ${JSON.stringify(want)}, arbor ${JSON.stringify(r)}`); } });
  const dec = r => new TextDecoder().decode(new Uint8Array(r)); let bb = 0, said = 0;
  bannerR.forEach((r, i) => { const want = st.banners[i]; if (bb || !want || want === '🔄 This world, as it began') return; said++; if (want !== dec(r)) { bb = i + 1; console.log(`the banner after step ${i + 1}: the page ${JSON.stringify(want)}, arbor ${JSON.stringify(dec(r))}`); } });
  if (!rb) console.log(`${rideR.length} steps: the ride, the carrots and Clover${st.carpetSteps ? ', and the carpet,' : ''} as the page's every step (${rideR.filter(r => r[0]).length} riding)`);
  if (!bb) console.log(`${said} steps with a banner: each the page's (${[...new Set(st.banners.slice(0, bannerR.length).filter(Boolean))].length} different)`); }
