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
  /* gnome-dig: persistent arrays (Parr). Floats store single precision (each
     write rounded, as a Float32Array's); Ints 32-bit. A Set makes a new array
     sharing every chunk it did not touch; SetMany writes a batch ({i, x}, in
     order) copying each touched chunk once. Digest: FNV-1a over the elements'
     little-endian bytes, as a JavaScript twin computes over its buffer */
  ("f32", (Ty.Arrow(Ty.Float, Ty.Float), 1)),
  /* gnome-dig: a float's 64 bits as two Ints (high and low halves), to compare floats exactly */
  ("floatHi", (Ty.Arrow(Ty.Float, Ty.Nat), 1)),
  ("floatLo", (Ty.Arrow(Ty.Float, Ty.Nat), 1)),
  /* and back: the float whose high and low 32 bits are these (fdlibm's INSERT_WORDS) */
  ("floatOfWords", (Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Nat, Ty.Float)), 2)),
  ("floatsMake", (Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Float, Ty.Floats)), 2)),
  ("floatsOfList", (Ty.Arrow(Ty.List(Ty.Float), Ty.Floats), 1)),
  ("floatsLength", (Ty.Arrow(Ty.Floats, Ty.Nat), 1)),
  ("floatsGet", (Ty.Arrow(Ty.Floats, Ty.Arrow(Ty.Nat, Ty.Float)), 2)),
  ("floatsSet", (Ty.Arrow(Ty.Floats, Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Float, Ty.Floats))), 3)),
  ("floatsSetMany", (Ty.Arrow(Ty.Floats, Ty.Arrow(Ty.List(Ty.Record([("i", Ty.Nat), ("x", Ty.Float)])), Ty.Floats)), 2)),
  ("floatsDigest", (Ty.Arrow(Ty.Floats, Ty.Text), 1)),
  ("intsMake", (Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Nat, Ty.Ints)), 2)),
  ("intsOfList", (Ty.Arrow(Ty.List(Ty.Nat), Ty.Ints), 1)),
  ("intsLength", (Ty.Arrow(Ty.Ints, Ty.Nat), 1)),
  ("intsGet", (Ty.Arrow(Ty.Ints, Ty.Arrow(Ty.Nat, Ty.Nat)), 2)),
  ("intsSet", (Ty.Arrow(Ty.Ints, Ty.Arrow(Ty.Nat, Ty.Arrow(Ty.Nat, Ty.Ints))), 3)),
  ("intsSetMany", (Ty.Arrow(Ty.Ints, Ty.Arrow(Ty.List(Ty.Record([("i", Ty.Nat), ("x", Ty.Nat)])), Ty.Ints)), 2)),
  ("intsDigest", (Ty.Arrow(Ty.Ints, Ty.Text), 1)),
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
    /* gnome-dig: persistent arrays */
    | ("f32", [Value.Float(x)]) => Value.Float(Parr.f32(x))
    | ("floatHi", [Value.Float(x)]) => Value.Nat(Int32.to_int(Int64.to_int32(Int64.shift_right_logical(Int64.bits_of_float(x), 32))))
    | ("floatLo", [Value.Float(x)]) => Value.Nat(Int32.to_int(Int64.to_int32(Int64.bits_of_float(x))))
    | ("floatOfWords", [Value.Nat(hi), Value.Nat(lo)]) =>
      Value.Float(Int64.float_of_bits(Int64.logor(Int64.shift_left(Int64.of_int(hi), 32), Int64.logand(Int64.of_int(lo), 0xFFFFFFFFL))))
    | ("floatsMake", [Value.Nat(n), Value.Float(x)]) => Value.Floats(Parr.make(n, Parr.f32(x)))
    | ("floatsOfList", [Value.List(xs)]) =>
      Value.Floats(Parr.of_list(List.map(fun | Value.Float(x) => Parr.f32(x) | _ => 0., xs)))
    | ("floatsLength", [Value.Floats(a)]) => Value.Nat(Parr.length(a))
    | ("floatsGet", [Value.Floats(a), Value.Nat(i)]) =>
      switch (Parr.get(a, i)) {
      | Some(x) => Value.Float(x)
      | None => Value.Indet("#floatsGet: no element " ++ string_of_int(i) ++ " of " ++ string_of_int(Parr.length(a)))
      }
    | ("floatsSet", [Value.Floats(a), Value.Nat(i), Value.Float(x)]) =>
      switch (Parr.set(a, i, Parr.f32(x))) {
      | Some(b) => Value.Floats(b)
      | None => Value.Indet("#floatsSet: no element " ++ string_of_int(i))
      }
    | ("floatsSetMany", [Value.Floats(a), Value.List(ws)]) =>
      let w =
        List.map(
          fun
          | Value.Record([("i", Value.Nat(i)), ("x", Value.Float(x))]) => (i, Parr.f32(x))
          | _ => ((-1), 0.),
          ws,
        );
      switch (Parr.set_many(a, w)) {
      | Some(b) => Value.Floats(b)
      | None => Value.Indet("#floatsSetMany: an index out of range")
      };
    | ("floatsDigest", [Value.Floats(a)]) => Value.Text(Parr.digest_floats(a))
    | ("intsMake", [Value.Nat(n), Value.Nat(x)]) => Value.Ints(Parr.make(n, x))
    | ("intsOfList", [Value.List(xs)]) => Value.Ints(Parr.of_list(List.map(fun | Value.Nat(x) => x | _ => 0, xs)))
    | ("intsLength", [Value.Ints(a)]) => Value.Nat(Parr.length(a))
    | ("intsGet", [Value.Ints(a), Value.Nat(i)]) =>
      switch (Parr.get(a, i)) {
      | Some(x) => Value.Nat(x)
      | None => Value.Indet("#intsGet: no element " ++ string_of_int(i) ++ " of " ++ string_of_int(Parr.length(a)))
      }
    | ("intsSet", [Value.Ints(a), Value.Nat(i), Value.Nat(x)]) =>
      switch (Parr.set(a, i, x)) {
      | Some(b) => Value.Ints(b)
      | None => Value.Indet("#intsSet: no element " ++ string_of_int(i))
      }
    | ("intsSetMany", [Value.Ints(a), Value.List(ws)]) =>
      let w =
        List.map(
          fun
          | Value.Record([("i", Value.Nat(i)), ("x", Value.Nat(x))]) => (i, x)
          | _ => ((-1), 0),
          ws,
        );
      switch (Parr.set_many(a, w)) {
      | Some(b) => Value.Ints(b)
      | None => Value.Indet("#intsSetMany: an index out of range")
      };
    | ("intsDigest", [Value.Ints(a)]) => Value.Text(Parr.digest_ints(a))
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

/* gnome-dig: a built-in's function, found once (the fast engine calls it
   with its arguments in order). The hot ones skip the name match; the rest
   go through eval. An indeterminate argument is the result, as in eval. */
let resolve = (b: string): (list(Value.t) => Value.t) =>
  switch (b) {
  | "floatsGet" => (
      fun
      | [Value.Floats(a), Value.Nat(i)] when i >= 0 && i < Parr.length(a) => Value.Float(a.chunks[i / Parr.csize][i mod Parr.csize])
      | args => eval(b, args)
    )
  | "intsGet" => (
      fun
      | [Value.Ints(a), Value.Nat(i)] when i >= 0 && i < Parr.length(a) => Value.Nat(a.chunks[i / Parr.csize][i mod Parr.csize])
      | args => eval(b, args)
    )
  | "f32" => (
      fun
      | [Value.Float(x)] => Value.Float(Parr.f32(x))
      | args => eval(b, args)
    )
  | "toFloat" => (
      fun
      | [Value.Nat(n)] => Value.Float(float_of_int(n))
      | args => eval(b, args)
    )
  | _ => (args => eval(b, args))
  };
