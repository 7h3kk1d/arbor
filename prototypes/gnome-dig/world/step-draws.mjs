// how many of the page's random numbers each step drew (in its tick, then in its drawing), from step-dump's seeds
//   node world/step-draws.mjs world/ref/script-NAME/state.json [n]
import fs from 'node:fs';
const st = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
const next = s => (s * 1103515245 + 12345) & 0x7fffffff;   // (as the page computes it: in doubles)
const count = (a, b) => { let n = 0; while (a !== b && n < 100000) { a = next(a); n++; } return a === b ? n : -1; };
let prev = st.seed0; const rows = [];
st.seeds.forEach(([t, d], i) => { rows.push([i + 1, count(prev, t), count(t, d)]); prev = d; });
const tickHist = {}, drawHist = {};
for (const [, a, b] of rows) { tickHist[a] = (tickHist[a] || 0) + 1; drawHist[b] = (drawHist[b] || 0) + 1; }
console.log('frame0', st.frame0, 'VW,VH', st.vwh, 'tick draws:', tickHist, 'draw draws:', drawHist);
console.log(rows.slice(0, +(process.argv[3] || 30)).map(r => r.join(':')).join(' '));
