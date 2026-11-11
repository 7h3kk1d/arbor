/* Structure (Maziarz et al., §4.3) — the shape of a term, with no variable
 * identities at all.
 *
 * Every variable occurrence, bound or free, is the same anonymous `SVar`.
 * A λ does not name its variable and has no de Bruijn index to point back
 * with; instead it holds the position tree of its own occurrences (None if
 * the variable is unused). Free variables appear nowhere here: they are in
 * the VarMap beside it.
 *
 * So the structure merges more than p23's erased level did: `f x y` and
 * `f x x` are one structure (erased had ?0 ?1 ?2 vs ?0 ?1 ?1), and
 * `\x. x + 1` and `\y. y + 1` are one structure as well. */

type t =
  | SVar
  | SLam(option(Postree.t), t)
  | SApp(t, t)
  | SNat(int)
  | SPrim(Prim.t)
  | SIf(t, t, t);

let children = (s: t): list(t) =>
  switch (s) {
  | SLam(_, b) => [b]
  | SApp(f, a) => [f, a]
  | SIf(c, a, b) => [c, a, b]
  | SVar
  | SNat(_)
  | SPrim(_) => []
  };

let rec put = (p: Hash.token => unit, s: t): unit =>
  switch (s) {
  | SVar => p(Tag(0))
  | SLam(pt, b) =>
    p(Tag(1));
    switch (pt) {
    | None => p(Tag(0))
    | Some(q) =>
      p(Tag(1));
      Postree.put(p, q);
    };
    put(p, b);
  | SApp(f, a) =>
    p(Tag(2));
    put(p, f);
    put(p, a);
  | SNat(n) =>
    p(Tag(3));
    p(Nat(n));
  | SPrim(o) =>
    p(Tag(4));
    p(Tag(Prim.tag(o)));
  | SIf(c, a, b) =>
    p(Tag(5));
    put(p, c);
    put(p, a);
    put(p, b);
  };

let hash = (s: t): Hash.t =>
  Hash.digest(p => {
    p(Tag(0x53));
    put(p, s);
  });

/* `□` for a variable; a λ shows its position tree: `λ[• ·]. □ □`. */
let rec show = (s: t): string =>
  switch (s) {
  | SLam(pt, b) =>
    "λ"
    ++ (
      switch (pt) {
      | None => "∅"
      | Some(q) => Postree.show(q)
      }
    )
    ++ ". "
    ++ show(b)
  | SIf(c, a, b) =>
    "if " ++ show(c) ++ " then " ++ show(a) ++ " else " ++ show(b)
  | SApp(f, a) => show_app(f) ++ " " ++ show_atom(a)
  | _ => show_atom(s)
  }
and show_app = s =>
  switch (s) {
  | SApp(f, a) => show_app(f) ++ " " ++ show_atom(a)
  | _ => show_atom(s)
  }
and show_atom = s =>
  switch (s) {
  | SVar => "□"
  | SNat(n) => string_of_int(n)
  | SPrim(Prim.Nil) => "[]"
  | SPrim(o) => "(" ++ Prim.symbol(o) ++ ")"
  | _ => "(" ++ show(s) ++ ")"
  };
