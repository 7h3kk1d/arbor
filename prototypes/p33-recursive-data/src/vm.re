/* The VM: runs a code object to a value.
 *
 * A stack machine with structured control. Each call has its own frame: the
 * closure's captured environment, the closure itself (for `Self`), a stack
 * of locals (argument and lets, de Bruijn order) and an operand stack.
 *
 * Nothing here raises on a wrong value: an operation on the wrong kind of
 * value, a missing field or tag, or a hole yields `Indet(why)`, which flows
 * on as a value. (The checker has already marked every place this can
 * happen in a term with no `?` in its types; `?` lets dynamically wrong
 * terms through, and they come out indeterminate rather than crashing.)
 * Running out of fuel does raise: a value that was not computed is not a
 * value. */

exception Out_of_fuel;

type ctx = {
  code_of: Hash.t => option(Code.t),
  global: Hash.t => Value.t,
  fuel: ref(int),
};

type frame = {
  code: Hash.t,
  env: array(Value.t),
  self: option(Value.t),
};

/* the low 32 bits, signed (Int32.of_int truncates natively; under
   js_of_ocaml ints are already 32 bits) */
let wrap32 = (n: int): int => Int32.to_int(Int32.of_int(n));

let floor_div = (x, y) => {
  let q = x / y;
  (x mod y != 0 && (x < 0) != (y < 0)) ? q - 1 : q;
};

let prim = (o: Prim.t, a: Value.t, b: Value.t): Value.t =>
  switch (o, a, b) {
  | (_, Value.Indet(w), _)
  | (_, _, Value.Indet(w)) => Value.Indet(w)
  /* p33: Int is 32 bits and wraps, natively as under js_of_ocaml (whose
     ints are 32 bits), so one code hash computes one value everywhere */
  | (Prim.Add, Nat(x), Nat(y)) => Nat(wrap32(x + y))
  | (Prim.Sub, Nat(x), Nat(y)) => Nat(wrap32(x - y))
  | (Prim.Mul, Nat(x), Nat(y)) => Nat(wrap32(x * y))
  | (Prim.Div, Nat(_), Nat(0))
  | (Prim.Mod, Nat(_), Nat(0)) => Indet("division by zero")
  /* rounding toward negative infinity, so x % y has y's sign */
  | (Prim.Div, Nat(x), Nat(y)) => Nat(wrap32(floor_div(x, y)))
  | (Prim.Mod, Nat(x), Nat(y)) => Nat(x - y * floor_div(x, y))
  | (Prim.Lt, Nat(x), Nat(y)) => Bool(x < y)
  | (Prim.Eq, a, b) =>
    switch (Value.equal(a, b)) {
    | Ok(e) => Bool(e)
    | Error(w) => Indet(w)
    }
  | (Prim.Concat, Text(x), Text(y)) => Text(x ++ y)
  | _ =>
    Indet("(" ++ Prim.symbol(o) ++ ") applied to " ++ Value.show(a) ++ " and " ++ Value.show(b))
  };

/* p32: the two checks */
let expect_eq = (code, site, a, b): Value.t => {
  let (ok, why) =
    switch (Value.equal(a, b)) {
    | Ok(x) => (Some(x), None)
    | Error(w) => (None, Some(w))
    };
  Value.Check({code, site, ok, actual: a, expected: Some(b), why});
};

let expect_bool = (code, site, v): Value.t => {
  let (ok, why) =
    switch (v) {
    | Value.Bool(b) => (Some(b), None)
    | Value.Indet(w) => (None, Some(w))
    | v => (None, Some("expected a Bool, got " ++ Value.show(v)))
    };
  Value.Check({code, site, ok, actual: v, expected: None, why});
};

/* p31: tail calls. A block runs to its result stack (`Done`), or, when it
   ends in a call in tail position (nothing after it but dropping locals),
   hands that call back (`Call`) so `apply` makes it in a loop instead of
   growing the OCaml stack. */
type outcome =
  | Done(list(Value.t))
  | Call(Value.t, Value.t);

let rec only_unbinds =
  fun
  | [] => true
  | [Code.Unbind(_), ...rest] => only_unbinds(rest)
  | _ => false;

let rec exec = (cx: ctx, fr: frame, ~tail=false, locals: list(Value.t), stack: list(Value.t), is: list(Code.instr)): outcome =>
  switch (is) {
  | [] => Done(stack)
  | [i, ...rest] =>
    let continue_ = (locals, stack) => exec(cx, fr, ~tail, locals, stack, rest);
    /* a nested block: in tail position if this instruction is */
    let branch = (locals, stack, block) =>
      switch (exec(cx, fr, ~tail=tail && only_unbinds(rest), locals, stack, block)) {
      | Done(stack') => continue_(locals, stack')
      | Call(f, a) => Call(f, a)
      };
    switch (i, stack) {
    | (Code.Local(n), _) => continue_(locals, [List.nth(locals, n), ...stack])
    | (Code.Env(n), _) => continue_(locals, [fr.env[n], ...stack])
    | (Code.Self, _) =>
      continue_(locals, [Option.value(fr.self, ~default=Value.Indet("no self")), ...stack])
    | (Code.Global(h), _) => continue_(locals, [cx.global(h), ...stack])
    | (Code.Nat(n), _) => continue_(locals, [Value.Nat(n), ...stack])
    | (Code.Bool(b), _) => continue_(locals, [Value.Bool(b), ...stack])
    | (Code.Text(s), _) => continue_(locals, [Value.Text(s), ...stack])
    | (Code.Nil, _) => continue_(locals, [Value.List([]), ...stack])
    | (Code.Closure(fn, caps, r), _) =>
      let env =
        Array.of_list(
          List.map(
            fun
            | Code.SLocal(j) => List.nth(locals, j)
            | Code.SEnv(j) => fr.env[j]
            | Code.SSelf => Option.value(fr.self, ~default=Value.Indet("no self")),
            caps,
          ),
        );
      continue_(locals, [Value.Closure({code: fr.code, fn, env, self: r}), ...stack]);
    | (Code.Apply, [arg, f, ..._]) when tail && only_unbinds(rest) => Call(f, arg)
    | (Code.Apply, [arg, f, ...stack]) => continue_(locals, [apply(cx, f, arg), ...stack])
    | (Code.Bind, [v, ...stack]) => continue_([v, ...locals], stack)
    | (Code.Unbind(n), _) => continue_(drop(n, locals), stack)
    | (Code.Prim(o), [b, a, ...stack]) => continue_(locals, [prim(o, a, b), ...stack])
    | (Code.Cons, [xs, x, ...stack]) =>
      let v =
        switch (xs) {
        | Value.List(vs) => Value.List([x, ...vs])
        | Value.Indet(w) => Value.Indet(w)
        | v => Value.Indet(":: onto " ++ Value.show(v))
        };
      continue_(locals, [v, ...stack]);
    | (Code.If(a, b), [c, ...stack]) =>
      switch (c) {
      | Value.Bool(true) => branch(locals, stack, a)
      | Value.Bool(false) => branch(locals, stack, b)
      | Value.Indet(w) => continue_(locals, [Value.Indet(w), ...stack])
      | v => continue_(locals, [Value.Indet("if on " ++ Value.show(v)), ...stack])
      }
    | (Code.ListCase(n, c), [s, ...stack]) =>
      switch (s) {
      | Value.List([]) => branch(locals, stack, n)
      | Value.List([x, ...xs]) =>
        switch (exec(cx, fr, ~tail=tail && only_unbinds(rest), [Value.List(xs), x, ...locals], stack, c)) {
        | Done(stack') => continue_(locals, stack')
        | Call(f, a) => Call(f, a)
        }
      | Value.Indet(w) => continue_(locals, [Value.Indet(w), ...stack])
      | v => continue_(locals, [Value.Indet("list case on " ++ Value.show(v)), ...stack])
      }
    | (Code.Record(ls), _) =>
      let n = List.length(ls);
      let vs = List.rev(take(n, stack));
      continue_(locals, [Value.record(List.combine(ls, vs)), ...drop(n, stack)]);
    | (Code.Field(l), [r, ...stack]) =>
      let v =
        switch (r) {
        | Value.Record(fs) =>
          switch (List.assoc_opt(l, fs)) {
          | Some(v) => v
          | None => Value.Indet("no field " ++ l)
          }
        | Value.Indet(w) => Value.Indet(w)
        | v => Value.Indet("." ++ l ++ " of " ++ Value.show(v))
        };
      continue_(locals, [v, ...stack]);
    | (Code.Inj(l), [v, ...stack]) => continue_(locals, [Value.Inj(l, v), ...stack])
    | (Code.Case(arms), [s, ...stack]) =>
      switch (s) {
      | Value.Inj(l, v) =>
        switch (List.assoc_opt(l, arms)) {
        | Some(b) =>
          switch (exec(cx, fr, ~tail=tail && only_unbinds(rest), [v, ...locals], stack, b)) {
          | Done(stack') => continue_(locals, stack')
          | Call(f, a) => Call(f, a)
          }
        | None => continue_(locals, [Value.Indet("no arm for `" ++ l), ...stack])
        }
      | Value.Indet(w) => continue_(locals, [Value.Indet(w), ...stack])
      | v => continue_(locals, [Value.Indet("case on " ++ Value.show(v)), ...stack])
      }
    | (Code.Hole(why), _) => continue_(locals, [Value.Indet(why), ...stack])
    | (Code.ExpectEq(k), [b, a, ...stack]) => continue_(locals, [expect_eq(fr.code, k, a, b), ...stack])
    | (Code.ExpectBool(k), [v, ...stack]) => continue_(locals, [expect_bool(fr.code, k, v), ...stack])
    /* p33 */
    | (Code.Builtin(b, n), _) =>
      let args = List.rev(take(n, stack));
      continue_(locals, [Builtins.eval(b, args), ...drop(n, stack)]);
    | (Code.Update(ls), _) =>
      let n = List.length(ls);
      let vs = List.rev(take(n, stack));
      let v =
        switch (List.nth_opt(stack, n)) {
        | Some(Value.Record(old)) => Value.record(old @ List.combine(ls, vs))
        | Some(Value.Indet(w)) => Value.Indet(w)
        | Some(v) => Value.Indet("update of " ++ Value.show(v))
        | None => Value.Indet("update: nothing to update")
        };
      continue_(locals, [v, ...drop(n + 1, stack)]);
    | (Code.TypeV, _) => continue_(locals, [Value.TypeV, ...stack])
    | (i, _) => failwith("vm: stack underflow at " ++ Code.show_instr(i))
    };
  }

and apply = (cx, f: Value.t, arg: Value.t): Value.t =>
  switch (f) {
  | Value.Closure(cl) =>
    decr(cx.fuel);
    if (cx.fuel^ <= 0) {
      raise(Out_of_fuel);
    };
    switch (cx.code_of(cl.code)) {
    | Some(code) =>
      switch (List.nth_opt(code.fns, cl.fn)) {
      | Some(body) =>
        let fr = {code: cl.code, env: cl.env, self: cl.self ? Some(f) : None};
        switch (exec(cx, fr, ~tail=true, [arg], [], body)) {
        | Done([v, ..._]) => v
        | Done([]) => Value.Indet("function returned nothing")
        | Call(f', a') => apply(cx, f', a') /* a tail call: OCaml makes this a jump */
        };
      | None => Value.Indet("no function " ++ string_of_int(cl.fn))
      }
    | None => Value.Indet("code " ++ Hash.short(cl.code) ++ " not here")
    };
  | Value.Indet(w) => Value.Indet(w)
  | v => Value.Indet("applied " ++ Value.show(v) ++ ", not a function")
  }

and take = (n, xs) =>
  switch (n, xs) {
  | (0, _)
  | (_, []) => []
  | (n, [x, ...rest]) => [x, ...take(n - 1, rest)]
  }
and drop = (n, xs) =>
  switch (n, xs) {
  | (0, _)
  | (_, []) => xs
  | (n, [_, ...rest]) => drop(n - 1, rest)
  };

/* run a code object's main block */
let run = (cx: ctx, h: Hash.t, c: Code.t): Value.t =>
  switch (exec(cx, {code: h, env: [||], self: None}, [], [], c.main)) {
  | Done([v, ..._]) => v
  | Done([]) => Value.Indet("no result")
  | Call(f, a) => apply(cx, f, a)
  };
