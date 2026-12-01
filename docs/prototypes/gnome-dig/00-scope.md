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

## The whole game (second round, 2026-12-01)

The user played the spike and asked for the rest of the real game, an fps counter, and a page
showing the game's code. Done by hand (the rules) and by one subagent (the look), not a swarm.

- **The rules, exactly.** All of `Dig.hz` is ported (bedrock, the reachability prune, the
  lantern and love-shooter pickups, the love blast, the diving gear, and the robot), in `Int`s.
  `dig/test/robotAsPlain{42,7,1234}` let the robot play 1,000 steps from three seeds and expect,
  every 50 steps, what `dig/plain.js` (Matthew's JavaScript twin) gives: position, points,
  level, lives, gems, ghosts, what happened. All three agree; at 3,000 steps (four levels,
  lives lost) they agreed too, under a larger budget.
- **The page as an app**: held keys (`Sub.KeyUps`), Enter/F the lantern, L the blast, space
  pauses, H or a button for 🤖 Hazel plays, a party after a level until a key, New game.
- **`Sub.Frame (Float -> msg)`**: once a display frame, with its time; the game keeps `now`
  and a smoothed `fps` in its model and draws them. The play page's header also shows its own
  meter ("NN fps · X ms a frame") for any app.
- **The look** (`dig/look` and 47 terms under `dig/look/`): `Scene.hz` ported, the real page's
  drawing (trees, plants, roots, mycelium, burrows and their creatures, tunnels with a back
  wall and roots in front, bedrock, gems, boulders, ghosts, animals, the gnome, water, items,
  the blast, sunlight shafts, the party) with static layers per level and a tunnel layer keyed
  by the cells. Animation state the real page keeps in JavaScript (slides, puffs, the party's
  start) is in the model (`Fx`, updated by `fxStep` after each step).
- **Times** (headless Chrome): playing by keys, frame 2.1 ms (view 1.8), 60 fps; with Hazel
  playing, frame 2.5 ms median, 6.5 p90, 59 fps. About 800 commands a frame.
- **Code page**: `scripts/game.sh OUT` builds the checkout with a five-change history (rules →
  robot → the app → measuring views → the look) and two pages: `OUT/play/play.html?app=dig/play`
  and `OUT/code/index.html`, the workbench showing that checkout (`p37 export --history`;
  the workbench reads `window.PARTY` instead of its demo app).

Findings:

9. **The robot's cost was the grid as a list.** Its searches ask about cells thousands of times
   a move, and each `cell` walks the 224-element list: 2% of steps took over 5 ms natively (up
   to 30). Reading the cells as a byte text built once a move (`#code`), and a byte-text set for
   the search's `seen`, brought that to 0.1% and p99 to 3 ms, every answer the same. A sealed
   grid module with this representation is the obvious swarm exercise.
10. **Animation state belongs in the model**, and needs a clock: without `Frame` an app cannot
    know the time, so cannot draw a bob or a fade or count frames a second.
11. **The level-start frame takes about 300 ms**: one scene grows 7,424 root segments (100 ms
    in the VM) and its layers are painted. It falls when the party starts.
12. **Host fixes found by the look**: the play page printed the whole model every frame (now
    only while it is open); the layer cache emptied all 64 at once (now the least recently used
    goes); a layer whose commands could not be computed was kept, blank (now not kept).
13. **Names and files**: arbor names are case-sensitive, macOS files are not, so `game.p37`
    overwrote the `Game` type. (Matthew's repository has the same collision: `Water.hz`,
    `water.hz`.)

## Limits

- No sound; no ladders and timbers in the tunnels; animals and worms do not fall smoothly.
- Done by hand and by one subagent: the swarm run is still to come.
- `Layer` keys are trusted: a key reused for a different picture shows the old one. The cache
  holds 64 layers and is cleared when the app starts.
- The workbench (`web/`) shows a painting as a placeholder line; only the play page paints.
