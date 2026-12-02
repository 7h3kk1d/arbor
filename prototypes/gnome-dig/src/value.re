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
  | Float(float) /* after phase 8 */
  | Floats(Parr.t(float)) /* gnome-dig: persistent arrays (Parr) */
  /* gnome-dig: a value that lives in a compiled module (a message, a closure), held by the host
     as it is; only passed back. Never stored, never hashed. */
  | Foreign(Obj.t)
  | Ints(Parr.t(int))
  | Bool(bool)
  | Text(string)
  | List(list(t))
  | Record(list((string, t)))
  | Inj(string, t)
  | Closure(closure)
  | Indet(string)
  | Check(check) /* p32: what `expect` made */
  | TypeV /* p33: what a type declaration entry evaluates to */
and closure = {
  code: Hash.t,
  fn: int,
  env: array(t),
  self: bool,
}
/* p32: one check. `code` is the code object of the term the `expect` is
   written in and `site` its number there, so a report can quote it; `ok`
   is None when the check could not be decided (a side is indeterminate, or
   a Bool check got something else), with `why`. */
and check = {
  code: Hash.t,
  site: int,
  ok: option(bool),
  actual: t,
  expected: option(t),
  why: option(string),
};

let rec put = (p: Hash.token => unit, v: t): unit =>
  switch (v) {
  | Nat(n) =>
    p(Tag(0));
    p(Nat(n));
  /* by its bit pattern, one canonical NaN: the same hash everywhere */
  | Float(x) =>
    p(Tag(10));
    List.iter(b => p(Tag(b)), Flt.bytes(x));
  /* gnome-dig: an array by its length and every element (hashed only when asked) */
  | Foreign(_) => p(Tag(42)) /* not hashed: it is never stored */
  | Floats(a) =>
    p(Tag(40));
    p(Nat(Parr.length(a)));
    Parr.iter(x => List.iter(b => p(Tag(b)), Flt.bytes(x)), a);
  | Ints(a) =>
    p(Tag(41));
    p(Nat(Parr.length(a)));
    Parr.iter(x => p(Nat(x)), a);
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
  | TypeV => p(Tag(9))
  | Check({code, site, ok, actual, expected, why}) =>
    p(Tag(8));
    p(Hashed(code));
    p(Nat(site));
    p(Tag(switch (ok) { | None => 0 | Some(false) => 1 | Some(true) => 2 }));
    put(p, actual);
    switch (expected) {
    | None => p(Tag(0))
    | Some(e) =>
      p(Tag(1));
      put(p, e);
    };
    p(Text(Option.value(why, ~default="")));
  };

let rec show = (v: t): string =>
  switch (v) {
  | Nat(n) => string_of_int(n)
  | Float(x) => Flt.show(x)
  | Floats(a) => show_arr("floats", Flt.show, a)
  | Foreign(_) => "‹compiled›"
  | Ints(a) => show_arr("ints", string_of_int, a)
  | Bool(b) => b ? "true" : "false"
  | Text(s) => "\"" ++ String.escaped(s) ++ "\""
  | List(vs) => "[" ++ String.concat(", ", List.map(show, vs)) ++ "]"
  | Record([]) => "{}"
  | Record(fs) => "{" ++ String.concat(", ", List.map(((l, v)) => l ++ " = " ++ show(v), fs)) ++ "}"
  | Inj(l, v) => "`" ++ l ++ " " ++ show_atom(v)
  | Closure(_) => "<fn>"
  | Indet(why) => "?(" ++ why ++ ")"
  | Check(c) => show_check(c)
  | TypeV => "‹a type›"
  }
and show_arr: 'a. (string, 'a => string, Parr.t('a)) => string =
  (what, f, a) => {
    let first = List.filteri((i, _) => i < 6, Parr.to_list({...a, chunks: Array.sub(a.chunks, 0, min(1, Array.length(a.chunks)))}));
    "‹" ++ what ++ " " ++ string_of_int(Parr.length(a)) ++ ": " ++ String.concat(", ", List.map(f, first)) ++ (Parr.length(a) > 6 ? ", …›" : "›");
  }
and show_check = c =>
  switch (c.ok, c.expected) {
  | (Some(true), _) => "✓"
  | (Some(false), Some(e)) => "✗ " ++ show(c.actual) ++ " ≠ " ++ show(e)
  | (Some(false), None) => "✗ false"
  | (None, _) => "?(" ++ Option.value(c.why, ~default="undecided") ++ ")"
  }
and show_atom = v =>
  switch (v) {
  | Inj(_) => "(" ++ show(v) ++ ")"
  | _ => show(v)
  };

let is_indet =
  fun
  | Indet(_) => true
  | _ => false;

/* the first indeterminate part of a value, if any */
let rec indet = (v: t): option(string) =>
  switch (v) {
  | Indet(why) => Some(why)
  | List(vs) => List.fold_left((acc, v) => acc == None ? indet(v) : acc, None, vs)
  | Record(fs) => List.fold_left((acc, (_, v)) => acc == None ? indet(v) : acc, None, fs)
  | Inj(_, v) => indet(v)
  | _ => None
  };

/* gnome-dig: labels already strictly in order (as the compiler and a
   constructor's fields usually give them) need no dedup or sort */
let rec strictly_sorted = (fs: list((string, t))) =>
  switch (fs) {
  | [(a, _), ...[(b, _), ..._] as rest] => String.compare(a, b) < 0 && strictly_sorted(rest)
  | _ => true
  };

let rec record = (fs: list((string, t))): t =>
  strictly_sorted(fs) ? Record(fs) : record_slow(fs)
and record_slow = (fs: list((string, t))): t => {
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
  | (Check(x), Check(y)) =>
    x.site != y.site || x.ok != y.ok
      ? Ok(false)
      : switch (equal(x.actual, y.actual), x.expected, y.expected) {
        | (Ok(true), None, None) => Ok(true)
        | (Ok(true), Some(a), Some(b)) => equal(a, b)
        | (Ok(true), _, _) => Ok(false)
        | (other, _, _) => other
        }
  | (Nat(x), Nat(y)) => Ok(x == y)
  /* equal when the bits are (one NaN): what hashes alike is equal */
  | (Float(x), Float(y)) => Ok(Flt.same(x, y))
  | (Floats(x), Floats(y)) => Ok(Parr.for_all2(Flt.same, x, y))
  | (Foreign(x), Foreign(y)) => Ok(x === y)
  | (Ints(x), Ints(y)) => Ok(Parr.for_all2((==), x, y))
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
