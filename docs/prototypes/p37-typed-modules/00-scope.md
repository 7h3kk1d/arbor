# p37 — typed modules

**Question.** In nine swarm runs (p36) no worker ever sealed a type: core's `Dict` stayed a
transparent alias, users built unsorted ones, and phase 9's red-black-tree disruption broke
every package that had looked inside the tree. Modules and sealing existed (p31) but were
undocumented, and a sig could not say `type map v`. With abstract type constructors and
functors, and the docs to go with them, will a standard library be written behind sealed
interfaces, and does a representation change then stay inside its package?

p37 is p36 (the swarm harness, renamed: `.p37` files, the `p37` command) with a larger type
language. Scope agreed with the user (2026-11-25): parametric types and functors; comparators
stay explicit (no type classes, no equality types); abstract types keep p31's hash paths.

## What was built

### Abstract type constructors

- **A sig can declare a type with parameters**: `sig { type map v, empty: forall v. map v }`.
  - Surface: `type NAME PARAMS` in a sig (`SOpaque(params)`), `type NAME PARAMS = T` in a sig
    or struct (`SManifest` / `MType` with params).
  - Internal: an opaque component is `Opaque(arity)`. As before, opaque components bind by
    rank (`Var(i)`, in label-hash order), so inside the sig `map v` is `Ap(Var(i), [v])`.
  - A parametric manifest is a type function, `Fun(n, body)`, its parameters de Bruijn
    (`Var(0)` the last), so `type box a = [a]` and `type box b = [b]` hash the same.
  - `Ty.ap` builds an application and β-reduces it when the head is a `Fun` of that arity, so a
    manifest applied to arguments is the type it stands for.
  - Seen from outside, through a module named by hash `#h`, `map Int` is
    `Ap(Path(#h, map), [Int])`. Two such types agree when their heads are the same path and
    their arguments agree both ways (constructors are invariant).
  - Hashing: `Opaque(0)` keeps its old tag; `Opaque(n)`, `Ap`, `Fun` have tags of their own.
- **Sealing checks arity**: a witness must take as many parameters as the opaque type it
  stands for ("type box takes 1 parameter(s), not 0").
- **Paths with arguments in annotations**: `\m: core/IntMap.map Text. …` (`TPathCon`).

### Functors

- **A function whose parameter is annotated with a sig takes a module.** `\O: sig { type t,
  compare: t -> t -> Int }. struct { … } :> sig { … O.t … }`. The annotation may also name an
  alias of a sig (`type alias Ord = sig { … }`, then `\O: Ord.`), even one reached by wiring
  from a directory above.
  - Binder semantics: a lambda binds a module when its linked annotation is a sig or a bare
    named type (`Ty.module_binder`); the pipeline and the checker apply that one predicate to
    the same annotation. A named type that is not a sig gets an empty open and checks as
    before. The parameter binds two things, as `open … as O` does: a term variable
    (`O`, a `Bound(i)`) and an open (`HOpen(j)`), so `O.t` in the body is a path through the
    parameter. Its name is not hashed (de Bruijn), so `\O: S. e` and `\P: S. e[P/O]` are one
    term.
  - Its type is a dependent arrow `Pi(S, R)` when the result `R` mentions the parameter's
    types (as `HOpen(0)`, which `Pi` binds), and a plain `S -> R` otherwise. It prints as
    `(%param: S) -> R` with `%param.t` in `R`.
- **Application substitutes what the argument says.** Applying `F : Pi(S, R)` to `M` checks
  `M` against `S`. Each `HOpen(0).l` in `R` then becomes what `M`'s own strengthened sig says
  `l` is:
  - for a module named by a hash, the path `#M.l`;
  - for a module in scope through `open` or a functor parameter, its local path;
  - for a transparent component (`type t = Int`), the type itself.
  If `M` leaves `l` opaque with no name (a sealed struct written in place), the application is
  marked: the result would mention a type nobody outside can name.
- **Identity is the applying term's hash.** `IntMap = MakeMap IntOrd` is a term; its abstract
  types are paths through its hash. Two terms with the same text are one term, so they share
  their types: applicative, by content. A different argument gives another hash, and so
  another type (tested: `IntBox.box` ≠ `TextBox.box`, `IntBox.box` = `IntBox2.box`).
- **Subsumption** on `Pi` is contravariant in the parameter; the results are compared with the
  parameter in scope as an open. An arrow from a sig is the `Pi` that ignores its parameter.

- **Strengthening keeps a constructor's arity**: through `#h`, an opaque `type map v` becomes
  `type map a = #h.map a`, so `IntMap` matches a sig that declares `type map v`.
- **The shape a standard library takes**: a small sealed kernel (`MakeMap` over `Ord`: empty,
  insert, get, fold, …) and helpers written against the `Map` interface, each a function from a
  map module (`\M: Map. /\v. \m: M.map v. …`). `col/map/size col/IntMap m` is an `Int`; no
  helper sees the representation.

### Verified

- 117 alcotest/qcheck cases. New: `p37: abstract type constructors`, `p37: functors`,
  `p37: a map kernel and helpers over its interface`, `p37: a functor's sig named from a
  directory above`.
- End to end through the CLI, in a scratch checkout:
  - `core/MakeSet` and `core/MakeMap` are functors over `Ord` (`type map v` in the result);
  - `core/IntMap = MakeMap IntOrd`;
  - `app/count : core/IntMap.map Text -> Int` lives in another directory;
  - `(core/IntSet.empty : [Int])` is marked;
  - `==` at `core/IntMap.map Int` is refused (the module must export its own equality).

- **No regressions on phase 9's code**: every maintainer party of p36's phase 9 (twelve
  packages, 770 terms) has the same terms complete and the same tests passing under `p37` as
  under `p36`. The sweep caught one regression first: an ordinary lambda annotated with a
  named type lost an inferred type argument.
- **Seeding from a p36 run**: stores hold only text-level objects, so they carry over; the
  orchestrator renames checkouts' `.p36` files to `.p37`.

## Limits

- A functor applied in place, `(MakeBox M).unwrap`, cannot expose the result's abstract types:
  bind it to a name (a term, or `let B = MakeBox M in …`).
- No sharing constraints beyond what a sig's manifest types say (`type t = K.t` works; there
  is no `with type`).
- Higher-order functors (a functor taking a functor) are not tested. Nested `Pi`s print every
  parameter as `%param`.
- Recursive modules and mutually recursive terms across files are still cycles.
