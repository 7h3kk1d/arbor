/* Causal — a history of values, content-addressed.
 *
 *   Causal('x) = Init | Commit('x, msg, [#Causal('x)])
 *
 * p26's causal was linear (one parent). p29 allows several: a merge commit
 * has two. Parents are hashed in order; `Merge` sorts them, so merging a
 * with b and b with a give the same commit (convergent merges; see
 * decisions.md). The message is part of the hash, as in git. No author, no
 * time, and no change id: change ids live outside the hash, in a party's
 * private operation log (`Oplog`). */

type t =
  | Init
  | Commit({
      value: Hash.t,
      msg: string,
      parents: list(Hash.t),
    });

let put = (p: Hash.token => unit, c: t): unit =>
  switch (c) {
  | Init => p(Tag(0))
  | Commit({value, msg, parents}) =>
    p(Tag(1));
    p(Hashed(value));
    p(Text(msg));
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
  | Commit({value, msg, parents}) =>
    Printf.sprintf(
      "Commit(#%s, %S, [%s])",
      short(value),
      msg,
      String.concat(", ", List.map(p => "#" ++ short(p), parents)),
    );
