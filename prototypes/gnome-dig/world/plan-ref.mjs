// gnome-dig/world: Gnome world's plan from the original Hazel (hazeljs, a tool here: never part of arbor's runtime),
// for comparison with the arbor port (world/gnome/plan).  node world/plan-ref.mjs SEED [SEED…]
import Hazel from 'hazeljs';
import { readFileSync } from 'node:fs';
const dir = process.env.HOME + '/Projects/hazeljs-examples/world/rules/';
const read = f => readFileSync(dir + f, 'utf8').replace(/\s+$/, '');
const r = Hazel.runProgram({ preamble: read('preamble.hz'), modules: [{ name: 'World', text: read('World.hz') }], tail: '(plan = World.plan)' });
if (!r.ok) { console.log('did not build', JSON.stringify(r.errors).slice(0, 500)); process.exit(1); }
for (const s of process.argv.slice(2)) {
  const p = r.value.plan(+s);
  console.log(JSON.stringify({ seed: p.seed, surface: p.surface, layers: p.layers.map(l => [l.kind, l.thick]), table: p.table,
    places: p.places.map(q => [q.kind, q.x, q.y, q.w, q.h, q.v]) }));
}
