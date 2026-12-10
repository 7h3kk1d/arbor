(* A term tab: a large buffer bound to one draft entry, the entry's status
   (its value, or the first stage that failed, or the names it still needs),
   and the name's history over the commits. *)
open! Core
open! Bonsai_web
open P26_substrate
open Ui

type ctx =
  { wh : string (* the working state, built in the tree's shape *)
  ; head_draft : Working.draft
  ; draft : Working.draft
  }

let ctx_of (w : Working.t) =
  { wh = Model.working_head_of w; head_draft = Working.draft_of Model.store w.head; draft = w.draft }
;;

type status =
  | Ok of string (* the value's hash *)
  | Bad of string
  | Open of bool * string list (* probably a typo; explanations *)
  | Unknown

let status_of (c : ctx) p =
  let at level = Model.term_at_level level c.wh p in
  let fail_at level = Option.bind (at level) ~f:Model.failure_msg in
  match fail_at Store.L_named with
  | Some msg -> Bad ("parse " ^ msg)
  | None ->
    (match fail_at Store.L_linked with
     | Some msg -> Bad ("link: " ^ msg)
     | None ->
       let dir = List.drop_last_exn p in
       (match at Store.L_linked with
        | None -> Unknown
        | Some l ->
          (match Store.free_closure Model.store l with
           | [] ->
             (match at Store.L_value with
              | Some v ->
                (match Model.failure_msg v with
                 | Some msg -> Bad msg
                 | None -> Ok v)
              | None -> Unknown)
           | frees ->
             let why = List.map frees ~f:(Model.explain_free c.draft dir) in
             let typo =
               List.exists why ~f:(fun s ->
                 String.is_substring s ~substring:" has no "
                 || String.is_substring s ~substring:"no directory")
             in
             Open (typo, why))))
;;

let status_class = function
  | Ok _ -> "ok"
  | Bad _ | Open (true, _) -> "bad"
  | Open (false, _) -> "open"
  | Unknown -> ""
;;

let status_text = function
  | Ok v -> "= " ^ Model.short_show v
  | Bad s -> "⚠ " ^ s
  | Open (typo, why) -> String.concat ~sep:"\n" (List.map why ~f:(fun s -> (if typo then "⚠ " else "◌ open: ") ^ s))
  | Unknown -> ""
;;

let status_view ~inject (m : Model.t) st p =
  match st with
  | Ok v ->
    div
      "status ok"
      [ text "= "; Xref.view ~inject m ~style:Xref.Summary ~n:80 ~at:("status:" ^ Model.path_key p) v ]
  | Unknown -> div "status" []
  | st -> div ("status " ^ status_class st) (List.map (String.split_lines (status_text st)) ~f:(fun l -> div "" [ text l ]))
;;

(* change against the head: +, ~ or nothing *)
let mark (c : ctx) p (it : Working.item) =
  match Model.item_at c.head_draft p, it with
  | None, _ -> Some ("add", "+", "new since the head")
  | Some (Working.Text old), Working.Text s when not (String.equal old s) ->
    Some ("chg", "~", "changed; at the head:\n" ^ old)
  | Some (Working.Dir _), Working.Text _ | Some (Working.Text _), Working.Dir _ ->
    Some ("chg", "~", "changed kind")
  | _ -> None
;;

(* [at]: the working draft is edited; the head or a commit is history,
   shown read-only (and its status is the status it had then) *)
(* [history]: whether this window shows the name's history card (hidden per window) *)
let view ~inject (m : Model.t) ?(at = Model.Working) ?(level = 0) ?(history = true) ~tree p =
  match Model.find m tree with
  | None -> div "editor missing" [ span "dim" "this working tree was deleted" ]
  | Some w ->
    let editable = Model.equal_at at Model.Working in
    let c =
      if editable
      then ctx_of w
      else (
        let root = Option.value (Model.root_at m tree at) ~default:w.head in
        { wh = root; head_draft = Working.draft_of Model.store w.head; draft = Working.draft_of Model.store root })
    in
    let key = tree ^ ":" ^ Model.at_label at ^ ":" ^ Model.path_key p in
    (match Model.item_at c.draft p with
     | Some (Working.Text _) when level <> 0 ->
       let card =
         if history
         then Detail.name_card ~inject m p
         else
           Vdom.Node.span
             ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.History true)) ]
             [ text "▸ history over commits" ]
       in
       (* past the text, the term is what the pipeline made of it: shown, not edited *)
       let printed =
         match Model.term_at_level (Model.level_of_index level) c.wh p with
         | Some h -> Tdiff.printed h
         | None -> "(not built at this level)"
       in
       Vdom.Node.div
         ~attrs:[ cls "editor" ]
         [ div
             "edhead"
             [ span "edpath" (Model.path_key p)
             ; span "dim" ("  in " ^ w.name ^ "  at " ^ List.nth_exn Model.level_names level ^ " (switch to text to edit)")
             ]
         ; Vdom.Node.pre ~attrs:[ cls "buffer readonly printed" ] [ text printed ]
         ; status_view ~inject m (status_of c p) p
         ; card
         ]
     | Some (Working.Text s) ->
       let lines = List.length (String.split_lines s) + 1 in
       let current = String.equal tree m.current && editable in
       Vdom.Node.div
         ~attrs:[ cls "editor" ]
         [ div
             "edhead"
             [ span "edpath" (Model.path_key p)
             ; span "dim" ("  in " ^ w.name)
             ; (match mark c p (Working.Text s) with
                | Some (k, sym, title) ->
                  Vdom.Node.span ~attrs:[ cls ("mark " ^ k); Vdom.Attr.title title ] [ text (" " ^ sym) ]
                | None -> text "")
             ]
         ; Vdom.Node.textarea
             ~key
             ~attrs:
               ((if editable then [] else [ Vdom.Attr.create "readonly" "" ])
               @ [ cls ("buffer" ^ if editable then "" else " readonly")
               ; Vdom.Attr.create "rows" (Int.to_string (Int.max 12 lines))
               ; Vdom.Attr.create "spellcheck" "false"
               ; Vdom.Attr.placeholder "an expression, e.g. \\n. n + 1"
               ; Vdom.Attr.value_prop s
               ; Vdom.Attr.on_input (fun _ v ->
                   if current then inject (Model.Set_text (p, v)) else Effect.Ignore)
               ; on_mod_enter (fun () -> inject Model.Commit)
               ])
             []
         ; status_view ~inject m (status_of c p) p
         ; (if history
            then Detail.name_card ~inject m p
            else
              Vdom.Node.span
                ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.History true)) ]
                [ text "▸ history over commits" ])
         ]
     | Some (Working.Dir _) ->
       div "editor" [ span "dim" (Model.path_key p ^ "/ is a directory") ]
     | None ->
       let at_head = Model.item_at c.head_draft p in
       div
         "editor missing"
         ([ div "edhead" [ span "edpath" (Model.path_key p); span "dim" ("  in " ^ w.name) ]
          ; div "dim" [ text "not in the draft (removed, or renamed elsewhere)" ]
          ]
          @
          match at_head with
          | Some _ when String.equal tree m.current ->
            [ Vdom.Node.span
                ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Restore p)) ]
                [ text "restore it from the head" ]
            ]
          | _ -> []))
;;
