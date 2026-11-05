(* Small view helpers shared by the panes. *)
open! Core
open! Bonsai_web
open P23_substrate

let cls c = Vdom.Attr.class_ c
let div c kids = Vdom.Node.div ~attrs:[ cls c ] kids
let span c s = Vdom.Node.span ~attrs:[ cls c ] [ Vdom.Node.text s ]
let text = Vdom.Node.text

let short h = String.prefix h 6

let truncate n s =
  let s = String.map s ~f:(fun c -> if Char.equal c '\n' then ' ' else c) in
  if String.length s <= n then s else String.prefix s (n - 1) ^ "…"
;;

let level_class h =
  match Model.column_of_hash h with
  | Some i -> "lvl" ^ Int.to_string i
  | None -> "lvlctx"
;;

(* A clickable hash. Colour says which level it lives at. *)
let hash_chip ~inject ?(label = "") h =
  let failed = Store.is_failure Model.store h in
  Vdom.Node.span
    ~attrs:
      [ cls ("hchip " ^ level_class h ^ if failed then " failed" else "")
      ; Vdom.Attr.on_click (fun _ -> inject (Model.Select (Some h)))
      ; Vdom.Attr.title
          (match Store.get Model.store h with
           | Some o -> Store.show_obj o
           | None -> h)
      ]
    [ text ((if failed then "⚠ " else "") ^ label ^ "#" ^ short h) ]
;;

let show_hash h =
  match Store.get Model.store h with
  | Some o -> Store.show_obj o
  | None -> "<not in store>"
;;
