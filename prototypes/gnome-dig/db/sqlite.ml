(* gnome-dig: the few SQLite calls the store needs (sqlite_stubs.c) *)
type db
type stmt
external open_ : string -> db = "p37_sqlite_open"
external close : db -> unit = "p37_sqlite_close"
external exec : db -> string -> unit = "p37_sqlite_exec"
external prepare : db -> string -> stmt = "p37_sqlite_prepare"
external finalize : stmt -> unit = "p37_sqlite_finalize"
external reset : stmt -> unit = "p37_sqlite_reset"
external bind_blob : stmt -> int -> string -> unit = "p37_sqlite_bind_blob"
external bind_text : stmt -> int -> string -> unit = "p37_sqlite_bind_text"
external step : stmt -> bool = "p37_sqlite_step"
external column : stmt -> int -> string = "p37_sqlite_column"

(* run a prepared statement with its arguments as text, and fold over its rows (each row's columns asked by number) *)
let with_args s args = reset s; List.iteri (fun i a -> bind_text s (i + 1) a) args
let rows s args f init = with_args s args; let acc = ref init in while step s do acc := f s !acc done; reset s; !acc
let run s args = with_args s args; while step s do () done; reset s
let first s args f = with_args s args; let r = if step s then Some (f s) else None in reset s; r

let transaction db f =
  exec db "BEGIN IMMEDIATE";
  match f () with
  | r -> exec db "COMMIT"; r
  | exception e -> (try exec db "ROLLBACK" with _ -> ()); raise e

external zcompress : string -> string = "p37_zcompress"
external zuncompress : string -> int -> string = "p37_zuncompress"
