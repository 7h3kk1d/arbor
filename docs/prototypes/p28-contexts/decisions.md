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

---

### 2026-11-20 — The scrubber's cursor is separate from what a window is bound to

**Decision.** A scope holds a cursor, which is where you're looking in history. A window holds a
binding: working, head, a fixed commit, or follow the cursor. Terms default to working, and views
default to following the cursor. Moving the scrubber writes only the cursor.

**Why.** In the first version, inheriting the commit meant following the scrubber. Scrubbing
through history therefore turned every editor read-only, and pinning could only freeze what was
on screen. That's a revision of the 2026-11-20 "only the working draft is editable"
consequence.

**Consequence.** An editor shows a strip with what its term was at the cursor. Changes to
settings are written only for what an action is about: an edit's side effect of resetting the
cursor no longer moves the scope's cursor.

---

### 2026-11-20 — The scrubber's positions are the draft or a commit; with no changes, the newest commit is the draft

**Decision.** The scrubber has no separate "head". With no changes, the newest commit's pill is
the working draft ("6 · … · working"), so editors following the scrubber can write. When you
start typing, a working pill appears and the selection moves onto it. The newest commit then
means the version before your edits, read-only. A cursor on a commit stays there when you
commit. A window *bound* to head stays read-only even with no changes.

**Why.** Before this, the scrubber's "latest" quietly switched between the draft and the newest
commit. A head binding that became writable when clean would lose what you typed the moment the
draft diverged.
