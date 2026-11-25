/* The marked checker: linked term -> typed term, total.
 *
 * Bidirectional, after the marked lambda calculus (Zhao et al., POPL 2024):
 * `syn` synthesizes a type, `ana` checks against one, and neither ever
 * fails. Where a term is wrong, the checker wraps it in `Mark(m, e)` and
 * carries on with `?` (the unknown type) in its place. Erasing the marks
 * gives back the input (`Linked.unmark`), so marking only adds information.
 *
 * Consistency, not equality: `?` is consistent with every type, so holes,
 * unannotated parameters and unwired module names never cause a mark by
 * themselves. Subsumption is directional (`sub`): records may have more
 * fields than expected, variants fewer tags, and a module more components
 * (width), with manifest types allowed where opaque ones are expected — the
 * same check as sealing (p17's ascription).
 *
 * System F is explicit (`/\a. e`, `e @T`), with types de Bruijn.
 *
 * Modules are first class (p17): `struct` synthesizes a sig in which every
 * type member is manifest; `e :> S` checks and hides. Abstract types are
 * *paths* (see `Ty`): a module reached through a ref `@h` exposes its opaque
 * type `t` as `@h.t`, the same type wherever that hash is used, so no mint
 * is needed; `open e as M in b` names a local module's types `M.t` and marks
 * them if they would escape `b`. A ref's module type is *strengthened*
 * (each opaque `t` becomes manifest `= @h.t`), so projecting from it never
 * escapes.
 *
 * Refs are checked once per hash: the type of `@h` comes from the store
 * (`env.type_of`), memoised as the typed level of h. */

open Linked;

type env = {type_of: Hash.t => Ty.t};

type var = {
  ty: Ty.t,
  td: int, /* type binders in scope when bound */
  od: int /* opens in scope when bound */
};

type opened = {
  comps: list((string, Ty.comp)), /* the module's sig, as seen outside the open */
  otd: int,
  ood: int /* opens in scope outside it */
};

type ctx = {
  env,
  vars: list(var),
  td: int,
  opens: list(opened),
};

let empty = env => {env, vars: [], td: 0, opens: []};
let od = ctx => List.length(ctx.opens);
let push = (ctx, ty) => {...ctx, vars: [{ty, td: ctx.td, od: od(ctx)}, ...ctx.vars]};

let lookup = (ctx, i): Ty.t =>
  switch (List.nth_opt(ctx.vars, i)) {
  | Some(v) => Ty.shift(ctx.td - v.td, v.ty) |> Ty.shift_opens(od(ctx) - v.od)
  | None => Ty.Unknown
  };

let paths = (head, comps) => List.map(l => Ty.Path(head, l), Ty.opaques(comps));

let inst_comp = (c: Ty.comp, by) =>
  switch (c) {
  | Ty.Opaque => Ty.Opaque
  | Ty.Manifest(a) => Ty.Manifest(Ty.subst_ranks(a, by))
  | Ty.Val(a) => Ty.Val(Ty.subst_ranks(a, by))
  };

/* a module named by `head`: each opaque t becomes manifest `= head.t` */
let strengthen = (head, comps): Ty.t => {
  let ps = paths(head, comps);
  Ty.Sig(
    List.map(
      ((l, c)) =>
        (
          l,
          switch (c) {
          | Ty.Opaque => Ty.Manifest(Ty.Path(head, l))
          | c => inst_comp(c, ps)
          },
        ),
      comps,
    ),
  );
};

/* ---- normalisation: unfold manifest paths ---------------------------------- */

/* `extra`: type binders crossed inside the type being normalised */
let rec whnf = (ctx, ~extra=0, t: Ty.t): Ty.t =>
  switch (t) {
  | Ty.Path(Ty.HRef(h), l) =>
    switch (whnf(ctx, ctx.env.type_of(h))) {
    | Ty.Sig(cs) =>
      switch (List.assoc_opt(l, cs)) {
      | Some(Ty.Manifest(eq)) => whnf(ctx, ~extra, Ty.subst_ranks(eq, paths(Ty.HRef(h), cs)))
      | Some(Ty.Opaque) => t
      | _ => Ty.Unknown
      }
    | _ => Ty.Unknown
    }
  | Ty.Path(Ty.HOpen(j), l) =>
    switch (List.nth_opt(ctx.opens, j)) {
    | Some(o) =>
      let k = List.length(Ty.opaques(o.comps));
      let cs =
        List.map(
          ((x, c)) =>
            (
              x,
              switch (c) {
              | Ty.Opaque => Ty.Opaque
              | Ty.Manifest(a) =>
                Ty.Manifest(
                  Ty.shift(~cutoff=k, ctx.td - o.otd + extra, Ty.shift_opens(od(ctx) - o.ood, a)),
                )
              | Ty.Val(a) => Ty.Val(a)
              },
            ),
          o.comps,
        );
      switch (List.assoc_opt(l, cs)) {
      | Some(Ty.Manifest(eq)) => whnf(ctx, ~extra, Ty.subst_ranks(eq, paths(Ty.HOpen(j), cs)))
      | Some(Ty.Opaque) => t
      | _ => Ty.Unknown
      };
    | None => Ty.Unknown
    }
  | Ty.Path(Ty.HFree(_), _) => Ty.Unknown
  | Ty.Bad(_) => Ty.Unknown
  | _ => t
  };

/* normalise everywhere, not only at the head */
let rec deep = (ctx, ~extra=0, t: Ty.t): Ty.t => {
  let go = deep(ctx, ~extra);
  switch (whnf(ctx, ~extra, t)) {
  | Ty.Arrow(a, b) => Ty.Arrow(go(a), go(b))
  | Ty.List(a) => Ty.List(go(a))
  | Ty.Record(fs) => Ty.Record(List.map(((l, a)) => (l, go(a)), fs))
  | Ty.Variant(fs) => Ty.Variant(List.map(((l, a)) => (l, go(a)), fs))
  | Ty.Forall(b) => Ty.Forall(deep(ctx, ~extra=extra + 1, b))
  | Ty.Sig(cs) =>
    let k = List.length(Ty.opaques(cs));
    Ty.Sig(
      List.map(
        ((l, c)) =>
          (
            l,
            switch (c) {
            | Ty.Opaque => Ty.Opaque
            | Ty.Manifest(a) => Ty.Manifest(deep(ctx, ~extra=extra + k, a))
            | Ty.Val(a) => Ty.Val(deep(ctx, ~extra=extra + k, a))
            },
          ),
        cs,
      ),
    );
  | t => t
  };
};

/* ---- consistency and subsumption ------------------------------------------ */

let rec sub = (ctx, ~extra=0, g: Ty.t, e: Ty.t): bool => {
  let s = sub(ctx, ~extra);
  switch (whnf(ctx, ~extra, g), whnf(ctx, ~extra, e)) {
  | (Ty.Unknown, _)
  | (_, Ty.Unknown) => true
  | (Ty.Nat, Ty.Nat)
  | (Ty.Bool, Ty.Bool)
  | (Ty.Text, Ty.Text) => true
  | (Ty.Arrow(a1, b1), Ty.Arrow(a2, b2)) => s(a2, a1) && s(b1, b2)
  | (Ty.List(a), Ty.List(b)) => s(a, b)
  | (Ty.Record(gf), Ty.Record(ef)) =>
    List.for_all(
      ((l, et)) =>
        switch (List.assoc_opt(l, gf)) {
        | Some(gt) => s(gt, et)
        | None => false
        },
      ef,
    )
  | (Ty.Variant(gf), Ty.Variant(ef)) =>
    List.for_all(
      ((l, gt)) =>
        switch (List.assoc_opt(l, ef)) {
        | Some(et) => s(gt, et)
        | None => false
        },
      gf,
    )
  | (Ty.Forall(a), Ty.Forall(b)) => sub(ctx, ~extra=extra + 1, a, b)
  | (Ty.Var(i), Ty.Var(j)) => i == j
  | (Ty.Path(h1, l1), Ty.Path(h2, l2)) => h1 == h2 && l1 == l2
  | (Ty.Sig(gc), Ty.Sig(ec)) => sig_match(ctx, ~extra, gc, ec) == None
  | _ => false
  };
}
and consistent = (ctx, ~extra=0, a, b) => sub(ctx, ~extra, a, b) && sub(ctx, ~extra, b, a)

/* Does a module with sig `gc` match `ec`? None, or why not. The module's
   own opaque types stand for themselves (`%self.t`); each of `ec`'s opaque
   types is witnessed by the module's type member of that name. */
and sig_match = (ctx, ~extra=0, gc, ec): option(string) => {
  let gp = paths(Ty.HSelf, gc);
  let got = l => Option.map(c => inst_comp(c, gp), List.assoc_opt(l, gc));
  let witness = l =>
    switch (got(l)) {
    | Some(Ty.Manifest(w)) => Some(w)
    | Some(Ty.Opaque) => Some(Ty.Path(Ty.HSelf, l))
    | _ => None
    };
  let missing = List.filter(l => witness(l) == None, Ty.opaques(ec));
  switch (missing) {
  | [l, ..._] => Some("no type " ++ l)
  | [] =>
    let ws = List.filter_map(witness, Ty.opaques(ec));
    List.fold_left(
      (acc, (l, c)) =>
        switch (acc) {
        | Some(_) => acc
        | None =>
          switch (inst_comp(c, ws), got(l)) {
          | (Ty.Opaque, _) => None
          | (Ty.Manifest(t), Some(Ty.Manifest(w))) =>
            consistent(ctx, ~extra, w, t)
              ? None : Some("type " ++ l ++ " = " ++ Ty.show(w) ++ ", not " ++ Ty.show(t))
          | (Ty.Manifest(t), Some(Ty.Opaque)) =>
            consistent(ctx, ~extra, Ty.Path(Ty.HSelf, l), t)
              ? None : Some("type " ++ l ++ " is abstract, not " ++ Ty.show(t))
          | (Ty.Val(t), Some(Ty.Val(gt))) =>
            sub(ctx, ~extra, gt, t)
              ? None : Some(l ++ ": " ++ Ty.show(gt) ++ ", not " ++ Ty.show(t))
          | (Ty.Manifest(_), _) => Some("no type " ++ l)
          | (Ty.Val(_), _) => Some("no component " ++ l)
          }
        },
      None,
      ec,
    );
  };
};

/* a type both agree with, or None */
let rec join = (ctx, a, b): option(Ty.t) =>
  switch (whnf(ctx, a), whnf(ctx, b)) {
  | (Ty.Unknown, _) => Some(b)
  | (_, Ty.Unknown) => Some(a)
  /* arms building different tags join into one variant with all of them */
  | (Ty.Variant(xs), Ty.Variant(ys)) =>
    let shared =
      List.map(
        ((l, x)) =>
          switch (List.assoc_opt(l, ys)) {
          | Some(y) => Option.map(j => (l, j), join(ctx, x, y))
          | None => Some((l, x))
          },
        xs,
      );
    List.for_all(Option.is_some, shared)
      ? Some(
          Ty.Variant(
            Ty.sort_fields(
              List.filter_map(Fun.id, shared) @ List.filter(((l, _)) => !List.mem_assoc(l, xs), ys),
            ),
          ),
        )
      : None;
  | _ => consistent(ctx, a, b) ? Some(a) : None
  };

let join_all = (ctx, ts): option(Ty.t) =>
  switch (ts) {
  | [] => Some(Ty.Unknown)
  | [t, ...rest] =>
    List.fold_left((acc, t) => Option.bind(acc, a => join(ctx, a, t)), Some(t), rest)
  };

/* ---- marking helpers ------------------------------------------------------ */

/* an annotation naming unknown types marks the node it sits on */
let annotated = (types: list(Ty.t), (e, ty)) =>
  switch (List.concat_map(Ty.bads, types)) {
  | [] => (e, ty)
  | bad => (Mark(MBadType(bad), e), ty)
  };

let dups = (labels: list(string)): option(string) => {
  let rec go = seen =>
    fun
    | [] => None
    | [l, ...rest] => List.mem(l, seen) ? Some(l) : go([l, ...seen], rest);
  go([], labels);
};

/* ---- synthesis -------------------------------------------------------------- */

let rec syn = (ctx: ctx, t: Linked.t): (Linked.t, Ty.t) =>
  switch (t) {
  | Bound(i) => (t, lookup(ctx, i))
  | Free(x) => (Mark(MUnbound(x), t), Ty.Unknown)
  | Ref(h) =>
    switch (whnf(ctx, ctx.env.type_of(h))) {
    | Ty.Sig(cs) => (t, strengthen(Ty.HRef(h), cs))
    | ty => (t, ty)
    }
  | Nat(_) => (t, Ty.Nat)
  | Bool(_) => (t, Ty.Bool)
  | Text(_) => (t, Ty.Text)
  | Prim(o) =>
    let (a, b, r) = Prim.signature(o);
    (t, Ty.Arrow(a, Ty.Arrow(b, r)));
  | Hole(HConflict(sides)) =>
    let typed = List.map(Option.map(syn(ctx)), sides);
    let t' = Hole(HConflict(List.map(Option.map(fst), typed)));
    let tys = List.filter_map(Option.map(snd), typed);
    switch (join_all(ctx, tys)) {
    | Some(ty) => (t', ty)
    | None => (Mark(MSides(tys), t'), Ty.Unknown)
    };
  | Hole(_) => (t, Ty.Unknown)
  | Lam(a, b) =>
    let a' = Option.value(a, ~default=Ty.Unknown);
    let (b', rt) = syn(push(ctx, a'), b);
    annotated(Option.to_list(a), (Lam(a, b'), Ty.Arrow(a', rt)));
  | App(f, x) =>
    let (f', ft) = syn(ctx, f);
    switch (whnf(ctx, ft)) {
    | Ty.Arrow(a, r) => (App(f', ana(ctx, x, a)), r)
    | Ty.Unknown => (App(f', ana(ctx, x, Ty.Unknown)), Ty.Unknown)
    | _ => (App(Mark(MNotFunction(ft), f'), ana(ctx, x, Ty.Unknown)), Ty.Unknown)
    };
  | TLam(b) =>
    let (b', bt) = syn({...ctx, td: ctx.td + 1}, b);
    (TLam(b'), Ty.Forall(bt));
  | TApp(e, a) =>
    let (e', et) = syn(ctx, e);
    annotated(
      [a],
      switch (whnf(ctx, et)) {
      | Ty.Forall(body) => (TApp(e', a), Ty.subst0(body, a))
      | Ty.Unknown => (TApp(e', a), Ty.Unknown)
      | _ => (TApp(Mark(MNotForall(et), e'), a), Ty.Unknown)
      },
    );
  | Nil => (t, Ty.List(Ty.Unknown))
  | Cons(x, xs) =>
    let (x', xt) = syn(ctx, x);
    let (xs', xst) = syn(ctx, xs);
    switch (whnf(ctx, xst)) {
    | Ty.List(et) =>
      switch (join(ctx, et, xt)) {
      | Some(j) => (Cons(x', xs'), Ty.List(j))
      | None => (Cons(x', Mark(MInconsistent(Ty.List(xt), xst), xs')), Ty.List(xt))
      }
    | Ty.Unknown => (Cons(x', xs'), Ty.List(xt))
    | _ => (Cons(x', Mark(MNotList(xst), xs')), Ty.List(xt))
    };
  | If(c, a, b) =>
    let c' = ana(ctx, c, Ty.Bool);
    let (a', at) = syn(ctx, a);
    let (b', bt) = syn(ctx, b);
    switch (join(ctx, at, bt)) {
    | Some(j) => (If(c', a', b'), j)
    | None => (Mark(MBranches([at, bt]), If(c', a', b')), Ty.Unknown)
    };
  | Let(e, b) =>
    let (e', et) = syn(ctx, e);
    let (b', bt) = syn(push(ctx, et), b);
    (Let(e', b'), bt);
  | LetRec(a, e, b) =>
    let ctx' = push(ctx, a);
    let e' = ana(ctx', e, a);
    let (b', bt) = syn(ctx', b);
    annotated([a], (LetRec(a, e', b'), bt));
  | Asc(e, a) => annotated([a], (Asc(ana(ctx, e, a), a), a))
  | Record(fs) =>
    let typed = List.map(((l, e)) => (l, syn(ctx, e)), fs);
    let t' = Record(List.map(((l, (e, _))) => (l, e), typed));
    let ty = Ty.Record(Ty.sort_fields(List.map(((l, (_, a))) => (l, a), typed)));
    switch (dups(List.map(fst, fs))) {
    | Some(l) => (Mark(MDuplicate(l), t'), ty)
    | None => (t', ty)
    };
  | Proj(e, l) =>
    let (e', et) = syn(ctx, e);
    project(ctx, e', et, l);
  | Inj(l, e) =>
    let (e', et) = syn(ctx, e);
    (Inj(l, e'), Ty.Variant([(l, et)]));
  | Case(s, arms) => case(ctx, s, arms, None)
  | ListCase(s, n, c) => list_case(ctx, s, n, c, None)
  | Struct(ms) => struct_(ctx, ms, _ => None, t)
  | Seal(e, s) =>
    let (e', et) =
      switch (e, whnf(ctx, s)) {
      | (Struct(ms), Ty.Sig(ec)) =>
        /* check each value member against what the sig says, reading the
           sig's abstract types as the struct's own definitions of them */
        let by =
          List.map(
            o =>
              switch (List.find_opt(m => switch (m) { | Linked.MType(x, _) => x == o | _ => false }, ms)) {
              | Some(MType(_, a)) => a
              | _ => Ty.Unknown
              },
            Ty.opaques(ec),
          );
        let want = x =>
          switch (List.assoc_opt(x, ec)) {
          | Some(Ty.Val(a)) => Some(Ty.subst_ranks(a, by))
          | _ => None
          };
        struct_(ctx, ms, want, e);
      | _ => syn(ctx, e)
      };
    seal(ctx, e', et, s);
  | Open(e, b) => open_(ctx, e, b, None)
  | Mark(_, e) => syn(ctx, e)
  }

and struct_ = (ctx, ms, want, t) => {
    let (_, ms', comps) =
      List.fold_left(
        ((ctx, ms, comps), m) =>
          switch (m) {
          | MType(x, a) => (ctx, [MType(x, a), ...ms], [(x, Ty.Manifest(a)), ...comps])
          | MVal(x, e) =>
            let (e', et) =
              switch (want(x)) {
              | Some(w) => (ana(ctx, e, w), w)
              | None => syn(ctx, e)
              };
            (push(ctx, et), [MVal(x, e'), ...ms], [(x, Ty.Val(et)), ...comps]);
          },
        (ctx, [], []),
        ms,
      );
    let t' = Struct(List.rev(ms'));
    let labels = List.rev_map(fst, comps);
    let res = annotated(Linked.types_here(t), (t', Ty.Sig(Ty.sort_fields(comps))));
    switch (dups(labels)) {
    | Some(l) => (Mark(MDuplicate(l), fst(res)), snd(res))
    | None => res
    };
}

and seal = (ctx, e', et, s) =>
    annotated(
      [s],
      switch (whnf(ctx, s), whnf(ctx, et)) {
      | (Ty.Sig(ec), Ty.Sig(gc)) =>
        switch (sig_match(ctx, gc, ec)) {
        | None => (Seal(e', s), s)
        | Some(why) => (Mark(MSeal(why), Seal(e', s)), s)
        }
      | (Ty.Sig(_), Ty.Unknown) => (Seal(e', s), s)
      | (Ty.Sig(_), _) => (Seal(Mark(MNotSig(et), e'), s), s)
      | _ => (Mark(MNotSig(s), Seal(e', s)), Ty.Unknown)
      },
    )

/* `e.l`: a record's field, or a module's value component */
and project = (ctx, e', et, l) =>
  switch (whnf(ctx, et)) {
  | Ty.Record(fs) =>
    switch (List.assoc_opt(l, fs)) {
    | Some(a) => (Proj(e', l), a)
    | None => (Mark(MNoField(l), Proj(e', l)), Ty.Unknown)
    }
  | Ty.Sig(cs) =>
    let k = List.length(Ty.opaques(cs));
    switch (List.assoc_opt(l, cs)) {
    | Some(Ty.Val(a)) when !Ty.mentions_vars_below(k, a) =>
      (Proj(e', l), Ty.subst_ranks(a, List.init(k, _ => Ty.Unknown)))
    | Some(Ty.Val(a)) =>
      /* its type mentions an abstract type of a module with no name */
      let os = Ty.opaques(cs);
      let k = List.length(os);
      let used =
        List.filteri(
          (i, _) => Ty.bads(Ty.subst_ranks(a, List.init(k, j => j == i ? Ty.Bad("") : Ty.Unknown))) != [],
          os,
        );
      (Mark(MAnonAbstract(l, used == [] ? os : used), Proj(e', l)), Ty.Unknown);
    | _ => (Mark(MNoField(l), Proj(e', l)), Ty.Unknown)
    };
  | Ty.Unknown => (Proj(e', l), Ty.Unknown)
  | _ => (Proj(Mark(MNotRecord(et), e'), l), Ty.Unknown)
  }

/* `case s of { `l x -> b | … }`, synthesizing (want = None) or checking */
and case = (ctx, s, arms, want) => {
  let (s', st) = syn(ctx, s);
  let (s', tags) =
    switch (whnf(ctx, st)) {
    | Ty.Variant(tags) => (s', Some(tags))
    | Ty.Unknown => (s', None)
    | _ => (Mark(MNotVariant(st), s'), None)
    };
  let arm = ((l, b)) => {
    let (payload, known) =
      switch (tags) {
      | Some(tags) =>
        switch (List.assoc_opt(l, tags)) {
        | Some(a) => (a, true)
        | None => (Ty.Unknown, false)
        }
      | None => (Ty.Unknown, true)
      };
    let ctx' = push(ctx, payload);
    let (b', bt) =
      switch (want) {
      | Some(w) => (ana(ctx', b, w), w)
      | None => syn(ctx', b)
      };
    ((l, known ? b' : Mark(MNoTag(l), b')), bt);
  };
  let typed = List.map(arm, arms);
  let t' = Case(s', List.map(fst, typed));
  let tys = List.map(snd, typed);
  let (t', ty) =
    switch (want, join_all(ctx, tys)) {
    | (Some(w), _) => (t', w)
    | (None, Some(j)) => (t', j)
    | (None, None) => (Mark(MBranches(tys), t'), Ty.Unknown)
    };
  switch (tags) {
  | Some(tags) =>
    switch (List.filter(((l, _)) => !List.mem_assoc(l, arms), tags)) {
    | [] => (t', ty)
    | missing => (Mark(MMissing(List.map(fst, missing)), t'), ty)
    }
  | None => (t', ty)
  };
}

and list_case = (ctx, s, n, c, want) => {
  let (s', st) = syn(ctx, s);
  let (s', elt) =
    switch (whnf(ctx, st)) {
    | Ty.List(a) => (s', a)
    | Ty.Unknown => (s', Ty.Unknown)
    | _ => (Mark(MNotList(st), s'), Ty.Unknown)
    };
  let ctx' = push(push(ctx, elt), Ty.List(elt));
  switch (want) {
  | Some(w) => (ListCase(s', ana(ctx, n, w), ana(ctx', c, w)), w)
  | None =>
    let (n', nt) = syn(ctx, n);
    let (c', ct) = syn(ctx', c);
    switch (join(ctx, nt, ct)) {
    | Some(j) => (ListCase(s', n', c'), j)
    | None => (Mark(MBranches([nt, ct]), ListCase(s', n', c')), Ty.Unknown)
    };
  };
}

/* `open e as M in b`: M's opaque types are the paths %open0.t inside b */
and open_ = (ctx, e, b, want) => {
  let (e', et) = syn(ctx, e);
  let (e', comps) =
    switch (whnf(ctx, et)) {
    | Ty.Sig(cs) => (e', cs)
    | Ty.Unknown => (e', [])
    | _ => (Mark(MNotSig(et), e'), [])
    };
  let inner = {
    ...ctx,
    opens: [{comps, otd: ctx.td, ood: od(ctx)}, ...ctx.opens],
  };
  let m_ty =
    switch (whnf(ctx, et)) {
    | Ty.Unknown => Ty.Unknown
    | _ => strengthen(Ty.HOpen(0), List.map(((l, c)) => (l, shift_open_comp(c)), comps))
    };
  let inner = push(inner, m_ty);
  switch (want) {
  | Some(w) => (Open(e', ana(inner, b, Ty.shift_opens(1, w))), w)
  | None =>
    let (b', bt) = syn(inner, b);
    let bt = deep(inner, bt);
    if (Ty.mentions_head(Ty.HOpen(0), bt)) {
      let escaping =
        List.filter_map(
          fun
          | Ty.Path(Ty.HOpen(0), l) => Some(l)
          | _ => None,
          Ty.fold((acc, t) => [t, ...acc], [], bt),
        );
      (Mark(MEscapes(String.concat(", ", List.sort_uniq(compare, escaping))), Open(e', b')), Ty.Unknown);
    } else {
      (Open(e', b'), Ty.shift_opens(-1, bt));
    };
  };
}
and shift_open_comp = c =>
  switch (c) {
  | Ty.Opaque => Ty.Opaque
  | Ty.Manifest(a) => Ty.Manifest(Ty.shift_opens(1, a))
  | Ty.Val(a) => Ty.Val(Ty.shift_opens(1, a))
  }

/* ---- analysis -------------------------------------------------------------- */

and ana = (ctx: ctx, t: Linked.t, want: Ty.t): Linked.t =>
  switch (t, whnf(ctx, want)) {
  | (Lam(None, b), Ty.Arrow(a, r)) => Lam(None, ana(push(ctx, a), b, r))
  | (Lam(None, b), Ty.Unknown) => Lam(None, ana(push(ctx, Ty.Unknown), b, Ty.Unknown))
  | (Lam(Some(a'), b), Ty.Arrow(a, r)) =>
    let b' = ana(push(ctx, a'), b, r);
    let t' = fst(annotated([a'], (Lam(Some(a'), b'), ())));
    sub(ctx, a, a') ? t' : Mark(MInconsistent(want, Ty.Arrow(a', Ty.Unknown)), t');
  | (TLam(b), Ty.Forall(body)) => TLam(ana({...ctx, td: ctx.td + 1}, b, body))
  | (TLam(b), Ty.Unknown) => TLam(ana({...ctx, td: ctx.td + 1}, b, Ty.Unknown))
  | (Let(e, b), _) =>
    let (e', et) = syn(ctx, e);
    Let(e', ana(push(ctx, et), b, want));
  | (LetRec(a, e, b), _) =>
    let ctx' = push(ctx, a);
    fst(annotated([a], (LetRec(a, ana(ctx', e, a), ana(ctx', b, want)), ())));
  | (If(c, a, b), _) => If(ana(ctx, c, Ty.Bool), ana(ctx, a, want), ana(ctx, b, want))
  | (Nil, Ty.List(_) | Ty.Unknown) => t
  | (Cons(x, xs), Ty.List(a)) => Cons(ana(ctx, x, a), ana(ctx, xs, want))
  | (Inj(l, x), Ty.Variant(tags)) =>
    switch (List.assoc_opt(l, tags)) {
    | Some(a) => Inj(l, ana(ctx, x, a))
    | None => Mark(MNoTag(l), Inj(l, fst(syn(ctx, x))))
    }
  | (Inj(l, x), Ty.Unknown) => Inj(l, ana(ctx, x, Ty.Unknown))
  | (Record(fs), Ty.Record(ts)) =>
    let fs' =
      List.map(
        ((l, e)) =>
          switch (List.assoc_opt(l, ts)) {
          | Some(a) => (l, ana(ctx, e, a))
          | None => (l, fst(syn(ctx, e)))
          },
        fs,
      );
    switch (List.find_opt(((l, _)) => !List.mem_assoc(l, fs), ts), dups(List.map(fst, fs))) {
    | (_, Some(l)) => Mark(MDuplicate(l), Record(fs'))
    | (Some((l, _)), None) => Mark(MNoField(l), Record(fs'))
    | (None, None) => Record(fs')
    };
  | (Case(s, arms), _) => fst(case(ctx, s, arms, Some(want)))
  | (ListCase(s, n, c), _) => fst(list_case(ctx, s, n, c, Some(want)))
  | (Open(e, b), _) => fst(open_(ctx, e, b, Some(want)))
  | (Hole(_), _) => fst(syn(ctx, t))
  | _ =>
    let (t', got) = syn(ctx, t);
    sub(ctx, got, want) ? t' : Mark(MInconsistent(want, got), t');
  };

/* A term's typed form and type. Total: every term gets one. */
let term = (env: env, t: Linked.t): (Linked.t, Ty.t) => syn(empty(env), t);
