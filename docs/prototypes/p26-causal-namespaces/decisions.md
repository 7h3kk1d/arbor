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

---

### 2026-11-18 — Translated histories keep empty commits

**Decision.** `causal_map` stays one commit per commit. A text commit that changes nothing at a
higher level (the reformat of `lib/double` at named) is kept there as an empty commit, whose
value equals its parent's value. The interface labels it (`⟲ @2 +1 · empty`) and does not drop it.

**Why.** The translated history is a faithful image of the authored one. Every level has the
same commits with the same messages, so a commit means the same thing at every level, and a
column lines up across levels without any mapping. Dropping empty commits would make a
named commit stand for several text commits and lose messages at that level.

**Consequence.** In a nested tree a higher level does not converge where the text commit was
empty there. The root holds `lib`'s causal, and that causal gained an empty commit. "Same code at
this level" is a comparison of head namespaces, not of causal hashes (finding 1).

---

### 2026-11-18 — cst and syntax tree are levels of their own

**Decision.** The lifted `named` arrow is split into `parse`, `strip` and `desugar`, each
lifted pointwise. Namespaces and causals now exist at six levels: text, cst, syntax tree,
named, linked and value. A text entry is only text; its cst is a translation.

**Why.** With one combined arrow, expanding a text term showed `→ parse` to a cst that was
not a level anywhere else. Making every pipeline step a level makes the picker match the
pipeline. It also shows where a layout-only edit stops mattering (finding 11).
