# Open Questions

Running list. Items graduate to `decisions.md` when resolved, or into specific design docs as they're fleshed out. Add, don't silently remove; if a question is closed, link the decision or doc that resolved it.

---

## Strategic

- **Composition model for languages.** Fixed ladder, feature lattice, shared core IR, or hybrid. Deliberately deferred; see `01-language-model.md`.
- ~~**Project name.**~~ Resolved 2026-04-23: **arbor** (see `decisions.md`). Working directory renamed to `arbor` on 2026-06-01.
- **Research framing.** What's the thesis this becomes a prospectus *for*? Translation as first-class, content-addressed semantics, something else?

## Tech stack

- **Hazel reuse vs. fresh.** Reuse OCaml + dune + existing Hazel modules, or start clean? Tradeoffs in `08-tech-stack.md` once drafted.
- **Storage layer.** What stores the content-addressed definition store? Flat filesystem, SQLite, custom?

## Associated data

- **Vocabulary for "aspect."** Chosen provisionally to avoid TAPL-kind collision. Alternatives if friction appears: *facet*, *annotation*, *attribute*, *channel*.
- **Conflict handling.** When an asserted entry and a derived entry disagree on the same logical property (annotation says `Int→Int`; inference says `Bool→Bool`), the substrate records both. What's the default surface behavior?
- **Where aspect descriptors live.** Per-language module, global registry, or both? Big practical consequence for the tech stack.
- **Cross-aspect dependencies.** Evaluation depends on types; translation may depend on elaboration. Formalize as an aspect-dependency graph, or handle ad hoc in each procedure?
- **History of asserted entries.** Names and descriptions change. Do we keep edit history, and at what granularity? Ties into eventual branching.
- **Graduating from tag+version to content-addressed procedures.** What concretely triggers that migration? Probably when we have a stable meta-language candidate and enough derived-entry cache volume to justify precise invalidation.

## Translation

Addressed in `05-translation.md` / `decisions.md`:
- ~~Transitive translation policy.~~ Eager closure with hash-based lookup of cached sub-translations.
- ~~Multiple translators per pair.~~ Translators are potential actions; interfaces present choices.
- ~~Bidirectionality.~~ Translators are one-directional; roundtripping not guaranteed.
- ~~Staleness / garbage collection.~~ Deferred; orphan entries accumulate for now.
- ~~Subset shortcut (structural embedding generator).~~ Future work; hand-writing identity-lift translators for now.
- ~~Certifying correctness.~~ Trusted during bootstrap; verification infrastructure is future work.

No active open questions. New ones will accumulate as implementation surfaces them.

## Content addressing

Addressed in `03-content-addressing.md`:
- ~~Canonicalization.~~ Syntactic by default, α-equivalence at minimum, per-language declarations allowed; coarser (semantic) equivalences are per-language opt-ins left open.
- ~~Primitive / builtin identity.~~ Manually-versioned tags, same model as procedure identity.

Still open:
- **Mutual recursion canonicalization.** When a language introduces mutually recursive definitions, we'll need a canonical ordering for the group. Unison's approach is a starting point. Not urgent.
- **Holes and incomplete programs.** If the substrate eventually hashes incomplete programs (Hazel-style editing), how do holes participate in the canonical form? Unique hole identities, subsumption-style matching, or something else?
- **Cross-version primitive aliasing.** If `int:add:v1` and `int:add:v2` differ only cosmetically, callers of v1 are orphaned. Any aliasing story, or just accepted cost?
- **Hashing types as well as terms.** Types are currently inline in term encodings; p6 hashes types only for procedure-id encoding, not as definitions. Promoting types to first-class content-addressed objects gives type aliasing for free via the namespace, and changes how `Type_of(...)`-shaped aspect values are stored. Sharpened in `03-content-addressing.md` under *Threads under exploration*.
- **Hash algorithm.** Not locked in; bootstrap accepts full rebuilds. Choice will come when we need one.

## Naming layer

- **Scope of names.** Per-user, per-"workspace," global? Unison uses namespaces; we'll want to punt on structure but should not paint ourselves into a corner.
- **Name → hash resolution timing.** Strictly at edit time, or also at some kind of "load" step for interfaces?
- **Unifying namespace and aspect-store lifecycles.** When branching arrives, does a shared "container" (or whatever name emerges) make sense, or do we keep them parallel? See the cross-reference sections in `02` and `04`.
- **Name structure: hierarchical paths.** Editing-layer convention, substrate-aware paths, or substrate-fixed format? Bound up with when namespace branching enters scope. Sharpened in `04-naming-layer.md` under *Threads under exploration*.
- **Name structure: tags.** Many-to-many name-shaped attachments. Tentative reading is "asserted aspect with relaxed key cardinality"; open whether anything resists that. Sharpened in `04-naming-layer.md` under *Threads under exploration*.
- **Name structure: leaf-names independent of path.** Whether the leaf segment is its own identity, or whether leaf-linking is an editing-layer rename UX over a flat namespace. Sharpened in `04-naming-layer.md` under *Threads under exploration*.

## Interfaces

- **First editor-like interface.** Phase 1 (`09-roadmap.md`) picks among batch runner, REPL, or stateful CLI. Once we're past minimal interfaces, what's the first editor-shaped one — scratch-buffer-style, structured editor, notebook, something else? Open.
- **What does the substrate API look like?** TBD; concrete signatures in `06-architecture.md` once the tech stack is picked.
- **Draft-state transition for hole-aware languages.** When we add hole-aware languages, interfaces offering drafts in those languages may store programs-with-holes directly rather than managing interface-side draft state. How do those interfaces coexist with interfaces still using the draft-state-is-interface-state model for non-hole-aware languages? Do we need a unified API shape that covers both?
- **Projectional output.** Some way of assigning special views for specific types that render in the browser instead of plain text. Examples: color swatches for a color type, charts for numeric arrays, images, SVG. Where does a viewer registration live — substrate aspect, interface-layer config, or namespace? How are viewers versioned? What is the fallback when no viewer is registered? — **Largely answered by p18** (see `13-rich-editors.md`): registration is a mark in the aspect store, dispatch is by *expansion type* so a type may have several viewers, and the no-viewer fallback is an empty candidate set (plain text). Still open: versioning, now sharpened under §"Rich editors".
- **Documentation as an aspect.** Associate human-readable documentation with a term or type as an aspect; documentation itself may be hashed (in some documentation language — Markdown, structured prose, or something with embedded term references) and stored as a first-class definition. Documentation should be viewable in the browser detail pane. Open: what is the documentation language; is it asserted or can it be derived; how does documentation survive when a term is rebound (it is attached to the old hash, not the name)?
- **Update strategies.** Pin / follow / explicit migration recast as points in a 2-axis (scope × user-in-loop) space; substrate primitives (reverse-DAG query, atomic multi-rebind, `follow-clean` aspect, append-only binding history) identified. Sharpened in `04-naming-layer.md` under *Threads under exploration*. Still open: what gesture preserves a mint mark across edits (entangled with §"Minted identity" below); whether `follow-clean` is a stored aspect or only session-computed; whether a patch (the unit of co-dependent edits) eventually becomes a content-addressed artifact; how rules-and-filters layer on top of per-site toggles for partial cascades.
- **Projectional editing.** The dual of projectional output — richer, bidirectional editor widgets for specific types. A color picker for a color literal, a number slider for a numeric constant, a form for a record type. What is the protocol between a widget and the substrate — does the widget emit a new hash, or a surface-language fragment that goes through normal ingest? How do widgets coexist with the text-based editor? — **Answered by p18** (`13-rich-editors.md`): the widget emits a **term that goes through normal ingest**, and its hash is bound in the namespace; the GUI sits above the text buffer in the same pane, and both remain available on the same definition. Follow-on questions moved to §"Rich editors".
- **Notebooks.** Interface mode interleaving text cells and program cells. Minimum: a text cell (free prose), a binding cell (sets a name → hash, like the current editor), and an eval cell (evaluates an expression and shows output). Open: is a notebook itself a content-addressed artifact; how are cells ordered; what is the re-evaluation granularity when an upstream binding changes; does a binding cell publish to the global namespace, a notebook-scoped namespace, or both?
- **Editing context.** A "checked-out context" — a set of bindings the user is treating as simultaneously in-flight before any are committed to the namespace. Live display (type feedback, evaluation, probes) assumes all checked-out bindings are updated together atomically. Enables co-dependent edits: if `f` calls `g` and both change together, both type-check against each other's new definitions. Open: what is the granularity of a context; how does committing work; how does the UI surface context vs. committed state; relationship to a notebook's cell scope; relationship to Grove-style collaborative editing.

## Rich editors

Feeds from `13-rich-editors.md`; first exercised in p18. Subsumes the resolved
halves of *Projectional output* / *Projectional editing* above.

- **Where does a user-definable GUI live in the four layers?** `06-architecture.md` commits to upward-only dependencies, *"No interface-specific state in lower layers,"* and *"No interface is privileged"* — and a stored, user-defined GUI is an interface element that is also a definition. Three readings: a Language-layer construct with an Interface-dispatched view (what p18 does); a new aspect category whose payload is a view (which `02-definitions-and-derived-data.md:61`'s "rendering aspects" aside gestures at, and which collides with the open question of where `AspectValue.t` variants live); or an orthogonal capability, following the precedent `07-hazel-substrate.md` sets for Grove. Deliberately not deciding.
- ~~**Can the widget vocabulary itself be user-defined?**~~ **Answered by p19 (2026-08-04): yes, as an ordinary recursive variant.** `Ui[m] = mu w. UiF[m, w]` plus nine constructor functions and `Ui.map`, all stored definitions; `Tnode.Widget` and the ten `W*` constructors are retired. The final encoding was never needed — the *initial* one (variant + `Mu`) suffices, and the missing piece was not higher-kinded quantification but a **parameterized type synonym** to name `Ui[m]`. What the question did not anticipate is that the boundary *moves* rather than vanishing: an interface must still know a set of tag names, so composite widgets need no host change while a new *primitive* renders as a named placeholder until an interface learns to draw it. Successor question: **should a primitive widget be able to describe its own rendering** — i.e. a primitive *drawing* vocabulary in the store, trading a fixed widget vocabulary for a fixed graphics one? See `13-rich-editors.md` §"The vocabulary is not the substrate's".
- **Does a vocabulary want to be a first-class thing?** p19 makes a vocabulary a *convention*: a synonym named `Ui`, a set of tag names, and an interface that knows them (`Rich_editor` takes `~vocab`, so two can coexist). Nothing ties the datatype, its constructors, and its renderer together as an object the substrate can see — and a renderer is host code, so any such bundle is inherently half in the store and half out. Is there something useful to name for the half that is in?
- **Editor versioning.** A provider is a hash; rebinding its name points at a new one; terms made by the old provider still carry its hash in their structure, so nothing dangles. Is that the whole answer, or should a term be able to follow its editor forward? Relates to §"Update strategies".
- **Lossy editor switching.** No round-trip law is imposed on `absorb`/`expand`, deliberately. Can lossiness be *detected* rather than declared, and what should the interface say before a switch that will discard information?
- **Opacity vs. serializability.** A model type cannot be both opaque and storable as an ordinary term (p18 chose storable + manifest). Is `Seal`-per-model worth its cost for a model that genuinely should not be inspected? **p20 narrows the serializability half:** a model may hold a function *by reference*; what it may not hold is an anonymous closure. The rule is about inlining, not about functions.
- ~~**Splices**~~ **Answered by p20 (2026-08-07): a splice is a reference.** Holes were the wrong prerequisite — they are needed when the expansion is *a term with a gap*, and a content-addressed enclosing term can reference a definition instead. The whole substrate delta is `Eval.VRef(h, v)`, so that reification preserves the reference rather than inlining the value; `Ref(h)` in a model already type-checked and already evaluated. Consequences worth carrying: **liveness came free** (a closed splice is a complete program, so showing it live is ordinary evaluation — the Hazelnut-Live apparatus belongs to *incomplete* programs); **editing through a splice detaches it**, by construction; **cycles are unrepresentable** (a hash cannot be known before its definition exists); and only the *host* can mint one, since resolving a name is a namespace operation. Remaining: **open** splices (mentioning the client's variables), which lambda-lifting may also reduce to references — see `docs/prototypes/p20-splices/open-questions.md`.
- **Liveness** — *for incomplete programs*: hole closures, indeterminate results (`Val | Indet`), fill-and-resume. p20 showed this requirement was misattributed to splices: a splice-by-reference is closed and complete, so it shows live under the ordinary evaluator, and what remains here is genuinely about holes. Nothing in arbor has an environment-carrying value; p8 lists hole environments and closures as out of scope.
- **Editors for other sorts** — types, patterns, and whole modules (the paper's §7). `Definition.t` is already a sum over sorts and p17 has a module system, so an editor whose expansion type is a *signature* is expressible here in a way it is not elsewhere. Genuinely novel rather than catch-up.
- **Dashboard mode** — editors laid out on a separate canvas or document, the end user unaware they are editing a typed functional program (the paper's untried §5.3). The route to a Smalltalk-style live-editable image, with the twist that immutability means an edit mints a new definition instead of mutating a live object, so editing cannot break what others are using.
- **Does expansion unify with translation?** Both are "a definition in, a definition out, recorded as associated data." Translation is per-pair, hand-written, eagerly transitive, and interface-selected; expansion is per-provider and user-authored. Same machinery or not?
- ~~**Surface-vocabulary collisions.**~~ **Dissolved by p19.** p18's widget constructors sat behind an `@` sigil because bare `slider`/`swatch`/`row`/`col` stole exactly the identifiers a user wants. Moving the vocabulary into the store removed the keywords entirely: `Ui.slider` is an ordinary dotted name that resolves through the namespace, which is the second of the two answers the question offered. The general lesson stands — **a vocabulary that resolves through the namespace needs no sigil, and one baked into the grammar does** — and it applies to any future surface vocabulary.
- **Model ergonomics.** With no `Action`/`update`, every handler rebuilds the whole model. p19's `{ m with x = v }` (pure sugar: a `Let` plus a full literal, hash-identical to writing it out) makes that bearable — the table editor's handlers use it — but the shape is unchanged, and there is still no update function and no action sum.
- **Formalism rung.** Deferred until the shape settles. It would have to state a typed-expansion theorem analogue, and it would be the first rung where an *interface* appears in the judgments at all. Note that `formalism/` currently holds only compiled PDFs — `arbor-core.tex` and `macros.tex` appear in the build logs but are absent from disk, and the directory is untracked.

- **Should a splice pin or follow?** p20's model holds a hash, so editing a spliced definition under the same name leaves documents on the old one — pinned. p11 built the follow machinery (`callers_of`, `multi_rebind`, a dry-run aspect) before p12 dropped that line. Open: whether following is a namespace-level operation over `Store.references` (no format change) or wants the name recorded alongside the hash (which reintroduces the drift content addressing removes).

## Minted identity

Sharpened in `10-minted-identity.md`.

- **Per-definition vs. per-language opt-in.** Unison-style `unique` per definition, a language-wide declaration that all its definitions are minted, or both with the per-language default overridable per-definition.
- **Marks across content edits.** Whether a mint mark dies with its hash (blocks coincidental collapsing, nothing more) or survives edits (gives the substrate a second identity axis and a home for editing history / update propagation). Entangled with the Grove direction in `07-hazel-substrate.md`. **p12 finding (2026-06-04):** the mint plays two separable roles — *distinctness* (wants a fresh mark; dies-with-hash) and *lineage thread* (the survives-edits axis). Abstract-type soundness depends on neither — it rides witness-in-hash — and within a single checkout lineage is carried by the namespace, so p12 leans **dies-with-hash by default**, with survives-edits load-bearing only across checkouts/branches (collaboration phase). Does not retract p11's update-strategies use of marks-survive; scopes it. Sharpened in `10` §"Marks that survive content edits."
- **How marks are minted.** Random UID, monotonic counter, content-derived from creation context, something else. Affects reproducibility under re-ingest and import.
- **Where the mint mark lives in `Definition.t`.** First-class field with a sentinel for structural, a separate constructor, or an aspect with a hash-stable contract.
- **Interface surfacing.** Badge, color, nothing — bound up with the editing gesture in the per-definition reading.

## Label sort

Sharpened in `11-label-sort.md`. Substrate direction is settled in several places (resolve labels via namespace like any other name; canonicalize by sorted label hash; one sort serving record fields, sum constructors, and method names alike; fresh mint by default, intentional sharing on demand). What's open:

- **Editor affordances for minting and pre-commit marking.** The auto-mint shortcut on unresolved names, the pre-commit pass that lets users mark which references should be fresh mints vs existing bindings, and the "use existing label" suggestion when sharing a label across types. Substrate gives clean primitives; the UX shape is open.
- **How variants attach payload-type information to labels.** Aspect on the label, richer label-node shape, or eventual split into a separate sort.
- **Recursive modules.** Modules whose fields reference other definitions in the same module force the substrate to canonicalize mutual reference. Intersects the existing "Mutual recursion canonicalization" item under "Content addressing"; will get resolved there once a language forces the issue.
- **Type-language shape that consumes shared labels.** Whether early prototypes get away with structural subtyping over fixed label sets, or need explicit row variables from the start.

## Type abstraction

Sharpened in `12-type-abstraction.md`. Substrate leanings are settled in several places (abstract-type identity = `opaque ++ mint ++ witness`; witness-in-hash forced by soundness; mint for distinctness; signature = binder over a `11` label-record; sealing in the type system; functor application applicative by default; projection inlines to a direct reference for fine-grained dependency; private = signature omission). What's open:

- **Opacity enforcement mechanism.** The *opacity trilemma* (flat-&-unbundled / pure-content revalidation / enforced opacity — pick two) means adversarial-safe enforcement without bundling needs an out-of-store capability. Near-term lean (2026-06-04): **editor-enforced opacity** for a cooperative threat model — flat, unbundled, pure-content `open #A in E : T` nodes; the editor offers the unfold affordance only within an abstract type's implementation set (not the namespace, not a stored bundle); an optional aspect surfaces unsanctioned opens. Deferred path to ingest-level / adversarial safety: **mint-as-keypair** (public half = the distinctness mint in `#A`'s hash; secret half = capability) with a deterministic-signature attestation aspect ingest verifies. Cryptographic safety not pursued now. Also resolves a latent tension in `12`'s §"Opacity is a typing discipline" (seals as independent dependable nodes vs. "not independently-ingestable"). Sharpened in `12-type-abstraction.md` §"Unbundled abstract types and the opacity trilemma."
- **Module ↔ namespace relationship.** Module-aware namespace with inlined projection (current lean) vs. reify-on-demand vs. first-class path-dependent access into namespaces. The display/round-trip contract and the gesture distinguishing "use this module's member" from a plain named reference are open.
- **Open vs. closed existential scope.** Path-dependent `m.t` by hash (lean) vs. OCaml-style unpack-into-binding vs. open existentials (Montagu–Rémy / avoidance problem). Not settled.
- **Signature/translucency encoding.** Node shape for per-component opaque/manifest signatures; how value-component types reference type-component labels by hash in a self-referential record.
- **First-class signature matching.** Coercion (restricted-module, new hash) vs. a subtyping judgment; whether depth/variance is ever needed. Inherits the row-variable question from "Label sort."
- **Functor application identity.** Applicative-by-default contract: editor-authored `F(X)` (mints) vs. computed `F(X)` (content-addressed), plus the explicit-unit generative escape hatch. Pin when a prototype forces it.
- **Same-witness-type invariant drift.** The criterion-6 boundary — changes preserving the witness type but altering its invariant are uncaught (general semantic drift, not abstraction-specific).
- **Mint-persistence across representation change (pair-counter lineage).** ~~Carry the mint forward via an edit-of gesture.~~ p12 finding (2026-06-04): not needed for the type system — witness-in-hash carries soundness, a fresh mark gives distinctness, and within-checkout lineage is carried by the namespace. Dropped from p12 (dies-with-hash); deferred to the cross-checkout/collaboration phase. See `10` §"Marks that survive content edits."
- **Editing / checkout UX.** What makes multi-version abstract modules legible to a user who never sees hashes. For a later interface prototype; relates to the "Editing context" item under "Interfaces."
- **Recursive modules.** Inherited from "Label sort"; intersects "Mutual recursion canonicalization" under "Content addressing."

## Roadmap

Feeds from `09-roadmap.md`.

- **Phase 1 interface choice.** Batch runner, REPL, or stateful CLI.
- **Phase 2 rendering behavior on referenced-but-unnamed hashes.** Fall back to hash, or inline the referenced subterm?
- **Phase 3: keep or discard Phase 1/2's arithmetic code?** Spirit of disposable prototypes says discard; worth revisiting when we get there.
- **Phase 4 reverse translator.** Is LC → arithmetic interesting, or do we only do the forward direction?
- **Throwaway discipline in practice.** Are we actually willing to discard prototypes, or will we slip into evolving one?
- **When do learnings migrate back to `docs/design/`?** Worth making this habit explicit once prototypes exist.

## Hazel substrate

- **Which Hazel capabilities are non-negotiable inputs?** Typed holes, structured editing, incremental type-checking — which of these do we need from day one, and which can come later? To be sourced from `07-hazel-substrate.md`.
- **Propl24 "computational commons" requirements.** Need to distill these into a concrete requirements checklist the substrate must eventually meet.
