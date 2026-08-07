/* Fail-fast wrappers over the Menhir monolithic parser. */

let parse_expr = (s: string): result(Surface.t, string) => {
  let lexbuf = Lexing.from_string(s);
  try(Ok(Parser.main(Lexer.token, lexbuf))) {
  | Lexer.Error(m) => Error(m)
  | Parser.Error => Error("syntax error")
  };
};

let parse_ty = (s: string): result(Surface_ty.t, string) => {
  let lexbuf = Lexing.from_string(s);
  try(Ok(Parser.main_ty(Lexer.token, lexbuf))) {
  | Lexer.Error(m) => Error(m)
  | Parser.Error => Error("syntax error in type")
  };
};

/* `type Ui[m] = mu w. …` — a parameterized type-synonym declaration. Callers try
   this first and fall back to `parse_ty` for an ordinary type binding. */
let parse_ty_decl =
    (s: string): result((string, list(string), Surface_ty.t), string) => {
  let lexbuf = Lexing.from_string(s);
  try(Ok(Parser.main_ty_decl(Lexer.token, lexbuf))) {
  | Lexer.Error(m) => Error(m)
  | Parser.Error => Error("syntax error in type-synonym declaration")
  };
};
