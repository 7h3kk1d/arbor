# p24 — Open questions

Running list. Findings that generalize bubble up to `docs/design/`. Resolved
entries are struck through in place with a date, not deleted.

## Records and views

- **Who declares a view?** A view's log set is chosen by the reader. Nothing
  records which logs a shared namespace reads. Should that itself be a record, so
  that joining a namespace is a declaration?

- **Precedence.** The design note allows a view to order its logs, so that a
  higher log shadows a lower one. It was not built. Is a declared order ever
  better than reporting the divergence?

- **Three-way resolution.** An agent resolving a divergence sees the heads
  but not their common ancestor. Would the ancestor's value, which jj shows
  for conflicted refs, change what agents choose?

- **Evidence on publishes.** Should a `Publish` carry attached evidence, such
  as tests run or values checked, so that following can be conditional?

- **Trust.** Records are claims by an actor. Signing them, and excluding an
  actor's records from a view after the fact, are both unexplored.

- **Collection.** Records are history. Objects reachable only through
  superseded records could be collected. Should records themselves ever be
  collected?

## Requirements and scopes

- **Is collision detection's conservative rule good enough?** Collisions are
  found over the maximal expansion. Does a fixpoint rule ever find fewer
  collisions in practice, and can it oscillate?

- **Residual names and scope.** A term's unbound, uncollided free names are
  attributed to the term's own scope even when they came through a ref into
  another namespace. Should a linked term record the scope of each residual
  name?

- **Scope groups.** One agent's two namespaces are two scopes. Is "these
  namespaces share one scope" a record of its own, or is that what nested
  namespaces are?

- **Paths and renames.** Renaming the binding `inc` to `incr` orphans every
  `Bind` and `Wire` at `inc/…`. Should a rename record carry them across?

- **Qualified names upward.** A collision left open as `inc/step` becomes
  `g/inc/step` to g's referrer. Long paths are honest but unwieldy. Is there a
  canonical shorter form?

## Interface

- **Canvas state.** Which namespace views a canvas shows, and how it lays out
  definitions, is interface state. Should it be records in an interface-layer
  store, so a canvas can be shared and replayed without the substrate ever
  reading it?

## Engine

- **Record-driven dirty marking.** Each run recomputes resolution and relies
  on the memo table for every arrow. Marking definitions dirty from changed heads
  would skip resolution as well. At what size does that matter?

- **Memoising resolution.** Resolution is a function of (definition, the heads it
  read). Keying it by those heads would make it an arrow like any other.
