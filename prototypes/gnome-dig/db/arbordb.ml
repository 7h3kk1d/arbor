(* gnome-dig: a checkout's store in SQLite.

   <checkout>/.arbor/arbor.db, the history: what a party authors (text-level
   objects, in Disk's encodings, verified against their hash when read), its
   state and its oplog. It replaces .arbor/objects/<hash>, .arbor/state and
   .arbor/oplog, and is kept out of git.

   <checkout>/.arbor/cache.db, a cache and nothing more: the pipeline's
   memoised arrows (arrow, input, key -> output) and the objects they made,
   from earlier runs, so an unchanged term is not parsed, checked, compiled or
   run again. Its objects are OCaml's own marshalling of Store.obj, internal
   to this build: the cache is keyed to the build (the executable's digest)
   and emptied when that changes. Deleting it loses nothing but time. *)

open P37_substrate

let ( +/+ ) = Filename.concat
let history_path root = Disk.arbor root +/+ "arbor.db"
let cache_path root = Disk.arbor root +/+ "cache.db"

(* ---- the history ---------------------------------------------------------------- *)

type history = {
  db : Sqlite.db;
  get_obj : Sqlite.stmt;
  all_objs : Sqlite.stmt;
  has_obj : Sqlite.stmt;
  put_obj : Sqlite.stmt;
  get_kv : Sqlite.stmt;
  put_kv : Sqlite.stmt;
  known : (string, unit) Hashtbl.t; (* hashes the database holds, as far as this run knows *)
}

let histories : (string, history) Hashtbl.t = Hashtbl.create 4

let history root =
  let path = history_path root in
  match Hashtbl.find_opt histories path with
  | Some h -> h
  | None ->
      Disk.mkdirs (Disk.arbor root);
      let db = Sqlite.open_ path in
      Sqlite.exec db
        "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;\n\
         CREATE TABLE IF NOT EXISTS objects (hash TEXT PRIMARY KEY, body BLOB NOT NULL) WITHOUT ROWID;\n\
         CREATE TABLE IF NOT EXISTS kv (k TEXT PRIMARY KEY, v BLOB NOT NULL) WITHOUT ROWID;";
      let p = Sqlite.prepare db in
      let h =
        {
          db;
          get_obj = p "SELECT body FROM objects WHERE hash = ?1";
          all_objs = p "SELECT hash, body FROM objects";
          has_obj = p "SELECT 1 FROM objects WHERE hash = ?1";
          put_obj = p "INSERT OR IGNORE INTO objects (hash, body) VALUES (?1, ?2)";
          get_kv = p "SELECT v FROM kv WHERE k = ?1";
          put_kv = p "INSERT OR REPLACE INTO kv (k, v) VALUES (?1, ?2)";
          known = Hashtbl.create 1024;
        }
      in
      Hashtbl.replace histories path h;
      h

let blob s i v = Sqlite.bind_blob s i v
let text s i v = Sqlite.bind_text s i v

let exec_with s binds =
  Sqlite.reset s;
  binds s;
  while Sqlite.step s do () done;
  Sqlite.reset s

(* a checkout keeps its history in a database when it has one, or when it is
   new (no objects directory): only an older checkout keeps files, until
   `p37 db migrate` *)
let uses root =
  Sys.file_exists (history_path root) || not (Sys.file_exists (Disk.objects_dir root))

let load_store root : Store.t * int =
  let st = Store.create () in
  if not (Sys.file_exists (history_path root)) then (st, 0)
  else begin
    let h = history root in
    let refused = ref 0 in
    Sqlite.reset h.all_objs;
    while Sqlite.step h.all_objs do
      let hash = Sqlite.column h.all_objs 0 and body = Sqlite.column h.all_objs 1 in
      (match Disk.decode body with
       | Some o when Store.insert_verified st hash o -> Hashtbl.replace h.known hash ()
       | _ -> incr refused)
    done;
    Sqlite.reset h.all_objs;
    (st, !refused)
  end

let save_objects root (st : Store.t) : int =
  let h = history root in
  Sqlite.transaction h.db (fun () ->
      Hashtbl.fold
        (fun hash o n ->
          if Store.is_text_level o && not (Hashtbl.mem h.known hash) then
            match Disk.encode o with
            | Some body ->
                exec_with h.put_obj (fun s -> text s 1 hash; blob s 2 body);
                Hashtbl.replace h.known hash ();
                n + 1
            | None -> n
          else n)
        st.objects 0)

let get_kv root k =
  if not (Sys.file_exists (history_path root)) then None
  else
    let h = history root in
    Sqlite.reset h.get_kv;
    text h.get_kv 1 k;
    let r = if Sqlite.step h.get_kv then Some (Sqlite.column h.get_kv 0) else None in
    Sqlite.reset h.get_kv;
    r

let put_kv root k v =
  let h = history root in
  exec_with h.put_kv (fun s -> text s 1 k; blob s 2 v)

let backend : Disk.backend =
  {
    uses;
    b_save_objects = save_objects;
    b_load_store = load_store;
    b_save_state = (fun root s -> put_kv root "state" (Disk.state_text s));
    b_load_state = (fun root -> Option.bind (get_kv root "state") Disk.state_of_text);
    b_save_oplog = (fun root log -> put_kv root "oplog" (Disk.oplog_text log));
    b_load_oplog = (fun root party -> Disk.oplog_of_text party (Option.value (get_kv root "oplog") ~default:""));
  }

(* an older checkout's files moved into its database: every object verified
   on the way, the state and the oplog as they are. The files are left for
   the caller to remove (they are in git). *)
let migrate root : (int * int, string) result =
  if Sys.file_exists (history_path root) then Error "already has a database"
  else if not (Sys.file_exists (Disk.arbor root +/+ "state")) then Error "not a checkout"
  else begin
    let st, refused = Disk.load_store_files root in
    let state = Disk.load_state_files root in
    let log_text = Disk.read_file (Disk.arbor root +/+ "oplog") in
    let n = save_objects root st in
    (match state with Some s -> put_kv root "state" (Disk.state_text s) | None -> ());
    put_kv root "oplog" log_text;
    (* read back: the same objects, the same state *)
    let st2, refused2 = load_store root in
    if refused2 > 0 || Hashtbl.length st2.objects <> Hashtbl.length st.objects then
      Error (Printf.sprintf "read back %d objects (%d refused), wrote %d" (Hashtbl.length st2.objects) refused2 n)
    else Ok (n, refused)
  end

(* ---- the evaluation cache ---------------------------------------------------------- *)

let build_id =
  lazy (try Digest.to_hex (Digest.file Sys.executable_name) with _ -> "unknown")

type cache = {
  cdb : Sqlite.db;
  memo_get : Sqlite.stmt;
  memo_put : Sqlite.stmt;
  obj_get : Sqlite.stmt;
  obj_has : Sqlite.stmt;
  obj_put : Sqlite.stmt;
  mutable reused : int; (* arrows answered from the cache this run *)
}

let caches : (string, cache) Hashtbl.t = Hashtbl.create 2

let cache root =
  let path = cache_path root in
  match Hashtbl.find_opt caches path with
  | Some c -> c
  | None ->
      Disk.mkdirs (Disk.arbor root);
      let db = Sqlite.open_ path in
      Sqlite.exec db
        "PRAGMA journal_mode=WAL; PRAGMA synchronous=OFF;\n\
         CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT NOT NULL) WITHOUT ROWID;\n\
         CREATE TABLE IF NOT EXISTS memo (proc TEXT, input TEXT, key TEXT, output TEXT NOT NULL, PRIMARY KEY (proc, input, key)) WITHOUT ROWID;\n\
         CREATE TABLE IF NOT EXISTS objs (hash TEXT PRIMARY KEY, body BLOB NOT NULL);";
      let p = Sqlite.prepare db in
      let build = Lazy.force build_id in
      let get_meta = p "SELECT v FROM meta WHERE k = 'build'" in
      let was = if Sqlite.step get_meta then Some (Sqlite.column get_meta 0) else None in
      Sqlite.finalize get_meta;
      if was <> Some build then begin
        Sqlite.exec db "DELETE FROM memo; DELETE FROM objs;";
        let put = p "INSERT OR REPLACE INTO meta (k, v) VALUES ('build', ?1)" in
        exec_with put (fun s -> text s 1 build);
        Sqlite.finalize put
      end;
      let c =
        {
          cdb = db;
          memo_get = p "SELECT output FROM memo WHERE proc = ?1 AND input = ?2 AND key = ?3";
          memo_put = p "INSERT OR IGNORE INTO memo (proc, input, key, output) VALUES (?1, ?2, ?3, ?4)";
          obj_get = p "SELECT body FROM objs WHERE hash = ?1";
          obj_has = p "SELECT 1 FROM objs WHERE hash = ?1";
          obj_put = p "INSERT OR IGNORE INTO objs (hash, body) VALUES (?1, ?2)";
          reused = 0;
        }
      in
      Hashtbl.replace caches path c;
      c

let ask s binds f =
  Sqlite.reset s;
  binds s;
  let r = if Sqlite.step s then Some (f s) else None in
  Sqlite.reset s;
  r

(* an object as the cache keeps it: marshalled, and past 4 KB compressed
   ("Z", its length in 8 bytes, zlib); else "M" and the bytes *)
let pack (o : Store.obj) =
  let m = Marshal.to_string o [] in
  if String.length m <= 4096 then "M" ^ m
  else
    let b = Bytes.create 8 in
    Bytes.set_int64_le b 0 (Int64.of_int (String.length m));
    "Z" ^ Bytes.to_string b ^ Sqlite.zcompress m

let unpack body : Store.obj option =
  try
    match body.[0] with
    | 'M' -> Some (Marshal.from_string body 1)
    | 'Z' ->
        let n = Int64.to_int (String.get_int64_le body 1) in
        Some (Marshal.from_string (Sqlite.zuncompress (String.sub body 9 (String.length body - 9)) n) 0)
    | _ -> None
  with _ -> None

(* the store asks the cache for what it misses *)
let attach root (st : Store.t) =
  let c = cache root in
  st.backing <-
    Some
      {
        b_obj =
          (fun h ->
            match ask c.obj_get (fun s -> text s 1 h) (fun s -> Sqlite.column s 0) with
            | Some body -> unpack body
            | None -> None);
        b_memo =
          (fun (proc, input, key) ->
            let r = ask c.memo_get (fun s -> text s 1 proc; text s 2 input; text s 3 key) (fun s -> Sqlite.column s 0) in
            if r <> None then c.reused <- c.reused + 1;
            r);
      }

(* what this run computed, written to the cache: each memoised arrow whose
   output object can be kept (a value holding something foreign cannot) *)
let flush root (st : Store.t) : int =
  let c = cache root in
  let written = ref 0 in
  Sqlite.transaction c.cdb (fun () ->
      (* another build may have taken the cache over since this run opened
         it (a p37 rebuilt while this one ran): then write nothing, or its
         results would be served as the new build's *)
      let get_meta = Sqlite.prepare c.cdb "SELECT v FROM meta WHERE k = 'build'" in
      let owner = if Sqlite.step get_meta then Some (Sqlite.column get_meta 0) else None in
      Sqlite.finalize get_meta;
      if owner = Some (Lazy.force build_id) then
      Hashtbl.iter
        (fun ((proc, input, key) as k) out ->
          if not (Hashtbl.mem st.from_backing k) then begin
            let have = ask c.obj_has (fun s -> text s 1 out) (fun _ -> ()) <> None in
            let have =
              have
              ||
              match Hashtbl.find_opt st.objects out with
              | Some o -> (
                  match pack o with
                  | body ->
                      exec_with c.obj_put (fun s -> text s 1 out; blob s 2 body);
                      true
                  | exception _ -> false)
              | None -> false
            in
            if have then begin
              exec_with c.memo_put (fun s -> text s 1 proc; text s 2 input; text s 3 key; text s 4 out);
              incr written
            end
          end)
        st.memo);
  if !written > 0 then Sqlite.exec c.cdb "PRAGMA wal_checkpoint(TRUNCATE)";
  !written

(* closed as the program ends (after the cache is flushed: at_exit runs the
   last registered first, and this is registered as the library loads), so
   SQLite folds its write-ahead logs back in and removes them *)
let () =
  at_exit (fun () ->
      Hashtbl.iter
        (fun _ h ->
          List.iter Sqlite.finalize [ h.get_obj; h.all_objs; h.has_obj; h.put_obj; h.get_kv; h.put_kv ];
          Sqlite.close h.db)
        histories;
      Hashtbl.iter
        (fun _ c ->
          List.iter Sqlite.finalize [ c.memo_get; c.memo_put; c.obj_get; c.obj_has; c.obj_put ];
          Sqlite.close c.cdb)
        caches)
