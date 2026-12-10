/* Working trees — editing-layer state. Not hashed, not in the store.
 *
 * A working tree is a draft (names to source text, nested in directories)
 * plus a head in the store. Its *shape* says what committing builds:
 *
 *   Plain   head = #Tree                         a snapshot; no history
 *   Rooted  head = #Causal(Tree)                 history at the root only (git)
 *   Nested  head = #Causal(Hist), and every      every level has its own
 *           directory is a #Causal(Hist) too     history (Unison)
 *
 * All three are built from the same two types, `Namespace` and `Causal`;
 * they differ only in what a child slot holds and whether the root is
 * wrapped. */

type item =
  | Text(string)
  | Dir(draft)
and draft = list((string, item));

type shape =
  | Plain
  | Rooted
  | Nested;

let shape_name =
  fun
  | Plain => "plain"
  | Rooted => "rooted"
  | Nested => "nested";

let shape_of_string =
  fun
  | "rooted" => Some(Rooted)
  | "nested" => Some(Nested)
  | "plain" => Some(Plain)
  | _ => None;

type t = {
  id: string,
  name: string,
  shape,
  draft,
  head: Hash.t,
};

let sort_draft = (d: draft): draft => {
  let rec go = d =>
    List.sort(((a, _), (b, _)) => String.compare(a, b), d)
    |> List.map(((n, i)) =>
         (
           n,
           switch (i) {
           | Text(_) => i
           | Dir(d) => Dir(go(d))
           },
         )
       );
  go(d);
};

let init_head = (st: Store.t, shape): Hash.t =>
  switch (shape) {
  | Plain =>
    Store.put(st, Store.Ns(Store.L_text, Namespace.empty(Namespace.ChildTree)))
  | Rooted
  | Nested => Store.put(st, Store.Causal(Store.L_text, Causal.Init))
  };

let create = (st, ~id, ~name, shape) => {
  id,
  name,
  shape,
  draft: [],
  head: init_head(st, shape),
};

/* ---- building ---------------------------------------------------------- */

let rec build_tree = (st: Store.t, d: draft): Hash.t =>
  Store.put(
    st,
    Store.Ns(
      Store.L_text,
      Namespace.make(
        Namespace.ChildTree,
        List.map(
          ((n, i)) =>
            (
              n,
              switch (i) {
              | Text(s) => Namespace.Term(Pipeline.text(st, s))
              | Dir(d) => Namespace.Child(build_tree(st, d))
              },
            ),
          d,
        ),
      ),
    ),
  );

let head_value = (st, c: Hash.t): option(Hash.t) =>
  switch (Store.get_causal(st, c)) {
  | Some(Causal.Commit({value, _})) => Some(value)
  | _ => None
  };

/* Build a nested history: each directory is committed against its own
   previous causal, and reuses it unchanged when its namespace is unchanged,
   so only the levels on a changed path cons a commit. */
let rec build_hist = (st: Store.t, d: draft, prev: Hash.t, msg): Hash.t => {
  let prev_ns = Option.bind(head_value(st, prev), Store.get_ns(st));
  let entries =
    List.map(
      ((n, i)) =>
        (
          n,
          switch (i) {
          | Text(s) => Namespace.Term(Pipeline.text(st, s))
          | Dir(d) =>
            let prev_child =
              switch (Option.bind(prev_ns, ns => Namespace.find(ns, n))) {
              | Some(Namespace.Child(c)) => c
              | _ => Store.put(st, Store.Causal(Store.L_text, Causal.Init))
              };
            Namespace.Child(build_hist(st, d, prev_child, msg));
          },
        ),
      d,
    );
  let ns =
    Store.put(
      st,
      Store.Ns(Store.L_text, Namespace.make(Namespace.ChildCausal, entries)),
    );
  if (head_value(st, prev) == Some(ns)) {
    prev;
  } else {
    Store.put(
      st,
      Store.Causal(Store.L_text, Causal.Commit({value: ns, msg, parent: prev})),
    );
  };
};

/* Commit the draft. Returns the tree with its new head; the head is
   unchanged when nothing changed. */
let commit = (st: Store.t, wt: t, msg: string): t =>
  switch (wt.shape) {
  | Plain => {...wt, head: build_tree(st, wt.draft)}
  | Rooted =>
    let tree = build_tree(st, wt.draft);
    if (head_value(st, wt.head) == Some(tree)) {
      wt;
    } else {
      {
        ...wt,
        head:
          Store.put(
            st,
            Store.Causal(
              Store.L_text,
              Causal.Commit({value: tree, msg, parent: wt.head}),
            ),
          ),
      };
    };
  | Nested => {...wt, head: build_hist(st, wt.draft, wt.head, msg)}
  };

/* ---- reading back ------------------------------------------------------ */

/* The draft a text namespace or causal (at its head) stands for. */
let rec draft_of = (st: Store.t, h: Hash.t): draft =>
  switch (Translate.view(st, h)) {
  | None => []
  | Some(ns) =>
    List.map(
      ((n, e)) =>
        (
          n,
          switch (e) {
          | Namespace.Term(t) =>
            Text(
              switch (Store.get(st, t)) {
              | Some(Store.Text(s)) => s
              | _ => ""
              },
            )
          | Namespace.Child(c) => Dir(draft_of(st, c))
          },
        ),
      ns.entries,
    )
  };

let checkout = (st, wt: t, h: Hash.t): t => {...wt, draft: draft_of(st, h)};

let dirty = (st, wt: t): bool =>
  sort_draft(draft_of(st, wt.head)) != sort_draft(wt.draft);

/* ---- editing the draft by path ---------------------------------------- */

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
    List.map(
      ((k, i)) =>
        switch (i) {
        | Dir(sub) when k == n => (k, Dir(update_at(sub, rest, f)))
        | _ => (k, i)
        },
      d,
    )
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
        | Dir(sub) when k == n => (k, Dir(rename_at(sub, rest, new_name)))
        | _ => (k, i)
        },
      d,
    )
  };
