/* Demo — the world the web UI opens on: a small blogging app ("inkwell")
 * built from seven registry packages, with the kind of history a real
 * project has. The tests use `Fixtures` (one commit each, numbers chosen
 * by hand); this is for looking at.
 *
 * Registry (one history per package; releases are tags on some commits):
 *
 *   base      text/, html/, time/, url/          1.0.0  1.1.0 (fixes)  2.0.0 (truncate)
 *   logger    log, levels/        → base 1.0.0   1.0.0
 *   stats     readingTime         → base 1.0.0   1.0.0
 *   search    applyFilters, rank  → base 1.0.0   1.0.0  1.1.0
 *   comments  render, count, ...  → base 1.0.0   1.0.0  1.1.0
 *                                 → base 1.1.0   1.2.0 (takes the escapeHtml fix)
 *   markdown  render, heading     → base 1.1.0   1.0.0
 *   kit       list/, Counter, option/        1.0.0   (p31: System F, a sealed module)
 *   blog      postUrl, ...        → base 1.0.0   1.0.0
 *             + markdown 1.0.0    → base 1.1.0   1.1.0
 *                                 → base 2.0.0   2.0.0
 *
 * App (thirteen changes, one of them the merge of a search branch): pins base 2.0.0,
 * blog 1.1.0 (so markdown, and base 1.1.0 twice), stats/logger/search 1.0.0
 * (base 1.0.0), and comments 1.1.0 plus a local patch that pins its base to
 * 1.1.0 for the escapeHtml fix: comments 1.2.0 does the same upstream, so
 * upgrading to it drops the patch. Its last change raises the page size.
 *
 * Teammate: cloned the app at the search merge (all of the app's own
 * history, dependencies from the registry), then two changes of their own
 * and one in progress. One of them sets the page size too, so merging the
 * two is a conflict on `config/postsPerPage`. */

open Working;

type t = {
  reg: Registry.t,
  app: Remote.party,
  app_wt: Working.t,
  mate: Remote.party,
  mate_wt: Working.t,
};

/* draft edits by path string */
let path = s => String.split_on_char('/', s);
let set = (p, s, d) => Working.set_text(d, path(p), s);
let graft = (p, c, d) => Working.graft(d, path(p), c);
let all = (fs, d) => List.fold_left((d, f) => f(d), d, fs);

let registry = (): (Registry.t, (string, string) => Hash.t) => {
  let reg = Registry.create();
  let dev = (pkg, msg, fs) => ignore(Registry.develop(reg, ~pkg, ~msg, all(fs)));
  let rel = (pkg, version) => ignore(Registry.release(reg, ~pkg, ~version));
  let v = (pkg, version) =>
    switch (Registry.lookup(reg, ~pkg, ~version)) {
    | Some(h) => h
    | None => failwith("no " ++ pkg ++ "@" ++ version)
    };

  /* base: the standard library everything else pins */
  dev(
    "base",
    "initial import: text and html helpers",
    [
      set("text/slugify", "\\n: Int. n + 1"),
      set("text/wordCount", "\\n: Int. n * 2"),
      set("text/leftPad", "\\n: Int. n + 1000"),
      set("html/escapeHtml", "\\n: Int. n + 100"),
    ],
  );
  dev(
    "base",
    "time: parseTimestamp",
    [
      set("time/secondsPerMinute", "60"),
      set("time/parseTimestamp", "\\n: Int. n * secondsPerMinute"),
    ],
  );
  dev("base", "url: parseQuery", [set("url/parseQuery", "\\q: Int. q + 10")]);
  rel("base", "1.0.0");
  let b100 = v("base", "1.0.0");

  dev(
    "logger",
    "log lines, left-padded",
    [
      graft("deps/base", b100),
      set("levels/info", "1"),
      set("levels/warn", "2"),
      set("log", "\\n: Int. deps/base/text/leftPad n"),
    ],
  );
  rel("logger", "1.0.0");

  dev("stats", "readingTime from wordCount", [graft("deps/base", b100), set("readingTime", "\\n: Int. deps/base/text/wordCount n + 1")]);
  rel("stats", "1.0.0");

  dev(
    "search",
    "applyFilters over query and date",
    [
      graft("deps/base", b100),
      set("applyFilters", "\\q: Int. deps/base/url/parseQuery q + deps/base/time/parseTimestamp q"),
    ],
  );
  dev("search", "rank results by score and boost", [set("rank", "\\(score: Int) (boost: Int). score * boost")]);
  rel("search", "1.0.0");

  let render = "\\x: Int. deps/base/html/escapeHtml x + deps/base/time/parseTimestamp x";
  dev("comments", "render: escaped body and timestamp", [graft("deps/base", b100), set("render", render)]);
  dev(
    "comments",
    "count and thread depth",
    [
      set("count", "\\n: Int. if n < 1 then 0 else n"),
      set("thread/maxDepth", "5"),
      set("thread/indent", "\\depth: Int. if depth < maxDepth then depth + 1 else maxDepth"),
    ],
  );
  rel("comments", "1.0.0");

  let post_url = "\\n: Int. deps/base/text/slugify n * 10";
  dev("blog", "postUrl from the slug", [graft("deps/base", b100), set("postUrl", post_url)]);
  dev("blog", "feed: entry count", [set("feed/pageSize", "10"), set("feed/entryCount", "\\n: Int. if n < pageSize then n else pageSize")]);
  rel("blog", "1.0.0");

  /* base 1.1.0: three fixes */
  dev("base", "slugify: collapse repeated dashes", [set("text/slugify", "\\n: Int. n + 2")]);
  dev("base", "escapeHtml: escape quotes too (XSS in attributes)", [set("html/escapeHtml", "\\n: Int. n + 200")]);
  dev("base", "parseTimestamp: off by one at midnight", [set("time/parseTimestamp", "\\n: Int. n * secondsPerMinute + 1")]);
  rel("base", "1.1.0");
  let b110 = v("base", "1.1.0");

  dev(
    "markdown",
    "render and heading",
    [
      graft("deps/base", b110),
      set("render", "\\n: Int. deps/base/html/escapeHtml n + 1"),
      set("heading", "\\(level: Int) (n: Int). level * 100 + render n"),
    ],
  );
  rel("markdown", "1.0.0");
  let md100 = v("markdown", "1.0.0");

  dev("blog", "bump base to 1.1.0 (slug fix)", [graft("deps/base", b110)]);
  dev("blog", "post bodies through markdown", [graft("deps/markdown", md100), set("body", "\\n: Int. deps/markdown/render n")]);
  rel("blog", "1.1.0");

  dev("comments", "render: mark edited comments", [set("render", render ++ " + 1")]);
  rel("comments", "1.1.0");
  dev("comments", "bump base to 1.1.0 (escapeHtml fix)", [graft("deps/base", b110)]);
  rel("comments", "1.2.0");

  dev("search", "rank: boost recent posts", [set("rank", "\\(score: Int) (boost: Int). score * boost + 1")]);
  rel("search", "1.1.0");

  /* base 2.0.0: truncate, and a breaking wordCount */
  dev("base", "text: truncate", [set("text/truncate", "\\(max: Int) (n: Int). if n < max then n else max")]);
  dev("base", "wordCount: hyphenated words count once", [set("text/wordCount", "\\n: Int. n * 3")]);
  dev("base", "leftPad: document, reformat", [set("text/leftPad", "-- pad on the left to a fixed width\n\\n: Int.   n + 1000")]);
  rel("base", "2.0.0");
  let b200 = v("base", "2.0.0");

  dev(
    "blog",
    "excerpts with truncate; base 2.0.0",
    [graft("deps/base", b200), set("excerpt", "\\(len: Int) (n: Int). deps/base/text/truncate len n")],
  );
  rel("blog", "2.0.0");

  /* kit (p31): the typed corner of the registry — polymorphic list
     functions (System F), a sealed module, an option type */
  dev(
    "kit",
    "list: map and sum",
    [
      set(
        "list/map",
        "let rec map : forall a b. (a -> b) -> [a] -> [b] =\n  /\\a b. \\f xs. case xs of { [] -> [] | x :: rest -> f x :: map @a @b f rest }\nin map",
      ),
      set("list/sum", "let rec sum : [Int] -> Int = \\xs. case xs of { [] -> 0 | x :: rest -> x + sum rest } in sum"),
      /* p32: a package ships its tests; grafted, they run in the app */
      set("listTests", "[expect list/map @Int @Int (\\n: Int. n + 1) [1, 2] == [2, 3],\n expect list/sum [1, 2, 3] == 6]"),
    ],
  );
  dev(
    "kit",
    "Counter: a sealed module",
    [
      set(
        "Counter",
        "struct {\n  type t = Int,\n  empty = 0,\n  incr = \\c: t. c + 1,\n  get = \\c: t. c\n} :> sig { type t, empty: t, incr: t -> t, get: t -> Int }",
      ),
    ],
  );
  dev(
    "kit",
    "option: withDefault",
    [
      set(
        "option/withDefault",
        "/\\a. \\(d: a) (o: <Some: a | None: {}>). case o of { `Some x -> x | `None u -> d }",
      ),
    ],
  );
  /* p33: a declared recursive type, and property tests written as plain
     library code: a seeded generator, and a check run over its output */
  dev(
    "kit",
    "tree: a binary search tree, with property tests",
    [
      set("tree/Tree", "type Tree a = Leaf | Node (Tree a) a (Tree a)"),
      set(
        "tree/insert",
        "let rec insert : Int -> Tree Int -> Tree Int = \\x t.\n  case t of {\n    Leaf -> Tree.Node Tree.Leaf x Tree.Leaf\n  | Node l y r -> if x < y then Tree.Node (insert x l) y r\n                  else if y < x then Tree.Node l y (insert x r)\n                  else t\n  }\nin insert",
      ),
      set(
        "tree/member",
        "let rec member : Int -> Tree Int -> Bool = \\x t.\n  case t of { Leaf -> false | Node l y r -> if x < y then member x l else if y < x then member x r else true }\nin member",
      ),
      set(
        "tree/toList",
        "let rec go : Tree Int -> [Int] -> [Int] = \\t acc.\n  case t of { Leaf -> acc | Node l x r -> go l (x :: go r acc) }\nin \\t: Tree Int. go t []",
      ),
      set(
        "tree/fromList",
        "let rec go : [Int] -> Tree Int -> Tree Int = \\xs t. case xs of { [] -> t | x :: rest -> go rest (insert x t) }\nin \\xs: [Int]. go xs Tree.Leaf",
      ),
      /* a linear congruential generator; Int wraps at 32 bits */
      set("random/next", "\\seed: Int. seed * 1103515245 + 12345"),
      set(
        "random/ints",
        "-- n numbers in [0, bound), from a seed\nlet rec go : Int -> Int -> Int -> [Int] = \\seed n bound.\n  if n < 1 then [] else (next seed / 65536) % bound :: go (next seed) (n - 1) bound\nin go",
      ),
      set(
        "sorted",
        "let rec sorted : [Int] -> Bool = \\xs.\n  case xs of { [] -> true | x :: rest -> case rest of { [] -> true | y :: more -> if x < y then sorted rest else false } }\nin sorted",
      ),
      set(
        "treeProps",
        "-- properties, over 40 seeded random lists\nlet lists = list/map @Int @[Int] (\\s: Int. random/ints s 12 50) (random/ints 7 40 1000) in\nlist/map @[Int] @Test (\\xs: [Int]. expect sorted (tree/toList (tree/fromList xs))) lists",
      ),
      /* the generator's output, pinned: passes only if Int wraps the same
         way wherever it runs (natively and in the browser) */
      set("randomIsFixed", "expect random/ints 7 12 50 == [46, 6, 18, 24, 31, 47, 34, 40, 35, 45, 13, 45]"),
      set(
        "memberProps",
        "list/map @Int @Test (\\x: Int. expect tree/member x (tree/insert x (tree/fromList (random/ints x 20 100)))) (random/ints 3 25 100)",
      ),
    ],
  );
  /* p34: the host's declarations, as a package like any other: an app
     whose view returns this Node is runnable (Host recognises it by hash) */
  dev(
    "host",
    "Node, Attr, Shape, Sub: what an app's view and subscriptions are made of",
    List.map(((n, src)) => set(n, src), Host.decls),
  );
  rel("host", "1.0.0");
  rel("kit", "1.0.0");
  /* kit 2.0.0 (p31): two renames, to exercise upgrade advice. withDefault
     becomes orElse (the old name is gone); sum becomes total and a new,
     different list/sum takes its name (the old name is reused) */
  let rm = (p, d) => Working.remove(d, path(p));
  dev(
    "kit",
    "2.0: option/orElse; list/total, and list/sum now starts from a value",
    [
      rm("option/withDefault"),
      set(
        "option/orElse",
        "/\\a. \\(d: a) (o: <Some: a | None: {}>). case o of { `Some x -> x | `None u -> d }",
      ),
      set("list/total", "let rec sum : [Int] -> Int = \\xs. case xs of { [] -> 0 | x :: rest -> x + sum rest } in sum"),
      set("list/sum", "\\(start: Int) (xs: [Int]). start + total xs"),
    ],
  );
  rel("kit", "2.0.0");
  (reg, v);
};

/* every commit below `h` in `p`'s store has its dependencies fetched
   (shallow) from the registry, so old commits evaluate too */
let fetch_deps = (p: Remote.party, reg: Registry.t, h) =>
  List.iter(
    c => ignore(Remote.fetch(~into=p, ~from=[reg.party], ~limits=Remote.shallow, c)),
    [h, ...Dag.ancestors(p.st, h)],
  );

let world = (): t => {
  let (reg, v) = registry();
  let app = Remote.party("app");
  /* one change: edit, fetch what it grafts, wire what is open (as the
     editor does while you type), close */
  let change = (p, wt, msg, fs) => {
    let wt = Change.edit(p, {...wt, msg}, all(fs));
    ignore(Remote.fetch(~into=p, ~from=[reg.party], ~limits=Remote.shallow, wt.head));
    Change.new_change(p, Change.autowire(p, wt));
  };
  let wt = Working.create(app.st, ~id="app", ~name="app");
  let wt =
    change(
      app,
      wt,
      "scaffold: config, home page, smoke tests",
      [
        set("config/postsPerPage", "10"),
        set("pages/home", "\\page: Int. page * config/postsPerPage"),
        set("smoke/home", "pages/home 2"),
        /* p32: tests from the start */
        set("test/homePage", "[expect pages/home 1 == 10,\n expect pages/home 2 == 20]"),
      ],
    );
  let wt =
    change(
      app,
      wt,
      "slugs for post urls (base 1.0.0)",
      [
        graft("deps/base", v("base", "1.0.0")),
        set("lib/slug", "\\n: Int. deps/base/text/slugify n"),
        set("test/slug", "expect lib/slug 1 == 2"),
      ],
    );
  let wt =
    change(
      app,
      wt,
      "post pages (blog 1.0.0)",
      [
        graft("deps/blog", v("blog", "1.0.0")),
        set("pages/post", "\\id: Int. deps/blog/postUrl id"),
        set("smoke/post", "pages/post 7"),
      ],
    );
  let wt =
    change(
      app,
      wt,
      "post footer: reading time (stats 1.0.0)",
      [
        graft("deps/stats", v("stats", "1.0.0")),
        set("pages/postFooter", "\\n: Int. deps/stats/readingTime n"),
        set("smoke/footer", "pages/postFooter 300"),
      ],
    );
  let wt =
    change(
      app,
      wt,
      "comments under posts (comments 1.0.0)",
      [
        graft("deps/comments", v("comments", "1.0.0")),
        set("pages/comments", "\\x: Int. deps/comments/render x"),
        set("smoke/comments", "pages/comments 3"),
      ],
    );

  /* a search branch, beside two more changes on main */
  let branch = Change.on(app, ~id="search", ~name="search", wt.head);
  let branch =
    change(
      app,
      branch,
      "search page (search 1.0.0)",
      [graft("deps/search", v("search", "1.0.0")), set("pages/search", "\\q: Int. deps/search/rank (deps/search/applyFilters q) 2")],
    );
  let branch = change(app, branch, "search: smoke test", [set("smoke/search", "pages/search 4")]);
  let wt =
    change(
      app,
      wt,
      "request timing with logger 1.0.0",
      [
        graft("deps/logger", v("logger", "1.0.0")),
        set("lib/timing", "\\ms: Int. deps/logger/log ms + deps/logger/levels/info"),
        set("smoke/timing", "lib/timing 5"),
      ],
    );
  let wt = change(app, wt, "home: link each post by slug", [set("pages/home", "\\page: Int. page * config/postsPerPage + lib/slug page")]);
  let (wt, _) = Change.merge_into(app, wt, branch.head);
  let cloned_at = wt.head;
  /* p32: the home page test failed since links got slugs; catch it up */
  let wt =
    change(
      app,
      wt,
      "tests: the home page includes the slug",
      [set("test/homePage", "-- page * postsPerPage, plus the page's slug\n[expect pages/home 1 == 12,\n expect pages/home 2 == 23]")],
    );

  /* backport the escapeHtml fix into comments by pinning its base to 1.1.0 */
  let wt = Result.get_ok(Change.open_(app, ~from=[reg.party], wt, path("deps/comments")));
  let wt =
    change(
      app,
      wt,
      "comments: pin base 1.1.0 for the escapeHtml quote fix",
      [graft("deps/comments/deps/base", v("base", "1.1.0"))],
    );
  let wt =
    change(
      app,
      wt,
      "upgrade blog to 1.1.0: markdown post bodies",
      [graft("deps/blog", v("blog", "1.1.0")), set("pages/post", "\\id: Int. deps/blog/postUrl id + deps/blog/body id")],
    );
  /* upgrade comments, carrying the patch (1.1.0 still pins base 1.0.0) */
  let c110 = v("comments", "1.1.0");
  ignore(Remote.fetch(~into=app, ~from=[reg.party], ~limits=Remote.full, c110));
  let (wt, _) = Change.upgrade(app, {...wt, msg: "upgrade comments to 1.1.0 (edited marker), keeping our patch"}, path("deps/comments"), ~onto=c110);
  let wt = Change.new_change(app, wt);
  let wt =
    change(
      app,
      wt,
      "base 2.0.0: excerpts on the home page",
      [
        graft("deps/base", v("base", "2.0.0")),
        set("config/excerptLength", "140"),
        set("pages/excerpt", "\\n: Int. deps/base/text/truncate config/excerptLength n"),
        set("smoke/excerpt", "pages/excerpt 500"),
        set("test/excerpt", "[expect pages/excerpt 500 == 140, expect pages/excerpt 20 == 20]"),
      ],
    );
  let wt = change(app, wt, "launch: 20 posts per page", [set("config/postsPerPage", "20")]);
  let wt =
    change(
      app,
      wt,
      "tags and view counts (kit 1.0.0)",
      [
        graft("deps/kit", v("kit", "1.0.0")),
        set("config/site", "{title = \"inkwell\", perPage = config/postsPerPage}"),
        set("pages/tagCount", "\\(tags: [Int]). deps/kit/list/sum (deps/kit/list/map @Int @Int (\\n: Int. n * 2) tags)"),
        set("smoke/tags", "pages/tagCount [1, 2, 3]"),
        set("lib/views", "deps/kit/Counter.get (deps/kit/Counter.incr (deps/kit/Counter.incr deps/kit/Counter.empty))"),
        set("smoke/title", "config/site.title ++ \" / \" ++ (if config/site.perPage < 15 then \"short\" else \"long\")"),
        /* a type error, kept and marked: the rest of the tree still runs */
        set("lib/peek", "-- Counter.t is abstract: this is marked, not rejected\ndeps/kit/Counter.incr 3"),
        /* p32: one test passes, one is undecided (it reaches lib/peek's
           mark), one has a type error of its own (broken) */
        set("test/tags", "[expect pages/tagCount [1, 2, 3] == 12,\n expect deps/kit/option/withDefault @Int 0 (`None {}) == 0]"),
        set("test/views", "[expect lib/views == 2, expect deps/kit/Counter.get lib/peek == 4]"),
        set("test/site", "expect config/site.title == 3"),
      ],
    );
  /* p34: apps. The host package, a counter and a seed catcher, each tested
     by scripted runs written in the language */
  let wt =
    change(
      app,
      wt,
      "play: a counter and a seed catcher (host 1.0.0)",
      [
        graft("deps/host", v("host", "1.0.0")),
        set("play/counter/Msg", "type Msg = Inc | Dec | Reset"),
        set("play/counter/app", "{ init = 0,\n  update = \\m: Msg. \\n: Int. case m of { Inc -> n + 1 | Dec -> n - 1 | Reset -> 0 },\n  view = \\n: Int.\n    deps/host/Node.El \"div\" [deps/host/Attr.Class \"counter\"]\n      [ deps/host/Node.El \"button\" [deps/host/Attr.OnClick Msg.Dec] [deps/host/Node.Txt \"−\"],\n        deps/host/Node.El \"span\" [] [deps/host/Node.Txt (#showInt n)],\n        deps/host/Node.El \"button\" [deps/host/Attr.OnClick Msg.Inc] [deps/host/Node.Txt \"+\"],\n        deps/host/Node.El \"button\" [deps/host/Attr.OnClick Msg.Reset] [deps/host/Node.Txt \"reset\"] ] }"),
        set("play/counter/test", "-- a scripted run: fold the messages through update\nlet rec run = \\ms: [Msg]. \\n: Int. case ms of { [] -> n | m :: rest -> run rest (app.update m n) } in\n[ expect run [Msg.Inc, Msg.Inc, Msg.Inc, Msg.Dec] app.init == 2,\n  expect run [Msg.Inc, Msg.Reset, Msg.Dec] app.init == (0 - 1) ]"),
        set("play/seeds/Msg", "type Msg = Tick | Key Text"),
        set("play/seeds/clamp", "\\x: Int. if x < 0 then 0 else if 160 < x then 160 else x"),
        set("play/seeds/app", "-- a seed catcher: move the basket with the arrow keys\n{ init = {basket = 80, seedX = 100, seedY = 0, score = 0, missed = 0, rng = 7},\n  update = \\m: Msg. \\s: {basket: Int, seedX: Int, seedY: Int, score: Int, missed: Int, rng: Int}.\n    case m of {\n      Key k ->\n        if k == \"ArrowLeft\" then {s with basket = clamp (s.basket - 15)}\n        else if k == \"ArrowRight\" then {s with basket = clamp (s.basket + 15)}\n        else s\n    | Tick ->\n        if s.seedY < 180 then {s with seedY = s.seedY + 6}\n        else\n          let r = deps/kit/random/next s.rng in\n          let next = {s with seedY = 0, seedX = 10 + ((r / 65536) % 180), rng = r} in\n          if s.seedX < s.basket then {next with missed = s.missed + 1}\n          else if s.basket + 40 < s.seedX then {next with missed = s.missed + 1}\n          else {next with score = s.score + 1}\n    },\n  view = \\s: {basket: Int, seedX: Int, seedY: Int, score: Int, missed: Int, rng: Int}.\n    deps/host/Node.El \"div\" [deps/host/Attr.Class \"seeds\"]\n      [ deps/host/Node.Canvas 200 200\n          [ deps/host/Shape.Rect 0 0 200 200 \"#161922\",\n            deps/host/Shape.Rect s.basket 185 40 10 \"#7fd3a7\",\n            deps/host/Shape.Circle s.seedX s.seedY 5 \"#f6d76b\",\n            deps/host/Shape.Label 6 16 (\"caught \" ++ #showInt s.score ++ \"   missed \" ++ #showInt s.missed) \"#c9d1e1\" ],\n        deps/host/Node.El \"p\" [] [deps/host/Node.Txt \"← → to move\"] ],\n  subs = \\s: {basket: Int, seedX: Int, seedY: Int, score: Int, missed: Int, rng: Int}. [deps/host/Sub.Every 60 Msg.Tick, deps/host/Sub.Keys Msg.Key] }"),
        set("play/seeds/test", "let rec run = \\ms: [Msg]. \\s: {basket: Int, seedX: Int, seedY: Int, score: Int, missed: Int, rng: Int}. case ms of { [] -> s | m :: rest -> run rest (app.update m s) } in\nlet ticks = \\n: Int. let rec go = \\k: Int. if k < 1 then [] else Msg.Tick :: go (k - 1) in go n in\n[ expect (run [Msg.Key \"ArrowLeft\", Msg.Key \"ArrowLeft\"] app.init).basket == 50,\n  expect (run [Msg.Key \"ArrowRight\"] app.init).basket == 95,\n  -- the first seed falls at x 100; the basket starts at 80, so it is caught\n  expect (run (ticks 31) app.init).score == 1,\n  -- move away first: missed\n  expect (run (Msg.Key \"ArrowLeft\" :: Msg.Key \"ArrowLeft\" :: Msg.Key \"ArrowLeft\" :: ticks 31) app.init).missed == 1 ]"),
      ],
    );
  fetch_deps(app, reg, wt.head);

  /* the teammate, as a user would get there: clone the app's own code and
     history at the merge (no dependencies), then install, the UI's
     gesture: the code each dependency pins at that head, from the other
     parties, without history. Older commits' dependencies that the head no
     longer pins are not fetched. Then two changes and one in progress. */
  let mate = Remote.party("mate");
  ignore(Remote.fetch(~into=mate, ~from=[app], ~limits={Remote.history: None, grafts: false}, cloned_at));
  ignore(Remote.fetch(~into=mate, ~from=[reg.party, app], ~limits=Remote.shallow, cloned_at));
  let mt = Change.on(mate, ~id="mate", ~name="teammate", cloned_at);
  let mt = change(mate, mt, "home: 12 posts per page (design review)", [set("config/postsPerPage", "12")]);
  let mt =
    change(
      mate,
      mt,
      "post footer: comment count",
      [set("pages/postFooter", "\\n: Int. deps/stats/readingTime n + deps/comments/count n")],
    );
  let mt =
    Change.autowire(
      mate,
      Change.edit(
        mate,
        {...mt, msg: "wip: highlight matches in search results"},
        set("pages/search", "\\q: Int. deps/search/rank (deps/search/applyFilters q) 3"),
      ),
    );
  {reg, app, app_wt: wt, mate, mate_wt: mt};
};
