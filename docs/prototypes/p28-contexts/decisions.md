# p28 — Decisions (ADR-lite)

Append-only. Reversals get new dated entries.

---

### 2026-11-20 — What a window looks at is a partial address, resolved through its containers

**Decision.** Tree, commit, level and baseline move out of the global model into payloads.
Containers hold defaults, windows pin overrides, and a window's context is resolved through its
ancestors.

**Why.** The global lens made the top bar govern every window. Addresses belong to the layout:
they are saved and undone with it, and they can differ per window.

**Consequence.** p26's views are reused through a localized model and `Scoped` actions; no view
was rewritten. Selection, hover and the drafts stay global.

---

### 2026-11-20 — Only the working draft is editable

**Decision.** A window at `head` or at a fixed commit shows that commit's text read-only.

**Why.** A commit is history. Editing means editing the draft.

**Consequence.** Following the root's commit makes editors read-only while you scrub. See the
findings: this default needs revisiting.

---

### 2026-11-20 — Moving a window between scopes adopts the new scope's settings

**Decision.** A move doesn't change a window's payload, so the window inherits from wherever it
lands. Pin first to keep a setting.

**Why.** Dropping into a context should mean joining it.
