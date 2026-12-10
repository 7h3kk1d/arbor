/* Erased AST — the name-free sub-language. Syntax tree -> Erased is `erase`.
 *
 * Bound variables are de Bruijn indices and free variables are positional
 * slots in order of first occurrence. No name of any kind is in the hashed
 * bytes, so `\x. x` and `\y. y` are one object, and so are `twice double 3` and
 * `twice inc 3`: the shape, with every dependency abstracted. This is p22's
 * open term, kept as a level of its own rather than as half of a definition. */

type t =
  | Bound(int)
  | Slot(int)
  | Lam(t)
  | App(t, t)
  | Nat(int)
  | Prim(Prim.t)
  | If(t, t, t);

let index_of = (x, xs) => {
  let rec go = (i, xs) =>
    switch (xs) {
    | [] => None
    | [y, ...rest] => y == x ? Some(i) : go(i + 1, rest)
    };
  go(0, xs);
};

let of_named = (n: Named.t): t => {
  let slots = Named.free_names(n);
  let rec go = (bound, t: Named.t) =>
    switch (t) {
    | Named.Var(x) =>
      switch (index_of(x, bound)) {
      | Some(i) => Bound(i)
      | None =>
        switch (index_of(x, slots)) {
        | Some(i) => Slot(i)
        | None => failwith("Erased.of_named: free_names missed " ++ x)
        }
      }
    | Named.Lam(x, b) => Lam(go([x, ...bound], b))
    | Named.App(f, a) => App(go(bound, f), go(bound, a))
    | Named.Nat(k) => Nat(k)
    | Named.Prim(o) => Prim(o)
    | Named.If(c, a, b) => If(go(bound, c), go(bound, a), go(bound, b))
    };
  go([], n);
};

let rec put = (p: Hash.token => unit, t: t): unit =>
  switch (t) {
  | Bound(i) =>
    p(Tag(0));
    p(Nat(i));
  | Slot(i) =>
    p(Tag(1));
    p(Nat(i));
  | Lam(b) =>
    p(Tag(2));
    put(p, b);
  | App(f, a) =>
    p(Tag(3));
    put(p, f);
    put(p, a);
  | Nat(n) =>
    p(Tag(4));
    p(Nat(n));
  | Prim(o) =>
    p(Tag(5));
    p(Tag(Prim.tag(o)));
  | If(c, a, b) =>
    p(Tag(6));
    put(p, c);
    put(p, a);
    put(p, b);
  };

let rec show = (t: t): string =>
  switch (t) {
  | Lam(b) => "\\. " ++ show(b)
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
  | Bound(i) => "$" ++ string_of_int(i)
  | Slot(i) => "?" ++ string_of_int(i)
  | Nat(n) => string_of_int(n)
  | Prim(Prim.Nil) => "[]"
  | Prim(o) => "(" ++ Prim.symbol(o) ++ ")"
  | _ => "(" ++ show(t) ++ ")"
  };
