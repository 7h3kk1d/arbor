// gnome-dig: time a compiled term that is a function of a step count: main(n).
//   node lower/bench.mjs M.wasm [N=60] [ROUNDS=5]
// Calls main(0) and main(N) alternately, ROUNDS times each after a warm-up; a step is the
// difference of the fastest of each, over N (the machine's noise only ever adds). Prints main(N)'s value (a text) to check it.
import fs from 'node:fs';
const [file, N = '60', R = '9'] = process.argv.slice(2);
const X = (await WebAssembly.instantiate(fs.readFileSync(file))).instance.exports;
const text = t => { const n = X.text_length(t); let s = ''; for (let k = 0; k < n; k++) s += String.fromCharCode(X.text_byte(t, k)); return s; };
const time = n => { const t0 = performance.now(); const v = X.main(n); return [performance.now() - t0, v]; };
time(0); time(+N);                                  // warm up: both paths compiled by the optimizing tier
const a = [], b = []; let v;
for (let r = 0; r < +R; r++) { a.push(time(0)[0]); const [t, x] = time(+N); b.push(t); v = x; }
const med = xs => [...xs].sort((p, q) => p - q)[xs.length >> 1];
const min = xs => Math.min(...xs);
console.log(`main(${N}) = ${JSON.stringify(text(v))}; a step ${((min(b) - min(a)) / +N).toFixed(3)} ms (fastest of ${R}; by medians ${((med(b) - med(a)) / +N).toFixed(3)})`);
