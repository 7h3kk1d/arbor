/* Registry — an npm/pypi-style directory of packages, as a party.
 *
 * Each package is its own working tree in the registry's store, so its
 * causal is its version chain (v1 → v2 → v3, one change per version, the
 * version as the message). The index is another working tree whose entries
 * are tags: `base/v2` is a Graft slot holding base's v2 commit, `base/latest`
 * the newest. Tags are hashed and fetchable like anything else, and each
 * package directory's own causal in the index is its publish log.
 *
 * Unlisting edits the index only. Objects stay servable by hash: a
 * dependent pins a hash, not a name, so unlisting stops new grafts by name
 * and breaks nobody (the left-pad case). Making a removal *take effect* (a
 * leaked secret, malware) is a different mechanism (open-questions.md). */

type t = {
  party: Remote.party,
  mutable index: Working.t,
  pkgs: Hashtbl.t(string, Working.t),
};

let create = () => {
  let party = Remote.party("registry");
  {
    party,
    index: Working.create(party.st, ~id="index", ~name="index"),
    pkgs: Hashtbl.create(8),
  };
};

/* A commit on a package's own history that is not (yet) a release: one
   change, closed. Returns the commit. */
let develop = (reg: t, ~pkg, ~msg, f: Working.draft => Working.draft): Hash.t => {
  let p = reg.party;
  let wt =
    switch (Hashtbl.find_opt(reg.pkgs, pkg)) {
    | Some(wt) => wt
    | None => Working.create(p.st, ~id=pkg, ~name=pkg)
    };
  let wt = Change.edit(p, {...wt, msg}, f);
  Hashtbl.replace(reg.pkgs, pkg, Change.new_change(p, wt));
  wt.head;
};

/* Release a package's newest commit as `version`: tag it in the index
   (`pkg/version`, and `pkg/latest`). */
let release = (reg: t, ~pkg, ~version): Hash.t => {
  let p = reg.party;
  let c = Hashtbl.find(reg.pkgs, pkg).head;
  let idx =
    Change.edit(p, {...reg.index, msg: "publish " ++ pkg ++ "@" ++ version}, d =>
      Working.graft(Working.graft(d, [pkg, version], c), [pkg, "latest"], c)
    );
  reg.index = Change.new_change(p, idx);
  c;
};

/* one commit, released: the version is the message */
let publish = (reg: t, ~pkg, ~version, draft: Working.draft): Hash.t => {
  ignore(develop(reg, ~pkg, ~msg=version, _ => draft));
  release(reg, ~pkg, ~version);
};

let lookup = (reg: t, ~pkg, ~version): option(Hash.t) =>
  Translate.descend(reg.party.st, reg.index.head, [pkg, version]);

let unlist = (reg: t, ~pkg): unit => {
  let p = reg.party;
  let idx =
    Change.edit(p, {...reg.index, msg: "unlist " ++ pkg}, d =>
      Working.remove(d, [pkg])
    );
  reg.index = Change.new_change(p, idx);
};

/* the tags in one version of the index: (pkg, version, commit) */
let tags_at = (reg: t, index: Hash.t): list((string, string, Hash.t)) =>
  switch (Translate.view(reg.party.st, index)) {
  | None => []
  | Some(ns) =>
    List.concat_map(
      ((pkg, c)) =>
        switch (Translate.view(reg.party.st, c)) {
        | None => []
        | Some(vs) =>
          List.map(((v, h)) => (pkg, v, h), Namespace.children(vs))
        },
      Namespace.children(ns),
    )
  };

/* every listed tag */
let listed = (reg: t) => tags_at(reg, reg.index.head);

/* every tag the index ever held, unlisted ones included: unlisting edits
   the index, not its history, so a version once published stays a version */
let ever_listed = (reg: t) =>
  List.sort_uniq(
    compare,
    List.concat_map(((h, _, _)) => tags_at(reg, h), Translate.history(reg.party.st, reg.index.head)),
  );

/* Is this commit upstream: on a package's history as the registry
   published it (released or not, listed or not)? What a merge replays
   patches against (Merge.merge ~upstream). */
let upstream = (reg: t): (Hash.t => bool) => {
  let seen = Hashtbl.create(64);
  Hashtbl.iter(
    (_, wt: Working.t) =>
      List.iter(h => Hashtbl.replace(seen, h, ()), Dag.ancestors(reg.party.st, wt.head)),
    reg.pkgs,
  );
  h => Hashtbl.mem(seen, h);
};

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
  Option.map(
    ((pkg, v, _, n)) =>
      pkg ++ "@" ++ v ++ (n == 0 ? "" : Printf.sprintf(" + %d patch%s", n, n == 1 ? "" : "es")),
    release_in(tags, ~st, h),
  );
};
