/* Named AST — the name-preserving sub-language. Syntax tree -> Named is
 * `desugar`.
 *
 * All sugar is gone: parentheses, multi-parameter lambdas, `let`, infix,
 * operator sections and list literals each have exactly one core form. Binder
 * names and free-variable names are kept, so alpha-variants are still distinct
 * here and converge one level over, at the erased AST. This is the level the
 * linker reads, because linking needs the free names.
 *
 *   \x y. e             ~> Lam(x, Lam(y, e))
 *   let f x = e in b    ~> App(Lam(f, b), Lam(x, e))        (not recursive)
 *   a + b, (+) a b      ~> App(App(Prim(Add), a), b)
 *   [a, b]              ~> App(App(Prim(Cons), a), App(App(Prim(Cons), b), Prim(Nil)))
 *   (e)                 ~> e                                                */

type t =
  | Var(string)
  | Lam(string, t)
  | App(t, t)
  | Nat(int)
  | Prim(Prim.t)
  | If(t, t, t);

let lams = (xs, body) => List.fold_right((x, acc) => Lam(x, acc), xs, body);
let binop = (o, a, b) => App(App(Prim(o), a), b);

let rec of_stree = (c: Stree.t): t =>
  switch (c) {
  | Stree.Var(x) => Var(x)
  | Stree.Nat(n) => Nat(n)
  | Stree.Op(o) => Prim(o)
  | Stree.Paren(e) => of_stree(e)
  | Stree.Lam(xs, b) => lams(xs, of_stree(b))
  | Stree.App(f, a) => App(of_stree(f), of_stree(a))
  | Stree.Infix(o, a, b) => binop(o, of_stree(a), of_stree(b))
  | Stree.Let(f, xs, e, b) => App(Lam(f, of_stree(b)), lams(xs, of_stree(e)))
  | Stree.If(c, a, b) => If(of_stree(c), of_stree(a), of_stree(b))
  | Stree.List(es) =>
    List.fold_right(
      (e, acc) => binop(Prim.Cons, of_stree(e), acc),
      es,
      Prim(Prim.Nil),
    )
  };

/* Free names in order of first occurrence, left to right. */
let free_names = (t: t): list(string) => {
  let seen = ref([]);
  let rec go = (bound, t) =>
    switch (t) {
    | Var(x) =>
      if (!List.mem(x, bound) && !List.mem(x, seen^)) {
        seen := [x, ...seen^];
      }
    | Lam(x, b) => go([x, ...bound], b)
    | App(f, a) =>
      go(bound, f);
      go(bound, a);
    | Nat(_)
    | Prim(_) => ()
    | If(c, a, b) =>
      go(bound, c);
      go(bound, a);
      go(bound, b);
    };
  go([], t);
  List.rev(seen^);
};

/* Rename the free variables (binders shadow, as in free_names). */
let rename_free = (f: string => string, t: t): t => {
  let rec go = (bound, t) =>
    switch (t) {
    | Var(x) => List.mem(x, bound) ? t : Var(f(x))
    | Lam(x, b) => Lam(x, go([x, ...bound], b))
    | App(a, b) => App(go(bound, a), go(bound, b))
    | If(c, a, b) => If(go(bound, c), go(bound, a), go(bound, b))
    | Nat(_)
    | Prim(_) => t
    };
  go([], t);
};

let rec put = (p: Hash.token => unit, t: t): unit =>
  switch (t) {
  | Var(x) =>
    p(Tag(0));
    p(Text(x));
  | Lam(x, b) =>
    p(Tag(1));
    p(Text(x));
    put(p, b);
  | App(f, a) =>
    p(Tag(2));
    put(p, f);
    put(p, a);
  | Nat(n) =>
    p(Tag(3));
    p(Nat(n));
  | Prim(o) =>
    p(Tag(4));
    p(Tag(Prim.tag(o)));
  | If(c, a, b) =>
    p(Tag(5));
    put(p, c);
    put(p, a);
    put(p, b);
  };

/* Printed in prefix form on purpose: the point of this level is that the
   operators are gone, so the printout should not put them back. */
let rec show = (t: t): string =>
  switch (t) {
  | Lam(x, b) => "\\" ++ x ++ ". " ++ show(b)
  | If(c, a, b) =>
    "if " ++ show(c) ++ " then " ++ show(a) ++ " else " ++ show(b)
  | App(f, a) => show_app(f) ++ " " ++ show_atom(a)
  | _ => show_atom(t)
  }
and show_app = t =>
  switch (t) {
  | App(f, a) => show_app(f) ++ " " ++ show_atom(a)
  | _ => show_atom(t)
  }
and show_atom = t =>
  switch (t) {
  | Var(x) => x
  | Nat(n) => string_of_int(n)
  | Prim(Prim.Nil) => "[]"
  | Prim(o) => "(" ++ Prim.symbol(o) ++ ")"
  | _ => "(" ++ show(t) ++ ")"
  };
