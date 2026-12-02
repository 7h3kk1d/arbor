// gnome-dig/world: arbor's fpow against fdlibm's pow (world/fdlibm.mjs; world/gw/w/powCheck.p37 compiled): the same pairs, the bits digested
import fs from 'node:fs';
import { pow } from './fdlibm.mjs';
const X = (await WebAssembly.instantiate(fs.readFileSync(process.argv[2]))).instance.exports;
const t = X.main(); let got = ''; for (let k = 0; k < X.text_length(t); k++) got += String.fromCharCode(X.text_byte(t, k));
const rs = []; let s = 11; for (let k = 0; k < 480000; k++) { s = (s * 48271) % 2147483647; rs.push(s); }
const dv = new DataView(new ArrayBuffer(8)), mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
const mixF = (h, x) => { dv.setFloat64(0, x, true); return mix(mix(h, dv.getInt32(4, true)), dv.getInt32(0, true)); };
const SX = [0, -0, 1, -1, 2, -2, Infinity, -Infinity, NaN, 0.5, -8], SY = [0, -0, 1, -1, 2, 0.5, 3, -3, Infinity, -Infinity, NaN, 1e10, 1.5];
let h = -2128831035;
for (let i = 0; i < 240000; i++) { const u = rs[2 * i] / 2147483647, v = rs[2 * i + 1] / 2147483647, c = i % 6;
  const x = c === 0 ? u : c === 1 ? u * 100 : c === 2 ? u * 2 ** (Math.floor(v * 2000) - 1000) : c === 3 ? 0 - u * 10 : c === 4 ? 1 + (u - 0.5) * 0.000001 : SX[Math.floor(i / 6) % 11];
  const y = c === 0 ? 0.3 + v * 1.5 : c === 1 ? v * 6 - 3 : c === 2 ? (u - 0.5) * 4 : c === 3 ? Math.floor(v * 20) - 10 : c === 4 ? (v - 0.5) * 1e10 : SY[Math.floor(i / 66) % 13];
  const r = pow(x, y); h = r === r ? mixF(h, r) : mixF(h, 7); }
console.log(String(h) === got ? 'all 240,000 the same as fdlibm\'s pow' : `differ: fdlibm ${h}, arbor ${got}`);
