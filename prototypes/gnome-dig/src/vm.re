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
let slow_apply = (cx: ctx, f: Value.t, arg: Value.t): Value.t =>
  switch (f) {
  | Value.Closure(_) =>
    /* a one-instruction frame that calls f: the machine does the rest */
    let fr = {code: "", env: [|f, arg|], self: None};
    machine(cx, fr, [], [Code.Env(0), Code.Env(1), Code.Apply])
  | Value.Indet(w) => Value.Indet(w)
  | v => Value.Indet("applied " ++ Value.show(v) ++ ", not a function")
  };

/* run a code object's main block */
let slow_run = (cx: ctx, h: Hash.t, c: Code.t): Value.t =>
  machine(cx, {code: h, env: [||], self: None}, [], c.main);

/* ---- gnome-dig: the fast engine ------------------------------------------------

   The machine above runs a code object's instruction lists directly: every
   step matches the head of a list, locals and the operand stack are lists,
   its registers are refs. Correct, and about a thousand times slower than
   JavaScript on Gnome world's water. The engine below runs the same code
   objects (same hashes, same values, same closures: the two interoperate),
   prepared once per code object and kept with the store's cache:

   - each function's stack code is turned back into the expression tree it
     was compiled from (the compiler is compositional, so a block always
     leaves exactly one value), with every local resolved to a slot in an
     array frame and every global to a cell filled on first use;
   - the tree is compiled to OCaml closures, one per node;
   - a call in tail position returns to the caller's call loop instead of
     nesting (`tail_mark`), so loops run in constant stack, natively and
     under js_of_ocaml;
   - a deep non-tail recursion (past `deep_limit` nested calls) gives up and
     the whole application is run again on the machine above, whose stack is
     data. Values are pure, so running again changes nothing but time.

   Anything the preparer does not expect makes that code object fall back to
   the machine too. */

exception Too_deep;
exception Unsupported(string);

type ex =
  | XSlot(int)
  | XEnv(int)
  | XSelf
  | XGlobal(Hash.t)
  | XConst(Value.t)
  | XClosure(int, list(int), bool) /* fn, captures as slots (>= 0) or env (-1 - j) or self (min_int) */
  | XApp(ex, ex)
  | XPrim(Prim.t, ex, ex)
  | XCons(ex, ex)
  | XIf(ex, ex, ex)
  | XListCase(ex, ex, int, ex) /* scrutinee, nil, the slot of the head (tail next), cons */
  | XRecord(list(string), list(ex))
  | XField(ex, string)
  | XInj(string, ex)
  | XCase(ex, int, list((string, ex))) /* scrutinee, the payload's slot, arms */
  | XHole(string)
  | XExpectEq(int, ex, ex)
  | XExpectBool(int, ex)
  | XBuiltin(string, list(ex))
  | XUpdate(ex, list(string), list(ex))
  | XLet(int, ex, ex) /* slot, value, body */
  | XTypeV;

/* stack code -> tree. d: the locals in the frame at this point; slot of
   Local(i) is d - 1 - i. `size` grows to the deepest point reached. */
let decompile = (is: list(Code.instr), d0: int, size: ref(int)): ex => {
  let rec block = (is, d) => {
    if (d > size^) {
      size := d;
    };
    let rec go = (is, d, stack, lets) =>
      switch (is) {
      | [] =>
        switch (stack, lets) {
        | ([v], []) => v
        | _ => raise(Unsupported("a block leaves " ++ string_of_int(List.length(stack)) ++ " values"))
        }
      | [i, ...rest] =>
        let pop1 = () =>
          switch (stack) {
          | [a, ...s] => (a, s)
          | [] => raise(Unsupported("pop from an empty stack"))
          };
        let pop2 = () =>
          switch (stack) {
          | [b, a, ...s] => (a, b, s)
          | _ => raise(Unsupported("pop two"))
          };
        let rec popn = (n, st, acc) =>
          n == 0 ? (acc, st) : switch (st) {
          | [x, ...s] => popn(n - 1, s, [x, ...acc])
          | [] => raise(Unsupported("pop n"))
          };
        switch (i) {
        | Code.Local(n) =>
          if (n >= d) {
            raise(Unsupported("local out of the frame"));
          };
          go(rest, d, [XSlot(d - 1 - n), ...stack], lets)
        | Code.Env(n) => go(rest, d, [XEnv(n), ...stack], lets)
        | Code.Self => go(rest, d, [XSelf, ...stack], lets)
        | Code.Global(h) => go(rest, d, [XGlobal(h), ...stack], lets)
        | Code.Nat(n) => go(rest, d, [XConst(Value.Nat(n)), ...stack], lets)
        | Code.Bool(b) => go(rest, d, [XConst(Value.Bool(b)), ...stack], lets)
        | Code.Text(t) => go(rest, d, [XConst(Value.Text(t)), ...stack], lets)
        | Code.Nil => go(rest, d, [XConst(Value.List([])), ...stack], lets)
        | Code.TypeV => go(rest, d, [XTypeV, ...stack], lets)
        | Code.Closure(fn, caps, r) =>
          let cs =
            List.map(
              fun
              | Code.SLocal(j) => d - 1 - j
              | Code.SEnv(j) => (-1) - j
              | Code.SSelf => min_int,
              caps,
            );
          go(rest, d, [XClosure(fn, cs, r), ...stack], lets);
        | Code.Apply =>
          let (f, a, s) = pop2();
          go(rest, d, [XApp(f, a), ...s], lets);
        | Code.Prim(o) =>
          let (a, b, s) = pop2();
          go(rest, d, [XPrim(o, a, b), ...s], lets);
        | Code.Cons =>
          let (x, xs, s) = pop2();
          go(rest, d, [XCons(x, xs), ...s], lets);
        | Code.Bind =>
          let (v, s) = pop1();
          if (d + 1 > size^) {
            size := d + 1;
          };
          go(rest, d + 1, [], [(d, v, s), ...lets]);
        | Code.Unbind(n) =>
          let (body, _) = pop1();
          let rec wrap = (n, body, lets) =>
            switch (n, lets) {
            | (0, _) => (body, lets, None)
            | (1, [(slot, v, below), ...more]) => (XLet(slot, v, body), more, Some(below))
            | (n, [(slot, v, _), ...more]) => wrap(n - 1, XLet(slot, v, body), more)
            | _ => raise(Unsupported("unbind past the lets"))
            };
          /* the body sits on the stack as it was when the outermost of these lets was bound */
          let (e, lets2, below) = wrap(n, body, lets);
          switch (below) {
          | Some(below) => go(rest, d - n, [e, ...below], lets2)
          | None => go(rest, d, [e], lets2)
          };
        | Code.If(a, b) =>
          let (c, s) = pop1();
          go(rest, d, [XIf(c, block(a, d), block(b, d)), ...s], lets);
        | Code.ListCase(n, c) =>
          let (sv, s) = pop1();
          go(rest, d, [XListCase(sv, block(n, d), d, block(c, d + 2)), ...s], lets);
        | Code.Record(ls) =>
          let (vs, s) = popn(List.length(ls), stack, []);
          go(rest, d, [XRecord(ls, vs), ...s], lets);
        | Code.Field(l) =>
          let (r, s) = pop1();
          go(rest, d, [XField(r, l), ...s], lets);
        | Code.Inj(l) =>
          let (v, s) = pop1();
          go(rest, d, [XInj(l, v), ...s], lets);
        | Code.Case(arms) =>
          let (sv, s) = pop1();
          go(rest, d, [XCase(sv, d, List.map(((l, b)) => (l, block(b, d + 1)), arms)), ...s], lets);
        | Code.Hole(why) => go(rest, d, [XHole(why), ...stack], lets)
        | Code.ExpectEq(k) =>
          let (a, b, s) = pop2();
          go(rest, d, [XExpectEq(k, a, b), ...s], lets);
        | Code.ExpectBool(k) =>
          let (v, s) = pop1();
          go(rest, d, [XExpectBool(k, v), ...s], lets);
        | Code.Builtin(b, n) =>
          let (args, s) = popn(n, stack, []);
          go(rest, d, [XBuiltin(b, args), ...s], lets);
        | Code.Update(ls) =>
          let (vs, s) = popn(List.length(ls), stack, []);
          switch (s) {
          | [r, ...s] => go(rest, d, [XUpdate(r, ls, vs), ...s], lets)
          | [] => raise(Unsupported("update of nothing"))
          };
        };
      };
    go(is, d, [], []);
  };
  block(is, d0);
};

type frame_ = {
  locals: array(Value.t),
  env: array(Value.t),
  self: Value.t,
};

type pfn = {
  size: int,
  body: frame_ => Value.t,
};

let tail_mark = Value.Indet("\000tail call");
let tail_f = ref(Value.Nat(0));
let tail_a = ref(Value.Nat(0));
let depth = ref(0);
/* nested non-tail calls before giving up to the machine: the OCaml stack
   natively, the JavaScript stack under js_of_ocaml */
let deep_limit = ref(Sys.backend_type == Sys.Other("js_of_ocaml") ? 1200 : 20000);
let cur: ref(option(ctx)) = ref(None);
let dummy = Value.Nat(0);

/* code hashes are uniformly random hex: hash a few characters of one, not all 64 */
module HT =
  Hashtbl.Make({
    type t = string;
    let equal = String.equal;
    let hash = (s: string) =>
      String.length(s) < 8
        ? Hashtbl.hash(s)
        : Char.code(s.[0]) lor (Char.code(s.[1]) lsl 7) lor (Char.code(s.[2]) lsl 14) lor (Char.code(s.[3]) lsl 21)
          lxor Char.code(s.[5]) lxor (Char.code(s.[7]) lsl 3);
  });
let prepared: HT.t(option(array(pfn))) = HT.create(64);
let last_h = ref("");
let last_p: ref(option(array(pfn))) = ref(None);
let prepared_for: ref(cache) = ref(new_cache());

/* record fields in label order: is the list strictly sorted? */
let rec sorted_labels = ls =>
  switch (ls) {
  | [a, ...[b, ..._] as rest] => String.compare(a, b) < 0 && sorted_labels(rest)
  | _ => true
  };

let rec field = (l: string, fs) =>
  switch (fs) {
  | [] => None
  | [(k, v), ...rest] => String.equal(k, l) ? Some(v) : field(l, rest)
  };

let rec compile_ex = (h: Hash.t, tail: bool, e: ex): (frame_ => Value.t) =>
  switch (e) {
  | XSlot(i) => (fr => fr.locals[i])
  | XEnv(i) => (fr => fr.env[i])
  | XSelf => (fr => fr.self)
  | XConst(v) => (_ => v)
  | XTypeV => (_ => Value.TypeV)
  | XHole(why) =>
    let v = Value.Indet(why);
    (_ => v);
  | XGlobal(g) =>
    let cell = ref(None);
    (
      _ =>
        switch (cell^) {
        | Some(v) => v
        | None =>
          let v = global_of(Option.get(cur^), g);
          cell := Some(v);
          v;
        }
    );
  | XClosure(fn, caps, r) =>
    let caps = Array.of_list(caps);
    let n = Array.length(caps);
    (
      fr => {
        let env =
          n == 0
            ? [||]
            : Array.init(n, k => {
                let c = caps[k];
                c == min_int ? fr.self : c >= 0 ? fr.locals[c] : fr.env[(-1) - c];
              });
        Value.Closure({code: h, fn, env, self: r});
      }
    );
  | XApp(f, a) =>
    let cf = compile_ex(h, false, f);
    let ca = compile_ex(h, false, a);
    if (tail) {
      fr => {
        let fv = cf(fr);
        let av = ca(fr);
        tail_f := fv;
        tail_a := av;
        tail_mark;
      };
    } else {
      fr => {
        let fv = cf(fr);
        let av = ca(fr);
        call(fv, av);
      };
    };
  | XPrim(o, a, b) =>
    let ca = compile_ex(h, false, a);
    let cb = compile_ex(h, false, b);
    switch (o) {
    | Prim.Add => (fr => switch (ca(fr), cb(fr)) { | (Value.Nat(x), Value.Nat(y)) => Value.Nat(wrap32(x + y)) | (x, y) => prim(o, x, y) })
    | Prim.Sub => (fr => switch (ca(fr), cb(fr)) { | (Value.Nat(x), Value.Nat(y)) => Value.Nat(wrap32(x - y)) | (x, y) => prim(o, x, y) })
    | Prim.Lt => (fr => switch (ca(fr), cb(fr)) { | (Value.Nat(x), Value.Nat(y)) => Value.Bool(x < y) | (x, y) => prim(o, x, y) })
    | Prim.FAdd => (fr => switch (ca(fr), cb(fr)) { | (Value.Float(x), Value.Float(y)) => Value.Float(x +. y) | (x, y) => prim(o, x, y) })
    | Prim.FSub => (fr => switch (ca(fr), cb(fr)) { | (Value.Float(x), Value.Float(y)) => Value.Float(x -. y) | (x, y) => prim(o, x, y) })
    | Prim.FMul => (fr => switch (ca(fr), cb(fr)) { | (Value.Float(x), Value.Float(y)) => Value.Float(x *. y) | (x, y) => prim(o, x, y) })
    | Prim.FDiv => (fr => switch (ca(fr), cb(fr)) { | (Value.Float(x), Value.Float(y)) => Value.Float(x /. y) | (x, y) => prim(o, x, y) })
    | Prim.FLt => (fr => switch (ca(fr), cb(fr)) { | (Value.Float(x), Value.Float(y)) => Value.Bool(x < y) | (x, y) => prim(o, x, y) })
    | Prim.Eq =>
      (
        fr =>
          switch (ca(fr), cb(fr)) {
          | (Value.Nat(x), Value.Nat(y)) => Value.Bool(x == y)
          | (Value.Bool(x), Value.Bool(y)) => Value.Bool(x == y)
          | (x, y) => prim(o, x, y)
          }
      )
    | _ => (fr => {
              let x = ca(fr);
              prim(o, x, cb(fr));
            })
    };
  | XCons(x, xs) =>
    let cx_ = compile_ex(h, false, x);
    let cxs = compile_ex(h, false, xs);
    (
      fr => {
        let v = cx_(fr);
        switch (cxs(fr)) {
        | Value.List(vs) => Value.List([v, ...vs])
        | Value.Indet(w) => Value.Indet(w)
        | l => Value.Indet(":: onto " ++ Value.show(l))
        };
      }
    );
  | XIf(c, a, b) =>
    let cc = compile_ex(h, false, c);
    let ca = compile_ex(h, tail, a);
    let cb = compile_ex(h, tail, b);
    (
      fr =>
        switch (cc(fr)) {
        | Value.Bool(true) => ca(fr)
        | Value.Bool(false) => cb(fr)
        | Value.Indet(w) => Value.Indet(w)
        | v => Value.Indet("if on " ++ Value.show(v))
        }
    );
  | XListCase(s, n, slot, c) =>
    let cs = compile_ex(h, false, s);
    let cn = compile_ex(h, tail, n);
    let cc = compile_ex(h, tail, c);
    (
      fr =>
        switch (cs(fr)) {
        | Value.List([]) => cn(fr)
        | Value.List([x, ...xs]) =>
          fr.locals[slot] = x;
          fr.locals[slot + 1] = Value.List(xs);
          cc(fr);
        | Value.Indet(w) => Value.Indet(w)
        | v => Value.Indet("list case on " ++ Value.show(v))
        }
    );
  | XRecord(ls, vs) =>
    let cvs = Array.of_list(List.map(compile_ex(h, false), vs));
    let ls_a = Array.of_list(ls);
    let n = Array.length(cvs);
    let sorted = sorted_labels(ls);
    (
      fr => {
        let vals = Array.map(c => c(fr), cvs);
        let rec build = k => k >= n ? [] : [(ls_a[k], vals[k]), ...build(k + 1)];
        sorted ? Value.Record(build(0)) : Value.record(build(0));
      }
    );
  | XField(r, l) =>
    let cr = compile_ex(h, false, r);
    (
      fr =>
        switch (cr(fr)) {
        | Value.Record(fs) =>
          switch (field(l, fs)) {
          | Some(v) => v
          | None => Value.Indet("no field " ++ l)
          }
        | Value.Indet(w) => Value.Indet(w)
        | v => Value.Indet("." ++ l ++ " of " ++ Value.show(v))
        }
    );
  | XInj(l, v) =>
    let cv = compile_ex(h, false, v);
    (fr => Value.Inj(l, cv(fr)));
  | XCase(s, slot, arms) =>
    let cs = compile_ex(h, false, s);
    let arms = List.map(((l, b)) => (l, compile_ex(h, tail, b)), arms);
    let wild = List.assoc_opt("_", arms);
    (
      fr =>
        switch (cs(fr)) {
        | Value.Inj(l, v) as sv =>
          let rec find = arms =>
            switch (arms) {
            | [] =>
              switch (wild) {
              | Some(b) =>
                fr.locals[slot] = sv;
                b(fr);
              | None => Value.Indet("no arm for `" ++ l)
              }
            | [(k, b), ...rest] =>
              if (String.equal(k, l)) {
                fr.locals[slot] = v;
                b(fr);
              } else {
                find(rest);
              }
            };
          find(arms);
        | Value.Indet(w) => Value.Indet(w)
        | v => Value.Indet("case on " ++ Value.show(v))
        }
    );
  | XExpectEq(k, a, b) =>
    let ca = compile_ex(h, false, a);
    let cb = compile_ex(h, false, b);
    (
      fr => {
        let x = ca(fr);
        expect_eq(h, k, x, cb(fr));
      }
    );
  | XExpectBool(k, v) =>
    let cv = compile_ex(h, false, v);
    (fr => expect_bool(h, k, cv(fr)));
  | XBuiltin(b, args) =>
    let cargs = List.map(compile_ex(h, false), args);
    let f = Builtins.resolve(b);
    (fr => f(List.map(c => c(fr), cargs)));
  | XUpdate(r, ls, vs) =>
    let cr = compile_ex(h, false, r);
    let cvs = List.map(compile_ex(h, false), vs);
    (
      fr => {
        let old = cr(fr);
        let news = List.combine(ls, List.map(c => c(fr), cvs));
        switch (old) {
        | Value.Record(fs) when List.for_all(((l, _)) => List.mem_assoc(l, fs), news) =>
          Value.Record(List.map(((l, v)) => (l, switch (List.assoc_opt(l, news)) { | Some(x) => x | None => v }), fs))
        | Value.Record(fs) => Value.record(fs @ news)
        | Value.Indet(w) => Value.Indet(w)
        | v => Value.Indet("update of " ++ Value.show(v))
        };
      }
    );
  | XLet(slot, v, body) =>
    let cv = compile_ex(h, false, v);
    let cb = compile_ex(h, tail, body);
    (
      fr => {
        fr.locals[slot] = cv(fr);
        cb(fr);
      }
    );
  }

/* the functions of a code object, prepared (None: the machine runs it) */
and prepare = (h: Hash.t): option(array(pfn)) => {
  let cx = Option.get(cur^);
  if (prepared_for^ !== cx.cache) {
    HT.reset(prepared);
    prepared_for := cx.cache;
    last_h := "";
  };
  if (h === last_h^) {
    last_p^;
  } else {
  switch (HT.find_opt(prepared, h)) {
  | Some(p) =>
    last_h := h;
    last_p := p;
    p;
  | None =>
    let p =
      switch (cx.code_of(h)) {
      | None => None
      | Some(c) =>
        switch (
          Array.of_list(
            List.map(
              is => {
                let size = ref(1);
                let e = decompile(is, 1, size);
                {size: size^, body: compile_ex(h, true, e)};
              },
              c.Code.fns,
            ),
          )
        ) {
        | fns => Some(fns)
        | exception (Unsupported(_)) => None
        }
      };
    HT.replace(prepared, h, p);
    last_h := h;
    last_p := p;
    p;
  };
  };
}

/* apply f to a; a tail call in f's body comes back here and loops */
and call = (f: Value.t, a: Value.t): Value.t => {
  incr(depth);
  if (depth^ > deep_limit^) {
    raise(Too_deep);
  };
  let v = run_call(f, a);
  decr(depth);
  v;
}
and run_call = (f: Value.t, a: Value.t): Value.t =>
  switch (f) {
  | Value.Closure(cl) =>
    let cx = Option.get(cur^);
    decr(cx.fuel);
    if (cx.fuel^ <= 0) {
      raise(Out_of_fuel);
    };
    switch (prepare(cl.code)) {
    | Some(fns) when cl.fn >= 0 && cl.fn < Array.length(fns) =>
      let p = fns[cl.fn];
      let locals = Array.make(p.size, dummy);
      locals[0] = a;
      let v = p.body({locals, env: cl.env, self: cl.self ? f : dummy});
      v === tail_mark ? run_call(tail_f^, tail_a^) : v;
    | Some(_) => Value.Indet("code " ++ Hash.short(cl.code) ++ " not here")
    | None => raise(Unsupported("not prepared"))
    };
  | Value.Indet(w) => Value.Indet(w)
  | v => Value.Indet("applied " ++ Value.show(v) ++ ", not a function")
  };

/* run fast; if it cannot (too deep, or code it does not prepare), run the
   machine from the start instead, with the fuel it had */
let with_fallback = (cx: ctx, fast: unit => Value.t, slow: unit => Value.t): Value.t => {
  let saved_cur = cur^ and saved_depth = depth^ and fuel = cx.fuel^;
  cur := Some(cx);
  depth := 0;
  let restore = () => {
    cur := saved_cur;
    depth := saved_depth;
  };
  switch (fast()) {
  | v =>
    restore();
    v;
  | exception (Too_deep | Unsupported(_) | Stack_overflow) =>
    restore();
    cx.fuel := fuel;
    slow();
  | exception e =>
    restore();
    raise(e);
  };
};

/* p34/gnome-dig: apply a function value to an argument (the host calls an
   app's update and view this way) */
let apply = (cx: ctx, f: Value.t, arg: Value.t): Value.t =>
  switch (f) {
  | Value.Closure(_) => with_fallback(cx, () => call(f, arg), () => slow_apply(cx, f, arg))
  | Value.Indet(w) => Value.Indet(w)
  | v => Value.Indet("applied " ++ Value.show(v) ++ ", not a function")
  };

/* run a code object's main block */
let run = (cx: ctx, h: Hash.t, c: Code.t): Value.t =>
  with_fallback(
    cx,
    () => {
      let size = ref(0);
      switch (decompile(c.main, 0, size)) {
      | e =>
        let body = compile_ex(h, false, e);
        body({locals: Array.make(max(1, size^), dummy), env: [||], self: dummy});
      | exception (Unsupported(w)) => raise(Unsupported(w))
      };
    },
    () => slow_run(cx, h, c),
  );
