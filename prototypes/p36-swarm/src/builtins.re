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
];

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
    | _ =>
      Value.Indet(
        "#" ++ b ++ " applied to " ++ String.concat(", ", List.map(Value.show, args)),
      )
    }
  };
  };
