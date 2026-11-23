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
 *   3. both changed a dependency (graft) slot: by release first (`versions`):
 *      one side moved off the base's release → that version, with the other
 *      side's patches replayed onto it; both moved to different releases →
 *      a version conflict. Removed on one side and changed on the other →
 *      a version conflict. On the same release, as any slot:
 *   3'. both changed a slot (child or graft)           → fast-forward if one
 *      causal descends from the other (so a re-graft to a newer version is
 *      a fast-forward); otherwise merge the two head namespaces recursively
 *      and make a commit: two parents for a merge, one for a pick
 *   4. a directory removed on one side and changed on the other is kept and
 *      reported; a term on one side and a directory on the other keeps the
 *      term's sum with the directory side absent, and reports it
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
  /* the release a dependency commit sits on (Registry.release_commit); a
     merge without it merges dependency histories directly */
  release: Hash.t => option(Hash.t),
};

let no_release = (_: Hash.t) => None;

/* A version conflict: a dependency slot both sides moved to different
   releases, or one removed and the other changed. The same conflict object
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
let sum = (st, ~base, o, t): result(option(Hash.t), Hash.t) => {
  let (a1, r1) = signed(st, true, o);
  let (a2, r2) = signed(st, true, t);
  let (a3, r3) = signed(st, false, base);
  let c = Store.simplify({adds: a1 @ a2 @ a3, removes: r1 @ r2 @ r3});
  switch (Store.resolved(c)) {
  | Some(r) => Ok(r)
  | None => Error(Store.put(st, Store.Conflict(Store.L_text, c)))
  };
};

let view = Translate.view;

/* A merge commit's change id comes from what it merges, so two parties
   merging the same pair (in either order) make the same commit. */
let merge_change = (st, o, t) => {
  let id = h => Option.value(Store.change_of(st, h), ~default=Hash.short(h));
  "merge(" ++ String.concat(",", List.sort(String.compare, [id(o), id(t)])) ++ ")";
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
      switch (sum(st, ~base=as_term(base), as_term(o), as_term(t))) {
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
    /* decided by release, once (it may replay, so it is not a guard) */
    let by_release =
      switch (o, t) {
      | (Some(Namespace.Graft(x)), Some(Namespace.Graft(y))) => versions(st, acc, ~path, graft_hash(base), x, y)
      | _ => None
      };
    switch (o, t) {
    | _ when term(o) && term(t) => merge_terms()
    | _ when by_release != None => by_release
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
  let find = (ns: option(Namespace.t), n) =>
    Option.bind(ns, ns => Namespace.find(ns, n));
  let names = ns =>
    switch (ns) {
    | Some(ns: Namespace.t) => List.map(fst, ns.entries)
    | None => []
    };
  let all =
    List.sort_uniq(String.compare, names(base) @ names(Some(o)) @ names(Some(t)));
  Namespace.make(
    Namespace.ChildCausal,
    List.filter_map(
      n =>
        entries(
          st,
          acc,
          ~mode,
          ~path=path == "" ? n : path ++ "/" ++ n,
          find(base, n),
          find(Some(o), n),
          find(Some(t), n),
        )
        |> Option.map(e => (n, e)),
      all,
    ),
  );
}

/* A dependency slot both sides changed: first by release, then by history.
   Some(entry) when releases decide it:
     - each side's release differs and only one side moved off the base's
       release → that side's version, with the other side's patches (its
       commits since its release) replayed onto it
     - both moved to different releases → a version conflict
   None when both sit on the same release (or a release is unknown): merge
   the dependency's histories (`slots`), which combines two sets of
   patches. Symmetric in the two sides, so merges stay convergent. */
and versions = (st, acc, ~path, base, x, y): option(Namespace.entry) =>
  switch (acc.release(x), acc.release(y)) {
  | (Some(rx), Some(ry)) when !Hash.equal(rx, ry) =>
    let rb = Option.bind(base, acc.release);
    if (rb == Some(rx)) {
      Some(Namespace.Graft(replay(st, acc, ~path, ~head=x, ~from=rx, ~onto=y)));
    } else if (rb == Some(ry)) {
      Some(Namespace.Graft(replay(st, acc, ~path, ~head=y, ~from=ry, ~onto=x)));
    } else {
      Some(version_conflict(st, acc, ~path, ~base, [Some(x), Some(y)]));
    };
  | _ => None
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
              parents: List.sort(Hash.compare, [o, t]),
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

/* Merge two causals (two roots, or two versions of one package). */
let merge = (~release=no_release, st: Store.t, a: Hash.t, b: Hash.t): report => {
  let acc = {conflicts: [], ffs: [], notes: [], release};
  let r = a == b ? a : slots(st, acc, ~mode=Merge, ~path="", None, a, b);
  finish(acc, r);
};

/* Re-apply what commit `c` changed (against its first parent) on top of
   `onto`. None when it changes nothing there: `onto` already has it. */
let pick = (~release=no_release, st: Store.t, ~commit as c: Hash.t, ~onto: Hash.t): option(report) => {
  let acc = {conflicts: [], ffs: [], notes: [], release};
  switch (Store.get_causal(st, c)) {
  | Some(Causal.Commit({msg, change, parents: [parent, ..._], _})) =>
    let r =
      slots(st, acc, ~mode=Pick(msg, change), ~path="", Some(parent), onto, c);
    Hash.equal(r, onto) ? None : Some(finish(acc, r));
  | _ => None
  };
};
