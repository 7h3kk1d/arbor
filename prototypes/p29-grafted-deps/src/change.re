/* Change — jj's working-copy-as-commit, over a party's working tree.
 *
 * There is no "commit" gesture. Every edit is snapshotted at once into a
 * commit built against the change's base (so it amends the change rather
 * than stacking), and the oplog records it as the next version of the
 * current change. History shows one commit per change; a change's
 * evolution is its versions in the oplog. Every snapshot is still a
 * content-addressed commit in the store.
 *
 *   edit        apply a draft edit and snapshot
 *   describe    set the change's message (a new version)
 *   new_change  close the change; the next edit starts another. Lazy: no
 *               empty commit is made until something is edited
 *   undo        step the current change back one version
 *   open_       unseal a graft (fetching its head if needed)
 *   upgrade     rebase a graft's local patches onto a newer version and
 *               re-graft; the patches keep their change ids */

open Working;

let in_change = (log, wt: Working.t) =>
  switch (wt.change) {
  | None => (_ => false)
  | Some(c) =>
    let cs = Oplog.commits_of(log, c);
    h => List.exists(Hash.equal(h), cs);
  };

/* Snapshot `wt` (whose draft or message changed) and log it. */
let record = (p: Remote.party, ~why, wt: Working.t, ~before: Hash.t): Working.t => {
  let (h, created) = Working.snapshot(p.st, wt);
  if (Hash.equal(h, before)) {
    {...wt, head: h};
  } else {
    switch (wt.change) {
    | None =>
      let change = Oplog.fresh(p.log);
      Oplog.append(p.log, Oplog.New({change, head: h, commits: created}));
      {...wt, head: h, change: Some(change)};
    | Some(change) =>
      Oplog.append(
        p.log,
        Oplog.Rewrite({change, old_: before, new_: h, commits: created, why}),
      );
      {...wt, head: h};
    };
  };
};

let edit = (p: Remote.party, wt: Working.t, f: draft => draft): Working.t =>
  record(p, ~why="edit", {...wt, draft: f(wt.draft)}, ~before=wt.head);

let describe = (p: Remote.party, wt: Working.t, msg): Working.t =>
  record(p, ~why="describe", {...wt, msg}, ~before=wt.head);

let new_change = (p: Remote.party, wt: Working.t): Working.t => {
  ...wt,
  base: wt.head,
  change: None,
  msg: "",
  draft: draft_of(p.st, wt.head),
};

/* Start a working tree on an existing commit (a checkout). */
let on = (p: Remote.party, ~id, ~name, h: Hash.t): Working.t => {
  id,
  name,
  base: h,
  head: h,
  change: None,
  msg: "",
  draft: draft_of(p.st, h),
};

let undo = (p: Remote.party, wt: Working.t): Working.t =>
  switch (wt.change) {
  | None => wt
  | Some(change) =>
    let vs = Oplog.versions(p.log, change);
    let rec prev = (last, vs) =>
      switch (vs) {
      | [] => None
      | [v, ..._] when Hash.equal(v, wt.head) => Some(last)
      | [v, ...rest] => prev(v, rest)
      };
    switch (prev(wt.base, vs)) {
    | None => wt
    | Some(target) =>
      let amend = in_change(p.log, wt);
      Oplog.append(
        p.log,
        Oplog.Rewrite({change, old_: wt.head, new_: target, commits: [], why: "undo"}),
      );
      {...wt, head: target, draft: draft_of(~amend, p.st, target)};
    };
  };

/* Unseal the graft at `path`, fetching its head (shallow, own code only)
   from `from` first. */
let open_ = (p: Remote.party, ~from=[], wt: Working.t, path): result(Working.t, Hash.t) => {
  switch (item_at(wt.draft, path)) {
  | Some(Sealed(Namespace.Graft(c))) when from != [] =>
    ignore(Remote.fetch(~into=p, ~from, ~limits=Remote.own_code, c))
  | _ => ()
  };
  switch (Working.open_(~amend=in_change(p.log, wt), p.st, wt.draft, path)) {
  | Ok(draft) => Ok({...wt, draft})
  | Error(h) => Error(h)
  };
};

/* Move the graft at `path` onto `onto`, carrying any local patches. */
let upgrade = (p: Remote.party, wt: Working.t, path, ~onto: Hash.t): (Working.t, Rebase.result) => {
  let cur =
    switch (Translate.descend(p.st, wt.head, path)) {
    | Some(h) => h
    | None => onto
    };
  let r = Rebase.rebase(p.st, p.log, ~head=cur, ~onto);
  (edit(p, wt, d => graft(d, path, r.head)), r);
};

/* What the history shows: one entry per change, first parents only. */
let log_view = (p: Remote.party, wt: Working.t): list((Hash.t, string, option(string))) =>
  List.rev_map(
    ((h, _, msg)) => (h, msg, Oplog.change_of(p.log, h)),
    Translate.history(p.st, wt.head),
  );
