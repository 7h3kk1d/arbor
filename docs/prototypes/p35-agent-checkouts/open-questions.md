# p35 — Open questions

Running list. Resolved entries are struck through in place with a date.

## Checkouts

- **Every look is a commit.** A file-based agent's edits are snapshotted when it next runs
  `p35`, so the history's granularity is the agent's rhythm of looking, not of editing. Is that
  the right unit, or should the checkout snapshot on each file write (a file watcher)?
- **Derived levels on disk.** Each command recomputes typed, code, value and test levels from
  text. Persisting them (they are content-addressed) would make commands fast in large trees;
  is a derived object ever unsafe to persist?
- **Concurrent writers in one checkout.** Two processes running `p35` in one checkout race on
  `state`. One writer per checkout, as one writer per log (p24)?
- **What is a sealed file for an agent?** `deps/host.sealed` tells an agent a dependency is
  there, but not what it offers. Should a checkout list a sealed dependency's names (an
  interface file), so an agent can write `deps/host/Node.El` without opening it?

## Agents

- **Spans.** Marks name the subterm they are on, not a line and column. The smoke runs did not
  ask for positions; the solo baseline proper will say whether they are needed.
- **Exit codes under isolation.** A restricted worker cannot run `p35 status; echo $?`, so the
  command now states its result in words. Should every command end with a machine-readable
  result line?
- **What the agent reference must say.** The first smoke run followed it closely (it named its
  tests `…Works`, as the reference advised). Every rule it states is one an agent will obey; every
  rule it omits is one it will meet as friction.
