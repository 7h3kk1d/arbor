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

/* ---- p37, after phase 10: rewrite a type wherever it is written ---------- */

/* Phase 10's editors: a field added to the model record broke every test
   that spelled the record out (about 15 files in csvedit). `types(~from,
   ~to_, text)` replaces every type in the term equal to `from`, compared
   without layout or parentheses and with record fields in any order, by
   `to_` (parenthesised unless atomic), keeping the old one's leading
   layout. Checked like `fields`: the command reports what it fixed and
   broke. */

let type_kinds = ["tname", "tpath", "tcon", "tapp", "tarrow", "tforall", "tlist", "trecord", "tvariant", "tparen", "tunknown", "tsig"];
let atomic_types = ["tname", "tpath", "tlist", "trecord", "tvariant", "tparen", "tunknown", "tsig"];

let rec canon = (Node(k, items) as n): string =>
  switch (k, items) {
  | ("tparen", [_, N(inner), _]) => canon(inner)
  | ("trecord", _) =>
    "{"
    ++ String.concat(
         ",",
         List.sort(
           compare,
           List.filter_map(
             fun
             | N(f) => Some(canon(f))
             | _ => None,
             items,
           ),
         ),
       )
    ++ "}"
  | _ =>
    ignore(n);
    k
    ++ "("
    ++ String.concat(
         " ",
         List.map(
           fun
           | P(t)
           | C(t) => t.text
           | N(m) => canon(m),
           items,
         ),
       )
    ++ ")"
  };

/* a type, from its text */
let parse_type = (s: string): option(t) =>
  switch (Syntax.parse("(? : " ++ s ++ ")")) {
  | Ok({body: Node("asc", [_, _, _, N(ty), _]), _}) => Some(ty)
  | _ => None
  | exception _ => None
  };

let types_in = (~from: t, ~to_: t, n: t): (t, int) => {
  let key = canon(from);
  let Node(tk, _) = to_;
  let repl = List.mem(tk, atomic_types) ? to_ : Node("tparen", [P({lead: [], text: "("}), N(with_lead(to_, [])), P({lead: [], text: ")"})]);
  let count = ref(0);
  let rec go = (Node(k, items) as m) =>
    if (List.mem(k, type_kinds) && canon(m) == key) {
      incr(count);
      with_lead(repl, Option.value(first_lead(m), ~default=[]));
    } else {
      Node(k, List.map(fun | N(c) => N(go(c)) | it => it, items));
    };
  let n = go(n);
  (n, count^);
};

let types = (~from: string, ~to_: string, s: string): option((string, int)) =>
  switch (parse_type(from), parse_type(to_), Syntax.parse(s)) {
  | (Some(f), Some(t), Ok(r)) =>
    switch (types_in(~from=f, ~to_=t, r.body)) {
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

/* ---- p37, after phase 11: add a field to every record of a type ---------- */

/* Phase 11: a field added to a record type (csv/Table gained `name`, the
   editors' models gained one per task) was added by hand to every record
   literal of the type, in every package. `add_field(~labels, ~field,
   ~default, text)`: every record literal whose labels are exactly `labels`
   (the type's, without `field`) gains `field = default`, after its last
   field, laid out as that field is. Matched by labels, not types: the
   command checks the result and reports what it fixed and broke. */

let labels_of = (Node(_, items)): list(string) =>
  List.filter_map(
    fun
    | N(Node("field", [C(x), ..._])) => Some(x.text)
    | _ => None,
    items,
  );

let add_field_in = (~labels, ~field, ~default: t, n: t): (t, int) => {
  let want = List.sort(compare, labels);
  let count = ref(0);
  let rec go = (Node(k, items)) => {
    let items = List.map(fun | N(c) => N(go(c)) | it => it, items);
    if (k == "record" && want != [] && List.sort(compare, labels_of(Node(k, items))) == want) {
      incr(count);
      let fields = List.filter_map(fun | N(Node("field", _) as f) => Some(f) | _ => None, items);
      let last = List.nth(fields, List.length(fields) - 1);
      let lead =
        switch (first_lead(last)) {
        | Some(l) when List.exists(fun | Ws(s) => String.contains(s, '\n') | _ => false, l) =>
          List.filter(fun | Ws(_) => true | _ => false, l)
        | _ => [Ws(" ")]
        };
      let f = Node("field", [C({lead, text: field}), P({lead: [Ws(" ")], text: "="}), N(with_lead(default, [Ws(" ")]))]);
      let n = List.length(items);
      let (body, close) = (List.filteri((i, _) => i < n - 1, items), List.nth(items, n - 1));
      Node(k, body @ [P({lead: [], text: ","}), N(f), close]);
    } else {
      Node(k, items);
    };
  };
  let n = go(n);
  (n, count^);
};

let add_field = (~labels, ~field, ~default: string, s: string): option((string, int)) =>
  switch (Syntax.parse(default), Syntax.parse(s)) {
  | (Ok(d), Ok(r)) =>
    switch (add_field_in(~labels, ~field, ~default=d.body, r.body)) {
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
