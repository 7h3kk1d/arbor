/* Workspace — canvases, their cells, and their declared contexts.
 *
 * This is editing-layer state, not store state: it is mutable, it holds
 * declarations ("this name means whatever that cell currently links to"), and
 * nothing in it is hashed. Running a cell resolves its canvas's declarations
 * into a `Context.t`, which is hashed, and pushes the cell's text down the
 * chain.
 *
 * A context entry is one of
 *   Cell(canvas, cell)  "whatever that cell currently links to" -- live
 *   Pinned(h)           an exact linked term
 *   Rename(y)           leave it free, under the name y                     */

type entry =
  | Cell(string, string)
  | Pinned(Hash.t)
  | Rename(string);

type cell = {
  id: string,
  label: string,
  text: string,
};

type canvas = {
  id: string,
  name: string,
  context: list((string, entry)),
  cells: list(cell),
};

type t = list(canvas);

let find_canvas = (ws: t, cid: string): option(canvas) =>
  List.find_opt((c: canvas) => c.id == cid, ws);

let find_cell = (ws: t, cid: string, kid: string): option(cell) =>
  switch (find_canvas(ws, cid)) {
  | Some(c) => List.find_opt((k: cell) => k.id == kid, c.cells)
  | None => None
  };

let cell_title = (ws: t, cid: string, kid: string): string =>
  switch (find_canvas(ws, cid), find_cell(ws, cid, kid)) {
  | (Some(c), Some(k)) =>
    c.name ++ "/" ++ (k.label == "" ? k.id : k.label)
  | _ => cid ++ "/" ++ kid
  };

/* Everything one run of one cell produced. Hashes only; look them up in the
   store. Stages after a failure are None. */
type chain = {
  canvas_id: string,
  cell_id: string,
  text: Hash.t,
  cst: Pipeline.step,
  stree: option(Pipeline.step),
  named: option(Pipeline.step),
  erased: option(Pipeline.step),
  link: option((Pipeline.step, Pipeline.link_info)),
  value: option(Pipeline.step),
  /* names still free after linking, transitively; non-empty means this cell's
     context is not closed for it */
  open_names: list(string),
  /* context entries this cell needs that did not resolve, as (name, why).
     Entries it does not need are not reported against it. */
  problems: list((string, string)),
};

/* Resolve a canvas's declared context. `visiting` is the stack of cells being
   run, so a live entry that leads back to one of them is reported rather than
   followed. Every entry is resolved, used or not: the full context is
   provenance and should say what was on offer. */
let rec resolve =
        (st: Store.t, ws: t, ~visiting: list((string, string)), cv: canvas)
        : (Context.t, list((string, string))) => {
  let problems = ref([]);
  let entries =
    List.filter_map(
      ((name, e)) =>
        switch (e) {
        | Pinned(h) => Some((name, Context.Term(h)))
        | Rename(y) => Some((name, Context.Var(y)))
        | Cell(cid, kid) =>
          if (List.mem((cid, kid), visiting)) {
            problems :=
              [(name, "cyclic: " ++ cell_title(ws, cid, kid)), ...problems^];
            None;
          } else {
            switch (find_canvas(ws, cid), find_cell(ws, cid, kid)) {
            | (Some(c2), Some(k2)) =>
              let ch = run_cell(st, ws, ~visiting, c2, k2);
              switch (ch.link) {
              | Some((s, _)) when !s.failed => Some((name, Context.Term(s.output)))
              | _ =>
                problems :=
                  [
                    (name, cell_title(ws, cid, kid) ++ " does not link"),
                    ...problems^,
                  ];
                None;
              };
            | _ =>
              problems := [(name, "no such cell"), ...problems^];
              None;
            };
          }
        },
      cv.context,
    );
  (Context.of_list(entries), List.rev(problems^));
}
and run_cell =
    (st: Store.t, ws: t, ~visiting: list((string, string)), cv: canvas, k: cell)
    : chain => {
  let th = Pipeline.text(st, k.text);
  let cst = Pipeline.parse(st, th);
  let base = {
    canvas_id: cv.id,
    cell_id: k.id,
    text: th,
    cst,
    stree: None,
    named: None,
    erased: None,
    link: None,
    value: None,
    open_names: [],
    problems: [],
  };
  if (cst.failed) {
    base;
  } else {
    let stree = Pipeline.strip(st, cst.output);
    let named = Pipeline.desugar(st, stree.output);
    let erased = Pipeline.erase(st, stree.output);
    let (ctx, problems) =
      resolve(st, ws, ~visiting=[(cv.id, k.id), ...visiting], cv);
    let (ls, li) = Pipeline.link(st, ctx, named.output);
    let needed =
      switch (Store.get(st, named.output)) {
      | Some(Store.Named(n)) => Pipeline.closure(st, ctx, Named.free_names(n))
      | _ => []
      };
    let problems = List.filter(((n, _)) => List.mem(n, needed), problems);
    let base = {
      ...base,
      stree: Some(stree),
      named: Some(named),
      erased: Some(erased),
      link: Some((ls, li)),
      problems,
    };
    if (ls.failed) {
      base;
    } else {
      let open_names = Store.free_closure(st, ls.output);
      let value = Pipeline.eval(st, ls.output);
      {...base, value: Some(value), open_names};
    };
  };
};

let run = (st: Store.t, ws: t, cid: string, kid: string): option(chain) =>
  switch (find_canvas(ws, cid), find_cell(ws, cid, kid)) {
  | (Some(c), Some(k)) => Some(run_cell(st, ws, ~visiting=[], c, k))
  | _ => None
  };

let run_all = (st: Store.t, ws: t): list(chain) =>
  List.concat_map(
    (c: canvas) =>
      List.map(k => run_cell(st, ws, ~visiting=[], c, k), c.cells),
    ws,
  );

/* Is a canvas's context closed? It is not if some name is needed and nothing
   binds it: a cell's own free names, or a name that a term the context offers
   needs in turn (that term is open, so anything linking to it would be too).
   Only a closed context yields fully evaluated cells. */
let canvas_open_names = (st: Store.t, ws: t, cv: canvas): list(string) => {
  let (ctx, _) = resolve(st, ws, ~visiting=[], cv);
  let from_entries =
    List.concat_map(
      ((_, tgt)) =>
        switch (tgt) {
        | Context.Term(h) => Store.free_closure(st, h)
        | Context.Var(y) => [y]
        },
      ctx,
    );
  let from_cells =
    List.concat_map(
      k => run_cell(st, ws, ~visiting=[], cv, k).open_names,
      cv.cells,
    );
  List.fold_left(
    (acc, n) =>
      Context.find(ctx, n) == None && !List.mem(n, acc) ? acc @ [n] : acc,
    [],
    from_cells @ from_entries,
  );
};

/* The store objects a chain touches, by level, in chain order. Also every
   linked term reachable through refs, and the open terms they were
   instantiated from, so dependencies show up beside their users. */
let chain_nodes = (st: Store.t, ch: chain): list(Hash.t) => {
  let step = s => s.Pipeline.output;
  let opt = o =>
    switch (o) {
    | Some(s) => [step(s)]
    | None => []
    };
  let linked =
    switch (ch.link) {
    | Some((s, _)) => [s.output]
    | None => []
    };
  let rec deps = (acc, h) =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(l)) =>
      List.fold_left(
        (acc, r) =>
          if (List.mem(r, acc)) {
            acc;
          } else {
            let sources =
              List.filter_map(
                (e: Store.edge) =>
                  e.proc == "instantiate" ? Some(e.input) : None,
                Store.edges_into(st, r),
              );
            deps([r, ...sources @ acc], r);
          },
        acc,
        Linked.refs(l),
      )
    | _ => acc
    };
  let dep_nodes = List.rev(List.fold_left(deps, [], linked));
  [ch.text, step(ch.cst)]
  @ opt(ch.stree)
  @ opt(ch.named)
  @ opt(ch.erased)
  @ linked
  @ opt(ch.value)
  @ dep_nodes;
};
