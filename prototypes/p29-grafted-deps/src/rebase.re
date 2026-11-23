/* Rebase — replay a line of commits onto a new base, keeping their change
 * ids. This is what upgrading a patched dependency is: the app's patches
 * sit on comments v1; upgrading to v2 picks each onto v2.
 *
 * Each pick is the three-way merge core (Merge.pick). A patch upstream
 * already contains picks to nothing and is dropped into the new base; one
 * that survives is a new commit, recorded as a Rewrite of the same change.
 * No change id is in the hash, so two parties replaying the same patches
 * onto the same base get the same commits. Merge commits in the replayed
 * line are not supported (first parents only). */

type result = {
  head: Hash.t,
  rewritten: list((Hash.t, Hash.t)),
  dropped: list(Hash.t),
  conflicts: list(string),
};

/* git's `rebase --onto onto from head`: the commits after `from` on the way
   to `head` (first parents), picked onto `onto` in order. `onto` may be
   anywhere: newer, older, or on another line than `from`. */
let rec replay = (~release=Merge.no_release, st: Store.t, log: Oplog.t, ~head: Hash.t, ~from: Hash.t, ~onto: Hash.t): result => {
    let chain = Dag.first_parent_chain(st, head, ~until=from);
    List.fold_left(
      (r, c) => {
        let change = Store.change_of(st, c);
        switch (Merge.pick(~release, st, ~commit=c, ~onto=r.head)) {
        | None =>
          Option.iter(
            change => Oplog.append(log, Oplog.Drop({change, old_: c, into: r.head})),
            change,
          );
          {...r, dropped: r.dropped @ [c]};
        | Some(m) =>
          Option.iter(
            change =>
              Oplog.append(
                log,
                Oplog.Rewrite({
                  change,
                  old_: c,
                  new_: m.result,
                  commits: [],
                  why: "rebase",
                }),
              ),
            change,
          );
          {
            head: m.result,
            rewritten: r.rewritten @ [(c, m.result)],
            dropped: r.dropped,
            conflicts: r.conflicts @ m.conflicts,
          };
        };
      },
      {head: onto, rewritten: [], dropped: [], conflicts: []},
      chain,
    );
}

/* Replay what `head` has since its common base with `onto`. Right for
   moving forward; for moving back, the common base is `onto` itself and
   upstream's own commits would be replayed too: use `replay ~from` with
   the release the line sits on. */
and rebase = (~release=Merge.no_release, st: Store.t, log: Oplog.t, ~head: Hash.t, ~onto: Hash.t): result =>
  switch (Dag.merge_base(st, head, onto)) {
  | None => {head, rewritten: [], dropped: [], conflicts: ["no common base"]}
  | Some(b) => replay(~release, st, log, ~head, ~from=b, ~onto)
  };
