/* The arrows between levels. Each is a function of its input hash (and, for
 * the two linking arrows, the part of a context it uses), memoised in the
 * store and recorded as an edge whether or not it was a cache hit.
 *
 *   text --parse--> cst --strip--> syntax tree --desugar--> named --link[ctx]--> linked --eval--> value
 *                                                \--erase----> erased
 *   linked --instantiate[ctx]--> linked      (an open dependency, filled in)
 *
 * Unchanged from p23 except linking, which now reads a context keyed by
 * requirement path. */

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

let erase = (st, sh) =>
  from_stree(st, ~proc="erase", ~level=Store.L_erased, sh, c =>
    Store.Erased(Erased.of_named(Named.of_stree(c)))
  );

/* ---- linking ---------------------------------------------------------- */

/* Linking is a pure function of (named hash, reduced context). Deciding what
 * goes in the context — reading heads, scopes, collisions, wires — is the
 * view's job (`World.resolve`); by the time `link` runs every decision is a
 * path in the context.
 *
 *   own free x           look up path [x]
 *   x ↦ Term(h)          h's free names y are requirements x/y: look them up
 *                        too, and instantiate h with what they resolved to
 *   x/y ↦ Var(v)         y is left free in h, renamed to v (how a collision is
 *                        left open: v = "x/y")
 *   path absent          the name is left as it is
 *
 * A linked term's free names, through its refs, are one interface: it was
 * linked in one scope, so instantiation fills them by name. */

let context_hash = (st, ctx) => Store.put(st, Store.Context(ctx));

let lookup = (ctx: Context.t, path: Record.path) =>
  Context.find(ctx, Record.path_to_string(path));

/* Rewrite the free names of linked term h, and of everything it refs, by
   `local` (plain names, not paths). A `Term` target is used as given. */
let rec subst_free = (st: Store.t, local: Context.t, h: Hash.t): Hash.t => {
  let fs = Store.free_closure(st, h);
  let used =
    List.filter(
      ((n, t)) =>
        List.mem(n, fs)
        && (
          switch (t) {
          | Context.Var(y) => !String.equal(y, n)
          | Context.Term(_) => true
          }
        ),
      local,
    );
  if (used == []) {
    h;
  } else {
    let key = context_hash(st, used);
    let s =
      run(
        st,
        ~proc="instantiate",
        ~input=h,
        ~key,
        ~ctx={direct: key, reduced: key},
        () =>
        switch (Store.get(st, h)) {
        | Some(Store.Linked(l)) =>
          Store.put(st, Store.Linked(rewrite(st, used, l)))
        | _ => fail(st, Store.L_linked, "instantiate: not a linked term")
        }
      );
    s.output;
  };
}
and rewrite = (st, used, l: Linked.t): Linked.t =>
  switch (l) {
  | Linked.Free(x) =>
    switch (Context.find(used, x)) {
    | Some(Context.Term(h)) => Linked.Ref(h)
    | Some(Context.Var(y)) => Linked.Free(y)
    | None => l
    }
  | Linked.Ref(r) => Linked.Ref(subst_free(st, used, r))
  | Linked.Lam(b) => Linked.Lam(rewrite(st, used, b))
  | Linked.App(f, a) => Linked.App(rewrite(st, used, f), rewrite(st, used, a))
  | Linked.If(c, a, b) =>
    Linked.If(rewrite(st, used, c), rewrite(st, used, a), rewrite(st, used, b))
  | Linked.Bound(_)
  | Linked.Nat(_)
  | Linked.Prim(_) => l
  };

exception Link_error(string);

/* What the requirement at `path` resolves to, with any term instantiated for
   its own requirements below `path`. Terminates: the context is finite and
   every recursive call needs a longer path to be present. */
let rec resolved = (st, ctx, path): option(Context.target) =>
  switch (lookup(ctx, path)) {
  | Some(Context.Term(h)) =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(_)) => Some(Context.Term(fill(st, ctx, path, h)))
    | _ =>
      raise(
        Link_error(
          Record.path_to_string(path) ++ " is bound to " ++ Hash.short(h)
          ++ ", which is not a linked term",
        ),
      )
    }
  | Some(Context.Var(y)) => Some(Context.Var(y))
  | None => None
  }
and fill = (st, ctx, path, h) => {
  let local =
    List.filter_map(
      y =>
        switch (resolved(st, ctx, path @ [y])) {
        | Some(t) => Some((y, t))
        | None => None
        },
      Store.free_closure(st, h),
    );
  subst_free(st, Context.of_list(local), h);
};

let link_named = (st, ctx, n: Named.t): Linked.t => {
  let rec go = (bound, t: Named.t): Linked.t =>
    switch (t) {
    | Named.Var(x) =>
      switch (Erased.index_of(x, bound)) {
      | Some(i) => Linked.Bound(i)
      | None =>
        switch (resolved(st, ctx, [x])) {
        | Some(Context.Term(h)) => Linked.Ref(h)
        | Some(Context.Var(y)) => Linked.Free(y)
        | None => Linked.Free(x)
        }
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
  direct: Context.t,
  reduced: Context.t,
  info: Store.ctx_info,
};

let free_names_of_named = (st, nh) =>
  switch (Store.get(st, nh)) {
  | Some(Store.Named(n)) => Named.free_names(n)
  | _ => []
  };

/* `ctx` must hold only the paths this link resolved (the view builds it that
   way): it is the memo key, so the result cannot depend on anything else. */
let link = (st: Store.t, ctx: Context.t, nh: Hash.t): (step, link_info) => {
  let free = free_names_of_named(st, nh);
  let direct = Context.restrict(ctx, free);
  let info: Store.ctx_info = {
    direct: context_hash(st, direct),
    reduced: context_hash(st, ctx),
  };
  let s =
    run(st, ~proc="link", ~input=nh, ~key=info.reduced, ~ctx=info, () =>
      switch (Store.get(st, nh)) {
      | Some(Store.Named(n)) =>
        switch (link_named(st, ctx, n)) {
        | l => Store.put(st, Store.Linked(l))
        | exception (Link_error(m)) => fail(st, Store.L_linked, m)
        }
      | _ => fail(st, Store.L_linked, "link: input is not a named ast")
      }
    );
  (s, {direct, reduced: ctx, info});
};

/* A link the view refused to run (divergent heads, a cycle). It is stored and
   recorded like any other outcome, keyed by the reason. */
let refuse = (st: Store.t, nh: Hash.t, reason: string): step => {
  let key = Store.put(st, Store.Text(reason));
  run(st, ~proc="link", ~input=nh, ~key, () => fail(st, Store.L_linked, reason));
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
