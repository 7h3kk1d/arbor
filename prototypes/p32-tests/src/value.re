/* Values — what the VM computes, stored at the value level.
 *
 * Records and modules are both label maps at run time (sorted by label), so
 * width subtyping and sealing need no coercion. A closure is a function of
 * a code object (by hash) and the values it captured; a recursive closure
 * (`let rec`) refers to itself through `self` rather than through its own
 * environment, so a value never contains itself and always hashes.
 *
 * `Indet(why)` is an indeterminate value (Hazel's word): the result of
 * reaching a hole or a marked term. It propagates through strict operations
 * and is shown, not raised. */

type t =
  | Nat(int)
  | Bool(bool)
  | Text(string)
  | List(list(t))
  | Record(list((string, t)))
  | Inj(string, t)
  | Closure(closure)
  | Indet(string)
and closure = {
  code: Hash.t,
  fn: int,
  env: array(t),
  self: bool,
};

let rec put = (p: Hash.token => unit, v: t): unit =>
  switch (v) {
  | Nat(n) =>
    p(Tag(0));
    p(Nat(n));
  | Bool(b) =>
    p(Tag(1));
    p(Tag(b ? 1 : 0));
  | Text(s) =>
    p(Tag(2));
    p(Text(s));
  | List(vs) =>
    p(Tag(3));
    p(Nat(List.length(vs)));
    List.iter(put(p), vs);
  | Record(fs) =>
    p(Tag(4));
    p(Nat(List.length(fs)));
    List.iter(
      ((l, v)) => {
        p(Text(l));
        put(p, v);
      },
      fs,
    );
  | Inj(l, v) =>
    p(Tag(5));
    p(Text(l));
    put(p, v);
  | Closure({code, fn, env, self}) =>
    p(Tag(6));
    p(Hashed(code));
    p(Nat(fn));
    p(Tag(self ? 1 : 0));
    p(Nat(Array.length(env)));
    Array.iter(put(p), env);
  | Indet(why) =>
    p(Tag(7));
    p(Text(why));
  };

let rec show = (v: t): string =>
  switch (v) {
  | Nat(n) => string_of_int(n)
  | Bool(b) => b ? "true" : "false"
  | Text(s) => "\"" ++ String.escaped(s) ++ "\""
  | List(vs) => "[" ++ String.concat(", ", List.map(show, vs)) ++ "]"
  | Record([]) => "{}"
  | Record(fs) => "{" ++ String.concat(", ", List.map(((l, v)) => l ++ " = " ++ show(v), fs)) ++ "}"
  | Inj(l, v) => "`" ++ l ++ " " ++ show_atom(v)
  | Closure(_) => "<fn>"
  | Indet(why) => "?(" ++ why ++ ")"
  }
and show_atom = v =>
  switch (v) {
  | Inj(_) => "(" ++ show(v) ++ ")"
  | _ => show(v)
  };

/* the first indeterminate part of a value, if any */
let rec indet = (v: t): option(string) =>
  switch (v) {
  | Indet(why) => Some(why)
  | List(vs) => List.fold_left((acc, v) => acc == None ? indet(v) : acc, None, vs)
  | Record(fs) => List.fold_left((acc, (_, v)) => acc == None ? indet(v) : acc, None, fs)
  | Inj(_, v) => indet(v)
  | _ => None
  };

let record = (fs: list((string, t))): t => {
  /* last binding of a label wins, as in the source */
  let dedup =
    List.fold_left((acc, (l, v)) => [(l, v), ...List.remove_assoc(l, acc)], [], fs);
  Record(List.sort(((a, _), (b, _)) => String.compare(a, b), dedup));
};

/* p31: `==` on any value that has no function in it: Ok(equal), or
   Error(why) for a closure or an indeterminate part */
let rec equal = (a: t, b: t): result(bool, string) =>
  switch (a, b) {
  | (Indet(w), _)
  | (_, Indet(w)) => Error(w)
  | (Closure(_), _)
  | (_, Closure(_)) => Error("(==) on functions")
  | (Nat(x), Nat(y)) => Ok(x == y)
  | (Bool(x), Bool(y)) => Ok(x == y)
  | (Text(x), Text(y)) => Ok(x == y)
  | (Inj(l, x), Inj(m, y)) => l == m ? equal(x, y) : Ok(false)
  | (List(xs), List(ys)) =>
    List.length(xs) != List.length(ys) ? Ok(false) : all(List.combine(xs, ys))
  | (Record(xs), Record(ys)) =>
    List.map(fst, xs) != List.map(fst, ys) ? Ok(false) : all(List.combine(List.map(snd, xs), List.map(snd, ys)))
  | _ => Ok(false)
  }
and all = pairs =>
  List.fold_left(
    (acc, (x, y)) =>
      switch (acc) {
      | Ok(true) => equal(x, y)
      | other => other
      },
    Ok(true),
    pairs,
  );
