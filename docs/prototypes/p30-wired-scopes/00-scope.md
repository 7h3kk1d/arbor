# p30 — wired scopes

**Question.** Can every subtree mean one thing, wherever it is mounted, while a term in a new
directory can still use the app's dependencies?

p29 resolved names by looking *upward* from a term's directory to its package root, and made a
graft the package boundary. A term's meaning then depended on its surroundings, and on whether
it was mounted as a graft or a plain directory: blog meant one thing as a plain directory in the
registry and another grafted into the app (user, 2026-11-23: "I don't like the idea that grafted
things behave differently to non-grafted things in terms of namespace resolution"). p30 is p29
with name resolution replaced. Grafts, the registry, merge (`pull --rebase`), change ids and the
UI carry over.

## The rule

- **A name is looked up down only.** A term at directory D sees D's terms and paths below D
  (`slugify`, `lib/inc`). Nothing above D is read.
- **What is not found is open.** An open name of D passes up, still open, through every
  directory that does not wire it.
- **A container wires its children.** A namespace records, per child, `open name ↦ target`. The
  target is read in the container by the same rule: a path down from it (binds to that term as
  the container sees it), or one of the container's own open names (a rename on the way up).
  Wiring is part of the container's hash. A container never *searches*: a name binds only where
  wiring says so.
- **The editor writes the wiring.** As you type, every open name is wired at the lowest directory
  above that holds a term by that name (`Change.autowire`): the old upward lookup, recorded as
  data. A grafted package is not wired into; its open names are its consumer's to wire on purpose.
- **Grafts are only about pinning.** They have no scope role. A plain directory and a graft of
  the same tree resolve, link and evaluate identically.

## Levels

`text → cst → syntax tree → named → resolved → linked → wired → value`

- *resolved*: each free name becomes `./path` (found below its directory) or stays as written
  (open). A path crossing an unfetched slot is *unavailable*.
- *linked*: each namespace on its own. A local name binds to the term at that path as this
  namespace sees it; inside a child, the child's term instantiated by this namespace's wiring
  (p23's `instantiate`, with `Var` for renames). A child slot holds the child's own linked form.
  What is left free is this namespace's open names.
- *wired* (new): a tree as its root sees it, every term's open names filled through each
  container's wiring on the way down. What evaluates. Open names left at the root stay open and
  fail, visibly.
- *absolute* is gone: it existed only to root package paths at the app.

## Findings

1. **A subtree means the same wherever it is mounted, through linked.** Checked as a property
   (300 random trees, mounted as a plain directory one or two levels down, or grafted, in random
   apps that are then autowired): resolved and linked are identical to the tree's own. Only wired
   depends on position. Before p30, resolved and linked depended on position for every directory
   of your own code.
2. **History needs no environments.** p29 resolved a directory's history against the root
   commit that held it, with overlays. With lookup only downward, every commit resolves and
   links on its own; `Translate`'s env/overlay machinery is deleted.
3. **Dependency confusion is gone by construction.** A name is never filled from surroundings,
   so an unfetched dependency cannot be stood in for by the app's own name.
4. **Wiring a name to a term inside the same child is legal and common** (`x: x/a ↦ x/a`, an
   app wiring a directory's open name to that directory's own term from the root). Linking must
   fill only the names a term actually leaves open, or computing a wire's target recomputes the
   same wiring forever. Found by the property test as a stack overflow; a genuine loop through
   wiring is reported as a cycle.
5. **A wiring clash is a stored conflict.** When both sides of a merge wire one name
   differently, the merged namespace keeps a `Clash` with the base and both sides (raised by a
   side review: the first version dropped both). A name wired to a clash fails, naming the
   choices; wiring it again resolves it.

## Limits

- The UI shows wiring only indirectly: a term open on its own but wired from above says so in
  its status tooltip. There is no view or editor for a directory's wiring yet, and no way to
  rewire by hand except through the substrate.
- Autowire wires at the lowest directory holding a term *by that exact name*. It does not
  suggest renames or near matches.
- A package's own open names (peer dependencies) can be wired by its consumer, but nothing in
  the package declares them; they are simply its open names.
- Merge does not yet treat wiring on grafted packages specially; it merges like any wiring.
- The scenarios from p29 that the UI demo uses were rebuilt with autowire; the corpus pages were
  not revisited.

## Build

From `prototypes/p30-wired-scopes`: `eval $(opam env --switch=. --set-switch) && dune build &&
dune runtest`; `scripts/build-web.sh`, then serve `public/`. 58 alcotest/qcheck cases.
