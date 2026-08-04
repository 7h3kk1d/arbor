/* p17 substrate tests: primitive layer (Hash, Mint) + the design/12 Counter
   worked example built through the editing context. */

open P19_substrate;

/* ---- primitives ---- */

let test_hash_determinism = () => {
  let h1 = Hash.digest_string("hello");
  let h2 = Hash.digest_string("hello");
  let h3 = Hash.digest_string("world");
  Alcotest.(check(bool))("same bytes hash equal", true, Hash.equal(h1, h2));
  Alcotest.(check(bool))("different bytes differ", false, Hash.equal(h1, h3));
};

let test_mint_distinct = () => {
  let src = Mint.make_source();
  let m1 = Mint.fresh(src);
  let m2 = Mint.fresh(src);
  Alcotest.(check(bool))("fresh mints differ", false, Mint.equal(m1, m2));
};

let test_mint_reproducible = () => {
  let a = Mint.make_source();
  let b = Mint.make_source();
  let a0 = Mint.fresh(a);
  let _ = Mint.fresh(a);
  let b0 = Mint.fresh(b);
  Alcotest.(check(bool))("first draw matches across sources", true, Mint.equal(a0, b0));
};

/* ---- helpers ---- */

let unwrap = r =>
  switch (r) {
  | Ok(v) => v
  | Error(m) => Alcotest.fail("unexpected error: " ++ m)
  };

let unwrap_opt = o =>
  switch (o) {
  | Some(v) => v
  | None => Alcotest.fail("unexpected None")
  };

let is_error = r =>
  switch (r) {
  | Error(_) => true
  | Ok(_) => false
  };

let is_sealed = (k: Editing_context.kind) =>
  switch (k) {
  | `Sealed => true
  | `Normal => false
  };

let tyof_in = (st, h) =>
  switch (Store.type_of(st, h)) {
  | Some(t) => t
  | None => Alcotest.fail("no Type_of")
  };

/* Deleting a name is a namespace-only edit: the binding goes away (resolve and
   the reverse index both forget it), other names for the same hash survive, and
   the definition itself stays in the store. */
let test_unbind = () => {
  let st = Store.create();
  let ns = Namespace.create();
  let h = unwrap(Store.ingest_term(st, Node.Lit(42)));
  Namespace.rebind(ns, ~name="answer", h);
  Namespace.rebind(ns, ~name="meaning", h);
  Namespace.unbind(ns, ~name="answer");
  Alcotest.(check(bool))("unbound name no longer resolves", true, Namespace.resolve(ns, "answer") == None);
  Alcotest.(check(bool))(
    "the other name survives",
    true,
    Namespace.resolve(ns, "meaning") == Some(h),
  );
  Alcotest.(check(bool))(
    "reverse index forgets only the deleted name",
    true,
    Namespace.names_of(ns, h) == ["meaning"],
  );
  Alcotest.(check(bool))(
    "the definition stays in the store",
    true,
    Store.find(st, h) != None,
  );
  /* unbinding an unknown name is a no-op */
  Namespace.unbind(ns, ~name="nope");
  Alcotest.(check(bool))("no-op on unbound", true, Namespace.resolve(ns, "meaning") == Some(h));
};

/* ---- the Counter worked example ---- */

let test_counter = () => {
  let st = Store.create();
  let int_h = Store.int_type(st);
  let bool_h = Store.bool_type(st);

  /* distinctness + witness-in-hash on the opaque type */
  let ms = Mint.make_source();
  let m1 = Mint.fresh(ms);
  let m2 = Mint.fresh(ms);
  let counter_t = Store.ingest_type(st, Tnode.Opaque({mint: m1, witness: int_h}));
  let counter_t' = Store.ingest_type(st, Tnode.Opaque({mint: m1, witness: int_h}));
  let celsius_t = Store.ingest_type(st, Tnode.Opaque({mint: m2, witness: int_h}));
  Alcotest.(check(bool))(
    "same mint+witness -> same hash",
    true,
    Hash.equal(counter_t, counter_t'),
  );
  Alcotest.(check(bool))(
    "Counter != Celsius over same witness (mint distinctness)",
    false,
    Hash.equal(counter_t, celsius_t),
  );
  let pair_h = Store.ingest_type(st, Tnode.Product(int_h, int_h));
  let counter_pair = Store.ingest_type(st, Tnode.Opaque({mint: m1, witness: pair_h}));
  Alcotest.(check(bool))(
    "witness in hash: representation change moves the type",
    false,
    Hash.equal(counter_t, counter_pair),
  );

  /* opening context: author the ops implicitly opened */
  let ctx = Editing_context.make();
  Editing_context.open_type(ctx, counter_t);
  let arrow_tt = Store.ingest_type(st, Tnode.Arrow(counter_t, counter_t));
  let arrow_tint = Store.ingest_type(st, Tnode.Arrow(counter_t, int_h));

  let commit = (term, ann) => Editing_context.commit(st, ctx, ~term, ~ann);
  let tyof = h =>
    switch (Store.type_of(st, h)) {
    | Some(t) => t
    | None => Alcotest.fail("no Type_of")
    };

  /* empty = 0 : t */
  let (empty_h, empty_k) = unwrap(commit(Node.Lit(0), counter_t));
  /* incr = \x:t. x + 1 : t -> t */
  let incr_body = Node.Prim(Node.Add, [Node.Var(0), Node.Lit(1)]);
  let (incr_h, incr_k) = unwrap(commit(Node.Lam(counter_t, incr_body), arrow_tt));
  /* get = \x:t. x : t -> Int */
  let (get_h, get_k) = unwrap(commit(Node.Lam(counter_t, Node.Var(0)), arrow_tint));
  /* decr = \x:t. x - 1 : t -> t */
  let decr_body = Node.Prim(Node.Sub, [Node.Var(0), Node.Lit(1)]);
  let (decr_h, _) = unwrap(commit(Node.Lam(counter_t, decr_body), arrow_tt));

  Alcotest.(check(bool))("empty sealed", true, is_sealed(empty_k));
  Alcotest.(check(bool))("incr sealed", true, is_sealed(incr_k));
  Alcotest.(check(bool))("get sealed", true, is_sealed(get_k));
  Alcotest.(check(bool))("empty : t", true, Hash.equal(tyof(empty_h), counter_t));
  Alcotest.(check(bool))("incr : t -> t", true, Hash.equal(tyof(incr_h), arrow_tt));
  Alcotest.(check(bool))("get : t -> Int", true, Hash.equal(tyof(get_h), arrow_tint));

  /* raw-body sharing: incr's normalized impl == \x:Int. x+1 (Math.inc) */
  let math_inc =
    Node.Lam(int_h, Node.Prim(Node.Add, [Node.Var(0), Node.Lit(1)]));
  let math_inc_h = unwrap(Store.ingest_term(st, math_inc));
  let incr_impl_h =
    switch (Store.find(st, incr_h)) {
    | Some(Definition.Term(Node.Seal({impl, _}))) => impl
    | _ => Alcotest.fail("incr is not a seal")
    };
  Alcotest.(check(bool))(
    "sealed incr's raw body is shared with Math.inc",
    true,
    Hash.equal(incr_impl_h, math_inc_h),
  );

  /* consumer in the DEFAULT context: bump2 = \c:t. incr (incr c) -> ordinary term */
  let ctx0 = Editing_context.make();
  let bump2_term =
    Node.Lam(
      counter_t,
      Node.App(Node.Ref(incr_h), Node.App(Node.Ref(incr_h), Node.Var(0))),
    );
  let (bump2_h, bump2_k) =
    unwrap(Editing_context.commit(st, ctx0, ~term=bump2_term, ~ann=arrow_tt));
  Alcotest.(check(bool))("bump2 is a normal term, not sealed", false, is_sealed(bump2_k));
  Alcotest.(check(bool))("bump2 : t -> t", true, Hash.equal(tyof(bump2_h), arrow_tt));

  /* opacity: a default-context consumer cannot touch the representation */
  let bad =
    Editing_context.commit(
      st,
      ctx0,
      ~term=Node.Lam(counter_t, Node.Prim(Node.Add, [Node.Var(0), Node.Lit(1)])),
      ~ann=arrow_tt,
    );
  Alcotest.(check(bool))("consumer cannot open the abstract type", true, is_error(bad));

  /* a hand-written bogus seal (impl Int->Int as t->Bool) is rejected at ingest */
  let arrow_tbool = Store.ingest_type(st, Tnode.Arrow(counter_t, bool_h));
  let bogus =
    Store.ingest_term(
      st,
      Node.Seal({opens: [counter_t], ty: arrow_tbool, impl: incr_impl_h}),
    );
  Alcotest.(check(bool))("bogus seal rejected at ingest", true, is_error(bogus));

  /* unsealing set is derived: empty, incr, get, decr (not bump2/Math.inc) */
  let iset = Store.unsealers(st, counter_t);
  Alcotest.(check(int))("4 definitions unseal the type", 4, List.length(iset));

  /* criterion 4: editing decr leaves bump2 byte-identical */
  let decr2_body = Node.Prim(Node.Sub, [Node.Var(0), Node.Lit(2)]);
  let (decr2_h, _) = unwrap(commit(Node.Lam(counter_t, decr2_body), arrow_tt));
  Alcotest.(check(bool))("decr edit changes decr's hash", false, Hash.equal(decr_h, decr2_h));
  let bump2_again = Definition.hash(Definition.Term(bump2_term));
  Alcotest.(check(bool))(
    "bump2 byte-identical across the decr edit",
    true,
    Hash.equal(bump2_h, bump2_again),
  );

  /* evaluation: abstraction is erased — abstract values reduce to their rep */
  let assert_int = (msg, expected, node) =>
    switch (Eval.eval_top(st, node)) {
    | Ok(Eval.VInt(n)) => Alcotest.(check(int))(msg, expected, n)
    | Ok(_) => Alcotest.fail(msg ++ ": not an int")
    | Error(m) => Alcotest.fail(msg ++ ": stuck: " ++ m)
    };
  let app = (f, x) => Node.App(Node.Ref(f), x);
  assert_int("incr empty = 1", 1, app(incr_h, Node.Ref(empty_h)));
  assert_int("bump2 empty = 2", 2, app(bump2_h, Node.Ref(empty_h)));
  /* get (incr (incr empty)) = 2 — sealed ops compose and erase to Int */
  let two = app(incr_h, app(incr_h, Node.Ref(empty_h)));
  assert_int("get (incr (incr empty)) = 2", 2, app(get_h, two));
};

/* Representation change with a FRESH mint (no edit-of / mint-reuse). Soundness
   rides witness-in-hash, not the mark: a value of the old representation cannot
   feed an op of the new representation. */
let test_rep_change_soundness = () => {
  let st = Store.create();
  let int_h = Store.int_type(st);
  let ms = Mint.make_source();

  /* Counter v1 over Int */
  let m1 = Mint.fresh(ms);
  let c1 = Store.ingest_type(st, Tnode.Opaque({mint: m1, witness: int_h}));
  let ctx1 = Editing_context.make();
  Editing_context.open_type(ctx1, c1);
  let (empty1, _) =
    unwrap(Editing_context.commit(st, ctx1, ~term=Node.Lit(0), ~ann=c1));

  /* Counter v2: representation now Int * Int, fresh mint — a distinct type */
  let pair_h = Store.ingest_type(st, Tnode.Product(int_h, int_h));
  let m2 = Mint.fresh(ms);
  let c2 = Store.ingest_type(st, Tnode.Opaque({mint: m2, witness: pair_h}));
  Alcotest.(check(bool))(
    "representation change yields a distinct type",
    false,
    Hash.equal(c1, c2),
  );

  let ctx2 = Editing_context.make();
  Editing_context.open_type(ctx2, c2);
  let arrow_c2c2 = Store.ingest_type(st, Tnode.Arrow(c2, c2));
  /* incr2 : c2 -> c2 = \x. (fst x + 1, snd x) */
  let incr2_body =
    Node.Pair(
      Node.Prim(Node.Add, [Node.Fst(Node.Var(0)), Node.Lit(1)]),
      Node.Snd(Node.Var(0)),
    );
  let (incr2, incr2_k) =
    unwrap(Editing_context.commit(st, ctx2, ~term=Node.Lam(c2, incr2_body), ~ann=arrow_c2c2));
  let (empty2, _) =
    unwrap(Editing_context.commit(st, ctx2, ~term=Node.Pair(Node.Lit(0), Node.Lit(0)), ~ann=c2));
  Alcotest.(check(bool))("incr2 over the new rep is sealed", true, is_sealed(incr2_k));

  let env = Store.build_env(st);
  /* soundness: a v1 value must NOT type-check against a v2 op */
  switch (Typecheck.synth_top(env, [], Node.App(Node.Ref(incr2), Node.Ref(empty1)))) {
  | Error(_) =>
    Alcotest.(check(bool))("old-rep value rejected by new-rep op", true, true)
  | Ok(_) =>
    Alcotest.fail("UNSOUND: a v1 Counter value type-checked against a v2 op")
  };
  /* and the new op works on a new-rep value */
  switch (Eval.eval_top(st, Node.App(Node.Ref(incr2), Node.Ref(empty2)))) {
  | Ok(Eval.VPair(Eval.VInt(1), Eval.VInt(0))) =>
    Alcotest.(check(bool))("incr2 empty2 = (1, 0)", true, true)
  | Ok(v) => Alcotest.fail("unexpected value: " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
};

/* An operation that opens *two* abstract types at once (Celsius -> Kelvin): it
   is sealed, lists both in its `opens`, appears in both implementation sets, and
   evaluates with abstraction erased. */
let test_multi_abstract = () => {
  let st = Store.create();
  let int_h = Store.int_type(st);
  let ms = Mint.make_source();
  let c = Store.ingest_type(st, Tnode.Opaque({mint: Mint.fresh(ms), witness: int_h}));
  let k = Store.ingest_type(st, Tnode.Opaque({mint: Mint.fresh(ms), witness: int_h}));
  Alcotest.(check(bool))("Celsius != Kelvin (distinct mints)", false, Hash.equal(c, k));

  let arrow = (a, b) => Store.ingest_type(st, Tnode.Arrow(a, b));
  let ctx = Editing_context.make();
  Editing_context.open_type(ctx, c);
  Editing_context.open_type(ctx, k);

  /* c_to_k : Celsius.t -> Kelvin.t = \x. x + 273 */
  let (c2k, kind) =
    unwrap(
      Editing_context.commit(
        st,
        ctx,
        ~term=Node.Lam(c, Node.Prim(Node.Add, [Node.Var(0), Node.Lit(273)])),
        ~ann=arrow(c, k),
      ),
    );
  Alcotest.(check(bool))("cross-type op is sealed", true, is_sealed(kind));
  Alcotest.(check(bool))("external type is Celsius -> Kelvin", true, Hash.equal(tyof_in(st, c2k), arrow(c, k)));

  switch (Store.find(st, c2k)) {
  | Some(Definition.Term(Node.Seal({opens, _}))) =>
    Alcotest.(check(bool))("seal opens Celsius", true, List.mem(c, opens));
    Alcotest.(check(bool))("seal opens Kelvin", true, List.mem(k, opens));
  | _ => Alcotest.fail("c_to_k is not a seal")
  };

  Alcotest.(check(bool))("c_to_k unseals Celsius", true, List.mem(c2k, Store.unsealers(st, c)));
  Alcotest.(check(bool))("c_to_k unseals Kelvin", true, List.mem(c2k, Store.unsealers(st, k)));

  /* 0c converts to 273k; the value erases to the underlying Int */
  let (zero_c, _) = unwrap(Editing_context.commit(st, ctx, ~term=Node.Lit(0), ~ann=c));
  switch (Eval.eval_top(st, Node.App(Node.Ref(c2k), Node.Ref(zero_c)))) {
  | Ok(Eval.VInt(273)) => Alcotest.(check(bool))("c_to_k 0c = 273", true, true)
  | Ok(v) => Alcotest.fail("unexpected value: " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
};

/* The `test` aspect: a marker store, plus the boolean evaluation that backs
   pass/fail. */
let test_aspect = () => {
  let att = Attachment.create();
  let h = Hash.digest_string("x");
  let g = Hash.digest_string("y");
  Alcotest.(check(bool))("not marked initially", false, Attachment.has(att, ~aspect="test", h));
  Attachment.mark(att, ~aspect="test", h);
  Alcotest.(check(bool))("marked", true, Attachment.has(att, ~aspect="test", h));
  Alcotest.(check(bool))("other not marked", false, Attachment.has(att, ~aspect="test", g));
  Alcotest.(check(int))("one in marked set", 1, List.length(Attachment.marked(att, ~aspect="test")));
  Attachment.unmark(att, ~aspect="test", h);
  Alcotest.(check(bool))("unmarked", false, Attachment.has(att, ~aspect="test", h));

  /* a test passes iff it evaluates to true */
  let st = Store.create();
  let passes = node =>
    switch (Eval.eval_top(st, node)) {
    | Ok(Eval.VBool(b)) => b
    | _ => Alcotest.fail("expected a boolean")
    };
  Alcotest.(check(bool))("2 == 2 passes", true, passes(Node.Prim(Node.Eq, [Node.Lit(2), Node.Lit(2)])));
  Alcotest.(check(bool))("2 == 3 fails", false, passes(Node.Prim(Node.Eq, [Node.Lit(2), Node.Lit(3)])));
};

/* An "internal" test unseals the abstract type — it compares an abstract value
   directly to its representation, so it needs the type open. It seals (opens the
   type), keeps external type Bool, and evaluates. This exercises the mixed-impl
   path (the impl references a sealed op AND unseals its result). */
let test_internal_test = () => {
  let st = Store.create();
  let int_h = Store.int_type(st);
  let bool_h = Store.bool_type(st);
  let ms = Mint.make_source();
  let counter = Store.ingest_type(st, Tnode.Opaque({mint: Mint.fresh(ms), witness: int_h}));
  let arrow = (a, b) => Store.ingest_type(st, Tnode.Arrow(a, b));
  let ctx = Editing_context.make();
  Editing_context.open_type(ctx, counter);
  let commit = (term, ann) => Editing_context.commit(st, ctx, ~term, ~ann);
  let (empty, _) = unwrap(commit(Node.Lit(0), counter));
  let (incr, _) =
    unwrap(commit(Node.Lam(counter, Node.Prim(Node.Add, [Node.Var(0), Node.Lit(1)])), arrow(counter, counter)));
  /* incr empty == 1 : Bool — unseals counter */
  let term = Node.Prim(Node.Eq, [Node.App(Node.Ref(incr), Node.Ref(empty)), Node.Lit(1)]);
  let (t, kind) = unwrap(commit(term, bool_h));
  Alcotest.(check(bool))("internal test seals (needed the unfold)", true, is_sealed(kind));
  Alcotest.(check(bool))("external type stays Bool", true, Hash.equal(tyof_in(st, t), bool_h));
  switch (Store.find(st, t)) {
  | Some(Definition.Term(Node.Seal({opens, _}))) =>
    Alcotest.(check(bool))("opens the abstract type", true, List.mem(counter, opens))
  | _ => Alcotest.fail("expected a seal")
  };
  switch (Eval.eval_top(st, Node.Ref(t))) {
  | Ok(Eval.VBool(true)) => Alcotest.(check(bool))("evaluates true", true, true)
  | Ok(v) => Alcotest.fail("unexpected: " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
};

/* System-F: one polymorphic `step` functor applied to two counters with
   different internal representations (Int and Int*Int). Proves type abstraction
   (forall), type application, and that the body stays parametric (it only uses
   the passed ops; it never unseals the carrier). */
let test_systemf = () => {
  let st = Store.create();
  let int_h = Store.int_type(st);
  let bool_h = Store.bool_type(st);
  let ms = Mint.make_source();
  let arrow = (a, b) => Store.ingest_type(st, Tnode.Arrow(a, b));
  let prod = (a, b) => Store.ingest_type(st, Tnode.Product(a, b));

  /* step : forall t. ((t -> t) * (t -> t)) -> t -> Bool -> t
     = /\t. \ops. \x. \b. if b then (fst ops) x else (snd ops) x
     de Bruijn in the body: b = 0, x = 1, ops = 2 */
  let tv = Store.ingest_type(st, Tnode.TVar(0));
  let ops_ty = prod(arrow(tv, tv), arrow(tv, tv));
  let body =
    Node.If(
      Node.Var(0),
      Node.App(Node.Fst(Node.Var(2)), Node.Var(1)),
      Node.App(Node.Snd(Node.Var(2)), Node.Var(1)),
    );
  let step_node =
    Node.TyLam(Node.Lam(ops_ty, Node.Lam(tv, Node.Lam(bool_h, body))));
  let step = unwrap(Store.ingest_term(st, step_node));
  switch (Store.find(st, tyof_in(st, step))) {
  | Some(Definition.Type(Tnode.Forall(_))) =>
    Alcotest.(check(bool))("step is polymorphic (forall)", true, true)
  | _ => Alcotest.fail("step did not get a forall type")
  };

  /* counter A over Int */
  let a = Store.ingest_type(st, Tnode.Opaque({mint: Mint.fresh(ms), witness: int_h}));
  let ctxa = Editing_context.make();
  Editing_context.open_type(ctxa, a);
  let coma = (term, ann) => fst(unwrap(Editing_context.commit(st, ctxa, ~term, ~ann)));
  let empty_a = coma(Node.Lit(0), a);
  let incr_a = coma(Node.Lam(a, Node.Prim(Node.Add, [Node.Var(0), Node.Lit(1)])), arrow(a, a));
  let decr_a = coma(Node.Lam(a, Node.Prim(Node.Sub, [Node.Var(0), Node.Lit(1)])), arrow(a, a));

  /* counter B over Int * Int (a distinct representation) */
  let b = Store.ingest_type(st, Tnode.Opaque({mint: Mint.fresh(ms), witness: prod(int_h, int_h)}));
  Alcotest.(check(bool))("A and B are distinct types", false, Hash.equal(a, b));
  let ctxb = Editing_context.make();
  Editing_context.open_type(ctxb, b);
  let comb = (term, ann) => fst(unwrap(Editing_context.commit(st, ctxb, ~term, ~ann)));
  let start_b = comb(Node.Pair(Node.Lit(0), Node.Lit(0)), b);
  let incr_b =
    comb(
      Node.Lam(b, Node.Pair(Node.Prim(Node.Add, [Node.Fst(Node.Var(0)), Node.Lit(1)]), Node.Snd(Node.Var(0)))),
      arrow(b, b),
    );
  let decr_b =
    comb(
      Node.Lam(b, Node.Pair(Node.Prim(Node.Sub, [Node.Fst(Node.Var(0)), Node.Lit(1)]), Node.Snd(Node.Var(0)))),
      arrow(b, b),
    );

  /* apply the SAME step to both counters */
  let app4 = (tyarg, ops_pair, x, flag) =>
    Node.App(Node.App(Node.App(Node.TyApp(Node.Ref(step), tyarg), ops_pair), x), flag);

  let use_a =
    unwrap(
      Store.ingest_term(
        st,
        app4(a, Node.Pair(Node.Ref(incr_a), Node.Ref(decr_a)), Node.Ref(empty_a), Node.BoolLit(true)),
      ),
    );
  Alcotest.(check(bool))("step [A] ... : A", true, Hash.equal(tyof_in(st, use_a), a));
  switch (Eval.eval_top(st, Node.Ref(use_a))) {
  | Ok(Eval.VInt(1)) => Alcotest.(check(bool))("step up on A = 1", true, true)
  | Ok(v) => Alcotest.fail("A unexpected: " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("A stuck: " ++ m)
  };

  let use_b =
    unwrap(
      Store.ingest_term(
        st,
        app4(b, Node.Pair(Node.Ref(incr_b), Node.Ref(decr_b)), Node.Ref(start_b), Node.BoolLit(false)),
      ),
    );
  Alcotest.(check(bool))("step [B] ... : B", true, Hash.equal(tyof_in(st, use_b), b));
  switch (Eval.eval_top(st, Node.Ref(use_b))) {
  | Ok(Eval.VPair(Eval.VInt(-1), Eval.VInt(0))) =>
    Alcotest.(check(bool))("step down on B = (-1, 0)", true, true)
  | Ok(v) => Alcotest.fail("B unexpected: " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("B stuck: " ++ m)
  };
};

/* ---- p17: translucent modules ---- */

/* Shared setup: declare CounterSig (minting its labels), give back parsers. */
let mk_module_env = () => {
  let st = Store.create();
  let ns = Namespace.create();
  let ms = Mint.make_source();
  let res_ty = s =>
    switch (Parse.parse_ty(s)) {
    | Ok(t) => unwrap(Resolver.resolve_ty(~ns, ~st, ~mint=Some(ms), t))
    | Error(m) => Alcotest.fail("type parse: " ++ m)
    };
  let res = s =>
    switch (Parse.parse_expr(s)) {
    | Ok(e) => unwrap(Resolver.resolve(~ctx=[], ~mint=Some(ms), ~ns, ~st, e))
    | Error(m) => Alcotest.fail("expr parse: " ++ m)
    };
  let try_res = s =>
    switch (Parse.parse_expr(s)) {
    | Ok(e) => Resolver.resolve(~ctx=[], ~mint=Some(ms), ~ns, ~st, e)
    | Error(m) => Error("parse: " ++ m)
    };
  (st, ns, ms, res_ty, res, try_res);
};

let counter_sig = "sig { type t, empty: t, incr: t -> t, get: t -> Int }";
let counter_struct = "struct { type t = Int, empty = 0, incr = \\x: t. x + 1, get = \\x: t. x }";

/* Sig canonicalization: binding is by sorted label-hash rank, not declaration
   position, so component order carries no information — both declaration
   orders of the same two-opaque sig hash identically (the rank rule's acid
   test: whichever way the two labels sort, one of these declares them in the
   "wrong" textual order). */
let test_sig_rank_rule = () => {
  let (st, ns, ms, _, _, _) = mk_module_env();
  let res_ty = s =>
    switch (Parse.parse_ty(s)) {
    | Ok(t) => unwrap(Resolver.resolve_ty(~ns, ~st, ~mint=Some(ms), t))
    | Error(m) => Alcotest.fail("type parse: " ++ m)
    };
  let a = res_ty("sig { type date, type span, shift: date -> span -> date }");
  let b = res_ty("sig { type span, type date, shift: date -> span -> date }");
  Alcotest.(check(bool))("opaque declaration order is immaterial", true, Hash.equal(a, b));
  let c = res_ty("sig { shift: date -> span -> date, type date, type span }");
  Alcotest.(check(bool))("value-vs-type interleaving is immaterial", true, Hash.equal(a, c));
  /* swapping which name is opaque is NOT the same sig */
  let d = res_ty("sig { type date, type span, shift: span -> date -> span }");
  Alcotest.(check(bool))("the payload still distinguishes the roles", false, Hash.equal(a, d));
};

/* Ascription `M :> S` — the new pack. Witnessing, manifest matching, width
   (private members), depth rejection, and structural (mint-free) identity. */
let test_ascription = () => {
  let (st, _ns, _ms, res_ty, res, _) = mk_module_env();
  let csig = res_ty(counter_sig);
  let sealed = res("(" ++ counter_struct ++ ") :> " ++ counter_sig);
  let h = unwrap(Store.ingest_term(st, sealed));
  Alcotest.(check(bool))("sealed module : CounterSig", true, Hash.equal(tyof_in(st, h), csig));

  /* width: an extra (private) member is ignored by the ascription */
  let wide =
    "struct { type t = Int, empty = 0, incr = \\x: t. x + 1, get = \\x: t. x, raw = 99 }";
  let h2 = unwrap(Store.ingest_term(st, res("(" ++ wide ++ ") :> " ++ counter_sig)));
  Alcotest.(check(bool))("private member: still : CounterSig", true, Hash.equal(tyof_in(st, h2), csig));

  /* missing member rejected */
  let narrow = "struct { type t = Int, empty = 0, incr = \\x: t. x + 1 }";
  Alcotest.(check(bool))(
    "missing value member rejected",
    true,
    is_error(Store.ingest_term(st, res("(" ++ narrow ++ ") :> " ++ counter_sig))),
  );

  /* depth: a member at the wrong type rejected */
  let wrong = "struct { type t = Int, empty = 0, incr = \\x: t. x + 1, get = \\x: t. true }";
  Alcotest.(check(bool))(
    "wrong member type rejected (no depth subtyping)",
    true,
    is_error(Store.ingest_term(st, res("(" ++ wrong ++ ") :> " ++ counter_sig))),
  );

  /* manifest components: must match exactly */
  let vsig = res_ty("sig { type scalar = Int, one: scalar }");
  let vok = res("(struct { type scalar = Int, one = 1 }) :> sig { type scalar = Int, one: scalar }");
  let vh = unwrap(Store.ingest_term(st, vok));
  Alcotest.(check(bool))("manifest equation matches", true, Hash.equal(tyof_in(st, vh), vsig));
  Alcotest.(check(bool))(
    "manifest equation mismatch rejected",
    true,
    is_error(
      Store.ingest_term(
        st,
        res("(struct { type scalar = Bool, one = 1 }) :> sig { type scalar = Int, one: scalar }"),
      ),
    ),
  );

  /* ascription is structural, not minted: the same ascription re-authored is
     the same definition, and two branches unify at the one sig type */
  let again = unwrap(Store.ingest_term(st, res("(" ++ counter_struct ++ ") :> " ++ counter_sig)));
  Alcotest.(check(bool))("re-authoring shares the hash (no mint)", true, Hash.equal(h, again));
  let factory =
    "\\fast: Bool. if fast then (" ++ counter_struct ++ ") :> " ++ counter_sig
    ++ " else (struct { type t = Int * Int, empty = (0, 0), incr = \\p: t. (fst p + 1, snd p), get = \\p: t. fst p }) :> "
    ++ counter_sig;
  let fh = unwrap(Store.ingest_term(st, res(factory)));
  switch (Store.find(st, tyof_in(st, fh))) {
  | Some(Definition.Type(Tnode.Arrow(_, cod))) =>
    Alcotest.(check(bool))("two witnesses unify at one sig", true, Hash.equal(cod, csig))
  | _ => Alcotest.fail("factory is not an arrow")
  };

  /* forgetting: re-ascribe an already-sealed module to a NARROWER sig (drops
     `get`); the witness for the target opaque is the impl's own opaque (the
     k_i > 0 retarget path) */
  let smaller = "sig { type t, empty: t, incr: t -> t }";
  let ssig = res_ty(smaller);
  let fh2 = unwrap(Store.ingest_term(st, res("((" ++ counter_struct ++ ") :> " ++ counter_sig ++ ") :> " ++ smaller)));
  Alcotest.(check(bool))("sealed module re-ascribed to a narrower sig", true, Hash.equal(tyof_in(st, fh2), ssig));
};

/* n-ary top-level open: ONE Open node mints one Abstract per opaque component
   of a two-opaque calendar sig; field names (and the hidden types' names!)
   are recovered from the labels; generativity = two opens are incompatible. */
let test_open_module = () => {
  let (st, _ns, ms, _res_ty, res, _) = mk_module_env();
  let cal_sig = "sig { type date, type span, origin: date, after: Int -> span, shift: date -> span -> date, between: date -> date -> span, length_of: span -> Int }";
  let cal_struct = "struct { type date = Int, type span = Int, origin = 0, after = \\n: Int. n, shift = \\d: date. \\s: span. d + s, between = \\a: date. \\b: date. b - a, length_of = \\s: span. s }";
  let pkg = res("(" ++ cal_struct ++ ") :> " ++ cal_sig);

  switch (Open_module.open_package(st, ms, pkg)) {
  | Error(m) => Alcotest.fail("open: " ++ m)
  | Ok({Open_module.type_bindings, module_hash, fields}) =>
    Alcotest.(check(int))("two hidden types extracted in one open", 2, List.length(type_bindings));
    switch (List.map(snd, type_bindings)) {
    | [a, b] =>
      Alcotest.(check(bool))("date and span are distinct Abstracts", false, Hash.equal(a, b));
      switch (Store.find(st, a)) {
      | Some(Definition.Type(Tnode.Abstract(_))) => ()
      | _ => Alcotest.fail("extracted type is not an Abstract")
      };
    | _ => Alcotest.fail("expected two type bindings")
    };
    /* the module value is ONE n-ary Open node (no nesting) */
    switch (Store.find(st, module_hash)) {
    | Some(Definition.Term(Node.Open({mints, _}))) =>
      Alcotest.(check(int))("a single Open node carries both mints", 2, List.length(mints))
    | _ => Alcotest.fail("module is not an Open node")
    };
    Alcotest.(check(int))("five labeled fields projected", 5, List.length(fields));
    /* labels make the fields addressable without positional guessing */
    let field = name => {
      let lh =
        switch (Namespace.resolve(_ns, name)) {
        | Some(l) => l
        | None => Alcotest.fail("label not bound: " ++ name)
        };
      switch (List.find_opt(((l, _)) => Hash.equal(l, lh), fields)) {
      | Some((_, fh)) => fh
      | None => Alcotest.fail("field not recovered: " ++ name)
      };
    };
    let r = h => Node.Ref(h);
    let app = (f, x) => Node.App(f, x);
    /* length_of (between origin (shift origin (after 30))) = 30 */
    let d30 = app(app(r(field("shift")), r(field("origin"))), app(r(field("after")), Node.Lit(30)));
    let len = app(r(field("length_of")), app(app(r(field("between")), r(field("origin"))), d30));
    let h = unwrap(Store.ingest_term(st, len));
    switch (Eval.eval_top(st, Node.Ref(h))) {
    | Ok(Eval.VInt(30)) => Alcotest.(check(bool))("calendar round trip = 30", true, true)
    | Ok(v) => Alcotest.fail("unexpected: " ++ Eval.to_string(v))
    | Error(m) => Alcotest.fail("stuck: " ++ m)
    };
    /* date != span: shifting a date by a date is ill-typed */
    let bad = app(app(r(field("shift")), r(field("origin"))), r(field("origin")));
    Alcotest.(check(bool))(
      "shift date-by-date rejected (date != span)",
      true,
      is_error(Store.ingest_term(st, bad)),
    );
    /* a struct member may reference an enclosing binder (the seeded
       mk_calendar factory: `\base. struct { origin = base, ... } :> CalSig`) */
    let factory =
      "\\base: Int. (struct { type date = Int, type span = Int, origin = base, after = \\n: Int. n, shift = \\d: date. \\s: span. d + s, between = \\a: date. \\b: date. b - a, length_of = \\s: span. s }) :> "
      ++ cal_sig;
    let fnode = res(factory);
    ignore(unwrap(Store.ingest_term(st, fnode)));
    switch (Open_module.open_package(st, ms, Node.App(fnode, Node.Lit(7)))) {
    | Error(m) => Alcotest.fail("open factory: " ++ m)
    | Ok(_) =>
      Alcotest.(check(bool))("parameterized factory opens", true, true)
    };
    /* generativity: a second open of the SAME package is a different abstraction */
    switch (Open_module.open_package(st, ms, pkg)) {
    | Error(m) => Alcotest.fail("re-open: " ++ m)
    | Ok({Open_module.type_bindings: tb2, fields: fields2, _}) =>
      Alcotest.(check(bool))(
        "re-opening mints fresh types",
        false,
        Hash.equal(snd(List.hd(type_bindings)), snd(List.hd(tb2))),
      );
      /* mixing the two opens is rejected */
      let lh =
        switch (Namespace.resolve(_ns, "shift")) {
        | Some(l) => l
        | None => Alcotest.fail("label not bound: shift")
        };
      let shift2 =
        switch (List.find_opt(((l, _)) => Hash.equal(l, lh), fields2)) {
        | Some((_, fh)) => fh
        | None => Alcotest.fail("shift not in second open")
        };
      let mixed = app(app(r(shift2), r(field("origin"))), app(r(field("after")), Node.Lit(1)));
      Alcotest.(check(bool))(
        "values from two opens do not mix",
        true,
        is_error(Store.ingest_term(st, mixed)),
      );
    };
  };
};

/* Translucency through open: a manifest component stays transparent — the
   opened module binds it to its equation, and consumers use it concretely. */
let test_translucent_open = () => {
  let (st, ns, ms, _res_ty, res, _) = mk_module_env();
  let vec_sig = "sig { type scalar = Int, type v, zero: v, add: v -> v -> v, smul: scalar -> v -> v, norm1: v -> scalar }";
  let vec_struct = "struct { type scalar = Int, type v = Int * Int, zero = (0, 0), add = \\a: v. \\b: v. (fst a + fst b, snd a + snd b), smul = \\k: scalar. \\a: v. (k mul fst a, k mul snd a), norm1 = \\a: v. fst a + snd a }";
  let pkg = res("(" ++ vec_struct ++ ") :> " ++ vec_sig);
  switch (Open_module.open_package(st, ms, pkg)) {
  | Error(m) => Alcotest.fail("open: " ++ m)
  | Ok({Open_module.type_bindings, fields, _}) =>
    /* scalar (manifest) binds to Int itself; v (opaque) binds to an Abstract */
    let binding = name => {
      let lh =
        switch (Namespace.resolve(ns, name)) {
        | Some(l) => l
        | None => Alcotest.fail("label not bound: " ++ name)
        };
      switch (List.find_opt(((l, _)) => Hash.equal(l, lh), type_bindings)) {
      | Some((_, h)) => h
      | None => Alcotest.fail("type binding not recovered: " ++ name)
      };
    };
    Alcotest.(check(bool))(
      "manifest member binds to its equation (Int)",
      true,
      Hash.equal(binding("scalar"), Store.int_type(st)),
    );
    switch (Store.find(st, binding("v"))) {
    | Some(Definition.Type(Tnode.Abstract(_))) => ()
    | _ => Alcotest.fail("opaque member did not become an Abstract")
    };
    /* the translucency payoff: a literal 3 feeds smul because scalar = Int */
    let field = name => {
      let lh =
        switch (Namespace.resolve(ns, name)) {
        | Some(l) => l
        | None => Alcotest.fail("label not bound: " ++ name)
        };
      switch (List.find_opt(((l, _)) => Hash.equal(l, lh), fields)) {
      | Some((_, fh)) => fh
      | None => Alcotest.fail("field not recovered: " ++ name)
      };
    };
    let app = (f, x) => Node.App(f, x);
    let r = h => Node.Ref(h);
    let one1 = app(app(r(field("smul")), Node.Lit(3)), app(app(r(field("add")), r(field("zero"))), r(field("zero"))));
    let n = app(r(field("norm1")), one1);
    let h = unwrap(Store.ingest_term(st, n));
    switch (Eval.eval_top(st, Node.Ref(h))) {
    | Ok(Eval.VInt(0)) => Alcotest.(check(bool))("norm1 (smul 3 zero+zero) = 0", true, true)
    | Ok(v) => Alcotest.fail("unexpected: " ++ Eval.to_string(v))
    | Error(m) => Alcotest.fail("stuck: " ++ m)
    };
  };
};

/* The p15 open-question answered: `open e as M in body` INSIDE a function.
   Scoped like unpack (no mint, alpha-equivalent re-authorings share a hash),
   avoidance-checked, with `M#field`, `M.field`, and `M.t`-annotations all
   resolving in the body. */
let test_open_local = () => {
  let (st, _ns, _ms, res_ty, res, try_res) = mk_module_env();
  let csig = res_ty(counter_sig);
  ignore(csig);

  /* a consumer over ANY counter module: open the argument in the body */
  let total = "\\m: " ++ counter_sig ++ ". open m as c in c#get (c#incr (c#incr c#empty))";
  let th = unwrap(Store.ingest_term(st, res(total)));
  switch (Store.find(st, tyof_in(st, th))) {
  | Some(Definition.Type(Tnode.Arrow(_, cod))) =>
    Alcotest.(check(bool))("total : CounterSig -> Int", true, Hash.equal(cod, Store.int_type(st)))
  | _ => Alcotest.fail("total is not an arrow")
  };

  /* the factory recast (no pack): both witnesses observe 2 through the open */
  let factory =
    "\\fast: Bool. if fast then (" ++ counter_struct ++ ") :> " ++ counter_sig
    ++ " else (struct { type t = Int * Int, empty = (0, 0), incr = \\p: t. (fst p + 1, snd p), get = \\p: t. fst p }) :> "
    ++ counter_sig;
  let fh = unwrap(Store.ingest_term(st, res(factory)));
  let observe = b => {
    let use = Node.App(Node.Ref(th), Node.App(Node.Ref(fh), Node.BoolLit(b)));
    switch (Eval.eval_top(st, Node.Ref(unwrap(Store.ingest_term(st, use))))) {
    | Ok(Eval.VInt(n)) => n
    | Ok(v) => Alcotest.fail("not an int: " ++ Eval.to_string(v))
    | Error(m) => Alcotest.fail("stuck: " ++ m)
    };
  };
  Alcotest.(check(int))("Int-rep counter observes 2", 2, observe(true));
  Alcotest.(check(int))("Pair-rep counter observes 2", 2, observe(false));

  /* structural identity: re-authoring the same local open shares the hash */
  let th2 = unwrap(Store.ingest_term(st, res(total)));
  Alcotest.(check(bool))("local open is mint-free (same hash)", true, Hash.equal(th, th2));

  /* avoidance: the hidden type may not escape the body */
  switch (try_res("\\m: " ++ counter_sig ++ ". open m as c in c#empty")) {
  | Error(_) => Alcotest.(check(bool))("escape rejected at resolution", true, true)
  | Ok(node) =>
    Alcotest.(check(bool))(
      "hidden-type escape rejected",
      true,
      is_error(Store.ingest_term(st, node)),
    )
  };

  /* `M.t` in an annotation inside the body, and `M.field` as projection */
  let annotated =
    "\\m: " ++ counter_sig ++ ". open m as c in (\\x: c.t. c.get x) (c.incr c.empty)";
  let ah = unwrap(Store.ingest_term(st, res(annotated)));
  let use = Node.App(Node.Ref(ah), Node.App(Node.Ref(fh), Node.BoolLit(true)));
  switch (Eval.eval_top(st, Node.Ref(unwrap(Store.ingest_term(st, use))))) {
  | Ok(Eval.VInt(1)) => Alcotest.(check(bool))("c.t annotation + c.field = 1", true, true)
  | Ok(v) => Alcotest.fail("unexpected: " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };

  /* direct projection from an unsealed-module VALUE: hidden-type-mentioning
     members do not project (only the local open gives them meaning) */
  let direct = "\\m: " ++ counter_sig ++ ". m#get";
  switch (try_res(direct)) {
  | Error(_) => Alcotest.(check(bool))("hidden-type member projection rejected", true, true)
  | Ok(node) =>
    Alcotest.(check(bool))(
      "hidden-type member projection rejected",
      true,
      is_error(Store.ingest_term(st, node)),
    )
  };
};

/* fold is the only list eliminator: sum [1,2,3] via the explicit spine. */
let test_fold = () => {
  let st = Store.create();
  let ns = Namespace.create();
  let res = s =>
    switch (Parse.parse_expr(s)) {
    | Ok(e) => unwrap(Resolver.resolve(~ctx=[], ~ns, ~st, e))
    | Error(m) => Alcotest.fail("parse: " ++ m)
    };
  let sum =
    res("fold (cons 1 (cons 2 (cons 3 (nil [Int])))) 0 (\\x: Int. \\acc: Int. x + acc)");
  let sum_h = unwrap(Store.ingest_term(st, sum));
  switch (Eval.eval_top(st, Node.Ref(sum_h))) {
  | Ok(Eval.VInt(6)) => Alcotest.(check(bool))("fold sum [1,2,3] = 6", true, true)
  | Ok(v) => Alcotest.fail("fold unexpected: " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("fold stuck: " ++ m)
  };
};

/* `[| ... |]` is pure surface sugar: it resolves to the same canonical cons-spine
   as the explicit form (same hash), infers the element type from the head, and
   refuses when the head's type can't be synthesized in the empty context. */
let test_list_literals = () => {
  let st = Store.create();
  let ns = Namespace.create();
  let resolve = s =>
    switch (Parse.parse_expr(s)) {
    | Ok(e) => Resolver.resolve(~ctx=[], ~ns, ~st, e)
    | Error(m) => Alcotest.fail("parse: " ++ m)
    };
  let ingest = s => unwrap(Store.ingest_term(st, unwrap(resolve(s))));
  /* sugar == explicit cons-spine, by content address */
  let lit = ingest("[| 1, 2, 3 |]");
  let explicit = ingest("cons 1 (cons 2 (cons 3 (nil [Int])))");
  Alcotest.(check(bool))("literal hashes to the cons-spine", true, Hash.equal(lit, explicit));
  /* element type inferred from the head */
  Alcotest.(check(string))("inferred List Int", "List Int", Pretty.ty(~ns, ~st, tyof_in(st, lit)));
  /* p17 upgrade: the resolver now tracks binder types (tctx, added for local
     open), so a locally-bound head's element type IS inferable — p16 rejected
     this. `\x: Int. [| x |] : Int -> List Int`. */
  let under = ingest("\\x: Int. [| x |]");
  switch (Store.find(st, tyof_in(st, under))) {
  | Some(Definition.Type(Tnode.Arrow(_, cod))) =>
    Alcotest.(check(string))(
      "binder-headed literal infers List Int",
      "List Int",
      Pretty.ty(~ns, ~st, cod),
    )
  | _ => Alcotest.fail("expected an arrow")
  };
  /* heterogeneous list still rejected at ingest */
  let het = unwrap(resolve("[| 1, true |]"));
  Alcotest.(check(bool))(
    "heterogeneous list rejected",
    true,
    is_error(Store.ingest_term(st, het)),
  );
};

/* p17 stage 2 — the label sort + record substrate: labels are minted (distinct
   field identity), record types/literals are canonical by sorted label hash
   (`{x,y}` = `{y,x}`), and projection type-checks + evaluates by label. */
let test_records = () => {
  let st = Store.create();
  let ms = Mint.make_source();
  let int_h = Store.int_type(st);
  let bool_h = Store.bool_type(st);
  let mklabel = () => Store.ingest_label(st, Label.create(Mint.fresh(ms)));
  let (x, y, z) = (mklabel(), mklabel(), mklabel());
  Alcotest.(check(bool))("distinct labels are distinct", false, Hash.equal(x, y));
  let rxy = Store.ingest_type(st, Tnode.Record([(x, int_h), (y, bool_h)]));
  let ryx = Store.ingest_type(st, Tnode.Record([(y, bool_h), (x, int_h)]));
  Alcotest.(check(bool))("record type is permutation-invariant", true, Hash.equal(rxy, ryx));
  let rzy = Store.ingest_type(st, Tnode.Record([(z, int_h), (y, bool_h)]));
  Alcotest.(check(bool))("different label => different record", false, Hash.equal(rxy, rzy));
  let lit = Node.Record_lit([(x, Node.Lit(1)), (y, Node.BoolLit(true))]);
  let lh = unwrap(Store.ingest_term(st, lit));
  Alcotest.(check(bool))("{x=1,y=true} : {x:Int,y:Bool}", true, Hash.equal(tyof_in(st, lh), rxy));
  let px = unwrap(Store.ingest_term(st, Node.Project_field(Node.Ref(lh), x)));
  let py = unwrap(Store.ingest_term(st, Node.Project_field(Node.Ref(lh), y)));
  Alcotest.(check(bool))("r#x : Int", true, Hash.equal(tyof_in(st, px), int_h));
  Alcotest.(check(bool))("r#y : Bool", true, Hash.equal(tyof_in(st, py), bool_h));
  switch (Eval.eval_top(st, Node.Ref(px))) {
  | Ok(Eval.VInt(1)) => Alcotest.(check(bool))("r#x = 1", true, true)
  | Ok(v) => Alcotest.fail("r#x = " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("r#x stuck: " ++ m)
  };
  switch (Eval.eval_top(st, Node.Ref(py))) {
  | Ok(Eval.VBool(true)) => Alcotest.(check(bool))("r#y = true", true, true)
  | Ok(v) => Alcotest.fail("r#y = " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("r#y stuck: " ++ m)
  };
  let bad = Node.Project_field(Node.Ref(lh), z);
  Alcotest.(check(bool))(
    "projecting an absent field is rejected",
    true,
    is_error(Store.ingest_term(st, bad)),
  );
};

/* p17 stage 4 — surface syntax: a record-type declaration mints its field
   labels; record literals and `e#x` projection resolve field names to those
   labels; an undeclared field name in a literal is rejected. */
let test_record_surface = () => {
  let st = Store.create();
  let ns = Namespace.create();
  let ms = Mint.make_source();
  let pt =
    switch (Parse.parse_ty("{ px: Int, py: Int }")) {
    | Ok(s) => s
    | Error(m) => Alcotest.fail("parse ty: " ++ m)
    };
  /* declaring the record type mints the px/py labels (decision 1) */
  ignore(unwrap(Resolver.resolve_ty(~ns, ~st, ~mint=Some(ms), pt)));
  let res = s =>
    switch (Parse.parse_expr(s)) {
    | Ok(e) => unwrap(Resolver.resolve(~ctx=[], ~ns, ~st, e))
    | Error(m) => Alcotest.fail("parse: " ++ m)
    };
  /* a record literal projects by field name (labels resolve to the minted ones) */
  let h = unwrap(Store.ingest_term(st, res("{ px = 3, py = 4 }#px")));
  switch (Eval.eval_top(st, Node.Ref(h))) {
  | Ok(Eval.VInt(3)) => Alcotest.(check(bool))("{px=3,py=4}#px = 3", true, true)
  | Ok(v) => Alcotest.fail("got " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
  /* an undeclared field name in a literal is rejected (declare the type first) */
  Alcotest.(check(bool))(
    "undeclared field label is rejected",
    true,
    switch (Parse.parse_expr("{ zz = 1 }")) {
    | Ok(e) => is_error(Resolver.resolve(~ctx=[], ~ns, ~st, e))
    | Error(_) => true
    },
  );
};

/* ---- p18: rich editors ---- */

/* Shared setup: a `Color` record type bound in the namespace (which mints the
   r/g/b labels), plus parsers. Declaring the type first is p16's rule — a record
   literal's field names must already resolve to labels. */
let mk_editor_env = () => {
  let st = Store.create();
  let ns = Namespace.create();
  let ms = Mint.make_source();
  let att = Attachment.create();
  let res_ty = s =>
    switch (Parse.parse_ty(s)) {
    | Ok(t) => unwrap(Resolver.resolve_ty(~ns, ~st, ~mint=Some(ms), t))
    | Error(m) => Alcotest.fail("type parse: " ++ m)
    };
  let res = s =>
    switch (Parse.parse_expr(s)) {
    | Ok(e) => unwrap(Resolver.resolve(~ctx=[], ~mint=Some(ms), ~ns, ~st, e))
    | Error(m) => Alcotest.fail("expr parse: " ++ m)
    };
  let color = res_ty("{ r: Int, g: Int, b: Int }");
  Namespace.rebind(ns, ~name="Color", color);
  /* the five protocol component names, minted once and shared by all providers */
  ignore(
    res_ty(
      "sig { type model = Color, init: Color, view: Color -> Widget Color, "
      ++ "expand: Color -> Color, absorb: Color -> Color }",
    ),
  );
  (st, ns, ms, att, res_ty, res, color);
};

/* Project a path of named fields out of a stored term and evaluate it. Records
   are canonical by label HASH, so `Eval.to_string` orders fields by hash rather
   than declaration order; asserting on projections keeps these tests independent
   of where the minted labels happen to sort. */
let path = (st, ns, h: Hash.t, names: list(string)): Eval.value => {
  let node =
    List.fold_left(
      (acc, n) =>
        switch (Namespace.resolve(ns, n)) {
        | Some(l) => Node.Project_field(acc, l)
        | None => Alcotest.fail("no label named " ++ n)
        },
      Node.Ref(h),
      names,
    );
  unwrap(Eval.eval_top(st, node));
};

let int_at = (st, ns, h, names) =>
  switch (path(st, ns, h, names)) {
  | Eval.VInt(n) => n
  | v => Alcotest.fail("expected an Int, got " ++ Eval.to_string(v))
  };

let check_rgb = (st, ns, h, ~msg, (r, g, b)) => {
  Alcotest.(check(int))(msg ++ " .r", r, int_at(st, ns, h, ["r"]));
  Alcotest.(check(int))(msg ++ " .g", g, int_at(st, ns, h, ["g"]));
  Alcotest.(check(int))(msg ++ " .b", b, int_at(st, ns, h, ["b"]));
};

let swatch_sig =
  "sig { type model = Color, init: model, view: model -> Widget model, "
  ++ "expand: model -> Color, absorb: Color -> model }";

/* An RGB editor: three sliders over a record model, plus a live preview patch.
   Each handler rebuilds the whole model, which is what "no Action type" costs. */
let swatch_struct =
  "struct { type model = Color, init = { r = 0, g = 0, b = 0 }, "
  ++ "view = \\m: Color. @col [| @row [| "
  ++ "@slider m#r (\\n: Int. { r = n, g = m#g, b = m#b }), "
  ++ "@slider m#g (\\n: Int. { r = m#r, g = n, b = m#b }), "
  ++ "@slider m#b (\\n: Int. { r = m#r, g = m#g, b = n }) |], "
  ++ "@swatch [Color] m#r m#g m#b |], "
  ++ "expand = \\m: Color. m, absorb = \\c: Color. c }";

/* A second editor at the SAME expansion type, with a different model (one gray
   level) and a deliberately lossy `absorb`. This is the multi-editor case, and
   the reason no round-trip law is imposed. */
let gray_sig =
  "sig { type model = Int, init: model, view: model -> Widget model, "
  ++ "expand: model -> Color, absorb: Color -> model }";

let gray_struct =
  "struct { type model = Int, init = 0, "
  ++ "view = \\m: Int. @col [| @slider m (\\n: Int. n), @swatch [Int] m m m |], "
  ++ "expand = \\m: Int. { r = m, g = m, b = m }, absorb = \\c: Color. c#r }";

/* Widget constructors type-check, evaluate, and `wmap` reindexes handlers. */
let test_widget_basics = () => {
  let (st, _ns, _ms, _att, res_ty, res, color) = mk_editor_env();
  /* Widget is an arity-1 constructor: identity is by parameter, like List */
  Alcotest.(check(bool))(
    "Widget Color = Widget Color",
    true,
    Hash.equal(res_ty("Widget Color"), Store.ingest_type(st, Tnode.Widget(color))),
  );
  Alcotest.(check(bool))(
    "Widget Int != Widget Color",
    false,
    Hash.equal(res_ty("Widget Int"), res_ty("Widget Color")),
  );
  /* a slider's model type is read off its handler's codomain */
  let sl = unwrap(Store.ingest_term(st, res("@slider 3 (\\n: Int. n + 1)")));
  Alcotest.(check(string))(
    "@slider : Widget Int",
    "Widget Int",
    Pretty.ty(~ns=Namespace.create(), ~st, unwrap_opt(Store.type_of(st, sl))),
  );
  /* a row recovers the model type from its list's element type */
  let r =
    unwrap(
      Store.ingest_term(st, res("@row [| @slider 1 (\\n: Int. n), @slider 2 (\\n: Int. n) |]")),
    );
  Alcotest.(check(string))(
    "@row : Widget Int",
    "Widget Int",
    Pretty.ty(~ns=Namespace.create(), ~st, unwrap_opt(Store.type_of(st, r))),
  );
  /* wmap reindexes: Widget Int -> Widget Bool, and it composes the handler, so
     applying the mapped handler runs f AFTER the original */
  let m = unwrap(Store.ingest_term(st, res("@wmap (\\n: Int. n mul 10) (@slider 1 (\\n: Int. n + 1))")));
  Alcotest.(check(string))(
    "@wmap : Widget Int",
    "Widget Int",
    Pretty.ty(~ns=Namespace.create(), ~st, unwrap_opt(Store.type_of(st, m))),
  );
  switch (Eval.eval_top(st, Node.Ref(m))) {
  | Ok(Eval.VWidget(Eval.WSlider(1, h))) =>
    /* (n + 1) then (* 10) applied to 4 => 50, not 41 */
    switch (unwrap(Eval.apply_top(st, h, Eval.VInt(4)))) {
    | Eval.VInt(n) =>
      Alcotest.(check(int))("wmap composes f after the handler", 50, n)
    | v => Alcotest.fail("expected an Int, got " ++ Eval.to_string(v))
    }
  | Ok(v) => Alcotest.fail("expected a slider widget, got " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
  /* a row of non-widgets is rejected */
  Alcotest.(check(bool))(
    "row of non-widgets is a type error",
    true,
    is_error(Store.ingest_term(st, res("@row [| 1, 2 |]"))),
  );
};

/* Reify: a record model round-trips; a function does not. The failure IS the
   paper's "models must be serializable" constraint, unstated as a rule. */
let test_reify = () => {
  let (st, _ns, _ms, _att, _res_ty, res, _color) = mk_editor_env();
  let v = unwrap(Eval.eval_top(st, res("{ r = 1, g = 2, b = 3 }")));
  let node = unwrap(Reify.of_value(~st, v));
  let back = unwrap(Eval.eval_top(st, node));
  Alcotest.(check(bool))("record model round-trips", true, Eval.value_eq(v, back));
  let f = unwrap(Eval.eval_top(st, res("\\n: Int. n")));
  Alcotest.(check(bool))(
    "a function cannot be reified into a model",
    true,
    is_error(Reify.of_value(~st, f)),
  );
  let w = unwrap(Eval.eval_top(st, res("@slider 1 (\\n: Int. n)")));
  Alcotest.(check(bool))(
    "a widget cannot be reified (it is a rendering, not state)",
    true,
    is_error(Reify.of_value(~st, w)),
  );
};

/* `inspect` accepts a well-shaped provider and rejects a malformed one. */
let test_provider_inspect = () => {
  let (st, ns, _ms, _att, _res_ty, res, color) = mk_editor_env();
  let sw = unwrap(Store.ingest_term(st, res(swatch_struct ++ " :> " ++ swatch_sig)));
  switch (Rich_editor.inspect(st, ns, sw)) {
  | None => Alcotest.fail("well-shaped provider was rejected")
  | Some(p) =>
    Alcotest.(check(bool))(
      "expansion type is Color",
      true,
      Hash.equal(p.Rich_editor.expansion_ty, color),
    );
    Alcotest.(check(bool))(
      "model type is Color too (this editor is the identity on its model)",
      true,
      Hash.equal(p.Rich_editor.model_ty, color),
    );
  };
  /* a module missing `absorb` is not a provider */
  let no_absorb_sig =
    "sig { type model = Color, init: model, view: model -> Widget model, "
    ++ "expand: model -> Color }";
  let no_absorb =
    unwrap(
      Store.ingest_term(
        st,
        res(
          "struct { type model = Color, init = { r = 0, g = 0, b = 0 }, "
          ++ "view = \\m: Color. @swatch [Color] m#r m#g m#b, "
          ++ "expand = \\m: Color. m } :> "
          ++ no_absorb_sig,
        ),
      ),
    );
  Alcotest.(check(bool))(
    "a module without absorb is not a provider",
    true,
    Rich_editor.inspect(st, ns, no_absorb) == None,
  );
  /* an ordinary non-module term is not a provider */
  let plain = unwrap(Store.ingest_term(st, res("{ r = 1, g = 2, b = 3 }")));
  Alcotest.(check(bool))(
    "a plain record is not a provider",
    true,
    Rich_editor.inspect(st, ns, plain) == None,
  );
};

/* Type-directed plural dispatch: both Color editors are compatible with a
   Color-typed term; an Int editor is not. */
let test_compatible_dispatch = () => {
  let (st, ns, _ms, att, _res_ty, res, color) = mk_editor_env();
  let sw = unwrap(Store.ingest_term(st, res(swatch_struct ++ " :> " ++ swatch_sig)));
  let gr = unwrap(Store.ingest_term(st, res(gray_struct ++ " :> " ++ gray_sig)));
  /* a third editor at a DIFFERENT expansion type */
  let int_sig =
    "sig { type model = Int, init: model, view: model -> Widget model, "
    ++ "expand: model -> Int, absorb: Int -> model }";
  let iv =
    unwrap(
      Store.ingest_term(
        st,
        res(
          "struct { type model = Int, init = 0, view = \\m: Int. @slider m (\\n: Int. n), "
          ++ "expand = \\m: Int. m, absorb = \\n: Int. n } :> "
          ++ int_sig,
        ),
      ),
    );
  List.iter(h => Attachment.mark(att, ~aspect=Rich_editor.aspect, h), [sw, gr, iv]);
  Namespace.rebind(ns, ~name="swatch", sw);
  Namespace.rebind(ns, ~name="gray", gr);
  Namespace.rebind(ns, ~name="intEd", iv);
  let for_color = Rich_editor.compatible(st, ns, att, ~ty=color);
  Alcotest.(check(int))("two editors expand to Color", 2, List.length(for_color));
  let for_int =
    Rich_editor.compatible(st, ns, att, ~ty=Store.int_type(st));
  Alcotest.(check(int))("one editor expands to Int", 1, List.length(for_int));
  Alcotest.(check(bool))(
    "the Int editor is the one found for Int",
    true,
    switch (for_int) {
    | [p] => Hash.equal(p.Rich_editor.def, iv)
    | _ => false
    },
  );
};

/* Invoke, then reopen. The committed term is `App(Ref(expand), Ref(model))`, so
   its own structure is the provenance record — recovering the model is a
   pattern-match, and it is the EXACT model, not a value-equal reconstruction. */
let test_invoke_and_provenance = () => {
  let (st, ns, _ms, att, _res_ty, res, color) = mk_editor_env();
  let sw = unwrap(Store.ingest_term(st, res(swatch_struct ++ " :> " ++ swatch_sig)));
  Attachment.mark(att, ~aspect=Rich_editor.aspect, sw);
  let p =
    switch (Rich_editor.inspect(st, ns, sw)) {
    | Some(p) => p
    | None => Alcotest.fail("provider not recognized")
    };
  let model = unwrap(Store.ingest_term(st, res("{ r = 10, g = 20, b = 30 }")));
  let inv = unwrap(Rich_editor.invoke(st, p, ~model));
  Alcotest.(check(bool))(
    "the invocation has the expansion type",
    true,
    Hash.equal(unwrap_opt(Store.type_of(st, inv)), color),
  );
  check_rgb(st, ns, inv, ~msg="it evaluates to the model's color", (10, 20, 30));
  /* reopening: the model comes back by structure, byte-identical */
  switch (Rich_editor.provenance(st, p, inv)) {
  | Some(m) =>
    Alcotest.(check(bool))("provenance recovers the exact model", true, Hash.equal(m, model))
  | None => Alcotest.fail("provenance did not recognize its own output")
  };
  /* a term the provider did not make has no provenance for it */
  let alien = unwrap(Store.ingest_term(st, res("{ r = 1, g = 1, b = 1 }")));
  Alcotest.(check(bool))(
    "an unrelated term has no provenance",
    true,
    Rich_editor.provenance(st, p, alien) == None,
  );
};

/* The absorb path: open an editor on a term it did not create, which is also how
   switching between two compatible editors works. */
let test_absorb_and_switch = () => {
  let (st, ns, _ms, att, _res_ty, res, _color) = mk_editor_env();
  let sw = unwrap(Store.ingest_term(st, res(swatch_struct ++ " :> " ++ swatch_sig)));
  let gr = unwrap(Store.ingest_term(st, res(gray_struct ++ " :> " ++ gray_sig)));
  List.iter(h => Attachment.mark(att, ~aspect=Rich_editor.aspect, h), [sw, gr]);
  let get = h =>
    switch (Rich_editor.inspect(st, ns, h)) {
    | Some(p) => p
    | None => Alcotest.fail("provider not recognized")
    };
  let (pw, pg) = (get(sw), get(gr));
  /* a hand-written color, made by no editor at all */
  let alien = unwrap(Store.ingest_term(st, res("{ r = 7, g = 8, b = 9 }")));
  let m1 = unwrap(Rich_editor.absorb_into(st, pw, ~term=alien));
  check_rgb(st, ns, m1, ~msg="the @swatch editor absorbs a foreign term losslessly", (7, 8, 9));
  /* switching to the gray editor: absorb goes through the VALUE, and this one
     is lossy on purpose — it keeps only the red channel */
  let m2 = unwrap(Rich_editor.absorb_into(st, pg, ~term=alien));
  Alcotest.(check(string))(
    "the gray editor's model is one channel",
    "7",
    Eval.to_string(unwrap(Eval.eval_top(st, Node.Ref(m2)))),
  );
  let regray = unwrap(Rich_editor.invoke(st, pg, ~model=m2));
  check_rgb(
    st,
    ns,
    regray,
    ~msg="so re-expanding is NOT the identity — no round-trip law is imposed",
    (7, 7, 7),
  );
};

/* Widget composition: one provider's view CALLS another's, lifted by wmap, and
   stepping the inner @slider updates the correct half of the outer model. */
let test_widget_composition = () => {
  let (st, ns, ms, att, res_ty, res, _color) = mk_editor_env();
  let sw = unwrap(Store.ingest_term(st, res(swatch_struct ++ " :> " ++ swatch_sig)));
  Attachment.mark(att, ~aspect=Rich_editor.aspect, sw);
  Namespace.rebind(ns, ~name="swatch", sw);
  /* the outer model holds two colors; declaring the type mints lo/hi */
  let pair = res_ty("{ lo: Color, hi: Color }");
  Namespace.rebind(ns, ~name="Pair2", pair);
  ignore(ms);
  let pair_sig =
    "sig { type model = Pair2, init: model, view: model -> Widget model, "
    ++ "expand: model -> Pair2, absorb: Pair2 -> model }";
  let pair_struct =
    "struct { type model = Pair2, "
    ++ "init = { lo = { r = 0, g = 0, b = 0 }, hi = { r = 9, g = 9, b = 9 } }, "
    ++ "view = \\m: Pair2. @col [| "
    ++ "@wmap (\\c: Color. { lo = c, hi = m#hi }) (swatch#view m#lo), "
    ++ "@wmap (\\c: Color. { lo = m#lo, hi = c }) (swatch#view m#hi) |], "
    ++ "expand = \\m: Pair2. m, absorb = \\q: Pair2. q }";
  let pr = unwrap(Store.ingest_term(st, res(pair_struct ++ " :> " ++ pair_sig)));
  let p =
    switch (Rich_editor.inspect(st, ns, pr)) {
    | Some(p) => p
    | None => Alcotest.fail("composed provider not recognized")
    };
  let model = unwrap(Rich_editor.fresh_model(st, p));
  let w = unwrap(Rich_editor.render(st, p, ~model));
  /* the rendering is a column of two mapped @swatch views, each itself a column
     of a @row of three sliders plus a preview patch */
  switch (w) {
  | Eval.WCol([Eval.WCol([Eval.WRow(lo_sliders), _]), Eval.WCol(_)]) =>
    Alcotest.(check(int))("the embedded view contributes its 3 sliders", 3, List.length(lo_sliders));
    /* drive the FIRST inner slider: @wmap must land the update in `lo`, not `hi` */
    switch (lo_sliders) {
    | [Eval.WSlider(_, h), ..._] =>
      let m' = unwrap(Rich_editor.step(st, ~handler=h, ~arg=5));
      /* @wmap must land the update in `lo` and leave `hi` untouched */
      Alcotest.(check(int))("lo.r was set", 5, int_at(st, ns, m', ["lo", "r"]));
      Alcotest.(check(int))("lo.g untouched", 0, int_at(st, ns, m', ["lo", "g"]));
      Alcotest.(check(int))("hi.r untouched", 9, int_at(st, ns, m', ["hi", "r"]));
    | _ => Alcotest.fail("expected sliders in the embedded row")
    };
  | _ => Alcotest.fail("unexpected widget shape")
  };
};

/* The two later widgets: a toggle over a Bool, and a pad whose curried handler
   sets both coordinates from one gesture. Plus Div, which interpolation needs. */
let test_toggle_and_pad = () => {
  let (st, ns, _ms, _att, res_ty, res, _color) = mk_editor_env();
  ignore(res_ty("{ x: Int, y: Int }"));
  /* a toggle's model type comes from its handler's codomain, like a slider's */
  let t = unwrap(Store.ingest_term(st, res("@toggle true (\\f: Bool. if f then 1 else 0)")));
  Alcotest.(check(string))(
    "toggle : Widget Int",
    "Widget Int",
    Pretty.ty(~ns=Namespace.create(), ~st, unwrap_opt(Store.type_of(st, t))),
  );
  switch (Eval.eval_top(st, Node.Ref(t))) {
  | Ok(Eval.VWidget(Eval.WToggle(true, h))) =>
    switch (unwrap(Eval.apply_top(st, h, Eval.VBool(false)))) {
    | Eval.VInt(n) => Alcotest.(check(int))("toggle handler runs", 0, n)
    | v => Alcotest.fail("expected Int, got " ++ Eval.to_string(v))
    }
  | Ok(v) => Alcotest.fail("expected a toggle, got " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
  /* a pad's handler is curried Int -> Int -> m; ONE gesture yields ONE model */
  let p =
    unwrap(
      Store.ingest_term(st, res("@pad 1 2 (\\a: Int. \\b: Int. { x = a, y = b })")),
    );
  /* the real namespace, so the record's minted labels print by name */
  Alcotest.(check(string))(
    "pad : Widget { x, y }",
    "Widget { x: Int, y: Int }",
    Pretty.ty(~ns, ~st, unwrap_opt(Store.type_of(st, p))),
  );
  switch (Eval.eval_top(st, Node.Ref(p))) {
  | Ok(Eval.VWidget(Eval.WPad(1, 2, h))) =>
    let m = unwrap(Rich_editor.step2(st, ~handler=h, ~x=7, ~y=9));
    Alcotest.(check(int))("pad set x", 7, int_at(st, ns, m, ["x"]));
    Alcotest.(check(int))("pad set y", 9, int_at(st, ns, m, ["y"]));
  | Ok(v) => Alcotest.fail("expected a pad, got " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
  /* a non-Bool toggle is rejected */
  Alcotest.(check(bool))(
    "toggle over an Int handler is a type error",
    true,
    is_error(Store.ingest_term(st, res("@toggle 1 (\\n: Int. n)"))),
  );
  /* Div, added because interpolation needs it; division by zero is Stuck */
  let d = unwrap(Store.ingest_term(st, res("7 div 2")));
  Alcotest.(check(string))("7 div 2 = 3", "3", Eval.to_string(unwrap(Eval.eval_top(st, Node.Ref(d)))));
  let z = unwrap(Store.ingest_term(st, res("1 div 0")));
  Alcotest.(check(bool))(
    "division by zero is stuck, not a crash",
    true,
    is_error(Eval.eval_top(st, Node.Ref(z))),
  );
};

/* `@wmap` must reindex a pad's CURRIED handler too, not just a slider's. */
let test_wmap_over_pad = () => {
  let (st, ns, _ms, _att, res_ty, res, _color) = mk_editor_env();
  ignore(res_ty("{ x: Int, y: Int }"));
  ignore(res_ty("{ r: Int, g: Int, b: Int }"));
  let w =
    unwrap(
      Store.ingest_term(
        st,
        res(
          "@wmap (\\p: { x: Int, y: Int }. { r = p#x, g = p#y, b = 0 }) "
          ++ "(@pad 1 2 (\\a: Int. \\b: Int. { x = a, y = b }))",
        ),
      ),
    );
  switch (Eval.eval_top(st, Node.Ref(w))) {
  | Ok(Eval.VWidget(Eval.WPad(_, _, h))) =>
    let m = unwrap(Rich_editor.step2(st, ~handler=h, ~x=4, ~y=5));
    /* the pad produced {x,y}; wmap lifted it into {r,g,b} */
    Alcotest.(check(int))("mapped pad -> r", 4, int_at(st, ns, m, ["r"]));
    Alcotest.(check(int))("mapped pad -> g", 5, int_at(st, ns, m, ["g"]));
  | Ok(v) => Alcotest.fail("expected a pad, got " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
};

/* The pretty-printer must emit re-parseable text, because the detail pane's
   "open in editor" affordance round-trips a definition through it. Widget forms
   are the risk: they need their `@` sigils and @swatch needs its annotation. */
let test_source_round_trip = () => {
  let (st, ns, _ms, _att, _res_ty, res, _color) = mk_editor_env();
  let sw = unwrap(Store.ingest_term(st, res(swatch_struct ++ " :> " ++ swatch_sig)));
  Namespace.rebind(ns, ~name="sw", sw);
  let round = h => {
    let node =
      switch (Store.find(st, h)) {
      | Some(Definition.Term(n)) => n
      | _ => Alcotest.fail("not a term")
      };
    let txt = Pretty.term(~ns, ~st, node);
    switch (Parse.parse_expr(txt)) {
    | Error(m) => Alcotest.fail("does not re-parse: " ++ m ++ " -- " ++ txt)
    | Ok(se) =>
      switch (Resolver.resolve(~ctx=[], ~ns, ~st, se)) {
      | Error(m) => Alcotest.fail("does not resolve: " ++ m ++ " -- " ++ txt)
      | Ok(n2) => unwrap(Store.ingest_term(st, n2))
      }
    };
  };
  Alcotest.(check(bool))(
    "a widget-bearing struct round-trips to the SAME hash",
    true,
    Hash.equal(round(sw), sw),
  );
  /* every widget form individually */
  List.iter(
    src => {
      let h = unwrap(Store.ingest_term(st, res(src)));
      Alcotest.(check(bool))(
        "round-trips: " ++ src,
        true,
        Hash.equal(round(h), h),
      );
    },
    [
      "@slider 3 (\\n: Int. n)",
      "@toggle true (\\f: Bool. if f then 1 else 0)",
      "@row [| @slider 1 (\\n: Int. n) |]",
      "@col [| @slider 1 (\\n: Int. n) |]",
      "@wmap (\\n: Int. n + 1) (@slider 1 (\\n: Int. n))",
      "@pad 1 2 (\\a: Int. \\b: Int. a + b)",
      "5 div 2",
    ],
  );
};

/* ---- p19: record update ---- */

/* `{ e with x = v }` desugars to a Let plus a full literal. Pure sugar: no new
   node reaches the store, so the result is hash-identical to writing the literal
   out by hand — which is the property that makes it safe. */
let test_record_update = () => {
  let (st, ns, _ms, _att, res_ty, res, _color) = mk_editor_env();
  ignore(res_ty("{ r: Int, g: Int, b: Int }"));
  let m = unwrap(Store.ingest_term(st, res("{ r = 1, g = 2, b = 3 }")));
  Namespace.rebind(ns, ~name="c", m);
  let updated = unwrap(Store.ingest_term(st, res("{ c with g = 9 }")));
  Alcotest.(check(int))("updated field", 9, int_at(st, ns, updated, ["g"]));
  Alcotest.(check(int))("untouched field r", 1, int_at(st, ns, updated, ["r"]));
  Alcotest.(check(int))("untouched field b", 3, int_at(st, ns, updated, ["b"]));
  /* two fields at once, and the type is unchanged */
  let two = unwrap(Store.ingest_term(st, res("{ c with r = 7, b = 8 }")));
  Alcotest.(check(int))("two updates: r", 7, int_at(st, ns, two, ["r"]));
  Alcotest.(check(int))("two updates: g untouched", 2, int_at(st, ns, two, ["g"]));
  Alcotest.(check(int))("two updates: b", 8, int_at(st, ns, two, ["b"]));
  Alcotest.(check(bool))(
    "the update has the record's type",
    true,
    Hash.equal(
      unwrap_opt(Store.type_of(st, two)),
      unwrap_opt(Store.type_of(st, m)),
    ),
  );
  /* under a binder: this is the shape every editor handler wants */
  let h = unwrap(Store.ingest_term(st, res("\\p: Color. { p with g = 5 }")));
  switch (Eval.eval_top(st, Node.App(Node.Ref(h), Node.Ref(m)))) {
  | Ok(Eval.VRecord(_) as v) =>
    let back = unwrap(Store.ingest_term(st, unwrap(Reify.of_value(~st, v))));
    Alcotest.(check(int))("handler updated g", 5, int_at(st, ns, back, ["g"]));
    Alcotest.(check(int))("handler kept r", 1, int_at(st, ns, back, ["r"]));
  | Ok(v) => Alcotest.fail("expected a record, got " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
  /* a field the record does not have is rejected */
  Alcotest.(check(bool))(
    "unknown field is rejected",
    true,
    switch (Parse.parse_expr("{ c with zzz = 1 }")) {
    | Ok(e) => is_error(Resolver.resolve(~ctx=[], ~ns, ~st, e))
    | Error(_) => true
    },
  );
  /* the same field twice is rejected */
  Alcotest.(check(bool))(
    "duplicate field is rejected",
    true,
    switch (Parse.parse_expr("{ c with g = 1, g = 2 }")) {
    | Ok(e) => is_error(Resolver.resolve(~ctx=[], ~ns, ~st, e))
    | Error(_) => true
    },
  );
  /* updating a non-record is rejected */
  Alcotest.(check(bool))(
    "non-record base is rejected",
    true,
    switch (Parse.parse_expr("{ 1 with g = 2 }")) {
    | Ok(e) => is_error(Resolver.resolve(~ctx=[], ~ns, ~st, e))
    | Error(_) => true
    },
  );
};

/* Strings: literals, escapes, `++`, and the two text widgets. The escaping is
   load-bearing: `Pretty.term` must emit a re-parseable literal (p18's round-trip
   obligation), so quoting lives in one place and is tested through a round trip
   rather than by inspecting the rendered text. */
let test_strings = () => {
  let (st, ns, _ms, _att, res_ty, res, _color) = mk_editor_env();
  let h = unwrap(Store.ingest_term(st, res({|"hello"|})));
  Alcotest.(check(string))(
    "Str is a base type",
    "Str",
    Pretty.ty(~ns, ~st, unwrap_opt(Store.type_of(st, h))),
  );
  Alcotest.(check(string))(
    "a string value renders quoted",
    {|"hello"|},
    Eval.to_string(unwrap(Eval.eval_top(st, Node.Ref(h)))),
  );
  let c = unwrap(Store.ingest_term(st, res({|"a" ++ "b" ++ "c"|})));
  Alcotest.(check(string))(
    "++ concatenates",
    {|"abc"|},
    Eval.to_string(unwrap(Eval.eval_top(st, Node.Ref(c)))),
  );
  /* ++ is typed: no mixing with Int */
  Alcotest.(check(bool))(
    "++ on an Int is a type error",
    true,
    is_error(Store.ingest_term(st, res({|"a" ++ 1|}))),
  );
  /* every escape survives parse -> store -> pretty -> parse, at the same hash */
  let round = src => {
    let h1 = unwrap(Store.ingest_term(st, res(src)));
    let node =
      switch (Store.find(st, h1)) {
      | Some(Definition.Term(n)) => n
      | _ => Alcotest.fail("not a term")
      };
    let txt = Pretty.term(~ns, ~st, node);
    switch (Parse.parse_expr(txt)) {
    | Error(m) => Alcotest.fail("does not re-parse: " ++ m ++ " -- " ++ txt)
    | Ok(se) =>
      let n2 = unwrap(Resolver.resolve(~ctx=[], ~ns, ~st, se));
      Alcotest.(check(bool))(
        "round-trips at the same hash: " ++ src,
        true,
        Hash.equal(unwrap(Store.ingest_term(st, n2)), h1),
      );
    };
  };
  round({|"plain"|});
  round({|"with \"quotes\" inside"|});
  round({|"back\\slash"|});
  round({|"tab\there"|});
  round({|"line\nbreak"|});
  round({|"" ++ "empty"|});
  /* an unknown escape is rejected rather than silently passed through */
  Alcotest.(check(bool))(
    "unknown escape is rejected",
    true,
    switch (Parse.parse_expr({|"bad\q"|})) {
    | Ok(_) => false
    | Error(_) => true
    },
  );
  Alcotest.(check(bool))(
    "unterminated literal is rejected",
    true,
    switch (Parse.parse_expr({|"oops|})) {
    | Ok(_) => false
    | Error(_) => true
    },
  );
  /* the text widgets */
  ignore(res_ty("{ r: Int, g: Int, b: Int }"));
  let lbl = unwrap(Store.ingest_term(st, res({|@label [Int] "caption"|})));
  Alcotest.(check(string))(
    "label : Widget Int",
    "Widget Int",
    Pretty.ty(~ns, ~st, unwrap_opt(Store.type_of(st, lbl))),
  );
  let fld = unwrap(Store.ingest_term(st, res({|@field "abc" (\s: Str. s ++ "!")|})));
  Alcotest.(check(string))(
    "field : Widget Str",
    "Widget Str",
    Pretty.ty(~ns, ~st, unwrap_opt(Store.type_of(st, fld))),
  );
  switch (Eval.eval_top(st, Node.Ref(fld))) {
  | Ok(Eval.VWidget(Eval.WField("abc", handler))) =>
    let m = unwrap(Rich_editor.step_str(st, ~handler, ~arg="zz"));
    Alcotest.(check(string))(
      "the field handler receives the typed text",
      {|"zz!"|},
      Eval.to_string(unwrap(Eval.eval_top(st, Node.Ref(m)))),
    );
  | Ok(v) => Alcotest.fail("expected a field, got " ++ Eval.to_string(v))
  | Error(m) => Alcotest.fail("stuck: " ++ m)
  };
  /* a field whose handler is not Str -> m is rejected */
  Alcotest.(check(bool))(
    "field with an Int handler is a type error",
    true,
    is_error(Store.ingest_term(st, res("@field \"a\" (\\n: Int. n)"))),
  );
};

/* ---- p19: variants ---- */

/* Sum types whose tags are LABELS — the same minted sort records use, cashing in
   design/11's "one label sort serving all of these populations". So a variant is
   Record's twin: canonical by sorted label hash, order-insensitive, and a tag
   name shared with a record field IS the same label. */
let test_variants = () => {
  let (st, ns, ms, _att, res_ty, res, _color) = mk_editor_env();
  let v = res_ty("variant { Yes: Int, No: Str }");
  /* order-insensitive, exactly like Record */
  let v2 = res_ty("variant { No: Str, Yes: Int }");
  Alcotest.(check(bool))("tag order is immaterial", true, Hash.equal(v, v2));
  /* but the payload types still distinguish */
  let v3 = res_ty("variant { Yes: Str, No: Str }");
  Alcotest.(check(bool))("payloads distinguish", false, Hash.equal(v, v3));
  /* a variant is NOT the record with the same labels */
  let r = res_ty("{ Yes: Int, No: Str }");
  Alcotest.(check(bool))("a variant is not a record", false, Hash.equal(v, r));
  Namespace.rebind(ns, ~name="Answer", v);
  ignore(ms);
  /* inject + case */
  let y = unwrap(Store.ingest_term(st, res("inject [Answer] Yes 42")));
  Alcotest.(check(string))(
    "inject has the variant type",
    "Answer",
    Pretty.ty(~ns, ~st, unwrap_opt(Store.type_of(st, y))),
  );
  let n = unwrap(Store.ingest_term(st, res({|inject [Answer] No "nope"|})));
  Namespace.rebind(ns, ~name="y", y);
  Namespace.rebind(ns, ~name="n", n);
  let elim = {|\a: Answer. case a of { Yes k -> k, No s -> 0 - 1 }|};
  let f = unwrap(Store.ingest_term(st, res(elim)));
  Namespace.rebind(ns, ~name="f", f);
  Alcotest.(check(string))("case picks the Yes arm", "42",
    Eval.to_string(unwrap(Eval.eval_top(st, res("f y")))));
  Alcotest.(check(string))("case picks the No arm", "-1",
    Eval.to_string(unwrap(Eval.eval_top(st, res("f n")))));
  /* arm order is immaterial to the stored form */
  let f2 = unwrap(Store.ingest_term(st, res({|\a: Answer. case a of { No s -> 0 - 1, Yes k -> k }|})));
  Alcotest.(check(bool))("case arm order is immaterial", true, Hash.equal(f, f2));
  /* a value renders with its tag name */
  Alcotest.(check(string))(
    "an injected value shows its tag",
    "Yes 42",
    Eval.to_string(
      ~label_name=h => Namespace.name_of(ns, h),
      unwrap(Eval.eval_top(st, Node.Ref(y))),
    ),
  );
  /* exhaustiveness both ways */
  Alcotest.(check(bool))(
    "a missing arm is rejected",
    true,
    is_error(Store.ingest_term(st, res({|\a: Answer. case a of { Yes k -> k }|}))),
  );
  Alcotest.(check(bool))(
    "arms must agree on the result type",
    true,
    is_error(Store.ingest_term(st, res({|\a: Answer. case a of { Yes k -> k, No s -> s }|}))),
  );
  Alcotest.(check(bool))(
    "a tag not in the variant is rejected",
    true,
    is_error(Store.ingest_term(st, res("inject [Answer] No 1"))),
  );
  Alcotest.(check(bool))(
    "case on a non-variant is rejected",
    true,
    is_error(Store.ingest_term(st, res("case 1 of { Yes k -> k, No s -> 0 }"))),
  );
  /* a variant model reifies, so an editor can hold one */
  let vv = unwrap(Eval.eval_top(st, Node.Ref(y)));
  let back = unwrap(Store.ingest_term(st, unwrap(Reify.of_value(~st, vv))));
  Alcotest.(check(bool))("a variant value reifies back to the same term", true, Hash.equal(back, y));
  /* source round-trip through the pretty-printer */
  let node =
    switch (Store.find(st, f)) {
    | Some(Definition.Term(nd)) => nd
    | _ => Alcotest.fail("not a term")
    };
  let txt = Pretty.term(~ns, ~st, node);
  switch (Parse.parse_expr(txt)) {
  | Error(m) => Alcotest.fail("case does not re-parse: " ++ m ++ " -- " ++ txt)
  | Ok(se) =>
    let n2 = unwrap(Resolver.resolve(~ctx=[], ~ns, ~st, se));
    Alcotest.(check(bool))(
      "inject/case round-trip at the same hash",
      true,
      Hash.equal(unwrap(Store.ingest_term(st, n2)), f),
    );
  };
};

/* ---- p19: recursion ---- */

/* `fix` gives term recursion, and the fuel budget is what makes it safe to run
   on every keystroke. Both land together on purpose: recursion without a budget
   would let one divergent definition hang the interface with no way back. */
let test_fix_and_fuel = () => {
  let (st, ns, _ms, _att, _res_ty, res, _color) = mk_editor_env();
  /* the classic: sum 1..n */
  let s =
    unwrap(
      Store.ingest_term(
        st,
        res(
          "fix f: Int -> Int. \\n: Int. if n == 0 then 0 else n + f (n - 1)",
        ),
      ),
    );
  Namespace.rebind(ns, ~name="sum", s);
  Alcotest.(check(string))("recursion computes", "55",
    Eval.to_string(unwrap(Eval.eval_top(st, res("sum 10")))));
  Alcotest.(check(string))("base case", "0",
    Eval.to_string(unwrap(Eval.eval_top(st, res("sum 0")))));
  /* divergence is BOUNDED: this is the property that protects the interface */
  let loop =
    unwrap(
      Store.ingest_term(st, res("fix f: Int -> Int. \\n: Int. f n")),
    );
  Namespace.rebind(ns, ~name="spin", loop);
  switch (Eval.run(~fuel=2000, st, res("spin 1"))) {
  | Eval.Exhausted => Alcotest.(check(bool))("divergence exhausts the budget", true, true)
  | Eval.Value(v) => Alcotest.fail("expected exhaustion, got " ++ Eval.to_string(v))
  | Eval.Stuck_at(m) => Alcotest.fail("expected exhaustion, got stuck: " ++ m)
  | Eval.Too_deep => Alcotest.fail("expected exhaustion, got host-stack overflow")
  };
  /* exhaustion is a DIFFERENT outcome from stuck — a caller may retry with more */
  switch (Eval.run(~fuel=10, st, res("sum 10"))) {
  | Eval.Exhausted =>
    switch (Eval.run(~fuel=100_000, st, res("sum 10"))) {
    | Eval.Value(v) =>
      Alcotest.(check(string))("more fuel succeeds where less exhausted", "55", Eval.to_string(v))
    | _ => Alcotest.fail("expected a value with a large budget")
    }
  | Eval.Value(_) => Alcotest.fail("10 steps should not have been enough")
  | Eval.Stuck_at(m) => Alcotest.fail("expected exhaustion, got stuck: " ++ m)
  | Eval.Too_deep => Alcotest.fail("expected exhaustion, got host-stack overflow")
  };
  /* a non-productive fix is STUCK, not a hang: the knot is forced immediately */
  switch (Eval.run(~fuel=1000, st, res("fix f: Int. f"))) {
  | Eval.Stuck_at(_) => Alcotest.(check(bool))("fix over a non-function is stuck", true, true)
  | Eval.Exhausted => Alcotest.fail("expected stuck, got exhaustion")
  | Eval.Too_deep => Alcotest.fail("expected stuck, got host-stack overflow")
  | Eval.Value(v) => Alcotest.fail("expected stuck, got " ++ Eval.to_string(v))
  };
  /* A very deep recursion must RETURN an outcome, never let an exception escape.
     Uncaught, `Stack_overflow` leaves the caller's DOM event handler dead and the
     interface silently stale — which is exactly what happened in the browser
     before `run` caught it.

     Note what this test can and cannot check. The NATIVE stack is large enough
     that 500_000 levels simply succeed here, so `Too_deep` is unreachable in this
     suite; under js_of_ocaml the JS stack gives out at about depth 2000. That
     asymmetry is why 34 green tests missed the bug and only the browser found it.
     What is checkable natively is that nothing escapes — Alcotest fails the test
     if `run` raises — so that is what this asserts. */
  let deep = "(fix g: Int -> Int. \\k: Int. if k == 0 then 0 else 1 + g (k - 1)) 500000";
  switch (Eval.run(~fuel=100_000_000, st, res(deep))) {
  | Eval.Value(_)
  | Eval.Too_deep
  | Eval.Exhausted =>
    Alcotest.(check(bool))("a very deep recursion returns rather than raising", true, true)
  | Eval.Stuck_at(m) => Alcotest.fail("unexpectedly stuck: " ++ m)
  };
  /* fix is typed: the body must have the declared type */
  Alcotest.(check(bool))(
    "an ill-typed fix body is rejected",
    true,
    is_error(Store.ingest_term(st, res("fix f: Int -> Int. \\n: Int. true"))),
  );
};

/* Isorecursive Mu. The recursive occurrence is TVar(0), so the type is ACYCLIC
   and hashes like any other node — which is exactly why equirecursive types were
   not an option in a content-addressed store. */
let test_mu = () => {
  let (st, ns, _ms, _att, res_ty, res, _color) = mk_editor_env();
  /* a cons-list of Ints, built by hand out of a variant and Mu */
  let nat = res_ty("mu t. variant { Zero: Int, Succ: t }");
  Namespace.rebind(ns, ~name="Nat", nat);
  Alcotest.(check(string))(
    "Mu prints with its binder",
    "Nat",
    Pretty.ty(~ns, ~st, nat),
  );
  /* identical Mu types share a hash (structural, acyclic, content-addressed) */
  let nat2 = res_ty("mu t. variant { Zero: Int, Succ: t }");
  Alcotest.(check(bool))("identical Mu types share a hash", true, Hash.equal(nat, nat2));
  /* fold requires the UNROLLED type; the payload of Succ is Nat itself */
  let zero = unwrap(Store.ingest_term(st, res("fold [Nat] (inject [variant { Zero: Int, Succ: Nat }] Zero 0)")));
  Namespace.rebind(ns, ~name="zero", zero);
  Alcotest.(check(string))("a folded value has the Mu type", "Nat",
    Pretty.ty(~ns, ~st, unwrap_opt(Store.type_of(st, zero))));
  let one =
    unwrap(
      Store.ingest_term(
        st,
        res("fold [Nat] (inject [variant { Zero: Int, Succ: Nat }] Succ zero)"),
      ),
    );
  Namespace.rebind(ns, ~name="one", one);
  /* unfold + case: a recursive function over a recursive type */
  let depth =
    unwrap(
      Store.ingest_term(
        st,
        res(
          "fix f: Nat -> Int. \\n: Nat. case unfold n of { Zero k -> 0, Succ m -> 1 + f m }",
        ),
      ),
    );
  Namespace.rebind(ns, ~name="depth", depth);
  Alcotest.(check(string))("depth zero", "0",
    Eval.to_string(unwrap(Eval.eval_top(st, res("depth zero")))));
  Alcotest.(check(string))("depth one", "1",
    Eval.to_string(unwrap(Eval.eval_top(st, res("depth one")))));
  /* fold over the wrong type is rejected */
  Alcotest.(check(bool))(
    "fold with a non-Mu annotation is rejected",
    true,
    is_error(Store.ingest_term(st, res("fold [Int] 1"))),
  );
  /* unfold of a non-Mu is rejected */
  Alcotest.(check(bool))(
    "unfold of a non-recursive value is rejected",
    true,
    is_error(Store.ingest_term(st, res("unfold 1"))),
  );
  /* Mu is NOT equirecursive: the rolled and unrolled types are different types,
     which is the whole point of the explicit coercions */
  let unrolled = res_ty("variant { Zero: Int, Succ: Nat }");
  Alcotest.(check(bool))(
    "Mu t. B is not the same type as B[Mu t. B/t]",
    false,
    Hash.equal(nat, unrolled),
  );
};

/* ---- p19: can the widget vocabulary live in the store? ----

   p18's biggest stated limit was that a rich editor's `view` is user-authored but
   the widget VOCABULARY is built into the substrate (seven `Node.t` constructors
   and a `Tnode.Widget`). The question p19 exists to answer is whether variants +
   Mu + System-F are enough to move it out. This test is the answer, and it is
   yes — with one caveat that decides whether it is worth doing yet.

   What works: the datatype, its values, a traversal written in arbor, and — the
   part that looked impossible — a fully polymorphic `wmap`.

   What is missing: a way to NAME the datatype as a parameterized type, i.e. a
   type of kind * -> * that can be applied (`Ui a`). `Ui a` is a *parse* error;
   there is no type-application syntax except the built-in prefix constructors
   `List` and `Widget`. So every occurrence must be spelled out inline, and the
   polymorphic `wmap` below costs ~1000 characters instead of ~100. That is a
   missing type-level ALIAS, not missing higher-kinded quantification — note that
   `forall m. mu w. …` is accepted, so the polymorphic type itself is expressible.
   Recorded in the scope doc as the thing to add before the migration is worth
   doing. */
let test_widget_datatype_in_store = () => {
  let (st, ns, ms, _att, res_ty, res, _color) = mk_editor_env();
  ignore(ms);
  let colour = res_ty("{ r: Int, g: Int, b: Int }");
  Namespace.rebind(ns, ~name="Colour", colour);
  /* the widget tree as an ordinary recursive datatype, for one model type */
  let ui = res_ty(
    "mu w. variant { uslider: { at: Int, on: Int -> Colour }, urow: List w }",
  );
  Namespace.rebind(ns, ~name="UiColour", ui);
  let unrolled =
    "variant { uslider: { at: Int, on: Int -> Colour }, urow: List UiColour }";
  ignore(res_ty(unrolled));
  /* values of it */
  let sl =
    unwrap(
      Store.ingest_term(
        st,
        res(
          "fold [UiColour] (inject ["
          ++ unrolled
          ++ "] uslider { at = 5, on = \\n: Int. { r = n, g = 0, b = 0 } })",
        ),
      ),
    );
  Namespace.rebind(ns, ~name="aSlider", sl);
  let row =
    unwrap(
      Store.ingest_term(
        st,
        res("fold [UiColour] (inject [" ++ unrolled ++ "] urow [| aSlider |])"),
      ),
    );
  Namespace.rebind(ns, ~name="aRow", row);
  Alcotest.(check(string))(
    "a widget tree is an ordinary value",
    "UiColour",
    Pretty.ty(~ns, ~st, unwrap_opt(Store.type_of(st, row))),
  );
  /* a traversal over it, written IN ARBOR — this is what the host interpreter
     would otherwise have to be */
  let count =
    unwrap(
      Store.ingest_term(
        st,
        res(
          "fix f: UiColour -> Int. \\w: UiColour. case unfold w of { "
          ++ "uslider r -> 1, "
          ++ "urow ws -> fold ws 0 (\\x: UiColour. \\acc: Int. acc + f x) }",
        ),
      ),
    );
  Namespace.rebind(ns, ~name="countUi", count);
  Alcotest.(check(string))(
    "and it can be consumed by a recursive arbor function",
    "1",
    Eval.to_string(unwrap(Eval.eval_top(st, res("countUi aRow")))),
  );
  /* `Ui a` — naming the datatype and applying it — is not even syntax */
  Alcotest.(check(bool))(
    "a parameterized type cannot be named and applied",
    true,
    switch (Parse.parse_ty("UiColour Colour")) {
    | Ok(_) => false
    | Error(_) => true
    },
  );
  /* but the polymorphic type IS expressible inline, so wmap type-checks */
  let ui_of = m =>
    "mu w. variant { uslider: { at: Int, on: Int -> " ++ m ++ " }, urow: List w }";
  let vb =
    "variant { uslider: { at: Int, on: Int -> b }, urow: List (" ++ ui_of("b") ++ ") }";
  let wmap_src =
    "/\\a. /\\b. \\f: a -> b. fix rec: ("
    ++ ui_of("a")
    ++ ") -> ("
    ++ ui_of("b")
    ++ "). \\w: ("
    ++ ui_of("a")
    ++ "). case unfold w of { "
    ++ "uslider r -> fold ["
    ++ ui_of("b")
    ++ "] (inject ["
    ++ vb
    ++ "] uslider { at = r#at, on = \\n: Int. f (r#on n) }), "
    ++ "urow ws -> fold ["
    ++ ui_of("b")
    ++ "] (inject ["
    ++ vb
    ++ "] urow (fold ws (nil ["
    ++ ui_of("b")
    ++ "]) (\\x: ("
    ++ ui_of("a")
    ++ "). \\acc: List ("
    ++ ui_of("b")
    ++ "). cons (rec x) acc))) }";
  let wmap = unwrap(Store.ingest_term(st, res(wmap_src)));
  Alcotest.(check(bool))(
    "a fully polymorphic wmap type-checks in the store",
    true,
    switch (Store.find(st, unwrap_opt(Store.type_of(st, wmap)))) {
    | Some(Definition.Type(Tnode.Forall(_))) => true
    | _ => false
    },
  );
  /* the caveat, made measurable: the cost of having no type-level alias */
  Alcotest.(check(bool))(
    "and costs ~1000 chars because every occurrence expands inline",
    true,
    String.length(wmap_src) > 800,
  );
};

let () =
  Alcotest.run(
    "p19",
    [
      (
        "primitives",
        [
          Alcotest.test_case("hash determinism", `Quick, test_hash_determinism),
          Alcotest.test_case("mint distinctness", `Quick, test_mint_distinct),
          Alcotest.test_case("mint reproducible", `Quick, test_mint_reproducible),
          Alcotest.test_case("namespace unbind deletes only the name", `Quick, test_unbind),
        ],
      ),
      (
        "abstract-types",
        [
          Alcotest.test_case("counter worked example", `Quick, test_counter),
          Alcotest.test_case(
            "representation change is sound (fresh mint)",
            `Quick,
            test_rep_change_soundness,
          ),
          Alcotest.test_case(
            "operation over multiple abstract types",
            `Quick,
            test_multi_abstract,
          ),
        ],
      ),
      (
        "aspects",
        [
          Alcotest.test_case("test aspect + pass/fail", `Quick, test_aspect),
          Alcotest.test_case("internal (unsealing) test", `Quick, test_internal_test),
        ],
      ),
      (
        "system-f",
        [
          Alcotest.test_case(
            "polymorphic step over two representations",
            `Quick,
            test_systemf,
          ),
        ],
      ),
      (
        "modules",
        [
          Alcotest.test_case(
            "sig rank rule: component order is immaterial",
            `Quick,
            test_sig_rank_rule,
          ),
          Alcotest.test_case(
            "ascription M :> S: witnessing, manifest, width, forgetting",
            `Quick,
            test_ascription,
          ),
          Alcotest.test_case(
            "n-ary open: one gesture, labeled hidden types, generative",
            `Quick,
            test_open_module,
          ),
          Alcotest.test_case(
            "translucency: manifest members stay transparent through open",
            `Quick,
            test_translucent_open,
          ),
          Alcotest.test_case(
            "local open inside a function (scoped, avoidance, mint-free)",
            `Quick,
            test_open_local,
          ),
        ],
      ),
      (
        "records",
        [
          Alcotest.test_case(
            "label sort + record types/literals/projection",
            `Quick,
            test_records,
          ),
          Alcotest.test_case(
            "surface: { x: T } decl mints labels; { x = e } / e#x resolve",
            `Quick,
            test_record_surface,
          ),
        ],
      ),
      (
        "lists",
        [
          Alcotest.test_case(
            "[| ... |] literal sugar + element inference",
            `Quick,
            test_list_literals,
          ),
          Alcotest.test_case("fold sums a spine", `Quick, test_fold),
        ],
      ),
      (
        "rich-editors",
        [
          Alcotest.test_case("widget types, eval, and wmap", `Quick, test_widget_basics),
          Alcotest.test_case("reify: models serialize, functions don't", `Quick, test_reify),
          Alcotest.test_case("provider shape recognition", `Quick, test_provider_inspect),
          Alcotest.test_case(
            "type-directed plural dispatch",
            `Quick,
            test_compatible_dispatch,
          ),
          Alcotest.test_case(
            "invoke + provenance (persistence)",
            `Quick,
            test_invoke_and_provenance,
          ),
          Alcotest.test_case(
            "absorb: foreign terms and editor switching",
            `Quick,
            test_absorb_and_switch,
          ),
          Alcotest.test_case(
            "widget composition via wmap",
            `Quick,
            test_widget_composition,
          ),
          Alcotest.test_case("toggle, pad, and div", `Quick, test_toggle_and_pad),
          Alcotest.test_case("wmap over a curried pad handler", `Quick, test_wmap_over_pad),
          Alcotest.test_case(
            "source round-trips through the pretty-printer",
            `Quick,
            test_source_round_trip,
          ),
        ],
      ),
      (
        "data",
        [
          Alcotest.test_case("record update sugar", `Quick, test_record_update),
          Alcotest.test_case("strings, escapes, and text widgets", `Quick, test_strings),
          Alcotest.test_case("variants: labels as tags", `Quick, test_variants),
        ],
      ),
      (
        "recursion",
        [
          Alcotest.test_case("fix, and the fuel budget", `Quick, test_fix_and_fuel),
          Alcotest.test_case("isorecursive Mu", `Quick, test_mu),
          Alcotest.test_case(
            "a widget vocabulary in the store",
            `Quick,
            test_widget_datatype_in_store,
          ),
        ],
      ),
    ],
  );
