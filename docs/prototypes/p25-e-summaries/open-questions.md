# p25 — Open questions

Running list. Findings that generalize bubble up to `docs/design/`. Resolved
entries are struck through in place with a date, not deleted.

## Representation

- **Splitting a name by positions.** The varmap is keyed by name, so p23's
  global same-name unification is still here: every free `step` in a link is
  one `step`. Position trees give a concrete handle that p23 lacked. A
  "split" gesture would partition one name's position tree into two, say the
  occurrences inside `inc` and those inside `dec`, and give each part its
  own key. Is a key then `(name, partition)`, and what survives an edit that
  moves the occurrences?

- **Position trees are relative, not identities.** An edit changes the
  position trees of its ancestors (every enclosing varmap, and the joined
  map's branch for that cell). Nothing breaks today, because links are
  re-derived from names on every run. But anything that wants to *remember*
  an occurrence across edits, such as a split, a per-occurrence annotation or
  a merge, cannot key on a position tree. Is that a reason for minted
  occurrence ids (p10/p11), or for a structural diff between successive
  structures?

- **Should the linked level merge names at all?** It does, by decision
  (`decisions.md`, 2026-11-11). The alternative is to key by `(name, target)`,
  keeping p22's one entry per name. Linked would then over-share less and
  stop being a pure "computes against" key. Which consumers want which?

- **The structure over-shares sharing patterns.** `f x y` and `f x x` are
  one structure. p23's erased level distinguished them (`?0 ?1 ?2` vs
  `?0 ?1 ?1`). Is there a use for the structure alone, as "same shape for any
  wiring", or is it only ever half of an e-summary?

- **Evaluation needs a de Bruijn detour.** Filling a structure needs binder
  levels, so `Linked.to_term` converts to p23's term form before evaluating.
  Could an evaluator run on (structure, links) directly, substituting by
  position tree, or is the e-summary only an identity form?

## Worktrees

- **Is a worktree a letrec?** The joined map's names bound to the worktree's
  own cells are the ones a letrec over the worktree would bind. `residual`
  shows what is left. If a worktree were a binder, recursion through the
  context (a p23 cyclic-context failure) would become a position tree on the
  worktree node, the way p22 closed recursion in a bundle. What would its
  hash be: the cells' e-summaries plus the worktree's own binder position
  trees?

- **Transitive free names in the join.** The joined map shows each cell's
  *own* free names. Names needed only through an open dependency are in the
  chain's `open_names`, not in the join, because they have no position in this
  cell. Should the join show them, perhaps positioned at the dependency's
  `Ref` leaf?

- **Does the joined map belong in the store?** It is computed from cached
  e-summaries and never hashed. Hashed, it would be a worktree's open
  interface as an object, and two worktrees with the same needs at the same
  positions would share it.

## The ladder

- **Should columns be stable while typing?** Today they re-sort on every
  update, so the edited cell's column can jump. Freezing the order while a
  cell has focus, and re-sorting on blur, is the obvious fix. Is a moving
  column information (it just joined a class) or noise?

- **Marks between siblings.** Structure and varmap are both children of the
  e-summary. Two cells can share one and not the other, and the ladder shows
  that only as two separate merges. Is a "same shape, different wiring" mark
  between the sibling rows worth having?

- **Subterm sharing.** The ladder is per cell. The paper's actual use case is
  equal subexpressions, and every subterm already has an e-summary (the
  `×n` badges in the Fig. 1 panel were the proposed second step).
