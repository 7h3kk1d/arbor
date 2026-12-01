/* p33: built-in functions, written `#name`.
 *
 * Like the operators, these are not names: nothing can wire or shadow
 * them, and they are reached only by their `#` spelling. Each has a fixed
 * monomorphic type and arity; applied to fewer arguments it is a function
 * like any other (the compiler eta-expands it).
 *
 * Text is bytes (UTF-8), the same natively and under js_of_ocaml, so one
 * code hash computes one value everywhere. */

let table: list((string, (Ty.t, int))) = [
  ("length", (Ty.Arrow(Ty.Text, Ty.Nat), 1)),
  /* #slice start len s: the bytes [start, start + len), clamped to s */
  ("slice", (Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Text, Ty.Text))), 3)),
  ("showInt", (Ty.Arrow(Ty.Nat, Ty.Text), 1)),
  /* -1, 0 or 1 */
  ("compareText", (Ty.Arrow(Ty.Text, Ty.Arrow(Ty.Text, Ty.Nat)), 2)),
  /* p36: any value as text, so a test can compare what `==` cannot (a view:
     the host's Node may hold a function, so == is marked on it) */
  ("show", (Ty.Forall(Ty.Arrow(Ty.Var(0), Ty.Text)), 1)),
  /* after phase 8: bytes as numbers. #code i s is the byte at i (0..255);
     #fromCode n the one-byte text */
  ("code", (Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Text, Ty.Nat)), 2)),
  ("fromCode", (Ty.Arrow(Ty.Nat, Ty.Text), 1)),
  /* after phase 8: floats (Flt), the same on every platform. A literal
     1.5 is #floatLit "1.5" */
  ("floatLit", (Ty.Arrow(Ty.Text, Ty.Float), 1)),
  ("toFloat", (Ty.Arrow(Ty.Nat, Ty.Float), 1)),
  ("truncate", (Ty.Arrow(Ty.Float, Ty.Nat), 1)),
  ("floor", (Ty.Arrow(Ty.Float, Ty.Nat), 1)),
  /* half to even */
  ("round", (Ty.Arrow(Ty.Float, Ty.Nat), 1)),
  ("sqrt", (Ty.Arrow(Ty.Float, Ty.Float), 1)),
  ("showFloat", (Ty.Arrow(Ty.Float, Ty.Text), 1)),
  /* {ok, value}: ok is false (and value 0.0) unless the text is a decimal */
  ("parseFloat", (Ty.Arrow(Ty.Text, Ty.Record([("ok", Ty.Bool), ("value", Ty.Float)])), 1)),
];

let signature = (b: string): option(Ty.t) => Option.map(fst, List.assoc_opt(b, table));
let arity = (b: string): option(int) => Option.map(snd, List.assoc_opt(b, table));
let names = List.map(fst, table);

/* apply a built-in to all its arguments, in order */
let float_lits: Hashtbl.t(string, Value.t) = Hashtbl.create(64);

let eval = (b: string, args: list(Value.t)): Value.t =>
  switch (b, args) {
  | ("show", [v]) => Value.Text(Value.show(v))
  | _ =>
  switch (List.find_opt(Value.is_indet, args)) {
  | Some(v) => v
  | None =>
    switch (b, args) {
    | ("length", [Value.Text(s)]) => Value.Nat(String.length(s))
    | ("slice", [Value.Nat(start), Value.Nat(len), Value.Text(s)]) =>
      let n = String.length(s);
      let a = max(0, min(start, n));
      let z = max(a, min(n, a + max(0, len)));
      Value.Text(String.sub(s, a, z - a));
    | ("showInt", [Value.Nat(i)]) => Value.Text(string_of_int(i))
    | ("compareText", [Value.Text(x), Value.Text(y)]) => Value.Nat(compare(String.compare(x, y), 0))
    | ("code", [Value.Nat(i), Value.Text(s)]) when i >= 0 && i < String.length(s) => Value.Nat(Char.code(s.[i]))
    | ("code", [Value.Nat(i), Value.Text(_)]) => Value.Indet("#code: no byte at " ++ string_of_int(i))
    | ("fromCode", [Value.Nat(n)]) when n >= 0 && n < 256 => Value.Text(String.make(1, Char.chr(n)))
    | ("floatLit", [Value.Text(s)]) =>
      /* gnome-dig: a literal is read once (a painting has thousands a frame) */
      switch (Hashtbl.find_opt(float_lits, s)) {
      | Some(v) => v
      | None =>
        let v =
          switch (Flt.parse(s)) {
          | Some(x) => Value.Float(x)
          | None => Value.Indet("not a float literal: " ++ s)
          };
        Hashtbl.replace(float_lits, s, v);
        v;
      }
    | ("toFloat", [Value.Nat(n)]) => Value.Float(float_of_int(n))
    | (("truncate" | "floor" | "round") as f, [Value.Float(x)]) =>
      switch (Flt.to_int(f == "truncate" ? Float.trunc : f == "floor" ? Float.floor : Flt.round_even, x)) {
      | Some(n) => Value.Nat(n)
      | None => Value.Indet("#" ++ f ++ " " ++ Flt.show(x) ++ ": outside Int")
      }
    | ("sqrt", [Value.Float(x)]) => Value.Float(Float.sqrt(x))
    | ("showFloat", [Value.Float(x)]) => Value.Text(Flt.show(x))
    | ("parseFloat", [Value.Text(s)]) =>
      switch (Flt.parse(String.trim(s))) {
      | Some(x) => Value.Record([("ok", Value.Bool(true)), ("value", Value.Float(x))])
      | None => Value.Record([("ok", Value.Bool(false)), ("value", Value.Float(0.0))])
      }
    | _ =>
      Value.Indet(
        "#" ++ b ++ " applied to " ++ String.concat(", ", List.map(Value.show, args)),
      )
    }
  };
  };
