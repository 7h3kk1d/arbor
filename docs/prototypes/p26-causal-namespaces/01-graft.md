# p26 — Design note: grafting a history into a directory

**Status:** Proposed, not built (2026-11-18). A sketch to build from, not a decision.
**Prompted by:** the timeline's `⟲ @k +n` label. In p26 a directory's history can only advance
together with the root, so every root commit reports `+0` or `+1`. A root commit that takes in
several of a directory's commits at once, which is the case the label exists for, needs a directory
whose history moves somewhere else.
**Related:** `../../systems/unison/13-branching.md` §"Grafting a causal at any path" (Unison's
`fork #h path`); `00-scope.md` finding 5 (open terms as the mounting hook);
`open-questions.md` §"Open terms and mounting".

## The operation

```
graft(tree, path, source)      -- source: a causal (or tree) hash, typically another working tree's head
```

It writes `source` into the child slot at `path`, in the draft. Nothing is committed. The next
commit of `tree` records it like any other change to that slot.

In the model's types it is one entry rewrite: `Child(old) ↦ Child(source)` in the namespace that
holds `path`. No new object kinds are needed. The namespace and causal types already allow it.
What is missing is only the gesture: today a child slot can only hold what `Working.commit` built
from the draft.

### Per shape

| tree shape | slot holds | graft a causal | graft a tree |
|---|---|---|---|
| nested | `#Causal(Hist)` | the causal, **with its history** | wrap? or refuse (see below) |
| rooted | `#Tree` | its head's tree; the source's history is not kept | the tree |
| plain | `#Tree` | its head's tree | the tree |

Only a nested tree can hold a grafted history; the others hold content. That is the git-like vs
Unison-like split again: git can only do this through a submodule.

A **sort mismatch** arises when a causal is grafted into a `ChildTree` namespace, or a tree into a
`ChildCausal` one. Taking the head (causal → tree) loses history, which is honest. Wrapping a tree
as a one-commit causal invents a history. The first seems right, and the second should probably be
refused.

## What a root commit then reports

The previous root commit's slot held `lib@k`. After a graft, it holds `source = lib'@j`.

- `source` descends from the old head (`lib@k` is in its parent chain). The root commit reports
  `+ (j − k)` steps of `lib`'s own history, which can now be greater than 1. This is a
  fast-forward.
- `source` does not descend from it (an unrelated or diverged history). The root commit reports
  `↺`. This is a repoint, not a cons. The old `lib` history is no longer reachable from the new
  root commit, though it is still reachable from the root's own parents, so nothing is lost
  from the root's point of view.

The `+n` computation already walks the chain, so the timeline needs no change to show this.

## The draft after a graft

The directory's draft is replaced by the grafted head's content (`Working.draft_of`), marked as
grafted from `source`. Then:

- **No local edits:** the next commit puts `source` in the slot unchanged. No new `lib` commit is
  made, because the namespace equals the head of `source`. `Working.build_hist` already reuses an
  unchanged child's causal, so this falls out.
- **Local edits on top:** the next commit makes a new `lib` commit with `source` as its parent,
  and the root reports `+(j − k) + 1`.

Committing therefore needs no special case. The only new state is which causal the directory's
"previous" is, which is what `build_hist` takes as `prev` per directory. Today `prev` is read
from the current head, and after a graft it must come from `source`. That suggests the draft
should remember, per directory, the causal it was based on: a `base` hash on `Dir`.

## Open terms at the graft point

A grafted subtree is translated on its own (finding 4, compositionality), so its linked and
value objects are the same wherever it sits. Its open names (`lib/scale`'s `factor`) stay open
inside it. The tree that grafts it fills them for its own users, through `instantiate`. So
grafting the same `lib` into two trees with two `factor`s gives one open `lib` and two
instantiated copies, which is the case `00-scope.md` finding 5 anticipates.

Something should list what a grafted subtree needs from its new surroundings, i.e. its
transitive open names, and show which ones the graft point satisfies. The status line already
classifies free names, and this would be the same at directory scope.

## Live or pinned

A graft records one hash: a **pinned** graft. If `lib-dev` moves on, the main tree does not
move with it until someone grafts again. p23's contexts had both live entries (follow a cell) and
pinned ones (`#h`). The live analogue would be a slot that follows another working tree's head.
That is no longer content addressing: a live slot is an editing-layer declaration that is
resolved to a hash at commit time, as p23's live contexts were resolved at link time.

I'd start with pinned only, plus a visible "`lib-dev` is ahead by n" hint on the directory row.
Update then becomes an explicit re-graft, which is the pin / follow / explicit spectrum from
`../../design/04-naming-layer.md`, applied to directories rather than names.

## Divergence

Both sides edited: the main tree committed local changes under `lib`, and `lib-dev` moved too.
Neither head descends from the other, and a linear causal cannot record that both are ancestors.
The options:

- refuse, and say the histories diverged;
- graft anyway and report `↺`, dropping the local `lib` commits from `lib`'s chain (they stay
  in the root's history);
- merge, which needs a causal with several parents. That is out of scope while causals are
  linear (`open-questions.md` §"Merge").

A first build should do the first or the second and record which.

## Interface sketch

- On a directory entry in the draft: **graft…** opens a small picker of other working trees
  (their heads) and any causal reachable from them (their histories). It is pinned by hash.
- The directory then shows `⇐ lib-dev @5` in its header, plus *ahead by n* when the source has
  moved on, and *ungraft* (back to the head's version).
- Timeline: the next root commit's `lib/` row shows `⟲ @5 +4`, or `↺`. The diff panel shows
  `⟲ lib/` with the from/to chain lengths.
- Seed: a `lib-dev` working tree (nested) with four commits on `lib`, plus a step in the main
  script that grafts it. That gives the first `+n > 1` in the demo.

## Tests it would want

- A graft of a descendant reports `+n` with `n` equal to the chain distance. A graft of a
  non-descendant gives `↺` and keeps the old chain reachable from the root's parent.
- Graft, then commit with no edits: the slot holds exactly `source`, and no new `lib` commit is
  made.
- Graft, edit, then commit: the new `lib` commit's parent is `source`.
- Grafting into a rooted tree keeps only the head's tree.
- Compositionality still holds: the grafted subtree's translation equals the translation of
  `source` alone.
- Open names of the grafted subtree are filled by the host's names via `instantiate`, and the
  grafted objects are unchanged.

## What this would test about the model

- Whether `+n` (a fast-forward of a sub-history inside one root commit) reads naturally, which
  is the question that prompted this note.
- Whether a draft needs a per-directory base (`Dir(draft, base)`), which is the first piece of
  editing state below the root.
- Whether pinned grafts plus explicit re-graft are enough, or whether live slots are wanted;
  that is the mounting question in its smallest form.
