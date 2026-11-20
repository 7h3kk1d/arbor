/* The arrows between levels. Each is a function of its input hash (and, for
 * the two linking arrows, the part of a context it uses), memoised in the
 * store and recorded as an edge whether or not it was a cache hit.
 *
 *   text --parse--> cst --strip--> syntax tree --desugar--> named --link[ctx]--> linked --eval--> value
 *                                                \--erase----> erased
 *   linked --instantiate[ctx]--> linked      (an open dependency, filled in)  */

type step = {
  output: Hash.t,
  hit: bool,
  failed: bool,
};

let run =
    (st: Store.t, ~proc, ~input, ~key="", ~ctx=?, compute: unit => Hash.t)
    : step => {
  let mkey = (proc, input, key);
  let partial =
    switch (Hashtbl.find_opt(st.memo_partial, mkey)) {
    | Some((out, g)) when g == st.generation => Some(out)
    | _ => None
    };
  let (output, hit) =
    switch (Hashtbl.find_opt(st.memo, mkey), partial) {
    | (Some(out), _)
    | (None, Some(out)) =>
      st.hits = st.hits + 1;
      (out, true);
    | (None, None) =>
      st.misses = st.misses + 1;
      let before = st.missing;
      let g = st.generation;
      let out = compute();
      /* a result that depended on an absent object is not a function of
         the input alone: it holds only until one of the absent objects
         arrives (the store's generation moves on) */
      if (st.missing == before) {
        Hashtbl.replace(st.memo, mkey, out);
      } else if (st.generation == g) {
        Hashtbl.replace(st.memo_partial, mkey, (out, g));
      };
      (out, false);
    };
  /* recorded on a hit too: the same result reached under a new full context
     is new provenance */
  Store.record(st, {proc, input, ctx, output});
  {output, hit, failed: Store.is_failure(st, output)};
};

let fail = (st, level, msg) => Store.put(st, Store.Failure(level, msg));

/* An arrow applied to a conflict: map every term of the sum (absent sides
   stay absent) and simplify at the output level. It resolves there when the
   algebra resolves to a term: if one side only reformatted and the other
   changed meaning, the syntax tree is the meaningful change; if both only
   reformatted, it is the base's.

   It never resolves to absence. Whether a name exists is decided at text,
   by the merge: a deletion against an edit stays a conflict at every level,
   however small the edit is above text. So when simplification would leave
   only `∅`, the lifted conflict is kept unsimplified (`+∅ + B' − A'`). */
let lift =
    (st: Store.t, ~level, f: Hash.t => Hash.t, c: Store.conflict): Hash.t => {
  let m = l => List.sort(compare, List.map(Option.map(f), l));
  let mapped: Store.conflict = {adds: m(c.adds), removes: m(c.removes)};
  let c = Store.simplify(mapped);
  switch (Store.resolved(c)) {
  | Some(Some(h)) => h
  | Some(None) => Store.put(st, Store.Conflict(level, mapped))
  | None => Store.put(st, Store.Conflict(level, c))
  };
};

let text = (st: Store.t, s: string): Hash.t => Store.put(st, Store.Text(s));

let rec parse = (st: Store.t, th: Hash.t): step =>
  run(st, ~proc="parse", ~input=th, () =>
    switch (Store.get(st, th)) {
    | Some(Store.Conflict(_, c)) =>
      lift(st, ~level=Store.L_cst, h => parse(st, h).output, c)
    | Some(Store.Text(s)) =>
      switch (Syntax.parse(s)) {
      | Ok(c) => Store.put(st, Store.Cst(c))
      | Error(({line, col}, m)) =>
        fail(st, Store.L_cst, Printf.sprintf("%d:%d %s", line, col, m))
      }
    | None => fail(st, Store.L_cst, "missing " ++ Hash.short(th))
    | _ => fail(st, Store.L_cst, "parse: input is not text")
    }
  );

let rec strip = (st: Store.t, ch: Hash.t): step =>
  run(st, ~proc="strip", ~input=ch, () =>
    switch (Store.get(st, ch)) {
    | Some(Store.Conflict(_, c)) =>
      lift(st, ~level=Store.L_stree, h => strip(st, h).output, c)
    | Some(Store.Cst(c)) => Store.put(st, Store.Stree(Stree.of_cst(c.body)))
    | _ => fail(st, Store.L_stree, "strip: input is not a cst")
    }
  );

let rec from_stree =
    (st: Store.t, ~proc, ~level, sh: Hash.t, f: Stree.t => Store.obj): step =>
  run(st, ~proc, ~input=sh, () =>
    switch (Store.get(st, sh)) {
    | Some(Store.Conflict(_, c)) =>
      lift(st, ~level, h => from_stree(st, ~proc, ~level, h, f).output, c)
    | Some(Store.Stree(c)) => Store.put(st, f(c))
    | _ => fail(st, level, proc ++ ": input is not a syntax tree")
    }
  );

let desugar = (st, sh) =>
  from_stree(st, ~proc="desugar", ~level=Store.L_named, sh, c =>
    Store.Named(Named.of_stree(c))
  );

let erase = (st, sh) =>
  from_stree(st, ~proc="erase", ~level=Store.L_erased, sh, c =>
    Store.Erased(Erased.of_named(Named.of_stree(c)))
  );

/* ---- linking ---------------------------------------------------------- */

exception Link_error(string);

/* closure(ctx, names): the names a link touches, transitively. A name bound
   to a term brings in that term's free names, since the same context will be
   asked to fill them. A rename does not: the new name is left free. */
let closure = (st: Store.t, ctx: Context.t, names: list(string)): list(string) => {
  let rec go = (acc, todo) =>
    switch (todo) {
    | [] => List.rev(acc)
    | [n, ...rest] when List.mem(n, acc) => go(acc, rest)
    | [n, ...rest] =>
      let more =
        switch (Context.find(ctx, n)) {
        | Some(Context.Term(h)) => Store.free_closure(st, h)
        | _ => []
        };
      go([n, ...acc], rest @ more);
    };
  go([], names);
};

let context_hash = (st, ctx) => Store.put(st, Store.Context(ctx));

/* Fill an open linked term's free names from ctx. Every ref is instantiated
   too, so a name means the same thing at every depth: same-named free
   variables from different dependencies unify into one. `stack` detects a
   context entry whose term needs, transitively, the entry itself. */
let rec instantiate =
        (st: Store.t, ctx: Context.t, ~stack: list(Hash.t), h: Hash.t)
        : Hash.t => {
  let used = Context.restrict(ctx, closure(st, ctx, Store.free_closure(st, h)));
  if (used == []) {
    h;
  } else if (List.mem(h, stack)) {
    raise(
      Link_error(
        "cyclic context: " ++ Hash.short(h) ++ " needs itself through "
        ++ String.concat(", ", Context.names(used)),
      ),
    );
  } else {
    let key = context_hash(st, used);
    let s =
      run(
        st,
        ~proc="instantiate",
        ~input=h,
        ~key,
        ~ctx={full: key, direct: key, reduced: key},
        () =>
        switch (Store.get(st, h)) {
        | Some(Store.Linked(l)) =>
          Store.put(
            st,
            Store.Linked(fill(st, ctx, ~stack=[h, ...stack], l)),
          )
        | _ => fail(st, Store.L_linked, "instantiate: not a linked term")
        }
      );
    s.output;
  };
}
/* `fill` rewrites the leaves of a term that is already linked. */
and fill = (st, ctx, ~stack, l: Linked.t): Linked.t =>
  switch (l) {
  | Linked.Free(x) => target(st, ctx, ~stack, x)
  | Linked.Ref(r) => Linked.Ref(instantiate(st, ctx, ~stack, r))
  | Linked.Lam(b) => Linked.Lam(fill(st, ctx, ~stack, b))
  | Linked.App(f, a) =>
    Linked.App(fill(st, ctx, ~stack, f), fill(st, ctx, ~stack, a))
  | Linked.If(c, a, b) =>
    Linked.If(
      fill(st, ctx, ~stack, c),
      fill(st, ctx, ~stack, a),
      fill(st, ctx, ~stack, b),
    )
  | Linked.Bound(_)
  | Linked.Nat(_)
  | Linked.Prim(_) => l
  }
and target = (st, ctx, ~stack, x): Linked.t =>
  switch (Context.find(ctx, x)) {
  | None => Linked.Free(x)
  | Some(Context.Var(y)) => Linked.Free(y)
  | Some(Context.Term(h)) =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(_)) => Linked.Ref(instantiate(st, ctx, ~stack, h))
    | Some(Store.Failure(_, m)) => raise(Link_error(x ++ " fails: " ++ m))
    | _ =>
      raise(Link_error(x ++ " is bound to " ++ Hash.short(h) ++ ", which is not a linked term"))
    }
  };

let link_named = (st, ctx, n: Named.t): Linked.t => {
  let rec go = (bound, t: Named.t): Linked.t =>
    switch (t) {
    | Named.Var(x) =>
      switch (Erased.index_of(x, bound)) {
      | Some(i) => Linked.Bound(i)
      | None => target(st, ctx, ~stack=[], x)
      }
    | Named.Lam(x, b) => Linked.Lam(go([x, ...bound], b))
    | Named.App(f, a) => Linked.App(go(bound, f), go(bound, a))
    | Named.Nat(k) => Linked.Nat(k)
    | Named.Prim(o) => Linked.Prim(o)
    | Named.If(c, a, b) => Linked.If(go(bound, c), go(bound, a), go(bound, b))
    };
  go([], n);
};

type link_info = {
  full: Context.t,
  direct: Context.t,
  reduced: Context.t,
  info: Store.ctx_info,
};

let link = (st: Store.t, ctx: Context.t, nh: Hash.t): (step, link_info) => {
  let free =
    switch (Store.get(st, nh)) {
    | Some(Store.Named(n))
    | Some(Store.Resolved(n))
    | Some(Store.Absolute(n)) => Named.free_names(n)
    | _ => []
    };
  let direct = Context.restrict(ctx, free);
  let reduced = Context.restrict(ctx, closure(st, ctx, free));
  let info: Store.ctx_info = {
    full: context_hash(st, ctx),
    direct: context_hash(st, direct),
    reduced: context_hash(st, reduced),
  };
  let s =
    run(st, ~proc="link", ~input=nh, ~key=info.reduced, ~ctx=info, () =>
      switch (Store.get(st, nh)) {
      | Some(Store.Named(n))
      | Some(Store.Resolved(n))
      | Some(Store.Absolute(n)) =>
        /* link against the reduced context: the result must not be able to
           depend on anything outside the memo key */
        switch (link_named(st, reduced, n)) {
        | l => Store.put(st, Store.Linked(l))
        | exception (Link_error(m)) => fail(st, Store.L_linked, m)
        }
      | Some(Store.Conflict(l, {adds, _})) when List.mem(None, adds) =>
        fail(
          st,
          Store.L_linked,
          "conflict: removed on one side, changed on the other (still at "
          ++ Store.level_name(l) ++ ")",
        )
      | Some(Store.Conflict(l, {adds, _})) =>
        fail(
          st,
          Store.L_linked,
          Printf.sprintf(
            "conflict: %d sides still differ at %s",
            List.length(adds),
            Store.level_name(l),
          ),
        )
      | _ => fail(st, Store.L_linked, "link: input is not a named ast")
      }
    );
  (s, {full: ctx, direct, reduced, info});
};

/* ---- evaluation ------------------------------------------------------- */

exception Stuck(string);

let fuel_limit = 200_000;

/* Substitute a closed value for index `depth`. Values are closed, so nothing
   in `v` needs shifting. */
let rec subst = (t: Linked.t, depth: int, v: Linked.t): Linked.t =>
  switch (t) {
  | Linked.Bound(i) when i == depth => v
  | Linked.Bound(i) when i > depth => Linked.Bound(i - 1)
  | Linked.Lam(b) => Linked.Lam(subst(b, depth + 1, v))
  | Linked.App(f, a) => Linked.App(subst(f, depth, v), subst(a, depth, v))
  | Linked.If(c, a, b) =>
    Linked.If(subst(c, depth, v), subst(a, depth, v), subst(b, depth, v))
  | _ => t
  };

let binop = (o: Prim.t, a: Linked.t, b: Linked.t): Linked.t =>
  switch (o, a, b) {
  | (Prim.Add, Nat(x), Nat(y)) => Nat(x + y)
  | (Prim.Sub, Nat(x), Nat(y)) => Nat(max(0, x - y))
  | (Prim.Mul, Nat(x), Nat(y)) => Nat(x * y)
  | (Prim.Lt, Nat(x), Nat(y)) => Nat(x < y ? 1 : 0)
  | (Prim.Eq, _, _) => Nat(a == b ? 1 : 0)
  | (Prim.Cons, _, _) => App(App(Prim(Prim.Cons), a), b)
  | _ =>
    raise(
      Stuck(
        "(" ++ Prim.symbol(o) ++ ") applied to " ++ Linked.show(a) ++ " and "
        ++ Linked.show(b),
      ),
    )
  };

let rec eval = (st: Store.t, h: Hash.t): step =>
  run(st, ~proc="eval", ~input=h, () =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(l)) =>
      switch (Store.free_closure(st, h)) {
      | [] =>
        let fuel = ref(fuel_limit);
        switch (ev(st, fuel, l)) {
        | v => Store.put(st, Store.Value(v))
        | exception (Stuck(m)) => fail(st, Store.L_value, m)
        | exception Stack_overflow => fail(st, Store.L_value, "stack overflow")
        };
      | free =>
        fail(st, Store.L_value, "open: needs " ++ String.concat(", ", free))
      }
    | _ => fail(st, Store.L_value, "eval: input is not a linked term")
    }
  )
and ev = (st, fuel, t: Linked.t): Linked.t =>
  switch (t) {
  | Linked.Nat(_)
  | Linked.Prim(_)
  | Linked.Lam(_) => t
  | Linked.Bound(i) => raise(Stuck("unbound index " ++ string_of_int(i)))
  | Linked.Free(x) => raise(Stuck("free " ++ x))
  | Linked.Ref(r) =>
    let s = eval(st, r);
    switch (Store.get(st, s.output)) {
    | Some(Store.Value(v)) => v
    | Some(Store.Failure(_, m)) =>
      raise(Stuck("in " ++ Hash.short(r) ++ ": " ++ m))
    | _ => raise(Stuck("eval of " ++ Hash.short(r) ++ " produced no value"))
    };
  | Linked.If(c, a, b) =>
    switch (ev(st, fuel, c)) {
    | Linked.Nat(0) => ev(st, fuel, b)
    | Linked.Nat(_) => ev(st, fuel, a)
    | v => raise(Stuck("if on " ++ Linked.show(v)))
    }
  | Linked.App(f, a) =>
    let vf = ev(st, fuel, f);
    let va = ev(st, fuel, a);
    apply(st, fuel, vf, va);
  }
and apply = (st, fuel, vf, va) =>
  switch (vf) {
  | Linked.Lam(b) =>
    decr(fuel);
    if (fuel^ <= 0) {
      raise(Stuck("out of fuel"));
    };
    ev(st, fuel, subst(b, 0, va));
  | Linked.Prim(Prim.Nil) => raise(Stuck("[] applied to an argument"))
  | Linked.Prim(_) => Linked.App(vf, va)
  | Linked.App(Linked.Prim(o), x) => binop(o, x, va)
  | _ => raise(Stuck("applied a non-function: " ++ Linked.show(vf)))
  };
