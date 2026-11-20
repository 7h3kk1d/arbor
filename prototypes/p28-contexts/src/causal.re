/* Causal — a linear history of values, content-addressed.
 *
 *   LinearCausal('x) = Init | Commit('x, msg, #LinearCausal('x))
 *
 * The value is a hash (here always of a namespace). The message is part of
 * the hash, as in git: the same edit made twice from the same parent with two
 * messages is two commits. No author, no time. No merges: one parent. */

type t =
  | Init
  | Commit({
      value: Hash.t,
      msg: string,
      parent: Hash.t,
    });

let put = (p: Hash.token => unit, c: t): unit =>
  switch (c) {
  | Init => p(Tag(0))
  | Commit({value, msg, parent}) =>
    p(Tag(1));
    p(Hashed(value));
    p(Text(msg));
    p(Hashed(parent));
  };

let short = h => String.sub(h, 0, min(6, String.length(h)));

let show =
  fun
  | Init => "Init"
  | Commit({value, msg, parent}) =>
    Printf.sprintf("Commit(#%s, %S, #%s)", short(value), msg, short(parent));
