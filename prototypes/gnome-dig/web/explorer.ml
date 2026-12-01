(* The explorer: which working tree, its commit strip, and its draft as a file
   tree. Clicking a term opens it in an editor tab; the row of the active
   tab's term is highlighted. Each term carries its change mark (+ / ~ against
   the head) and a status dot (value / open / error); removed entries stay as
   ghosts until the next commit. *)
open! Core
open! Bonsai_web
open Js_of_ocaml
open P37_substrate
open Ui

let focus_later id =
  Effect.of_sync_fun
    (fun () ->
      ignore
        (Dom_html.window##setTimeout
           (Js.wrap_callback (fun () ->
              Js.Opt.iter
                (Dom_html.document##getElementById (Js.string id))
                (fun el ->
                  Js.Opt.iter (Dom_html.CoerceTo.input el) (fun i ->
                    i##focus;
                    i##select))))
           (Js.float 30.)
         : Dom_html.timeout_id))
    ()
;;

let switcher ~inject (m : Model.t) =
  let w = Model.current m in
  let party = (Model.current_p m).name in
  (* trees to merge from or rebase onto: not this one, and not the
     registry's (a directory of packages, not a line of this work) *)
  let others =
    List.filter m.wts ~f:(fun (w' : Working.t) ->
      not (String.equal w'.id m.current || String.equal w'.id Model.registry.root.id))
  in
  let other_picker label act =
    Vdom.Node.select
      ~attrs:
        [ cls "othersel"
        ; Vdom.Attr.on_change (fun _ v -> if String.is_empty v then Effect.Ignore else inject (act v))
        ]
      (Vdom.Node.option ~attrs:[ Vdom.Attr.value ""; Vdom.Attr.selected ] [ text label ]
       :: List.map others ~f:(fun (w' : Working.t) ->
         Vdom.Node.option ~attrs:[ Vdom.Attr.value w'.id ] [ text (w'.name ^ " · " ^ Model.(party_of m w'.id).name) ]))
  in
  (* add a dependency from the registry to this tree: graft it at
     deps/<pkg> and install its code *)
  let dep_picker =
    let listed =
      List.filter (Registry.listed Model.registry) ~f:(fun (_, v, _) -> not (String.equal v "latest"))
    in
    let pkgs = List.dedup_and_sort ~compare:String.compare (List.map listed ~f:(fun (p, _, _) -> p)) in
    Vdom.Node.select
      ~attrs:
        [ cls "othersel"
        ; Vdom.Attr.title "graft a registry version at deps/<package> in this tree, and install its code (no history)"
        ; Vdom.Attr.on_change (fun _ v ->
            match String.split v ~on:'@' with
            | [ "copied"; c; pkg ] -> inject (Model.Pin_dep ([ "deps"; pkg ], c))
            | [ pkg; ver ] -> inject (Model.Graft_pkg (pkg, ver))
            | _ -> Effect.Ignore)
        ]
      ((Vdom.Node.option ~attrs:[ Vdom.Attr.value ""; Vdom.Attr.selected ] [ text "add dependency…" ]
        :: (match m.copied with
            | Some (c, name) ->
              let pkg = Option.value (Model.package_of c) ~default:"copied" in
              [ Vdom.Node.option ~attrs:[ Vdom.Attr.value ("copied@" ^ c ^ "@" ^ pkg) ] [ text (sprintf "the copied commit (%s) at deps/%s" name pkg) ] ]
            | None -> []))
       @ List.map pkgs ~f:(fun pkg ->
         Vdom.Node.create
           "optgroup"
           ~attrs:[ Vdom.Attr.create "label" pkg ]
           (List.filter_map listed ~f:(fun (p, v, _) ->
              if String.equal p pkg
              then Some (Vdom.Node.option ~attrs:[ Vdom.Attr.value (p ^ "@" ^ v) ] [ text (p ^ "@" ^ v) ])
              else None))))
  in
  div
    "switcher"
    [ Vdom.Node.select
        ~attrs:[ cls "treesel"; Vdom.Attr.on_change (fun _ v -> inject (Model.Switch v)) ]
        (List.map m.wts ~f:(fun (w' : Working.t) ->
           Vdom.Node.option
             ~attrs:([ Vdom.Attr.value w'.id ] @ if String.equal w'.id m.current then [ Vdom.Attr.selected ] else [])
             [ text (w'.name ^ "  · " ^ (Model.party_of m w'.id).name) ]))
    ; Vdom.Node.span
        ~attrs:
          [ cls "x"
          ; Vdom.Attr.title ("delete " ^ w.name)
          ; Vdom.Attr.on_click (fun _ -> inject (Model.Delete w.id))
          ]
        [ text "🗑" ]
    ; Vdom.Node.details
        ~attrs:[ cls "newtree" ]
        [ Vdom.Node.summary [ text "+ new tree" ]
        ; div
            "newrow"
            [ Vdom.Node.input
                ~attrs:
                  [ Vdom.Attr.placeholder ("name (in " ^ party ^ ")")
                  ; Vdom.Attr.value_prop m.new_name
                  ; Vdom.Attr.on_input (fun _ v -> inject (Model.New_name v))
                  ; on_enter (fun () -> inject Model.Create)
                  ]
                ()
            ; button ~c:"btn small" "create" (fun () -> inject Model.Create)
            ]
        ]
    ; div
        "wthead"
        [ span "party" party
        ; text " head "
        ; Xref.view ~inject m ~at:"head" w.head
        ]
    ; (match m.copied with
       | None -> text ""
       | Some (_, name) ->
         div
           "copied"
           [ span "dim" "⧉ copied: "
           ; span "rmsg" name
           ; Vdom.Node.span
               ~attrs:[ cls "act"; Vdom.Attr.title "forget the copied commit"; Vdom.Attr.on_click (fun _ -> inject Model.Uncopy) ]
               [ text " ✕" ]
           ])
    ; div
        "syncrow"
        [ dep_picker
        ; other_picker "merge from…" (fun v -> Model.Merge_from v)
        ; other_picker "rebase onto…" (fun v -> Model.Rebase_onto v)
        ; button ~c:"btn small" ~title:"fetch what this tree lacks from the other parties" "install" (fun () ->
            inject Model.Install)
        ]
    ]
;;

(* p31: after an upgrade that renamed what this tree uses, what to do *)
let advice_view ~inject (m : Model.t) =
  match m.dep_advice with
  | Some (tree, dep, old_c, new_c) when String.equal tree m.current ->
    let w = Model.current m in
    let advice = Refactor.upgrade_advice (Model.st ()) w.draft dep old_c new_c in
    if List.is_empty advice
    then text ""
    else (
      let reused = List.exists advice ~f:(fun ((r : Refactor.renamed), _) -> r.reused) in
      let line ((r : Refactor.renamed), uses) =
        div
          "adviceline"
          [ text
              (sprintf "%s → %s (%d use%s)%s" (String.concat ~sep:"/" r.from) (String.concat ~sep:"/" r.to_)
                 (List.length uses)
                 (if List.length uses = 1 then "" else "s")
                 (if r.reused then ": the old name now means something else" else ": the old name is gone"))
          ]
      in
      div
        "advice"
        ([ div "advicehead" [ text (Model.path_key dep ^ ": the new version renamed what this tree uses") ] ]
         @ List.map advice ~f:line
         @ [ div
               "adviceacts"
               ([ button ~c:"btn small" ~title:"make the callers' text say the new names" 
                    (if reused then "rewrite callers (recommended)" else "rewrite callers")
                    (fun () -> inject (Model.Follow_renames true))
                ; button ~c:"btn small"
                    ~title:
                      (if reused
                       then "wire the old names to the new ones: a reused old name would then mean two things"
                       else "keep the callers' text; wire the old names to the new ones")
                    (if reused then "wire anyway" else "keep old names (wire)")
                    (fun () -> inject (Model.Follow_renames false))
                ; button ~c:"btn small" ~title:"leave the uses as they are" "dismiss" (fun () ->
                    inject Model.Dismiss_advice)
                ])
           ]))
  | _ -> text ""
;;

let scm ~inject (m : Model.t) (c : Editor.ctx) =
  let w = Model.current m in
  let dirty = Model.in_change w in
  let change =
    match w.change with
    | Some id -> span "chid" id
    | None -> span "dim" "no change yet: the next edit starts one"
  in
  let summary =
    if not dirty
    then span "clean" "nothing in this change"
    else (
      let ch =
        Translate.diff (Model.st ()) (Translate.ns_of (Model.st ()) w.base) (Translate.ns_of (Model.st ()) c.wh) ()
      in
      let count f = List.count ch ~f in
      let failing =
        List.count (Translate.flatten (Model.st ()) (Translate.at (Model.st ()) Store.L_linked c.wh)) ~f:(fun (_, h) ->
          Model.is_failure h)
      in
      let versions = Option.value_map w.change ~default:0 ~f:(fun id -> List.length (Oplog.versions (Model.current_p m).log id)) in
      Vdom.Node.span
        ~attrs:[ cls "dirty" ]
        [ text (sprintf "● %d change%s " (List.length ch) (if List.length ch = 1 then "" else "s"))
        ; span "c-add" (sprintf "+%d " (count (function Translate.Added _ -> true | _ -> false)))
        ; span "c-chg" (sprintf "~%d " (count (function Translate.Changed _ | Translate.Regrafted _ -> true | _ -> false)))
        ; span "c-rem" (sprintf "−%d" (count (function Translate.Removed _ -> true | _ -> false)))
        ; span "dim" (sprintf "  · %d snapshot%s" versions (if versions = 1 then "" else "s"))
        ; (if failing = 0 then text "" else span "c-bad" (sprintf "  ⚠ %d failing" failing))
        ])
  in
  div
    "scm"
    [ div "changeline" [ text "change "; change ]
    ; div
        "commitbar"
        [ Vdom.Node.input
            ~attrs:
              [ Vdom.Attr.placeholder "describe this change"
              ; Vdom.Attr.value_prop w.msg
              ; Vdom.Attr.on_input (fun _ v -> inject (Model.Msg v))
              ; on_enter (fun () -> inject Model.Commit)
              ]
            ()
        ; button ~c:"btn primary" ~disabled:(not dirty) ~title:"close this change and start the next (⌘↵)" "New change"
            (fun () -> inject Model.Commit)
        ; button ~c:"btn" ~disabled:(not dirty) ~title:"squash: fold this change into the change below" "⊻" (fun () ->
            inject Model.Squash)
        ; button ~c:"btn" ~disabled:(not dirty) ~title:"undo the last edit in this change" "↶" (fun () -> inject Model.Undo)
        ; button ~c:"btn" ~disabled:(not dirty) ~title:"abandon this change: back to its base" "✕" (fun () ->
            inject Model.Discard)
        ]
    ; div "summary" [ summary ]
    ; (if String.is_empty m.note || not (String.equal m.note_tree m.current) then text "" else div "note" [ text m.note ])
    ; advice_view ~inject m
    ; (match Refactor.aliases (Model.current m).draft with
       | [] -> text ""
       | al ->
         div
           "aliasrow"
           [ span "dim" (sprintf "%d alias%s (a name wired to another path) " (List.length al) (if List.length al = 1 then "" else "es"))
           ; button ~c:"btn small" ~title:"rewrite each alias in the callers' text to the path it means" "normalize names"
               (fun () -> inject Model.Normalize)
           ])
    ]
;;

let name_view ~inject (m : Model.t) p label cname ~on_click =
  match m.renaming with
  | Some (rp, s) when List.equal String.equal rp p ->
    Vdom.Node.input
      ~attrs:
        [ cls "rename"
        ; Vdom.Attr.id "rename-input"
        ; Vdom.Attr.value_prop s
        ; Vdom.Attr.on_input (fun _ v -> inject (Model.Rename_text v))
        ; Vdom.Attr.title
            "↵ rename; its uses keep working through wires · ⇧↵ rename and rewrite the callers' text · esc cancel"
        ; Vdom.Attr.on_keydown (fun ev ->
            match Js.to_string (Js.Optdef.get ev##.key (fun () -> Js.string "")) with
            | "Escape" -> inject Model.Rename_cancel
            | "Enter" -> inject (Model.Rename_done_as (Js.to_bool ev##.shiftKey))
            | _ -> Effect.Ignore)
        ; Vdom.Attr.on_blur (fun _ -> inject Model.Rename_done)
        ]
      ()
  | _ ->
    Vdom.Node.span
      ~attrs:
        [ cls cname
        ; Vdom.Attr.title "click: open · double-click: rename"
        ; Vdom.Attr.on_click (fun _ -> on_click)
        ; Vdom.Attr.on_double_click (fun _ ->
            Effect.Many [ inject (Model.Rename_start p); focus_later "rename-input" ])
        ]
      [ text label ]
;;

let graft_label (m : Model.t) g =
  ignore m;
  let conflicts = Model.conflicts_below g in
  "⇢ "
  ^ Option.value (Model.version_label g) ~default:("#" ^ String.prefix g 6)
  ^ match conflicts with
    | [] -> ""
    | cs -> sprintf "  ⚠ %d conflict%s inside: open it to resolve" (List.length cs) (if List.length cs = 1 then "" else "s")
;;

(* The version picker on a dependency: every listed version of its package;
   choosing one moves it there, older or newer, replaying local patches. *)
let version_picker ~inject p g =
  let st = Model.st () in
  match Registry.release_of Model.registry ~st g with
  | None -> []
  | Some (pkg, cur, _, patches) ->
    let versions =
      List.filter_map (Registry.listed Model.registry) ~f:(fun (p', v, _) ->
        if String.equal p' pkg && not (String.equal v "latest") then Some v else None)
    in
    [ Vdom.Node.select
        ~attrs:
          [ cls "versel"
          ; Vdom.Attr.title
              (sprintf "move %s to another version (newer or older); %s" pkg
                 (if patches = 0 then "it has no local patches" else sprintf "its %d local patch(es) are replayed onto it" patches))
          ; Vdom.Attr.on_click (fun ev -> Dom_html.stopPropagation ev; Effect.Ignore)
          ; Vdom.Attr.on_change (fun _ v -> if String.is_empty v then Effect.Ignore else inject (Model.Set_version (p, pkg, v)))
          ]
        (Vdom.Node.option ~attrs:[ Vdom.Attr.value ""; Vdom.Attr.selected ] [ text "version…" ]
         :: List.map versions ~f:(fun v ->
           Vdom.Node.option
             ~attrs:([ Vdom.Attr.value v ] @ if String.equal v cur then [ Vdom.Attr.disabled ] else [])
             [ text (if String.equal v cur then v ^ " (current)" else v) ]))
    ]
;;

let graft_actions ~inject (m : Model.t) p g =
  let act sym title a =
    Vdom.Node.span
      ~attrs:
        [ cls "ra"
        ; Vdom.Attr.title title
        ; Vdom.Attr.on_click (fun ev ->
            Dom_html.stopPropagation ev;
            inject a)
        ]
      [ text sym ]
  in
  [ act "◳" "edit: unfold it here so you can change it; nothing changes until you edit, and your edits become a patch on the pinned version (its own dependencies stay pinned). Using it needs no edit step." (Model.Open_graft p)
  ]
  @ version_picker ~inject p g
  @ [ act "⧉" "copy the commit this pins (to pin another dependency to it)" (Model.Copy (g, Model.commit_name g)) ]
  @ (match m.copied with
     | Some (c, name) when not (String.equal c g) ->
       [ act "⇣" (sprintf "pin to the copied commit, %s, replaying this dependency's local patches onto it" name) (Model.Pin_dep (p, c)) ]
     | _ -> [])
  @ [ act "⊻" "squash its newest patch into the one below (a patch that ends up changing nothing drops out)" (Model.Squash_graft p)
  ]
;;

let rec dir_rows ~inject (m : Model.t) (c : Editor.ctx) depth (path : string list) (d : Working.draft) =
  let indent = Vdom.Attr.style (Css_gen.padding_left (`Px (6 + (depth * 14)))) in
  let row_actions p extra =
    div
      "racts"
      (extra
       @ [ Vdom.Node.span
             ~attrs:
               [ cls "ra"
               ; Vdom.Attr.title "remove (restorable until you commit)"
               ; Vdom.Attr.on_click (fun ev ->
                   Dom_html.stopPropagation ev;
                   inject (Model.Remove p))
               ]
             [ text "×" ]
         ])
  in
  let item (name, it) =
    let p = path @ [ name ] in
    let mark =
      match Editor.mark c p it with
      | Some (k, sym, title) -> Vdom.Node.span ~attrs:[ cls ("mark " ^ k); Vdom.Attr.title title ] [ text sym ]
      | None -> span "mark" ""
    in
    match (it : Working.item) with
    | Wires _ -> [] (* a directory's wiring: shown on its children's rows *)
    | Text _ ->
      let st = Editor.status_of c p in
      let on = if Model.focused m p then " on" else "" in
      [ Vdom.Node.div
          ~key:("r:" ^ Model.path_key p)
          ~attrs:
            [ cls ("xrow term" ^ on)
            ; Vdom.Attr.id (entry_id p)
            ; indent
            ; Vdom.Attr.on_click (fun _ -> inject (Model.Focus (Some p)))
            ]
          [ mark
          ; Vdom.Node.span
              ~attrs:[ cls ("dot " ^ Editor.status_class st); Vdom.Attr.title (Editor.status_text st) ]
              [ text
                  (match Editor.status_class st with
                   | "ok partial" -> "◐"
                   | "ok relies" -> "◍"
                   | "indet" -> "○"
                   | _ -> "●")
              ]
          ; (* p32: a test shows its result *)
            (match Testcache.test_at c.wh p with
             | Some t ->
               Vdom.Node.span
                 ~attrs:[ cls ("tglyph " ^ Testcache.outcome_cls t.result.outcome); Vdom.Attr.title ("test: " ^ Testres.show t.result) ]
                 [ text (Testres.glyph t.result.outcome) ]
             | None -> text "")
          ; name_view ~inject m p name "xname" ~on_click:(inject (Model.Focus (Some p)))
          ; row_actions p []
          ]
      ]
    | Sealed (Namespace.Graft g) when Merge.is_version_conflict (Model.st ()) g ->
      (* both sides moved this dependency to different versions (or one
         removed it): nothing below resolves until a side is taken *)
      let sides, base =
        match Model.get g with
        | Some (Store.Conflict (_, c)) -> c.adds, List.hd c.removes |> Option.join
        | _ -> [], None
      in
      let lbl = function
        | Some h -> Option.value (Model.version_label h) ~default:("#" ^ String.prefix h 6)
        | None -> "removed"
      in
      [ Vdom.Node.div
          ~key:("r:" ^ Model.path_key p)
          ~attrs:[ cls "xrow dir graft conflicted"; Vdom.Attr.id (entry_id p); indent ]
          ([ mark
           ; span "fold" "⚠"
           ; span "xname dname" (name ^ "/")
           ; span "ver" (sprintf "version conflict (was %s):" (lbl base))
           ]
           @ List.map sides ~f:(fun side ->
             Vdom.Node.span
               ~attrs:
                 [ cls "act"
                 ; Vdom.Attr.title "take this side; you can change its version afterwards"
                 ; Vdom.Attr.on_click (fun ev ->
                     Dom_html.stopPropagation ev;
                     inject (Model.Take_version (p, side)))
                 ]
               [ text ("take " ^ lbl side) ]))
      ]
    | Sealed (Namespace.Graft g) ->
      (* a dependency, pinned: one row named by its version, not unfolded *)
      [ Vdom.Node.div
          ~key:("r:" ^ Model.path_key p)
          ~attrs:[ cls "xrow dir graft sealed"; Vdom.Attr.id (entry_id p); indent ]
          [ mark
          ; span "fold" "⇢"
          ; span "xname dname" (name ^ "/")
          ; span "ver" (graft_label m g)
          ; row_actions p (graft_actions ~inject m p g)
          ]
      ]
    | Sealed (Namespace.Term h) ->
      let conflict = match Model.get h with Some (Store.Conflict _) -> true | _ -> false in
      let on = if Model.focused m p then " on" else "" in
      [ Vdom.Node.div
          ~key:("r:" ^ Model.path_key p)
          ~attrs:
            [ cls ("xrow term" ^ on ^ if conflict then " conflicted" else " sealed")
            ; Vdom.Attr.id (entry_id p)
            ; indent
            ; Vdom.Attr.on_click (fun _ -> inject (Model.Focus (Some p)))
            ]
          [ mark
          ; Vdom.Node.span
              ~attrs:[ cls ("dot " ^ if conflict then "bad" else ""); Vdom.Attr.title (if conflict then "a conflict: open it to resolve" else "not fetched") ]
              [ text (if conflict then "⚠" else "○") ]
          ; span "xname" name
          ; row_actions p []
          ]
      ]
    | Sealed (Namespace.Child _) ->
      [ Vdom.Node.div ~key:("r:" ^ Model.path_key p) ~attrs:[ cls "xrow dir sealed"; indent ] [ mark; span "fold" "○"; span "xname dname" (name ^ "/ (not fetched)") ] ]
    | Dir sub ->
      let folded = Set.mem m.draft_folded (m.current ^ ":" ^ Model.path_key p) in
      let graft = sub.graft in
      let sub = sub.items in
      Vdom.Node.div
        ~key:("r:" ^ Model.path_key p)
        ~attrs:
          [ cls ("xrow dir" ^ if graft then " graft" else "")
          ; Vdom.Attr.id (entry_id p)
          ; indent
          ; Vdom.Attr.on_click (fun _ -> inject (Model.Fold_draft p))
          ]
        ([ mark
         ; span "fold" (if folded then "▸" else "▾")
         ; name_view ~inject m p (name ^ "/") "xname dname" ~on_click:(inject (Model.Fold_draft p))
         ; (* p32: the tests below, rolled up *)
           (let k = Testing.rollup (Testcache.results c.wh) p in
            if Testing.total k = 0
            then text ""
            else
              Vdom.Node.span
                ~attrs:[ cls ("trollup" ^ if Testing.all_pass k then " t-pass" else " t-fail"); Vdom.Attr.title "the tests below" ]
                [ text (Testing.show_counts k) ])
         ]
         @ (if graft
            then
              [ span
                  "ver"
                  (match Translate.descend (Model.st ()) (Model.current m).head p with
                   | Some g -> graft_label m g
                   | None -> "")
              ]
            else [])
         @ [ row_actions
            p
            ((match graft, Translate.descend (Model.st ()) (Model.current m).head p with
              | true, Some g -> graft_actions ~inject m p g
              | _ -> [])
             @ [ Vdom.Node.span
                ~attrs:
                  [ cls "ra"
                  ; Vdom.Attr.title "show this directory in the timeline"
                  ; Vdom.Attr.on_click (fun ev ->
                      Dom_html.stopPropagation ev;
                      Effect.Many [ inject (Model.Go p); inject (Model.Open_view Model.Timeline) ])
                  ]
                [ text "⏱" ]
            ])
           ])
      :: (if folded then [] else dir_rows ~inject m c (depth + 1) p sub)
  in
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
               ~key:("g:" ^ Model.path_key p)
               ~attrs:[ cls "xrow ghost"; indent ]
               [ span "mark rem" "−"
               ; span "gname" (match (it : Working.item) with Dir _ | Sealed (Namespace.Graft _) | Sealed (Namespace.Child _) -> n ^ "/" | _ -> n)
               ; Vdom.Node.span
                   ~attrs:[ cls "act"; Vdom.Attr.on_click (fun _ -> inject (Model.Restore p)) ]
                   [ text " restore" ]
               ])))
  in
  let akey = Model.add_key m path in
  let adding = Option.value (List.Assoc.find m.adding akey ~equal:String.equal) ~default:"" in
  List.concat_map d ~f:item
  @ ghosts
  @ [ Vdom.Node.div
        ~key:("a:" ^ Model.path_key path)
        ~attrs:[ cls "xrow add"; indent ]
        [ Vdom.Node.input
            ~attrs:
              [ Vdom.Attr.placeholder (if List.is_empty path then "+ name  or  name = expr" else "+ in " ^ Model.path_key path ^ "/")
              ; Vdom.Attr.value_prop adding
              ; Vdom.Attr.on_input (fun _ v -> inject (Model.Adding (path, v)))
              ; on_enter (fun () -> inject (Model.Add_term path))
              ]
            ()
        ; Vdom.Node.span
            ~attrs:
              [ cls "ra"; Vdom.Attr.title "add a directory with this name"; Vdom.Attr.on_click (fun _ -> inject (Model.Add_dir path)) ]
            [ text "+/" ]
        ]
    ]
;;

let view ~inject (m : Model.t) =
  let w = Model.current m in
  let c = Editor.ctx_of w in
  Vdom.Node.div
    ~attrs:[ cls "pane explorer" ]
    [ switcher ~inject m
    ; scm ~inject m c
    ; div "xhead" [ text "draft" ]
    ; div "xtree" (dir_rows ~inject m c 0 [] w.draft)
    ]
;;
