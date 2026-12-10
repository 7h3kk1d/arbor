(* Compare two working trees commit by commit, at the current level. For each
   tree: the root namespace's hash and each top-level directory's slot
   (a tree hash, or a causal hash for a nested tree), with "=" when it equals
   the same tree's previous commit. The last column says whether the two
   trees hold the same terms at that commit, whatever their structure. *)
open! Core
open! Bonsai_web
open P26_substrate
open Ui

let view ~inject (m : Model.t) =
  let level = Model.level_of_index m.level in
  let a_id, b_id = m.cmp in
  let picker sel act =
    Vdom.Node.select
      ~attrs:[ Vdom.Attr.on_change (fun _ v -> inject (act v)) ]
      (List.map m.wts ~f:(fun (w : Working.t) ->
         Vdom.Node.option
           ~attrs:([ Vdom.Attr.value w.id ] @ if String.equal w.id sel then [ Vdom.Attr.selected ] else [])
           [ text (w.name ^ " (" ^ Working.shape_name w.shape ^ ")") ]))
  in
  match Model.find m a_id, Model.find m b_id with
  | None, _ | _, None ->
    div "compare" [ picker a_id (fun v -> Model.Cmp_a v); picker b_id (fun v -> Model.Cmp_b v) ]
  | Some a, Some b ->
    let roots w = List.map (Model.root_history_of w) ~f:fst in
    let ra = roots a in
    let rb = roots b in
    let n = Int.max (List.length ra) (List.length rb) in
    let ns_of_root r = Translate.ns_of Model.store (Translate.at Model.store level r) in
    let dirs =
      List.concat_map (ra @ rb) ~f:(fun r ->
        match Option.bind (ns_of_root r) ~f:(Store.get_ns Model.store) with
        | Some ns -> List.map (Namespace.children ns) ~f:fst
        | None -> [])
      |> List.dedup_and_sort ~compare:String.compare
    in
    let slot r d =
      match Option.bind (ns_of_root r) ~f:(Store.get_ns Model.store) with
      | Some ns ->
        (match Namespace.find ns d with
         | Some (Namespace.Child c) -> Some c
         | _ -> None)
      | None -> None
    in
    let cell at cur prev =
      match cur with
      | None -> Vdom.Node.td ~attrs:[ cls "cell none" ] []
      | Some h ->
        let eq = Option.equal String.equal (Some h) prev in
        let kind =
          match Model.get h with
          | Some (Store.Causal _) -> "⟲ "
          | _ -> ""
        in
        Vdom.Node.td
          ~attrs:[ cls ("cell" ^ if eq then " same" else " moved") ]
          [ (if eq then span "eq" "=" else span "mv" "●")
          ; text " "
          ; Xref.view ~inject m ~label:(kind ^ "#" ^ short h) ~at:(sprintf "cmp:%s" at) h
          ]
    in
    let rows =
      List.init n ~f:(fun i ->
        let i = n - 1 - i in
        let get l = List.nth l i in
        let prev l = if i = 0 then None else List.nth l (i - 1) in
        let side rs =
          let r = get rs in
          let pr = prev rs in
          let at d = sprintf "%d:%s:%s" i (Option.value r ~default:"") d in
          cell (at "") (Option.bind r ~f:ns_of_root) (Option.bind pr ~f:ns_of_root)
          :: List.map dirs ~f:(fun d ->
            cell (at d) (Option.bind r ~f:(fun r -> slot r d)) (Option.bind pr ~f:(fun r -> slot r d)))
        in
        let msg =
          match get ra, get rb with
          | Some r, _ | None, Some r ->
            (match Store.get_causal Model.store r with
             | Some (Causal.Commit { msg; _ }) -> msg
             | _ -> "snapshot")
          | None, None -> ""
        in
        let same_terms =
          match get ra, get rb with
          | Some x, Some y ->
            let flat r =
              Translate.flatten Model.store (Translate.at Model.store level r)
              |> List.map ~f:(fun (p, h) -> String.concat ~sep:"/" p, h)
              |> List.sort ~compare:[%compare: string * string]
            in
            if [%equal: (string * string) list] (flat x) (flat y)
            then Vdom.Node.td ~attrs:[ cls "cell same-terms" ] [ text "✓ same terms" ]
            else Vdom.Node.td ~attrs:[ cls "cell diff-terms" ] [ text "✗ terms differ" ]
          | _ -> Vdom.Node.td ~attrs:[ cls "cell none" ] []
        in
        Vdom.Node.tr
          ((Vdom.Node.th ~attrs:[ cls "rowh" ] [ text (sprintf "%d · %s" (i + 1) (truncate 22 msg)) ]
            :: side ra)
           @ (Vdom.Node.td ~attrs:[ cls "gap" ] [] :: side rb)
           @ [ same_terms ]))
    in
    let heads w =
      Vdom.Node.th ~attrs:[ cls "colh" ] [ text "root" ]
      :: List.map dirs ~f:(fun d ->
        Vdom.Node.th
          ~attrs:[ cls "colh" ]
          [ text (d ^ "/ " ^ if Poly.equal w.Working.shape Working.Nested then "(causal)" else "(tree)") ])
    in
    div
      "compare"
      [ div
          "tlbar"
          [ text "compare "; picker a_id (fun v -> Model.Cmp_a v); text " with "; picker b_id (fun v -> Model.Cmp_b v) ]
      ; div
          "explain"
          [ text
              "Commits are aligned by position. ● marks a slot whose hash moved since that tree's \
               previous commit; = marks one that did not. Same terms with different structure is \
               the git-like vs unison-like difference: try named, where commit 2 converges in one \
               and not the other."
          ]
      ; div
          "tlwrap"
          [ Vdom.Node.table
              ~attrs:[ cls "tl-table cmp" ]
              [ Vdom.Node.thead
                  [ Vdom.Node.tr
                      ((Vdom.Node.th ~attrs:[ cls "corner" ] [] :: Vdom.Node.th ~attrs:[ cls "colh tname"; Vdom.Attr.create "colspan" (Int.to_string (1 + List.length dirs)) ] [ text a.name ] :: [])
                       @ [ Vdom.Node.th ~attrs:[ cls "gap" ] [] ]
                       @ [ Vdom.Node.th ~attrs:[ cls "colh tname"; Vdom.Attr.create "colspan" (Int.to_string (1 + List.length dirs)) ] [ text b.name ] ]
                       @ [ Vdom.Node.th ~attrs:[ cls "colh" ] [] ])
                  ; Vdom.Node.tr
                      ((Vdom.Node.th ~attrs:[ cls "corner" ] [] :: heads a)
                       @ [ Vdom.Node.th ~attrs:[ cls "gap" ] [] ]
                       @ heads b
                       @ [ Vdom.Node.th ~attrs:[ cls "colh" ] [ text "content" ] ])
                  ]
              ; Vdom.Node.tbody rows
              ]
          ]
      ]
;;
