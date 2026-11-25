(* Small view helpers shared by the panes. *)
open! Core
open! Bonsai_web
open Js_of_ocaml

let cls c = Vdom.Attr.class_ c
let div c kids = Vdom.Node.div ~attrs:[ cls c ] kids
let span c s = Vdom.Node.span ~attrs:[ cls c ] [ Vdom.Node.text s ]
let text = Vdom.Node.text
let short h = String.prefix h 6
let level_names = Model.level_names

let truncate n s =
  let s = String.map s ~f:(fun c -> if Char.equal c '\n' then ' ' else c) in
  if String.length s <= n then s else String.prefix s (n - 1) ^ "…"
;;

let button ?(c = "btn") ?(disabled = false) ?(title = "") label on_click =
  Vdom.Node.button
    ~attrs:
      ([ cls c; Vdom.Attr.on_click (fun _ -> on_click ()) ]
       @ (if disabled then [ Vdom.Attr.disabled ] else [])
       @ if String.is_empty title then [] else [ Vdom.Attr.title title ])
    [ text label ]
;;

(* key handlers: Enter, and ⌘/Ctrl-Enter *)
let on_enter f =
  Vdom.Attr.on_keydown (fun ev ->
    if String.equal (Js.to_string (Js.Optdef.get ev##.key (fun () -> Js.string ""))) "Enter"
    then f ()
    else Effect.Ignore)
;;

let on_mod_enter f =
  Vdom.Attr.on_keydown (fun ev ->
    let key = Js.to_string (Js.Optdef.get ev##.key (fun () -> Js.string "")) in
    if String.equal key "Enter" && (Js.to_bool ev##.metaKey || Js.to_bool ev##.ctrlKey)
    then (
      Dom.preventDefault ev;
      f ())
    else Effect.Ignore)
;;

(* DOM ids for draft entries, so other views can scroll to them *)
let entry_id p = "draft-" ^ String.concat ~sep:"--" p

let scroll_to_entry p =
  Effect.of_sync_fun
    (fun () ->
      Js.Opt.iter
        (Dom_html.document##getElementById (Js.string (entry_id p)))
        (fun el ->
          let o = Js.Unsafe.obj [| "block", Js.Unsafe.inject (Js.string "nearest") |] in
          ignore (Js.Unsafe.meth_call el "scrollIntoView" [| Js.Unsafe.inject o |] : unit)))
    ()
;;

(* bring the cursor's timeline column into view, after the next render *)
let scroll_cursor_later () =
  Effect.of_sync_fun
    (fun () ->
      let f : (unit -> unit) Js.t =
        Js.Unsafe.js_expr
          {|(function () { setTimeout(function () {
              var el = document.querySelector('.colh.cur');
              var box = document.querySelector('.tlwrap');
              if (!el || !box) return;
              var stuck = 0;
              box.querySelectorAll('thead tr:first-child .corner').forEach(function (c) { stuck += c.offsetWidth; });
              var left = el.offsetLeft - stuck;
              var right = el.offsetLeft + el.offsetWidth - box.clientWidth;
              if (box.scrollLeft > left) box.scrollLeft = left;
              else if (box.scrollLeft < right) box.scrollLeft = right;
            }, 30); })|}
      in
      Js.Unsafe.fun_call f [||])
    ()
;;

let move_cursor ~inject act = Effect.Many [ inject act; scroll_cursor_later () ]

(* focus a name everywhere: highlight it and bring its editor into view *)
let pick ~inject p h =
  Effect.Many [ inject (Model.Pick (p, h)); scroll_to_entry p ]
;;

let focus_name ~inject p = Effect.Many [ inject (Model.Focus (Some p)); scroll_to_entry p ]

(* A clickable hash. Colour says which level it lives at. *)
let chip ~inject ?(label = "") h =
  let failed = Model.is_failure h in
  Vdom.Node.span
    ~attrs:
      [ cls ("chip " ^ Model.level_class h ^ if failed then " failed" else "")
      ; Vdom.Attr.on_click (fun ev ->
          Dom_html.stopPropagation ev;
          inject (Model.Select (Some h)))
      ; Vdom.Attr.title (Model.short_show h ^ "\n#" ^ h)
      ]
    [ text ((if failed then "⚠ " else "") ^ label ^ "#" ^ short h) ]
;;

(* The level picker: the main line in order, then the branch off resolved
   (absolute), set apart so it does not read as a step towards linked. *)
let level_picker ~inject (m : Model.t) =
  div
    "pipe"
    (List.concat_mapi level_names ~f:(fun i n ->
       let branch = Model.is_branch i in
       (if i = 0 then [] else if branch then [ span "pipebranch" "  ┊ from resolved:" ] else [ span "pipearrow" "›" ])
       @ [ Vdom.Node.button
             ~attrs:
               ([ cls ("pipeb " ^ Model.level_cls i ^ (if i = m.level then " on" else "") ^ if branch then " branch" else "")
                ; Vdom.Attr.on_click (fun _ -> inject (Model.Level i))
                ]
                @ if branch then [ Vdom.Attr.title Model.branch_title ] else [])
             [ text n ]
         ]))
;;

let check ~label on act =
  Vdom.Node.label
    ~attrs:[ cls "chk" ]
    [ Vdom.Node.input
        ~attrs:
          ([ Vdom.Attr.type_ "checkbox"; Vdom.Attr.on_click (fun _ -> act) ]
           @ if on then [ Vdom.Attr.checked ] else [])
        ()
    ; text label
    ]
;;

(* What a term entry looks like at a level: the source text, or the shown
   object, or its failure. *)
let term_label h =
  match Model.get h with
  | Some (P31_substrate.Store.Failure (_, msg)) -> "⚠ " ^ msg
  | Some o -> P31_substrate.Store.show_obj o
  | None -> "?"
;;
