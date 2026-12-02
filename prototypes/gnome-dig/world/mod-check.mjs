// gnome-dig/world: arbor's jsMod against JavaScript's % (world/gw/w/modCheck.p37 compiled): the same pairs, the remainders' bits digested
import fs from 'node:fs';
const X = (await WebAssembly.instantiate(fs.readFileSync(process.argv[2]))).instance.exports;
const t = X.main(); let got = ''; for (let k = 0; k < X.text_length(t); k++) got += String.fromCharCode(X.text_byte(t, k));
const rs = []; let s = 7; for (let k = 0; k < 400000; k++) { s = (s * 48271) % 2147483647; rs.push(s); }
const dv = new DataView(new ArrayBuffer(8)), mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
let h = -2128831035;
for (let i = 0; i < 200000; i++) { const u = rs[2 * i] / 2147483647, v = rs[2 * i + 1] / 2147483647;
  const a = (u - 0.3) * (i % 3 === 0 ? 1000 : i % 3 === 1 ? 123456.789 : 7), b = 0.5 + v * 700; h = mixF(h, a % b); }
console.log(String(h) === got ? 'all 200,000 the same as %' : `differ: JavaScript ${h}, arbor ${got}`);
