# p26 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Substrate-design commitments that
generalize beyond this prototype migrate to `docs/design/`; entries here are
prototype-scoped.

---

### 2026-11-18 — A namespace is parameterized by what a child slot holds

**Decision.** `Namespace('a, 'c) = Map Name (Term('a) | Child('c))`. The store records `'c` as
the namespace's child sort (`ChildTree | ChildCausal`) and hashes it.

**Why.** The aim is to think about a namespace without causality. Unison builds history into
every level, and git only at the root. Making the child slot a parameter gives both, plus a
history-free tree, from one type.

**Consequence.** Three working-tree shapes (`plain`, `rooted`, `nested`). A namespace cannot
mix child sorts. The same entries under two sorts are distinct objects.

---

### 2026-11-18 — Causals are linear, and the message is hashed

**Decision.** `LinearCausal('x) = Init | Commit('x, msg, #parent)`. The hash covers value,
message and parent. There is no author, time or merge.

**Why.** It's the simplest causal that answers the question. Hashing the message matches git.
Unison keeps messages out of the hash; that is recorded as an open question.

**Consequence.** The same edit from the same parent with a different message is a different
commit. `Init` is tagged by level, so `Init@text ≠ Init@value`.

---

### 2026-11-18 — Only text is authored; every other level is a translation

**Decision.** Working trees commit text namespaces and causals only. Named, linked and value
namespaces and causals come from `Translate.at`, memoised and recorded as edges. `causal_map`
maps commit by commit, preserving length and messages.

**Why.** It keeps the authored record minimal and makes "the AST over time" and "the values
over time" a translation of the text history rather than a second record.

---

### 2026-11-18 — Scope is the term's own namespace and below; unresolved names stay open

**Decision.** A free name resolves to a sibling, or by a `/`-qualified path to a term below.
Nothing resolves upward. A name that does not resolve stays `Linked.Free`. Whoever links to an
open term fills it, through p23's `instantiate`.

**Why.** Downward-only lookup means every subtree translates on its own, and its translation is
the same object wherever it sits, which a subtree needs if it is to be mounted later. Leaving
names open (rather than failing) keeps the subtree usable by a parent that supplies them.

**Consequence.** No unqualified use of a child's names, and no import. Filling an open term
comes from its user, which is upward in the tree, but only by instantiation, never by lookup.
