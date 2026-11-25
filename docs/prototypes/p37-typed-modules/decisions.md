# p37 — Decisions (ADR-lite)

Append-only. Entries are **agreed** or **made alone**, as in p32–p36.

---

### 2026-11-25 — Scope: parametric types and functors; comparators explicit — agreed

**Decision.** p37 adds abstract type constructors in sigs, and functors. Generic code keeps
taking comparison functions (or a module holding one) as arguments: no type classes, no
equality types.

**Why.** Phase 9's standard library needed `type map v` behind a seal and a way to build one map
per key type; nothing else was blocking.

---

### 2026-11-25 — Abstract types stay hash paths — agreed

**Decision.** An abstract type is a path through the hash of the term that holds the module
(`#h.t`), as in p31. A functor's result gets its identity the same way: from the hash of the
term that applies it.

**Why.** It needs no new mechanism, and content addressing already gives the useful sharing:
identical applications are one term. Generative functors (a fresh type per application, even
for equal text) would need minting, which p36's harness does not have.

---

### 2026-11-25 — Type functions and applications, β on construction — made alone

**Decision.** A parametric manifest is `Fun(n, body)`, de Bruijn. An applied constructor is
`Ap(head, args)`, built through `Ty.ap`, which reduces a `Fun` of matching arity at once. An
abstract constructor (`Ap` of a path or of a rank variable) is invariant in its arguments.

**Why.** Reducing at construction means every other part of the checker meets either an
abstract `Ap` or the type a manifest stands for, never a redex. Variance would need
annotations in sigs; invariance is sound and was enough for maps and sets.

---

### 2026-11-25 — A functor's parameter is decided from its annotation as written — made alone

**Decision.** `\O: S. e` binds a module (a term variable plus an open) exactly when `S` is a
written `sig { … }` or an alias of one. The pipeline (linking) and the checker decide it the
same way, so they agree on de Bruijn indices.

**Why.** Linking has to know whether `O.t` is a path through a parameter before any type is
checked. Inference over whether a parameter is a module is out of scope.

---

### 2026-11-25 — Applying a functor substitutes per component, not per head — made alone

**Decision.** `F M` replaces each `HOpen(0).l` in `F`'s result with what `M`'s strengthened sig
says `l` is, not with a path through a head chosen for `M`.

**Why.** One rule covers a module named by hash, an opened module, a functor's own parameter
(a functor applying another to its parameter) and a transparent component. A component that has
no name outside is marked, the same avoidance `open` already does.

---

### 2026-11-25 — `Opaque(0)` keeps its hash tag — made alone

**Decision.** An opaque type with no parameters hashes as before p37; `Opaque(n)` for n > 0,
`Ap`, `Fun` and `Pi` get new tags.

**Why.** Records and seeds from p36's runs keep their hashes.

---

### 2026-11-25 — Revised: a bare named type also binds a module — made alone

**Decision.** Replaces "decided from its annotation as written" above. A lambda binds a module
when its *linked* annotation is a sig or a bare named type (`Data(#h or free, [])`,
`Ty.module_binder`). Pipeline and checker apply this one predicate to the same linked
annotation. When the name turns out not to be a sig (`\c: Color.`), the checker gives the
body an empty open, and the lambda checks as before.

**Why.** A helper in `collections/map/` reaches `collections/Map` as an open name, which is
wired only after linking. The linker cannot know then that `Map` is a sig, so deciding by "is
it an alias of a sig" made `\M: Map.` an ordinary variable there. Recording the decision in
the linked term instead would touch about 80 match sites. The cost of the predicate: a term's
hash changes only where a lambda annotated with a named type sits inside an `open` and
refers to it.

---

### 2026-11-25 — A strengthened constructor keeps its arity — made alone (a bug)

**Decision.** Strengthening a module named `#h` turns its opaque `type map v` into
`type map a = #h.map a` (a `Fun` around the applied path), not the bare path `#h.map`.

**Why.** Sig matching counts a witness's parameters, and a bare path has none, so `IntMap`
failed to match a `Map` sig declaring `type map v`. Found by trying phase 9's workload shape
before a run.
