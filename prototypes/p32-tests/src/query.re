/* Query — questions about where things are pinned and who uses them. */

/* Every path below a root whose entry (term or slot) is exactly `h`, through
   grafts. Text-level: a reformatted copy is a different object. */
let paths_to = (st: Store.t, root: Hash.t, h: Hash.t): list(string) => {
  let rec go = (prefix, c) =>
    switch (Translate.view(st, c)) {
    | None => []
    | Some(ns) =>
      List.concat_map(
        ((n, e)) => {
          let p = prefix ++ n;
          let here = Hash.equal(Namespace.hash_of(e), h) ? [p] : [];
          here
          @ (
            Namespace.is_slot(e) ? go(p ++ "/", Namespace.hash_of(e)) : []
          );
        },
        ns.entries,
      )
    };
  go("", root);
};

/* Does linked object `x` reach `h` through its refs? */
let rec reaches = (st, x, h) =>
  Hash.equal(x, h)
  || List.exists(
       ((k, r)) => k == "ref" && reaches(st, r, h),
       Store.children(st, x),
     );

/* Paths whose term, at `level` (linked or value), reaches object `h`. */
let users = (st: Store.t, level, root: Hash.t, h: Hash.t): list(string) =>
  Translate.flatten(st, Translate.at(st, level, root))
  |> List.filter(((_, t)) => reaches(st, t, h))
  |> List.map(((p, _)) => String.concat("/", p));

/* Listed packages whose published tree reaches `h` (in the registry's
   store): what a yank of `h` would have to reach. */
let registry_reaching = (reg: Registry.t, h: Hash.t): list(string) =>
  Registry.listed(reg)
  |> List.filter(((_, v, c)) =>
       v != "latest"
       && List.mem(
            h,
            Remote.walk(
              ~get=x => Hashtbl.find_opt(reg.party.st.objects, x),
              ~limits={history: Some(1), grafts: true},
              [c],
            ).
              present,
          )
     )
  |> List.map(((p, v, _)) => p ++ "@" ++ v);

/* Terms whose linked form failed for want of a fetched object. */
let unavailable = (st: Store.t, root: Hash.t): list((string, string)) =>
  Translate.flatten(st, Translate.at(st, Store.L_linked, root))
  |> List.filter_map(((p, t)) =>
       switch (Store.get(st, t)) {
       | Some(Store.Failure(_, m)) => Some((String.concat("/", p), m))
       | _ => None
       }
     );
