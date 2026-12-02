// gnome-dig: how fast an app runs in the play page, live.
//
//   node scripts/perf-browser.mjs PAGE_DIR APP [SECONDS] [SHOT.png]
//
// PAGE_DIR holds play.html, play.js and party.js (scripts/play.sh writes them).
// The app runs on its own timers for SECONDS (default 5) while arrow keys are
// pressed now and then; then the page's per-part timings (window.p37.perf())
// and the frames per second it actually managed are printed.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';

const [pageDir, app, secs = '5', shotFile] = process.argv.slice(2);
const sleep = ms => new Promise(r => setTimeout(r, ms));
const candidates = [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  '/Applications/Chromium.app/Contents/MacOS/Chromium', '/usr/bin/google-chrome', '/usr/bin/chromium'].filter(Boolean);
const chromePath = candidates.find(p => fs.existsSync(p));
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'gd-chrome-'));
const chrome = spawn(chromePath, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
  '--no-first-run', '--no-default-browser-check', '--allow-file-access-from-files', 'about:blank'], { stdio: 'ignore' });
process.on('exit', () => { try { chrome.kill('SIGKILL'); } catch {} try { fs.rmSync(profile, { recursive: true, force: true }); } catch {} });
let port = null;
for (let i = 0; i < 100 && !port; i++) { try { port = +fs.readFileSync(path.join(profile, 'DevToolsActivePort'), 'utf8').split('\n')[0]; } catch { await sleep(100); } }
const url = 'file://' + path.resolve(pageDir, 'play.html') + '?app=' + encodeURIComponent(app);
const tab = await (await fetch(`http://127.0.0.1:${port}/json/new?${url}`, { method: 'PUT' })).json();
const ws = new WebSocket(tab.webSocketDebuggerUrl);
let id = 0; const pending = new Map(); const thrown = []; const logs = [];
ws.onmessage = e => { const m = JSON.parse(e.data); if (pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
  if (m.method === 'Runtime.exceptionThrown') thrown.push(m.params.exceptionDetails?.exception?.description || 'exception');
  if (m.method === 'Runtime.consoleAPICalled') logs.push(m.params.args.map(a => a.value ?? a.description).join(' ')); };
await new Promise(r => ws.onopen = r);
const send = (method, params = {}) => new Promise(r => { const i = ++id; pending.set(i, r); ws.send(JSON.stringify({ id: i, method, params })); });
const ev = async expr => (await send('Runtime.evaluate', { expression: expr, returnByValue: true, awaitPromise: true })).result?.result?.value;
await send('Runtime.enable');
await send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 900, deviceScaleFactor: 1, mobile: false });
let ready = false;
for (let i = 0; i < 300 && !ready; i++) { ready = await ev('!!(window.p37 && window.p37.ready)'); if (!ready) await sleep(100); }
if (!ready) { console.log('the play page did not load', thrown[0] || ''); process.exit(2); }
const keys = ['ArrowDown', 'ArrowDown', 'ArrowLeft', 'ArrowLeft', 'ArrowDown', 'ArrowRight', 'ArrowRight', 'ArrowRight', 'ArrowDown', 'ArrowUp'];
const press = async key => {
  const code = { ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40 }[key];
  await send('Input.dispatchKeyEvent', { type: 'rawKeyDown', key, windowsVirtualKeyCode: code });
  await send('Input.dispatchKeyEvent', { type: 'keyUp', key, windowsVirtualKeyCode: code });
};
const profiling = !!process.env.PROFILE;
if (profiling) { await send('Profiler.enable'); await send('Profiler.setSamplingInterval', { interval: 200 }); await send('Profiler.start'); }
// FIRST=KEY presses a key once before measuring (e.g. FIRST=h: Hazel plays); ROBOT=1 then presses no arrows
const press1 = async key => { await send('Input.dispatchKeyEvent', { type: 'keyDown', key, text: key }); await send('Input.dispatchKeyEvent', { type: 'keyUp', key }); };
if (process.env.FIRST) { await press1(process.env.FIRST); await sleep(300); }
const before = JSON.parse(await ev('p37.perf()'));
const t0 = Date.now();
let k = 0;
while (Date.now() - t0 < +secs * 1000) { if (!process.env.ROBOT) await press(keys[k++ % keys.length]); else if (++k % 12 === 0) await press1('x'); await sleep(250); }
const elapsed = (Date.now() - t0) / 1000;
const after = JSON.parse(await ev('p37.perf()'));
const frames = (after.frame?.n || 0) - (before.frame?.n || 0);
console.log(JSON.stringify(after, null, 1));
console.log(`frames drawn: ${frames} in ${elapsed.toFixed(1)} s = ${(frames / elapsed).toFixed(1)} per second`);
if (thrown.length) console.log('exceptions:', thrown.slice(0, 3));
console.log('status:', await ev('p37.last()'), '| compiled:', await ev('p37.compiled()'), '| window.APP_WASM:', await ev('typeof window.APP_WASM + " " + (window.APP_WASM ? window.APP_WASM.length : 0)'));
console.log('console:', JSON.stringify(logs.slice(0, 5)));
if (profiling) {
  // self time by function, the top 25
  const { result: { profile } } = await send('Profiler.stop');
  fs.writeFileSync(process.env.PROFILE, JSON.stringify(profile));
  const self = new Map(); const byId = new Map(profile.nodes.map(n => [n.id, n]));
  const dt = profile.timeDeltas; let total = 0;
  profile.samples.forEach((id, i) => { const n = byId.get(id); const k = `${n.callFrame.functionName || '(anon)'} ${n.callFrame.url.split('/').pop()}:${n.callFrame.lineNumber}`; self.set(k, (self.get(k) || 0) + (dt[i] || 0)); total += dt[i] || 0; });
  [...self.entries()].sort((a, b) => b[1] - a[1]).slice(0, 25).forEach(([k, v]) => console.log((100 * v / total).toFixed(1).padStart(5) + '%  ' + k));
}
if (shotFile) { const s = await send('Page.captureScreenshot', { format: 'png' }); fs.writeFileSync(shotFile, Buffer.from(s.result.data, 'base64')); }
process.exit(0);
