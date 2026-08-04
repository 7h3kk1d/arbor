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

/* A parameterized type synonym. `src` is the declaration as the user wrote it,
   kept because it is the only form the *store* cannot hold: the expansion is
   content-addressed, the notation is not. It is what the browser lists and what
   the "src" button loads back into the work area. */
type synonym = {
  params: list(string),
  body: Surface_ty.t,
  src: string,
};

type t = {
  by_name: Hashtbl.t(string, Hash.t),
  by_hash: Hashtbl.t(Hash.t, list(string)),
  /* p19: **parameterized type synonyms** (Haskell's "type synonyms", ML's "type
     abbreviations"). A name here means a *parameterized* type rather than a
     hash, which is why it cannot live in `by_name`: a hash denotes one type of
     kind `*`, and `Ui m` denotes a function from types to types, which has no
     hash of its own.

     They are expanded by the resolver before anything is hashed, so they are
     eliminable — every program using one has an identical stored form without
     it, and `Ui[Colour]` and its expansion are literally the same hash. That is
     what makes this notation rather than a type-system extension: nothing ever
     acquires kind `* -> *`, so no kind judgment, no type-level beta, no Fomega.
     OCaml and SML do exactly this and are likewise not higher-kinded; when you
     genuinely need to abstract over a constructor, the answer there (and here)
     is a functor over a sig with a type member.

     Consequence to accept: an abbreviation is *not* recoverable from a stored
     type, so the pretty-printer prints the expansion. Abbreviations are
     notation, and notation is exactly the thing content addressing forgets. */
  syns: Hashtbl.t(string, synonym),
  /* The *expansion memo*: which notation produced this type hash. Written by the
     resolver every time it expands `Ui[T]`, read by the pretty-printer so a type
     that was written as `Ui[Colour]` prints back that way instead of as its
     nine-armed unrolling.

     It is a cache, and being a cache is the point. Nothing in the stored bytes
     says "this is a Ui", so this table can only ever answer for expansions this
     session actually performed; a hash that arrives from elsewhere prints in
     full. That is the honest shape for notation over content addressing — the
     same relationship `by_hash` has to names, one level up. */
  expansions: Hashtbl.t(Hash.t, (string, list(Hash.t))),
};

let create = (): t => {
  by_name: Hashtbl.create(64),
  by_hash: Hashtbl.create(64),
  syns: Hashtbl.create(16),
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

/* ---- parameterized type synonyms ---- */

/* Drop the memoized notation recorded under `name`.

   This is what keeps the memo from lying. An entry says "this hash prints as
   `Ui[Colour]`", which stops being true the moment the synonym under that name
   changes: the printed text would then re-parse to a DIFFERENT type, which is the
   one thing the round trip must never do (a stale entry after a *rename* is the
   milder version — text that no longer resolves at all). So a (re)definition
   forgets its own entries and the affected types go back to printing their
   expansion, which is honest, until something expands the new notation.

   The keying is the underlying weakness: notation is memoized by NAME, because a
   synonym has no hash to be memoized by. See `open-questions.md`,
   "Should a synonym itself be content-addressed?" */
let forget_expansions = (ns: t, ~name: string): unit => {
  let stale =
    Hashtbl.fold(
      (h, (n, _), acc) => n == name ? [h, ...acc] : acc,
      ns.expansions,
      [],
    );
  List.iter(h => Hashtbl.remove(ns.expansions, h), stale);
};

/* `define_synonym(ns, ~name="Ui", ~params=["m"], ~src, body)` records
   `Ui[m] = body`. Redefinition replaces, as for a name binding. A synonym and a
   type binding may share a name without conflict: the synonym is consulted only
   where arguments are supplied (`Ui[T]`), the binding only where they are not.

   Callers should go through `Resolver.declare_synonym`, which also mints the
   labels the body declares — a synonym body containing `variant { … }` is a
   declaration gesture like any other. */
let define_synonym =
    (
      ns: t,
      ~name: string,
      ~params: list(string),
      ~src: string,
      body: Surface_ty.t,
    )
    : unit => {
  if (is_reserved_name(name)) {
    raise(Name_reserved(name));
  };
  forget_expansions(ns, ~name);
  Hashtbl.replace(ns.syns, name, {params, body, src});
};

let undefine_synonym = (ns: t, ~name: string): unit => {
  forget_expansions(ns, ~name);
  Hashtbl.remove(ns.syns, name);
};

let find_synonym = (ns: t, name: string): option(synonym) =>
  Hashtbl.find_opt(ns.syns, name);

let synonyms = (ns: t): list((string, synonym)) =>
  Hashtbl.fold((n, s, acc) => [(n, s), ...acc], ns.syns, [])
  |> List.sort(((a, _), (b, _)) => String.compare(a, b));

/* `Ui[m]` written with its parameters — how a synonym shows in a listing. */
let synonym_header = (name: string, s: synonym): string =>
  name ++ "[" ++ String.concat(", ", s.params) ++ "]";

/* ---- the expansion memo ---- */

let record_expansion =
    (ns: t, h: Hash.t, name: string, args: list(Hash.t)): unit =>
  /* first writer wins: a hash can be the expansion of more than one notation
     (`Ui[Int]` and a hand-written unrolling are the same type), and for printing
     purposes any of them is as good as another */
  if (!Hashtbl.mem(ns.expansions, h)) {
    Hashtbl.replace(ns.expansions, h, (name, args));
  };

let expansion_of = (ns: t, h: Hash.t): option((string, list(Hash.t))) =>
  Hashtbl.find_opt(ns.expansions, h);
