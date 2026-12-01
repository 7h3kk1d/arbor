/* Merge — three-way merge of nested causals, directory by directory, and
 * the same core run as a cherry-pick (the step rebase repeats).
 *
 * Per entry, in order:
 *   1. both sides agree, or only one side changed it   → that side
 *   2. both changed a term, or one removed it        → the sum ours + theirs
 *      − base, in jj's conflict algebra (Store.conflict). A side that is
 *      itself a conflict contributes its own adds and removes, and the sum
 *      is simplified, so picking a conflicted commit onto a new base
 *      replaces the old base instead of nesting (C + B − A, moved from C
 *      onto D, is D + B − A). If it simplifies to one term, that is the
 *      result; to absence, the entry is removed; otherwise the entry is a
 *      Conflict object. A removed side is an absent term, not a marker.
 *   3. both changed a dependency (graft) slot, given what is upstream
 *      (`~upstream`: the commits the registry ever published): like
 *      `git pull --rebase`, never a merge commit inside a dependency. Each
 *      side sits on an upstream point with its own patches on top.
 *        same point, or only theirs moved off the base's → keep theirs,
 *          replay my patches on top
 *        only mine moved → keep mine, replay their patches on top
 *        both moved, differently, or a point is unknown → a version conflict
 *      "Mine" is the tree merged into (for a pick, the commit picked).
 *      Removed on one side and changed on the other → a version conflict.
 *      Without `~upstream`, a dependency merges as any slot:
 *   3'. both changed a slot (child or graft)           → fast-forward if one
 *      causal descends from the other (so a re-graft to a newer version is
 *      a fast-forward); otherwise merge the two head namespaces recursively
 *      and make a commit: two parents for a merge, one for a pick
 *   4. a directory removed on one side and changed on the other is kept and
 *      reported. (p37, after phase 10: a term and a directory under one name
 *      are two entries, merged apart, so they never meet here. Before, the
 *      directory side was dropped with only a note.)
 *
 * Rule 2 never picks a side. The conflict is a text-level object; the
 * pipeline lifts it level by level, simplifying at each (Pipeline.lift), so
 * a conflict that is only about layout or comments is a conflict at text and
 * cst and nothing above. Nothing is dropped silently.
 *
 * Merges are convergent: parents and sides are sorted, every rule is
 * symmetric, so merge(a, b) = merge(b, a) (decisions.md). */

type mode =
  | Merge
  | Pick(string, string); /* the picked commit's message and change id */

type report = {
  result: Hash.t,
  conflicts: list(string), /* paths holding a Conflict term */
  ffs: list(string), /* slots that fast-forwarded */
  notes: list(string),
};

type acc = {
  mutable conflicts: list(string),
  mutable ffs: list(string),
  mutable notes: list(string),
  /* is this commit upstream (published by the registry, ever)? None:
     merge dependencies by history, as any slot */
  upstream: option(Hash.t => bool),
  /* p37, after phase 10: terms merged from both sides' text (path, ours,
     theirs), and the paths where that is not allowed (a text merge that
     did not check: a conflict instead) */
  mutable textmerged: list((string, Hash.t, Hash.t)),
  no_text: list(string),
};

/* where a dependency commit leaves upstream: the newest upstream commit
   along first parents (its patches are the commits above it). None if the
   walk meets a merge, the start of history, or a commit this store lacks. */
let upstream_point = (st, up, h) => {
  let rec go = h =>
    if (up(h)) {
      Some(h);
    } else {
      switch (Store.get_causal(st, h)) {
      | Some(Causal.Commit({parents: [p], _})) => go(p)
      | _ => None
      };
    };
  go(h);
};

/* A version conflict: a dependency slot both sides moved to different
   upstream points, or one removed and the other changed. The same conflict object
   as for terms (adds − removes), its sides dependency commits; the slot
   holds it as a Graft, so nothing below it resolves (visible breakage)
   until a side is chosen. Sides are sorted, so it is convergent. */
let version_conflict = (st, acc, ~path, ~base, sides) => {
  acc.conflicts = [path, ...acc.conflicts];
  Namespace.Graft(
    Store.put(
      st,
      Store.Conflict(Store.L_text, {adds: List.sort(compare, sides), removes: [base]}),
    ),
  );
};

/* is this graft slot's hash a version conflict? */
let is_version_conflict = (st, h) =>
  switch (Store.get(st, h)) {
  | Some(Store.Conflict(_)) => true
  | _ => false
  };

/* An entry's contribution to a sum, with a sign: a term is one term; a
   conflict term is its own adds and removes; an absent entry (or a slot,
   which is not a term) is an absent term. */
let signed = (st, positive, e: option(Namespace.entry)) => {
  let (a, r) =
    switch (e) {
    | Some(Namespace.Term(h)) =>
      switch (Store.get(st, h)) {
      | Some(Store.Conflict(Store.L_text, c)) => (c.adds, c.removes)
      | _ => ([Some(h)], [])
      }
    | _ => ([None], [])
    };
  positive ? (a, r) : (r, a);
};

/* ours + theirs − base, simplified. Ok(Some(h)): resolved to a term;
   Ok(None): resolved to absence; Error(h): a Conflict object. */
let sum = (~acc=?, ~path="", st, ~base, o, t): result(option(Hash.t), Hash.t) => {
  let (a1, r1) = signed(st, true, o);
  let (a2, r2) = signed(st, true, t);
  let (a3, r3) = signed(st, false, base);
  let c = Store.simplify({adds: a1 @ a2 @ a3, removes: r1 @ r2 @ r3});
  let text = h =>
    switch (Store.get(st, h)) {
    | Some(Store.Text(s)) => Some(s)
    | _ => None
    };
  switch (Store.resolved(c)) {
  | Some(r) => Ok(r)
  | None =>
    /* p36, after phase 5 and 6: two sides that changed different parts of
       a term merge without a conflict (Treemerge) */
    /* ours first, theirs' new items after (phase 6: ordering the sides by
       hash put a merged card in the middle of the list, shifting what came
       after it, and a test that plays cards by position broke on every
       merge). Merging is not symmetric anyway: the merge commit's parents
       are ours first. */
    let side = e =>
      switch (e) {
      | Some(Namespace.Term(h)) => Some(h)
      | _ => None
      };
    switch (c, side(o), side(t)) {
    | ({adds: [Some(_), Some(_)], removes: [Some(b)]}, Some(x), Some(y)) =>
      switch (text(b), text(x), text(y)) {
      | (Some(bs), Some(xs), Some(ys)) =>
        switch (Treemerge.texts(~base=bs, ~one=xs, ~other=ys), acc) {
        | (Some(_), Some(a)) when List.mem(path, a.no_text) => Error(Store.put(st, Store.Conflict(Store.L_text, c)))
        | (Some(m), _) =>
          Option.iter(a => a.textmerged = [(path, x, y), ...a.textmerged], acc);
          Ok(Some(Store.put(st, Store.Text(m))));
        | (None, _) => Error(Store.put(st, Store.Conflict(Store.L_text, c)))
        }
      | _ => Error(Store.put(st, Store.Conflict(Store.L_text, c)))
      }
    | _ => Error(Store.put(st, Store.Conflict(Store.L_text, c)))
    }
  };
};

let view = Translate.view;

/* A merge commit's change id comes from what it merges, so two parties
   merging the same pair (in either order) make the same commit. */
let merge_change = (st, o, t) => {
  let id = h => Option.value(Store.change_of(st, h), ~default=Hash.short(h));
  /* ours first, like the parents (p31): two parties merging each other's
     work make two commits, and they must not share one change id */
  "merge(" ++ id(o) ++ "," ++ id(t) ++ ")";
};

let rec entries =
        (
          st,
          acc,
          ~mode,
          ~path,
          base: option(Namespace.entry),
          o: option(Namespace.entry),
          t: option(Namespace.entry),
        )
        : option(Namespace.entry) =>
  if (o == t) {
    o;
  } else if (base == o) {
    t;
  } else if (base == t) {
    o;
  } else {
    let term = e =>
      switch (e) {
      | Some(Namespace.Term(_))
      | None => true
      | Some(_) => false
      };
    let as_term = (e: option(Namespace.entry)) =>
      switch (e) {
      | Some(Namespace.Term(_)) => e
      | _ => None
      };
    let merge_terms = () =>
      switch (sum(~acc, ~path, st, ~base=as_term(base), as_term(o), as_term(t))) {
      | Ok(Some(h)) => Some(Namespace.Term(h))
      | Ok(None) => None
      | Error(h) =>
        acc.conflicts = [path, ...acc.conflicts];
        Some(Namespace.Term(h));
      };
    let graft_hash =
      fun
      | Some(Namespace.Graft(h)) => Some(h)
      | _ => None;
    /* decided by upstream, once (it may replay, so it is not a guard) */
    let by_upstream =
      switch (o, t) {
      | (Some(Namespace.Graft(x)), Some(Namespace.Graft(y))) =>
        dependency(st, acc, ~mode, ~path, graft_hash(base), x, y)
      | _ => None
      };
    switch (o, t) {
    | _ when term(o) && term(t) => merge_terms()
    | _ when by_upstream != None => by_upstream
    | (Some(Namespace.Graft(_) as s), None)
    | (None, Some(Namespace.Graft(_) as s)) when graft_hash(base) != None =>
      /* a dependency removed on one side and moved on the other */
      Some(version_conflict(st, acc, ~path, ~base=graft_hash(base), [Some(Namespace.hash_of(s)), None]))
    | (Some(x), Some(y)) when Namespace.is_slot(x) && Namespace.is_slot(y) =>
      let base_slot =
        switch (base) {
        | Some(b) when Namespace.is_slot(b) => Some(Namespace.hash_of(b))
        | _ => None
        };
      let h =
        slots(
          st,
          acc,
          ~mode,
          ~path,
          base_slot,
          Namespace.hash_of(x),
          Namespace.hash_of(y),
        );
      let graft =
        switch (x, y) {
        | (Namespace.Graft(_), _)
        | (_, Namespace.Graft(_)) => true
        | _ => false
        };
      Some(graft ? Namespace.Graft(h) : Namespace.Child(h));
    | (Some(s), None)
    | (None, Some(s)) =>
      acc.notes = [path ++ "/: removed on one side, changed on the other; kept", ...acc.notes];
      Some(s);
    | (Some(Namespace.Term(_)), Some(_))
    | (Some(_), Some(Namespace.Term(_))) =>
      acc.notes = [path ++ ": a term on one side, a directory on the other; the directory side is absent from the conflict", ...acc.notes];
      merge_terms();
    | (Some(_), Some(_))
    | (None, None) => None
    };
  }

and namespaces = (st, acc, ~mode, ~path, base: option(Namespace.t), o, t): Namespace.t => {
  /* p37, after phase 10: per (name, kind), so a term and a directory
     under one name merge apart and never meet */
  let find = (ns: option(Namespace.t), (n, slot)) =>
    Option.bind(ns, ns => slot ? Namespace.find_slot(ns, n) : Namespace.find_term(ns, n));
  let names = ns =>
    switch (ns) {
    | Some(ns: Namespace.t) => List.map(Namespace.key, ns.entries)
    | None => []
    };
  let all =
    List.sort_uniq(compare, names(base) @ names(Some(o)) @ names(Some(t)));
  /* wiring merges three-way per (child, open name), like terms. A clash
     (both changed it, differently) is kept as a Clash wire, with the base
     and both sides, and reported: the name fails, saying what the choices
     are, until someone wires it again. Never a silent pick */
  let wire = (ns: option(Namespace.t), c, y) =>
    Option.bind(ns, ns => List.assoc_opt(y, Namespace.wires_of(ns, c)));
  let keys = (ns: option(Namespace.t)) =>
    switch (ns) {
    | Some(ns) => List.concat_map(((c, ws)) => List.map(((y, _)) => (c, y), ws), ns.wires)
    | None => []
    };
  let wires =
    List.sort_uniq(compare, keys(base) @ keys(Some(o)) @ keys(Some(t)))
    |> List.filter_map(((c, y)) => {
         let (b, x, z) = (wire(base, c, y), wire(Some(o), c, y), wire(Some(t), c, y));
         let pick =
           if (x == z) {
             x;
           } else if (b == x) {
             z;
           } else if (b == z) {
             x;
           } else {
             acc.conflicts = [(path == "" ? c : path ++ "/" ++ c) ++ "/: wiring of " ++ y, ...acc.conflicts];
             let to_s =
               fun
               | Some(Namespace.To(z)) => Some(z)
               | _ => None;
             Some(Namespace.Clash({base: to_s(b), sides: List.sort(compare, [to_s(x), to_s(z)])}));
           };
         Option.map(target => (c, (y, target)), pick);
       })
    |> List.fold_left(
         (w, (c, yz)) => [(c, [yz, ...Option.value(List.assoc_opt(c, w), ~default=[])]), ...List.remove_assoc(c, w)],
         [],
       );
  Namespace.make(
    ~wires,
    Namespace.ChildCausal,
    List.filter_map(
      ((n, _) as k) =>
        entries(
          st,
          acc,
          ~mode,
          ~path=path == "" ? n : path ++ "/" ++ n,
          find(base, k),
          find(Some(o), k),
          find(Some(t), k),
        )
        |> Option.map(e => (n, e)),
      all,
    ),
  );
}

/* A dependency slot both sides changed, as `git pull --rebase` (see the
   header). None without `~upstream`: merge the histories (`slots`). */
and dependency = (st, acc, ~mode, ~path, base, x, y): option(Namespace.entry) =>
  switch (acc.upstream) {
  | None => None
  | Some(up) =>
    let point = upstream_point(st, up);
    /* mine goes on top; theirs is kept. A merge merges `y` into `x`; a pick
       replays commit `y` onto `x` */
    let (mine, theirs) =
      switch (mode) {
      | Merge => (x, y)
      | Pick(_, _) => (y, x)
      };
    let pb = Option.bind(base, point);
    switch (point(mine), point(theirs)) {
    | (Some(pm), Some(pt)) when Hash.equal(pm, pt) || pb == Some(pm) =>
      Some(Namespace.Graft(replay(st, acc, ~path, ~head=mine, ~from=pm, ~onto=theirs)))
    | (Some(_), Some(pt)) when pb == Some(pt) =>
      Some(Namespace.Graft(replay(st, acc, ~path, ~head=theirs, ~from=pt, ~onto=mine)))
    | _ => Some(version_conflict(st, acc, ~path, ~base, [Some(x), Some(y)]))
    };
  }

/* the commits after `from` on the way to `head`, picked onto `onto` */
and replay = (st, acc, ~path, ~head, ~from, ~onto) =>
  List.fold_left(
    (onto, c) =>
      switch (Store.get_causal(st, c)) {
      | Some(Causal.Commit({msg, change, parents: [parent, ..._], _})) =>
        slots(st, acc, ~mode=Pick(msg, change), ~path, Some(parent), onto, c)
      | _ => onto
      },
    onto,
    Dag.first_parent_chain(st, head, ~until=from),
  )

/* Two causals in one slot, both changed since `base_slot`. */
and slots = (st, acc, ~mode, ~path, base_slot, o: Hash.t, t: Hash.t): Hash.t =>
  /* Fast-forward to `t` when `o` is behind it. For a pick, only when `o` is
     exactly the picked change's base: `t` carries its whole history, and
     picking a patch onto an older version (a downgrade) must not drag the
     newer version back in with it. */
  if (switch (mode) {
      | Merge => Dag.is_ancestor(st, o, t) == Dag.Yes
      | Pick(_, _) => base_slot == Some(o)
      }) {
    acc.ffs = [path, ...acc.ffs];
    t;
  } else if (Dag.is_ancestor(st, t, o) == Dag.Yes) {
    acc.ffs = [path, ...acc.ffs];
    o;
  } else {
    switch (view(st, o), view(st, t)) {
    | (Some(o_ns), Some(t_ns)) =>
      let base_c =
        switch (mode) {
        | Merge => Dag.merge_base(st, o, t)
        | Pick(_, _) => base_slot
        };
      let base_ns = Option.bind(base_c, view(st));
      let merged = namespaces(st, acc, ~mode, ~path, base_ns, o_ns, t_ns);
      let value = Store.put(st, Store.Ns(Store.L_text, merged));
      switch (mode) {
      | Merge =>
        Store.put(
          st,
          Store.Causal(
            Store.L_text,
            Causal.Commit({
              value,
              msg: "merge",
              change: merge_change(st, o, t),
              parents: [o, t] /* ours first: history and diffs read from our side */,
            }),
          ),
        )
      | Pick(msg, change) =>
        if (Some(merged) == view(st, o)) {
          o;
        } else {
          Store.put(
            st,
            Store.Causal(
              Store.L_text,
              Causal.Commit({value, msg, change, parents: [o]}),
            ),
          );
        }
      };
    | _ =>
      acc.notes = [path ++ "/: a side is not fetched; kept ours", ...acc.notes];
      o;
    };
  };

let finish = (acc, result) => {
  result,
  conflicts: List.rev(acc.conflicts),
  ffs: List.rev(acc.ffs),
  notes: List.rev(acc.notes),
};

/* p37, after phase 10: the type errors of the term at `path` in tree `root`,
   as text (None: no such term) */
let marks_at = (st, root, path) =>
  switch (Translate.term_at(st, Translate.at(st, Store.L_typed, root), String.split_on_char('/', path))) {
  | Some(h) =>
    switch (Store.get(st, h)) {
    | Some(Store.Typed(m, _)) => Some(List.map(Linked.show_mark, Linked.marks(m)))
    | _ => Some([])
    }
  | None => None
  | exception _ => None
  };

/* A term merged from both sides' text that has type errors neither side's
   term had in its own tree is not a clean merge (phase 10: COL01's
   `remove`, written for the AVL tree, merged as text beside the red-black
   one). `run(no_text)` merges, text merging off at those paths; the paths
   that fail are merged again as conflicts, and said why. */
let checked = (st, ~ours, ~theirs, run: list(string) => (acc, Hash.t)) => {
  let (acc, r) = run([]);
  let bad =
    List.filter_map(
      ((path, _, _)) =>
        switch (marks_at(st, r, path)) {
        | Some([_, ..._] as ms) =>
          let had = List.concat_map(root => Option.value(marks_at(st, root, path), ~default=[]), [ours, theirs]);
          switch (List.filter(m => !List.mem(m, had), ms)) {
          | [] => None
          | [m, ..._] => Some((path, m))
          };
        | _ => None
        },
      acc.textmerged,
    );
  switch (bad) {
  | [] => (acc, r)
  | _ =>
    let (acc2, r2) = run(List.map(fst, bad));
    acc2.notes =
      List.map(((p, m)) => p ++ ": the two sides merge as text, but the result does not check (" ++ m ++ "); kept as a conflict", bad)
      @ acc2.notes;
    (acc2, r2);
  };
};

/* Merge two causals (two roots, or two versions of one package). */
let merge = (~upstream=?, ~msg=?, st: Store.t, a: Hash.t, b: Hash.t): report => {
  let (acc, r) =
    checked(st, ~ours=a, ~theirs=b, no_text => {
      let acc = {conflicts: [], ffs: [], notes: [], upstream, textmerged: [], no_text};
      (acc, a == b ? a : slots(st, acc, ~mode=Merge, ~path="", None, a, b));
    });
  /* p36: a merge with a message is always a merge commit carrying it, even
     where it would fast-forward (git's --no-ff -m), so the reason for taking
     the other side is in the history (phase 2: a maintainer could not say
     why it merged a proposal that fast-forwarded) */
  let r =
    switch (msg, Store.get_causal(st, r)) {
    | (Some(m), Some(Causal.Commit({value, parents, _})))
        when !Hash.equal(r, a) && (Hash.equal(r, b) || parents == [a, b]) =>
      acc.ffs = List.filter(p => p != "", acc.ffs);
      Store.put(
        st,
        Store.Causal(Store.L_text, Causal.Commit({value, msg: m, change: merge_change(st, a, b), parents: [a, b]})),
      );
    | _ => r
    };
  finish(acc, r);
};

/* Re-apply what commit `c` changed (against its first parent) on top of
   `onto`. None when it changes nothing there: `onto` already has it. */
let pick = (~upstream=?, st: Store.t, ~commit as c: Hash.t, ~onto: Hash.t): option(report) => {
  switch (Store.get_causal(st, c)) {
  | Some(Causal.Commit({msg, change, parents: [parent, ..._], _})) =>
    let (acc, r) =
      checked(st, ~ours=onto, ~theirs=c, no_text => {
        let acc = {conflicts: [], ffs: [], notes: [], upstream, textmerged: [], no_text};
        (acc, slots(st, acc, ~mode=Pick(msg, change), ~path="", Some(parent), onto, c));
      });
    Hash.equal(r, onto) ? None : Some(finish(acc, r));
  | _ => None
  };
};
