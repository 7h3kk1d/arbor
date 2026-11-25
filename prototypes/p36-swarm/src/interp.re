/* A reference interpreter on typed terms, for differential tests only.
 *
 * An environment machine straight over the (marked) linked term: no closure
 * conversion, no code objects. The VM's results should agree with it on
 * every first-order value; closures are compared only as "<fn>". */

exception Out_of_fuel;

type ctx = {
  term_of: Hash.t => option(Linked.t), /* a ref's typed term */
  fuel: ref(int),
};

/* values that may hold functions: kept as v until observed */
type w =
  | W(Value.t)
  | WFn(w => w)
  | WList(list(w))
  | WRecord(list((string, w)))
  | WInj(string, w);

let rec observe = (x: w): Value.t =>
  switch (x) {
  | W(v) => v
  | WFn(_) => Value.Closure({code: "", fn: 0, env: [||], self: false})
  | WList(xs) => Value.List(List.map(observe, xs))
  | WRecord(fs) => Value.record(List.map(((l, x)) => (l, observe(x)), fs))
  | WInj(l, x) => Value.Inj(l, observe(x))
  };

let indet = why => W(Value.Indet(why));

let rec ev = (cx: ctx, env: list(w), t: Linked.t): w =>
  switch (t) {
  | Linked.Bound(i) =>
    switch (List.nth_opt(env, i)) {
    | Some(x) => x
    | None => indet("unbound index")
    }
  | Linked.Free(x) => indet("unbound " ++ x)
  | Linked.Ref(h) =>
    switch (cx.term_of(h)) {
    | Some(t) => ev(cx, [], t)
    | None => indet("no term " ++ Hash.short(h))
    }
  | Linked.Nat(n) => W(Value.Nat(n))
  | Linked.Bool(b) => W(Value.Bool(b))
  | Linked.Text(s) => W(Value.Text(s))
  | Linked.Nil => WList([])
  | Linked.Prim(o) =>
    WFn(a => WFn(b => W(Vm.prim(o, observe(a), observe(b)))))
  | Linked.Lam(_, b) => WFn(x => ev(cx, [x, ...env], b))
  | Linked.App(f, a) =>
    let fv = ev(cx, env, f);
    let av = ev(cx, env, a);
    apply(cx, fv, av);
  | Linked.TLam(b)
  | Linked.Gen(_, b)
  | Linked.TApp(b, _)
  | Linked.Asc(b, _)
  | Linked.Seal(b, _) => ev(cx, env, b)
  | Linked.Cons(a, b) =>
    let x = ev(cx, env, a);
    switch (ev(cx, env, b)) {
    | WList(xs) => WList([x, ...xs])
    | W(Value.List(vs)) => WList([x, ...List.map(v => W(v), vs)])
    | W(Value.Indet(w)) => indet(w)
    | v => indet(":: onto " ++ Value.show(observe(v)))
    };
  | Linked.If(c, a, b) =>
    switch (ev(cx, env, c)) {
    | W(Value.Bool(true)) => ev(cx, env, a)
    | W(Value.Bool(false)) => ev(cx, env, b)
    | W(Value.Indet(w)) => indet(w)
    | v => indet("if on " ++ Value.show(observe(v)))
    }
  | Linked.Let(e, b)
  | Linked.Open(e, b) =>
    let x = ev(cx, env, e);
    ev(cx, [x, ...env], b);
  | Linked.LetRec(_, e, b) =>
    let cell = ref(indet("let rec: not a function"));
    let self = WFn(x => apply(cx, cell^, x));
    let x =
      switch (Code.erased_head(e)) {
      | Linked.Lam(_) => ev(cx, [self, ...env], e)
      | _ => ev(cx, [indet("let rec: not a function"), ...env], e)
      };
    cell := x;
    ev(cx, [x, ...env], b);
  | Linked.Record(fs) => WRecord(dedup(List.map(((l, e)) => (l, ev(cx, env, e)), fs)))
  | Linked.Proj(Linked.Ref(h), l) when ctor_arity(cx, h, l) != None =>
    let n = Option.get(ctor_arity(cx, h, l));
    let rec collect = (k, acc) =>
      k == 0
        ? WInj(l, WRecord(List.mapi((i, x) => ("_" ++ string_of_int(i), x), List.rev(acc))))
        : WFn(x => collect(k - 1, [x, ...acc]));
    collect(n, []);
  | Linked.Proj(e, l) =>
    switch (ev(cx, env, e)) {
    | WRecord(fs) =>
      switch (List.assoc_opt(l, fs)) {
      | Some(x) => x
      | None => indet("no field " ++ l)
      }
    | W(Value.Record(fs)) =>
      switch (List.assoc_opt(l, fs)) {
      | Some(v) => W(v)
      | None => indet("no field " ++ l)
      }
    | W(Value.Indet(w)) => indet(w)
    | v => indet("." ++ l ++ " of " ++ Value.show(observe(v)))
    }
  | Linked.Inj(l, e) => WInj(l, ev(cx, env, e))
  | Linked.Case(s, arms) =>
    let sv = ev(cx, env, s);
    switch (sv) {
    | WInj(l, x) =>
      switch (List.assoc_opt(l, arms), List.assoc_opt("_", arms)) {
      | (Some(b), _) => ev(cx, [x, ...env], b)
      | (None, Some(b)) => ev(cx, [sv, ...env], b)
      | (None, None) => indet("no arm for `" ++ l)
      }
    | W(Value.Inj(l, v)) =>
      switch (List.assoc_opt(l, arms), List.assoc_opt("_", arms)) {
      | (Some(b), _) => ev(cx, [W(v), ...env], b)
      | (None, Some(b)) => ev(cx, [sv, ...env], b)
      | (None, None) => indet("no arm for `" ++ l)
      }
    | W(Value.Indet(w)) => indet(w)
    | v => indet("case on " ++ Value.show(observe(v)))
    }
  | Linked.ListCase(s, n, c) =>
    switch (ev(cx, env, s)) {
    | WList([]) => ev(cx, env, n)
    | WList([x, ...xs]) => ev(cx, [WList(xs), x, ...env], c)
    | W(Value.List([])) => ev(cx, env, n)
    | W(Value.List([v, ...vs])) => ev(cx, [W(Value.List(vs)), W(v), ...env], c)
    | W(Value.Indet(w)) => indet(w)
    | v => indet("list case on " ++ Value.show(observe(v)))
    }
  | Linked.Struct(ms) =>
    let (_, fields) =
      List.fold_left(
        ((env, fs), m) =>
          switch (m) {
          | Linked.MVal(x, e) =>
            let v = ev(cx, env, e);
            ([v, ...env], fs @ [(x, v)]);
          | Linked.MType(_) => (env, fs)
          },
        (env, []),
        ms,
      );
    WRecord(dedup(fields));
  | Linked.Hole(h) => indet(Linked.show_hole(h))
  | Linked.Mark(m, _) => indet(Linked.show_mark(m))
  /* p32: checks, as the VM makes them (no code object here: code is "") */
  | Linked.Expect(k, Linked.App(Linked.App(eq, a), b)) when Code.erased_head(eq) == Linked.Prim(Prim.Eq) =>
    let av = observe(ev(cx, env, a));
    let bv = observe(ev(cx, env, b));
    W(Vm.expect_eq("", k, av, bv))
  | Linked.Expect(k, e) => W(Vm.expect_bool("", k, observe(ev(cx, env, e))))
  /* p33 */
  | Linked.Decl(_)
  | Linked.Alias(_) => W(Value.TypeV)
  | Linked.Update(e, fs) =>
    let r = ev(cx, env, e);
    let vs = List.map(((l, x)) => (l, ev(cx, env, x)), fs);
    switch (r) {
    | WRecord(old) => WRecord(dedup(old @ vs))
    | W(Value.Record(old)) => WRecord(dedup(List.map(((l, v)) => (l, W(v)), old) @ vs))
    | W(Value.Indet(w)) => indet(w)
    | v => indet("update of " ++ Value.show(observe(v)))
    };
  | Linked.Builtin(b) =>
    switch (Builtins.arity(b)) {
    | Some(n) =>
      let rec collect = (k, acc) =>
        k == 0 ? W(Builtins.eval(b, List.rev_map(observe, acc))) : WFn(x => collect(k - 1, [x, ...acc]));
      collect(n, []);
    | None => indet("no built-in #" ++ b)
    }
  }

and ctor_arity = (cx, h, l) =>
  switch (cx.term_of(h)) {
  | Some(Linked.Decl(_, ctors)) => Option.map(List.length, List.assoc_opt(l, ctors))
  | _ => None
  }

and apply = (cx, f, x) =>
  switch (f) {
  | WFn(g) =>
    decr(cx.fuel);
    if (cx.fuel^ <= 0) {
      raise(Out_of_fuel);
    };
    g(x);
  | W(Value.Indet(w)) => indet(w)
  | v => indet("applied " ++ Value.show(observe(v)) ++ ", not a function")
  }

and dedup = fs =>
  List.sort(
    ((a, _), (b, _)) => String.compare(a, b),
    List.fold_left((acc, (l, v)) => [(l, v), ...List.remove_assoc(l, acc)], [], fs),
  );

let run = (~term_of, ~fuel=200_000, t: Linked.t): result(Value.t, string) =>
  switch (ev({term_of: h => Option.map(Linked.runnable, term_of(h)), fuel: ref(fuel)}, [], Linked.runnable(t))) {
  | x => Ok(observe(x))
  | exception Out_of_fuel => Error("out of fuel")
  | exception Stack_overflow => Error("stack overflow")
  };
