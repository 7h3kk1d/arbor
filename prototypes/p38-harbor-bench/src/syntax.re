/* Text -> CST. Hand-written lexer and recursive-descent parser.
 *
 * Lossless: the lexer keeps every whitespace run and comment as trivia and
 * attaches it to the next token, and the parser keeps every token, so
 * `Cst.print(parse(s)) == s`.
 *
 * Partial: a parse error is a value, `Error((pos, message))`, which the
 * pipeline stores as a failure object at the CST level. No recovery into
 * holes in this cut.
 *
 *   expr  ::= \ bind+ . expr                       bind ::= x | (x : ty)
 *           | \ x : ty . expr
 *           | /\ a+ . expr                          type abstraction
 *           | let [rec] f bind* [: ty] = expr in expr
 *           | if expr then expr else expr
 *           | case expr of { [|] arm (| arm)* }
 *           | open expr as M in expr
 *           | expect expr                          p32: a check (expect a == b, or a Bool)
 *           | infix [:> ty]                          sealing
 *   arm   ::= `Tag x -> expr  |  [] -> expr  |  x :: xs -> expr  |  _ -> expr
 *   infix ::= app (op app)*          precedence-climbing; :: ++ right-assoc
 *   app   ::= post (post | @tyatom)*
 *   post  ::= atom (.l)*             projection: no space on either side of '.'
 *   atom  ::= x | nat | "text" | true | false | ? | `Tag | (op) | ( expr )
 *           | ( expr : ty ) | [ ] | [ expr (, expr)* ] | { } | { l = expr, … }
 *           | struct { member, … }    member ::= type t = ty | x [: ty] = expr
 *
 *   ty    ::= forall a+ . ty | tyatom [-> ty]
 *   tyatom::= Nat | Bool | Text | a | M.t | ? | [ ty ] | { l : ty, … }
 *           | < Tag : ty | … > | sig { type t [= ty] | x : ty, … } | ( ty )
 *
 *   op    ::= ==  <  (4)   ::  (5, right)   +  -  ++ (6)   *  (7)
 *   --    comment to end of line
 *
 * `x/y` is one qualified name (no spaces); `M.t` and `e.l` need the dot
 * flush on both sides, so `\x: a. b` still reads as a lambda. */

type pos = {
  line: int,
  col: int,
};

type tok =
  | IDENT(string)
  | NAT(int)
  | FLOAT(string) /* after phase 8: as written, read by #floatLit */
  /* after phase 8: && || >= <= != >. >=. <=. (and GT as > in an expression),
     sugar over if, < and == */
  | SUGAR(string)
  | AND
  | STR(string)
  | TAG(string)
  | LAMBDA
  | TLAMBDA
  | DOT
  | LPAREN
  | RPAREN
  | LBRACK
  | RBRACK
  | LBRACE
  | RBRACE
  | COMMA
  | EQUALS
  | COLON
  | SEAL
  | ARROW
  | BAR
  | AT
  | GT
  | QUESTION
  | LET
  | REC
  | IN
  | IF
  | THEN
  | ELSE
  | CASE
  | OF
  | STRUCT
  | SIG
  | TYPE
  | OPEN
  | AS
  | EXPECT /* p32 */
  | WITH /* p33: record update */
  | BUILTIN(string) /* p33: #name, a built-in function */
  | FORALL
  | TRUE
  | FALSE
  | OP(Prim.t)
  | EOF;

exception Error(pos, string);

let describe =
  fun
  | IDENT(x) => "'" ++ x ++ "'"
  | NAT(n) => string_of_int(n)
  | FLOAT(f) => f
  | SUGAR(o) => "'" ++ o ++ "'"
  | AND => "'and'"
  | STR(s) => s
  | TAG(t) => "`" ++ t
  | LAMBDA => "'\\'"
  | TLAMBDA => "'/\\'"
  | DOT => "'.'"
  | LPAREN => "'('"
  | RPAREN => "')'"
  | LBRACK => "'['"
  | RBRACK => "']'"
  | LBRACE => "'{'"
  | RBRACE => "'}'"
  | COMMA => "','"
  | EQUALS => "'='"
  | COLON => "':'"
  | SEAL => "':>'"
  | ARROW => "'->'"
  | BAR => "'|'"
  | AT => "'@'"
  | GT => "'>'"
  | QUESTION => "'?'"
  | LET => "'let'"
  | REC => "'rec'"
  | IN => "'in'"
  | IF => "'if'"
  | THEN => "'then'"
  | ELSE => "'else'"
  | CASE => "'case'"
  | OF => "'of'"
  | STRUCT => "'struct'"
  | SIG => "'sig'"
  | TYPE => "'type'"
  | OPEN => "'open'"
  | EXPECT => "'expect'"
  | WITH => "'with'"
  | BUILTIN(b) => "#" ++ b
  | AS => "'as'"
  | FORALL => "'forall'"
  | TRUE => "'true'"
  | FALSE => "'false'"
  | OP(o) => "'" ++ Prim.symbol(o) ++ "'"
  | EOF => "end of input";

let is_digit = c => c >= '0' && c <= '9';
let is_id_start = c => c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '_';
let is_id_char = c => is_id_start(c) || is_digit(c) || c == '\'';

/* after phase 8: || below && below the comparisons */
let sugar_prec =
  fun
  | "||" => 2
  | "&&" => 3
  | _ => 4;

let keyword =
  fun
  | "let" => Some(LET)
  | "rec" => Some(REC)
  | "in" => Some(IN)
  | "and" => Some(AND)
  | "if" => Some(IF)
  | "then" => Some(THEN)
  | "else" => Some(ELSE)
  | "case" => Some(CASE)
  | "of" => Some(OF)
  | "struct" => Some(STRUCT)
  | "sig" => Some(SIG)
  | "type" => Some(TYPE)
  | "open" => Some(OPEN)
  | "expect" => Some(EXPECT)
  | "with" => Some(WITH)
  | "as" => Some(AS)
  | "forall" => Some(FORALL)
  | "true" => Some(TRUE)
  | "false" => Some(FALSE)
  | _ => None;

/* p33: a constructor is capitalized (its last part, when qualified) */
let is_ctor_name = (s: string): bool => {
  let parts = String.split_on_char('/', s);
  let last = List.nth(parts, List.length(parts) - 1);
  String.length(last) > 0 && last.[0] >= 'A' && last.[0] <= 'Z';
};

/* p31: can `s` name an entry (and be referred to)? A letter, then letters,
   digits, `_` or `'`, and not a keyword. */
let is_name = (s: string): bool =>
  String.length(s) > 0
  && (s.[0] >= 'a' && s.[0] <= 'z' || s.[0] >= 'A' && s.[0] <= 'Z')
  && String.for_all(c => is_id_char(c), s)
  && keyword(s) == None;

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
  let ends_operand =
    fun
    | IDENT(_)
    | NAT(_)
    | FLOAT(_)
    | STR(_)
    | TAG(_)
    | BUILTIN(_)
    | RPAREN
    | RBRACK
    | RBRACE
    | TRUE
    | FALSE
    | QUESTION => true
    | _ => false;
  let negative_here = () =>
    i^ + 1 < n
    && is_digit(s.[i^ + 1])
    && (
      switch (out^) {
      | [] => true
      | [last, ..._] => !ends_operand(last.kind) || i^ > 0 && is_ws(s.[i^ - 1])
      }
    );
  while (i^ < n) {
    let c = s.[i^];
    let p = here();
    let start = i^;
    let two = i^ + 1 < n ? String.sub(s, i^, 2) : "";
    if (is_ws(c)) {
      while (i^ < n && is_ws(s.[i^])) {
        if (s.[i^] == '\n') {
          incr(line);
          bol := i^ + 1;
        };
        incr(i);
      };
      trivia := [Cst.Ws(String.sub(s, start, i^ - start)), ...trivia^];
    } else if (two == "--") {
      while (i^ < n && s.[i^] != '\n') {
        incr(i);
      };
      trivia := [Cst.Comment(String.sub(s, start, i^ - start)), ...trivia^];
    } else if (is_digit(c) || c == '-' && negative_here()) {
      /* p36: `-3` is a literal where an operand starts: after whitespace, an
         opening bracket or an operator, and directly before a digit. So
         `f 0 -3` passes -3, while `a - 3` and `a-3` subtract (phase 1) */
      if (c == '-') {
        incr(i);
      };
      while (i^ < n && is_digit(s.[i^])) {
        incr(i);
      };
      /* after phase 8: a float, 1.5 or 2.5e3 (a digit must follow the dot,
         so a projection is never read as one) */
      let fraction = i^ + 1 < n && s.[i^] == '.' && is_digit(s.[i^ + 1]);
      if (fraction) {
        incr(i);
        while (i^ < n && is_digit(s.[i^])) {
          incr(i);
        };
      };
      let exponent =
        i^ < n
        && (s.[i^] == 'e' || s.[i^] == 'E')
        && (
          i^ + 1 < n && is_digit(s.[i^ + 1])
          || i^ + 2 < n && (s.[i^ + 1] == '-' || s.[i^ + 1] == '+') && is_digit(s.[i^ + 2])
        );
      if (exponent) {
        i := i^ + 2;
        while (i^ < n && is_digit(s.[i^])) {
          incr(i);
        };
      };
      if (fraction || exponent) {
        emit(FLOAT(String.sub(s, start, i^ - start)), p, start);
      } else {
        switch (int_of_string_opt(String.sub(s, start, i^ - start))) {
        | Some(v) => emit(NAT(v), p, start)
        | None => raise(Error(p, "number literal too large"))
        };
      };
    } else if (c == '"') {
      incr(i);
      let fin = ref(false);
      while (! fin^) {
        if (i^ >= n || s.[i^] == '\n') {
          raise(Error(p, "unterminated text literal"));
        } else if (s.[i^] == '\\' && i^ + 1 < n) {
          i := i^ + 2;
        } else if (s.[i^] == '"') {
          incr(i);
          fin := true;
        } else {
          incr(i);
        };
      };
      emit(STR(String.sub(s, start, i^ - start)), p, start);
    } else if (c == '#') {
      /* p33: a built-in function, #length; not a name, so nothing can rewire it */
      incr(i);
      if (i^ >= n || !is_id_start(s.[i^])) {
        raise(Error(p, "expected a built-in name after '#'"));
      };
      while (i^ < n && is_id_char(s.[i^])) {
        incr(i);
      };
      emit(BUILTIN(String.sub(s, start + 1, i^ - start - 1)), p, start);
    } else if (c == '`') {
      incr(i);
      if (i^ >= n || !is_id_start(s.[i^])) {
        raise(Error(p, "expected a tag name after '`'"));
      };
      while (i^ < n && is_id_char(s.[i^])) {
        incr(i);
      };
      emit(TAG(String.sub(s, start + 1, i^ - start - 1)), p, start);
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
        switch (keyword(w)) {
        | Some(k) => k
        | None => IDENT(w)
        },
        p,
        start,
      );
    } else {
      let three = i^ + 2 < n ? String.sub(s, i^, 3) : "";
      let threes = [(">=.", SUGAR(">=.")), ("<=.", SUGAR("<=."))];
      let twos = [
        ("&&", SUGAR("&&")),
        ("||", SUGAR("||")),
        (">=", SUGAR(">=")),
        ("<=", SUGAR("<=")),
        ("!=", SUGAR("!=")),
        ("==", OP(Prim.Eq)),
        /* after phase 8: the float operators */
        ("+.", OP(Prim.FAdd)),
        ("-.", OP(Prim.FSub)),
        ("*.", OP(Prim.FMul)),
        ("/.", OP(Prim.FDiv)),
        ("<.", OP(Prim.FLt)),
        ("::", OP(Prim.Cons)),
        ("++", OP(Prim.Concat)),
        (":>", SEAL),
        ("->", ARROW),
        ("/\\", TLAMBDA),
      ];
      switch (List.assoc_opt(three, threes), List.assoc_opt(two, twos)) {
      | (Some(t), _) =>
        i := i^ + 3;
        emit(t, p, start);
      | (None, Some(t)) =>
        i := i^ + 2;
        emit(t, p, start);
      | (None, None) =>
        let t =
          switch (c) {
          | '\\' => LAMBDA
          | '.' => DOT
          | '(' => LPAREN
          | ')' => RPAREN
          | '[' => LBRACK
          | ']' => RBRACK
          | '{' => LBRACE
          | '}' => RBRACE
          | ',' => COMMA
          | '=' => EQUALS
          | ':' => COLON
          | '|' => BAR
          | '@' => AT
          | '>' => GT
          | '?' => QUESTION
          | '+' => OP(Prim.Add)
          | '-' => OP(Prim.Sub)
          | '*' => OP(Prim.Mul)
          | '<' => OP(Prim.Lt)
          /* p33: a '/' that does not join two name parts divides */
          | '/' => OP(Prim.Div)
          | '%' => OP(Prim.Mod)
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
  | FLOAT(_)
  | STR(_)
  | TAG(_)
  | BUILTIN(_)
  | TRUE
  | FALSE
  | QUESTION
  | LPAREN
  | LBRACK
  | LBRACE
  | STRUCT => true
  | _ => false;

let parse_tokens = (toks: array(lexeme)): Cst.root => {
  open Cst;
  let k = ref(0);
  let peek = () => toks[k^].kind;
  let peek_at = j => k^ + j < Array.length(toks) ? toks[k^ + j].kind : EOF;
  let flush_at = j => k^ + j < Array.length(toks) && toks[k^ + j].token.lead == [];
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
      P(take());
    } else {
      fail("expected " ++ what ++ ", found " ++ describe(peek()));
    };
  let ident = what =>
    switch (peek()) {
    | IDENT(_) => C(take())
    | t => fail("expected " ++ what ++ ", found " ++ describe(t))
    };
  /* a '.' flush against the token before it and the name after it */
  let adjacent_dot = () =>
    peek() == DOT
    && flush_at(0)
    && (
      switch (peek_at(1)) {
      | IDENT(_) => flush_at(1)
      | _ => false
      }
    );
  /* items separated by `sep` up to (not including) `close` */
  let sep_by = (one, sep, close) =>
    if (peek() == close) {
      [];
    } else {
      let first = one();
      let rec more = acc =>
        if (peek() == sep) {
          let s = P(take());
          more([one(), s, ...acc]);
        } else {
          List.rev(acc);
        };
      more([first]);
    };

  /* ---- types ---- */
  let rec ty = (): t =>
    switch (peek()) {
    | FORALL =>
      let kw = P(take());
      let first = ident("a type variable after 'forall'");
      let rec vars = acc =>
        switch (peek()) {
        | IDENT(_) => vars([C(take()), ...acc])
        | _ => List.rev(acc)
        };
      let vs = vars([first]);
      let dot = expect(DOT, "'.' after the type variables");
      Node("tforall", [kw] @ vs @ [dot, N(ty())]);
    | _ =>
      let a = tyapp();
      if (peek() == ARROW) {
        let ar = P(take());
        Node("tarrow", [N(a), ar, N(ty())]);
      } else {
        a;
      };
    }
  /* p37: a module type member's parameters, `type map k v`; none: no node,
     so a parameterless member's syntax tree is as before */
  and tparams = (): list(item) => {
    let rec go = acc =>
      switch (peek()) {
      | IDENT(_) => go([C(take()), ...acc])
      | _ => List.rev(acc)
      };
    switch (go([])) {
    | [] => []
    | ps => [N(Node("tparams", ps))]
    };
  }
  /* p33: a declared type applied to its arguments, `Tree Int` */
  and tyapp = (): t => {
    let h = tyatom();
    let starts_ty =
      fun
      | IDENT(_)
      | QUESTION
      | LBRACK
      | LBRACE
      | LPAREN => true
      | _ => false;
    switch (h) {
    | Node("tname" | "tpath", _) when starts_ty(peek()) =>
      let rec args = acc => starts_ty(peek()) ? args([N(tyatom()), ...acc]) : List.rev(acc);
      Node("tcon", [N(h), ...args([])]);
    | _ => h
    };
  }
  and tyatom = (): t =>
    switch (peek()) {
    | IDENT(_) =>
      let x = C(take());
      if (adjacent_dot()) {
        let d = P(take());
        let l = C(take());
        Node("tpath", [x, d, l]);
      } else {
        Node("tname", [x]);
      };
    | QUESTION => Node("tunknown", [P(take())])
    | LBRACK =>
      let l = P(take());
      let a = ty();
      let r = expect(RBRACK, "']'");
      Node("tlist", [l, N(a), r]);
    | LBRACE =>
      let l = P(take());
      let field = () => {
        let x = ident("a field name");
        let c = expect(COLON, "':'");
        N(Node("tfield", [x, c, N(ty())]));
      };
      let fs = sep_by(field, COMMA, RBRACE);
      let r = expect(RBRACE, "',' or '}'");
      Node("trecord", [l] @ fs @ [r]);
    | OP(Prim.Lt) =>
      let l = P(take());
      let tag = () => {
        let x = ident("a tag name");
        let c = expect(COLON, "':'");
        N(Node("ttag", [x, c, N(ty())]));
      };
      let ts = sep_by(tag, BAR, GT);
      let r = expect(GT, "'|' or '>'");
      Node("tvariant", [l] @ ts @ [r]);
    | SIG =>
      let kw = P(take());
      let l = expect(LBRACE, "'{' after 'sig'");
      let comp = () =>
        switch (peek()) {
        | TYPE =>
          let t = P(take());
          let x = ident("a type name");
          /* p37: type map k v: an abstract type constructor */
          let ps = tparams();
          if (peek() == EQUALS) {
            let e = P(take());
            N(Node("smanifest", [t, x] @ ps @ [e, N(ty())]));
          } else {
            N(Node("sopaque", [t, x] @ ps));
          };
        | _ =>
          let x = ident("a component name");
          let c = expect(COLON, "':'");
          N(Node("sval", [x, c, N(ty())]));
        };
      let cs = sep_by(comp, COMMA, RBRACE);
      let r = expect(RBRACE, "',' or '}'");
      Node("tsig", [kw, l] @ cs @ [r]);
    | LPAREN =>
      let l = P(take());
      let a = ty();
      let r = expect(RPAREN, "')'");
      Node("tparen", [l, N(a), r]);
    | t => fail("expected a type, found " ++ describe(t))
    };

  /* ---- binders ---- */
  let binder = (): option(t) =>
    switch (peek(), peek_at(1)) {
    | (IDENT(_), _) => Some(Node("bind", [C(take())]))
    | (LPAREN, IDENT(_)) =>
      let l = P(take());
      let x = C(take());
      let c = expect(COLON, "':' in an annotated parameter");
      let a = ty();
      let r = expect(RPAREN, "')'");
      Some(Node("bind", [l, x, c, N(a), r]));
    | _ => None
    };
  let rec binders = acc =>
    switch (binder()) {
    | Some(b) => binders([b, ...acc])
    | None => List.rev(acc)
    };

  /* ---- expressions ---- */
  let rec expr = (): t =>
    switch (peek()) {
    | LAMBDA =>
      let bs = P(take());
      let params = binders([]);
      if (params == []) {
        fail("expected a parameter after '\\'");
      };
      let params =
        switch (params, peek()) {
        | ([Node("bind", [x])], COLON) =>
          let c = P(take());
          [Node("bind", [x, c, N(ty())])];
        | _ => params
        };
      let dot = expect(DOT, "'.' after the parameters");
      Node("lam", [bs] @ List.map(b => N(b), params) @ [dot, N(expr())]);
    | TLAMBDA =>
      let bs = P(take());
      let first = ident("a type variable after '/\\'");
      let rec vars = acc =>
        switch (peek()) {
        | IDENT(_) => vars([C(take()), ...acc])
        | _ => List.rev(acc)
        };
      let vs = vars([first]);
      let dot = expect(DOT, "'.' after the type variables");
      Node("tlam", [bs] @ vs @ [dot, N(expr())]);
    | LET =>
      let kw = P(take());
      let (kind, rk) =
        if (peek() == REC) {
          ("letrec", [P(take())]);
        } else {
          ("let", []);
        };
      let f = ident("a name after 'let'");
      let params = binders([]);
      let ann =
        if (peek() == COLON) {
          let c = P(take());
          Node("ann", [c, N(ty())]);
        } else {
          Node("noann", []);
        };
      let eq = expect(EQUALS, "'='");
      let e = expr();
      /* after phase 8: let rec f = … and g = … in, mutual recursion */
      if (peek() == AND) {
        if (kind != "letrec") {
          fail("'and' joins the bindings of a 'let rec'");
        };
        let first = Node("binding", [f, N(Node("params", List.map(b => N(b), params))), N(ann), eq, N(e)]);
        let rec more = acc =>
          if (peek() == AND) {
            let ka = P(take());
            let g = ident("a name after 'and'");
            let ps = binders([]);
            let an =
              if (peek() == COLON) {
                let c = P(take());
                Node("ann", [c, N(ty())]);
              } else {
                Node("noann", []);
              };
            let q = expect(EQUALS, "'='");
            let b = expr();
            more([N(Node("binding", [g, N(Node("params", List.map(b => N(b), ps))), N(an), q, N(b)])), ka, ...acc]);
          } else {
            List.rev(acc);
          };
        let rest = more([]);
        let kin = expect(IN, "'in'");
        Node("letrecs", [kw] @ rk @ [N(first)] @ rest @ [kin, N(expr())]);
      } else {
        let kin = expect(IN, "'in'");
        Node(
          kind,
          [kw] @ rk @ [f, N(Node("params", List.map(b => N(b), params))), N(ann), eq, N(e), kin, N(expr())],
        );
      };
    | IF =>
      let ki = P(take());
      let c = expr();
      let kt = expect(THEN, "'then'");
      let a = expr();
      let ke = expect(ELSE, "'else'");
      Node("if", [ki, N(c), kt, N(a), ke, N(expr())]);
    | CASE =>
      let kw = P(take());
      let s = expr();
      let kof = expect(OF, "'of'");
      let l = expect(LBRACE, "'{'");
      let lead = peek() == BAR ? [P(take())] : [];
      let arm = () => {
        let pat =
          switch (peek(), peek_at(1)) {
          /* p36: `_ -> e`, every tag no other arm names (phase 2: a test
             wanting one attribute wrote an arm for each of nine) */
          | (IDENT("_"), _) =>
            let u = P(take());
            ("arm_any", [u]);
          | (TAG(_), _) =>
            let t = C(take());
            let x = ident("a name for the payload");
            ("arm_tag", [t, x]);
          /* p33: a constructor, `Node l x r` or `Tree.Node l x r`, and
             a name for each of its fields */
          | (IDENT(c), next) when is_ctor_name(c) && next != OP(Prim.Cons) =>
            let c = C(take());
            let c =
              if (adjacent_dot()) {
                let d = P(take());
                let k = C(take());
                N(Node("qctor", [c, d, k]));
              } else {
                c;
              };
            let rec xs = acc =>
              switch (peek()) {
              | IDENT(_) => xs([C(take()), ...acc])
              | _ => List.rev(acc)
              };
            ("arm_ctor", [c, ...xs([])]);
          | (LBRACK, RBRACK) =>
            let a = P(take());
            let b = P(take());
            ("arm_nil", [a, b]);
          | (IDENT(_), OP(Prim.Cons)) =>
            let x = C(take());
            let c = P(take());
            let xs = ident("a name for the tail");
            ("arm_cons", [x, c, xs]);
          | (t, _) => fail("expected a pattern (`Tag x, [], or x :: xs), found " ++ describe(t))
          };
        let ar = expect(ARROW, "'->'");
        let (kind, items) = pat;
        N(Node(kind, items @ [ar, N(expr())]));
      };
      let arms = sep_by(arm, BAR, RBRACE);
      let r = expect(RBRACE, "'|' or '}'");
      Node("case", [kw, N(s), kof, l] @ lead @ arms @ [r]);
    /* p33: a type declaration, a whole entry:
       type Tree a = Leaf | Node (Tree a) a (Tree a) */
    /* p36: `type alias Name params = ty`, a transparent name for a type
       (`alias` is a word only here, not reserved) */
    | TYPE when peek_at(1) == IDENT("alias") && (switch (peek_at(2)) { | IDENT(_) => true | _ => false }) =>
      let kw = P(take());
      let al = P(take());
      let name = ident("the alias's name");
      let rec params = acc =>
        switch (peek()) {
        | IDENT(_) => params([C(take()), ...acc])
        | _ => List.rev(acc)
        };
      let ps = params([]);
      let eq = expect(EQUALS, "'='");
      Node("alias", [kw, al, name, N(Node("tparams", ps)), eq, N(ty())]);
    | TYPE =>
      let kw = P(take());
      let name = ident("the type's name after 'type'");
      let rec params = acc =>
        switch (peek()) {
        | IDENT(_) => params([C(take()), ...acc])
        | _ => List.rev(acc)
        };
      let ps = params([]);
      let eq = expect(EQUALS, "'='");
      let lead = peek() == BAR ? [P(take())] : [];
      let ctor = () => {
        let c =
          switch (peek()) {
          | IDENT(x) when is_ctor_name(x) => C(take())
          | t => fail("expected a constructor (a capitalized name), found " ++ describe(t))
          };
        let rec fields = acc =>
          switch (peek()) {
          | IDENT(_)
          | QUESTION
          | LBRACK
          | LBRACE
          | LPAREN => fields([N(tyatom()), ...acc])
          | _ => List.rev(acc)
          };
        N(Node("ctor", [c, ...fields([])]));
      };
      let cs = sep_by(ctor, BAR, EOF);
      Node("decl", [kw, name, N(Node("tparams", ps)), eq] @ lead @ cs);
    /* p32: a check. `expect a == b` compares (and reports both sides);
       `expect e` wants e to be true */
    | EXPECT =>
      let kw = P(take());
      Node("expect", [kw, N(expr())]);
    | OPEN =>
      let kw = P(take());
      let e = expr();
      let kas = expect(AS, "'as'");
      let m = ident("a module name after 'as'");
      let kin = expect(IN, "'in'");
      Node("open", [kw, N(e), kas, m, kin, N(expr())]);
    | _ =>
      let e = infix(0);
      if (peek() == SEAL) {
        let s = P(take());
        Node("seal", [N(e), s, N(ty())]);
      } else {
        e;
      };
    }
  and infix = (min: int): t => {
    let lhs = ref(app());
    let go = ref(true);
    while (go^) {
      switch (peek()) {
      | OP(o) when Prim.prec(o) >= min =>
        let ot = C(take());
        let next = Prim.right_assoc(o) ? Prim.prec(o) : Prim.prec(o) + 1;
        let rhs = infix(next);
        lhs := Node("infix", [N(lhs^), ot, N(rhs)]);
      /* after phase 8: the sugar operators; > is the GT token here */
      | SUGAR(o) when sugar_prec(o) >= min =>
        let ot = C(take());
        let right = o == "&&" || o == "||";
        let rhs = infix(right ? sugar_prec(o) : sugar_prec(o) + 1);
        lhs := Node("infix", [N(lhs^), ot, N(rhs)]);
      /* `>.` is a > directly followed by a dot, recognised here, not by the
         lexer: in a type, `\v: <A: Int>. body` closes the variant then the
         lambda's dot */
      | GT when 4 >= min && peek_at(1) == DOT && flush_at(1) =>
        let g = take();
        let d = take();
        let ot = C({...g, text: g.text ++ d.text});
        let rhs = infix(5);
        lhs := Node("infix", [N(lhs^), ot, N(rhs)]);
      | GT when 4 >= min =>
        let ot = C(take());
        let rhs = infix(5);
        lhs := Node("infix", [N(lhs^), ot, N(rhs)]);
      | _ => go := false
      };
    };
    lhs^;
  }
  and app = (): t => {
    let f = ref(post());
    let go = ref(true);
    while (go^) {
      if (starts_atom(peek())) {
        f := Node("app", [N(f^), N(post())]);
      } else if (peek() == AT) {
        let a = P(take());
        f := Node("tapp", [N(f^), a, N(tyatom())]);
      } else {
        go := false;
      };
    };
    f^;
  }
  and post = (): t => {
    let e = ref(atom());
    while (adjacent_dot()) {
      let d = P(take());
      let l = C(take());
      e := Node("proj", [N(e^), d, l]);
    };
    e^;
  }
  and atom = (): t =>
    switch (peek()) {
    | IDENT(_) => Node("var", [C(take())])
    | NAT(_) => Node("nat", [C(take())])
    | FLOAT(_) => Node("float", [C(take())])
    | STR(_) => Node("text", [C(take())])
    | TRUE
    | FALSE => Node("bool", [C(take())])
    | TAG(_) => Node("inj", [C(take())])
    | QUESTION => Node("hole", [P(take())])
    | LPAREN =>
      let l = P(take());
      switch (peek(), peek_at(1)) {
      | (OP(_), RPAREN) =>
        let ot = C(take());
        let r = P(take());
        Node("op", [l, ot, r]);
      | _ =>
        let e = expr();
        if (peek() == COLON) {
          let c = P(take());
          let a = ty();
          let r = expect(RPAREN, "')'");
          Node("asc", [l, N(e), c, N(a), r]);
        } else {
          let r = expect(RPAREN, "')'");
          Node("paren", [l, N(e), r]);
        };
      };
    | LBRACK =>
      let l = P(take());
      let items = sep_by(() => N(expr()), COMMA, RBRACK);
      let r = expect(RBRACK, "',' or ']'");
      Node("list", [l] @ items @ [r]);
    | LBRACE =>
      let l = P(take());
      let field = () => {
        let x = ident("a field name");
        let e = expect(EQUALS, "'='");
        N(Node("field", [x, e, N(expr())]));
      };
      switch (peek(), peek_at(1)) {
      | (RBRACE, _)
      | (IDENT(_), EQUALS) =>
        let fs = sep_by(field, COMMA, RBRACE);
        let r = expect(RBRACE, "',' or '}'");
        Node("record", [l] @ fs @ [r]);
      /* p33: { e with l = e, … } */
      | _ =>
        let e = expr();
        let w = expect(WITH, "'with' (or a field: { l = e, … })");
        let fs = sep_by(field, COMMA, RBRACE);
        let r = expect(RBRACE, "',' or '}'");
        Node("update", [l, N(e), w] @ fs @ [r]);
      };
    | BUILTIN(_) => Node("builtin", [C(take())])
    | STRUCT =>
      let kw = P(take());
      let l = expect(LBRACE, "'{' after 'struct'");
      let member = () =>
        switch (peek()) {
        | TYPE =>
          let t = P(take());
          let x = ident("a type name");
          let ps = tparams();
          let e = expect(EQUALS, "'='");
          N(Node("mtype", [t, x] @ ps @ [e, N(ty())]));
        | _ =>
          let x = ident("a member name");
          let ann =
            if (peek() == COLON) {
              let c = P(take());
              Node("ann", [c, N(ty())]);
            } else {
              Node("noann", []);
            };
          let e = expect(EQUALS, "'='");
          N(Node("mval", [x, N(ann), e, N(expr())]));
        };
      let ms = sep_by(member, COMMA, RBRACE);
      let r = expect(RBRACE, "',' or '}'");
      Node("struct", [kw, l] @ ms @ [r]);
    | t => fail("expected an expression, found " ++ describe(t))
    };
  let body = expr();
  let eof =
    switch (expect(EOF, "end of input")) {
    | P(t) => t
    | _ => assert(false)
    };
  {body, eof};
};

let parse = (s: string): result(Cst.root, (pos, string)) =>
  /* p38: a data term is one text token, not lexed (see Datafile) */
  if (Datafile.is_data(s)) {
    Ok({body: Cst.Node("text", [Cst.C({lead: [], text: s})]), eof: {lead: [], text: ""}});
  } else {
  switch (parse_tokens(lex(s))) {
  | r => Ok(r)
  | exception (Error(p, m)) => Error((p, m))
  };
  };
