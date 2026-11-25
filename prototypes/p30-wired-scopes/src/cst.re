/* CST — the concrete syntax tree. Lossless. Text -> CST is `parse`.
 *
 * Every token is here, punctuation and keywords included, and every
 * whitespace run and comment is attached to the token after it as leading
 * trivia. Trivia after the last token hangs off the end-of-input token. So
 * `print` gives back the source exactly, and text and CST are isomorphic:
 * this level converges nothing. It is the text, re-encoded as a tree. The
 * first convergence is one step on, at the syntax tree, which drops the trivia
 * (`Stree.of_cst`). */

type trivia =
  | Ws(string)
  | Comment(string); /* from "--" up to, not including, the newline */

type token = {
  lead: list(trivia),
  text: string,
};

type t =
  | Var(token)
  | Nat(token, int)
  | Op(token, token, Prim.t, token) /* ( op ) */
  | Paren(token, t, token) /* ( e ) */
  | Lam(token, list(token), token, t) /* \ params . body */
  | App(t, t)
  | Infix(t, token, Prim.t, t)
  | Let(token, token, list(token), token, t, token, t) /* let f xs = e in b */
  | If(token, t, token, t, token, t) /* if c then a else b */
  | List(token, list(t), list(token), token); /* [ items, separated by commas ] */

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

/* Comma-separated items: commas.(i) follows items.(i). */
let rec interleave = (items, commas) =>
  switch (items, commas) {
  | ([x, ...xs], [c, ...cs]) => [`T(x), `K(c), ...interleave(xs, cs)]
  | ([x, ...xs], []) => [`T(x), ...interleave(xs, [])]
  | ([], _) => []
  };

let rec print_into = (buf, t: t): unit => {
  let k = put_token_text(buf);
  let e = print_into(buf);
  switch (t) {
  | Var(a) => k(a)
  | Nat(a, _) => k(a)
  | Op(l, o, _, r) =>
    k(l);
    k(o);
    k(r);
  | Paren(l, x, r) =>
    k(l);
    e(x);
    k(r);
  | Lam(bs, xs, dot, b) =>
    k(bs);
    List.iter(k, xs);
    k(dot);
    e(b);
  | App(f, a) =>
    e(f);
    e(a);
  | Infix(a, o, _, b) =>
    e(a);
    k(o);
    e(b);
  | Let(kw, f, xs, eq, x, kin, b) =>
    k(kw);
    k(f);
    List.iter(k, xs);
    k(eq);
    e(x);
    k(kin);
    e(b);
  | If(ki, c, kt, a, ke, b) =>
    k(ki);
    e(c);
    k(kt);
    e(a);
    k(ke);
    e(b);
  | List(l, items, commas, r) =>
    k(l);
    List.iter(
      fun
      | `T(x) => e(x)
      | `K(c) => k(c),
      interleave(items, commas),
    );
    k(r);
  };
};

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

let rec put_t = (p: Hash.token => unit, t: t): unit => {
  let k = put_token(p);
  let e = put_t(p);
  let tag = i => p(Tag(i));
  switch (t) {
  | Var(a) =>
    tag(0);
    k(a);
  | Nat(a, _) =>
    tag(1);
    k(a);
  | Op(l, o, _, r) =>
    tag(2);
    k(l);
    k(o);
    k(r);
  | Paren(l, x, r) =>
    tag(3);
    k(l);
    e(x);
    k(r);
  | Lam(bs, xs, dot, b) =>
    tag(4);
    k(bs);
    p(Nat(List.length(xs)));
    List.iter(k, xs);
    k(dot);
    e(b);
  | App(f, a) =>
    tag(5);
    e(f);
    e(a);
  | Infix(a, o, _, b) =>
    tag(6);
    e(a);
    k(o);
    e(b);
  | Let(kw, f, xs, eq, x, kin, b) =>
    tag(7);
    k(kw);
    k(f);
    p(Nat(List.length(xs)));
    List.iter(k, xs);
    k(eq);
    e(x);
    k(kin);
    e(b);
  | If(ki, c, kt, a, ke, b) =>
    tag(8);
    k(ki);
    e(c);
    k(kt);
    e(a);
    k(ke);
    e(b);
  | List(l, items, commas, r) =>
    tag(9);
    k(l);
    p(Nat(List.length(items)));
    List.iter(e, items);
    p(Nat(List.length(commas)));
    List.iter(k, commas);
    k(r);
  };
};

let put = (p: Hash.token => unit, r: root): unit => {
  put_t(p, r.body);
  put_token(p, r.eof);
};

/* ---- display as a tree --------------------------------------------------

   One S-expression list per node, headed by the node kind. A token is an
   atom -- names and keywords bare, punctuation quoted -- preceded by its
   leading trivia as (ws ...) and (comment ...) siblings. Whitespace is drawn
   visibly: · for a space, ⏎ for a newline, ⇥ for a tab. */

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
  List.map(trivia_tree, k.lead)
  @ [Tree.Atom(quote ? "\"" ++ k.text ++ "\"" : k.text)];
let punct = tok(~quote=true);

let rec to_tree = (t: t): Tree.t => {
  let node = (head, kids) => Tree.List([Tree.Atom(head), ...kids]);
  switch (t) {
  | Var(a) =>
    switch (a.lead) {
    | [] => Tree.Atom(a.text)
    | _ => node("var", tok(a))
    }
  | Nat(a, _) =>
    switch (a.lead) {
    | [] => Tree.Atom(a.text)
    | _ => node("nat", tok(a))
    }
  | Op(l, o, _, r) => node("op", punct(l) @ tok(o) @ punct(r))
  | Paren(l, x, r) => node("paren", punct(l) @ [to_tree(x)] @ punct(r))
  | Lam(bs, xs, dot, b) =>
    node(
      "lam",
      punct(bs)
      @ [Tree.List(List.concat_map(x => tok(x), xs))]
      @ punct(dot)
      @ [to_tree(b)],
    )
  | App(f, a) => node("app", [to_tree(f), to_tree(a)])
  | Infix(a, o, _, b) => node("infix", [to_tree(a)] @ tok(o) @ [to_tree(b)])
  | Let(kw, f, xs, eq, x, kin, b) =>
    node(
      "let",
      tok(kw)
      @ tok(f)
      @ [Tree.List(List.concat_map(x => tok(x), xs))]
      @ punct(eq)
      @ [to_tree(x)]
      @ tok(kin)
      @ [to_tree(b)],
    )
  | If(ki, c, kt, a, ke, b) =>
    node(
      "if",
      tok(ki)
      @ [to_tree(c)]
      @ tok(kt)
      @ [to_tree(a)]
      @ tok(ke)
      @ [to_tree(b)],
    )
  | List(l, items, commas, r) =>
    node(
      "list",
      punct(l)
      @ List.concat_map(
          fun
          | `T(x) => [to_tree(x)]
          | `K(c) => punct(c),
          interleave(items, commas),
        )
      @ punct(r),
    )
  };
};

let root_tree = (r: root): Tree.t =>
  switch (r.eof.lead) {
  | [] => to_tree(r.body)
  | trailing =>
    Tree.List([Tree.Atom("root"), to_tree(r.body), ...List.map(trivia_tree, trailing)])
  };

let show = (r: root): string => Tree.flat(root_tree(r));
let show_tree = (r: root): string => Tree.pretty(root_tree(r));
