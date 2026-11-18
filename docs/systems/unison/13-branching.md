# Unison — The branching model

**Status:** Source read @ `db60ce2`, schema 26. `[source-verified]` unless tagged. Extends
`03-namespace-and-history.md` §"Causal" (the history DAG) and `08-merge-and-branching.md` (which
covers merge and treats branching only in passing). Written because understanding conflicts turned
out to require understanding branches first.

## A branch is a pointer to a tree of pointers

`project_branch.causal_hash_id` is a single causal-hash id — exactly a git ref. The `ProjectBranch`
record carries no tree at all (`ProjectBranch.hs:14-22`: `projectId, branchId, name, parentBranchId,
isMerge, isUpdate, isUpgrade`).

What it points at is a `Causal` whose value is a namespace node whose **children are themselves
causals**:

```haskell
data Branch0 m = Branch0
  { _terms :: Star Referent NameSegment,
    _types :: Star TypeReference NameSegment,
    -- | Note the 'Branch' here, not 'Branch0'.
    -- Every level in the tree has a history.
    _children :: Map NameSegment (Branch m), ... }
```
`Branch/Type.hs:99-121`. And the *namespace* hash commits to each child's *causal* hash
(`Convert.hs:415-418`), so:

**Every namespace node has its own independent history, and touching a leaf changes the hash of
every node above it.** Writes cons a new causal at each modified level (`consBranchSnapshot`). This
is why `squash` has to recurse over the whole tree, and why a change deep in `lib` shows up at the
root as one opaque step.

Users meet the per-node history in exactly three places: `history lib.base` walks *that node's*
chain; `reset`/`fork` onto a sub-path clobbers that subtree's history and conses only its ancestors;
and a bare `reset` after `deprecated.cd` resets where the cursor is, not the branch.

### Two hashes, two types

Simplified, as pseudo-types (the real `Namespace` also carries patches and per-term metadata):

```
record Namespace {                     -- Branch0: one level, content only
  terms    : Map Name (Set TermRef)
  types    : Map Name (Set TypeRef)
  children : Map Name CausalHash       -- a child's Causal, not its Namespace
}
record Causal {                        -- one history entry for one level
  value   : BranchHash                 -- = H(Namespace)
  parents : Set CausalHash             -- earlier Causals of the same level
}
-- Branch = Causal wrapped around Branch0; a project branch head is one CausalHash.
```

`BranchHash` answers *what does this level contain*; `CausalHash` answers *which point in this
level's history is this*. The same content reached by two histories has one `BranchHash` and two
`CausalHash`es. The types alternate going down: head → Causal → Namespace → (child) Causal →
Namespace → …, and each Causal has its own `parents`.

An edit to `lib.base.map` conses one new Causal per level on the path, leaf first:

```
cb' = Causal { value: H(base'), parents: {cb} }
cl' = Causal { value: H(lib'  = {base ↦ cb'}), parents: {cl} }
cr' = Causal { value: H(root' = {lib ↦ cl', app ↦ ca}), parents: {cr} }   -- app reused by hash
```

### Compared with git `[inferred — git from its object model, not a source read]`

| | git | Unison |
|---|---|---|
| content node | `Tree` | `Namespace` (`Branch0`) |
| history node | `Commit {tree, parents, author, message, …}` | `Causal {value, parents}` — no author, time or message |
| a directory entry points at | the child's **tree** hash (content) | the child's **causal** hash (history) |
| where history exists | root only | every level |
| `log`/`history` of a subpath | `git log -- p` filters root commits by whether `p`'s tree hash changed | `history p` walks `p`'s own chain |
| squash | rewrites commits only; trees have no parents | `squashCausal` recurses, emptying `parents` at every level |

Git's one exception is the submodule: a tree entry of mode `160000` (a gitlink) holds a **commit**
hash, so the parent pins a point in the child's own history. Unison's `children` is a gitlink at
every level, made automatically — every edit conses a "submodule commit" at each level from the edit
to the root. What git offers as an opt-in for embedding another project, Unison makes the only shape
a namespace has.

### Grafting a causal at any path

Because a child slot holds a Causal, the user-facing operation is "put this history here."
`fork` (alias `copy.namespace`) takes a causal hash as its source:

```haskell
ForkLocalBranchI (Either ShortCausalHash BranchRelativePath) BranchRelativePath   -- Input.hs:167
```

and the handler drops the resolved `Branch` into the destination whole —
`Cli.updateAtM description dest (const $ pure srcb)` (`HandleInput.hs:513-527`). So
`fork #abc123 vendor.json.v2` installs that causal *with its history* at an arbitrary path and
conses one new causal at each ancestor. `history vendor.json.v2` then shows the grafted project's
own chain. `reset #hash [/branch]` and `history`/`reflog` expose causal hashes the same way;
`BranchHash` stays mostly internal.

Three limits, from source only `[not run]`:

- **The hash must be local.** `resolveShortCausalHash` looks only in the local codebase; a remote
  project's causals arrive first through `pull`, `clone` or `lib.install`.
- **It repoints.** An existing destination's history is replaced, not merged, and survives only in
  the reflog (see the cons-vs-repoint table below).
- **Outside `lib` a graft is your code.** `update` propagates into it and edits are allowed;
  only the `lib` segment is excluded (`08-merge-and-branching.md` §"`lib` is a magic name
  segment"). Grafting is general; pinning is a property of one path.

`lib.install` is the same mechanism with the destination fixed to `lib.<fresh name>`
(`Cli.updateAt … (\_empty -> libBranch)`, `InstallLib.hs:102`). A remote install keeps the
library's history; `lib.install.local` squashes first (`InstallLib.hs:152`).

### Unison's own documentation of this

None of it is in user-facing docs in the repo; what exists is design notes and a format spec under
`docs/`:

- `docs/codebase-editor-design.markdown` (added 2018-09) — the five-operation algebraic spec of
  `Causal` that the source later copied into `Causal/Type.hs`. Note the drift: this doc says `merge`
  is *associative and commutative*; the source comment says *commutative (but not associative)*.
- `docs/branchless.md` (added 2019-04) — the design that introduced per-level history:
  `data Branch' m = Branch' (Causal m Namespace)` with `children :: Relation NameSegment (Branch' m)`,
  and sketched commands `fork <someurl> thing`, `fork Foo /outside/Foo` — grafting at any path was
  intended from the start. Its own aside, "There's no history for `sqrt`!", marks that history is
  per-namespace, not per-definition.
- `docs/repoformats/v2.markdown` (added 2021-05) — the SQLite format: `causal(self_hash_id,
  value_hash_id)`, `causal_parent`, and `branchChildLookup :: Vector (BranchObjectId,
  CausalHashId)`, *"a `CausalHashId` which points to the history of the child."* The clearest
  statement of the per-level design in Unison's own words.

## The causal, precisely

A causal hash is SHA3-512 over **the namespace hash followed by the sorted parent causal hashes**
(`Hashing/V2/Causal.hs:12-18`) — and nothing else. No author, no timestamp, no message, no branch
name. Two consequences:

- **History is content-deduplicated.** Redoing the same edit from the same parent yields the same
  causal hash; `saveCausal` is `ON CONFLICT DO NOTHING` and skips writing parents when the row
  already existed.
- **Who/when/why live outside the DAG** — in `project_branch_reflog` (time, reason) and, since
  schema 23-26, `history_comments` (a signed, syncable comment).

Parents are a **set** at every representation. More than two is representable and storable but
nothing in UCM produces one: `Branch.mergeNode` is explicitly binary, `Causal.one` and
`squashCausal` produce zero, `cons` produces one.

## Every command that moves a branch head

Two chokepoints, `Queries.insertProjectBranch` and `Queries.setProjectBranchHead`, and **both
unconditionally write a reflog row**.

The distinction that matters is **cons vs. repoint**. A cons adds a `causal_parent` edge, so the old
state stays reachable through history. A repoint does not, so the old state survives *only* in the
reflog.

| | effect on the head | new parent edge? |
|---|---|---|
| `branch`, `branch.empty` | new row at the source's causal (or the empty causal) | no |
| `switch` | unchanged — only `most_recent_branch` and `last_accessed` | no |
| `fork`, `reset`, `branch.squash`, `sync.from-*` | **repoint** | **no** |
| `update`, `delete`, `move.*`, `alias.*`, `lib.install`, `builtins.merge` | cons | yes |
| `merge` (success) | cons a **two-parent** merge node | yes |
| `merge` (fast-forward) | repoint to the other side | no |
| `pull` | as merge; `pull.without-history` conses a snapshot ignoring the LCA | mixed |
| `push` | nothing local — only `project_branch_remote_mapping` | no |
| `undo` | repoint to the parent; refuses past a merge or the start | no |
| `delete.branch` | row deleted; children reparented to the grandparent | no |

**`reset` is a repoint, and that is the whole hazard.** No `causal_parent` row links the pre-reset
head to the post-reset head, so `history` cannot find it. Only `reflog` can — and the reflog display
shows only the *destination* of each move, so recovering "just before the merge" means picking the
row *below* the merge row. `from_root_causal_id` is written on every head move and never displayed
for project branches.

## Temporary branches: a failed operation becomes a branch

Three tables, one pattern. `sql/017`'s comment is the clearest statement: *"We put you on a new
'update branch' whenever an `update` fails (from a non-update branch)."*

| table | created by |
|---|---|
| `merge_branch` | a merge or pull whose result doesn't typecheck |
| `update_branch` | an `update` that doesn't typecheck, **or a `delete` that would break dependents** |
| `upgrade_branch` | a failed `lib.upgrade` |

Being on one changes six things: the prompt gains a `🧩`; the scratch file is diffed against the
*parent* branch rather than the current one (`Load.hs:107-118` — because dependents have been pulled
out of the namespace, they would otherwise all look new); the slurp message says "and complete the
merge"; `update` *finishes* the operation instead of starting one (merging into the parent and
deleting the temp branch); `upgrade` is refused; and unique-type GUIDs are recovered from the parent
so re-saving a type doesn't mint a fresh one.

Nothing tracks a stranded temp branch. Abandon it and it sits in `branches` forever with no marker —
the `🧩` disappears the moment you switch away.

## LCA

A recursive CTE that materializes the **complete** ancestor closure of both sides, intersects them,
and keeps the maximal elements (`Queries.hs:2307-2345`). There is **no early termination** — it walks
both histories to the root even when the LCA is one step back. The in-memory version
(`Causal/Type.hs:96-127`) is a bidirectional BFS that stops when the frontiers touch; the SQL one is
not.

With criss-cross merges there can be several maximal common ancestors and `LIMIT 1` picks
arbitrarily. `[inferred]` — latent nondeterminism, not a crash.

**No common ancestor** is not an error: the LCA is treated as the *empty namespace*, so every
definition on both sides looks added and the merge becomes a two-way add/add. That is why merging
unrelated histories produces conflicts on every shared name rather than a refusal.

## Squash

`squashCausal` recursively rebuilds the tree with `parents = mempty` at every level, preserving
terms, types, patches and metadata verbatim. It must recurse because a child's causal hash is part of
its parent's namespace hash. Results are cached in `squash_results`, keyed by the **namespace** hash
(correct — squashing depends only on contents).

Called by exactly two things: `branch.squash`, and `lib.install.local`, so an installed local
dependency doesn't drag its history into your `lib`. With an existing destination it *repoints* to a
parentless causal, orphaning whatever was there.

## Push and pull are asymmetric

**Push refuses on divergence.** `wouldNotBeFastForward` is `not <$> Queries.before remote local`, and
it returns "refuse" if either hash is unknown locally. The actual write is a compare-and-set against
the expected remote head.

**Pull merges on divergence** — it computes the LCA and calls the same `doMerge`, so `pull` can leave
you on a `merge-remote-…-into-…` temporary branch with conflicts in your scratch file. It never
refuses and never force-resets.

Remote mappings walk *up* `project_branch_parent` looking for the nearest ancestor with a mapping
(`Queries.hs:3529-3596`), returning a depth; at depth > 0 only the remote *project* is inherited, not
the branch. That is why a fresh topic branch knows where to push but derives its own remote name.

## What `history` does not show

- **Anything past a merge.** `MergeTail` lists the parent hashes and stops. `undo` likewise refuses
  with `CantUndoPastMerge`. A merge is a wall in both directions.
- **Anything before a `reset`, `fork`, or `squash`** — those repoint, so the prior head is not a
  parent and does not exist in the chain.
- **Who, when, or why** — none of it is in the causal.
- **Content diffs.** Each step shows the *name-level* diff only: which names were added and removed.

## For arbor

The load-bearing observation is that **a branch head is a pointer and a namespace is a hashed value**,
which is what makes fast-forward a hash comparison, LCA a graph search, and "is this the same
namespace" free. `03-namespace-and-history.md` already records that arbor's `N`-beside-`Σ` gets none
of these; this file adds the sharper version: *every level of the tree is independently versioned*,
and that single decision is what forces squash to recurse, makes ancestor hashes change on any
descendant edit, and gives sub-namespaces their own history whether or not anyone wanted it.

The second observation is about **cons vs. repoint**. Unison has two classes of head movement with
very different recoverability, and the distinction is invisible in the UI — `reset` and `update` look
equally routine, but only one leaves a trail in history. If arbor's `H` grows branching, this is the
axis to be deliberate about, because the reflog is doing load-bearing recovery work that the DAG
cannot.
