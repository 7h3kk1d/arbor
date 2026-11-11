/* The arrows between levels. Each is a function of its input hash (and, for
 * the two linking arrows, the part of a context it uses), memoised in the
 * store and recorded as an edge whether or not it was a cache hit.
 *
 *   text --parse--> cst --strip--> syntax tree --desugar--> named
 *        --summarise--> e-summary --link[ctx]--> linked --eval--> value
 *                                 \--shape--> structure
 *                                 \--vars---> varmap
 *   linked --instantiate[ctx]--> linked      (an open dependency, filled in)
 *
 * The linker reads the e-summary, not the named AST: the varmap's keys are
 * exactly the names a context is asked for, and linking is a rewrite of
 * those keys. The structure passes through unchanged. */

type step = {
  output: Hash.t,
  hit: bool,
  failed: bool,
};

let run =
    (st: Store.t, ~proc, ~input, ~key="", ~ctx=?, compute: unit => Hash.t)
    : step => {
  let mkey = (proc, input, key);
  let (output, hit) =
    switch (Hashtbl.find_opt(st.memo, mkey)) {
    | Some(out) =>
      st.hits = st.hits + 1;
      (out, true);
    | None =>
      st.misses = st.misses + 1;
      let out = compute();
      Hashtbl.replace(st.memo, mkey, out);
      (out, false);
    };
  /* recorded on a hit too: the same result reached under a new full context
     is new provenance */
  Store.record(st, {proc, input, ctx, output});
  {output, hit, failed: Store.is_failure(st, output)};
};

let fail = (st, level, msg) => Store.put(st, Store.Failure(level, msg));

let text = (st: Store.t, s: string): Hash.t => Store.put(st, Store.Text(s));

let parse = (st: Store.t, th: Hash.t): step =>
  run(st, ~proc="parse", ~input=th, () =>
    switch (Store.get(st, th)) {
    | Some(Store.Text(s)) =>
      switch (Syntax.parse(s)) {
      | Ok(c) => Store.put(st, Store.Cst(c))
      | Error(({line, col}, m)) =>
        fail(st, Store.L_cst, Printf.sprintf("%d:%d %s", line, col, m))
      }
    | _ => fail(st, Store.L_cst, "parse: input is not text")
    }
  );

let strip = (st: Store.t, ch: Hash.t): step =>
  run(st, ~proc="strip", ~input=ch, () =>
    switch (Store.get(st, ch)) {
    | Some(Store.Cst(c)) => Store.put(st, Store.Stree(Stree.of_cst(c.body)))
    | _ => fail(st, Store.L_stree, "strip: input is not a cst")
    }
  );

let from_stree =
    (st: Store.t, ~proc, ~level, sh: Hash.t, f: Stree.t => Store.obj): step =>
  run(st, ~proc, ~input=sh, () =>
    switch (Store.get(st, sh)) {
    | Some(Store.Stree(c)) => Store.put(st, f(c))
    | _ => fail(st, level, proc ++ ": input is not a syntax tree")
    }
  );

let desugar = (st, sh) =>
  from_stree(st, ~proc="desugar", ~level=Store.L_named, sh, c =>
    Store.Named(Named.of_stree(c))
  );

let summarise = (st: Store.t, nh: Hash.t): step =>
  run(st, ~proc="summarise", ~input=nh, () =>
    switch (Store.get(st, nh)) {
    | Some(Store.Named(n)) => Store.put(st, Store.Esummary(Esummary.summarise(n)))
    | _ => fail(st, Store.L_esummary, "summarise: input is not a named ast")
    }
  );

/* The e-summary's structure on its own: the shape with every name gone. */
let shape = (st: Store.t, eh: Hash.t): step =>
  run(st, ~proc="shape", ~input=eh, () =>
    switch (Store.get(st, eh)) {
    | Some(Store.Esummary(e)) => Store.put(st, Store.Structure(e.structure))
    | _ => fail(st, Store.L_structure, "shape: input is not an e-summary")
    }
  );

/* The e-summary's varmap on its own: which free names, and where. Equal
   e-summaries are exactly equal structure and equal varmap. */
let vars = (st: Store.t, eh: Hash.t): step =>
  run(st, ~proc="vars", ~input=eh, () =>
    switch (Store.get(st, eh)) {
    | Some(Store.Esummary(e)) => Store.put(st, Store.Vars(e.vars))
    | _ => fail(st, Store.L_varmap, "vars: input is not an e-summary")
    }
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
/* `fill` rewrites the keys of a linked e-summary's map: a residual name is
   looked up, a ref is instantiated. The structure is untouched. */
and fill = (st, ctx, ~stack, l: Linked.t): Linked.t => {
  ...l,
  links:
    Varmap.map_keys(
      k =>
        switch (k) {
        | Linked.Free(x) => target(st, ctx, ~stack, x)
        | Linked.Ref(r) => Linked.Ref(instantiate(st, ctx, ~stack, r))
        },
      l.links,
    ),
}
and target = (st, ctx, ~stack, x): Linked.key =>
  switch (Context.find(ctx, x)) {
  | None => Linked.Free(x)
  | Some(Context.Var(y)) => Linked.Free(y)
  | Some(Context.Term(h)) =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(_)) => Linked.Ref(instantiate(st, ctx, ~stack, h))
    | _ =>
      raise(Link_error(x ++ " is bound to " ++ Hash.short(h) ++ ", which is not a linked term"))
    }
  };

/* Linking an e-summary: rewrite every free name to its target. */
let link_summary = (st, ctx, e: Esummary.t): Linked.t => {
  structure: e.structure,
  links: Varmap.map_keys(x => target(st, ctx, ~stack=[], x), e.vars),
};

type link_info = {
  full: Context.t,
  direct: Context.t,
  reduced: Context.t,
  info: Store.ctx_info,
};

let link = (st: Store.t, ctx: Context.t, eh: Hash.t): (step, link_info) => {
  let free =
    switch (Store.get(st, eh)) {
    | Some(Store.Esummary(e)) => Esummary.free_names(e)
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
    run(st, ~proc="link", ~input=eh, ~key=info.reduced, ~ctx=info, () =>
      switch (Store.get(st, eh)) {
      | Some(Store.Esummary(e)) =>
        /* link against the reduced context: the result must not be able to
           depend on anything outside the memo key */
        switch (link_summary(st, reduced, e)) {
        | l => Store.put(st, Store.Linked(l))
        | exception (Link_error(m)) => fail(st, Store.L_linked, m)
        }
      | _ => fail(st, Store.L_linked, "link: input is not an e-summary")
      }
    );
  (s, {full: ctx, direct, reduced, info});
};

/* ---- evaluation ------------------------------------------------------- */

exception Stuck(string);

let fuel_limit = 200_000;

/* Substitute a closed value for index `depth`. Values are closed, so nothing
   in `v` needs shifting. */
let rec subst = (t: Term.t, depth: int, v: Term.t): Term.t =>
  switch (t) {
  | Term.Bound(i) when i == depth => v
  | Term.Bound(i) when i > depth => Term.Bound(i - 1)
  | Term.Lam(b) => Term.Lam(subst(b, depth + 1, v))
  | Term.App(f, a) => Term.App(subst(f, depth, v), subst(a, depth, v))
  | Term.If(c, a, b) =>
    Term.If(subst(c, depth, v), subst(a, depth, v), subst(b, depth, v))
  | _ => t
  };

let binop = (o: Prim.t, a: Term.t, b: Term.t): Term.t =>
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
        "(" ++ Prim.symbol(o) ++ ") applied to " ++ Term.show(a) ++ " and "
        ++ Term.show(b),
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
        switch (ev(st, fuel, Linked.to_term(l))) {
        | v => Store.put(st, Store.Value(v))
        | exception (Stuck(m)) => fail(st, Store.L_value, m)
        | exception Stack_overflow => fail(st, Store.L_value, "stack overflow")
        | exception (Linked.Malformed(m)) => fail(st, Store.L_value, "malformed: " ++ m)
        };
      | free =>
        fail(st, Store.L_value, "open: needs " ++ String.concat(", ", free))
      }
    | _ => fail(st, Store.L_value, "eval: input is not a linked term")
    }
  )
and ev = (st, fuel, t: Term.t): Term.t =>
  switch (t) {
  | Term.Nat(_)
  | Term.Prim(_)
  | Term.Lam(_) => t
  | Term.Bound(i) => raise(Stuck("unbound index " ++ string_of_int(i)))
  | Term.Free(x) => raise(Stuck("free " ++ x))
  | Term.Ref(r) =>
    let s = eval(st, r);
    switch (Store.get(st, s.output)) {
    | Some(Store.Value(v)) => v
    | Some(Store.Failure(_, m)) =>
      raise(Stuck("in " ++ Hash.short(r) ++ ": " ++ m))
    | _ => raise(Stuck("eval of " ++ Hash.short(r) ++ " produced no value"))
    };
  | Term.If(c, a, b) =>
    switch (ev(st, fuel, c)) {
    | Term.Nat(0) => ev(st, fuel, b)
    | Term.Nat(_) => ev(st, fuel, a)
    | v => raise(Stuck("if on " ++ Term.show(v)))
    }
  | Term.App(f, a) =>
    let vf = ev(st, fuel, f);
    let va = ev(st, fuel, a);
    apply(st, fuel, vf, va);
  }
and apply = (st, fuel, vf, va) =>
  switch (vf) {
  | Term.Lam(b) =>
    decr(fuel);
    if (fuel^ <= 0) {
      raise(Stuck("out of fuel"));
    };
    ev(st, fuel, subst(b, 0, va));
  | Term.Prim(Prim.Nil) => raise(Stuck("[] applied to an argument"))
  | Term.Prim(_) => Term.App(vf, va)
  | Term.App(Term.Prim(o), x) => binop(o, x, va)
  | _ => raise(Stuck("applied a non-function: " ++ Term.show(vf)))
  };
