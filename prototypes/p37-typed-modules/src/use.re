/* p37, after phase 11: using an app as a person does, from the command line.
 *
 * Phase 11's editors had every feature in their models and every scripted
 * test passing, yet in the play page the features could not be reached:
 * unlabelled boxes, a tree whose nodes did nothing, two rows of the same
 * buttons. Scripted runs send messages straight to update, so nothing ever
 * looked at the view the way a user does. `p37 use APP GESTURE…` does:
 *
 *   show              the view as a user sees it: text, [buttons], and
 *                     ⟨n title: value⟩ for each box you can type into
 *   click LABEL       press the button whose text is LABEL (exact, then a
 *                     prefix, then containing it; LABEL#2 for the second)
 *   type N TEXT       type TEXT into the n-th box (replacing what is there),
 *   type TITLE TEXT   or the box whose title contains TITLE
 *   key K             press a key (the app's Keys subscription)
 *   tick              one tick of each timer (Every)
 *   model             the model, as a value
 *   expect TEXT       a check: the view (as `show` writes it) holds TEXT
 *   expect-no TEXT    …or does not
 *
 * A gesture that cannot be done says why and lists what there is. */

open Host;

let rec text_of = (n: node): string =>
  switch (n) {
  | Txt(s) => String.trim(s)
  | El(_, _, ks) => String.concat(" ", List.filter(s => s != "", List.map(text_of, ks)))
  | Canvas(_) => ""
  | Bad(w) => "⚠ " ++ w
  };

let clip = (n, s) => String.length(s) <= n ? s : String.sub(s, 0, n) ++ "…";

type control =
  | Button(string, Value.t)
  | Box(string, string, Value.t); /* title, value, the function from text to a message */

/* the controls in view order */
let rec controls = (n: node): list(control) =>
  switch (n) {
  | El(_, attrs, ks) =>
    let click = List.find_map(fun | OnClick(m) => Some(m) | _ => None, attrs);
    let input = List.find_map(fun | OnInput(f) => Some(f) | _ => None, attrs);
    let title = Option.value(List.find_map(fun | Title(t) => Some(t) | _ => None, attrs), ~default="");
    let value = Option.value(List.find_map(fun | Val(v) => Some(v) | _ => None, attrs), ~default="");
    switch (click, input) {
    | (Some(m), _) => [Button(text_of(n) == "" ? title : text_of(n), m)]
    | (None, Some(f)) => [Box(title, value, f)]
    | _ => List.concat_map(controls, ks)
    };
  | _ => []
  };

/* the view as text: one line per block, buttons and boxes inline */
let show = (n: node): string => {
  let box = ref(0);
  /* a leaf: text, a button or a box (rows of leaves stay one line) */
  let leaf =
    fun
    | Txt(_) => true
    | El(_, attrs, _) => List.exists(fun | OnClick(_) | OnInput(_) => true | _ => false, attrs)
    | _ => false;
  let rec go = (ind, n) =>
    switch (n) {
    | Txt(s) => String.trim(s) == "" ? [] : [ind ++ String.trim(s)]
    | Bad(w) => [ind ++ "⚠ " ++ w]
    /* a picture: its labels, then its shapes (where, how big, what colour),
       so a game's board can be read */
    | Canvas(w, h, ss) =>
      let labels = List.filter_map(fun | Label(x, y, t, _) => Some(Printf.sprintf("%S at %d,%d", t, x, y)) | _ => None, ss);
      let others =
        List.filter_map(
          fun
          | Rect(x, y, rw, rh, c) => Some(Printf.sprintf("rect %d,%d %dx%d %s", x, y, rw, rh, c))
          | Circle(x, y, r, c) => Some(Printf.sprintf("circle %d,%d r%d %s", x, y, r, c))
          | Label(_) => None,
          ss,
        );
      [ind ++ Printf.sprintf("[a picture %dx%d%s]", w, h, labels == [] ? "" : ": " ++ String.concat(", ", labels))]
      @ (List.length(others) <= 60 ? List.map(x => ind ++ "  " ++ x, others) : [ind ++ Printf.sprintf("  (%d shapes)", List.length(others))])
    | El(_, attrs, ks) =>
      let click = List.exists(fun | OnClick(_) => true | _ => false, attrs);
      let input = List.exists(fun | OnInput(_) => true | _ => false, attrs);
      let title = Option.value(List.find_map(fun | Title(t) => Some(t) | _ => None, attrs), ~default="");
      let value = Option.value(List.find_map(fun | Val(v) => Some(v) | _ => None, attrs), ~default="");
      if (click) {
        [ind ++ "[" ++ clip(60, text_of(n) == "" ? title : text_of(n)) ++ "]"];
      } else if (input) {
        incr(box);
        [ind ++ Printf.sprintf("⟨%d%s: %s⟩", box^, title == "" ? " (no title)" : " " ++ title, clip(80, String.escaped(value)))];
      } else {
        let parts = List.map(go(ind ++ "  "), ks);
        /* a row of single-line things stays one line */
        if (List.for_all(leaf, ks) && List.for_all(p => List.length(p) <= 1, parts) && List.length(parts) > 1
            && List.fold_left((a, p) => a + (p == [] ? 0 : String.length(String.trim(List.hd(p)))), 0, parts) < 100) {
          let items = List.filter_map(p => p == [] ? None : Some(String.trim(List.hd(p))), parts);
          items == [] ? [] : [ind ++ String.concat("  ", items)];
        } else {
          List.concat(parts);
        };
      };
    };
  String.concat("\n", go("", n));
};

/* a gesture's words: the operation, its target (quoted or one word), and
   the rest verbatim */
let split = (g: string): (string, string, string) => {
  let g = String.trim(g);
  let word = (s, i) => {
    let n = String.length(s);
    let rec skip = i => i < n && s.[i] == ' ' ? skip(i + 1) : i;
    let i = skip(i);
    if (i < n && s.[i] == '"') {
      let j = try(String.index_from(s, i + 1, '"')) { | Not_found => n };
      (String.sub(s, i + 1, max(0, j - i - 1)), min(n, j + 1));
    } else {
      let j = try(String.index_from(s, i, ' ')) { | Not_found => n };
      (String.sub(s, i, j - i), j);
    };
  };
  let (op, i) = word(g, 0);
  let (target, j) = word(g, i);
  let n = String.length(g);
  let rest = j >= n ? "" : String.sub(g, j + 1 > n ? n : j + 1, n - (j + 1 > n ? n : j + 1));
  (String.lowercase_ascii(op), target, rest);
};

let lower = String.lowercase_ascii;
let contains = (s, sub) => {
  let (n, k) = (String.length(s), String.length(sub));
  let rec go = i => i + k <= n && (String.sub(s, i, k) == sub || go(i + 1));
  go(0);
};

/* the k-th match of a label: exact, else a prefix, else containing it */
let find_button = (bs: list((string, Value.t)), label: string): option(Value.t) => {
  let (label, k) =
    switch (String.rindex_opt(label, '#')) {
    | Some(i) when i < String.length(label) - 1 =>
      switch (int_of_string_opt(String.sub(label, i + 1, String.length(label) - i - 1))) {
      | Some(k) => (String.sub(label, 0, i), k)
      | None => (label, 1)
      }
    | _ => (label, 1)
    };
  let l = lower(String.trim(label));
  let tries = [
    ((b, _)) => lower(String.trim(b)) == l,
    ((b, _)) => String.starts_with(~prefix=l, lower(String.trim(b))),
    ((b, _)) => contains(lower(b), l),
  ];
  List.find_map(
    p =>
      switch (List.filter(p, bs)) {
      | ms when List.length(ms) >= k => Some(snd(List.nth(ms, k - 1)))
      | _ => None
      },
    tries,
  );
};

type outcome = {
  model: Value.t,
  said: list(string), /* one line per gesture: what happened */
  failed: int,
};

/* do the gestures in order, from init; what each did */
let run = (st, app: app, gestures: list(string)): outcome => {
  let view = m => node(view_value(st, app, m));
  List.fold_left(
    (acc, g) => {
      let (op, target, rest) = split(g);
      let cs = controls(view(acc.model));
      let buttons = List.filter_map(fun | Button(l, m) => Some((l, m)) | _ => None, cs);
      let boxes = List.filter_map(fun | Box(t, v, f) => Some((t, v, f)) | _ => None, cs);
      let ok = (msg, line) => {...acc, model: step(st, app, acc.model, msg), said: acc.said @ ["> " ++ g ++ "   " ++ line]};
      let no = line => {...acc, said: acc.said @ ["> " ++ g ++ "   ✗ " ++ line], failed: acc.failed + 1};
      switch (op) {
      | "show" => {...acc, said: acc.said @ ["> show", show(view(acc.model))]}
      /* a check: the view (as `show` writes it) holds TEXT, or does not */
      | "expect" | "expect-no" =>
        let want = rest == "" ? target : (String.trim(g) |> s => String.sub(s, String.length(op) + 1, String.length(s) - String.length(op) - 1) |> String.trim);
        let seen = contains(show(view(acc.model)), want);
        (op == "expect") == seen
          ? {...acc, said: acc.said @ ["> " ++ g ++ "   ✓"]}
          : no(op == "expect" ? "the view does not show " ++ want : "the view shows " ++ want);
      | "model" => {...acc, said: acc.said @ ["> model", Value.show(acc.model)]}
      | "click" =>
        let label = rest == "" ? target : target ++ " " ++ rest;
        switch (find_button(buttons, label)) {
        | Some(m) => ok(m, "")
        | None =>
          no(
            "no button " ++ label ++ "; the buttons are: "
            ++ String.concat(", ", List.map(((l, _)) => "[" ++ clip(30, l) ++ "]", buttons)),
          )
        };
      | "type" =>
        let pick =
          switch (int_of_string_opt(target)) {
          | Some(n) when n >= 1 && n <= List.length(boxes) => Some(List.nth(boxes, n - 1))
          | Some(_) => None
          | None => List.find_opt(((t, _, _)) => t != "" && contains(lower(t), lower(target)), boxes)
          };
        switch (pick) {
        | Some((_, _, f)) => ok(Pipeline.apply(st, f, Value.Text(rest)), "")
        | None =>
          no(
            "no box " ++ target ++ "; there are " ++ string_of_int(List.length(boxes)) ++ ": "
            ++ String.concat(", ", List.mapi((i, (t, _, _)) => string_of_int(i + 1) ++ (t == "" ? " (no title)" : " " ++ t), boxes)),
          )
        };
      | "key" =>
        switch (List.find_map(fun | Keys(f) => Some(f) | _ => None, subs(st, app, acc.model))) {
        | Some(f) => ok(Pipeline.apply(st, f, Value.Text(target)), "")
        | None => no("the app listens to no keys")
        }
      | "tick" =>
        switch (List.filter_map(fun | Every(_, m) => Some(m) | _ => None, subs(st, app, acc.model))) {
        | [] => no("the app has no timer")
        | ms =>
          List.fold_left(
            (a, m) => {...a, model: step(st, app, a.model, m)},
            {...acc, said: acc.said @ ["> tick"]},
            ms,
          )
        }
      | _ => no("gestures: show, click LABEL, type N|TITLE TEXT, key K, tick, model, expect TEXT, expect-no TEXT")
      };
    },
    {model: app.init, said: [], failed: 0},
    gestures,
  );
};

/* ---- usage checks: terms under a qa/ directory ---------------------------- */

/* a usage check is a term whose value is {app: Text, steps: [Text]}: the
   app's path (from the checkout's root) and the gestures, `expect`s among
   them. `p37 qa` runs every one. */
let check_of = (v: Value.t): option((string, list(string))) =>
  switch (v) {
  | Value.Record(fs) =>
    switch (List.assoc_opt("app", fs), List.assoc_opt("steps", fs)) {
    | (Some(Value.Text(a)), Some(Value.List(ss))) =>
      Some((a, List.filter_map(fun | Value.Text(t) => Some(t) | _ => None, ss)))
    | _ => None
    }
  | _ => None
  };
