/* Term nodes (the `Term` sort of a Definition). Inline tree; de Bruijn indices
   for Lam/Let binders (alpha-equivalence by canonicalization). References to
   other definitions are by hash:

   - `Ref(h)` — a reference to a stored definition (a departure from p9's
     inline-at-resolution; lets the criterion-4 dependency story be observable
     and keeps a sealed op's raw body out of its consumers).
   - `Seal{opens, ty, impl}` — the design/12 `open #A in E : T` as a node: a thin
     wrapper whose external type is `ty` (over opaque hashes in `opens`) and
     whose implementation is the definition `impl`. */

type prim_op =
  | Add
  | Sub
  | Mul
  | Eq
  /* p18: integer division, added because interpolation (a gradient editor's
     `expand`) is inexpressible without it. Division by zero is Stuck. */
  | Div
  /* p19: string concatenation. */
  | Concat;

type t =
  | Var(int)
  | Lit(int)
  | BoolLit(bool)
  | StrLit(string)
  | Lam(Hash.t, t) /* annotation type-hash, body */
  | App(t, t)
  | Let(t, t) /* rhs, body (body binds the let var) */
  | Pair(t, t)
  | Fst(t)
  | Snd(t)
  | If(t, t, t)
  | Prim(prim_op, list(t))
  | Ref(Hash.t)
  | Seal({
      opens: list(Hash.t),
      ty: Hash.t,
      impl: Hash.t,
    })
  /* System-F (p13): type abstraction (binds a type variable, de Bruijn) and
     type application (apply a type, by hash). Both erase at runtime. */
  | TyLam(t)
  | TyApp(t, Hash.t)
  /* Lists (p15): Nil(elem-ty), Cons(h, t), Fold(list, init, step) — a right
     fold (the only bounded iterator). */
  | Nil(Hash.t)
  | Cons(t, t)
  | Fold(t, t, t)
  /* p16: records. `Record_lit` carries `(label-hash, value)` pairs (canonical by
     sorted label hash, like the type); `Project_field` selects a field by its
     label hash. */
  | Record_lit(list((Hash.t, t)))
  | Project_field(t, Hash.t)
  /* p19: sums. `Inject(variant-ty, tag, payload)` carries its variant type
     because one arm cannot determine the whole sum (the dual of `Nil` needing
     its element type). `Case(scrut, arms)` binds the payload in each arm's
     body, one de Bruijn binder deep, and must be exhaustive — the checker
     rejects a missing or extra tag rather than adding a default, since there is
     no way to inhabit an arbitrary result type. */
  | Inject(Hash.t, Hash.t, t)
  | Case(t, list((Hash.t, t)))
  /* p19 recursion. `Fold_mu(mu-ty, e)` wraps an unrolled value into its Mu type
     and `Unfold_mu(e)` unwraps it — the isorecursive coercions, erased at
     runtime. `Fix(ty, body)` is term-level recursion: `body` is a function of
     one argument, the recursive value itself, so `Fix` needs no name. Mu makes Y
     encodable, but `Fix` is far more usable and the evaluator's fuel budget
     bounds it either way. */
  | Fold_mu(Hash.t, t)
  | Unfold_mu(t)
  | Fix(Hash.t, t)
  /* p17: translucent modules. A `Struct` is the implementation — a labeled
     bundle of type members (by hash) and term members; its type is a fully
     manifest Sig. `Ascribe{impl, sg}` is `M :> S`, the new pack: purely
     structural (no mint — two identical ascriptions share a hash), checked by
     witnessing each opaque component of `sg` with the impl's type member.
     `Open{pkg, mints}` is the n-ary top-level open: one fresh witness-less
     Abstract per opaque component (mints in the hashed bytes ⇒ generative).
     `Open_local{k, scrut, body}` is the scoped open — k de Bruijn type vars +
     one term var (the module) over `body`, avoidance-checked like p14's
     unpack; no mint, so alpha-equivalence is preserved. */
  | Struct(list((Hash.t, struct_member)))
  | Ascribe({
      impl: t,
      sg: Hash.t,
    })
  | Open({
      pkg: t,
      mints: list(Mint.t),
    })
  | Open_local({
      k: int,
      scrut: t,
      body: t,
    })
  /* p18: widget constructors — the vocabulary a rich editor's `view` builds a
     GUI from. Each yields `Widget(m)`, where `m` is the editor's model type, so
     an interaction *is* a new model:

     - `Wslider(cur, on_change)` — `cur : Int`, `on_change : Int -> m`. The
       handler closes over the old model, so no separate update function and no
       Action sum (which p17's type language could not express anyway).
     - `Wswatch(m, r, g, b)` — an inert color patch. It mentions no `m` of its
       own, so it carries the model type by hash, exactly as `Nil(elem)` does.
     - `Wrow(ws)` / `Wcol(ws)` — layout over `ws : List(Widget(m))`. No
       annotation needed: the list's own element type carries `m`, even when
       empty (`Nil` is annotated).
     - `Wmap(f, w)` — `f : a -> b`, `w : Widget(a)`, giving `Widget(b)`. This is
       Elm's `Html.map`, and it is what makes composition typed: embedding
       another editor's GUI lifts its model updates into the outer model.
     - `Wtoggle(cur, on_change)` — `cur : Bool`, `on_change : Bool -> m`.
     - `Wpad(x, y, on_change)` — a 2D drag surface; `on_change : Int -> Int -> m`
       sets both coordinates from one gesture, which a pair of sliders cannot. */
  | Wslider(t, t)
  /* p19 text widgets: `Wlabel` is inert (so it carries the model type, as
     `Wswatch` does), `Wfield` is a text input whose handler is `Str -> m`. */
  | Wlabel(Hash.t, t)
  | Wfield(t, t)
  /* `Wbutton(label, on)` with `label : Str` and `on : Bool -> m`, invoked with
     `true` on click. The Bool is vestigial — a button carries no data — and a
     `Unit` type would give it the honest signature `unit -> m`. Reusing Bool
     keeps this to one constructor instead of one constructor plus a type. */
  | Wbutton(t, t)
  | Wtoggle(t, t)
  | Wpad(t, t, t)
  | Wswatch(Hash.t, t, t, t)
  | Wrow(t)
  | Wcol(t)
  | Wmap(t, t)
and struct_member =
  | Mtype(Hash.t)
  | Mval(t);

let prim_tag = (op: prim_op): int =>
  switch (op) {
  | Add => 0x01
  | Sub => 0x02
  | Mul => 0x03
  | Eq => 0x04
  | Div => 0x05
  | Concat => 0x06
  };

let rec enc = (b: Buffer.t, t: t): unit =>
  switch (t) {
  | Var(i) =>
    Buffer.add_uint8(b, 0x00);
    Buffer.add_int64_be(b, Int64.of_int(i));
  | Lit(n) =>
    Buffer.add_uint8(b, 0x01);
    Buffer.add_int64_be(b, Int64.of_int(n));
  | BoolLit(x) =>
    Buffer.add_uint8(b, 0x02);
    Buffer.add_uint8(b, x ? 1 : 0);
  | Lam(ann, body) =>
    Buffer.add_uint8(b, 0x03);
    Buffer.add_string(b, ann);
    enc(b, body);
  | App(f, x) =>
    Buffer.add_uint8(b, 0x04);
    enc(b, f);
    enc(b, x);
  | Let(rhs, body) =>
    Buffer.add_uint8(b, 0x05);
    enc(b, rhs);
    enc(b, body);
  | Pair(x, y) =>
    Buffer.add_uint8(b, 0x06);
    enc(b, x);
    enc(b, y);
  | Fst(p) =>
    Buffer.add_uint8(b, 0x07);
    enc(b, p);
  | Snd(p) =>
    Buffer.add_uint8(b, 0x08);
    enc(b, p);
  | If(c, th, el) =>
    Buffer.add_uint8(b, 0x09);
    enc(b, c);
    enc(b, th);
    enc(b, el);
  | Prim(op, args) =>
    Buffer.add_uint8(b, 0x0a);
    Buffer.add_uint8(b, prim_tag(op));
    Buffer.add_uint8(b, List.length(args));
    List.iter(enc(b), args);
  | Ref(h) =>
    Buffer.add_uint8(b, 0x0b);
    Buffer.add_string(b, h);
  | Seal({opens, ty, impl}) =>
    Buffer.add_uint8(b, 0x0c);
    Buffer.add_uint8(b, List.length(opens));
    List.iter(o => Buffer.add_string(b, o), opens);
    Buffer.add_string(b, ty);
    Buffer.add_string(b, impl);
  | TyLam(body) =>
    Buffer.add_uint8(b, 0x0d);
    enc(b, body);
  | TyApp(f, ty) =>
    Buffer.add_uint8(b, 0x0e);
    enc(b, f);
    Buffer.add_string(b, ty);
  /* tags 0x0f (Pack), 0x10 (Unpack), 0x11 (unary Open) retired in p17 — not reused */
  | Nil(elem) =>
    Buffer.add_uint8(b, 0x12);
    Buffer.add_string(b, elem);
  | Cons(h, t) =>
    Buffer.add_uint8(b, 0x13);
    enc(b, h);
    enc(b, t);
  | Fold(lst, z, f) =>
    Buffer.add_uint8(b, 0x14);
    enc(b, lst);
    enc(b, z);
    enc(b, f);
  | Record_lit(fields) =>
    /* canonical: sort by label hash (matches the record type's canonical form) */
    let sorted =
      List.sort(((l1, _), (l2, _)) => String.compare(l1, l2), fields);
    Buffer.add_uint8(b, 0x15);
    Buffer.add_uint8(b, List.length(sorted));
    List.iter(
      ((l, v)) => {
        Buffer.add_string(b, l);
        enc(b, v);
      },
      sorted,
    );
  | Project_field(r, l) =>
    Buffer.add_uint8(b, 0x16);
    enc(b, r);
    Buffer.add_string(b, l);
  | Struct(members) =>
    /* canonical: sort by label hash (matches Sig's canonical form) */
    let sorted =
      List.sort(((l1, _), (l2, _)) => String.compare(l1, l2), members);
    Buffer.add_uint8(b, 0x17);
    Buffer.add_uint8(b, List.length(sorted));
    List.iter(
      ((l, m)) => {
        Buffer.add_string(b, l);
        switch (m) {
        | Mtype(h) =>
          Buffer.add_uint8(b, 0x01);
          Buffer.add_string(b, h);
        | Mval(v) =>
          Buffer.add_uint8(b, 0x02);
          enc(b, v);
        };
      },
      sorted,
    );
  | Ascribe({impl, sg}) =>
    Buffer.add_uint8(b, 0x18);
    Buffer.add_string(b, sg);
    enc(b, impl);
  | Open({pkg, mints}) =>
    Buffer.add_uint8(b, 0x19);
    Buffer.add_uint8(b, List.length(mints));
    List.iter(m => Buffer.add_string(b, m), mints);
    enc(b, pkg);
  | Open_local({k, scrut, body}) =>
    Buffer.add_uint8(b, 0x1a);
    Buffer.add_uint8(b, k);
    enc(b, scrut);
    enc(b, body);
  | Wslider(cur, on_change) =>
    Buffer.add_uint8(b, 0x1b);
    enc(b, cur);
    enc(b, on_change);
  | Wswatch(m, r, g, bl) =>
    Buffer.add_uint8(b, 0x1c);
    Buffer.add_string(b, m);
    enc(b, r);
    enc(b, g);
    enc(b, bl);
  | Wrow(ws) =>
    Buffer.add_uint8(b, 0x1d);
    enc(b, ws);
  | Wcol(ws) =>
    Buffer.add_uint8(b, 0x1e);
    enc(b, ws);
  | Wmap(f, w) =>
    Buffer.add_uint8(b, 0x1f);
    enc(b, f);
    enc(b, w);
  | Wtoggle(cur, on_change) =>
    Buffer.add_uint8(b, 0x20);
    enc(b, cur);
    enc(b, on_change);
  | Wpad(x, y, on_change) =>
    Buffer.add_uint8(b, 0x21);
    enc(b, x);
    enc(b, y);
    enc(b, on_change);
  | StrLit(s) =>
    Buffer.add_uint8(b, 0x22);
    Buffer.add_int64_be(b, Int64.of_int(String.length(s)));
    Buffer.add_string(b, s);
  | Wlabel(m, s) =>
    Buffer.add_uint8(b, 0x23);
    Buffer.add_string(b, m);
    enc(b, s);
  | Wfield(cur, on_change) =>
    Buffer.add_uint8(b, 0x24);
    enc(b, cur);
    enc(b, on_change);
  | Inject(vty, tag, payload) =>
    Buffer.add_uint8(b, 0x25);
    Buffer.add_string(b, vty);
    Buffer.add_string(b, tag);
    enc(b, payload);
  | Case(scrut, arms) =>
    /* canonical: sort by label hash so arm order carries no information,
       matching the variant type's own canonical form */
    let sorted =
      List.sort(((l1, _), (l2, _)) => String.compare(l1, l2), arms);
    Buffer.add_uint8(b, 0x26);
    Buffer.add_uint8(b, List.length(sorted));
    enc(b, scrut);
    List.iter(
      ((l, body)) => {
        Buffer.add_string(b, l);
        enc(b, body);
      },
      sorted,
    );
  | Fold_mu(mu, e) =>
    Buffer.add_uint8(b, 0x27);
    Buffer.add_string(b, mu);
    enc(b, e);
  | Unfold_mu(e) =>
    Buffer.add_uint8(b, 0x28);
    enc(b, e);
  | Fix(ty, body) =>
    Buffer.add_uint8(b, 0x29);
    Buffer.add_string(b, ty);
    enc(b, body);
  | Wbutton(label, on) =>
    Buffer.add_uint8(b, 0x2a);
    enc(b, label);
    enc(b, on);
  };

let encode = (t: t): string => {
  let b = Buffer.create(128);
  Buffer.add_char(b, 'P');
  enc(b, t);
  Buffer.contents(b);
};
