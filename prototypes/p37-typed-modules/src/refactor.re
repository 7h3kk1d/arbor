/* p31: renaming and wiring as editing operations on a draft.
 *
 * Names look down only (p30): a term in directory `dt` that says `y` means
 * `dt/y` if that exists; otherwise `y` is open at `dt` and passes up
 * unchanged until a container wires it (`a` wires its child `c`'s open name
 * `y` to a path below `a`, or to one of `a`'s own open names).
 *
 * Renaming the entry at `old` to `leaf` breaks every use that meant `old`
 * (or something below it). Two ways to keep them working:
 *
 *   Wire     (the default) the callers' text is left alone and the wiring
 *            moves: every wire that targeted `old` targets the new path, and
 *            a use that found `old` by looking down is wired, by the
 *            directory above it, to the new path. A term at the root has
 *            no container, so its text is rewritten instead.
 *   Rewrite  Unison-style: the callers' text says the new name. A use that
 *            went through a wire says it as seen from the wiring directory,
 *            and the wire is renamed with it (or dropped, when the new path
 *            is below the caller).
 *
 * Grafted (sealed) directories are not looked into: their names are theirs. */

open Working;

let segs = Translate.segs_of;
let path_str = String.concat("/");

let rec is_prefix = (p, l) =>
  switch (p, l) {
  | ([], _) => true
  | ([x, ...p], [y, ...l]) => x == y && is_prefix(p, l)
  | _ => false
  };

let rec drop = (n, l) => n <= 0 ? l : (switch (l) { | [] => [] | [_, ...r] => drop(n - 1, r) });
let drop_last = l => List.rev(List.tl(List.rev(l)));
let last = l => List.hd(List.rev(l));

/* the items of the directory at `p` */
let rec items_at = (d: draft, p): option(draft) =>
  switch (p) {
  | [] => Some(d)
  | [k, ...rest] =>
    switch (Working.find_item(d, k, ~slot=true)) {
    | Some(Dir(sub)) => items_at(sub.items, rest)
    | _ => None
    }
  };

/* Is there an entry at `p`? A path into a sealed graft counts. */
let rec exists = (d: draft, p) =>
  switch (p) {
  | [] => true
  | [k] => Working.find_any(d, k) != None
  | [k, ...rest] =>
    switch (Working.find_item(d, k, ~slot=true)) {
    | None
    | Some(Wires(_))
    | Some(Text(_)) => false
    | Some(Sealed(_)) => true
    | Some(Dir(sub)) => exists(sub.items, rest)
    }
  };

/* every authored term: (directory, name, text) */
let rec terms = (~dir=[], d: draft) =>
  List.concat_map(
    ((k, i)) =>
      switch (i) {
      | Text(s) => [(dir, k, s)]
      | Dir(sub) => terms(~dir=dir @ [k], sub.items)
      | _ => []
      },
    d,
  );

/* the free names of a term's text (none if it does not parse) */
let free_names = (s: string): list(string) =>
  switch (Syntax.parse(s)) {
  | Ok(r) =>
    switch (Named.free_names(Named.of_stree(Stree.of_cst(r.body)))) {
    | xs => xs
    | exception (Named.Desugar(_)) => []
    }
  | Error(_) => []
  };

/* The first wire a name meets on its way up: in directory `a`, child `c`,
   key `y`, target text `z`. */
type hop = {
  a: list(string),
  c: string,
  y: string,
  z: string,
};

/* What `y`, said by a term in `dt`, means: the full path it reaches, and the
   first wire on the way (None when found by looking down). */
let means = (d: draft, dt, y): option((list(string), option(hop))) =>
  if (exists(d, dt @ segs(y))) {
    Some((dt @ segs(y), None));
  } else {
    let rec up = (dt, y, first) =>
      switch (dt) {
      | [] => None
      | _ =>
        let a = drop_last(dt);
        let c = last(dt);
        let w = Option.value(Option.map(wires_in, items_at(d, a)), ~default=[]);
        switch (Option.bind(List.assoc_opt(c, w), List.assoc_opt(y))) {
        | Some(Namespace.To(z)) =>
          let first = first == None ? Some({a, c, y, z}) : first;
          exists(d, a @ segs(z)) ? Some((a @ segs(z), first)) : up(a, z, first);
        | Some(Namespace.Clash(_)) => None
        | None => up(a, y, first)
        };
      };
    up(dt, y, None);
  };

/* ---- text rewriting ------------------------------------------------------ */

/* p36: occurrences, found through the parser's own scoping.

   Every identifier token is numbered in the CST. A token is in a *use*
   position when it names something (a variable, a type name, the module of
   a type path or of a qualified constructor); anything else (a binder, a
   label) is not. Use `i` of `from` is a free occurrence exactly when, with
   it and every non-use token spelled `from` renamed to a fresh name, the
   fresh name is free: if `i` was bound, its binder was renamed with it. So
   no list of binding forms is kept here; Named's scoping (the same that
   builds the term) decides. Positions, layout and comments are the CST's,
   untouched. */
let fresh = "__rn'";

let tokens = (body: Cst.t): list((int, bool, string)) => {
  let n = ref(0);
  let out = ref([]);
  let rec go = (Cst.Node(kind, items)) =>
    List.iteri(
      (j, it) =>
        switch (it) {
        | Cst.C(k) =>
          let use =
            switch (kind, j) {
            | ("var", 0)
            | ("tname", 0)
            | ("tpath", 0)
            | ("qctor", 0) => true
            | _ => false
            };
          out := [(n^, use, k.text), ...out^];
          incr(n);
        | Cst.N(m) => go(m)
        | Cst.P(_) => ()
        },
      items,
    );
  go(body);
  List.rev(out^);
};

/* the CST with token `i` spelled `f(i)` where that is Some */
let respell = (body: Cst.t, f: int => option(string)): Cst.t => {
  let n = ref(0);
  let rec go = (Cst.Node(kind, items)) =>
    Cst.Node(
      kind,
      List.map(
        fun
        | Cst.C(k) => {
            let i = n^;
            incr(n);
            Cst.C(switch (f(i)) {
                  | Some(t) => {...k, text: t}
                  | None => k
                  });
          }
        | Cst.N(m) => Cst.N(go(m))
        | p => p,
        items,
      ),
    );
  go(body);
};

/* the uses of `from` in a parsed term: (free ones, bound ones), by token */
let occurrences = (r: Cst.root, ~from): (list(int), list(int)) => {
  let ts = tokens(r.body);
  let uses = List.filter_map(((i, u, t)) => u && t == from ? Some(i) : None, ts);
  let others = List.filter_map(((i, u, t)) => !u && t == from ? Some(i) : None, ts);
  List.partition(
    i => {
      let s' = Cst.print({...r, body: respell(r.body, j => j == i || List.mem(j, others) ? Some(fresh) : None)});
      List.mem(fresh, free_names(s'));
    },
    uses,
  );
};

/* `from` replaced by `to_` at every free occurrence (in a term, a type, a
   type path, a qualified constructor). None if that would capture (a
   binder named `to_` around one), miss one, or the text does not parse. */
let rename_in_text = (s, ~from, ~to_): option(string) =>
  switch (Syntax.parse(s)) {
  | Error(_) => None
  | Ok(r) =>
    let (free, _) = occurrences(r, ~from);
    let s' = Cst.print({...r, body: respell(r.body, i => List.mem(i, free) ? Some(to_) : None)});
    let want = List.sort_uniq(compare, List.map(x => x == from ? to_ : x, free_names(s)));
    List.sort_uniq(compare, free_names(s')) == want ? Some(s') : None;
  };

/* A declaration's own name (`type Tree a = … Tree a …`, `type alias Vec =
   …`) is a recursive binder: renaming the entry renames it, and the uses
   it binds. Being a binder, it does not change the term's hash. None if
   the text is not a declaration named `from`. */
let rename_declared = (s, ~from, ~to_): option(string) =>
  switch (Syntax.parse(s)) {
  | Error(_) => None
  | Ok(r) =>
    let head =
      switch (r.body) {
      | Cst.Node("decl", [_, Cst.C(k), ..._])
      | Cst.Node("alias", [_, _, Cst.C(k), ..._]) when k.text == from => true
      | _ => false
      };
    if (!head) {
      None;
    } else {
      /* the head is the first content token of a declaration */
      let (_, bound) = occurrences(r, ~from);
      let first = List.find_map(((i, _, t)) => t == from ? Some(i) : None, tokens(r.body));
      let s' = Cst.print({...r, body: respell(r.body, i => List.mem(i, bound) || Some(i) == first ? Some(to_) : None)});
      List.sort_uniq(compare, free_names(s')) == List.sort_uniq(compare, free_names(s)) ? Some(s') : None;
    };
  };

/* ---- draft edits --------------------------------------------------------- */

/* Rewrite the wires of every materialised directory. */
let rec map_wires = (~dir=[], d: draft, f: (list(string), Namespace.wires) => Namespace.wires): draft => {
  let d =
    List.map(
      ((k, i)) =>
        switch (i) {
        | Dir(sub) => (k, Dir({...sub, items: map_wires(~dir=dir @ [k], sub.items, f)}))
        | i => (k, i)
        },
      d,
    );
  let w = wires_in(d);
  let w' = f(dir, w);
  w' == w ? d : with_wires(d, w');
};

let set_wire = (d, ~a, ~c, ~y, ~target) => Working.wire(d, ~dir=a, ~child=c, ~name=y, ~target);

let set_text_at = (d, dt, k, s) => Working.set_text(d, dt @ [k], s);

type mode =
  | Wire
  | Rewrite;

/* Rename the entry at `old` to `leaf`, keeping its uses: see the header.
   The notes say what was done to which term. */
let rec rename = (~mode, d: draft, old: list(string), leaf: string): (draft, list(string)) =>
  if (!Syntax.is_name(leaf)) {
    (d, [leaf ++ " is not a name (letters, digits, _ and ', not a keyword)"]);
  } else {
    rename_ok(~mode, d, old, leaf);
  }
and rename_ok = (~mode, d: draft, old: list(string), leaf: string): (draft, list(string)) => {
  let neu = drop_last(old) @ [leaf];
  /* the uses, before anything moves */
  let found = uses(d, old);
  /* the parent wires its children by name: the renamed child's wires go
     with it */
  let parent = drop_last(old);
  let rekey = (items: draft) => {
    let w = wires_in(items);
    switch (List.assoc_opt(last(old), w)) {
    | Some(mine) => with_wires(items, [(leaf, mine), ...List.remove_assoc(last(old), w)])
    | None => items
    };
  };
  let d = Working.rename_at(d, old, leaf);
  /* p36: a declaration says its own name; it follows (phase 3: renaming
     core/geom/Vec left `type alias Vec`) */
  let (d, declared) =
    switch (Option.bind(items_at(d, drop_last(neu)), it => List.assoc_opt(leaf, it))) {
    | Some(Text(s)) =>
      switch (rename_declared(s, ~from=last(old), ~to_=leaf)) {
      | Some(s') => (set_text_at(d, drop_last(neu), leaf, s'), [path_str(neu) ++ ": declared as " ++ leaf])
      | None => (d, [])
      }
    | _ => (d, [])
    };
  let d =
    parent == []
      ? rekey(d)
      : Working.update_at(d, parent, cur =>
          switch (cur) {
          | Some(Dir(sub)) => Some(Dir({...sub, items: rekey(sub.items)}))
          | other => other
          }
        );
  let (d, notes) = relink(~mode, d, ~old, ~neu, found);
  (d, declared @ notes);
}

/* every use of `old` (or below it) in the draft's terms: (directory, term,
   name, full path reached, first wire). Terms inside `old` see their
   neighbours under the same relative names, so they are left be. */
and uses = (d: draft, old: list(string)) =>
    List.concat_map(
      ((dt, k, s)) =>
        is_prefix(old, dt)
          ? []
          : List.filter_map(
              y =>
                switch (means(d, dt, y)) {
                | Some((full, first)) when is_prefix(old, full) => Some((dt, k, y, full, first))
                | _ => None
                },
              free_names(s),
            ),
      terms(d),
    )

/* Move the uses `found` of `old` to `neu`: wires aimed at `old` are
   retargeted; then each use is wired (or, in Rewrite mode or with no
   container, its text rewritten). Used by renaming, and by upgrading a
   dependency whose new version renamed something. */
and relink = (~mode, d: draft, ~old, ~neu, found): (draft, list(string)) => {
  let uses = found;
  let moved = p => is_prefix(old, p) ? neu @ drop(List.length(old), p) : p;
  let rel = (a, full) => path_str(drop(List.length(a), moved(full)));
  let moved_wires = ref([]);
  /* every wire aimed at or below `old` follows it */
  let d =
    map_wires(d, (a, w) =>
      is_prefix(old, a)
        ? w
        : List.map(
            ((c, ws)) =>
              (
                c,
                List.map(
                  ((y, wire)) =>
                    switch (wire) {
                    | Namespace.To(z) when is_prefix(old, a @ segs(z)) =>
                      moved_wires := [(a == [] ? "" : path_str(a) ++ "/") ++ c ++ ": " ++ y, ...moved_wires^];
                      (y, Namespace.To(rel(a, a @ segs(z))));
                    | wire => (y, wire)
                    },
                  ws,
                ),
              ),
            w,
          )
    );
  let notes = ref([]);
  let note = s => notes := [s, ...notes^];
  switch (List.length(moved_wires^)) {
  | 0 => ()
  | n =>
    note(
      string_of_int(n) ++ (n == 1 ? " wire" : " wires") ++ " now aimed at " ++ path_str(neu) ++ " ("
      ++ String.concat(", ", List.rev(moved_wires^)) ++ ")",
    )
  };
  let rewrite = (d, dt, k, y, y') =>
    switch (Working.find_item(Option.value(items_at(d, dt), ~default=[]), k, ~slot=false)) {
    | Some(Text(s)) =>
      switch (rename_in_text(s, ~from=y, ~to_=y')) {
      | Some(s') =>
        note(path_str(dt @ [k]) ++ ": " ++ y ++ " → " ++ y');
        set_text_at(d, dt, k, s');
      | None =>
        note(path_str(dt @ [k]) ++ ": could not rewrite " ++ y ++ " (a binder of that name?)");
        d;
      }
    | _ => d
    };
  let d =
    List.fold_left(
      (d, (dt, k, y, full, first)) =>
        switch (first, mode) {
        /* found by looking down */
        | (None, Rewrite) => rewrite(d, dt, k, y, rel(dt, full))
        | (None, Wire) when dt == [] => rewrite(d, dt, k, y, rel(dt, full))
        | (None, Wire) =>
          let a = drop_last(dt);
          let c = last(dt);
          note(path_str(dt @ [k]) ++ ": " ++ y ++ " wired in " ++ (a == [] ? "/" : path_str(a) ++ "/") ++ " to " ++ rel(a, full));
          set_wire(d, ~a, ~c, ~y, ~target=rel(a, full));
        /* through a wire: already retargeted. Rewrite makes the text say
           the new name: as seen from the term if it is below it (and the
           wire goes), else as seen from the wiring directory, wired
           there under that name */
        | (Some(h), Rewrite) when is_prefix(dt, moved(full)) =>
          let d = rewrite(d, dt, k, y, rel(dt, full));
          set_wire(d, ~a=h.a, ~c=h.c, ~y, ~target="");
        | (Some(h), Rewrite) =>
          let y' = rel(h.a, full);
          let d = rewrite(d, dt, k, y, y');
          let d = set_wire(d, ~a=h.a, ~c=h.c, ~y, ~target="");
          set_wire(d, ~a=h.a, ~c=h.c, ~y=y', ~target=y');
        | (Some(_), _) => d
        },
      d,
      uses,
    );
  (d, List.sort_uniq(compare, notes^));
};

/* the first wire `y` (open at `dt`) meets on its way up, if any */
let first_wire = (d: draft, dt, y): option(hop) => {
  let rec up = dt =>
    switch (dt) {
    | [] => None
    | _ =>
      let a = drop_last(dt);
      let c = last(dt);
      let w = Option.value(Option.map(wires_in, items_at(d, a)), ~default=[]);
      switch (Option.bind(List.assoc_opt(c, w), List.assoc_opt(y))) {
      | Some(Namespace.To(z)) => Some({a, c, y, z})
      | Some(Namespace.Clash(_)) => Some({a, c, y, z: ""})
      | None => up(a)
      };
    };
  up(dt);
};

/* Wire a term's open (or wired) name `y` to `target`, a path as seen from
   the root ("" unwires it). The wire goes where the name is wired now, or
   at the root if that one cannot reach the target (or there is none). */
let wire_name = (d: draft, term: list(string), y, target): result(draft, string) => {
  let dt = drop_last(term);
  if (dt == []) {
    Error("a term at the root has no container to wire it: edit its text");
  } else if (target != "" && !exists(d, segs(target))) {
    Error(target ++ " is not in this tree");
  } else if (exists(d, dt @ segs(y))) {
    Error(y ++ " is found below " ++ path_str(dt) ++ "/: rename that, or edit the text");
  } else {
    let at_root = d => set_wire(d, ~a=[], ~c=List.hd(dt), ~y, ~target);
    switch (first_wire(d, dt, y)) {
    | Some(h) when target == "" => Ok(set_wire(d, ~a=h.a, ~c=h.c, ~y, ~target=""))
    | Some(h) when is_prefix(h.a, segs(target)) =>
      Ok(set_wire(d, ~a=h.a, ~c=h.c, ~y, ~target=path_str(drop(List.length(h.a), segs(target)))))
    | Some(h) => Ok(at_root(set_wire(d, ~a=h.a, ~c=h.c, ~y, ~target="")))
    | None => Ok(at_root(d))
    };
  };
};

/* ---- suggestions ------------------------------------------------------------ */

let distance = (a: string, b: string): int => {
  let n = String.length(a);
  let m = String.length(b);
  let row = Array.init(m + 1, j => j);
  for (i in 1 to n) {
    let prev = ref(row[0]);
    row[0] = i;
    for (j in 1 to m) {
      let cur = row[j];
      row[j] = min(min(row[j] + 1, row[j - 1] + 1), prev^ + (a.[i - 1] == b.[j - 1] ? 0 : 1));
      prev := cur;
    };
  };
  row[m];
};

/* For a name `x` open at `dir`: a close spelling (a typo) of a path below
   `dir` or any directory above it (autowiring connects those), or of a name
   wired above; else a term anywhere with the same last segment. */
let suggest = (d: draft, dir: list(string), x: string): option(string) => {
  let all = List.map(((dt, k, _)) => dt @ [k], terms(d));
  let rec ancestors = dir => dir == [] ? [[]] : [dir, ...ancestors(drop_last(dir))];
  let below =
    List.concat_map(
      a =>
        List.filter_map(
          p => is_prefix(a, p) && List.length(p) > List.length(a) ? Some(path_str(drop(List.length(a), p))) : None,
          all,
        ),
      ancestors(dir),
    );
  let rec wired_above = dir =>
    switch (dir) {
    | [] => []
    | _ =>
      let a = drop_last(dir);
      let ws = Option.value(Option.map(wires_in, items_at(d, a)), ~default=[]);
      List.map(fst, Option.value(List.assoc_opt(last(dir), ws), ~default=[])) @ wired_above(a);
    };
  let near =
    List.sort_uniq(compare, below @ wired_above(dir))
    |> List.filter(c => c != x && distance(c, x) <= max(1, String.length(x) / 4))
    |> List.sort((a, b) => compare(distance(a, x), distance(b, x)));
  switch (near) {
  | [c, ..._] => Some(c)
  | [] =>
    let leaf = last(segs(x));
    switch (List.find_opt(p => last(p) == leaf, all)) {
    | Some(p) => Some(path_str(p))
    | None => None
    };
  };
};

/* ---- upgrading a dependency ---------------------------------------------------- */

/* What a new version of a dependency renamed: an entry of the old version
   whose text is gone from that path but sits, unchanged, at a new path.
   `reused`: the new version has something else at the old path, so wiring
   the old name to the new one would make one spelling mean two things. */
type renamed = {
  from: list(string), /* relative to the dependency */
  to_: list(string),
  reused: bool,
};

let dep_renames = (st: Store.t, old_c: Hash.t, new_c: Hash.t): list(renamed) => {
  let entries = c => Translate.flatten(st, Translate.at(st, Store.L_text, c));
  let olds = entries(old_c);
  let news = entries(new_c);
  List.filter_map(
    ((p, h)) =>
      switch (List.assoc_opt(p, news)) {
      | Some(h') when h' == h => None /* unchanged */
      | now =>
        switch (List.find_opt(((q, h')) => h' == h && !List.mem_assoc(q, olds), news)) {
        | Some((q, _)) => Some({from: p, to_: q, reused: now != None})
        | None => None
        }
      },
    olds,
  );
};

/* what upgrading the dependency at `dep` from `old_c` to `new_c` asks of
   this draft: each rename that something here uses, with those uses */
let upgrade_advice = (st, d: draft, dep: list(string), old_c, new_c) =>
  List.filter_map(
    (r: renamed) =>
      switch (uses(d, dep @ r.from)) {
      | [] => None
      | us => Some((r, us))
      },
    dep_renames(st, old_c, new_c),
  );

/* follow the renames: wire the old names to the new ones (an alias), or
   rewrite the callers' text */
let follow_renames = (~mode, d: draft, dep, advice) =>
  List.fold_left(
    ((d, notes), ((r: renamed), us)) => {
      let (d, n) = relink(~mode, d, ~old=dep @ r.from, ~neu=dep @ r.to_, us);
      (d, notes @ n);
    },
    (d, []),
    advice,
  );

/* ---- aliases ------------------------------------------------------------------ */

/* A name is an alias where a wire sends it somewhere its spelling does not
   say (after a wire-mode rename, or a followed dependency rename). */
let aliases = (d: draft) =>
  List.concat_map(
    ((dt, k, s)) =>
      List.filter_map(
        y =>
          if (exists(d, dt @ segs(y))) {
            None;
          } else {
            switch (means(d, dt, y)) {
            | Some((full, Some(h))) when full != h.a @ segs(y) => Some((dt, k, y, full, h))
            | _ => None
            };
          },
        List.sort_uniq(compare, free_names(s)),
      ),
    terms(d),
  );

/* Make every alias say what it means: the text names the path it reaches
   (as seen from the term when that is below it, else from the wiring
   directory, wired there under that name), and the old wire goes. */
let normalize = (d: draft): (draft, list(string)) =>
  List.fold_left(
    ((d, notes), (dt, k, y, full, h)) => {
      let below = is_prefix(dt, full);
      let y' = path_str(drop(List.length(below ? dt : h.a), full));
      switch (Option.bind(items_at(d, dt), items => Working.find_item(items, k, ~slot=false))) {
      | Some(Text(s)) =>
        switch (rename_in_text(s, ~from=y, ~to_=y')) {
        | Some(s') =>
          let d = Working.set_text(d, dt @ [k], s');
          let d = set_wire(d, ~a=h.a, ~c=h.c, ~y, ~target="");
          let d = below ? d : set_wire(d, ~a=h.a, ~c=h.c, ~y=y', ~target=y');
          (d, notes @ [path_str(dt @ [k]) ++ ": " ++ y ++ " → " ++ y']);
        | None => (d, notes @ [path_str(dt @ [k]) ++ ": could not rewrite " ++ y])
        }
      | _ => (d, notes)
      };
    },
    (d, []),
    aliases(d),
  );
