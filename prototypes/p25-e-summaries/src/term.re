/* Term — the de Bruijn form the evaluator runs on. Not a stored level.
 *
 * p23's linked term, kept as an execution form only. A linked e-summary
 * (`Linked.t`) is turned into one by `Linked.to_term`: each anonymous variable
 * becomes `Bound(i)` if a binder's position tree reaches it, `Ref(h)` or
 * `Free(x)` if a linked-map entry does. `Ref(h)` names a *linked e-summary*.
 *
 * The value level stores terms of this type in value form. */

type t =
  | Bound(int)
  | Free(string)
  | Ref(Hash.t)
  | Lam(t)
  | App(t, t)
  | Nat(int)
  | Prim(Prim.t)
  | If(t, t, t);

let rec put = (p: Hash.token => unit, t: t): unit =>
  switch (t) {
  | Bound(i) =>
    p(Tag(0));
    p(Nat(i));
  | Free(x) =>
    p(Tag(1));
    p(Text(x));
  | Ref(h) =>
    p(Tag(2));
    p(Hashed(h));
  | Lam(b) =>
    p(Tag(3));
    put(p, b);
  | App(f, a) =>
    p(Tag(4));
    put(p, f);
    put(p, a);
  | Nat(n) =>
    p(Tag(5));
    p(Nat(n));
  | Prim(o) =>
    p(Tag(6));
    p(Tag(Prim.tag(o)));
  | If(c, a, b) =>
    p(Tag(7));
    put(p, c);
    put(p, a);
    put(p, b);
  };

let rec fold = (f: ('a, t) => 'a, acc: 'a, t: t): 'a => {
  let acc = f(acc, t);
  switch (t) {
  | Lam(b) => fold(f, acc, b)
  | App(a, b) => fold(f, fold(f, acc, a), b)
  | If(c, a, b) => fold(f, fold(f, fold(f, acc, c), a), b)
  | Bound(_)
  | Free(_)
  | Ref(_)
  | Nat(_)
  | Prim(_) => acc
  };
};

let add_unique = (x, xs) => List.mem(x, xs) ? xs : [x, ...xs];

/* Free names written directly in this term, not through refs. */
let local_free = (t: t): list(string) =>
  List.rev(
    fold(
      (acc, t) =>
        switch (t) {
        | Free(x) => add_unique(x, acc)
        | _ => acc
        },
      [],
      t,
    ),
  );

let refs = (t: t): list(Hash.t) =>
  List.rev(
    fold(
      (acc, t) =>
        switch (t) {
        | Ref(h) => add_unique(h, acc)
        | _ => acc
        },
      [],
      t,
    ),
  );

/* A fully built cons chain, for display only. */
let rec as_list = t =>
  switch (t) {
  | Prim(Prim.Nil) => Some([])
  | App(App(Prim(Prim.Cons), x), rest) =>
    switch (as_list(rest)) {
    | Some(xs) => Some([x, ...xs])
    | None => None
    }
  | _ => None
  };

let rec show = (t: t): string =>
  switch (as_list(t), t) {
  | (Some(xs), _) => "[" ++ String.concat(", ", List.map(show, xs)) ++ "]"
  | (None, Lam(b)) => "\\. " ++ show(b)
  | (None, If(c, a, b)) =>
    "if " ++ show(c) ++ " then " ++ show(a) ++ " else " ++ show(b)
  | (None, App(f, a)) => show_app(f) ++ " " ++ show_atom(a)
  | (None, _) => show_atom(t)
  }
and show_app = t =>
  switch (as_list(t), t) {
  | (None, App(f, a)) => show_app(f) ++ " " ++ show_atom(a)
  | _ => show_atom(t)
  }
and show_atom = t =>
  switch (as_list(t), t) {
  | (Some(_), _) => show(t)
  | (None, Bound(i)) => "$" ++ string_of_int(i)
  | (None, Free(x)) => "?" ++ x
  | (None, Ref(h)) => "@" ++ String.sub(h, 0, 6)
  | (None, Nat(n)) => string_of_int(n)
  | (None, Prim(o)) => "(" ++ Prim.symbol(o) ++ ")"
  | (None, _) => "(" ++ show(t) ++ ")"
  };
