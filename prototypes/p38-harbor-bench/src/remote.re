/* Remote — parties, each with its own store and log, and fetching between
 * them by hash.
 *
 * Only text-level objects travel (Store.is_text_level); every party derives
 * the other levels itself. A fetch walks from a root and copies what it
 * lacks from the first source that has it, verifying each object against
 * the hash it was asked for. Limits make a checkout shallow:
 *
 *   history  how many commits of each causal chain to take (1 = heads only)
 *   grafts   whether to enter Graft slots at all (false = this tree's own
 *            code, with its dependencies left as known-hash stubs)
 *
 * A stub is not an object: it is a hash something references that the
 * store does not hold. Translation passes stubs through, and a name that
 * crosses one is unavailable (Translate.resolve_name). */

type party = {
  name: string,
  st: Store.t,
  log: Oplog.t,
};

let party = name => {name, st: Store.create(), log: Oplog.create(name)};

type limits = {
  history: option(int),
  grafts: bool,
};

let full = {history: None, grafts: true};
let shallow = {history: Some(1), grafts: true};
let own_code = {history: Some(1), grafts: false};

type walked = {
  present: list(Hash.t),
  missing: list(Hash.t), /* referenced, and nobody we asked has it */
  skipped: list(Hash.t), /* grafts the limits told us not to enter */
};

/* Walk from roots, reading objects through `get`. */
let walk =
    (~get: Hash.t => option(Store.obj), ~limits, roots: list(Hash.t)): walked => {
  let seen = Hashtbl.create(64);
  let present = ref([]);
  let missing = ref([]);
  let skipped = ref([]);
  let rec go = todo =>
    switch (todo) {
    | [] => ()
    | [(h, _), ...rest] when Hashtbl.mem(seen, h) => go(rest)
    | [(h, hist), ...rest] =>
      Hashtbl.replace(seen, h, ());
      switch (get(h)) {
      | None =>
        missing := [h, ...missing^];
        go(rest);
      | Some(o) =>
        present := [h, ...present^];
        let more =
          switch (o) {
          | Store.Conflict(_, c) =>
            List.map(s => (s, hist), Store.conflict_terms(c))
          | Store.Ns(_, ns) =>
            List.filter_map(
              ((_, e)) =>
                switch (e) {
                | Namespace.Term(t) => Some((t, hist))
                | Namespace.Child(c) => Some((c, limits.history))
                | Namespace.Graft(c) =>
                  if (limits.grafts) {
                    Some((c, limits.history));
                  } else {
                    skipped := [c, ...skipped^];
                    None;
                  }
                },
              ns.entries,
            )
          | Store.Causal(_, Causal.Commit({value, parents, _})) =>
            let ps =
              switch (hist) {
              | Some(n) when n <= 1 => []
              | Some(n) => List.map(p => (p, Some(n - 1)), parents)
              | None => List.map(p => (p, None), parents)
              };
            [(value, hist), ...ps];
          | _ => []
          };
        go(more @ rest);
      };
    };
  go(List.map(r => (r, limits.history), roots));
  {
    present: List.rev(present^),
    missing: List.rev(missing^),
    skipped: List.rev(skipped^),
  };
};

type fetched = {
  copied: list((Hash.t, string)), /* hash, and the party it came from */
  absent: list(Hash.t), /* referenced, and no source had it (or it was forged) */
  left_sealed: list(Hash.t),
};

/* Copy what `into` lacks below `root`, within limits, from the first source
   holding each object. */
let fetch = (~into: party, ~from: list(party), ~limits, root: Hash.t): fetched => {
  let copied = ref([]);
  let get = h =>
    switch (Hashtbl.find_opt(into.st.objects, h)) {
    | Some(o) => Some(o)
    | None =>
      let rec try_ = srcs =>
        switch (srcs) {
        | [] => None
        | [p, ...rest] =>
          switch (Hashtbl.find_opt(p.st.objects, h)) {
          | Some(o) when Store.is_text_level(o) =>
            if (Store.insert_verified(into.st, h, o)) {
              copied := [(h, p.name), ...copied^];
              Some(o);
            } else {
              try_(rest);
            }
          | _ => try_(rest)
          }
        };
      try_(from);
    };
  let w = walk(~get, ~limits, [root]);
  {copied: List.rev(copied^), absent: w.missing, left_sealed: w.skipped};
};

/* Which parties can serve a hash. */
let who_has = (parties: list(party), h: Hash.t): list(string) =>
  List.filter_map(
    p => Store.mem(p.st, h) ? Some(p.name) : None,
    parties,
  );

/* The stubs below a root in one store: referenced but not held. */
let stubs = (st: Store.t, ~limits=full, root: Hash.t): list(Hash.t) =>
  walk(~get=h => Hashtbl.find_opt(st.objects, h), ~limits, [root]).missing;
