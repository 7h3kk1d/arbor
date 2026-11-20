# p27 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries.

---

### 2026-11-20 — The window manager stores addresses; the app stores things

**Decision.** A window's payload is a small value p27 defines: `{tree, path}` for a term, and
`{view}` for a view. The workspace stores payloads and never interprets them. Terms, drafts and
commits live only in the Bonsai model.

**Why.** It keeps the boundary narrow and framework-free. Saving and undoing the layout covers
what is shown where, and never touches the substrate.

**Consequence.** References across the boundary are weak. A window whose term is gone shows
the editor's own "missing" state. Closing a window never deletes anything.

---

### 2026-11-20 — A compare is a container whose payload holds the two trees

**Decision.** Which trees a compare shows is the container's payload, `{a, b}`. Its two term
windows carry only a path, and resolve their tree from the container by side. The header is a
region the app fills.

**Why.** Which trees to compare is an address: it belongs to the layout, so it is saved and
undone with it. The cursor and the drafts are things, so they stay in the model.

**Consequence.** The container type is a pure layout function in `shell.js`. It needs no OCaml
and no access to the model.
