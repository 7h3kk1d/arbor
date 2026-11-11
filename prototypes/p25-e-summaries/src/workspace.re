/* Workspace — worktrees (p23's canvases), their cells, and their declared
 * contexts. The code keeps p23's name, `canvas`; a worktree is one.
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

type key = (string, string); /* (canvas id, cell id) */

/* Everything one run of one cell produced. Hashes only; look them up in the
   store. Stages after a failure are None. */
type chain = {
  canvas_id: string,
  cell_id: string,
  text: Hash.t,
  cst: Pipeline.step,
  stree: option(Pipeline.step),
  named: option(Pipeline.step),
  esummary: option(Pipeline.step),
  structure: option(Pipeline.step),
  varmap: option(Pipeline.step),
  link: option((Pipeline.step, Pipeline.link_info)),
  value: option(Pipeline.step),
  /* names still free after linking, transitively; non-empty means this cell's
     context is not closed for it */
  open_names: list(string),
  /* context entries this cell needs that did not resolve, as (name, why).
     Entries it does not need are not reported against it. */
  problems: list((string, string)),
  /* live cells whose linked term this run used */
  uses: list(key),
  /* live cells this run needed, used or not (a cyclic one is needed but not
     used); a change to any of them re-runs this cell */
  wants: list(key),
  /* every store object the chain touches, in chain order; see chain_nodes */
  nodes: list(Hash.t),
};

let linked_of = (ch: chain): option(Hash.t) =>
  switch (ch.link) {
  | Some((s, _)) when !s.failed => Some(s.output)
  | _ => None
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
  @ opt(ch.esummary)
  @ opt(ch.structure)
  @ opt(ch.varmap)
  @ linked
  @ opt(ch.value)
  @ dep_nodes;
};

/* ---- the incremental engine ---------------------------------------------

   The engine keeps one chain per cell and re-runs a cell only when something
   it read has changed:

   - its text, or its canvas's context declaration (diffed in `update`);
   - the linked term of a live cell it wants (propagated in `refresh`).

   Propagation cuts off early: a re-run whose linked hash is unchanged
   triggers nothing, because a linked hash is all a dependent ever reads.
   A comment edit therefore stops at the syntax tree, and an edit that
   changes a value but not a link stops at the value.

   Entries are resolved lazily: only the names a cell needs, transitively,
   are followed, and only those make it a dependent. Unneeded live entries
   still appear in the full context, read from whatever is cached, so a
   cell's full context is as of its last run.

   Cycles. A live entry is cyclic for cell c if it is c, is on the stack of
   cells being run, or already (through `uses`) depends on c. A cyclic entry
   is omitted and reported, so `uses` stays acyclic. Which member of a cycle
   loses depends on the order cells were run in; the old recursive driver
   made it depend on which cell you started from instead. */

type engine = {
  st: Store.t,
  mutable ws: t,
  chains: Hashtbl.t(key, chain),
  dirty: Hashtbl.t(key, unit),
  mutable queue: list(key),
  mutable ran: list(key), /* this update, in order */
  mutable runs: int,
  mutable gave_up: bool,
};

let create = (st: Store.t): engine => {
  st,
  ws: [],
  chains: Hashtbl.create(64),
  dirty: Hashtbl.create(64),
  queue: [],
  ran: [],
  runs: 0,
  gave_up: false,
};

let all_keys = (ws: t): list(key) =>
  List.concat_map(
    (c: canvas) => List.map((k: cell) => (c.id, k.id), c.cells),
    ws,
  );

let mark = (e: engine, k: key) =>
  if (!Hashtbl.mem(e.dirty, k)) {
    Hashtbl.replace(e.dirty, k, ());
    e.queue = e.queue @ [k];
  };

/* Does `from` depend on `target`, through linked terms it used? */
let reaches = (e: engine, from: key, target: key): bool => {
  let rec go = (seen, todo) =>
    switch (todo) {
    | [] => false
    | [k, ...rest] when k == target => ignore(rest); true
    | [k, ...rest] when List.mem(k, seen) => go(seen, rest)
    | [k, ...rest] =>
      let next =
        switch (Hashtbl.find_opt(e.chains, k)) {
        | Some(ch) => ch.uses
        | None => []
        };
      go([k, ...seen], next @ rest);
    };
  go([], [from]);
};

let decl = (cv: canvas, name: string): option(entry) =>
  List.assoc_opt(name, List.rev(cv.context));

let rec refresh = (e: engine, ~stack: list(key), k: key): option(chain) =>
  switch (find_canvas(e.ws, fst(k)), find_cell(e.ws, fst(k), snd(k))) {
  | (Some(cv), Some(cl)) =>
    Hashtbl.remove(e.dirty, k);
    e.runs = e.runs + 1;
    let limit = 20 * max(1, List.length(all_keys(e.ws)));
    if (e.runs > limit) {
      e.gave_up = true;
      Hashtbl.find_opt(e.chains, k);
    } else {
      let old = Hashtbl.find_opt(e.chains, k);
      let ch = run_one(e, ~stack, cv, cl);
      Hashtbl.replace(e.chains, k, ch);
      if (!List.mem(k, e.ran)) {
        e.ran = [k, ...e.ran];
      };
      let changed =
        switch (old) {
        | Some(o) => linked_of(o) != linked_of(ch)
        | None => true
        };
      if (changed) {
        Hashtbl.iter(
          (k2, ch2: chain) =>
            if (k2 != k && List.mem(k, ch2.wants)) {
              mark(e, k2);
            },
          e.chains,
        );
      };
      Some(ch);
    };
  | _ =>
    Hashtbl.remove(e.dirty, k);
    None
  }
and ensure = (e: engine, ~stack: list(key), k: key): option(chain) =>
  switch (Hashtbl.find_opt(e.chains, k)) {
  | Some(ch) when !Hashtbl.mem(e.dirty, k) => Some(ch)
  | _ => refresh(e, ~stack, k)
  }
/* The linked term of live cell x, as seen from cell `self`. */
and live_target = (e: engine, ~stack, ~self: key, x: key): result(Hash.t, string) => {
  let title = cell_title(e.ws, fst(x), snd(x));
  if (x == self || List.mem(x, stack)) {
    Error("cyclic: " ++ title);
  } else {
    switch (ensure(e, ~stack=[self, ...stack], x)) {
    | None => Error("no such cell")
    | Some(_) when reaches(e, x, self) => Error("cyclic: " ++ title)
    | Some(ch) =>
      switch (linked_of(ch)) {
      | Some(h) => Ok(h)
      | None => Error(title ++ " does not link")
      }
    };
  };
}
and run_one = (e: engine, ~stack: list(key), cv: canvas, k: cell): chain => {
  let st = e.st;
  let self = (cv.id, k.id);
  let th = Pipeline.text(st, k.text);
  let cst = Pipeline.parse(st, th);
  let base = {
    canvas_id: cv.id,
    cell_id: k.id,
    text: th,
    cst,
    stree: None,
    named: None,
    esummary: None,
    structure: None,
    varmap: None,
    link: None,
    value: None,
    open_names: [],
    problems: [],
    uses: [],
    wants: [],
    nodes: [],
  };
  let finish = ch => {...ch, nodes: chain_nodes(st, ch)};
  if (cst.failed) {
    finish(base);
  } else {
    let stree = Pipeline.strip(st, cst.output);
    let named = Pipeline.desugar(st, stree.output);
    let esummary = Pipeline.summarise(st, named.output);
    let structure = Pipeline.shape(st, esummary.output);
    let varmap = Pipeline.vars(st, esummary.output);
    let free =
      switch (Store.get(st, esummary.output)) {
      | Some(Store.Esummary(es)) => Esummary.free_names(es)
      | _ => []
      };
    /* resolve the needed names, transitively */
    let resolved = Hashtbl.create(8);
    let problems = ref([]);
    let uses = ref([]);
    let wants = ref([]);
    let rec need = n =>
      if (!Hashtbl.mem(resolved, n)) {
        Hashtbl.replace(resolved, n, None);
        let term = h => {
          Hashtbl.replace(resolved, n, Some(Context.Term(h)));
          List.iter(need, Store.free_closure(st, h));
        };
        switch (decl(cv, n)) {
        | None => ()
        | Some(Pinned(h)) => term(h)
        | Some(Rename(y)) => Hashtbl.replace(resolved, n, Some(Context.Var(y)))
        | Some(Cell(c2, k2)) =>
          /* a cell is never triggered by its own change: a self-reference
             is cyclic every time, so re-running on it would only flip which
             member of a cycle wins */
          if ((c2, k2) != self) {
            wants := [(c2, k2), ...wants^];
          };
          switch (live_target(e, ~stack, ~self, (c2, k2))) {
          | Ok(h) =>
            uses := [(c2, k2), ...uses^];
            term(h);
          | Error(why) => problems := [(n, why), ...problems^]
          };
        };
      };
    List.iter(need, free);
    /* the full context: needed entries as resolved, the rest from cache */
    let entries =
      List.filter_map(
        ((n, en)) =>
          switch (Hashtbl.find_opt(resolved, n)) {
          | Some(Some(tgt)) => Some((n, tgt))
          | Some(None) => None
          | None =>
            switch (en) {
            | Pinned(h) => Some((n, Context.Term(h)))
            | Rename(y) => Some((n, Context.Var(y)))
            | Cell(c2, k2) =>
              switch (live_target(e, ~stack, ~self, (c2, k2))) {
              | Ok(h) => Some((n, Context.Term(h)))
              | Error(_) => None
              }
            }
          },
        cv.context,
      );
    let (ls, li) = Pipeline.link(st, Context.of_list(entries), esummary.output);
    let base = {
      ...base,
      stree: Some(stree),
      named: Some(named),
      esummary: Some(esummary),
      structure: Some(structure),
      varmap: Some(varmap),
      link: Some((ls, li)),
      problems: List.rev(problems^),
      uses: List.rev(uses^),
      wants: List.rev(wants^),
    };
    if (ls.failed) {
      finish(base);
    } else {
      let open_names = Store.free_closure(st, ls.output);
      let value = Pipeline.eval(st, ls.output);
      finish({...base, value: Some(value), open_names});
    };
  };
};

/* Bring the engine up to date with a new workspace. Returns the cells that
   re-ran, in the order they ran. */
let update = (e: engine, ws: t): list(key) => {
  let old = e.ws;
  e.ws = ws;
  e.ran = [];
  e.runs = 0;
  e.gave_up = false;
  /* removed cells: forget them, re-run whoever wanted them */
  List.iter(
    k =>
      if (!List.mem(k, all_keys(ws))) {
        Hashtbl.remove(e.chains, k);
        Hashtbl.remove(e.dirty, k);
        Hashtbl.iter(
          (k2, ch2: chain) =>
            if (List.mem(k, ch2.wants)) {
              mark(e, k2);
            },
          e.chains,
        );
      },
    all_keys(old),
  );
  /* new cells, edited text, changed context declarations */
  List.iter(
    (cv: canvas) => {
      let ocv = find_canvas(old, cv.id);
      let ctx_changed =
        switch (ocv) {
        | Some(o) => o.context != cv.context
        | None => true
        };
      List.iter(
        (k: cell) => {
          let changed =
            ctx_changed
            || (
              switch (find_cell(old, cv.id, k.id)) {
              | Some(ok) => ok.text != k.text
              | None => true
              }
            )
            || !Hashtbl.mem(e.chains, (cv.id, k.id));
          if (changed) {
            mark(e, (cv.id, k.id));
          };
        },
        cv.cells,
      );
    },
    ws,
  );
  let rec drain = () =>
    switch (e.queue) {
    | [] => ()
    | [k, ...rest] =>
      e.queue = rest;
      if (Hashtbl.mem(e.dirty, k) && !e.gave_up) {
        ignore(refresh(e, ~stack=[], k));
      } else {
        Hashtbl.remove(e.dirty, k);
      };
      drain();
    };
  drain();
  List.rev(e.ran);
};

let chain = (e: engine, k: key): option(chain) => Hashtbl.find_opt(e.chains, k);

let chains = (e: engine): list(chain) =>
  List.filter_map(k => chain(e, k), all_keys(e.ws));

/* Is a canvas's context closed? It is not if some name is needed and nothing
   binds it: a cell's own free names, or a name that a term the context offers
   needs in turn (that term is open, so anything linking to it would be too).
   Read from the engine's cache; runs nothing. */
let open_names_of = (e: engine, cv: canvas): list(string) => {
  let from_cells =
    List.concat_map(
      (k: cell) =>
        switch (chain(e, (cv.id, k.id))) {
        | Some(ch) => ch.open_names
        | None => []
        },
      cv.cells,
    );
  let from_entries =
    List.concat_map(
      ((_, en)) =>
        switch (en) {
        | Pinned(h) => Store.free_closure(e.st, h)
        | Rename(y) => [y]
        | Cell(c2, k2) =>
          switch (Option.bind(chain(e, (c2, k2)), linked_of)) {
          | Some(h) => Store.free_closure(e.st, h)
          | None => []
          }
        },
      cv.context,
    );
  List.fold_left(
    (acc, n) =>
      decl(cv, n) == None && !List.mem(n, acc) ? acc @ [n] : acc,
    [],
    from_cells @ from_entries,
  );
};

/* One-shot conveniences over a fresh engine. */
let run_all = (st: Store.t, ws: t): list(chain) => {
  let e = create(st);
  ignore(update(e, ws));
  chains(e);
};

let run = (st: Store.t, ws: t, cid: string, kid: string): option(chain) => {
  let e = create(st);
  ignore(update(e, ws));
  chain(e, (cid, kid));
};

let canvas_open_names = (st: Store.t, ws: t, cv: canvas): list(string) => {
  let e = create(st);
  ignore(update(e, ws));
  open_names_of(e, cv);
};
