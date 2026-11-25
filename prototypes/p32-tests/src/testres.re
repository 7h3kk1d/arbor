/* p32: a test's result, as stored at the test level.
 *
 * A test is a closed term whose type is `Test` or `[Test]`; its value is
 * one check or a list of them (`Value.Check`). The result is a function of
 * the test's typed hash alone (checking, compiling and running are), so it
 * is computed once per hash and every later look is a cache hit: a result
 * changes only when the test, or something it uses, changes.
 *
 *   pass           every check held (and there was at least one)
 *   fail           some check did not hold
 *   indeterminate  none failed, but some could not be decided: a side
 *                  reached a hole or a mark, or the test's value itself is
 *                  indeterminate
 *   broken         the test cannot be trusted or did not run: it has type
 *                  errors (marks), ran out of fuel, or made no checks
 *
 * Broken wins over fail: a marked test's checks are still kept, so a
 * report can show them, but its outcome does not count them. */

type outcome =
  | Pass
  | Fail
  | Indeterminate
  | Broken;

type t = {
  outcome,
  checks: list(Value.check),
  note: option(string) /* why it is broken or indeterminate, when that is about the whole test */
};

let outcome_name =
  fun
  | Pass => "pass"
  | Fail => "fail"
  | Indeterminate => "indeterminate"
  | Broken => "broken";

let outcome_tag =
  fun
  | Pass => 0
  | Fail => 1
  | Indeterminate => 2
  | Broken => 3;

let glyph =
  fun
  | Pass => "✓"
  | Fail => "✗"
  | Indeterminate => "?"
  | Broken => "⚠";

let put = (p: Hash.token => unit, r: t) => {
  p(Tag(outcome_tag(r.outcome)));
  p(Nat(List.length(r.checks)));
  List.iter(c => Value.put(p, Value.Check(c)), r.checks);
  p(Text(Option.value(r.note, ~default="")));
};

let passed = (c: Value.check) => c.ok == Some(true);
let failed = (c: Value.check) => c.ok == Some(false);
let undecided = (c: Value.check) => c.ok == None;

let show = (r: t): string =>
  outcome_name(r.outcome)
  ++ (
    r.checks == []
      ? ""
      : Printf.sprintf(
          " (%d/%d checks)",
          List.length(List.filter(passed, r.checks)),
          List.length(r.checks),
        )
  )
  ++ Option.fold(~none="", ~some=n => ": " ++ n, r.note);

/* The checks a test's value holds, in order. An indeterminate element of a
   list of checks is a check that could not be decided. */
let checks_of = (v: Value.t): option(list(Value.check)) => {
  let undecided_el = (i, why): Value.check => {
    code: "",
    site: (-1) - i,
    ok: None,
    actual: Value.Indet(why),
    expected: None,
    why: Some(why),
  };
  switch (v) {
  | Value.Check(c) => Some([c])
  | Value.List(vs) =>
    let rec go = (i, acc, vs) =>
      switch (vs) {
      | [] => Some(List.rev(acc))
      | [Value.Check(c), ...rest] => go(i + 1, [c, ...acc], rest)
      | [Value.Indet(w), ...rest] => go(i + 1, [undecided_el(i, w), ...acc], rest)
      | [_, ..._] => None
      };
    go(0, [], vs);
  | _ => None
  };
};

/* The result of a test, given whether it has type errors (the first one's
   message) and its value (or why it has none). */
let make = (~marked: option(string), value: result(Value.t, string)): t =>
  switch (value) {
  | Error(why) => {outcome: Broken, checks: [], note: Some(why)}
  | Ok(v) =>
    let (checks, whole) =
      switch (checks_of(v), v) {
      | (Some(cs), _) => (cs, None)
      | (None, Value.Indet(w)) => ([], Some(w))
      | (None, v) => ([], Some("not a test value: " ++ Value.show(v)))
      };
    switch (marked) {
    | Some(m) => {outcome: Broken, checks, note: Some("type error: " ++ m)}
    | None =>
      if (List.exists(failed, checks)) {
        {outcome: Fail, checks, note: None};
      } else if (whole != None) {
        {outcome: Indeterminate, checks, note: whole};
      } else if (List.exists(undecided, checks)) {
        {outcome: Indeterminate, checks, note: None};
      } else if (checks == []) {
        {outcome: Broken, checks, note: Some("no checks ran")};
      } else {
        {outcome: Pass, checks, note: None};
      }
    };
  };
