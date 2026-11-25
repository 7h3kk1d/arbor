(* The workbench is a <cwm-workspace>: a compositional window manager that
   owns the layout. We render what goes in it: one child per window it
   reports (slot = the window's placement id), plus the regions of
   containers it asks us to fill.

   Every window renders against its own context (tree, commit, level,
   baseline), resolved from its payload and its containers'. The views are
   p26's, written against one global lens: they render a localized model,
   and what they do is applied in the window's context ([Model.Scoped]), so a
   change to a setting lands where that setting comes from. *)
open! Core
open! Bonsai_web
open P35_substrate
open Ui

let scoped ~inject pid a = inject (Model.Scoped (pid, a))

(* ---- a window's settings line ------------------------------------------- *)

(* tree · binding · level. Each says where it comes from (● this window,
   ○ inherited, and from where); click one for a menu: inherit, or a value. *)
let container_name (c : Model.ctx) n =
  match List.Assoc.find c.names n ~equal:String.equal with
  | Some t when not (String.is_empty t) -> t
  | _ ->
    if String.equal n c.root
    then "root"
    else if String.equal n c.parent
    then "its container"
    else "an outer container"
;;

let source (p : Model.placement) f =
  let c = p.ctx in
  if List.mem c.own f ~equal:Model.equal_field
  then "this window"
  else (
    match List.Assoc.find c.from f ~equal:Model.equal_field with
    | Some n -> container_name c n
    | None -> "default")
;;

(* hovering a setting outlines the container it comes from *)
let hover_source ~inject (p : Model.placement) f =
  match List.Assoc.find p.ctx.from f ~equal:Model.equal_field with
  | Some n when not (List.mem p.ctx.own f ~equal:Model.equal_field) ->
    [ Vdom.Attr.on_mouseenter (fun _ -> inject (Model.Highlight (Some n)))
    ; Vdom.Attr.on_mouseleave (fun _ -> inject (Model.Highlight None))
    ]
  | _ -> []
;;

let menu ~inject (p : Model.placement) f (options : (string * Model.value) list) =
  let inherit_label =
    "inherit"
    ^
    match List.Assoc.find p.ctx.from f ~equal:Model.equal_field with
    | Some n -> " (from " ^ container_name p.ctx n ^ ")"
    | None -> " (default)"
  in
  div
    "lensmenu"
    (List.map
       ((inherit_label, Model.V_null) :: options)
       ~f:(fun (label, v) ->
         Vdom.Node.div
           ~attrs:[ cls "lensopt"; Vdom.Attr.on_click (fun _ -> inject (Model.Set_field (p.id, f, v))) ]
           [ text label ]))
;;

let lens_line ?(commit = true) ~inject (m : Model.t) (p : Model.placement) extra =
  let c = p.ctx in
  let is_open f = Option.equal [%equal: string * Model.field] m.lens_open (Some (p.id, f)) in
  let item f label title =
    let pinned = List.mem c.own f ~equal:Model.equal_field in
    Vdom.Node.span
      ~attrs:
        ([ cls ("lens" ^ (if pinned then " pinned" else "") ^ if is_open f then " open" else "")
        ; Vdom.Attr.title (title ^ "\nfrom: " ^ source p f ^ " (click to change)")
        ; Vdom.Attr.on_click (fun _ -> inject (Model.Lens_menu (Some (p.id, f))))
        ]
        @ hover_source ~inject p f)
      [ text ((if pinned then "● " else "○ ") ^ label); span "lsrc" (if pinned then "" else " · " ^ source p f) ]
  in
  let tree_name = Option.value_map (Model.find m c.tree) ~default:c.tree ~f:(fun w -> w.name) in
  let shown = Model.shown_at c in
  let binding_label =
    match c.at with
    | Model.Follow -> "follow scrubber (" ^ Model.at_name m c.tree shown ^ ")"
    | a -> Model.at_name m c.tree a
  in
  let read_only =
    match p.tab, shown with
    | Model.Term _, (Model.Head | Model.At _) -> [ span "ro" "read-only" ]
    | _ -> []
  in
  let commits =
    Option.value_map (Model.find m c.tree) ~default:[] ~f:(fun w ->
      List.rev (List.mapi (Model.root_history_of w) ~f:(fun i (id, msg) -> sprintf "%d · %s" (i + 1) msg, Model.V_str id)))
  in
  let open_menu =
    if is_open Model.F_at
    then
      [ menu
          ~inject
          p
          Model.F_at
          ([ "working (editable)", Model.V_str "working"; "head", Model.V_str "head"; "follow scrubber", Model.V_str "follow" ]
           @ List.take commits 8)
      ]
    else if is_open Model.F_level
    then [ menu ~inject p Model.F_level (List.mapi Model.level_names ~f:(fun i n -> n, Model.V_int i)) ]
    else if is_open Model.F_tree
    then [ menu ~inject p Model.F_tree (List.map m.wts ~f:(fun (w : Working.t) -> w.name, Model.V_str w.id)) ]
    else []
  in
  div
    "lenswrap"
    ([ div
         "lensline"
         ([ item Model.F_tree tree_name "the working tree" ]
          @ (if commit then [ item Model.F_at binding_label "what this window shows: the working draft (editable), the head, a fixed commit, or wherever the scrubber is" ] else [])
          @ [ item Model.F_level (List.nth_exn Model.level_names c.level) "the level" ]
          @ read_only
          @ [ Vdom.Node.span ~attrs:[ cls "spacer" ] [] ]
          @ extra)
     ]
     @ open_menu)
;;

let act label title a = Vdom.Node.span ~attrs:[ cls "act"; Vdom.Attr.title title; Vdom.Attr.on_click (fun _ -> a) ] [ text label ]

let compare_actions ~inject (m : Model.t) (p : Model.placement) =
  [ act "select for compare" "remember this (its tree, commit and name) to compare something with it" (inject (Model.Select_for_compare p.id)) ]
  @
  match m.compare_base with
  | Some _ -> [ act "compare with selected" "open a diff: the selected one against this" (inject (Model.Compare_with_selected p.id)) ]
  | None -> []
;;

(* ---- diffs --------------------------------------------------------------- *)

let diff_view ~inject (m : Model.t) (p : Model.placement) (a : Model.side) (b : Model.side) path inline =
  let si = scoped ~inject p.id in
  let tree (s : Model.side) = Option.value s.s_tree ~default:p.ctx.tree in
  let name (s : Model.side) =
    Model.at_name m (tree s) s.s_at
    ^ if String.equal (tree a) (tree b) then "" else " in " ^ Option.value_map (Model.find m (tree s)) ~default:"?" ~f:(fun w -> w.name)
  in
  let level = Model.level_of_index p.ctx.level in
  let head =
    div
      "diffhead"
      [ span "dmsg" (Option.value_map path ~default:"whole tree" ~f:Model.path_key)
      ; text "  "
      ; span "tdel" (name a)
      ; text "  ↔  "
      ; span "tadd" (name b)
      ; Vdom.Node.span ~attrs:[ cls "spacer" ] []
      ; (match path with
         | Some _ ->
           act (if inline then "side by side" else "inline") "toggle the layout of this diff" (inject (Model.Set_inline (p.id, not inline)))
         | None -> text "")
      ]
  in
  match path with
  | Some path ->
    let term (s : Model.side) =
      Option.bind (Model.root_at m (tree s) s.s_at) ~f:(fun root -> Model.term_at_level level root path)
    in
    let body =
      match term a, term b with
      | Some x, Some y when String.equal x y -> div "dim" [ text "no change at this level" ]
      | Some x, Some y ->
        let ops = Tdiff.ops_between x y in
        if inline
        then Vdom.Node.pre ~attrs:[ cls "dbody" ] [ Tdiff.render ~max_lines:400 ops ]
        else
          div
            "dsides"
            [ Vdom.Node.pre ~attrs:[ cls "dbody" ] [ Tdiff.render ~max_lines:400 ~side:`Before ops ]
            ; Vdom.Node.pre ~attrs:[ cls "dbody" ] [ Tdiff.render ~max_lines:400 ~side:`After ops ]
            ]
      | None, Some y -> Vdom.Node.pre ~attrs:[ cls "dbody" ] [ text "(not there)\n"; Tdiff.whole Tdiff.Add y ]
      | Some x, None -> Vdom.Node.pre ~attrs:[ cls "dbody" ] [ Tdiff.whole Tdiff.Del x; text "\n(gone)" ]
      | None, None -> div "dim" [ text "not in either" ]
    in
    div "diffwin" [ head; body ]
  | None ->
    (* the whole tree: p26's change list, from a to b *)
    let cursor =
      match b.s_at with
      | Model.Working | Model.Follow -> None
      | Model.Head -> Option.map (Model.find m (tree b)) ~f:(fun w -> w.head)
      | Model.At c -> Some c
    in
    let local =
      { (Model.localize m p.ctx) with
        current = tree b
      ; cursor
      ; against = Model.root_at m (tree a) a.s_at
      ; show_diff = true
      }
    in
    div "diffwin" [ head; Cursor.diff_panel ~inject:si local ]
;;

(* ---- a context panel ----------------------------------------------------- *)

(* the settings of the container it sits in, for everything inside that
   does not pin its own; shift-click a commit to open a diff *)
let context_panel ~inject ~raw (p : Model.placement) (local : Model.t) =
  let tree_select =
    Vdom.Node.select
      ~attrs:[ cls "treesel"; Vdom.Attr.on_change (fun _ v -> inject (Model.Switch v)) ]
      (List.map local.wts ~f:(fun (w : Working.t) ->
         Vdom.Node.option
           ~attrs:([ Vdom.Attr.value w.id ] @ if String.equal w.id local.current then [ Vdom.Attr.selected ] else [])
           [ text w.name ]))
  in
  (* which container this panel sets; hover to outline it *)
  let scope =
    Vdom.Node.span
      ~attrs:
        [ cls "ctxscope"
        ; Vdom.Attr.title "this panel sets tree, scrubber and level for everything in this container (hover to outline it)"
        ; Vdom.Attr.on_mouseenter (fun _ -> raw (Model.Highlight (Some p.ctx.parent)))
        ; Vdom.Attr.on_mouseleave (fun _ -> raw (Model.Highlight None))
        ]
      [ text ("◎ " ^ container_name p.ctx p.ctx.parent) ]
  in
  div "ctxpanel" [ scope; tree_select; level_picker ~inject local; Cursor.scrubber ~inject local ]
;;

(* ---- a term while the scrubber is elsewhere ----------------------------- *)

(* An editor stays on what it is bound to; while its scope's scrubber is on
   another commit, it shows what the term was there, and the ways in. *)
let peek ~inject (m : Model.t) (p : Model.placement) tid path =
  match p.ctx.at, p.ctx.cursor with
  | Model.Follow, _ | _, None -> text ""
  | _, Some h when Model.equal_at (Model.shown_at p.ctx) (Model.At h) -> text ""
  | _, Some h ->
    let then_ =
      match Option.bind (Model.draft_at m tid (Model.At h)) ~f:(fun d -> Model.item_at d path) with
      | Some (Working.Text s) -> Some s
      | _ -> None
    in
    let now =
      match Option.bind (Model.draft_at m tid (Model.shown_at p.ctx)) ~f:(fun d -> Model.item_at d path) with
      | Some (Working.Text s) -> Some s
      | _ -> None
    in
    div
      "peek"
      [ div
          "peekhead"
          [ span "dim" "scrubber at "
          ; span "dmsg" (Model.at_name m tid (Model.At h))
          ; text "  "
          ; (match then_, now with
             | None, _ -> span "dim" "not there yet"
             | Some a, Some b when String.equal a b -> span "dim" "unchanged since"
             | Some _, _ -> span "dim" "it was:")
          ; Vdom.Node.span ~attrs:[ cls "spacer" ] []
          ; act "open there" "open this term read-only at that commit" (inject (Model.Open_at (p.id, h)))
          ; act "diff with working" "that commit against the working draft" (inject (Model.Diff_at (p.id, h)))
          ]
      ; (match then_, now with
         | Some a, Some b when not (String.equal a b) -> Vdom.Node.pre ~attrs:[ cls "peektext" ] [ text a ]
         | Some a, None -> Vdom.Node.pre ~attrs:[ cls "peektext" ] [ text a ]
         | _ -> text "")
      ]
;;

(* ---- windows ------------------------------------------------------------- *)

(* a line that switches this window to another view (the registry's two
   faces: packages, or its tree) *)
let swap ~inject (p : Model.placement) ~to_ label title =
  div
    "swapline"
    [ Vdom.Node.span
        ~attrs:
          [ cls "act"
          ; Vdom.Attr.title title
          ; Vdom.Attr.on_click (fun _ -> inject (Model.Set_window_view (p.node, to_)))
          ]
        [ text label ]
    ]
;;

let body ~inject (m : Model.t) (p : Model.placement) =
  let si = scoped ~inject p.id in
  let local = Model.localize_placement m p in
  match p.tab with
  | Model.Term (tid, path) ->
    let shown = Model.shown_at p.ctx in
    let history_doors =
      match shown with
      | Model.Head | Model.At _ ->
        [ act "restore into the draft" "copy this version into the working draft, and edit it here" (inject (Model.Restore_from p.id))
        ; act "edit working" "show the working draft here instead" (inject (Model.Set_field (p.id, Model.F_at, Model.V_str "working")))
        ]
      | _ -> []
    in
    [ lens_line
        ~inject
        m
        p
        (history_doors
         @ [ act "changes" "open a diff of this term: the head against the working draft" (inject (Model.Open_changes p.id)) ]
         @ compare_actions ~inject m p)
    ; Editor.view ~inject:si local ~at:shown ~level:p.ctx.level ~history:p.ctx.history ~tree:tid path
    ; peek ~inject m p tid path
    ]
  | Model.Diff (a, b, path, inline) ->
    (* each side names its own commit *)
    [ lens_line ~commit:false ~inject m p []; diff_view ~inject m p a b path inline ]
  | Model.View Model.Explorer ->
    (if String.equal local.current Model.registry.root.id
     then [ swap ~inject p ~to_:"registry" "⇄ packages view" "show the registry as packages and versions" ]
     else [])
    @ [ Explorer.view ~inject:si local ]
  | Model.View Model.Inspector -> [ Detail.view ~inject m ]
  | Model.View Model.Context -> [ context_panel ~inject:si ~raw:inject p local ]
  | Model.View v ->
    let main =
      match v with
      | Model.Timeline -> Timeline.view ~inject:si local
      | Model.Tree -> Treeview.view ~inject:si local
      | Model.Tests -> Tests_view.view ~inject:si local
      | Model.Play -> Play.view ~inject:si local
      | Model.Graph -> Graph.view ~inject:si local
      | Model.Compare -> Compare.view ~inject:si local
      | Model.Registry ->
        div
          ""
          [ swap ~inject p ~to_:"explorer" "⇄ tree view" "show the registry as the tree it is (packages/, index/)"
          ; Registry_view.view ~inject:si local
          ]
      | Model.Explorer | Model.Inspector | Model.Context -> text ""
    in
    let diff =
      match v with
      | Model.Timeline | Model.Tree ->
        if local.show_diff
        then Cursor.diff_panel ~inject:si local
        else
          Vdom.Node.span
            ~attrs:[ cls "act showdiff"; Vdom.Attr.on_click (fun _ -> inject (Model.Show_diff true)) ]
            [ text "show changes at the cursor" ]
      | _ -> text ""
    in
    [ lens_line ~inject m p (compare_actions ~inject m p); div "viewbody" [ main; diff ] ]
;;

(* The header of a compare container: which two trees its two sides show. *)
let compare_header ~inject (m : Model.t) (r : Model.region) =
  let a, b = r.trees in
  let picker side current =
    Vdom.Node.select
      ~attrs:
        [ Vdom.Attr.on_change (fun _ v ->
            inject (Model.Set_trees (r.container, if side = 0 then v, b else a, v)))
        ]
      (List.map m.wts ~f:(fun (w : Working.t) ->
         Vdom.Node.option
           ~attrs:([ Vdom.Attr.value w.id ] @ if String.equal w.id current then [ Vdom.Attr.selected ] else [])
           [ text w.name ]))
  in
  div "cmphead" [ span "muted" "compare"; picker 0 a; span "muted" "⇹"; picker 1 b ]
;;

let slotted id kids = Vdom.Node.div ~key:id ~attrs:[ Vdom.Attr.create "slot" id; cls "slotted" ] kids

let children ~inject (m : Model.t) =
  List.map m.placements ~f:(fun (p : Model.placement) ->
    let p = Model.normalize m p in
    slotted p.id [ div "wbody" (body ~inject m p) ])
  @ List.map m.regions ~f:(fun r -> slotted r.rid [ compare_header ~inject m r ])
;;

let view ~inject (m : Model.t) =
  Vdom.Node.create
    "cwm-workspace"
    ~attrs:[ Vdom.Attr.create "storage-key" "p35-layout-v1"; cls "wm" ]
    (children ~inject m)
;;
