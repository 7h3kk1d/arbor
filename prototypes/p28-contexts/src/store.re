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
  | L_erased
  | L_linked
  | L_value
  | L_context;

let level_tag =
  fun
  | L_text => 1
  | L_cst => 2
  | L_named => 3
  | L_erased => 4
  | L_linked => 5
  | L_value => 6
  | L_context => 7
  | L_stree => 9;

let level_name =
  fun
  | L_text => "text"
  | L_cst => "cst"
  | L_stree => "syntax tree"
  | L_named => "named ast"
  | L_erased => "erased ast"
  | L_linked => "linked"
  | L_value => "value"
  | L_context => "context";

type obj =
  | Text(string)
  | Cst(Cst.root)
  | Stree(Stree.t)
  | Named(Named.t)
  | Erased(Erased.t)
  | Linked(Linked.t)
  | Value(Linked.t)
  | Context(Context.t)
  | Ns(level, Namespace.t) /* a namespace whose terms live at `level` */
  | Causal(level, Causal.t) /* a history of such namespaces */
  | Failure(level, string);

let level_of =
  fun
  | Text(_) => L_text
  | Cst(_) => L_cst
  | Stree(_) => L_stree
  | Named(_) => L_named
  | Erased(_) => L_erased
  | Linked(_) => L_linked
  | Value(_) => L_value
  | Context(_) => L_context
  | Ns(l, _)
  | Causal(l, _) => l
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
    | Erased(e) =>
      p(Tag(4));
      Erased.put(p, e);
    | Linked(l) =>
      p(Tag(5));
      Linked.put(p, l);
    | Value(v) =>
      p(Tag(6));
      Linked.put(p, v);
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
  | Named(n) => Named.show(n)
  | Erased(e) => Erased.show(e)
  | Linked(l) => Linked.show(l)
  | Value(v) => Linked.show(v)
  | Context(c) => Context.show(c)
  | Ns(_, ns) => Namespace.show(ns)
  | Causal(_, c) => Causal.show(c)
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

type t = {
  objects: Hashtbl.t(Hash.t, obj),
  memo: Hashtbl.t((string, Hash.t, string), Hash.t),
  edge_set: Hashtbl.t(edge, unit),
  mutable edges: list(edge), /* newest first */
  free_cache: Hashtbl.t(Hash.t, list(string)),
  mutable hits: int,
  mutable misses: int,
};

let create = (): t => {
  objects: Hashtbl.create(256),
  memo: Hashtbl.create(256),
  edge_set: Hashtbl.create(256),
  edges: [],
  free_cache: Hashtbl.create(64),
  hits: 0,
  misses: 0,
};

let put = (st: t, o: obj): Hash.t => {
  let h = hash_obj(o);
  if (!Hashtbl.mem(st.objects, h)) {
    Hashtbl.replace(st.objects, h, o);
  };
  h;
};

let get = (st: t, h: Hash.t): option(obj) => Hashtbl.find_opt(st.objects, h);

let is_failure = (st: t, h: Hash.t): bool =>
  switch (get(st, h)) {
  | Some(Failure(_)) => true
  | _ => false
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
    let fs =
      switch (get(st, h)) {
      | Some(Linked(l))
      | Some(Value(l)) =>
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
    Hashtbl.replace(st.free_cache, h, fs);
    fs;
  };

/* Structural out-edges: what an object holds by hash. A causal holds its
   value and its parent; a namespace holds its entries; a linked term holds
   its refs. (Translation edges are separate: see `edges`.) */
let children = (st: t, h: Hash.t): list((string, Hash.t)) =>
  switch (get(st, h)) {
  | Some(Causal(_, Causal.Commit({value, parent, _}))) => [
      ("value", value),
      ("parent", parent),
    ]
  | Some(Ns(_, ns)) =>
    List.map(
      ((n, e)) =>
        switch (e) {
        | Namespace.Term(x) => (n, x)
        | Namespace.Child(x) => (n ++ "/", x)
        },
      ns.entries,
    )
  | Some(Linked(l))
  | Some(Value(l)) => List.map(r => ("ref", r), Linked.refs(l))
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
