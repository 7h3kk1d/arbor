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
 *   tick [N]          one tick (or N) of each timer (Every)
 *   model             the model, as a value
 *   expect TEXT       a check: the view (as `show` writes it) holds TEXT
 *   expect-no TEXT    …or does not
 *
 * A gesture that cannot be done says why and lists what there is. */

open Host;

/* p37, after phase 13: what a person cannot see is not in the view: a
   style or script element (a toolkit's stylesheet), or an element hidden
   with display: none. And a person sees what is selected (a highlighted tab
   or cell), so the text view says so, where the widgets used to print
   "selected: …" lines because the view could not show it. */
let hidden = (tag: string, attrs) =>
  List.mem(String.lowercase_ascii(tag), ["style", "script"])
  || List.exists(fun | Style(k, v) => String.trim(k) == "display" && String.trim(v) == "none" | _ => false, attrs);

let is_selected = attrs =>
  List.exists(fun | Class(c) => List.mem("selected", String.split_on_char(' ', c)) | _ => false, attrs);

let rec text_of = (n: node): string =>
  switch (n) {
  | El(tag, attrs, _) when hidden(tag, attrs) => ""
  | Txt(s) => String.trim(s)
  | El(_, _, ks) => String.concat(" ", List.filter(s => s != "", List.map(text_of, ks)))
  | Canvas(_) => ""
  | Paint(_, _, ds) => String.concat(" ", List.map(((t, _, _)) => t, Host.painted_texts(ds)))
  | Bad(w) => "⚠ " ++ w
  };

let clip = (n, s) => String.length(s) <= n ? s : String.sub(s, 0, n) ++ "…";

type control =
  | Button(string, Value.t)
  | Box(string, string, Value.t); /* title, value, the function from text to a message */

/* the controls in view order */
let rec controls = (n: node): list(control) =>
  switch (n) {
  | El(tag, attrs, _) when hidden(tag, attrs) => []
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
    | El(tag, attrs, _) when hidden(tag, attrs) => true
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
    | Paint(w, h, ds) =>
      let texts = List.map(((t, x, y)) => Printf.sprintf("%S at %.0f,%.0f", t, x, y), Host.painted_texts(ds));
      [ind ++ Printf.sprintf("[a painting %dx%d%s] (%d commands)", w, h, texts == [] ? "" : ": " ++ String.concat(", ", texts), Host.count_draws(ds))]
    | El(tag, attrs, _) when hidden(tag, attrs) => []
    | El(_, attrs, ks) =>
      let mark = is_selected(attrs) ? " (selected)" : "";
      let click = List.exists(fun | OnClick(_) => true | _ => false, attrs);
      let input = List.exists(fun | OnInput(_) => true | _ => false, attrs);
      let title = Option.value(List.find_map(fun | Title(t) => Some(t) | _ => None, attrs), ~default="");
      let value = Option.value(List.find_map(fun | Val(v) => Some(v) | _ => None, attrs), ~default="");
      if (click) {
        [ind ++ "[" ++ clip(60, text_of(n) == "" ? title : text_of(n)) ++ "]" ++ mark];
      } else if (input) {
        incr(box);
        [ind ++ Printf.sprintf("⟨%d%s: %s⟩", box^, title == "" ? " (no title)" : " " ++ title, clip(80, String.escaped(value)))];
      } else {
        let parts = List.map(go(ind ++ "  "), ks);
        let parts =
          mark == ""
            ? parts
            : {
              let marked = ref(false);
              List.map(
                p =>
                  switch (p) {
                  | [first, ...rest] when ! marked^ =>
                    marked := true;
                    [first ++ mark, ...rest];
                  | p => p
                  },
                parts,
              );
            };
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

/* the index (in view order) of the k-th match of a label: exact, else a
   prefix, else containing it */
let find_button_index = (bs: list(string), label: string): option(int) => {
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
    b => lower(String.trim(b)) == l,
    b => String.starts_with(~prefix=l, lower(String.trim(b))),
    b => contains(lower(b), l),
  ];
  let indexed = List.mapi((i, b) => (i, b), bs);
  List.find_map(
    p =>
      switch (List.filter(((_, b)) => p(b), indexed)) {
      | ms when List.length(ms) >= k => Some(fst(List.nth(ms, k - 1)))
      | _ => None
      },
    tries,
  );
};

let find_button = (bs: list((string, Value.t)), label: string): option(Value.t) =>
  Option.map(i => snd(List.nth(bs, i)), find_button_index(List.map(fst, bs), label));

/* p37, after phase 12: what a gesture asks for, resolved against the view
   the app shows now. The command line (`run`, below) and the browser (the
   play page, driven by `p37 use --browser`) both read gestures through this,
   so a gesture means the same thing in both. Indexes count the view's
   buttons (or boxes) in order. */
type action =
  | AShow
  | AModel
  | AExpect(bool, string) /* true: the view should hold it */
  | AClick(int, Value.t)
  | AType(int, string, Value.t) /* box, text, the message for it */
  | AKey(string, Value.t)
  | ATick(int, list(Value.t)) /* how many, the timers' messages */
  | ABad(string);

let usage = "gestures: show, click LABEL, type N|TITLE TEXT, key K, tick [N], model, expect TEXT, expect-no TEXT";

let resolve = (st, app: app, model: Value.t, g: string): action => {
  let (op, target, rest) = split(g);
  let cs = controls(node(view_value(st, app, model)));
  let buttons = List.filter_map(fun | Button(l, m) => Some((l, m)) | _ => None, cs);
  let boxes = List.filter_map(fun | Box(t, v, f) => Some((t, v, f)) | _ => None, cs);
  switch (op) {
  | "show" => AShow
  | "model" => AModel
  | "expect" | "expect-no" =>
    let s = String.trim(g);
    AExpect(op == "expect", String.trim(String.sub(s, String.length(op), String.length(s) - String.length(op))))
  | "click" =>
    let label = rest == "" ? target : target ++ " " ++ rest;
    switch (find_button_index(List.map(fst, buttons), label)) {
    | Some(i) => AClick(i, snd(List.nth(buttons, i)))
    | None =>
      ABad(
        "no button " ++ label ++ "; the buttons are: "
        ++ String.concat(", ", List.map(((l, _)) => "[" ++ clip(30, l) ++ "]", buttons)),
      )
    };
  | "type" =>
    let indexed = List.mapi((i, b) => (i, b), boxes);
    let pick =
      switch (int_of_string_opt(target)) {
      | Some(n) when n >= 1 && n <= List.length(boxes) => Some(List.nth(indexed, n - 1))
      | Some(_) => None
      | None => List.find_opt(((_, (t, _, _))) => t != "" && contains(lower(t), lower(target)), indexed)
      };
    switch (pick) {
    | Some((i, (_, _, f))) => AType(i, rest, Pipeline.apply(st, f, Value.Text(rest)))
    | None =>
      ABad(
        "no box " ++ target ++ "; there are " ++ string_of_int(List.length(boxes)) ++ ": "
        ++ String.concat(", ", List.mapi((i, (t, _, _)) => string_of_int(i + 1) ++ (t == "" ? " (no title)" : " " ++ t), boxes)),
      )
    };
  | "key" =>
    switch (List.find_map(fun | Keys(f) => Some(f) | _ => None, subs(st, app, model))) {
    | Some(f) => AKey(target, Pipeline.apply(st, f, Value.Text(target)))
    | None => ABad("the app listens to no keys")
    }
  | "tick" =>
    switch (List.filter_map(fun | Every(_, m) => Some(m) | _ => None, subs(st, app, model))) {
    | [] => ABad("the app has no timer")
    | ms => ATick(max(1, Option.value(int_of_string_opt(target), ~default=1)), ms)
    }
  | _ => ABad(usage)
  };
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
      let ok = (msg, line) => {...acc, model: step(st, app, acc.model, msg), said: acc.said @ ["> " ++ g ++ "   " ++ line]};
      let no = line => {...acc, said: acc.said @ ["> " ++ g ++ "   ✗ " ++ line], failed: acc.failed + 1};
      switch (resolve(st, app, acc.model, g)) {
      | AShow => {...acc, said: acc.said @ ["> show", show(view(acc.model))]}
      | AExpect(want_it, want) =>
        let seen = contains(show(view(acc.model)), want);
        want_it == seen
          ? {...acc, said: acc.said @ ["> " ++ g ++ "   ✓"]}
          : no(want_it ? "the view does not show " ++ want : "the view shows " ++ want);
      | AModel => {...acc, said: acc.said @ ["> model", Value.show(acc.model)]}
      | AClick(_, m)
      | AType(_, _, m)
      | AKey(_, m) => ok(m, "")
      | ATick(n, ms) =>
        let rec go = (k, a) => k == 0 ? a : go(k - 1, List.fold_left((a, m) => {...a, model: step(st, app, a.model, m)}, a, ms));
        go(n, {...acc, said: acc.said @ ["> " ++ String.trim(g)]});
      | ABad(why) => no(why)
      };
    },
    {model: app.init, said: [], failed: 0},
    gestures,
  );
};

/* p37, after phase 12: the gesture a person's action was, for recording a
   session in the play page: the k-th button with this exact label, the box
   by title when its title picks it out (else by number) */
let gesture_of_click = (st, app, model, i: int): option(string) => {
  let bs = List.filter_map(fun | Button(l, _) => Some(l) | _ => None, controls(node(view_value(st, app, model))));
  switch (List.nth_opt(bs, i)) {
  | None => None
  | Some(l) =>
    let same = b => lower(String.trim(b)) == lower(String.trim(l));
    let k = List.length(List.filter(same, List.filteri((j, _) => j < i, bs))) + 1;
    /* an unlabelled button is "#k", the k-th of them */
    Some("click " ++ String.trim(l) ++ (k > 1 || String.trim(l) == "" ? "#" ++ string_of_int(k) : ""));
  };
};

let gesture_of_type = (st, app, model, i: int, text: string): option(string) => {
  let boxes = List.filter_map(fun | Box(t, _, _) => Some(t) | _ => None, controls(node(view_value(st, app, model))));
  switch (List.nth_opt(boxes, i)) {
  | None => None
  | Some(t) =>
    let first_with = List.find_index(t' => t' != "" && contains(lower(t'), lower(t)), boxes);
    let target =
      t != "" && first_with == Some(i)
        ? String.contains(t, ' ') ? "\"" ++ t ++ "\"" : t
        : string_of_int(i + 1);
    Some("type " ++ target ++ " " ++ text);
  };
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
