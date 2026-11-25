/* CST — the concrete syntax tree. Lossless. Text -> CST is `parse`.
 *
 * Every token is here, punctuation and keywords included, and every
 * whitespace run and comment is attached to the token after it as leading
 * trivia. Trivia after the last token hangs off the end-of-input token. So
 * `print` gives back the source exactly: this level converges nothing.
 *
 * p31: one generic node shape. A node is a kind ("lam", "app", "tarrow", …)
 * and its items in source order: a *punctuation* token (keywords, brackets,
 * separators), a *content* token (a name, a literal, an operator symbol), or
 * a child node. Stripping (`Stree.of_cst`) drops the trivia and the
 * punctuation and keeps the rest, so the syntax tree needs no per-form code
 * either. */

type trivia =
  | Ws(string)
  | Comment(string); /* from "--" up to, not including, the newline */

type token = {
  lead: list(trivia),
  text: string,
};

type t =
  | Node(string, list(item))
and item =
  | P(token) /* punctuation / keyword */
  | C(token) /* content: kept by strip */
  | N(t);

type root = {
  body: t,
  eof: token, /* text is ""; lead is the trailing trivia */
};

/* ---- printing back to text --------------------------------------------- */

let trivia_text =
  fun
  | Ws(s)
  | Comment(s) => s;

let put_token_text = (buf, k: token) => {
  List.iter(tr => Buffer.add_string(buf, trivia_text(tr)), k.lead);
  Buffer.add_string(buf, k.text);
};

let rec print_into = (buf, Node(_, items): t): unit =>
  List.iter(
    fun
    | P(k)
    | C(k) => put_token_text(buf, k)
    | N(n) => print_into(buf, n),
    items,
  );

let print = (r: root): string => {
  let buf = Buffer.create(64);
  print_into(buf, r.body);
  put_token_text(buf, r.eof);
  Buffer.contents(buf);
};

/* ---- hashing ------------------------------------------------------------ */

let put_token = (p: Hash.token => unit, k: token) => {
  p(Nat(List.length(k.lead)));
  List.iter(
    fun
    | Ws(s) => {
        p(Tag(0));
        p(Text(s));
      }
    | Comment(s) => {
        p(Tag(1));
        p(Text(s));
      },
    k.lead,
  );
  p(Text(k.text));
};

let rec put_t = (p: Hash.token => unit, Node(kind, items): t): unit => {
  p(Text(kind));
  p(Nat(List.length(items)));
  List.iter(
    fun
    | P(k) => {
        p(Tag(0));
        put_token(p, k);
      }
    | C(k) => {
        p(Tag(1));
        put_token(p, k);
      }
    | N(n) => {
        p(Tag(2));
        put_t(p, n);
      },
    items,
  );
};

let put = (p: Hash.token => unit, r: root): unit => {
  put_t(p, r.body);
  put_token(p, r.eof);
};

/* ---- display as a tree --------------------------------------------------

   One S-expression list per node, headed by the node kind. A token is an
   atom -- content bare, punctuation quoted -- preceded by its leading trivia
   as (ws ...) and (comment ...) siblings. Whitespace is drawn visibly: · for
   a space, ⏎ for a newline, ⇥ for a tab. */

let visible_ws = s =>
  String.concat(
    "",
    List.map(
      fun
      | ' ' => "·"
      | '\n' => "⏎"
      | '\t' => "⇥"
      | c => String.make(1, c),
      List.init(String.length(s), String.get(s)),
    ),
  );

let trivia_tree =
  fun
  | Ws(s) => Tree.List([Tree.Atom("ws"), Tree.Atom(visible_ws(s))])
  | Comment(s) => Tree.List([Tree.Atom("comment"), Tree.Atom("\"" ++ s ++ "\"")]);

let tok = (~quote=false, k: token): list(Tree.t) =>
  List.map(trivia_tree, k.lead) @ [Tree.Atom(quote ? "\"" ++ k.text ++ "\"" : k.text)];

let rec to_tree = (Node(kind, items): t): Tree.t =>
  switch (kind, items) {
  /* a bare leaf with no trivia prints as its text */
  | ("var" | "nat" | "tname", [C({lead: [], text})]) => Tree.Atom(text)
  | _ =>
    Tree.List([
      Tree.Atom(kind),
      ...List.concat_map(
           fun
           | P(k) => tok(~quote=true, k)
           | C(k) => tok(k)
           | N(n) => [to_tree(n)],
           items,
         ),
    ])
  };

let root_tree = (r: root): Tree.t =>
  switch (r.eof.lead) {
  | [] => to_tree(r.body)
  | trailing =>
    Tree.List([Tree.Atom("root"), to_tree(r.body), ...List.map(trivia_tree, trailing)])
  };

let show = (r: root): string => Tree.flat(root_tree(r));
let show_tree = (r: root): string => Tree.pretty(root_tree(r));
