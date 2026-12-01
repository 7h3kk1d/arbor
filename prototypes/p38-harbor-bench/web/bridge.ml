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
  | Context -> "context"
  | Registry -> "registry"
  | Tests -> "tests"
  | Play -> "play"
;;

let view_of_name : string -> Model.view option = function
  | "timeline" -> Some Timeline
  | "tree" -> Some Tree
  | "graph" -> Some Graph
  | "compare" -> Some Compare
  | "explorer" -> Some Explorer
  | "inspector" -> Some Inspector
  | "context" -> Some Context
  | "registry" -> Some Registry
  | "tests" -> Some Tests
  | "play" -> Some Play
  | _ -> None
;;

let at_of_string : string -> Model.at = function
  | "working" -> Working
  | "head" -> Head
  | "follow" -> Follow
  | c -> At c
;;

let jat (a : Model.at) =
  match a with
  | Working -> jstr "working"
  | Head -> jstr "head"
  | At c -> jstr c
  | Follow -> jstr "follow"
;;

let jvalue : Model.value -> Js.Unsafe.any = function
  | V_str s -> jstr s
  | V_int i -> Js.Unsafe.inject i
  | V_list l -> jarr l
  | V_null -> Js.Unsafe.inject Js.null
;;

let jside (s : Model.side) =
  Js.Unsafe.obj
    (Array.of_list ((match s.s_tree with Some t -> [ "tree", jstr t ] | None -> []) @ [ "at", jat s.s_at ]))
;;

let payload : Model.tab -> string * (string * Js.Unsafe.any) list = function
  | Term (t, p) -> "p38/term", [ "tree", jstr t; "path", jarr p ]
  | View v -> "p38/view", [ "view", jstr (view_name v) ]
  | Diff (a, b, path, inline) ->
    ( "p36/diff"
    , [ "a", jside a; "b", jside b; "inline", jstr (if inline then "inline" else "side") ]
      @ match path with Some p -> [ "path", jarr p ] | None -> [] )
;;

let title (m : Model.t) : Model.tab -> string = function
  | Term (_, p) -> Option.value (List.last p) ~default:"/"
  | View v -> view_name v
  | Diff (a, b, path, _) ->
    let p = Option.value_map path ~default:"" ~f:(fun p -> Model.path_key p ^ " ") in
    let name (s : Model.side) =
      match s.s_tree with
      | Some t -> Model.at_name m t s.s_at
      | None -> Model.at_label s.s_at
    in
    p ^ name a ^ " ↔ " ^ name b
;;

let workspace () = Dom_html.document##querySelector (Js.string "cwm-workspace")

let call meth args =
  Js.Opt.iter (workspace ()) (fun w -> ignore (Js.Unsafe.meth_call w meth args : Js.Unsafe.any))
;;

(* ---- what the workspace reports ---------------------------------------- *)

(* ---- what the workspace reports ---------------------------------------- *)

let opt_str (d : js) k = if defined d && defined d.%{k} then Some (str d.%{k}) else None
let opt_int (d : js) k = if defined d && defined d.%{k} then Some (int d.%{k}) else None

(* A window's context: each setting from the window itself (pinned), else
   from the nearest container that sets it, else a default. A compare
   container sets the tree per side. *)
let resolve ~node ~(own : js) ~(default_at : Model.at) ~default_level (ancestors : js list) : Model.ctx =
  let root = Option.value_map (List.hd ancestors) ~default:node ~f:(fun a -> str a.%{"nodeId"}) in
  let parent = Option.value_map (List.last ancestors) ~default:node ~f:(fun a -> str a.%{"nodeId"}) in
  let field key ~side =
    let own_v = opt_str own key in
    match own_v with
    | Some v -> Some (v, None)
    | None ->
      List.fold ancestors ~init:None ~f:(fun acc a ->
        let d = a.%{"data"} in
        let here =
          match side with
          | true when String.equal (str a.%{"view"}) "compare" ->
            opt_str d (if Int.equal (int a.%{"index"}) 0 then "a" else "b")
          | _ -> None
        in
        match Option.first_some here (opt_str d key) with
        | Some v -> Some (v, Some (str a.%{"nodeId"}))
        | None -> acc)
  in
  let level_v =
    match opt_int own "level" with
    | Some l -> Some (l, None)
    | None ->
      List.fold ancestors ~init:None ~f:(fun acc a ->
        match opt_int a.%{"data"} "level" with
        | Some l -> Some (l, Some (str a.%{"nodeId"}))
        | None -> acc)
  in
  let tree = field "tree" ~side:true
  and at = field "at" ~side:false
  and against = field "against" ~side:false in
  (* the cursor is the scope's, never the window's own *)
  let cursor =
    List.fold ancestors ~init:None ~f:(fun acc a ->
      match opt_str a.%{"data"} "cursor" with
      | Some v -> Some (v, str a.%{"nodeId"})
      | None -> acc)
  in
  let from =
    List.filter_map
      [ Model.F_tree, Option.bind tree ~f:snd
      ; F_at, Option.bind at ~f:snd
      ; F_cursor, Option.map cursor ~f:snd
      ; F_level, Option.bind level_v ~f:snd
      ; F_against, Option.bind against ~f:snd
      ]
      ~f:(fun (f, n) -> Option.map n ~f:(fun n -> f, n))
  in
  let own_fields =
    List.filter_map
      [ Model.F_tree, tree; F_at, at; F_against, against ]
      ~f:(fun (f, v) -> match v with Some (_, None) -> Some f | _ -> None)
    @ match level_v with Some (_, None) -> [ Model.F_level ] | _ -> []
  in
  { tree = Option.value_map tree ~default:"" ~f:fst
  ; at = Option.value_map at ~default:default_at ~f:(fun (v, _) -> at_of_string v)
  ; cursor = Option.map cursor ~f:fst
  ; level = Option.value_map level_v ~default:default_level ~f:fst
  ; names = List.map ancestors ~f:(fun a -> str a.%{"nodeId"}, (if defined a.%{"title"} then str a.%{"title"} else ""))
  ; against = Option.map against ~f:fst
  ; history = not (String.equal (Option.value (opt_str own "history") ~default:"") "hidden")
  ; dir = (if defined own && defined own.%{"dir"} then List.map (to_list own.%{"dir"}) ~f:str else [])
  ; own = own_fields
  ; from
  ; root
  ; parent
  }
;;

let side (d : js) : Model.side =
  { s_tree = opt_str d "tree"; s_at = Option.value_map (opt_str d "at") ~default:Model.Working ~f:at_of_string }
;;

let decode (detail : js) =
  List.fold (to_list detail) ~init:([], []) ~f:(fun (ps, rs) p ->
    let id = str p.%{"id"} and node = str p.%{"nodeId"} in
    match str p.%{"type"} with
    | "region" ->
      let d = p.%{"data"} in
      let get k = Option.value (opt_str d k) ~default:"" in
      ps, { Model.rid = id; container = node; trees = get "a", get "b" } :: rs
    | _ ->
      let d = p.%{"data"} in
      (* bindings nobody set: a term edits the draft; a view follows the scrubber *)
      (* a term starts as the source text you edit; views at the value *)
      let is_term = String.equal (str p.%{"kind"}) "p38/term" in
      let default_at : Model.at = if is_term then Working else Follow in
      let default_level = if is_term then 0 else Model.value_index in
      let ctx = resolve ~node ~own:d ~default_at ~default_level (to_list p.%{"ancestors"}) in
      let tab : Model.tab option =
        match str p.%{"kind"} with
        | "p38/term" -> Some (Term (ctx.tree, List.map (to_list d.%{"path"}) ~f:str))
        | "p38/view" -> Option.map (view_of_name (str d.%{"view"})) ~f:(fun v -> Model.View v)
        | "p36/diff" ->
          let path = if defined d.%{"path"} then Some (List.map (to_list d.%{"path"}) ~f:str) else None in
          Some (Diff (side d.%{"a"}, side d.%{"b"}, path, not (String.equal (Option.value (opt_str d "inline") ~default:"inline") "side")))
        | _ -> None
      in
      (match tab with
       | Some tab -> { Model.id; node; tab; ctx } :: ps, rs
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
let obj fields = Js.Unsafe.obj (Array.of_list fields)

let run (m : Model.t) (r : Model.wm) =
  match r with
  | Wm_open (tab, extra) ->
    let kind, data = payload tab in
    let within, extra = List.partition_tf extra ~f:(fun (k, _) -> String.equal k "__within") in
    let data = data @ List.map extra ~f:(fun (k, v) -> k, jvalue v) in
    (* a diff opens beside the editor it came from, not as a tab over it *)
    let where =
      (match tab with
       | Diff _ -> [ "where", jstr "beside"; "near", jstr "p38/term" ]
       | _ -> [])
      @ List.map within ~f:(fun (_, v) -> "within", jvalue v)
    in
    call "open" [| jstr kind; obj data; obj ([ "title", jstr (title m tab) ] @ where) |]
  | Wm_highlight n -> call "highlight" [| (match n with Some n -> jstr n | None -> Js.Unsafe.inject Js.null) |]
  | Wm_patch (node, fields) -> call "patchData" [| jstr node; obj (List.map fields ~f:(fun (k, v) -> k, jvalue v)) |]
  | Wm_retarget (tid, p, p') ->
    List.iter m.placements ~f:(fun pl ->
      match pl.tab with
      | Term (t, q) when String.equal t tid && Model.prefix_of p q ->
        let q' = rewrite p p' q in
        call "patchData" [| jstr pl.node; obj [ "path", jarr q' ] |];
        (* p31: and its title, which the workspace keeps apart from the data *)
        ignore
          (Js.Unsafe.fun_call
             (* never let a missing or failing helper abort the action *)
             (Js.Unsafe.js_expr
                "(function (n, t) { try { if (typeof window.p36Retitle === 'function') window.p36Retitle(n, t) } catch (e) { console.warn('retitle', e) } })")
             [| jstr pl.node; jstr (title m (Model.Term (t, q'))) |]
           : Js.Unsafe.any)
      | _ -> ())
  | Wm_close_tree tid ->
    List.iter m.placements ~f:(fun pl ->
      match pl.tab with
      | Term (t, _) when String.equal t tid && List.mem pl.ctx.own F_tree ~equal:Model.equal_field ->
        call "closePlacement" [| jstr pl.id |]
      | _ -> ())
  | Wm_close_view v ->
    List.iter m.placements ~f:(fun pl ->
      if Model.equal_tab pl.tab (View v) then call "closePlacement" [| jstr pl.id |])
;;

let flush (m : Model.t) = Effect.of_sync_fun (fun () -> List.iter m.outbox ~f:(run m)) ()
