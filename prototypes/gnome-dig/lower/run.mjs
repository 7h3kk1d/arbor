// gnome-dig: run a module p37 wasm made (its `main`), and print its value: an Int, a Float,
// a Text, or a list of them (read through the module's list_* and text_* exports).
//   node lower/run.mjs M.wasm [REPEAT]      REPEAT: call main that many times and time each
import fs from 'node:fs';
const [file, repeat = '1'] = process.argv.slice(2);
let mod;
try { mod = await WebAssembly.compile(fs.readFileSync(file)); }
catch (e) { console.log('invalid module:', e.message); process.exit(1); }
const X = (await WebAssembly.instantiate(mod)).exports;
const text = t => { const n = X.text_length(t); let s = ''; for (let k = 0; k < n; k++) s += String.fromCharCode(X.text_byte(t, k)); return s; };
const show = v => {
  if (typeof v === 'number') return String(v);
  if (v === null) return '[]';
  switch (X.kind(v)) {
    case 0: return JSON.stringify(text(v));
    case 1: return String(X.box_int(v));
    case 2: return String(X.box_float(v));
    case 3: { const out = []; let l = v; while (!X.list_is_null(l)) { out.push(show(X.list_head(l))); l = X.list_tail(l); } return '[' + out.join(', ') + ']'; }
    default: return '‹a value›';
  }
};
let v; const times = [];
for (let k = 0; k < +repeat; k++) { const t0 = performance.now(); v = X.main(); times.push(performance.now() - t0); }
console.log(show(v));
console.log(`main: ${times.map(t => t.toFixed(1)).join(', ')} ms`);
