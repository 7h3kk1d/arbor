/* The joined free-variable map of a worktree.
 *
 * A worktree (a canvas) is a group of bindings. Its joined map is the
 * paper's mergeVM applied once more, at an n-ary node whose children are the
 * worktree's cells: each free name's position tree branches first by cell,
 * then follows that cell's own position tree. So "where is `step` used in
 * this worktree?" is one position tree, and editing one cell changes only
 * that cell's branch of it.
 *
 * Each name is classified by how the worktree's context binds it:
 *
 *   Local(cell)    live to one of this worktree's own cells. Seen from
 *                  outside, the worktree binds it, as a letrec binds its
 *                  names; removing these gives `residual`.
 *   External(d)    live to another worktree's cell, or pinned.
 *   Renamed(y)     left free under another name.
 *   Unbound        the context says nothing: the worktree is open in it.
 *
 * This reads e-summaries from the engine's cache; it runs nothing. Only a
 * cell's *own* free names are here, not those it needs through open
 * dependencies (those are in the chain's `open_names`). */

type classification =
  | Local(string)
  | External(string)
  | Renamed(string)
  | Unbound;

type entry = {
  name: string,
  /* the cells it occurs in, in cell order, with their own position trees */
  uses: list((string, Postree.t)),
  /* the joined position tree: branches by cell, then the cell's tree */
  joined: Postree.t,
  classification,
};

let summary_of = (e: Workspace.engine, cv: Workspace.canvas, k: Workspace.cell) =>
  switch (Workspace.chain(e, (cv.id, k.id))) {
  | Some({esummary: Some(s), _}) =>
    switch (Store.get(e.st, s.output)) {
    | Some(Store.Esummary(es)) => Some(es)
    | _ => None
    }
  | _ => None
  };

let classify = (ws: Workspace.t, cv: Workspace.canvas, name: string) =>
  switch (Workspace.decl(cv, name)) {
  | None => Unbound
  | Some(Workspace.Rename(y)) => Renamed(y)
  | Some(Workspace.Pinned(h)) => External("pinned @" ++ String.sub(h, 0, 6))
  | Some(Workspace.Cell(c, k)) when c == cv.id => Local(k)
  | Some(Workspace.Cell(c, k)) => External(Workspace.cell_title(ws, c, k))
  };

/* The joined map as a varmap: one child per cell, in cell order. */
let group = (e: Workspace.engine, cv: Workspace.canvas): Varmap.t(string) =>
  Varmap.merge(
    List.map(
      k =>
        switch (summary_of(e, cv, k)) {
        | Some(es) => es.vars
        | None => Varmap.empty
        },
      cv.cells,
    ),
  );

let joined = (e: Workspace.engine, cv: Workspace.canvas): list(entry) =>
  List.map(
    ((name, pt)) => {
      name,
      uses:
        List.filter_map(
          (k: Workspace.cell) =>
            Option.bind(summary_of(e, cv, k), es =>
              Varmap.find(es.vars, name)
            )
            |> Option.map(q => (k.id, q)),
          cv.cells,
        ),
      joined: pt,
      classification: classify(e.ws, cv, name),
    },
    group(e, cv),
  );

/* What the worktree needs from outside: the joined map minus the names it
   binds to its own cells. */
let residual = (entries: list(entry)): list(entry) =>
  List.filter(
    en =>
      switch (en.classification) {
      | Local(_) => false
      | _ => true
      },
    entries,
  );

let show_classification =
  fun
  | Local(k) => "local " ++ k
  | External(d) => d
  | Renamed(y) => "renamed ?" ++ y
  | Unbound => "unbound";
