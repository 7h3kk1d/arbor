/* Working trees — editing-layer state. Not hashed, not in the store.
 *
 * p29 keeps only p26's `nested` shape: the root and every directory is a
 * causal of namespaces, so a dependency grafted into `deps/` brings its own
 * history and a patch to it is a commit on that history.
 *
 * A working tree is jj-shaped: `base` is the commit the current change sits
 * on, `head` is that change's latest snapshot (or `base` while the change is
 * empty). The draft is only the materialised view used for editing; every
 * edit is snapshotted at once (see `Change`), built against `base`, so a
 * snapshot amends the change rather than stacking on the previous snapshot.
 *
 * Draft items:
 *   Text(s)       an authored term
 *   Dir(dir)      a materialised directory; `from` is the causal it was
 *                 checked out from (its commit will have that as parent),
 *                 `graft` says whether it is written back as a Graft
 *   Sealed(e)     an entry kept by hash and written back unchanged: a graft
 *                 that has not been opened, a conflict term, or anything
 *                 this store does not hold */

type item =
  | Text(string)
  | Dir(dir)
  | Sealed(Namespace.entry)
and dir = {
  from: option(Hash.t),
  graft: bool,
  items: draft,
}
and draft = list((string, item));

type t = {
  id: string,
  name: string,
  base: Hash.t,
  head: Hash.t,
  change: option(string),
  msg: string,
  draft,
};

let dir = (items: draft): item => Dir({from: None, graft: false, items});

let init = (st: Store.t): Hash.t =>
  Store.put(st, Store.Causal(Store.L_text, Causal.Init));

let create = (st, ~id, ~name) => {
  let i = init(st);
  {id, name, base: i, head: i, change: None, msg: "", draft: []};
};

let head_value = (st, c: Hash.t): option(Hash.t) =>
  switch (Store.get_causal(st, c)) {
  | Some(Causal.Commit({value, _})) => Some(value)
  | _ => None
  };

/* ---- building ---------------------------------------------------------- */

/* Build a directory as a causal: commit its namespace on top of `from` (or,
   for a directory written as a plain list, whatever the previous namespace
   held under its name), reusing `from` when nothing changed. Returns the
   causal, and records every commit made, by path. */
let rec build_dir =
        (
          st: Store.t,
          d: dir,
          ~prev_slot: option(Hash.t),
          ~msg,
          ~path,
          created: ref(list((list(string), Hash.t))),
        )
        : Hash.t => {
  let prev =
    switch (d.from, prev_slot) {
    | (Some(h), _) => h
    | (None, Some(h)) => h
    | (None, None) => init(st)
    };
  let prev_ns = Option.bind(head_value(st, prev), Store.get_ns(st));
  let entries =
    List.map(
      ((n, i)) =>
        (
          n,
          switch (i) {
          | Text(s) => Namespace.Term(Pipeline.text(st, s))
          | Sealed(e) => e
          | Dir(sub) =>
            let prev_slot =
              switch (Option.bind(prev_ns, ns => Namespace.find(ns, n))) {
              | Some(Namespace.Child(c))
              | Some(Namespace.Graft(c)) => Some(c)
              | _ => None
              };
            let h =
              build_dir(st, sub, ~prev_slot, ~msg, ~path=path @ [n], created);
            sub.graft ? Namespace.Graft(h) : Namespace.Child(h);
          },
        ),
      d.items,
    );
  let ns =
    Store.put(
      st,
      Store.Ns(Store.L_text, Namespace.make(Namespace.ChildCausal, entries)),
    );
  if (head_value(st, prev) == Some(ns)) {
    prev;
  } else {
    let c =
      Store.put(
        st,
        Store.Causal(
          Store.L_text,
          Causal.Commit({value: ns, msg, parents: [prev]}),
        ),
      );
    created := [(path, c), ...created^];
    c;
  };
};

/* The snapshot of a working tree: its draft built against `base`. */
let snapshot = (st, wt: t): (Hash.t, list((list(string), Hash.t))) => {
  let created = ref([]);
  let h =
    build_dir(
      st,
      {from: Some(wt.base), graft: false, items: wt.draft},
      ~prev_slot=None,
      ~msg=wt.msg,
      ~path=[],
      created,
    );
  (h, List.rev(created^));
};

/* ---- reading back ------------------------------------------------------ */

let first_parent = (st, c) =>
  Option.bind(Store.get_causal(st, c), Causal.first_parent);

/* The draft a text namespace or causal (at its head) stands for. Grafts
   stay sealed. With `~froms`, each directory remembers the causal it came
   from — or, for a commit made by the current change (`amend`), that
   commit's parent, so that editing again amends it. */
let rec draft_of =
        (~froms=true, ~amend=(_: Hash.t) => false, st: Store.t, h: Hash.t)
        : draft =>
  switch (Translate.view(st, h)) {
  | None => []
  | Some(ns) =>
    List.map(
      ((n, e)) =>
        (
          n,
          switch (e) {
          | Namespace.Term(t) =>
            switch (Store.get(st, t)) {
            | Some(Store.Text(s)) => Text(s)
            | _ => Sealed(e)
            }
          | Namespace.Graft(_) => Sealed(e)
          | Namespace.Child(c) =>
            switch (Translate.view(st, c)) {
            | None => Sealed(e)
            | Some(_) =>
              Dir({
                from: froms ? Some(from_of(~amend, st, c)) : None,
                graft: false,
                items: draft_of(~froms, ~amend, st, c),
              })
            }
          },
        ),
      ns.entries,
    )
  }
and from_of = (~amend, st, c) =>
  if (amend(c)) {
    Option.value(first_parent(st, c), ~default=init(st));
  } else {
    c;
  };

/* ---- editing the draft by path ---------------------------------------- */

let rec item_at = (d: draft, path: list(string)): option(item) =>
  switch (path) {
  | [] => None
  | [n] => List.assoc_opt(n, d)
  | [n, ...rest] =>
    switch (List.assoc_opt(n, d)) {
    | Some(Dir(sub)) => item_at(sub.items, rest)
    | _ => None
    }
  };

/* Rewrite the item at a path; intermediate directories are created. */
let rec update_at =
        (d: draft, path: list(string), f: option(item) => option(item)): draft =>
  switch (path) {
  | [] => d
  | [n] =>
    let cur = List.assoc_opt(n, d);
    switch (f(cur), cur) {
    | (None, _) => List.remove_assoc(n, d)
    | (Some(i), Some(_)) => List.map(((k, j)) => k == n ? (k, i) : (k, j), d)
    | (Some(i), None) => d @ [(n, i)]
    };
  | [n, ...rest] =>
    if (List.mem_assoc(n, d)) {
      List.map(
        ((k, i)) =>
          switch (i) {
          | Dir(sub) when k == n => (
              k,
              Dir({...sub, items: update_at(sub.items, rest, f)}),
            )
          | _ => (k, i)
          },
        d,
      );
    } else {
      d @ [(n, dir(update_at([], rest, f)))];
    }
  };

let set_text = (d, path, s) => update_at(d, path, _ => Some(Text(s)));
let remove = (d, path) => update_at(d, path, _ => None);
let add = (d, path, item) =>
  update_at(d, path, cur =>
    switch (cur) {
    | Some(i) => Some(i) /* never clobber */
    | None => Some(item)
    }
  );

/* Graft a causal at a path: the slot is sealed and nothing is fetched. */
let graft = (d, path, c: Hash.t) =>
  update_at(d, path, _ => Some(Sealed(Namespace.Graft(c))));

/* Open a sealed graft one level: its own directories are materialised, the
   grafts inside it stay sealed. Error(h) names what this store lacks. */
let open_ = (~amend=(_: Hash.t) => false, st, d, path): result(draft, Hash.t) =>
  switch (item_at(d, path)) {
  | Some(Sealed(Namespace.Graft(c))) =>
    switch (Store.get(st, c)) {
    | None => Error(c)
    | Some(_) =>
      switch (Translate.view(st, c)) {
      | None => Error(Option.value(head_value(st, c), ~default=c))
      | Some(_) =>
        Ok(
          update_at(d, path, _ =>
            Some(
              Dir({
                from: Some(from_of(~amend, st, c)),
                graft: true,
                items: draft_of(~amend, st, c),
              }),
            )
          ),
        )
      }
    }
  | Some(Dir(_)) => Ok(d) /* already open */
  | _ => Error(Hash.digest(_ => ()))
  };

let rec rename_at = (d: draft, path, new_name): draft =>
  switch (path) {
  | [] => d
  | [n] =>
    List.mem_assoc(new_name, d)
      ? d : List.map(((k, i)) => k == n ? (new_name, i) : (k, i), d)
  | [n, ...rest] =>
    List.map(
      ((k, i)) =>
        switch (i) {
        | Dir(sub) when k == n => (k, Dir({...sub, items: rename_at(sub.items, rest, new_name)}))
        | _ => (k, i)
        },
      d,
    )
  };

/* ---- p26-style whole commits (scripts and tests) ----------------------- */

/* Snapshot the draft and close the change: head and base both move. Plain
   drafts (directories without `from`) are matched to the previous head by
   name, as in p26. */
let commit = (st: Store.t, wt: t, msg: string): t => {
  let (h, _) = snapshot(st, {...wt, msg});
  {...wt, base: h, head: h, change: None, msg: "", draft: draft_of(st, h)};
};

/* Put an older state in the draft; the next commit builds on the current
   head. Directories are matched by name, as in p26. */
let checkout = (st, wt: t, h: Hash.t): t => {
  ...wt,
  draft: draft_of(~froms=false, st, h),
};
