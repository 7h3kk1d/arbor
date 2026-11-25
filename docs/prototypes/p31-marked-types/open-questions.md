# p31 — Open questions

Running list. Resolved entries are struck through in place with a date.

## Typing

- ~~**Type-hole inference.**~~ Resolved 2026-11-24: Zhao et al. §4, per term (see decisions).
  Its open edges:
  - ~~**Generalization.**~~ Resolved 2026-11-24 (decisions): let-polymorphism and at a term's
    top. Open: polymorphic recursion (a `let rec` is monomorphic inside itself), and whether a
    generalized term should hash like the same term written with `/\a` (it does not: `Gen` is
    its own node).
  - **Written `?` annotations** are not inferred (only missing ones), so erasure is exact. Should
    `\x: ?. …` be a hole to fill too, as in Hazel?
  - ~~**Records and variants.**~~ Settled 2026-11-24: not inferred from field access or
    `case`; they need an annotation (decisions). If it ever matters, width subtyping allows a
    cheap rule: solve to the record of every field projected, or the variant of every tag cased. 51 of 81 random programs with lambdas recover every deleted
    annotation (`test/lang.re`); the rest are unused parameters or such uses.
  - **Suggestions.** Hazel shows the candidates and lets the user pick one to fill the hole;
    here the mark lists them, and nothing fills them on request.
  - **Inference across terms.** Kept out on purpose: a term's type depends on its text and its
    refs' types. A term-level hole whose type is fixed by its uses elsewhere would break
    per-hash memoisation.
- **Where should a type mark point?** Marks live in the typed term, but nothing maps them back
  to text positions: the CST is lossless, so positions are recoverable there, but strip,
  desugar and de Bruijn linking drop them. Carry a span table through the arrows, or mark the
  CST?
- **Parse errors as holes.** p8's error-recovering parser would make the last failure kind a
  hole too. Is a hole at `cst` the same object as one at `linked`?
- **Recursive types.** Lists are built in. p19 had iso-recursive `mu` with explicit fold/unfold;
  equi-recursive types through named module members (`Tree.t` in its own definition) would fit
  hash paths better, but the hash of a recursive module refers to itself.
- **Casts.** Marked terms compile to holes, and dynamic mismatches under `?` are indeterminate.
  Hazel inserts casts and reports blame instead. Worth it here, or is "indeterminate" enough for
  a substrate?

## Modules

- ~~**Equality on abstract types.**~~ Resolved 2026-11-24: `==` at an abstract type is marked
  (it might hide a function). Open: a module that wants comparable values must export its own
  equality; should a sig be able to say "t compares" (ML's `eqtype`), or is that implicits?

- **Are minted (generative) abstract types ever needed?** Hash paths make two textually
  identical sealed modules share their types. That is right for pure code; is there a case
  (capabilities, a module that is a resource) where arbor wants a fresh type per binding?
- **Functors.** A function over a module parameter cannot return a value whose type mentions the
  parameter's types (avoidance). With hash paths, applying a stored functor `F` to a stored
  module `@a` could name the result's types `@(F a).t`. Is that the right identity?
- **Paths in the UI.** Types show refs as `@406db2.t`. The name that wired them is known at
  `resolved`; should the typed level keep it for display?

## Status

- **Complete per directory?** `Health` is per term; a directory (or a package, or a commit)
  could say "complete" when every term in it is, and name what is not. Is that a level, an
  aspect, or a query?
- ~~**Is a `?` in a type a gap?**~~ Mostly moot since generalization: `\x. 5` is
  `forall a. a -> Nat`. What stays `?` is what inference could not describe (a projection or
  `case` on an unknown, an unconstrained `==`), and those are worth flagging.

## Agents

- **Marks point at subterms, not positions.** `Report` names the subterm a mark is on (printed
  from the named term, so desugared: `(+) x 1`). Byte positions need spans carried from the CST
  through desugaring and linking.
- **Files hold no wiring.** The command line re-derives wiring from paths each run, so a
  wire-mode rename cannot be expressed there (it rewrites text). Should a directory carry its
  wires in a file, or is text-only right for agents?
- **Rename detection is by identical text.** A dependency that renamed *and* changed an entry
  is seen as a removal plus an addition. Matching at `linked` (names and layout ignored) would
  catch more; content-addressing makes either cheap.

## Editing

- **Renaming through grafts.** `Refactor` does not look into sealed grafts, so a rename never
  rewrites or rewires a dependency's own uses (right for a dependency; wrong for a graft the
  user opened and patches?).
- **A rename's wires are inherited by everything below.** Wiring child `c`'s open name `y` (to
  keep a renamed entry's users working) also wires deeper terms in `c` that said `y` and were
  open. Rare, but the rename's note does not say so.
- **Wiring by hand takes paths from the root.** A wire is placed where the name is wired now, or
  at the root. Should the panel offer the nearest directory that can see the target instead?
- **Resetting a wire re-autowires it.** Clearing the box removes the wire, and autowiring puts
  back `y -> y` if that path exists above, so "unwired" is not reachable from the UI.

## Conflicts

- **Merge convergence vs. history order.** Ordered parents (ours first) make cross merges
  diverge (two commits for one tree). Keeping the hash symmetric and recording "ours" outside it
  (the working tree knows its previous head) would keep both; is the parent order part of what a
  merge *is*? The change id follows the parents (decisions, 2026-11-24), so
  the two commits are two changes, not one divergent change. Revisit when agents sync
  pairwise: does history then grow with how often they talk rather than with the work?

- **A conflict that agrees on its type.** Its users are unmarked, so only evaluation reports the
  conflict (finding 2 in the scope). Should the editor mark uses of a conflicted term anyway?
- **Typed resolution.** When the sides differ only below `typed` (or agree at `code`), could the
  merge resolve the conflict at that level, as p26 resolved layout conflicts at the syntax tree?
