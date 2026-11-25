/* p35: a directory of files as a view of a party's working tree.
 *
 *   name.p35       a term: its text, byte for byte
 *   name/          a directory (a dependency the user opened is one too)
 *   name.sealed    an entry kept by hash: "graft <hash>" (a dependency not
 *                  opened), "child <hash>", or "term <hash>" (a conflict, or
 *                  a term this store does not hold)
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

let ext = ".p35";
let sealed_ext = ".sealed";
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

/* ---- writing ---------------------------------------------------------------- */

/* the files a draft is, under `dir` (relative paths), with their contents;
   directories as Error(path) */
let rec files = (~prefix="", d: draft): list((string, result(string, unit))) =>
  List.concat_map(
    ((n, it)) =>
      switch (it) {
      | Text(s) => [(prefix ++ n ++ ext, Ok(s))]
      | Sealed(e) => [(prefix ++ n ++ sealed_ext, Ok(show_sealed(e) ++ "\n"))]
      | Wires(w) => [(prefix ++ wires_file, Ok(show_wires(w)))]
      | Dir(sub) => [(prefix ++ n, Error()), ...files(~prefix=prefix ++ n ++ "/", sub.items)]
      },
    d,
  );

let ours = f =>
  Filename.check_suffix(f, ext) || Filename.check_suffix(f, sealed_ext) || f == wires_file;

/* Make `root` hold exactly the draft's files: write what differs, remove our
   files and empty directories that are no longer in it. Other files (and
   .arbor) are left alone. */
let write = (root: string, d: draft) => {
  let want = files(d);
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
            switch (List.assoc_opt(f, head)) {
            | Some(Dir(d)) => (d.from, d.graft, d.items)
            | _ => (None, false, [])
            };
          Some((f, Dir({from, graft, items: read(full, ~head=sub_head)})));
        } else if (f == wires_file) {
          let w = parse_wires(Disk.read_file(full));
          w == [] ? None : Some((Working.wires_name, Wires(w)));
        } else if (Filename.check_suffix(f, ext)) {
          Some((Filename.chop_suffix(f, ext), Text(Disk.read_file(full))));
        } else if (Filename.check_suffix(f, sealed_ext)) {
          Option.map(e => (Filename.chop_suffix(f, sealed_ext), Sealed(e)), parse_sealed(Disk.read_file(full)));
        } else {
          None;
        };
      },
      names,
    );
  let known = List.filter_map(((n, _)) => List.mem_assoc(n, from_disk) ? Some((n, List.assoc(n, from_disk))) : None, head);
  let fresh = List.filter(((n, _)) => !List.mem_assoc(n, head), from_disk);
  known @ fresh;
};
