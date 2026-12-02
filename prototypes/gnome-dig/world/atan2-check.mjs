// gnome-dig/world: arbor's arctan2 against fdlibm's atan2 (world/fdlibm.mjs; world/gw/w/atan2Check.p37 compiled): the same pairs, bits digested
import fs from 'node:fs';
import { atan2 } from './fdlibm.mjs';
const X = (await WebAssembly.instantiate(fs.readFileSync(process.argv[2]))).instance.exports;
const t = X.main(); let got = ''; for (let k = 0; k < X.text_length(t); k++) got += String.fromCharCode(X.text_byte(t, k));
const rs = []; let s = 13; for (let k = 0; k < 400000; k++) { s = (s * 48271) % 2147483647; rs.push(s); }
const dv = new DataView(new ArrayBuffer(8)), mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
const SV = [0, -0, 1, -1, Infinity, -Infinity, NaN, 0.5, -3];
let h = -2128831035;
for (let i = 0; i < 200000; i++) { const u = rs[2 * i] / 2147483647, v = rs[2 * i + 1] / 2147483647, c = i % 4;
  const y = c === 0 ? (u - 0.5) * 200 : c === 1 ? (u - 0.5) * 0.00001 : c === 2 ? (u - 0.5) * 2 ** (Math.floor(v * 2000) - 1000) : SV[Math.floor(i / 4) % 9];
  const x = c === 0 ? (v - 0.5) * 200 : c === 1 ? (v - 0.5) * 3 : c === 2 ? (v - 0.5) * 2 ** (Math.floor(u * 2000) - 1000) : SV[Math.floor(i / 36) % 9];
  const r = atan2(y, x); h = r === r ? mixF(h, r) : mixF(h, 7); }
console.log(String(h) === got ? 'all 200,000 the same as fdlibm\'s atan2' : `differ: fdlibm ${h}, arbor ${got}`);
