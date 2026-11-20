/* Text -> CST. Hand-written lexer and recursive-descent parser.
 *
 * Lossless: the lexer keeps every whitespace run and comment as trivia and
 * attaches it to the next token, and the parser keeps every token, so
 * `Cst.print(parse(s)) == s`.
 *
 * Partial: a parse error is a value, `Error((pos, message))`, which the
 * pipeline stores as a failure object at the CST level. No recovery and no
 * holes in this cut.
 *
 *   expr  ::= \ x+ . expr
 *           | let f x* = expr in expr
 *           | if expr then expr else expr
 *           | infix
 *   infix ::= app (op app)*          precedence-climbing; :: is right-assoc
 *   app   ::= atom atom*
 *   ident ::= name (/ name)*        a qualified name, no spaces
 *   atom  ::= ident | nat | (op) | ( expr ) | [ ] | [ expr (, expr)* ]
 *
 *   op    ::= ==  <  (4)   ::  (5, right)   +  -  (6)   *  (7)
 *   --    comment to end of line */

type pos = {
  line: int,
  col: int,
};

type tok =
  | IDENT(string)
  | NAT(int)
  | LAMBDA
  | DOT
  | LPAREN
  | RPAREN
  | LBRACK
  | RBRACK
  | COMMA
  | EQUALS
  | LET
  | IN
  | IF
  | THEN
  | ELSE
  | OP(Prim.t)
  | EOF;

exception Error(pos, string);

let describe =
  fun
  | IDENT(x) => "'" ++ x ++ "'"
  | NAT(n) => string_of_int(n)
  | LAMBDA => "'\\'"
  | DOT => "'.'"
  | LPAREN => "'('"
  | RPAREN => "')'"
  | LBRACK => "'['"
  | RBRACK => "']'"
  | COMMA => "','"
  | EQUALS => "'='"
  | LET => "'let'"
  | IN => "'in'"
  | IF => "'if'"
  | THEN => "'then'"
  | ELSE => "'else'"
  | OP(o) => "'" ++ Prim.symbol(o) ++ "'"
  | EOF => "end of input";

let is_digit = c => c >= '0' && c <= '9';
let is_id_start = c => c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '_';
let is_id_char = c => is_id_start(c) || is_digit(c) || c == '\'';

/* A lexeme: its kind, its exact text, the trivia before it, and where it
   starts. */
type lexeme = {
  kind: tok,
  token: Cst.token,
  at: pos,
};

let lex = (s: string): array(lexeme) => {
  let n = String.length(s);
  let out = ref([]);
  let i = ref(0);
  let line = ref(1);
  let bol = ref(0);
  let trivia = ref([]);
  let here = () => {line: line^, col: i^ - bol^ + 1};
  let emit = (kind, p, start) => {
    let token: Cst.token = {
      lead: List.rev(trivia^),
      text: String.sub(s, start, i^ - start),
    };
    trivia := [];
    out := [{kind, token, at: p}, ...out^];
  };
  let is_ws = c => c == ' ' || c == '\t' || c == '\r' || c == '\n';
  while (i^ < n) {
    let c = s.[i^];
    let p = here();
    let start = i^;
    if (is_ws(c)) {
      while (i^ < n && is_ws(s.[i^])) {
        if (s.[i^] == '\n') {
          incr(line);
          bol := i^ + 1;
        };
        incr(i);
      };
      trivia := [Cst.Ws(String.sub(s, start, i^ - start)), ...trivia^];
    } else if (c == '-' && i^ + 1 < n && s.[i^ + 1] == '-') {
      while (i^ < n && s.[i^] != '\n') {
        incr(i);
      };
      trivia := [Cst.Comment(String.sub(s, start, i^ - start)), ...trivia^];
    } else if (is_digit(c)) {
      while (i^ < n && is_digit(s.[i^])) {
        incr(i);
      };
      switch (int_of_string_opt(String.sub(s, start, i^ - start))) {
      | Some(v) => emit(NAT(v), p, start)
      | None => raise(Error(p, "number literal too large"))
      };
    } else if (is_id_start(c)) {
      /* a/b/c is one qualified name: `/` joins identifier parts when it
         sits directly between them */
      let continue_ = () =>
        i^ < n
        && (
          is_id_char(s.[i^])
          || s.[i^] == '/'
          && i^ + 1 < n
          && is_id_start(s.[i^ + 1])
        );
      while (continue_()) {
        incr(i);
      };
      let w = String.sub(s, start, i^ - start);
      emit(
        switch (w) {
        | "let" => LET
        | "in" => IN
        | "if" => IF
        | "then" => THEN
        | "else" => ELSE
        | _ => IDENT(w)
        },
        p,
        start,
      );
    } else {
      let two = i^ + 1 < n ? String.sub(s, i^, 2) : "";
      if (two == "==") {
        i := i^ + 2;
        emit(OP(Prim.Eq), p, start);
      } else if (two == "::") {
        i := i^ + 2;
        emit(OP(Prim.Cons), p, start);
      } else {
        let t =
          switch (c) {
          | '\\' => LAMBDA
          | '.' => DOT
          | '(' => LPAREN
          | ')' => RPAREN
          | '[' => LBRACK
          | ']' => RBRACK
          | ',' => COMMA
          | '=' => EQUALS
          | '+' => OP(Prim.Add)
          | '-' => OP(Prim.Sub)
          | '*' => OP(Prim.Mul)
          | '<' => OP(Prim.Lt)
          | _ => raise(Error(p, Printf.sprintf("unexpected character %C", c)))
          };
        incr(i);
        emit(t, p, start);
      };
    };
  };
  emit(EOF, here(), i^);
  Array.of_list(List.rev(out^));
};

let starts_atom =
  fun
  | IDENT(_)
  | NAT(_)
  | LPAREN
  | LBRACK => true
  | _ => false;

let parse_tokens = (toks: array(lexeme)): Cst.root => {
  let k = ref(0);
  let peek = () => toks[k^].kind;
  let peek2 = () => k^ + 1 < Array.length(toks) ? toks[k^ + 1].kind : EOF;
  /* consume the current token and return it */
  let take = () => {
    let t = toks[k^].token;
    if (k^ < Array.length(toks) - 1) {
      incr(k);
    };
    t;
  };
  let fail = m => raise(Error(toks[k^].at, m));
  let expect = (t, what) =>
    if (peek() == t) {
      take();
    } else {
      fail("expected " ++ what ++ ", found " ++ describe(peek()));
    };
  let ident = what =>
    switch (peek()) {
    | IDENT(_) => take()
    | t => fail("expected " ++ what ++ ", found " ++ describe(t))
    };
  let rec idents = () =>
    switch (peek()) {
    | IDENT(_) =>
      let x = take();
      [x, ...idents()];
    | _ => []
    };
  let rec expr = (): Cst.t =>
    switch (peek()) {
    | LAMBDA =>
      let bs = take();
      let first = ident("a parameter after '\\'");
      let rest = idents();
      let dot = expect(DOT, "'.' after the parameters");
      Cst.Lam(bs, [first, ...rest], dot, expr());
    | LET =>
      let kw = take();
      let f = ident("a name after 'let'");
      let params = idents();
      let eq = expect(EQUALS, "'='");
      let e = expr();
      let kin = expect(IN, "'in'");
      Cst.Let(kw, f, params, eq, e, kin, expr());
    | IF =>
      let ki = take();
      let c = expr();
      let kt = expect(THEN, "'then'");
      let a = expr();
      let ke = expect(ELSE, "'else'");
      Cst.If(ki, c, kt, a, ke, expr());
    | _ => infix(0)
    }
  and infix = (min: int): Cst.t => {
    let lhs = ref(app());
    let go = ref(true);
    while (go^) {
      switch (peek()) {
      | OP(o) when Prim.prec(o) >= min =>
        let ot = take();
        let next = Prim.right_assoc(o) ? Prim.prec(o) : Prim.prec(o) + 1;
        let rhs = infix(next);
        lhs := Cst.Infix(lhs^, ot, o, rhs);
      | _ => go := false
      };
    };
    lhs^;
  }
  and app = (): Cst.t => {
    let f = ref(atom());
    while (starts_atom(peek())) {
      f := Cst.App(f^, atom());
    };
    f^;
  }
  and atom = (): Cst.t =>
    switch (peek()) {
    | IDENT(_) => Cst.Var(take())
    | NAT(n) => Cst.Nat(take(), n)
    | LPAREN =>
      let l = take();
      switch (peek(), peek2()) {
      | (OP(o), RPAREN) when o != Prim.Nil =>
        let ot = take();
        let r = take();
        Cst.Op(l, ot, o, r);
      | _ =>
        let e = expr();
        let r = expect(RPAREN, "')'");
        Cst.Paren(l, e, r);
      };
    | LBRACK =>
      let l = take();
      if (peek() == RBRACK) {
        Cst.List(l, [], [], take());
      } else {
        let first = expr();
        let items = ref([first]);
        let commas = ref([]);
        while (peek() == COMMA) {
          commas := [take(), ...commas^];
          items := [expr(), ...items^];
        };
        let r = expect(RBRACK, "',' or ']'");
        Cst.List(l, List.rev(items^), List.rev(commas^), r);
      };
    | t => fail("expected an expression, found " ++ describe(t))
    };
  let body = expr();
  let eof = expect(EOF, "end of input");
  {body, eof};
};

let parse = (s: string): result(Cst.root, (pos, string)) =>
  switch (parse_tokens(lex(s))) {
  | r => Ok(r)
  | exception (Error(p, m)) => Error((p, m))
  };
