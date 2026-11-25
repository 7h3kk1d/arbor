# p31 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Prototype-scoped; substrate-level commitments
migrate to `docs/design/`.

---

### 2026-11-24 — Total bidirectional typing with marks (the marked lambda calculus)

**Decision.** The checker is bidirectional and total: every subterm that is wrong is wrapped in
a mark and given `?`; nothing is rejected. Marks are part of the `typed` object, so they are
hashed and cached with it.

**Why.** The user proposed it (2026-11-24). It is arbor's commit-and-report posture applied to
types, and it answers the open question p9 left (its `Ill_typed` rejected ingest, against Zhao
et al.'s totality result; see `docs/related-work/02-structure-editors.md`).

**Consequence.** No unification: unannotated parameters are `?`, and System F is explicit.

---

### 2026-11-24 — Merge conflicts, wiring clashes and broken references are typed holes

**Decision.** At `linked`, a conflict term becomes a hole holding every side (each linked), a
name wired to a clash becomes a clash hole, and a name bound to a failed term becomes a broken
hole. Holes have type `?`, or the sides' common type for a conflict that agrees; they evaluate
to an indeterminate value only if reached.

**Why.** p30 failed the whole term at `linked`, and every term using it. With a total checker,
a hole is the natural home for "undecided": the user asked for "typed holes for conflicts".

**Consequence.** Values may be indeterminate; tests that asserted a failure now assert an
indeterminate value. Cycles and parse errors are still failures.

---

### 2026-11-24 — System F and first-class modules both, in this prototype

**Decision.** Explicit System F (p13) and p17's translucent modules (`struct`, `sig`, `:>` with
width, projection, local `open`) are in p31, not deferred.

**Why.** The user wants both soon (2026-11-24), and the module design interacts with wiring and
hashing, which only this substrate can test.

---

### 2026-11-24 — Abstract types are hash paths, not mints

**Decision.** A module reached by a ref `@h` exposes its opaque type `t` as the path `@h.t`. Its
type is strengthened at the ref, so clients may write `M.t` and project freely. Local module
expressions use `open e as M in b` (paths `%openN.t`, marked if they escape).

**Why.** After wiring, a module name is a content hash and terms are pure, so the hash names the
abstraction: applicative by content, with no minted identity and no top-level `open` gesture
(p17 minted an `Abstract` per open, in the hashed bytes). This is a choice between generative
and applicative abstraction, made here for the simpler one; whether arbor ever needs
generativity is an open question.

---

### 2026-11-24 — Compile to per-term, content-addressed stack code; run on a VM

**Decision.** `typed → code` erases types, converts closures (explicit capture lists), and
emits structured stack code; a ref compiles to `Global(code hash)`. `code → value` runs it on a
VM. A reference interpreter on typed terms exists for differential tests only.

**Why.** The user asked for "whatever limited form of compilation makes sense". Per-term code
objects keep compilation a level like the others (content-addressed, memoised per hash,
incremental for free); closure conversion and erasure are the parts that change representation
without needing an optimiser.
