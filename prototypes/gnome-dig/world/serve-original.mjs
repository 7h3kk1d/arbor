// gnome-dig/world: serve ~/Projects/hazeljs-examples (Matthew's site, a comparison tool) on a port, with the files whose names
// differ only in case (world/rules/Water.hz and water.hz) read from git by their exact names: on macOS's case-insensitive disk the
// checkout keeps only one of them, and the page needs both.
//   node world/serve-original.mjs [port]
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
const ROOT = process.env.HOME + '/Projects/hazeljs-examples', PORT = +(process.argv[2] || 8771);
const CASED = new Set(['world/rules/Water.hz', 'world/rules/water.hz']);
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.css': 'text/css', '.svg': 'image/svg+xml', '.png': 'image/png', '.webmanifest': 'application/manifest+json' };
http.createServer((req, res) => {
  let p = decodeURIComponent(new URL(req.url, 'http://x').pathname).replace(/^\/+/, '');
  if (p === '' || p.endsWith('/')) p += 'index.html';
  try {
    let body = CASED.has(p) ? execFileSync('git', ['-C', ROOT, 'show', 'HEAD:' + p]) : fs.readFileSync(path.join(ROOT, p));
    // (for the step checks: the page's random state, read and set through the test hook; nothing else of the page changes)
    if (p === 'world/app.js') body = Buffer.from(String(body).replace('if (Q.has("test")) window.WorldTest = {', 'if (Q.has("test")) window.WorldTest = { seed: v => (v === undefined ? seedRand : (seedRand = v)), VWH: () => [VW, VH],')
      .replace('const rand = () => { seedRand =', 'const rand = () => { if (window.__RT) window.__RT.push(new Error().stack.split("\\n")[2].trim().split(" ")[1]); seedRand ='));   // (and, with window.__RT an array, each draw's caller)
    res.writeHead(200, { 'content-type': TYPES[path.extname(p)] || 'text/plain', 'cache-control': 'no-store' }); res.end(body);
  } catch (e) { res.writeHead(404); res.end('not found'); }
}).listen(PORT, '127.0.0.1', () => console.log('serving', ROOT, 'on', PORT));
