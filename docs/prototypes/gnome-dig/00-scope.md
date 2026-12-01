# gnome-dig — scope

**Question.** Can a swarm build a real-time game in arbor, at 60 Hz in the browser? The game
is Matthew Hammer's *Gnome dig* (`~/Projects/hazeljs-examples/dig/`, Apache-2.0 code, CC-BY
words and pictures): its rules are Hazel (`dig/rules/Dig.hz` 320 lines, `Scene.hz` 143) and its
page is JavaScript (`dig/app.js`, 1,100 lines of canvas drawing). A side quest, not a numbered
prototype: a copy of p37 (`prototypes/p37-typed-modules`, the swarm harness and typed modules),
on branch `gnome-dig`, worktree `~/Projects/arbor-gnome-dig`. The tooling keeps p37's names
(`p37` command, `.p37` files).

This first step is a performance spike, done by hand before any swarm: port the game's hot
path into the language, give apps a way to draw like the real page, and find what 60 Hz needs.

## What was built

- **Drawing.** `Node.Paint W H [Draw]`, a canvas-2D command list run in order on a real
  `<canvas>` (scaled by the device pixel ratio). `Draw` mirrors the context: `Fill`, `Stroke`,
  `LineWidth`, `Alpha`, `Font`, `Cap`, `Join`, `Blend`; `Save`, `Restore`, `Translate`,
  `Rotate`, `Scale`; `Begin`, `MoveTo`, `LineTo`, `QuadTo`, `BezierTo`, `Arc`, `Ellipse`,
  `RectPath`, `Close`, `FillPath`, `StrokePath`, `Clip`; `FillRect`, `StrokeRect`, `FillText`;
  `LinearFill` / `RadialFill` with `[Stop]`; `Group [Draw]` (save, draws, restore); and
  `Layer KEY W H ({} -> [Draw])`. All coordinates are `Float`. `Canvas` / `Shape` (SVG) stay.
  The real page's drawing (arcs, ellipses, curves, gradients, alpha, clips, blend modes) has an
  equivalent for every call except `drawImage` of its own offscreen canvases, which is `Layer`.
- **`Layer`** is the real page's offscreen-canvas trick as a command: the host paints a layer
  once per key into an offscreen canvas and composites it afterwards (under the current
  transform, alpha, clip and blend). Its commands are a function the host calls only on a
  miss, so the VM does not rebuild a static scene every frame. Contract: one key, one picture.
- **`Sub.KeyUps (Text -> msg)`** beside `Keys`, for held keys.
- **The play page's frame loop** (`webplay/`): `Every` timers run from one
  `requestAnimationFrame` loop, firing what came due (at most four a frame) and drawing once a
  frame if anything changed. Before, each timer was a `setInterval` and every message redrew.
  A `16` ms timer fires once a display frame at 60 Hz and every other frame at 120 Hz.
- **VM caches** (`src/vm.re`, `src/pipeline.re`): a code object's functions as an array, looked
  up once per store (with a one-entry cache by physical equality of the hash, as most calls stay
  in one code object); a global's value cached per store; float literals parsed once
  (`#floatLit`); records whose labels are already sorted are built without a sort. No code
  format or hash changed.
- **Measurement.** `p37 bench APP SCRIPT [--n N]` times update / view / reading the view
  natively, message by message. The play page times step, view, node, DOM, paint, info, subs and
  the whole frame (`p37.perf()`); `scripts/perf-browser.mjs PAGE APP [SECS] [SHOT]` runs an app
  live in headless Chrome pressing arrows and prints them (`PROFILE=f.cpuprofile` adds a CPU
  profile, top self time). `scripts/spike.sh OUT [APP]` rebuilds the whole spike and runs both.
- **The spike game** (`spike/dig/`, 40 terms): Gnome dig's ground generation, digging, boulders
  (wobble, fall, squash), animals (drop, walk out of the sunlight), monsters (chase, sunlight
  ray casts, burn, burrow), the lantern, ground water and air, lives and levels, ported by hand
  to `Int`s (Park–Miller by Schrage's method, exact in 32 bits). Not ported: the robot, the love
  blast, the lantern and love-shooter pickups, bedrock, the reachability prune, the scene.
  Five apps over one `step`: `app` (SVG shapes), `app2` (a painting, ~3,100 commands),
  `appX2` / `appX3` (6,400 / 9,900 commands), `appL` (`app2`'s picture with a 300-root scene
  and the earth texture in layers: 244 commands a frame).

## Findings

Times are medians in headless Chrome, 1280×900, DPR 1, unless said; native is the `p37 bench`.

1. **The rules are not the problem.** A step (digging, boulders, sunlit monsters, animals)
   takes 0.7–0.9 ms in the browser after the caches (1.2–1.3 before), 0.3–0.5 natively. The
   hand port is list-based (`at` / `setAt` walk the 224-cell list) and still fits.
2. **Drawing through the VM is the cost: about 1.4–1.6 µs per command in the browser.** View
   times: 3,100 commands 4.3 ms, 6,400 8.7 ms, 9,900 15.7 ms (55 fps). Reading the view, the
   DOM and the canvas calls themselves are each under 1 ms at those sizes.
3. **The real game makes about 1,600 canvas calls a frame** (counted by wrapping its 2D context
   while its robot played: median 1,581, p90 1,740: `fillRect` 633, `lineTo` 194, `beginPath`
   169, …) and **composites 11 pre-rendered layers with `drawImage`** (sky, roots, threads,
   burrows, back, fore, light; the dug area as a clip). Its scene is never redrawn per frame.
4. **With `Layer`, a richer picture than the real game's costs 1.0 ms a frame** (appL: step
   0.9, view 0.7, paint 0.1); without it, the same picture redrawn each frame cost 16 ms.
   So 60 Hz holds if the swarm draws the way the real page does: the static scene in layers,
   the moving things as commands.
5. **The VM caches were worth 2–3×.** Native view 4.9 → 2.4 ms, update 0.54 → 0.34 ms; browser
   view 12.1 → 4.2 ms, frame 12.8 → 5.0 ms. Before them, per call: the code object looked up by
   hashing its 64-character hash and its function found by `List.nth`; every global (a
   constructor, a helper in another term) through the memo table; every float literal parsed.
   After them the native profile is mostly the GC and the machine loop.
6. **In a real Chrome window** (DPR 2, a 120 Hz display), appL ticks at 60 Hz with frames of
   1.6 ms (p90 2.2) and no animation frame over 20 ms.
7. **Language friction for drawing code**, met in the port:
   - float arithmetic needs its own operators (`+.` `*.`), and a negative literal in an
     expression is `(-5.0)` or `0.0 -. 5.0`; every `Int` coordinate needs `#toFloat`;
   - `++` is text only, so every list concatenation is a hand-written `cat` (and costs a call
     per element); `Group [Draw]` lets a view nest lists instead;
   - an app whose view sends no messages is generalized (`view: forall a. …`) and is then not
     recognised as an app; it needs `(view : Model -> Node Msg)`;
   - `open` is reserved (a natural name for a cell's state).
8. **A p37 bug:** `p37 new`, an edit, then `p37 release` tagged a head without the edit (the
   release grafted as empty). With a `p37 status` before the release it is fine. README says
   each command takes in edits first.

## Limits

- The robot (Hazel's 🤖 player) is not ported. It is a breadth-first search over the grid with
  list membership (`has`), several searches a move. Compiled Hazel takes up to 2.1 ms a move;
  through this VM it may take tens. Not measured yet (see open questions).
- The spike has no tests, no robot, no scene generator and no sound.
- `Layer` keys are trusted: a key reused for a different picture shows the old one. The cache
  holds 64 layers and is cleared when the app starts.
- The workbench (`web/`) shows a painting as a placeholder line; only the play page paints.
