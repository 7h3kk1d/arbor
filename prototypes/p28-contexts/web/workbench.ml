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
open P26_substrate
open Ui

let scoped ~inject pid a = inject (Model.Scoped (pid, a))

(* ---- a window's settings line ------------------------------------------- *)

(* tree · commit · level, each pinned (●: set by this window) or inherited
   (○: from its container); click to pin it as shown or to inherit again *)
let lens_line ?(commit = true) ~inject (m : Model.t) (p : Model.placement) extra =
  let c = p.ctx in
  let item f label title =
    let pinned = List.mem c.own f ~equal:Model.equal_field in
    Vdom.Node.span
      ~attrs:
        [ cls ("lens" ^ if pinned then " pinned" else "")
        ; Vdom.Attr.title
            (title
             ^ if pinned
               then "\npinned in this window: click to inherit from its container"
               else "\nfrom its container: click to pin it here")
        ; Vdom.Attr.on_click (fun _ -> inject (if pinned then Model.Unpin (p.id, [ f ]) else Model.Pin (p.id, [ f ])))
        ]
      [ text ((if pinned then "● " else "○ ") ^ label) ]
  in
  let tree_name = Option.value_map (Model.find m c.tree) ~default:c.tree ~f:(fun w -> w.name) in
  let read_only =
    match p.tab, c.at with
    | Model.Term _, (Model.Head | Model.At _) -> [ span "ro" "read-only" ]
    | _ -> []
  in
  div
    "lensline"
    ([ item Model.F_tree tree_name "the working tree"
     ]
     @ (if commit then [ item Model.F_at (Model.at_name m c.tree c.at) "the commit: working (editable), head, or a fixed commit" ] else [])
     @ [ item Model.F_level (List.nth_exn Model.level_names c.level) "the level"
     ]
     @ read_only
     @ [ Vdom.Node.span ~attrs:[ cls "spacer" ] [] ]
     @ extra)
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
      | Model.Working -> None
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
let context_panel ~inject (local : Model.t) =
  let tree_select =
    Vdom.Node.select
      ~attrs:[ cls "treesel"; Vdom.Attr.on_change (fun _ v -> inject (Model.Switch v)) ]
      (List.map local.wts ~f:(fun (w : Working.t) ->
         Vdom.Node.option
           ~attrs:([ Vdom.Attr.value w.id ] @ if String.equal w.id local.current then [ Vdom.Attr.selected ] else [])
           [ text w.name ]))
  in
  div "ctxpanel" [ div "crow" [ tree_select; level_picker ~inject local ]; Cursor.scrubber ~inject local ]
;;

(* ---- windows ------------------------------------------------------------- *)

let body ~inject (m : Model.t) (p : Model.placement) =
  let si = scoped ~inject p.id in
  let local = Model.localize m p.ctx in
  match p.tab with
  | Model.Term (tid, path) ->
    [ lens_line
        ~inject
        m
        p
        ([ act "changes" "open a diff of this term: the head against the working draft" (inject (Model.Open_changes p.id)) ]
         @ compare_actions ~inject m p)
    ; Editor.view ~inject:si local ~at:p.ctx.at ~tree:tid path
    ]
  | Model.Diff (a, b, path, inline) ->
    (* each side names its own commit *)
    [ lens_line ~commit:false ~inject m p []; diff_view ~inject m p a b path inline ]
  | Model.View Model.Explorer -> [ Explorer.view ~inject:si local ]
  | Model.View Model.Inspector -> [ Detail.view ~inject m ]
  | Model.View Model.Context -> [ context_panel ~inject:si local ]
  | Model.View v ->
    let main =
      match v with
      | Model.Timeline -> Timeline.view ~inject:si local
      | Model.Tree -> Treeview.view ~inject:si local
      | Model.Graph -> Graph.view ~inject:si local
      | Model.Compare -> Compare.view ~inject:si local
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
  List.map m.placements ~f:(fun (p : Model.placement) -> slotted p.id [ div "wbody" (body ~inject m p) ])
  @ List.map m.regions ~f:(fun r -> slotted r.rid [ compare_header ~inject m r ])
;;

let view ~inject (m : Model.t) =
  Vdom.Node.create
    "cwm-workspace"
    ~attrs:[ Vdom.Attr.create "storage-key" "p28-layout-v1"; cls "wm" ]
    (children ~inject m)
;;
