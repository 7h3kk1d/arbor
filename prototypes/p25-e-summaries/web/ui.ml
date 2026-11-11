(* Small view helpers shared by the panes. *)
open! Core
open! Bonsai_web
open P25_substrate

let cls c = Vdom.Attr.class_ c
let div c kids = Vdom.Node.div ~attrs:[ cls c ] kids
let span c s = Vdom.Node.span ~attrs:[ cls c ] [ Vdom.Node.text s ]
let text = Vdom.Node.text
let short h = String.prefix h 6

let truncate n s =
  let s = String.map s ~f:(fun c -> if Char.equal c '\n' then ' ' else c) in
  if String.length s <= n then s else String.prefix s (n - 1) ^ "…"
;;

let show_hash h =
  match Store.get Model.store h with
  | Some o -> Store.show_obj o
  | None -> "<not in store>"
;;

(* A hash chip for one level, with how many cells share the object. *)
let level_chip (m : Model.t) ~level ~get (ch : Workspace.chain) =
  match get ch with
  | None -> Vdom.Node.none
  | Some h ->
    let n = Model.sharers m get h in
    let failed = Store.is_failure Model.store h in
    Vdom.Node.span
      ~attrs:
        [ cls ("hchip lv-" ^ level ^ (if failed then " failed" else "") ^ if n > 1 then " shared" else "")
        ; Vdom.Attr.title (level ^ " " ^ h ^ "\n" ^ show_hash h ^ if n > 1 then Printf.sprintf "\nshared by %d cells" n else "")
        ]
      [ span "lvname" level
      ; text (" #" ^ short h)
      ; (if n > 1 then span "share" (Printf.sprintf "×%d" n) else Vdom.Node.none)
      ]
;;

let entry_desc (m : Model.t) (e : Workspace.entry) =
  match e with
  | Workspace.Cell (c, k) -> "live " ^ Workspace.cell_title m.ws c k
  | Pinned h -> "pinned #" ^ short h
  | Rename y -> "rename ?" ^ y
;;

let class_of_classification = function
  | Worktree.Local _ -> "c-local"
  | External _ -> "c-external"
  | Renamed _ -> "c-renamed"
  | Unbound -> "c-unbound"
;;
