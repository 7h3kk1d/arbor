# p24 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Substrate-design commitments that
generalize beyond this prototype migrate to `docs/design/`; entries here are
prototype-scoped.

---

### 2026-11-06 — Declarations are records that supersede by hash

**Decision.** A cell's text, its placement, its publishes and a canvas's
bindings are all `Record` store objects: `{decl, supersedes}`. A key's value
is its heads in a record set. `append` is the only write, and it rejects a
supersedes list that names a record for another key.

**Why.** It removes every in-place overwrite. Concurrent decisions become
sibling heads, which a reader can see, instead of a lost write.

---

### 2026-11-06 — Author, time and rationale are attached, not hashed

**Decision.** A record's hash covers its declaration and what it supersedes,
and nothing else. Who appended it, when and why are stored per record as a
list of `meta`, one per actor that asserted it.

**Why.** Identical decisions made from the same state converge to one record,
so concurrent agreement is never a divergence.

---

### 2026-11-06 — One writer per log; which logs count depends on the key

**Decision.** Each actor appends only to its own log. A view is `{canvas,
logs}`. Bindings count from the view's logs; placement and points from the
view's logs plus the cell's owner; publishes from the owner's log only.

**Why.** Collaborators can see each other's drafts (`Live`), while only the
owner can make a decision that followers see (`Published`). And there is
never a second writer on any one log.

---

### 2026-11-06 — `Published` is a pin that moves only when the owner publishes

**Decision.** A `Publish` record carries the linked hash the owner linked, not
just text. `Published(c)` resolves to the owner's publish head.

**Why.** A follower gets exactly the term the publisher linked, not a re-link
under the publisher's context as it later becomes. Drafts, including
unparseable ones, never reach a follower.

---

### 2026-11-06 — A free variable is a requirement (path, scope)

**Decision.** A requirement's scope is the canvas of the term in which the
name is free. For a pin, the scope is the pin's record. By-name lookup
applies only when every by-name requirement with that name has one scope.
Otherwise the requirements collide, and are left free under their paths.
`Bind` at a path and `Wire` to a canvas name settle them.

**Why.** Names unify within one author's namespace, which keeps p23's
dependency injection. Across namespaces, the same string is a coincidence,
and unifying on a coincidence would be silent.

**Consequence.** The link context is keyed by path. Scopes never enter a
term's hash, so convergence at linked and value is unchanged.

---

### 2026-11-06 — Divergence is judged by what heads resolve to

**Decision.** A binding key with several heads is divergent only if they
resolve to different targets. A divergent link is refused, and the refusal
is stored as a failure keyed by its reason. `speculate` links the cell once
per head.

**Why.** Following and pinning the same current term are different records
with the same meaning. Treating them as a conflict would make agents resolve
non-problems.

---

### 2026-11-06 — Namespaces in the substrate, canvases in the interface

**Decision.** The substrate's vocabulary is terms, definitions, namespaces,
logs and namespace views. What p23 called a canvas is a namespace, and what
it called a cell is a definition. `Place`/`Unplace` are renamed `Home`/`Unhome`.
A canvas is an interface concept: a display of one or more namespace views
that writes the user's edits as records. A scope is a namespace.

**Why.** A canvas is for observing and interacting, and it should be free to
show several namespaces, or part of one, without changing what anything
means. Defining scope by a canvas would have made the layout of a display
decide which free names unify.

**Consequence.** A rename only: record hashes are unchanged, because the
hashed tokens did not change. This revises the vocabulary of every entry
above. Their substance stands.
