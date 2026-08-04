/* Separate name -> hash table (design/04). Names resolve to hashes at edit time
   and never appear in stored programs. Type identity is independent of names.
   Dotted names are opaque strings; resolution here is exact-match (longest-suffix
   resolution from p9 is deferred — see open-questions). A reverse index supports
   name-aware pretty-printing. Keyword segments are reserved. */

exception Name_reserved(string);

let reserved: list(string) = [
  "let",
  "in",
  "if",
  "then",
  "else",
  "true",
  "false",
  "fst",
  "snd",
  "mul",
  "Int",
  "Bool",
];

let split_segments = (s: string): list(string) => String.split_on_char('.', s);

let is_reserved_name = (s: string): bool =>
  List.exists(seg => List.mem(seg, reserved), split_segments(s));

type t = {
  by_name: Hashtbl.t(string, Hash.t),
  by_hash: Hashtbl.t(Hash.t, list(string)),
  /* p19's notation memo — see "the expansion memo" below. */
  expansions: Hashtbl.t(Hash.t, (Hash.t, list(Hash.t))),
};

let create = (): t => {
  by_name: Hashtbl.create(64),
  by_hash: Hashtbl.create(64),
  expansions: Hashtbl.create(64),
};

let add_inverse = (ns: t, name: string, h: Hash.t): unit => {
  let cur =
    switch (Hashtbl.find_opt(ns.by_hash, h)) {
    | Some(l) => l
    | None => []
    };
  if (!List.mem(name, cur)) {
    Hashtbl.replace(ns.by_hash, h, [name, ...cur]);
  };
};

let remove_inverse = (ns: t, name: string, h: Hash.t): unit =>
  switch (Hashtbl.find_opt(ns.by_hash, h)) {
  | None => ()
  | Some(l) =>
    let l' = List.filter(n => n != name, l);
    if (l' == []) {
      Hashtbl.remove(ns.by_hash, h);
    } else {
      Hashtbl.replace(ns.by_hash, h, l');
    };
  };

let rebind = (ns: t, ~name: string, h: Hash.t): unit => {
  if (is_reserved_name(name)) {
    raise(Name_reserved(name));
  };
  switch (Hashtbl.find_opt(ns.by_name, name)) {
  | Some(old) => remove_inverse(ns, name, old)
  | None => ()
  };
  Hashtbl.replace(ns.by_name, name, h);
  add_inverse(ns, name, h);
};

/* Delete a name. The definition it pointed at stays in the store (content is
   immutable and name-free); only the editor-level name goes away. Other names
   for the same hash are untouched. No-op if the name is unbound. */
let unbind = (ns: t, ~name: string): unit =>
  switch (Hashtbl.find_opt(ns.by_name, name)) {
  | None => ()
  | Some(h) =>
    Hashtbl.remove(ns.by_name, name);
    remove_inverse(ns, name, h);
  };

let resolve = (ns: t, name: string): option(Hash.t) =>
  Hashtbl.find_opt(ns.by_name, name);

let names_of = (ns: t, h: Hash.t): list(string) =>
  switch (Hashtbl.find_opt(ns.by_hash, h)) {
  | None => []
  | Some(l) => List.sort(String.compare, l)
  };

let name_of = (ns: t, h: Hash.t): option(string) =>
  switch (names_of(ns, h)) {
  | [] => None
  | [n, ..._] => Some(n)
  };

let entries = (ns: t): list((string, Hash.t)) =>
  Hashtbl.fold((n, h, acc) => [(n, h), ...acc], ns.by_name, [])
  |> List.sort(((a, _), (b, _)) => String.compare(a, b));

/* ---- the expansion memo ---- */

/* Which notation produced this type hash: `hash -> (synonym hash, arguments)`.
   Written by the resolver each time it expands `Ui[T]`, read by the pretty-printer
   so a type that was written as `Ui[Colour]` prints back that way instead of as its
   nine-armed unrolling.

   It is keyed by the SYNONYM'S HASH, which is what makes it safe. p19 first keyed
   it by name, and that memo could lie: redefine `Box` and every entry recorded
   under the old meaning printed text that re-parsed to a *different* type. A hash
   cannot go stale — a different body is a different definition, and renaming the
   synonym changes only which name `name_of` hands back, so the notation follows the
   rename automatically.

   It remains a cache: nothing in a type's own bytes says "this is a Ui", so it can
   only answer for expansions this session performed. That is the honest shape for
   notation over content addressing, and the reason it is `by_hash`'s neighbour
   here rather than something in the store. */

let record_expansion =
    (ns: t, h: Hash.t, syn: Hash.t, args: list(Hash.t)): unit =>
  /* first writer wins: a hash can be the expansion of more than one notation
     (`Ui[Int]` and a hand-written unrolling are the same type), and for printing
     purposes any of them is as good as another */
  if (!Hashtbl.mem(ns.expansions, h)) {
    Hashtbl.replace(ns.expansions, h, (syn, args));
  };

let expansion_of = (ns: t, h: Hash.t): option((Hash.t, list(Hash.t))) =>
  Hashtbl.find_opt(ns.expansions, h);
