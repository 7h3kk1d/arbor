# p20 — Splices as references

Forks **p19**. Answers one question: **is a splice just a reference?**

p18 filed splices as needing holes, because in Hazel the expansion is *a term with a
gap* that client code fills. A content-addressed enclosing term needs no gap — it can
reference another definition:

```
Json.total   = Json.num 42
Json.spliced = Json.obj [| Json.field "n" Json.total, … |]    -- embeds it BY NAME
```

That already type-checked in p19: `Ref(h)` is typed by the store's `Type_of`, and
evaluating it yields the definition's value, so the expansion "takes them as values" for
free. What was missing is that the reference **survived** an interaction — evaluation
erased it, so `Reify` inlined the value and the link died.

The whole substrate delta is one value form:

```
Eval.value += VRef(Hash.t, value)      -- which definition this value came from
Reify:       VRef(h, _)  ->  Ref(h)    -- the one reader that does not strip it
```

`Eval.force` strips it at every elimination, `value_eq` ignores it, printing looks
through it, and `Eval.run` forces its result shallowly — so it is semantically
**invisible**, and the evidence is that all 39 inherited tests pass untouched. No
`Quoted` type, no `quote`/`unquote`, no syntax, no checker rule, no arm in any edited
data type, and `expand` still knows nothing about splices.

## What falls out

- **Liveness, free.** `design/13` said liveness needs hole closures and `Val | Indet` —
  that is what an *incomplete* program needs. A splice-by-reference is closed and
  complete, so the JSON editor shows spliced values live under the ordinary evaluator.
  The prerequisite belonged to holes, not to splices.
- **Editing through a splice detaches it**, with no code: a rewritten subtree is a fresh
  value, so it has no provenance, while its siblings keep theirs.
- **Cycles are unrepresentable** — a hash cannot be known before its definition exists.
- **Serializability is about anonymity.** `Reify` still refuses closures, but a model may
  now hold a function *by reference*. p18's "models must be serializable" was too broad.
- **Dependencies are static.** The model's bytes hold the hash, so `Store.references`
  sees it — which is how the interface *names* a splice, since arbor cannot.

## The picker

Creating a splice from inside the GUI needs a widget whose handler receives a
definition's *value*, and only the host can produce one: resolving a name is a namespace
operation. So `Json.UiF` is `UiF` plus a `upick` arm — the first vocabulary extension
p19's claim ever had to cash. Variants have no width subtyping, so `Json.Ui[m]` is a
different type and `Json.Ui.lift : forall m. Ui[m] -> Json.Ui[m]` injects the base
vocabulary into it: three definitions instead of eleven, though `Json.Ui.map` still had
to be written for ten arms — a *map* does not lift.

The picker performs no type check. The interface does not know what type the splice
position expects, and does not need to: the action term is type-checked when it is
ingested, so a mis-typed pick is a feedback error rather than a wrong document.

Design and scope: `docs/prototypes/p20-splices/00-scope.md`, `decisions.md`,
`open-questions.md`.

## Inherited: rich editors (p18)

A **rich editor** is an ordinary module ascribed to a five-component signature,
dispatched by the **type it produces**, so one term may have several editors and
be viewed or edited through any of them.

```
rgbSig = sig { type model = Color,
               init:   model,
               view:   model -> Ui[model],
               expand: model -> Color,
               absorb: Color -> model }
rgb = struct { … } :> rgbSig                -- Act 5's gesture, unchanged
mycolor = rgb#expand { r = 120, g = 80, b = 200 }   -- what "commit" ingests
```

That last line is the whole persistence mechanism: a committed invocation is
*literally* `expand` applied to the stored model, so the term's own structure
records which editor made it and from what state. Reopening recovers the
byte-identical model; a term no editor made is opened through `absorb` instead.

Prior art is Hazel's **livelits** (Omar et al., PLDI 2021), which fill typed
*holes*. Ours produce definitions you bind, which is what keeps this small — no
holes, no per-hole identity, no analysis-mode checker, and p17 forks unmodified.
`docs/design/13-rich-editors.md` records the divergence; the headline is that
**quotation is free in a content-addressed store** (an expression *is* a hash, so
`Exp`, quasiquotation, decoding, and expansion validation have no counterpart).

Design and scope: `docs/prototypes/p19-data-and-recursion/00-scope.md`, and
p18's own `docs/prototypes/p18-rich-editors/00-scope.md` for the rich-editor
protocol.

## Inherited: translucent modules (p17)

Everything below still holds; p18 changed nothing in it.

Fuses p16's expression-level records with the p14/p15 existential line into
**first-class translucent modules** (Harper–Lillibridge / Leroy, per
`docs/design/12-type-abstraction.md`'s "signature = binder + label-record"):

- **`Sig`** — a first-class type node: a labeled bundle of **opaque** type
  components (`type t`), **manifest** ones (`type u = Int`), and value
  components. Replaces nested unary `Exists`.
- **`struct { … }`** — the implementation: type members + term members in one
  value; its type is a fully-manifest sig.
- **`M :> S`** — ascription, the new `pack`: purely structural (no mint; two
  identical ascriptions share a hash), with **width subtyping** (impl members
  not named in `S` are private) and exact matching elsewhere.
- **n-ary `open`** — ONE `Open{pkg, mints}` node mints one fresh witness-less
  `Abstract` per opaque component; every binding's name is recovered from the
  sig's own labels (`N.t`, `N`, `N.empty`, …). Manifest members bind to their
  equations — the translucency payoff.
- **local `open e as M in body`** — the p15 open-question answered: a term
  form, **scoped like p14's unpack** (k de Bruijn type vars over the body,
  occurs-check avoidance, NO mint, so alpha-equivalence survives). `M#f`,
  `M.f`, and `M.t`-annotations all resolve in the body.

```
CounterSig = sig { type t, empty: t, incr: t -> t, get: t -> Int }
mk_counter : Bool -> CounterSig            -- two struct branches, two witnesses, ONE sig
:open mk_counter true as Box               -- binds Box.t (fresh Abstract) + Box.empty/incr/get
total : CounterSig -> Int
      = \m: CounterSig. open m as c in c#get (c#incr (c#incr c#empty))
```

Dropped: `Exists`, `Pack`, `Unpack`, p15's unary `Open` (tags retired, not
reused). Kept **alongside**: p12's unbundled machinery — `Opaque{mint,witness}`,
`Seal`, the editing context's open set, `Store.unsealers` — the two abstraction
mechanisms coexist (sigs never unfold, so the open set is orthogonal).

p17's own scope doc: `docs/prototypes/p17-translucent-modules/00-scope.md`.

## Status

Implemented end to end:

1. **`Tnode.Sig`** with the **rank rule**: only opaque components bind; the
   opaque at rank *i* in label-hash sort order is `TVar(i)`, so component order
   carries no information and `Sig` stays order-insensitive like `Record`
   (`Tnode.opaque_ranks` is the single source of truth).
2. **`Node.Struct` / `Ascribe` / `Open` (n-ary) / `Open_local`** — checker
   rules in `src/typecheck.re` (`retarget` moves payloads between telescopes);
   `src/open_module.re` replaces `open_existential.re` (no peeling).
3. **Surface syntax** — `sig { … }`, `struct { … }`, `e :> S`,
   `open e as M in body`; a sig declaration is a **mint site** for its
   component labels (struct members reuse them — ascription matches by label).
4. **Resolver `tctx`** — binder *types* are tracked through resolution so a
   local open knows its scrutinee's sig (side effect: `[| x |]` under a binder
   now infers its element type, which p16 rejected).
5. **Web + bootstrap** — `CounterSig`/`counter.impl` (with a private `raw`
   member — width), `mk_counter`/`Box`/`Box2` (generativity), `CalSig` (ONE sig
   hiding TWO types), `VecSig`/`Vec` (manifest `scalar` stays usable), `total`
   (local open). The "open as module" form previews every binding from the
   sig's labels — nothing to fill in beyond the module name. The namespace
   browser has a **definition-sort filter** (all / terms / types / labels) next
   to the substring filter, and the detail pane's name chips carry an **✕ that
   deletes the name** (`Namespace.unbind`; REPL `:unbind <name>`) — a
   namespace-only edit, the content-addressed definition stays.

And for p18 (the rich-editor protocol, carried into p19 unchanged except for the
vocabulary it is written against):

6. **`src/rich_editor.re`** — `inspect` / `compatible` / `invoke` /
   `provenance` / `absorb_into` / `render` / `step`. Registration is one
   `Attachment` mark; applicability is `equal_ty` on expansion types. p19's one
   change: `view`'s codomain is `Ui[model]`, resolved through the namespace's
   synonym table, so the protocol names its widget vocabulary the same way it
   names its five components — and `~vocab` lets an interface point it at a
   different one.
7. **`src/reify.re`** — value → term, so a post-interaction model can be stored.
   It has no term form for `VClosure`, which *is* the paper's "models must be
   serializable" constraint; we didn't write that rule. p19 deleted its second
   refusal (widgets), because a widget is now a variant whose handler fields are
   closures — the general rule already covered it.
8. **Handlers are arbor closures**, so the GUI's structure **and** its event
   wiring come out of the stored program. `Ui_vocab.decode` names one layer of a
   widget value and `web/widget_view.ml` says what it looks like in a browser — a
   terminal or native interface replaces only the second.
9. **Web** — two distinct clickable badges (`editor` on a provider, `made:<n>`
   on a value it produced), a `src` button and a detail-pane *"open in editor"*
   that pretty-print a definition into the work area for text editing, a
   *"rich editors for this term (N)"* section, an editor-session block above the
   text buffer, a namespace filter that also **searches hashes** and surfaces
   **unnamed** store definitions while filtering, and (p19) a **type synonyms**
   section listing the notation the store cannot keep, plus a banner if any
   bootstrap definition failed to seed.

And for p19:

10. **`src/ui_vocab.re`** — the widget vocabulary as stored definitions:
    `UiF[m, w]`, `Ui[m]`, nine constructors, `Ui.mapList`, and `Ui.map`. Also the
    host-side `decode`, which is a plain reader over ordinary values (no
    evaluator, no checker, no hash) with an `Unknown` case for tags it does not
    know.
11. **`src/demo_editors.ml`** — the six seeded editors, moved out of `web/` so
    the test suite can seed them into a fresh store and check that every provider
    is recognized, every view renders, the table editor's GUI follows its model
    through a click, and every seeded test passes. `seed` returns the failures it
    collected rather than raising; the editor pane shows them.

Everything else — opaque types + seals + minimal sealing, System-F (`∀`),
records, lists, evaluator, REPL, Bonsai web, the `test` aspect — carries over
from p16/p17. **41 substrate tests green**, including one that seeds the whole
browser demo natively (plus the in-browser tour's `Counter.Tests.expected_failure`,
which fails by design to exercise the fail badge).

Substrate core (the `src/` library, `P20_substrate`):

- `src/hash.re` — BLAKE2B content hashes.
- `src/mint.re` — deterministic minted marks (counter-sourced, reproducible).
- `src/tnode.re` — `… | Opaque | TVar | Forall | Abstract | List | Record | Sig(sig_comp) | Str | Variant | Mu`; `opaque_ranks`. No widget type: p18's `Widget` is retired.
- `src/node.re` — `… | Seal | TyLam/TyApp | Struct | Ascribe | Open(n-ary) | Open_local | StrLit | Inject/Case | Fold_mu/Unfold_mu | Fix`; de Bruijn. p18's ten `W*` constructors are retired.
- `src/definition.re` — `Term | Type | Label`; leading-byte disambiguation.
- `src/typecheck.re` — opacity-parameterized checker; sig telescopes (cutoff+k); `retarget`; ascription matching; avoidance.
- `src/open_module.re` — `inspect` (sig shape, fully labeled) + `open_package` (one n-ary Open + labeled projections).
- `src/resolver.re` — names → hashes; rank-rule sig resolution; `mtypes` (locally-manifest type names); `tctx` (binder types).
- `src/rich_editor.re` — the rich-editor protocol (provider recognition, type-directed dispatch, invoke/provenance/absorb).
- `src/ui_vocab.re` — the widget vocabulary as stored definitions, plus its decoder.
- `src/demo_editors.ml` — the seeded editors, as source text (native-testable).
- `src/reify.re` — values back to terms; refuses closures (which is what refuses widgets).
- `src/store.re` / `src/editing_context.re` — unchanged from p16 (kept).

Run the REPL:

```sh
eval $(opam env --switch=. --set-switch)
dune exec ./bin/repl.exe      # :help; try the CounterSig example above
```

Run the web app:

```sh
eval $(opam env --switch=. --set-switch)
scripts/build-web.sh          # builds public/p20.js (~28 MB)
open public/index.html        # no server; state resets on reload
```

Known limits (recorded in the scope doc):

- A witness-less opened `Abstract` can never be unfolded — new operations on an
  already-opened module require edit-struct → re-ascribe → re-open (a fresh,
  incompatible type). The unbundled `Opaque`/`Seal` path remains the
  extension-in-place story.
- A module-producing functor that opens its argument and *returns* a module
  mentioning the freshly-opened type is blocked by avoidance (sound: the
  witness varies at runtime).
- Pretty-printing a local-open body regenerates type-variable names (the sig's
  labels aren't recoverable without typing context).
- ~~**p18: the widget vocabulary is substrate-fixed.**~~ **Lifted in p19** — the
  vocabulary is stored definitions. What remains is a *renderer* that knows a set
  of tag NAMES (`uslider`, `urow`, …), resolved through the namespace exactly as
  the rich-editor protocol resolves `view`. So the boundary moved from "the
  substrate fixes the widget language" to "one host file fixes a primitive drawing
  vocabulary, and everything above it is definitions" — composite widgets, new
  combinators and `Ui.map` itself need no host change; a genuinely new *primitive*
  still does, and draws as a named placeholder until it gets one.
- **p18: no splices and no liveness.** The GUI cannot contain a *client*
  sub-expression (that needs holes), and nothing evaluates live inside it beyond
  the model (that needs an evaluator for incomplete programs).
- **p18: `model` is manifest, not opaque.** `expand : model -> T` mentions the
  hidden type in its *domain*, so avoidance blocks projecting it out of a sealed
  module; and no ordinary term inhabits an opaque type, so a model could not be
  stored. Width subtyping carries the hiding instead.
- **p19: MVU is available, and only `Tab.editor` uses it.** The five `Paint`/`Geom`
  editors stay replace-style. That is the honest state of the experiment: six actions
  cost a variant declaration plus a six-arm `update`, and for three sliders over a
  colour it is not obviously worth it. What MVU buys is not handler tidiness but
  *composability* — see below.
- **p18: a `Seal`'s source does not round-trip.** "Open in editor" pretty-prints
  a definition for text editing, and every ordinary form re-parses to the *same
  hash* — but a `Seal` has no surface syntax, so the work area reports a parse
  error instead. That is the honest signal rather than a silent wrong answer.
  (p19 made this strictly easier: the widget forms that needed special printing
  are gone.)
- **p19: a type keeps no trace of the notation that produced it.** The printer folds
  `Ui[Colour]` back only for expansions the resolver performed this session; a type
  that arrived by instantiating a `forall` prints in full. Writing the notation once
  — which declaring a provider sig does — is enough. (The *synonym* is addressed, so
  the memo cannot go stale; it is only ever incomplete.)
- **p19: a synonym's parameter names are not kept.** They are binder names, dropped
  and regenerated like every other binder name here, so `type Ui[m]` and
  `type Ui[model]` are one definition and `src` shows you the printer's names.
- **p19: no inference, so every constructor use carries its type argument.**
  `Ui.slider [Paint.Color] …`. This is the visible cost of moving the vocabulary
  out of the substrate.
- **p19: the evaluator is not tail-recursive.** The fuel budget (100_000 steps) is
  tuned to land just below the host stack's own limit under js_of_ocaml (~2000
  levels of arbor recursion); raising it only lets the host crash first. A
  CEK-style evaluator would make the budget the only limit.

## Build

```sh
eval $(opam env --switch=. --set-switch)   # shared switch (symlinked to p7's)
dune build && dune runtest
```

`_opam` symlinks to `../p7-web-interface/_opam/_opam`. Tech stack: OCaml ≥ 5.2,
Reason, dune ≥ 3.17, Menhir 3.0, ppx_deriving, digestif (BLAKE2B), alcotest /
qcheck for the substrate; Bonsai / Virtual_dom / Core / js_of_ocaml (v0.17) for
the web layer only. The `src/` substrate library is wrapped (`P19_substrate`);
the REPL and tests `open P20_substrate`.
