/* Surface terms: what the parser produces. Binders (Lam, Let) carry string
   names; the resolver eliminates them to de Bruijn indices and resolves free
   names through the namespace to Ref(hash). No holes, no recovery (fail-fast). */

type prim_op =
  | Add
  | Sub
  | Mul
  | Eq
  | Div
  | Concat;

type t =
  | Var(string)
  | Lit(int)
  | Bool(bool)
  | Str(string)
  | Lam(string, Surface_ty.t, t)
  | App(t, t)
  | Let(string, t, t)
  | If(t, t, t)
  | Pair(t, t)
  | Fst(t)
  | Snd(t)
  | Prim(prim_op, list(t))
  | TyLam(string, t) /* /\t. e */
  | TyApp(t, Surface_ty.t) /* e [T] */
  | Nil(Surface_ty.t) /* nil [T] */
  | Cons(t, t) /* cons h t */
  | Fold(t, t, t) /* fold list init step */
  | ListLit(list(t)) /* [| e1, ..., en |] — element type inferred from the head */
  | Record_lit(list((string, t))) /* { x = e, y = e } — field names resolve to labels */
  | Project(t, string) /* e#x — projection by field name */
  | Inject(Surface_ty.t, string, t) /* V.tag e — inject into variant type V */
  | Case(t, list((string, string, t))) /* case e of { A x -> b, ... } */
  | Fold_mu(Surface_ty.t, t) /* fold [Mu] e */
  | Unfold_mu(t) /* unfold e */
  | Fix(string, Surface_ty.t, t) /* fix f: T. body */
  | Record_update(t, list((string, t))) /* { e with x = v } — desugars at resolution */
  | Struct(list(struct_item)) /* struct { type t = Int, empty = 0 } */
  | Ascribe(t, Surface_ty.t) /* e :> S — sealing ascription, the new pack */
  | Open_local(t, string, t) /* open e as M in body — scoped, non-generative */
/* p18's `@slider`/`@toggle`/`@field`/`@button`/`@pad`/`@swatch`/`@label`/`@row`/
   `@col`/`@wmap` are gone in p19 — a widget is built by ordinary application of
   stored constructors (`Ui.slider [M] cur h`), so there is no widget syntax and
   the `@` sigil is retired with them. */
and struct_item =
  | Sitype(string, Surface_ty.t) /* type t = T */
  | Sival(string, t); /* x = e */
