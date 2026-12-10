# p28 — contexts: per-window lenses, and diffs

p28 is p27 with p26's one global lens taken apart. In p26, the tree, the commit cursor, the
baseline and the level were global, and every view read them. In p28 each window has its own
context, so one window can sit at `named` beside another at `text`, and one can show commit 4
while another stays on the working draft.

## The model

- **Partial addresses.**
  - A container's payload holds defaults for everything inside it: `{tree, at, level, against}`.
  - A window's payload pins what it sets itself.
  - Everything else is inherited, resolved through the window's ancestors as the workspace
    reports them (`Bridge.resolve`).
  - Anything nobody sets falls back to the first tree, `working`, and `value`.
- **A scope has a cursor; a window has a binding.** The cursor is where you're looking in history
  (the scrubber). A window's binding (`Model.at`) is one of:
  - `working`: the draft, and the only thing that can be edited;
  - `head`: moves when you commit;
  - a fixed commit: history, read-only;
  - follow scrubber: moves with the cursor.

  New windows start with a binding that suits their kind. Terms start on `working`, and views
  (timeline, tree, store) follow the scrubber, so scrubbing never takes an editor away.
- **Settings panels.** A `context` window holds the tree picker, the level picker and the
  scrubber, and edits the container it sits in. The root's panel is docked at the bottom and
  replaces p27's top-bar lens. ⌘K › "Add a settings panel to this container" makes any container
  a scope.
- **Views run unchanged.** p26's views still read one global lens. Each window renders a
  localized model (`Model.localize`), and its actions go through `Model.Scoped`. A change to a
  setting is written where that setting comes from:
  - to the window, if it pins it;
  - to the panel's container, if it comes from a panel;
  - otherwise to the nearest container that sets it, or to the root.
- **Each window's settings line** shows tree, binding and level. Each says where it comes from
  (`● this window`, or `○ · root` / `· its container` / `· default`). Clicking one opens a menu:
  inherit, or a value. For the binding the values are working / head / follow scrubber / a recent
  commit.
- **Editors while scrubbing.** When the scope's scrubber is on another commit, an editor bound to
  working shows a strip under its buffer with what the term was there, plus **open there** and
  **diff with working**.
- **A term's history card** shows the name's value at every level (rows) for every commit
  (columns). It shows whatever the window shows: working, head, a fixed commit, or following the
  scrubber, with that column highlighted. The row at the window's level is underlined. Clicking a
  cell moves the scope's scrubber there. "hide" hides it in that window only.
- **Read-only windows offer a way back.** **restore into the draft** copies that version into the
  draft and edits it there. **edit working** rebinds the window to the draft.
- **Moving between scopes adopts.** A window moved to another container takes that container's
  settings, unless it pinned them.
- **New windows depend on how they were made.**
  - The explorer pins tree and path.
  - Anything opened from a window reading a fixed commit opens at that commit.
  - Diffs pin both sides.
- **Diffs** are windows (`p28/diff`): `{a, b}`, each side a tree and a commit, plus an optional
  path. With a path, a term diff is shown inline or side by side, at the window's level. Without
  one, it shows p26's list of changed names.
  - **changes** on a term opens head ↔ working, at the text level. Both sides are symbolic, so
    it stays current: after a commit it shows nothing.
  - **Shift-click** a commit in a scrubber opens that commit ↔ what the context shows, pinned.
  - **select for compare** / **compare with selected** compares any two windows, across commits
    or trees.

## Build and run

As p27: `npm run build:element` in compositional-window-management, then
`scripts/build-web.sh` here. Open `public/index.html`, or serve `public/` for browser automation.

## Findings from using it (2026-11-20, in Chrome)

What works: editing and committing, "changes", shift-click diffs, select-then-compare across
commits, a per-column level, read-only history, and adopting a column's settings on a move.

Where it falls apart:

1. ~~**Scrubbing makes your editors read-only.**~~ Fixed: the scrubber's cursor is now separate
   from each window's binding (see "A scope has a cursor" above). Original finding: Terms follow the root's commit by default. Looking
   at history therefore turns every following editor read-only, until you scrub back to
   working. Editors probably shouldn't follow the commit by default. Or scrubbing should be a
   "look", separate from what editors are bound to.
2. ~~**Pinning only pins what's shown.**~~ Fixed: clicking a setting opens a menu. Original
   finding: You can't choose "stay on working" or "follow head" for
   one window: clicking `○ #8194c2` pins that commit. A pinned setting needs a small picker:
   working / head / this commit / inherit.
3. ~~**Settings panels in tab containers become tabs.**~~ Fixed: "Add a settings panel" wraps the container in a named dock ("Terms settings") with the panel docked on top. A dock gets the panel directly. Original finding: The panel then hides everything it
   controls. Panels want to be docked: in a dock, or at the top of a split. "Add a settings
   panel" should wrap the container rather than add a tab.
4. ~~**Nothing shows which panel a window follows.**~~ Fixed: each setting names its source ("○ named · Terms settings"). Hovering it, or a panel's ◎ label, outlines that container. Original finding: "○ value" doesn't say where it comes from.
   Each settings line should name its source, and a panel should highlight its scope.
5. ~~**Level means little for an editor.**~~ Fixed: a term past `text` shows the term printed at that level, read-only ("switch to text to edit"). Terms default to `text` and views to `value`. Original finding: The buffer is always source text; the level only
   changes the status line and history card. An editor at `named` or `value` could show the term
   printed at that level, read-only. That would also make "a column at `named`" useful.
6. ~~**Containers are hard to tell apart.**~~ Partly fixed: the starting layout names its containers (Workspace, Columns, Terms, History), and scopes and compares get names. Containers made by dragging still take automatic titles (rename with a double-click). Original finding: "Move to…" lists them by automatic titles ("main +1 ›
   main +5"). Columns, and scopes especially, want names.
7. ~~**Diffs pile up as tabs**~~ Fixed: a diff opens beside the editor it came from. A shift-click in a panel opens it beside the last focused term. Original finding: in the focused column, hiding the editor that opened them. VS Code
   does the same, but here "beside" would serve better: a diff split beside its source.
8. ~~**The bottom panel is tall and mostly empty**~~ Fixed: a panel is one line docked on top: ◎ scope, tree, level, and a scrubber that scrolls. Original finding:, and the scrubber wraps. A one-line panel would
   do.
9. **Diffs beside an editor keep splitting it** (found 2026-11-20, after fixing 7). A second
   diff opens beside the first, so a half-width column ends up as three narrow panes. Maybe a
   diff opened beside a term should replace the previous one, unless it was pinned, like VS
   Code's preview tabs.
