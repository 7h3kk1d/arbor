# p29 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Prototype-scoped; substrate-level commitments
migrate to `docs/design/`.

---

### 2026-11-20 — A graft is a hashed entry kind, not a naming convention

**Decision.** `Namespace.entry = Term | Child | Graft`, with `Graft` tagged in the hash.

**Why.** "This directory is a dependency" should be a fact about the tree. Checkout sealing and
fetch skipping then key off it, not off a name like `deps/`.

**Consequence.** The same causal under `Child` and under `Graft` gives two different namespaces.
A patched dependency stays a `Graft`. Translation, diff and merge treat the two alike.

---

### 2026-11-20 — Transitive dependencies are nested grafts

**Decision.** Each library pins its own dependencies inside its own tree (`deps/base`), as npm's
nested `node_modules` does. The alternative, open names filled by the consumer (peer
dependencies), was not built.

**Why.** Pinned dependencies (#13): a library's pin is part of its content, so no consumer
changes it silently. Overriding a pin is an explicit re-graft inside the dependency, which makes
a commit.

---

### 2026-11-20 — Registry: one causal per package; tags are graft slots in an index

**Decision.** A package's versions are successive changes on its own working tree, so v1 → v2 →
v3 is an ancestry relation. The index tree holds `pkg/version` and `pkg/latest` as graft slots.

**Why.** Upgrading has to be a fast-forward or a rebase, which needs ancestry. Tags as slots are
hashed and fetchable, and the index's history doubles as a publish log.

---

### 2026-11-20 — A store per party; only text-level objects travel

**Decision.** Parties (registry, app, teammate) have separate stores and fetch by hash, under
limits on history depth and whether to enter grafts. Each object is verified. Derived levels
are recomputed locally.

**Why.** Shallow checkout, withdrawal and "who can serve this" have to be observable, not
simulated.

---

### 2026-11-20 — Every edit is a commit; change ids live in a private oplog

**Decision.** jj's working-copy-as-commit. An edit snapshots against the change's base (an
amend), `new_change` closes the change lazily, and `undo` steps back through versions. Change
ids sit outside the hash, in a per-party, unhashed, unfetched log of `New`, `Rewrite` and `Drop`
entries.

**Why.** The user wants no separate commit gesture, with snapshots kept but out of the history.
Keeping ids out of the hash keeps content convergent: replaying the same patch gives the same
commit.

---

### 2026-11-20 — Merges are convergent

**Decision.** Parents are sorted, conflict sides are sorted, and every merge rule is symmetric,
so merge(a, b) = merge(b, a).

**Why.** Many concurrent agents merging the same pair should agree on the result.

**Consequence.** Nothing records which side was "mine". The question is also noted in the
Notion Arbor Ideas database.

---

### 2026-11-20 — Text conflicts are kept, and lifted level by level

**Decision.** When both sides changed a term differently, the merged entry is always
`Conflict(L_text, {base, sides})`. Each arrow lifts a conflict: map every side, collapse when
all agree, otherwise `Conflict` at the next level. A conflict still present at named fails
linking.

**Why.** An earlier draft compared terms at a chosen level and kept the smaller text hash when
they were equal there. That silently dropped one side's comments. The user ruled that out:
the text node stays conflicted, and there is no conflict at the AST if both sides parse to the
same AST.

**Consequence.** The merge takes no level parameter. How deep a conflict goes can be read off
the levels.

---

### 2026-11-20 — Conflicts take jj's form: adds − removes, absent sides, simplification

**Decision.** This replaces the representation in the previous entry (a base plus a list of
sides).
- A conflict is `{adds, removes}` with one more add than remove, both sorted. Each term is a
  term hash or absent.
- A merge of ours and theirs over base is `ours + theirs − base`. A conflicted side contributes
  its own terms, and the sum is simplified by multiset cancellation.
- It resolves when one add remains, or when every side made the same change.
- `Pipeline.lift` maps every term to the next level and simplifies there.

**Why.** Three gaps in the first version:
- delete vs modify needed a stand-in failure object;
- merging a conflict again lost its base;
- rebasing an unresolved conflict would grow it.

jj's representation fixes all three, and its documented simplification (`C + (B − A)` moved
from C onto D is `D + (B − A)`) holds as a test.

**Consequence.** Lifting now resolves wherever the three-way algebra resolves *to a term*, not
only where every side agrees, so a reformat-only side yields to a meaningful change at the
syntax tree. It never resolves to absence. A deletion against an edit stays a conflict at every
level, even when the edit is only a reformat: existence is decided at text, by the merge (user,
2026-11-20). When simplifying would leave only `∅`, the lifted conflict is kept unsimplified. There is
no conflict entry kind: jj moved away from per-path conflict entries to tree-level conflicts,
and the object is enough to recognise one. A resolution is an ordinary edit, recorded in the
oplog as a version of the change.

---

### 2026-11-20 — Squash, and drop if empty

**Decision.** `Working.fold` folds a commit into its parent: the child's tree, the parent's
message and parents. It is built like any snapshot, so a result equal to the grandparent *is* the
grandparent, and the parent drops out. `Change.squash` folds the change in progress into the
change below. `Change.squash_graft` folds a dependency's newest patch into the one below. Both
record `Rewrite` or `Drop` in the oplog.

**Why.** Resolving a conflict in a rebased patch happens in a later change, so it stacks: the
result was `comments@v3 + 2 patches` whose content equalled v3. That is jj's `squash` and
`--skip-emptied`.

---

### 2026-11-20 — Change ids go in the commit (reverses "change ids live in a private oplog")

**Decision.** `Causal.Commit({value, msg, change, parents})` hashes the change id. Every commit a
snapshot makes, nested ones included, carries the change's id. Pick and fold keep the id of the
commit they rewrite. A merge commit's id is `merge(<sorted parent ids>)`. `""` is anonymous. The
oplog keeps the evolution only (`New`, `Rewrite`, `Drop`, undo). Membership is
`Store.change_of`, read off the commit.

**Why.** A side table keyed by a hash describes every event that produced the hash, and
convergent content makes such collisions routine (user, 2026-11-20). The change id identifies
an event, so it belongs in the object.

**Consequence.** Identical changes made independently no longer deduplicate. A replay of the
same commit, and a merge of the same pair, still do. Change ids travel with fetches.

---

### 2026-11-20 — Conflict labels are derived from history, not stored

**Decision.** `Labels.for_conflict` walks first parents to the commit that introduced the
conflict at that name, then names each term by the parent holding it (a registry version, or the
commit's change and message), the merge base for a merge's removes, and the commit's own change
for a rebased one ("rebase destination", "rebased change", as jj words them).

**Why.** jj stores labels in the commit. A table keyed by the conflict's hash would describe every
event that produced it. Derived from the history being viewed, a label can't go stale. The
embedded change id is what lets a rebased commit name itself.

---

### 2026-11-20 — Names resolve upward to absolute paths; packages are closed (reverses p26's scope)

**Decision.** Two levels go between named and linked.
- `resolved`: a free name is looked up from the term's directory upward to the package root,
  and rewritten to a package-rooted path. Unresolved names stay as written.
- `absolute`: those paths are rooted at the app by prefixing each package's paths with its
  graft path.

Linking runs from resolved, per package. A package (a graft, or the app) is the boundary:
lookup never leaves it.

**Why.** p26's downward-only rule made a term in a new directory unable to see the app's
`deps/` (user, 2026-11-20). A layer of absolute paths, with short names as an editing and
diffing convenience, is the user's framing. Rooting it at the app, as a translation of
package-relative trees, keeps a package one object wherever it is grafted.

**Consequence.** Directories of your own code are no longer compositional above named; packages
are. Fill-by-user is subsumed within a package and not allowed across one. A package's free
names are visible breakage.

---

### 2026-11-20 — A name crossing a missing slot is unavailable, not free

**Decision.** In `link_terms`, a qualified name whose path crosses a slot this store does not
hold fails the term (`unavailable: x`). It does not stay `Free` for an outer scope to fill.

**Why.** Finding 5: otherwise a shallow store silently binds a dependency's names to the app's
version of them.

---

### 2026-11-23 — Editing a dependency makes a patch commit on its own history

**Decision.** Opening a graft changes nothing. The first edit inside it makes a commit on the
package's own causal whose parent is the pinned version, and the slot stays a `Graft` of that
commit. Later edits in the same change amend it. Detaching a dependency into your own
directory, or making it read-only, are not defaults; if they exist, they are explicit steps.

**Why.** It is what nested shape does for every directory with history, so a dependency is not
a special case. It makes an upgrade a rebase: patches replay onto the new version, a patch
upstream already contains drops out, and a surviving one keeps its change id (user,
2026-11-23: "the most correct" of patch / overlay / detach / read-only).

**Consequence.** A patched dependency is a fork: its slot no longer equals the registry's hash,
and the label says so ("comments@1.1.0 + 1 patch"). The alternative, an overlay kept in the
app's own history that leaves the dependency byte-identical to the registry, is not built.

---

### 2026-11-23 — One action sets a dependency's version; merges decide dependencies by version first

**Decision.** Adding a dependency and moving it (newer or older) are one action,
`Change.set_version`: it replays the commits after the release the slot sits on onto the
chosen version (git's `rebase --onto`). Choosing a package you already have moves it rather
than overwriting it; dropping your patches is remove, then add. Merging a dependency slot both
sides changed compares releases first: one side moved → that version with the other side's
patches replayed; both moved differently, or one removed it → a version conflict. Same release
→ the dependency's histories are merged.

**Why.** Overwriting a patched dependency lost the patches silently, and fast-forwarding let one
side's upgrade undo the other's downgrade silently (user, 2026-11-23). Deciding by version and
not by ancestry is symmetric, so merges stay convergent.

**Consequence.** A version conflict is a conflict object whose sides are dependency commits,
held in the slot as a `Graft`; it is resolved by taking a side. The merge needs to know releases,
so `Merge.merge` takes `~release` (the registry's view); without it, dependencies merge by
history as before.

---

### 2026-11-23 — A dependency merges like `git pull --rebase`, against everything published (revises the entry above)

**Decision.** *Upstream* is every commit the registry ever published for a package: its
histories, released or not, listed or not (`Registry.upstream`). A dependency commit's
*upstream point* is the newest upstream commit under it; the commits above it are its patches.
When both sides changed a dependency slot: same point, or only theirs moved → keep theirs and
replay my patches on top; only mine moved → keep mine and replay theirs; otherwise (both moved
differently, an unknown point, a removal) → a version conflict. Moving a version replays the
patches above the upstream point. Labels read every tag the index ever held.

**Why.** Asking the current index which release a commit sits on made unlisting change merges
(a side review): an unlisted package had no releases, and merges fell back to fast-forwarding,
which can undo a downgrade. Like git's upstream branch, the published histories only grow. The
user asked for `pull --rebase`: a dependency stays one line, a point plus patches.

**Consequence.** Patch vs patch on the same point is ordered, mine on top of theirs, so merging
a into b and b into a give the same content but different dependency commits. This is a
deliberate exception to "merges are convergent", for dependency slots only; the merge commit
still records both parents, and if the two orders meet later the duplicates pick to nothing and
drop out. No merge commits inside dependencies.

---

### 2026-11-23 — The registry is one tree: `packages/` and `index/`

**Decision.** The registry party holds one working tree in the nested shape: `packages/<pkg>/`,
whose directory causal is the package's line (develop adds a commit to it), and
`index/<pkg>/<version>`, graft tags onto that line. The table of package tips that lived
outside the store is gone.

**Why.** Upstream ("everything the registry ever published") was read from an OCaml table of
tips, so other parties got it through a shortcut, not through content they had fetched (user,
2026-11-23: the registry should be nothing special). Now it is `upstream_in(st, root)` over the
registry's tree and its history, which any party that fetched the tree can compute.

**Consequence.** A package's line is a directory's history inside a bigger tree: its commits
come from registry changes, one per change that touched that package. Package commit hashes
changed (nothing depends on them). Unlisting is removing `index/<pkg>`, an edit like any other.

---

### 2026-11-23 — Each package in the registry is a graft of its line

**Decision.** `packages/<pkg>` is a `Graft` holding the package's line, not a plain directory.
Developing a package unfolds the graft and edits inside it, so each development commit is a
commit on that line (the same mechanism as patching a dependency).

**Why.** As plain directories, the whole registry was one package: every term resolved names up
to the registry's root, so a package could see names outside itself, and each of the
registry's commits was a different package, so nothing was shared. Linking the registry's tree
took ~0.9 s natively and froze the UI's tree view (user, 2026-11-23). A graft is a package
boundary: names resolve within it, as when a consumer grafts it, and its linked form is shared
by every registry commit. Linking now takes ~0.09 s.
