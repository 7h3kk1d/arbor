/* S-expressions for displaying a level as a tree rather than as source.
 *
 * Display only: nothing here is hashed. `flat` is one line, for graph nodes
 * and tooltips; `pretty` breaks a list over lines, children indented under
 * its head, once the flat form is wider than `width`. */

type t =
  | Atom(string)
  | List(list(t));

let rec flat = (t: t): string =>
  switch (t) {
  | Atom(s) => s
  | List(xs) => "(" ++ String.concat(" ", List.map(flat, xs)) ++ ")"
  };

let pretty = (~width=36, t: t): string => {
  let buf = Buffer.create(256);
  let rec go = (indent, t) => {
    let f = flat(t);
    switch (t) {
    | List([head, ...kids]) when String.length(f) + indent > width =>
      /* the head and any atom right after it stay on the first line:
         (lam (x y) ...  /  (infix + ...  /  (let f (x) ... */
      let rec leading = (acc, kids) =>
        switch (kids) {
        | [Atom(_) as a, ...rest] => leading([a, ...acc], rest)
        | [List(_) as l, ...rest] when String.length(flat(l)) <= 12 && acc == [] && rest != [] =>
          leading([l, ...acc], rest)
        | _ => (List.rev(acc), kids)
        };
      let (inline, rest) = leading([], kids);
      Buffer.add_string(buf, "(" ++ String.concat(" ", List.map(flat, [head, ...inline])));
      List.iter(
        k => {
          Buffer.add_char(buf, '\n');
          Buffer.add_string(buf, String.make(indent + 2, ' '));
          go(indent + 2, k);
        },
        rest,
      );
      Buffer.add_char(buf, ')');
    | _ => Buffer.add_string(buf, f)
    };
  };
  go(0, t);
  Buffer.contents(buf);
};
