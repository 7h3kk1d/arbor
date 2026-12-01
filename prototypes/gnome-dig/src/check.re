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

/* p33: a declaration's parameter count and constructors (sorted, fields
   over Var(n-1)..Var(0) and Data(HRec, …)), for the hash it is stored at */
type decl = (int, list((string, list(Ty.t))));

type env = {
  type_of: Hash.t => Ty.t,
  decl_of: Hash.t => option(decl),
  alias_of: Hash.t => option((int, Ty.t)) /* p37 */
};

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

/* p31 inference (Zhao et al. §4): while a term is checked, an unannotated
   parameter or `let rec`, or a type argument the checker inserts, is a
   metavariable. It acts as `?` (so marking is unchanged) while the checker
   records the constraints it meets; they are solved afterwards. */
type origin =
  | OBinder(string) /* what to call it in a mark */
  | OCompare /* the type (==) compares: never generalized */
  | OInternal(int); /* made while matching another meta: blame goes there */

type inf = {
  mutable next: int,
  mutable depth: list((int, int)), /* meta -> type binders in scope when made */
  mutable origin: list((int, origin)),
  mutable cons: list((Ty.t, Ty.t, int)), /* newest first; with the depth they met at */
  /* generalizations: id -> the metas it binds, outermost first */
  mutable gens: list((int, list(int))),
  /* metas used in a way no constraint describes (projected from, cased on,
     type-applied, opened): never generalized — a type variable could not
     be used like that */
  mutable stuck: list(int),
};

type ctx = {
  env,
  vars: list(var),
  td: int,
  opens: list(opened),
  inf: option(inf),
};

let empty = env => {env, vars: [], td: 0, opens: [], inf: None};

let fresh = (ctx, o): Ty.t =>
  switch (ctx.inf) {
  | None => Ty.Unknown
  | Some(s) =>
    let m = s.next;
    s.next = m + 1;
    s.depth = [(m, ctx.td), ...s.depth];
    s.origin = [(m, o), ...s.origin];
    Ty.Meta(m);
  };

let next_meta = ctx =>
  switch (ctx.inf) {
  | Some(s) => s.next
  | None => 0
  };

let is_meta =
  fun
  | Ty.Meta(_) => true
  | _ => false;

let stuck = (ctx, t) =>
  switch (ctx.inf, t) {
  | (Some(s), Ty.Meta(m)) => s.stuck = [m, ...s.stuck]
  | _ => ()
  };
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
  | Ty.Opaque(n) => Ty.Opaque(n)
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
          /* p37: a constructor stays one, eta-expanded so it keeps its
             arity (`type map a = #h.map a`); applied, it β-reduces to the
             path applied */
          | Ty.Opaque(0) => Ty.Manifest(Ty.Path(head, l))
          | Ty.Opaque(n) => Ty.Manifest(Ty.Fun(n, Ty.Ap(Ty.Path(head, l), List.init(n, i => Ty.Var(n - 1 - i)))))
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
      | Some(Ty.Opaque(_)) => t
      | _ => Ty.Unknown
      }
    | _ => Ty.Unknown
    }
  | Ty.Path(Ty.HOpen(j), _) when j < 0 => Ty.Unknown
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
              | Ty.Opaque(n) => Ty.Opaque(n)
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
      | Some(Ty.Opaque(_)) => t
      | _ => Ty.Unknown
      };
    | None => Ty.Unknown
    }
  | Ty.Path(Ty.HFree(_), _) => Ty.Unknown
  /* p37: an applied abstract type reduces when its head does (a path
     whose component is manifest: a type function, instantiated); an opaque
     head leaves it applied */
  | Ty.Ap(h, args) =>
    switch (whnf(ctx, ~extra, h)) {
    | Ty.Unknown => Ty.Unknown
    | h' when h' == h => t
    | h' => whnf(ctx, ~extra, Ty.ap(h', args))
    }
  | Ty.Data(Ty.HFree(_) | Ty.HRec | Ty.HSelf | Ty.HOpen(_), _) => Ty.Unknown /* p33: an unwired type name */
  /* p36: an alias is transparent: it is its body, at its arguments */
  | Ty.Data(Ty.HRef(h), args) when ctx.env.alias_of(h) != None =>
    switch (ctx.env.alias_of(h)) {
    | Some((n, body)) when List.length(args) == n =>
      let arg = Array.of_list(args);
      whnf(
        ctx,
        ~extra,
        Ty.map_vars(
          (depth, i) => i < depth ? Ty.Var(i) : i - depth < n ? Ty.shift(depth, arg[n - 1 - (i - depth)]) : Ty.Var(i - n),
          0,
          body,
        ),
      );
    | _ => Ty.Unknown
    }
  | Ty.Bad(_) => Ty.Unknown
  | Ty.Meta(_) => Ty.Unknown
  | Ty.Inferred(a) => whnf(ctx, ~extra, a)
  | _ => t
  };

/* p33: a declared type's structure, one level: `Tree Int` is the variant of
   its constructors, each payload a record of its fields `{_0, _1, …}`, the
   parameters replaced by the arguments and the type itself by `Tree Int`
   again (so unfolding never loops: what is inside stays folded). None for
   an unknown declaration or the wrong number of arguments. */
let unfold_decl = (h: Hash.t, (n, ctors): decl, args: list(Ty.t)): option(Ty.t) =>
  if (List.length(args) != n) {
    None;
  } else {
    let arg = Array.of_list(args);
    let rec self = (t: Ty.t): Ty.t =>
      switch (t) {
      | Ty.Data(Ty.HRec, a) => Ty.Data(Ty.HRef(h), List.map(self, a))
      | Ty.Data(hd, a) => Ty.Data(hd, List.map(self, a))
      | Ty.Arrow(a, b) => Ty.Arrow(self(a), self(b))
      | Ty.List(a) => Ty.List(self(a))
      | Ty.Record(fs) => Ty.Record(List.map(((l, a)) => (l, self(a)), fs))
      | Ty.Variant(fs) => Ty.Variant(List.map(((l, a)) => (l, self(a)), fs))
      | Ty.Forall(b) => Ty.Forall(self(b))
      | Ty.Inferred(a) => Ty.Inferred(self(a))
      | Ty.Ap(hd, a) => Ty.Ap(self(hd), List.map(self, a))
      | t => t
      };
    let params = (t: Ty.t): Ty.t =>
      Ty.map_vars(
        (depth, i) =>
          if (i < depth) {
            Ty.Var(i);
          } else if (i - depth < n) {
            Ty.shift(depth, arg[n - 1 - (i - depth)]);
          } else {
            Ty.Var(i - n);
          },
        0,
        t,
      );
    Some(
      Ty.Variant(
        List.map(
          ((c, fs)) => (c, Ty.Record(List.mapi((i, f) => ("_" ++ string_of_int(i), params(self(f))), fs))),
          ctors,
        ),
      ),
    );
  };

/* a type's head, with a declared type unfolded one level: where its
   structure matters (a case on it, a tag built against it) */
let expose = (ctx, t: Ty.t): Ty.t =>
  switch (whnf(ctx, t)) {
  | Ty.Data(Ty.HRef(h), args) =>
    switch (Option.bind(ctx.env.decl_of(h), d => unfold_decl(h, d, args))) {
    | Some(v) => v
    | None => Ty.Unknown
    }
  | Ty.Data(_) => Ty.Unknown
  | t => t
  };

/* normalise everywhere, not only at the head */
let rec deep = (ctx, ~metas=false, ~extra=0, t: Ty.t): Ty.t => {
  let go = deep(ctx, ~metas, ~extra);
  switch (metas ? (is_meta(t) ? t : whnf(ctx, ~extra, t)) : whnf(ctx, ~extra, t)) {
  | Ty.Arrow(a, b) => Ty.Arrow(go(a), go(b))
  | Ty.List(a) => Ty.List(go(a))
  | Ty.Record(fs) => Ty.Record(List.map(((l, a)) => (l, go(a)), fs))
  | Ty.Variant(fs) => Ty.Variant(List.map(((l, a)) => (l, go(a)), fs))
  | Ty.Forall(b) => Ty.Forall(deep(ctx, ~metas, ~extra=extra + 1, b))
  | Ty.Data(h, args) => Ty.Data(h, List.map(go, args))
  | Ty.Ap(h, args) => Ty.ap(h, List.map(go, args))
  | Ty.Fun(n, b) => Ty.Fun(n, deep(ctx, ~metas, ~extra=extra + n, b))
  | Ty.Sig(cs) =>
    let k = List.length(Ty.opaques(cs));
    Ty.Sig(
      List.map(
        ((l, c)) =>
          (
            l,
            switch (c) {
            | Ty.Opaque(n) => Ty.Opaque(n)
            | Ty.Manifest(a) => Ty.Manifest(deep(ctx, ~metas, ~extra=extra + k, a))
            | Ty.Val(a) => Ty.Val(deep(ctx, ~metas, ~extra=extra + k, a))
            },
          ),
        cs,
      ),
    );
  | t => t
  };
};

/* record that two types met where one of them involves a meta */
let constrain = (ctx, ~extra=0, a, b) =>
  switch (ctx.inf) {
  | Some(s) => s.cons = [(deep(ctx, ~metas=true, ~extra, a), deep(ctx, ~metas=true, ~extra, b), ctx.td + extra), ...s.cons]
  | None => ()
  };

/* ---- consistency and subsumption ------------------------------------------ */

let rec sub = (ctx, ~extra=0, g: Ty.t, e: Ty.t): bool =>
  if (is_meta(g) || is_meta(e)) {
    constrain(ctx, ~extra, g, e);
    true;
  } else {
  let s = sub(ctx, ~extra);
  switch (whnf(ctx, ~extra, g), whnf(ctx, ~extra, e)) {
  | (Ty.Unknown, _)
  | (_, Ty.Unknown) => true
  /* p33: two declared types agree when they are one declaration (one
     hash: identical declarations are one type) at consistent arguments;
     against anything else a declared type is its structure */
  | (Ty.Data(h1, a1), Ty.Data(h2, a2)) =>
    h1 == h2
    && List.length(a1) == List.length(a2)
    && List.for_all2((x, y) => consistent(ctx, ~extra, x, y), a1, a2)
  | (Ty.Data(_), _) => s(expose(ctx, g), e)
  | (_, Ty.Data(_)) => s(g, expose(ctx, e))
  | (Ty.Kind(m), Ty.Kind(n)) => m == n
  | (Ty.Nat, Ty.Nat)
  | (Ty.Float, Ty.Float)
  | (Ty.Floats, Ty.Floats)
  | (Ty.Ints, Ty.Ints)
  | (Ty.Bool, Ty.Bool)
  | (Ty.Text, Ty.Text)
  | (Ty.Test, Ty.Test) => true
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
  /* p37: one abstract constructor, at consistent arguments (invariant) */
  | (Ty.Ap(h1, a1), Ty.Ap(h2, a2)) =>
    h1 == h2
    && List.length(a1) == List.length(a2)
    && List.for_all2((x, y) => consistent(ctx, ~extra, x, y), a1, a2)
  | (Ty.Sig(gc), Ty.Sig(ec)) => sig_match(ctx, ~extra, gc, ec) == None
  /* p37: functors, contravariant in the parameter; the results share
     the parameter (HOpen(0)); an arrow from a sig is a Pi whose result
     does not mention it */
  | (Ty.Pi(s1, r1), Ty.Pi(s2, r2)) =>
    let cs =
      switch (s2) {
      | Ty.Sig(cs) => cs
      | _ => []
      };
    s(s2, s1) && sub({...ctx, opens: [{comps: cs, otd: ctx.td, ood: od(ctx)}, ...ctx.opens]}, ~extra, r1, r2);
  | (Ty.Arrow(Ty.Sig(_) as a, r), Ty.Pi(_)) => s(Ty.Pi(a, Ty.shift_opens(1, r)), e)
  | (Ty.Pi(_), Ty.Arrow(Ty.Sig(_) as a, r)) => s(g, Ty.Pi(a, Ty.shift_opens(1, r)))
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
    | Some(Ty.Opaque(_)) => Some(Ty.Path(Ty.HSelf, l))
    | _ => None
    };
  /* p37: a witness takes as many parameters as the opaque it stands for */
  let want = l =>
    switch (List.assoc_opt(l, ec)) {
    | Some(Ty.Opaque(n)) => n
    | _ => 0
    };
  let has = l =>
    switch (got(l)) {
    | Some(Ty.Manifest(w)) => Ty.arity(w)
    | Some(Ty.Opaque(n)) => n
    | _ => 0
    };
  let missing = List.filter(l => witness(l) == None, Ty.opaques(ec));
  let wrong = List.filter(l => witness(l) != None && has(l) != want(l), Ty.opaques(ec));
  switch (missing, wrong) {
  | ([l, ..._], _) => Some("no type " ++ l)
  | ([], [l, ..._]) =>
    Some(Printf.sprintf("type %s takes %d parameter(s), not %d", l, want(l), has(l)))
  | ([], []) =>
    let ws = List.filter_map(witness, Ty.opaques(ec));
    List.fold_left(
      (acc, (l, c)) =>
        switch (acc) {
        | Some(_) => acc
        | None =>
          switch (inst_comp(c, ws), got(l)) {
          | (Ty.Opaque(_), _) => None
          | (Ty.Manifest(t), Some(Ty.Manifest(w))) =>
            consistent(ctx, ~extra, w, t)
              ? None : Some("type " ++ l ++ " = " ++ Ty.show(w) ++ ", not " ++ Ty.show(t))
          | (Ty.Manifest(t), Some(Ty.Opaque(_))) =>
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
  if (is_meta(a) || is_meta(b)) {
    constrain(ctx, a, b);
    Some(is_meta(a) ? b : a);
  } else
  switch (whnf(ctx, a), whnf(ctx, b)) {
  | (Ty.Unknown, _) => Some(b)
  | (_, Ty.Unknown) => Some(a)
  /* p34: lists join elementwise, so `if … then [] else x :: xs` is a list
     of x's type, not of `?` (the empty list's) */
  | (Ty.List(x), Ty.List(y)) => Option.map(j => Ty.List(j), join(ctx, x, y))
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

/* Standard first-order unification over the recorded constraints, carrying
   on past failures. A meta's solution is kept at the depth (type binders in
   scope) it was made at. A meta asked to be two inconsistent things is
   *unfillable*: it keeps every type it was asked to be, and is not filled. */
let solve = (s: inf) => {
  let sol: Hashtbl.t(int, Ty.t) = Hashtbl.create(8);
  let bad: Hashtbl.t(int, list(Ty.t)) = Hashtbl.create(4);
  let dep = m => Option.value(List.assoc_opt(m, s.depth), ~default=0);
  let read = (m, d) => Option.map(t => Ty.shift(d - dep(m), t), Hashtbl.find_opt(sol, m));
  let rec resolve = (t, d) =>
    Ty.map_metas(
      n =>
        switch (read(n, d)) {
        | Some(u) => resolve(u, d)
        | None => Ty.Meta(n)
        },
      t,
    );
  let note_bad = (m, d, t) => {
    let have = Option.to_list(read(m, d)) @ Option.value(Hashtbl.find_opt(bad, m), ~default=[]);
    let t = resolve(t, d);
    let add = (acc, u) => List.mem(u, acc) ? acc : acc @ [u];
    Hashtbl.replace(bad, m, List.fold_left(add, [], have @ [t]));
  };
  let rec unify = (a, b, d): bool =>
    switch (a, b) {
    | (Ty.Meta(m), Ty.Meta(n)) when m == n => true
    | (Ty.Meta(m), t)
    | (t, Ty.Meta(m)) =>
      switch (read(m, d)) {
      | Some(u) =>
        unify(u, t, d)
        || {
          note_bad(m, d, t);
          false;
        }
      | None => bind(m, t, d)
      }
    | (Ty.Inferred(a), b)
    | (a, Ty.Inferred(b)) => unify(a, b, d)
    | (Ty.Unknown | Ty.Bad(_) | Ty.Sig(_), _)
    | (_, Ty.Unknown | Ty.Bad(_) | Ty.Sig(_)) => true
    | (Ty.Nat, Ty.Nat)
    | (Ty.Float, Ty.Float)
    | (Ty.Floats, Ty.Floats)
    | (Ty.Ints, Ty.Ints)
    | (Ty.Bool, Ty.Bool)
    | (Ty.Text, Ty.Text)
    | (Ty.Test, Ty.Test) => true
    | (Ty.Arrow(a1, b1), Ty.Arrow(a2, b2)) =>
      let x = unify(a1, a2, d);
      let y = unify(b1, b2, d);
      x && y;
    | (Ty.List(a), Ty.List(b)) => unify(a, b, d)
    /* width subtyping: only the labels both have are equated */
    | (Ty.Record(xs), Ty.Record(ys))
    | (Ty.Variant(xs), Ty.Variant(ys)) =>
      List.fold_left(
        (ok, (l, x)) =>
          switch (List.assoc_opt(l, ys)) {
          | Some(y) => unify(x, y, d) && ok
          | None => ok
          },
        true,
        xs,
      )
    | (Ty.Forall(a), Ty.Forall(b)) => unify(a, b, d + 1)
    | (Ty.Var(i), Ty.Var(j)) => i == j
    | (Ty.Path(h1, l1), Ty.Path(h2, l2)) => h1 == h2 && l1 == l2
    | (Ty.Ap(h1, a1), Ty.Ap(h2, a2)) when h1 == h2 && List.length(a1) == List.length(a2) =>
      List.fold_left2((ok, x, y) => unify(x, y, d) && ok, true, a1, a2)
    /* p33: one declaration: unify the arguments; a declared type against
       a structure is left to the checker (no constraint from it) */
    | (Ty.Data(h1, a1), Ty.Data(h2, a2)) when h1 == h2 && List.length(a1) == List.length(a2) =>
      List.fold_left2((ok, x, y) => unify(x, y, d) && ok, true, a1, a2)
    /* (an alias against a declaration is left to the checker, which unfolds it) */
    | (Ty.Data(_), Ty.Data(_))
    | (Ty.Data(_), _)
    | (_, Ty.Data(_)) => true
    | _ => false
    }
  and bind = (m, t, d) => {
    let t' = resolve(t, d);
    let k = d - dep(m);
    if (t' == Ty.Meta(m)) {
      true;
    } else if (List.mem(m, Ty.metas(t')) || k > 0 && Ty.mentions_vars_below(k, t')) {
      /* infinite, or naming a type variable bound inside m's scope */
      note_bad(m, d, t');
      false;
    } else {
      Hashtbl.replace(sol, m, Ty.shift(- k, t'));
      true;
    };
  };
  List.iter(((a, b, d)) => ignore(unify(a, b, d)), List.rev(s.cons));
  (sol, bad, dep, resolve);
};


/* metas that must not be generalized: the type (==) compares, and every
   meta now equal to it */
let compared = (s: inf, resolve) =>
  List.concat_map(
    ((m, o)) => o == OCompare ? Ty.metas(resolve(Ty.Meta(m), 0)) @ [m] : [],
    s.origin,
  )
  @ List.concat_map(m => Ty.metas(resolve(Ty.Meta(m), 0)) @ [m], s.stuck);

/* ---- marking helpers ------------------------------------------------------ */

/* a function (or a polymorphic value) somewhere in a type: (==) cannot
   compare it */
let rec has_functions = (~seen=[], ctx, a) =>
  switch (deep(ctx, a)) {
  | Ty.Arrow(_)
  | Ty.Forall(_) => true
  | Ty.List(b) => has_functions(~seen, ctx, b)
  | Ty.Record(fs)
  | Ty.Variant(fs) => List.exists(((_, b)) => has_functions(~seen, ctx, b), fs)
  /* p33: a declared type compares if its constructors' fields do; a
     recursive occurrence is assumed fine (coinductively) */
  | Ty.Data(_) as d when List.mem(d, seen) => false
  | Ty.Data(Ty.HRef(_), _) as d => has_functions(~seen=[d, ...seen], ctx, expose(ctx, d))
  | Ty.Kind(_) => true
  | Ty.Sig(_) => true
  | Ty.Pi(_) => true
  /* unknown to be function-free: a type variable, an abstract type */
  | Ty.Var(_)
  | Ty.Path(_)
  | Ty.Ap(_) => true
  | _ => false
  };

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
  /* p31: equality is structural, at any type without functions in it */
  | Prim(Prim.Eq) => (t, Ty.Forall(Ty.Arrow(Ty.Var(0), Ty.Arrow(Ty.Var(0), Ty.Bool))))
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
  | Lam(None, b) when ctx.inf != None =>
    let m = fresh(ctx, OBinder("this parameter's type"));
    let (b', rt) = syn(push(ctx, m), b);
    (Lam(Some(m), b'), Ty.Arrow(m, rt));
  /* p37: a functor, a function whose parameter is a module (its annotation
     a sig, or names one): the body sees the parameter as an open, so its
     types are paths HOpen(0).l; its type is a Pi if the result mentions
     them. A named type that is not a sig gets an empty open (module_binder) */
  | Lam(Some(a), b) when Ty.module_binder(a) =>
    let (inner, is_sig) = module_param(ctx, a);
    let (b', bt) = syn(inner, b);
    /* deep only for a functor: it unfolds paths to see what the result
       mentions, and must not run before inference has solved the body's
       metavariables in an ordinary lambda */
    let bt = is_sig ? deep(inner, bt) : bt;
    /* a result that is not a Pi drops the parameter: where it still
       mentions the parameter's types (written `M.t` when M's annotation
       turned out not to be a sig, e.g. a conflicted alias), they are unknown */
    let ft =
      is_sig && Ty.mentions_head(Ty.HOpen(0), bt)
        ? Ty.Pi(a, bt) : Ty.Arrow(a, Ty.subst_paths0(bt, _ => Some(Ty.Unknown)));
    annotated([a], (Lam(Some(a), b'), ft));
  | Lam(a, b) =>
    let a' = Option.value(a, ~default=Ty.Unknown);
    let (b', rt) = syn(push(ctx, a'), b);
    annotated(Option.to_list(a), (Lam(a, b'), Ty.Arrow(a', rt)));
  | App(f, x) =>
    let (f', ft) = syn(ctx, f);
    let (f', ft) = instantiate(ctx, f', ft);
    let f' =
      switch (f') {
      | TApp(Prim(Prim.Eq), a) when has_functions(ctx, a) => Mark(MNotComparable(Ty.strip_inferred(a)), f')
      | _ => f'
      };
    switch (ft) {
    | Ty.Meta(m) =>
      let a = fresh(ctx, OInternal(m));
      let r = fresh(ctx, OInternal(m));
      constrain(ctx, ft, Ty.Arrow(a, r));
      (App(f', ana(ctx, x, a)), r);
    | _ =>
    switch (whnf(ctx, ft)) {
    | Ty.Arrow(a, r) => (App(f', ana(ctx, x, a)), r)
    | Ty.Pi(s, r) => apply_functor(ctx, f', x, s, r)
    | Ty.Unknown => (App(f', ana(ctx, x, Ty.Unknown)), Ty.Unknown)
    | _ => (App(Mark(MNotFunction(ft), f'), ana(ctx, x, Ty.Unknown)), Ty.Unknown)
    };
    };
  | TLam(b) =>
    let (b', bt) = syn({...ctx, td: ctx.td + 1}, b);
    (TLam(b'), Ty.Forall(bt));
  | TApp(e, a) =>
    let (e', et) = syn(ctx, e);
    stuck(ctx, et);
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
    /* p35: a polymorphic branch (a bare `Maybe.Nothing`) is instantiated
       before the branches are joined (found by the solo baseline) */
    let (a', at) = branch(ctx, a);
    let (b', bt) = branch(ctx, b);
    switch (join(ctx, at, bt)) {
    | Some(j) => (If(c', a', b'), j)
    | None => (Mark(MBranches([at, bt]), If(c', a', b')), Ty.Unknown)
    };
  | Gen(k, b) =>
    let (b', bt) = syn({...ctx, td: ctx.td + k}, b);
    (Gen(k, b'), Ty.foralls(k, bt));
  | Let(e, b) =>
    let start = next_meta(ctx);
    let (e', et) = syn(ctx, e);
    let (e', et) = generalize(ctx, start, e', et);
    if (unnamed_module(ctx, e, et)) {
      opening(ctx, e', et, b, None, (e', b') => Let(e', b'));
    } else {
      let (b', bt) = syn(push(ctx, et), b);
      (Let(e', b'), bt);
    };
  | LetRec(Ty.Unknown, e, b) when ctx.inf != None =>
    let (t', bt, _) = let_rec(ctx, e, b, None);
    (t', bt);
  | LetRec(a, e, b) =>
    let a = a == Ty.Unknown && ctx.inf != None ? fresh(ctx, OBinder("this recursive definition's type")) : a;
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
  /* p33: `Tree.Node` is a constructor: a function of its fields, generic in
     the declaration's parameters */
  | Proj(Ref(h) as r, l) when ctx.env.decl_of(h) != None =>
    switch (ctx.env.decl_of(h)) {
    | Some((n, ctors) as d) =>
      switch (List.assoc_opt(l, ctors)) {
      | Some(fields) =>
        let vars = List.init(n, i => Ty.Var(n - 1 - i));
        let res = Ty.Data(Ty.HRef(h), vars);
        let fs =
          switch (unfold_decl(h, d, vars)) {
          | Some(Ty.Variant(cs)) =>
            switch (List.assoc_opt(l, cs)) {
            | Some(Ty.Record(fs)) => List.map(snd, fs)
            | _ => fields
            }
          | _ => fields
          };
        (t, Ty.foralls(n, List.fold_right((f, acc) => Ty.Arrow(f, acc), fs, res)));
      | None => (Mark(MNoTag(l), Proj(r, l)), Ty.Unknown)
      }
    | None => (t, Ty.Unknown)
    }
  | Proj(e, l) =>
    let (e', et) = syn(ctx, e);
    /* p34: a polymorphic record (an app generalized over a message type
       nothing fixes) is instantiated before projecting, as before applying */
    let (e', et) = instantiate(ctx, e', et);
    project(ctx, e', et, l);
  /* p36: an alias entry; its type is its kind. It may not refer to itself. */
  | Alias(n, body) =>
    let self_ref = Ty.fold((acc, a) => acc || (switch (a) { | Ty.Data(Ty.HRec, _) => true | _ => false }), false, body);
    let bads = Ty.bads(body);
    let t' =
      switch (bads, self_ref) {
      | ([_, ..._], _) => Mark(MBadType(bads), t)
      | (_, true) => Mark(MNeedsAnnotation("an alias cannot refer to itself: declare a type (type T = A | B …) for a recursive one"), t)
      | _ => t
      };
    (t', Ty.Kind(n));
  /* p33: a declaration entry; its type is its kind */
  | Decl(n, ctors) =>
    let bads = List.concat_map(((_, fs)) => List.concat_map(Ty.bads, fs), ctors);
    let arity =
      List.concat_map(
        ((_, fs)) =>
          List.concat_map(
            f =>
              Ty.fold(
                (acc, a) =>
                  switch (a) {
                  | Ty.Data(Ty.HRec, args) when List.length(args) != n => [
                      "the type takes " ++ string_of_int(n) ++ " argument" ++ (n == 1 ? "" : "s"),
                      ...acc,
                    ]
                  | Ty.Data(Ty.HRef(h2), args) =>
                    switch (ctx.env.decl_of(h2)) {
                    | Some((m, _)) when m != List.length(args) => [
                        Ty.show(a) ++ ": takes " ++ string_of_int(m) ++ " argument" ++ (m == 1 ? "" : "s"),
                        ...acc,
                      ]
                    | _ => acc
                    }
                  | _ => acc
                  },
                [],
                f,
              ),
            fs,
          ),
        ctors,
      );
    let t' =
      switch (bads, arity, dups(List.map(fst, ctors))) {
      | ([_, ..._], _, _) => Mark(MBadType(bads), t)
      | (_, [m, ..._], _) => Mark(MNeedsAnnotation(m), t)
      | (_, _, Some(c)) => Mark(MDuplicate(c), t)
      | _ => t
      };
    (t', Ty.Kind(n));
  /* p33: `{ e with l = x }` keeps e's record type; each l must be a field */
  | Update(e, fs) =>
    let (e', et) = syn(ctx, e);
    stuck(ctx, et);
    switch (expose(ctx, et)) {
    | Ty.Record(ts) =>
      let fs' =
        List.map(
          ((l, x)) =>
            switch (List.assoc_opt(l, ts)) {
            | Some(a) => (l, ana(ctx, x, a))
            | None => (l, Mark(MNoField(l), fst(syn(ctx, x))))
            },
          fs,
        );
      (Update(e', fs'), et);
    | Ty.Unknown => (Update(e', List.map(((l, x)) => (l, fst(syn(ctx, x))), fs)), Ty.Unknown)
    | _ => (Update(Mark(MNotRecord(et), e'), List.map(((l, x)) => (l, fst(syn(ctx, x))), fs)), Ty.Unknown)
    };
  | Builtin(b) =>
    switch (Builtins.signature(b)) {
    | Some(ty) => (t, ty)
    | None => (Mark(MUnbound("#" ++ b), t), Ty.Unknown)
    }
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
  /* inference's own mark survives the re-check after filling */
  | Mark(MUnfillable(_) as m, e) =>
    let (e', ty) = syn(ctx, e);
    (Mark(m, e'), ty);
  | Mark(_, e) => syn(ctx, e)
  /* p32: a check wants a Bool (an `a == b` is one) and makes a Test */
  | Expect(k, e) => (Expect(k, ana(ctx, e, Ty.Bool)), Ty.Test)
  }

/* `let rec f = e in b` with no annotation: f is a meta inside e; if what
   is left of it after e can be generalized, the result is
   `let f = /\'..(let rec f = e in f) in b`, so b may use f at many types */
and let_rec = (ctx, e, b, want) => {
  let start = next_meta(ctx);
  let a = fresh(ctx, OBinder("this recursive definition's type"));
  let ctx' = push(ctx, a);
  let e' = ana(ctx', e, a);
  switch (generalize(ctx, start, LetRec(a, e', Bound(0)), a)) {
  | (Gen(_) as g, pt) =>
    let ctx'' = push(ctx, pt);
    switch (want) {
    | Some(w) => (Let(g, ana(ctx'', b, w)), w, ())
    | None =>
      let (b', bt) = syn(ctx'', b);
      (Let(g, b'), bt, ());
    };
  | _ =>
    switch (want) {
    | Some(w) => (LetRec(a, e', ana(ctx', b, w)), w, ())
    | None =>
      let (b', bt) = syn(ctx', b);
      (LetRec(a, e', b'), bt, ());
    }
  };
}

/* Let-polymorphism (ML's, with no value restriction: terms are pure). The
   metas left unsolved in a let-bound type, made while checking it, at this
   depth, and not in any variable in scope (or compared by ==), become type
   variables: the term is wrapped in an inserted abstraction (`Gen`), and
   its type in as many foralls. Its uses then instantiate it afresh. */
and generalize = (ctx, start, e', et) =>
  switch (ctx.inf) {
  | None => (e', et)
  | Some(s) =>
    let (_, bad, dep, resolve) = solve(s);
    let et' = resolve(deep(ctx, ~metas=true, et), ctx.td);
    let in_scope = List.concat_map(v => Ty.metas(resolve(v.ty, ctx.td)), ctx.vars);
    let no = compared(s, resolve);
    let g =
      List.filter(
        m => m >= start && !Hashtbl.mem(bad, m) && !List.mem(m, in_scope) && !List.mem(m, no) && dep(m) == ctx.td,
        Ty.metas(et'),
      );
    switch (g) {
    | [] => (e', et)
    | _ =>
      let id = List.length(s.gens);
      s.gens = [(id, g), ...s.gens];
      let k = List.length(g);
      let rec index = (i, l) =>
        switch (l) {
        | [] => None
        | [x, ...r] => x == i ? Some(0) : Option.map(n => n + 1, index(i, r))
        };
      let body =
        Ty.map_vm(
          (_, i) => Ty.Var(i),
          (depth, m) =>
            switch (index(m, g)) {
            | Some(i) => Ty.Var(depth + k - 1 - i)
            | None => Ty.Meta(m)
            },
          0,
          Ty.shift(k, et'),
        );
      (Gen(id, e'), Ty.foralls(k, body));
    };
  }

/* p31: a let-bound module with abstract types and no name (not a ref, which
   is strengthened) is opened, so `let M = … :> sig { type t … } in M.t`
   works as `open … as M in` does */
and unnamed_module = (ctx, e, et) =>
  switch (e, whnf(ctx, et)) {
  | (Ref(_), _) => false
  | (_, Ty.Sig(cs)) => Ty.opaques(cs) != []
  | _ => false
  }

/* p35: a branch of an if or a case, synthesized and, if polymorphic,
   instantiated, so the branches can be joined */
and branch = (ctx, b) => {
  let (b', bt) = syn(ctx, b);
  instantiate(ctx, b', bt);
}

/* inference: a polymorphic value used as a function or against a
   non-polymorphic type is applied to metas for its type arguments */
and instantiate = (ctx, e', et) =>
  switch (ctx.inf, is_meta(et) ? Ty.Unknown : whnf(ctx, et)) {
  | (Some(_), Ty.Forall(body)) =>
    let m = fresh(ctx, e' == Prim(Prim.Eq) ? OCompare : OBinder("a type argument"));
    instantiate(ctx, TApp(e', m), Ty.subst0(body, m));
  | _ => (e', et)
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
and project = (ctx, e', et, l) => {
  stuck(ctx, et);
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
  };
}

/* `case s of { `l x -> b | … }`, synthesizing (want = None) or checking */
and case = (ctx, s, arms, want) => {
  let (s', st) = syn(ctx, s);
  stuck(ctx, st);
  let (s', tags) =
    switch (expose(ctx, st)) {
    | Ty.Variant(tags) => (s', Some(tags))
    | Ty.Unknown => (s', None)
    | _ => (Mark(MNotVariant(st), s'), None)
    };
  let arm = ((l, b)) => {
    let (payload, known) =
      switch (tags) {
      | _ when l == "_" => (st, true)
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
      | None => branch(ctx', b)
      };
    /* p37, after phase 11: a constructor pattern `A x y` desugars to a
       chain of projections `_0`, `_1`, … from the payload (which no one
       else can name); fewer than the constructor's fields is marked (it
       bound the first ones and dropped the rest) */
    let rec chain = (k, t: Linked.t) =>
      switch (t) {
      | Let(Proj(Bound(i), f), rest) when i == k && f == "_" ++ string_of_int(k) => chain(k + 1, rest)
      | _ => k
      };
    let named = chain(0, b);
    let fields =
      switch (whnf(ctx, payload)) {
      | Ty.Record(fs) when fs != [] && List.for_all(((f, _)) => String.length(f) > 1 && f.[0] == '_', fs) => List.length(fs)
      | _ => 0
      };
    let b' = l != "_" && named > 0 && named < fields ? Mark(MArity(l, fields, named), b') : b';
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
  | Some(_) when List.mem_assoc("_", arms) => (t', ty)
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
    switch (st) {
    | Ty.Meta(m) =>
      let e = fresh(ctx, OInternal(m));
      constrain(ctx, st, Ty.List(e));
      (s', e);
    | _ =>
    switch (whnf(ctx, st)) {
    | Ty.List(a) => (s', a)
    | Ty.Unknown => (s', Ty.Unknown)
    | _ => (Mark(MNotList(st), s'), Ty.Unknown)
    };
    };
  let ctx' = push(push(ctx, elt), Ty.List(elt));
  switch (want) {
  | Some(w) => (ListCase(s', ana(ctx, n, w), ana(ctx', c, w)), w)
  | None =>
    let (n', nt) = branch(ctx, n);
    let (c', ct) = branch(ctx', c);
    switch (join(ctx, nt, ct)) {
    | Some(j) => (ListCase(s', n', c'), j)
    | None => (Mark(MBranches([nt, ct]), ListCase(s', n', c')), Ty.Unknown)
    };
  };
}

/* `open e as M in b`: M's opaque types are the paths %open0.t inside b */
and open_ = (ctx, e, b, want) => {
  let (e', et) = syn(ctx, e);
  stuck(ctx, et);
  opening(ctx, e', et, b, want, (e', b') => Open(e', b'));
}

/* the body of `open e as M in b` (or of `let M = e in b` when e is a module
   with no name, p31): M's abstract types are local paths, marked if they
   would escape */
and opening = (ctx, e', et, b, want, rebuild) => {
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
  | Some(w) => (rebuild(e', ana(inner, b, Ty.shift_opens(1, w))), w)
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
      (Mark(MEscapes(String.concat(", ", List.sort_uniq(compare, escaping))), rebuild(e', b')), Ty.Unknown);
    } else {
      (rebuild(e', b'), Ty.shift_opens(-1, bt));
    };
  };
}
/* p37: applying a functor. The argument's own (strengthened) sig says
   what each of the parameter's types is: for a module named by a hash, the
   path `#h.t`, so `F M` and `F M` share their types (applicative, by the
   argument's hash); for an opened module, its local path. A type the
   argument leaves opaque (a sealed struct written in place) has no name
   outside, so the result is marked where it mentions it. */
and apply_functor = (ctx, f', x, s, r) => {
  let (x', xt) = syn(ctx, x);
  let x' = sub(ctx, xt, s) ? x' : Mark(MInconsistent(s, xt), x');
  let known =
    switch (whnf(ctx, xt)) {
    | Ty.Sig(xcs) =>
      List.filter_map(
        fun
        | (l, Ty.Manifest(a)) => Some((l, a))
        | _ => None,
        xcs,
      )
    | _ => []
    };
  let missing =
    List.filter(
      l => !List.mem_assoc(l, known),
      List.filter_map(
        fun
        | Ty.Path(Ty.HOpen(0), l) => Some(l)
        | _ => None,
        Ty.fold((acc, t) => [t, ...acc], [], r),
      ),
    );
  switch (whnf(ctx, xt), missing) {
  | (Ty.Unknown, _) => (App(f', x'), Ty.Unknown)
  | (_, []) => (App(f', x'), Ty.subst_paths0(r, l => List.assoc_opt(l, known)))
  | (_, ls) => (Mark(MEscapes(String.concat(", ", List.sort_uniq(compare, ls))), App(f', x')), Ty.Unknown)
  };
}
/* the context a module parameter's body is checked in, and whether its
   annotation is a sig */
and module_param = (ctx, a) => {
  let cs =
    switch (whnf(ctx, expose(ctx, a))) {
    | Ty.Sig(cs) => Some(cs)
    | _ => None
    };
  let inner = {...ctx, opens: [{comps: Option.value(cs, ~default=[]), otd: ctx.td, ood: od(ctx)}, ...ctx.opens]};
  switch (cs) {
  | Some(cs) => (push(inner, strengthen(Ty.HOpen(0), List.map(((l, c)) => (l, shift_open_comp(c)), cs))), true)
  | None => (push(inner, Ty.shift_opens(1, a)), false)
  };
}
and shift_open_comp = c =>
  switch (c) {
  | Ty.Opaque(n) => Ty.Opaque(n)
  | Ty.Manifest(a) => Ty.Manifest(Ty.shift_opens(1, a))
  | Ty.Val(a) => Ty.Val(Ty.shift_opens(1, a))
  }

/* ---- analysis -------------------------------------------------------------- */

and ana = (ctx: ctx, t: Linked.t, want: Ty.t): Linked.t =>
  switch (t, is_meta(want) ? want : expose(ctx, want)) {
  | (Lam(None, b), Ty.Meta(m)) =>
    let a = fresh(ctx, OInternal(m));
    let r = fresh(ctx, OInternal(m));
    constrain(ctx, want, Ty.Arrow(a, r));
    Lam(Some(a), ana(push(ctx, a), b, r));
  | (Lam(None, b), Ty.Unknown) when ctx.inf != None =>
    let m = fresh(ctx, OBinder("this parameter's type"));
    Lam(Some(m), ana(push(ctx, m), b, Ty.Unknown));
  | (LetRec(Ty.Unknown, e, b), _) when ctx.inf != None =>
    let (t', _, _) = let_rec(ctx, e, b, Some(want));
    t';
  | (Mark(MUnfillable(_) as m, e), _) => Mark(m, ana(ctx, e, want))
  /* the parameter's type comes from the expected type: recorded as
     inferred (erasure drops it), so the typed term says what it is */
  | (Lam(None, b), Ty.Arrow(a, r)) => Lam(Some(Ty.Inferred(a)), ana(push(ctx, a), b, r))
  | (Lam(None, b), Ty.Unknown) => Lam(None, ana(push(ctx, Ty.Unknown), b, Ty.Unknown))
  /* a module parameter: a functor is synthesized; a named type that is
     not a sig is checked as before, one (empty) open deeper */
  | (Lam(Some(a'), b), _) when Ty.module_binder(a') =>
    switch (module_param(ctx, a'), want) {
    | ((inner, false), Ty.Arrow(a, r)) =>
      let b' = ana(inner, b, Ty.shift_opens(1, r));
      let t' = fst(annotated([a'], (Lam(Some(a'), b'), ())));
      sub(ctx, a, a') ? t' : Mark(MInconsistent(want, Ty.Arrow(a', Ty.Unknown)), t');
    | _ =>
      let (t', got) = syn(ctx, t);
      sub(ctx, got, want) ? t' : Mark(MInconsistent(want, got), t');
    }
  | (Lam(Some(a'), b), Ty.Arrow(a, r)) =>
    let b' = ana(push(ctx, a'), b, r);
    let t' = fst(annotated([a'], (Lam(Some(a'), b'), ())));
    sub(ctx, a, a') ? t' : Mark(MInconsistent(want, Ty.Arrow(a', Ty.Unknown)), t');
  | (TLam(b), Ty.Forall(body)) => TLam(ana({...ctx, td: ctx.td + 1}, b, body))
  | (TLam(b), Ty.Unknown) => TLam(ana({...ctx, td: ctx.td + 1}, b, Ty.Unknown))
  | (Let(e, b), _) =>
    let start = next_meta(ctx);
    let (e', et) = syn(ctx, e);
    let (e', et) = generalize(ctx, start, e', et);
    unnamed_module(ctx, e, et)
      ? fst(opening(ctx, e', et, b, Some(want), (e', b') => Let(e', b'))) : Let(e', ana(push(ctx, et), b, want));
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
  | (_, w) =>
    let (t', got) = syn(ctx, t);
    let (t', got) =
      switch (w) {
      | Ty.Forall(_)
      | Ty.Unknown => (t', got)
      | _ => instantiate(ctx, t', got)
      };
    sub(ctx, got, want) ? t' : Mark(MInconsistent(want, got), t');
  };

/* ---- inference: solve, fill, check again -------------------------------- */

/* Fill the metas of the first pass's output: a solved parameter gets an
   inferred annotation, an inserted type application its argument; an
   unfillable one stays `?` and is marked where it was made (a meta made
   while matching another meta blames that one). A generalized meta becomes
   the type variable its `Gen` binds. The first pass's own marks are
   dropped: the re-check places them again.

   Types in the first pass count only the binders that were written; under
   an inserted `Gen` every type is re-indexed: `cx` lists the binders in
   scope, innermost first, written (`None`) or inserted (`Some(meta)`). */
let elaborate = (s: inf, t: Linked.t): Linked.t => {
  let (sol, bad, dep, resolve) = solve(s);
  let rec root = m =>
    switch (List.assoc_opt(m, s.origin)) {
    | Some(OInternal(p)) => root(p)
    | _ => m
    };
  let blamed: Hashtbl.t(int, list(Ty.t)) = Hashtbl.create(4);
  Hashtbl.iter(
    (m, ts) => {
      let r = root(m);
      let have = Option.value(Hashtbl.find_opt(blamed, r), ~default=[]);
      Hashtbl.replace(blamed, r, have @ List.filter(t => !List.mem(t, have), ts));
    },
    bad,
  );
  let generalized = List.concat_map(snd, s.gens);
  let unfillable = m => Hashtbl.mem(bad, m);
  /* solved metas replaced (recursively), at `d` written binders; a
     generalized one kept for `index`; any other one is `?` */
  let rec fill = (ty, d) =>
    Ty.map_metas(
      n =>
        switch (Hashtbl.find_opt(sol, n)) {
        | Some(u) when !unfillable(n) => fill(Ty.shift(d - dep(n), u), d)
        | _ => List.mem(n, generalized) ? Ty.Meta(n) : Ty.Unknown
        },
      ty,
    );
  let written = cx => List.length(List.filter(Option.is_none, cx));
  /* re-index a first-pass type for the binders in `cx` */
  let index = (cx, ty) => {
    let rec nth_written = (j, cx, pos) =>
      switch (cx) {
      | [] => None
      | [None, ...r] => j == 0 ? Some(pos) : nth_written(j - 1, r, pos + 1)
      | [Some(_), ...r] => nth_written(j, r, pos + 1)
      };
    let rec find_meta = (m, cx, pos) =>
      switch (cx) {
      | [] => None
      | [Some(n), ..._] when n == m => Some(pos)
      | [_, ...r] => find_meta(m, r, pos + 1)
      };
    Ty.map_vm(
      (k, i) =>
        i < k
          ? Ty.Var(i)
          : (
            switch (nth_written(i - k, cx, 0)) {
            | Some(p) => Ty.Var(p + k)
            | None => Ty.Var(i)
            }
          ),
      (k, m) =>
        switch (find_meta(m, cx, 0)) {
        | Some(p) => Ty.Var(p + k)
        | None => Ty.Unknown
        },
      0,
      fill(ty, written(cx)),
    );
  };
  let clean = ts => List.map(t => index([], resolve(t, 0)), ts);
  let what = m =>
    switch (List.assoc_opt(m, s.origin)) {
    | Some(OBinder(w)) => w
    | Some(OCompare) => "the type (==) compares"
    | _ => "a type"
    };
  let at = (cx, m, node: option(Ty.t) => Linked.t): Linked.t => {
    let solved =
      switch (Hashtbl.find_opt(sol, m)) {
      | Some(_) when !unfillable(m) => Some(index(cx, Ty.Meta(m)))
      | _ => List.mem(m, generalized) ? Some(index(cx, Ty.Meta(m))) : None
      };
    switch (Hashtbl.find_opt(blamed, m)) {
    | Some(ts) when root(m) == m => Mark(MUnfillable(what(m), clean(ts)), node(None))
    | _ => node(solved)
    };
  };
  let rec go = (cx, t: Linked.t): Linked.t =>
    switch (t) {
    | Mark(_, e) => go(cx, e)
    | Lam(Some(Ty.Meta(m)), b) =>
      let b' = go(cx, b);
      at(cx, m, a => Lam(Option.map(a => Ty.Inferred(a), a), b'));
    | LetRec(Ty.Meta(m), e, b) =>
      let (e', b') = (go(cx, e), go(cx, b));
      at(cx, m, a => LetRec(Option.fold(~none=Ty.Unknown, ~some=a => Ty.Inferred(a), a), e', b'));
    | TApp(e, Ty.Meta(m)) =>
      let e' = go(cx, e);
      at(cx, m, a => TApp(e', Ty.Inferred(Option.value(a, ~default=Ty.Unknown))));
    | TLam(b) => TLam(go([None, ...cx], b))
    | Gen(id, b) =>
      let g = Option.value(List.assoc_opt(id, s.gens), ~default=[]);
      Gen(List.length(g), go(List.rev_map(m => Some(m), g) @ cx, b));
    | _ => Linked.map_kids(go(cx), ty => index(cx, ty), t)
    };
  go([], t);
};

/* A term's typed form and type. Total: every term gets one. */
/* p31: two passes when anything was left to infer — mark with metas while
   collecting constraints, solve, fill, and check the filled term again
   (without inference), so marks are placed bidirectionally as before. A
   term's inferred types depend only on the term and the types of its refs,
   so the typed level is still memoised per hash. */
let term = (~infer=true, env: env, t: Linked.t): (Linked.t, Ty.t) =>
  if (!infer) {
    syn(empty(env), t);
  } else {
    let s = {next: 0, depth: [], origin: [], cons: [], gens: [], stuck: []};
    let ctx = {...empty(env), inf: Some(s)};
    let (t1, ty1) = syn(ctx, t);
    if (s.next == 0) {
      (t1, Ty.strip_inferred(ty1));
    } else {
      /* what is still open in the term's own type is generalized too */
      let (t1, _) = generalize(ctx, 0, t1, ty1);
      let (t2, ty2) = syn(empty(env), elaborate(s, t1));
      (t2, Ty.strip_inferred(ty2));
    };
  };
