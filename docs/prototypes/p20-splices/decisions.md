# p20 — decisions

ADR-lite. Append-only; a reversal gets a new dated entry rather than an edit.

## 2026-08-07 — A splice is a reference, not a quotation

**Decision.** A splice is an ordinary `Node.Ref(h)` sitting in a data position of a
model. No `Quoted T` type, no `quote`/`unquote` forms, no surface syntax, and no arm in
the edited data type. The only substrate addition is `Eval.VRef(h, v)` so that
reification preserves the reference.

**Why.** The alternative was designed first and rejected: a type former `Quoted T` with
cases in all seven `typecheck.re` type traversals, two term forms, surface syntax, and a
model type (`Json.Doc`) that diverges from the expansion type (`Json`) with `resolve`
and `lift` between them. It works, and it buys one thing — splices become *visible to
arbor*, so a view could `case` on them.

References cost none of that because the machinery already existed: `Ref(h)` type-checks
via `type_of_ref` and evaluates to the definition's value, so *embedding* and *using the
value in the expansion* both worked in p19 already. What did not work was surviving an
interaction. Fixing that is one value form.

**Cost, accepted.** A view cannot tell that a subtree is a splice, so nothing in arbor
can mark one — the interface names them from `Store.references`. If a view ever needs to
see its own splices, quotation is the answer and it is written up in open-questions.

## 2026-08-07 — `VRef` is semantically invisible, and `run` forces

**Decision.** Every elimination form calls `Eval.force` on the value it inspects;
`value_eq` strips both sides; printing looks through it; and `Eval.run` forces its result
shallowly. `Reify` is the only reader that sees the wrapper.

**Why.** Two different reasons that both matter.

*Invisible* because a referenced value must behave exactly like the value: a referenced
function applies, a referenced record projects, a referenced variant cases, and none of
them can tell. The design criterion was that **the inherited test suite pass unchanged**,
and it does — all 39 of them — which is the only evidence worth having that the wrapper
changes no result.

*`run` forces* because asking for the value of `Ref h` is asking for the definition's
value. If the wrapper survived that boundary, `reify ∘ eval` would map `Ref h` to
`Ref h` — a fixpoint that stores a pointer instead of content, and `fresh_model` would
make an editor's first model an alias for its own `init` projection. Forcing is shallow,
so references *nested inside* composites survive, which is exactly where splices are.

**Cost, stated.** The `force` checklist is the fragile part of the whole prototype: a
missed elimination site is a silent `Stuck`, not a type error. There is one test per
site. A successor adding an eliminator must add one.

**Also rejected.** Forcing inside `apply_top` as well. A handler's result is a *new*
value whose top may legitimately be a reference (a "replace this subtree with that
definition" handler), and forcing there would inline it.

## 2026-08-07 — Extending a vocabulary is an explicit injection

**Decision.** The splice picker lives in `Json.UiF` = `UiF` + `upick`, with
`Json.Ui[m] = mu w. Json.UiF[m, w]`, and `Json.Ui.lift : forall m. Ui[m] -> Json.Ui[m]`
injects the base vocabulary into the wider one. `Rich_editor` gains
`inspect_any(~vocabs, …)`, trying each vocabulary in turn; `web/ops.ml` declares the list
the browser can draw (`["Json.Ui"; "Ui"]`).

**Why.** p19 claimed a vocabulary extension was a legitimate thing to write; this is the
first one that had to be written, because a picker's handler must receive a definition's
*value* and no arm of `UiF` does that. Variants have no width subtyping, so `Json.Ui[m]`
is a genuinely different type and `Ui.slider` cannot produce one.

`lift` is what makes that affordable: three definitions (`row`, `col`, `pick`) plus one
injection, instead of re-defining eleven constructors. The injection is hand-written
where a language with row polymorphism or variant subtyping would need nothing — that is
the honest cost of a closed variant, and it is small.

**What does not lift.** `Json.Ui.map` had to be written out for ten arms. A *map* is not
expressible in terms of the narrower vocabulary's map, because its recursive positions
have the wider type. So extending a vocabulary costs one injection plus one map, and the
map grows with the vocabulary.

**Note on the decoder.** `Ui_vocab.decode` gained the `upick` case even though the base
vocabulary has no such arm: the host's decoder is a **union** over the vocabularies an
interface can draw, not one decoder per vocabulary. A vocabulary that omits a tag simply
never produces it.

## 2026-08-07 — The host mints splices, and does not type-check them

**Decision.** The picker resolves a name through the namespace, evaluates the
definition, re-attaches `Eval.VRef` by hand, and applies the widget's handler to the
result. It performs **no type check**.

**Why mint host-side.** Turning a name into a value is a namespace operation, and the
namespace is the interface's — putting it in the evaluator would mean names in programs,
which is the thing content addressing exists to avoid. So the picker is the one widget
whose argument the interface supplies, and re-attaching `VRef` is the interface stating
the one fact only it has: this value came from that definition.

**Why no type check.** The interface does not know what type the splice position
expects, and does not need to: the handler builds an action, `Rich_editor.interact`
ingests it, and `Store.ingest_term` type-checks the term — so a mis-typed pick fails
there and surfaces as a feedback error. There is a test. This is the same division as
everywhere else in the prototype: **the substrate is the gate, the interface is the
gesture.**

## 2026-08-07 — A scalar expression box is an interface affordance, not a vocabulary arm

**Decision.** Every scalar widget the host renders (`Slider`, `Field`) gets a second,
dashed input in which the user may type an **object-language expression** — `32 + 15`
where the slider would otherwise be dragged to `47`. `web/widget_view.ml` parses it,
resolves it, ingests it as a definition, evaluates it, and applies **the widget's own
handler** to `VRef(h, value)`. The box's contents are read back from the model by
`Ui_vocab.origin`, which recovers the payload's definition and pretty-prints it.

It is *not* a new arm in `UiF`, and no editor was changed to enable it.

**Why nothing else was needed.** A constructor like `Json.aNum` places the number it is
handed without eliminating it, so nothing calls `force` and the tagged value reaches the
document intact. An `Int` position in an action is therefore a splice position already —
the feature was latent in `VRef` and what was missing was somewhere to type. Adding a
`uexpr` arm instead would have made an editor *opt in* to something it cannot opt out of.

**Why the host, again.** Same division as the picker (see above): parsing and resolving are
namespace operations, so only the interface can do them, and it performs **no type check** —
`Rich_editor.interact` ingests the action term and the store refuses a mismatch. Verified:
typing an expression of the wrong type reports `expression:` / `interaction:` feedback
rather than producing a wrong document.

**Cost, accepted.** The box is attached by the *renderer*, so a view can neither place it
nor suppress it, and the renderer infers the expected type from the widget's arm rather
than from anything the editor says. That is the same trade as the decoder being a union
over vocabularies: the interface knows tag *names* and acts on them. If an editor ever
needs to control it, that is the `uexpr` arm — open-questions.

**Subsumes the picker for scalars.** `Json.total` typed into an expression box is the same
splice the picker makes, arrived at by a route that needs no vocabulary extension. The
picker still earns its place for *composite* positions (splicing a whole subtree), which is
where no scalar widget exists to carry the value.
