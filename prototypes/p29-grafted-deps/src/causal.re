/* Causal — a history of values, content-addressed.
 *
 *   Causal('x) = Init | Commit('x, msg, [#Causal('x)])
 *
 * p26's causal was linear (one parent). p29 allows several: a merge commit
 * has two. Parents are hashed in order; `Merge` sorts them, so merging a
 * with b and b with a give the same commit (convergent merges; see
 * decisions.md). The message is part of the hash, as in git. No author, no
 * time.
 *
 * The change id is part of the hash too (decided 2026-11-20, reversing the
 * first p29 design that kept it in a side table): which change a commit
 * belongs to is a fact of the commit, carried wherever it is fetched, not a
 * lookup that two events with one hash would make ambiguous. A rebased commit
 * keeps its change id, so replaying the same patch still converges; a merge
 * commit's id is derived from its parents' ids, so merges still converge.
 * "" is an anonymous commit (no change). How a change evolved (which commit
 * replaced which) stays outside, in the party's oplog. */

type t =
  | Init
  | Commit({
      value: Hash.t,
      msg: string,
      change: string,
      parents: list(Hash.t),
    });

let put = (p: Hash.token => unit, c: t): unit =>
  switch (c) {
  | Init => p(Tag(0))
  | Commit({value, msg, change, parents}) =>
    p(Tag(1));
    p(Hashed(value));
    p(Text(msg));
    p(Text(change));
    p(Nat(List.length(parents)));
    List.iter(h => p(Hashed(h)), parents);
  };

let short = h => String.sub(h, 0, min(6, String.length(h)));

let parents =
  fun
  | Init => []
  | Commit({parents, _}) => parents;

let first_parent = c =>
  switch (parents(c)) {
  | [p, ..._] => Some(p)
  | [] => None
  };

let show =
  fun
  | Init => "Init"
  | Commit({value, msg, change, parents}) =>
    Printf.sprintf(
      "Commit(#%s, %S, %s, [%s])",
      short(value),
      msg,
      change == "" ? "-" : change,
      String.concat(", ", List.map(p => "#" ++ short(p), parents)),
    );
