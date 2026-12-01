# gnome-dig — open questions

## Performance

- **The robot.** Measure it once ported (it is the swarm's to port): a move's time, and how
  often it runs (only when the gnome can move, every 8–12 steps, or every step). If a move
  takes more than a few milliseconds, options: run it only when the gnome can move; a grid
  value with constant-time reads (an array type, or an `IntSet`/`IntMap` the swarm builds as a
  sealed module and then swaps the representation of, which is p37's own question); a
  built-in for membership. Do not build any before measuring.
- **More VM speed, if needed.** In order of expected gain: a saturated constructor
  (`Draw.FillRect x y w h`) built directly instead of through four curried calls; the machine
  loop without closures over its registers (refs written through `caml_modify`); locals as an
  array. Each changes the VM only, not code hashes. Not needed for the spike's appL.
- **GC.** After the caches, the native profile is mostly major-GC marking (the whole store is
  live). Under js_of_ocaml it is V8's GC (5% of a profile). Watch it as the swarm's game grows.

## Drawing

- Is `Layer`'s trusted key the right contract, or should a layer be keyed by its function's
  identity (the closure's code and captured values, hashed)? Hashing per frame would cost what
  the layer saves unless it is cached by physical equality.
- Does the swarm find the layer pattern on its own, or does it need to be told (the real page's
  structure: sky, roots, threads, burrows, back and fore layers; tunnels as a clip)?
- Text measurement (`measureText`) and images are absent. The real page uses neither for
  anything the rules need.

## Swarm

- Fidelity: bit-exact against `dig/plain.js` (the JavaScript twin, same answers as the Hazel)
  as an objective score, or "in the spirit of" with the agents' own design. The spike's
  hand port uses `Int`s and Schrage's method; the original uses `Float`s, and
  `next(s) = s * 48271 mod (2^31 - 1)` gives the same values both ways.
- Package split and story owners: rules (`level`, `physics`, `monsters`, `player`), `robot`,
  `scene` (Scene.hz), `view` (layers + sprites), `app`; a disruption that changes the grid's
  representation behind a sealed module.
