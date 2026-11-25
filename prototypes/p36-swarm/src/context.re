/* A linking context: names to what they link to. Content-addressed.
 *
 * A context is the *resolved* form, which is what gets hashed: a canvas may
 * declare an entry as "whatever that cell currently links to", but the context
 * a link saw records the hash it got. So the context hash is a fact about one
 * link, not about the canvas's declaration.
 *
 * An entry maps a name to a linked term (closed or open) or to another free
 * name. The second form is a rename, and lets one context transform another's
 * free variables rather than only fill them. */

type target =
  | Term(Hash.t)
  | Var(string);

type t = list((string, target)); /* sorted by name, names unique */

let of_list = (entries: list((string, target))): t => {
  /* last declaration of a name wins */
  let dedup =
    List.fold_left(
      (acc, (n, tgt)) => [(n, tgt), ...List.remove_assoc(n, acc)],
      [],
      entries,
    );
  List.sort(((a, _), (b, _)) => String.compare(a, b), dedup);
};

let find = (ctx: t, name: string): option(target) =>
  List.assoc_opt(name, ctx);

let restrict = (ctx: t, names: list(string)): t =>
  List.filter(((n, _)) => List.mem(n, names), ctx);

let names = (ctx: t): list(string) => List.map(fst, ctx);

let put = (p: Hash.token => unit, ctx: t): unit => {
  p(Nat(List.length(ctx)));
  List.iter(
    ((n, tgt)) => {
      p(Text(n));
      switch (tgt) {
      | Term(h) =>
        p(Tag(0));
        p(Hashed(h));
      | Var(y) =>
        p(Tag(1));
        p(Text(y));
      };
    },
    ctx,
  );
};

let show_target =
  fun
  | Term(h) => "@" ++ String.sub(h, 0, 6)
  | Var(y) => "?" ++ y;

let show = (ctx: t): string =>
  "{"
  ++ String.concat(
       ", ",
       List.map(((n, tgt)) => n ++ " -> " ++ show_target(tgt), ctx),
     )
  ++ "}";
