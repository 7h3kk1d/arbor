/* Content-addressed definition store. Maps Hash.t -> Definition.t, plus a
   Type_of cache (term hash -> its type hash) computed at ingest. Primitive
   types Int/Bool are registered at creation so their hashes are stable handles.

   The substrate places NO opacity restriction on Seal authoring: `ingest_term`
   accepts any well-typed term, including a hand-written Seal whose impl matches
   its external type under its declared opens. Opacity is the editing layer's job
   (see Editing_context) — the design/12 trilemma resolution. */

type t = {
  defs: Hashtbl.t(Hash.t, Definition.t),
  tyof: Hashtbl.t(Hash.t, Hash.t),
  int_h: Hash.t,
  bool_h: Hash.t,
  str_h: Hash.t,
  /* A per-store serial number. Content addressing means the SAME definition has
     the same hash in every store, so anything caching derived data keyed by hash
     must also distinguish which store it came from — otherwise a cache populated
     against one store answers for another, and its referenced hashes are absent
     there. (Found by the test suite, which builds a fresh store per test.) */
  id: int,
};

let next_id = ref(0);

let register_type = (defs, tn: Tnode.t): Hash.t => {
  let d = Definition.Type(tn);
  let h = Definition.hash(d);
  if (!Hashtbl.mem(defs, h)) {
    Hashtbl.replace(defs, h, d);
  };
  h;
};

let create = (): t => {
  let defs = Hashtbl.create(256);
  let tyof = Hashtbl.create(256);
  let int_h = register_type(defs, Tnode.Int);
  let bool_h = register_type(defs, Tnode.Bool);
  let str_h = register_type(defs, Tnode.Str);
  incr(next_id);
  {defs, tyof, int_h, bool_h, str_h, id: next_id^};
};

let id = (st: t): int => st.id;

let ingest_type = (st: t, tn: Tnode.t): Hash.t => register_type(st.defs, tn);

let find = (st: t, h: Hash.t): option(Definition.t) => Hashtbl.find_opt(st.defs, h);

/* Labels are minted (each fresh), so this rarely dedups — but the ingest shape
   matches terms/types: hash the Label definition, store it, return its hash. */
let ingest_label = (st: t, l: Label.t): Hash.t => {
  let d = Definition.Label(l);
  let h = Definition.hash(d);
  if (!Hashtbl.mem(st.defs, h)) {
    Hashtbl.replace(st.defs, h, d);
  };
  h;
};

/* p19: a parameterized type synonym. Content-addressed like everything else, so
   two identical abbreviations ARE one definition and the namespace can hold
   several names for it. Nothing is type-checked here: a synonym's body was
   already checked when it was resolved (it is an ordinary type), and a synonym
   itself has no type. */
let ingest_synonym = (st: t, s: Syn.t): Hash.t => {
  let d = Definition.Synonym(s);
  let h = Definition.hash(d);
  if (!Hashtbl.mem(st.defs, h)) {
    Hashtbl.replace(st.defs, h, d);
  };
  h;
};

let find_synonym = (st: t, h: Hash.t): option(Syn.t) =>
  switch (Hashtbl.find_opt(st.defs, h)) {
  | Some(Definition.Synonym(s)) => Some(s)
  | _ => None
  };

let type_of = (st: t, h: Hash.t): option(Hash.t) => Hashtbl.find_opt(st.tyof, h);

let int_type = (st: t): Hash.t => st.int_h;
let bool_type = (st: t): Hash.t => st.bool_h;
let str_type = (st: t): Hash.t => st.str_h;

let build_env = (st: t): Typecheck.env => {
  Typecheck.resolve: h =>
    switch (Hashtbl.find_opt(st.defs, h)) {
    | Some(Definition.Type(tn)) => tn
    | Some(Definition.Term(_)) =>
      raise(Typecheck.Type_error("expected a type, got a term: " ++ Hash.short(h)))
    | Some(Definition.Label(_)) =>
      raise(Typecheck.Type_error("expected a type, got a label: " ++ Hash.short(h)))
    | Some(Definition.Synonym(_)) =>
      /* a synonym is an abbreviation, not a type: it can only appear applied, and
         the resolver expands it before anything reaches the checker */
      raise(
        Typecheck.Type_error(
          "expected a type, got a type synonym: " ++ Hash.short(h),
        ),
      )
    | None => raise(Typecheck.Type_error("unknown type: " ++ Hash.short(h)))
    },
  mk_type: tn => register_type(st.defs, tn),
  type_of_ref: h =>
    switch (Hashtbl.find_opt(st.tyof, h)) {
    | Some(t) => t
    | None => raise(Typecheck.Type_error("no Type_of for reference: " ++ Hash.short(h)))
    },
  int_h: st.int_h,
  bool_h: st.bool_h,
  str_h: st.str_h,
};

/* `opens` lets a definition type-check with some abstract types transparent.
   The default ([]) is the opaque view used everywhere except a seal's own impl,
   which is internal to the seal and may legitimately unseal what the seal opens
   (this is what makes "internal" definitions — e.g. tests that observe the
   representation — expressible). */
let ingest_term = (st: t, ~opens=[], node: Node.t): result(Hash.t, string) => {
  let env = build_env(st);
  switch (Typecheck.synth_top(env, opens, node)) {
  | Error(m) => Error(m)
  | Ok(ty_h) =>
    let d = Definition.Term(node);
    let h = Definition.hash(d);
    if (!Hashtbl.mem(st.defs, h)) {
      Hashtbl.replace(st.defs, h, d);
    };
    Hashtbl.replace(st.tyof, h, ty_h);
    Ok(h);
  };
};

/* p20: the definitions a stored term REFERENCES, deduplicated, in no particular
   order. A static, structural fact — every `Ref` in the term's own bytes — which is
   what lets an interface name the splices in a document: `Reify` emits data only
   (literals, records, injections, conses), so **every reference in a reified model is
   a splice**. Nothing else in the model could be one.

   Derived by scanning rather than stored, like `unsealers` above. */
let references = (st: t, h: Hash.t): list(Hash.t) => {
  let seen = ref([]);
  let add = r =>
    if (!List.exists(Hash.equal(r), seen^)) {
      seen := [r, ...seen^];
    };
  let rec go = (node: Node.t): unit =>
    switch (node) {
    | Node.Ref(r) => add(r)
    | Node.Var(_)
    | Node.Lit(_)
    | Node.BoolLit(_)
    | Node.StrLit(_)
    | Node.Nil(_) => ()
    | Node.Lam(_, b)
    | Node.Fst(b)
    | Node.Snd(b)
    | Node.TyLam(b)
    | Node.TyApp(b, _)
    | Node.Unfold_mu(b)
    | Node.Fold_mu(_, b)
    | Node.Fix(_, b)
    | Node.Inject(_, _, b)
    | Node.Project_field(b, _)
    | Node.Ascribe({impl: b, _})
    | Node.Open({pkg: b, _}) => go(b)
    | Node.App(a, b)
    | Node.Let(a, b)
    | Node.Pair(a, b)
    | Node.Cons(a, b)
    | Node.Open_local({scrut: a, body: b, _}) =>
      go(a);
      go(b);
    | Node.If(a, b, c)
    | Node.Fold(a, b, c) =>
      go(a);
      go(b);
      go(c);
    | Node.Prim(_, args) => List.iter(go, args)
    | Node.Case(sc, arms) =>
      go(sc);
      List.iter(((_, b)) => go(b), arms);
    | Node.Record_lit(fs) => List.iter(((_, v)) => go(v), fs)
    | Node.Struct(members) =>
      List.iter(
        ((_, m)) =>
          switch (m) {
          | Node.Mtype(_) => ()
          | Node.Mval(e) => go(e)
          },
        members,
      )
    /* a seal names its impl in its own bytes; that is a sealing relationship rather
       than a reference, and `unsealers` is the query for it */
    | Node.Seal(_) => ()
    };
  switch (find(st, h)) {
  | Some(Definition.Term(node)) =>
    go(node);
    seen^;
  | _ => []
  };
};

/* The definitions that UNSEAL an abstract type (open it): derived, not stored —
   every Seal whose `opens` includes it. This is deliberately broader than "the
   type's operations": it equally catches any internal definition authored
   against the representation (e.g. an internal test). The substrate draws no
   distinction among them — they are all just Seals over the same opened type. */
let unsealers = (st: t, opaque_h: Hash.t): list(Hash.t) =>
  Hashtbl.fold(
    (h, d, acc) =>
      switch (d) {
      | Definition.Term(Node.Seal({opens, _})) when List.mem(opaque_h, opens) => [
          h,
          ...acc,
        ]
      | _ => acc
      },
    st.defs,
    [],
  );

/* Every stored definition. The browser uses this to surface definitions that
   have no namespace name — intermediate types, superseded terms, anything
   reachable only by hash. Unordered (a Hashtbl fold); callers sort. */
let entries = (st: t): list((Hash.t, Definition.t)) =>
  Hashtbl.fold((h, d, acc) => [(h, d), ...acc], st.defs, []);
