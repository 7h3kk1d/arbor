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
  /* gnome-dig: what a ctx has already looked up. A code object's functions
     (as an array) and a global's value depend only on the hash, so they are
     kept for as long as the ctx's store is (see Pipeline.vm_ctx). */
  cache: cache,
}
and cache = {
  fns: Hashtbl.t(Hash.t, array(list(Code.instr))),
  globals: Hashtbl.t(Hash.t, Value.t),
  /* the last code object called, by physical equality of its hash: most
     calls are to a function of the code object the caller is in */
  mutable last_code: Hash.t,
  mutable last_fns: array(list(Code.instr)),
};

let new_cache = (): cache => {fns: Hashtbl.create(64), globals: Hashtbl.create(64), last_code: "", last_fns: [||]};

let make_ctx = (~code_of, ~global, ~fuel) => {code_of, global, fuel: ref(fuel), cache: new_cache()};

let fns_of = (cx: ctx, h: Hash.t): option(array(list(Code.instr))) =>
  if (h === cx.cache.last_code) {
    Some(cx.cache.last_fns);
  } else {
    let found =
      switch (Hashtbl.find_opt(cx.cache.fns, h)) {
      | Some(fs) => Some(fs)
      | None =>
        switch (cx.code_of(h)) {
        | Some(c) =>
          let fs = Array.of_list(c.Code.fns);
          Hashtbl.replace(cx.cache.fns, h, fs);
          Some(fs);
        | None => None
        }
      };
    switch (found) {
    | Some(fs) =>
      cx.cache.last_code = h;
      cx.cache.last_fns = fs;
    | None => ()
    };
    found;
  };

let global_of = (cx: ctx, h: Hash.t): Value.t =>
  switch (Hashtbl.find_opt(cx.cache.globals, h)) {
  | Some(v) => v
  | None =>
    let v = cx.global(h);
    Hashtbl.replace(cx.cache.globals, h, v);
    v;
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
  /* after phase 8: IEEE's exactly rounded operations (Flt) */
  | (Prim.FAdd, Float(x), Float(y)) => Float(x +. y)
  | (Prim.FSub, Float(x), Float(y)) => Float(x -. y)
  | (Prim.FMul, Float(x), Float(y)) => Float(x *. y)
  | (Prim.FDiv, Float(x), Float(y)) => Float(x /. y)
  | (Prim.FLt, Float(x), Float(y)) => Bool(x < y)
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

/* p34: an explicit machine. The control stack is data (`konts`), so a
   deep non-tail recursion grows a list, not the host's stack: the same
   program runs natively and under js_of_ocaml, whose stack is small.

   State: the current frame, its locals, its operand stack, the instructions
   left in the current block, and the continuations:

     KBlock  a nested block (an if's branch, a case arm) returns here: the
             enclosing block's locals and remaining instructions; the
             operand stack carries over
     KCall   a call returns here: the caller's frame, locals, operand stack
             and remaining instructions; the callee's result is pushed

   A call in tail position (nothing left before the nearest KCall but
   dropping locals) replaces the current frame instead of pushing. */

type kont =
  | KBlock(list(Value.t), list(Code.instr))
  | KCall(frame, list(Value.t), list(Value.t), list(Code.instr));

let rec only_unbinds =
  fun
  | [] => true
  | [Code.Unbind(_), ...rest] => only_unbinds(rest)
  | _ => false;

/* is the current position a tail position of the current call? */
let rec tail = (rest, konts) =>
  only_unbinds(rest)
  && (
    switch (konts) {
    | [KBlock(_, r), ...more] => tail(r, more)
    | _ => true
    }
  );

/* drop block continuations down to the current call's */
let rec to_call = konts =>
  switch (konts) {
  | [KBlock(_), ...more] => to_call(more)
  | _ => konts
  };

let rec take = (n, xs) =>
  switch (n, xs) {
  | (0, _)
  | (_, []) => []
  | (n, [x, ...rest]) => [x, ...take(n - 1, rest)]
  };
let rec drop = (n, xs) =>
  switch (n, xs) {
  | (0, _)
  | (_, []) => xs
  | (n, [_, ...rest]) => drop(n - 1, rest)
  };


/* Run `is` in frame `fr` (locals, operand stack) to a value. */
let machine = (cx: ctx, fr: frame, locals: list(Value.t), is: list(Code.instr)): Value.t => {
  let fr = ref(fr);
  let locals = ref(locals);
  let stack = ref([]);
  let is = ref(is);
  let konts = ref([]);
  let push = v => stack := [v, ...stack^];
  /* enter a nested block with extra locals */
  let block = (extra, b, rest) => {
    konts := [KBlock(locals^, rest), ...konts^];
    locals := extra @ locals^;
    is := b;
  };
  /* call f on arg; `rest` is what follows the call in the current block */
  let call = (f: Value.t, arg: Value.t, rest) =>
    switch (f) {
    | Value.Closure(cl) =>
      decr(cx.fuel);
      if (cx.fuel^ <= 0) {
        raise(Out_of_fuel);
      };
      switch (fns_of(cx, cl.code)) {
      | Some(fs) when cl.fn >= 0 && cl.fn < Array.length(fs) =>
        let body = fs[cl.fn];
        if (tail(rest, konts^)) {
          konts := to_call(konts^);
        } else {
          konts := [KCall(fr^, locals^, stack^, rest), ...konts^];
        };
        fr := {code: cl.code, env: cl.env, self: cl.self ? Some(f) : None};
        locals := [arg];
        stack := [];
        is := body;
      | _ =>
        push(Value.Indet("code " ++ Hash.short(cl.code) ++ " not here"));
        is := rest;
      };
    | Value.Indet(w) =>
      push(Value.Indet(w));
      is := rest;
    | v =>
      push(Value.Indet("applied " ++ Value.show(v) ++ ", not a function"));
      is := rest;
    };
  let result = ref(None);
  while (result^ == None) {
    switch (is^) {
    | [] =>
      /* the block ends: return to the enclosing block, or from the call */
      switch (konts^) {
      | [KBlock(l, rest), ...more] =>
        konts := more;
        locals := l;
        is := rest;
      | [KCall(f, l, s, rest), ...more] =>
        let v =
          switch (stack^) {
          | [v, ..._] => v
          | [] => Value.Indet("function returned nothing")
          };
        konts := more;
        fr := f;
        locals := l;
        stack := [v, ...s];
        is := rest;
      | [] =>
        result :=
          Some(
            switch (stack^) {
            | [v, ..._] => v
            | [] => Value.Indet("no result")
            },
          )
      }
    | [i, ...rest] =>
      let next = () => is := rest;
      switch (i, stack^) {
      | (Code.Local(n), _) =>
        push(List.nth(locals^, n));
        next();
      | (Code.Env(n), _) =>
        push(fr^.env[n]);
        next();
      | (Code.Self, _) =>
        push(Option.value(fr^.self, ~default=Value.Indet("no self")));
        next();
      | (Code.Global(h), _) =>
        push(global_of(cx, h));
        next();
      | (Code.Nat(n), _) =>
        push(Value.Nat(n));
        next();
      | (Code.Bool(b), _) =>
        push(Value.Bool(b));
        next();
      | (Code.Text(s), _) =>
        push(Value.Text(s));
        next();
      | (Code.Nil, _) =>
        push(Value.List([]));
        next();
      | (Code.TypeV, _) =>
        push(Value.TypeV);
        next();
      | (Code.Closure(fn, caps, r), _) =>
        let env =
          Array.of_list(
            List.map(
              fun
              | Code.SLocal(j) => List.nth(locals^, j)
              | Code.SEnv(j) => fr^.env[j]
              | Code.SSelf => Option.value(fr^.self, ~default=Value.Indet("no self")),
              caps,
            ),
          );
        push(Value.Closure({code: fr^.code, fn, env, self: r}));
        next();
      | (Code.Apply, [arg, f, ...s]) =>
        stack := s;
        call(f, arg, rest);
      | (Code.Bind, [v, ...s]) =>
        stack := s;
        locals := [v, ...locals^];
        next();
      | (Code.Unbind(n), _) =>
        locals := drop(n, locals^);
        next();
      | (Code.Prim(o), [b, a, ...s]) =>
        stack := [prim(o, a, b), ...s];
        next();
      | (Code.Cons, [xs, x, ...s]) =>
        let v =
          switch (xs) {
          | Value.List(vs) => Value.List([x, ...vs])
          | Value.Indet(w) => Value.Indet(w)
          | v => Value.Indet(":: onto " ++ Value.show(v))
          };
        stack := [v, ...s];
        next();
      | (Code.If(a, b), [c, ...s]) =>
        stack := s;
        switch (c) {
        | Value.Bool(true) => block([], a, rest)
        | Value.Bool(false) => block([], b, rest)
        | Value.Indet(w) =>
          push(Value.Indet(w));
          next();
        | v =>
          push(Value.Indet("if on " ++ Value.show(v)));
          next();
        };
      | (Code.ListCase(n, c), [sv, ...s]) =>
        stack := s;
        switch (sv) {
        | Value.List([]) => block([], n, rest)
        | Value.List([x, ...xs]) => block([Value.List(xs), x], c, rest)
        | Value.Indet(w) =>
          push(Value.Indet(w));
          next();
        | v =>
          push(Value.Indet("list case on " ++ Value.show(v)));
          next();
        };
      | (Code.Record(ls), _) =>
        let n = List.length(ls);
        let vs = List.rev(take(n, stack^));
        stack := [Value.record(List.combine(ls, vs)), ...drop(n, stack^)];
        next();
      | (Code.Field(l), [r, ...s]) =>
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
        stack := [v, ...s];
        next();
      | (Code.Inj(l), [v, ...s]) =>
        stack := [Value.Inj(l, v), ...s];
        next();
      | (Code.Case(arms), [sv, ...s]) =>
        stack := s;
        switch (sv) {
        | Value.Inj(l, v) =>
          switch (List.assoc_opt(l, arms), List.assoc_opt("_", arms)) {
          | (Some(b), _) => block([v], b, rest)
          | (None, Some(b)) => block([sv], b, rest)
          | (None, None) =>
            push(Value.Indet("no arm for `" ++ l));
            next();
          }
        | Value.Indet(w) =>
          push(Value.Indet(w));
          next();
        | v =>
          push(Value.Indet("case on " ++ Value.show(v)));
          next();
        };
      | (Code.Hole(why), _) =>
        push(Value.Indet(why));
        next();
      | (Code.ExpectEq(k), [b, a, ...s]) =>
        stack := [expect_eq(fr^.code, k, a, b), ...s];
        next();
      | (Code.ExpectBool(k), [v, ...s]) =>
        stack := [expect_bool(fr^.code, k, v), ...s];
        next();
      | (Code.Builtin(b, n), _) =>
        let args = List.rev(take(n, stack^));
        stack := [Builtins.eval(b, args), ...drop(n, stack^)];
        next();
      | (Code.Update(ls), _) =>
        let n = List.length(ls);
        let vs = List.rev(take(n, stack^));
        let v =
          switch (List.nth_opt(stack^, n)) {
          | Some(Value.Record(old)) => Value.record(old @ List.combine(ls, vs))
          | Some(Value.Indet(w)) => Value.Indet(w)
          | Some(v) => Value.Indet("update of " ++ Value.show(v))
          | None => Value.Indet("update: nothing to update")
          };
        stack := [v, ...drop(n + 1, stack^)];
        next();
      | (i, _) => failwith("vm: stack underflow at " ++ Code.show_instr(i))
      };
    };
  };
  Option.get(result^);
};

/* apply a function value to an argument (p34: the host calls an app's
   update and view this way) */
let apply = (cx: ctx, f: Value.t, arg: Value.t): Value.t =>
  switch (f) {
  | Value.Closure(_) =>
    /* a one-instruction frame that calls f: the machine does the rest */
    let fr = {code: "", env: [|f, arg|], self: None};
    machine(cx, fr, [], [Code.Env(0), Code.Env(1), Code.Apply])
  | Value.Indet(w) => Value.Indet(w)
  | v => Value.Indet("applied " ++ Value.show(v) ++ ", not a function")
  };

/* run a code object's main block */
let run = (cx: ctx, h: Hash.t, c: Code.t): Value.t =>
  machine(cx, {code: h, env: [||], self: None}, [], c.main);
