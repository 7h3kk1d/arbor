# Gnome world in arbor: what it would need

An assessment, not a plan of record (2026-12-01). Source: Matthew Hammer's
`~/Projects/hazeljs-examples/world/`, read by two agents (rules and state; drawing) and checked
against the code. A live measurement in headless Chrome did not get past the page's start: its
rules never finished building there (it loads Hazel's library from build.hazel.org), so the
drawing volumes below are estimates from the code.

## How big it is, beside Gnome dig

| | Gnome dig | Gnome world |
|---|---|---|
| ground | 14 × 16 = 224 cells, one list | 896 × 208 = 186,368 tiles, ~10 typed arrays (`mat`, `bg`, `fix`, `gem`, `root`, `stone`, `shape`, `treeMask`, `CAVE` bytes; `wat` Float32), ~2 MB |
| actors | ≤ 4 ghosts, 3 animals, ≤ 8 boulders | 80 villagers, 14 squirrels, 70 insects, 2 hawks, 5 beavers, frogs, ≤ 12 birds, bunnies, ≤ 72 boulders, cave bats and fish |
| view | the whole ground | a camera over ~32 × 19 ≈ 600 tiles, easing after the gnome |
| rules in Hazel | 463 lines | 1,866 lines (~201 KB) of rules, plus 29 drawing modules (~476 KB) |
| JavaScript | 1,100 lines | `app.js` 933 KB: building the world, digging, the water, saving, the camera, almost all drawing by default |
| per step | one `step` | gnome, boulders, water (two passes over awake 8 × 8 blocks), rivers, pumps, rain, beavers, trees, wind, squirrels, pebbles, villagers, wild animals, bunnies, particles |
| canvas calls a frame | ~1,600 + 11 layers | ~3,000–6,000 (estimated), most of it the ground, the walls and the grass |

Hazel is 14% of the game's own code and 22% of what is not drawing (Matthew's report 70). By
default the drawing is 0% Hazel: each of the 29 drawing modules has a JavaScript twin that is the
default, and "🌰 Most Hazel" switches them all on.

## What arbor would need, most important first

1. **A grid value with O(1) reads and cheap local updates.** Every system reads tiles (the
   gnome's window, boulders, the 5,000-tile search window, drawing); with lists that is hopeless
   at 186k. Two shapes fit arbor:
   - *chunked, persistent arrays*: the world as a tree of fixed chunks (say 16 × 16 tiles of
     bytes), an update copying one chunk. A dig touches one chunk; the water touches the awake
     ones (it already sleeps in 8 × 8 blocks). And chunks are content-addressed: unchanged chunks
     are shared between steps, saves are a handful of hashes, and a drawing layer keyed by a
     chunk's hash is invalidated exactly when the chunk changes.
   - *in-place update of uniquely held arrays* (Koka's Perceus, Clean's uniqueness, or an
     ST-like local region): what JavaScript does, kept pure from outside. Needs the VM to know an
     array has one owner.
   The first is the more arbor-shaped answer and should be tried first.
2. **The water.** An order-dependent, in-place sweep (each tile sees the writes made before it in
   the same pass) over the awake blocks: about 4,600 row calls and 37,000 tile visits a step.
   JavaScript takes 0.07–0.10 ms; Hazel 1.6–2.4 ms compiled. Through this VM, about 0.9M
   operations: 45–90 ms natively, 140–280 ms in the browser, against a 16.7 ms frame. Options: a
   local mutable region (item 1's second shape), a compiled backend (item 3) plus chunking, or a
   reformulation as a double-buffered automaton (different answers from the twin).
3. **A faster backend.** The VM is fine for Gnome dig (a step is 0.1–1 ms) but Gnome world runs
   ~170 actor steps, boulders, the gnome, the rivers and the water every step. Hazel itself
   needed hazel-jit (its interpreter is ~4,000× slower than compiled). In arbor a compiler to
   JavaScript is one more cached arrow: `code → js`, keyed by the code hash, loaded with
   `new Function` in the browser. It would also speed Gnome dig's views.
4. **Drawing: chunked layers and sprites.**
   - Layers per chunk, keyed by chunk hash (or chunk and version), for the ground, walls, tunnel
     backs and topsoil; a pixel budget for the cache (Matthew's: 70 pictures / 48 Mpx, LRU) and a
     paint budget a frame (his `PAINT`: 4 ms; new pictures wait).
   - `Blit KEY sx sy sw sh dx dy dw dh`: a source rectangle of a layer, scaled. Trees sway by
     blitting their sprite in 6–80 strips; the tile textures, stone tiles and edges are tiny atlases
     used many times a frame; great trees (up to 15 Mpx) are kept in strips.
   - `Pixels W H bytes`: the darkness map is an `ImageData` drawn scaled with smoothing.
   - Small commands: `RoundRect`, `LineDash`, an anticlockwise `Arc`, `TextAlign`/`Baseline`
     and a way to measure text (or the host lays out speech bubbles), image smoothing.
   - Grass (~800 calls a frame) batched into one path a colour, or a layer per wind phase.
   - Drawing that changes the page's state (lotus positions, petals spawned with `Math.random`,
     cave lights) becomes part of the model, as Gnome dig's `Fx` did.
5. **Number parity with the twins.** The page's random numbers are `seed * 1103515245 + 12345`
   in doubles, rounding past 2^53 (`Folk.hz` reproduces it in Floats: arbor's `Float` can too,
   its `Int` cannot); `seededR` hashes with `Math.sin` (needs an fdlibm `sin`, as p38 ported
   `exp`/`log`); every water write rounds to Float32 (needs an `#f32` rounding built-in or Float32
   arrays).
6. **Building the world**: about 1.7 million element writes from the plan. Needs array builders
   (`init n f`, or building chunk by chunk), not list cells.
7. **Search** (the speed run's way, A*): a heap and a best-cost table. Persistent trees cost Hazel
   46 ms against JavaScript's 5 for 20 searches. With item 1's arrays as scratch, or spread over
   frames.
8. **Actors** (folk, wild animals, birds): about 170 small records a step, pure functions: fine
   as they are, given item 3.

## Where to start

Things that need none of the above, each with a twin to check against as Gnome dig had
`plain.js`:

- `World.plan seed` (pure lists from a seed: surface samples, rock layers, the water table, the
  places) and the ground table;
- `World.step`, the gnome's step: its input is a 3 × 5 window packed into five integers, so it
  needs no grid; `world/plain.js` (161 lines) is its JavaScript twin;
- the small modules: Wind (10 lines), Boulder (17), Pickup (29), then Bunny, Frog, Bird, Fly,
  Tail, Jelly, Ride, the beaver's mind.

Then the substrate work, in order: the chunked grid (and world building on it), chunk layers and
blits, the JavaScript backend, and only then the water, Folk, Rivers, Plan and Path. The
interesting arbor questions are items 1 and 3: whether a content-addressed chunk tree is the
right representation of a large mutable world (sharing, saves, cache invalidation all fall out of
hashes), and whether a compiled backend is just another level.

Size if ported: the rules are ~3–4k lines of arbor; the JavaScript game logic they sit in is
~12–15k lines more; the drawing is the bulk of `app.js`.
