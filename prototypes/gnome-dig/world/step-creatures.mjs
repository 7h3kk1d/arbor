// gnome-dig/world: the slice's beavers, trees' felling, dams and rivers after a key script (world/gw/w/stepBeavers.p37, compiled with the
// frame the original's build began at) against the original's (world/ref/script-NAME/state.json, as world/step-dump.mjs wrote it)
//   node world/step-creatures.mjs M.wasm [NAME]
import fs from 'node:fs';
const [WASM, NAME = 'script1'] = process.argv.slice(2);
const st = JSON.parse(fs.readFileSync(new URL(`ref/script-${NAME}/state.json`, import.meta.url), 'utf8'));
const X = (await WebAssembly.instantiate(fs.readFileSync(WASM))).instance.exports;
let l = X.main(st.frame0, +NAME.replace(/\D/g, '') || 1, st.cam0[0], st.cam0[1], st.vwh[0], st.vwh[1]); const rows = []; while (!X.list_is_null(l)) { let f = X.list_head(l); const xs = []; while (!X.list_is_null(f)) { xs.push(X.box_float(X.list_head(f))); f = X.list_tail(f); } rows.push(xs); l = X.list_tail(l); }
const nb = st.beavers.length, nt = st.trees.length;
const want = [...st.beavers.map(e => [e.x, e.face, e.job, e.t, e.tree, e.lodge, e.dam, e.felled, +e.laid, +e.cut, e.px, e.py]),
  ...st.trees.map(t => [t.x, +t.alive, t.grow, t.fallAt, t.fallDir, t.regrow, t.logs, t.logsMax, t.pileSeed, t.cut, t.pieces]),
  st.dams.flatMap(d => [d.at, d.logs]), st.levels, [st.damAt, st.frame]];
let bad = 0; const name = i => i < nb ? `beaver ${i}` : i < nb + nt ? `tree ${i - nb} (x ${want[i][0]})` : ['the dams', 'the rivers\' levels', 'damAt, frame'][i - nb - nt];
want.forEach((w, i) => { const g = rows[i] || []; const k = w.findIndex((v, j) => !Object.is(v, g[j])); if (k >= 0 || g.length !== w.length) { bad++; if (bad <= 8) console.log(`${name(i)}: the page ${JSON.stringify(w)}, arbor ${JSON.stringify(g)}`); } });
console.log(`${want.length} rows (${nb} beavers, ${nt} trees, the dams, the rivers, the clock): ${bad ? bad + ' differ' : 'every one the same'}`);
