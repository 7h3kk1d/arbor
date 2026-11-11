(* The paper's Fig. 1, drawn from live e-summaries.

   (a) the input tree: λ boxes with their binder names, application nodes,
       variables as named circles.
   (b-e) for a subexpression, a pair of panels:
       Structure  the whole tree, greyed outside the subexpression; inside
                  it, every variable is an anonymous dot and each λ shows its
                  position tree as a blue skeleton running down to the
                  occurrences it binds.
       VarMap     one skeleton per free name of the subexpression, rooted at
                  a circle carrying the name: the subexpression's shape,
                  faint, with the branches that reach the name drawn solid.

   Position trees pass straight through λ nodes (they have one child), so a
   skeleton is drawn along the tree's own edges. Layout is a tidy tree:
   leaves left to right, a parent centred over its first and last child. *)
open! Core
open! Bonsai_web
open P25_substrate

let svg tag attrs kids = Vdom.Node.create_svg tag ~attrs kids
let a k v = Vdom.Attr.create k v
let ff f = Printf.sprintf "%.1f" f

type pos =
  { path : int list
  ; node : Esummary.node
  ; x : float
  ; y : float
  }

let dx = 30.
let dy = 34.

let layout (n : Esummary.node) : pos list =
  let next = ref 0 in
  let acc = ref [] in
  let rec go (n : Esummary.node) rpath depth =
    let x =
      match n.kids with
      | [] ->
        let x = Float.of_int !next in
        incr next;
        x
      | kids ->
        let xs = List.mapi kids ~f:(fun i k -> go k (i :: rpath) (depth + 1)) in
        (List.hd_exn xs +. List.last_exn xs) /. 2.
    in
    acc := { path = List.rev rpath; node = n; x; y = Float.of_int depth } :: !acc;
    x
  in
  ignore (go n [] 0 : float);
  List.rev_map !acc ~f:(fun p -> { p with x = p.x *. dx; y = p.y *. dy })
;;

let find_pos ps path = List.find ps ~f:(fun p -> List.equal Int.equal p.path path)

let rec is_prefix ~prefix l =
  match prefix, l with
  | [], _ -> true
  | x :: xs, y :: ys -> x = y && is_prefix ~prefix:xs ys
  | _ -> false
;;

let parent path = List.drop_last path |> Option.value ~default:[]

(* The nodes a position tree visits, as paths relative to the node it hangs
   from. Unary nodes (λ) are transparent. *)
let route (n : Esummary.node) (pt : Postree.t) : int list list =
  let rec go (n : Esummary.node) pt rrel =
    let here = List.rev rrel in
    match n.term, pt, n.kids with
    | Named.Lam _, _, [ k ] -> here :: go k pt (0 :: rrel)
    | _, Postree.Here, _ -> [ here ]
    | _, Postree.Kids os, kids ->
      here
      :: List.concat
           (List.mapi os ~f:(fun i o ->
              match o, List.nth kids i with
              | Some q, Some k -> go k q (i :: rrel)
              | _ -> []))
  in
  go n pt []
;;

(* ---- glyphs ----------------------------------------------------------- *)

let text_at ?(cls = "lbl") x y s =
  svg
    "text"
    [ a "x" (ff x); a "y" (ff y); a "class" cls; a "text-anchor" "middle"; a "dominant-baseline" "central" ]
    [ Vdom.Node.text s ]
;;

let box ~cls x y w h label =
  svg
    "g"
    [ a "class" cls ]
    [ svg
        "rect"
        [ a "x" (ff (x -. (w /. 2.)))
        ; a "y" (ff (y -. (h /. 2.)))
        ; a "width" (ff w)
        ; a "height" (ff h)
        ; a "rx" "3"
        ]
        []
    ; text_at x y label
    ]
;;

let circle ~cls x y r label =
  svg
    "g"
    [ a "class" cls ]
    [ svg "circle" [ a "cx" (ff x); a "cy" (ff y); a "r" (ff r) ] []; text_at x y label ]
;;

(* `named`: draw binder and variable names (panel a); otherwise anonymous. *)
let glyph ~named (n : Esummary.node) x y =
  match n.term with
  | Named.Var v -> if named then circle ~cls:"g-var" x y 9. v else circle ~cls:"g-svar" x y 3.5 ""
  | Named.Lam (v, _) ->
    if named then box ~cls:"g-lam" x y 30. 15. ("λ " ^ v) else box ~cls:"g-lam" x y 18. 15. "λ"
  | Named.App _ -> box ~cls:"g-app" x y 12. 12. ""
  | Named.If _ -> box ~cls:"g-if" x y 18. 13. "if"
  | Named.Nat k -> box ~cls:"g-lit" x y (8. +. (6. *. Float.of_int (String.length (Int.to_string k)))) 13. (Int.to_string k)
  | Named.Prim Prim.Nil -> box ~cls:"g-lit" x y 16. 13. "[]"
  | Named.Prim o -> box ~cls:"g-lit" x y (8. +. (6. *. Float.of_int (String.length (Prim.symbol o)))) 13. (Prim.symbol o)
;;

let line ~cls (x1, y1) (x2, y2) =
  svg "line" [ a "x1" (ff x1); a "y1" (ff y1); a "x2" (ff x2); a "y2" (ff y2); a "class" cls ] []
;;

let defs =
  svg
    "defs"
    []
    [ svg
        "marker"
        [ a "id" "ptarrow"
        ; a "viewBox" "0 0 8 8"
        ; a "refX" "7"
        ; a "refY" "4"
        ; a "markerWidth" "5"
        ; a "markerHeight" "5"
        ; a "orient" "auto-start-reverse"
        ]
        [ svg "path" [ a "d" "M 0 0 L 8 4 L 0 8 z"; a "class" "arrowhead" ] [] ]
    ]
;;

let pad = 18.

(* An svg sized to its content, scaled by [scale]. [top] is extra room above
   y = 0 (for VarMap roots). *)
let frame ?(scale = 1.) ?(top = 0.) ~cls ~w ~h kids =
  let vw = w +. (2. *. pad) in
  let vh = h +. (2. *. pad) +. top in
  svg
    "svg"
    [ a "class" cls
    ; a "width" (ff (vw *. scale))
    ; a "height" (ff (vh *. scale))
    ; a "viewBox" (Printf.sprintf "%s %s %s %s" (ff (-.pad)) (ff (-.pad -. top)) (ff vw) (ff vh))
    ]
    (defs :: kids)
;;

let extent ps =
  let maxx = List.fold ps ~init:0. ~f:(fun m p -> Float.max m p.x) in
  let maxy = List.fold ps ~init:0. ~f:(fun m p -> Float.max m p.y) in
  maxx, maxy
;;

let tree_edges ~cls_of ps =
  List.filter_map ps ~f:(fun p ->
    match p.path with
    | [] -> None
    | path ->
      Option.map (find_pos ps (parent path)) ~f:(fun q ->
        line ~cls:(cls_of q p) (q.x, q.y) (p.x, p.y)))
;;

(* A position tree drawn along the edges it follows. [base] is the path of
   the node it hangs from; [off] shifts it sideways so that several
   skeletons through one edge stay apart. *)
let skeleton ~cls ~off ps base (from : Esummary.node) pt =
  let r = route from pt in
  let abs rel = base @ rel in
  List.concat_map r ~f:(fun rel ->
    match rel with
    | [] -> []
    | _ ->
      (match find_pos ps (abs (parent rel)), find_pos ps (abs rel) with
       | Some q, Some p ->
         let leaf =
           match p.node.term with
           | Named.Var _ -> true
           | _ -> false
         in
         [ svg
             "line"
             ([ a "x1" (ff (q.x +. off))
              ; a "y1" (ff q.y)
              ; a "x2" (ff (p.x +. off))
              ; a "y2" (ff (if leaf then p.y -. 5. else p.y))
              ; a "class" cls
              ]
              @ if leaf then [ a "marker-end" "url(#ptarrow)" ] else [])
             []
         ]
       | _ -> []))
;;

(* ---- panels ----------------------------------------------------------- *)

(* (a): the input expression, named. Clicking a node picks a
   subexpression. *)
let input_panel ?scale ?pick ~sub (root : Esummary.node) =
  let ps = layout root in
  let w, h = extent ps in
  let edges = tree_edges ps ~cls_of:(fun _ _ -> "e-tree") in
  let nodes =
    List.map ps ~f:(fun p ->
      let selected = List.equal Int.equal p.path sub in
      let inside = is_prefix ~prefix:sub p.path in
      svg
        "g"
        ([ a "class" ("node" ^ (if selected then " picked" else "") ^ if inside then " inside" else "") ]
         @
         match pick with
         | Some f -> [ Vdom.Attr.on_click (fun _ -> f p.path) ]
         | None -> [])
        ((if selected
          then [ svg "circle" [ a "cx" (ff p.x); a "cy" (ff p.y); a "r" "15"; a "class" "halo" ] [] ]
          else [])
         @ [ glyph ~named:true p.node p.x p.y ]))
  in
  frame ?scale ~cls:"fig fig-a" ~w ~h (edges @ nodes)
;;

(* Structure panel for the subexpression at [sub]. *)
let structure_panel ?scale ~sub (root : Esummary.node) =
  let ps = layout root in
  let w, h = extent ps in
  let inside p = is_prefix ~prefix:sub p.path in
  let edges =
    tree_edges ps ~cls_of:(fun q p -> if inside q && inside p then "e-tree" else "e-ghost")
  in
  let nodes =
    List.map ps ~f:(fun p ->
      if inside p
      then glyph ~named:false p.node p.x p.y
      else svg "circle" [ a "cx" (ff p.x); a "cy" (ff p.y); a "r" "3"; a "class" "ghost" ] [])
  in
  let binders =
    List.filter ps ~f:inside
    |> List.filter_map ~f:(fun p ->
      match p.node.summary.structure with
      | Structure.SLam (Some pt, _) -> Some (p, pt)
      | _ -> None)
    |> List.concat_mapi ~f:(fun i (p, pt) ->
      skeleton ~cls:"pt-bind" ~off:(4. +. (2.5 *. Float.of_int (i mod 3))) ps p.path p.node pt)
  in
  frame ?scale ~cls:"fig fig-s" ~w ~h (edges @ binders @ nodes)
;;

(* One VarMap skeleton: [n]'s shape, faint, with the name's branches solid. *)
let varmap_tree ~cls (n : Esummary.node) name pt =
  let ps = layout n in
  let w, h = extent ps in
  let r = route n pt in
  let on p = List.mem r p.path ~equal:(List.equal Int.equal) in
  let edges = tree_edges ps ~cls_of:(fun q p -> if on q && on p then "e-route" else "e-faint") in
  let dots =
    List.filter_map ps ~f:(fun p ->
      match p.node.term with
      | Named.Var _ when on p -> Some (circle ~cls:"g-occ" p.x p.y 3.5 "")
      | _ -> None)
  in
  let rx = (List.hd_exn ps).x in
  let root =
    [ line ~cls:"e-route" (rx, -.(dy *. 0.75)) (rx, 0.)
    ; circle ~cls:("g-var " ^ cls) rx (-.(dy *. 0.75)) 9. name
    ]
  in
  w, h, edges @ dots @ root
;;

let varmap_panel ?scale ?(cls_of = fun _ -> "") ?entries (n : Esummary.node) =
  match Option.value entries ~default:n.summary.vars with
  | [] ->
    frame ?scale ~cls:"fig fig-v empty" ~w:40. ~h:20. [ text_at 20. 10. ~cls:"lbl dim" "{ }" ]
  | vars ->
    let gap = 14. in
    let x0 = ref 0. in
    let h = ref 0. in
    let groups =
      List.map vars ~f:(fun (name, pt) ->
        let w, hh, kids = varmap_tree ~cls:(cls_of name) n name pt in
        let g = svg "g" [ a "transform" (Printf.sprintf "translate(%s,0)" (ff !x0)) ] kids in
        x0 := !x0 +. w +. gap +. 20.;
        h := Float.max !h hh;
        g)
    in
    frame ?scale ~top:(dy *. 0.75) ~cls:"fig fig-v" ~w:(!x0 -. gap -. 20.) ~h:!h groups
;;

let captioned cap node = Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "panel" ] [ node; Vdom.Node.div ~attrs:[ Vdom.Attr.class_ "cap" ] [ Vdom.Node.text cap ] ]

(* One e-summary as Fig. 1 draws it: Structure | VarMap. *)
let pair ?scale ~sub root =
  match Model.sub_node root sub with
  | None -> Vdom.Node.none
  | Some n ->
    Vdom.Node.div
      ~attrs:[ Vdom.Attr.class_ "pair" ]
      [ captioned "Structure" (structure_panel ?scale ~sub root)
      ; captioned "VarMap" (varmap_panel ?scale n)
      ]
;;

(* Panels b-e: from the picked subexpression out to the whole term. *)
let strip ?scale ~sub root =
  let rec prefixes p = p :: (match p with [] -> [] | _ -> prefixes (parent p)) in
  let subs = prefixes sub in
  List.mapi subs ~f:(fun i s ->
    let letter = String.of_char (Char.of_int_exn (Char.to_int 'b' + i)) in
    Vdom.Node.div
      ~attrs:[ Vdom.Attr.class_ "step" ]
      [ Vdom.Node.div
          ~attrs:[ Vdom.Attr.class_ "steplabel" ]
          [ Vdom.Node.span ~attrs:[ Vdom.Attr.class_ "letter" ] [ Vdom.Node.text letter ]
          ; Vdom.Node.text
              (match Model.sub_node root s with
               | Some n -> Named.show n.term
               | None -> "")
          ]
      ; pair ?scale ~sub:s root
      ])
;;
