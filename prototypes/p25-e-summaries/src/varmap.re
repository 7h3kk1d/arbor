/* Free-variable maps (Maziarz et al., §4.4): key ↦ position tree.
 *
 * Polymorphic in the key. An e-summary's map is keyed by free name; a linked
 * e-summary's map is the same map with its keys rewritten to `Ref(h)` or a
 * residual `Free(x)` (see `Linked`). A worktree's joined map is keyed by name
 * again, with one branch per binding (see `Worktree`).
 *
 * Kept sorted by key (polymorphic compare), keys unique, so equal maps are
 * structurally equal and hash alike. */

type t('k) = list(('k, Postree.t));

let empty: t('k) = [];

let singleton = (k: 'k): t('k) => [(k, Postree.Here)];

let keys = (m: t('k)): list('k) => List.map(fst, m);

let find = (m: t('k), k: 'k): option(Postree.t) => List.assoc_opt(k, m);

/* The paper's removeFromVM: drop k, returning its position tree if any. */
let remove = (k: 'k, m: t('k)): (t('k), option(Postree.t)) => (
  List.filter(((k', _)) => k' != k, m),
  List.assoc_opt(k, m),
);

/* Insert, unioning with an existing entry for the same key. */
let add = (k: 'k, pt: Postree.t, m: t('k)): t('k) => {
  let pt =
    switch (List.assoc_opt(k, m)) {
    | Some(q) => Postree.union(q, pt)
    | None => pt
    };
  List.sort(
    ((a, _), (b, _)) => compare(a, b),
    [(k, pt), ...List.filter(((k', _)) => k' != k, m)],
  );
};

let of_list = (entries: list(('k, Postree.t))): t('k) =>
  List.fold_left((m, (k, pt)) => add(k, pt, m), empty, entries);

/* The paper's mergeVM, n-ary: the map of a node with n >= 2 children. Each
   key's position tree branches over the children it occurs in. */
let merge = (children: list(t('k))): t('k) => {
  let all =
    List.sort_uniq(compare, List.concat_map(keys, children));
  List.filter_map(
    k =>
      Postree.kids(List.map(m => find(m, k), children))
      |> Option.map(pt => (k, pt)),
    all,
  );
};

/* The inverse of merge at one branching node: the map of child i. */
let split = (m: t('k), i: int): t('k) =>
  List.filter_map(
    ((k, pt)) => Postree.child(pt, i) |> Option.map(q => (k, q)),
    m,
  );

/* Rewrite keys; entries whose keys collide are unioned. */
let map_keys = (f: 'k => 'j, m: t('k)): t('j) =>
  of_list(List.map(((k, pt)) => (f(k), pt), m));

let put =
    (p: Hash.token => unit, put_key: 'k => unit, m: t('k)): unit => {
  p(Nat(List.length(m)));
  List.iter(
    ((k, pt)) => {
      put_key(k);
      Postree.put(p, pt);
    },
    m,
  );
};

let show = (show_key: 'k => string, m: t('k)): string =>
  "{"
  ++ String.concat(
       ", ",
       List.map(((k, pt)) => show_key(k) ++ " ↦ " ++ Postree.show(pt), m),
     )
  ++ "}";
