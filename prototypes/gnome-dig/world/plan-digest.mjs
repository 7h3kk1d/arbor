// the digest world/gnome/planDigest computes, of the original Hazel's plans in world/ref/plans.jsonl
import fs from 'node:fs';
const mix = (h, v) => (Math.imul(h, 16777619) + v) | 0;
for (const line of fs.readFileSync(new URL('ref/plans.jsonl', import.meta.url), 'utf8').trim().split('\n')) {
  const p = JSON.parse(line); let h = mix(-2128831035, p.seed);
  for (const s of p.surface) h = mix(h, s);
  for (const [k, th] of p.layers) { h = mix(h, k); for (const t of th) h = mix(h, t); }
  for (const t of p.table) h = mix(h, t);
  for (const q of p.places) for (const v of q) h = mix(h, v);
  console.log(`seed ${p.seed}: ${h} (${p.places.length} places)`);
}
