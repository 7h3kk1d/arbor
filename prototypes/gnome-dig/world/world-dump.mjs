// gnome-dig/world: the original Gnome world page (served from ~/Projects/hazeljs-examples, a comparison tool: never arbor's
// runtime) in headless Chrome, its world built fresh for a level, and every part of it written to world/ref/level-L/: the tiles
// (mat, wat, bg, fix, gem, root, stone, shape, treeMask), the surface (surf0, top), and the places and things (JSON), with the
// page's own digest of each part (WorldTest.digest), so arbor's build can be compared part by part.
//   node world/world-dump.mjs [base url] [level]
import fs from 'node:fs';
import { chrome } from '../../../../hazeljs-examples/node/cdp.mjs';
const BASE = process.argv[2] || 'http://127.0.0.1:8771/', L = process.argv[3] || '1';
const OUT = new URL(`ref/level-${L}/`, import.meta.url); fs.mkdirSync(OUT, { recursive: true });
const C = await chrome({ bin: process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' });
try {
  const P = await C.open(BASE + 'world/?test=1', 'original');
  try { await P.until('!!(window.WorldTest && WorldTest.S.g && WorldTest.S.built && WorldTest.S.built.ok)', 'the rules built and the world made'); } catch (e) { console.log(P.console.slice(0, 12).join('\n')); console.log(await P.eval('JSON.stringify({lib: WorldTest && WorldTest.S.lib, failed: WorldTest && WorldTest.S.libFailed, built: WorldTest && WorldTest.S.built && Object.keys(WorldTest.S.built)})').catch(x => x.message)); throw e; }
  const d = await P.eval(`(() => { const T = WorldTest; T.S.asking = true; if (T.freshLevel) T.freshLevel(${JSON.stringify(L)}); else T.restartNow(); T.S.asking = true; return T.digest(); })()`);
  fs.writeFileSync(new URL('digest.json', OUT), JSON.stringify(d, null, 1));
  for (const k of ['mat', 'wat', 'bg', 'fix', 'gem', 'root', 'stone', 'shape', 'treeMask', 'surf0']) {
    const b64 = await P.eval(`(() => { const a = WorldTest.${k}; const u = new Uint8Array(a.buffer, a.byteOffset, a.byteLength); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode.apply(null, u.subarray(i, i + 32768)); return btoa(s); })()`);
    fs.writeFileSync(new URL(k + '.bin', OUT), Buffer.from(b64, 'base64'));
  }
  const keys = await P.eval(`Object.keys(WorldTest.S).filter(k => Array.isArray(WorldTest.S[k]))`);
  const S = await P.eval(`JSON.stringify(Object.fromEntries(${JSON.stringify(keys)}.map(k => [k, WorldTest.S[k]])), (() => { const seen = new WeakSet(); return (k, v) => { if (v instanceof Object && v.getContext) return undefined; if (v && typeof v === 'object' && !Array.isArray(v) && !ArrayBuffer.isView(v)) { if (seen.has(v)) return '↺'; seen.add(v); } return v; }; })())`);
  fs.writeFileSync(new URL('S.json', OUT), S);
  console.log('wrote', OUT.pathname, Object.keys(d).join(' '));
  console.log(P.console.slice(0, 5).join('\n'));
} finally { C.close(); }
