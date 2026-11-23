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
 *   set_version add a dependency, or move one to any version (newer, older,
 *               another line), replaying its local patches; they keep
 *               their change ids. upgrade = set_version forward
 *   rebase_onto move this tree's line, including the change in progress,
 *               onto another commit (jj rebases descendants the same way)
 *   merge_into  close the change and merge another head in; the merge
 *               commit is a change of its own and the next edit sits on it
 *
 * Grafts the user opened stay open whenever the draft is rebuilt. */

open Working;

/* a commit is part of the change in progress if it says so */
let in_change = (st, wt: Working.t) =>
  switch (wt.change) {
  | None => (_ => false)
  | Some(c) => (h => Store.change_of(st, h) == Some(c))
  };

/* Snapshot `wt` (whose draft or message changed) and log it. */
let record = (p: Remote.party, ~why, wt: Working.t, ~before: Hash.t): Working.t => {
  /* the snapshot carries the change's id; a first edit takes the next one */
  let (h, created) =
    Working.snapshot(p.st, {...wt, change: Some(Option.value(wt.change, ~default=Oplog.peek(p.log)))});
  if (Hash.equal(h, before)) {
    {...wt, head: h};
  } else {
    switch (wt.change) {
    | None =>
      let change = Oplog.fresh(p.log); /* = the id the snapshot carries */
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

/* the draft for `head`, amending against `base` */
let redraft = (p: Remote.party, wt: Working.t, ~base, ~head) =>
  draft_of(~amend=in_change(p.st, wt), ~opened=wt.opened, ~base=Some(base), p.st, head);

let new_change = (p: Remote.party, wt: Working.t): Working.t => {
  ...wt,
  base: wt.head,
  change: None,
  msg: "",
  draft: draft_of(~opened=wt.opened, ~base=Some(wt.head), p.st, wt.head),
};

/* Start a working tree on an existing commit (a checkout). */
let on = (p: Remote.party, ~id, ~name, h: Hash.t): Working.t => {
  id,
  name,
  base: h,
  head: h,
  change: None,
  msg: "",
  draft: draft_of(~base=Some(h), p.st, h),
  opened: [],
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
      Oplog.append(
        p.log,
        Oplog.Rewrite({change, old_: wt.head, new_: target, commits: [], why: "undo"}),
      );
      {...wt, head: target, draft: redraft(p, wt, ~base=wt.base, ~head=target)};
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
  switch (Working.open_(~amend=in_change(p.st, wt), ~opened=wt.opened, p.st, wt.draft, path)) {
  | Ok(draft) =>
    Ok({...wt, draft, opened: List.mem(path, wt.opened) ? wt.opened : wt.opened @ [path]})
  | Error(h) => Error(h)
  };
};

/* Set the dependency at `path` to version `onto`: add it if absent;
   otherwise replay its local patches (the commits after `from`, the
   release it sits on) onto `onto`, which may be newer, older or on another
   line. A patch `onto` already contains drops out; a surviving one keeps
   its change id. Without `from`, the patches are found from the common
   base, which is right only when moving forward. */
let set_version =
    (~release=Merge.no_release, ~from: option(Hash.t)=?, p: Remote.party, wt: Working.t, path, ~onto: Hash.t)
    : (Working.t, Rebase.result) =>
  switch (Translate.descend(p.st, wt.head, path)) {
  | None =>
    (edit(p, wt, d => graft(d, path, onto)), {head: onto, rewritten: [], dropped: [], conflicts: []})
  | Some(cur) =>
    let r =
      switch (from) {
      | Some(from) => Rebase.replay(~release, p.st, p.log, ~head=cur, ~from, ~onto)
      | None => Rebase.rebase(~release, p.st, p.log, ~head=cur, ~onto)
      };
    (edit(p, wt, d => graft(d, path, r.head)), r);
  };

/* moving forward to a newer version */
let upgrade = (~release=Merge.no_release, p, wt, path, ~onto) => set_version(~release, p, wt, path, ~onto);

/* Move this tree's line onto `onto`: every commit since the common base is
   picked across, keeping its change id, and the change in progress stays in
   progress on top. A change that `onto` already contains drops out. */
let rebase_onto = (~release=Merge.no_release, p: Remote.party, wt: Working.t, ~onto: Hash.t): (Working.t, Rebase.result) => {
  let in_progress = !Hash.equal(wt.head, wt.base);
  let r = Rebase.rebase(~release, p.st, p.log, ~head=wt.head, ~onto);
  let wt =
    if (in_progress && !List.mem(wt.head, r.dropped)) {
      let base = Option.value(Working.first_parent(p.st, r.head), ~default=r.head);
      {...wt, base, head: r.head, draft: redraft(p, wt, ~base, ~head=r.head)};
    } else {
      {
        ...wt,
        base: r.head,
        head: r.head,
        change: None,
        msg: "",
        draft: draft_of(~opened=wt.opened, ~base=Some(r.head), p.st, r.head),
      };
    };
  (wt, r);
};

/* Close the change, then merge `other` in. The merge commit is a change of
   its own (unless it is a fast-forward); the next edit starts on it. */
let merge_into = (~release=Merge.no_release, p: Remote.party, wt: Working.t, other: Hash.t): (Working.t, Merge.report) => {
  let wt = Hash.equal(wt.head, wt.base) ? wt : new_change(p, wt);
  let m = Merge.merge(~release, p.st, wt.head, other);
  if (!Hash.equal(m.result, wt.head) && !Hash.equal(m.result, other)) {
    Option.iter(
      change => Oplog.append(p.log, Oplog.New({change, head: m.result, commits: []})),
      Store.change_of(p.st, m.result),
    );
  };
  (new_change(p, {...wt, head: m.result}), m);
};

/* What the history shows: one entry per change, first parents only. */
let log_view = (p: Remote.party, wt: Working.t): list((Hash.t, string, option(string))) =>
  List.rev_map(
    ((h, _, msg)) => (h, msg, Store.change_of(p.st, h)),
    Translate.history(p.st, wt.head),
  );

/* jj's squash: fold the change in progress into the change below it. The
   change below keeps its id and message and is rewritten (or, if the fold
   leaves it changing nothing, dropped); the current change is gone and the
   next edit starts another. */
let squash = (p: Remote.party, wt: Working.t): result(Working.t, string) =>
  if (Hash.equal(wt.head, wt.base)) {
    Error("nothing in this change to squash");
  } else {
    switch (Working.fold(p.st, wt.head)) {
    | None => Error("the change below is a merge or the root: nothing to squash into")
    | Some(r) =>
      let below = Store.change_of(p.st, wt.base);
      let dropped = Some(r) == Working.first_parent(p.st, wt.base);
      Option.iter(
        change =>
          Oplog.append(
            p.log,
            dropped
              ? Oplog.Drop({change, old_: wt.base, into: r})
              : Oplog.Rewrite({change, old_: wt.base, new_: r, commits: [], why: "squash"}),
          ),
        below,
      );
      Option.iter(
        change => Oplog.append(p.log, Oplog.Drop({change, old_: wt.head, into: r})),
        wt.change,
      );
      Ok(new_change(p, {...wt, head: r}));
    };
  };

/* Squash inside a dependency: fold the graft's newest patch into the patch
   below it. If together they change nothing against the version under them
   (a patch that a resolution undid), both drop out and the slot is that
   version exactly. The re-graft is an edit of the current change. */
let squash_graft = (p: Remote.party, wt: Working.t, path): result(Working.t, string) =>
  switch (Translate.descend(p.st, wt.head, path)) {
  | None => Error("no graft at " ++ String.concat("/", path))
  | Some(h) =>
    switch (Working.fold(p.st, h)) {
    | None => Error("nothing below to squash into (the newest commit sits on the pinned version)")
    | Some(r) =>
      let r = Working.drop_empty(p.st, r);
      let below = Working.first_parent(p.st, h);
      Option.iter(
        b =>
          Option.iter(
            change =>
              Oplog.append(
                p.log,
                Some(r) == Working.first_parent(p.st, b)
                  ? Oplog.Drop({change, old_: b, into: r})
                  : Oplog.Rewrite({change, old_: b, new_: r, commits: [], why: "squash"}),
              ),
            Store.change_of(p.st, b),
          ),
        below,
      );
      Ok(edit(p, wt, d => Working.graft(d, path, r)));
    }
  };
