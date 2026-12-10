# p18 — Rich editors

Forks **p17** (translucent modules) and turns its module machinery outward:
**user-definable GUIs as stored definitions**. A *rich editor* is an ordinary
module ascribed to a five-component signature, dispatched by the **type it
produces**, so one term may have several editors and be viewed or edited through
any of them.

```
rgbSig = sig { type model = Color,
               init:   model,
               view:   model -> Widget model,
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

Design and scope: `docs/prototypes/p18-rich-editors/00-scope.md` and its
`decisions.md`.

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

And for p18:

6. **`Tnode.Widget(Hash.t)`** — an arity-1 type constructor mirroring `List`;
   `Widget m` is a GUI whose interactions yield a new `m`.
7. **Seven widget constructors behind an `@` sigil** — `@slider`, `@toggle`,
   `@pad`, `@swatch`, `@row`, `@col`, `@wmap` (plus a `div` prim, which
   interpolation needs). The sigil is not decoration: bare `slider`/`swatch`/
   `row`/`col` were keywords first, and they silently stole exactly the
   identifiers a user wants for their own editors and fields (`swatch#view`
   stopped parsing). `@wmap` is Elm's `Html.map`, and it is what makes widget
   composition typecheck at all. `@pad`'s handler is *curried*
   (`Int -> Int -> m`), so one drag gesture yields one model — the smallest case
   where the GUI genuinely beats the text.
8. **`Eval.VWidget`** over a host tree whose event handlers are *arbor closures*
   — so the GUI's structure **and** its event wiring come out of the stored
   program, and `web/widget_view.ml` is the only host-side surface (a terminal or
   native interface would replace just that file).
9. **`src/reify.re`** — value → term, so a post-interaction model can be stored.
   It has no term form for `VClosure`, which *is* the paper's "models must be
   serializable" constraint; we didn't write that rule.
10. **`src/rich_editor.re`** — `inspect` / `compatible` / `invoke` /
    `provenance` / `absorb_into` / `render` / `step`. Registration is one
    `Attachment` mark; applicability is `equal_ty` on expansion types.
11. **Web** — two distinct clickable badges (`editor` on a provider, `made:<n>`
    on a value it produced), a `src` button and a detail-pane *"open in editor"*
    that pretty-print a definition into the work area for text editing, a
    *"rich editors for this term (N)"* section, an editor-session block above the
    text buffer, and a namespace filter that also **searches hashes** and
    surfaces **unnamed** store definitions while filtering. Seeds five editors:
    `Paint.rgb`, `Paint.gray` (same expansion type, different model, lossy
    `absorb`), `Paint.duo` (calls `Paint.rgb#view` twice via `@wmap`),
    `Paint.gradient` (expansion type `List Paint.Color`, an `expand` that
    interpolates, `@toggle`, and a preview strip built by folding the *same*
    stops the expansion produces), and `Geom.pointEditor` (`@pad`). Plus
    `Paint.teal`, a hand-written `Color` made by no editor.

Everything else — opaque types + seals + minimal sealing, System-F (`∀`),
records, lists, evaluator, REPL, Bonsai web, the `test` aspect — carries over
from p16/p17. 29 substrate tests green, 10 of them for rich editors (plus the
in-browser bootstrap tests, one of which — `Counter.Tests.oops` — fails by
design, inherited from p17 to exercise the fail badge).

Substrate core (the `src/` library, `P18_substrate`):

- `src/hash.re` — BLAKE2B content hashes.
- `src/mint.re` — deterministic minted marks (counter-sourced, reproducible).
- `src/tnode.re` — `… | Opaque | TVar | Forall | Abstract | List | Record | Sig(sig_comp) | Widget`; `opaque_ranks`.
- `src/node.re` — `… | Seal | TyLam/TyApp | Struct | Ascribe | Open(n-ary) | Open_local | Wslider/Wtoggle/Wpad/Wswatch/Wrow/Wcol/Wmap`; de Bruijn.
- `src/definition.re` — `Term | Type | Label`; leading-byte disambiguation.
- `src/typecheck.re` — opacity-parameterized checker; sig telescopes (cutoff+k); `retarget`; ascription matching; avoidance.
- `src/open_module.re` — `inspect` (sig shape, fully labeled) + `open_package` (one n-ary Open + labeled projections).
- `src/resolver.re` — names → hashes; rank-rule sig resolution; `mtypes` (locally-manifest type names); `tctx` (binder types).
- `src/rich_editor.re` — the rich-editor protocol (provider recognition, type-directed dispatch, invoke/provenance/absorb).
- `src/reify.re` — values back to terms; refuses closures and widgets.
- `src/store.re` / `src/editing_context.re` — unchanged from p16 (kept).

Run the REPL:

```sh
eval $(opam env --switch=. --set-switch)
dune exec ./bin/repl.exe      # :help; try the CounterSig example above
```

Run the web app:

```sh
eval $(opam env --switch=. --set-switch)
scripts/build-web.sh          # builds public/p18.js (~27 MB)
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
- **p18: the widget vocabulary is substrate-fixed.** The `view` is user-authored
  and in-store, but the constructors are built in, exactly as `Prim(Add)` is — so
  decentralized extensibility holds for editors and not yet for widgets.
- **p18: no splices and no liveness.** The GUI cannot contain a *client*
  sub-expression (that needs holes), and nothing evaluates live inside it beyond
  the model (that needs an evaluator for incomplete programs).
- **p18: `model` is manifest, not opaque.** `expand : model -> T` mentions the
  hidden type in its *domain*, so avoidance blocks projecting it out of a sealed
  module; and no ordinary term inhabits an opaque type, so a model could not be
  stored. Width subtyping carries the hiding instead.
- **p18: every handler rebuilds the whole model** (no `Action`/`update`, no
  record-update syntax). Fine for three fields, not thirty.
- **p18: a `Seal`'s source does not round-trip.** "Open in editor" pretty-prints
  a definition for text editing, and every ordinary form (including all seven
  widget forms) re-parses to the *same hash* — but a `Seal` has no surface
  syntax, so the work area reports a parse error instead. That is the honest
  signal rather than a silent wrong answer.

## Build

```sh
eval $(opam env --switch=. --set-switch)   # shared switch (symlinked to p7's)
dune build && dune runtest
```

`_opam` symlinks to `../p7-web-interface/_opam/_opam`. Tech stack: OCaml ≥ 5.2,
Reason, dune ≥ 3.17, Menhir 3.0, ppx_deriving, digestif (BLAKE2B), alcotest /
qcheck for the substrate; Bonsai / Virtual_dom / Core / js_of_ocaml (v0.17) for
the web layer only. The `src/` substrate library is wrapped (`P18_substrate`);
the REPL and tests `open P18_substrate`.
