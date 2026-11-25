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
