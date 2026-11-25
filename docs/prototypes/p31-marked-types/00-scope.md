# p31 — marked types

**Question.** Can p30's substrate (causal namespaces, grafts, wiring, merge, change ids) carry a
real typed language, with errors and disagreements that stay *visible* instead of stopping the
pipeline, and a compile step whose output is content-addressed like every other level?

p23 to p30 refined the substrate on an untyped λ-calculus with nats. The typed line (p6, p9, p13
to p19) had annotations, System F, records, variants, recursion and first-class modules, on a
substrate since replaced. p31 is p30 with the language replaced; everything else (grafts,
registry, wiring, `pull --rebase` merge, change ids, the workbench UI) carries over.

## The language

(2026-11-25: the number type is now `Int`, with integer subtraction; the examples below predate
that and say `Nat`. For what an agent uses — `Report`, `bin/p31.exe` — see decisions.md.)

```
\x: Nat. x + 1           \(a: Nat) (b: Nat). a * b         \n. n + 1  (inferred: Nat -> Nat)
/\a. \x: a. x            id @Nat 3   id 3 (inferred @Nat)   forall a. a -> a
{title = "inkwell", n = 2}.title                           "a" ++ "b"     true    if … then … else
`Some 3                  case o of { `Some x -> x | `None u -> 0 }        <Some: Nat | None: {}>
[1, 2]   x :: xs         case xs of { [] -> 0 | x :: rest -> x + sum rest }
let rec sum : [Nat] -> Nat = \xs. … in sum       let rec sum = \xs. … in sum  (inferred)
struct { type t = Nat, empty = 0, incr = \c: t. c + 1 } :> sig { type t, empty: t, incr: t -> t }
Counter.incr Counter.empty           \c: Counter.t. Counter.get c        open e as M in …
?                        (a hole)
```

- Types: `Nat Bool Text`, arrows, lists, records, variants, `forall`, sigs (`type t`, `type t =
  T`, `x: T`), paths `M.t`, and `?` (unknown). Records, variants and sigs are canonical by
  sorted label; type variables and sig opaques are de Bruijn (p17's rank rule), so α-equivalent
  types and reordered sigs hash alike.
- Taken from older prototypes: holes (p8), bidirectional checking (p9), explicit System F (p13),
  first-class translucent modules with sealing and width (p17), records (p16), variants and
  `fix`-style recursion as `let rec` (p19). Not taken: existentials as a separate form (p17
  replaced them with modules), iso-recursive types and type synonyms (p19), minted labels
  (p10/p16).
- The CST and syntax tree are generic (a node kind and its items), so adding syntax costs only
  the parser and `Named.of_stree`. Lossless printing is unchanged.

## The rule: errors are marks, disagreements are holes

- **Typing is total** (`Check`, after Zhao et al., POPL 2024, the marked lambda calculus):
  synthesis and analysis never fail. A wrong subterm is wrapped in `Mark(m, e)` and the checker
  carries on with `?`. Erasing the marks gives the input back. Consistency with `?` replaces
  equality, so holes, unannotated parameters and unwired module names never cause a mark on
  their own.
- **A merge conflict is a typed hole.** At `linked`, a conflict term becomes
  `Hole(HConflict(sides))`, each side linked. If the sides agree on a type, the hole has it;
  if not, the hole is marked (`conflict sides disagree: Nat vs Text`) and has type `?`. Its
  users type-check either way. p30 failed the term (and everything using it) at `linked`.
- **A wiring clash** (p30's stored `Clash`) and **a name bound to a term that failed** (a parse
  error, an unavailable path) are holes at the use site too, not whole-term failures.
- **Holes and marks run.** The compiler turns each into an instruction that yields an
  *indeterminate* value (`?(why)`) when, and only when, it is reached. The rest of a term, and
  of the tree, computes normally.

## Inference fills the holes it can (added after using p31)

Zhao et al. §4: unannotated parameters and `let rec`s, and type arguments inserted where a
polymorphic value is applied (Chen, Porter and Omar §6.3), are metavariables during a first
marking pass, where they act as `?`. Constraints met there are unified afterwards; solutions are
filled in (`Ty.Inferred`) and the term is checked again, so marks are placed bidirectionally as
before. A meta with inconsistent constraints is not filled: its binder is marked with every type
it was asked to be (`cannot infer this parameter's type: it is used as Bool and as Nat`), no use
is blamed, and the function still runs. Erasure removes marks, inferred annotations and inserted
type applications, so the totality property still says "marking only adds". Inference is per
term: a term's type depends on its text and its refs' types only.

## Abstract types are hash paths

A module reached by name is, after wiring, `Ref(h)`. Terms are pure, so "the `t` of the module
at `h`" is a well-defined type, written `@h.t`. A ref's module type is *strengthened* (each
opaque `t` read as manifest `= @h.t`), so projecting from it never escapes, and a client can
write `Counter.t` in an annotation. No mint and no top-level `open` gesture (p17 needed both).
A local module expression is opened with `open e as M in b`, whose types are marked if they
would escape `b` (p17's avoidance).

## Levels

`text → cst → syntax tree → named → resolved → linked → wired → typed → code → value`

- *typed* (new): each wired term, marked, with its type (`Store.Typed(term, ty)`). Memoised per
  hash; a ref's type is its target's typed level.
- *code* (new): closure-converted, structured stack code, one object per term (`fns` and
  `main`). Types, sealing and `open` are erased; a struct is a record of its values; a ref is
  `Global(code hash)`. Two terms that compile alike share a code object.
- *value*: the VM's result on *code* (it was p30's substitution evaluator on `wired`). Values
  are label maps for records and modules, closures over a code hash, or `Indet(why)`.

## Findings

1. **Totality removes a whole class of failure plumbing.** p30 had to decide, at every arrow,
   what a failed input becomes (a failure object carried up, a "conflict: N sides" failure, a
   "wiring conflict" failure). With marks and holes, `typed`, `code` and `value` exist for every
   term that parses and links, and the failures left are parse errors and cycles. The p30
   tests that asserted a failure now assert an indeterminate value: same information, and the
   rest of the term still computes.
2. **A conflict that agrees on its type is invisible to its users' types.** When both sides
   are `Nat` (as in the demo's `postsPerPage` merge, 20 against 12), the conflict is a
   `Nat`-typed hole: its users type-check with no mark and only evaluation reaches it
   (`test/lang.re`, "a merge conflict is a typed hole"). The type level converges where the
   text level conflicts, one more instance of the p26 lesson that levels converge at different
   points.
3. **Hash paths make abstract types content-addressed without minting.** Two names for one
   module hash share its `t`; two modules with the same sig do not; the same open module wired
   two ways has two hashes and so two `t`s, like an applicative functor applied twice (tests in
   `test/lang.re`). p17 needed a minted `Abstract` per `open`, written into the hashed bytes.
4. **Code is a level like any other.** Per-term code objects, linked by code hash, mean that
   `\x: Nat. x + 1` and `\y. y + 1` share code although their linked forms differ (the
   annotation), and that a caller's code changes only when a callee's code does.
5. **Dynamic wrongness is bounded by `?`.** Every operation the VM can get wrong is one the
   checker marks unless a `?` is involved; those come out as `Indet`, not crashes. Checked as
   properties: on 1000 random (mostly ill-typed) terms, marking is total and erases to the
   input, and the VM agrees with an independent interpreter; on 500 random well-typed programs
   there are no marks and the value is determinate.

6. **Using it (2026-11-24) found where gradual typing hides breakage.** Driving the UI through
   ordinary tasks (write a library, change a signature, merge with a teammate, rename) showed
   that totality moves failures into values: a smoke test depending on a broken caller, a
   conflict or a parse error type-checked and showed green while its value was `?(…)`; and an
   unannotated parameter silently switched checking off. Hence a separate `indet` status, and
   inference. The same session found that renaming broke callers with no way back but editing
   each one, and that merge history followed whichever parent hashed lower (see decisions).
7. **Inference recovers most deleted annotations.** Deleting every lambda and `let rec`
   annotation from random well-typed programs, the result checks with no marks but "cannot
   infer" and computes the same value (500 cases); 51 of 81 programs with lambdas recover every
   annotation. The rest are unused parameters and uses that give no constraint, like projecting
   a field from an unknown. With generalization (added the same day) all 81 do: unused
   parameters become type variables.

## Limits

- **Inference is first order and per term.** Generalization is ML's let-polymorphism (no
  polymorphic recursion); no row constraints (`\r. r.a + 1` is `? -> Nat`); written `?`
  annotations are not filled; candidates are listed in the mark, not offered to pick. `==` is
  structural and only at types known to have no functions. The demo is still annotated.
- **No user-defined recursive types** (lists are built in), **no functors** whose result
  mentions the parameter's types (p17's avoidance limit), no higher kinds, no type synonyms
  outside modules (`Shapes.Shape` via a manifest member is the way to name a type).
- **No casts.** Marks compile to holes; a dynamic mismatch under `?` is an indeterminate value,
  not a blame message. Abstraction is enforced statically only: at run time a sealed module is
  the record it was.
- **Marks have no source spans.** The editor shows a term's type and its marks as text under the
  buffer; nothing underlines the subterm. Parse errors still fail the term (no recovery into
  holes).
- The VM makes tail calls in a loop (2026-11-25), but other calls still recurse on the OCaml stack; running out of fuel (10 million applications) raises rather than yielding an indeterminate value.
- Browser: driven in headless Chrome over CDP — the level picker shows `typed` and `code`,
  a term's status shows its type and marks (`lib/peek`), editing a buffer into a type error
  marks it and back clears it, and both new levels render in the views. The merge-conflict hole
  was checked natively only (`test/lang.re`), not by driving the merge UI.

## Build

From `prototypes/p31-marked-types`: `eval $(opam env --switch=. --set-switch) && dune build &&
dune runtest` (76 alcotest/qcheck cases: p30's 58, changed only where failures are now
indeterminate values and where merges keep ordered parents, plus 18 in `test/lang.re`); `scripts/build-web.sh`, then serve `public/`.
