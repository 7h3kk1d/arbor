// gnome-dig/world: the slice against the original Gnome world, the same headless Chrome, the same canvas (1280 x 720: the original's window shortened to make it so), the same keys
// (right held, then left, a jump now and then) for SECONDS each: the original's own timings (its PERF: the world's steps a frame, the
// drawing a frame, and its drawing part by part) beside the slice's (the play page's p37.perf(): the step, the view, reading it, the
// painting). The gap between the two is the measure of how arbor is doing as each layer lands, not the frames a second.
//   node world/perf-compare.mjs [SECONDS] [original url] [slice url]
import { chrome } from '../../../../hazeljs-examples/node/cdp.mjs';
const SECS = +(process.argv[2] || 8), WARM = +(process.env.WARM || 7000);   // (WARM ms after loading before measuring: the first 300 frames every water block is awake, in both)
const ORIG = process.argv[3] || 'http://127.0.0.1:8771/world/?test=1', MINE = process.argv[4] || 'http://127.0.0.1:8772/play/play.html?app=w/play';
const sleep = ms => new Promise(r => setTimeout(r, ms));
const med = a => { const b = [...a].sort((x, y) => x - y); return b.length ? b[Math.floor(b.length / 2)] : NaN; }, p90 = a => { const b = [...a].sort((x, y) => x - y); return b.length ? b[Math.floor(b.length * 0.9)] : NaN; };
const KEYS = `(k, down) => { const e = new KeyboardEvent(down ? 'keydown' : 'keyup', { key: k, bubbles: true }); (document.activeElement || document.body).dispatchEvent(e); }`;
async function drive(P) {   // right for half the time, then left, up pressed every second
  await P.eval(`window.__key = ${KEYS}; true`);
  const t0 = Date.now(); let side = 'ArrowRight'; await P.eval(`__key('${side}', true)`);
  while (Date.now() - t0 < SECS * 1000) {
    if (side === 'ArrowRight' && Date.now() - t0 > SECS * 500) { await P.eval(`__key('ArrowRight', false); __key('ArrowLeft', true)`); side = 'ArrowLeft'; }
    await P.eval(`__key('ArrowUp', true)`); await sleep(120); await P.eval(`__key('ArrowUp', false)`); await sleep(880);
  }
  await P.eval(`__key('${side}', false)`);
}
const C = await chrome({ bin: process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' });
const out = {};
try {
  { const P = await C.open(ORIG, 'original');
    await P.until('!!(window.WorldTest && WorldTest.S.g && WorldTest.S.built && WorldTest.S.built.ok)', 'the original built');
    // (the same picture as the slice's: the original sizes its canvas to its window, so the window shortened until its canvas is
    // 1280 x 720, as the slice's is; it painted 13% more before)
    for (let tries = 0; tries < 3; tries++) {
      const v = await P.eval('({ ch: document.querySelector("canvas").height, cw: document.querySelector("canvas").width, ih: innerHeight, iw: innerWidth })');
      if (v.ch === 720) break;
      await P.send('Emulation.setDeviceMetricsOverride', { width: v.iw, height: v.ih - (v.ch - 720), deviceScaleFactor: 1, mobile: false });
      await P.eval('dispatchEvent(new Event("resize")), true'); await sleep(600); }
    await sleep(WARM);
    const ticks = [], draws = []; let stop = false;
    const poll = (async () => { while (!stop) { const v = await P.eval('({ t: WorldTest.PERF.ticks.slice(), d: WorldTest.PERF.draws.slice() })'); ticks.push(...v.t); draws.push(...v.d); await sleep(1000); } })();
    await drive(P); stop = true; await poll;
    const parts = await P.eval('Object.fromEntries(Object.entries(WorldTest.PERF.parts).map(([k, v]) => [k, +v.toFixed(2)]))');
    const view = await P.eval('({ w: document.querySelector("canvas") && document.querySelector("canvas").width, h: document.querySelector("canvas") && document.querySelector("canvas").height })');
    out.original = { world: { median: med(ticks), p90: p90(ticks) }, drawing: { median: med(draws), p90: p90(draws) }, parts, canvas: view }; }
  { const P = await C.open(MINE, 'slice');
    await P.until('!!(window.p37 && window.p37.perf && document.querySelector("canvas"))', 'the slice running');
    await sleep(WARM);
    await drive(P);
    const pf = JSON.parse(await P.eval('window.p37.perf()'));
    const pick = k => pf[k] ? { median: pf[k].median, p90: pf[k].p90 } : null;
    out.slice = { step: pick('step'), view: pick('view'), node: pick('node'), paint: pick('paint'), frame: pick('frame') }; }
} finally { C.close(); }
const o = out.original, s = out.slice, f = v => (v == null || Number.isNaN(v) ? '–' : v.toFixed(2));
const sliceDraw = ['view', 'node', 'paint'].reduce((a, k) => a + (s[k] ? s[k].median : 0), 0);
console.log(`original (canvas ${o.canvas.w}x${o.canvas.h}): world ${f(o.world.median)} ms (p90 ${f(o.world.p90)}), drawing ${f(o.drawing.median)} ms (p90 ${f(o.drawing.p90)})`);
console.log(`slice    (canvas 1280x720):  step ${f(s.step && s.step.median)} ms (p90 ${f(s.step && s.step.p90)}), drawing ${f(sliceDraw)} ms = view ${f(s.view && s.view.median)} + read ${f(s.node && s.node.median)} + paint ${f(s.paint && s.paint.median)}`);
console.log('original by part (ms, its running average):', JSON.stringify(o.parts));
