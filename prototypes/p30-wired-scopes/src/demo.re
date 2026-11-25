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
      set("text/slugify", "\\n. n + 1"),
      set("text/wordCount", "\\n. n * 2"),
      set("text/leftPad", "\\n. n + 1000"),
      set("html/escapeHtml", "\\n. n + 100"),
    ],
  );
  dev(
    "base",
    "time: parseTimestamp",
    [
      set("time/secondsPerMinute", "60"),
      set("time/parseTimestamp", "\\n. n * secondsPerMinute"),
    ],
  );
  dev("base", "url: parseQuery", [set("url/parseQuery", "\\q. q + 10")]);
  rel("base", "1.0.0");
  let b100 = v("base", "1.0.0");

  dev(
    "logger",
    "log lines, left-padded",
    [
      graft("deps/base", b100),
      set("levels/info", "1"),
      set("levels/warn", "2"),
      set("log", "\\n. deps/base/text/leftPad n"),
    ],
  );
  rel("logger", "1.0.0");

  dev("stats", "readingTime from wordCount", [graft("deps/base", b100), set("readingTime", "\\n. deps/base/text/wordCount n + 1")]);
  rel("stats", "1.0.0");

  dev(
    "search",
    "applyFilters over query and date",
    [
      graft("deps/base", b100),
      set("applyFilters", "\\q. deps/base/url/parseQuery q + deps/base/time/parseTimestamp q"),
    ],
  );
  dev("search", "rank results by score and boost", [set("rank", "\\score boost. score * boost")]);
  rel("search", "1.0.0");

  let render = "\\x. deps/base/html/escapeHtml x + deps/base/time/parseTimestamp x";
  dev("comments", "render: escaped body and timestamp", [graft("deps/base", b100), set("render", render)]);
  dev(
    "comments",
    "count and thread depth",
    [
      set("count", "\\n. if n < 1 then 0 else n"),
      set("thread/maxDepth", "5"),
      set("thread/indent", "\\depth. if depth < maxDepth then depth + 1 else maxDepth"),
    ],
  );
  rel("comments", "1.0.0");

  let post_url = "\\n. deps/base/text/slugify n * 10";
  dev("blog", "postUrl from the slug", [graft("deps/base", b100), set("postUrl", post_url)]);
  dev("blog", "feed: entry count", [set("feed/pageSize", "10"), set("feed/entryCount", "\\n. if n < pageSize then n else pageSize")]);
  rel("blog", "1.0.0");

  /* base 1.1.0: three fixes */
  dev("base", "slugify: collapse repeated dashes", [set("text/slugify", "\\n. n + 2")]);
  dev("base", "escapeHtml: escape quotes too (XSS in attributes)", [set("html/escapeHtml", "\\n. n + 200")]);
  dev("base", "parseTimestamp: off by one at midnight", [set("time/parseTimestamp", "\\n. n * secondsPerMinute + 1")]);
  rel("base", "1.1.0");
  let b110 = v("base", "1.1.0");

  dev(
    "markdown",
    "render and heading",
    [
      graft("deps/base", b110),
      set("render", "\\n. deps/base/html/escapeHtml n + 1"),
      set("heading", "\\level n. level * 100 + render n"),
    ],
  );
  rel("markdown", "1.0.0");
  let md100 = v("markdown", "1.0.0");

  dev("blog", "bump base to 1.1.0 (slug fix)", [graft("deps/base", b110)]);
  dev("blog", "post bodies through markdown", [graft("deps/markdown", md100), set("body", "\\n. deps/markdown/render n")]);
  rel("blog", "1.1.0");

  dev("comments", "render: mark edited comments", [set("render", render ++ " + 1")]);
  rel("comments", "1.1.0");
  dev("comments", "bump base to 1.1.0 (escapeHtml fix)", [graft("deps/base", b110)]);
  rel("comments", "1.2.0");

  dev("search", "rank: boost recent posts", [set("rank", "\\score boost. score * boost + 1")]);
  rel("search", "1.1.0");

  /* base 2.0.0: truncate, and a breaking wordCount */
  dev("base", "text: truncate", [set("text/truncate", "\\max n. if n < max then n else max")]);
  dev("base", "wordCount: hyphenated words count once", [set("text/wordCount", "\\n. n * 3")]);
  dev("base", "leftPad: document, reformat", [set("text/leftPad", "-- pad on the left to a fixed width\n\\n.   n + 1000")]);
  rel("base", "2.0.0");
  let b200 = v("base", "2.0.0");

  dev(
    "blog",
    "excerpts with truncate; base 2.0.0",
    [graft("deps/base", b200), set("excerpt", "\\len n. deps/base/text/truncate len n")],
  );
  rel("blog", "2.0.0");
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
        set("pages/home", "\\page. page * config/postsPerPage"),
        set("smoke/home", "pages/home 2"),
      ],
    );
  let wt =
    change(
      app,
      wt,
      "slugs for post urls (base 1.0.0)",
      [graft("deps/base", v("base", "1.0.0")), set("lib/slug", "\\n. deps/base/text/slugify n")],
    );
  let wt =
    change(
      app,
      wt,
      "post pages (blog 1.0.0)",
      [
        graft("deps/blog", v("blog", "1.0.0")),
        set("pages/post", "\\id. deps/blog/postUrl id"),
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
        set("pages/postFooter", "\\n. deps/stats/readingTime n"),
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
        set("pages/comments", "\\x. deps/comments/render x"),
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
      [graft("deps/search", v("search", "1.0.0")), set("pages/search", "\\q. deps/search/rank (deps/search/applyFilters q) 2")],
    );
  let branch = change(app, branch, "search: smoke test", [set("smoke/search", "pages/search 4")]);
  let wt =
    change(
      app,
      wt,
      "request timing with logger 1.0.0",
      [
        graft("deps/logger", v("logger", "1.0.0")),
        set("lib/timing", "\\ms. deps/logger/log ms + deps/logger/levels/info"),
        set("smoke/timing", "lib/timing 5"),
      ],
    );
  let wt = change(app, wt, "home: link each post by slug", [set("pages/home", "\\page. page * config/postsPerPage + lib/slug page")]);
  let (wt, _) = Change.merge_into(app, wt, branch.head);
  let cloned_at = wt.head;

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
      [graft("deps/blog", v("blog", "1.1.0")), set("pages/post", "\\id. deps/blog/postUrl id + deps/blog/body id")],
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
        set("pages/excerpt", "\\n. deps/base/text/truncate config/excerptLength n"),
        set("smoke/excerpt", "pages/excerpt 500"),
      ],
    );
  let wt = change(app, wt, "launch: 20 posts per page", [set("config/postsPerPage", "20")]);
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
      [set("pages/postFooter", "\\n. deps/stats/readingTime n + deps/comments/count n")],
    );
  let mt =
    Change.autowire(
      mate,
      Change.edit(
        mate,
        {...mt, msg: "wip: highlight matches in search results"},
        set("pages/search", "\\q. deps/search/rank (deps/search/applyFilters q) 3"),
      ),
    );
  {reg, app, app_wt: wt, mate, mate_wt: mt};
};
