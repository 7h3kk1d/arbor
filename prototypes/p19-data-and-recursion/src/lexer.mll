{
  open Parser
  exception Error of string
  (* accumulator for string literals; the lexer is single-threaded *)
  let sbuf = Buffer.create 32
}

let ws = [' ' '\t' '\r']+
let lower_start = ['a'-'z' '_']
let upper_start = ['A'-'Z']
let ident_cont  = ['a'-'z' 'A'-'Z' '0'-'9' '_']
let any_ident   = (lower_start | upper_start) ident_cont*
let digit = ['0'-'9']

rule token = parse
  | ws              { token lexbuf }
  | '\n'            { Lexing.new_line lexbuf; token lexbuf }
  (* keywords *)
  | "let"           { LET }
  | "in"            { IN }
  | "if"            { IF }
  | "then"          { THEN }
  | "else"          { ELSE }
  | "true"          { BOOL_LIT true }
  | "false"         { BOOL_LIT false }
  | "fst"           { FST }
  | "snd"           { SND }
  | "mul"           { MUL_KW }
  | "div"           { DIV_KW }
  | "forall"        { FORALL }
  | "sig"           { SIG }
  | "struct"        { STRUCT }
  | "type"          { TYPE_KW }
  | "open"          { OPEN }
  | "as"            { AS }
  | "with"          { WITH }
  | "variant"       { VARIANT }
  | "inject"        { INJECT }
  | "case"          { CASE }
  | "of"            { OF }
  | "mu"            { MU }
  | "unfold"        { UNFOLD }
  | "fix"           { FIX }
  | "nil"           { NIL }
  | "cons"          { CONS }
  | "fold"          { FOLD }
  | "List"          { LIST }
  (* p18's `@slider`/`@label`/`@field`/`@button`/`@toggle`/`@pad`/`@swatch`/
     `@row`/`@col`/`@wmap` keywords and the `Widget` type keyword are gone in p19.
     The vocabulary is stored definitions, so `Ui.slider` is an ordinary
     identifier and `@` is no longer part of the language. The p18 note stands as
     a warning about the alternative: bare `slider`/`row`/`col` as keywords stole
     exactly the identifiers users want for their own editors and fields. *)
  | "Str"           { TY_STR }
  | "Int"           { TY_INT }
  | "Bool"          { TY_BOOL }
  (* operators / punctuation *)
  | "=="            { EQEQ }
  | "->"            { ARROW }
  | "/\\"           { TYLAM }       (* type abstraction:  /\t. e *)
  | ":>"            { COLONGT }     (* ascription:  e :> S *)
  | '\\'            { BACKSLASH }
  | "[|"            { LBRACKBAR }   (* list literal:  [| 1, 2, 3 |] *)
  | "|]"            { BARRBRACK }
  | '['             { LBRACK }      (* type application:  e [T] *)
  | ']'             { RBRACK }
  | '{'             { LBRACE }      (* records:  { x: T } / { x = e } *)
  | '}'             { RBRACE }
  | '#'             { HASH }        (* projection:  e#x *)
  | '.'             { DOT }
  | '('             { LPAREN }
  | ')'             { RPAREN }
  | ','             { COMMA }
  | ':'             { COLON }
  | '='             { EQ }
  | "++"            { PLUSPLUS }
  | '+'             { PLUS }
  | '-'             { MINUS }
  | '*'             { STAR }
  | digit+          { INT_LIT (int_of_string (Lexing.lexeme lexbuf)) }
  | '"'             { Buffer.clear sbuf; string_lit lexbuf }
  (* dotted is greedy: `Counter.incr` is one IDENT. A lambda's `.` separator
     must therefore be followed by whitespace: `\x: Int. x`, not `\x: Int.x`. *)
  | any_ident ('.' any_ident)+     { IDENT (Lexing.lexeme lexbuf) }
  | any_ident                      { IDENT (Lexing.lexeme lexbuf) }
  | eof             { EOF }
  | _               { raise (Error ("unexpected character: " ^ Lexing.lexeme lexbuf)) }

(* String literals. Escapes are the four that matter for a GUI caption; anything
   else after a backslash is an error rather than silently passed through. *)
and string_lit = parse
  | '"'             { STR_LIT (Buffer.contents sbuf) }
  | "\\\\"           { Buffer.add_char sbuf '\\'; string_lit lexbuf }
  | "\\\""           { Buffer.add_char sbuf '"'; string_lit lexbuf }
  | "\\n"            { Buffer.add_char sbuf '\n'; string_lit lexbuf }
  | "\\t"            { Buffer.add_char sbuf '\t'; string_lit lexbuf }
  | '\\' _           { raise (Error ("unknown string escape: " ^ Lexing.lexeme lexbuf)) }
  | [^ '"' '\\']+     { Buffer.add_string sbuf (Lexing.lexeme lexbuf); string_lit lexbuf }
  | eof             { raise (Error "unterminated string literal") }
