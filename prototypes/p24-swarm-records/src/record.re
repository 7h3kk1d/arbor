/* Declaration records — the only way anything mutable is expressed.
 *
 * p23 had four pieces of mutable state: a cell's text, a canvas's context
 * rows, which cells exist, and a cell's trail. Each is now a set of immutable
 * records. A record is one declaration plus the hashes of the records it
 * supersedes. It never edits them. A key's current value is computed by a
 * view (see `World`) as the records for that key that nothing in the view
 * supersedes: its *heads*.
 *
 * The author, wall time and rationale are not part of a record's identity.
 * They are attached by `World` as aspects. So two actors who make the same
 * decision from the same state write the same record, and concurrent
 * agreement never diverges. */

type actor = string;

/* A cell is minted by the actor that creates it, and keeps its id across
   every edit to its text: the id is the cross-edit identity p23 inherited
   from the editor. The minting actor owns it, and only its `Publish` records
   count. */
type cell = {
  owner: actor,
  name: string,
};

type canvas = string;

/* A requirement path: the bindings through which a free name was reached,
   ending in the name. `["step"]` is a cell's own free `step`;
   `["inc", "step"]` is the free `step` of what `inc` resolved to. */
type path = list(string);

let path_to_string = (p: path) => String.concat("/", p);

let path_of_string = (s: string): path => String.split_on_char('/', s);

let last = (p: path) => List.nth(p, List.length(p) - 1);

type entry =
  | Live(cell) /* follow the cell's `Point` head: drafts */
  | Published(cell) /* follow the owner's `Publish` head: decisions */
  | Pinned(Hash.t) /* this exact linked term */
  | Rename(string); /* leave it free, under another name */

type decl =
  | Place(cell, canvas)
  | Unplace(cell)
  | Point(cell, Hash.t) /* text hash */
  | Publish(cell, Hash.t, Hash.t) /* linked hash, the text hash it came from */
  | Bind(canvas, path, entry)
  | Unbind(canvas, path)
  /* the requirement at `path` *is* this canvas's own `name`; followed for
     exactly one hop */
  | Wire(canvas, path, string);

type key =
  | K_place(cell)
  | K_point(cell)
  | K_publish(cell)
  | K_binding(canvas, path);

let key_of =
  fun
  | Place(c, _)
  | Unplace(c) => K_place(c)
  | Point(c, _) => K_point(c)
  | Publish(c, _, _) => K_publish(c)
  | Bind(k, p, _)
  | Unbind(k, p)
  | Wire(k, p, _) => K_binding(k, p);

type t = {
  decl,
  supersedes: list(Hash.t) /* sorted, unique */
};

let make = (decl, supersedes) => {
  decl,
  supersedes: List.sort_uniq(Hash.compare, supersedes),
};

let put_cell = (p: Hash.token => unit, c: cell) => {
  p(Text(c.owner));
  p(Text(c.name));
};

let put_path = (p: Hash.token => unit, path: path) => {
  p(Nat(List.length(path)));
  List.iter(s => p(Text(s)), path);
};

let put_entry = (p: Hash.token => unit, e: entry) =>
  switch (e) {
  | Live(c) =>
    p(Tag(0));
    put_cell(p, c);
  | Published(c) =>
    p(Tag(1));
    put_cell(p, c);
  | Pinned(h) =>
    p(Tag(2));
    p(Hashed(h));
  | Rename(y) =>
    p(Tag(3));
    p(Text(y));
  };

let put = (p: Hash.token => unit, r: t): unit => {
  switch (r.decl) {
  | Place(c, k) =>
    p(Tag(0));
    put_cell(p, c);
    p(Text(k));
  | Unplace(c) =>
    p(Tag(1));
    put_cell(p, c);
  | Point(c, th) =>
    p(Tag(2));
    put_cell(p, c);
    p(Hashed(th));
  | Publish(c, lh, th) =>
    p(Tag(3));
    put_cell(p, c);
    p(Hashed(lh));
    p(Hashed(th));
  | Bind(k, path, e) =>
    p(Tag(4));
    p(Text(k));
    put_path(p, path);
    put_entry(p, e);
  | Unbind(k, path) =>
    p(Tag(5));
    p(Text(k));
    put_path(p, path);
  | Wire(k, path, n) =>
    p(Tag(6));
    p(Text(k));
    put_path(p, path);
    p(Text(n));
  };
  p(Nat(List.length(r.supersedes)));
  List.iter(h => p(Hashed(h)), r.supersedes);
};

let show_cell = (c: cell) => c.owner ++ ":" ++ c.name;

let show_entry =
  fun
  | Live(c) => "live " ++ show_cell(c)
  | Published(c) => "published " ++ show_cell(c)
  | Pinned(h) => "pinned " ++ Hash.short(h)
  | Rename(y) => "?" ++ y;

let show_decl =
  fun
  | Place(c, k) => "place " ++ show_cell(c) ++ " in " ++ k
  | Unplace(c) => "unplace " ++ show_cell(c)
  | Point(c, th) => "point " ++ show_cell(c) ++ " at " ++ Hash.short(th)
  | Publish(c, lh, _) => "publish " ++ show_cell(c) ++ " as " ++ Hash.short(lh)
  | Bind(k, p, e) => k ++ ": " ++ path_to_string(p) ++ " ↦ " ++ show_entry(e)
  | Unbind(k, p) => k ++ ": unbind " ++ path_to_string(p)
  | Wire(k, p, n) => k ++ ": wire " ++ path_to_string(p) ++ " = " ++ n;

let show = (r: t) =>
  show_decl(r.decl)
  ++ (
    switch (r.supersedes) {
    | [] => ""
    | hs =>
      " (supersedes " ++ String.concat(", ", List.map(h => Hash.short(h), hs)) ++ ")"
    }
  );
