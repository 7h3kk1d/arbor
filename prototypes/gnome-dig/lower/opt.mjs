// gnome-dig: the single optimizing pass over a linked module (Binaryen's wasm-opt, as a library).
//   node lower/opt.mjs IN.wasm OUT.wasm [LEVEL=3] [SHRINK=0]
import fs from 'node:fs';
import binaryen from 'binaryen';
const [inp, out, level = '3', shrink = '0'] = process.argv.slice(2);
const m = binaryen.readBinary(fs.readFileSync(inp));
m.setFeatures(binaryen.Features.All);
if (!m.validate()) { console.log('the module does not validate'); process.exit(1); }
binaryen.setOptimizeLevel(+level); binaryen.setShrinkLevel(+shrink);
const t0 = performance.now();
m.optimize();
const bytes = m.emitBinary();
fs.writeFileSync(out, bytes);
console.log(`optimized ${inp} (${fs.statSync(inp).size} bytes) -> ${out} (${bytes.length} bytes) in ${(performance.now() - t0).toFixed(0)} ms`);
