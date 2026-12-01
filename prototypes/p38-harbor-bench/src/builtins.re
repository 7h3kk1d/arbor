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
  /* p38: exp, log (natural) and pow, the same on every platform (Flt, from
     fdlibm); log of a negative is nan, of 0 is -inf */
  ("exp", (Ty.Arrow(Ty.Float, Ty.Float), 1)),
  ("log", (Ty.Arrow(Ty.Float, Ty.Float), 1)),
  ("pow", (Ty.Arrow(Ty.Float, Ty.Arrow(Ty.Float, Ty.Float)), 2)),
  ("absF", (Ty.Arrow(Ty.Float, Ty.Float), 1)),
  ("isNaN", (Ty.Arrow(Ty.Float, Ty.Bool), 1)),
  /* p38: #showFixed d x: x with d digits after the point (0..30), rounded
     to nearest: #showFixed 2 34.6542 is "34.65" */
  ("showFixed", (Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Float, Ty.Text)), 2)),
  /* p38: #split sep s: the pieces of s between occurrences of sep (sep not
     empty): #split "," "a,,b" is ["a", "", "b"]. #lines s: s's lines, a
     trailing \r dropped from each, no empty last line after a final
     newline. Both in one native step, whatever the length of s */
  ("split", (Ty.Arrow(Ty.Text, Ty.Arrow(Ty.Text, Ty.List(Ty.Text))), 2)),
  ("lines", (Ty.Arrow(Ty.Text, Ty.List(Ty.Text)), 1)),
];

/* p38: s cut at every occurrence of sep (not empty) */
let split_on = (sep: string, s: string): list(string) => {
  let n = String.length(s)
  and m = String.length(sep);
  let rec go = (start, i, acc) =>
    if (i > n - m) {
      List.rev([String.sub(s, start, n - start), ...acc]);
    } else if (String.sub(s, i, m) == sep) {
      go(i + m, i + m, [String.sub(s, start, i - start), ...acc]);
    } else {
      go(start, i + 1, acc);
    };
  go(0, 0, []);
};

let lines_of = (s: string): list(string) => {
  let ls = String.split_on_char('\n', s);
  let ls =
    switch (List.rev(ls)) {
    | ["", ...rest] => List.rev(rest)
    | _ => ls
    };
  List.map(l => {
    let k = String.length(l);
    k > 0 && l.[k - 1] == '\r' ? String.sub(l, 0, k - 1) : l;
  }, ls);
};

let signature = (b: string): option(Ty.t) => Option.map(fst, List.assoc_opt(b, table));
let arity = (b: string): option(int) => Option.map(snd, List.assoc_opt(b, table));
let names = List.map(fst, table);

/* apply a built-in to all its arguments, in order */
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
      switch (Flt.parse(s)) {
      | Some(x) => Value.Float(x)
      | None => Value.Indet("not a float literal: " ++ s)
      }
    | ("toFloat", [Value.Nat(n)]) => Value.Float(float_of_int(n))
    | (("truncate" | "floor" | "round") as f, [Value.Float(x)]) =>
      switch (Flt.to_int(f == "truncate" ? Float.trunc : f == "floor" ? Float.floor : Flt.round_even, x)) {
      | Some(n) => Value.Nat(n)
      | None => Value.Indet("#" ++ f ++ " " ++ Flt.show(x) ++ ": outside Int")
      }
    | ("sqrt", [Value.Float(x)]) => Value.Float(Float.sqrt(x))
    | ("exp", [Value.Float(x)]) => Value.Float(Flt.exp(x))
    | ("log", [Value.Float(x)]) => Value.Float(Flt.log(x))
    | ("pow", [Value.Float(x), Value.Float(y)]) => Value.Float(Flt.pow(x, y))
    | ("absF", [Value.Float(x)]) => Value.Float(Float.abs(x))
    | ("isNaN", [Value.Float(x)]) => Value.Bool(Float.is_nan(x))
    | ("showFixed", [Value.Nat(d), Value.Float(x)]) => Value.Text(Flt.show_fixed(d, x))
    | ("split", [Value.Text(""), Value.Text(_)]) => Value.Indet("#split: the separator is empty")
    | ("split", [Value.Text(sep), Value.Text(s)]) => Value.List(List.map(t => Value.Text(t), split_on(sep, s)))
    | ("lines", [Value.Text(s)]) => Value.List(List.map(t => Value.Text(t), lines_of(s)))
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
