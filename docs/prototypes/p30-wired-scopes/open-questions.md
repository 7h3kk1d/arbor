# p30 — Open questions

Running list. Resolved entries are struck through in place with a date.

## Wiring

- **How should wiring be shown and edited?** It lives on the container, keyed by child. A term's
  tooltip says what it leaves open; nothing shows a directory's wiring, its clashes, or lets you
  point a name elsewhere. Candidates: wiring as rows under a directory in the explorer, or as a
  level in the timeline.
- **Should a package declare its open names?** A grafted package's open names are its peer
  dependencies, but they are only inferred. A declaration would let a consumer see what it must
  wire before it breaks, and let upgrades report new requirements.
- **Moves and renames.** Moving a directory keeps its meaning (it is compositional) but its
  container's wiring for it is keyed by child name: a rename needs the wiring renamed with it.
  Moving a *target* breaks the wires pointing at it, visibly. Should the editor rewrite them?
- **Autowire is greedy.** It wires at the lowest directory holding the exact name. Two
  candidates at different levels are resolved silently by proximity, as upward lookup did.
  Should a second candidate be surfaced?
- **Wiring through history.** A directory's history is wired with the container's current
  wiring when viewed from the current root (each root commit wires its own children for its
  own history). Is that the right reading for an old commit of a child viewed today?
