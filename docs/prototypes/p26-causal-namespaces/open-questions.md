# p26 — Open questions

Running list. Findings that generalize bubble up to `docs/design/`. Resolved
entries are struck through in place with a date, not deleted.

## Causal

- **Should the message be in the hash?** Unison keeps it out (and author and time), so redoing
  an identical edit from the same parent deduplicates. Here it is in. Which matters more for
  arbor: dedup of agent-made identical edits, or a commit's identity covering its stated
  intent?
- **Merge.** A non-linear causal (a set of parents) is the next step. Unison's is commutative
  but not associative. What does merge mean for a `nested` tree, where every level has its own
  history to merge?
- **Does a translated causal deserve its own hash?** `causal@named` is a cached image of
  `causal@text`. It is stored and hashed like any object, but nothing authored refers to it.
  Would an aspect keyed by the text causal be enough? Finding 1 (the stutter commit) is one
  argument for keeping it: the named history is a different object from "the text history,
  deduplicated".
- **Stutter commits.** Should a translated history drop commits whose value equals their
  parent's value? That would make `causal_map` no longer length-preserving, but it would make
  `nested` converge the way `rooted` does.

## Namespace

- **Can a tree mix child sorts?** Here a namespace is homogeneous. A tree whose `lib` has
  history and whose `scratch` does not would need entry-level sorts. Is that what mounting
  wants (a mounted child is a causal; a local directory is a tree)?
- **Is "the same code" a namespace-hash question?** In `nested` it isn't (finding 1). Should
  arbor's notion of a namespace's identity at a level ignore the history held in child slots?
- **Import / open.** Downward-only scope forces qualification. Is a local `open lib` (a
  rename context, as in p23) the right way to bring a child's names into scope?

## Open terms and mounting

- **Is fill-by-user the right default for a mounted subtree?** Today the user of an open term
  fills it from the user's scope. A mount might instead declare what it supplies, like p23's
  per-canvas contexts.
- **E-summaries as the open-term encoding.** p25's structure + VarMap is another encoding of the
  same open term. Would it let a namespace store its terms open (unlinked) and link only at a
  mount point?
- **Grafting.** Unison's `fork #h path` drops a causal, with its history, into any path. Here a
  `Child` always holds what was committed under it. What is the minimal `Mount(#causal)` entry,
  and does it need its own child sort?
