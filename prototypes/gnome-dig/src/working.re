/* Working trees — editing-layer state. Not hashed, not in the store.
 *
 * p30 keeps only p26's `nested` shape: the root and every directory is a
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
 *                 this store does not hold
 *   Wires(w)      p30: how this directory wires its children's open names,
 *                 under the reserved name `wires_name` (no real name starts
 *                 with `~`); built into the namespace's `wires`, not an entry */

type item =
  | Text(string)
  | Dir(dir)
  | Sealed(Namespace.entry)
  | Wires(Namespace.wires)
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
  /* grafts the user has opened, by path: they stay open when the draft is
     rebuilt (a new change, an undo, a rebase) */
  opened: list(list(string)),
};

let dir = (items: draft): item => Dir({from: None, graft: false, items});

/* the reserved draft name under which a directory keeps its wiring */
let wires_name = "~wires";

/* a draft's own items (its wiring left out) */
let entries_of = (d: draft): draft => List.filter(((n, _)) => n != wires_name, d);

let wires_in = (d: draft): Namespace.wires =>
  switch (List.assoc_opt(wires_name, d)) {
  | Some(Wires(w)) => w
  | _ => []
  };

let with_wires = (d: draft, w: Namespace.wires): draft => {
  let w = Namespace.sort_wires(w);
  let rest = entries_of(d);
  w == [] ? rest : rest @ [(wires_name, Wires(w))];
};

let init = (st: Store.t): Hash.t =>
  Store.put(st, Store.Causal(Store.L_text, Causal.Init));

let create = (st, ~id, ~name) => {
  let i = init(st);
  {id, name, base: i, head: i, change: None, msg: "", draft: [], opened: []};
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
          ~change,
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
          | Wires(_) => assert(false) /* filtered out below */
          | Dir(sub) =>
            let prev_slot =
              switch (Option.bind(prev_ns, ns => Namespace.find_slot(ns, n))) {
              | Some(Namespace.Child(c))
              | Some(Namespace.Graft(c)) => Some(c)
              | _ => None
              };
            let h =
              build_dir(st, sub, ~prev_slot, ~msg, ~change, ~path=path @ [n], created);
            sub.graft ? Namespace.Graft(h) : Namespace.Child(h);
          },
        ),
      entries_of(d.items),
    );
  let ns =
    Store.put(
      st,
      Store.Ns(
        Store.L_text,
        Namespace.make(~wires=wires_in(d.items), Namespace.ChildCausal, entries),
      ),
    );
  if (head_value(st, prev) == Some(ns)) {
    prev;
  } else {
    let c =
      Store.put(
        st,
        Store.Causal(
          Store.L_text,
          Causal.Commit({value: ns, msg, change, parents: [prev]}),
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
      ~change=Option.value(wt.change, ~default=""),
      ~path=[],
      created,
    );
  (h, List.rev(created^));
};

/* ---- reading back ------------------------------------------------------ */

let first_parent = (st, c) =>
  Option.bind(Store.get_causal(st, c), Causal.first_parent);

let slot_in = (st, h: option(Hash.t), n) =>
  switch (Option.bind(h, Translate.view(st))) {
  | Some(ns) =>
    switch (Namespace.find_slot(ns, n)) {
    | Some(Namespace.Child(c))
    | Some(Namespace.Graft(c)) => Some(c)
    | _ => None
    }
  | None => None
  };

/* What a materialised directory amends against: the causal its commit will
   be built on. For our own directory: if its commit sits directly on the
   base's slot (or, for a new directory, on Init), it was made by the
   current change, so amend against the base's slot; otherwise it is the
   base's own, so build on it. A graft's history is someone else's, where a
   newer version also sits on the older one, so for a graft only the oplog
   (`amend`) says a commit is ours. */
let from_of = (~amend, ~graft, st, ~base_slot: option(Hash.t), y: Hash.t): Hash.t => {
  let parent = first_parent(st, y);
  let on_base = !graft && parent == Some(Option.value(base_slot, ~default=init(st)));
  switch (parent) {
  | Some(p) when on_base || amend(y) => p
  | _ => y
  };
};

/* The draft a text namespace or causal (at its head) stands for, against
   `base` (the causal at the same place in the change's base). Grafts stay
   sealed unless their path is in `opened`. With `~froms=false` directories
   carry no `from` and are matched by name when built (p26 behaviour). */
let rec draft_of =
        (
          ~froms=true,
          ~amend=(_: Hash.t) => false,
          ~opened=[],
          ~prefix=[],
          ~base: option(Hash.t),
          st: Store.t,
          h: Hash.t,
        )
        : draft =>
  switch (Translate.view(st, h)) {
  | None => []
  | Some(ns) =>
    let items =
    List.map(
      ((n, e)) => {
        let path = prefix @ [n];
        let dir_of = (~graft, c) => {
          let from =
            from_of(~amend, ~graft, st, ~base_slot=slot_in(st, base, n), c);
          Dir({
            from: froms ? Some(from) : None,
            graft,
            items:
              draft_of(~froms, ~amend, ~opened, ~prefix=path, ~base=Some(from), st, c),
          });
        };
        (
          n,
          switch (e) {
          | Namespace.Term(t) =>
            switch (Store.get(st, t)) {
            | Some(Store.Text(s)) => Text(s)
            | _ => Sealed(e)
            }
          | Namespace.Graft(c) =>
            List.mem(path, opened) && Translate.view(st, c) != None
              ? dir_of(~graft=true, c) : Sealed(e)
          | Namespace.Child(c) =>
            Translate.view(st, c) == None ? Sealed(e) : dir_of(~graft=false, c)
          },
        );
      },
      ns.entries,
    );
    with_wires(items, ns.wires);
  };

/* ---- editing the draft by path ---------------------------------------- */

/* p37, after phase 10: a name may hold a term and a directory, so draft
   items are found by name and kind */
let item_slot =
  fun
  | Dir(_) => true
  | Sealed(e) => Namespace.is_slot(e)
  | Text(_)
  | Wires(_) => false;

let find_item = (d: draft, n, ~slot) =>
  List.find_map(((k, i)) => k == n && item_slot(i) == slot ? Some(i) : None, d);

/* the term under a name if there is one, else the directory */
let find_any = (d: draft, n) =>
  switch (find_item(d, n, ~slot=false)) {
  | Some(i) => Some(i)
  | None => find_item(d, n, ~slot=true)
  };

let rec item_at = (d: draft, path: list(string)): option(item) =>
  switch (path) {
  | [] => None
  | [n] => find_any(d, n)
  | [n, ...rest] =>
    switch (find_item(d, n, ~slot=true)) {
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
    /* the term under the name if there is one, else the directory; the
       result replaces the item of its own kind */
    let cur = find_any(d, n);
    let same = (slot, (k, j)) => k == n && item_slot(j) == slot;
    switch (f(cur), cur) {
    | (None, Some(c)) => List.filter(x => !same(item_slot(c), x), d)
    | (None, None) => d
    | (Some(i), _) =>
      List.exists(same(item_slot(i)), d)
        ? List.map(((k, j)) => same(item_slot(i), (k, j)) ? (k, i) : (k, j), d) : d @ [(n, i)]
    };
  | [n, ...rest] =>
    if (find_item(d, n, ~slot=true) != None) {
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
      /* a new directory, even beside a term of the same name */
      d @ [(n, dir(update_at([], rest, f)))];
    }
  };

let set_text = (d, path, s) => update_at(d, path, _ => Some(Text(s)));
/* p31: many edits as one (one snapshot, one check: for agents) */
let set_texts = (d, edits: list((list(string), string))) =>
  List.fold_left((d, (path, s)) => set_text(d, path, s), d, edits);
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

/* Wire a child's open name: in the directory at `dir`, the child `child`'s
   open name `name` means `target`, read in that directory (a path down from
   it, or one of its own open names). An empty target removes the wire. */
let wire = (d: draft, ~dir: list(string), ~child, ~name, ~target): draft => {
  let rewire = items => {
    let w = wires_in(items);
    let mine = List.remove_assoc(name, Option.value(List.assoc_opt(child, w), ~default=[]));
    let mine = target == "" ? mine : [(name, Namespace.To(target)), ...mine];
    with_wires(items, [(child, mine), ...List.remove_assoc(child, w)]);
  };
  switch (dir) {
  | [] => rewire(d)
  | _ =>
    update_at(d, dir, cur =>
      switch (cur) {
      | Some(Dir(sub)) => Some(Dir({...sub, items: rewire(sub.items)}))
      | other => other
      }
    )
  };
};

/* Open a sealed graft: its own directories are materialised, the grafts
   inside it stay sealed (unless also in `opened`). Error(h) names what this
   store lacks. */
let open_ =
    (~amend=(_: Hash.t) => false, ~opened=[], st, d, path)
    : result(draft, Hash.t) =>
  switch (item_at(d, path)) {
  | Some(Sealed(Namespace.Graft(c))) =>
    switch (Store.get(st, c)) {
    | None => Error(c)
    | Some(_) =>
      switch (Translate.view(st, c)) {
      | None => Error(Option.value(head_value(st, c), ~default=c))
      | Some(_) =>
        let from = from_of(~amend, ~graft=true, st, ~base_slot=None, c);
        Ok(
          update_at(d, path, _ =>
            Some(
              Dir({
                from: Some(from),
                graft: true,
                items:
                  draft_of(~amend, ~opened, ~prefix=path, ~base=Some(from), st, c),
              }),
            )
          ),
        );
      }
    }
  | Some(Dir(_)) => Ok(d) /* already open */
  | _ => Error(Hash.digest(_ => ()))
  };

let rec rename_at = (d: draft, path, new_name): draft =>
  switch (path) {
  | [] => d
  | [n] =>
    /* each item under the name moves unless its kind is taken there */
    List.map(((k, i)) => k == n && find_item(d, new_name, ~slot=item_slot(i)) == None ? (new_name, i) : (k, i), d)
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
  {
    ...wt,
    base: h,
    head: h,
    change: None,
    msg: "",
    draft: draft_of(~opened=wt.opened, ~base=Some(h), st, h),
  };
};

/* Put an older state in the draft; the next commit builds on the current
   head. Directories are matched by name, as in p26. */
let checkout = (st, wt: t, h: Hash.t): t => {
  ...wt,
  draft: draft_of(~froms=false, ~base=None, st, h),
};

/* ---- folding a commit into its parent (squash) ------------------------- */

/* Fold commit h into its parent: one commit with h's tree, the parent's
   message and the parent's parents. Built like any snapshot (directories
   matched by name against the grandparent, grafts kept), so if the result
   changes nothing against the grandparent the builder returns the
   grandparent itself: a fold that empties the parent drops it. None if h or
   its parent is not a single-parent commit. */
let fold = (st: Store.t, h: Hash.t): option(Hash.t) =>
  switch (Store.get_causal(st, h)) {
  | Some(Causal.Commit({parents: [p], _})) =>
    switch (Store.get_causal(st, p)) {
    | Some(Causal.Commit({msg, change, parents: [pp], _})) =>
      let items = draft_of(~froms=false, ~base=None, st, h);
      Some(
        build_dir(
          st,
          {from: Some(pp), graft: false, items},
          ~prev_slot=None,
          ~msg,
          ~change,
          ~path=[],
          ref([]),
        ),
      );
    | _ => None
    }
  | _ => None
  };

/* A single-parent commit that changes nothing against its parent is
   dropped (repeatedly). */
let rec drop_empty = (st: Store.t, h: Hash.t): Hash.t =>
  switch (Store.get_causal(st, h)) {
  | Some(Causal.Commit({value, parents: [p], _})) when head_value(st, p) == Some(value) =>
    drop_empty(st, p)
  | _ => h
  };
