# p36 — Open questions

Running list. Resolved entries are struck through in place with a date.

- **Rename across parties.** ui found core's rename by matching a type. core's oplog records the
  rename; a dependency's status could say "withDefault (renamed to orElse in core v2)". p31's
  upgrade advice already detects renames by identical text: surface it on `graft`?
- **`==` on views.** Every `Node` might hold a function (an `OnInput`), so views cannot be
  compared. Split `Node` into a function-free description and its handlers? Equality types
  (`eqtype`)? Or compare views by their rendering?
- **One worker per task, or per agent?** Fresh workers lose context between tasks (each re-reads
  the README); a long-lived worker would remember, and cost more per turn.
- **Shell policy.** Each session lost a turn to a refused shell command (heredocs, `sed -i`).
  Allow file-writing shell commands inside the worker's checkout, or keep the rule and say it up
  front (the brief now does)?
- **Who may graft whom?** Any party can graft any checkout today. Should a run's config say which
  packages may depend on which, and the board's roles become permissions?
- **More hops.** The second run's meta-analyzer: the substrate's behaviours showed up once each.
  A chain of three packages, and a disruption that changes a type rather than a name, would
  stress propagation.
- **The observatory in the workbench.** A view that embeds a run's page beside the workbench's
  own views (its timeline of the same parties), with one shared cursor?
- **Case-insensitive file systems.** On macOS, `t.p36` and `T.p36` are one file, so a checkout
  cannot hold two terms whose names differ only in case (found writing a test: the second
  overwrote the first, and the term then referred to itself). Encode case in file names, or
  refuse such names?
- **Stale pins nobody sees.** `p36 dependents` on phase 2's parties: ui, both ui clones and
  lanterns (through the engine) are on core's phase 1 `v1`. That commit is no longer in core's
  history, because v1 was moved and the change amended. Nothing told them. Should a release
  notify its dependents (the orchestrator could add a task), or should `status` say a
  dependency has newer releases?
- **Intent, not only conflicts.** Phase 2's "every widget gets a tooltip" merged cleanly and
  missed the slider added meanwhile. `merge` now names such terms. A proposal could state its
  scope ("every term of type `… -> Node msg` under ui/"), and the merge could check it.
- **Opaque types for data structures.** core's Dict is a transparent alias, so nothing keeps
  users from building an unsorted one (D1's friction). p17's sealing and modules exist on
  another line; does the swarm need them?
- **Renames across a graft.** Phase 4: four packages met `append` as an open name after core
  renamed it. The old graft is still in the store, so a term there with the same text (or the
  same typed hash) at a new path is a likely rename. `status` could say "append was renamed
  concat in core v6", or the release could record its renames. p31's upgrade advice did the
  first.
- ~~**Direct or through another package?** Reaching core through `deps/engine/deps/core`
  avoids a second copy, but ties the user to the middle package's pace. Should two grafts of
  one package (direct, and inside a dependency) be merged or checked for agreement?~~
  Resolved 2026-11-25 (the user): they need not agree. Each copy is content-addressed at the
  inner levels, so what the copies share is stored once and is the same type. See decisions.md.

