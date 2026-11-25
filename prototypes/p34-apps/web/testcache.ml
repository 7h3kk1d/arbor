(* p32: the test queries the views share, cached per root hash.

   Everything is a function of a root (a text causal or namespace) and the
   store holding it, so caching by root hash is safe: a new edit is a new
   root. The substrate's own memo already makes each test run once per typed
   hash; these tables only save re-walking the tree on every redraw. *)
open! Core
open P34_substrate

let results_tbl : (string, Testing.test list) Hashtbl.t = Hashtbl.create (module String)
let covered_tbl : (string, (string list * (string list * Testres.outcome) list) list) Hashtbl.t =
  Hashtbl.create (module String)

let results root =
  Hashtbl.find_or_add results_tbl root ~default:(fun () -> Testing.results (Model.st ()) root)
;;

let tested_by root p =
  let all =
    Hashtbl.find_or_add covered_tbl root ~default:(fun () -> Testing.tested_by (Model.st ()) root)
  in
  Option.value (List.Assoc.find all p ~equal:(List.equal String.equal)) ~default:[]
;;

let test_at root p =
  List.find (results root) ~f:(fun (t : Testing.test) -> List.equal String.equal t.path p)
;;

let outcome_cls (o : Testres.outcome) = "t-" ^ Testres.outcome_name o

let glyph_span (o : Testres.outcome) =
  Ui.span ("tglyph " ^ outcome_cls o) (Testres.glyph o)
;;

(* the parent of a root commit, if it has one *)
let parent root =
  match Store.get_causal (Model.st ()) root with
  | Some (Causal.Commit { parents = p :: _; _ }) -> Some p
  | _ -> None
;;

let counts root = Testing.rollup (results root) []
