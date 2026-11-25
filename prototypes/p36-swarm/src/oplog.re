/* Oplog — a party's private operation log: where change ids live.
 *
 * Change ids are kept outside the hash (jj's choice, and Unison's for its
 * GUIDs), so content stays convergent: two parties that make the same edit
 * on the same parent get the same commit, whatever their change ids. The
 * log records how commits relate as *versions of one change*:
 *
 *   New      the first snapshot of a change
 *   Rewrite  a later version of the same change: another snapshot (every
 *            edit is a commit), a describe, a rebase, an undo
 *   Drop     the change was rebased onto something that already contained
 *            it, and disappeared into `into`
 *
 * Each entry lists the commits the operation made, by path: one edit in a
 * nested tree makes a commit in every directory on the changed path, and
 * they all belong to the change. The log is not hashed and not fetched:
 * a party that fetches a rebased commit sees the commit, not the edge back
 * to what it replaced (open-questions.md). */

type commits = list((list(string), Hash.t));

type op =
  | New({
      change: string,
      head: Hash.t,
      commits,
    })
  | Rewrite({
      change: string,
      old_: Hash.t,
      new_: Hash.t,
      commits,
      why: string,
    })
  | Drop({
      change: string,
      old_: Hash.t,
      into: Hash.t,
    });

type t = {
  party: string,
  mutable ops: list(op), /* oldest first */
  mutable next: int,
};

let create = party => {party, ops: [], next: 1};

/* the id `fresh` would return, without taking it */
let peek = (log: t): string => log.party ++ "-" ++ string_of_int(log.next);

let fresh = (log: t): string => {
  let id = log.party ++ "-" ++ string_of_int(log.next);
  log.next = log.next + 1;
  id;
};

let append = (log, op) => log.ops = log.ops @ [op];

let change_of_op =
  fun
  | New({change, _})
  | Rewrite({change, _})
  | Drop({change, _}) => change;

/* The change a commit belongs to: any commit an operation made. */
let change_of = (log: t, h: Hash.t): option(string) =>
  List.fold_left(
    (acc, op) =>
      switch (op) {
      | New({change, head, commits})
      | Rewrite({change, new_: head, commits, _}) =>
        Hash.equal(head, h) || List.exists(((_, c)) => Hash.equal(c, h), commits)
          ? Some(change) : acc
      | Drop({change, old_, _}) => Hash.equal(old_, h) ? Some(change) : acc
      },
    None,
    log.ops,
  );

/* The heads a change has had, oldest first. */
let versions = (log: t, change: string): list(Hash.t) =>
  List.filter_map(
    op =>
      switch (op) {
      | New({change: c, head, _}) when c == change => Some(head)
      | Rewrite({change: c, new_, _}) when c == change => Some(new_)
      | _ => None
      },
    log.ops,
  );

/* Every commit any version of a change made (all paths). */
let commits_of = (log: t, change: string): list(Hash.t) =>
  List.concat_map(
    op =>
      switch (op) {
      | New({change: c, head, commits})
      | Rewrite({change: c, new_: head, commits, _}) when c == change => [
          head,
          ...List.map(snd, commits),
        ]
      | _ => []
      },
    log.ops,
  );

let dropped = (log: t, change: string): option(Hash.t) =>
  List.fold_left(
    (acc, op) =>
      switch (op) {
      | Drop({change: c, into, _}) when c == change => Some(into)
      | _ => acc
      },
    None,
    log.ops,
  );
