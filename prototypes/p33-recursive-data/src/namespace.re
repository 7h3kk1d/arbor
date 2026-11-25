/* Namespace — a map from names to entries, content-addressed.
 *
 *   Namespace('a, 'c) = Map Name Entry('a, 'c)
 *   Entry('a, 'c)     = Term('a) | Child('c) | Graft('c)
 *
 * The child parameter is what a child slot holds, recorded as the
 * namespace's `sort` and hashed (p26):
 *
 *   ChildTree    a child is another namespace
 *   ChildCausal  a child is a causal of namespaces
 *
 * p30 adds `Graft`: a child slot that holds what someone else built — a
 * package's causal pulled in from a registry — rather than what this tree's
 * own edits built. It holds the same sort of object as `Child` and is
 * resolved, translated and diffed the same way; it differs only in content
 * (its tag is hashed), so "this directory is a dependency" is a fact about
 * the tree, not a naming convention. Checkout leaves a graft sealed, and a
 * fetch can skip grafts. Editing inside an opened graft commits back as a
 * `Graft` whose causal has the pinned commit as its parent (a patched
 * dependency). */

type child_sort =
  | ChildTree
  | ChildCausal;

type entry =
  | Term(Hash.t)
  | Child(Hash.t)
  | Graft(Hash.t);

/* Wiring (p30): what this namespace says its children's open names mean.
   For a child slot `lib`, a list of `open name in lib ↦ target`, where the
   target is a name read in this namespace by the same rule as a term's
   names: a path down from here if it names a term, otherwise one of this
   namespace's own open names (a rename on the way up). An open name of a
   child that is not wired passes up as itself. Part of the hash: how a
   container wires its parts is part of what it is.

   A wire is a target, or a clash: a merge where both sides wired the name
   differently keeps both (and the base), as a conflict, until someone wires
   it again. A name wired to a clash fails, saying what the choices are. */
type wire =
  | To(string)
  | Clash({
      base: option(string),
      sides: list(option(string)) /* sorted; None: unwired on that side */
    });

type wires = list((string, list((string, wire))));

let show_wire =
  fun
  | To(z) => z
  | Clash({base, sides}) =>
    "⚠ "
    ++ String.concat(" | ", List.map(Option.value(~default="(unwired)"), sides))
    ++ " (was " ++ Option.value(base, ~default="unwired") ++ ")";

type t = {
  sort: child_sort,
  entries: list((string, entry)), /* sorted by name, names unique */
  wires, /* sorted by child, then by name; no empty lists */
};

let sort_wires = (w: wires): wires =>
  List.filter_map(
    ((c, ws)) => {
      let ws = List.sort_uniq(((a, _), (b, _)) => String.compare(a, b), ws);
      ws == [] ? None : Some((c, ws));
    },
    List.sort_uniq(((a, _), (b, _)) => String.compare(a, b), w),
  );

let make = (~wires: wires, sort, entries: list((string, entry))): t => {
  let dedup =
    List.fold_left(
      (acc, (n, e)) => [(n, e), ...List.remove_assoc(n, acc)],
      [],
      entries,
    );
  let entries = List.sort(((a, _), (b, _)) => String.compare(a, b), dedup);
  /* wiring only for children that exist */
  let wires = List.filter(((c, _)) => List.mem_assoc(c, entries), sort_wires(wires));
  {sort, entries, wires};
};

let empty = sort => {sort, entries: [], wires: []};

/* the wiring of one child: open name -> wire */
let wires_of = (ns: t, child: string): list((string, wire)) =>
  Option.value(List.assoc_opt(child, ns.wires), ~default=[]);

let find = (ns: t, name: string): option(entry) =>
  List.assoc_opt(name, ns.entries);

let hash_of =
  fun
  | Term(h)
  | Child(h)
  | Graft(h) => h;

let is_slot =
  fun
  | Term(_) => false
  | Child(_)
  | Graft(_) => true;

/* the same kind of entry, holding another hash */
let with_hash = (e, h) =>
  switch (e) {
  | Term(_) => Term(h)
  | Child(_) => Child(h)
  | Graft(_) => Graft(h)
  };

let terms = (ns: t): list((string, Hash.t)) =>
  List.filter_map(
    fun
    | (n, Term(h)) => Some((n, h))
    | _ => None,
    ns.entries,
  );

/* every child slot, own or grafted */
let children = (ns: t): list((string, Hash.t)) =>
  List.filter_map(
    fun
    | (n, Child(h))
    | (n, Graft(h)) => Some((n, h))
    | (_, Term(_)) => None,
    ns.entries,
  );

let slots = (ns: t): list((string, entry)) =>
  List.filter(((_, e)) => is_slot(e), ns.entries);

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
      | Graft(h) =>
        p(Tag(2));
        p(Hashed(h));
      };
    },
    ns.entries,
  );
  p(Nat(List.length(ns.wires)));
  List.iter(
    ((c, ws)) => {
      p(Text(c));
      p(Nat(List.length(ws)));
      List.iter(
        ((x, w)) => {
          p(Text(x));
          switch (w) {
          | To(y) =>
            p(Tag(0));
            p(Text(y));
          | Clash({base, sides}) =>
            let opt = o =>
              switch (o) {
              | Some(y) =>
                p(Tag(1));
                p(Text(y));
              | None => p(Tag(0))
              };
            p(Tag(1));
            opt(base);
            p(Nat(List.length(sides)));
            List.iter(opt, sides);
          };
        },
        ws,
      );
    },
    ns.wires,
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
           | Graft(h) => n ++ "/ ⇢ #" ++ short(h)
           },
         ns.entries,
       ),
     )
  ++ "}"
  ++ (ns.sort == ChildCausal ? " ⟲" : "")
  ++ String.concat(
       "",
       List.map(
         ((c, ws)) =>
           " " ++ c ++ "/[" ++ String.concat(", ", List.map(((x, w)) => x ++ " ↦ " ++ show_wire(w), ws)) ++ "]",
         ns.wires,
       ),
     );
