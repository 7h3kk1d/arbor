# Rich editors — user-definable GUIs as definitions

**Status:** Draft synthesis, sourced from one prototype (p18). Findings, not commitments.

## The problem, in arbor's terms

Two entries in `open-questions.md` §Interfaces have been sitting next to each other, unowned, describing two halves of one thing:

> **Projectional output.** Some way of assigning special views for specific types that render in the browser instead of plain text. Examples: color swatches for a color type, charts for numeric arrays, images, SVG. Where does a viewer registration live — substrate aspect, interface-layer config, or namespace? How are viewers versioned? What is the fallback when no viewer is registered?

> **Projectional editing.** The dual of projectional output — richer, bidirectional editor widgets for specific types. A color picker for a color literal, a number slider for a numeric constant, a form for a record type. What is the protocol between a widget and the substrate — does the widget emit a new hash, or a surface-language fragment that goes through normal ingest? How do widgets coexist with the text-based editor?

The general form of the problem is not arbor's alone. Text is a poor editing surface for colors, tabular data, plots, diagrams, geospatial queries, audio, board-game states. Practitioners in those domains largely abandon general-purpose languages for specialized GUI applications, which give live feedback, domain-specific representation, and direct manipulation — and in exchange give up almost all abstraction and composition. You cannot bind a color to a name and reuse it in an image editor; you cannot define a combinator over part of a musical composition in a DAW. And the affordances are fixed by whoever wrote the application: a user cannot swap a numeric text box for a slider, let alone add a new one.

**A rich editor** is arbor's answer: a GUI that is *defined as ordinary stored definitions*, dispatched *by type*, and used to both view and edit terms.

## Prior art: livelits

Omar, Moon, Blinn, Voysey, Collins, and Chugh, [*Filling Typed Holes with Live GUIs*](https://doi.org/10.1145/3453483.3454059) (PLDI 2021), is the closest and most rigorous treatment, and the source of the vocabulary here. Their *live literals* ("livelits") are GUIs that fill typed holes, defined in libraries and invoked by a `$`-prefixed name. They identify six properties and argue no prior system achieves all six:

| Property | Mechanism | What prior work missed |
| --- | --- | --- |
| **Decentralized extensibility** | defined in *libraries*, not editor extensions | Graphite is editor-coupled; MPS/Citrus generate whole editors |
| **Persistence** | the invocation is an *expression* in the tree; only the **model** is persisted; meaning comes from a macro **expansion** | Graphite and mage generate code once, then vanish |
| **Compositionality** | GUIs embed **splices** — typed, lexically scoped client sub-expressions, which may nest further livelits | Racket's visual macros splice only narrowly; notebooks take constants only |
| **Parameterization** | client-supplied typed parameters, partially applicable (`let $uslider = $slider 0`) | absent from Graphite, Racket |
| **Typing** | a declared **expansion type**; clients never inspect the expansion or the implementation | Vital and Racket enforce no typing discipline |
| **Liveness** | the GUI **evaluates its splices while editing**, even inside a function body | nobody — this is the paper's unique contribution |

A livelit implementation is a pure **model–view–update-plus-expand** module: a serializable `Model` persisted in the tree, an `Action` type, `init`, `view : Model -> ViewCmd(Html(Action))`, `update`, and `expand : Model -> (Exp, List(SpliceRef))`, together with an explicitly declared `context {}` of definition-site bindings.

Two properties carry the technical weight, both inherited from macro hygiene:

- **Capture avoidance.** Splices are passed to the expansion **as function arguments**, so β-reduction's capture-avoiding substitution does the work for free, and a variable in a splice always means what it means at the *invocation site*. The cost is real and accepted: a livelit cannot introduce new binding or control-flow constructs (there is no `$for`).
- **Context independence.** The expansion must be **closed** except for the declared `context`, so it is valid in *any* client context — no hidden library dependencies, no name capture.

**Liveness is the expensive property.** It requires evaluating incomplete programs (Hazelnut Live), a two-phase hole-closure collection (a `cc`-expansion in which each livelit becomes an empty hole applied to its splices, proto-environment collection, then fill-and-resume), and indeterminate results (`Val | Indet`) that each livelit must decide how to degrade on. Their Theorem 4.9 — that fill-then-resume equals full evaluation — holds **only in the pure setting**; side effects break it.

Their failure discipline is worth copying: an unbound livelit, a wrong model type, a runtime error in `init`/`update`/`expand`, or a failed expansion validation each become a **non-empty hole**, not an error. That matches arbor's standing posture of committing and reporting rather than aborting.

## Where arbor differs

Three differences are not stylistic; they fall out of arbor having a content-addressed store where Hazel has a quotation mechanism. All three were exercised in p18.

### 1. Quotation is nearly free

Hazel's `expand` must return an *encoded* `Exp` — a value of a datatype isomorphic to its own expression syntax — because there is no store to point into. Their §4.2 spends five premises on it: expansion, decoding, expansion validation.

In arbor an expression **is** a hash. A provider's `expand` is an ordinary stored function, and an invocation is the ordinary application term `App(Ref(expand), Ref(model))`, ingested through the normal path. No `Exp` datatype, no quasiquotation, no decoding judgment, no separate validation step — `Store.ingest_term`'s existing type gate *is* expansion validation.

This is `11-label-sort.md`'s named idiom operating one more time — *"promoting some previously-inline concept to a content-addressed sort … is becoming a substrate idiom worth naming on its own"* — except the promotion is free, because the sort's values were already the store's contents.

### 2. The committed term is its own provenance record

Because the invocation is literally `App(Ref(expand), Ref(model))`, recovering "which editor made this, and from what state" is a pattern-match on the stored term. Persistence — the paper's property #2 — therefore costs nothing and needs no new node, no aspect, and no per-hole identity. Reopening an editor on its own output returns the **exact** model, not a value-equal reconstruction.

This is what makes the p8 bare-hole decision safe to leave alone. That decision named its own escape hatch — *"if identity-bearing metadata is later wanted … it belongs in an **attachment** … not in the canonical Node form"* — and it turns out that for editing-by-producing-definitions, no such metadata is wanted at all.

### 3. Dispatch is type-directed, and plural

Hazel invokes a livelit *by name* at a site: `$color`. arbor asks the dual question — *given a term, which editors can render it?* — and answers it by comparing **expansion types**. So:

- A term may have **several** compatible editors, and the user chooses. p18 seeds two editors at the same expansion type with different models.
- "Same type" is hash equality on a canonical form, not name matching, so agreement is structural rather than by convention.
- The *Projectional output* question's dangling sub-question — *"what is the fallback when no viewer is registered?"* — answers itself: the candidate set is empty, and the interface shows text.

Plurality forces one thing the paper lists only as future work (§7, *"pushing edits from computed results back into livelits"*): a provider must supply an **inverse**, `absorb : T -> Model`. Provenance covers reopening an editor on its own output, but switching from one editor to another has no provenance to lean on and must go through the value. So bidirectionality arrives at the start rather than the end.

**No round-trip law is imposed.** `absorb ∘ expand` need not be the identity, and demanding it would rule out useful editors — p18's one-channel gray editor absorbs a full colour by discarding two channels, which is honest behaviour for what it is, not a bug. What a user needs is to be *told* that switching editors may lose information, which is an interface concern.

## The protocol

A provider is an ordinary module ascribed to a five-component signature:

```
sig { type model = M,
      init:   model,
      view:   model -> Widget model,
      expand: model -> T,
      absorb: T -> model }
```

`T` is the **expansion type**. Nothing is special-cased by the substrate: the provider is a `Struct` ascribed with `:>`, registration is one mark in the aspect store, and applicability is type equality.

**Opacity and serializability pull against each other.** The instinct is to make `model` opaque, and it fails twice. `expand : model -> T` mentions the hidden type in its *domain*, so projecting `expand` out of the sealed module is correctly refused by avoidance. And a model must be storable as an ordinary term to be referenced by a committed invocation, but no ordinary term has an opaque type — you would need a `Seal` per model, i.e. `12-type-abstraction.md`'s unbundled path. p18 keeps serializability and makes `model` **manifest**, retaining width subtyping (a provider's helper members stay private), which is the part clients actually rely on. Whether the `Seal`-per-model alternative is worth its cost is open.

## Where this lives in the architecture

It does not fit, and that should be said plainly rather than resolved by fiat.

`06-architecture.md` commits to upward-only dependencies, *"No interface-specific state in lower layers,"* and (`decisions.md`, 2026-04-20) *"No interface is privileged."* A stored, user-defined GUI is an **interface element that is also a definition**, which the four layers have no home for. Three readings, none yet chosen:

1. **A Language-layer construct with an Interface-dispatched view.** What p18 does: `Widget` is a type in the language, and each interface decides what a widget looks like. The substrate stores GUI *structure and event wiring*; only rendering is interface-side. Cheapest, and it keeps the dependency rule — but it puts a widget vocabulary in the language, which is a claim about what programs are.
2. **A new aspect category** whose payload is a view. `02-definitions-and-derived-data.md:61` already gestures at this — *"a markup language … may register for structural, documentation, or **rendering aspects**"* — the only mention of a rendering aspect in the corpus, offered as an existence proof for extensibility rather than designed. This would collide with the open sub-question of where `AspectValue.t` variants live.
3. **An orthogonal capability**, following the precedent `07-hazel-substrate.md` sets for Grove: *"It could be a distinct layer in our architecture … or something more orthogonal — a capability certain languages or aspects provide, rather than a new core layer. Deliberately not deciding now."*

Deliberately not deciding now, for the same reason.

## Staging

p18 delivers decentralized extensibility, typing, persistence, type-directed plural dispatch, bidirectional view-and-edit, and widget-level composition. Two properties are deferred, with their prerequisites:

- **Splices** — a client sub-expression *inside* the GUI, the paper's property #3 in its full sense. Needs holes back in the type-abstraction line, plus splice references and per-hole identity (for which the p8 decision already names the mechanism: an attachment keyed by containing hash and positional path). p18's composition is between *editors*, not between an editor and client code.
- **Liveness** — `eval_splice`, hole closures, `Val | Indet`. Needs a Hazelnut-Live evaluator. Nothing in arbor currently has an environment-carrying value; p8 lists *"typed holes, hole environments, hole closures"* as explicitly out of scope. This is the load-bearing dependency for the paper's headline property and should be its own prototype.

Beyond those, and genuinely novel rather than catch-up:

- **Editors for other sorts.** The paper's §7 notes livelits *"might be useful for generating other sorts of terms, such as types, patterns, and entire modules."* arbor's `Definition.t` is already a sum over sorts, and p17 has a module system, so an editor whose expansion type is a *signature* is expressible in a way it is not elsewhere.
- **Dashboard mode.** The paper's untried §5.3 option: editors laid out on a separate canvas or document, so an end user manipulates a GUI *without knowing* they are editing a typed functional program. This is the route to the Smalltalk-style live-editable-image goal, with the twist that arbor's immutability means an edit mints a new definition rather than mutating a live object — editing cannot break what other people are using.

## Sources

- `docs/prototypes/p18-rich-editors/00-scope.md` — the substrate deltas, findings, and limits.
- Omar et al., *Filling Typed Holes with Live GUIs*, PLDI 2021. Agda mechanization: <https://github.com/hazelgrove/hazelnut-livelits-agda/>
- `07-hazel-substrate.md` research lines #1 (typed holes as first-class terms), #2 (live programming with holes), #6 (projectional editing), #9 (semantics of incomplete programs).
- Prior art the paper surveys and we inherit by reference: Graphite (type-directed palettes, one-shot generation), mage (Jupyter), typed literal macros, type-specific languages, Racket's visual macros, MPS and Citrus (projectional editing), Vital (type-specific stylesheets), Sketch-n-Sketch (bidirectional evaluation).
