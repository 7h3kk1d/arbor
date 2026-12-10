# p18 — decisions

ADR-lite. Append-only; a reversal gets a new dated entry rather than an edit.

## 2026-08-04 — A rich editor produces a definition, not a hole filling

**Decision.** A rich editor's output is a term that is ingested and bound in the
namespace. It does not fill a hole in an enclosing term.

**Why.** Livelits (Omar et al. 2021) fill typed holes, which is what forces
Hazel's whole apparatus: named holes, hole closures, an error-recovering parser, a
checker with an analysis mode. arbor's hole machinery lives in the p8/p9 line and
its module machinery in the p12–p17 line, and they have diverged — p17's parser is
deliberately hole-free, its `Attachment` is a bare marker store, and its `check`
is `synth`-then-compare with no analysis direction. Producing definitions instead
lets p17 fork unmodified.

**Cost, stated.** No splices: a *client* sub-expression inside the GUI is exactly
the thing holes are needed for. p18's compositionality is editor-to-editor. A
successor that wants splices must rejoin the two lines.

## 2026-08-04 — The invocation is `App(Ref(expand), Ref(model))`

**Decision.** Committing an edit ingests the ordinary application of the
provider's `expand` to the stored model. No new node constructor, no aspect
payload, no per-hole key.

**Why.** The term's own structure is then its provenance record: recovering
"which editor, from what state" is a pattern-match, and it returns the
*byte-identical* model rather than a value-equal reconstruction. It also means
`Store.ingest_term`'s existing type gate serves as the paper's separate
"expansion validation" premise.

**Rejected.** (a) *Model as an asserted aspect* keyed by containing hash and
positional path — the p8 escape hatch. Every edit rehashes the container and
orphans the key. (b) *A dedicated `Livelit{provider, model}` node* — buys nothing
over `App`, and adds a tag plus nine files of traversal cases. (c) *No
persistence at all* (Graphite-style: the GUI emits code and vanishes) — cheapest,
but it is the thing the paper is a critique of.

## 2026-08-04 — Dispatch by expansion type, and plural

**Decision.** Applicability is "this provider's expansion type equals this term's
type." Several providers may apply to one term; the user picks. No index — the
marked set is filtered on demand.

**Why.** It is the dual of Hazel's by-name `$color` invocation and it fits a
content-addressed store, where "same type" is hash equality on a canonical form
rather than name agreement. It also answers the *Projectional output* question's
*"what is the fallback when no viewer is registered"*: the candidate set is empty.

## 2026-08-04 — `absorb : T -> model` is required, with no round-trip law

**Decision.** Every provider must supply `absorb`. Neither `absorb ∘ expand = id`
nor `expand ∘ absorb = id` is required or checked.

**Why required.** Plural dispatch means switching editors on one term, and the
second editor has no provenance to lean on — it must reconstruct a model from the
value. Provenance covers only an editor's own output.

**Why no law.** A lossy editor is a legitimate thing to write: the seeded `gray`
editor represents a colour as one channel, so absorbing a full colour discards
two. Demanding a law would forbid it. What a user needs is to be told a switch may
lose information, which is an interface concern, not a typing one.

**Consequence.** This is the paper's §7 future work — *"pushing edits from
computed results back into livelits"* — arriving at the start rather than the end.

## 2026-08-04 — `model` is manifest, not opaque

**Decision.** The provider signature declares `type model = M`, a manifest
component, so the sig has zero opaques.

**Why.** Opacity fails twice here. `expand : model -> T` mentions the hidden type
in its *domain*, so `Project_field` refuses to project it out of the sealed module
— correctly, by avoidance. And a model must be storable as an ordinary term to be
referenced by the invocation, but no ordinary term inhabits an opaque type; you
would need a `Seal` per model, i.e. p12's unbundled path, for every keystroke.

**What survives.** Ascription still gives **width subtyping**, so a provider's
helper members are private to it. That is the information hiding clients rely on;
hiding the model's *representation* is not.

**Open.** Whether `Seal`-per-model is worth its cost, and whether that is the
right shape for a model type that genuinely should not be inspected.

## 2026-08-04 — Widget constructors are substrate primitives, and `Widget` is arity-1

**Decision.** `Tnode.Widget(Hash.t)` mirrors `List`. Five term constructors
(`Wslider`, `Wswatch`, `Wrow`, `Wcol`, `Wmap`) are built into the language. A
provider's `view` is user-authored and stored; the *vocabulary* is not extensible.

**Why not an in-store algebra.** A widget tree as ordinary data needs sum types
and recursive types, neither of which p17 has. The final (Böhm–Berarducci)
encoding `forall r. Ops(r) -> r` avoids recursive types but requires the *host* to
supply `Ops(r)` as an arbor record of arbor closures, which the host cannot
synthesize — it can build `Node.t`, not `VClosure` with a meaningful environment.

**Stated as a limit.** Decentralized extensibility therefore holds for editors and
not yet for widgets. Recorded in `00-scope.md` with both iteration paths.

**Why arity-1.** `Widget(m)` lets `Wmap : (a -> b) -> Widget(a) -> Widget(b)` be
typed, and `Wmap` is the only reason widget composition typechecks at all.

## 2026-08-04 — No `Action` type and no `update` function

**Decision.** A widget handler has type `Int -> model` and returns the new model
directly. There is no action sum and no update function.

**Why.** p17 has no sum types, so an `Action` would have to be encoded. Handlers
as updaters collapse MVU to model-plus-updaters with no new machinery, and the
interface applies a handler with the existing `Eval.apply`.

**Cost.** Every handler rebuilds the whole model
(`\n: Int. { r = n, g = m#g, b = m#b }`). Without record-update syntax this will
not scale past a handful of fields. Revisit when adding variants or record update.

## 2026-08-04 — Widget constructors take an `@` sigil

**Decision.** `@slider`, `@swatch`, `@row`, `@col`, `@wmap`. The `Widget` type
keyword is bare (like `List`).

**Why.** They were first bare keywords, which silently stole exactly the
identifiers a user wants for their own editors and record fields — the composition
test failed because `swatch#view` had stopped lexing as a projection. Any
vocabulary added to a surface language shared with user names has this hazard; a
sigil is the cheap fix.

## 2026-08-04 — Widget vocabulary extended: `@toggle`, `@pad`, and a `Div` prim

**Decision.** Add `Wtoggle` (`Bool -> (Bool -> m) -> Widget m`), `Wpad`
(`Int -> Int -> (Int -> Int -> m) -> Widget m`, handler curried), and a `Div`
primitive op.

**Why.** Two editors the first three could not express. A pad's *single gesture
setting two coordinates* is a genuine direct-manipulation affordance that a pair
of sliders is not — it is the smallest case where the GUI beats the text, which is
the whole premise. And a gradient editor's `expand` must *interpolate*, which
needs division; without `Div` the only expansions expressible were the identity
or a rearrangement, so `expand` never did any work.

**Consequence for `Wmap`.** A curried handler needs a second composition
(`\x. \y. f (h x y)`), so the vocabulary is no longer uniform in arity. A third
arity would want a general answer rather than a third `compose_handler`.

**Still substrate-fixed.** This extends the built-in vocabulary rather than making
it extensible; the limit recorded under "Widget constructors are substrate
primitives" is unchanged, and each addition is evidence for how much it costs.

## 2026-08-04 — Pretty-printed source must re-parse to the same hash

**Decision.** `Pretty.term`'s output is a *round-trip obligation*: it must parse,
resolve, and re-typecheck to the same definition. Tested per widget form.

**Why.** The "open in editor" affordance pretty-prints a definition into the work
area for text editing, so a lossy renderer silently produces a definition the user
cannot re-bind. Two defects surfaced the moment the affordance existed: widget
forms printed without their `@` sigils (and `@swatch` dropped its type
annotation), and `ty_to_string` short-circuited on *any* namespace name bound to a
hash, so `Int` printed as `Vec.scalar` — p17's translucency alias — in unrelated
definitions.

**Sub-decision: primitives keep their canonical syntax.** `ty_to_string` no longer
lets a namespace alias override `Int`/`Bool`. `Namespace.name_of` picks
arbitrarily among the names bound to a hash, so alias-wins is unstable as well as
confusing.

**Not universal.** A `Seal` still has no surface syntax, so its source does not
round-trip. The work area reports the parse failure, which is the honest signal;
the button's tooltip says so.

## 2026-08-04 — `Rich_editor.inspect` is memoized, keyed by (store id, hash)

**Decision.** Cache `inspect` results in a module-level table keyed by
`(Store.id st, hash)`. Namespace-mutating gestures call `Rich_editor.invalidate`;
plain re-renders and per-drag model updates do not. Callers rendering many rows
compute the provider list **once** and pass it down.

**Why.** The interface asks "is this a provider?" and "was this made by one?" for
every visible browser row, and the naive version recomputed the whole provider
list per row — so a render performed ~640 inspections, each type-checking five
projection terms. Measured: **125 ms natively, ~1.3 s per keystroke under
js_of_ocaml**. After the fix the same work is 0.1 ms and a keystroke is 6.5 ms.

**Why the store id is in the key.** Content addressing means the *same*
definition has the *same* hash in every store, so a hash-only key let a cache
populated against one store answer for another whose projection terms do not
exist there. The test suite builds a fresh store per test and caught this
immediately. This is a general hazard for any derived-data cache in a
content-addressed system: the hash identifies the definition, not the world it
lives in.

**Cost.** `Store.t` gains a serial `id`, and the cache is global mutable state
rather than owned by the substrate handle. Owning it explicitly (a cache value
threaded through `inspect`/`all`/`compatible`) is cleaner and was skipped as
invasive for a prototype.
