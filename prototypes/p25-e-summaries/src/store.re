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
  | L_esummary
  | L_structure
  | L_varmap
  | L_linked
  | L_value
  | L_context;

let level_tag =
  fun
  | L_text => 1
  | L_cst => 2
  | L_named => 3
  | L_esummary => 4
  | L_structure => 10
  | L_varmap => 11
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
  | L_esummary => "e-summary"
  | L_structure => "structure"
  | L_varmap => "varmap"
  | L_linked => "linked"
  | L_value => "value"
  | L_context => "context";

type obj =
  | Text(string)
  | Cst(Cst.root)
  | Stree(Stree.t)
  | Named(Named.t)
  | Esummary(Esummary.t)
  | Structure(Structure.t)
  | Vars(Varmap.t(string))
  | Linked(Linked.t)
  | Value(Term.t)
  | Context(Context.t)
  | Failure(level, string);

let level_of =
  fun
  | Text(_) => L_text
  | Cst(_) => L_cst
  | Stree(_) => L_stree
  | Named(_) => L_named
  | Esummary(_) => L_esummary
  | Structure(_) => L_structure
  | Vars(_) => L_varmap
  | Linked(_) => L_linked
  | Value(_) => L_value
  | Context(_) => L_context
  | Failure(l, _) => l;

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
    | Esummary(e) =>
      p(Tag(4));
      Esummary.put(p, e);
    | Structure(s) =>
      p(Tag(10));
      Structure.put(p, s);
    | Vars(m) =>
      p(Tag(11));
      Varmap.put(p, x => p(Text(x)), m);
    | Linked(l) =>
      p(Tag(5));
      Linked.put(p, l);
    | Value(v) =>
      p(Tag(6));
      Term.put(p, v);
    | Context(c) =>
      p(Tag(7));
      Context.put(p, c);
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
  | Esummary(e) => Esummary.show(e)
  | Structure(s) => Structure.show(s)
  | Vars(m) => Varmap.show(x => x, m)
  | Linked(l) => Linked.show(l)
  | Value(v) => Term.show(v)
  | Context(c) => Context.show(c)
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

/* Transitive free names of a linked e-summary: its own `Free` keys plus those
   of everything it refs. Terminates because refs are content hashes, so the ref
   graph is acyclic. Cached as an aspect of the linked hash. */
let rec free_closure = (st: t, h: Hash.t): list(string) =>
  switch (Hashtbl.find_opt(st.free_cache, h)) {
  | Some(fs) => fs
  | None =>
    let fs =
      switch (get(st, h)) {
      | Some(Linked(l)) => close(st, Linked.local_free(l), Linked.refs(l))
      | Some(Value(v)) => close(st, Term.local_free(v), Term.refs(v))
      | _ => []
      };
    Hashtbl.replace(st.free_cache, h, fs);
    fs;
  }
and close = (st, local, refs) =>
  List.fold_left(
    (acc, r) =>
      List.fold_left(
        (acc, x) => Term.add_unique(x, acc),
        acc,
        free_closure(st, r),
      ),
    List.rev(local),
    refs,
  )
  |> List.rev;
