(* The workbench is a <cwm-workspace>: a compositional window manager that
   owns the layout (tabs, splits, a scrolling strip of columns, docks; drag
   and drop, keyboard, the ⌘K palette). We render what goes in it: one child
   per window it reports, with slot = the window's placement id, plus the
   regions of containers it asks us to fill (the header of a compare).

   Moving a window only reassigns its slot, so our DOM never moves: an editor
   keeps its caret and scroll position wherever it is dragged. *)
open! Core
open! Bonsai_web
open Ui

let body ~inject (m : Model.t) = function
  | Model.Term (tid, p) -> Editor.view ~inject m ~tree:tid p
  | Model.View Model.Explorer -> Explorer.view ~inject m
  | Model.View Model.Inspector -> Detail.view ~inject m
  | Model.View v ->
    let main =
      match v with
      | Model.Timeline -> Timeline.view ~inject m
      | Model.Tree -> Treeview.view ~inject m
      | Model.Graph -> Graph.view ~inject m
      | Model.Compare -> Compare.view ~inject m
      | Model.Explorer | Model.Inspector -> text ""
    in
    let diff =
      match v with
      | Model.Timeline | Model.Tree ->
        if m.show_diff
        then Cursor.diff_panel ~inject m
        else
          Vdom.Node.span
            ~attrs:[ cls "act showdiff"; Vdom.Attr.on_click (fun _ -> inject (Model.Show_diff true)) ]
            [ text "show changes at the cursor" ]
      | _ -> text ""
    in
    div "viewbody" [ main; diff ]
;;

(* The header of a compare container: which two trees its two sides show.
   The choice is an address, so it lives in the container's payload in the
   layout (saved and undone with it); the terms below read it from there. *)
let compare_header ~inject (m : Model.t) (r : Model.region) =
  let a, b = r.trees in
  let picker side current =
    Vdom.Node.select
      ~attrs:
        [ Vdom.Attr.on_change (fun _ v ->
            inject (Model.Set_trees (r.container, if side = 0 then v, b else a, v)))
        ]
      (List.map m.wts ~f:(fun (w : P26_substrate.Working.t) ->
         Vdom.Node.option
           ~attrs:([ Vdom.Attr.value w.id ] @ if String.equal w.id current then [ Vdom.Attr.selected ] else [])
           [ text w.name ]))
  in
  div "cmphead" [ span "muted" "compare"; picker 0 a; span "muted" "⇹"; picker 1 b ]
;;

let slotted id kids = Vdom.Node.div ~key:id ~attrs:[ Vdom.Attr.create "slot" id; cls "slotted" ] kids

let children ~inject (m : Model.t) =
  List.map m.placements ~f:(fun (p : Model.placement) ->
    slotted p.id [ div "wbody" [ body ~inject m p.tab ] ])
  @ List.map m.regions ~f:(fun r -> slotted r.rid [ compare_header ~inject m r ])
;;

let view ~inject (m : Model.t) =
  Vdom.Node.create
    "cwm-workspace"
    ~attrs:[ Vdom.Attr.create "storage-key" "p27-layout-v1"; cls "wm" ]
    (children ~inject m)
;;
