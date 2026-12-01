/* Labels — which side of a conflict came from where, derived from the
 * history the conflict sits in. Nothing is stored.
 *
 * A side table keyed by the conflict's hash would describe every event
 * that ever produced that conflict (open-questions.md, "facts about events,
 * keyed by content"). A label read off the history in front of you cannot go
 * stale and cannot describe someone else's event.
 *
 * For a conflict at `name` in a directory's causal:
 *   1. find the commit that introduced it: walk first parents back to the
 *      first commit whose parent held something else at `name`;
 *   2. a term found at `name` in one of that commit's parents is that
 *      parent's side, named by `~name` (a registry version) or by the
 *      parent's change and message;
 *   3. in a merge, a term of the base is found in the merge base;
 *   4. in a single-parent commit (a rebased change, a pick), a term not in
 *      the parent is the commit's own change: the commit carries its change
 *      id and message, so it names itself.
 * The wording follows jj's ("rebase destination", "rebased revision"). */

/* what a causal (at its head) holds under `name`: Some(term), None for
   absent; unknown if the causal is not in the store */
let entry_in = (st: Store.t, causal: Hash.t, name: string): option(option(Hash.t)) =>
  switch (Translate.view(st, causal)) {
  | None => None
  | Some(ns) =>
    Some(
      switch (Namespace.find_term(ns, name)) {
      | Some(Namespace.Term(h)) => Some(h)
      | _ => None
      },
    )
  };

/* the first commit (walking first parents from `c`) whose entry under
   `name` differs from its parent's: where the current entry was made */
let rec introduced = (st, c: Hash.t, name) =>
  switch (Store.get_causal(st, c)) {
  | Some(Causal.Commit({parents: [p, ..._], _})) =>
    switch (entry_in(st, c, name), entry_in(st, p, name)) {
    | (Some(e), Some(e')) when e == e' => introduced(st, p, name)
    | _ => c
    }
  | _ => c
  };

/* a commit, for a person: its registry version if it has one, else its
   change and the first line of its message */
let describe = (~name: Hash.t => option(string), st, c: Hash.t): string =>
  switch (name(c)) {
  /* a published version names itself; a patch on one is someone's change */
  | Some(v) when !String.contains(v, '+') => v
  | _ =>
    switch (Store.get_causal(st, c)) {
    | Some(Causal.Commit({change, msg, _})) =>
      let first = List.hd(String.split_on_char('\n', msg));
      (change == "" ? Hash.short(c) : change) ++ " “" ++ first ++ "”"
    | _ => Hash.short(c)
    }
  };

/* Labels for the terms of `conflict`, which sits at `name` in the causal
   `dir` (the head of a directory, or of a graft). One label per term, adds
   then removes, in the conflict's order. */
let for_conflict =
    (~name as name_of=(_: Hash.t) => None, st: Store.t, ~dir: Hash.t, ~name: string, c: Store.conflict)
    : (list(string), list(string)) => {
  let i = introduced(st, dir, name);
  let me = describe(~name=name_of, st, i);
  let parents = Option.value(Dag.parents(st, i), ~default=[]);
  let from_parent = t =>
    List.find_opt(p => entry_in(st, p, name) == Some(t), parents);
  let side = t =>
    switch (from_parent(t), parents) {
    | (Some(p), [_]) => describe(~name=name_of, st, p) ++ " (rebase destination)"
    | (Some(p), _) => describe(~name=name_of, st, p)
    | (None, [_]) => me ++ " (rebased change)"
    | (None, _) => me
    };
  let base = t =>
    switch (parents) {
    | [a, b, ..._] =>
      switch (Dag.merge_base(st, a, b)) {
      | Some(m) when entry_in(st, m, name) == Some(t) => "base: " ++ describe(~name=name_of, st, m)
      | _ => "base"
      }
    | [_] => "base: what " ++ me ++ " was made on"
    | [] => "base"
    };
  let removed = (l, t) => t == None ? l ++ " · removed" : l;
  (
    List.map(t => removed(side(t), t), c.adds),
    List.map(t => removed(base(t), t), c.removes),
  );
};
