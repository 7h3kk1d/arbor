(* The boundary with <cwm-workspace>, the window manager.

   It owns the layout; we own everything in it. The two sides meet in two
   places only:
   - the workspace reports its placements (the windows, and regions of
     containers we fill) and the focus, as DOM events;
   - we ask it for layout changes: open a payload (focusing it if it is
     already open), update a payload, close a window.

   A payload is an address ([Term (tree, path)], [View v]); the things it
   points at stay in our model. A term window inside a compare container
   carries no tree: it takes the tree from the container's payload, by which
   side it is on. *)
open! Core
open! Bonsai_web
open Js_of_ocaml

type js = < > Js.t

let ( .%{} ) (o : js) k : js = Js.Unsafe.get o (Js.string k)
let defined (x : js) = not (Js.Unsafe.equals x Js.undefined || Js.Unsafe.equals x Js.null)
let str (x : js) = Js.to_string (Js.Unsafe.coerce x : Js.js_string Js.t)
let int (x : js) = Float.to_int (Js.float_of_number (Js.Unsafe.coerce x : Js.number Js.t))
let to_list (a : js) : js list = Array.to_list (Js.to_array (Js.Unsafe.coerce a : js Js.js_array Js.t))
let jstr s = Js.Unsafe.inject (Js.string s)
let jarr l = Js.Unsafe.inject (Js.array (Array.of_list (List.map l ~f:Js.string)))

let view_name : Model.view -> string = function
  | Timeline -> "timeline"
  | Tree -> "tree"
  | Graph -> "graph"
  | Compare -> "compare"
  | Explorer -> "explorer"
  | Inspector -> "inspector"
;;

let view_of_name : string -> Model.view option = function
  | "timeline" -> Some Timeline
  | "tree" -> Some Tree
  | "graph" -> Some Graph
  | "compare" -> Some Compare
  | "explorer" -> Some Explorer
  | "inspector" -> Some Inspector
  | _ -> None
;;

let payload : Model.tab -> string * Js.Unsafe.any = function
  | Term (t, p) -> "p27/term", Js.Unsafe.obj [| "tree", jstr t; "path", jarr p |]
  | View v -> "p27/view", Js.Unsafe.obj [| "view", jstr (view_name v) |]
;;

let title : Model.tab -> string = function
  | Term (_, p) -> Option.value (List.last p) ~default:"/"
  | View v -> view_name v
;;

let workspace () = Dom_html.document##querySelector (Js.string "cwm-workspace")

let call meth args =
  Js.Opt.iter (workspace ()) (fun w -> ignore (Js.Unsafe.meth_call w meth args : Js.Unsafe.any))
;;

(* ---- what the workspace reports ---------------------------------------- *)

(* The tree a compare container gives the term on side [index]. *)
let tree_from_compare ancestors =
  match List.last ancestors with
  | Some a when String.equal (str a.%{"view"}) "compare" && defined a.%{"data"} ->
    let d = a.%{"data"} in
    let side = if Int.equal (int a.%{"index"}) 0 then "a" else "b" in
    if defined d.%{side} then Some (str d.%{side}) else None
  | _ -> None
;;

let decode (detail : js) =
  List.fold (to_list detail) ~init:([], []) ~f:(fun (ps, rs) p ->
    let id = str p.%{"id"} and node = str p.%{"nodeId"} in
    match str p.%{"type"} with
    | "region" ->
      let d = p.%{"data"} in
      let get k = if defined d && defined d.%{k} then str d.%{k} else "" in
      ps, { Model.rid = id; container = node; trees = get "a", get "b" } :: rs
    | _ ->
      let d = p.%{"data"} in
      let tab =
        match str p.%{"kind"} with
        | "p27/term" ->
          let path = List.map (to_list d.%{"path"}) ~f:str in
          if defined d.%{"tree"}
          then Some (Model.Term (str d.%{"tree"}, path), false)
          else
            Option.map (tree_from_compare (to_list p.%{"ancestors"})) ~f:(fun t -> Model.Term (t, path), true)
        | "p27/view" -> Option.map (view_of_name (str d.%{"view"})) ~f:(fun v -> Model.View v, false)
        | _ -> None
      in
      (match tab with
       | Some (tab, free) -> { Model.id; node; tab; free } :: ps, rs
       | None -> ps, rs))
  |> fun (ps, rs) -> List.rev ps, List.rev rs
;;

(* Listen for the workspace's events (they bubble to the document) and feed
   them to the state machine. *)
let install ~(inject : Model.action -> unit Effect.t) =
  let send a = Effect.Expert.handle_non_dom_event_exn (inject a) in
  let placements detail = send (Model.Wm_placements (decode detail)) in
  let listen name f =
    ignore
      (Dom.addEventListener
         Dom_html.document
         (Dom.Event.make name)
         (Dom.handler (fun ev ->
            f (Js.Unsafe.coerce ev : js).%{"detail"};
            Js._true))
         Js._false
       : Dom.event_listener_id)
  in
  listen "cwm-placements" placements;
  listen "cwm-focus" (fun d ->
    let p = d.%{"placement"} in
    send (Model.Wm_focus (if defined p then Some (str p.%{"id"}) else None)));
  (* the workspace may have reported before we listened *)
  Js.Opt.iter (workspace ()) (fun w -> placements (Js.Unsafe.coerce w : js).%{"placements"})
;;

(* ---- what we ask of it -------------------------------------------------- *)

let rewrite p p' q = if Model.prefix_of p q then p' @ List.drop q (List.length p) else q

let run (m : Model.t) (r : Model.wm) =
  match r with
  | Wm_open tab ->
    let kind, data = payload tab in
    call "open" [| jstr kind; data; Js.Unsafe.obj [| "title", jstr (title tab) |] |]
  | Wm_retarget (tid, p, p') ->
    List.iter m.placements ~f:(fun pl ->
      match pl.tab with
      | Term (t, q) when String.equal t tid && Model.prefix_of p q ->
        (* a term in a compare container keeps taking its tree from the container *)
        let data =
          if pl.free
          then Js.Unsafe.obj [| "path", jarr (rewrite p p' q) |]
          else snd (payload (Term (t, rewrite p p' q)))
        in
        call "setData" [| jstr pl.node; data |]
      | _ -> ())
  | Wm_close_tree tid ->
    List.iter m.placements ~f:(fun pl ->
      match pl.tab with
      | Term (t, _) when String.equal t tid && not pl.free -> call "closePlacement" [| jstr pl.id |]
      | _ -> ())
  | Wm_close_view v ->
    List.iter m.placements ~f:(fun pl ->
      if Model.equal_tab pl.tab (View v) then call "closePlacement" [| jstr pl.id |])
  | Wm_set_trees (c, (a, b)) -> call "setData" [| jstr c; Js.Unsafe.obj [| "a", jstr a; "b", jstr b |] |]
;;

let flush (m : Model.t) = Effect.of_sync_fun (fun () -> List.iter m.outbox ~f:(run m)) ()
