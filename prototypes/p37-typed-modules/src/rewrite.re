/* p36, after phase 7: rewrite a record field everywhere, on the CST.
 *
 * Phase 7's most expensive task changed a card's cost from an Int to a
 * record: 71 hand edits across 33 cards and their tests, one file per turn.
 *
 * rewrite(~field, ~template, text): every record field `field = e` (in a
 * record literal or an update) becomes `field = template`, with each `_` in
 * the template standing for `e`, parenthesised unless it is atomic. Layout is
 * kept: the new value takes the old one's leading layout, and `e` takes the
 * `_`'s. It is syntactic; the command that uses it (`p37 rewrite`) reports,
 * through the checker, what the rewrite fixed and what it broke, so "typed"
 * means checked, not matched on types. */

open Cst;

let rec first_lead = (Node(_, items)): option(list(trivia)) =>
  List.find_map(
    fun
    | P(t)
    | C(t) => Some(t.lead)
    | N(n) => first_lead(n),
    items,
  );

/* the same node with its first token's leading layout replaced */
let rec with_lead = (Node(k, items), lead): t => {
  let go = items =>
    switch (items) {
    | [] => []
    | [P(t), ...rest] => [P({...t, lead}), ...rest]
    | [C(t), ...rest] => [C({...t, lead}), ...rest]
    | [N(n), ...rest] => [N(with_lead(n, lead)), ...rest]
    };
  Node(k, go(items));
};

let atomic = ["var", "nat", "text", "bool", "record", "list", "paren", "proj", "inj", "hole", "update", "qctor"];

/* the template with each `_` filled by `e` */
let fill = (template: t, e: t): t => {
  let Node(ek, _) = e;
  let e = List.mem(ek, atomic) ? e : Node("paren", [P({lead: [], text: "("}), N(with_lead(e, [])), P({lead: [], text: ")"})]);
  let rec go = (Node(k, items)) =>
    switch (k, items) {
    | ("var", [C(t)]) when t.text == "_" => with_lead(e, t.lead)
    | _ => Node(k, List.map(fun | N(m) => N(go(m)) | it => it, items))
    };
  go(template);
};

/* rewrite every `field = e` below `n`; the count of rewrites */
let fields = (~field, ~template: t, n: t): (t, int) => {
  let count = ref(0);
  let rec go = (Node(k, items)) =>
    switch (k, items) {
    | ("field", [C(x), eq, N(e)]) when x.text == field =>
      incr(count);
      let e = go(e);
      Node(k, [C(x), eq, N(with_lead(fill(template, e), Option.value(first_lead(e), ~default=[])))]);
    | _ => Node(k, List.map(fun | N(m) => N(go(m)) | it => it, items))
    };
  let n = go(n);
  (n, count^);
};

/* on a term's text: the rewritten text and how many fields, if any */
let text = (~field, ~template: string, s: string): option((string, int)) =>
  switch (Syntax.parse(template), Syntax.parse(s)) {
  | (Ok(tp), Ok(r)) =>
    switch (fields(~field, ~template=tp.body, r.body)) {
    | (_, 0) => None
    | (body, n) =>
      let out = print({...r, body});
      switch (Syntax.parse(out)) {
      | Ok(_) => Some((out, n))
      | Error(_) => None
      };
    }
  | _ => None
  | exception _ => None
  };
