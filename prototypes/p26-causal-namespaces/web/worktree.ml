(* The left pane: working-tree tabs, and the current tree's draft as an
   editable tree. Each entry shows what it evaluates to (or why it does not)
   and whether it differs from the head; removed entries stay visible as
   ghosts until the next commit, with a restore. *)
open! Core
open! Bonsai_web
open Js_of_ocaml
open P26_substrate
open Ui

let focus_later p =
  Effect.of_sync_fun
    (fun () ->
      ignore
        (Dom_html.window##setTimeout
           (Js.wrap_callback (fun () ->
              Js.Opt.iter
                (Dom_html.document##getElementById (Js.string (entry_id p)))
                (fun el ->
                  Js.Opt.iter
                    (el##querySelector (Js.string "textarea"))
                    (fun ta -> ta##focus))))
           (Js.float 60.)
         : Dom_html.timeout_id))
    ()
;;

let focus_rename_later () =
  Effect.of_sync_fun
    (fun () ->
      ignore
        (Dom_html.window##setTimeout
           (Js.wrap_callback (fun () ->
              Js.Opt.iter
                (Dom_html.document##getElementById (Js.string "rename-input"))
                (fun el ->
                  Js.Opt.iter (Dom_html.CoerceTo.input el) (fun i ->
                    i##focus;
                    i##select))))
           (Js.float 30.)
         : Dom_html.timeout_id))
    ()
;;

let tabs ~inject (m : Model.t) =
  let tab (w : Working.t) =
    Vdom.Node.div
      ~attrs:
        [ cls ("tab" ^ if String.equal w.id m.current then " on" else "")
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Switch w.id))
        ]
      [ text w.name; span ("shape s-" ^ Working.shape_name w.shape) (Working.shape_name w.shape) ]
  in
  let create =
    div
      "newtree"
      [ Vdom.Node.input
          ~attrs:
            [ Vdom.Attr.placeholder "new tree"
            ; Vdom.Attr.value_prop m.new_name
            ; Vdom.Attr.on_input (fun _ v -> inject (Model.New_name v))
            ; on_enter (fun () -> inject Model.Create)
            ]
          ()
      ; Vdom.Node.select
          ~attrs:[ Vdom.Attr.on_change (fun _ v -> inject (Model.New_shape v)) ]
          (List.map [ "nested"; "rooted"; "plain" ] ~f:(fun s ->
             Vdom.Node.option
               ~attrs:
                 ([ Vdom.Attr.value s ]
                  @ if String.equal s m.new_shape then [ Vdom.Attr.selected ] else [])
               [ text s ]))
      ; button ~title:"create a working tree" "+" (fun () -> inject Model.Create)
      ]
  in
  div "tabs" (List.map m.wts ~f:tab @ [ create ])
;;

type ctx =
  { wh : string (* the working state, built in the tree's shape *)
  ; head_draft : Working.draft
  ; draft : Working.draft
  }

(* One line under an editor: its value, or the first stage that failed. *)
let status ~inject (m : Model.t) (c : ctx) p =
  let at level = Model.term_at_level level c.wh p in
  let fail_at level = Option.bind (at level) ~f:Model.failure_msg in
  let line k s = div ("status " ^ k) [ text s ] in
  match fail_at Store.L_named with
  | Some msg -> line "bad" ("⚠ parse " ^ msg)
  | None ->
    (match fail_at Store.L_linked with
     | Some msg -> line "bad" ("⚠ link: " ^ msg)
     | None ->
       let dir = List.drop_last_exn p in
       (match at Store.L_linked with
        | Some l ->
          (match Store.free_closure Model.store l with
           | [] ->
             (match at Store.L_value with
              | Some v ->
                (match Model.failure_msg v with
                 | Some msg -> line "bad" ("⚠ " ^ msg)
                 | None ->
                   div
                     "status ok"
                     [ text "= "
                     ; Xref.view ~inject m ~style:Xref.Summary ~n:50 ~at:("status:" ^ Model.path_key p) v
                     ])
              | None -> line "" "")
           | frees ->
             let typo =
               List.exists frees ~f:(fun x ->
                 String.is_substring (Model.explain_free c.draft dir x) ~substring:" has no "
                 || String.is_substring (Model.explain_free c.draft dir x) ~substring:"no directory")
             in
             div
               ("status " ^ if typo then "bad" else "open")
               (List.map frees ~f:(fun x ->
                  div "" [ text ((if typo then "⚠ " else "◌ open: ") ^ Model.explain_free c.draft dir x) ])))
        | None -> line "" ""))
;;

let mark (c : ctx) p (it : Working.item) =
  match Model.item_at c.head_draft p, it with
  | None, _ -> Some ("add", "+", "new since the head")
  | Some (Working.Text old), Working.Text s when not (String.equal old s) ->
    Some ("chg", "~", "changed; at the head:\n" ^ old)
  | Some (Working.Dir _), Working.Text _ | Some (Working.Text _), Working.Dir _ ->
    Some ("chg", "~", "changed kind")
  | _ -> None
;;

let name_view ~inject (m : Model.t) p name cname =
  match m.renaming with
  | Some (rp, s) when List.equal String.equal rp p ->
    Vdom.Node.input
      ~attrs:
        [ cls "rename"
        ; Vdom.Attr.id "rename-input"
        ; Vdom.Attr.value_prop s
        ; Vdom.Attr.on_input (fun _ v -> inject (Model.Rename_text v))
        ; on_enter (fun () -> inject Model.Rename_done)
        ; Vdom.Attr.on_keydown (fun ev ->
            if String.equal (Js.to_string (Js.Optdef.get ev##.key (fun () -> Js.string ""))) "Escape"
            then inject Model.Rename_cancel
            else Effect.Ignore)
        ; Vdom.Attr.on_blur (fun _ -> inject Model.Rename_done)
        ]
      ()
  | _ ->
    Vdom.Node.span
      ~attrs:
        [ cls cname
        ; Vdom.Attr.title "click: focus everywhere · double-click: rename"
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Focus (Some p)))
        ; Vdom.Attr.on_double_click (fun _ ->
            Effect.Many [ inject (Model.Rename_start p); focus_rename_later () ])
        ]
      [ text name ]
;;

let rec dir_view ~inject (m : Model.t) (c : ctx) (path : string list) (d : Working.draft) =
  let item (name, it) =
    let p = path @ [ name ] in
    let key = "e:" ^ Model.path_key p in
    let mk = mark c p it in
    let mark_node =
      match mk with
      | Some (k, sym, title) ->
        Vdom.Node.span ~attrs:[ cls ("mark " ^ k); Vdom.Attr.title title ] [ text sym ]
      | None -> span "mark" ""
    in
    let foc = if Model.focused m p then " focused" else "" in
    let remove =
      Vdom.Node.span
        ~attrs:
          [ cls "x"
          ; Vdom.Attr.title "remove (restorable until you commit)"
          ; Vdom.Attr.on_click (fun _ -> inject (Model.Remove p))
          ]
        [ text "×" ]
    in
    match (it : Working.item) with
    | Text s ->
      let lines = List.length (String.split_lines s) |> Int.max 1 in
      Vdom.Node.div
        ~key
        ~attrs:[ cls ("entry" ^ foc); Vdom.Attr.id (entry_id p) ]
        [ div "ehead" [ mark_node; name_view ~inject m p name "ename"; remove ]
        ; Vdom.Node.textarea
            ~attrs:
              [ cls "src"
              ; Vdom.Attr.create "rows" (Int.to_string lines)
              ; Vdom.Attr.create "spellcheck" "false"
              ; Vdom.Attr.placeholder "an expression, e.g. \\n. n + 1"
              ; Vdom.Attr.value_prop s
              ; Vdom.Attr.on_input (fun _ v -> inject (Model.Set_text (p, v)))
              ; Vdom.Attr.on_focus (fun _ -> inject (Model.Focus (Some p)))
              ; on_mod_enter (fun () -> inject Model.Commit)
              ]
            []
        ; status ~inject m c p
        ]
    | Dir sub ->
      Vdom.Node.div
        ~key
        ~attrs:[ cls ("dir" ^ foc); Vdom.Attr.id (entry_id p) ]
        [ div
            "ehead"
            [ mark_node
            ; name_view ~inject m p (name ^ "/") "dname"
            ; Vdom.Node.span
                ~attrs:
                  [ cls "go"
                  ; Vdom.Attr.title "show this directory in the timeline"
                  ; Vdom.Attr.on_click (fun _ -> inject (Model.Go p))
                  ]
                [ text "→ timeline" ]
            ; remove
            ]
        ; dir_view ~inject m c p sub
        ]
  in
  (* entries the head has here and the draft does not *)
  let ghosts =
    match Model.dir_at c.head_draft path with
    | None -> []
    | Some hd ->
      List.filter_map hd ~f:(fun (n, it) ->
        if List.Assoc.mem d n ~equal:String.equal
        then None
        else (
          let p = path @ [ n ] in
          Some
            (Vdom.Node.div
               ~key:("ghost:" ^ Model.path_key p)
               ~attrs:[ cls "ghost" ]
               [ span "mark rem" "−"
               ; span "gname" (match (it : Working.item) with Dir _ -> n ^ "/" | Text _ -> n)
               ; span "dim" " removed "
               ; Vdom.Node.span
                   ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Restore p)) ]
                   [ text "restore" ]
               ])))
  in
  let akey = Model.add_key m path in
  let adding = Option.value (List.Assoc.find m.adding akey ~equal:String.equal) ~default:"" in
  let add_term () =
    let name, _ = Model.parse_add adding in
    Effect.Many [ inject (Model.Add_term path); focus_later (path @ [ name ]) ]
  in
  Vdom.Node.div
    ~attrs:[ cls "dirbody" ]
    (List.map d ~f:item
     @ ghosts
     @ [ Vdom.Node.div
           ~key:("add:" ^ Model.path_key path)
           ~attrs:[ cls "add" ]
           [ Vdom.Node.input
               ~attrs:
                 [ Vdom.Attr.placeholder "name  or  name = expr"
                 ; Vdom.Attr.value_prop adding
                 ; Vdom.Attr.on_input (fun _ v -> inject (Model.Adding (path, v)))
                 ; on_enter add_term
                 ]
               ()
           ; button ~c:"btn small" ~title:"add a term (Enter)" "+ term" add_term
           ; button ~c:"btn small" ~title:"add a directory" "+ dir" (fun () ->
               inject (Model.Add_dir path))
           ]
       ])
;;

let view ~inject (m : Model.t) =
  let w = Model.current m in
  let dirty = Working.dirty Model.store w in
  let plain = Poly.equal w.shape Working.Plain in
  let c =
    { wh = Model.working_head m; head_draft = Working.draft_of Model.store w.head; draft = w.draft }
  in
  let summary =
    if not dirty
    then span "clean" "no changes"
    else (
      let ch =
        Translate.diff
          Model.store
          (Translate.ns_of Model.store w.head)
          (Translate.ns_of Model.store c.wh)
          ()
      in
      let count f = List.count ch ~f in
      let failing =
        List.count (Translate.flatten Model.store (Translate.at Model.store Store.L_linked c.wh))
          ~f:(fun (_, h) -> Model.is_failure h)
      in
      let a = count (function Translate.Added _ -> true | _ -> false) in
      let r = count (function Translate.Removed _ -> true | _ -> false) in
      let g = count (function Translate.Changed _ -> true | _ -> false) in
      Vdom.Node.span
        ~attrs:[ cls "dirty" ]
        [ text (sprintf "● %d change%s " (List.length ch) (if List.length ch = 1 then "" else "s"))
        ; span "c-add" (sprintf "+%d " a)
        ; span "c-chg" (sprintf "~%d " g)
        ; span "c-rem" (sprintf "−%d" r)
        ; (if failing = 0
           then text ""
           else
             span
               "c-bad"
               (sprintf "  ⚠ %d entr%s fail%s (commit is allowed)" failing
                  (if failing = 1 then "y" else "ies") (if failing = 1 then "s" else "")))
        ])
  in
  Vdom.Node.div
    ~attrs:[ cls "pane left" ]
    [ tabs ~inject m
    ; div
        "wthead"
        [ span "wtname" w.name
        ; span ("shape s-" ^ Working.shape_name w.shape) (Working.shape_name w.shape)
        ; text " head "
        ; Xref.view ~inject m ~at:"head" w.head
        ; Vdom.Node.span
            ~attrs:
              [ cls "x"
              ; Vdom.Attr.title "delete this working tree"
              ; Vdom.Attr.on_click (fun _ -> inject (Model.Delete w.id))
              ]
            [ text "delete" ]
        ]
    ; div
        "commitbar"
        [ (if plain
           then text ""
           else
             Vdom.Node.input
               ~attrs:
                 [ Vdom.Attr.placeholder "commit message (Enter)"
                 ; Vdom.Attr.value_prop m.msg
                 ; Vdom.Attr.on_input (fun _ v -> inject (Model.Msg v))
                 ; on_enter (fun () -> inject Model.Commit)
                 ]
               ())
        ; button
            ~c:"btn primary"
            ~disabled:(not dirty)
            ~title:"⌘↵ from any editor"
            (if plain then "Snapshot" else "Commit")
            (fun () -> inject Model.Commit)
        ; button ~c:"btn" ~disabled:(not dirty) "Discard" (fun () -> inject Model.Discard)
        ]
    ; div "summary" [ summary ]
    ; (if String.is_empty m.note then text "" else div "note" [ text m.note ])
    ; div "draft" [ dir_view ~inject m c [] w.draft ]
    ]
;;
