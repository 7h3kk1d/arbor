/* p35: a directory of files as a view of a party's working tree.
 *
 *   name.p38       a term: its text, byte for byte
 *   name.csv       p38: a data term, `name : Text`, the file's bytes (Datafile)
 *   name/          a directory (a dependency the user opened is one too)
 *   name.sealed    an entry kept by hash: "graft <hash>" (a dependency not
 *                  opened), "child <hash>", or "term <hash>" (a term this
 *                  store does not hold)
 *   name.conflict  p36: a term a merge could not decide, with every side's
 *                  text; writing name.p38 beside it resolves it
 *   ~wires         how this directory wires its children's open names, a
 *                  line each: "child name -> target" (or "-> ?clash …")
 *
 * Files are what an agent edits; they are not the source of truth. What a
 * directory is built on (its `from`), and whether it is an opened graft,
 * come from the head's own draft, so the files carry only what an author
 * writes. Reading the files back over the head's draft and building it gives
 * the head again when nothing was edited (the round trip). */

open Working;

let (+/+) = Filename.concat;

let ext = ".p38";
let sealed_ext = ".sealed";
let conflict_ext = ".conflict";
let wires_file = "~wires";

let show_wires = (w: Namespace.wires): string =>
  String.concat(
    "",
    List.concat_map(
      ((child, ws)) =>
        List.map(
          ((name, wire)) =>
            child
            ++ " "
            ++ name
            ++ " -> "
            ++ (
              switch (wire) {
              | Namespace.To(z) => z
              | Namespace.Clash({base, sides}) =>
                "?clash "
                ++ Disk.opt_hash(base)
                ++ " "
                ++ String.concat(" ", List.map(Disk.opt_hash, sides))
              }
            )
            ++ "\n",
          ws,
        ),
      w,
    ),
  );

let parse_wires = (s: string): Namespace.wires => {
  let lines = List.filter(l => String.trim(l) != "", String.split_on_char('\n', s));
  let ws =
    List.filter_map(
      l =>
        switch (Disk.words(l)) {
        | [child, name, "->", "?clash", base, ...sides] =>
          Some((child, (name, Namespace.Clash({base: Disk.hash_opt(base), sides: List.map(Disk.hash_opt, sides)}))))
        | [child, name, "->", z] => Some((child, (name, Namespace.To(z))))
        | _ => None
        },
      lines,
    );
  let children = List.sort_uniq(compare, List.map(fst, ws));
  Namespace.sort_wires(List.map(c => (c, List.filter_map(((c', w)) => c' == c ? Some(w) : None, ws)), children));
};

let show_sealed =
  fun
  | Namespace.Graft(h) => "graft " ++ h
  | Namespace.Child(h) => "child " ++ h
  | Namespace.Term(h) => "term " ++ h;

let parse_sealed = s =>
  switch (Disk.words(String.trim(s))) {
  | ["graft", h, ..._] => Some(Namespace.Graft(h))
  | ["child", h, ..._] => Some(Namespace.Child(h))
  | ["term", h, ..._] => Some(Namespace.Term(h))
  | _ => None
  };

/* ---- conflicts ---------------------------------------------------------------- */

/* p36: a conflicted term, shown so an agent can resolve it. The first line
   names the Conflict object (read back as the entry, so an untouched file
   keeps the conflict); the rest is for reading: each side's text, and what
   it was before. A side that is absent removed the term. */
/* after phase 5: which side was whose, when the merge or rebase that made
   the conflict recorded it: (yours, theirs, "merging ../x" or "rebasing onto
   ../x"). A side is None when that side had no such term. */
type sides = {
  yours: option(Hash.t),
  theirs: option(Hash.t),
  what: string,
};

let show_conflict = (~same_text=_ => [], ~sides: Hash.t => option(sides)=_ => None, st: Store.t, name: string, h: Hash.t): option(string) =>
  switch (Store.get(st, h)) {
  | Some(Store.Conflict(Store.L_text, {adds, removes})) =>
    let text =
      fun
      | Some(x) =>
        switch (Store.get(st, x)) {
        | Some(Store.Text(s)) => s
        | _ => "(not held here: " ++ Hash.short(x) ++ ")\n"
        }
      | None => "";
    let nl = s => s == "" || s.[String.length(s) - 1] == '\n' ? s : s ++ "\n";
    /* a side that removed it may have renamed it: a term elsewhere with the
       text it had before */
    let moved =
      List.concat_map(
        fun
        | Some(_) as x => same_text(text(x))
        | None => [],
        removes,
      );
    /* labelled and in a fixed order when the sides are known: yours, then
       theirs (phase 5: "side 1 was ours in one file and theirs in the
       other") */
    let known = Option.bind(sides(h), sd => List.mem(sd.yours, adds) && List.mem(sd.theirs, adds) && sd.yours != sd.theirs ? Some(sd) : None);
    let label = (i, x) =>
      switch (known) {
      | Some(sd) when x == sd.yours => "yours (this checkout, before " ++ sd.what ++ ")"
      | Some(sd) when x == sd.theirs => "theirs (" ++ sd.what ++ ")"
      | Some(_) => "another side"
      | None => Printf.sprintf("side %d", i + 1)
      };
    let adds =
      switch (known) {
      | Some(sd) => [sd.yours, sd.theirs, ...List.filter(x => x != sd.yours && x != sd.theirs, adds)]
      | None => adds
      };
    let side = (i, x) =>
      switch (x, moved) {
      | (Some(_), _) => "==== " ++ label(i, x) ++ " ====\n" ++ nl(text(x))
      | (None, []) => "==== " ++ label(i, x) ++ ": removed it ====\n"
      | (None, ps) =>
        "==== " ++ label(i, x) ++ ": removed it (or renamed it: " ++ String.concat(", ", ps) ++ " has the text it had before) ====\n"
      };
    let base =
      fun
      | Some(_) as x => "==== before (what both sides started from) ====\n" ++ nl(text(x))
      | None => "==== before: there was no " ++ name ++ " ====\n";
    Some(
      "conflict " ++ h ++ "\n"
      ++ "# A merge could not decide " ++ name ++ ": the sides below changed it differently.\n"
      ++ "# Resolve it by writing " ++ name ++ ext ++ " with the text you want (it may combine the\n"
      ++ "# sides); this file then goes away. Or run `p38 rm` on it to remove the term.\n"
      ++ (known != None ? "# Or keep one side as it is: p38 resolve --ours " ++ name ++ " (yours) or --theirs " ++ name ++ ".\n" : "")
      ++ "# Until then it is broken, and so is everything that uses it.\n\n"
      ++ String.concat("", List.mapi(side, adds))
      ++ String.concat("", List.map(base, removes)),
    );
  | _ => None
  };

let parse_conflict = s =>
  switch (Disk.words(List.hd(String.split_on_char('\n', s) @ [""]))) {
  | ["conflict", h, ..._] => Some(Namespace.Term(h))
  | _ => None
  };

/* ---- writing ---------------------------------------------------------------- */

/* the files a draft is, under `dir` (relative paths), with their contents;
   directories as Error(path) */
let rec files = (~st=?, ~same_text=?, ~sides=?, ~prefix="", d: draft): list((string, result(string, unit))) =>
  List.concat_map(
    ((n, it)) =>
      switch (it) {
      | Text(s) when Datafile.is_data(s) => [(prefix ++ n ++ Datafile.ext, Ok(Datafile.bytes(s)))]
      | Text(s) => [(prefix ++ n ++ ext, Ok(s))]
      | Sealed(Namespace.Term(h) as e) =>
        switch (Option.bind(st, st => show_conflict(~same_text?, ~sides?, st, prefix ++ n, h))) {
        | Some(c) => [(prefix ++ n ++ conflict_ext, Ok(c))]
        | None => [(prefix ++ n ++ sealed_ext, Ok(show_sealed(e) ++ "\n"))]
        }
      | Sealed(e) => [(prefix ++ n ++ sealed_ext, Ok(show_sealed(e) ++ "\n"))]
      | Wires(w) => [(prefix ++ wires_file, Ok(show_wires(w)))]
      | Dir(sub) => [(prefix ++ n, Error()), ...files(~st?, ~same_text?, ~sides?, ~prefix=prefix ++ n ++ "/", sub.items)]
      },
    d,
  );

let ours = f =>
  Filename.check_suffix(f, ext)
  || Filename.check_suffix(f, Datafile.ext)
  || Filename.check_suffix(f, sealed_ext)
  || Filename.check_suffix(f, conflict_ext)
  || f == wires_file;

/* Make `root` hold exactly the draft's files: write what differs, remove our
   files and empty directories that are no longer in it. Other files (and
   .arbor) are left alone. With the store, a conflicted term is written as
   name.conflict (its sides), else as name.sealed. */
let write = (~st=?, ~sides=?, root: string, d: draft) => {
  let texts = List.filter_map(((p, c)) => switch (c) { | Ok(s) when Filename.check_suffix(p, ext) => Some((s, Filename.chop_suffix(p, ext))) | _ => None }, files(d));
  let same_text = s => List.filter_map(((s', p)) => s' == s ? Some(p) : None, texts);
  let want = files(~st?, ~same_text, ~sides?, d);
  List.iter(
    ((p, c)) =>
      switch (c) {
      | Error () => Disk.mkdirs(root +/+ p)
      | Ok(s) =>
        let f = root +/+ p;
        if (!Sys.file_exists(f) || Disk.read_file(f) != s) {
          Disk.write_file(f, s);
        };
      },
    want,
  );
  let rec prune = rel => {
    let dir = rel == "" ? root : root +/+ rel;
    Array.iter(
      f => {
        let r = rel == "" ? f : rel ++ "/" ++ f;
        let full = root +/+ r;
        if (f == ".arbor" || String.length(f) > 0 && f.[0] == '.') {
          ();
        } else if (Sys.is_directory(full)) {
          prune(r);
          if (!List.mem_assoc(r, want) && Sys.readdir(full) == [||]) {
            Sys.rmdir(full);
          };
        } else if (ours(f) && !List.mem_assoc(r, want)) {
          Sys.remove(full);
        };
      },
      Sys.readdir(dir),
    );
  };
  prune("");
};

/* ---- reading ------------------------------------------------------------------ */

/* The draft the files are, over `head` (the head's draft: it says what each
   existing directory is built on). Kept in the head's order, new names
   after, sorted. */
let rec read = (root: string, ~head: draft): draft => {
  let names = List.sort(compare, Array.to_list(Sys.readdir(root)));
  let from_disk =
    List.filter_map(
      f => {
        let full = root +/+ f;
        if (f == ".arbor" || String.length(f) > 0 && f.[0] == '.') {
          None;
        } else if (Sys.is_directory(full)) {
          let (from, graft, sub_head) =
            switch (Working.find_item(head, f, ~slot=true)) {
            | Some(Dir(d)) => (d.from, d.graft, d.items)
            | _ => (None, false, [])
            };
          Some((f, Dir({from, graft, items: read(full, ~head=sub_head)})));
        } else if (f == wires_file) {
          let w = parse_wires(Disk.read_file(full));
          w == [] ? None : Some((Working.wires_name, Wires(w)));
        } else if (Filename.check_suffix(f, ext)) {
          Some((Filename.chop_suffix(f, ext), Text(Disk.read_file(full))));
        } else if (Filename.check_suffix(f, Datafile.ext)) {
          Some((Filename.chop_suffix(f, Datafile.ext), Text(Datafile.of_file(Disk.read_file(full)))));
        } else if (Filename.check_suffix(f, sealed_ext)) {
          Option.map(e => (Filename.chop_suffix(f, sealed_ext), Sealed(e)), parse_sealed(Disk.read_file(full)));
        } else if (Filename.check_suffix(f, conflict_ext)) {
          /* written text beside it resolves the conflict */
          let n = Filename.chop_suffix(f, conflict_ext);
          Sys.file_exists(root +/+ n ++ ext)
            ? None : Option.map(e => (n, Sealed(e)), parse_conflict(Disk.read_file(full)));
        } else {
          None;
        };
      },
      names,
    );
  /* by name and kind: `parse.p38` and `parse/` are two items */
  let key = ((n, i)) => (n, Working.item_slot(i));
  let get = (k, d) => List.find_opt(x => key(x) == k, d);
  let known = List.filter_map(x => get(key(x), from_disk), head);
  let fresh = List.filter(x => get(key(x), head) == None, from_disk);
  known @ fresh;
};
