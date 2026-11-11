/* The sharing ladder: which cells hold the same object at each level, and
 * why sharing changes from one level to the next.
 *
 * Rows are levels, columns are cells. At a level, cells holding one hash form
 * a class. A class with two or more members is drawn as a bar.
 *
 * Levels form a tree, not a line (`parent`): text, cst, syntax tree, named
 * and e-summary are a chain; structure and varmap are both projections of the
 * e-summary; linked is the e-summary under a context, and value comes from
 * linked. An e-summary is equal exactly when both its structure and its
 * varmap are.
 *
 * Between a level and its parent:
 *   merge  a class at the level gathers cells the parent kept apart
 *          (convergence: every arrow but `link` can only do this);
 *   split  a class at the parent falls apart at the level. Only `link`
 *          can do this, because it also reads a context.
 * Each mark carries explanations comparing one cell from each side.
 *
 * Read-only over the engine's chains; runs nothing. */

type level =
  | Text
  | Cst
  | Stree
  | Named
  | Esummary
  | Structure
  | Varmap
  | Linked
  | Value;

/* Display order, top to bottom. */
let all = [
  Text,
  Cst,
  Stree,
  Named,
  Esummary,
  Structure,
  Varmap,
  Linked,
  Value,
];

let name =
  fun
  | Text => "text"
  | Cst => "cst"
  | Stree => "syntax tree"
  | Named => "named"
  | Esummary => "e-summary"
  | Structure => "structure"
  | Varmap => "varmap"
  | Linked => "linked"
  | Value => "value";

/* What each level is computed from. */
let parent =
  fun
  | Text => None
  | Cst => Some(Text)
  | Stree => Some(Cst)
  | Named => Some(Stree)
  | Esummary => Some(Named)
  | Structure => Some(Esummary)
  | Varmap => Some(Esummary)
  | Linked => Some(Esummary)
  | Value => Some(Linked);

type key = Workspace.key;

let key_of = (ch: Workspace.chain): key => (ch.canvas_id, ch.cell_id);

/* A cell's object at a level. Failures are not objects worth sharing
   (`open: needs g` converges trivially), so they count as absent. */
let get = (st: Store.t, ch: Workspace.chain, l: level): option(Hash.t) => {
  let raw = {
    let step = (s: option(Pipeline.step)) =>
      switch (s) {
      | Some(s) when !s.failed => Some(s.output)
      | _ => None
      };
    switch (l) {
    | Text => Some(ch.text)
    | Cst => step(Some(ch.cst))
    | Stree => step(ch.stree)
    | Named => step(ch.named)
    | Esummary => step(ch.esummary)
    | Structure => step(ch.structure)
    | Varmap => step(ch.varmap)
    | Linked => Workspace.linked_of(ch)
    | Value => step(ch.value)
    };
  };
  Option.bind(raw, h => Store.is_failure(st, h) ? None : Some(h));
};

/* An object every closed term shares: the empty varmap. Sharing it says
   only "closed", so it is not drawn as a class. */
let trivial = (st: Store.t, h: Hash.t): bool =>
  switch (Store.get(st, h)) {
  | Some(Store.Vars([])) => true
  | _ => false
  };

/* ---- classes ------------------------------------------------------------ */

type klass = {
  level,
  hash: Hash.t,
  members: list(key) /* in the order of the chains given */
};

let classes = (st, chains: list(Workspace.chain), l: level): list(klass) => {
  let tbl = Hashtbl.create(16);
  let order = ref([]);
  List.iter(
    ch =>
      switch (get(st, ch, l)) {
      | None => ()
      | Some(h) when trivial(st, h) => ()
      | Some(h) =>
        switch (Hashtbl.find_opt(tbl, h)) {
        | Some(ms) => Hashtbl.replace(tbl, h, [key_of(ch), ...ms])
        | None =>
          Hashtbl.replace(tbl, h, [key_of(ch)]);
          order := [h, ...order^];
        }
      },
    chains,
  );
  List.rev_map(
    h =>
      {
        level: l,
        hash: h,
        members: List.rev(Hashtbl.find(tbl, h)),
      },
    order^,
  );
};

let shared = (cs: list(klass)) =>
  List.filter(c => List.length(c.members) > 1, cs);

/* ---- column order ------------------------------------------------------- */

/* Class ids per level, computed once: ids[l][c] is the rank of cell c's
   shared class at level l (largest classes first), or -1 if c shares
   nothing there. Scoring an order is then O(levels × cells) over ints. */
let class_ids = (st, chains: list(Workspace.chain), levels) => {
  let cells = Array.of_list(chains);
  let index = Hashtbl.create(16);
  Array.iteri((i, ch) => Hashtbl.replace(index, key_of(ch), i), cells);
  List.map(
    l => {
      let ids = Array.make(Array.length(cells), -1);
      let cs =
        shared(classes(st, chains, l))
        |> List.stable_sort((a, b) =>
             compare(List.length(b.members), List.length(a.members))
           );
      List.iteri(
        (r, c) =>
          List.iter(k => ids[Hashtbl.find(index, k)] = r, c.members),
        cs,
      );
      (l, ids, List.length(cs));
    },
    levels,
  );
};

/* Broken bars in an order (an array of cell indices): for each level, the
   number of runs of shared classes minus the number of classes. */
let score = (tables, perm: array(int)): int =>
  List.fold_left(
    (acc, (_, ids, n)) => {
      let starts = ref(0);
      Array.iteri(
        (i, c) => {
          let id = ids[c];
          if (id >= 0 && (i == 0 || ids[perm[i - 1]] != id)) {
            incr(starts);
          };
        },
        perm,
      );
      acc + starts^ - n;
    },
    0,
    tables,
  );

/* Bars broken by the order the chains are in. */
let fragments = (st, chains: list(Workspace.chain), levels): int =>
  score(
    class_ids(st, chains, levels),
    Array.init(List.length(chains), i => i),
  );

/* Move one cell at a time while that breaks fewer bars. Sorting alone
   cannot put unshared cells at the edge of a class they sit beside in
   another level (`d e a b c f`: value {a..e}, structure {a b c f}). */
let improve = (tables, perm: array(int)): array(int) => {
  let n = Array.length(perm);
  let moved = (p, i, j) => {
    let rest =
      Array.of_list(List.filteri((k, _) => k != i, Array.to_list(p)));
    Array.init(n, k =>
      if (k < j) {
        rest[k];
      } else if (k == j) {
        p[i];
      } else {
        rest[k - 1];
      }
    );
  };
  let rec go = (p, s, budget) =>
    if (s == 0 || budget == 0) {
      p;
    } else {
      let better = ref(None);
      let i = ref(0);
      while (better^ == None && i^ < n) {
        let j = ref(0);
        while (better^ == None && j^ < n) {
          if (i^ != j^) {
            let c = moved(p, i^, j^);
            let t = score(tables, c);
            if (t < s) {
              better := Some((c, t));
            };
          };
          incr(j);
        };
        incr(i);
      };
      switch (better^) {
      | Some((c, t)) => go(c, t, budget - 1)
      | None => p
      };
    };
  go(perm, score(tables, perm), 40);
};

/* Sort cells by class, level by level: shared classes by size, largest
   first, then everything unshared after them. Each level is tried as the
   first sort key, the rest following coarsest first; the best of those is
   then improved by single moves. The sort is stable, so ties keep workspace
   order. */
let order = (st, chains: list(Workspace.chain), levels: list(level)) => {
  let coarse_first =
    List.filter(
      l => List.mem(l, levels),
      [Value, Linked, Structure, Varmap, Esummary, Named, Stree, Cst, Text],
    );
  let tables = class_ids(st, chains, coarse_first);
  let n = List.length(chains);
  let ids_of = l => {
    let (_, ids, _) = List.find(((l', _, _)) => l' == l, tables);
    ids;
  };
  let key = (seq, c) =>
    List.map(
      l => {
        let id = ids_of(l)[c];
        id < 0 ? max_int : id;
      },
      seq,
    );
  let sorted_by = primary => {
    let seq = [primary, ...List.filter(l => l != primary, coarse_first)];
    Array.of_list(
      List.stable_sort(
        (a, b) => compare(key(seq, a), key(seq, b)),
        List.init(n, i => i),
      ),
    );
  };
  let candidates = [
    Array.init(n, i => i),
    ...List.map(sorted_by, coarse_first),
  ];
  let best =
    List.fold_left(
      ((bs, bp), p) => {
        let s = score(tables, p);
        s < bs ? (s, p) : (bs, bp);
      },
      (max_int, Array.init(n, i => i)),
      candidates,
    )
    |> snd;
  let cells = Array.of_list(chains);
  Array.to_list(Array.map(i => cells[i], improve(tables, best)));
};

/* ---- explanations ------------------------------------------------------- */

let obj = (st, ch, l) => Option.bind(get(st, ch, l), Store.get(st));

let named_of = (st, ch) =>
  switch (obj(st, ch, Named)) {
  | Some(Store.Named(n)) => Some(n)
  | _ => None
  };

let esummary_of = (st, ch) =>
  switch (obj(st, ch, Esummary)) {
  | Some(Store.Esummary(e)) => Some(e)
  | _ => None
  };

let rec binders = (n: Named.t): list(string) =>
  switch (n) {
  | Named.Lam(x, b) => [x, ...binders(b)]
  | Named.App(f, a) => binders(f) @ binders(a)
  | Named.If(c, a, b) => binders(c) @ binders(a) @ binders(b)
  | Named.Var(_)
  | Named.Nat(_)
  | Named.Prim(_) => []
  };

let braces = xs => "{" ++ String.concat(", ", xs) ++ "}";

/* What separates two varmaps: names only one side has, then names both have
   at different positions. */
let varmap_diff = (a: Varmap.t(string), b: Varmap.t(string)): string => {
  let only = (m, other) =>
    List.filter(k => Varmap.find(other, k) == None, Varmap.keys(m));
  let moved =
    List.filter_map(
      ((k, pt)) =>
        switch (Varmap.find(b, k)) {
        | Some(q) when q != pt =>
          Some(k ++ " at " ++ Postree.show(pt) ++ " vs " ++ Postree.show(q))
        | _ => None
        },
      a,
    );
  let names =
    switch (only(a, b), only(b, a)) {
    | ([], []) => []
    | (xs, ys) => ["free names " ++ braces(xs) ++ " vs " ++ braces(ys)]
    };
  switch (names @ moved) {
  | [] => "same varmap"
  | parts => String.concat("; ", parts)
  };
};

/* Name a linked hash by the cell that links to it, when there is one. */
let target_name = (ws, chains, h) =>
  switch (
    List.find_opt(
      (ch: Workspace.chain) => Workspace.linked_of(ch) == Some(h),
      chains,
    )
  ) {
  | Some(ch) => Workspace.cell_title(ws, ch.canvas_id, ch.cell_id)
  | None => "@" ++ String.sub(h, 0, 6)
  };

let show_target = (ws, chains, t: option(Context.target)) =>
  switch (t) {
  | Some(Context.Term(h)) => target_name(ws, chains, h)
  | Some(Context.Var(y)) => "?" ++ y
  | None => "free"
  };

let reduced = (ch: Workspace.chain) =>
  switch (ch.link) {
  | Some((_, li)) => li.reduced
  | None => []
  };

/* Two cells agree on the e-summary but not on linked: the contexts they
   linked under disagree somewhere in the transitive closure. */
let context_split = (ws, chains, a, b) => {
  let ca = reduced(a);
  let cb = reduced(b);
  let names =
    List.sort_uniq(compare, Context.names(ca) @ Context.names(cb));
  let diffs =
    List.filter_map(
      n => {
        let ta = Context.find(ca, n);
        let tb = Context.find(cb, n);
        ta == tb
          ? None
          : Some(
              n
              ++ " ↦ "
              ++ show_target(ws, chains, ta)
              ++ " vs "
              ++ show_target(ws, chains, tb),
            );
      },
      names,
    );
  switch (diffs) {
  | [] => "contexts differ"
  | ds => "context: " ++ String.concat("; ", ds)
  };
};

/* Two cells with different e-summaries link to one object: their names go
   to the same targets. */
let context_merge = (st, ws, chains, a, b) => {
  let side = ch => {
    let ctx = reduced(ch);
    let free =
      switch (esummary_of(st, ch)) {
      | Some(e) => Esummary.free_names(e)
      | None => []
      };
    /* group names by target */
    let groups =
      List.fold_left(
        (acc, n) => {
          let t = show_target(ws, chains, Context.find(ctx, n));
          switch (List.assoc_opt(t, acc)) {
          | Some(ns) => [(t, ns @ [n]), ...List.remove_assoc(t, acc)]
          | None => acc @ [(t, [n])]
          };
        },
        [],
        free,
      );
    String.concat(
      ", ",
      List.map(
        ((t, ns)) => String.concat(", ", ns) ++ " ↦ " ++ t,
        groups,
      ),
    );
  };
  "different names, same targets: " ++ side(a) ++ "  |  " ++ side(b);
};

/* Explain one step, from level p to its child l, for two cells. */
let explain_step = (st, ws, chains, p: level, l: level, a, b): string =>
  switch (p, l) {
  | (Text, Cst) => "the cst is the text, re-encoded"
  | (Cst, Stree) => "layout and comments only"
  | (Stree, Named) => "sugar or parentheses only"
  | (Named, Esummary) =>
    switch (named_of(st, a), named_of(st, b)) {
    | (Some(x), Some(y)) =>
      "bound names only: "
      ++ braces(binders(x))
      ++ " vs "
      ++ braces(binders(y))
    | _ => "bound names only"
    }
  | (Esummary, Structure) =>
    switch (esummary_of(st, a), esummary_of(st, b)) {
    | (Some(x), Some(y)) => "same shape; " ++ varmap_diff(x.vars, y.vars)
    | _ => "same shape, different free variables"
    }
  | (Esummary, Varmap) =>
    switch (esummary_of(st, a), esummary_of(st, b)) {
    | (Some(x), Some(y)) =>
      "same free names in the same places; shapes differ: "
      ++ Structure.show(x.structure)
      ++ " vs "
      ++ Structure.show(y.structure)
    | _ => "same free names in the same places; shapes differ"
    }
  | (Esummary, Linked) =>
    get(st, a, Esummary) == get(st, b, Esummary)
      ? context_split(ws, chains, a, b) : context_merge(st, ws, chains, a, b)
  | (Linked, Value) =>
    "different programs, one result"
    ++ (
      switch (obj(st, a, Value)) {
      | Some(o) => ": " ++ Store.show_obj(o)
      | None => ""
      }
    )
  | _ => "differs at " ++ name(p)
  };

/* The path from an ancestor down to a level, both included. */
let path = (from: level, to_: level): list(level) => {
  let rec up = (l, acc) =>
    l == from
      ? Some([l, ...acc])
      : (
        switch (parent(l)) {
        | Some(p) => up(p, [l, ...acc])
        | None => None
        }
      );
  Option.value(up(to_, []), ~default=[from, to_]);
};

/* Explain why a and b relate differently at `p` and `l`, where p is l's
   nearest shown ancestor. Hidden levels in between are walked: the
   explanation is for the step where the relation actually changes. */
let explain = (st, ws, chains, p: level, l: level, a, b): string => {
  let same = m => get(st, a, m) != None && get(st, a, m) == get(st, b, m);
  let rec walk = levels =>
    switch (levels) {
    | [x, y, ...rest] =>
      same(x) != same(y)
        ? explain_step(st, ws, chains, x, y, a, b) : walk([y, ...rest])
    | _ => explain_step(st, ws, chains, p, l, a, b)
    };
  walk(path(p, l));
};

/* ---- marks -------------------------------------------------------------- */

type kind =
  | Merge
  | Split;

type mark = {
  kind,
  level, /* the lower level, where the bar joins or breaks */
  from: level, /* its nearest shown ancestor */
  hash: Hash.t, /* the class: at `level` for a merge, at `from` for a split */
  groups: list(list(key)), /* the members, partitioned by the other level */
  why: list(string) /* first group against each other group */
};

/* Nearest ancestor among the shown levels. */
let rec shown_parent = (levels, l) =>
  switch (parent(l)) {
  | None => None
  | Some(p) => List.mem(p, levels) ? Some(p) : shown_parent(levels, p)
  };

let partition = (st, chains_by_key, l, members) => {
  let groups = ref([]);
  List.iter(
    k => {
      let g = get(st, chains_by_key(k), l);
      switch (List.assoc_opt(g, groups^)) {
      | Some(ks) =>
        groups := [(g, ks @ [k]), ...List.remove_assoc(g, groups^)]
      | None => groups := groups^ @ [(g, [k])]
      };
    },
    members,
  );
  List.map(snd, groups^);
};

let marks =
    (st, ws, chains: list(Workspace.chain), levels: list(level))
    : list(mark) => {
  let by_key = k => List.find(ch => key_of(ch) == k, chains);
  let why = (p, l, groups) =>
    switch (groups) {
    | [[a, ..._], ...rest] =>
      List.map(
        g => explain(st, ws, chains, p, l, by_key(a), by_key(List.hd(g))),
        rest,
      )
      /* one line per distinct reason */
      |> List.fold_left((acc, w) => List.mem(w, acc) ? acc : acc @ [w], [])
    | _ => []
    };
  List.concat_map(
    l =>
      switch (shown_parent(levels, l)) {
      | None => []
      | Some(p) =>
        let merges =
          List.filter_map(
            c => {
              let groups = partition(st, by_key, p, c.members);
              List.length(groups) > 1
                ? Some({
                    kind: Merge,
                    level: l,
                    from: p,
                    hash: c.hash,
                    groups,
                    why: why(p, l, groups),
                  })
                : None;
            },
            shared(classes(st, chains, l)),
          );
        let splits =
          List.filter_map(
            c => {
              let groups = partition(st, by_key, l, c.members);
              List.length(groups) > 1
                ? Some({
                    kind: Split,
                    level: l,
                    from: p,
                    hash: c.hash,
                    groups,
                    why: why(p, l, groups),
                  })
                : None;
            },
            shared(classes(st, chains, p)),
          );
        merges @ splits;
      },
    levels,
  );
};
