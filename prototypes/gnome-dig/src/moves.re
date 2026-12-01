/* p36: what differs between two commits of a package, counted in terms at
 * the typed level, where names are gone (after the user, 2026-11-25: copies
 * of one package need not agree; at the inner levels they are content
 * addressed and what they share is one object).
 *
 *   entries        a package's terms at a level, and its own grafts as one
 *                  entry each (a moved dependency is one difference)
 *   changes        changed / gone / came / moved: a vanished path whose
 *                  object reappears at exactly one new path moved (a
 *                  rename that only rewrote annotations is no change at all)
 *   renamed        for a name that no longer resolves under a graft: the
 *                  path it moved to in the grafted package's new version,
 *                  found by comparing it with the version grafted before
 *                  (phase 4: four packages met `append` as an open name and
 *                  found `concat` by hand) */

type change =
  | Changed(string)
  | Gone(string)
  | Came(string)
  | Moved(string, string);

let show =
  fun
  | Changed(p) => "~" ++ p
  | Gone(p) => "-" ++ p
  | Came(p) => "+" ++ p
  | Moved(p, q) => p ++ "→" ++ q;

let rec entries = (st, h): list((string, Hash.t)) =>
  switch (Translate.view(st, h)) {
  | None => []
  | Some(ns) =>
    List.concat_map(
      ((n, e)) =>
        switch (e) {
        | Namespace.Term(t) => [(n, t)]
        | Namespace.Graft(g) => [(n ++ "/", g)]
        | Namespace.Child(c) => List.map(((p, t)) => (n ++ "/" ++ p, t), entries(st, c))
        },
      ns.entries,
    )
  };

/* a commit's entries at the typed level; at text if it does not build */
let typed_entries = (st, h) =>
  switch (entries(st, Translate.at(st, Store.L_typed, h))) {
  | [] => entries(st, h)
  | es => es
  | exception _ => entries(st, h)
  };

let changes = (sa, a, sb, b): (int, list(change)) => {
  let ea = typed_entries(sa, a) and eb = typed_entries(sb, b);
  let ps = List.sort_uniq(compare, List.map(fst, ea) @ List.map(fst, eb));
  let came = List.filter(p => List.mem_assoc(p, eb) && !List.mem_assoc(p, ea), ps);
  let moved = p =>
    switch (List.filter(q => List.assoc(q, eb) == List.assoc(p, ea), came)) {
    | [q] => Some(q)
    | _ => None
    };
  let ch =
    List.filter_map(
      p =>
        switch (List.assoc_opt(p, ea), List.assoc_opt(p, eb)) {
        | (Some(x), Some(y)) when x == y => None
        | (Some(_), Some(_)) => Some(Changed(p))
        | (Some(_), None) => Some(Option.fold(~none=Gone(p), ~some=q => Moved(p, q), moved(p)))
        | (None, Some(_)) => Some(Came(p))
        | (None, None) => None
        },
      ps,
    );
  let targets = List.filter_map(fun | Moved(_, q) => Some(q) | _ => None, ch);
  (List.length(eb), List.filter(fun | Came(q) => !List.mem(q, targets) | _ => true, ch));
};

/* the grafts met walking `segs` down from commit `h`: (depth, graft) */
let grafts_along = (st, h, segs): list((int, Hash.t)) => {
  let rec go = (h, i, segs, acc) =>
    switch (segs, Translate.view(st, h)) {
    | ([s, ...rest], Some(ns)) =>
      switch (Namespace.find_slot(ns, s)) {
      | Some(Namespace.Graft(g)) => go(g, i + 1, rest, [(i + 1, g), ...acc])
      | Some(Namespace.Child(c)) => go(c, i + 1, rest, acc)
      | _ => acc
      }
    | _ => acc
    };
  go(h, 0, segs, []);
};

let rec drop = (n, l) => n <= 0 ? l : (switch (l) { | [] => [] | [_, ...r] => drop(n - 1, r) });
let rec take = (n, l) => n <= 0 ? [] : (switch (l) { | [] => [] | [x, ...r] => [x, ...take(n - 1, r)] });

/* `full` (a path from the root of commit `wh`) does not resolve: if an
   earlier commit of this history had it under a graft that has since moved,
   and the grafted package's new version has its object at another path,
   that path. Gone when the new version removed it. */
type moved_to =
  | To(list(string))
  | Removed;

let renamed = (st, wh, full: list(string)): option(moved_to) => {
  let older = List.filteri((i, _) => i < 60, List.tl(List.rev(Translate.history(st, wh))));
  let now = grafts_along(st, wh, full);
  List.find_map(
    ((c, _, _)) =>
      switch (Translate.term_at(st, c, full)) {
      | None => None
      | Some(_) =>
        /* the deepest graft along the path that differs between then and now */
        let before = grafts_along(st, c, full);
        List.find_map(
          ((depth, g_old)) =>
            switch (List.assoc_opt(depth, now)) {
            | Some(g_new) when g_new != g_old =>
              let rel = String.concat("/", drop(depth, full));
              let (_, ch) = changes(st, g_old, st, g_new);
              List.find_map(
                fun
                | Moved(p, q) when p == rel => Some(To(take(depth, full) @ String.split_on_char('/', q)))
                | Gone(p) when p == rel => Some(Removed)
                | _ => None,
                ch,
              );
            | _ => None
            },
          before,
        );
      },
    older,
  );
};
