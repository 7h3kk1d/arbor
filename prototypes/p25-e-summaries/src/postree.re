/* Position trees (Maziarz et al., §4.5), generalised to n-ary nodes.
 *
 * A position tree picks out one or more variable leaves of a structure. It
 * is a skeleton of the structure that reaches only those leaves:
 *
 *   Here           this node is the leaf
 *   Kids([o...])   this node has n >= 2 children; o_i says what is reached
 *                  under child i (None: nothing). At least one is Some.
 *
 * Unary nodes (λ) are transparent: a position tree passes straight through
 * them with no node of its own, exactly as the paper's PosTree has no
 * constructor for Lam. So Kids appears only at App (2 children) and If (3).
 * The paper's PTLeftOnly p / PTRightOnly p / PTBoth p q are
 * Kids([Some p, None]) / Kids([None, Some p]) / Kids([Some p, Some q]).
 *
 * A position tree is relative to the node it hangs from. It is not an
 * identity: an edit anywhere on the path to an occurrence changes every
 * position tree above it. */

type t =
  | Here
  | Kids(list(option(t)));

/* Branch over n children. None if nothing is reached in any of them. */
let kids = (os: list(option(t))): option(t) =>
  List.exists(Option.is_some, os) ? Some(Kids(os)) : None;

/* Union of two position trees over the same structure. Used when two names
   link to one target: their occurrences merge into one entry. */
let rec union = (a: t, b: t): t =>
  switch (a, b) {
  | (Here, Here) => Here
  | (Kids(xs), Kids(ys)) when List.length(xs) == List.length(ys) =>
    Kids(
      List.map2(
        (x, y) =>
          switch (x, y) {
          | (None, o)
          | (o, None) => o
          | (Some(p), Some(q)) => Some(union(p, q))
          },
        xs,
        ys,
      ),
    )
  | _ => invalid_arg("Postree.union: trees over different structures")
  };

/* Every occurrence as a path of child indices through branching nodes. */
let rec paths = (t: t): list(list(int)) =>
  switch (t) {
  | Here => [[]]
  | Kids(os) =>
    List.concat(
      List.mapi(
        (i, o) =>
          switch (o) {
          | None => []
          | Some(p) => List.map(path => [i, ...path], paths(p))
          },
        os,
      ),
    )
  };

let count = (t: t): int => List.length(paths(t));

/* Descend into child i of a branching node. Unary nodes are transparent, so
   callers only use this at nodes with >= 2 children. */
let child = (t: t, i: int): option(t) =>
  switch (t) {
  | Kids(os) => List.nth_opt(os, i) |> Option.join
  | Here => None
  };

let rec put = (p: Hash.token => unit, t: t): unit =>
  switch (t) {
  | Here => p(Tag(0))
  | Kids(os) =>
    p(Tag(1));
    p(Nat(List.length(os)));
    List.iter(
      o =>
        switch (o) {
        | None => p(Tag(0))
        | Some(q) =>
          p(Tag(1));
          put(p, q);
        },
      os,
    );
  };

/* •          Here
   [· •]      Kids([None, Some(Here)])  -- the paper's PTRightOnly PTHere */
let rec show = (t: t): string =>
  switch (t) {
  | Here => "•"
  | Kids(os) =>
    "["
    ++ String.concat(
         " ",
         List.map(
           o =>
             switch (o) {
             | None => "·"
             | Some(q) => show(q)
             },
           os,
         ),
       )
    ++ "]"
  };
