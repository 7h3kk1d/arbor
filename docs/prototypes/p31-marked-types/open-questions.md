# p31 — Open questions

Running list. Resolved entries are struck through in place with a date.

## Typing

- **Type-hole inference.** Without unification, `\n. n + 1` is `? -> Nat`, and every
  polymorphic use needs `@T`. Inferring the unknowns by constraints would remove most
  annotations; would it fit the per-hash memoisation (a term's type would then depend on its
  uses)? Check `docs/related-work/` for Hazel's work on this before citing it.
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

- **Are minted (generative) abstract types ever needed?** Hash paths make two textually
  identical sealed modules share their types. That is right for pure code; is there a case
  (capabilities, a module that is a resource) where arbor wants a fresh type per binding?
- **Functors.** A function over a module parameter cannot return a value whose type mentions the
  parameter's types (avoidance). With hash paths, applying a stored functor `F` to a stored
  module `@a` could name the result's types `@(F a).t`. Is that the right identity?
- **Paths in the UI.** Types show refs as `@406db2.t`. The name that wired them is known at
  `resolved`; should the typed level keep it for display?

## Conflicts

- **A conflict that agrees on its type.** Its users are unmarked, so only evaluation reports the
  conflict (finding 2 in the scope). Should the editor mark uses of a conflicted term anyway?
- **Typed resolution.** When the sides differ only below `typed` (or agree at `code`), could the
  merge resolve the conflict at that level, as p26 resolved layout conflicts at the syntax tree?
