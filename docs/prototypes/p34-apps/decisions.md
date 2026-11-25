# p34 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Entries are **agreed** or **made alone**, as in
p32 and p33.

---

### 2026-11-25 — The app is a value; running it is the host's — agreed

**Decision.** The substrate holds the app and what is computed from it; a running session (its
current model, its messages, timers) is host state.

**Why.** User (2026-11-25): "P33 isn't the running app it's the app but not it running the app.
Subtle but important distinction."

---

### 2026-11-25 — Elm's shape: init, update, view, subs; no commands — made alone

**Decision.** An app is a record `{init, update, view, subs?}`; `update : msg -> model -> model`
returns only a model. No commands.

**Why.** Pure update keeps every run deterministic and every scripted run a pure fold (finding
2). The planned games and UI framework need ticks and input, which subscriptions cover. Effects
(storage, network) are not needed until a swarm builds something that talks to the outside.

---

### 2026-11-25 — The host's types are a package, recognised by hash — made alone

**Decision.** `Node`, `Attr`, `Shape`, `Sub` are declarations in a registry package (`host`);
the host computes their hashes from its own copy of the text and recognises an app by its view's
`Node` hash.

**Why.** The alternative was built-in types (`Ty.Node`, …) like p32's `Test`. Declarations keep
the language unchanged, let a tree write them out or graft them, and test p33's claim that a
declaration is its hash (finding 1).

**Cost.** Changing the host's types means a new hash: old apps would no longer be recognised by a
new host. A versioned host would recognise several hashes.

---

### 2026-11-25 — The VM's continuations are data — made alone

**Decision.** Replace p31's recursive interpreter with a loop over explicit `KBlock` / `KCall`
continuations. Running out of fuel still raises (the value level records a failure;
`Pipeline.apply` returns an indeterminate value for the host).

**Why.** Planned as R1; the browser's stack would otherwise limit apps long before native does.

---

### 2026-11-25 — A canvas renders to SVG — made alone

**Decision.** `Canvas w h shapes` becomes an `<svg>` with `rect`, `circle` and `text`.

**Why.** It is declarative like the rest of the view, so the virtual DOM diffs it; a `<canvas>`
would need imperative drawing after each render.

---

### 2026-11-25 — A session keeps its model across an edit iff the model type is unchanged — made alone

**Decision.** When the app at a session's path changes hash, compare the old and new model
types; equal: keep the model and say so; different: restart from `init` and say so.

**Why.** It is the one question the substrate can answer exactly (finding 3). Migrating a model
between types is a policy (and maybe an editor gesture), not attempted.

---

### 2026-11-25 — Instantiate before projecting; join lists elementwise — made alone

**Decision.** Two checker changes: `e.l` instantiates `e`'s type first when it is polymorphic,
and `join(List(a), List(b))` joins the elements.

**Why.** Both were found by demanding that the demo apps be complete (finding 4): an app
generalized over its message type could not have `update` projected from it, and `if … then []
else x :: xs` had type `[?]`.

---

### 2026-11-25 — (==) under an inferred type application compiles to the primitive — made alone

**Decision.** The compiler recognises a primitive through erasable wrappers (`TApp(Prim(Eq),
Inferred …)`).

**Why.** Found measuring tail loops: `n == 0` with an inferred type compiled to two closure
calls, which doubled fuel use per iteration.

---

### 2026-11-25 — Smaller ones — made alone

- Keys reach an app only while its stage has focus, and do not move the commit cursor.
- The play tab is added to the app's column only (the teammate's tree has no apps).
- One host timer, for the session on screen; ticks of a session off screen do not run.
- `p34 run` reads a script as a term holding a list of messages, not a file of events.
