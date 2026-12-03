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

## The experiment: the water, pure (2026-12-01)

The user asked whether an efficient version is possible without mutation in the language, then
"do it". Built in `prototypes/gnome-dig`:

- **Persistent arrays** as values (`src/parr.re`): `Floats` (single precision, as a
  `Float32Array` stores) and `Ints` (32-bit), new base types beside `Float` and `Int`. A spine of
  1,024-element chunks: O(1) reads; `#floatsSet` makes a new array sharing every chunk but one;
  `#floatsSetMany` writes a batch copying each touched chunk once. Built-ins `#floatsMake`,
  `#floatsOfList`, `#floatsLength`, `#floatsGet`, `#floatsSet`, `#floatsSetMany`,
  `#floatsDigest`, the same for `Ints`, and `#f32`. Values are hashed only when asked.
- **A twin**: `world/water-ref.mjs` runs Matthew's `waterPasses` and `wakeNear` from
  `world/app.js`, unchanged, on a synthetic world of Gnome world's size and kinds (896 × 208
  tiles, World.hz's ten grounds, a water table, hills, tunnels, caves, roots) made by integer
  formulas, and prints digests of every tile's water (FNV-1a over the Float32 bytes) and of the
  wake table. 0.5 ms a step in Node (every block awake: harder than the real world's).
- **The water in arbor, pure** (`world/arbor/`, 14 terms, ~150 lines): `down` is a fold from the
  bottom row up, a row's writes made as one batch (each tile touches only itself and the one
  below); `across` is a scan along each row in the pass's way that carries the one tile behind
  and the one ahead, which is exactly "each tile sees what the tiles before it gave"; the wake
  table is threaded through both passes, so a block woken mid-pass is processed later in it, as
  in the page. `world/arbor/test/asJavaScript` expects the twin's digests.

Findings:

1. **The pure formulation is exact.** Every tile's water and every block's waking agree with
   Matthew's in-place JavaScript, to the bit, at steps 0, 1, 30, 60, 90 and 120. Order
   dependence is a fold, not a reason to mutate.
2. **Purity costs a few milliseconds at most.** All of a step's batched writes, as if every wet
   tile moved in both passes (123 rows × 896 tiles, twice), take 2.8 ms natively
   (`p37 parr-bench`), against the JavaScript's whole step of 0.5 ms; a real step writes only the
   tiles that move. The arrays do not appear in a profile of the arbor run.
3. **The interpreter is the problem: about 0.58 s a step natively, ~1,150× the JavaScript.**
   The profile is all VM: the machine loop, the write barrier on its registers (`caml_modify`),
   list-held locals, closure environments, polymorphic compare in the loop test. Speeding the VM
   up (closure compilation, array locals) would give a few times, not a thousand.

So: no mutation is needed in the language, and the data structures are cheap. What Gnome world
needs is a compiler. Hazel's history says the same (its interpreter is ~4,000× its compiled
code; compiled, its water is 1.6–2.4 ms). The natural arbor shape is one more cached arrow,
`code → js`, keyed by the code hash, with `Floats` as `Float32Array` chunks so the arithmetic is
the twin's.

## Faster engines: a better interpreter, then WebAssembly (2026-12-01)

The user asked for the order proposed: first measure what a better interpreter recovers, then a
spike of a typed lower IR emitted as WebAssembly. Incrementality and linking where possible; a
single optimizing pass at the end is fine if inherent.

- **A closure-compiling engine for the VM's code** (`src/vm.re`, the second half): each code
  object, prepared once, is turned back into the expression tree its stack code was compiled
  from, locals resolved to array slots, globals to cells, sorted records built directly, tail
  calls returned to the caller's loop; deep non-tail recursion and anything unexpected run again
  on the explicit-stack machine (pure, so that is safe). Same code objects, same hashes, same
  values. **The water: 0.58 → 0.25 s a step (2.3×)**, bit-exact. Gnome dig: browser view 1.8 →
  1.3 ms, a robot step 0.49 → 0.24 ms natively. Its profile is now a typical closure
  interpreter's: frames and environments allocated, every number boxed.
- **A typed lower IR and a WebAssembly emitter** (`lower/wasm.ml`, ~250 lines): functions over
  unboxed i32/f64 and GC references, expressions as trees, lets as locals, several results,
  `return_call`; WasmGC structs and arrays in one recursive group; the binary format written
  directly (no toolchain was installed; Node 25 runs WasmGC and tail calls).
- **The water lowered by hand** (`lower/water.ml`), as a compiler would lower
  `world/arbor/*.p37`: one Wasm function per arbor term or inner `let rec`; `Int`/`Float`
  unboxed; records only taken apart become several values (the scan's carried tiles are three
  parameters each; `{wat, wake}` two results); closed-over constants one environment struct;
  `/` and `%` rounding down as arbor's. The persistent chunked arrays and the per-row write lists
  are kept exactly (real immutable lists of structs, reversed, applied as a batch copying the
  touched chunks): no in-place update a compiler could not justify.
- `world/water-wasm.mjs` loads the same world into the module's arrays and steps it.

**Result: 1.94 ms a step, bit-exact** (the same digests at steps 0, 1, 30, 60, 90, 120), against
the JavaScript twin's 0.51 ms: **3.8× JavaScript**, which is where Hazel's compiled code sits
(hazel-jit, ~4×). That is 130× the closure engine and 300× the original VM, with the language
still pure and the arrays still persistent. Not yet done: an optimizing pass (Binaryen's
`wasm-opt`: inlining `fget`/`fdiv`, which V8 may or may not do), and the compiler itself
(typed terms → this IR, per term, linked by hash).

## The compiler: typed terms to WebAssembly (2026-12-01)

The user: go ahead (Binaryen installed, pinned at 123.0.0, ~94 MB in `node_modules/`, not in
git). Binaryen's `-O3` over the hand-lowered water: 1.97 → 1.77 ms (10%); V8 already does most
of it.

`src/towasm.ml` (~550 lines) compiles typed terms through the lower IR (`src/wasm.ml`) to a
module; `p37 wasm PATH OUT.wasm` writes one exporting the term as `main`; `lower/run.mjs` runs
it and reads back a value (lists and text through exported readers); `lower/opt.mjs` is the one
optimizing pass.

- **One fragment per term, keyed by the term's hash** (cached for the session); linking follows
  the terms a fragment refers to and emits one module with the runtime. Struct types are interned
  by structure, so two terms' records of one shape are one type.
- **Representation**: Int/Bool i32, Float f64, Text a byte array, Floats/Ints the chunked arrays,
  records structs (fields by label), lists cons cells of anyref (numbers boxed).
- **Functions**: a term that is a function is a Wasm function named by its hash; a term that is a
  value is a getter computing it once; literals are folded at every use; a local `let`/`let rec`
  of a lambda is lifted, the outer variables it uses becoming parameters (to a fixpoint); a call
  in tail position is `return_call`; `floatLit` is folded.
- **Refused** (the term stays on the VM): functions as values, variants and declared types,
  unerased polymorphism, holes, marks, tests. Where the VM would compute an indeterminate value,
  compiled code traps.

**Result: Gnome world's water, compiled from `world/arbor` unchanged, is bit-exact for 120
steps** (all six digests). A step: **2.41 ms** (2.25 after Binaryen), against the hand-lowered
1.94 (1.77), the twin's 0.51, the closure engine's 250 and the original VM's 580. The ~25% over the
hand version is mostly records that are only taken apart (`{ws, wake}` pairs, the scan's carried
tiles) being allocated as structs where the hand version used several values: scalar
replacement is the next optimization.

### Optimizing the compiled water (2026-12-01)

Measured with `lower/bench.mjs` (a term of the step count, `world/arbor/steps`; main(0) and
main(60) alternately after a warm-up; the fastest of nine, since the machine's noise only adds).
The twin, timed the same way: **0.50 ms** a step.

| | a step | ×JS |
|---|---|---|
| compiled, as first committed | 2.60 ms (2.26 after Binaryen) | 4.5× |
| + scalar replacement of records (`Many`: fields as several values; structs only where a record escapes) | 2.60 (2.26) | 4.5× |
| + `/` and `%` by a power of two as a shift and a mask (exact, as both round down) | 2.58 (2.24) | 4.5× |
| + local non-recursive functions inlined; a function's tail calls to itself a loop | **1.90 (1.45)** | **2.9×** |

The profile and ablations said where it was: the pass across is a scan of ~110,000 columns a
step, and each column was a tail call carrying ~15 values, twice (`scan` → `pass` → `scan`);
JavaScript's is a loop iteration that mostly stops at its first test. Neither allocation (scalar
replacement changed nothing measurable: V8 may already remove the structs) nor division was the
cost. Purity's own cost, applying the batched writes, is ~0.2 ms (in the pass down); `wakeNear`
~0.05. Binaryen's extra inlining limits add nothing over `-O3`.

The compiled water (1.45 ms) is now faster than the hand-lowered one (1.77), from unchanged
arbor source, bit-exact. Kept: scalar replacement (harmless, and Gnome dig's records may need
it), names for every function (a "name" section, and lifted functions named by their term's
path, for profiles).

## Gnome dig compiled, running in the browser (2026-12-01)

The compiler grew what the whole game needs:

- **Modules and preludes**: a term's leading lets become the module's (values computed once in
  getters, functions compiled once); a term ending in a record that holds a function is a module
  whose fields are called directly (`marks.has a b`); `let rec go = … in go` is a function.
- **Variants**: a declared type's value is `{tag, payload}`, constructors numbered as the store
  sorts them; a payload field of a type variable (`OnClick msg`) is stored as anyref and unboxed
  at the case, where the instantiated type is known (`Check.expose`).
- **Closures**: `{code, env}` with one signature (env, arg → anyref), called with `call_ref`;
  a constructor, a term's function or a local function used as a value is eta-expanded into one
  (`Sub.Keys Msg.Key`, `Layer … (\u: {}. …)`).
- **Structural equality** generated per type (lists and records); `#code`, `#slice`, `#fromCode`.
- **The host bridge**: an app module also gets per-type serializers writing its view and
  subscriptions into linear memory as a flat stream of slots (a message or a function as a
  handle in a table); exports `app_init`, `app_update`, `app_view`, `app_subs`, `app_apply_*`.
  The model stays in the module. On the page, `src/wasmview.ml` decodes the stream into the very
  values the VM would give (a plan per type, made once), so the renderer is unchanged; messages
  and closures are `Value.Foreign`, only passed back.
- `scripts/play.sh` with `WASM_APP=dig/play` carries the module in `app-wasm.js`; `game.sh` does
  it by default.

Checks: the robot's games (seeds 42, 7, 1234), compiled, equal `dig/plain.js`'s; `update` folded
over the robot script and the key script gives the same model as the VM (`dig/playRun`); after
the same 300 paused ticks the VM's page and the compiled page draw the same picture (the
differences: the fps figure and a time-animated sparkle).

| Gnome dig in Chrome (headless) | VM | compiled |
|---|---|---|
| a frame (median / p90), robot playing | 2.5 / 6.5 ms | **0.5 / 0.8 ms** |
| the view (compute, carry, read) | 1.3–1.9 ms | 0.2 ms |
| a step | 0.4–1.4 ms | ~0 ms |
| 1,000 robot steps (Node) | ~0.5 s | 16 ms |

Lessons: a decoder that normalised and printed types per value cost 3.9 ms a frame, more than
everything else, until it made a plan per type once; Binaryen's `Features.All` emits encodings
browsers reject (now only GC, reference types, tail calls, multi-value, bulk memory, sign
extension, mutable globals, non-trapping conversions); js_of_ocaml reads `##._APP_WASM` as
`window.APP` (the part after the last underscore is an overload suffix).

Limits: fragments are cached per session, not stored as a level yet; functions as values all go
through boxed anyref (fine for callbacks, slow in a hot loop); structural variants (`` `Tag``),
polymorphism that is not erased and equality on variants are refused; where the VM computes an
indeterminate value, compiled code traps; the table of handles is reset per view (a subscription's
handle stays right only while the subscriptions keep their order).

## Gnome world: the gnome's step, ported (2026-12-01)

`world/gnome/` (21 terms): Gnome world's `World.step` and `finish`, `slope_at`, `slide_vx`,
`dig_ahead`, `dig_steps`, `tile`, ported from `world/plain.js` (its JavaScript twin of
World.hz). Hazel's `Int` division truncates toward zero where arbor's rounds down: the port has
its own `q`/`md`. `world/gnome/checkStep SEED N` steps N states made by chance (Park–Miller, the
same in both: a tile window of random kinds, water, ladders and slopes, a random pad) and
digests every field of every answer; `world/gnome-ref.mjs` does the same with `plain.js`.

- Equal for 20,000 states from each of seeds 42 and 7 (compiled to WebAssembly), and for 300 on
  the VM.
- A step, compiled: 7 µs including making its random state; `plain.js` takes 6.3 µs for the
  step alone (it allocates its records and closures per call).
- (A first mismatch was the harness's: the arbor generator built its list newest first.)

The beaver's step (`World.beaver`): `world/gnome/beaverStep` (named so: on a case-insensitive
disk `beaver.p37` is the alias `Beaver.p37`) and `checkBeaver`; equal to `plain.js` for 20,000
states from each of seeds 42 and 7, on the VM and compiled.

**The rest, against the original Hazel.** The user (2026-12-01): Hazel must not be part of
arbor's runtime, but may be used to compare. `hazeljs` 0.0.16 (MIT) is a dev-only tool in
`package.json`, beside Binaryen; `world/plan-ref.mjs` builds Matthew's `World.hz` with it and
writes plans (`world/ref/plans.jsonl`), `world/plan-digest.mjs` digests them.

- **`World.plan`** (`world/gnome/worldPlan`, with `rise`, `whash`, `wnext`, `mulmod`): the land,
  the layers, the water table and every place (rivers, lodges, dams, beavers, great trees,
  villages, trees, bushes, mushrooms, flowers, clay, gravel, limestone, granite, gems, boulders).
  Hazel's `Int` is exact and its generator multiplies a 31-bit seed (`s * 48271 + 11`, into the
  10^14s); arbor's wraps at 32 bits, so `mulmod` does those products in doubles, where they are
  exact (under 2^48), and comes back to `Int`. Equal to the original for seeds 7 and 42 (500 and
  506 places), on the VM and compiled. Compiled: 0.6 ms a plan; hazeljs's interpreter 450 ms.
- (A third case-insensitive collision: `plan.p37` overwrote the alias `Plan.p37`. Names that
  differ only in case are one file on macOS; nothing the substrate sees can catch it after the
  editor has written the file. Name terms and types apart.)
- **Wind, Boulder, Pickup** (`windStep`, `boulderStep`, `pickupStep`; `checkRules` against
  `world/rules-ref.mjs`, which runs the original modules): equal for seed 42 (2,000 states) and
  seed 7 (3,000), VM and compiled. Floats are compared by their bits (new built-ins `#floatHi`,
  `#floatLo`).
- **A cache bug, and its fix**: fragments are saved with OCaml's `Marshal`, which is not
  type-safe; after the IR gained a constructor, fragments saved by the previous build were read
  back as garbage and the compiler crashed (a stack overflow). The cache is now keyed by a
  digest of the compiler executable as well as the term's hash: a rebuilt compiler never reads
  an older one's fragments.
- **Fly, Tail, Ride, Jelly** (`flyStep`, `tailStep`, `ridePre` / `ridePost` with the alias
  `Clover`, `jellyStep`; `checkFly`, `checkRide`): equal to the original for seed 42, 3,000
  states, VM and compiled.
- **Bunny, Frog** (`bunnyStep`, `frogStep`, aliases `Bunny`, `Hop`, `Frog`, `Jump`;
  `checkCritters`): equal, the same way, but only after a finding about `sin`.
- **`sin` is not portable, in the original.** Hazel's `sin` is the host's `Math.sin`, which
  ECMAScript leaves implementation-defined. Node 25's V8 differs from macOS's libm in 8% of
  inputs, and from fdlibm in about 0.5% (even below π/4, so V8 is not running fdlibm here: it
  uses glibc's). The frog's jump arc is `sin (π t)`, so the same Gnome world draws a frog
  1 ulp apart in different browsers. Arbor's `sine` / `cosine` (`world/gnome/`, with
  `kernelSin`, `kernelCos`, `remPio2`) are fdlibm written in the language, on `#floatHi` and
  exact float arithmetic: the same bits on the VM, compiled, and on every platform (checked
  against a JavaScript fdlibm, `world/fdlibm.mjs`, on 200,000 inputs). Range: |x| below
  2^19·π/2 (no Payne–Hanek). The comparison runs Hazel with `Math.sin` set to that fdlibm;
  with V8's own, the bunny still agrees and the frog's digest differs (only the drawn height
  mid-jump depends on it; nothing later does). A float built-in whose result the platform
  chooses would break content addressing's "same term, same value": transcendental functions
  belong in the language, or in a built-in with one specified algorithm.
- **Bird** (`birdStep`, `swimStep`, aliases `Bird`, `Flight`, `Perch`, `Swimmer`; `checkBirds`):
  equal to the original for seed 42, 3,000 states, VM and compiled, on the first run. Its flight
  arc uses `sine`, its flight time `#sqrt` (IEEE correctly rounded, so `Math.sqrt` agrees).
- **Rivers** (`riversHold`, `riversPump`, `riversStarts`, `riversNext`, `riversRain`,
  `riversDry`, with `f32h`, Hazel's own rounding by Veltkamp's split, ported as written rather
  than replaced by `#f32`; `checkRivers`): equal. `Rivers.rain`'s drop has a field `open`, a
  reserved word in arbor, so arbor's `Drop` calls it `isOpen`: a page handing the same record
  to both would need a rename at the boundary.
- **Folk** (`folkWalk`, `folkBug`, `folkHawk`, `folkSquirrel`, with `folkRand`, the page's
  generator in doubles, and `folkAngle`; aliases `Villager`, `Insect`, `Hawk`, `Squirrel`;
  `checkFolk`): equal for seed 42, 500 states of each, VM and compiled, on the first run. The
  hawk's angle needed `atan`: `arctan` is fdlibm's, written in arbor like `sine`; V8's
  `Math.atan` differs from it in the last bit for 0.3% of inputs, so the comparison runs Hazel
  with fdlibm's `atan` as well. `float_mod` by 2^31 is exact as `a - floor(a / 2^31) 2^31`.
- **A compiler gap, fixed**: a constructor field whose type is the declared type itself (a
  binary tree's `Best` inside `Best`, not under a list) had no storage type (`HRec` reached the
  value-type map as an unwired name). Such a field is stored as a variant like any other.
- **Path** (`pathWay`, A* with an AVL tree of best costs, `Best`, and a pairing heap, `Heap`;
  `checkPath`): equal for seed 42, 40 windows of up to 40 × 25 tiles (22 with a way, 462 tiles
  in all), VM and compiled. Hazel's whole-number Floats are `Int`s here and its tile list an
  `Ints` array. Compiled, the 40 searches take about 35 ms; hazeljs's interpreter (a reference
  tool, not what the page runs) took 12 minutes, reading tiles from a list.
- **Plan** (`planOrder`, `planTrees`, `planNearest`, `planChunk`, with `sortBy`, a stable
  merge sort, and aliases `Keyed`, `Great`; `checkPlan`): equal for seed 42, 300 cases each
  (up to 8 things, so 255 sets, for Held and Karp). `order` keeps its rows, which Hazel holds
  in arrays of doubles, in a trie on the sets' bits (`Rows`): arbor has no double-precision
  array (`Floats` stores single precision, as the page's water does), so a lookup is O(things)
  rather than one step. A `Doubles` array beside `Floats` and `Ints` is the missing piece.
- **World's tables and layouts** (`groundOf`, `houseStyles`, `roomStuff`, `furnish`,
  `villageRooms`, `greatLimbs`, `greet`, with aliases `Ground`, `Style`, `Thing`, `Room`,
  `Limb`, `Talk`; `checkWorldBits`): equal (every ground kind, every room kind at widths 4 to
  12, the styles, and 400 villages, limb sets and greetings by chance). The tables and
  Matthew's lines were translated by a script from the Hazel source, not retyped.
- **Roots and mycelium** (`rootGrow`, `treeRoots`, `shroomThreads`, `cosd`, alias `Line`;
  `checkRoots`): equal for 200 trees and mushrooms by chance (166,387 segments), VM and
  compiled. Hazel's truncating `/` on negative products (a cosine times a length) is `q`.
- **What the ported rules cost, compiled** (Node, the first call of a check at two sizes, so an
  upper bound that includes making each random state): a creature's step (carpet, tail,
  Clover, jellyfish, bunny, frog, songbird, duck, wind, boulder, pickup) 5–12 µs; Folk's four
  together about 120 µs (most of it building an 80-point limb graph); a plan (Held and Karp
  over up to 8 things, trees, targets, chunk) 77 µs; the beavers under 1 µs a step. Dozens of
  creatures a frame stay well under a millisecond; the water (1.45 ms a step) is the step's cost.

## The slice (2026-12-01)

The user chose a hand-built, playable slice of Gnome world before any swarm: faithful to the
original (not a lesser copy), no sound, built to test arbor's performance and expressiveness.
The original page has the oracles: `world/?test=1` exposes `WorldTest` (its `digest()` hashes
each part of a built world, and `levels.json` records those hashes for each level), and
`node/*-check.mjs` / `*-frames.mjs` compare each drawing component's canvas calls. Plan:

1. **The oracle**: the original page in headless Chrome, its built world dumped whole (tiles,
   water, backs, fixtures, gems, roots, stones, shapes, surface, places), level 1 (seed 7).
2. **The build** (`app.js` `build`, ~350 lines): plan → tiles, ported to arbor (tiles in
   `Ints`, the water in `Floats`, single precision as the page's `Float32Array`), equal to the
   dump, part by part.
3. **The step**: the page's tick around the ported rules (keys → pad, the window round the
   gnome, `World.step` / `finish`, digging, the water).
4. **The drawing**: sky, ground, surface, tunnels, the gnome, from `draw/*.hz`, each equal to
   its command buffer; the static parts in `Layer`s.
5. **The app**, compiled, and measured in Chrome.
- **Beavers** (`beaversStep`, pure: Hazel's `Act` writes into the page's objects become a new
  `Lodges` value, the dam ↔ river references indices; aliases `Wood`, `Dam`, `Riv`, `Lodges`;
  `checkBeavers`): equal to the page's default, its JavaScript twin `beaversStepJS` (its lines
  lifted into `world/rules-ref.mjs`, with Hazel's `World.beaver` and `water_row`), for 20
  worlds × 800 steps (trees felled, cut up, hauled, laid; dams washed; trees regrown). Against
  `Beavers.step` itself, run by hazeljs 0.0.16, they part at the first log laid: there the
  beaver says it laid one and the dam's logs do not change, even with a single dam (the twin,
  and arbor, add it). The page builds its rules with a newer library (build.hazel.org), and
  Matthew's `node/beavers-check.mjs` holds the two the same there, so this is likely the npm
  library's; not run down further. `World.beaver` alone equals `plain.js` (10,000 states).

### The build, so far

- **The oracle works**: `world/serve-original.mjs` serves Matthew's site with `Water.hz` and
  `water.hz` read from git by their exact names (the macOS checkout keeps one; the page needs
  both, so it could not build here as checked out); `world/world-dump.mjs` builds level 1 in
  headless Chrome and writes every array and `S` (places, rivers, items, …) to `world/ref/`.
  Its digest equals all 21 parts `levels.json` records for level 1.
  `world/build-compare.mjs` reads a compiled build's arrays (new runtime exports `ints_get`,
  `floats_get`) and diffs them with the dump, tile by tile.
- **Ported and equal so far**: the terrain (surface and layers: `lerpAt`, `jsRound` for
  JavaScript's `Math.round`), the gravel, limestone (and its caves, by the page's own random
  numbers), granite and clay bowls, the rivers (banks, channels, beds, slopes), the villages
  (rooms, walls, floors, doors, stairs, ducts). Every tile those phases write is the original's;
  what remains differs only where later phases write (caverns, boulders, the great trees).
  Built compiled in 27 ms so far.
- **Then every tile array** (2026-12-01, later): the great trees (ladders, the stair, platforms,
  rope bridges, houses), the dams and the rivers' levels, `shapeSurface` (bumps levelled,
  slopes), the caverns (`seededR`; a rejected cavern's tiles stay cut, as in the page), the gems
  (the page's `rand`, a third draw only when the tile takes a gem), the stones (186,368 `seededR`
  draws), the boulders, the water table, the caverns' ponds and the rivers held: `mat`, `bg`,
  `fix`, `surf0`, `shape`, `gem`, `stone` and `wat` all equal the original's tile for tile, the
  boulders' count and the page's random state after the build too. Built compiled in 28 ms.
- **The whole build** (`worldBuild seed frame0` → `GW`, the slice's world value): with the
  things placed last (the super digger, carpet, shoes, flippers, climbing gear, cat tail, gem
  finder, Clover's carrots) and the hearts, all 12 things and 26 hearts equal the original's
  (to the last bit of a float like 325.20000000000005), and `top` too. 30 ms compiled. Not yet:
  the tree mask (it follows the crowns' drawn shapes), the creatures' places.
- **`sine` for large arguments**: the page's `seededR` is `fract(sin(x) × 43758.5453)` with x
  in the millions (stones); fdlibm's reduction is exact only to 2^20·π/2, so `remPio2` gained
  a four-part split of π/2 (30 bits each, every product exact) up to 2^23·π/2: 3,000 values
  up to 10^7 are equal to V8's or within an ulp, which the ×43758 cannot turn into a different
  stone except about once in a billion.
- **Expressiveness, as met**: the page's build mutates nine 186,368-tile arrays in place,
  phase after phase, reading what earlier phases wrote. In arbor each phase is a function of
  the world value; a blob's tiles are computed then written in one `#intsSetMany`; the village
  is written tile by tile through `setTile` (a persistent write per tile), the way the page
  reads, and still costs only milliseconds.

### The step

- **`worldTick w keys`** (app.js `tick`, the parts the slice keeps): roots grown near the
  gnome (`ensureRoots`: three trees a step within 60 columns, `World.roots` lines marking the
  porous tiles they cross), the clock, the gnome (`gnomeTick`: the keys as the rules' pad,
  `World.step` on the window `nearOf` reads with `codeAt`, `digOut`, a loose gem, `Pickup.step`),
  the boulders (`Boulder.step`, asked only when one may move), the water (`waterTick`: the two
  passes from `world/arbor`, then the rivers held, the pumps, the rain, the drying).
- **The oracle**: `world/step-dump.mjs` runs a key script (`world/script1.json`: walking,
  digging down and sideways, a jump, climbing, a dash, waiting) in the original, its own loop
  held (`S.asking`), and dumps the world and the gnome after every step.
- **Equal for all 800 steps**: the gnome (x, y, speeds, event, the tile it digs and how far)
  after every step, and at the end every tile, gem, stone, slope and water value, the clock and
  the rain's schedule. Build and 800 steps 0.9 s compiled in Node: about 1.1 ms a step.
- **Two things found on the way**: the page's frame when the world is built varies between runs
  (13 to 17 here), and the water's first sleep depends on it, so the build takes it as an
  argument; and the roots, empty after the build when the rules are compiled, are grown as the
  gnome goes and change how fast the water drains (without them the water was off after 60
  steps). The page hurts and faints by the wall clock (1.5 s, 1.8 s); the slice counts frames
  (90, 108).

### The app (first light)

- `world/app/` (`Msg`, `Model`, `init`, `keyOf`, `camStep`, `update`, `look`, `subs`, `play`)
  and `scripts/world.sh OUT` (a checkout with the host grafted, `world/gnome` and `world/app`
  under `w/`, and the play page, the app compiled): the page's keys (arrows or WASD, X digs,
  Shift dashes, up pressed queues a jump), its stepping (a 60th of a second owed per display
  frame, at most four steps), its camera (`camStep` after each step, whole pixels), tiles of 46
  pixels in a 1280 × 720 view (the page's `tileFor` for that size).
- Drawn so far: the ground, the page's own way (`groundDraw`, `groundCol`: `groundLayerJS`,
  the page's default; its three `Path2D`s of flecks become three paths filled at the end).
  Placeholders: the sky's gradient alone, the gnome a mark.
- **Headless Chrome, compiled: 60 frames a second.** A display frame: the world's step
  1.4 ms median (1.9 p90), the view 0.4 ms, reading it 0.1 ms, painting 0.2 ms.
- **The drawing's oracle**: `world/draw-check.mjs PART M.wasm` runs the page's own code for a
  part (its `// ---- PART: begin … end` region of `app.js`, as Matthew's `node/*-check.mjs` run
  it) over level 1's world as the original built it, onto a canvas that writes down every call;
  arbor's check term gives, for each view, its draws as numbers (`drawLog`), played onto the
  same canvas; the two lists of calls compared one by one. **The ground: equal**, five views
  (tile sizes 17⅓ to 56), 4,897 calls, every path, colour, width and rectangle.
- **The walls and the tunnels: equal** (`wallsDraw`, `tunnelsDraw`, the textures `texLayer` and
  the edge shadings `edgeLayer` as `Layer`s): 2,060 and 63 calls. A picture the page keeps
  (`tex`, `edges`) is compared by what was painted on it (its size and a hash of its calls) and
  where it lands, so each texture's own random specks are checked too. Not yet in the tunnels:
  the roots behind the back walls, the works (frames and ladders set in dug tunnels).
- **The surface: equal** (`surfaceDraw`, with `topsoilCol`, `taperDraw`, `stoneLayer`): 3,316
  calls over four views, with roots set under every slope and a tile half dug so those paths
  are drawn too. It needed JavaScript's own number work written in arbor: `jsFixed` (toFixed:
  the product exact by Dekker's method, a tie to the larger; equal to `toFixed` on 200,000
  values) for the colours' opacities, and `jsHypot2` (V8's Math.hypot: scaled, Kahan-summed)
  for the roots' shapes. The check gives the page fdlibm's sin and cos, as arbor has them (V8's
  differ in the last bit now and then, which no pixel shows).
- **The sky: equal** (`skyDraw`, `skyClouds`, `cloudLayer`): four views, fair, part stormy and
  full storm, the cloud pictures by their contents. The clouds' wrap is JavaScript's `%` on
  doubles, an exact remainder, written as `jsMod` (the product exact by Dekker's method, the
  quotient put right; equal to `%` on 200,000 pairs). The clouds are made once (1,320, in the
  model) and their drift moves in `update` each display frame, where the page moves it in its
  draw. In the app: still 60 fps; the view 1.1 ms, the painting 1.2 ms (the big cloud pictures).

### The ledger: the slice against the original, as layers land

`world/perf-compare.mjs SECONDS`: both pages in one headless Chrome, a 1280 × 900 window, the
same keys (right, then left, up each second): the original's own `PERF` (the world's steps a
frame, the drawing a frame, and its running average for each part of the drawing) beside the
play page's `p37.perf()`. The gap, not the frames a second, says how arbor is doing. (Both
time the JavaScript side of the canvas: its calls queued, not the GPU's work. The original's
canvas is 1280 × 813, the slice's 1280 × 720.)

| date | slice has | original world | slice step | original drawing (all of it) | slice drawing (view + read + paint) | the original's same layers |
|---|---|---|---|---|---|---|
| 2026-12-02 | sky, ground, walls, tunnels, surface | 0.4 ms (p90 1.2) | 0.7 ms (p90 1.8) | 1.2–1.3 ms | 2.4–2.6 ms (1.0 + 0.3 + 1.1) | ≈ 0.3 ms (sky 0.12, ground 0.06, walls 0.01, tunnels 0.01, surface 0.09) |

| 2026-12-02, later | the same, painted better (below) | 0.4 ms (p90 1.1–1.2) | 0.9–1.2 ms (p90 1.5–2.0) | 1.2–1.3 ms | 0.6–0.8 ms (0.2 + 0 + 0.4–0.6) | ≈ 0.3 ms |

After the first entry: the world step about 1.75× the original's; the same five layers drawn about
8× its cost. Where the drawing's time went (a profile with Binaryen keeping the module's names):
not in building the picture (all five layers' lists, in Node: 0.17 ms a frame; `app_view`,
building and writing them out, 0.2 ms) but in the host: canvas `save` and `restore` for every
`Group` (six a tile on the surface: `Group` both nests a list and saves the canvas's state; the
page saves nothing), every canvas call made by name (a helper hid the literal method names
js_of_ocaml turns into direct calls), and the picture copied twice on its way (the module's
bytes decoded into values, the values into draws, then painted). Three changes, none to what is
drawn (every drawing check still equal):
- **`Seq [Draw]`** in the host's vocabulary: a list nested, nothing saved; `Group` kept for
  what changes the canvas's state (a translate, an opacity). A finding about the vocabulary:
  nesting and saving are two things.
- **The painter's calls direct** (`ctx.fillRect(…)`, not a lookup by name).
- **Painting from the bytes** (`Paint.paint_bytes`): a compiled app's painting is painted as
  its bytes are read, each constructor's place mapped once to a canvas call; a layer's own
  draws asked of the module when its picture is first needed. Nothing is decoded.

| 2026-12-02, later | and the gnome | 0.4 ms (p90 1.4) | 0.9 ms (p90 2.1) | 1.2 ms | 0.9 ms (0.3 + 0 + 0.6) | ≈ 0.3 ms and the gnome |
| 2026-12-02, later | and the dark | 0.4 ms (p90 0.9) | 0.9 ms (p90 1.5) | 1.1 ms | 0.7 ms (0.2 + 0 + 0.5) | ≈ 0.3 ms, the gnome, dark 0.01 |
| 2026-12-02, later | the same, measured 7 s after loading (`WARM`) | 0.4 ms (p90 0.5) | 0.6–0.7 ms (p90 0.9–1.2) | 1.2–1.3 ms | 1.0 ms (0.3 + 0 + 0.7) | |
| 2026-12-02, later | and the fixtures, and the things to find (all twelve, every frame, as the page draws them) | 0.3 ms (p90 0.4) | 0.6 ms (p90 0.7) | 1.1 ms (p90 1.4) | 1.1 ms (0.3 + 0 + 0.8) | ≈ 0.4 ms and the gnome (ladders 0.08; the items are in the page's creatures, 0.18) |
| 2026-12-02, later | and the flowers | 0.3 ms (p90 0.4) | 0.5 ms (p90 0.7) | 1.2 ms (p90 1.4) | 1.2 ms (0.3 + 0 + 0.9) | ≈ 0.5 ms and the gnome (flowers 0.09) |
| 2026-12-02, later | and the bushes | 0.3 ms (p90 0.5) | 0.6 ms (p90 0.8) | 1.2 ms (p90 1.5) | **1.5 ms** (0.4 + 0 + 1.1) | ≈ 0.5 ms and the gnome (bushes 0.01) |
| 2026-12-02, later | and the trees (every kind, tall ones in strips) | 0.3 ms (p90 0.5) | 0.6 ms (p90 0.8) | 1.0–1.2 ms (p90 1.6–2.2) | 1.5 ms (0.4 + 0 + 1.1) | ≈ 0.55 ms and the gnome (trees 0.04) |
| 2026-12-02, later | and the mushrooms, great trees, their ladders and the tree houses | 0.3 ms (p90 0.5) | 0.7 ms (p90 1.2) | 1.2 ms (p90 1.6) | 1.6 ms (0.4 + 0 + 1.2) | ≈ 0.65 ms and the gnome |
| 2026-12-02, later | and the rooms, the works, the lodges and dams, the open water | 0.4 ms (p90 0.5) | 0.6 ms (p90 0.8) | 1.3 ms (p90 1.6) | 1.4 ms (0.4 + 0 + 1.0) | ≈ 0.7 ms and the gnome |
| 2026-12-02, later | and the HUD's words; **canvases matched from here on** (both 1280 × 720; the original's had been 1280 × 813, 13% more to paint, so the rows above flatter the slice) | 0.3 ms (p90 0.5) | 0.6 ms (p90 0.7) | **1.1 ms** (p90 1.4) | **1.5 ms** (0.4 + 0 + 1.1) | |
| 2026-12-02, later | and the HUD's map (186,368 pixels and every tree, great tree and house, remade every 0.75 s) | 0.3 ms (p90 0.5) | 0.6 ms (p90 0.7) | 1.0 ms (p90 1.6) | 1.6 ms (0.4 + 0 + 1.2) | |
| 2026-12-02, later | and stepped: the smoke, the wind and its leaves, the squirrels (the original's world steps all its creatures) | 0.4 ms (p90 0.5) | 0.7 ms (p90 0.8) | 1.2 ms (p90 1.6) | 1.7 ms (0.4 + 0 + 1.3) | |
| 2026-12-02, later | and stepped: the villagers, the frogs, insects and birds, the rabbits and Clover; **the step now does all the original's does** but the rides (both steps alike from here on) | 0.3 ms (p90 0.5) | 0.7–0.8 ms (p90 0.9) | 1.1 ms (p90 1.5–1.7) | 1.7 ms (0.5 + 0 + 1.2) | |
| 2026-12-02, later | and drawn: the smoke, the rain, the leaves, the squirrels and the beavers | 0.3 ms (p90 0.5) | 0.6 ms (p90 0.8) | 1.1 ms (p90 1.5) | 1.2 ms (0.3 + 0 + 0.9) | |
| 2026-12-02, later | and drawn: the rabbits and Clover, the villagers | 0.3 ms (p90 0.5) | 0.7 ms (p90 0.9) | 1.1 ms (p90 1.5) | 1.4 ms (0.4 + 0 + 1.0) | the original's creatures 0.19 |
| 2026-12-02, later | and drawn: the frogs, insects and birds (**the slice's drawing 1.8× the original's**: see below) | 0.3–0.4 ms (p90 0.5) | 0.7–0.8 ms (p90 0.9) | 1.1–1.2 ms (p90 1.5) | **2.0–2.1 ms** (0.6 + 0 + 1.4–1.5) | the original's wildlife 0.11–0.14 |
| 2026-12-02, later | and drawn: the rivers' plants and lilies (none in the start's view; this run's drawing came in lower, unexplained, so take it as noise until it repeats) | 0.4 ms (p90 0.5) | 0.6 ms (p90 0.7) | 1.2 ms (p90 1.6) | 1.6 ms (0.5 + 0 + 1.1) | the original's plants 0 |
| 2026-12-02, later | and drawn: the felled trees and the piles of logs (none at the start) | 0.4 ms (p90 0.5–0.7) | 0.6 ms (p90 1.6) | 1.3–1.7 ms (p90 1.9–2.5; the machine busier, the original's own parts slower) | 1.6 ms (0.5 + 0 + 1.1) | the original's fallen and piles 0 |
| 2026-12-02, later | and drawn: the boulders and the hearts (none in the start's view: both pages' calls a frame unchanged, 8,562 and 8,885) | 0.4 ms (p90 0.5–0.7) | 0.6–1.0 ms (p90 1.0–1.7) | 1.2–1.4 ms (p90 2.0–2.6) | 1.6–2.3 ms (0.5–0.7 + 0 + 1.1–1.6; two modes, the machine's load average 6–7) | |
| 2026-12-02, later | and drawn: the caverns, their bats and fish stepped each frame (none in the start's view) | 0.3 ms (p90 0.7) | 0.6 ms (p90 1.5–1.6) | 1.1 ms (p90 2.6) | 1.6 ms (0.5 + 0 + 1.1) | |
| 2026-12-02, later | and drawn: the flights of birds in the sky, stepped each frame (none in the start's view: calls a frame 8,554 and 8,885) | 0.3 ms (p90 0.7) | 0.6–0.9 ms (p90 1.0–1.7) | 1.1–1.4 ms (p90 2.6) | 1.6–2.3 ms (0.5–0.7 + 0 + 1.1–1.6; load average ~5) | |
| 2026-12-02, later | and drawn: lightning and its flash (no storm in the start's view: calls a frame 8,551 and 8,890) | 0.3–0.4 ms (p90 0.4–0.7) | 0.6–0.9 ms (p90 1.1–1.7) | 0.9–1.8 ms (p90 1.1–2.5) | 1.6–2.3 ms (0.5–0.7 + 0 + 1.1–1.6) | |
| 2026-12-02, later | and stepped and drawn: the pebbles (none in the start's view) | 0.3–0.4 ms (p90 0.5) | 0.7–0.8 ms (p90 0.8–0.9) | 1.1–1.2 ms (p90 1.3–1.6) | 1.7–1.9 ms (0.5–0.6 + 0 + 1.2–1.3; load average 9–11) | |
| 2026-12-02, later | and the picture between steps (the page's `LERP`) | 0.4 ms (p90 0.6) | 0.9 ms (p90 1.0–1.7) | 1.4 ms (p90 1.9–2.0) | 2.3 ms (0.7 + 0 + 1.6; load average 4–6) | |
| 2026-12-02, later | and drawn: the pointers to the things off the screen (twelve in the start's view; calls a frame 8,554 and 9,178) | 0.4 ms (p90 0.6) | 0.8 ms (p90 1.0) | 1.4 ms (p90 1.9) | 2.3–2.4 ms (0.7 + 0 + 1.6–1.7; load average 2–5) | |
| 2026-12-02, later | and drawn: the words floating up (none at the start) | 0.4 ms (p90 0.6) | 0.9 ms (p90 1.0–1.1) | 1.3–1.4 ms (p90 2.0) | 2.4 ms (0.7 + 0 + 1.7; load average 4–5) | |
| 2026-12-02, later | and drawn: the banner (gone by the measure's start) | 0.3–0.4 ms (p90 0.5) | 0.7–0.8 ms (p90 0.8–0.9) | 1.0–1.2 ms (p90 1.5–1.9) | 1.7–2.1 ms (0.5–0.6 + 0 + 1.2–1.5; load average 7–9) | |
| 2026-12-02, later | and the gem finder: its aim, the finder over the head, its pointer and its gem on the map (not had at the start; the first layer made as an arbor change in `world/gw`) | 0.4 ms (p90 0.5) | 0.8 ms (p90 1.0) | 1.3 ms (p90 1.9) | 2.4 ms (0.7 + 0 + 1.7; load average 2–3) | |
| 2026-12-02, later | and stepped and drawn: the bits flying (none at the start, nor in the measure: it neither digs nor slides) | 0.4 ms (p90 0.5) | 0.8 ms (p90 1.0) | 1.4 ms (p90 1.9) | 2.4 ms (0.7 + 0 + 1.7; load average 4) | |
| 2026-12-02, later | and drawn: what a villager says (none at the start, nor in the measure) | 0.4 ms (p90 0.5) | 0.8 ms (p90 1.0) | 1.4 ms (p90 1.9) | 2.4 ms (0.7 + 0 + 1.7; load average 4–5) | |
| 2026-12-02, later | and riding Clover (not in the measure: it does not ride) | 0.4 ms (p90 0.6) | 0.6 ms (p90 1.6) | 1.3 ms (p90 2.0) | 1.6 ms (0.5 + 0 + 1.1; load average 3; a low reading: three runs after it give the rows before it) | |
| 2026-12-02, later | and the magic carpet (not in the measure: it is not had) | 0.3–0.4 ms (p90 0.5–0.7) | 0.9 ms (p90 1.0) | 1.3 ms (p90 1.9–2.5) | 2.3 ms (0.7 + 0 + 1.6; three runs alike; load average 2–5) | |
| 2026-12-02, night | and Clover's hops to dry land (not in the measure: she is not in the water) | 0.4 ms (p90 0.5) | 0.8 ms (p90 0.9) | 1.4 ms (p90 2.0) | 2.4 ms (0.7 + 0 + 1.7; load average 3) | |

The drawing went from 2.4–2.6 ms to 0.6–0.8 ms: about 2× the original's for the same layers.
The step's median moves between runs (0.6 to 1.2 ms); to watch.
- **The gnome facing us: equal** (`gnomeFront`, `heroes`, `GnomeLook`; `app.js` `gnomeJS`): 14
  cases, every hero (dad, mom, girl, boy), every way (back, right, front, left), walking,
  cheering, treading water and the crawl, the diving gear, running shoes and flippers, a lantern
  lit, unlit or none: 1,033 calls. The host gained `RoundRect` (the boots, the tank, the mask:
  the page's `roundRect`, a path of its own the vocabulary lacked). The check's canvas now
  writes down each stroke's line cap and join too (every part still equal with them). Not drawn
  yet: the cat tail, the love shooter.
- **The gnome from the side: equal** (`gnomeSide`; `app.js` `gnomeProfileJS`): 12 cases (every
  hero, both ways, running, jumping, falling, treading, the crawl, the gear, shoes, flippers):
  525 calls. In the app (`gnomeAt`), chosen as the page chooses: sliding, in profile going
  along or in the air (leaning into a dash, its stride's clock kept in the model and moved in
  `update`, where the page moves it in its draw), else facing us; not drawn on a blink after a
  hurt. Not yet: a climber's sway with a great tree (`ladderPush`), the breath bubbles, the
  splash.
- **The dark: equal, pixel for pixel** (`darkDraw`; `app.js` `darkLayerJS`): four views (the
  start, the village among its lamps, the hamlet, deep under the hills). It needed a command the
  vocabulary lacked: **`Pixels X Y W H SW SH [Int]`**, an image of pixels drawn scaled and smoothed
  into a rectangle (the page's `putImageData` into a small canvas, then `drawImage` of it, scaled):
  the dark is a picture one pixel a tile, its fading made by the browser's smoothing. Per-tile
  rectangles would have been blocky, not the page's picture. (Not yet: the caverns' glowing
  mushrooms among its lights.)
- **The step, in parts** (Node, 300 steps after the 800 of `script1`, compiled and optimized):
  the water 0.37 ms, the boulders 0.13 ms, the roots grown as the gnome goes 0.07 ms, the
  gnome 0.002 ms; a whole step 0.32 ms. The boulders' cost was the port's: each boulder done was
  appended to the end of the list (a copy each time, quadratic in the 65 boulders); now kept
  back to front and turned round once (the 800 scripted steps still equal). And the first five
  seconds after a world is built cost more in both pages (every water block awake for 300
  frames), so `world/perf-compare.mjs` now waits 7 seconds (`WARM`) before measuring.
- **The things to find: equal** (`itemsDraw`; the frame's own loop over `S.items` in `app.js`,
  cut out and run as a function of the items, the size and the time): level 1's twelve, at four
  sizes and moments, 224 calls a view: the halo, the five sparkles, each one's sign (the
  climbing pack, the good and super diggers, a carrot, the running shoes, the cat tail, the gem
  finder, the flippers, the climbing gear, the magic carpet, the diving gear) and its label.
  The host gained four commands. **`Align`** and **`Baseline`** set where text is put.
  **`TextBoxPath T X Y PL EW H R`** begins the label's box, as wide as the host measures the
  text (the fonts are the host's: a term cannot measure text, so the box is described by its
  arithmetic on the width, `roundRect(X - tw/2 - PL, Y, tw + EW, H, R)`, and the host does it; PL
  and EW are separate because `s*0.36` and `2*(s*0.18)` are not always the same double).
  **`Blit KEY W H F SX SY SW SH DX DY DW DH`** draws part of a kept picture, scaled (the page's
  `drawImage` with a source rectangle): here the carpet's top, a picture of its shingles
  painted once for each size (`carpetTop`, its 65 shingles in the page's stable sort order), and
  the trees' sprite strips will need it too. The check's canvas measures text the same way for
  both sides (a fixed share of the font's size a character) and writes down a picture's source
  rectangle and its scale. Every part checked before is still equal with the new canvas. Not
  drawn: the cat head gem and the jellyfish (not in level 1).
- **The flowers: equal** (`flowersDraw`; `app.js` `flowersLayerJS`, `drawFlowers`): five views
  and five winds (0.2, −0.6, 1.0, −1.3, 0.75; strong enough to draw the petals out downwind),
  5,618 calls, the whole world's width in one of them. The world now keeps the plan's places
  (`GW.places`), which the bushes and mushrooms are drawn from too. Not here: the petals a
  strong wind blows off (the page rolls `Math.random` for them inside its draw and pushes them
  into its leaves: a draw with an effect, which in arbor belongs in the step, with the leaves).
- **The slice's drawing now costs more than the original's whole drawing** (1.5 ms against
  1.2 ms), and the slice still lacks the trees, the creatures and the HUD. The same layers cost
  the original about 0.5 ms. Painting is most of the slice's cost (1.1 ms); the view is 0.4 ms.
  A CPU profile of the page while the gnome walks (5 s, sampled every 0.1 ms) shows where it goes.
  The JavaScript painter reading the bytes (`draw_bytes`, `num`, `text`) is about 2% of the
  time; the canvas's own work (V8's "program": rasterizing, gradients) is 11%; the step
  (`update`) 7%. So the cost is drawing itself, not the bytes' bridge, and the next question is
  which canvas calls cost (gradients made each frame, the label boxes, the bands).
- **`pow` is the platform's.** V8's `Math.pow` (and `**`) is the C library's `pow`. On macOS it
  agrees with libm on 400,000 cases out of 400,000, is not correctly rounded (44 of 30,000
  misrounded), and is a last bit apart from fdlibm's about one time in eleven. So the original's
  leaf pads differ in their last bits between a Mac and Linux. arbor's `fpow` is fdlibm's
  `e_pow.c`, written in arbor. It equals Java's `StrictMath.pow` (fdlibm by specification) through
  a JavaScript twin on 1.2 million cases, and equals that twin compiled on 240,000 (the leaf
  pads' kind, huge and tiny, negative to whole powers, near one to huge powers, every special
  value). It needed one builtin, `#floatOfWords hi lo` (fdlibm's `INSERT_WORDS`; wasm's
  `f64.reinterpret_i64`), beside `#floatHi` and `#floatLo`. The bit work is done with `/` and
  `%` by powers of two, which is exact because arbor's round down. The drawing check gives the
  page fdlibm's `pow`, as it gives it fdlibm's `sin` and `cos`.
- **A trap in porting numbers: arbor's float comparisons are not IEEE's.** `==` on floats compares
  bits, so NaN equals NaN and 0.0 differs from −0.0. `>=.` and `<=.` are `not <.`, so they are
  true for NaN. JavaScript does neither. A port that tests for NaN or for zero must do it from
  the bits (`#floatHi`, `#floatLo`).
- **The bushes: equal** (`bushesDraw`, `bushPaint`, `swayDraw`, `leafPad`, `padDraw`; `app.js`
  `bushSprite`, `drawSwaying`, `blitRows`, `pad`, `PADS`): five views, winds still to −1.3, tiles
  of 17⅓ to 64 (over 56 the picture is scaled), 297 calls. Each bush's picture (its seven stems,
  22 leaf pads, 46 leaves, berries or blossoms) is a `Blit` layer keyed by place, kind and size,
  drawn in bands moved by the sway, as the page draws it. Every kept picture is compared by
  everything painted on it, so the pictures are equal too. The check's canvas now writes down
  every `drawImage` with its source and destination sizes; every earlier part is still equal.
  Not the page's: its paint budget (a picture not painted in a busy frame waits for the next),
  which the host's layer cache does not have.
- **`atan` and `atan2` are V8's own, not the platform's.** On this machine (arm64), V8's
  `Math.atan` differs from fdlibm's in the last bit 193 times in a million, and `Math.atan2`
  about one time in two thousand. Neither matches macOS libm (6,003 and 53,716 of 300,000 apart),
  and where V8 and fdlibm disagree, each is the nearer to the true value about half the time.
  The likely cause is the C++ compiler fusing `a*b + c` into FMA instructions in V8's copy of
  fdlibm. If so, x86 Chrome would match fdlibm exactly, so the original's trees differ in their
  last bits between machines. arbor's `arctan2` is fdlibm's `e_atan2.c` (FreeBSD's, as V8's),
  equal to the JavaScript twin on 200,000 cases. The check gives the page fdlibm's `atan` and
  `atan2`, and rewrites the page's `**` to a fractional power as `Math.pow`, since `**` does not
  go through `Math.pow`.
- **The trees: equal**, every kind (`treesDraw`; `pinePaint`, `leafyPaint`, `willowPaint`,
  `tallPaint`, `growLimbs`, `limbsDraw`, `tallCrown`, `tallBox`; `app.js` `drawTree`,
  `treeSprite`, `pineTree`, `leafyTree`, `leafyFrame`, `growLimbs`, `drawLimbs`, `weepingWillow`,
  `taper3`, `paintTall`, `tallCrown`, `crownBox`): six views, 947 calls, every tree's picture
  compared call by call. The pines; the broadleaf trees (their limbs grown fork by fork, the
  bark's furrows, knots, moss, twigs, a birch's marks, a crown of leaf pads); the willows (back
  and front pictures, the front's tassels swaying further, by `pow`); the tall trees (crowns
  grown four levels deep). A tall tree's picture over six million pixels is kept, as the page
  keeps it, in strips eight tiles tall, each its own layer painted the first time a band needs
  it (`swayDraw` blits a band from the strips it falls in).
  - What it took: a tall tree's picture box is worked out once, when the world is built
    (`GW.boxes`), as the page keeps it on the tree; working it out every frame cost the view
    0.2 ms. The host's picture cache now has a pixel budget (88 million: the page's 48 whole
    and 40 in strips), not 64 pictures, which the strips would have overrun every frame. A
    willow's picture is 27,000 draws, too deep for a list append that recurses, so the painters'
    appends are tail-recursive (compiled code has the browser's stack). The check now builds each
    kept picture once in its replay (strips had made it run out of memory). The level's saved
    state carried each tall tree's box as the page had computed it with V8's `sin`, so the check
    drops it.
  - The prop roots: equal (`propPaint`; `app.js` `drawPropRoots`, `paintPropRoots`), two or
    three a side (more by the water), arching from the trunk to the ground or a river's bed,
    each tree's a picture of its own, kept for its size and foot.
  - Not yet: a tree the gnome is under, opened so its limbs show through (the page eases each
    tree's `open` in its draw: state, which in arbor belongs in the step); a felled tree.
- **The mushrooms: equal** (`shroomsDraw`; `app.js` `shroomsLayerJS`, `drawShroom`): fly agarics
  and boletes, four views, 336 calls.
- **The great trees: equal** (`greatsDraw`, `greatPaint`, `greatCrown`, `crownBox`; `app.js` the
  frame's loop over `S.greats`, `greatSprite`, `greatCrown`, `greatBox`): four views, 463 calls,
  every picture (in strips: a great tree is 16 million pixels at 56 a tile). The trunk's
  buttresses, light, shade and furrows; the crown grown from five limbs and one under each
  platform, whose shade and furrows start a fifth of the way along (`Seg.base`); pads behind and
  over the wood. The stair tree's hollow and its doors needed a rounded rectangle with a radius
  for each corner (`RoundRectR`: the page's `roundRect` with four radii). Its opening is passed
  in for now (shut); the page eases it in its draw while the gnome is in the trunk, which in
  arbor belongs in the step.
- **The great trees' ladders: equal** (`treeLaddersDraw`; `app.js` `drawTreeLadders`, `treePush`):
  sections from platform to platform, each askew and pushed with the tree's sway at its height,
  rungs, rails and lashings; four views, 1,695 calls.
- **The tree houses: equal** (`housesDraw`, `housePaint`, `smallHousePaint`; `app.js`
  `drawHouse`, `drawHouseFront`, `paintHouse`, `houseGeom`, `roofPath`, `paintSmallHouse`):
  four views, 529 calls, every house's picture (level 1's 24 houses in 14 styles, and its bird
  houses and dreys). `paintHouse` is the page's longest drawing, about 200 lines: nine roofs,
  eight claddings, four kinds of window, eleven extras. It went over in one piece, equal on the
  first run. Over each picture, each frame: the lantern's flame, the sign swinging in the wind,
  the weathercock, the bees. It needed an anticlockwise arc (`ArcBack`: a shingle's scalloped
  edge) and a test for a word in a style's Latin name (`textHas`). Not yet: a house opened
  while the gnome is in it.
- **The rooms: equal** (`roomsDraw`, `thingDraw`; `app.js` `roomsLayerJS`, `drawThing`): every
  room's things (35 kinds in level 1: beds, hearths with their fires flickering, clocks with
  their pendulums, cradles rocking, wells, looms, shelves of books), a lamp in each, the
  doorways' frames; four views, 1,237 calls.
- **The village's works: equal** (`worksDraw`; `app.js` `worksLayerJS`): porches, chimneys,
  light domes and air caps, the ducts through the rooms, the beams of light; four views, 138
  calls. The page's duct holds its room (an object); arbor's only needs its row, the duct's
  `y1`. The chimney smoke is the step's, not stepped yet.
- **The beavers' lodges and dams: equal** (`lodgesDraw`, `lodgePaint`; `app.js` `lodgesLayerJS`,
  `drawLodgeCached`, `drawLodge`): each lodge a kept picture (140 sticks in its mud, the chamber,
  the tunnels, the vent), the dams' logs and sticks; four views, 953 calls. The saved state
  holds a lodge's and a dam's river as a cycle, so the check finds them again. Not yet: the
  beavers asleep at home (the beavers are not stepped yet).
- **The open water: equal** (`waterDraw`; `app.js` `waterLayerJS`): the water over everything in
  it, slopes' triangles, the surface's waves running with the wind and white caps in a strong
  one; four views, 269 calls. It draws the world's water as the step leaves it, so the rivers
  and the flooded tunnels move as the water does.
- **Where the drawing stops: the HUD needs to measure text and decide by it.** The page's `hud`
  wraps its status line into as many lines as keep clear of the map, by `measureText`: each
  piece whole, a piece too long broken at its dots. It sizes its pill to the widest line, and
  places what follows from that. A term cannot measure text (the fonts are the host's).
  `TextBoxPath` covered the items' labels because there the measured width only shapes a path.
  Here the width chooses the layout. Three ways, each with a cost:
  (a) the host measures and answers: a measurement as a message back to `update`, a frame late,
  the layout kept in the model;
  (b) a host command that does the wrapping itself: the HUD's layout logic in the host;
  (c) a table of the font's widths in arbor: deterministic, but not the browser's measure, so
  not the page's lines.
  Not chosen yet. The rest of what is not drawn needs state stepped, not drawing: the creatures
  (beavers, villagers, squirrels, rabbits, birds, frogs, critters), Clover and the other rides,
  the smoke, the opened trees and houses (the page eases them in its draw), the leaves, the
  rain. Their rules are ported and checked; they are not yet in `worldTick`.
- **Pictures keyed by their functions, not by hand.** `Layer W H F` and `Blit W H F …` no longer
  take a key. The host keeps a picture by `F`'s key: the closure's code and what it captured,
  hashed. In compiled code every lambda gets a generated key function, held in the closure as
  a third field. It starts from the code's identity: a digest of the lambda's body and its
  captures' types, so the copies a local function's inlining makes share one key. It then mixes
  in each capture by its type: numbers by their bits, text by its bytes, lists, records and
  variants by what is in them, a captured function by its own key, an array by a stamp (a number
  given the first time a key asks for that array). Arrays are values, so the same array means the
  same contents; an equal array made again only costs a repaint. The module exports `pic_key`.
  On the VM the host digests the closure's code hash and captured values. A capture of a generic
  type cannot be told apart, so its key refuses (traps) rather than guess. That trap is untested:
  the compiler does not yet compile a generic picture function at all. A test checks 11 cases:
  equal captures one key, different numbers, text or record contents different keys, a
  captured closure counted by its own key, arrays by which they are.
  - What it surfaced: a picture should capture only what it draws from. The prop roots captured
    the whole world, which the step makes anew every frame, so they would have repainted every
    frame. They now capture the rivers and the land's two arrays, which the step keeps. Their
    hand key had left out the rivers they read.
  - In the page: once the camera settles, standing still paints no picture; walking paints only
    those coming into view (20 in 6 s). Every drawing check is still equal (21 parts).
- **The HUD's words: equal** (`hudDraw`; `app.js` `hud`, `cellWords`, `gemWords`): the status
  (hearts, gems of all there were, carrots, the wind and its way, where the gnome is, its kit and
  digger, the place), the ground in hand (what it is, how it digs with the digger held, how wet
  it is), the air left under the water. 21 views: seven states of the gnome at three widths
  (1280, 420, 300), so the lines wrap. The layout is the host's (decided: the driver wraps). A
  host `Panel` wraps text pieces into lines by the host's own measure, exactly as the page's
  `hud` does: a long piece broken at its dots, greedy lines, a box as wide as the widest. It
  leaves a cursor below itself, and `Below [Draw]` draws ordinary arbor draws moved down to it
  (the air gauge). The host holds no game knowledge, only text layout: an earlier `Gauge`
  command that drew the HUD's air bar in the host was replaced by `Below` and arbor draws. Not
  yet: the map, the banner, the pointers at the screen's edge.
- **The ledger now paints the same canvas on both sides.** The original sizes its canvas to its
  window and had been painting 1280 × 813 against the slice's 1280 × 720. `perf-compare.mjs` now
  shortens the original's window until its canvas is 1280 × 720 and checks it. Matched, the
  original draws in 1.1 ms and the slice in 1.5 ms, with fewer layers.
- **The HUD's map: equal** (`mapPaint`, in `hudDraw`; `app.js` `minimap`, `hud`'s map): the world
  a pixel a tile (each kind of ground, wet ground through the canvas's own ties-to-even rounding,
  water, sky, dug ways, rooms, stair, ladders and planks, gems), made sharp at twice its size
  (`Smooth false`, a host command: the canvas's `imageSmoothingEnabled`), each tree, great tree
  and house over it as triangles, the view's frame, the things to find, the gnome. Three views, the
  map's picture compared to the pixel. The page redraws its map every 0.75 s. The model keeps the
  world as the map last showed it (`mapW`, `mapT`), and the map's picture captures that
  snapshot's arrays and lists: the snapshot is only a reference (the world's values are
  immutable), and its key holds still between snapshots, so standing still the page paints the
  map anew every 0.75 s and nothing else (8 pictures in 6 s). Not the page's: its map is also
  redrawn a quarter of a second after a tile is dug.
- The play page is no longer capped at 1100 pixels wide, so Gnome world's 1280-pixel picture
  shows whole.
- **The beavers, stepped: equal over 20,000 steps.** `worldTick` now steps the beavers every
  sixth frame (`beaversStep`, ported earlier and checked against Hazel, now wired in). The world
  carries the beavers, each tree's felling and regrowing (`GW.wood`, with the pieces each tree
  falls into: `treePieces`, from the page's `fallenOf`), the dams' logs, the rivers' levels and
  when a log last washed away. It also grows the saplings and eases each beaver's drawn
  position after it. `world/step-dump.mjs` now records the original's beavers, trees, dams and
  levels, and `world/step-creatures.mjs` compares them row by row. Both are equal after the
  800-step key script and after a 20,000-step one (`script2`: five trees felled, 42 pieces cut,
  logs laid on both dams, two rivers raised, a log washed away).
- **Where the step stops: the shared random numbers.** After 20,000 steps the water differs
  (5,395 tiles), though the ground, walls and gems are equal (`world/step-tiles.mjs`). The rain
  is the cause. Each shower's timing is drawn from the page's one seeded random stream (`rand`),
  which every part of its `tick` after the beavers also draws from: the chimney smoke (every
  ninth frame), the wind (five numbers a step and more in a gale), the house smoke, the
  squirrels, the villagers, the birds, frogs and bugs, the rabbits. The first shower is drawn
  3,600 frames in, so the water matches only once all of these are stepped, each drawing as the
  page draws, in the page's order. The page's `draw` also draws from the stream (the dust a
  sliding gnome kicks up, every other frame), so in the original, when it rains depends on how
  many frames were drawn. The step-dump steps without drawing, which is what the comparison
  matches. arbor's drawing is pure and cannot draw from the step's stream: the slice is
  deterministic where the original is not.
- **The page's own stream does not repeat between runs, until two things are pinned.** Two
  step-dumps of the same 20,000-step script gave different water. There were two causes. The frame
  the build starts at varied with how many frames the page ran before the dump took hold (15 or
  17), and that moves the every-ninth-frame smoke. Also, a restart rebuilds the creatures but
  keeps the wind (`S.wind`, `S.windNow`) and its leaves, so a gust left over from before the
  restart could blow a leaf (two extra draws). With the build at frame 15 and the wind as a fresh
  page has it, the page repeats exactly over 20,000 steps, water included, with or without its
  clock driven by the steps. (A correction to the entry above: the dump's `T.tick` draws after
  each step. In these scripts the drawing draws no random numbers, so it doesn't matter here.)
- **Watching the stream, draw by draw.** The comparison server (`world/serve-original.mjs`)
  rewrites two lines of the page it serves:
  - `WorldTest.seed()` reads the page's random state.
  - With `window.__RT` set, each `rand()` records its caller.

  The dump records, for every step, the state after the step, after the drawing, and how many
  numbers each caller drew. It also records the view before the first step: the page's world
  reads the camera, since the house smoke and the creatures go only near it.

  Over script2, the census by caller: songbirds 600,072, rabbits 140,200, wind 102,049, insects
  76,294, squirrels 42,766, rain 40,322, chimney smoke 17,776, villagers 111. No frog, hawk, duck
  or house-smoke draws, since none are near the view. Script1 also draws for digging's sparks.
- **A check per stage, begun each step from the page's own state** (`world/app/stageSeeds.p37`,
  `world/step-stages.mjs`). Each step starts from the page's seed and records the slice's seed
  after each stage. Each stage's expected draws are the page's counts for its callers. A stage
  is checked as soon as it is ported, before the whole step matches. The first stages are ported:
  - the air shafts' smoke (`smokePush`);
  - the wind, through the mind ported from `Wind.hz`, and its leaves (`windTick`);
  - the tree houses' smoke near the view (`houseSmoke`, `houseChim`);
  - the smoke's drift (`smokeDrift`).

  `GW` carries the wind, the leaves and the smoke. `worldTick` takes a `View`, which `runScript`
  moves after each step as the page's drawing does (`viewFollow`). The play page passes its
  camera, eased after each step and clamped when a frame is drawn, as the page does. The clouds
  drift with the world's wind. All four stages draw as the page does over all 800 steps of
  script1 and all 20,000 of script2.
- **Fast checks.** `p37 status` ran every term on the VM with a budget of 10M steps, so each
  check took about a minute. Most of that was big terms failing slowly. There were two fixes:
  - `P37_FUEL` sets the VM budget. A check whose answer comes from the compiled module ingests
    with a budget of 1.
  - The compiler exports `list_nil` and `list_cons_float`, so a long series (the page's 20,000
    seeds) is passed to `main` rather than written into a term.

  A 20,000-element list literal had cost `status` 10 s and crashed compiling. The stage check now
  takes 2.5 s for 300 steps and 10 s for 20,000.
- **The squirrels, the villagers and the wild things step as the page's.** Each is built from the
  world as the page builds it and checked equal right after the build: the tree homes' graphs
  (`treeHomes`), the squirrels and villagers, each river's plants (`riverPlants`), and the wild
  things (`makeWild`: 6 frogs, 70 insects, 657 perches, 88 songbirds, 2 hawks, 10 ducks and swans;
  `world/step-wild.mjs`). Their steps (`squirrelsTick`, `villagersTick`, `wildTick`) are stages of
  the stage check. Over both scripts every stage draws as the page's, and after the run every
  squirrel, villager, frog, insect, perch and bird equals the page's, field for field.
  - The wild reads the clock: the frogs ride the waves (`waterY`), and the perches sway with
    their trees. The slice's world steps by the steps' clock (sixty a second), and the
    references are dumped with the page's clock pinned to it (`CLOCK=1`).
  - A first `makeWild` overflowed the wasm stack. It built the perches by a recursion over the
    tree homes' ~9,000 points that was not a tail call. Built backwards with an accumulator, it
    runs. Long lists in p37 need tail recursion, as in JS they'd need a loop.
  - The rabbits (`makeBunnies`, `bunniesTick`: 29 wild bunnies and Clover) are the last stage.
    Not yet ported: riding Clover, and her hops out of the water (`dryLand`). Neither comes up
    in the two scripts.
- **The free run equals the page's.** With every consumer of the stream ported, the slice runs
  each script from its own build with nothing taken from the page. After script1 (800 steps)
  and script2 (20,000), these all equal the page's: the tiles, the water to the bit, the
  beavers, the trees' felling, the dams, the rivers, the wind, the leaves and the smoke.
  - The page's drawing blows petals off the flowers in a strong wind, by `Math.random`, into
    the same list as the wind's leaves. Those can't be reproduced and aren't part of the step,
    so `world/step-wind.mjs` leaves them out.
  - The step's cost against the original's, both now stepping the same creatures, is in the
    ledger: about 2.5×.
- **The page's drawing keeps state, so the slice keeps it as a step.** Placing the squirrels to
  draw them, the page remembers each one's last bough angle and which way it faces (`q.ang`,
  `q.face`), but only for those in view. Placing the beavers, it eases each one's height
  (`B.py`), drawn or not. arbor's drawing is pure and keeps nothing. So `drawnKeep` does what the
  page's drawing keeps, given the columns a frame draws:
  - `runScript` and the stage check run it after each step's view moves, as the dump draws after
    each step.
  - The play page runs it once a frame, for the columns `look` draws.

  The squirrels' angles and faces and the beavers' heights equal the page's after script1. The
  columns are worked out without the page's rounding of the view to whole pixels: they differ
  only when the view's edge is within half a pixel of a column.
- **Drawn and checked against the page's own regions, over the world as script1 leaves it:**
  - the chimney smoke, in the works (`worksDraw`; draw-check part `smoke`);
  - the rain and the leaves (`weatherDraw`; part `weather`);
  - the squirrels and the beavers (`squirrelsDraw`, `beaversDraw`; part `critters`);
  - the wild bunnies and Clover (`rabbitDraw`, `bunniesDraw`, `cloverDraw`; part `rabbits`):
    sitting, nibbling, hopping (each stage of the hop's hind feet and paws), the shadow, her
    saddle and bridle, and her word when the gnome is by her. Riding her is not drawn (the rider,
    the kit, the pack, the swimming and climbing poses), as it is not stepped.
  - the villagers (`villagersDraw`; part `villagers`): from the front (breathing, blinking, the
    ears, hair, beard or braids, brows, nose, smile, the cap striped or patched, what each holds),
    from the side when walking (striding, its arms swinging), and busy at what its room is for
    (stirring, sweeping, hammering, reading, knitting, scrubbing, watering, the bucket, carrying,
    rocking). Each one's look (`VLook`, built by `vLookOf` from the seed in `makeVillagers`) is
    the page's. Views put every villager in each mode, so every pose, act and thing in hand is
    compared: 14,155 calls in five views, equal on the first run. Not yet: the speech bubble
    (`drawTalk`), which wraps its words by measuring them; a term can't measure text, and
    `TextBoxPath` only measures one line.
  - the wild things (`frogsDraw`, `bugsDraw`, `birdBody`, `birdsDraw`, `wildDraw`; part `wild`): the
    frogs sitting (croaking, the tongue out), leaping or swimming (drawn apart, under the
    beavers, as the page does); the dragonflies, bees and the four butterflies; the sparrows,
    robins and jays on the ground, hopping, pecking, perched or flying, the hawks soaring, flying
    or resting, the ducks, drakes, hens and swans riding the waves or dabbling. 21,000 calls in
    six views, equal on the first run. The dump gained `wildMore` (the frogs' croaks, tongues and
    leaps, the insects' colours, the songbirds' hops and flights), which the step's rows never
    held; script1 redumped, every other value the same (the page's own random petals aside).
  - the rivers' plants and lilies (`plantBed`, `plantsDraw`, `lotusDraw`, `liliesDraw`; part
    `plants`): under the water, after the lodges, the tape grass, pondweed and milfoil swaying
    with the current, the reeds and cattails leaning with the wind, each lily's rhizome, roots
    and stems; over the water, after it, the pads riding and tilting on the waves and the lotus
    in bloom or in bud (its petals in linear gradients). Each plant stands on the bed found
    under it in the ground as it is now (`plantBed`, the page's `bedOf`). The page keeps where
    the lotus went (`P.at`) from the under pass for the over pass; the slice works it out again
    in both, from the same numbers. Six views, every plant kind and both lotus forms, equal on
    the first run. Not yet seen on the play page: the start's view has no river.
  - the felled trees and the piles of logs (`limbParents`, `fallenOf`, `fallenPieces`, `fallenDraw`,
    `pilesDraw`; part `fallen`): each felled tree lying where it fell, in the order trees fell,
    as a kept picture (`Layer`, the page's own canvas size and offsets), its wood as cut so far
    (the limbs taken depth first, then the trunk in thirds), resting up on the highest ground
    under it, the leaves wilting on the limbs still on it; each pile its rows of cut ends. The
    page's `fallenOf` records each limb's parent as `growLimbs` grows it; the slice's
    `growLimbs` doesn't, and `limbParents` recovers them by growing the same forks from the same
    chances without working out where any limb goes, which leaves `growLimbs` and its users
    untouched. script1 fells nothing, so each view fells a quarter of the trees and gives
    another quarter a pile, by their place, the same on both sides (the page's own `fellView`
    making its lists). Seven views: every kind (0 to 4, the pine 1 and willow 4 among them, a tall one),
    cut from none of their pieces to the last third of the trunk; 20 pictures and their piles
    equal on the first run.
  - the boulders and the hearts (`bouldersDraw`; part `boulders`): the half of the page's bits
    region that reads only the world (`bouldersLayerJS`), after the beavers as the page draws
    it: each boulder, shaking while it wobbles; each heart not taken, bobbing and beating on its
    pink glow (its `x ** 6` is V8's `Math.pow`, so the slice uses `fpow` and the check gives the
    page fdlibm's). Five views over script1's boulders and the level's hearts, some views
    wobbling, slipping or taking them by their place; equal on the first run. The other half,
    the bits flying (`bitsLayerJS`, the sparks and dust), waits on the step: the slice's world
    doesn't hold them, and the page makes most of them with `Math.random`.
  - the caverns (`caveHash`, `xorBytes`, `caveLifeOf`, `cavesStep`, `cavesDraw`; parts `caves` and
    `caveSteps`): after the tunnels, as the page draws them, each open cavern tile by its own
    chances, stalactites under rock (a drop now and then), stalagmites on a dry floor or a
    cluster of glowing mushrooms; then each near cavern's bats and fish. `cavesDraw` returns
    the lights it makes (each mushroom cluster, each fish seen) with its draws, and `darkDraw`
    takes them (its note "not yet: the caverns' glowing mushrooms" is gone).
    - `caveHash` is 32-bit integer mixing (`Math.imul`, xor, `>>>`). p37 has no bitwise
      operations and its Int is 32 bits in WebAssembly (the interpreter's are wider; a first
      version in Ints failed to compile, a constant 2^32 not fitting). It is worked in doubles:
      every value a whole number under 2^53, every division by a power of two, the product in
      16-bit halves, each xor byte by byte from a 256 × 256 table (`xorBytes`, a value term,
      so worked out once; the page's Hazel does the same).
    - The bats and fish are the page's draw-time state, not the world's (`CAVEFX`, each
      cavern's `life`), so they live in the slice's `Model` (`caves`, `caveNear`, `caveAt`,
      `dice`) and `update` steps them each frame (`cavesStep`) where `look` will draw. The
      page's dice are `Math.random`; the slice's are its own (`seededR 1013`, rolled in the
      page's order), so play can't be compared roll for roll. The rules are checked instead:
      part `caveSteps` gives the page's `roll` the slice's dice, puts the gnome by a cavern on
      both sides, steps 30 to 1,200 frames and compares the drawing. Bats wake, flit, go home
      and hang again; six views equal. Part `caves` draws over script1's ground with each
      near cavern's life as made, posed by place; five views equal, and their lights.
    - On macOS `caveLife.p37` and `CaveLife.p37` are one file; the function is `caveLifeOf`.
  - the flights of birds up in the sky (`Flock`, `skyFlockStep`, `skyFlockDraw`; part `flocks`):
    right after the sky, as the page draws them. The page's `skyBirds` both moves the flock
    and draws it; the slice splits it, as with the caverns. The flock (its kind, goose or gull,
    its birds' offsets, where it is and when it began) lives in the `Model` with the time the
    next one is due; `update` steps it with the slice's dice, rolled in the page's order, and
    leaves each bird's place, facing and flap for `look`. Part `flocks` gives the page's roll
    the same dice and steps 1 to 2,000 frames (long enough for a flock to leave and a second
    to come), comparing the drawing: six views equal.
  - lightning (`Bolt`, `skyBoltStep`, `skyBoltDraw`, `skyFlashDraw`; part `lightning`): in a
    storm's thick (stormier than 0.8), a bolt one frame in 360, jagging down from the clouds,
    drawn for 160 ms after the sky and before the birds; and the whole view lit pale for 90 ms,
    fading over the next 330, drawn after the rain. Its state (none or one bolt) is in the
    `Model`, as with the flocks, stepped in `update` before them, with the same dice. The flash
    covers the view whatever the camera, and the page does that with `setTransform(1, 0, 0, 1,
    0, 0)` inside the camera's translate; the host's vocabulary gained `Identity` for it (the
    host's types changed, so `play/gwapp` was rebuilt from a fresh registry). The page leaves the
    bolt's round line join set afterwards, and so does the slice. Part `lightning` gives the
    page the slice's dice and steps up to 910 frames: seven views (no storm; a strike's first
    frame; a bolt 48 and 112 ms old; the flash alone at 240 and 400 ms; a second strike),
    every call the same. The painter's `Identity` path runs only in a storm, which the ledger's
    run never meets; it reads no numbers, like `Save`.
  - the pebbles (`Pebble`, `stonesIn`, `pebblesStep`, `stoneDraw`, `pebblesDraw`; part
    `pebbles`). These were not in the slice's world yet: `digOut` cleared a dug tile's stones
    and kept nothing. The world (`GW`) now keeps `pebbles`. `digOut` drops a tile's stones as
    the page does, and `pebblesStep` runs in the tick after the squirrels (the page's order;
    it draws no random numbers). Each stone falls (slowly in water), lands on the floor or on
    the heap, rolling a little aside, bounces once if fast, then lies still until its floor is
    dug away. It is the page's loop: each pebble in turn, seeing those before it as already
    stepped. `world/step-dump.mjs` now records the page's pebbles after every step
    (`pebbleSteps`; spliced into the kept dumps, whose other fields were left as they were),
    and `world/step-stages.mjs` compares them step by step: script1's 800 steps all equal on
    the first run. That covers three stones dropped at step 467, landing on the floor and on
    each other, and falling again when the floor under them is dug at step 504. The drawing
    (behind the gnome after the tunnels, darkened and smaller; in front of it after the
    gnome) has six views over those steps (one with every pebble turned to the front, one
    out of view), every call the same. `stoneLayer` now draws its stones with `stoneDraw` and
    `stonesIn`, and the surface part is still equal.
  - the picture between steps (the page's `LERP`, 0.0.174). The world steps 60 times a second,
    and a frame draws whatever steps have run. On a 120 Hz screen that is a step every other
    frame; at 60 Hz, now and then a frame with none and the next with two. The page draws the
    gnome and the view part of the way between the last two steps, by how far the clock has gone
    toward the next (`acc`), so the picture moves evenly, a step behind. It does this only within
    two tiles, and not before a step. The slice drew the steps as they left it: motion
    looked less smooth than the page's, though the speed was the same (both 60 steps a
    second). Now `update` keeps the gnome's place and the view from before each step (`lgx`,
    `lgy`, `lcx`, `lcy`) and puts where this frame draws them in the `Model` (`dgx`, `dgy`,
    `dcx`, `dcy`). `look` draws with those, and so do what the view decides in `update` (the
    columns the drawing keeps, the caverns' and the flocks' view); the real ones step on. The
    gnome's place drawn is a Float, as the page's is mid-draw; the world's `Gnome` keeps its
    whole thousandths. The HUD, Clover's offer and the cracks in the tile being dug still read
    the world's gnome, where the page reads the drawn one (a fraction of a step apart; their
    words and tiles would differ only on a frame where that fraction crosses a boundary).
    `world/lerp-check.mjs` drives both with one frame clock (a seeded wobble about 120 or
    60 frames a second), right held then left, and compares where each frame draws the gnome
    and the view, and the world's frame. The page's setup first zeroes its `acc` (by a frame
    of four steps; it carries the rounding of every frame before) and forgets its kept gnome
    (a restart keeps it). 359 frames at 120 Hz and 599 at 60 Hz are equal to the last bit.
  - the pointers to the things still to be found (`edgesDraw`; part `edges`): over the HUD's
    layer, after the camera's restore, each item not taken and off the screen gets a pulsing
    disc at the screen's edge toward it, with its ring, an arrow, its sign, and its distance
    from the drawn gnome in whole metres. Level 1 has twelve items, all off the start's view,
    so the page drew 24 more `fillText` calls a frame than the slice. With the pointers in, the
    two pages' counts of each kind of call are close (the page's `fillText` 55 a frame, the
    slice's 50). Five views (some items taken, at the world's corners), every call the same.
    Not yet: the gem finder's own pointer and compass (once the finder is taken; the page
    re-aims every 30 frames, state of the drawing's), the vortex's (magic, none in level 1).
  - the words floating up (`wordsDraw`, `wordAdd`; part `words`): a gem dug out or picked up
    loose (💎), a heart taken (❤️), a hurt and why ("😵 out of breath", "💥 a boulder"), each
    rising a tile and fading over 1.2 seconds, outlined dark then filled white, the newest
    first. The page stamps each with the wall clock when its step makes it; the slice's step is
    pure, so the world gathers this frame's words (`GW.words`, in the page's order), and
    `update` stamps them with the frame's clock, keeps them in the `Model` while they last, and
    empties the world's. The page outlines text with `strokeText`, which the host didn't
    have: it gained `StrokeText` (so `play/gwapp` was rebuilt from a fresh registry again), and
    the check's canvas records it. Five views of four words at several clocks, every call the
    same. Which events make words, and where, is read from the page's code, not checked: the
    page keeps its words where a test can't reach them, and script1 finds no gem or heart and
    takes no hurt. (Not yet: the 🪵 and 🪜 of building, which the slice can't do.)
  - the banner (`bannerDraw`, `itemBanner`, `noteAdd`; part `banner`): big words a fifth of the
    way down for 3.5 seconds, fading over the last half, wrapped to the screen on a dark pill:
    the start's "🌍 Gnome world", the faint, a thing found. The host's `Panel` already wraps
    words to a room and caps the width, so it draws the banner. The step gathers banners
    (`GW.notes`, the last standing), and `update` stamps them, as with the words. Drawn in the
    HUD before the map (`hudDraw` takes the banner's draws). The live page, finding a thing,
    pauses on a card instead (its `powerNote`); the page's own fallback, when it can't pause,
    is this banner with the same words, which the slice uses (it has no pause). Six views (one
    line and three and four wrapped; screens 700 to 2,400 wide; fading; gone), every call
    the same.

  Every creature layer is tens of thousands of draws in a full view, so appending lists the
  plain way (each list copied onto the next, recursively) ran past the WebAssembly stack. The
  layers now join their creatures with `drawsFlat` (built backwards, then turned).

  **What the wild costs.** The wild layer took the slice's drawing from 1.4–1.7 to 2.0–2.1 ms
  (the original's: 1.1–1.2 ms, its wildlife 0.12). Counting every canvas call over two seconds
  shows the same work on both sides: 8,553 calls a frame in the original, 8,885 in the slice
  (7,610 without the wild layer). So the ~1,280 calls of the birds, frogs and bugs in the start's
  view cost the slice ~0.45 ms, about 0.35 µs a call, where the original spends ~0.1 µs. About 0.2
  ms is building the list (the view: `birdBody`'s lists, and four `mixHexT` colour mixes per
  bird per frame, constants the page also works out each time but in native string code) and
  ~0.3 ms is the painter reading the bytes back and calling the canvas. Two changes to the
  painter (`webpaint/paint.ml`: each command's numbers read only where it has them, not four
  up front; a colour's bytes handed straight to `String.fromCharCode`, not through an OCaml
  array) made no difference I could measure, and are kept as harmless. Not yet tried: colours
  mixed once per kind rather than per bird per frame; a perched bird (still, its picture fixed
  by kind and size) kept as a `Layer` picture, which the page doesn't do (its calls would then
  differ from the page's, though not its pixels).

  A check term can now take arguments (`mainArgs`), so it can step its world through a script,
  and the page's side reads the dump's state. Views can put a creature in a pose the script
  didn't leave it in (a hop, nibbling), the same on both sides.

  The squirrels' tails need a dashed stroke. The host's vocabulary gained `Dash A B` (the page's
  `setLineDash([A, B])`; `Dash 0 0`, solid again), and the check's canvas records each stroke's
  dash. `world/draw-all.sh` runs every part (it now takes the copies in with `status` before
  compiling): all 38 are equal. The trees part's page side holds its big tree pictures in
  memory and ran out of Node's default heap after its first view; `draw-all.sh` now gives Node
  16 GB, and all six of its views are equal.

## The slice kept in arbor, not in files (2026-12-02)

Until now the slice's terms were plain files (`world/gnome/`, `world/app/`), copied into a
throwaway checkout (`play/gwapp/gw`, ignored by git) before each check. arbor's history and
incrementality went unused: git versioned the text, and every rebuild started a fresh store.

Now the checkout is the source. `world/gw` is a p37 checkout kept in git with its store
(`.arbor/objects`, `oplog`, `state`; the compile cache `.arbor/wasm` and `events.jsonl` are
ignored); its terms are under `w/`. The host's types are a second checkout, `world/registry`,
and `world/gw` grafts its releases at `deps/host`. `world/gnome` and `world/app` are gone.

- **History replayed.** Each of the 71 git commits that touched the terms or the host's types
  became an arbor change: a host change is a registry change and a release (`v1`…`v13`), then
  a graft in `world/gw`; then the commit's terms are written in (removed ones `p37 rm`'d),
  `status`, `describe "git <hash>: <subject>"`, `new`. `p37 log` in `world/gw` shows 69
  changes (two early commits touched only the host). The last one's terms equal the files
  byte for byte (425), and `status` gives the same as the old checkout.
- **The checks work in it.** `world/draw-all.sh`, `world/step-*.mjs` and
  `world/lerp-check.mjs` run in `world/gw` with no copying; `scripts/world.sh OUT` builds the
  play page from it. All 38 draw parts, the 800 step stages and the 359 lerp frames are equal,
  as before.
- **From here on.** A layer is an arbor change: edit `w/`, `p37 status`, `p37 describe`,
  `p37 new` (then commit to git, which carries the store). A host type change is a registry
  change, `p37 release vN` there, and `p37 graft deps/host ../registry@vN` here.

Not yet (then): `status` without `P37_FUEL=1` still evaluates every term (~68 s), because values
aren't cached across runs. (Since: the cache in "The store in SQLite", below.)

### The gem finder, the first layer made in the checkout (2026-12-02)

`gw-70` in `world/gw` (`p37 log`): once the finder is had, the page aims it at the gem still in
the ground nearest the gnome as drawn, looked for again when that gem is gone or 30 frames on
(`gemAim`; the page keeps `GEMAIM` from frame to frame, so the slice's `Model` keeps `aimI`,
`aimAt`, and `update` works it out from the gnome between steps). Drawn: the gem glowing and the
finder over the gnome's cap, its needle toward the gem (`gemAimDraw`, with the compass lifted out
of `itemsDraw` as `gemCompass`); its pointer at the screen's edge when the gem is off it
(`edgesDraw` takes the aim); the gem big and pulsing on the map, and 🧭 in the status line
(`hudDraw`). Part `finder`: seven views (the finder had or not; the aim kept 10 frames on though
the gnome moved, looked for again at 30, again when its gem is dug out, again when the frame runs
back), every call the same; `hudmap` gained two views with an aim. All 39 parts are equal.

Made as an arbor change: the terms edited in `w/`, `p37 diff` shows four added and ten changed,
`p37 describe`, `p37 new`. Riding Clover would move the finder (the page's `HEADTOP` is the
rider's top then); the slice can't ride yet.

### The bits flying (2026-12-02)

`gw-71`. The page's `S.parts`: seven bits of dirt from each tile dug, in the ground's colour (the
slice's `digOut` already rolled their three random numbers each, and dropped them); in the world
now (`GW.parts`, `Bit`), moved and dropped each step (`bitsStep`, the tick's last), drawn after
the front pebbles (`bitsDraw`).

The page also kicks up dust *as it draws the gnome*: sliding, every other frame, rolled on the
world's own random numbers; dashing, every third frame, on `Math.random`. So on the page, drawing
a slide moves the world's random stream, and so what the world does next. The stage check never
saw this, because it begins each step from the page's state after its drawing. The slice's
`update` now does the same after the frame's steps (`bitsDust`, from the gnome as drawn; a dash's
numbers from the slice's dice).

Checked: the dump now records the bits after each step's drawing, the page's `Math.random` held at
a half while it draws, and `stageSeeds` does the same after each step. `script1` (it digs) and a
new `script3` (a dash, a slide, a dash back sliding; 38 of its 270 steps roll the world's numbers
while drawing) are equal every step, bits included. `script3`'s songbirds at first differed
between two dumps of the page itself: they read the wall clock; dumped with `CLOCK=1` (the page's
clock its steps') everything is equal. Part `bits` (its colours as the page writes them from the
ground's numbers): every call the same. All 40 parts are equal.

### What a villager says, and the host's Measure (2026-12-02)

`gw-72`, on the host's types `registry-14` (`v14`, grafted at `deps/host`). The page's speech bubble
(`drawTalk`) is laid out by measuring its text as it draws: each word tried on the line so far
and measured, a new line past 5.2 tiles; the bubble as wide as its widest line or its name (in
bold); hung over the villager by its own height. A term can't measure text: only the canvas
knows the font's metrics. `Panel` (the HUD's) did its layout in the host, which suited one fixed
shape; the bubble's shape (two fonts, a tail, laid out from the bottom) would have needed another
such primitive, and every page of text another.

So the host's `Draw` gained one general primitive instead: **`Measure F T K`**, T measured in the
font F (the context's font left as it was), and `K w`'s draws drawn. K's draws may measure again,
so a layout is a chain of measures, each deciding the next (`talkDraw`: `wrap` measures a word at
a time, `widest` each line in turn, then the bubble). It is `Layer`'s shape, a function the host
calls back, given a number rather than `{}`:

- the VM painter applies K to `Float w` (`resolve fn arg`; `Layer` passes `{}`);
- the compiler exports `app_apply_flt_<type>` for each `Float -> X` it writes, beside
  `app_apply_unit_<type>` (`src/towasm.ml`), and the byte painter calls it (`KMeasure`);
- `drawLog` (the checks') calls K with the width the check's canvas measures (its rule: the font's
  pixels times 0.55 a code point under 128, 1.1 over), so the layout is compared on the same
  canvas as the page's.

Part `talk`: five views (a name or none, a greeting, a long line wrapping to four lines, a word
longer than the width, emoji), every call the same. In the play page (compiled), walking up to a
villager shows its bubble sized to its words by the browser's own measure. Not yet tried: the VM
painter's path (`WASM_APP=`), the same two lines as `Layer`'s. The page's listen button is drawn
only where the browser can speak; the slice can't, so it draws the bubble as the page does then.

The host type change went the new way: `Draw.p37` in `world/registry` edited (and
`scripts/swarm.py`'s `HOST`, which `world.sh` used to copy from, kept equal), `describe`,
`release v14`, then `p37 graft deps/host ../registry@v14` in `world/gw`.


### Riding Clover (2026-12-02)

`gw-73`. R (or E) gets on Clover and off her, as the page's key does: there and then, between
steps, not at the next step (`rideKey`, app.js `mountToggle`, as the first level has it: with an
arrow held, the ride that way, ◀ Clover, ▶ the carpet, ▲ the cat tail, ▼ the jellyfish; alone,
off Clover or onto her; `rideToggle`: off only on the ground, swimming, under the water or
climbing, the gnome stepping 0.7 of a tile back off her where there is room; on only within 1.7 by
1.5 tiles, the first time for a carrot). Ridden, the gnome's step is the page's `rideStep`:
`ridePre` and `ridePost` (ported and checked by chance before, `checkRide`) round the rules' step,
the step seeing round her through `rideNear` (a column beside her with water at or below her feet
is a wall). Fainting gets the gnome off her (`worldPre`); ridden, she draws no numbers and the
wild bunnies know it (`bunniesTick`); the page's dust and stride clock are on-foot only.

Drawn (`riderAt`, app.js `drawRider` and `riderLayerJS`): Clover in her pose (climbing dug earth
off a tunnel's floor, swimming, hopping in the air or going along, sitting), the pack and the
diving kit on her, the gnome astride in profile (`gnomeSide` gained `ride`: no shadow, the legs
astride, the arms out), ducking under a low roof, on her back when she climbs, and the reins. The
gem finder hangs over the rider's top (the page's `HEADTOP`), as the earlier entry expected.
`rabbitDraw` gained the page's swim and climb poses, the rider's pack and kit, and leaves the
reins to the rider. 🐇 in the status line; Clover's own drawing skipped while she is ridden.

Checked: a fourth key script (`script4`: R too far from her, R without a carrot, the carrot, on,
hops and a leap, R in the air with ▶ held, off, on again with ◀, digging down from the saddle,
off with ▶ held): its 687 steps (333 ridden) equal the page's at every stage, and now also, step
by step, the gnome (x, y, speeds, its event, the tile it digs), the ride's state, the carrots and
Clover, and the banner standing (six different ones; `step-stages.mjs` compares these for every
script now). Part `rider`: ten views (each pose, the pack, the kit, a river, a low roof, between
tiles), every call the same, the rider's top included. All 42 parts are equal.

Not yet (then): the carpet once found, the page's screen to choose when two rides are at hand, her
hops out of the water to dry land, the sway of a great tree's ladder under a climber (`ladderPush`,
0 here as for the gnome on foot).

### The magic carpet (2026-12-02)

`gw-74`. The carpet lies in level 1 (the hamlet's farthest room); taking it makes it had and the
ride R gets on next (`GW.carpet`, `GW.use`: app.js `S.carpet`, `S.use`). `rideKey` is now the
page's whole `mountToggle` for the rides level 1 has, with `nextRide`; `carpetToggle` unrolls it a
little over the ground where there is room (app.js `carpetHits`) and rolls it up anywhere. Flown,
the gnome's step is the carpet's flight (`flyStep`, ported and checked by chance before) on the
wider window (`nearWide`); fainting rolls it up. The page's one choice the slice can't make the
page's way: R alone with Clover and the carpet both at hand puts up a screen to choose; the slice,
having no screens, takes the one `nextRide` would.

Drawn (`carpetAt`, `carpetDraw`: app.js `drawCarpet`, `carpetTop`, `carpetLayerJS`): its top is a
picture the page paints once for each size on a canvas of its own (the diamonds laid ring by ring
from the middle, as shingles: a stable sort by ring, then nearness to the middle lines) and copies
in sixteen strips, each shifted by whole pixels; the slice makes it a `Blit` of that picture, so
the host keeps it as the page does. The fringe's strands, the wind's curls over and under it
(their phase and places moved as it is drawn, `carpetRipple`, in the `Model`; a curl coming round
on a side by chance, the page's `Math.random`, the slice's dice), its bob at rest; the gnome
standing on it, in profile going across, else facing us; the gem finder bobbing with it. 🧞 (and
"🧞 flying") in the status line. Its speed over its fastest is `Math.hypot` on the page and a
square root of the sum of squares in the slice; for the speeds the flight gives these agree.

Checked: `script5` (the carpet given at the start, in the page's dump and the slice alike: R alone
unrolls it, up, along, a dash, down onto the ground, off and falling, on again with ▶, flying up
and back, ◀ and R: off it, and Clover not near; digging down on foot, on and off again): 566 steps
equal at every stage, and step by step in the gnome, the ride and the carpet's state and the
banners. `script4` again with the carpet's state. Part `carpet`: seven views (at rest, slow, fast,
a dash, both ways, rising and sinking, curls along it and rolling round its end), every call the
same. The draw check's recorder now writes `arc`'s anticlockwise flag only when it is set (the
page passes `false` explicitly; the same arc). Not seen in the play page: getting the carpet there
means going to the hamlet's far room.

### Clover hops out of the water (2026-12-02)

`gw-75`. Left in the water untamed and not ridden, Clover looks about every 60 steps; if the water
is round her (the tile above her feet), she finds the nearest dry, open tile with floor under it
(`dryLand`, app.js `bunnyDryLand`: a breadth-first search over tiles, up, left, right, down, given
up after 6000 tiles) and hops there tile by tile, a seventh of a tile each step, her face turning
with the way, a banner as she starts (`Mount.hop`: the way, the tile she is on and how far through
the hop). Hopping she draws no numbers, nibbles nothing and can't be got on (`rideToggle`). Drawn
in the hop pose, lifted along a half sine as the page lifts her. No way found: she looks again in
60 steps.

Checked: `script6` (Clover given in the river at the start, in the page's dump and the slice
alike; the gnome waits, walks off, waits): 240 steps equal at every stage and step by step in the
gnome, Clover (the hop's tile and how far) and the banners; `script4` and `script5` again with the
hop in the ride rows. Part `rabbits` gained two views of her hopping (early and late in a hop),
every call the same. All 43 parts are equal.

### A climber on a ladder sways with the tree (2026-12-02)

`gw-76`. Climbing in a ladder tree's column, below its top platform, the gnome (on foot or on
Clover) is drawn pushed across as the tree's picture is at that height: `ladderPush` (app.js
`ladderPush`, `ladderTree`, `treePush`), the same sway the ladders are drawn with. `gnomeAt` and
`riderAt` add it to where they draw; the gem finder stays where the page leaves `HEADTOP` (the
step's column, on foot). Part `ladderSway`: twelve places on and round level 1's two ladder trees
(each ladder's foot and top, past its top, the next column, not climbing) at several clocks and
winds, the push drawn as a mark; every one the page's (as much as 1.27 tiles across in a gale).

`draw-all.sh` had been finding its parts with `[a-z]*`, so it skipped the two whose names have
a capital (`treeLadders`, `caveSteps`); run now, both are equal. It now finds all 46.

### The store in SQLite, a cache that outlives the run, an honest status (2026-12-02)

Asked for after the user heard how working in the checkout was going: `status` was slow (values
not kept between runs) and noisy (69 "not complete" every time, most only the fuel cap), and
the history was 1,470 loose files committed to git.

- **History: `.arbor/arbor.db`** (`db/arbordb.ml`, SQLite through a few C stubs of our own
  against the system's libsqlite3, in a library of its own, `p37_db`, so the web builds never
  link it). The same objects in Disk's same encodings, verified against their hash when read,
  plus the state and the oplog. `Disk` dispatches to it (`Disk.backend`, set by `bin/p37`) for a
  checkout that has one or is new; an older checkout keeps its files, and `p37 db migrate`
  moves them (read back and compared before it says so). `world/gw` and `world/registry` are
  migrated: `p37 log` the same line for line, the files gone from git, the databases ignored by
  it (`.gitignore`). The docs' archived runs keep files and still load.
- **Evaluation cache: `.arbor/cache.db`.** The pipeline memoises every arrow on (arrow, input,
  key); a `Store.backing` now answers a miss from the cache, and the run's new entries are
  written back as it ends, each with its output object (marshalled, compressed past 4 KB with
  zlib). Keyed to the build (the executable's digest): a rebuilt p37 starts cold. Deleting it
  loses only time (`p37 cache clear`; `P37_NOCACHE=1` uses none; `P37_CACHE_STATS=1` counts).
  - Found on the way: the lifted arrows `ns:run`, `ns:test` (and `causal:…`) did not carry the
    fuel in their key as the term-level `run/<fuel>` does, so once the memo outlived a run, a
    tree run under `P37_FUEL=1` answered a full-fuel status. They do now (`Translate.proc_name`).
  - Measured on `world/gw` (460 terms): status at `P37_FUEL=1` 19 s cold, 0.46 s warm; after an
    edit to `ladderPush` (drawn by several terms) 0.77 s. At full fuel (10M steps) 1,422 s cold,
    1.1 s warm. Warm and cold `status --json` are byte for byte the same. `draw-all.sh`, whose
    first step is a status, 66 s for all 46 parts. The cache is ~140 MB at `P37_FUEL=1`.
  - Three tests (`test/store_db.re`): the history round-trips, an older checkout migrates, the
    cache answers a later run with the cold run's values and nothing recomputed, and a smaller
    budget is not answered from a bigger one. 130 tests pass.
- **Status.** It lists only the terms with something to fix (`--all` lists every term) and
  separates three kinds: wrong; not run to the end (out of fuel: not known, not wrong); waiting
  on those. Tests too: the failing ones are named with why, and one stopped by fuel is counted
  as not run to the end. Of the old 69: 46 were the cap (32 of them, the terms that build the
  world, run out even at 10M steps: the interpreter cannot build it in budget, which is why the
  checks run compiled); 22 relied on `worldBuild`, which was partial (its result had empty
  lists whose element type nothing fixed); ascribing it `GW` made it and them complete (gw-77).
  The dependency's test `mapsWork` passes at full fuel in half a second.

Not yet: the cache never forgets (an old entry stays until the build changes or it is cleared);
the world terms' values are marshalled whole in each value that holds them (no sharing between
cached objects); and the history is now only on this machine: git no longer carries it.

### Checks kept by what they check; one world (2026-12-03)

- **`draw-all.sh` keeps each equal part** (`world/.draw-results`, not in git) under a key: the
  check term's linked hash (`p37 hash TERM…`, new: the term and everything it uses, references
  being hashes at that level), with p37 itself, the page's `app.js`, the checker and the page's
  recorded state (`world/ref`). While none changed, the part is not run again ("(kept)"); a part
  not equal always runs; `FORCE=1` runs them all. All 46 from nothing: 91 s; nothing changed:
  1.7 s; after an edit to `ladderPush`: the two parts that use it (`rider`, through `riderAt`,
  and `ladderSway`) run again, 2.7 s. (Compiled wasm is not a usable key: a module compiled
  fresh lays out its types differently from one loaded from the fragment cache.)
- **`level1`**: the world as built at frame 0 is one term, shared by the 28 terms that each
  called `worldBuild 7 0` (gw-78); the 25 that build at a script's own frame keep their call.
  At full fuel, 29 of the 34 terms that ran out now stop at once on `level1`'s result, but a
  cold full-fuel status went only from 1,422 s to 1,316 s: `level1`'s one budget is most of it.
  The VM's fuel counts steps, and building the world takes few steps over big arrays (each a
  step, each touching thousands of elements), so its 10M steps take many minutes.
  `P37_SLOW=SECONDS` names each run slower than that (stderr).
- **Not done: checkpoints in the step comparisons.** Measured first: with status cached, a
  comparison is the compiled steps alone, 1.8 s for script1's 800 steps, 1.7 s for script5's
  566. A checkpoint could save a second.

Not yet: `status` running the world's terms compiled (as the checks do), so they finish and say
their values; the VM cannot build a world in any budget worth waiting for.
