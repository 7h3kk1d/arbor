(* A reference, shown collapsed and expandable in place.

   Collapsed, a reference is either its hash (`Hash`: for slots that hold a
   reference, like a namespace entry, a causal's value or parent, a linked
   term's refs) or a one-line summary of what it points at (`Summary`: for
   display cells). The ▸ opens it where it stands; what opens is the object
   itself, whose own references are collapsed again, so a namespace opens to
   its entries' hashes, an entry opens to its text, a causal opens to its
   message, value and parent, and so on down.

   Which references are open is kept per location (`at`), so opening a
   namespace in one timeline cell does not open it in every view. *)
open! Core
open! Bonsai_web
open Js_of_ocaml
open P33_substrate
open Ui

type style =
  | Hash
  | Summary

let summary ?(n = 30) h =
  match Model.get h with
  | Some (Store.Causal (_, Causal.Init)) -> "⟲ empty"
  | Some (Store.Causal (_, Causal.Commit { msg; _ })) ->
    let k = List.length (Translate.history (Model.st ()) h) in
    sprintf "⟲ %s (%d)" (truncate n msg) k
  | Some (Store.Ns (_, ns)) ->
    "{"
    ^ truncate
        n
        (String.concat
           ~sep:", "
           (List.map ns.entries ~f:(fun (k, e) ->
              match e with
              | Namespace.Term _ -> k
              | Namespace.Child _ -> k ^ "/"
              | Namespace.Graft _ -> k ^ "/⇢")))
    ^ "}"
  | Some (Store.Failure (_, msg)) -> "⚠ " ^ truncate n msg
  | Some o -> truncate n (Store.show_obj o)
  | None -> "?"
;;

(* The full form of a term, as it is printed when opened, clipped to a
   reasonable size: the text with its line breaks, a tree level indented,
   anything else as printed. Namespaces and causals keep their one-line
   summary. *)
let full ?(lines = 8) ?(chars = 480) h =
  let s =
    match Model.get h with
    | Some (Store.Text s) -> Some s
    | Some (Store.Failure (_, msg)) -> Some ("⚠ " ^ msg)
    | Some ((Store.Cst _ | Store.Stree _) as o) -> Some (Store.show_obj_tree o)
    | Some ((Store.Named _ | Store.Linked _ | Store.Value _ | Store.Typed _ | Store.Code _) as o) ->
      Some (Store.show_obj o)
    | _ -> None
  in
  Option.map s ~f:(fun s ->
    let ls = String.split_lines s in
    let more = List.length ls > lines in
    let s = String.concat ~sep:"\n" (List.take ls lines) in
    let s = if String.length s > chars then String.prefix s (chars - 1) ^ "…" else s in
    if more then s ^ "\n…" else s)
;;

let kind_of h =
  match Model.get h with
  | Some o ->
    let lvl = Store.level_name (Store.level_of o) in
    (match Store.sort_of o with
     | Store.S_causal -> lvl ^ " causal"
     | Store.S_ns -> lvl ^ " namespace"
     | Store.S_term -> if Model.is_failure h then lvl ^ " failure" else lvl ^ " term"
     | Store.S_other -> "context")
  | None -> "missing"
;;

let stop ev = Dom_html.stopPropagation ev

let rec view ~inject (m : Model.t) ?(style = Hash) ?label ?label_node ?(n = 30) ?on_label ~at h =
  let key = at ^ "@" ^ h in
  let open_ = Set.mem m.expanded key in
  let failed = Model.is_failure h in
  let toggle =
    Vdom.Node.span
      ~attrs:
        [ cls "rtog"
        ; Vdom.Attr.title (if open_ then "collapse" else "expand in place")
        ; Vdom.Attr.on_click (fun ev ->
            stop ev;
            inject (Model.Toggle key))
        ]
      [ text (if open_ then "▾" else "▸") ]
  in
  let head =
    let shown =
      match label, style with
      | Some l, _ -> l
      | None, Summary ->
        if m.compact then summary ~n h else Option.value (full h) ~default:(summary ~n h)
      | None, Hash -> "#" ^ short h
    in
    Vdom.Node.span
      ~attrs:
        [ cls
            ("rlabel " ^ Model.level_class h
             ^ (if failed then " failed" else "")
             ^
             match style, label with
             | Hash, _ -> " rhash"
             | Summary, None when not m.compact -> " rfull"
             | Summary, _ -> "")
        ; Vdom.Attr.title (kind_of h ^ "  #" ^ h ^ "\n" ^ summary ~n:200 h)
        ; Vdom.Attr.on_click (fun ev ->
            stop ev;
            match on_label with
            | Some f -> f ()
            | None -> inject (Model.Toggle key))
        ]
      [ (match label_node with
         | Some node -> node
         | None -> text shown)
      ]
  in
  if not open_
  then Vdom.Node.span ~attrs:[ cls "ref" ] [ toggle; head ]
  else
    Vdom.Node.div
      ~attrs:[ cls "ref open" ]
      [ div
          "rhead"
          ([ toggle
          ; span ("rkind " ^ Model.level_class h) (kind_of h)
          ; span "rid" ("#" ^ short h)
          ; Vdom.Node.span
              ~attrs:
                [ cls "rinspect"
                ; Vdom.Attr.title "open in the inspector (provenance, held by)"
                ; Vdom.Attr.on_click (fun ev ->
                    stop ev;
                    Effect.Many [ inject (Model.Select (Some h)); inject (Model.Inspector true) ])
                ]
              [ text "inspect" ]
          ]
          @ (match Model.get h with
             | Some (Store.Causal (Store.L_text, Causal.Commit _)) ->
               [ Vdom.Node.span
                   ~attrs:
                     [ cls "rinspect"
                     ; Vdom.Attr.title "copy this commit: a dependency can then be pinned to it exactly (⇣ on its row), or added"
                     ; Vdom.Attr.on_click (fun ev ->
                         stop ev;
                         inject (Model.Copy (h, Model.commit_name h)))
                     ]
                   [ text "⧉ copy" ]
               ]
             | _ -> []))
      ; body ~inject m ~at:key h
      ]

and body ~inject m ~at h =
  let sub ?style ?label name h' = view ~inject m ?style ?label ~at:(at ^ "/" ^ name) h' in
  let row k v = div "rrow" [ span "rkey" k; v ] in
  match Model.get h with
  | None -> span "dim" "not in the store"
  | Some o ->
    (match o with
     | Store.Causal (_, Causal.Init) -> div "rbody" [ span "dim" "Init: no commits" ]
     | Store.Causal (_, Causal.Commit { value; msg; change; parents }) ->
       let label = Model.version_label h in
       div
         "rbody"
         ([ row "msg" (span "rmsg" msg) ]
          @ (if String.is_empty change then [] else [ row "change" (span "chid" change) ])
          @ (match label with
             | Some l -> [ row "version" (span "rmsg" l) ]
             | None -> [])
          @ [ row "value" (sub "value" value) ]
          @ List.mapi parents ~f:(fun i p ->
            row (if List.length parents = 1 then "parent" else sprintf "parent %d" (i + 1)) (sub (sprintf "parent%d" i) p)))
     | Store.Ns (_, ns) ->
       div
         "rbody"
         (span
            "dim"
            (match ns.sort with
             | Namespace.ChildTree -> "directories are trees"
             | Namespace.ChildCausal -> "directories are causals")
          :: List.map ns.entries ~f:(fun (k, e) ->
            match e with
            | Namespace.Term t -> row k (sub k t)
            | Namespace.Child c -> row (k ^ "/") (sub k c)
            | Namespace.Graft c -> row (k ^ "/ ⇢") (sub k c)))
     | Store.Failure (_, msg) -> div "rbody" [ Vdom.Node.pre ~attrs:[ cls "rpre failed" ] [ text msg ] ]
     | _ ->
       let refs =
         match o with
         | Store.Linked l | Store.Typed (l, _) ->
           List.mapi (Linked.refs l) ~f:(fun i r -> row "ref" (sub (Int.to_string i) r))
         | Store.Code c ->
           List.mapi (Code.globals c) ~f:(fun i r -> row "global" (sub (Int.to_string i) r))
         | _ -> []
       in
       let free =
         match o with
         | Store.Linked _ ->
           (match Store.free_closure (Model.st ()) h with
            | [] -> []
            | fs -> [ row "free" (span "open" (String.concat ~sep:", " fs)) ])
         | _ -> []
       in
       (* the translations this object went through, one step each *)
       let outs =
         Store.edges_from (Model.st ()) h
         |> List.dedup_and_sort ~compare:(fun (a : Store.edge) b ->
           [%compare: string * string] (a.proc, a.output) (b.proc, b.output))
         |> List.filter ~f:(fun (e : Store.edge) -> not (String.equal e.output h))
         |> List.map ~f:(fun (e : Store.edge) ->
           let under =
             match e.ctx with
             | Some c ->
               (match Model.get c.reduced with
                | Some (Store.Context []) | None -> []
                | Some (Store.Context ctx) ->
                  [ span
                      "dim"
                      ("  under "
                       ^ String.concat
                           ~sep:", "
                           (List.map ctx ~f:(fun (n, t) ->
                              match (t : Context.target) with
                              | Term th -> n ^ " ↦ " ^ summary ~n:16 th
                              | Var y -> n ^ " ↦ ?" ^ y)))
                  ]
                | Some _ -> [])
             | None -> []
           in
           div
             "rrow"
             ([ span "rkey" ("→ " ^ e.proc); sub ~style:Summary ("t" ^ e.proc ^ e.output) e.output ]
              @ under))
       in
       div
         "rbody"
         ([ Vdom.Node.pre ~attrs:[ cls "rpre" ] [ text (Store.show_obj_tree o) ] ] @ free @ refs @ outs))
;;
