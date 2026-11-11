# p25 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Substrate-design commitments that
generalize beyond this prototype migrate to `docs/design/`; entries here are
prototype-scoped.

---

### 2026-11-11 — The e-summary is the open-term representation

**Decision.** p23's erased level is replaced by Maziarz et al.'s e-summary:
a `Structure` (every variable an anonymous `SVar`; each λ holds the position
tree of its own occurrences) and a `VarMap` (free name ↦ position tree). The
pipeline is text → cst → syntax tree → named → e-summary → linked → value,
with structure as a projection of the e-summary. The linker reads the
e-summary, not the named AST.

**Why.** The varmap's keys are exactly the names a context is asked for, so
linking becomes an operation on the representation rather than a walk over
names. p23's erased level was a projection nothing consumed.

---

### 2026-11-11 — Names merge only at the linked level

**Decision.** The named AST keeps every name. The e-summary drops bound names
only, which is the paper's representation, and keeps every free name as a
varmap key. A linked term is the same structure with the varmap's keys
rewritten to `Ref(h)` or a residual `Free(x)`. Names bound to one target merge
into one entry whose position tree is the union of theirs. So `f x y` and
`f x x` with `x, y ↦ one` are distinct up to and including the e-summary, and
one object at linked.

**Why.** The user asked for this explicitly after it was raised during the
build. The linked hash is what dependents read, so merging there is what makes
it a pure "what does this compute against" key. The author's names survive at
every level before it. p22 kept one link entry per slot and never merged.
Tested by `names merge only at linked`.

---

### 2026-11-11 — Step 1 only; λ is transparent to position trees

**Decision.** This is the O(n²) algorithm of §4.6, the one Fig. 1 draws.
`PTJoin` tags (§4.8) and XOR-combined map hashes (§5.2) are not built, and
hashing streams the whole e-summary. Position trees are n-ary,
`Here | Kids(list(option))`, and get a node only at nodes with two or more
children (App, If). λ has no position-tree node, exactly as the paper's
`PosTree` has no Lam constructor.

**Why.** At a few hundred nodes complexity does not matter. `PTJoin` tags
would make the trees unreadable, and readable trees are the point of the
diagrams. Generalising PTLeftOnly/RightOnly/Both to n children is needed for
`if`.

---

### 2026-11-11 — Worktree = p23 canvas; slim, diagram-first interface

**Decision.** A worktree is p23's canvas: a band of cells plus a declared
context of live, pinned and rename entries. The code keeps p23's `canvas` name
in `Workspace`. The interface drops p23's store-graph canvas (columns,
stacks, trails, fades, layers). In its place are worktree bands with
editable contexts, a joined-VarMap table per worktree, one card per cell
drawn as Structure | VarMap, and an inspector that redraws the selected cell
as Fig. 1.

**Why.** Chosen by the user. The question is the representation and how it
looks. p23's graph answered a different question, convergence across levels,
and carrying it would have doubled the interface.

---

### 2026-11-11 — Varmap is a level; the ladder shows sharing, not a graph

**Decision.**
- The e-summary's varmap is stored as its own level, with a `vars` arrow
  beside `shape`.
- Sharing is shown as a ladder: rows are levels, columns are cells, bars
  are classes.
- Merges and splits are marked against each level's nearest shown ancestor
  and explained on demand.
- The empty varmap and failures are not classes.

**Why.** The user asked for p23's view of what shares what, without the
overwhelm. Structure and varmap are the two halves of the e-summary, and
only with both as rows does the ladder show which half two cells differ in.
A bar for "closed" or for "failed the same way" is trivial sharing and
drowns the real bars.
