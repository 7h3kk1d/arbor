/* Syntax tree — the CST with its trivia dropped. CST -> Stree is `strip`.
 *
 * Whitespace and comments are gone; everything else the author wrote is still
 * here: parentheses, multi-parameter lambdas, `let`, infix operators, operator
 * sections, list brackets. So two texts that differ only in layout or comments
 * converge at this level, and nowhere earlier. (The CST before it is lossless
 * and converges nothing: it is the text, as a tree.) */

type t =
  | Var(string)
  | Nat(int)
  | Op(Prim.t) /* an operator section: (+) */
  | Paren(t)
  | Lam(list(string), t) /* \x y. e */
  | App(t, t)
  | Infix(Prim.t, t, t)
  | Let(string, list(string), t, t) /* let f x y = e in b */
  | If(t, t, t)
  | List(list(t)); /* [a, b, c] and [] */

let rec put = (p: Hash.token => unit, t: t): unit =>
  switch (t) {
  | Var(x) =>
    p(Tag(0));
    p(Text(x));
  | Nat(n) =>
    p(Tag(1));
    p(Nat(n));
  | Op(o) =>
    p(Tag(2));
    p(Tag(Prim.tag(o)));
  | Paren(e) =>
    p(Tag(3));
    put(p, e);
  | Lam(xs, b) =>
    p(Tag(4));
    p(Nat(List.length(xs)));
    List.iter(x => p(Text(x)), xs);
    put(p, b);
  | App(f, a) =>
    p(Tag(5));
    put(p, f);
    put(p, a);
  | Infix(o, a, b) =>
    p(Tag(6));
    p(Tag(Prim.tag(o)));
    put(p, a);
    put(p, b);
  | Let(f, xs, e, b) =>
    p(Tag(7));
    p(Text(f));
    p(Nat(List.length(xs)));
    List.iter(x => p(Text(x)), xs);
    put(p, e);
    put(p, b);
  | If(c, a, b) =>
    p(Tag(8));
    put(p, c);
    put(p, a);
    put(p, b);
  | List(es) =>
    p(Tag(9));
    p(Nat(List.length(es)));
    List.iter(put(p), es);
  };

/* Shown as a tree, one S-expression list per node, headed by the node kind.
   Leaves (variables, numerals, operator symbols) are bare atoms. Printed as
   source it would look like the text, which hides what this level dropped
   (layout, comments) and what it kept (parentheses, sugar). */
let rec to_tree = (t: t): Tree.t => {
  let node = (head, kids) => Tree.List([Tree.Atom(head), ...kids]);
  let atoms = xs => Tree.List(List.map(x => Tree.Atom(x), xs));
  switch (t) {
  | Var(x) => Tree.Atom(x)
  | Nat(n) => Tree.Atom(string_of_int(n))
  | Op(o) => node("op", [Tree.Atom(Prim.symbol(o))])
  | Paren(e) => node("paren", [to_tree(e)])
  | Lam(xs, b) => node("lam", [atoms(xs), to_tree(b)])
  | App(f, a) => node("app", [to_tree(f), to_tree(a)])
  | Infix(o, a, b) => node("infix", [Tree.Atom(Prim.symbol(o)), to_tree(a), to_tree(b)])
  | Let(f, xs, e, b) =>
    node("let", [Tree.Atom(f), atoms(xs), to_tree(e), to_tree(b)])
  | If(c, a, b) => node("if", [to_tree(c), to_tree(a), to_tree(b)])
  | List(es) => node("list", List.map(to_tree, es))
  };
};

let show = (t: t): string => Tree.flat(to_tree(t));
let show_tree = (t: t): string => Tree.pretty(to_tree(t));

/* strip: drop the trivia and the punctuation tokens, keep the shape. */
let rec of_cst = (c: Cst.t): t =>
  switch (c) {
  | Cst.Var(k) => Var(k.text)
  | Cst.Nat(_, n) => Nat(n)
  | Cst.Op(_, _, o, _) => Op(o)
  | Cst.Paren(_, e, _) => Paren(of_cst(e))
  | Cst.Lam(_, xs, _, b) => Lam(List.map((k: Cst.token) => k.text, xs), of_cst(b))
  | Cst.App(f, a) => App(of_cst(f), of_cst(a))
  | Cst.Infix(a, _, o, b) => Infix(o, of_cst(a), of_cst(b))
  | Cst.Let(_, f, xs, _, e, _, b) =>
    Let(f.text, List.map((k: Cst.token) => k.text, xs), of_cst(e), of_cst(b))
  | Cst.If(_, c, _, a, _, b) => If(of_cst(c), of_cst(a), of_cst(b))
  | Cst.List(_, es, _, _) => List(List.map(of_cst, es))
  };
