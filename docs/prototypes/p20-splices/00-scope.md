# p20 — Splices as references: scope

**Thesis.** p18 filed splices as needing holes: *"a client sub-expression inside the
GUI… needs holes back in the type-abstraction line, plus splice references and per-hole
identity."* That is Hazel's requirement, and it does not transfer. In Hazel a splice
needs a hole because the expansion is **a term with a gap** that client code fills. A
content-addressed enclosing term needs no gap — it can **reference** another definition.

So p20 asks one question: *is a splice just a reference?* The answer is yes, and the
substrate delta is one value form. `Ref(h)` in a model term already type-checked and
already evaluated to the definition's value, so a document embedding another definition
was expressible in p19 — what was missing is that the reference **survived** an
interaction. Evaluation erased it, so `Reify` inlined the value and the link died.

Forks `p19-data-and-recursion`. Code: `prototypes/p20-splices/`.

## Substrate delta

One value form, and one boundary rule.

- **`Eval.VRef(Hash.t, value)`** — which definition this value came from. Wrapped at
  the `Node.Ref` case only (*not* in `eval_ref`, which `Seal` also uses: a seal is
  transparent and has no business claiming its impl's provenance).
- **`Eval.force`** strips it, and every *elimination* calls it: `App` (the function),
  `Fst`, `Snd`, `If`, `Fold`, `Case`, `Project_field`, `Unfold_mu`, `int_bin`,
  `Concat`, `apply`. `value_eq` strips both sides; printing looks through it.
- **`Reify.of_value(VRef(h, _)) = Ref(h)`** — the one place that does not strip. This
  is the whole feature.
- **`Eval.run` forces its result**, shallowly. Asking for the value of `Ref h` is
  asking for the definition's value, and if the wrapper survived there, `reify ∘ eval`
  would turn `Ref h` back into `Ref h` — a fixpoint that hides the content. Forcing is
  shallow, so every reference *nested inside* a composite survives, which is exactly
  where a splice lives.
- **`Store.references`** — the definitions a stored term mentions, derived by scanning
  (like `unsealers`). The interface's route to naming splices.

Nothing else: no new type, no `Quoted`, no `quote`/`unquote`, no syntax, no parser
change, no checker rule, and no arm in any editor's data type. `expand` is still the
identity and knows nothing about splices.

## Findings

**1. A splice is a reference, and that is the whole of it.** The document embeds
`Json.total` by name; the expansion takes its value because that is what evaluating a
reference does; the dependency is static (the model's bytes hold the hash), so
reachability, `Store.references` and the browser all see it. What p20 added is only
that the reference is not lost the first time the user touches something.

**2. The third instance of a rule that should now be stated as one.** `VInject` carries
its variant type, p19's `VFold` its `Mu` and `VNil` its element type, and p20's `VRef`
its definition. Three of these were discovered by an editor failing to store a model.
The rule: **in a content-addressed substrate, reification is part of the semantics**, so
a value must retain whatever its term form cannot reconstruct. `VRef` is the first to
carry a *definition* rather than a type.

**3. `VRef` is invisible, and the evidence is that nothing changed.** All 39 inherited
tests pass untouched. That is not a happy accident — it is the design criterion, and it
is why `force` sits at every elimination and `run` forces its result. The only visible
consequences are the two the feature is for (reify keeps the reference; `Store.references`
can see it).

**4. Liveness came free, and the prerequisite was misattributed.** `design/13` says
liveness needs `eval_splice`, hole closures and `Val | Indet` — a Hazelnut-Live
evaluator. That is true of *incomplete* programs. A splice-by-reference is closed and
complete, so showing its value live is ordinary evaluation: the JSON editor renders the
spliced number and string with zero new machinery. **The liveness prerequisite belonged
to holes, not to splices.**

**5. The serializability rule is narrower than p18 stated.** `Reify` refuses `VClosure`,
and p18 read that as "models must be serializable". With `VRef` a model may hold a
**function by reference** — what it may not hold is an *anonymous* closure. There is a
test. This is the door to a spliced *formula* (a function the document applies), which
is what a spreadsheet would need.

**6. Editing through a splice detaches it**, with no code to make that happen: a
rewritten subtree is a fresh value, so it has no provenance, while its siblings keep
theirs. The right semantics, arrived at by construction rather than by decision.

**7. Cycles are unrepresentable.** A document cannot splice itself, because its hash
cannot be known before it exists. Content addressing rules out the failure mode that
would otherwise need an occurs check.

**8. Extending a closed variant costs an explicit injection.** The splice picker needs a
widget arm the base vocabulary lacks, so `Json.UiF` is `UiF` plus `upick`. Variants have
no width subtyping, so `Json.Ui[m]` is a *different type* and none of `Ui.*` produces
one. Rather than duplicate eleven constructors, `Json.Ui.lift : forall m. Ui[m] ->
Json.Ui[m]` injects — an explicit coercion where a subtyping language would have had
nothing to write. Three definitions instead of eleven, but note what does **not** come
along: `Json.Ui.map` had to be rewritten for ten arms. A map is not liftable.

**9. Only the host can mint a splice.** Resolving a name is a namespace operation and
the namespace is the interface's, so the picker is the one widget whose argument the
interface supplies: it resolves the name, evaluates the definition, and re-attaches
`VRef` — the one thing it knows and arbor cannot. And it needs **no host-side type
check**: the action term is type-checked when `Rich_editor.interact` ingests it, so a
mis-typed pick lands as a feedback error rather than a wrong document. The interface
therefore does not need to know what type the splice position expects.

**10. A splice is invisible to arbor.** A view cannot mark one, because the document
holds hashes and there is no reflection on provenance. So the *interface* names them,
from `Store.references`. That is the p19 notation finding one level up: a **reference**
has no name in the bytes either, and the namespace is where names live.

**11. Every position a widget fills without inspecting is already a splice position.**
The plan aimed at splicing whole *documents*, and the finer gesture — give one number by
typing `32 + 15` instead of dragging a slider to 47 — turned out to need **nothing at
all**: no vocabulary arm, no editor change, no substrate change beyond `VRef`. The reason
is visible in the constructor:

```
Json.aNum = \n: Int. fold [Json.Act] (inject [Json.ActF[Json.Act]] setNum n)
```

It *places* the `Int` it is handed. Nothing eliminates it, so nothing calls `force`, so a
value tagged with its origin rides through the handler, through the action term, through
`Json.update`, into the document, and `Reify` writes it back as `Ref(h)`. The editor's
author did not opt in and could not have prevented it. What was actually missing was
**somewhere to type an expression**, which is an interface affordance (`web/widget_view.ml`:
parse → resolve → ingest → eval → hand the widget's own handler a `VRef`-tagged value).

So an `Int`-valued widget is a splice point for any `Int` expression, and the two things
the substrate had to be right about are the two `VRef` already got right: it is
*transparent to elimination* and *opaque to reification*.

**12. Provenance is unreadable by a program and readable by a decoder** — which is what
makes finding 10 survivable in practice. A *view* cannot see that a payload came from a
definition (finding 10 stands: there is no reflection). But the **host decoder** reads the
value before any elimination happens, so `Ui_vocab.origin` can look at a widget's payload
field *unforced* and recover the hash. The interface then shows `Pretty.term` of that
definition in the box. So the source text of a spliced scalar comes back after a
re-render, after a commit, and after reopening from the `made:` badge — while the
*language* still cannot case on it. The split is exact: **provenance is metadata for the
editing layer, not data for the program.**

## Limits

- **Rebinding drift.** The model holds a hash, so editing the spliced definition under
  the same name leaves the document on the old one. This is p11's pin/follow question
  arriving in a new place; recorded, not solved.
- **The picker cannot show what is already there** (`at` is blank), for finding 10's
  reason. The session block and detail pane name a document's splices instead. Note the
  *expression box* does not have this limitation, because the host decoder can read the
  payload's provenance (finding 12) — a gap worth closing by giving the picker the same
  treatment.
- **The expression box is not part of any view.** It is attached by the renderer to every
  scalar widget, so an editor cannot place it, suppress it, or say what type it expects
  (the renderer knows only that a slider carries an `Int` and a field a `Str`). See
  open-questions.
- **Open splices are not attempted.** A splice mentioning the client's variables is a
  different thing; see open-questions for why it may still not need holes.
- **The `force` discipline is a standing hazard.** A missed elimination site is a silent
  `Stuck`. There is one test per site; a new eliminator must add one.
**Verified in the browser** (headless Chrome over CDP, driving real DOM events): the app
boots and seeds with no failures; opening `Json.editor` on `Json.spliced` renders the
tree; the picker splices `Json.total` and the `splices:` line grows; a mis-typed pick
(`Json.num`) reports `interaction: type mismatch`, confirming that the substrate is the
gate; the expression box turns `32 + 15` into a `jnum 47` whose source survives a sibling
edit, a commit, and a reopen from the `made:` badge; and dragging a slider detaches the
expression on that node only.

## What p19 still holds

Everything in `docs/prototypes/p19-data-and-recursion/00-scope.md`: variants, `Mu`,
`Fix`, `Str`, `{}` as unit, parameterized type synonyms as a definition sort, the widget
vocabulary as stored definitions, optional MVU, and the JSON tree editor's recursive
action type. p20 changes none of it.
