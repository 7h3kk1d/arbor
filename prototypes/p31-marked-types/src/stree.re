/* Syntax tree — the CST with its trivia and punctuation dropped. CST ->
 * Stree is `strip`.
 *
 * Whitespace, comments, keywords and brackets are gone; everything else the
 * author wrote is still here: parentheses, multi-parameter lambdas, `let`
 * with parameters, infix operators, operator sections, list brackets. So two
 * texts that differ only in layout or comments converge at this level, and
 * nowhere earlier.
 *
 * p31: generic, like the CST: a node kind and its kept children. The meaning
 * of each kind is read off in `Named.of_stree`. */

type t =
  | Atom(string)
  | Node(string, list(t));

let rec put = (p: Hash.token => unit, t: t): unit =>
  switch (t) {
  | Atom(s) =>
    p(Tag(0));
    p(Text(s));
  | Node(k, kids) =>
    p(Tag(1));
    p(Text(k));
    p(Nat(List.length(kids)));
    List.iter(put(p), kids);
  };

/* Shown as a tree, one S-expression list per node, headed by the node kind.
   Leaves are bare atoms. Printed as source it would look like the text,
   which hides what this level dropped (layout, comments) and what it kept
   (parentheses, sugar). */
let rec to_tree = (t: t): Tree.t =>
  switch (t) {
  | Atom(s) => Tree.Atom(s)
  | Node("var" | "nat" | "tname", [Atom(s)]) => Tree.Atom(s)
  | Node(k, kids) => Tree.List([Tree.Atom(k), ...List.map(to_tree, kids)])
  };

let show = (t: t): string => Tree.flat(to_tree(t));
let show_tree = (t: t): string => Tree.pretty(to_tree(t));

/* strip: drop the trivia and the punctuation tokens, keep the shape. */
let rec of_cst = (Cst.Node(kind, items): Cst.t): t =>
  Node(
    kind,
    List.filter_map(
      fun
      | Cst.P(_) => None
      | Cst.C(k) => Some(Atom(k.text))
      | Cst.N(n) => Some(of_cst(n)),
      items,
    ),
  );
