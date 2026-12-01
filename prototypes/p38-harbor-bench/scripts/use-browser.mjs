// p37, after phase 12: `p38 use --browser` and `p38 qa --browser`.
//
//   node scripts/use-browser.mjs PAGE_DIR SPEC.json SHOTS_DIR
//
// PAGE_DIR holds play.html, play.js and party.js (what `p38 use --browser`
// exports). SPEC is {mode: "use" | "qa", runs: [{name, app, steps}]}.
//
// Phase 12's QA agents used the apps through `p38 use`, which sends each
// gesture's message straight to the app. The play page a person uses was
// never exercised, and its bugs (a click lost while a game ticked, a text box
// that lost focus after one key) could not show. Here the same gestures go
// through the real page in headless Chrome, as a person's would:
//
//   click   the button is found on the page, scrolled to, checked visible and
//           not covered, and pressed with the mouse; the click must reach the app
//   type    the box is clicked (it must take the focus), its text selected, and
//           the text typed key by key; the box must then hold the text
//   key     the key is pressed with nothing focused; it must reach the app
//   tick    lets the app's timer fire N times. Timers are paused otherwise, so a
//           check gives the same result every run; with --live (spec.live) they
//           run on their own, as for a person, and tick waits for N firings
//   show    the view as `p38 use` writes it, plus a screenshot
//   expect  as `p38 use`
//
// What a gesture means (which button, which box) is the player's own
// Use.resolve, the function `p38 use` uses. Exit code 1 if anything failed.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';

const [pageDir, specFile, shotsDir] = process.argv.slice(2);
const spec = JSON.parse(fs.readFileSync(specFile, 'utf8'));
fs.mkdirSync(shotsDir, { recursive: true });
const sleep = ms => new Promise(r => setTimeout(r, ms));

// ---- Chrome ------------------------------------------------------------------------
const candidates = [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  '/Applications/Chromium.app/Contents/MacOS/Chromium', '/usr/bin/google-chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser'].filter(Boolean);
const chromePath = candidates.find(p => fs.existsSync(p));
if (!chromePath) { console.log('✗ no Chrome found: set CHROME to its path'); process.exit(2); }
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'p38-chrome-'));
const chrome = spawn(chromePath, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
  '--no-first-run', '--no-default-browser-check', '--allow-file-access-from-files', 'about:blank'], { stdio: 'ignore' });
const cleanup = () => { try { chrome.kill('SIGKILL'); } catch {} try { fs.rmSync(profile, { recursive: true, force: true }); } catch {} };
process.on('exit', cleanup);

let port = null;
for (let i = 0; i < 100 && !port; i++) {
  try { port = +fs.readFileSync(path.join(profile, 'DevToolsActivePort'), 'utf8').split('\n')[0]; } catch { await sleep(100); }
}
if (!port) { console.log('✗ Chrome did not start'); process.exit(2); }

const first = spec.runs[0]?.app || '';
const url = 'file://' + path.resolve(pageDir, 'play.html') + '?app=' + encodeURIComponent(first);
const tab = await (await fetch(`http://127.0.0.1:${port}/json/new?${url}`, { method: 'PUT' })).json();
const ws = new WebSocket(tab.webSocketDebuggerUrl);
let id = 0; const pending = new Map(); const thrown = [];
ws.onmessage = e => {
  const m = JSON.parse(e.data);
  if (pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
  if (m.method === 'Runtime.exceptionThrown') thrown.push(m.params.exceptionDetails?.exception?.description || m.params.exceptionDetails?.text || 'an exception');
};
await new Promise(r => ws.onopen = r);
const send = (method, params = {}) => new Promise(r => { const i = ++id; pending.set(i, r); ws.send(JSON.stringify({ id: i, method, params })); });
const ev = async expr => {
  const r = await send('Runtime.evaluate', { expression: expr, returnByValue: true, awaitPromise: true });
  if (r.result?.exceptionDetails) throw new Error(r.result.exceptionDetails.exception?.description || r.result.exceptionDetails.text);
  return r.result?.result?.value;
};
await send('Runtime.enable');
await send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 900, deviceScaleFactor: 1, mobile: false });

let ready = false;
for (let i = 0; i < 300 && !ready; i++) { try { ready = await ev('!!(window.p38 && window.p38.ready)'); } catch {} if (!ready) await sleep(100); }
if (!ready) { console.log('✗ the play page did not load' + (thrown.length ? ': ' + thrown[0] : '')); process.exit(2); }

// ---- real input -------------------------------------------------------------------------
const keyCodes = { Backspace: 8, Tab: 9, Enter: 13, Escape: 27, ' ': 32, ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, Delete: 46 };
async function press(key) {
  const code = keyCodes[key] ?? (key.length === 1 ? key.toUpperCase().charCodeAt(0) : 0);
  await send('Input.dispatchKeyEvent', { type: 'rawKeyDown', key, windowsVirtualKeyCode: code, nativeVirtualKeyCode: code });
  await send('Input.dispatchKeyEvent', { type: 'keyUp', key, windowsVirtualKeyCode: code, nativeVirtualKeyCode: code });
}
async function mouseClick(x, y) {
  await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y });
  await send('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button: 'left', clickCount: 1 });
  await sleep(80); // a person's click lasts about this long
  await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x, y, button: 'left', clickCount: 1 });
}
// where the k-th control of a kind is, after scrolling it into view; or why it cannot be pressed
const locate = (kind, i) => ev(`(() => {
  const e = p38.${kind === 'box' ? 'boxes' : 'buttons'}()[${i}];
  if (!e) return {error: 'it is not on the page'};
  e.scrollIntoView({block: 'center', inline: 'center'});
  const r = e.getBoundingClientRect();
  if (r.width < 1 || r.height < 1 || getComputedStyle(e).visibility === 'hidden') return {error: 'it is on the page but not visible'};
  const x = r.x + Math.min(r.width / 2, 40), y = r.y + r.height / 2;
  const top = document.elementFromPoint(x, y);
  if (!top || !(e === top || e.contains(top))) {
    const what = top ? (top.innerText || top.getAttribute('title') || top.tagName).trim().slice(0, 40) : 'nothing';
    return {error: 'it is covered by ' + JSON.stringify(what)};
  }
  return {x, y};
})()`);
const counts = () => ev('p38.counts()');
const shot = async file => { const s = await send('Page.captureScreenshot', { format: 'png' }); fs.writeFileSync(file, Buffer.from(s.result.data, 'base64')); };
const describe = s => s.replace(/\n/g, ' ⏎ ');

// ---- one run: the gestures in order, from the app's start -------------------------------
let shotN = 0;
async function runOne(r) {
  const said = []; let failed = 0;
  const no = (g, why) => { said.push(`> ${g}   ✗ ${why}`); failed++; };
  if (!(await ev(`p38.start(${JSON.stringify(r.app)})`))) { return { said: [`✗ no app ${r.app} on the page`], failed: 1 }; }
  // timers paused unless --live, so a check gives the same result every run
  await ev(`p38.pause(${spec.live ? 'false' : 'true'})`);
  await sleep(250);
  thrown.length = 0;
  const showNow = async label => {
    const file = path.join(shotsDir, `${String(++shotN).padStart(2, '0')}${r.name ? '-' + r.name.replace(/[^\w.-]+/g, '_') : ''}.png`);
    await shot(file);
    said.push(label, await ev('p38.show()'), `(screenshot: ${file})`);
  };
  for (const g of r.steps) {
    let a;
    try { a = await ev(`p38.resolve(${JSON.stringify(g)})`); } catch (e) { no(g, 'the page failed: ' + e.message.split('\n')[0]); continue; }
    const before = await counts();
    const lastBefore = await ev('p38.last()');
    switch (a.op) {
      case 'show': await showNow('> show'); break;
      case 'model': said.push('> model', await ev('p38.model()')); break;
      case 'expect': case 'expect-no': {
        const seen = (await ev('p38.show()')).includes(a.text);
        if (seen === (a.op === 'expect')) said.push(`> ${g}   ✓`);
        else no(g, a.op === 'expect' ? 'the view does not show ' + a.text : 'the view shows ' + a.text);
        break;
      }
      case 'click': {
        const at = await locate('button', a.index);
        if (at.error) { no(g, 'the button ' + at.error); break; }
        await mouseClick(at.x, at.y); await sleep(150);
        if ((await counts()).clicks === before.clicks) no(g, 'the click did not reach the app');
        else said.push(`> ${g}`);
        break;
      }
      case 'type': {
        const at = await locate('box', a.index);
        if (at.error) { no(g, 'the box ' + at.error); break; }
        await mouseClick(at.x, at.y); await sleep(100);
        if (!(await ev(`document.activeElement === p38.boxes()[${a.index}]`))) { no(g, 'clicking the box did not put the cursor in it'); break; }
        const had = await ev(`p38.boxes()[${a.index}].value`);
        await ev(`p38.boxes()[${a.index}].select()`);
        if (a.text === '') await press('Backspace');
        else for (const ch of a.text) { await send('Input.insertText', { text: ch }); await sleep(15); }
        await sleep(150);
        const holds = await ev(`(p38.boxes()[${a.index}] || {}).value`);
        const now = await counts();
        if (now.inputs === before.inputs && !(a.text === '' && had === '')) no(g, 'typing did not reach the app');
        else if (holds !== a.text) no(g, `after typing, the box holds ${JSON.stringify(describe(holds ?? '(the box is gone)'))}`);
        else said.push(`> ${g}`);
        break;
      }
      case 'key': {
        await ev('document.activeElement && document.activeElement.blur()');
        await press(a.text); await sleep(120);
        if ((await counts()).keys === before.keys) no(g, 'the key did not reach the app');
        else said.push(`> ${g}`);
        break;
      }
      case 'tick': {
        if (!spec.live) await ev(`p38.allow(${a.n})`);
        let ok = false;
        for (let i = 0; i < 40 * a.n + 50; i++) { if ((await counts()).ticks >= before.ticks + a.n) { ok = true; break; } await sleep(25); }
        if (ok) said.push(`> ${g}`); else no(g, 'the timer did not fire');
        break;
      }
      default: no(g, a.error);
    }
    const last = await ev('p38.last()');
    if (last !== lastBefore && /did not finish|failed/.test(last)) { said.push(`    ⚠ ${last}`); failed++; }
    if (thrown.length) { said.push(`    ⚠ the page threw: ${thrown.join('; ').split('\n')[0]}`); failed++; thrown.length = 0; }
  }
  if (spec.mode === 'use' && !r.steps.some(g => g.trim() === 'show')) await showNow('> show (the view at the end)');
  return { said, failed };
}

let failing = 0;
for (const r of spec.runs) {
  const o = await runOne(r);
  if (spec.mode === 'use') o.said.forEach(l => console.log(l));
  else if (o.failed === 0) console.log(`${r.name}  ✓ (${r.steps.length} steps on ${r.app}, in the browser)`);
  else { console.log(`${r.name}  ✗ on ${r.app}, in the browser`); o.said.filter(l => /✗|⚠/.test(l)).forEach(l => console.log('    ' + describe(l))); }
  if (o.failed) failing++;
}
if (spec.mode === 'qa') console.log(`usage checks in the browser: ${spec.runs.length} run, ${failing} failing (screenshots in ${shotsDir})`);
ws.close();
process.exit(failing ? 1 : 0);
