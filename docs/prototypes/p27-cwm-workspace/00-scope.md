# p27 — p26 in a compositional window manager

p27 is p26 with its workbench replaced by `<cwm-workspace>`. That is the
framework-agnostic custom element from the compositional-window-management
library (`packages/element` in that repo). The substrate is untouched; only
`web/` changed. The purpose is to test the library's boundary on a real app
that is not written in React: OCaml, Bonsai, one global model and one vdom tree.

## What changed

- **The window manager owns the layout. p27 owns everything inside it.**
  - `<cwm-workspace>` draws frames, tabs, splits, the scrolling strip and the
    dock, plus drag and drop, keyboard control (⌥-keys), the ⌘K palette and
    layout undo.
  - It saves the layout under `localStorage["p27-layout-v1"]`.
- **The Bonsai app still renders every pixel inside the windows.**
  - It renders one light-DOM child per window the workspace reports, with
    `slot = <placement id>` (`web/workbench.ml`).
  - Moving a window only reassigns its slot, so editors never remount.
- **The explorer and inspector are windows too.** They used to be fixed grid
  columns. The explorer starts docked left. The inspector opens as a window,
  and the top bar's toggle opens or closes it.
- **The starting layout** is a dock with the explorer on the left and, in the
  main area, a scrolling strip of tab columns: `main` and `timeline`. It
  replaces p26's single row of groups.
- **Window payloads are addresses.** A term window's payload is
  `{tree, path}`, and a view window's is `{view}`. Terms, drafts and commits
  stay in the model.
- **Opening things** (`web/bridge.ml`):
  - Explorer clicks, timeline cells and add-term produce `Wm_open` requests,
    which go to the workspace after the action is applied.
  - If a window already shows the payload, it is focused instead of
    duplicated.
  - A new term opens next to the last focused term. This replaces p26's
    `term_target`.
- **Renames and deleted trees:**
  - A rename rewrites the payloads of affected windows (`setData`).
  - Deleting a tree closes its windows.
- **Compare** is a container type p27 defines in `public/shell.js`.
  - It is a pure layout: a header region above two columns.
  - Which two trees it compares is stored in the container's own payload,
    `{a, b}`. That is an address, so it is saved and undone with the layout.
  - The two term windows inside carry only a path. Each takes its tree from
    the container, by which side it is on, through the placement's ancestors.
  - The header (two tree pickers) is a region that the Bonsai app draws, with
    full access to the model.
  - ⌘K › "Compare ‹name› across trees" creates one from the focused term.
- **The views and the explorer stay single-instance**, because their state is
  global in the model. Term windows can be mirrored: two editors on one draft
  entry both edit the model.

## Build and run

```sh
# in compositional-window-management:
npm run build:element            # packages/element/dist/cwm-element.iife.js
# here:
eval $(opam env --switch=. --set-switch) && scripts/build-web.sh
open public/index.html           # file:// works; the element is a classic script
```

## Findings

- **The boundary needs only two channels.**
  - The workspace reports placements and focus as DOM events.
  - The app asks for `open`, `setData` and `closePlacement`.
  - Nothing in the window manager knows about OCaml, and nothing in p27 knows
    about React.
- **Container types do not need app state** once regions and ancestors exist.
  The compare header is app UI in a region. The terms read their tree from the
  container's payload.
- **Bonsai's vdom has no generic custom-event attribute.** So the bridge
  listens on `document` (the events are composed and bubbling) and feeds the
  state machine with `Effect.Expert.handle_non_dom_event_exn`. Requests to the
  window manager are collected in an `outbox` on the model and flushed with
  `schedule_event`, so `apply_action` stays pure.
- **Code outside the app's render tree has to configure the element.** The
  element is created by the vdom, so `shell.js` configures it on the
  `cwm-connect` event: kinds, views, the starting layout and palette commands.

## Limits

- The workspace's ⌘Z undoes layout only. The model has no undo; its history is
  commits.
- A placement's "visible" state is not reported, so every window renders even
  in a hidden tab. That is fine at this size.
- The compare container shows two sides. A third child is hidden.
- p26's `_build/default/web/model.ml` held uncommitted drag-and-drop code. p26
  at HEAD does not build without it. p27 does not depend on it.
