/* Store — one content-addressed table for every level, plus the record of
 * every translation that has run.
 *
 * The store is an incremental database of translations. An object is a value
 * at some level; an edge is one application of a procedure to an input (and,
 * for `link` and `instantiate`, a context), with its output. Every edge is
 * memoised under (procedure, input hash, key), where the key is the hash of the
 * part of the context the procedure actually used. Failures are objects too:
 * a parse that does not parse has an edge to a `Failure` object, never a
 * missing edge, so "we tried and it failed" and "we never tried" stay apart. */

type level =
  | L_text
  | L_cst
  | L_stree
  | L_named
  | L_resolved /* each name: a path down from the term's directory, or open */
  | L_wired /* a tree as its containers wire it: open names filled */
  | L_linked
  | L_typed /* p31: the marked checker's output, a type for every term */
  | L_code /* p31: closure-converted code for the VM */
  | L_value
  | L_test /* p32: each test's result (a namespace of tests only) */
  | L_context;

let level_tag =
  fun
  | L_text => 1
  | L_cst => 2
  | L_named => 3
  | L_linked => 5
  | L_typed => 15
  | L_code => 16
  | L_value => 6
  | L_test => 17
  | L_context => 7
  | L_stree => 9
  | L_resolved => 13
  | L_wired => 14;

let level_name =
  fun
  | L_text => "text"
  | L_cst => "cst"
  | L_stree => "syntax tree"
  | L_named => "named ast"
  | L_resolved => "resolved"
  | L_wired => "wired"
  | L_typed => "typed"
  | L_code => "code"
  | L_linked => "linked"
  | L_value => "value"
  | L_test => "test"
  | L_context => "context";

/* A conflict in jj's form: an alternating sum, adds − removes, with one
   more add than remove. A three-way merge of sides o, t over base b is
   o + t − b. A term is `Some(h)`; `None` is an absent side (the term was
   removed on that side, or did not exist in the base). Both lists are
   sorted, so the sum is canonical and merges stay convergent. */
type conflict = {
  adds: list(option(Hash.t)),
  removes: list(option(Hash.t)),
};

/* Cancel every remove that matches an add (multiset), then sort. This is
   what keeps repeated rebases of an unresolved conflict from growing:
   (C + B − A) rebased from C onto D is D + (C + B − A) − C = D + B − A. */
let simplify = (c: conflict): conflict => {
  let rec remove_one = (x, l) =>
    switch (l) {
    | [] => None
    | [y, ...r] when y == x => Some(r)
    | [y, ...r] => Option.map(r => [y, ...r], remove_one(x, r))
    };
  let (adds, removes) =
    List.fold_left(
      ((adds, kept), r) =>
        switch (remove_one(r, adds)) {
        | Some(adds) => (adds, kept)
        | None => (adds, [r, ...kept])
        },
      (c.adds, []),
      c.removes,
    );
  {adds: List.sort(compare, adds), removes: List.sort(compare, removes)};
};

/* A conflict that has resolved: one add left, or every side made the same
   change from the same base. Some(None) means it resolved to absence. */
let resolved = (c: conflict): option(option(Hash.t)) =>
  switch (c.adds, c.removes) {
  | ([a], []) => Some(a)
  | ([a, ...rest], rs)
      when
        List.for_all((==)(a), rest)
        && (rs == [] || List.for_all((==)(List.hd(rs)), rs)) =>
    Some(a)
  | _ => None
  };

let conflict_terms = (c: conflict): list(Hash.t) =>
  List.filter_map(x => x, c.adds @ c.removes);

type obj =
  | Text(string)
  | Cst(Cst.root)
  | Stree(Stree.t)
  | Named(Named.t)
  | Resolved(Named.t) /* free names: "./path" down from the term's directory, or open as written */
  | Linked(Linked.t)
  | Typed(Linked.t, Ty.t) /* the term with its marks, and its type */
  | Code(Code.t)
  | Value(Value.t)
  | Result(Testres.t) /* p32: a test's result */
  | Context(Context.t)
  | Ns(level, Namespace.t) /* a namespace whose terms live at `level` */
  | Causal(level, Causal.t) /* a history of such namespaces */
  /* A term a merge could not decide: a hole holding every side. Authored
     at text by `Merge`; each arrow lifts it to the next level and it
     collapses to a single object at the first level where every side
     agrees (Pipeline.lift). */
  | Conflict(level, conflict)
  | Failure(level, string);

let level_of =
  fun
  | Text(_) => L_text
  | Cst(_) => L_cst
  | Stree(_) => L_stree
  | Named(_) => L_named
  | Resolved(_) => L_resolved
  | Linked(_) => L_linked
  | Typed(_) => L_typed
  | Code(_) => L_code
  | Value(_) => L_value
  | Result(_) => L_test
  | Context(_) => L_context
  | Ns(l, _)
  | Causal(l, _) => l
  | Conflict(l, _) => l
  | Failure(l, _) => l;

/* Store objects come in three sorts, orthogonal to level. */
type sort =
  | S_term
  | S_ns
  | S_causal
  | S_other;

let sort_of =
  fun
  | Ns(_) => S_ns
  | Causal(_) => S_causal
  | Context(_) => S_other
  | _ => S_term;

let hash_obj = (o: obj): Hash.t =>
  Hash.digest(p =>
    switch (o) {
    | Text(s) =>
      p(Tag(1));
      p(Text(s));
    | Cst(c) =>
      p(Tag(2));
      Cst.put(p, c);
    | Stree(c) =>
      p(Tag(9));
      Stree.put(p, c);
    | Named(n) =>
      p(Tag(3));
      Named.put(p, n);
    | Resolved(n) =>
      p(Tag(13));
      Named.put(p, n);
    | Linked(l) =>
      p(Tag(5));
      Linked.put(p, l);
    | Typed(l, ty) =>
      p(Tag(15));
      Linked.put(p, l);
      Ty.put(p, ty);
    | Code(c) =>
      p(Tag(16));
      Code.put(p, c);
    | Value(v) =>
      p(Tag(6));
      Value.put(p, v);
    | Result(r) =>
      p(Tag(17));
      Testres.put(p, r);
    | Context(c) =>
      p(Tag(7));
      Context.put(p, c);
    | Ns(l, ns) =>
      p(Tag(10));
      p(Tag(level_tag(l)));
      Namespace.put(p, ns);
    | Causal(l, c) =>
      p(Tag(11));
      p(Tag(level_tag(l)));
      Causal.put(p, c);
    | Conflict(l, {adds, removes}) =>
      p(Tag(12));
      p(Tag(level_tag(l)));
      let term =
        fun
        | None => p(Tag(0))
        | Some(h) => {
            p(Tag(1));
            p(Hashed(h));
          };
      p(Nat(List.length(adds)));
      List.iter(term, adds);
      p(Nat(List.length(removes)));
      List.iter(term, removes);
    | Failure(l, m) =>
      p(Tag(8));
      p(Tag(level_tag(l)));
      p(Text(m));
    }
  );

let show_obj =
  fun
  | Text(s) => s
  | Cst(c) => Cst.show(c)
  | Stree(c) => Stree.show(c)
  | Named(n)
  | Resolved(n) => Named.show(n)
  | Linked(l) => Linked.show(l)
  | Typed(l, ty) => Linked.show(l) ++ " : " ++ Ty.show(ty)
  | Code(c) => Code.show(c)
  | Value(v) => Value.show(v)
  | Result(r) => Testres.show(r)
  | Context(c) => Context.show(c)
  | Ns(_, ns) => Namespace.show(ns)
  | Causal(_, c) => Causal.show(c)
  | Conflict(_, {adds, removes}) => {
      let t =
        fun
        | Some(h) => Hash.short(h)
        | None => "∅";
      "conflict: "
      ++ String.concat(" ", List.map(x => "+" ++ t(x), adds) @ List.map(x => "−" ++ t(x), removes));
    }
  | Failure(_, m) => "failed: " ++ m;

/* Multi-line form, for the detail pane. The two tree levels have one. */
let show_obj_tree =
  fun
  | Cst(c) => Cst.show_tree(c)
  | Stree(c) => Stree.show_tree(c)
  | o => show_obj(o);

/* The contexts an edge was run under. `full` is everything the canvas
   declared, as resolved (provenance). `direct` is the entries that filled the
   input's own free names. `reduced` is the transitive closure: `direct` plus
   whatever the open dependencies it linked to needed in turn. `reduced` is the
   memo key. */
type ctx_info = {
  full: Hash.t,
  direct: Hash.t,
  reduced: Hash.t,
};

type edge = {
  proc: string,
  input: Hash.t,
  ctx: option(ctx_info),
  output: Hash.t,
};

/* gnome-dig: a store backed by a cache that outlives the run (the command
   line's cache.db): objects it does not hold in memory, and memoised arrows,
   asked for when missed here. Only ever a cache: what it answers is what was
   computed before, from the same input, by the same build. */
type backing = {
  b_obj: Hash.t => option(obj),
  b_memo: ((string, Hash.t, string)) => option(Hash.t),
};

type t = {
  mutable backing: option(backing),
  /* gnome-dig: memo entries that came from the backing (not to be written back) */
  from_backing: Hashtbl.t((string, Hash.t, string), unit),
  objects: Hashtbl.t(Hash.t, obj),
  memo: Hashtbl.t((string, Hash.t, string), Hash.t),
  edge_set: Hashtbl.t(edge, unit),
  mutable edges: list(edge), /* newest first */
  free_cache: Hashtbl.t(Hash.t, list(string)),
  mutable hits: int,
  mutable misses: int,
  /* lookups of an object this store does not hold. A translation that
     looked for something absent is not memoised (see Pipeline.run): its
     result depends on what has been fetched, not only on its input. */
  mutable missing: int,
  /* hashes looked up and not found; when one of them arrives, the
     generation moves on, and results that depended on absence lapse */
  missed: Hashtbl.t(Hash.t, unit),
  mutable generation: int,
  /* results that saw an absent object, valid for one generation */
  memo_partial: Hashtbl.t((string, Hash.t, string), (Hash.t, int)),
};

let create = (): t => {
  backing: None,
  from_backing: Hashtbl.create(16),
  objects: Hashtbl.create(256),
  memo: Hashtbl.create(256),
  edge_set: Hashtbl.create(256),
  edges: [],
  free_cache: Hashtbl.create(64),
  hits: 0,
  misses: 0,
  missing: 0,
  missed: Hashtbl.create(64),
  generation: 0,
  memo_partial: Hashtbl.create(64),
};

let arrived = (st: t, h: Hash.t) =>
  if (Hashtbl.mem(st.missed, h)) {
    Hashtbl.remove(st.missed, h);
    st.generation = st.generation + 1;
  };

let put = (st: t, o: obj): Hash.t => {
  let h = hash_obj(o);
  if (!Hashtbl.mem(st.objects, h)) {
    Hashtbl.replace(st.objects, h, o);
    arrived(st, h);
  };
  h;
};

let get = (st: t, h: Hash.t): option(obj) =>
  switch (Hashtbl.find_opt(st.objects, h)) {
  | Some(o) => Some(o)
  | None =>
    switch (Option.bind(st.backing, b => b.b_obj(h))) {
    | Some(o) =>
      Hashtbl.replace(st.objects, h, o);
      arrived(st, h);
      Some(o);
    | None =>
      st.missing = st.missing + 1;
      Hashtbl.replace(st.missed, h, ());
      None;
    }
  };

let mem = (st: t, h: Hash.t): bool => Hashtbl.mem(st.objects, h);

/* What a party authors, and so what is exchanged between parties: text
   terms, conflicts, and text-level namespaces and causals. Everything else is
   derived, and each party derives it for itself. */
let is_text_level =
  fun
  | Text(_)
  | Conflict(L_text, _)
  | Ns(L_text, _)
  | Causal(L_text, _) => true
  | _ => false;

/* Insert an object received from elsewhere, under the hash it was asked for.
   Refused if the object does not hash to it. */
let insert_verified = (st: t, h: Hash.t, o: obj): bool =>
  if (Hash.equal(hash_obj(o), h)) {
    Hashtbl.replace(st.objects, h, o);
    arrived(st, h);
    true;
  } else {
    false;
  };

let is_failure = (st: t, h: Hash.t): bool =>
  switch (get(st, h)) {
  | Some(Failure(_)) => true
  | _ => false
  };

/* p31: a value that was not determined — a failure, or a value that reached
   a hole or a mark (indeterminate, possibly only in part) */
let undetermined = (st: t, h: Hash.t): option(string) =>
  switch (get(st, h)) {
  | Some(Failure(_, m)) => Some(m)
  | Some(Value(v)) => Value.indet(v)
  | _ => None
  };

let record = (st: t, e: edge): unit =>
  if (!Hashtbl.mem(st.edge_set, e)) {
    Hashtbl.replace(st.edge_set, e, ());
    st.edges = [e, ...st.edges];
  };

/* Provenance, both directions. Linear scans: the store is small. */
let edges_into = (st: t, h: Hash.t): list(edge) =>
  List.filter(e => Hash.equal(e.output, h), st.edges);

let edges_from = (st: t, h: Hash.t): list(edge) =>
  List.filter(e => Hash.equal(e.input, h), st.edges);

/* Transitive free names of a linked term: its own `Free` leaves plus those of
   everything it refs. Terminates because refs are content hashes, so the ref
   graph is acyclic. Cached as an aspect of the linked hash. */
let rec free_closure = (st: t, h: Hash.t): list(string) =>
  switch (Hashtbl.find_opt(st.free_cache, h)) {
  | Some(fs) => fs
  | None =>
    let before = st.missing;
    let fs =
      switch (get(st, h)) {
      | Some(Linked(l)) =>
        List.fold_left(
          (acc, r) =>
            List.fold_left(
              (acc, x) => Linked.add_unique(x, acc),
              acc,
              free_closure(st, r),
            ),
          List.rev(Linked.local_free(l)),
          Linked.refs(l),
        )
        |> List.rev
      | _ => []
      };
    if (st.missing == before) {
      Hashtbl.replace(st.free_cache, h, fs);
    };
    fs;
  };

/* Structural out-edges: what an object holds by hash. A causal holds its
   value and its parent; a namespace holds its entries; a linked term holds
   its refs. (Translation edges are separate: see `edges`.) */
let children = (st: t, h: Hash.t): list((string, Hash.t)) =>
  switch (get(st, h)) {
  | Some(Causal(_, Causal.Commit({value, parents, _}))) => [
      ("value", value),
      ...List.map(p => ("parent", p), parents),
    ]
  | Some(Conflict(_, c)) => List.map(h => ("side", h), conflict_terms(c))
  | Some(Ns(_, ns)) =>
    List.map(
      ((n, e)) =>
        switch (e) {
        | Namespace.Term(x) => (n, x)
        | Namespace.Child(x) => (n ++ "/", x)
        | Namespace.Graft(x) => (n ++ "/⇢", x)
        },
      ns.entries,
    )
  | Some(Linked(l))
  | Some(Typed(l, _)) => List.map(r => ("ref", r), Linked.refs(l))
  | Some(Code(c)) => List.map(r => ("global", r), Code.globals(c))
  | _ => []
  };

let get_ns = (st, h): option(Namespace.t) =>
  switch (get(st, h)) {
  | Some(Ns(_, ns)) => Some(ns)
  | _ => None
  };

let get_causal = (st, h): option(Causal.t) =>
  switch (get(st, h)) {
  | Some(Causal(_, c)) => Some(c)
  | _ => None
  };

let is_conflict = (st: t, h: Hash.t): bool =>
  switch (get(st, h)) {
  | Some(Conflict(_)) => true
  | _ => false
  };

/* The change a commit belongs to, read off the commit. */
let change_of = (st: t, h: Hash.t): option(string) =>
  switch (get(st, h)) {
  | Some(Causal(_, Causal.Commit({change, _}))) when change != "" => Some(change)
  | _ => None
  };
