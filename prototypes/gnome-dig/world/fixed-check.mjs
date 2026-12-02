// gnome-dig/world: arbor's jsFixed against JavaScript's toFixed (world/gw/w/fixedCheck.p37 compiled): the same values, the same text
import fs from 'node:fs';
const X = (await WebAssembly.instantiate(fs.readFileSync(process.argv[2]))).instance.exports;
const t = X.main(); let s = ''; const n = X.text_length(t); for (let k = 0; k < n; k++) s += String.fromCharCode(X.text_byte(t, k));
const got = s.split(','); let seed = 42, bad = 0, first = null;
for (let i = 0; i < 200000; i++) { seed = (seed * 48271) % 2147483647; const u = seed / 2147483647;
  const x = i % 4 === 0 ? u : i % 4 === 1 ? u * u : i % 4 === 2 ? Math.floor(u * 2000) / 1000 + 0.0005 : u * 100;
  const want = x.toFixed(i % 4); if (got[i] !== want) { bad++; first = first || { i, x, want, got: got[i] }; } }
console.log(bad ? `${bad} differ, first ${JSON.stringify(first)}` : 'all 200,000 the same as toFixed');
