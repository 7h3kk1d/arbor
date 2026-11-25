/* p36, after phase 5: a three-way merge of a list literal.
 *
 * In phase 5 every card was also added to two shared lists (`cards/all`
 * and a test's list of checks), so any two proposals conflicted there, even
 * when one already held the other: 23 of 37 merges, each resolved by hand
 * the same way ("take our superset").
 *
 * Here: if the three sides (base, one, other) differ only in the items of
 * one list literal (the outermost such list; everything else compared
 * without trivia), and neither side removed an item the base had, the merge
 * is the first side's list with the other side's new items appended after
 * it, each with its own layout. Items are compared as written, without
 * trivia. Anything else stays a conflict. The first side is ours (Merge.sum
 * passes it): a merged item lands at the end, after everything we had
 * (phase 6: hash order put a card mid-list and shifted the rest). */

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

/* every list node, outermost first, with its path of item indices */
let rec lists = (~path=[], Node(k, items) as n): list((list(int), t)) =>
  (k == "list" ? [(List.rev(path), n)] : [])
  @ List.concat(
      List.mapi(
        (i, it) =>
          switch (it) {
          | N(m) => lists(~path=[i, ...path], m)
          | _ => []
          },
        items,
      ),
    );

let rec at = (Node(_, items) as n, path): option(t) =>
  switch (path) {
  | [] => Some(n)
  | [i, ...rest] =>
    switch (List.nth_opt(items, i)) {
    | Some(N(m)) => at(m, rest)
    | _ => None
    }
  };

let rec replace = (Node(k, items) as n, path, f): t =>
  switch (path) {
  | [] => f(n)
  | [i, ...rest] =>
    Node(
      k,
      List.mapi(
        (j, it) =>
          switch (it) {
          | N(m) when j == i => N(replace(m, rest, f))
          | it => it
          },
        items,
      ),
    )
  };

let elements = (Node(_, items)): list(t) =>
  List.filter_map(
    fun
    | N(m) => Some(m)
    | _ => None,
    items,
  );

/* the list with only its brackets */
let emptied = (Node(k, items) as n) =>
  switch (items) {
  | [l, ..._] when List.length(items) >= 2 => Node(k, [l, List.nth(items, List.length(items) - 1)])
  | _ => n
  };

let subset = (a, b) => List.for_all(x => List.mem(x, b), a);

let merge3 = (~base: root, ~one: root, ~other: root): option(root) =>
  List.find_map(
    ((path, ol)) =>
      switch (at(base.body, path), at(other.body, path)) {
      | (Some(Node("list", _) as bl), Some(Node("list", _) as tl)) =>
        let skel = r => key(replace(r, path, emptied));
        if (skel(one.body) != skel(base.body) || skel(other.body) != skel(base.body)) {
          None;
        } else {
          let ks = l => List.map(key, elements(l));
          let (b, o, x) = (ks(bl), ks(ol), ks(tl));
          if (!subset(b, o) || !subset(b, x)) {
            None;
          } else {
            let fresh = List.filter(e => !List.mem(key(e), o), elements(tl));
            /* no duplicates among the appended */
            let fresh =
              List.fold_left((acc, e) => List.exists(a => key(a) == key(e), acc) ? acc : acc @ [e], [], fresh);
            let Node(_, items) = ol;
            let sep =
              Option.value(
                List.find_map(
                  fun
                  | P(t) when t.text == "," => Some(t)
                  | _ => None,
                  items,
                ),
                ~default={lead: [], text: ","},
              );
            let n = List.length(items);
            let (inner, close) = (List.filteri((i, _) => i < n - 1, items), List.nth(items, n - 1));
            let had = elements(ol) != [];
            let added = List.concat(List.mapi((i, e) => had || i > 0 ? [P(sep), N(e)] : [N(e)], fresh));
            Some({...one, body: replace(one.body, path, _ => Node("list", inner @ added @ [close]))});
          };
        };
      | _ => None
      },
    lists(one.body),
  );

/* on texts: the merged text, if the three differ only by additions to one
   list */
let texts = (~base: string, ~one: string, ~other: string): option(string) =>
  switch (Syntax.parse(base), Syntax.parse(one), Syntax.parse(other)) {
  | (Ok(b), Ok(o), Ok(t)) => Option.map(print, merge3(~base=b, ~one=o, ~other=t))
  | _ => None
  | exception _ => None
  };
