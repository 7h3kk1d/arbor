# p19 — Data, recursion, and a widget vocabulary in the store

Forks **p18** (rich editors) and gives the language the data and recursion it was
missing, then spends them on the two things p18 could not do: a **table editor**
whose GUI follows a variable-length model, and a **widget vocabulary that lives in
the store** rather than in the substrate.

```
type UiF[m, w] = variant { uslider: { at: Int, on: Int -> m }, urow: List w, … }
type Ui[m]     = mu w. UiF[m, w]
Ui.slider : forall m. Int -> (Int -> m) -> Ui[m]
Ui.map    : forall a. forall b. (a -> b) -> Ui[a] -> Ui[b]     -- Elm's Html.map
```

Those four lines used to be a `Tnode.Widget`, ten `Node.t` constructors, ten
checker rules, ten evaluator rules, ten parser productions and ten printer cases.
They are now `src/ui_vocab.re`: two declarations and eleven ordinary definitions,
seeded like any other library. **`Ui.map` is the one that matters** — it is
polymorphic *and* structural, so in p18 it could only be a primitive; here it is
fifteen lines of `fix` + `unfold` + `case` + `fold`, which is to say the widget
interpreter's one interesting job now lives in the store.

What made it possible was smaller than expected and different in kind. Not
higher-kinded quantification (`forall m. mu w. …` was already accepted) but the
ability to *name* a parameterized type — to write `Ui[m]`. Expansion happens at
resolution, so `Ui[Colour]` and its expansion are literally the same type and
nothing acquires kind `* -> *`; there is no kind judgment and no type-level beta.
The abbreviation itself is a definition with a hash, which is what gives it aliases,
renames, and a notation memo that cannot go stale.

What is left in the host is one **decoder** (`Ui_vocab.decode`) and one
**renderer** (`web/widget_view.ml`, ~200 lines of "what a slider looks like"). A
tag the renderer has never heard of draws as a named placeholder — so extending
the vocabulary in the store is a coherent act: the definition type-checks,
evaluates, and maps through `Ui.map` before any interface has heard of it.

## p19's additions

- **`Str`** — a primitive type, because a GUI cannot render a caption without it.
- **Variants** (`variant { ctext: Str, cnum: Int }`, `inject`, `case`) whose
  constructor tags are **labels** — the same minted sort records use, cashing in
  design/11's "one label sort for field names, variant tags, constructor names".
  So `Variant` is `Record` with a different elimination rule.
- **`Mu` + `fold`/`unfold`**, isorecursive rather than equirecursive because
  content addressing chooses that for us: an equirecursive type is a cyclic graph,
  and you cannot hash a cycle without a fixpoint or compare two without a
  bisimulation. `Mu(body)` is acyclic and `equal_ty` stays a structural walk.
- **`Fix`** for term recursion, plus an evaluator **fuel budget** with three
  outcomes (stuck / out of fuel / host stack too deep) — mandatory once recursion
  exists, since the interface evaluates on every keystroke.
- **`{ e with x = v }`** record update, pure sugar resolved into a `Let` plus a
  full literal, so it is hash-identical to writing the literal by hand.
- **`{}` — unit as the empty record.** Two parser productions, no node and no rule: a
  record's fields are labels, so a record with none has exactly one value. The name
  `Unit` is an ordinary binding for it.
- **Optional MVU.** A provider may declare `type action = A` and
  `update: action -> model -> model`, with `view: model -> Ui[action]`. Without them
  it means what it did before — the same protocol with `action = model` and
  `update = \a. \m. a`.
- **Parameterized type synonyms** (`type Ui[m] = …`, REPL `:type Ui[m] = …`, or a
  bracketed name in the web type form) — a fourth **definition sort**, holding an
  arity plus a body whose free type variables are its parameters. It has a hash, so
  it binds like anything else: two identical declarations are ONE definition with
  two names, renaming is rebinding, and expansion is `Typecheck.retarget` — the
  parallel telescope substitution ascription and open already used. Hashing the
  *abbreviation* needs none of the F-omega machinery hashing the type *function*
  would; nothing acquires kind `* -> *`, and a synonym is still not a type (bare
  use is an error that tells you to supply arguments).

### The table editor

The case p18 could not express: `expand` could not loop, so `Paint.gradient` has
exactly five stops. A table needs *variable length*.

```
Tab.Cell  = variant { ctext: Str, cnum: Int }        -- a heterogeneous cell
Tab.Model = { rows: List Tab.Cell }                 -- expansion type: List Tab.Cell
```

It uses essentially all of p19 at once: a variant eliminated by `case` to decide
which WIDGET a cell gets (text → a field, number → a slider), `Str` for cell
contents, `{ m with rows = … }` per-field update, and `fix` for **generation** —
`Tab.blank n` builds n rows, which `fold` cannot do. Two details worth reading:
lists have only `fold` and no destructuring, so indexed rebuild folds into a
**function of the index** and applies it to 0 (`Tab.setAt`, `Tab.removeAt`); and
`Tab.app` is one System-F append used at both `List Tab.Cell` and
`List Ui[Tab.Model]`, which is System-F earning its keep rather than decorating a
demo.

### MVU, and where the fold has to happen

`Tab.editor` takes an `update` rather than replacing the model from each handler:

```
Tab.Action = variant { setText: { at: Int, text: Str }, setNum: { at: Int, num: Int },
                       removeRow: Int, addText: {}, addNum: {}, reset: {} }
Tab.update : Tab.Action -> Tab.Model -> Tab.Model
view       : model -> Ui[action]
```

The vocabulary needed no change, because `Ui[m]` is parametric in what handlers
*return*: `Ui[Action]` was already well-typed, and `Ui.map` is Elm's `Html.map`, which
maps messages. The MVU shape was latent in it all along.

The reason to bother turned out not to be the advertised one. A replace-style handler
closes over the model as of its render, so it is a *constant function* of the current
model and two interactions against one rendered widget cannot compose. Actions remove
that from the handler — but folding an action inside the DOM handler puts it back one
level up, because the widget tree also closed over the model when it rendered: three
`+ num` clicks in one tick added **one** row. Storing the action and folding it in the
interface's own state step makes three clicks add three rows.

**The substrate supplies `update`; the interface owns the fold.** Hence
`Rich_editor.interact` (apply a handler, store what came out) and
`Rich_editor.fold_action` (fold one stored action into a model) as separate steps,
with `step` composing them for callers that already hold the current model.

Visible side effect in the ported editor: `Tab.cellView`, `Tab.rowView` and
`Tab.controls` stopped taking the model — `Tab.controls` is a *constant* now — because
a view that emits actions needs only the data it draws.

### The JSON tree editor

The sixth editor, and the first with a **recursive model**. A tree has to address a node
by a *path*, and the way to get one without inventing path machinery is to make the
action type recursive too:

```
Json     = mu j. Json.NodeF[j]     -- null | bool | num | str | array | object
Json.Act = mu a. Json.ActF[a]      -- …, into: { at: Int, sub: a }
```

A parent's view maps each child's actions through `Json.aInto k`, and `Ui.map` composes
those wraps as the tree nests — so a text field three levels down emits
`into{2, into{0, setStr "x"}}` without any node knowing where it sits. Everything
recurses at once: the model (`mu`), the action type (`mu`), the view (`fix`) and the
update (`fix`).

It also found two places where the substrate had thrown away information that `Reify`
needs, both fixed by carrying the type in the value (as `VInject` already did): a folded
document was indistinguishable from its unrolling, and an empty object could not be
stored because `Nil` needs an element type. **Reification is part of the semantics
here**, so "what does the evaluator erase?" has consequences beyond speed.

### What the migration cost

Every constructor use now carries an explicit type argument —
`Ui.slider [Paint.Color] m#r h` where p18 wrote `@slider m#r h` — because arbor
has no inference. And notation is only half-recoverable: a *type* keeps no trace of
the synonym that produced it, so the printer folds `Ui[Colour]` back from a
session-local memo of expansions the resolver performed (`Namespace.expansions`),
and a type that arrived by instantiating a `forall` prints in full until the
notation is written once. The *abbreviation* is addressed, though, so the memo keys
by its hash and cannot go stale, and what content addressing forgets here is what it
forgets everywhere: the names — of the synonym and of its parameters, so
`type Ui[m]` and `type Ui[model]` are the same definition.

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
from p16/p17. **37 substrate tests green**, including one that seeds the whole
browser demo natively (plus the in-browser tour's `Counter.Tests.expected_failure`,
which fails by design to exercise the fail badge).

Substrate core (the `src/` library, `P19_substrate`):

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
scripts/build-web.sh          # builds public/p19.js (~28 MB)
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
the REPL and tests `open P19_substrate`.
