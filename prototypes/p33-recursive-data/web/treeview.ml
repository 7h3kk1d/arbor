(* The tree view: the commit under the cursor, at the current level, drawn as
   nested boxes. A causal is a box with its message and chain length around
   the namespace it holds, so you can see where history sits: only round the
   root (rooted), or round every directory (nested), or nowhere (plain). *)
open! Core
open! Bonsai_web
open P33_substrate
open Ui

let rec obj ~inject (m : Model.t) path h =
  match Model.get h with
  | Some (Store.Causal (_, Causal.Init)) ->
    div "tv causal" [ div "tvh" [ span "kind" "⟲ history"; text " empty "; Xref.view ~inject m ~at:("tree:" ^ String.concat ~sep:"/" path) h ] ]
  | Some (Store.Causal (_, Causal.Commit { value; msg; _ })) ->
    let n = List.length (Translate.history (Model.st ()) h) in
    div
      "tv causal"
      [ div
          "tvh"
          [ span "kind" "⟲ history"
          ; text (sprintf " %d commit%s · latest %S " n (if n = 1 then "" else "s") msg)
          ; Xref.view ~inject m ~at:("tree:" ^ String.concat ~sep:"/" path) h
          ]
      ; obj ~inject m path value
      ]
  | Some (Store.Ns (_, ns)) ->
    div
      "tv ns"
      (div
         "tvh"
         [ span
             "kind"
             (sprintf
                "namespace · %s "
                (match ns.sort with
                 | Namespace.ChildTree -> "directories are trees"
                 | Namespace.ChildCausal -> "directories have their own history"))
         ; Xref.view ~inject m ~at:("tree:" ^ String.concat ~sep:"/" path) h
         ]
       :: List.map ns.entries ~f:(fun (n, e) ->
         let p = path @ [ n ] in
         match e with
         | Namespace.Term t ->
           Vdom.Node.div
             ~attrs:[ cls ("tvterm" ^ if Model.focused m p then " focused" else "") ]
             [ Vdom.Node.span
                 ~attrs:[ cls "tvname"; Vdom.Attr.on_click (fun _ -> focus_name ~inject p) ]
                 [ text n ]
             ; Vdom.Node.span
                 ~attrs:[ cls "tvval" ]
                 [ Xref.view ~inject m ~style:Xref.Summary ~n:60 ~at:("tree:" ^ Model.path_key p) t ]
             ]
         | Namespace.Child c -> div "tvchild" [ span "tvname" (n ^ "/"); obj ~inject m p c ]
         | Namespace.Graft c ->
           let label =
             Option.value (Model.version_label c) ~default:("#" ^ String.prefix c 6)
           in
           div "tvchild" [ span "tvname" (n ^ "/ ⇢ " ^ label); obj ~inject m p c ]))
  | Some _ -> Xref.view ~inject m ~at:("tree:" ^ String.concat ~sep:"/" path) h
  | None -> span "dim" "missing"
;;

let view ~inject (m : Model.t) =
  let level = Model.level_of_index m.level in
  div "treeview" [ obj ~inject m [] (Translate.at (Model.st ()) level (Model.cursor_root m)) ]
;;
