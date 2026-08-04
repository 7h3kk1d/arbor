/* Surface -> internal translation with name resolution. Lam/Let bind by name on
   the surface and by de Bruijn index internally. Free names resolve through the
   namespace to Ref(hash); the bound hash must denote the right sort (a term in
   expression position, a type in type position). Surface types resolve to
   *registered* type hashes (so compound types are shared / content-addressed).

   p17 adds three pieces of context beyond `ctx`/`tvs`:

   - `mtypes` — locally-manifest type names (a sig's `type u = T` components, a
     struct's type members, an opened module's manifest members as `M.u`). Each
     entry carries the tvs-depth at which its hash was resolved; uses at deeper
     tvs shift the hash by the difference.
   - `tctx` — the *types* of the term binders, mirroring `ctx`. Needed because
     `open e as M in body` must know `e`'s signature at resolve time (to bind
     `M.t`-style type names at the right TVar ranks). Entries are options: a
     binder whose type could not be synthesized resolves fine until something
     actually needs it.
   - `mint` — a mint source for label minting. Sig declarations and struct
     members are mint sites (authoring a signature or a module implementation
     declares its member names); record literals and projections still require
     already-bound labels. */

let (let*) = Result.bind;

let rec lookup_ctx = (ctx: list(string), name: string): option(int) =>
  switch (ctx) {
  | [] => None
  | [h, ...rest] =>
    if (h == name) {
      Some(0);
    } else {
      Option.map(i => i + 1, lookup_ctx(rest, name));
    }
  };

/* Resolve a record/sig/struct member name to a label hash. An already-bound
   label is reused (intentional sharing by name); an unbound name mints a fresh
   label and binds it *only* when `mint` is supplied (type-declaration and
   struct-member gestures). Elsewhere (record literals, projections) an unbound
   field name is an error — declare the type first. */
let resolve_label =
    (~ns: Namespace.t, ~st: Store.t, ~mint: option(Mint.source), name: string)
    : result(Hash.t, string) =>
  switch (Namespace.resolve(ns, name)) {
  | Some(h) =>
    switch (Store.find(st, h)) {
    | Some(Definition.Label(_)) => Ok(h)
    | _ => Error("'" ++ name ++ "' is bound but is not a label")
    }
  | None =>
    switch (mint) {
    | Some(src) =>
      let lh = Store.ingest_label(st, Label.create(Mint.fresh(src)));
      (try(Namespace.rebind(ns, ~name, lh)) {
       | _ => ()
       });
      Ok(lh);
    | None => Error("unbound field label: " ++ name)
    }
  };

/* manifest-type entries: (surface name, resolved hash, tvs-depth at entry) */
type mtypes = list((string, Hash.t, int));

let find_mtype = (mtypes: mtypes, name: string): option((Hash.t, int)) =>
  List.find_map(
    ((n, h, d)) => n == name ? Some((h, d)) : None,
    mtypes,
  );

let dup_names = (names: list(string)): option(string) => {
  let rec go = seen =>
    fun
    | [] => None
    | [n, ...rest] => List.mem(n, seen) ? Some(n) : go([n, ...seen], rest);
  go([], names);
};

/* A parameterized synonym used bare, e.g. `Ui` where `Ui[Int]` was meant. Worth a
   specific message: the name IS bound, just not to a type of kind *. */
let needs_args = (name: string, params: list(string)): string =>
  "'"
  ++ name
  ++ "' is a parameterized type synonym; supply "
  ++ string_of_int(List.length(params))
  ++ " argument(s), e.g. "
  ++ name
  ++ "["
  ++ String.concat(", ", List.map(_ => "Int", params))
  ++ "]";

/* `tvs` is the type-variable context (innermost first), pushed by `forall`/`/\`
   and (k at a time, in rank order) by `open ... as M in`. A `Named` bound there
   resolves to a de Bruijn `TVar`; next it is tried as a locally-manifest type
   (`mtypes`); otherwise it is a namespace type. */
let rec resolve_ty =
        (
          ~ns: Namespace.t,
          ~st: Store.t,
          ~tvs: list(string)=[],
          ~mint: option(Mint.source)=None,
          ~mtypes: mtypes=[],
          s: Surface_ty.t,
        )
        : result(Hash.t, string) =>
  switch (s) {
  | Surface_ty.Int => Ok(Store.int_type(st))
  | Surface_ty.Bool => Ok(Store.bool_type(st))
  | Surface_ty.Str => Ok(Store.str_type(st))
  | Surface_ty.Arrow(a, b) =>
    let* ah = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, a);
    let* bh = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, b);
    Ok(Store.ingest_type(st, Tnode.Arrow(ah, bh)));
  | Surface_ty.Product(a, b) =>
    let* ah = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, a);
    let* bh = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, b);
    Ok(Store.ingest_type(st, Tnode.Product(ah, bh)));
  | Surface_ty.Forall(name, body) =>
    let* bh = resolve_ty(~ns, ~st, ~tvs=[name, ...tvs], ~mint, ~mtypes, body);
    Ok(Store.ingest_type(st, Tnode.Forall(bh)));
  | Surface_ty.List(elem) =>
    let* eh = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, elem);
    Ok(Store.ingest_type(st, Tnode.List(eh)));
  /* A parameterized type synonym applied: `Ui[A, B]`. Expansion needs no new
     substitution machinery, because `mtypes` already means precisely "this
     surface name stands for an already-resolved type hash, recorded with the
     tvs-depth at which it was resolved".

     Two scoping details that matter:
     - the ARGUMENTS resolve in the caller's scope (they may mention the caller's
       type variables);
     - the BODY resolves with `~tvs=[]`, so a synonym can never capture a
       caller's type variable. Recording each parameter at depth 0 then makes
       `find_mtype`'s existing shift do the right thing: an argument mentioning
       the caller's `TVar(k)` is shifted past however many binders the body
       introduces around the use site. */
  | Surface_ty.App(name, args) =>
    let rec go = (acc, as_) =>
      switch (as_) {
      | [] => Ok(List.rev(acc))
      | [a, ...rest] =>
        let* ah = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, a);
        go([ah, ...acc], rest);
      };
    let* ahs = go([], args);
    expand_synonym(~ns, ~st, ~mint, ~name, ahs);
  | Surface_ty.Mu(name, body) =>
    /* one binder, exactly like Forall: the recursive occurrence is TVar(0) */
    let* bh = resolve_ty(~ns, ~st, ~tvs=[name, ...tvs], ~mint, ~mtypes, body);
    Ok(Store.ingest_type(st, Tnode.Mu(bh)));
  | Surface_ty.Variant(arms) =>
    /* a variant declaration is a MINT SITE for its tags, exactly as a record
       declaration is for its fields — same label sort, same sharing rule */
    let rec go = (acc, fs) =>
      switch (fs) {
      | [] => Ok(List.rev(acc))
      | [(tag, aty), ...rest] =>
        let* lh = resolve_label(~ns, ~st, ~mint, tag);
        let* ah = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, aty);
        go([(lh, ah), ...acc], rest);
      };
    switch (dup_names(List.map(fst, arms))) {
    | Some(n) => Error("variant: duplicate tag '" ++ n ++ "'")
    | None =>
      let* arms' = go([], arms);
      Ok(Store.ingest_type(st, Tnode.Variant(arms')));
    };
  | Surface_ty.Record(fields) =>
    let rec go = (acc, fs) =>
      switch (fs) {
      | [] => Ok(List.rev(acc))
      | [(fname, fsty), ...rest] =>
        let* lh = resolve_label(~ns, ~st, ~mint, fname);
        let* fh = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, fsty);
        go([(lh, fh), ...acc], rest);
      };
    let* fields' = go([], fields);
    Ok(Store.ingest_type(st, Tnode.Record(fields')));
  | Surface_ty.Sig(items) =>
    /* the rank rule: opaque components bind TVars by label-hash sort order, so
       resolve every opaque's label first, then resolve payloads under a tvs
       extended with the opaque names in rank order (position = TVar index).
       Opaques are visible everywhere in the sig (order-insensitive); manifest
       names are declare-before-use and inline (no binding). */
    let item_name = (
      fun
      | Surface_ty.Stype(n)
      | Surface_ty.Stype_eq(n, _)
      | Surface_ty.Sfield(n, _) => n
    );
    switch (dup_names(List.map(item_name, items))) {
    | Some(n) => Error("sig: duplicate component name '" ++ n ++ "'")
    | None =>
      let rec with_labels = (acc, its) =>
        switch (its) {
        | [] => Ok(List.rev(acc))
        | [it, ...rest] =>
          let* lh = resolve_label(~ns, ~st, ~mint, item_name(it));
          with_labels([(it, lh), ...acc], rest);
        };
      let* labeled = with_labels([], items);
      let opaques =
        List.filter_map(
          ((it, lh)) =>
            switch (it) {
            | Surface_ty.Stype(n) => Some((lh, n))
            | _ => None
            },
          labeled,
        );
      let ranked =
        List.sort(((l1, _), (l2, _)) => String.compare(l1, l2), opaques);
      let tvs' = List.map(snd, ranked) @ tvs;
      let rec go = (acc, mts, its) =>
        switch (its) {
        | [] => Ok(List.rev(acc))
        | [(it, lh), ...rest] =>
          switch (it) {
          | Surface_ty.Stype(_) => go([(lh, Tnode.Sopaque), ...acc], mts, rest)
          | Surface_ty.Stype_eq(name, sty) =>
            let* eh = resolve_ty(~ns, ~st, ~tvs=tvs', ~mint, ~mtypes=mts, sty);
            go(
              [(lh, Tnode.Smanifest(eh)), ...acc],
              [(name, eh, List.length(tvs')), ...mts],
              rest,
            );
          | Surface_ty.Sfield(_, sty) =>
            let* fh = resolve_ty(~ns, ~st, ~tvs=tvs', ~mint, ~mtypes=mts, sty);
            go([(lh, Tnode.Sval(fh)), ...acc], mts, rest)
          }
        };
      let* comps = go([], mtypes, labeled);
      Ok(Store.ingest_type(st, Tnode.Sig(comps)));
    };
  | Surface_ty.Named(name) =>
    switch (lookup_ctx(tvs, name)) {
    | Some(i) => Ok(Store.ingest_type(st, Tnode.TVar(i)))
    | None =>
      switch (find_mtype(mtypes, name)) {
      | Some((h, entry_depth)) =>
        let d = List.length(tvs) - entry_depth;
        if (d == 0) {
          Ok(h);
        } else {
          let env = Store.build_env(st);
          Ok(Typecheck.shift_ty(env, d, 0, h));
        };
      | None =>
        switch (Namespace.find_synonym(ns, name)) {
        | Some({Namespace.params, _}) => Error(needs_args(name, params))
        | None =>
          switch (Namespace.resolve(ns, name)) {
          | None => Error("unbound type name: " ++ name)
          | Some(h) =>
            switch (Store.find(st, h)) {
            | Some(Definition.Type(_)) => Ok(h)
            | Some(Definition.Term(_)) =>
              Error("'" ++ name ++ "' is a term, not a type")
            | Some(Definition.Label(_)) =>
              Error("'" ++ name ++ "' is a label, not a type")
            | None => Error("dangling type binding: " ++ name)
            }
          }
        }
      }
    }
  }

/* Expand `name[args]` with the arguments already resolved to hashes. Factored out
   of the `App` case because callers outside the resolver hold hashes rather than
   surface syntax — the rich-editor protocol asks for `Ui[model]` where `model` is
   whatever type it read off a provider's sig.

   The result is recorded in the namespace's expansion memo, which is the only
   thing that lets a printer say `Ui[Colour]` again: the expansion's bytes carry
   no trace of the notation that produced them. */
and expand_synonym =
    (
      ~ns: Namespace.t,
      ~st: Store.t,
      ~mint: option(Mint.source)=None,
      ~name: string,
      args: list(Hash.t),
    )
    : result(Hash.t, string) =>
  switch (Namespace.find_synonym(ns, name)) {
  | None =>
    Error(
      "'"
      ++ name
      ++ "' is not a parameterized type synonym (nothing to apply arguments to)",
    )
  | Some({Namespace.params, body, _}) =>
    if (List.length(params) != List.length(args)) {
      Error(
        "type synonym '"
        ++ name
        ++ "' takes "
        ++ string_of_int(List.length(params))
        ++ " argument(s), given "
        ++ string_of_int(List.length(args)),
      );
    } else {
      let binds = List.map2((p, a) => (p, a, 0), params, args);
      let* h = resolve_ty(~ns, ~st, ~tvs=[], ~mint, ~mtypes=binds, body);
      Namespace.record_expansion(ns, h, name, args);
      Ok(h);
    }
  };

/* Does a surface type mention `name` at all (bare or applied)? Used to give a
   self-referential synonym a message that points at the right tool. */
let rec mentions_ty = (name: string, s: Surface_ty.t): bool =>
  switch (s) {
  | Surface_ty.Int
  | Surface_ty.Bool
  | Surface_ty.Str => false
  | Surface_ty.Named(n) => n == name
  | Surface_ty.App(n, args) =>
    n == name || List.exists(mentions_ty(name), args)
  | Surface_ty.List(t)
  | Surface_ty.Forall(_, t)
  | Surface_ty.Mu(_, t) => mentions_ty(name, t)
  | Surface_ty.Arrow(a, b)
  | Surface_ty.Product(a, b) =>
    mentions_ty(name, a) || mentions_ty(name, b)
  | Surface_ty.Record(fs)
  | Surface_ty.Variant(fs) =>
    List.exists(((_, t)) => mentions_ty(name, t), fs)
  | Surface_ty.Sig(items) =>
    List.exists(
      fun
      | Surface_ty.Stype(_) => false
      | Surface_ty.Stype_eq(_, t)
      | Surface_ty.Sfield(_, t) => mentions_ty(name, t),
      items,
    )
  };

/* Declare `name[params] = body`.

   Validation and label-minting are the same act: resolve the body once with every
   parameter standing for `Int`. Any argument would do — types have no kinds here,
   so a body that resolves for one resolves for all — and doing it eagerly means a
   typo in a vocabulary declaration is reported at the declaration rather than at
   the first use, and a `variant { … }` in the body mints its tags there (the
   declaration is the mint site, as for every other type declaration).

   A redefinition is probed with the OLD definition out of scope, so `A[x] = A[x]`
   is rejected instead of quietly becoming a synonym that expands forever. With
   that, declare-before-use makes expansion cycles unrepresentable rather than
   merely detected — there is no occurs check anywhere in the expander. */
let declare_synonym =
    (
      ~ns: Namespace.t,
      ~st: Store.t,
      ~mint: option(Mint.source)=None,
      ~name: string,
      ~params: list(string),
      ~src: string,
      body: Surface_ty.t,
    )
    : result(unit, string) =>
  if (params == []) {
    Error(
      "a type synonym needs at least one parameter (a plain type is an ordinary binding)",
    );
  } else {
    switch (dup_names(params)) {
    | Some(p) => Error("type synonym: duplicate parameter '" ++ p ++ "'")
    | None when mentions_ty(name, body) =>
      Error(
        "type synonym '"
        ++ name
        ++ "' cannot refer to itself: expansion is textual, so there is nothing to"
        ++ " take a fixpoint of. Use `mu` for a recursive type.",
      )
    | None =>
      let previous = Namespace.find_synonym(ns, name);
      Namespace.undefine_synonym(ns, ~name);
      let ints = List.map(_ => Store.int_type(st), params);
      let probe = List.map2((p, a) => (p, a, 0), params, ints);
      let define = () =>
        try(Ok(Namespace.define_synonym(ns, ~name, ~params, ~src, body))) {
        | Namespace.Name_reserved(n) => Error("reserved name: " ++ n)
        };
      switch (resolve_ty(~ns, ~st, ~tvs=[], ~mint, ~mtypes=probe, body)) {
      | Error(e) =>
        switch (previous) {
        | Some({Namespace.params, body, src}) =>
          Namespace.define_synonym(ns, ~name, ~params, ~src, body)
        | None => ()
        };
        Error(e);
      | Ok(h) =>
        let r = define();
        /* the probe IS an expansion of `name[Int, …]`, so record it — `Ui[Int]`
           then prints as notation without anyone having written it. AFTER
           `define`, which forgets this name's old entries (and would otherwise
           forget the one just recorded). */
        Namespace.record_expansion(ns, h, name, ints);
        r;
      };
    };
  };

let op_to_node = (op: Surface.prim_op): Node.prim_op =>
  switch (op) {
  | Surface.Add => Node.Add
  | Surface.Sub => Node.Sub
  | Surface.Mul => Node.Mul
  | Surface.Concat => Node.Concat
  | Surface.Div => Node.Div
  | Surface.Eq => Node.Eq
  };

/* the term binders' types (mirrors ctx); None = could not be synthesized */
type tctx = list(option(Hash.t));

/* Try to synthesize a resolved term's type with the binder types we tracked.
   None when some enclosing binder's type is unknown or synthesis fails. */
let try_synth = (~st: Store.t, ~tctx: tctx, node: Node.t): option(Hash.t) => {
  let rec all_some = (
    fun
    | [] => Some([])
    | [Some(h), ...rest] => Option.map(r => [h, ...r], all_some(rest))
    | [None, ..._] => None
  );
  switch (all_some(tctx)) {
  | None => None
  | Some(ctx_tys) =>
    let env = Store.build_env(st);
    switch (Typecheck.synth(env, [], ctx_tys, node)) {
    | ty => Some(ty)
    | exception (Typecheck.Type_error(_)) => None
    };
  };
};

let last_segment = (name: string): string =>
  switch (String.rindex_opt(name, '.')) {
  | Some(i) => String.sub(name, i + 1, String.length(name) - i - 1)
  | None => name
  };

let rec resolve =
        (
          ~ctx: list(string),
          ~tvs: list(string)=[],
          ~tctx: tctx=[],
          ~mtypes: mtypes=[],
          ~mint: option(Mint.source)=None,
          ~ns: Namespace.t,
          ~st: Store.t,
          e: Surface.t,
        )
        : result(Node.t, string) =>
  switch (e) {
  | Surface.Var(name) =>
    switch (lookup_ctx(ctx, name)) {
    | Some(i) => Ok(Node.Var(i))
    | None =>
      /* dotted `M.field` whose head is a local binder is sugar for projection
         by label (alongside `M#field`) */
      let as_local_projection =
        switch (String.index_opt(name, '.')) {
        | Some(di) =>
          let head = String.sub(name, 0, di);
          let rest = String.sub(name, di + 1, String.length(name) - di - 1);
          switch (lookup_ctx(ctx, head)) {
          | Some(i) =>
            switch (resolve_label(~ns, ~st, ~mint=None, rest)) {
            | Ok(lh) => Some(Ok(Node.Project_field(Node.Var(i), lh)))
            | Error(e) => Some(Error(e))
            }
          | None => None
          };
        | None => None
        };
      switch (as_local_projection) {
      | Some(r) => r
      | None =>
        switch (Namespace.find_synonym(ns, name)) {
        | Some({Namespace.params, _}) =>
          Error(needs_args(name, params) ++ " — and in type position")
        | None =>
          switch (Namespace.resolve(ns, name)) {
          | None => Error("unbound name: " ++ name)
          | Some(h) =>
            switch (Store.find(st, h)) {
            | Some(Definition.Term(_)) => Ok(Node.Ref(h))
            | Some(Definition.Type(_)) =>
              Error("'" ++ name ++ "' is a type, not a term")
            | Some(Definition.Label(_)) =>
              Error("'" ++ name ++ "' is a label, not a term")
            | None => Error("dangling binding: " ++ name)
            }
          }
        }
      };
    }
  | Surface.Lit(n) => Ok(Node.Lit(n))
  | Surface.Bool(b) => Ok(Node.BoolLit(b))
  | Surface.Str(s) => Ok(Node.StrLit(s))
  | Surface.Lam(x, sty, body) =>
    let* ann = resolve_ty(~ns, ~st, ~tvs, ~mtypes, sty);
    let* b =
      resolve(
        ~ctx=[x, ...ctx],
        ~tvs,
        ~tctx=[Some(ann), ...tctx],
        ~mtypes,
        ~mint,
        ~ns,
        ~st,
        body,
      );
    Ok(Node.Lam(ann, b));
  | Surface.App(f, a) =>
    let* f' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, f);
    let* a' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, a);
    Ok(Node.App(f', a'));
  | Surface.Let(x, rhs, body) =>
    let* r = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, rhs);
    let rty = try_synth(~st, ~tctx, r);
    let* b =
      resolve(
        ~ctx=[x, ...ctx],
        ~tvs,
        ~tctx=[rty, ...tctx],
        ~mtypes,
        ~mint,
        ~ns,
        ~st,
        body,
      );
    Ok(Node.Let(r, b));
  | Surface.If(c, t, e) =>
    let* c' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, c);
    let* t' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, t);
    let* e' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, e);
    Ok(Node.If(c', t', e'));
  | Surface.Pair(a, b) =>
    let* a' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, a);
    let* b' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, b);
    Ok(Node.Pair(a', b'));
  | Surface.Fst(p) =>
    let* p' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, p);
    Ok(Node.Fst(p'));
  | Surface.Snd(p) =>
    let* p' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, p);
    Ok(Node.Snd(p'));
  | Surface.Prim(op, args) =>
    let* args' = resolve_args(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, args);
    Ok(Node.Prim(op_to_node(op), args'));
  | Surface.TyLam(name, body) =>
    let env = Store.build_env(st);
    let tctx' = List.map(Option.map(Typecheck.shift_ty(env, 1, 0)), tctx);
    let* b =
      resolve(~ctx, ~tvs=[name, ...tvs], ~tctx=tctx', ~mtypes, ~mint, ~ns, ~st, body);
    Ok(Node.TyLam(b));
  | Surface.TyApp(e, sty) =>
    let* e' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, e);
    let* th = resolve_ty(~ns, ~st, ~tvs, ~mtypes, sty);
    Ok(Node.TyApp(e', th));
  | Surface.Nil(elem) =>
    let* eh = resolve_ty(~ns, ~st, ~tvs, ~mtypes, elem);
    Ok(Node.Nil(eh));
  | Surface.Cons(h, t) =>
    let* h' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, h);
    let* t' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, t);
    Ok(Node.Cons(h', t'));
  | Surface.Fold(l, z, f) =>
    let* l' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, l);
    let* z' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, z);
    let* f' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, f);
    Ok(Node.Fold(l', z', f'));
  /* `{ e with x = v }` is pure sugar, resolved away here: bind `e` with a `Let`
     and rebuild a full record literal, taking `x` from the update and every
     other field from the bound base by projection. No new node, no new type, no
     traversal cases — and the `Let` means `e` is evaluated once rather than once
     per unmentioned field.

     The binder's name is unlexable (it contains a space), so no surface
     identifier can reach or shadow it. Updates resolve *under* that binder, so
     their de Bruijn indices already account for it. */
  | Surface.Record_update(base, updates) =>
    let* base' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, base);
    switch (try_synth(~st, ~tctx, base')) {
    | None =>
      Error("record update: cannot determine the type of the record being updated")
    | Some(bty) =>
      let env = Store.build_env(st);
      switch (env.Typecheck.resolve(Typecheck.whnf(env, [], bty))) {
      | Tnode.Record(fields) =>
        let self = " with"; /* unlexable: no identifier can collide */
        let ctx' = [self, ...ctx];
        let tctx' = [Some(bty), ...tctx];
        /* resolve each update's field name to a label and its value under the
           binder; reject a name the record does not have */
        let rec go = (acc, ups) =>
          switch (ups) {
          | [] => Ok(List.rev(acc))
          | [(fname, fval), ...rest] =>
            let* lh = resolve_label(~ns, ~st, ~mint=None, fname);
            if (!List.exists(((l, _)) => Hash.equal(l, lh), fields)) {
              Error("record update: no field '" ++ fname ++ "' in this record");
            } else {
              let* v =
                resolve(~ctx=ctx', ~tvs, ~tctx=tctx', ~mtypes, ~mint, ~ns, ~st, fval);
              go([(lh, v), ...acc], rest);
            };
          };
        let* ups' = go([], updates);
        switch (dup_names(List.map(fst, updates))) {
        | Some(n) => Error("record update: field '" ++ n ++ "' given twice")
        | None =>
          let all =
            List.map(
              ((l, _)) =>
                switch (List.find_opt(((ul, _)) => Hash.equal(ul, l), ups')) {
                | Some((_, v)) => (l, v)
                | None => (l, Node.Project_field(Node.Var(0), l))
                },
              fields,
            );
          Ok(Node.Let(base', Node.Record_lit(all)));
        };
      | _ => Error("record update: the expression is not a record")
      };
    }
  | Surface.Fold_mu(mu, e) =>
    let* mh = resolve_ty(~ns, ~st, ~tvs, ~mtypes, mu);
    let* e' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, e);
    Ok(Node.Fold_mu(mh, e'));
  | Surface.Unfold_mu(e) =>
    let* e' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, e);
    Ok(Node.Unfold_mu(e'));
  | Surface.Fix(f, fty, body) =>
    let* th = resolve_ty(~ns, ~st, ~tvs, ~mtypes, fty);
    let* b =
      resolve(
        ~ctx=[f, ...ctx],
        ~tvs,
        ~tctx=[Some(th), ...tctx],
        ~mtypes,
        ~mint,
        ~ns,
        ~st,
        body,
      );
    Ok(Node.Fix(th, b));
  | Surface.Inject(vty, tag, payload) =>
    let* vh = resolve_ty(~ns, ~st, ~tvs, ~mtypes, vty);
    let* lh = resolve_label(~ns, ~st, ~mint=None, tag);
    let* p' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, payload);
    Ok(Node.Inject(vh, lh, p'));
  | Surface.Case(scrut, arms) =>
    let* s' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, scrut);
    /* each arm binds its payload; the binder's type comes from the variant, so
       look it up once from the scrutinee's synthesized type */
    let payload_ty = tag =>
      switch (try_synth(~st, ~tctx, s')) {
      | None => None
      | Some(sty) =>
        let env = Store.build_env(st);
        switch (env.Typecheck.resolve(Typecheck.whnf(env, [], sty))) {
        | Tnode.Variant(vs) =>
          Option.map(snd, List.find_opt(((l, _)) => Hash.equal(l, tag), vs))
        | _ => None
        };
      };
    let rec go = (acc, as_) =>
      switch (as_) {
      | [] => Ok(List.rev(acc))
      | [(tag, x, body), ...rest] =>
        let* lh = resolve_label(~ns, ~st, ~mint=None, tag);
        let* b =
          resolve(
            ~ctx=[x, ...ctx],
            ~tvs,
            ~tctx=[payload_ty(lh), ...tctx],
            ~mtypes,
            ~mint,
            ~ns,
            ~st,
            body,
          );
        go([(lh, b), ...acc], rest);
      };
    switch (dup_names(List.map(((tag, _, _)) => tag, arms))) {
    | Some(n) => Error("case: duplicate arm for tag '" ++ n ++ "'")
    | None =>
      let* arms' = go([], arms);
      Ok(Node.Case(s', arms'));
    };
  /* `[| e1, ..., en |]` desugars to a cons-spine. The trailing `Nil` needs a
     concrete element type for content-addressing, and the substrate has no
     inference, so we synthesize the head element's type here and pin it. */
  | Surface.ListLit(es) =>
    let* nodes = resolve_args(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, es);
    switch (nodes) {
    | [] => Error("empty list literal: use nil [T]")
    | [head, ..._] =>
      switch (try_synth(~st, ~tctx, head)) {
      | None =>
        Error(
          "cannot infer list element type from the first element; annotate it or use cons/nil",
        )
      | Some(elem_h) =>
        let rec build = (xs: list(Node.t)): Node.t =>
          switch (xs) {
          | [] => Node.Nil(elem_h)
          | [h, ...t] => Node.Cons(h, build(t))
          };
        Ok(build(nodes));
      };
    }
  | Surface.Record_lit(fields) =>
    /* field names must already resolve to labels (declare the record type
       first — the type declaration is the mint site) */
    let rec go = (acc, fs) =>
      switch (fs) {
      | [] => Ok(List.rev(acc))
      | [(fname, sval), ...rest] =>
        let* lh = resolve_label(~ns, ~st, ~mint=None, fname);
        let* v = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, sval);
        go([(lh, v), ...acc], rest);
      };
    let* fields' = go([], fields);
    Ok(Node.Record_lit(fields'));
  | Surface.Project(r, fname) =>
    let* r' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, r);
    let* lh = resolve_label(~ns, ~st, ~mint=None, fname);
    Ok(Node.Project_field(r', lh));
  | Surface.Struct(items) =>
    /* a struct is a module-implementation declaration: member names mint (when
       a mint source is supplied), and type members are transparent to the
       members that follow them (declare-before-use). */
    let item_name = (
      fun
      | Surface.Sitype(n, _)
      | Surface.Sival(n, _) => n
    );
    switch (dup_names(List.map(item_name, items))) {
    | Some(n) => Error("struct: duplicate member name '" ++ n ++ "'")
    | None =>
      let rec go = (acc, mts, its) =>
        switch (its) {
        | [] => Ok(List.rev(acc))
        | [Surface.Sitype(name, sty), ...rest] =>
          let* lh = resolve_label(~ns, ~st, ~mint, name);
          let* th = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes=mts, sty);
          go(
            [(lh, Node.Mtype(th)), ...acc],
            [(name, th, List.length(tvs)), ...mts],
            rest,
          );
        | [Surface.Sival(name, se), ...rest] =>
          let* lh = resolve_label(~ns, ~st, ~mint, name);
          let* e' =
            resolve(~ctx, ~tvs, ~tctx, ~mtypes=mts, ~mint, ~ns, ~st, se);
          go([(lh, Node.Mval(e')), ...acc], mts, rest);
        };
      let* members = go([], mtypes, items);
      Ok(Node.Struct(members));
    };
  | Surface.Ascribe(e, sty) =>
    let* e' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, e);
    /* an inline `sig {...}` in ascription position is a declaration gesture —
       let it mint (a `Named` sig is just a lookup either way) */
    let* th = resolve_ty(~ns, ~st, ~tvs, ~mint, ~mtypes, sty);
    Ok(Node.Ascribe({impl: e', sg: th}));
  | Surface.Open_local(scrut, m, body) =>
    let* scrut' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, scrut);
    switch (try_synth(~st, ~tctx, scrut')) {
    | None =>
      Error("open: cannot determine the module's signature at this position")
    | Some(sty) =>
      switch (Store.find(st, sty)) {
      | Some(Definition.Type(Tnode.Sig(comps))) =>
        let env = Store.build_env(st);
        let ranks = Tnode.opaque_ranks(comps);
        let k = List.length(ranks);
        let leaf = lh =>
          switch (Namespace.name_of(ns, lh)) {
          | Some(n) => last_segment(n)
          | None => Hash.short(lh)
          };
        /* rank order = TVar index order = tvs position order */
        let tvs' = List.map(lh => m ++ "." ++ leaf(lh), ranks) @ tvs;
        let mts' =
          List.filter_map(
            ((lh, c)) =>
              switch (c) {
              | Tnode.Smanifest(eh) =>
                /* the equation as stored sits under the sig's k binders, which
                   are exactly the body's k new binders — verbatim carry-over */
                Some((m ++ "." ++ leaf(lh), eh, List.length(tvs')))
              | _ => None
              },
            comps,
          )
          @ mtypes;
        let t_m = Typecheck.open_local_binder(env, comps);
        let tctx' = [
          Some(t_m),
          ...List.map(Option.map(Typecheck.shift_ty(env, k, 0)), tctx),
        ];
        let* body' =
          resolve(
            ~ctx=[m, ...ctx],
            ~tvs=tvs',
            ~tctx=tctx',
            ~mtypes=mts',
            ~mint,
            ~ns,
            ~st,
            body,
          );
        Ok(Node.Open_local({k, scrut: scrut', body: body'}));
      | _ => Error("open: the expression is not a module (its type is not a sig)")
      }
    };
  }

and resolve_args =
    (~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, args: list(Surface.t))
    : result(list(Node.t), string) =>
  switch (args) {
  | [] => Ok([])
  | [a, ...rest] =>
    let* a' = resolve(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, a);
    let* rest' = resolve_args(~ctx, ~tvs, ~tctx, ~mtypes, ~mint, ~ns, ~st, rest);
    Ok([a', ...rest']);
  };
