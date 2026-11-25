/* Dag — ancestry over causals, which may now have several parents.
 *
 * Parent hashes are read from the commit that names them, so "is v1 an
 * ancestor of v2" can be answered even when v1's own object was never
 * fetched; only walking *past* an absent commit is unknown. */

type answer =
  | Yes
  | No
  | Unknown(Hash.t); /* the walk hit a commit this store does not hold */

let parents = (st: Store.t, h: Hash.t): option(list(Hash.t)) =>
  switch (Store.get(st, h)) {
  | Some(Store.Causal(_, c)) => Some(Causal.parents(c))
  | _ => None
  };

/* Is `a` an ancestor of (or equal to) `b`? */
let is_ancestor = (st: Store.t, a: Hash.t, b: Hash.t): answer => {
  let seen = Hashtbl.create(16);
  let unknown = ref(None);
  let rec go = todo =>
    switch (todo) {
    | [] => false
    | [h, ..._] when Hash.equal(h, a) => true
    | [h, ...rest] when Hashtbl.mem(seen, h) => go(rest)
    | [h, ...rest] =>
      Hashtbl.replace(seen, h, ());
      switch (parents(st, h)) {
      | Some(ps) => go(rest @ ps)
      | None =>
        if (unknown^ == None) {
          unknown := Some(h);
        };
        go(rest);
      };
    };
  if (go([b])) {
    Yes;
  } else {
    switch (unknown^) {
    | Some(h) => Unknown(h)
    | None => No
    };
  };
};

/* All ancestors of h (itself included), nearest first, breadth-first. */
let ancestors = (st: Store.t, h: Hash.t): list(Hash.t) => {
  let seen = Hashtbl.create(16);
  let rec go = (acc, todo) =>
    switch (todo) {
    | [] => List.rev(acc)
    | [x, ...rest] when Hashtbl.mem(seen, x) => go(acc, rest)
    | [x, ...rest] =>
      Hashtbl.replace(seen, x, ());
      go([x, ...acc], rest @ Option.value(parents(st, x), ~default=[]));
    };
  go([], [h]);
};

/* The nearest common ancestor of a and b, by breadth-first order from b.
   Every history starts at the one `Init` of its level, so two histories
   that share nothing else still meet there (an empty base). */
let merge_base = (st: Store.t, a: Hash.t, b: Hash.t): option(Hash.t) => {
  let of_a = Hashtbl.create(16);
  List.iter(h => Hashtbl.replace(of_a, h, ()), ancestors(st, a));
  List.find_opt(h => Hashtbl.mem(of_a, h), ancestors(st, b));
};

/* The first-parent chain from `until` (exclusive) to `head`, oldest first. */
let first_parent_chain = (st: Store.t, head: Hash.t, ~until: Hash.t): list(Hash.t) => {
  let rec go = (acc, h) =>
    if (Hash.equal(h, until)) {
      acc;
    } else {
      switch (parents(st, h)) {
      | Some([p, ..._]) => go([h, ...acc], p)
      | _ => acc
      };
    };
  go([], head);
};
