/* Fixtures — the corpus's dependency world, published into a registry and
 * pulled into an app.
 *
 * Bodies are nat functions chosen so that every path gives a different
 * number, so a value says which version of which function it reached.
 *
 *   Base     v1  slugify n+1   wordCount n*2   escapeHtml n+100 (bug)
 *                parseQuery n+10   leftPad n+1000   parseTimestamp n*60 (bug)
 *            v2  slugify n+2   escapeHtml n+200 (fixed)   parseTimestamp n*60+1 (fixed)
 *            v3  wordCount n*3   leftPad: layout and a comment only
 *   Blog     v1 → base v1, v2 → base v2      postUrl n = slugify n * 10
 *   Stats    v1 → base v1                    readingTime n = wordCount n + 1
 *   Search   v1 → base v1                    applyFilters q = parseQuery q + parseTimestamp q
 *   Comments v1 → base v1                    render x = escapeHtml x + parseTimestamp x
 *            v2 → base v1, render + 1        (a feature, no fix)
 *            v3 = v2 re-grafted onto base v2 (upstream takes the fix)
 *   LibA     v1 → base v1                    log n = leftPad n
 *   App      base v3, blog v2, stats v1, search v1, comments v1, liba v1
 *
 * Every library pins its own `deps/base`; the app reaches three Base
 * versions at once (the corpus's "three versions" diamond). */

open Working;

let base1 = [
  ("slugify", Text("\\n. n + 1")),
  ("wordCount", Text("\\n. n * 2")),
  ("escapeHtml", Text("\\n. n + 100")),
  ("parseQuery", Text("\\n. n + 10")),
  ("leftPad", Text("\\n. n + 1000")),
  ("parseTimestamp", Text("\\n. n * 60")),
];

let set = (d, n, s) => Working.set_text(d, [n], s);

let base2 =
  base1
  |> (d => set(d, "slugify", "\\n. n + 2"))
  |> (d => set(d, "escapeHtml", "\\n. n + 200"))
  |> (d => set(d, "parseTimestamp", "\\n. n * 60 + 1"));

let base3 =
  base2
  |> (d => set(d, "wordCount", "\\n. n * 3"))
  |> (d => set(d, "leftPad", "-- pad on the left\n\\n.   n + 1000"));

let with_base = (c, terms) => terms @ [("deps", dir([("base", Sealed(Namespace.Graft(c)))]))];

type world = {
  reg: Registry.t,
  app: Remote.party,
  mutable app_wt: Working.t,
  v: (string, string) => Hash.t, /* package, version → commit */
};

let app_terms = [
  ("viaBlog", Text("deps/blog/postUrl 1")),
  ("viaStats", Text("deps/stats/readingTime 1")),
  ("direct", Text("deps/base/wordCount 1")),
  ("slug", Text("deps/base/slugify 1")),
  ("cmt", Text("deps/comments/render 1")),
  ("srch", Text("deps/search/applyFilters 1")),
  ("log", Text("deps/liba/log 5")),
  ("pad", Text("deps/base/leftPad 5")),
];

let registry = (): (Registry.t, (string, string) => Hash.t) => {
  let reg = Registry.create();
  let publish = (pkg, version, d) => ignore(Registry.publish(reg, ~pkg, ~version, d));
  let v = (pkg, version) =>
    switch (Registry.lookup(reg, ~pkg, ~version)) {
    | Some(h) => h
    | None => failwith("no " ++ pkg ++ "@" ++ version)
    };
  publish("base", "v1", base1);
  let b1 = v("base", "v1");
  publish("liba", "v1", with_base(b1, [("log", Text("\\n. deps/base/leftPad n"))]));
  publish("stats", "v1", with_base(b1, [("readingTime", Text("\\n. deps/base/wordCount n + 1"))]));
  let search = [("applyFilters", Text("\\q. deps/base/parseQuery q + deps/base/parseTimestamp q"))];
  publish("search", "v1", with_base(b1, search));
  let render1 = "\\x. deps/base/escapeHtml x + deps/base/parseTimestamp x";
  publish("comments", "v1", with_base(b1, [("render", Text(render1))]));
  let blog = [("postUrl", Text("\\n. deps/base/slugify n * 10"))];
  publish("blog", "v1", with_base(b1, blog));
  publish("base", "v2", base2);
  let b2 = v("base", "v2");
  publish("blog", "v2", with_base(b2, blog));
  let render2 = [("render", Text(render1 ++ " + 1"))];
  publish("comments", "v2", with_base(b1, render2));
  publish("comments", "v3", with_base(b2, render2));
  publish("base", "v3", base3);
  (reg, v);
};

/* The app as a party: its own terms plus grafts, installed (fetched)
   shallowly from the registry. */
let world = (): world => {
  let (reg, v) = registry();
  let app = Remote.party("app");
  let deps = [
    ("base", v("base", "v3")),
    ("blog", v("blog", "v2")),
    ("stats", v("stats", "v1")),
    ("search", v("search", "v1")),
    ("comments", v("comments", "v1")),
    ("liba", v("liba", "v1")),
  ];
  let wt = Working.create(app.st, ~id="app", ~name="app");
  let wt =
    Change.edit(app, {...wt, msg: "app and its dependencies"}, _ =>
      app_terms
      @ [("deps", dir(List.map(((n, c)) => (n, Sealed(Namespace.Graft(c))), deps)))]
    );
  ignore(Remote.fetch(~into=app, ~from=[reg.party], ~limits=Remote.shallow, wt.head));
  let wt = Change.new_change(app, Change.autowire(app, wt));
  {reg, app, app_wt: wt, v};
};

/* the value of the term at a path below a root, as a nat, or the failure */
let value = (st: Store.t, root: Hash.t, path: string): result(int, string) => {
  let vroot = Translate.at(st, Store.L_value, root);
  switch (Translate.term_at(st, vroot, String.split_on_char('/', path))) {
  | None => Error("no term " ++ path)
  | Some(h) =>
    switch (Store.get(st, h)) {
    | Some(Store.Value(Value.Nat(n))) => Ok(n)
    | Some(Store.Value(Value.Indet(why))) => Error(why)
    | Some(Store.Failure(_, m)) => Error(m)
    | Some(o) => Error(Store.show_obj(o))
    | None => Error("missing")
    }
  };
};
