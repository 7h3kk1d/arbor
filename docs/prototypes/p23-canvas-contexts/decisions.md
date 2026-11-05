# p23 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Substrate-design commitments that
generalize beyond this prototype migrate to `docs/design/`; entries here are
prototype-scoped.

---

### 2026-11-05 — Six levels, and the AST is two sibling sub-languages

**Decision.** text → cst → {named ast, erased ast} → linked → value. Both ASTs
are produced directly from the CST, by `desugar` and `erase`; neither is
derived from the other in the store.

**Why.** The Notion page asks for a name-free and a name-preserving
transformation as separate sub-languages. Deriving erased from named would make
the erased level look downstream of names, which it is not.

**Consequence.** The linker reads the named AST, because it needs the names.
The erased level is a projection that nothing consumes yet.

---

### 2026-11-05 — A linked term carries its residual free names

**Decision.** `Linked.t` has `Ref(h)` for a filled free variable and
`Free(name)` for one the context did not fill. Transitive free names are a
cached aspect of the linked hash (`Store.free_closure`).

**Why.** An open linked term has to be fillable later, by name. Keeping the
name in the term avoids a side table.

---

### 2026-11-05 — The link memo key is the transitive reduced context

**Decision.** `link` is memoised under `(named hash, hash of the transitive
reduced context)`, and links against that reduced context rather than the full
one. The full and direct contexts are hashed and recorded on the edge, but are
not part of the key.

**Why.** The direct context is not sufficient (see 00-scope, Findings). Linking
against the reduced context makes the result unable to depend on anything
outside the key, by construction.

---

### 2026-11-05 — An open dependency is instantiated under the referrer's context

**Decision.** When a context entry is an open linked term, the link refers to
`instantiate(h, ctx)`: a new linked term, with the same context applied to `h`'s
free names and recursively to its refs. Same-named free variables at any depth
unify. An instantiation is memoised under `(h, hash of the part of ctx it
used)` and recorded as an edge.

**Why.** This is the simplest rule under which the note's "dependency injection
falls out" holds and the result is still a closed term when the context closes
it. The note asks for unification as the starting point.

---

### 2026-11-05 — Context entries are live, pinned or rename; contexts hash resolved

**Decision.** A canvas declares `name ↦ Cell(canvas, cell) | Pinned(h) |
Rename(y)`. The hashed `Context.t` holds only `Term(h) | Var(y)`. A live entry
is hashed as whatever it resolved to on that run. A rename is applied once:
`y` is not itself looked up.

**Why.** The context hash is a fact about one link, not about the canvas's
declaration, so "follow that cell" is editing-layer state and is not hashed.

---

### 2026-11-05 — Failures are objects at the level they failed to reach

**Decision.** `Failure(level, message)` is stored and memoised like any other
output. Downstream arrows do not run from a failure.

---

### 2026-11-05 — Primitives are not names

**Decision.** Operators, operator sections and list brackets desugar to `Prim`
nodes. No identifier denotes a primitive, so no context can rebind one, and list
literals do not desugar to a free `cons`.

**Why.** It keeps convergence demonstrations independent of any context.

---

### 2026-11-05 — Hand-written parser

**Decision.** A recursive-descent parser with `line:col` errors, no Menhir.

**Why.** The error text becomes part of a stored failure's identity, so it
should be specific.

---

### 2026-11-05 — The CST is lossless; the trivia-free tree is a level of its own

**Decision.** text → CST → syntax tree → {named, erased}. The CST keeps every
token, and the whitespace and comments before each token as leading trivia,
with trailing trivia on an end-of-input token. `Cst.print` inverts `parse`.
The tree the first cut called "CST" is now the **syntax tree**, reached by
`strip`; `desugar` and `erase` start there. This revises the first entry's
level list.

**Why.** A CST is conventionally lossless. Dropping trivia in the parser
merged a re-encoding with a projection, and named the result after the
re-encoding. Splitting them keeps one kind of convergence per level.

**Consequence.** Layout-only variants now differ at the CST and converge at
the syntax tree. Text and CST hashes are in bijection.

---

### 2026-11-05 — Level visibility is a view setting

**Decision.** Each level can be hidden in the interface. A hidden level closes
up in the graph and drops out of cell strips; derivations through it are
drawn as contracted edges. Nothing in the store changes.

---

### 2026-11-05 — An incremental engine replaces whole-workspace re-runs

**Decision.** `Workspace.engine` keeps one chain per cell. `update` diffs the
workspace and marks a cell dirty if:

- its text changed;
- its canvas's context declaration changed;
- it is new;
- a cell it wanted was removed.

Dirty cells re-run. When a re-run's linked hash changes, every cell that
*wants* it is marked dirty. A cell wants a live cell if a name it needs,
transitively, is bound to that cell. Entries are resolved lazily, name by
name. A cell is never triggered by its own change. Live entries that would
close a cycle are omitted and reported, so the graph of cells actually used
stays acyclic.

**Why.** The linked hash is the only thing a dependent reads, so it is a
complete change signal and gives early cutoff for free.

**Consequence.** Cycle-breaking depends on run order, not on which cell a run
started from. The full context recorded for a cell is as of its last run.
`run`, `run_all` and `canvas_open_names` remain, as one-shot wrappers over a
fresh engine.

---

### 2026-11-05 — Bindings are drawn as graph nodes, keyed by declaration

**Decision.** Each canvas binding is a node in a `bindings` column placed just
before `linked`. Its edges are: resolved term → binding, and binding → each
linked term whose cell needed the name. The edge style says whether the need
was direct, through a dependency, or unresolved. A binding node's identity is
`(canvas, name)`, not a hash.

**Why.** Bindings are the second input to every link and were visible only in
the side pane. They are declarations, so giving them hashes would invent an
identity the substrate does not have; see open questions.

---

### 2026-11-05 — Cells are edited on the canvas; nodes move with their lane

**Decision.** The left pane is gone. Each cell is an editor in the graph's
text column, in a lane derived from the workspace's order, and canvases are
bands of lanes. Store nodes are placed level with their cell's lane. When
lanes move because a cell or canvas was added or removed, placed nodes shift
with the nearest lane above them. Leaving a cell after an edit pushes its
previous text onto a per-cell trail, restorable from the inspector.

**Why.** Editing beside the graph, rather than in it, was disjointed. The
earlier rule "a node never moves" left chains misaligned with their editors
as soon as a cell was added, so it is revised to "a node keeps its place
relative to its lane".

---

### 2026-11-05 — Edits shunt the old version behind the new one; the text column returns

**Decision.** Placement treats a slot whose front node is stale as free: the
new node takes it and the slot's earlier nodes move one place back in a
stack. A shunted node that becomes current again returns to the front. The
editors move to a canvas column of their own, so the text column is drawn
again, with an edge from each editor to its text. A live binding's arrow
starts at the followed cell's text; a pin's starts at its linked term.

**Why.** New versions landing in the next free row separated a cell's
versions from the cell. Merging the editors into the text column hid shared
text and which cell a binding follows.
