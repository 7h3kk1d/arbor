(* The registry: packages and their published versions (tags in the
   registry's index), what each version pins, and the gestures a consumer
   has: graft a version into the tree you are looking at, or (as the
   registry) unlist a package. Unlisting edits the index only: every
   published object stays servable by hash, so nothing that already pins it
   breaks. *)
open! Core
open! Bonsai_web
open P29_substrate
open Ui

let view ~inject (m : Model.t) =
  let reg = Model.registry in
  let rst = reg.party.st in
  let listed = Registry.listed reg in
  let pkgs = List.dedup_and_sort ~compare:String.compare (List.map listed ~f:(fun (p, _, _) -> p)) in
  let w = Model.current m in
  (* what the version pins, one level down: its grafts *)
  let pins c =
    match Option.bind (Translate.descend rst c [ "deps" ]) ~f:(Translate.view rst) with
    | None -> []
    | Some ns ->
      List.filter_map ns.entries ~f:(fun (n, e) ->
        match e with
        | Namespace.Graft g -> Some (n ^ " " ^ Option.value (Registry.label reg ~st:rst g) ~default:"?")
        | _ -> None)
  in
  let row pkg =
    let versions =
      List.filter listed ~f:(fun (p, v, _) -> String.equal p pkg && not (String.equal v "latest"))
    in
    div
      "rgpkg"
      ([ div
           "rghead"
           [ span "rgname" pkg
           ; Vdom.Node.span
               ~attrs:
                 [ cls "act"
                 ; Vdom.Attr.title "remove from the index; published objects stay servable by hash"
                 ; Vdom.Attr.on_click (fun _ -> inject (Model.Unlist pkg))
                 ]
               [ text "unlist" ]
           ]
       ]
       @ List.map versions ~f:(fun (_, v, c) ->
         div
           "rgver"
           [ span "rgv" v
           ; Xref.view ~inject m ~at:("rg:" ^ pkg ^ v) c
           ; span "dim" (match pins c with [] -> "" | ps -> "  pins " ^ String.concat ~sep:", " ps)
           ; Vdom.Node.span
               ~attrs:
                 [ cls "act"
                 ; Vdom.Attr.title (sprintf "graft %s@%s at deps/%s in %s and install its code (sealed; no history)" pkg v pkg w.name)
                 ; Vdom.Attr.on_click (fun _ -> inject (Model.Graft_pkg (pkg, v)))
                 ]
               [ text ("graft into " ^ w.name) ]
           ]))
  in
  div
    "registry"
    ([ div "dim" [ text "packages in the registry; a version is a commit in the package's own history" ] ]
     @ List.map pkgs ~f:row)
;;
