# p23 — Open questions

Running list. Findings that generalize bubble up to `docs/design/`. Resolved
entries are struck through in place with a date, not deleted.

## Contexts

- **How do same-named free variables get split?** Unification by name is
  global within a link. Giving `inc` and `dec` different `step`s in one canvas
  needs a way to retag one dependency's free variable before linking: a
  per-entry rename scoped to that entry, rather than to the whole context.
  Would that make a context entry a (term, sub-context) pair, i.e. nested
  contexts? *Partly answered, 2026-11-06 (p24):* a free variable becomes a
  requirement (path, scope). Names unify by name within one scope and collide
  across scopes. A binding at a path (`inc/step`) or a wire settles a
  collision. Paths flatten the nesting, so no nested contexts were needed.

- **What is the direct reduced context for?** It cannot be the key, but it
  records what the author's text referred to as opposed to what the result
  depends on. Is that the right thing to show by default, with the transitive
  context as the detail?

- **Should the full context be resolved lazily?** *Partly answered,
  2026-11-05:* the incremental engine resolves needed names lazily and only
  those create dependencies. Unneeded entries are still listed in the full
  context, read from cache, so a cell's full context is as of its last run.
  The open part is whether the full context should instead record what was
  *consulted*, and drop what was merely *offered*. That would make it always
  current, at the cost of no longer showing the canvas's whole offer.

- **What should decide which member of a cycle wins?** Today it is run order.
  A deterministic rule (declaration order, or omitting the entry on every
  member) would make the result independent of editing history.

- **Recursion through a context.** A cell that needs itself, directly or
  through another cell, is a cyclic-context failure. Close the cycle in the
  context, the way p22 closed it in the link? Or require recursion to be
  explicit in the object language?

- **Should renames chain?** `x ↦ ?y` leaves `y` free and does not look `y` up.
  Chaining would make contexts composable transforms, at the cost of possible
  cycles among renames.

- **Region overrides.** The note's lasso extension: a region of the canvas
  binding a name differently. It is a context that applies to the cells inside
  the region, so it needs cells with positions first.

- **Should a binding be a store object?** Today it is a declaration keyed by
  `(canvas, name)`, and only the resolved context is hashed. A hashed binding
  would be `(name, entry)`, so two canvases binding `step` to the same live
  cell would share one. Is that the identity we want? It would also make a
  binding's history (pinned, then re-pointed, then removed) a sequence of
  objects, like a cell's text history. *Partly answered, 2026-11-06 (p24):*
  yes, as a record `{decl, supersedes}`. Its identity is the declaration plus
  what it supersedes, not the author. So two canvases binding to the same cell
  still have distinct records, keyed by canvas.

## Levels and identity

- **Should a failure's identity include its input?** Today it is
  `(level, message)`, so identical messages from different inputs converge.
  Including the input makes failures as distinct as their causes. Excluding it
  makes "how many routes reach this failure" a question the graph can answer.

- **Should anything consume the erased level?** Linking from (erased, slot
  names) instead of from the named AST would give p22's split back, with the
  link factored out as its own object. Is a linked term with `Ref` leaves the
  right executable form, or should it be (erased hash, target vector)?

- **Should sugar be allowed to desugar to names?** If `[a, b]` desugared to a
  free `cons`, a context could rebind list syntax. That is spatial
  configuration of syntax, and it would make convergence context-dependent.

- **Instantiated copies proliferate.** Each distinct filling of an open
  dependency is a new linked object. Fine for a session; what reclaims them?

- **Subterm sharing and an e-graph level.** Objects are whole terms. Where
  should Merkle structure go first: CST, for incremental reparse, or linked, for
  evaluation sharing? The note's e-graph remark applies to which layers?

## Interface

- **Trees for the other levels.** The CST and syntax tree print as
  S-expressions; the named, erased and linked levels still print as terms.
  Should every tree-shaped level use the same form, so that what changed
  between two adjacent levels is a visible diff between two trees?

- **Saved views of levels.** Hiding layers is per session. A canvas might want
  a fixed set, for example "text, linked, value" for a reader and all seven
  for the author.

- **Should the trail be in the store?** A cell's trail of earlier texts lives
  in interface state. As an append-only list of (cell, text hash) it is
  history in exactly the sense p22's operation log was, and would survive a
  reload if stored. *Answered in p24, 2026-11-06:* the trail is the chain of
  `Point` records for the cell.

- **Free canvases.** Bands are fixed and stacked. Dragging a canvas, or a
  cell, to a position would make "where" an editing-layer fact. The region
  overrides in the note need that.

- **Is "everything seen this session" the right default scope?** Every
  keystroke adds a text node and usually a failure node, so the graph grows
  fast while typing. Fade handles it visually; *forget stale* handles it
  structurally. A "settled for n ms" rule before a node is placed may be
  better.

- **Ghosts for shared nodes.** A node used by distant lanes is either far
  from some of its users (slot placement) or between all of them (layered).
  A small proxy in each user's lane, tethered to the real node, would keep
  lanes intact and convergence visible.

- **Column-per-level is one projection of the store.** Provenance by cell (a
  row per cell) and by object (a node's in/out neighbourhood) are the obvious
  others. Placement is already a policy in `Model.place`, so they are cheap to
  try.
