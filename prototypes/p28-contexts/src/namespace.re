/* Namespace — a map from names to entries, content-addressed.
 *
 *   Namespace('a, 'c) = Map Name Entry('a, 'c)
 *   Entry('a, 'c)     = Term('a) | Child('c)
 *
 * The child parameter is what a child slot holds. It is recorded in the
 * namespace as its `sort`, and hashed, so a namespace is homogeneous:
 *
 *   ChildTree    a child is another namespace          Tree('a) = Namespace('a, #Tree('a))
 *   ChildCausal  a child is a causal of namespaces     Hist('a) = Namespace('a, #Causal(Hist('a)))
 *
 * A namespace says nothing about history. Causality is the separate wrapper
 * in `Causal`; a child slot of sort ChildCausal is where the two meet.
 *
 * Entries hold hashes only. Which level the terms live at (text, named,
 * linked, value) is recorded by the store object that holds the namespace. */

type child_sort =
  | ChildTree
  | ChildCausal;

type entry =
  | Term(Hash.t)
  | Child(Hash.t);

type t = {
  sort: child_sort,
  entries: list((string, entry)) /* sorted by name, names unique */
};

let make = (sort, entries: list((string, entry))): t => {
  let dedup =
    List.fold_left(
      (acc, (n, e)) => [(n, e), ...List.remove_assoc(n, acc)],
      [],
      entries,
    );
  {
    sort,
    entries: List.sort(((a, _), (b, _)) => String.compare(a, b), dedup),
  };
};

let empty = sort => {sort, entries: []};

let find = (ns: t, name: string): option(entry) =>
  List.assoc_opt(name, ns.entries);

let terms = (ns: t): list((string, Hash.t)) =>
  List.filter_map(
    fun
    | (n, Term(h)) => Some((n, h))
    | (_, Child(_)) => None,
    ns.entries,
  );

let children = (ns: t): list((string, Hash.t)) =>
  List.filter_map(
    fun
    | (n, Child(h)) => Some((n, h))
    | (_, Term(_)) => None,
    ns.entries,
  );

let sort_tag =
  fun
  | ChildTree => 0
  | ChildCausal => 1;

let sort_name =
  fun
  | ChildTree => "tree"
  | ChildCausal => "causal";

let put = (p: Hash.token => unit, ns: t): unit => {
  p(Tag(sort_tag(ns.sort)));
  p(Nat(List.length(ns.entries)));
  List.iter(
    ((n, e)) => {
      p(Text(n));
      switch (e) {
      | Term(h) =>
        p(Tag(0));
        p(Hashed(h));
      | Child(h) =>
        p(Tag(1));
        p(Hashed(h));
      };
    },
    ns.entries,
  );
};

let short = h => String.sub(h, 0, min(6, String.length(h)));

let show = (ns: t): string =>
  "{"
  ++ String.concat(
       ", ",
       List.map(
         ((n, e)) =>
           switch (e) {
           | Term(h) => n ++ " = #" ++ short(h)
           | Child(h) => n ++ "/ ↦ #" ++ short(h)
           },
         ns.entries,
       ),
     )
  ++ "}"
  ++ (ns.sort == ChildCausal ? " ⟲" : "");
