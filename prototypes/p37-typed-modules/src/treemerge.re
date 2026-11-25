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
let token = (b: token, o: token, x: token): option(token) =>
  switch (pick(b.lead, o.lead, x.lead), pick(b.text, o.text, x.text)) {
  | (Some(lead), Some(text)) => Some({lead, text})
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
  if (!aligned(eo) || !aligned(ex)) {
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
};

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
