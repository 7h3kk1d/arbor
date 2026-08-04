# p18 — Rich editors: scope

**Thesis.** Make GUIs **user-definable, stored definitions**. A *rich editor*
is an ordinary p17 module ascribed to a five-component signature; the browser
dispatches on its **expansion type**, so a term may have several compatible
editors and can be viewed or edited through any of them. Committing an edit
ingests `App(Ref(expand), Ref(model))` — a term whose own structure is its
provenance record.

Answers `design/open-questions.md` §Interfaces *"Projectional output"* and
*"Projectional editing"*, including the latter's protocol question: **the widget
emits a term that goes through normal ingest**, and its hash is bound in the
namespace. Sources `design/13-rich-editors.md`; prior art is Omar et al.,
*Filling Typed Holes with Live GUIs* (PLDI 2021).

Forks `p17-translucent-modules`. Code: `prototypes/p18-rich-editors/`.

## The pivot that keeps this small

Livelits fill **holes**; rich editors produce **definitions you bind**. That one
change removes the entire cost of rejoining the p8/p9 hole line with the p12–p17
module line: no `Hole` node, no error-recovering parser, no per-hole identity, no
analysis-mode checker, no port of p9's aspect store. p17 forks unmodified.

The price is that p18 delivers no **splices** (a client sub-expression *inside*
the GUI) — see Limits.

## Substrate deltas

Nothing removed. Added:

- **`Tnode.Widget(Hash.t)`** (tag 0x1c) — an arity-1 type constructor mirroring
  `List`. `Widget(m)` is a GUI whose interactions yield a new `m`. Cases added to
  all six total type traversals in `typecheck.re` (`normalize_type`, `shift_ty`,
  `subst_ty`, `occurs_tvar`, `retarget`, `equal_ty`) plus `surface_ty`,
  `resolve_ty`, and `Pretty.ty_to_string`.
- **Seven term constructors** — `Wslider(cur, on_change)` (0x1b),
  `Wswatch(m, r, g, b)` (0x1c), `Wrow(ws)` (0x1d), `Wcol(ws)` (0x1e),
  `Wmap(f, w)` (0x1f), `Wtoggle(cur, on_change)` (0x20), and
  `Wpad(x, y, on_change)` (0x21) — a 2D drag surface whose **curried** handler
  `Int -> Int -> m` sets both coordinates from one gesture, which a pair of
  sliders cannot.
- **`Node.Div`** (prim tag 0x05) — integer division, added because interpolation
  (the gradient editor's `expand`) is inexpressible without it. Division by zero
  is `Stuck`.
- **`Eval.value` gains `VWidget`** over a host tree
  `WSlider(int, value) | WToggle(bool, value) | WPad(int, int, value) | WSwatch | WRow | WCol`,
  whose handlers are arbor closures. `Wmap` needs a second composition for the
  pad's curried handler (`\x. \y. f (h x y)`).
- **`src/reify.re`** — `of_value : ~st -> value -> result(Node.t, string)`.
- **`src/rich_editor.re`** — the protocol: `inspect`, `all`, `compatible`,
  `invoke`, `provenance`, `absorb_into`, `fresh_model`, `render`, `step`.
- Interface: `web/widget_view.ml` (the only host-side surface), a
  *"rich editors for this term (N)"* section in the detail pane, and an
  editor-session block in the editor pane. Plus:
  - **Two distinct badges.** `editor` on a provider (click = open it on a new
    value); `made:<n>` on a value that provider produced (click = reopen it with
    its exact model, via provenance). These were one badge at first, which made
    an editor and its own output indistinguishable in the tree.
  - **`src` / "open in editor".** Pretty-prints a definition into the work area
    and prefills its name, so the text route into editing an existing definition
    exists alongside the GUI route. Types load into the type section instead.
  - **Filter by hash, and unnamed definitions.** The namespace filter also
    matches hash substrings (a leading `#` is stripped), and while filtering, a
    separate *unnamed* section lists store definitions with no namespace binding
    — capped at 60 with the count of what was dropped. Not shown unfiltered: the
    store holds ~140 of them and they would swamp the tree.
- `Eval.to_string` gains an optional `~label_name` callback so record values
  render as `{ r = 1, g = 2 }` rather than positionally (a p17 gap).

## The protocol

```
sig { type model = M,
      init:   model,
      view:   model -> Widget model,
      expand: model -> T,
      absorb: T -> model }
```

`T` is the **expansion type**. Registration is `Attachment.mark ~aspect:"rich-editor"`
— the whole registry. Applicability is `Typecheck.equal_ty` on expansion types,
computed over the marked set on every render (no index; the same shape as
`Ops.test_status`).

Two ways to open an editor on an existing term:

- **Provenance** — the term is structurally `App(Ref(expand), Ref(model))` for
  this provider, so the model is recovered *exactly*. Free, since that is the
  committed form.
- **Absorb** — evaluate the term, reify the value, apply `absorb`. Required for
  editing a term the editor did not create, and for switching between two
  compatible editors.

## Findings

**Quotation is free in a content-addressed store.** Hazel's expansion needs an
`Exp` datatype, quasiquotation, a decoding judgment, and a validation premise. In
arbor `expand` is a stored function, an invocation is `App`, and
`Store.ingest_term`'s existing type gate *is* expansion validation. Four pieces
of the paper's machinery have no counterpart here because they were solving the
absence of a store.

**Persistence needs no new node.** Because the invocation *is* an application
term, "which editor made this, from what state" is a pattern-match. Reopening
returns the byte-identical model. The p8 bare-hole decision therefore needs no
revisiting for this use.

**Type-directed dispatch generalizes the paper's by-name invocation, and forces
bidirectionality.** Plurality has no provenance to lean on when switching
editors, so `absorb` must exist from the start — the paper's §7 future work,
arriving first instead of last.

**Opacity and serializability pull against each other.** An opaque `model` fails
twice: `expand : model -> T` mentions the hidden type in its *domain*, so
`Project_field` correctly refuses to project it out of the sealed module; and a
model must be an ordinary term to be referenced by the invocation, but no
ordinary term has an opaque type (you would need a `Seal` per model — p12's
unbundled path). p18 keeps serializability, makes `model` **manifest**, and
retains width subtyping for the hiding that clients actually use.

**The serializability constraint states itself.** The paper *specifies* that a
model type must exclude functions. Here it falls out: `Reify.of_value` has no
term form for `VClosure`, because a closure's captured environment is a list of
values with no de Bruijn context to place them in. We did not write the rule.

**`Wmap` is what makes composition typed.** Without it, `view : Model -> Widget(Model)`
could only contain widgets over its own model, and embedding another editor's GUI
would be untypeable. It is exactly Elm's `Html.map`, and handler composition is
its whole implementation (`compose_handler` builds `\x. f (h x)` as a closure).

**Dropping `Action`/`update` costs one thing and buys another.** p17 has no sum
types, so an `Action` type would have to be encoded. Making handlers return the
new model directly collapses MVU to model-plus-updaters and needs no new
machinery — at the cost that every handler rebuilds the whole model
(`\n: Int. { r = n, g = m#g, b = m#b }`), which will not scale to a large model
without record update syntax.

**The pretty-printer is a round-trip obligation, not just a renderer.** Adding
"open in editor" turned `Pretty.term` into a load-bearing component: its output
has to re-parse, resolve, and re-typecheck. Two defects surfaced immediately.
Widget forms printed without their `@` sigils and `@swatch` dropped its type
annotation, so its output was unparseable. And `ty_to_string` short-circuited on
*any* namespace name bound to a hash, so `Int` rendered as `Vec.scalar` (p17's
translucency alias) in unrelated definitions — `Namespace.name_of` picks
arbitrarily among aliases, so this was both confusing and unstable. Primitives
now keep their canonical syntax. With those fixed, all seven widget forms and
every seeded definition probed round-trip to the **same hash**, which is a
stronger property than merely re-parsing.

**Derived-data caches need to know which store they describe.** Memoizing
`Rich_editor.inspect` by hash alone was wrong, and the test suite caught it
within a minute: content addressing means the same definition has the same hash
in *every* store, so a cache populated against one store answered for another
whose projection terms did not exist there. The key is `(store id, hash)`. This
generalizes — the hash identifies the definition, not the world it lives in, so
any cache of *derived* data in a content-addressed system has this hazard.

**Interface cost is easy to make quadratic.** Type-directed dispatch asks a
question per *row* ("is this a provider? was it made by one?") whose answer is
computed from a *set* (all providers). Recomputing the set per row made a render
~640 inspections deep, each type-checking five projections: 125 ms natively,
~1.3 s per keystroke under js_of_ocaml. Hoisting the set and memoizing `inspect`
brought that to 0.1 ms / 6.5 ms. Worth remembering that plural dispatch is
cheap to *specify* and easy to make expensive to *render*.

**Flex direction is load-bearing for the widget CSS.** A swatch sits in a `@col`
most of the time, where the flex main axis is the *height*, so `flex: 1` (basis
0) collapsed the colour patch to its borders — the GUI rendered with sliders and
no colour. Row-sharing behaviour has to be scoped (`.w-row > .w-swatch`) rather
than set on the widget itself.

**Keywords are a namespace hazard.** Widget constructors were first lexed as bare
`slider`/`swatch`/`row`/`col`, which silently stole exactly the identifiers a user
wants for their own editors and fields — `swatch#view` stopped parsing. They now
sit behind an `@` sigil (`@slider`, `@row`, …). Any future vocabulary added to the
surface language has this problem.

## Limits / open questions

- **The widget vocabulary is substrate-fixed.** The `view` is user-authored and
  in-store, but the *constructors* are built in, exactly as `Prim(Add)` is. So
  decentralized extensibility is real for editors and not yet for widgets. A true
  in-store algebra needs either sum + recursive types (for a widget tree as
  ordinary data) or a host-constructible `Ops` record (for the final,
  Böhm–Berarducci encoding `forall r. Ops(r) -> r`); the host cannot synthesize
  arbor closures, which is what blocked the latter here.
- **No splices.** The paper's compositionality in its full sense — a *client*
  sub-expression inside the GUI — is absent. p18 composes editors with editors.
  Needs holes plus per-hole identity.
- **No liveness.** No `eval_splice`, no hole closures, no `Val | Indet`. Needs a
  Hazelnut-Live evaluator; nothing in arbor has an environment-carrying value.
- **No parameterization.** `view`/`expand` can take extra arguments; the
  invocation form does not supply them.
- **No round-trip law on `absorb`/`expand`,** deliberately (a lossy editor is
  legitimate — the seeded `gray` keeps one channel). Open: should the interface
  warn before a lossy editor switch, and can lossiness be detected rather than
  declared?
- **Editor versioning** — the unanswered half of *Projectional output*. A
  provider is a hash; rebinding its name points at a new one; terms made by the
  old provider still carry its hash in their structure, so nothing dangles. Is
  that the whole answer, or does a term want to follow its editor forward?
- **Lists in models are half-supported.** `Reify.of_value` can rebuild a
  non-empty list (pinning `Nil`'s element type from the head, as the `[| … |]`
  desugaring does) but not an empty one — `VNil` has erased its element type.
- **`Widget` in a signature is not prevented.** Nothing stops a non-editor module
  from having a `Widget`-typed member; `inspect` simply won't recognize it. Fine
  here, but it means "is a rich editor" is a mark plus a shape check, not a
  property of the type system.
- **Does expansion unify with translation?** Both are "a definition in, a
  definition out." Translation is per-pair, hand-written, eagerly transitive, and
  interface-selected; expansion is per-provider and user-authored. Whether they
  are the same machinery is open.

## Verification

`dune build && dune runtest` — 29 tests, 10 in the `rich-editors` group covering
widget typing and `wmap` handler composition, reify's round-trip and its two
refusals, provider shape recognition and rejection, plural dispatch, invoke +
provenance, absorb across a foreign term and an editor switch, and widget
composition driving an embedded slider into the correct half of the outer model,
`@toggle`/`@pad`/`Div` (including division by zero as `Stuck` and a non-`Bool`
toggle rejected), `@wmap` over a pad's *curried* handler, and a source
round-trip check that every widget form re-parses to the same hash.

`scripts/build-web.sh`, then `public/index.html`. Seeds **five** providers, each
earning its place:

| Provider | What it is for |
| --- | --- |
| `Paint.rgb` | three sliders + a live patch over a `{ r, g, b }` model |
| `Paint.gray` | a *different* model (one channel) at the **same** expansion type, so a `Color` term offers two editors and can switch; its `absorb` is deliberately lossy |
| `Paint.duo` | its `view` **calls** `Paint.rgb#view` twice, lifted by `@wmap` |
| `Paint.gradient` | a different **expansion type** (`List Paint.Color`); an `expand` that *computes* (interpolating via `Paint.mix`) rather than returning its model; a `Bool` in the model driving `@toggle`; and a preview strip built by `fold`ing the *same* `Paint.stops` the expansion uses, so the preview cannot disagree with the committed term. Its `absorb` recovers both endpoints (first via fold-returns-head, last via a `(found, value)` pair accumulator), so unlike `gray` it round-trips faithfully |
| `Geom.pointEditor` | a 2D drag surface (`@pad`) alongside two sliders over the same model |

`Paint.teal` is a hand-written `Color` made by no editor, so selecting it offers
both `Color` editors via the absorb path. One seeded test,
`Counter.Tests.expected_failure`, fails **by design** — inherited from p17 to
demonstrate the red badge and the tally's has-fail state.
