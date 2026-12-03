/* The arrows between levels. Each is a function of its input hash (and, for
 * the two linking arrows, the part of a context it uses), memoised in the
 * store and recorded as an edge whether or not it was a cache hit.
 *
 *   text --parse--> cst --strip--> syntax tree --desugar--> named --link[ctx]--> linked
 *   linked --type--> typed --compile--> code --run--> value              (p31)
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
  /* gnome-dig: missed here, asked of the cache that outlives the run; kept
     only if its output can be had */
  let _remembered: option(Hash.t) =
    switch (Hashtbl.find_opt(st.memo, mkey), partial, st.backing) {
    | (None, None, Some(b)) =>
      switch (b.b_memo(mkey)) {
      | Some(out) when Store.get(st, out) != None =>
        Hashtbl.replace(st.memo, mkey, out);
        Hashtbl.replace(st.from_backing, mkey, ());
        Some(out);
      | _ => None
      }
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
    switch (Named.of_stree(c)) {
    | n => Store.Named(n)
    | exception (Named.Desugar(m)) => Store.Failure(Store.L_named, m)
    /* p33: a desugaring bug is a failed term, not a crash */
    | exception Not_found => Store.Failure(Store.L_named, "desugar: internal error (Not_found)")
    | exception (Invalid_argument(m) | Failure(m)) => Store.Failure(Store.L_named, "desugar: " ++ m)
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
/* `fill` rewrites the leaves of a term that is already linked: free names
   and the heads of module paths in its types. */
and fill = (st, ctx, ~stack, l: Linked.t): Linked.t =>
  switch (l) {
  | Linked.Free(x) => target(st, ctx, ~stack, x)
  | Linked.Ref(r) => Linked.Ref(instantiate(st, ctx, ~stack, r))
  | _ => Linked.map_kids(fill(st, ctx, ~stack), fill_ty(st, ctx, ~stack), l)
  }
and fill_ty = (st, ctx, ~stack, a: Ty.t): Ty.t =>
  Ty.map_heads(
    fun
    | Ty.HFree(x) => head_target(st, ctx, ~stack, x)
    | Ty.HRef(r) => Ty.Path(Ty.HRef(instantiate(st, ctx, ~stack, r)), "")
    | h => Ty.Path(h, ""),
    a,
  )
/* what a free name links to. p31: a name bound to a term that failed is a
   hole at the use site, not a failure of the whole term */
and target = (st, ctx, ~stack, x): Linked.t =>
  switch (Context.find(ctx, x)) {
  | None => Linked.Free(x)
  | Some(Context.Var(y)) => Linked.Free(y)
  | Some(Context.Term(h)) =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(_)) => Linked.Ref(instantiate(st, ctx, ~stack, h))
    | Some(Store.Failure(_, m)) => Linked.Hole(Linked.HBroken(x, m))
    | _ => Linked.Hole(Linked.HBroken(x, "bound to " ++ Hash.short(h) ++ ", not a linked term"))
    }
  }
/* the same for a module name in a type: a path head (the label is filled in
   by `Ty.map_heads`) */
and head_target = (st, ctx, ~stack, x): Ty.t =>
  switch (Context.find(ctx, x)) {
  | None => Ty.Path(Ty.HFree(x), "")
  | Some(Context.Var(y)) => Ty.Path(Ty.HFree(y), "")
  | Some(Context.Term(h)) =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(_)) => Ty.Path(Ty.HRef(instantiate(st, ctx, ~stack, h)), "")
    | Some(Store.Failure(_, m)) => Ty.Bad(x ++ " (" ++ m ++ ")")
    | _ => Ty.Bad(x)
    }
  };

/* ---- named -> linked ----------------------------------------------------- */

/* term binders: an ordinary variable, or a module opened with `open … as M`
   (also a variable, and the head of the paths M.t) */
type tbind =
  | BVar(string)
  | BOpen(string);

/* type names in scope: a type variable (forall, /\, a sig's opaque
   component), or an alias inlined where it is used (a struct's or sig's
   manifest type member) */
type tyname =
  | TVarB(string)
  | TAlias(string, Ty.t)
  | TRecB(string); /* p33: inside a declaration, its own name */

let rec index_where = (p, i, xs) =>
  switch (xs) {
  | [] => None
  | [x, ...rest] => p(x) ? Some((i, x)) : index_where(p, i + 1, rest)
  };

/* the binders inside (before) the first binding of m, and the rest */
let split_at = (env, m) => {
  let rec go = (acc, xs) =>
    switch (xs) {
    | [] => (List.rev(acc), [])
    | [(BVar(y) | BOpen(y)) as b, ...rest] when y == m => (List.rev(acc), [b, ...rest])
    | [b, ...rest] => go([b, ...acc], rest)
    };
  go([], env);
};

let link_ty = (st, ctx, env: list(tbind), tenv: list(tyname), a: Named.ty): Ty.t => {
  /* p33: a type name: a variable, an alias, the declaration being
     declared, a built-in, or a declared type reached like any name (a
     path down, or wired) and applied to its arguments */
  let rec named_type = (tenv, x, args: list(Ty.t)): Ty.t => {
    let rec find = (vars, tenv) =>
      switch (tenv) {
      | [] => None
      | [TVarB(y), ..._] when y == x => Some(Ty.Var(vars))
      | [TAlias(y, t), ..._] when y == x => Some(Ty.shift(vars, t))
      | [TRecB(y), ..._] when y == x => Some(Ty.Data(Ty.HRec, []))
      | [TVarB(_), ...rest] => find(vars + 1, rest)
      | [TAlias(_) | TRecB(_), ...rest] => find(vars, rest)
      };
    switch (find(0, tenv), x, args) {
    | (Some(Ty.Data(h, [])), _, _) => Ty.Data(h, args)
    | (Some(t), _, []) => t
    /* p37: a sig's abstract type constructor applied inside the sig
       (`map k v`: its rank var), or a parametric manifest (a Fun) */
    | (Some((Ty.Var(_) | Ty.Fun(_)) as t), _, _) => Ty.ap(t, args)
    | (Some(_), _, _) => Ty.Bad(x ++ " (a type variable takes no arguments)")
    /* p31: numbers are integers (the constructor keeps its old name) */
    | (None, "Int", []) => Ty.Nat
    | (None, "Float", []) => Ty.Float
    | (None, "Floats", []) => Ty.Floats
    | (None, "Ints", []) => Ty.Ints
    | (None, "Bool", []) => Ty.Bool
    | (None, "Text", []) => Ty.Text
    | (None, "Test", []) => Ty.Test /* p32 */
    | (None, ("Int" | "Float" | "Floats" | "Ints" | "Bool" | "Text" | "Test"), _) => Ty.Bad(x ++ " (takes no arguments)")
    | (None, _, _) =>
      switch (head_target(st, ctx, ~stack=[], x)) {
      | Ty.Path(h, _) => Ty.Data(h, args)
      | t => t
      }
    };
  }
  /* `M.l`: a path through an opened module, or a module reached by name */
  and path = (m, l): Ty.t =>
      switch (
        index_where(
          fun
          | BVar(y)
          | BOpen(y) => y == m,
          0,
          env,
        )
      ) {
      | Some((_, BOpen(_))) =>
        let opens_before =
          List.length(
            List.filter(
              fun
              | BOpen(_) => true
              | _ => false,
              fst(split_at(env, m)),
            ),
          );
        Ty.Path(Ty.HOpen(opens_before), l);
      | Some((_, BVar(_))) => Ty.Bad(m ++ "." ++ l ++ " (open " ++ m ++ " first)")
      | None =>
        switch (head_target(st, ctx, ~stack=[], m)) {
        | Ty.Path(h, _) => Ty.Path(h, l)
        | t => t
        }
      }
  /* p37: `type map k v = body`: a type function, the last parameter
     innermost (Var 0); no parameters: the body itself */
  and fun_of = (tenv, ps, a) =>
    switch (ps) {
    | [] => go(tenv, a)
    | _ => Ty.Fun(List.length(ps), go(List.rev_map(p => TVarB(p), ps) @ tenv, a))
    }
  and go = (tenv, a: Named.ty): Ty.t =>
    switch (a) {
    | Named.TName(x) => named_type(tenv, x, [])
    | Named.TCon(x, args) => named_type(tenv, x, List.map(go(tenv), args))
    | Named.TPath(m, l) => path(m, l)
    /* p37: `M.map k v`, an abstract type constructor applied */
    | Named.TPathCon(m, l, args) => Ty.ap(path(m, l), List.map(go(tenv), args))
    | Named.TUnknown => Ty.Unknown
    | Named.TArrow(a, b) => Ty.Arrow(go(tenv, a), go(tenv, b))
    | Named.TList(a) => Ty.List(go(tenv, a))
    | Named.TRecord(fs) => Ty.Record(Ty.sort_fields(List.map(((l, a)) => (l, go(tenv, a)), fs)))
    | Named.TVariant(fs) => Ty.Variant(Ty.sort_fields(List.map(((l, a)) => (l, go(tenv, a)), fs)))
    | Named.TForall(v, b) => Ty.Forall(go([TVarB(v), ...tenv], b))
    | Named.TSig(cs) =>
      /* opaques bind by rank (label order): rank 0 innermost */
      let opaque_labels =
        List.sort(
          String.compare,
          List.filter_map(
            ((l, c)) =>
              switch (c) {
              | Named.SOpaque(_) => Some(l)
              | _ => None
              },
            cs,
          ),
        );
      let inner = List.map(l => TVarB(l), opaque_labels) @ tenv;
      /* manifests are visible to the components written after them */
      let (_, comps) =
        List.fold_left(
          ((tenv, acc), (l, c)) =>
            switch (c) {
            | Named.SOpaque(ps) => (tenv, [(l, Ty.Opaque(List.length(ps))), ...acc])
            | Named.SManifest(ps, a) =>
              let a' = fun_of(tenv, ps, a);
              ([TAlias(l, a'), ...tenv], [(l, Ty.Manifest(a')), ...acc]);
            | Named.SVal(a) => (tenv, [(l, Ty.Val(go(tenv, a))), ...acc])
            },
          (inner, []),
          cs,
        );
      Ty.Sig(Ty.sort_fields(List.rev(comps)));
    };
  go(tenv, a);
}
let link_named = (st, ctx, n: Named.t): Linked.t => {
  let rec go = (env: list(tbind), tenv: list(tyname), t: Named.t): Linked.t => {
    let ty = link_ty(st, ctx, env, tenv);
    let go' = go(env, tenv);
    let var = x => [BVar(x), ...env];
    switch (t) {
    | Named.Var(x) =>
      switch (
        index_where(
          fun
          | BVar(y)
          | BOpen(y) => y == x,
          0,
          env,
        )
      ) {
      | Some((i, _)) => Linked.Bound(i)
      | None => target(st, ctx, ~stack=[], x)
      }
    /* p37: a parameter annotated with a sig, or with a named type (which
       may be an alias of a sig), binds a module (a functor's): its abstract
       types are paths through it, as an opened module's are. The checker
       decides the same way, with Ty.module_binder on this annotation. */
    | Named.Lam(x, Some(a), b) =>
      let a = ty(a);
      Linked.Lam(Some(a), go(Ty.module_binder(a) ? [BOpen(x), ...env] : var(x), tenv, b));
    | Named.Lam(x, a, b) => Linked.Lam(Option.map(ty, a), go(var(x), tenv, b))
    | Named.App(f, a) => Linked.App(go'(f), go'(a))
    | Named.TLam(v, b) => Linked.TLam(go(env, [TVarB(v), ...tenv], b))
    | Named.TApp(e, a) => Linked.TApp(go'(e), ty(a))
    | Named.Nat(k) => Linked.Nat(k)
    | Named.Bool(b) => Linked.Bool(b)
    | Named.Text(s) => Linked.Text(s)
    | Named.Prim(o) => Linked.Prim(o)
    | Named.Nil => Linked.Nil
    | Named.Cons(a, b) => Linked.Cons(go'(a), go'(b))
    | Named.If(c, a, b) => Linked.If(go'(c), go'(a), go'(b))
    | Named.Let(x, e, b) => Linked.Let(go'(e), go(var(x), tenv, b))
    | Named.LetRec(x, a, e, b) =>
      Linked.LetRec(ty(a), go(var(x), tenv, e), go(var(x), tenv, b))
    | Named.Asc(e, a) => Linked.Asc(go'(e), ty(a))
    | Named.Record(fs) => Linked.Record(List.map(((l, e)) => (l, go'(e)), fs))
    | Named.Proj(e, l) => Linked.Proj(go'(e), l)
    | Named.Inj(l, e) => Linked.Inj(l, go'(e))
    | Named.Case(s, arms) =>
      Linked.Case(go'(s), List.map(((l, x, b)) => (l, go(var(x), tenv, b)), arms))
    | Named.ListCase(s, n, (x, xs, c)) =>
      Linked.ListCase(go'(s), go'(n), go([BVar(xs), BVar(x), ...env], tenv, c))
    | Named.Struct(ms) =>
      let (_, _, ms') =
        List.fold_left(
          ((env, tenv, acc), m) =>
            switch (m) {
            | Named.MType(x, ps, a) =>
              /* p37: `type map k v = …` is a type function */
              let a' =
                ps == []
                  ? link_ty(st, ctx, env, tenv, a)
                  : Ty.Fun(List.length(ps), link_ty(st, ctx, env, List.rev_map(p => TVarB(p), ps) @ tenv, a));
              (env, [TAlias(x, a'), ...tenv], [Linked.MType(x, a'), ...acc]);
            | Named.MVal(x, e) => ([BVar(x), ...env], tenv, [Linked.MVal(x, go(env, tenv, e)), ...acc])
            },
          (env, tenv, []),
          ms,
        );
      Linked.Struct(List.rev(ms'));
    | Named.Seal(e, a) => Linked.Seal(go'(e), ty(a))
    | Named.Open(e, m, b) => Linked.Open(go'(e), go([BOpen(m), ...env], tenv, b))
    | Named.Hole => Linked.Hole(Linked.HEmpty)
    | Named.Expect(k, e) => Linked.Expect(k, go'(e))
    /* p33: parameters are Var(n-1)..Var(0) in order; the declaration's own
       name is Data(HRec, …); constructors sorted by name, so the order
       they are written in does not change the hash */
    | Named.Alias(self, params, body) =>
      let tenv' = List.rev_map(v => TVarB(v), params) @ [TRecB(self), ...tenv];
      Linked.Alias(List.length(params), link_ty(st, ctx, env, tenv', body));
    | Named.Decl(self, params, ctors) =>
      let tenv' = List.rev_map(v => TVarB(v), params) @ [TRecB(self), ...tenv];
      Linked.Decl(
        List.length(params),
        List.sort(
          ((a, _), (b, _)) => String.compare(a, b),
          List.map(((c, fs)) => (c, List.map(link_ty(st, ctx, env, tenv'), fs)), ctors),
        ),
      );
    | Named.Update(e, fs) => Linked.Update(go'(e), List.map(((l, e)) => (l, go'(e)), fs))
    | Named.Builtin(b) => Linked.Builtin(b)
    };
  };
  go([], [], n);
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
    | Some(Store.Resolved(n)) => Named.free_names(n)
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
      | Some(Store.Resolved(n)) =>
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

/* ---- typed, code, value ---------------------------------------------------

   Each is a function of one hash, memoised: a ref's type, code and value are
   computed once per hash and shared by every term that reaches it. */

/* p33: the declaration a (wired) hash holds, if it is one */
let decl_of = (st, r): option(Check.decl) =>
  switch (Store.get(st, r)) {
  | Some(Store.Linked(Linked.Decl(n, cs))) => Some((n, cs))
  | _ => None
  };

/* p36: the alias a (wired) hash holds, if it is one */
let alias_of = (st, r): option((int, Ty.t)) =>
  switch (Store.get(st, r)) {
  | Some(Store.Linked(Linked.Alias(n, body))) => Some((n, body))
  | _ => None
  };

let rec typecheck = (st: Store.t, h: Hash.t): step =>
  run(st, ~proc="type", ~input=h, () =>
    switch (Store.get(st, h)) {
    | Some(Store.Linked(l)) =>
      let (m, ty) = Check.term({type_of: r => type_of(st, r), decl_of: r => decl_of(st, r), alias_of: r => alias_of(st, r)}, l);
      Store.put(st, Store.Typed(m, ty));
    | Some(Store.Failure(_)) => h
    | _ => fail(st, Store.L_typed, "type: input is not a linked term")
    }
  )
and type_of = (st, r): Ty.t =>
  switch (Store.get(st, typecheck(st, r).output)) {
  | Some(Store.Typed(_, ty)) => ty
  | _ => Ty.Unknown
  };

let rec compile = (st: Store.t, th: Hash.t): step =>
  run(st, ~proc="compile", ~input=th, () =>
    switch (Store.get(st, th)) {
    | Some(Store.Typed(m, _)) =>
      Store.put(
        st,
        Store.Code(
          Code.compile(
            ~global=r => code_of_linked(st, r),
            ~ctor=(r, l) => Option.bind(decl_of(st, r), ((_, cs)) => Option.map(List.length, List.assoc_opt(l, cs))),
            m,
          ),
        ),
      )
    | Some(Store.Failure(_)) => th
    | _ => fail(st, Store.L_code, "compile: input is not a typed term")
    }
  )
and code_of_linked = (st, r) => compile(st, typecheck(st, r).output).output;

/* p31: steps (applications) a value may take; part of the value level's
   cache key, so changing it never reuses a result computed under another */
let fuel_limit = ref(10_000_000);

/* code -> value: run on the VM. Every global is run once (memoised). */
let rec exec = (st: Store.t, ch: Hash.t): step =>
  run(st, ~proc="run/" ++ string_of_int(fuel_limit^), ~input=ch, () =>
    switch (Store.get(st, ch)) {
    | Some(Store.Code(c)) =>
      let cx = vm_ctx(st);
      /* gnome-dig: P37_SLOW=SECONDS names each run that took longer (stderr) */
      let t0 = Sys.time();
      let slow = () =>
        switch (Option.bind(Sys.getenv_opt("P37_SLOW"), float_of_string_opt)) {
        | Some(lim) when Sys.time() -. t0 >= lim =>
          prerr_endline(Printf.sprintf("slow run: %s %.1f s (fuel left %d)", Hash.short(ch), Sys.time() -. t0, cx.fuel^))
        | _ => ()
        };
      switch (Vm.run(cx, ch, c)) {
      | v =>
        slow();
        Store.put(st, Store.Value(v))
      | exception Vm.Out_of_fuel =>
        slow();
        fail(st, Store.L_value, "out of fuel")
      | exception Stack_overflow => fail(st, Store.L_value, "stack overflow")
      };
    | Some(Store.Failure(_)) => ch
    | _ => fail(st, Store.L_value, "run: input is not code")
    }
  )

/* p34: the VM's view of a store: code by hash, every global's value
   (memoised), and a fresh budget */
/* gnome-dig: one cache of looked-up code and globals per store (the last
   store asked about, by physical equality), shared by every ctx made for it;
   each ctx still gets a fresh budget. A global's value depends on the fuel
   limit, so a change of limit starts a new cache. */
and ctx_cache: ref(option((Store.t, int, Vm.cache))) = ref(None)
and vm_ctx = (st: Store.t): Vm.ctx => {
  cache:
    switch (ctx_cache^) {
    | Some((s, f, c)) when s === st && f == fuel_limit^ => c
    | _ =>
      let c = Vm.new_cache();
      ctx_cache := Some((st, fuel_limit^, c));
      c;
    },
  code_of: h =>
    switch (Store.get(st, h)) {
    | Some(Store.Code(c)) => Some(c)
    | _ => None
    },
  global: g =>
    switch (Store.get(st, exec(st, g).output)) {
    | Some(Store.Value(v)) => v
    | Some(Store.Failure(_, m)) => Value.Indet("in " ++ Hash.short(g) ++ ": " ++ m)
    | _ => Value.Indet("no value for " ++ Hash.short(g))
    },
  fuel: ref(fuel_limit^),
};

/* p34: apply a function value to an argument, outside any term (the host
   calls an app's update and view this way). Out of fuel is a value. */
let apply = (st: Store.t, f: Value.t, x: Value.t): Value.t =>
  switch (Vm.apply(vm_ctx(st), f, x)) {
  | v => v
  | exception Vm.Out_of_fuel => Value.Indet("out of fuel")
  };

/* p32: is a term of this type a test? `Test` or `[Test]`. */
let is_test_type = (ty: Ty.t): bool =>
  switch (Ty.strip_inferred(ty)) {
  | Ty.Test
  | Ty.List(Ty.Test) => true
  | _ => false
  };

/* p32: typed -> test result. A function of the typed hash alone (its type,
   its marks, and the value of its code), so memoised like every arrow: a
   test reruns only when it or something it uses changed. */
let test = (st: Store.t, th: Hash.t): step =>
  run(st, ~proc="test/" ++ string_of_int(fuel_limit^), ~input=th, () =>
    switch (Store.get(st, th)) {
    | Some(Store.Typed(m, _)) =>
      let marked =
        switch (Linked.marks(m)) {
        | [k, ..._] => Some(Linked.show_mark(k))
        | [] => None
        };
      let v = exec(st, compile(st, th).output).output;
      let value =
        switch (Store.get(st, v)) {
        | Some(Store.Value(v)) => Ok(v)
        | Some(Store.Failure(_, m)) => Error(m)
        | _ => Error("no value")
        };
      Store.put(st, Store.Result(Testres.make(~marked, value)));
    | Some(Store.Failure(_)) => th
    | _ => fail(st, Store.L_test, "test: input is not a typed term")
    }
  );

/* linked -> value, through every level (what p30 called eval) */
let eval = (st: Store.t, lh: Hash.t): step => {
  let t = typecheck(st, lh).output;
  let c = compile(st, t).output;
  exec(st, c);
};
