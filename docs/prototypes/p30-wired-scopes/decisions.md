# p30 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries. Prototype-scoped; substrate-level commitments
migrate to `docs/design/`.

---

### 2026-11-23 — A subtree means what it contains; containers wire their children (reverses p29's upward lookup)

**Decision.** A name is looked up down from its term's directory only. Anything else is open and
passes up until a container wires it: the container's namespace records `open name ↦ target`
per child, hashed. A target is read in the container (a path down, or one of its own open
names). Grafts have no scope role. The editor writes wiring as you type (`autowire`).

**Why.** Upward lookup made a term's meaning depend on where it was mounted, and needed a
boundary (the graft) that made grafted and plain directories behave differently (user,
2026-11-23). The user chose option A of three: subtree meaning with explicit wiring by the
container, over a package marker in the tree (still position-dependent inside a package) and
recording each name's binding in the term (Unison-like; gives up updates through paths). It is
arbor's own thesis (the 2026-09-17 design doc: binding is a recorded step), which p29 drifted
from.

**Consequence.** One meaning for every subtree through linked; a new `wired` level for what
runs; `absolute` removed. Wiring is new data to diff and merge.

---

### 2026-11-23 — Wiring is its own level

**Decision.** `linked` is a subtree's own meaning, open names left open; `wired` is the tree as
its root sees it, filled through every container's wiring; `value` is computed from `wired`.

**Why.** The user invited making linking an extra layer. Keeping the two apart lets every view
show both a term's own meaning and what it runs as, and makes "the same wherever mounted" a
statement about one level.

---

### 2026-11-23 — A wiring clash is kept as a conflict

**Decision.** A wire is `To(target)` or `Clash({base, sides})`. A merge where both sides wired a
name differently keeps a `Clash`; the name fails with a message naming the choices until it is
wired again.

**Why.** The first version reported the clash and dropped both sides, so the merged commit no
longer said what the choices were (a side review; user agreed it was worth fixing). Conflicts
stay conflicts, as for terms and dependency versions.
