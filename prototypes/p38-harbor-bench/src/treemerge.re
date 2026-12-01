/* p36, after phase 6: a three-way merge below the term, over the CST.
 *
 * Phase 6: two balance passes edited different lines of one test and still
 * conflicted on the whole term ("a git line merge would have combined
 * these cleanly"), and every card proposal conflicted on a test whose
 * check list and an inner list of names both grew. A term is the unit of
 * identity, but nothing says it must be the unit of merging.
 *
 * merge(base, ours, theirs), on nodes, compared without trivia:
 *   - where the two sides agree, or only one changed, take that;
 *   - where both changed a node of the same kind and shape, merge its
 *     children pairwise (a token both sides changed differently is a
 *     conflict);
 *   - a sequence (a list, a record, a case's arms, …) merges its base items
 *     in place, position by position, then appends ours' new items and then
 *     theirs' (an item both added is kept once). A side that moved or removed
 *     a base item is a conflict, not a guess;
 *   - anything else is a conflict, and the whole term stays one.
 * The result must parse. Layout and comments come from the side each piece
 * was taken from, ours where both agree. Ours first: the merged items land
 * after everything we had (phase 6). Like a line merge, this is textual:
 * whether the merged term still types is for the merge's report to say. */

open Cst;

let rec bare = (Node(k, items)) =>
  Node(
    k,
    List.map(
      fun
      | P(t) => P({...t, lead: []})
      | C(t) => C({...t, lead: []})
      | N(n) => N(bare(n)),
      items,
    ),
  );

let key = (n: t): string => {
  let b = Buffer.create(64);
  print_into(b, bare(n));
  Buffer.contents(b);
};

/* as written, layout included: a change of layout is a change */
let full = (n: t): string => {
  let b = Buffer.create(64);
  print_into(b, n);
  Buffer.contents(b);
};

/* three-way on anything comparable */
let pick = (b, o, x) => o == x || x == b ? Some(o) : o == b ? Some(x) : None;

/* a token: its layout and its text merge apart (one side's reformatting
   and the other's new value combine) */
/* p37, after phase 11: comments merge more finely than the layout as a
   whole (phase 11: every proposal extended jsonedit's one-line doc comment
   on Model, and every merge conflicted there). Both sides extended the same
   comment lines at their ends: base, ours' additions, theirs'. Both added
   whole comment lines after the base's: ours', then theirs'. Else a conflict. */
let starts = (p, s) => String.length(s) >= String.length(p) && String.sub(s, 0, String.length(p)) == p;
let rest_of = (p, s) => String.sub(s, String.length(p), String.length(s) - String.length(p));

let merge_lead = (b: list(trivia), o: list(trivia), x: list(trivia)): option(list(trivia)) => {
  let comments = l => List.filter_map(fun | Comment(c) => Some(c) | _ => None, l);
  let (cb, co, cx) = (comments(b), comments(o), comments(x));
  let nb = List.length(cb);
  if (co == cb || cx == cb) {
    /* one side's comments unchanged: the clash is in the spacing (a
       conflict, as before) */
    None;
  } else if (nb == List.length(co) && nb == List.length(cx)) {
    /* line by line: unchanged, one side's, or both appended to its end */
    let merged =
      List.map2(
        (bl, (ol, xl)) =>
          if (ol == xl || xl == bl) {
            Some(ol);
          } else if (ol == bl) {
            Some(xl);
          } else if (starts(bl, ol) && starts(bl, xl)) {
            Some(bl ++ rest_of(bl, ol) ++ rest_of(bl, xl));
          } else {
            None;
          },
        cb,
        List.combine(co, cx),
      );
    if (List.mem(None, merged)) {
      None;
    } else {
      /* ours' layout, its comments replaced in order */
      let ms = ref(List.map(Option.get, merged));
      Some(
        List.map(
          fun
          | Comment(_) => {
              let c = List.hd(ms^);
              ms := List.tl(ms^);
              Comment(c);
            }
          | t => t,
          o,
        ),
      );
    };
  } else {
    let prefix = (p, l) => List.length(l) >= List.length(p) && List.filteri((i, _) => i < List.length(p), l) == p;
    if (prefix(cb, co) && prefix(cb, cx)) {
      /* the items after the k-th comment of l, and l's trailing layout */
      let after_k = (k, l) => {
        let rec go = (seen, l) =>
          switch (l) {
          | [] => []
          | [Comment(_) as c, ...rest] => seen + 1 > k ? [c, ...rest] : go(seen + 1, rest)
          | [w, ...rest] => seen >= k ? [w, ...rest] : go(seen, rest)
          };
        go(0, l);
      };
      let rec split_tail = l =>
        switch (List.rev(l)) {
        | [Ws(_) as w, ...r] =>
          let (body, tail) = split_tail(List.rev(r));
          (body, tail @ [w]);
        | _ => (l, [])
        };
      let (ob, otail) = split_tail(o);
      let (xextra, _) = split_tail(after_k(nb, x));
      Some(ob @ xextra @ otail);
    } else {
      None;
    };
  };
};

let token = (b: token, o: token, x: token): option(token) =>
  switch (pick(b.lead, o.lead, x.lead), pick(b.text, o.text, x.text)) {
  | (Some(lead), Some(text)) => Some({lead, text})
  | (None, Some(text)) => Option.map(lead => {lead, text}, merge_lead(b.lead, o.lead, x.lead))
  | _ => None
  };

/* node kinds whose N children are a sequence that may grow */
let sequences = ["list", "record", "trecord", "tvariant", "case", "struct", "tsig", "decl"];

let elements = (Node(_, items)): list(t) =>
  List.filter_map(
    fun
    | N(m) => Some(m)
    | _ => None,
    items,
  );

let index_of = (x, l) => {
  let rec go = (i, l) =>
    switch (l) {
    | [] => None
    | [y, ...r] => y == x ? Some(i) : go(i + 1, r)
    };
  go(0, l);
};

/* p37, phase 10: kinds whose members are unordered (a struct's, a sig's,
   a record's fields), so two sides adding members anywhere is a union */
let unordered = ["struct", "tsig", "record", "trecord", "decl", "case"];

/* how many leading children are not members (a case's scrutinee, a
   declaration's parameters), and whether a closing token ends the node */
let layout =
  fun
  | "case" => (1, true)
  | "decl" => (1, false)
  | _ => (0, true);

let kind_of = (Node(k, _)) => k;

/* a member's name: `type t` for a type member, else its label */
let member_name = (Node(k, items)): option(string) => {
  let texts =
    List.filter_map(
      fun
      | C(t) => Some(t.text)
      | _ => None,
      items,
    );
  switch (k, texts, items) {
  | ("mtype" | "smanifest" | "sopaque", [x, ..._], _) => Some("type " ++ x)
  | (("field" | "mval" | "sval" | "tfield" | "ctor" | "arm_tag"), [x, ..._], _) => Some(x)
  /* a case arm: the constructor it matches */
  | ("arm_ctor", _, [N(Node("qctor", qs)), ..._]) =>
    List.fold_left((acc, it) => switch (it) { | C(t) => Some(t.text) | _ => acc }, None, qs)
  | ("arm_ctor", [x, ..._], _) => Some(x)
  | ("arm_any", _, _) => Some("_")
  | ("arm_nil", _, _) => Some("[]")
  | ("arm_cons", _, _) => Some("::")
  | _ => None
  };
};

let rec merge = (b: t, o: t, x: t): option(t) => {
  let (kb, ko, kx) = (full(b), full(o), full(x));
  if (ko == kx) {
    Some(o);
  } else if (ko == kb) {
    Some(x);
  } else if (kx == kb) {
    Some(o);
  } else {
    let (Node(nb, ib), Node(no, io), Node(nx, ix)) = (b, o, x);
    if (nb != no || nb != nx) {
      None;
    } else if (List.mem(nb, sequences)) {
      sequence(b, o, x);
    } else if (List.length(ib) == List.length(io) && List.length(ib) == List.length(ix)) {
      children(nb, ib, io, ix);
    } else {
      None;
    };
  };
}

/* same shape: child by child */
and children = (kind, ib, io, ix): option(t) => {
  let rec go = (ib, io, ix, acc) =>
    switch (ib, io, ix) {
    | ([], [], []) => Some(Node(kind, List.rev(acc)))
    | ([b, ...rb], [o, ...ro], [x, ...rx]) =>
      let m =
        switch (b, o, x) {
        | (N(b), N(o), N(x)) => Option.map(n => N(n), merge(b, o, x))
        | (P(b), P(o), P(x)) => Option.map(t => P(t), token(b, o, x))
        | (C(b), C(o), C(x)) => Option.map(t => C(t), token(b, o, x))
        | _ => None
        };
      switch (m) {
      | Some(i) => go(rb, ro, rx, [i, ...acc])
      | None => None
      };
    | _ => None
    };
  go(ib, io, ix, []);
}

/* a sequence: base items merged in place, then ours' and theirs' new ones */
and sequence = (b: t, o: t, x: t): option(t) => {
  let (eb, eo, ex) = (elements(b), elements(o), elements(x));
  let n = List.length(eb);
  let kb = List.map(key, eb);
  /* each side keeps the base items in their places (it may change them,
     not move or drop them) and only adds after them */
  let aligned = es =>
    List.length(es) >= n
    && List.for_all(
         ((i, e)) =>
           switch (index_of(key(e), kb)) {
           | Some(j) => j == i
           | None => true
           },
         List.mapi((i, e) => (i, e), es),
       );
  let (fixed, _) = layout(kind_of(b));
  let named = n => List.length(elements(n)) >= fixed && List.for_all(e => member_name(e) != None, List.filteri((i, _) => i >= fixed, elements(n)));
  if (List.mem(kind_of(b), unordered) && named(b) && named(o) && named(x)) {
    members(b, o, x);
  } else if (!aligned(eo) || !aligned(ex)) {
    None;
  } else {
    let merged =
      List.mapi(
        (i, e) => merge(e, List.nth(eo, i), List.nth(ex, i)),
        eb,
      );
    if (List.mem(None, merged)) {
      None;
    } else {
      let merged = List.map(Option.get, merged);
      let Node(kind, io) = o;
      /* ours' items, its base elements replaced by the merged ones */
      let j = ref(0);
      let io =
        List.map(
          fun
          | N(m) => {
              let i = j^;
              incr(j);
              i < n ? N(List.nth(merged, i)) : N(m);
            }
          | it => it,
          io,
        );
      /* theirs' new items, unless ours added the same */
      let ko = List.map(key, eo);
      let fresh =
        List.fold_left(
          (acc, e) => List.mem(key(e), ko) || List.exists(a => key(a) == key(e), acc) ? acc : acc @ [e],
          [],
          List.filteri((i, _) => i >= n, ex),
        );
      if (fresh == []) {
        Some(Node(kind, io));
      } else {
        /* the separator between items, as ours (or theirs) writes it */
        let sep = items =>
          List.find_map(
            fun
            | P(t) when t.text == "," || t.text == "|" || t.text == ";" => Some(t)
            | _ => None,
            items,
          );
        let Node(_, ixs) = x;
        switch (sep(io), sep(ixs)) {
        | (None, None) when eo != [] => None
        | (s1, s2) =>
          let s = Option.value(s1, ~default=Option.value(s2, ~default={lead: [], text: ","}));
          let len = List.length(io);
          let (inner, close) = (List.filteri((i, _) => i < len - 1, io), List.nth(io, len - 1));
          let added = List.concat(List.mapi((i, e) => eo != [] || i > 0 ? [P(s), N(e)] : [N(e)], fresh));
          Some(Node(kind, inner @ added @ [close]));
        };
      };
    };
  };
}

/* unordered members, merged by name: a member both kept is merged; one a
   side removed while the other left it alone is dropped; members either
   side added are kept (ours in ours' order, then theirs'). Two different
   members added under one name, or a removed member the other side
   changed, is a conflict. Laid out as ours: its opening and closing tokens
   and separator, each member with its own leading layout. */
and members = (b: t, o: t, x: t): option(t) => {
  let (fixed, closed) = layout(kind_of(b));
  let split = n => {
    let es = elements(n);
    (List.filteri((i, _) => i < fixed, es), List.filteri((i, _) => i >= fixed, es));
  };
  let ((fb, mb), (fo, mo), (fx, mx)) = (split(b), split(o), split(x));
  /* the leading children merge as any node */
  let fixed_merged = List.map2((b, (o, x)) => merge(b, o, x), fb, List.combine(fo, fx));
  let named = es => List.map(e => (Option.get(member_name(e)), e), es);
  let (nb, no, nx) = (named(mb), named(mo), named(mx));
  let get = (k, l) => List.assoc_opt(k, l);
  let base_keys = List.map(fst, nb);
  let merged_base = k => {
    let eb = Option.get(get(k, nb));
    switch (get(k, no), get(k, nx)) {
    | (Some(eo), Some(ex)) => Option.map(m => Some(m), merge(eb, eo, ex))
    | (None, Some(ex)) => full(ex) == full(eb) ? Some(None) : None
    | (Some(eo), None) => full(eo) == full(eb) ? Some(None) : None
    | (None, None) => Some(None)
    };
  };
  let ours = List.map(((k, eo)) => List.mem(k, base_keys) ? merged_base(k) : Some(Some(eo)), no);
  let theirs_new = List.filter(((k, _)) => !List.mem(k, base_keys) && get(k, no) == None, nx);
  let clash =
    List.exists(
      ((k, ex)) =>
        !List.mem(k, base_keys)
        && (
          switch (get(k, no)) {
          | Some(eo) => key(eo) != key(ex)
          | None => false
          }
        ),
      nx,
    );
  if (clash || List.mem(None, ours) || List.mem(None, fixed_merged)) {
    None;
  } else {
    let kept = List.filter_map(Option.get, ours);
    let added = List.map(snd, theirs_new);
    /* a case's catch-all stays last, so it shadows nothing new */
    let result =
      switch (List.rev(kept)) {
      | [last, ...rest] when member_name(last) == Some("_") => List.rev(rest) @ added @ [last]
      | _ => kept @ added
      };
    let Node(kind, io) = o;
    let Node(_, ixs) = x;
    let sep = items =>
      List.find_map(
        fun
        | P(t) when t.text == "," || t.text == "|" => Some(t)
        | _ => None,
        items,
      );
    let s = Option.value(sep(io), ~default=Option.value(sep(ixs), ~default={lead: [], text: kind == "case" || kind == "decl" ? "|" : ","}));
    /* ours' items before its first member, its leading children merged;
       then the members; then its closing token */
    let fixed_new = ref(List.map(Option.get, fixed_merged));
    let seen = ref(0);
    let rec prefix = items =>
      switch (items) {
      | [] => []
      | [N(_), ..._] when seen^ >= fixed => []
      | [N(_), ...rest] =>
        incr(seen);
        let m = List.hd(fixed_new^);
        fixed_new := List.tl(fixed_new^);
        [N(m), ...prefix(rest)];
      | [it, ...rest] => [it, ...prefix(rest)]
      };
    let len = List.length(io);
    let pre = prefix(closed ? List.filteri((i, _) => i < len - 1, io) : io);
    let body = List.concat(List.mapi((i, e) => i > 0 ? [P(s), N(e)] : [N(e)], result));
    Some(Node(kind, pre @ body @ (closed ? [List.nth(io, len - 1)] : [])));
  };
}

/* on texts: the merged text, if the three merge below the term */
let texts = (~base: string, ~one: string, ~other: string): option(string) =>
  switch (Syntax.parse(base), Syntax.parse(one), Syntax.parse(other)) {
  | (Ok(b), Ok(o), Ok(x)) =>
    switch (merge(b.body, o.body, x.body), token(b.eof, o.eof, x.eof)) {
    | (Some(body), Some(eof)) =>
      let s = print({body, eof});
      switch (Syntax.parse(s)) {
      | Ok(_) => Some(s)
      | Error(_) => None
      };
    | _ => None
    }
  | _ => None
  | exception _ => None
  };
