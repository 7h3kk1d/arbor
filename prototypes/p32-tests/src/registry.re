/* Registry — an npm/pypi-style directory of packages, as a party.
 *
 * Nothing special: one working tree, in the nested shape like any other.
 *
 *   packages/<pkg>/          a Graft holding the package's line: a package
 *                            is its own boundary (names resolve within it,
 *                            as when a consumer grafts it), and developing
 *                            it is editing inside the graft, a commit on
 *                            that line, released or not
 *   index/<pkg>/<version>    a tag: a Graft slot holding a commit on that
 *                            line; <pkg>/latest the newest release. The
 *                            directory's causal is the package's publish log
 *
 * So everything a consumer needs is content: the tags, the lines, and so
 * what is upstream (`upstream_in`), from whatever it has fetched.
 *
 * Unlisting edits index/ only. Objects stay servable by hash: a dependent
 * pins a hash, not a name, so unlisting stops new grafts by name and breaks
 * nobody (the left-pad case). Making a removal *take effect* (a leaked
 * secret, malware) is a different mechanism (open-questions.md). */

type t = {
  party: Remote.party,
  mutable root: Working.t,
};

let create = () => {
  let party = Remote.party("registry");
  {party, root: Working.create(party.st, ~id="registry", ~name="registry")};
};

/* one change to the registry's tree, closed; `wire` names a package whose
   open names the editor wires (inside it) before the change closes */
let change = (~wire=?, reg: t, ~msg, f) => {
  let p = reg.party;
  let wt = Change.edit(p, {...reg.root, msg}, f);
  let wt =
    switch (wire) {
    | Some(pkg) => Change.autowire(~at=["packages", pkg], p, wt)
    | None => wt
    };
  reg.root = Change.new_change(p, wt);
};

/* a package's line: the causal at packages/<pkg> */
let head = (reg: t, ~pkg) => Translate.descend(reg.party.st, reg.root.head, ["packages", pkg]);

/* A commit on a package's line that is not (yet) a release. Returns it. */
let develop = (reg: t, ~pkg, ~msg, f: Working.draft => Working.draft): Hash.t => {
  let path = ["packages", pkg];
  change(~wire=pkg, reg, ~msg, d => {
    /* unfold the package's graft (a new package starts a new line) */
    let d = Result.value(Working.open_(reg.party.st, d, path), ~default=d);
    Working.update_at(d, path, cur =>
      switch (cur) {
      | Some(Working.Dir(dir)) => Some(Working.Dir({...dir, graft: true, items: f(dir.items)}))
      | _ => Some(Working.Dir({from: None, graft: true, items: f([])}))
      }
    );
  });
  Option.get(head(reg, ~pkg));
};

/* Release a package's newest commit as `version`: tag it in the index
   (`index/pkg/version`, and `index/pkg/latest`). */
let release = (reg: t, ~pkg, ~version): Hash.t => {
  let c = Option.get(head(reg, ~pkg));
  change(reg, ~msg="publish " ++ pkg ++ "@" ++ version, d =>
    Working.graft(Working.graft(d, ["index", pkg, version], c), ["index", pkg, "latest"], c)
  );
  c;
};

/* one commit, released: the version is the message */
let publish = (reg: t, ~pkg, ~version, draft: Working.draft): Hash.t => {
  ignore(develop(reg, ~pkg, ~msg=version, _ => draft));
  release(reg, ~pkg, ~version);
};

let lookup = (reg: t, ~pkg, ~version): option(Hash.t) =>
  Translate.descend(reg.party.st, reg.root.head, ["index", pkg, version]);

let unlist = (reg: t, ~pkg): unit =>
  change(reg, ~msg="unlist " ++ pkg, d => Working.remove(d, ["index", pkg]));

/* the tags in one version of the registry's tree: (pkg, version, commit) */
let tags_in = (st, root: Hash.t): list((string, string, Hash.t)) =>
  switch (Option.bind(Translate.descend(st, root, ["index"]), Translate.view(st))) {
  | None => []
  | Some(ns) =>
    List.concat_map(
      ((pkg, c)) =>
        switch (Translate.view(st, c)) {
        | None => []
        | Some(vs) => List.map(((v, h)) => (pkg, v, h), Namespace.children(vs))
        },
      Namespace.children(ns),
    )
  };

/* every listed tag */
let listed = (reg: t) => tags_in(reg.party.st, reg.root.head);

/* every tag the index ever held, unlisted ones included: unlisting edits
   the index, not its history, so a version once published stays a version */
let ever_listed = (reg: t) =>
  List.sort_uniq(
    compare,
    List.concat_map(
      ((h, _, _)) => tags_in(reg.party.st, h),
      Translate.history(reg.party.st, reg.root.head),
    ),
  );

/* Is this commit upstream: on a package's line as the registry published
   it (released or not, listed or not)? Read from a registry tree `root` in
   `st`, so any party that fetched it can tell. What a merge replays patches
   against (Merge.merge ~upstream). */
let upstream_in = (st, root: Hash.t): (Hash.t => bool) => {
  let seen = Hashtbl.create(64);
  List.iter(
    ((r, _, _)) =>
      switch (Option.bind(Translate.descend(st, r, ["packages"]), Translate.view(st))) {
      | None => ()
      | Some(ns) =>
        List.iter(
          ((_, c)) =>
            if (!Hashtbl.mem(seen, c)) {
              List.iter(h => Hashtbl.replace(seen, h, ()), Dag.ancestors(st, c));
            },
          Namespace.children(ns),
        )
      },
    Translate.history(st, root),
  );
  h => Hashtbl.mem(seen, h);
};

let upstream = (reg: t) => upstream_in(reg.party.st, reg.root.head);

/* where a dependency commit, read in `st`, leaves upstream: its patches are
   the commits above it */
let upstream_point = (reg: t, ~st, h) => Merge.upstream_point(st, upstream(reg), h);

/* The release a dependency commit sits on: the nearest published version
   along first parents, and how many local commits (patches) are on top.
   None for a merge of two versions or a history the index does not know. */
let release_in = (tags, ~st, h: Hash.t) => {
  let tag = h => List.find_opt(((_, _, c)) => Hash.equal(c, h), tags);
  let rec up = (h, n) =>
    switch (tag(h)) {
    | Some((pkg, v, c)) => Some((pkg, v, c, n))
    | None =>
      switch (Store.get_causal(st, h)) {
      | Some(Causal.Commit({parents: [p], _})) => up(p, n + 1)
      | _ => None
      }
    };
  up(h, 0);
};

/* (package, version, release commit, patches on top) */
let release_of = (reg: t, ~st, h) =>
  release_in(List.filter(((_, v, _)) => v != "latest", ever_listed(reg)), ~st, h);

/* A human name for a causal, read in `st` (which may be a consumer's
   store, holding patches the registry never saw):
     "comments@v2"             a published version
     "comments@v1 + 1 patch"   local commits on top of one (first parents)
   None for anything else (a merge of two versions, or an unknown history).
   Labels come from the registry's index, so only text-level causals have
   them. */
let label = (~level=Store.L_text, reg: t, ~st: Store.t, h: Hash.t): option(string) => {
  /* at another level, a tag is matched by its image there (for the tags
     this store holds) */
  let tags =
    List.filter_map(
      ((p, v, c)) =>
        if (v == "latest") {
          None;
        } else if (level == Store.L_text) {
          Some((p, v, c));
        } else if (Store.mem(st, c)) {
          Some((p, v, Translate.at(st, level, c)));
        } else {
          None;
        },
      ever_listed(reg),
    );
  let patches = n => n == 0 ? "" : Printf.sprintf(" + %d patch%s", n, n == 1 ? "" : "es");
  switch (release_in(tags, ~st, h)) {
  | Some((pkg, v, _, n)) => Some(pkg ++ "@" ++ v ++ patches(n))
  | None when level == Store.L_text =>
    /* not on a release: a commit on a package's line, named by its hash */
    let rst = reg.party.st;
    let lines =
      switch (Option.bind(Translate.descend(rst, reg.root.head, ["packages"]), Translate.view(rst))) {
      | Some(ns) => Namespace.children(ns)
      | None => []
      };
    let up = upstream(reg);
    let rec point = (h, n) =>
      if (up(h)) {
        Some((h, n));
      } else {
        switch (Store.get_causal(st, h)) {
        | Some(Causal.Commit({parents: [p], _})) => point(p, n + 1)
        | _ => None
        };
      };
    Option.bind(point(h, 0), ((c, n)) =>
      List.find_map(
        ((pkg, line)) => List.mem(c, Dag.ancestors(rst, line)) ? Some(pkg ++ "#" ++ Hash.short(c) ++ patches(n)) : None,
        lines,
      )
    );
  | None => None
  };
};
