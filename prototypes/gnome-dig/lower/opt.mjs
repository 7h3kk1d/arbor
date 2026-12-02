// gnome-dig: the single optimizing pass over a linked module (Binaryen's wasm-opt, as a library).
//   node lower/opt.mjs IN.wasm OUT.wasm [LEVEL=3] [SHRINK=0]
import fs from 'node:fs';
import binaryen from 'binaryen';
const [inp, out, level = '3', shrink = '0'] = process.argv.slice(2);
const m = binaryen.readBinary(fs.readFileSync(inp));
// only the standard features this code uses (Features.All lets Binaryen emit encodings browsers reject)
const F = binaryen.Features;
m.setFeatures(F.GC | F.ReferenceTypes | F.TailCall | F.Multivalue | F.BulkMemory | F.SignExt | F.MutableGlobals | F.NontrappingFPToInt);
if (!m.validate()) { console.log('the module does not validate'); process.exit(1); }
binaryen.setOptimizeLevel(+level); binaryen.setShrinkLevel(+shrink);
// the functions' names kept (the name section), so a profile names arbor's terms, not wasm-function[n]
binaryen.setDebugInfo(true);
// INLINE=1: inline much more (the per-tile code is chains of tiny functions)
if (process.env.INLINE) { binaryen.setAlwaysInlineMaxSize(+(process.env.INLINE_ALWAYS || 40)); binaryen.setFlexibleInlineMaxSize(+(process.env.INLINE_FLEX || 400)); binaryen.setOneCallerInlineMaxSize(+(process.env.INLINE_ONE || 2000)); }
const t0 = performance.now();
m.optimize();
const bytes = m.emitBinary();
fs.writeFileSync(out, bytes);
console.log(`optimized ${inp} (${fs.statSync(inp).size} bytes) -> ${out} (${bytes.length} bytes) in ${(performance.now() - t0).toFixed(0)} ms`);
